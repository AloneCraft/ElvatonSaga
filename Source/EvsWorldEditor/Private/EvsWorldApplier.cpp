#include "EvsWorldApplier.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "ActorFactories/ActorFactory.h"
#include "Builders/CubeBuilder.h"
#include "NavMesh/NavMeshBoundsVolume.h"
#include "NavModifierVolume.h"
#include "HAL/IConsoleManager.h"
#include "NavAreas/NavArea_Null.h"
#include "NavigationPath.h"
#include "NavigationSystem.h"
#include "EvsVegetation.h"
#include "EvsMapImport.h"
#include "EvsPcgVegetation.h"
#include "EvsWorldActors.h"
#include "EvsStoryWorld.h"
#include "EvsTerrainPaint.h"
#include "EvsWorldEditorSubsystem.h"
#include "Async/ParallelFor.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/PlatformTime.h"
#include "Landscape.h"
#include "LandscapeEdit.h"
#include "LandscapeEditLayer.h"
#include "LandscapeInfo.h"

namespace
{
	const TCHAR* GeneratedLayerName = TEXT("EVS_Generated");
	constexpr int32 SubsectionSizeQuads = 63;
	constexpr int32 NumSubsections = 2;
	constexpr int32 ComponentSizeQuads = SubsectionSizeQuads * NumSubsections;	// 126

	FLinearColor BuildingColor(EEvsBuildingType Type)
	{
		switch (Type)
		{
		case EEvsBuildingType::Shop: return FLinearColor(0.85f, 0.75f, 0.15f);
		case EEvsBuildingType::Inn: return FLinearColor(0.90f, 0.45f, 0.10f);
		case EEvsBuildingType::Temple: return FLinearColor(0.90f, 0.90f, 0.90f);
		case EEvsBuildingType::Hall: return FLinearColor(0.50f, 0.25f, 0.70f);
		case EEvsBuildingType::Castle: return FLinearColor(0.62f, 0.62f, 0.60f);	// 石の灰色
		case EEvsBuildingType::GrandStair: return FLinearColor(0.58f, 0.57f, 0.54f);	// 石の色（城よりわずかに暖かい灰）
		case EEvsBuildingType::House:
		default: return FLinearColor(0.70f, 0.55f, 0.38f);
		}
	}

	uint16 HeightCmToValue(double HeightCm, double LandscapeZ, double ScaleZ)
	{
		const double Value = FMath::RoundHalfFromZero((HeightCm - LandscapeZ) / ScaleZ * 128.0) + 32768.0;
		return static_cast<uint16>(FMath::Clamp(Value, 0.0, 65535.0));
	}

	ALandscape* CreateLandscape(UWorld* World, const FEvsWorldDoc& Doc, int32 SizeVerts, const FVector& Scale)
	{
		TArray<uint16> Heights;
		Heights.Init(32768, SizeVerts * SizeVerts);
		ALandscape* Landscape = World->SpawnActor<ALandscape>(EvsWorldApplier::LandscapeLocationCm(Doc), FRotator::ZeroRotator);
		if (!Landscape)
		{
			return nullptr;
		}
		Landscape->SetActorScale3D(Scale);
		// 地形の簡略化（LOD）を遠くまで遅らせる。道の帯は地面から 5cm 上に描くので、簡略化で頂点が間引かれると地面が道の上に出て、
		// 道が点線に見えた（帯を 50cm 上げると消えたので、地面が隠していたと確かめた。帯には当たりがあるので上げる直し方は採らない）。
		Landscape->LOD0DistributionSetting = 6.f;
		Landscape->LODDistributionSetting = 6.f;
		Landscape->ScalableLOD0DistributionSetting = 6.f;
		Landscape->ScalableLODDistributionSetting = 6.f;
		Landscape->Tags.AddUnique(EvsWorldApplier::GeneratedTag());
		Landscape->SetActorLabel(TEXT("EVS_Landscape"));
		TMap<FGuid, TArray<uint16>> HeightDataPerLayer;
		HeightDataPerLayer.Add(FGuid(), MoveTemp(Heights));
		TMap<FGuid, TArray<FLandscapeImportLayerInfo>> MaterialLayerDataPerLayer;
		MaterialLayerDataPerLayer.Add(FGuid(), TArray<FLandscapeImportLayerInfo>());
		Landscape->Import(FGuid::NewGuid(), 0, 0, SizeVerts - 1, SizeVerts - 1, NumSubsections, SubsectionSizeQuads,
			HeightDataPerLayer, nullptr, MaterialLayerDataPerLayer, ELandscapeImportAlphamapType::Additive, MakeArrayView<const FLandscapeLayer>({}));
		Landscape->CreateLandscapeInfo();
		return Landscape;
	}

	AEvsGeneratedActor* SpawnGenerated(UWorld* World, const FString& SemanticId, const FString& Kind, const FString& InputHash, const FVector& LocationCm, double YawDeg)
	{
		AEvsGeneratedActor* Actor = World->SpawnActor<AEvsGeneratedActor>(LocationCm, FRotator(0.0, YawDeg, 0.0));
		if (!Actor)
		{
			return nullptr;
		}
		Actor->SemanticId = SemanticId;
		Actor->Kind = FName(*Kind);
		Actor->InputHash = InputHash;
		Actor->Tags.AddUnique(EvsWorldApplier::GeneratedTag());
		// 名前は見分けるためだけに付ける。参照の根拠にしない（検索は SemanticId で行う）。
		Actor->SetActorLabel(FString::Printf(TEXT("EVS_%s_%s"), *Kind, *SemanticId.Replace(TEXT("/"), TEXT("_"))));
		Actor->SetFolderPath(FName(*FString::Printf(TEXT("EVS/生成物/%s"), *Kind)));
		return Actor;
	}

	// レベルの AEvsWorldInfo へ地形の設定と分類を渡す。分類のある世界では、無ければ作る。
	// 分類の無い世界では、世界情報が既にあるときだけ分類を空にする（T1 のような世界は世界情報を新しく作らない）。
	void ApplyWorldInfo(UWorld* World, const FEvsWorldDoc& Doc, const FEvsGenPlan& Plan, const FEvsGenTerrain& Terrain)
	{
		const bool bHasMask = Doc.TerrainMaskData.IsValid() && Doc.TerrainMaskData->Width > 0;
		AEvsWorldInfo* Info = nullptr;
		for (TActorIterator<AEvsWorldInfo> It(World); It; ++It)
		{
			Info = *It;
			break;
		}
		if (!Info)	// 反映済みの計画ハッシュを記録するため、分類の無い世界にも置く
		{
			Info = World->SpawnActor<AEvsWorldInfo>();
			if (Info)
			{
				Info->Tags.AddUnique(EvsWorldApplier::GeneratedTag());
				Info->SetActorLabel(TEXT("EVS_WorldInfo"));
			}
		}
		if (!Info)
		{
			return;
		}
		// 登録は SetTerrainMask が 1 回だけ行う（分類があると登録のたびに高さの表を作るため）。
		Info->WorldId = Doc.World.WorldId;
		// 町の目印（DEC-143）：広場・高さ・半径・街道でつながった組・宿の扉の外。
		Info->Towns.Reset();
		TMap<FString, int32> GroupOf;
		{
			TMap<FString, FString> Parent;
			TFunction<FString(const FString&)> Root = [&Parent, &Root](const FString& X) -> FString { const FString* P = Parent.Find(X); return (!P || *P == X) ? X : Root(*P); };
			for (const FEvsTownDef& Town : Doc.Towns) { Parent.Add(Town.Id, Town.Id); }
			for (const FEvsGenStrip& Road : Plan.Highways)
			{
				if (const FEvsConnectionDef* C = Doc.Roads.Connections.FindByPredicate([&Road](const FEvsConnectionDef& X) { return X.Id == Road.OwnerId; }))
				{
					if (Parent.Contains(C->FromTown) && Parent.Contains(C->ToTown))
					{
						Parent[Root(C->FromTown)] = Root(C->ToTown);
					}
				}
			}
			TMap<FString, int32> RootIndex;
			TArray<FString> Ids;
			Parent.GetKeys(Ids);
			Ids.Sort();
			for (const FString& Id : Ids)
			{
				const FString R = Root(Id);
				if (!RootIndex.Contains(R)) { RootIndex.Add(R, RootIndex.Num()); }
				GroupOf.Add(Id, RootIndex[R]);
			}
		}
		for (const FEvsTownDef& Town : Doc.Towns)
		{
			FEvsTownAnchor Anchor;
			Anchor.TownId = Town.Id;
			Anchor.Name = Town.Name;
			const FEvsGenPlaza* Plaza = Plan.Plazas.FindByPredicate([&Town](const FEvsGenPlaza& P) { return P.TownId == Town.Id; });
			Anchor.PlazaM = Plaza ? Plaza->CenterM : Town.Center;
			Anchor.HeightM = Terrain.HeightM(Anchor.PlazaM.X, Anchor.PlazaM.Y);
			Anchor.RadiusM = Town.RadiusM;
			if (Town.Terraces >= 2)
			{
				// 段々の町は広場がいちばん上の段にある。ゲームは広場を中心とする円で「町の中」を決めるので、下の段まで入るように広げる（DEC-483）。
				Anchor.RadiusM += FVector2D::Distance(Anchor.PlazaM, Town.Center);
			}
			Anchor.Group = GroupOf.FindRef(Town.Id);
			for (const FEvsGenBuilding& B : Plan.Buildings)
			{
				if (B.TownId == Town.Id && (B.Type == EEvsBuildingType::Inn || B.Type == EEvsBuildingType::Shop || B.Type == EEvsBuildingType::Hall))
				{
					const double Yaw = FMath::DegreesToRadians(B.WorldYawDeg);
					TArray<FVector2D>& Doors = B.Type == EEvsBuildingType::Inn ? Anchor.InnDoorsM : (B.Type == EEvsBuildingType::Shop ? Anchor.ShopDoorsM : Anchor.HallDoorsM);
					Doors.Add(B.WorldPosM + FVector2D(FMath::Cos(Yaw), FMath::Sin(Yaw)) * (B.SizeM.X * 0.5 + 1.5));
				}
				else if (B.TownId == Town.Id && B.Type == EEvsBuildingType::Castle)
				{
					const double Yaw = FMath::DegreesToRadians(B.WorldYawDeg);
					const FVector2D Front(FMath::Cos(Yaw), FMath::Sin(Yaw));
					Anchor.CastleStairFootsM.Add(B.WorldPosM + Front * (B.SizeM.X * 0.5 + 1.5));
					Anchor.CastleGatesM.Add(B.WorldPosM + Front * (B.SizeM.X * 0.5 - EvsCastle::StairLengthM));
					// 脇の坂（正面に向かって右）の下と、荷入れ口の前。どちらも坂の中心線の上。
					Anchor.CastleRampFootsM.Add(EvsCastle::RampFootM(B.WorldPosM, B.WorldYawDeg, B.SizeM.X));
					Anchor.CastleCargoGatesM.Add(EvsCastle::CargoGateM(B.WorldPosM, B.WorldYawDeg, B.SizeM.X));
				}
			}
			Info->Towns.Add(Anchor);
		}
		{
			TMap<int32, int32> GroupSize;
			for (const FEvsTownAnchor& A : Info->Towns) { GroupSize.FindOrAdd(A.Group)++; }
			const FEvsTownAnchor* Best = nullptr;
			for (const FEvsTownAnchor& A : Info->Towns)
			{
				const auto Key = [&GroupSize](const FEvsTownAnchor& T) { return TTuple<int32, double, int32>(GroupSize[T.Group], T.RadiusM, T.InnDoorsM.Num()); };
				if (!Best || Key(*Best) < Key(A) || (!(Key(A) < Key(*Best)) && A.TownId < Best->TownId))
				{
					Best = &A;
				}
			}
			// 文書が始めの町を指定していればそれ（Validate が、指定が文書の町であることを保証する）。無ければ上の決まり。
			const bool bDesignated = !Doc.Start.TownId.IsEmpty() && Info->Towns.ContainsByPredicate([&Doc](const FEvsTownAnchor& A) { return A.TownId == Doc.Start.TownId; });
			Info->StartTownId = bDesignated ? Doc.Start.TownId : (Best ? Best->TownId : FString());
		}
		Info->bHasScenarioField = false;
		for (const FEvsProtectArea& Area : Doc.Protect.Areas)
		{
			if (Area.Name == EvsWorldApplier::ScenarioFieldName() && Area.Polygon.Num() >= 3)
			{
				FVector2D Sum = FVector2D::ZeroVector;
				for (const FVector2D& P : Area.Polygon) { Sum += P; }
				Info->ScenarioFieldM = Sum / Area.Polygon.Num();
				Info->bHasScenarioField = true;
			}
		}
		Info->Chests = Doc.Chests.Chests;	// 宝箱も文書のとおりに書き直す（無ければ空。DEC-289）
		Info->Dungeons = Doc.Dungeons.Dungeons;	// ダンジョンも（無ければ空。DEC-290）
		Info->EnemyGroups = Doc.Enemies.Groups;	// 文書のとおりに書き直す（無ければ空。ゲームは仮の場面の群れと両方出す。DEC-287）
		Info->TerrainSettings = Doc.MakeTerrainSettings();
		Info->Mountains = Doc.Sketch.Mountains;
		Info->BarrierSegmentsM.Reset();
		for (const FEvsBarrierDef& Barrier : Doc.Sketch.Barriers)
		{
			EvsBarrier::AppendSegments(Barrier, Info->BarrierSegmentsM);	// 遊びの中で人を止める線（DEC-317）
		}
		EvsStoryWorld::CollectFromPlan(Plan, Info->StoryRivers, Info->StoryBridges);	// 物語で水が戻る川と、真ん中を外せる橋（DEC-321）
		if (bHasMask)
		{
			Info->SetTerrainMask(*Doc.TerrainMaskData, static_cast<double>(Doc.World.SizeM), Doc.MakeMaskTerrainSettings());
		}
		else
		{
			Info->SetTerrainMask(FEvsTerrainMask(), 0.0, FEvsMaskTerrainSettings());
		}
	}

	// 帯（街路・街道）を、地面に沿った薄い板として作る。4m ごとに地面の高さを取り、+5cm 浮かせる。
	// Bridges を渡すと、その街道の橋の区間（橋台を含む）は、地面ではなく橋面の高さに沿わせる。
	void BuildStrip(AEvsGeneratedActor* Actor, const FEvsGenStrip& Strip, const FEvsGenTerrain& Terrain, const FLinearColor& Color, const TArray<FEvsGenBridge>* Bridges = nullptr)
	{
		UE::Geometry::FDynamicMesh3 Mesh;
		const double Half = Strip.WidthM * 0.5;
		auto BridgeDeck = [&Strip, Bridges](const FVector2D& P, double& OutDeckM)
		{
			if (!Bridges)
			{
				return false;
			}
			for (const FEvsGenBridge& Bridge : *Bridges)
			{
				const FVector2D AB = Bridge.EndM - Bridge.StartM;
				const double LengthSq = AB.SizeSquared();
				if (Bridge.ConnectionId != Strip.OwnerId || LengthSq <= 0.0)
				{
					continue;
				}
				const double T = FVector2D::DotProduct(P - Bridge.StartM, AB) / LengthSq;
				if (T >= 0.0 && T <= 1.0 && FVector2D::Distance(P, Bridge.StartM + AB * T) <= Bridge.WidthM * 0.5 + 1.0)
				{
					OutDeckM = Bridge.DeckHeightM;
					return true;
				}
			}
			return false;
		};
		for (int32 Segment = 1; Segment < Strip.PointsM.Num(); ++Segment)
		{
			const FVector2D A = Strip.PointsM[Segment - 1];
			const FVector2D B = Strip.PointsM[Segment];
			const double Length = FVector2D::Distance(A, B);
			if (Length < 0.01)
			{
				continue;
			}
			const FVector2D Dir = (B - A) / Length;
			const FVector2D Side(-Dir.Y, Dir.X);
			const int32 Steps = FMath::Max(1, FMath::CeilToInt32(Length / 4.0));
			int32 PrevLeft = INDEX_NONE;
			int32 PrevRight = INDEX_NONE;
			for (int32 Step = 0; Step <= Steps; ++Step)
			{
				const FVector2D P = A + Dir * (Length * Step / Steps);
				const FVector2D L = P + Side * Half;
				const FVector2D R = P - Side * Half;
				double DeckM = 0.0;
				const bool bOnBridge = BridgeDeck(P, DeckM);
				const int32 Left = Mesh.AppendVertex(FVector3d(L.X * 100.0, L.Y * 100.0, (bOnBridge ? DeckM : Terrain.HeightM(L.X, L.Y)) * 100.0 + 5.0));
				const int32 Right = Mesh.AppendVertex(FVector3d(R.X * 100.0, R.Y * 100.0, (bOnBridge ? DeckM : Terrain.HeightM(R.X, R.Y)) * 100.0 + 5.0));
				if (PrevLeft != INDEX_NONE)
				{
					// 上向きが表になる順（左手系）。
					Mesh.AppendTriangle(PrevLeft, Left, PrevRight);
					Mesh.AppendTriangle(PrevRight, Left, Right);
				}
				PrevLeft = Left;
				PrevRight = Right;
			}
		}
		EvsVisual::CommitMesh(Actor->MeshComponent, MoveTemp(Mesh), Color);
	}

	// 段々の町の石垣（DEC-331）：段の境ごと・左右ごとの連なりに、石積みの壁を張る。断面は、下の段の側へ傾いた正面・天端・背面の四角柱。
	// 位置と高さは EvsWorldGen::TerraceWallRuns の標本から取る（入力ハッシュと同じ値なので、ハッシュが同じなら見た目も同じ）。
	void BuildTerraceWalls(AEvsGeneratedActor* Actor, const FEvsGenTownPad& Pad, const FEvsGenTerrain& Terrain, const FLinearColor& Color)
	{
		UE::Geometry::FDynamicMesh3 Mesh;
		const FVector2D Dir = Pad.TerraceDir;
		const FVector2D Side(-Dir.Y, Dir.X);
		auto Vertex = [&Mesh](const FVector2D& Boundary, const FVector2D& Dir2, double AlongM, double ZM)
		{
			const FVector2D P = Boundary + Dir2 * AlongM;
			return Mesh.AppendVertex(FVector3d(P.X * 100.0, P.Y * 100.0, ZM * 100.0));
		};
		// 四角形を、外向きの法線 Hint に表が向く順で足す（頂点は輪の順）。
		auto Quad = [&Mesh](int32 A, int32 B, int32 C, int32 D, const FVector3d& Hint)
		{
			const FVector3d PA = Mesh.GetVertex(A);
			const FVector3d Normal = (Mesh.GetVertex(B) - PA).Cross(Mesh.GetVertex(C) - PA);
			// 表は、この座標系（左手系）では外積の逆向き。
			if (Normal.Dot(Hint) > 0.0)
			{
				Mesh.AppendTriangle(A, C, B);
				Mesh.AppendTriangle(A, D, C);
			}
			else
			{
				Mesh.AppendTriangle(A, B, C);
				Mesh.AppendTriangle(A, C, D);
			}
		};
		const FVector3d Down(-Dir.X, -Dir.Y, 0.0);	// 下の段の側（正面の向き）
		const FVector3d Out(Side.X, Side.Y, 0.0);
		for (const TArray<FEvsGenTerraceWallPoint>& Run : EvsWorldGen::TerraceWallRuns(Pad, Terrain))
		{
			TArray<int32> FootFront, TopFront, TopBack, FootBack;
			for (const FEvsGenTerraceWallPoint& Point : Run)
			{
				const double Foot = Point.LowM - EvsWorldGen::TerraceWallBuryM;
				const double Top = Point.HighM + EvsWorldGen::TerraceWallCapM;
				FootFront.Add(Vertex(Point.BoundaryM, Dir, -EvsWorldGen::TerraceWallFootM, Foot));
				TopFront.Add(Vertex(Point.BoundaryM, Dir, -EvsWorldGen::TerraceWallTopFrontM, Top));
				TopBack.Add(Vertex(Point.BoundaryM, Dir, EvsWorldGen::TerraceWallBackM, Top));
				FootBack.Add(Vertex(Point.BoundaryM, Dir, EvsWorldGen::TerraceWallBackM, Foot));
			}
			for (int32 I = 1; I < Run.Num(); ++I)
			{
				// 正面（下の段の側へやや傾く）。法線の向きの目安は、下の段の側と少し上。
				Quad(FootFront[I - 1], FootFront[I], TopFront[I], TopFront[I - 1], Down + FVector3d(0.0, 0.0, 0.2));
				// 天端。
				Quad(TopFront[I - 1], TopFront[I], TopBack[I], TopBack[I - 1], FVector3d(0.0, 0.0, 1.0));
				// 背面。
				Quad(TopBack[I - 1], TopBack[I], FootBack[I], FootBack[I - 1], -Down);
			}
			// 両端のふた。
			const int32 Last = Run.Num() - 1;
			Quad(FootFront[0], TopFront[0], TopBack[0], FootBack[0], -Out);
			Quad(FootFront[Last], TopFront[Last], TopBack[Last], FootBack[Last], Out);
		}
		EvsVisual::CommitMesh(Actor->MeshComponent, MoveTemp(Mesh), Color);
	}

	// 広場：中心から 2m おきの輪（円）か、2m おきの格子（四角）。頂点は地面の高さ + 5cm。
	void BuildPlaza(AEvsGeneratedActor* Actor, const FEvsGenPlaza& Plaza, const FEvsGenTerrain& Terrain, const FLinearColor& Color)
	{
		UE::Geometry::FDynamicMesh3 Mesh;
		auto Vertex = [&](const FVector2D& P) { return Mesh.AppendVertex(FVector3d(P.X * 100.0, P.Y * 100.0, Terrain.HeightM(P.X, P.Y) * 100.0 + 5.0)); };
		const double Yaw = FMath::DegreesToRadians(Plaza.YawDeg);
		const FVector2D U(FMath::Cos(Yaw), FMath::Sin(Yaw));
		const FVector2D V(-U.Y, U.X);
		if (Plaza.bCircle)
		{
			const int32 Rings = FMath::Max(1, FMath::CeilToInt32(Plaza.RadiusM / 2.0));
			const int32 Seg = 48;
			const int32 Center = Vertex(Plaza.CenterM);
			TArray<int32> Prev;
			for (int32 R = 1; R <= Rings; ++R)
			{
				TArray<int32> Ring;
				for (int32 K = 0; K < Seg; ++K)
				{
					const double T = 2.0 * UE_DOUBLE_PI * K / Seg;
					Ring.Add(Vertex(Plaza.CenterM + (U * FMath::Cos(T) + V * FMath::Sin(T)) * (Plaza.RadiusM * R / Rings)));
				}
				for (int32 K = 0; K < Seg; ++K)
				{
					const int32 N = (K + 1) % Seg;
					if (Prev.Num() == 0)
					{
						Mesh.AppendTriangle(Center, Ring[N], Ring[K]);
					}
					else
					{
						Mesh.AppendTriangle(Prev[K], Ring[N], Ring[K]);
						Mesh.AppendTriangle(Prev[K], Prev[N], Ring[N]);
					}
				}
				Prev = MoveTemp(Ring);
			}
		}
		else
		{
			const int32 NX = FMath::Max(1, FMath::CeilToInt32(Plaza.HalfSizeM.X));
			const int32 NY = FMath::Max(1, FMath::CeilToInt32(Plaza.HalfSizeM.Y));
			TArray<int32> Grid;
			for (int32 Y = 0; Y <= NY; ++Y)
			{
				for (int32 X = 0; X <= NX; ++X)
				{
					const double FX = -Plaza.HalfSizeM.X + 2.0 * Plaza.HalfSizeM.X * X / NX;
					const double FY = -Plaza.HalfSizeM.Y + 2.0 * Plaza.HalfSizeM.Y * Y / NY;
					Grid.Add(Vertex(Plaza.CenterM + U * FX + V * FY));
				}
			}
			for (int32 Y = 0; Y < NY; ++Y)
			{
				for (int32 X = 0; X < NX; ++X)
				{
					const int32 A = Grid[Y * (NX + 1) + X];
					const int32 B = Grid[Y * (NX + 1) + X + 1];
					const int32 C = Grid[(Y + 1) * (NX + 1) + X];
					const int32 D = Grid[(Y + 1) * (NX + 1) + X + 1];
					Mesh.AppendTriangle(A, C, B);
					Mesh.AppendTriangle(B, C, D);
				}
			}
		}
		EvsVisual::CommitMesh(Actor->MeshComponent, MoveTemp(Mesh), Color);
	}

	// 川の水面（G2 6）：中心線に沿った幅 widthM の帯。高さは各点の水面 W(s)。見た目の確認のための仮の青い単色。
	// DropM は、水面を計画の水面 SurfaceM から下げる量（水が戻る川は、川床から深さの一部の高さまで。DEC-321）。
	void BuildRiverWater(AEvsGeneratedActor* Actor, const FEvsGenRiver& River, const FLinearColor& Color, double DropM = 0.0)
	{
		UE::Geometry::FDynamicMesh3 Mesh;
		const double Half = River.WidthM * 0.5;
		const int32 Count = River.PointsM.Num();
		int32 PrevLeft = INDEX_NONE;
		int32 PrevRight = INDEX_NONE;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			// 向きは前後の点から決める（曲がり角でも帯がねじれないように）。
			const FVector2D Dir = (River.PointsM[FMath::Min(Index + 1, Count - 1)] - River.PointsM[FMath::Max(Index - 1, 0)]).GetSafeNormal();
			const FVector2D Side(-Dir.Y, Dir.X);
			const FVector2D L = River.PointsM[Index] + Side * Half;
			const FVector2D R = River.PointsM[Index] - Side * Half;
			const double ZCm = (River.SurfaceM[Index] - DropM) * 100.0;
			const int32 Left = Mesh.AppendVertex(FVector3d(L.X * 100.0, L.Y * 100.0, ZCm));
			const int32 Right = Mesh.AppendVertex(FVector3d(R.X * 100.0, R.Y * 100.0, ZCm));
			if (PrevLeft != INDEX_NONE)
			{
				// BuildStrip と同じ、上向きが表になる順。
				Mesh.AppendTriangle(PrevLeft, Left, PrevRight);
				Mesh.AppendTriangle(PrevRight, Left, Right);
			}
			PrevLeft = Left;
			PrevRight = Right;
		}
		EvsVisual::CommitWater(Actor->MeshComponent, MoveTemp(Mesh), Color);	// 半透明・当たりなし（DEC-163）
	}

	// 湖の水面（DEC-315）：湖（FEvsMaskTerrain::IsLakeAt）の 4m 升目に、湖の水面の高さの平らな四角を並べる。
	// 升目の 4 隅のどれかが湖なら張る（岸の斜面の少し外まで張り、水面より高い岸の下へ隠れる）。
	// 調べる範囲は、湖の画素からゆがみの大きさの 2 倍以内の 64m の区画だけ。湖が無ければ false。
	bool BuildLakeWater(AEvsGeneratedActor* Actor, const FEvsMaskTerrain& MaskTerrain, const FEvsTerrainMask& Mask, double WorldSizeM, const FLinearColor& Color)
	{
		constexpr double CellM = 4.0;
		constexpr double BlockM = 64.0;
		constexpr int32 CellsPerBlock = 16;
		const double Half = WorldSizeM * 0.5;
		const int32 Blocks = FMath::CeilToInt32(WorldSizeM / BlockM);
		const double PixelM = WorldSizeM / FMath::Max(1, Mask.Width);
		const double Margin = MaskTerrain.GetSettings().WarpAmplitudeM * 2.0 + PixelM + CellM;
		TArray<bool> Candidate;
		Candidate.Init(false, Blocks * Blocks);
		for (int32 Row = 0; Row < Mask.Height; ++Row)
		{
			for (int32 Col = 0; Col < Mask.Width; ++Col)
			{
				if (Mask.Get(Col, Row) != EEvsTerrainClass::Lake)
				{
					continue;
				}
				// 区画の番号は (Y, X) を西・南の端から数える。
				const double Y = (Col + 0.5) * PixelM - Half;
				const double X = Half - (Row + 0.5) * PixelM;
				const int32 BY0 = FMath::Clamp(FMath::FloorToInt32((Y - Margin + Half) / BlockM), 0, Blocks - 1);
				const int32 BY1 = FMath::Clamp(FMath::FloorToInt32((Y + Margin + Half) / BlockM), 0, Blocks - 1);
				const int32 BX0 = FMath::Clamp(FMath::FloorToInt32((X - Margin + Half) / BlockM), 0, Blocks - 1);
				const int32 BX1 = FMath::Clamp(FMath::FloorToInt32((X + Margin + Half) / BlockM), 0, Blocks - 1);
				for (int32 BX = BX0; BX <= BX1; ++BX)
				{
					for (int32 BY = BY0; BY <= BY1; ++BY)
					{
						Candidate[BX * Blocks + BY] = true;
					}
				}
			}
		}
		UE::Geometry::FDynamicMesh3 Mesh;
		const double ZCm = MaskTerrain.LakeWaterLevelM() * 100.0;
		TArray<bool> Corner;
		for (int32 BX = 0; BX < Blocks; ++BX)
		{
			for (int32 BY = 0; BY < Blocks; ++BY)
			{
				if (!Candidate[BX * Blocks + BY])
				{
					continue;
				}
				const double X0 = BX * BlockM - Half;
				const double Y0 = BY * BlockM - Half;
				constexpr int32 N = CellsPerBlock + 1;
				Corner.SetNumUninitialized(N * N);
				bool bAny = false;
				for (int32 I = 0; I < N; ++I)
				{
					for (int32 J = 0; J < N; ++J)
					{
						const bool bLake = MaskTerrain.IsLakeAt(X0 + I * CellM, Y0 + J * CellM);
						Corner[I * N + J] = bLake;
						bAny |= bLake;
					}
				}
				if (!bAny)
				{
					continue;
				}
				for (int32 I = 0; I < CellsPerBlock; ++I)
				{
					for (int32 J = 0; J < CellsPerBlock; ++J)
					{
						if (!Corner[I * N + J] && !Corner[(I + 1) * N + J] && !Corner[I * N + J + 1] && !Corner[(I + 1) * N + J + 1])
						{
							continue;
						}
						const double XA = (X0 + I * CellM) * 100.0;
						const double XB = (X0 + (I + 1) * CellM) * 100.0;
						const double YA = (Y0 + J * CellM) * 100.0;
						const double YB = (Y0 + (J + 1) * CellM) * 100.0;
						// 上向きが表になる順（BuildStrip と同じ向き：左 = +Y 側を先に）。
						const int32 SW = Mesh.AppendVertex(FVector3d(XA, YA, ZCm));
						const int32 SE = Mesh.AppendVertex(FVector3d(XA, YB, ZCm));
						const int32 NW = Mesh.AppendVertex(FVector3d(XB, YA, ZCm));
						const int32 NE = Mesh.AppendVertex(FVector3d(XB, YB, ZCm));
						Mesh.AppendTriangle(SE, NE, SW);
						Mesh.AppendTriangle(SW, NE, NW);
					}
				}
			}
		}
		if (Mesh.TriangleCount() == 0)
		{
			return false;
		}
		EvsVisual::CommitWater(Actor->MeshComponent, MoveTemp(Mesh), Color);	// 半透明・当たりなし（DEC-163）
		return true;
	}
}

FName EvsWorldApplier::GeneratedTag()
{
	return FName(TEXT("EvsGenerated"));
}

// 試験だけの調整：0 より大きければ、建物の扉の幅［m］をこの値にする（既定は FEvsBuildingShape の 1.6m）。意味データと計画は変えない。
static TAutoConsoleVariable<float> CVarEvsDebugDoorWidthM(TEXT("Evs.Debug.DoorWidthM"), 0.f, TEXT("試験だけ：建物の扉の幅［m］を上書きする（0 で既定）"));

namespace EvsApplyRegions
{
	// 増分で Landscape に書く範囲：汚れ範囲の矩形を頂点の番号へ直し、1 頂点ぶん広げる（書く処理と CHK-10 で同じものを使う）。
	TArray<FIntRect> DirtyVertexRegions(const FEvsDirtyArea& Dirty, const FVector& Location, const FVector& Scale, int32 SizeVerts)
	{
		TArray<FIntRect> Regions;
		for (const FBox2D& Rect : Dirty.Rects)
		{
			const int32 X0 = FMath::Clamp(FMath::FloorToInt32((Rect.Min.X * 100.0 - Location.X) / Scale.X) - 1, 0, SizeVerts - 1);
			const int32 X1 = FMath::Clamp(FMath::CeilToInt32((Rect.Max.X * 100.0 - Location.X) / Scale.X) + 1, 0, SizeVerts - 1);
			const int32 Y0 = FMath::Clamp(FMath::FloorToInt32((Rect.Min.Y * 100.0 - Location.Y) / Scale.Y) - 1, 0, SizeVerts - 1);
			const int32 Y1 = FMath::Clamp(FMath::CeilToInt32((Rect.Max.Y * 100.0 - Location.Y) / Scale.Y) + 1, 0, SizeVerts - 1);
			if (X1 > X0 && Y1 > Y0)
			{
				Regions.Add(FIntRect(X0, Y0, X1, Y1));
			}
		}
		return Regions;
	}
}

FVector EvsWorldApplier::LandscapeLocationCm(const FEvsWorldDoc& Doc)
{
	const double Half = Doc.World.SizeM * 50.0;
	return FVector(-Half, -Half, 40000.0);
}

FVector EvsWorldApplier::LandscapeScale(double GridSpacingM)
{
	return FVector(GridSpacingM * 100.0, GridSpacingM * 100.0, 200.0);
}

ALandscape* EvsWorldApplier::FindLandscape(UWorld* World)
{
	if (!World)
	{
		return nullptr;
	}
	for (TActorIterator<ALandscape> It(World); It; ++It)
	{
		if (It->Tags.Contains(GeneratedTag()))
		{
			return *It;
		}
	}
	return nullptr;
}

int32 EvsWorldApplier::ClearGeneratedActors(UWorld* World)
{
	int32 Count = 0;
	if (!World)
	{
		return 0;
	}
	TArray<AEvsGeneratedActor*> ToDestroy;
	for (TActorIterator<AEvsGeneratedActor> It(World); It; ++It)
	{
		if (It->Tags.Contains(GeneratedTag()))
		{
			ToDestroy.Add(*It);
		}
	}
	for (AEvsGeneratedActor* Actor : ToDestroy)
	{
		World->EditorDestroyActor(Actor, false);
		++Count;
	}
	return Count;
}

namespace
{
	// Dirty が null か全部なら全部を作り直す。そうでなければ汚れ範囲だけ。
	FEvsApplyResult EvsApplyImpl(UWorld* World, const FEvsWorldDoc& Doc, bool bWriteLandscape, const FEvsDirtyArea* Dirty);
}

FEvsApplyResult EvsWorldApplier::Apply(UWorld* World, const FEvsWorldDoc& Doc, bool bWriteLandscape)
{
	return EvsApplyImpl(World, Doc, bWriteLandscape, nullptr);
}

FEvsApplyResult EvsWorldApplier::ApplyIncremental(UWorld* World, const FEvsWorldDoc& Doc, const FEvsDirtyArea& Dirty)
{
	const bool bPartial = !Dirty.bFull && World && EvsWorldApplier::FindLandscape(World) != nullptr;
	return EvsApplyImpl(World, Doc, true, bPartial ? &Dirty : nullptr);
}

namespace
{
FEvsApplyResult EvsApplyImpl(UWorld* World, const FEvsWorldDoc& Doc, bool bWriteLandscape, const FEvsDirtyArea* Dirty)
{
	using namespace EvsWorldApplier;
	FEvsApplyResult Result;
	if (!World)
	{
		Result.Error = TEXT("書き込む先のレベルがありません");
		return Result;
	}
	const double ApplyStart = FPlatformTime::Seconds();
	const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
	Result.PlanHash = EvsWorldGen::PlanHash(Plan);
	// 基本地形の計算（分類があれば分類の高さ、なければ山地の楕円）。分類つきは表を作るので、1回だけ作って使い回す。
	const FEvsTerrainSampler BaseSampler = Doc.MakeTerrainSampler();
	const FEvsGenTerrain Terrain(BaseSampler, Plan);	// 最終の高さ：基本地形 → 川 → 町のならし → 街道（G7）

	Result.PlanSeconds = FPlatformTime::Seconds() - ApplyStart;

	// 0. レベルの世界情報へ分類を渡す（ゲームの中の地面の高さに使う）。分類が無い世界では、あれば分類を空にする。
	ApplyWorldInfo(World, Doc, Plan, Terrain);

	// 1. 高さ。
	if (bWriteLandscape)
	{
		const double Spacing = Doc.World.GridSpacingM;
		if (Spacing <= 0.0)
		{
			Result.Error = FString::Printf(TEXT("gridSpacingM が正ではありません: %g"), Spacing);
			return Result;
		}
		const int32 Quads = FMath::RoundToInt32(Doc.World.SizeM / Spacing);	// 一辺の升の数
		if (Doc.World.SizeM <= 0 || Quads <= 0 || !FMath::IsNearlyEqual(Quads * Spacing, static_cast<double>(Doc.World.SizeM), 1.0e-6) || Quads % ComponentSizeQuads != 0)
		{
			Result.Error = FString::Printf(TEXT("世界の大きさ %dm を間隔 %gm で割った升の数が %d の倍数でないため、Landscape を作れません"), Doc.World.SizeM, Spacing, ComponentSizeQuads);
			return Result;
		}
		const int32 SizeVerts = Quads + 1;	// 頂点の間隔は gridSpacingM
		const FVector Location = LandscapeLocationCm(Doc);
		const FVector Scale = LandscapeScale(Spacing);
		ALandscape* Landscape = FindLandscape(World);
		if (Landscape && (!Landscape->GetActorLocation().Equals(Location, 1.0) || !Landscape->GetActorScale3D().Equals(Scale, 0.01) || !Landscape->GetLandscapeInfo()))
		{
			// 世界の大きさか頂点の間隔が変わった：作り直す。
			World->EditorDestroyActor(Landscape, false);
			Landscape = nullptr;
		}
		if (!Landscape)
		{
			Landscape = CreateLandscape(World, Doc, SizeVerts, Scale);
		}
		ULandscapeInfo* Info = Landscape ? Landscape->GetLandscapeInfo() : nullptr;
		if (!Info)
		{
			Result.Error = TEXT("Landscape を作れませんでした");
			return Result;
		}
		int32 LayerIndex = Landscape->GetLayerIndex(FName(GeneratedLayerName));
		if (LayerIndex == INDEX_NONE)
		{
			LayerIndex = Landscape->CreateLayer(FName(GeneratedLayerName));
		}
		const FLandscapeLayer* Layer = Landscape->GetLayerConst(LayerIndex);
		if (!Layer || !Layer->EditLayer)
		{
			Result.Error = TEXT("生成用のレイヤー EVS_Generated を作れませんでした");
			return Result;
		}
		const FGuid LayerGuid = Layer->EditLayer->GetGuid();

		const double Start = FPlatformTime::Seconds();
		// 書く範囲：全部なら Landscape 全体、増分なら汚れ範囲の矩形ごと（頂点の番号へ直し、1 頂点ぶん広げる）。
		TArray<FIntRect> Regions;
		if (Dirty)
		{
			Regions = EvsApplyRegions::DirtyVertexRegions(*Dirty, Location, Scale, SizeVerts);
		}
		else
		{
			Regions.Add(FIntRect(0, 0, SizeVerts - 1, SizeVerts - 1));
		}
		for (const FIntRect& Region : Regions)
		{
			const int32 W = Region.Max.X - Region.Min.X + 1;
			const int32 H = Region.Max.Y - Region.Min.Y + 1;
			TArray<uint16> Values;
			Values.SetNumUninitialized(W * H);
			ParallelFor(H, [&](int32 J)
			{
				for (int32 I = 0; I < W; ++I)
				{
					const double WorldXM = (Location.X + (Region.Min.X + I) * Scale.X) * 0.01;
					const double WorldYM = (Location.Y + (Region.Min.Y + J) * Scale.Y) * 0.01;
					Values[J * W + I] = HeightCmToValue(Terrain.HeightM(WorldXM, WorldYM) * 100.0, Location.Z, Scale.Z);
				}
			});
			FLandscapeEditDataInterface Edit(Info, LayerGuid);
			Edit.SetHeightData(Region.Min.X, Region.Min.Y, Region.Max.X, Region.Max.Y, Values.GetData(), 0, true);
			Edit.Flush();
		}
		Result.HeightSeconds = FPlatformTime::Seconds() - Start;
		const double MergeStart = FPlatformTime::Seconds();
		Landscape->ForceLayersFullUpdate();
		Result.MergeSeconds = FPlatformTime::Seconds() - MergeStart;
		// 地面の仮の色付け（見た目の確認のための仮）。分類のない世界（T1 など）は何も付けず、今までの見た目のまま。分類は編集で変わらないので、全部のときだけ。
		if (!Dirty)
		{
			EvsTerrainPaint::ApplyToLandscape(Landscape, Doc.TerrainMaskData.IsValid() ? Doc.TerrainMaskData.Get() : nullptr, static_cast<double>(Doc.World.SizeM));
		}
	}

	// 2・3. 街路・街道・建物を作り直す。
	const double ActorStart = FPlatformTime::Seconds();
	// 生成物ごとの入力ハッシュ（計画の値と、形が沿う地面の高さ。06「生成物アクター」）。増分では、同じハッシュの生成物は作り直さない。
	const TMap<FString, FString> InputHashes = EvsWorldGen::ActorInputHashes(Plan, Terrain);
	const float DoorOverrideM = CVarEvsDebugDoorWidthM.GetValueOnGameThread();
	auto InputHashOf = [&InputHashes](const FString& Id, const FString& Suffix = FString())
	{
		const FString* Found = InputHashes.Find(Id);
		return Found ? *Found + Suffix : FString();
	};
	const FString BuildingHashSuffix = DoorOverrideM > 0.f ? FString::Printf(TEXT("|door%g"), DoorOverrideM) : FString();	// 試験だけの扉の幅の上書きも、形を決める入力
	TSet<FString> Reused;	// 汚れ範囲に入っていたが、入力ハッシュが同じなので残した生成物
	auto Want = [Dirty, &Reused](const FString& Id) { return !Dirty || (Dirty->ActorIds.Contains(Id) && !Reused.Contains(Id)); };
	if (Dirty)
	{
		// 汚れ範囲の生成物のうち、入力ハッシュが変わったものだけを消す（消えた要素の分も含む）。
		// 植生のタイルなど、ハッシュを持たない生成物は、汚れ範囲に入っていれば毎回作り直す。
		TArray<AEvsGeneratedActor*> ToDestroy;
		for (TActorIterator<AEvsGeneratedActor> It(World); It; ++It)
		{
			if (!Dirty->ActorIds.Contains(It->SemanticId))
			{
				continue;
			}
			const FString* NewHash = InputHashes.Find(It->SemanticId);
			const bool bBuilding = Plan.Buildings.ContainsByPredicate([&It](const FEvsGenBuilding& B) { return B.Id == It->SemanticId; });
			if (NewHash && !It->InputHash.IsEmpty() && It->InputHash == *NewHash + (bBuilding ? BuildingHashSuffix : FString()) && !Reused.Contains(It->SemanticId))
			{
				Reused.Add(It->SemanticId);
				continue;
			}
			ToDestroy.Add(*It);
		}
		for (AEvsGeneratedActor* Actor : ToDestroy)
		{
			World->EditorDestroyActor(Actor, false);
		}
	}
	else
	{
		ClearGeneratedActors(World);
	}
	// 分類のある世界だけ、海面の高さに大きな平らな板（青い単色）を置く。見た目の確認のための仮の水面。
	if (!Dirty && Doc.TerrainMaskData.IsValid() && Doc.TerrainMaskData->Width > 0)
	{
		if (AEvsGeneratedActor* Sea = SpawnGenerated(World, TEXT("SEA"), TEXT("Sea"), Result.PlanHash, FVector(0.0, 0.0, Doc.Terrain.SeaLevelM * 100.0 - 100.0), 0.0))
		{
			const double SideM = Doc.World.SizeM + 2000.0;
			Sea->BuildSolidBox(FVector(SideM, SideM, 1.0), FLinearColor::FromSRGBColor(FColor(20, 70, 170)));	// 上面が海面、厚み 1m
			Sea->SetActorEnableCollision(false);
		}
		// 湖の水面（DEC-315）。湖の底は平地より LakeDepthM 低く、海面より高いので、海の板とは別に張る。
		if (const FEvsMaskTerrain* MaskTerrain = Terrain.GetBase().GetMaskTerrain())
		{
			if (AEvsGeneratedActor* Lake = SpawnGenerated(World, TEXT("LAKES"), TEXT("LakeSurface"), Result.PlanHash, FVector::ZeroVector, 0.0))
			{
				if (!BuildLakeWater(Lake, *MaskTerrain, *Doc.TerrainMaskData, Doc.World.SizeM, FLinearColor::FromSRGBColor(FColor(20, 70, 170))))
				{
					Lake->Destroy();
				}
				else
				{
					Lake->SetActorEnableCollision(false);
				}
			}
		}
	}
	for (const FEvsGenStrip& Strip : Plan.Streets)
	{
		if (!Want(Strip.OwnerId)) { continue; }
		if (AEvsGeneratedActor* Actor = SpawnGenerated(World, Strip.OwnerId, TEXT("Street"), InputHashOf(Strip.OwnerId), FVector::ZeroVector, 0.0))
		{
			BuildStrip(Actor, Strip, Terrain, FLinearColor(0.45f, 0.45f, 0.45f));
			++Result.Streets;
		}
	}
	for (const FEvsGenStrip& Strip : Plan.Highways)
	{
		if (!Want(Strip.OwnerId)) { continue; }
		if (AEvsGeneratedActor* Actor = SpawnGenerated(World, Strip.OwnerId, TEXT("Highway"), InputHashOf(Strip.OwnerId), FVector::ZeroVector, 0.0))
		{
			BuildStrip(Actor, Strip, Terrain, FLinearColor(0.55f, 0.42f, 0.28f), &Plan.Bridges);
			++Result.Highways;
		}
	}
	for (const FEvsGenRiver& River : Plan.Rivers)
	{
		if (River.bDry)
		{
			// 干上がった川は水面を作らない（川床は地形に掘ってある）。ただし物語で水が戻る川は、見えない・当たらない水面を置く（DEC-321）。
			const FString RefillId = River.RiverId + TEXT("/refill");
			if (River.bRefillable && Want(RefillId))
			{
				if (AEvsGeneratedActor* Water = SpawnGenerated(World, RefillId, TEXT("RiverRefill"), InputHashOf(RefillId), FVector::ZeroVector, 0.0))
				{
					BuildRiverWater(Water, River, FLinearColor::FromSRGBColor(FColor(20, 70, 170)), River.DepthM * (1.0 - EvsWorldGen::RefillWaterDepthRatio));
					Water->SetActorEnableCollision(false);
					Water->SetActorHiddenInGame(true);
				}
			}
			continue;
		}
		if (!Want(River.RiverId)) { continue; }
		if (AEvsGeneratedActor* Actor = SpawnGenerated(World, River.RiverId, TEXT("RiverSurface"), InputHashOf(River.RiverId), FVector::ZeroVector, 0.0))
		{
			BuildRiverWater(Actor, River, FLinearColor::FromSRGBColor(FColor(20, 70, 170)));
			Actor->SetActorEnableCollision(false);
			++Result.Rivers;
		}
	}
	// 橋（06「形の作り方」）：橋面の板（厚さ 0.5m。上面が橋面の高さ）・両側の欄干（高さ 1.0m・厚さ 0.3m）・両端の橋台（4m）・
	// 中央から 20m ごとの橋脚（川底まで）。DEC-151。
	for (const FEvsGenBridge& Bridge : Plan.Bridges)
	{
		if (!Want(Bridge.Id)) { continue; }
		const FVector2D Center = (Bridge.StartM + Bridge.EndM) * 0.5;
		const FVector2D Dir = (Bridge.EndM - Bridge.StartM).GetSafeNormal();
		const FVector LocationCm(Center.X * 100.0, Center.Y * 100.0, Bridge.DeckHeightM * 100.0);
		if (AEvsGeneratedActor* Actor = SpawnGenerated(World, Bridge.Id, TEXT("Bridge"), InputHashOf(Bridge.Id), LocationCm, FMath::RadiansToDegrees(FMath::Atan2(Dir.Y, Dir.X))))
		{
			auto GroundCm = [&](const FVector2D& P) { return (Terrain.HeightM(P.X, P.Y) - Bridge.DeckHeightM) * 100.0; };
			TArray<FVector2D> Piers;
			const double Inner = Bridge.LengthM * 0.5 - 4.0;	// 橋台の内側
			for (double X = 0.0; X < Inner; X += 20.0)
			{
				for (const double Side : { 1.0, -1.0 })
				{
					if (X == 0.0 && Side < 0.0)
					{
						continue;
					}
					Piers.Add(FVector2D(Side * X * 100.0, GroundCm(Center + Dir * (Side * X))));
				}
			}
			const FLinearColor BridgeColor(0.40f, 0.30f, 0.20f);
			if (Bridge.RemovableSpanM > 0.0)
			{
				// 真ん中を外せる橋（DEC-321）：両端はこの生成物、真ん中は別の生成物（SemanticId「橋ID/span」。同じ位置・向き）。
				Actor->BuildBridgePart(Bridge.LengthM, Bridge.WidthM, GroundCm(Bridge.StartM), GroundCm(Bridge.EndM), Piers, BridgeColor, Bridge.RemovableSpanM, AEvsGeneratedActor::EEvsBridgePart::Ends);
				const FString SpanId = Bridge.Id + TEXT("/span");
				if (AEvsGeneratedActor* Span = SpawnGenerated(World, SpanId, TEXT("BridgeSpan"), InputHashOf(SpanId), LocationCm, FMath::RadiansToDegrees(FMath::Atan2(Dir.Y, Dir.X))))
				{
					Span->BuildBridgePart(Bridge.LengthM, Bridge.WidthM, GroundCm(Bridge.StartM), GroundCm(Bridge.EndM), Piers, BridgeColor, Bridge.RemovableSpanM, AEvsGeneratedActor::EEvsBridgePart::Span);
				}
			}
			else
			{
				Actor->BuildBridge(Bridge.LengthM, Bridge.WidthM, GroundCm(Bridge.StartM), GroundCm(Bridge.EndM), Piers, BridgeColor);
			}
			++Result.Bridges;
		}
	}
	// 広場（G4。06「種類」の Plaza）：地面に沿った円か四角を、街路と同じく地面から 5cm 上に描く。ID は「町の ID/plaza」。DEC-151。
	for (const FEvsGenPlaza& Plaza : Plan.Plazas)
	{
		const FString Id = Plaza.TownId + TEXT("/plaza");
		if (!Want(Id)) { continue; }
		if (AEvsGeneratedActor* Actor = SpawnGenerated(World, Id, TEXT("Plaza"), InputHashOf(Id), FVector::ZeroVector, 0.0))
		{
			BuildPlaza(Actor, Plaza, Terrain, FLinearColor(0.50f, 0.48f, 0.44f));
			++Result.Plazas;
		}
	}
	// 段々の町の石垣（DEC-331）。ID は「町の ID/terrace」。
	for (const FEvsGenTownPad& Pad : Plan.Pads)
	{
		if (Pad.TerraceCount < 2) { continue; }
		const FString Id = Pad.TownId + TEXT("/terrace");
		if (!Want(Id)) { continue; }
		if (AEvsGeneratedActor* Actor = SpawnGenerated(World, Id, TEXT("TerraceWall"), InputHashOf(Id), FVector::ZeroVector, 0.0))
		{
			BuildTerraceWalls(Actor, Pad, Terrain, FLinearColor(0.26f, 0.25f, 0.24f));
		}
	}
	for (const FEvsGenBuilding& Building : Plan.Buildings)
	{
		if (!Want(Building.Id)) { continue; }
		// 建物は段（G5）の上に置く。段の無い建物は、中心の地面の高さ。
		const double BaseZ = Building.bHasPad ? Building.PadHeightM : Terrain.HeightM(Building.WorldPosM.X, Building.WorldPosM.Y);
		const FVector LocationCm(Building.WorldPosM.X * 100.0, Building.WorldPosM.Y * 100.0, BaseZ * 100.0);
		if (AEvsGeneratedActor* Actor = SpawnGenerated(World, Building.Id, TEXT("Building"), InputHashOf(Building.Id, BuildingHashSuffix), LocationCm, Building.WorldYawDeg))
		{
			FEvsBuildingShape Shape;
			if (const float Door = CVarEvsDebugDoorWidthM.GetValueOnGameThread(); Door > 0.f)
			{
				Shape.DoorWidthM = Door;	// 試験だけの調整（通行検査が狭い扉を見つけられるかの確認。DEC-139）
			}
			if (Building.Type == EEvsBuildingType::Castle)
			{
				Actor->BuildCastle(Building.SizeM, BuildingColor(Building.Type));
			}
			else if (Building.Type == EEvsBuildingType::GrandStair)
			{
				Actor->BuildGrandStair(Building.SizeM, BuildingColor(Building.Type));
			}
			else
			{
				Actor->BuildBuilding(Building.SizeM, Shape, BuildingColor(Building.Type));
			}
			++Result.Buildings;
		}
	}
	// 植生と小物：256m のタイルごとに 1 つ。置き場所は PCG（EvsPcgVegetation。利用者の決定「全部 PCG に任せる」）、見た目は MAE Beech Forest の素材。
	{
		// 増分のときは、汚れ範囲のタイルだけを作る（タイルの種はタイルの番号で決まるので、周りと矛盾しない）。
		const TSharedRef<const EvsVegetation::FRules> VegRules = MakeShared<EvsVegetation::FRules>(Doc, Plan, Terrain);
		FEvsVegetation Veg;
		FString VegError;
		bool bVegOk = true;
		if (Dirty)
		{
			for (const FIntPoint& Tile : Dirty->Tiles)
			{
				TArray<FEvsVegInstance> List;
				bVegOk = bVegOk && EvsPcgVegetation::GenerateTile(World, VegRules, Doc.World.Seed, Tile, List, VegError);
				if (List.Num() > 0)
				{
					Veg.Tiles.Add(Tile, MoveTemp(List));
				}
			}
		}
		else
		{
			bVegOk = EvsPcgVegetation::GenerateWorld(World, VegRules, Doc.World.Seed, Veg, VegError);
		}
		if (!bVegOk)
		{
			Result.Error = FString::Printf(TEXT("植生を PCG で作れませんでした：%s"), *VegError);
			Result.ActorSeconds = FPlatformTime::Seconds() - ActorStart;
			return Result;
		}
		// 山崩れの大岩（DEC-316）：山崩れごとに 1 つの生成物。見た目と当たりは小物の岩と同じで、大きさだけ違う。
		for (const FEvsLandslideDef& Landslide : Doc.Sketch.Landslides)
		{
			if (!Want(Landslide.Id) || Landslide.Boulders <= 0) { continue; }
			if (AEvsGeneratedActor* Actor = SpawnGenerated(World, Landslide.Id, TEXT("LandslideBoulders"), InputHashOf(Landslide.Id), FVector::ZeroVector, 0.0))
			{
				Actor->BuildVegetation(EvsPcgVegetation::MakeLayers(EvsVegetation::LandslideBoulders(Landslide, Doc.World.Seed), [&Terrain](const FVector2D& P) { return Terrain.HeightM(P.X, P.Y); }));
			}
		}
		// 倒木・大岩の列（DEC-317）：列ごとに 1 つの生成物。当たりは小物の岩・倒木と同じ（遊びの中の通れなさは地面の問い合わせが受け持つ）。
		for (const FEvsBarrierDef& Barrier : Doc.Sketch.Barriers)
		{
			if (!Want(Barrier.Id)) { continue; }
			if (AEvsGeneratedActor* Actor = SpawnGenerated(World, Barrier.Id, TEXT("Barrier"), InputHashOf(Barrier.Id), FVector::ZeroVector, 0.0))
			{
				Actor->BuildVegetation(EvsPcgVegetation::MakeLayers(EvsVegetation::BarrierPieces(Barrier, Doc.World.Seed), [&Terrain](const FVector2D& P) { return Terrain.HeightM(P.X, P.Y); }));
			}
		}
		TArray<FIntPoint> TileKeys;
		Veg.Tiles.GetKeys(TileKeys);
		TileKeys.Sort([](const FIntPoint& A, const FIntPoint& B) { return A.X != B.X ? A.X < B.X : A.Y < B.Y; });
		for (const FIntPoint& Key : TileKeys)
		{
			const TArray<FEvsVegInstance>& List = Veg.Tiles.FindChecked(Key);
			const FString TileId = FString::Printf(TEXT("VEG_%d_%d"), Key.X, Key.Y);
			if (AEvsGeneratedActor* Actor = SpawnGenerated(World, TileId, TEXT("VegetationTile"), Result.PlanHash, FVector::ZeroVector, 0.0))
			{
				Actor->BuildVegetation(EvsPcgVegetation::MakeLayers(List, [&Terrain](const FVector2D& P) { return Terrain.HeightM(P.X, P.Y); }));
				++Result.VegetationTiles;
				Result.VegetationInstances += List.Num();
			}
		}
	}
	for (const TPair<FString, int32>& Pair : Plan.Unplaced)
	{
		Result.Unplaced += Pair.Value;
	}
	Result.ActorSeconds = FPlatformTime::Seconds() - ActorStart;
	Result.bOk = true;
	// 5. ナビの範囲を置き直す（06「ナビメッシュ」）。高さを書いたときだけ（生成物だけの短い反映では、地面が無いので置かない）。
	if (bWriteLandscape)
	{
		EvsWorldApplier::UpdateNavBounds(World, Doc);
	}
	// 反映済みの計画ハッシュを記録する（06「反映の順序」6）。
	for (TActorIterator<AEvsWorldInfo> It(World); It; ++It)
	{
		It->AppliedPlanHash = Result.PlanHash;
		break;
	}
	Result.TotalSeconds = FPlatformTime::Seconds() - ApplyStart;
	UE_LOG(LogEvsEditor, Display, TEXT("反映%s：街路 %d・街道 %d・川 %d・橋 %d・建物 %d（置けなかった建物 %d）、計画 %s。高さ %.2f 秒・合成 %.2f 秒・生成物 %.2f 秒"),
		Dirty ? TEXT("（増分）") : TEXT(""), Result.Streets, Result.Highways, Result.Rivers, Result.Bridges, Result.Buildings, Result.Unplaced, *Result.PlanHash, Result.HeightSeconds, Result.MergeSeconds, Result.ActorSeconds);
	return Result;
}
}	// namespace

int32 EvsWorldApplier::WriteGroundGrid(UWorld* World, const FEvsWorldDoc& Doc)
{
	AEvsWorldInfo* Info = nullptr;
	for (TActorIterator<AEvsWorldInfo> It(World); It; ++It)
	{
		Info = *It;
		break;
	}
	if (!Info)
	{
		return 0;
	}
	const double Start = FPlatformTime::Seconds();
	const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
	const FEvsTerrainSampler Base = Doc.MakeTerrainSampler();
	const FEvsGenTerrain Terrain(Base, Plan);
	const double Cell = 4.0;
	const double Half = Doc.World.SizeM * 0.5;
	const int32 N = FMath::FloorToInt32(Doc.World.SizeM / Cell) + 1;
	Info->GroundOriginM = FVector2D(-Half, -Half);
	Info->GroundCellM = Cell;
	Info->GroundWidth = N;
	Info->GroundHeight = N;
	Info->GroundHeightsM.SetNumUninitialized(N * N);
	ParallelFor(N, [&](int32 Y)
	{
		for (int32 X = 0; X < N; ++X)
		{
			Info->GroundHeightsM[Y * N + X] = static_cast<float>(Terrain.HeightM(-Half + X * Cell, -Half + Y * Cell));
		}
	});
	// 橋の上は、橋面の高さ（人は橋の上を歩く）。
	for (const FEvsGenBridge& Bridge : Plan.Bridges)
	{
		const FVector2D AB = Bridge.EndM - Bridge.StartM;
		const double Len = AB.Size();
		if (Len <= 0.0)
		{
			continue;
		}
		const FVector2D Dir = AB / Len;
		const FVector2D Side(-Dir.Y, Dir.X);
		const double HalfW = Bridge.WidthM * 0.5 + 0.5;
		const FBox2D Box(TArray<FVector2D>{ Bridge.StartM + Side * HalfW, Bridge.StartM - Side * HalfW, Bridge.EndM + Side * HalfW, Bridge.EndM - Side * HalfW });
		for (int32 Y = FMath::Max(0, FMath::FloorToInt32((Box.Min.Y + Half) / Cell)); Y <= FMath::Min(N - 1, FMath::CeilToInt32((Box.Max.Y + Half) / Cell)); ++Y)
		{
			for (int32 X = FMath::Max(0, FMath::FloorToInt32((Box.Min.X + Half) / Cell)); X <= FMath::Min(N - 1, FMath::CeilToInt32((Box.Max.X + Half) / Cell)); ++X)
			{
				const FVector2D P(-Half + X * Cell, -Half + Y * Cell);
				const double T = FVector2D::DotProduct(P - Bridge.StartM, Dir);
				if (T >= 0.0 && T <= Len && FMath::Abs(FVector2D::DotProduct(P - Bridge.StartM, Side)) <= HalfW)
				{
					Info->GroundHeightsM[Y * N + X] = static_cast<float>(Bridge.DeckHeightM);
				}
			}
		}
	}
	// 城の石段・床・脇の坂（DEC-318）：人は城の中の床の上を歩く（王と書記が城の中に立つ。仲間も床に埋まらない）。
	// 本体（正面から StairLengthM より奥。幅 KeepHalfWidthM の内側）は床の高さ、石段は段ごとの高さ、石段の脇は地面のまま。
	// 脇の坂（正面に向かって右。本体の側面の外、幅 RampWidthM）は、正面の縁から RampSlopeLengthM かけて床の高さまで滑らかに上り、
	// 上りきった先は荷入れ口の前の平らな踊り場（床の高さ）。坂の外は地面のまま。
	for (const FEvsGenBuilding& Building : Plan.Buildings)
	{
		if (Building.Type != EEvsBuildingType::Castle)
		{
			continue;
		}
		const double BaseZ = Building.bHasPad ? Building.PadHeightM : Terrain.HeightM(Building.WorldPosM.X, Building.WorldPosM.Y);
		const double Yaw = FMath::DegreesToRadians(Building.WorldYawDeg);
		const FVector2D Front(FMath::Cos(Yaw), FMath::Sin(Yaw));
		const FVector2D Side(-Front.Y, Front.X);
		const double HX = Building.SizeM.X * 0.5;
		const double HY = Building.SizeM.Y * 0.5;
		const double KeepFront = HX - EvsCastle::StairLengthM;
		const double LandingEnd = HX - EvsCastle::CargoGateFromFrontM - EvsCastle::RampLandingBackM;
		const double Reach = FMath::Sqrt(HX * HX + HY * HY);
		for (int32 Y = FMath::Max(0, FMath::FloorToInt32((Building.WorldPosM.Y - Reach + Half) / Cell)); Y <= FMath::Min(N - 1, FMath::CeilToInt32((Building.WorldPosM.Y + Reach + Half) / Cell)); ++Y)
		{
			for (int32 X = FMath::Max(0, FMath::FloorToInt32((Building.WorldPosM.X - Reach + Half) / Cell)); X <= FMath::Min(N - 1, FMath::CeilToInt32((Building.WorldPosM.X + Reach + Half) / Cell)); ++X)
			{
				const FVector2D P = FVector2D(-Half + X * Cell, -Half + Y * Cell) - Building.WorldPosM;
				const double T = FVector2D::DotProduct(P, Front);
				const double SignedS = FVector2D::DotProduct(P, Side);
				const double S = FMath::Abs(SignedS);
				if (T < -HX || T > HX || S > HY)
				{
					continue;
				}
				if (S <= EvsCastle::KeepHalfWidthM && T <= KeepFront)
				{
					Info->GroundHeightsM[Y * N + X] = static_cast<float>(BaseZ + EvsCastle::PodiumM);
				}
				else if (S <= EvsCastle::StairHalfWidthM && T > KeepFront)
				{
					const int32 Step = FMath::Clamp(FMath::CeilToInt32(HX - T), 1, EvsCastle::StairSteps);
					Info->GroundHeightsM[Y * N + X] = static_cast<float>(BaseZ + Step * EvsCastle::StepRiseM);
				}
				else if (SignedS > EvsCastle::KeepHalfWidthM && T >= LandingEnd)
				{
					Info->GroundHeightsM[Y * N + X] = static_cast<float>(BaseZ + EvsCastle::RampHeightM(HX - T));
				}
			}
		}
	}
	// 大階段の踊り場・石段・荷車坂（DEC-324）：高さは EvsGrandStair::SurfaceHeightM（試験と共有）。城の表の後に書く（重なる所は無い）。
	for (const FEvsGenBuilding& Building : Plan.Buildings)
	{
		if (Building.Type != EEvsBuildingType::GrandStair)
		{
			continue;
		}
		const double BaseZ = Building.bHasPad ? Building.PadHeightM : Terrain.HeightM(Building.WorldPosM.X, Building.WorldPosM.Y);
		const double Yaw = FMath::DegreesToRadians(Building.WorldYawDeg);
		const FVector2D Front(FMath::Cos(Yaw), FMath::Sin(Yaw));
		const FVector2D Side(-Front.Y, Front.X);
		const double Reach = FMath::Sqrt(FMath::Square(Building.SizeM.X * 0.5) + FMath::Square(Building.SizeM.Y * 0.5));
		for (int32 Y = FMath::Max(0, FMath::FloorToInt32((Building.WorldPosM.Y - Reach + Half) / Cell)); Y <= FMath::Min(N - 1, FMath::CeilToInt32((Building.WorldPosM.Y + Reach + Half) / Cell)); ++Y)
		{
			for (int32 X = FMath::Max(0, FMath::FloorToInt32((Building.WorldPosM.X - Reach + Half) / Cell)); X <= FMath::Min(N - 1, FMath::CeilToInt32((Building.WorldPosM.X + Reach + Half) / Cell)); ++X)
			{
				const FVector2D P = FVector2D(-Half + X * Cell, -Half + Y * Cell) - Building.WorldPosM;
				double SurfaceM = 0.0;
				if (EvsGrandStair::SurfaceHeightM(FVector2D::DotProduct(P, Front), FVector2D::DotProduct(P, Side), SurfaceM))
				{
					Info->GroundHeightsM[Y * N + X] = static_cast<float>(BaseZ + SurfaceM);
				}
			}
		}
	}
	Info->RegisterWithGroundSubsystem();
	UE_LOG(LogEvsEditor, Display, TEXT("歩く面の高さの表を書きました：%d × %d 点（%.1fm 升目）、%.1f 秒"), N, N, Cell, FPlatformTime::Seconds() - Start);
	return N * N;
}

void EvsWorldApplier::SetAppliedRevision(UWorld* World, int32 Revision)
{
	if (World)
	{
		for (TActorIterator<AEvsWorldInfo> It(World); It; ++It)
		{
			It->AppliedRevision = Revision;
		}
	}
}

int32 EvsWorldApplier::AppliedRevision(UWorld* World)
{
	if (World)
	{
		for (TActorIterator<AEvsWorldInfo> It(World); It; ++It)
		{
			return It->AppliedRevision;
		}
	}
	return 0;
}

FString EvsWorldApplier::AppliedPlanHash(UWorld* World)
{
	if (World)
	{
		for (TActorIterator<AEvsWorldInfo> It(World); It; ++It)
		{
			return It->AppliedPlanHash;
		}
	}
	return FString();
}

TArray<FEvsCheckIssue> EvsWorldApplier::CheckApplied(UWorld* World, const FEvsWorldDoc& Doc, const FEvsDirtyArea* Dirty)
{
	TArray<FEvsCheckIssue> Out;
	if (!World)
	{
		return Out;
	}
	auto Add = [&Out](const TCHAR* Check, const FString& Target, const FString& Message, const FVector2D* At)
	{
		FEvsCheckIssue Issue;
		Issue.CheckId = Check;
		Issue.Severity = EEvsCheckSeverity::Error;
		Issue.TargetId = Target;
		Issue.Message = Message;
		if (At)
		{
			Issue.bHasLocation = true;
			Issue.LocationM = *At;
		}
		Out.Add(Issue);
	};
	const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
	const FEvsTerrainSampler BaseSampler = Doc.MakeTerrainSampler();
	const FEvsGenTerrain Terrain(BaseSampler, Plan);

	// CHK-U2：生成物と計画が 1 対 1。持ち主のいない生成物がない。
	TMap<FString, int32> Expected;	// SemanticId → 数（1）
	for (const FEvsGenStrip& S : Plan.Streets) { Expected.Add(S.OwnerId, 0); }
	for (const FEvsGenStrip& S : Plan.Highways) { Expected.Add(S.OwnerId, 0); }
	for (const FEvsGenRiver& R : Plan.Rivers)
	{
		if (!R.bDry) { Expected.Add(R.RiverId, 0); }	// 干上がった川は水面の生成物が無い
		else if (R.bRefillable) { Expected.Add(R.RiverId + TEXT("/refill"), 0); }	// ただし水が戻る川は、見えない水面の生成物がある（DEC-321）
	}
	for (const FEvsGenBridge& B : Plan.Bridges)
	{
		Expected.Add(B.Id, 0);
		if (B.RemovableSpanM > 0.0) { Expected.Add(B.Id + TEXT("/span"), 0); }	// 外せる真ん中は別の生成物（DEC-321）
	}
	for (const FEvsGenPlaza& P : Plan.Plazas) { Expected.Add(P.TownId + TEXT("/plaza"), 0); }
	for (const FEvsGenTownPad& P : Plan.Pads) { if (P.TerraceCount >= 2) { Expected.Add(P.TownId + TEXT("/terrace"), 0); } }	// 段々の町の石垣（DEC-331）
	for (const FEvsGenBuilding& B : Plan.Buildings) { Expected.Add(B.Id, 0); }
	for (const FEvsLandslideDef& L : Doc.Sketch.Landslides) { if (L.Boulders > 0) { Expected.Add(L.Id, 0); } }	// 小山の大岩（DEC-316）。大岩 0 の小山（高台）は生成物が無い
	for (const FEvsBarrierDef& B : Doc.Sketch.Barriers) { Expected.Add(B.Id, 0); }		// 倒木・大岩の列（DEC-317）
	TArray<FString> Orphans;
	TMap<FString, int32> VegCounts;
	FEvsVegetation PlacedVeg;
	for (TActorIterator<AEvsGeneratedActor> It(World); It; ++It)
	{
		if (It->SemanticId == TEXT("SEA") || It->SemanticId == TEXT("LAKES"))
		{
			continue;	// 仮の水面（海と湖。計画の要素ではない）
		}
		if (It->SemanticId.StartsWith(TEXT("VEG_")))
		{
			// 植生のタイルの持ち主は、世界の中の 256m のタイル（置き場所は PCG が決めるので、計画からは数を求めない）。1 つのタイルに 1 つまで。
			FIntPoint Tile;
			TArray<FString> Parts;
			It->SemanticId.RightChop(4).ParseIntoArray(Parts, TEXT("_"));
			const double Half = Doc.World.SizeM * 0.5;
			const int32 TileMin = FMath::FloorToInt32(-Half / EvsVegetation::TileM);
			const int32 TileMax = FMath::FloorToInt32(Half / EvsVegetation::TileM);
			const bool bParsed = Parts.Num() == 2 && Parts[0].IsNumeric() && Parts[1].IsNumeric();
			Tile = bParsed ? FIntPoint(FCString::Atoi(*Parts[0]), FCString::Atoi(*Parts[1])) : FIntPoint::ZeroValue;
			if (!bParsed || Tile.X < TileMin || Tile.X > TileMax || Tile.Y < TileMin || Tile.Y > TileMax)
			{
				Orphans.Add(It->SemanticId);
			}
			else if (++VegCounts.FindOrAdd(It->SemanticId) == 2)
			{
				Add(TEXT("CHK-U2"), It->SemanticId, FString::Printf(TEXT("植生のタイル %s の生成物が 2 個以上あります（1 個のはず）"), *It->SemanticId), nullptr);
			}
			// CHK-11 植生の干渉：置かれた植生を読み、立たない範囲に 1 本も無いかを確かめる。種類は層の名前（Veg_<種類>_<素材>）から。
			TArray<FEvsVegInstance>& List = PlacedVeg.Tiles.FindOrAdd(Tile);
			It->ForEachComponent<UInstancedStaticMeshComponent>(false, [&List](UInstancedStaticMeshComponent* Component)
			{
				TArray<FString> NameParts;
				Component->GetName().ParseIntoArray(NameParts, TEXT("_"));
				const uint8 Kind = NameParts.Num() >= 2 && NameParts[0] == TEXT("Veg") ? static_cast<uint8>(FCString::Atoi(*NameParts[1])) : 0;
				for (int32 Index = 0; Index < Component->GetInstanceCount(); ++Index)
				{
					FTransform T;
					Component->GetInstanceTransform(Index, T, /*bWorldSpace=*/true);
					FEvsVegInstance V;
					V.PosM = FVector2D(T.GetLocation().X * 0.01, T.GetLocation().Y * 0.01);
					V.Kind = Kind;
					List.Add(V);
				}
			});
			continue;
		}
		if (int32* Count = Expected.Find(It->SemanticId))
		{
			++*Count;
		}
		else
		{
			Orphans.Add(It->SemanticId);
		}
	}
	for (const FString& Message : EvsVegetation::FindViolations(Doc, Plan, Terrain, PlacedVeg))
	{
		Add(TEXT("CHK-11"), TEXT("VEG"), Message, nullptr);
	}
	Orphans.Sort();
	for (const FString& Id : Orphans)
	{
		Add(TEXT("CHK-U2"), Id, FString::Printf(TEXT("生成物 %s に、計画の持ち主がいません"), *Id), nullptr);
	}
	TArray<FString> Keys;
	Expected.GetKeys(Keys);
	Keys.Sort();
	for (const FString& Id : Keys)
	{
		const int32 Count = Expected.FindChecked(Id);
		if (Count != 1)
		{
			Add(TEXT("CHK-U2"), Id, FString::Printf(TEXT("計画の要素 %s の生成物が %d 個あります（1 個のはず）"), *Id, Count), nullptr);
		}
	}

	// CHK-U3：Landscape の高さと生成コアの高さの差が 0.05m 以下（32m 格子、最大 400 点）。
	if (ALandscape* Landscape = FindLandscape(World))
	{
		TArray<FVector2D> Points;
		// 標本は Landscape の頂点の上に取る（頂点の間は三角形で補間されるので、頂点で比べる）。世界の端から 16m 内側から 32m ごと。
		const double Half = Doc.World.SizeM * 0.5;
		auto Inside = [Dirty](const FVector2D& P) { return !Dirty || Dirty->bFull || EvsWorldDirty::Contains(*Dirty, P); };
		for (double X = -Half + 16.0; X < Half; X += 32.0)
		{
			for (double Y = -Half + 16.0; Y < Half; Y += 32.0)
			{
				if (Inside(FVector2D(X, Y)))
				{
					Points.Add(FVector2D(X, Y));
				}
			}
		}
		const int32 Stride = FMath::Max(1, FMath::DivideAndRoundUp(Points.Num(), 400));
		double Worst = 0.0;
		FVector2D WorstAt = FVector2D::ZeroVector;
		for (int32 I = 0; I < Points.Num(); I += Stride)
		{
			const FVector2D& P = Points[I];
			const TOptional<float> Height = Landscape->GetHeightAtLocation(FVector(P.X * 100.0, P.Y * 100.0, 500000.0), EHeightfieldSource::Editor);
			if (!Height.IsSet())
			{
				continue;
			}
			const double Diff = FMath::Abs(Height.GetValue() * 0.01 - Terrain.HeightM(P.X, P.Y));
			if (Diff > Worst)
			{
				Worst = Diff;
				WorstAt = P;
			}
		}
		if (Worst > 0.05)
		{
			Add(TEXT("CHK-U3"), Doc.World.WorldId, FString::Printf(TEXT("Landscape の高さが生成コアの高さと %.3fm ずれています（上限 0.05m）"), Worst), &WorstAt);
		}
		// CHK-10：増分の境界の連続（04「検査の一覧」）。書き直した範囲の縁の頂点（内）と、そのすぐ外の残した頂点（外）を組にし、
		// 高さの差が生成コアの高さの差と 0.02m 以内で合うかを見る。汚れ範囲が狭すぎて、外に古い高さが残ると誤りになる。
		// 縁に沿って 32m ごと、全体で最大 400 組。外の頂点がほかの書き直した範囲に入るときは数えない。
		const double Spacing = Doc.World.GridSpacingM;
		const int32 Quads = Spacing > 0.0 ? FMath::RoundToInt32(Doc.World.SizeM / Spacing) : 0;
		if (Dirty && !Dirty->bFull && Quads > 0)
		{
			const int32 SizeVerts = Quads + 1;
			const FVector Location = LandscapeLocationCm(Doc);
			const FVector Scale = LandscapeScale(Spacing);
			const TArray<FIntRect> Regions = EvsApplyRegions::DirtyVertexRegions(*Dirty, Location, Scale, SizeVerts);
			auto Written = [&Regions](const FIntPoint& V) { return Regions.ContainsByPredicate([&V](const FIntRect& R) { return V.X >= R.Min.X && V.X <= R.Max.X && V.Y >= R.Min.Y && V.Y <= R.Max.Y; }); };
			const int32 Step = FMath::Max(1, FMath::RoundToInt32(32.0 / Spacing));
			TArray<TPair<FIntPoint, FIntPoint>> Pairs;	// 内, 外
			for (const FIntRect& R : Regions)
			{
				for (int32 Y = R.Min.Y; Y <= R.Max.Y; Y += Step)
				{
					Pairs.Add({ FIntPoint(R.Min.X, Y), FIntPoint(R.Min.X - 1, Y) });
					Pairs.Add({ FIntPoint(R.Max.X, Y), FIntPoint(R.Max.X + 1, Y) });
				}
				for (int32 X = R.Min.X; X <= R.Max.X; X += Step)
				{
					Pairs.Add({ FIntPoint(X, R.Min.Y), FIntPoint(X, R.Min.Y - 1) });
					Pairs.Add({ FIntPoint(X, R.Max.Y), FIntPoint(X, R.Max.Y + 1) });
				}
			}
			Pairs.RemoveAll([&](const TPair<FIntPoint, FIntPoint>& P)
			{
				return P.Value.X < 0 || P.Value.Y < 0 || P.Value.X >= SizeVerts || P.Value.Y >= SizeVerts || Written(P.Value);
			});
			const int32 PairStride = FMath::Max(1, FMath::DivideAndRoundUp(Pairs.Num(), 400));
			auto VertexM = [&](const FIntPoint& V) { return FVector2D((Location.X + V.X * Scale.X) * 0.01, (Location.Y + V.Y * Scale.Y) * 0.01); };
			auto LandscapeM = [Landscape](const FVector2D& P) { return Landscape->GetHeightAtLocation(FVector(P.X * 100.0, P.Y * 100.0, 500000.0), EHeightfieldSource::Editor); };
			double WorstSeam = 0.0;
			FVector2D WorstSeamAt = FVector2D::ZeroVector;
			int32 Checked = 0;
			for (int32 I = 0; I < Pairs.Num(); I += PairStride)
			{
				const FVector2D In = VertexM(Pairs[I].Key);
				const FVector2D OutP = VertexM(Pairs[I].Value);
				const TOptional<float> HIn = LandscapeM(In);
				const TOptional<float> HOut = LandscapeM(OutP);
				if (!HIn.IsSet() || !HOut.IsSet())
				{
					continue;
				}
				++Checked;
				const double Seam = FMath::Abs((HIn.GetValue() - HOut.GetValue()) * 0.01 - (Terrain.HeightM(In.X, In.Y) - Terrain.HeightM(OutP.X, OutP.Y)));
				if (Seam > WorstSeam)
				{
					WorstSeam = Seam;
					WorstSeamAt = OutP;
				}
			}
			UE_LOG(LogEvsEditor, Verbose, TEXT("CHK-10：境界の %d 組を調べ、最大のずれ %.4fm"), Checked, WorstSeam);
			if (WorstSeam > 0.02)
			{
				Add(TEXT("CHK-10"), Doc.World.WorldId, FString::Printf(TEXT("増分の境界で、書き直した所と残した所の高さが %.3fm ずれています（上限 0.02m）。汚れ範囲が狭すぎる見込み（全再生成で直ります）"), WorstSeam), &WorstSeamAt);
			}
		}
	}
	return Out;
}

int32 EvsWorldApplier::UpdateNavBounds(UWorld* World, const FEvsWorldDoc& Doc)
{
	if (!World)
	{
		return 0;
	}
	TArray<AVolume*> Old;
	for (TActorIterator<ANavMeshBoundsVolume> It(World); It; ++It)
	{
		if (It->Tags.Contains(GeneratedTag()))
		{
			Old.Add(*It);
		}
	}
	for (TActorIterator<ANavModifierVolume> It(World); It; ++It)
	{
		if (It->Tags.Contains(GeneratedTag()))
		{
			Old.Add(*It);
		}
	}
	for (AVolume* Volume : Old)
	{
		World->EditorDestroyActor(Volume, false);
	}
	const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
	UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	int32 Count = 0;
	auto Spawn = [World, Nav, &Count](const FString& Label, const FVector& CenterCm, const FVector& SizeCm, double YawDeg)
	{
		ANavMeshBoundsVolume* Volume = World->SpawnActor<ANavMeshBoundsVolume>(CenterCm, FRotator(0.0, YawDeg, 0.0));
		if (!Volume)
		{
			return;
		}
		UCubeBuilder* Builder = NewObject<UCubeBuilder>();
		Builder->X = SizeCm.X;
		Builder->Y = SizeCm.Y;
		Builder->Z = SizeCm.Z;
		UActorFactory::CreateBrushForVolumeActor(Volume, Builder);
		Volume->Tags.AddUnique(GeneratedTag());
		Volume->SetActorLabel(Label);
		Volume->PostEditChange();
		if (Nav)
		{
			Nav->OnNavigationBoundsUpdated(Volume);
		}
		++Count;
	};
	for (const FEvsGenTownPad& Pad : Plan.Pads)
	{
		const double Side = 2.0 * (Pad.RadiusM + 60.0);
		Spawn(FString::Printf(TEXT("EVS_NavBounds_%s"), *Pad.TownId), FVector(Pad.CenterM.X * 100.0, Pad.CenterM.Y * 100.0, Pad.HeightM * 100.0), FVector(Side * 100.0, Side * 100.0, 120.0 * 100.0), 0.0);
	}
	for (const FEvsGenStrip& Road : Plan.Highways)
	{
		// 道のり 200m ごとに区切り、区間の両端を結ぶ向きの箱を置く（幅 60m、高さ ±40m）。
		TArray<double> Along;
		Along.Add(0.0);
		for (int32 I = 1; I < Road.PointsM.Num(); ++I)
		{
			Along.Add(Along.Last() + FVector2D::Distance(Road.PointsM[I - 1], Road.PointsM[I]));
		}
		int32 Start = 0;
		int32 Part = 0;
		while (Start + 1 < Road.PointsM.Num())
		{
			int32 End = Start + 1;
			while (End + 1 < Road.PointsM.Num() && Along[End] - Along[Start] < 200.0)
			{
				++End;
			}
			const FVector2D A = Road.PointsM[Start];
			const FVector2D B = Road.PointsM[End];
			const FVector2D Mid = (A + B) * 0.5;
			const double Length = FVector2D::Distance(A, B) + 60.0;
			const double MidHeight = Road.ProfileM.IsValidIndex((Start + End) / 2) ? Road.ProfileM[(Start + End) / 2] : 0.0;
			const FVector2D D = (B - A).GetSafeNormal();
			Spawn(FString::Printf(TEXT("EVS_NavBounds_%s_%d"), *Road.OwnerId, Part++), FVector(Mid.X * 100.0, Mid.Y * 100.0, MidHeight * 100.0), FVector(Length * 100.0, 60.0 * 100.0, 80.0 * 100.0), FMath::RadiansToDegrees(FMath::Atan2(D.Y, D.X)));
			Start = End;
		}
	}
	// 川：水面より下をナビメッシュから外す（人は川を歩いて渡らず、橋を通る。DEC-139）。中心線に沿って道のり 50m ごとに、区間の向きの箱を置く。
	// 幅は川幅 + 2m、高さは区間の川底の 2m 下から水面 + 0.3m まで（橋面は水面より上なので外れない）。
	const FEvsTerrainSampler Base = Doc.MakeTerrainSampler();
	const FEvsGenTerrain Terrain(Base, Plan);
	for (const FEvsGenRiver& River : Plan.Rivers)
	{
		if (River.bDry) { continue; }	// 干上がった川床は歩ける地面（ナビメッシュから外さない）
		int32 Part = 0;
		for (const FEvsGenWaterSpan& Span : EvsWorldGen::RiverWaterSpans(River, 50.0))	// 浅瀬（DEC-468）の所には箱を置かない
		{
			double Low = TNumericLimits<double>::Max();
			double High = TNumericLimits<double>::Lowest();
			for (int32 I = Span.First; I <= Span.Last; ++I)
			{
				Low = FMath::Min(Low, Terrain.HeightM(River.PointsM[I].X, River.PointsM[I].Y));
				High = FMath::Max(High, River.SurfaceM[I]);
			}
			Low -= 2.0;
			High += 0.3;
			const FVector2D D = (Span.B - Span.A).GetSafeNormal();
			const FVector2D A = Span.A - D * Span.ExtraA;	// 曲がりの外側を取りこぼさないよう、前後へ川幅の半分ずつ長く（浅瀬の側は延ばさない）
			const FVector2D B = Span.B + D * Span.ExtraB;
			const FVector2D Mid = (A + B) * 0.5;
			const double Length = FVector2D::Distance(A, B);
			const FVector Center(Mid.X * 100.0, Mid.Y * 100.0, (Low + High) * 50.0);
			ANavModifierVolume* Volume = World->SpawnActor<ANavModifierVolume>(Center, FRotator(0.0, FMath::RadiansToDegrees(FMath::Atan2(D.Y, D.X)), 0.0));
			if (Volume)
			{
				UCubeBuilder* Builder = NewObject<UCubeBuilder>();
				Builder->X = Length * 100.0;
				Builder->Y = (River.WidthM + 2.0) * 100.0;
				Builder->Z = FMath::Max(1.0, High - Low) * 100.0;
				UActorFactory::CreateBrushForVolumeActor(Volume, Builder);
				Volume->SetAreaClass(UNavArea_Null::StaticClass());
				Volume->Tags.AddUnique(GeneratedTag());
				Volume->SetActorLabel(FString::Printf(TEXT("EVS_NavNoWater_%s_%d"), *River.RiverId, Part++));
				Volume->PostEditChange();
				if (Nav)
				{
					Nav->UpdateActorInNavOctree(*Volume);
				}
				++Count;
			}
		}
	}
	return Count;
}

TArray<FEvsCheckIssue> EvsWorldApplier::CheckNavPaths(UWorld* World, const FEvsWorldDoc& Doc, int32& OutPairs)
{
	TArray<FEvsCheckIssue> Out;
	OutPairs = 0;
	if (!World)
	{
		return Out;
	}
	const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
	const FEvsTerrainSampler Base = Doc.MakeTerrainSampler();
	const FEvsGenTerrain Terrain(Base, Plan);
	auto Ground = [&Terrain](const FVector2D& P, double Lift) { return FVector(P.X * 100.0, P.Y * 100.0, (Terrain.HeightM(P.X, P.Y) + Lift) * 100.0); };
	auto Plaza = [&Plan](const FString& TownId) -> TOptional<FVector2D>
	{
		const FEvsGenPlaza* P = Plan.Plazas.FindByPredicate([&TownId](const FEvsGenPlaza& X) { return X.TownId == TownId; });
		return P ? TOptional<FVector2D>(P->CenterM) : TOptional<FVector2D>();
	};
	auto Try = [&](const FString& Target, const FString& What, const FVector& From, const FVector& To, const FVector2D& At)
	{
		++OutPairs;
		UNavigationPath* Path = UNavigationSystemV1::FindPathToLocationSynchronously(World, From, To);
		const bool bOk = Path && Path->IsValid() && Path->PathPoints.Num() >= 2 && !Path->IsPartial();
		if (!bOk)
		{
			FEvsCheckIssue Issue;
			Issue.CheckId = TEXT("CHK-U1");
			Issue.Severity = EEvsCheckSeverity::Error;
			Issue.TargetId = Target;
			// 調べやすいよう、経路が止まった点（世界座標 m）も書く。
			const FString EndText = (Path && Path->PathPoints.Num() > 0)
				? FString::Printf(TEXT("。経路の終わり (%.1f, %.1f, %.1f)・始まり (%.1f, %.1f, %.1f)・目標 (%.1f, %.1f, %.1f)"),
					Path->PathPoints.Last().X * 0.01, Path->PathPoints.Last().Y * 0.01, Path->PathPoints.Last().Z * 0.01, From.X * 0.01, From.Y * 0.01, From.Z * 0.01, To.X * 0.01, To.Y * 0.01, To.Z * 0.01)
				: FString();
			Issue.Message = FString::Printf(TEXT("%s へのナビメッシュの経路が%s%s"), *What, (Path && Path->IsPartial()) ? TEXT("途中で切れています（部分経路）") : TEXT("見つかりません"), *EndText);
			Issue.bHasLocation = true;
			Issue.LocationM = At;
			Out.Add(Issue);
		}
	};
	// ① 接続のある町の広場どうし（CHK-09 が誤りにしていない組だけを見る。ここでは計画に街道がある接続）。
	for (const FEvsGenStrip& Road : Plan.Highways)
	{
		const FEvsConnectionDef* C = Doc.Roads.Connections.FindByPredicate([&Road](const FEvsConnectionDef& X) { return X.Id == Road.OwnerId; });
		if (!C)
		{
			continue;
		}
		const TOptional<FVector2D> A = Plaza(C->FromTown);
		const TOptional<FVector2D> B = C->HasToPoint ? TOptional<FVector2D>(C->ToPoint) : Plaza(C->ToTown);	// 点で終わる道（DEC-465）は、その点まで
		if (A.IsSet() && B.IsSet())
		{
			Try(C->Id, FString::Printf(TEXT("接続 %s（%s）"), *C->Id, C->HasToPoint ? TEXT("町の広場から道の終わりの点") : TEXT("町の広場どうし")), Ground(A.GetValue(), 1.0), Ground(B.GetValue(), 1.0), A.GetValue());
		}
	}
	// ② 各建物の扉の内側の点（扉の中心から中へ 1.5m、床の高さ）から、その町の広場へ。
	for (const FEvsGenBuilding& Building : Plan.Buildings)
	{
		const TOptional<FVector2D> P = Plaza(Building.TownId);
		if (!P.IsSet() || EvsWorldDocOps::IsWalkableStructure(Building.Type))	// 大階段には屋内が無い（DEC-324）
		{
			continue;
		}
		const double Yaw = FMath::DegreesToRadians(Building.WorldYawDeg);
		const FVector2D F(FMath::Cos(Yaw), FMath::Sin(Yaw));
		const FVector2D Inside = Building.WorldPosM + F * (Building.SizeM.X * 0.5 - 1.5);
		const double FloorZ = (Building.bHasPad ? Building.PadHeightM : Terrain.HeightM(Building.WorldPosM.X, Building.WorldPosM.Y)) + EvsWorldGen::BuildingFloorRiseM;
		Try(Building.Id, FString::Printf(TEXT("建物 %s（%s・向き %.0f 度）の屋内から町の広場"), *Building.Id, EvsWorldGen::BuildingTypeKey(Building.Type), Building.WorldYawDeg), FVector(Inside.X * 100.0, Inside.Y * 100.0, (FloorZ + 1.0) * 100.0), Ground(P.GetValue(), 1.0), Building.WorldPosM);
	}
	return Out;
}
