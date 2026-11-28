#include "EvsWorldApplier.h"
#include "EvsWorldActors.h"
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

	ALandscape* CreateLandscape(UWorld* World, const FEvsWorldDoc& Doc, int32 SizeVerts)
	{
		TArray<uint16> Heights;
		Heights.Init(32768, SizeVerts * SizeVerts);
		ALandscape* Landscape = World->SpawnActor<ALandscape>(EvsWorldApplier::LandscapeLocationCm(Doc), FRotator::ZeroRotator);
		if (!Landscape)
		{
			return nullptr;
		}
		Landscape->SetActorScale3D(EvsWorldApplier::LandscapeScale());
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

	// 帯（街路・街道）を、地面に沿った薄い板として作る。4m ごとに地面の高さを取り、+5cm 浮かせる。
	void BuildStrip(AEvsGeneratedActor* Actor, const FEvsGenStrip& Strip, const FEvsGenTerrain& Terrain, const FLinearColor& Color)
	{
		UE::Geometry::FDynamicMesh3 Mesh;
		const double Half = Strip.WidthM * 0.5;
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
				const int32 Left = Mesh.AppendVertex(FVector3d(L.X * 100.0, L.Y * 100.0, Terrain.HeightM(L.X, L.Y) * 100.0 + 5.0));
				const int32 Right = Mesh.AppendVertex(FVector3d(R.X * 100.0, R.Y * 100.0, Terrain.HeightM(R.X, R.Y) * 100.0 + 5.0));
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

FVector EvsWorldApplier::LandscapeScale()
{
	return FVector(100.0, 100.0, 200.0);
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
	const FEvsGenTerrain Terrain(Doc.MakeTerrainSettings(), Doc.Sketch.Mountains, Plan.Pads);

	// 1. 高さ。
	if (bWriteLandscape)
	{
		if (Doc.World.SizeM <= 0 || Doc.World.SizeM % ComponentSizeQuads != 0)
		{
			Result.Error = FString::Printf(TEXT("世界の大きさ %dm は %d の倍数でないため、Landscape を作れません（いまの形だけの反映の制約）"), Doc.World.SizeM, ComponentSizeQuads);
			return Result;
		}
		const int32 SizeVerts = Doc.World.SizeM + 1;	// 頂点の間隔は 1m
		const FVector Location = LandscapeLocationCm(Doc);
		const FVector Scale = LandscapeScale();
		ALandscape* Landscape = FindLandscape(World);
		if (Landscape && (!Landscape->GetActorLocation().Equals(Location, 1.0) || !Landscape->GetLandscapeInfo()))
		{
			// 世界の大きさが変わった：作り直す。
			World->EditorDestroyActor(Landscape, false);
			Landscape = nullptr;
		}
		if (!Landscape)
		{
			Landscape = CreateLandscape(World, Doc, SizeVerts);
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
	}

	// 2・3. 街路・街道・建物を作り直す。
	const double ActorStart = FPlatformTime::Seconds();
	ClearGeneratedActors(World);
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
			BuildStrip(Actor, Strip, Terrain, FLinearColor(0.55f, 0.42f, 0.28f));
			++Result.Highways;
		}
	}
	for (const FEvsGenBuilding& Building : Plan.Buildings)
	{
		const FVector LocationCm(Building.WorldPosM.X * 100.0, Building.WorldPosM.Y * 100.0, Terrain.HeightM(Building.WorldPosM.X, Building.WorldPosM.Y) * 100.0);
		if (AEvsGeneratedActor* Actor = SpawnGenerated(World, Building.Id, TEXT("Building"), Result.PlanHash, LocationCm, Building.WorldYawDeg))
		{
			Actor->BuildBuilding(Building.SizeM, FEvsBuildingShape(), BuildingColor(Building.Type));
			++Result.Buildings;
		}
	}
	for (const TPair<FString, int32>& Pair : Plan.Unplaced)
	{
		Result.Unplaced += Pair.Value;
	}
	Result.ActorSeconds = FPlatformTime::Seconds() - ActorStart;
	Result.bOk = true;
	UE_LOG(LogEvsEditor, Display, TEXT("反映：街路 %d・街道 %d・建物 %d（置けなかった建物 %d）、計画 %s。高さ %.2f 秒・合成 %.2f 秒・生成物 %.2f 秒"),
		Result.Streets, Result.Highways, Result.Buildings, Result.Unplaced, *Result.PlanHash, Result.HeightSeconds, Result.MergeSeconds, Result.ActorSeconds);
	return Result;
}
