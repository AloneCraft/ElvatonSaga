#include "EvsWorldApplier.h"
#include "EvsVegetation.h"
#include "EvsWorldActors.h"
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
	void ApplyWorldInfo(UWorld* World, const FEvsWorldDoc& Doc)
	{
		const bool bHasMask = Doc.TerrainMaskData.IsValid() && Doc.TerrainMaskData->Width > 0;
		AEvsWorldInfo* Info = nullptr;
		for (TActorIterator<AEvsWorldInfo> It(World); It; ++It)
		{
			Info = *It;
			break;
		}
		if (!Info && bHasMask)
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
		Info->TerrainSettings = Doc.MakeTerrainSettings();
		Info->Mountains = Doc.Sketch.Mountains;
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

	// 川の水面（G2 6）：中心線に沿った幅 widthM の帯。高さは各点の水面 W(s)。見た目の確認のための仮の青い単色。
	void BuildRiverWater(AEvsGeneratedActor* Actor, const FEvsGenRiver& River, const FLinearColor& Color)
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
			const double ZCm = River.SurfaceM[Index] * 100.0;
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
		EvsVisual::CommitMesh(Actor->MeshComponent, MoveTemp(Mesh), Color);
	}
}

FName EvsWorldApplier::GeneratedTag()
{
	return FName(TEXT("EvsGenerated"));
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

FEvsApplyResult EvsWorldApplier::Apply(UWorld* World, const FEvsWorldDoc& Doc, bool bWriteLandscape)
{
	FEvsApplyResult Result;
	if (!World)
	{
		Result.Error = TEXT("書き込む先のレベルがありません");
		return Result;
	}
	const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
	Result.PlanHash = EvsWorldGen::PlanHash(Plan);
	// 基本地形の計算（分類があれば分類の高さ、なければ山地の楕円）。分類つきは表を作るので、1回だけ作って使い回す。
	const FEvsTerrainSampler BaseSampler = Doc.MakeTerrainSampler();
	const FEvsGenTerrain Terrain(BaseSampler, Plan);	// 最終の高さ：基本地形 → 川 → 町のならし → 街道（G7）

	// 0. レベルの世界情報へ分類を渡す（ゲームの中の地面の高さに使う）。分類が無い世界では、あれば分類を空にする。
	ApplyWorldInfo(World, Doc);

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
		TArray<uint16> Values;
		Values.SetNumUninitialized(SizeVerts * SizeVerts);
		ParallelFor(SizeVerts, [&](int32 Y)
		{
			for (int32 X = 0; X < SizeVerts; ++X)
			{
				const double WorldXM = (Location.X + X * Scale.X) * 0.01;
				const double WorldYM = (Location.Y + Y * Scale.Y) * 0.01;
				Values[Y * SizeVerts + X] = HeightCmToValue(Terrain.HeightM(WorldXM, WorldYM) * 100.0, Location.Z, Scale.Z);
			}
		});
		{
			FLandscapeEditDataInterface Edit(Info, LayerGuid);
			Edit.SetHeightData(0, 0, SizeVerts - 1, SizeVerts - 1, Values.GetData(), 0, true);
			Edit.Flush();
		}
		Result.HeightSeconds = FPlatformTime::Seconds() - Start;
		const double MergeStart = FPlatformTime::Seconds();
		Landscape->ForceLayersFullUpdate();
		Result.MergeSeconds = FPlatformTime::Seconds() - MergeStart;
		// 地面の仮の色付け（見た目の確認のための仮）。分類のない世界（T1 など）は何も付けず、今までの見た目のまま。
		EvsTerrainPaint::ApplyToLandscape(Landscape, Doc.TerrainMaskData.IsValid() ? Doc.TerrainMaskData.Get() : nullptr, static_cast<double>(Doc.World.SizeM));
	}

	// 2・3. 街路・街道・建物を作り直す。
	const double ActorStart = FPlatformTime::Seconds();
	ClearGeneratedActors(World);
	// 分類のある世界だけ、海面の高さに大きな平らな板（青い単色）を置く。見た目の確認のための仮の水面。
	if (Doc.TerrainMaskData.IsValid() && Doc.TerrainMaskData->Width > 0)
	{
		if (AEvsGeneratedActor* Sea = SpawnGenerated(World, TEXT("SEA"), TEXT("Sea"), Result.PlanHash, FVector(0.0, 0.0, Doc.Terrain.SeaLevelM * 100.0 - 100.0), 0.0))
		{
			const double SideM = Doc.World.SizeM + 2000.0;
			Sea->BuildSolidBox(FVector(SideM, SideM, 1.0), FLinearColor::FromSRGBColor(FColor(20, 70, 170)));	// 上面が海面、厚み 1m
			Sea->SetActorEnableCollision(false);
		}
	}
	for (const FEvsGenStrip& Strip : Plan.Streets)
	{
		if (AEvsGeneratedActor* Actor = SpawnGenerated(World, Strip.OwnerId, TEXT("Street"), Result.PlanHash, FVector::ZeroVector, 0.0))
		{
			BuildStrip(Actor, Strip, Terrain, FLinearColor(0.45f, 0.45f, 0.45f));
			++Result.Streets;
		}
	}
	for (const FEvsGenStrip& Strip : Plan.Highways)
	{
		if (AEvsGeneratedActor* Actor = SpawnGenerated(World, Strip.OwnerId, TEXT("Highway"), Result.PlanHash, FVector::ZeroVector, 0.0))
		{
			BuildStrip(Actor, Strip, Terrain, FLinearColor(0.55f, 0.42f, 0.28f), &Plan.Bridges);
			++Result.Highways;
		}
	}
	for (const FEvsGenRiver& River : Plan.Rivers)
	{
		if (AEvsGeneratedActor* Actor = SpawnGenerated(World, River.RiverId, TEXT("River"), Result.PlanHash, FVector::ZeroVector, 0.0))
		{
			BuildRiverWater(Actor, River, FLinearColor::FromSRGBColor(FColor(20, 70, 170)));
			Actor->SetActorEnableCollision(false);
			++Result.Rivers;
		}
	}
	// 橋：板（厚さ 0.3m）。上面が橋面の高さ。欄干は未実装（実装仕様の橋の規則にある、両側の高さ 1.0m の欄干）。
	for (const FEvsGenBridge& Bridge : Plan.Bridges)
	{
		const FVector2D Center = (Bridge.StartM + Bridge.EndM) * 0.5;
		const FVector2D Dir = (Bridge.EndM - Bridge.StartM).GetSafeNormal();
		const FVector LocationCm(Center.X * 100.0, Center.Y * 100.0, (Bridge.DeckHeightM - 0.3) * 100.0);
		if (AEvsGeneratedActor* Actor = SpawnGenerated(World, Bridge.Id, TEXT("Bridge"), Result.PlanHash, LocationCm, FMath::RadiansToDegrees(FMath::Atan2(Dir.Y, Dir.X))))
		{
			Actor->BuildSolidBox(FVector(Bridge.LengthM, Bridge.WidthM, 0.3), FLinearColor(0.40f, 0.30f, 0.20f));
			++Result.Bridges;
		}
	}
	for (const FEvsGenBuilding& Building : Plan.Buildings)
	{
		// 建物は段（G5）の上に置く。段の無い建物は、中心の地面の高さ。
		const double BaseZ = Building.bHasPad ? Building.PadHeightM : Terrain.HeightM(Building.WorldPosM.X, Building.WorldPosM.Y);
		const FVector LocationCm(Building.WorldPosM.X * 100.0, Building.WorldPosM.Y * 100.0, BaseZ * 100.0);
		if (AEvsGeneratedActor* Actor = SpawnGenerated(World, Building.Id, TEXT("Building"), Result.PlanHash, LocationCm, Building.WorldYawDeg))
		{
			Actor->BuildBuilding(Building.SizeM, FEvsBuildingShape(), BuildingColor(Building.Type));
			++Result.Buildings;
		}
	}
	// 植生（G9）：256m のタイルごとに 1 つ。【暫定】見た目は基本形（BuildVegetation の注を参照）。
	{
		const FEvsVegetation Veg = EvsVegetation::Build(Doc, Plan, Terrain);
		TArray<FIntPoint> TileKeys;
		Veg.Tiles.GetKeys(TileKeys);
		TileKeys.Sort([](const FIntPoint& A, const FIntPoint& B) { return A.X != B.X ? A.X < B.X : A.Y < B.Y; });
		for (const FIntPoint& Key : TileKeys)
		{
			const TArray<FEvsVegInstance>& List = Veg.Tiles.FindChecked(Key);
			TArray<FTransform> Trees;
			TArray<FTransform> Shrubs;
			for (const FEvsVegInstance& V : List)
			{
				const double Z = Terrain.HeightM(V.PosM.X, V.PosM.Y);
				const FRotator Rot(0.0, V.YawDeg, 0.0);
				if (V.Kind == 0)
				{
					// 木：高さ 8m・幅 4m の円錐（基本形は 1m の大きさで、中心が原点）。
					const FVector Scale(4.0 * V.Scale, 4.0 * V.Scale, 8.0 * V.Scale);
					Trees.Add(FTransform(Rot, FVector(V.PosM.X * 100.0, V.PosM.Y * 100.0, (Z + 4.0 * V.Scale) * 100.0), Scale));
				}
				else
				{
					// 低木：直径 1.2m の球の下半分を地面に埋める。
					const FVector Scale(1.2 * V.Scale);
					Shrubs.Add(FTransform(Rot, FVector(V.PosM.X * 100.0, V.PosM.Y * 100.0, Z * 100.0), Scale));
				}
			}
			const FString TileId = FString::Printf(TEXT("VEG_%d_%d"), Key.X, Key.Y);
			if (AEvsGeneratedActor* Actor = SpawnGenerated(World, TileId, TEXT("Vegetation"), Result.PlanHash, FVector::ZeroVector, 0.0))
			{
				Actor->BuildVegetation(Trees, Shrubs);
				++Result.VegetationTiles;
				Result.VegetationInstances += Trees.Num() + Shrubs.Num();
			}
		}
	}
	for (const TPair<FString, int32>& Pair : Plan.Unplaced)
	{
		Result.Unplaced += Pair.Value;
	}
	Result.ActorSeconds = FPlatformTime::Seconds() - ActorStart;
	Result.bOk = true;
	UE_LOG(LogEvsEditor, Display, TEXT("反映：街路 %d・街道 %d・川 %d・橋 %d・建物 %d（置けなかった建物 %d）、計画 %s。高さ %.2f 秒・合成 %.2f 秒・生成物 %.2f 秒"),
		Result.Streets, Result.Highways, Result.Rivers, Result.Bridges, Result.Buildings, Result.Unplaced, *Result.PlanHash, Result.HeightSeconds, Result.MergeSeconds, Result.ActorSeconds);
	return Result;
}
