// 先行検証 V3・V5（実装計画「先行検証の項目」）。
//   V3：動的メッシュの建物が保存後も残り、ナビメッシュが扉を通るか（M1-06「形の作り方」「ナビメッシュ」）。
//   V5：長い経路（2km）がナビメッシュで途切れずに得られるか（M1-06「経路探索の上限」、DEC-061）。
// どちらも、試験の中で新しい空のマップを作って使う。試験のために保存したマップは最後に消す。
#include "Misc/AutomationTest.h"
#include "ActorFactories/ActorFactory.h"
#include "Builders/CubeBuilder.h"
#include "Components/DynamicMeshComponent.h"
#include "Editor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "NavigationPath.h"
#include "NavigationSystem.h"
#include "NavMesh/NavMeshBoundsVolume.h"
#include "NavMesh/RecastNavMesh.h"
#include "UObject/UObjectGlobals.h"
#include "EvsWorldActors.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsRiskNav
{
	const EAutomationTestFlags TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	AEvsGeneratedActor* SpawnGenerated(UWorld* World, const FString& SemanticId, const FName Kind, const FVector& LocationCm, double YawDeg)
	{
		AEvsGeneratedActor* Actor = World->SpawnActor<AEvsGeneratedActor>(LocationCm, FRotator(0.0, YawDeg, 0.0));
		if (Actor)
		{
			Actor->SemanticId = SemanticId;
			Actor->Kind = Kind;
			Actor->SetActorLabel(FString::Printf(TEXT("EVS_%s_%s"), *Kind.ToString(), *SemanticId));
		}
		return Actor;
	}

	// ナビの範囲（直方体）を置く。単位は cm。
	ANavMeshBoundsVolume* SpawnNavBounds(UWorld* World, const FVector& CenterCm, const FVector& SizeCm)
	{
		ANavMeshBoundsVolume* Volume = World->SpawnActor<ANavMeshBoundsVolume>(CenterCm, FRotator::ZeroRotator);
		if (!Volume)
		{
			return nullptr;
		}
		UCubeBuilder* Builder = NewObject<UCubeBuilder>();
		Builder->X = SizeCm.X;
		Builder->Y = SizeCm.Y;
		Builder->Z = SizeCm.Z;
		UActorFactory::CreateBrushForVolumeActor(Volume, Builder);
		Volume->PostEditChange();
		if (UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World))
		{
			Nav->OnNavigationBoundsUpdated(Volume);
		}
		return Volume;
	}

	AEvsGeneratedActor* FindBySemanticId(UWorld* World, const FString& SemanticId)
	{
		for (TActorIterator<AEvsGeneratedActor> It(World); It; ++It)
		{
			if (It->SemanticId == SemanticId)
			{
				return *It;
			}
		}
		return nullptr;
	}

	int32 TriangleCount(const AEvsGeneratedActor* Actor)
	{
		if (!Actor || !Actor->MeshComponent || !Actor->MeshComponent->GetDynamicMesh())
		{
			return -1;
		}
		return Actor->MeshComponent->GetDynamicMesh()->GetTriangleCount();
	}

	struct FPathResult
	{
		bool bFound = false;
		bool bPartial = false;
		double LengthCm = 0.0;
		double EndGapCm = 0.0;	// 経路の終点と目標の水平距離
		TArray<FVector> Points;
	};

	FPathResult FindPath(UWorld* World, const FVector& Start, const FVector& End)
	{
		FPathResult Result;
		UNavigationPath* Path = UNavigationSystemV1::FindPathToLocationSynchronously(World, Start, End);
		if (Path && Path->IsValid() && Path->PathPoints.Num() >= 2)
		{
			Result.bFound = true;
			Result.bPartial = Path->IsPartial();
			Result.LengthCm = Path->GetPathLength();
			Result.Points = Path->PathPoints;
			Result.EndGapCm = FVector::DistXY(Path->PathPoints.Last(), End);
		}
		return Result;
	}

	// 経路が、平面 X = PlaneX を |Y − CenterY| ≤ HalfWidth の範囲で横切るか（扉を通ったか）。
	bool CrossesOpening(const TArray<FVector>& Points, double PlaneX, double CenterY, double HalfWidth)
	{
		for (int32 Index = 1; Index < Points.Num(); ++Index)
		{
			const FVector& A = Points[Index - 1];
			const FVector& B = Points[Index];
			if ((A.X - PlaneX) * (B.X - PlaneX) > 0.0 || FMath::IsNearlyEqual(A.X, B.X))
			{
				continue;
			}
			const double T = (PlaneX - A.X) / (B.X - A.X);
			const double Y = A.Y + (B.Y - A.Y) * T;
			if (FMath::Abs(Y - CenterY) <= HalfWidth)
			{
				return true;
			}
		}
		return false;
	}

	void SaveReport(const FString& FileName, const FString& Json)
	{
		FFileHelper::SaveStringToFile(Json, *(FPaths::ProjectDir() / TEXT("Work") / TEXT("Risk") / FileName), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	}
}

namespace EvsRiskNav
{
	// エディターのワールドでは、マップを作ったり開いたりした直後に、ナビの組み立てに「読み込み待ち」の鍵（AsyncLoadLock）がかかる。
	// 16 フレーム以上かつ 2 秒以上たち、組み立て中の素材がなくなると、エンジンが自分で外す。外れるまでフレームを進めて待つ。
	// 正式な反映処理（FEvsApplier）でも、マップを開いた直後にナビを組み立てるときは同じ待ちが要る。
	void AddWaitForNavUnlock(FAutomationTestBase* Test, TFunction<UWorld*()> GetWorld, TSharedRef<bool> bFailed, TSharedRef<double> OutWaitSeconds, double TimeoutSeconds = 60.0)
	{
		TSharedRef<double> StartTime = MakeShared<double>(0.0);
		Test->AddCommand(new FFunctionLatentCommand([Test, GetWorld, bFailed, OutWaitSeconds, StartTime, TimeoutSeconds]() -> bool
		{
			if (*bFailed)
			{
				return true;
			}
			const double Now = FPlatformTime::Seconds();
			if (*StartTime == 0.0)
			{
				*StartTime = Now;
			}
			UWorld* World = GetWorld();
			const UNavigationSystemV1* Nav = World ? FNavigationSystem::GetCurrent<UNavigationSystemV1>(World) : nullptr;
			// Build() は「エディターでは自動更新しない」鍵（NoUpdateInEditor）を無視するので、それ以外の鍵を見る。
			const uint8 BlockingFlags = static_cast<uint8>(~ENavigationBuildLock::NoUpdateInEditor);
			if (Nav && !Nav->IsNavigationBuildingLocked(BlockingFlags))
			{
				*OutWaitSeconds = Now - *StartTime;
				return true;
			}
			if (Now - *StartTime > TimeoutSeconds)
			{
				Test->AddError(FString::Printf(TEXT("ナビの組み立ての鍵が %.0f 秒たっても外れない"), TimeoutSeconds));
				*bFailed = true;
				return true;
			}
			return false;
		}));
	}

	// 空のマップを作ったり開いたりした直後、まだナビメッシュがないうちに、エンジンが群衆の移動の管理（UCrowdManager）を作ろうとして出す警告。
	// この作品の人物の移動は自作の Processor で行い、この管理は使わない（決定記録 DEC-071）。回数はちょうどの数で指定し、増減したら気づけるようにする。
	void ExpectCrowdManagerWarning(FAutomationTestBase* Test, int32 Occurrences)
	{
		Test->AddExpectedMessage(TEXT("Unable to find RecastNavMesh instance while trying to create UCrowdManager instance"), ELogVerbosity::Warning,
			EAutomationExpectedMessageFlags::Contains, Occurrences, false);
	}

	struct FV3State
	{
		FString PackagePath = TEXT("/Game/EvsTests/V3_Building");
		FString MapFile;
		FVector HouseSizeM = FVector(7.0, 8.0, 4.0);	// 民家（奥行, 幅, 高さ）
		FEvsBuildingShape Shape;
		FEvsBuildingShape NarrowShape;
		FVector HouseA = FVector(0.0, 0.0, 0.0);
		FVector HouseB = FVector(0.0, 2500.0, 0.0);
		TWeakObjectPtr<UWorld> World;
		TWeakObjectPtr<UWorld> Loaded;
		int32 TrianglesA = 0;
		double BuildSeconds = 0.0;
		FPathResult PathA;
		FPathResult PathB;
		bool bThroughDoorA = false;
		bool bReachedB = false;

		double FloorZ() const { return Shape.FloorHeightM * 100.0; }
		double FrontPlaneX() const { return HouseA.X + HouseSizeM.X * 50.0; }
		FVector StartA() const { return FVector(HouseA.X - 1000.0, HouseA.Y, 50.0); }
		FVector GoalA() const
		{
			const FVector2D Inside = FEvsBuildingShape::EntranceInsideLocalM(HouseSizeM) * 100.0;
			return FVector(HouseA.X + Inside.X, HouseA.Y + Inside.Y, FloorZ() + 50.0);
		}
		FVector GoalB() const
		{
			const FVector2D Inside = FEvsBuildingShape::EntranceInsideLocalM(HouseSizeM) * 100.0;
			return FVector(HouseB.X + Inside.X, HouseB.Y + Inside.Y, FloorZ() + 50.0);
		}
	};
}

// V3：扉のある建物とナビメッシュ、保存と読み直し。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsRiskV3BuildingNavTest, "Evs.Risk.V3.BuildingNavSave", EvsRiskNav::TestFlags)
bool FEvsRiskV3BuildingNavTest::RunTest(const FString& Parameters)
{
	using namespace EvsRiskNav;

	TSharedRef<FV3State> S = MakeShared<FV3State>();
	TSharedRef<bool> bFailed = MakeShared<bool>(false);
	TSharedRef<double> WaitNew = MakeShared<double>(0.0);
	TSharedRef<double> WaitLoaded = MakeShared<double>(0.0);
	S->MapFile = FPackageName::LongPackageNameToFilename(S->PackagePath, FPackageName::GetMapPackageExtension());
	S->NarrowShape.DoorWidthM = 0.6;	// 人物の直径 0.8m より狭い（M1-08 P8 と同じ考え方の対照）
	ExpectCrowdManagerWarning(this, 2);	// 新しいマップと、開き直したマップで1回ずつ

	// 1. 新しい空のマップに、地面・建物2つ・ナビの範囲を置く。
	UWorld* World = UEditorLoadingAndSavingUtils::NewBlankMap(false);
	if (!TestNotNull(TEXT("新しい空のマップを作れる"), World))
	{
		return false;
	}
	S->World = World;
	if (AEvsGeneratedActor* Ground = SpawnGenerated(World, TEXT("V3-GROUND"), TEXT("Plaza"), FVector(0.0, 1250.0, -50.0), 0.0))
	{
		// 上面が高さ 0 の板（60m × 60m、厚さ 0.5m）。
		Ground->BuildSolidBox(FVector(60.0, 60.0, 0.5), FLinearColor(0.3f, 0.5f, 0.3f));
	}
	AEvsGeneratedActor* BuildingA = SpawnGenerated(World, TEXT("BLD-V3A"), TEXT("Building"), S->HouseA, 0.0);
	AEvsGeneratedActor* BuildingB = SpawnGenerated(World, TEXT("BLD-V3B"), TEXT("Building"), S->HouseB, 0.0);
	if (!TestNotNull(TEXT("建物 A を置ける"), BuildingA) || !TestNotNull(TEXT("建物 B を置ける"), BuildingB))
	{
		return false;
	}
	BuildingA->BuildBuilding(S->HouseSizeM, S->Shape, FLinearColor(0.8f, 0.7f, 0.5f));
	BuildingB->BuildBuilding(S->HouseSizeM, S->NarrowShape, FLinearColor(0.8f, 0.7f, 0.5f));
	S->TrianglesA = TriangleCount(BuildingA);
	TestTrue(TEXT("建物 A に形がある"), S->TrianglesA > 0);
	SpawnNavBounds(World, FVector(0.0, 1250.0, 500.0), FVector(7000.0, 7000.0, 2000.0));

	// 2. ナビの鍵が外れるのを待つ。
	AddWaitForNavUnlock(this, [S]() { return S->World.Get(); }, bFailed, WaitNew);

	// 3. 組み立てて経路を調べ、保存し、メモリから消して開き直す。
	AddCommand(new FFunctionLatentCommand([this, S, bFailed]() -> bool
	{
		if (*bFailed)
		{
			return true;
		}
		UWorld* World = S->World.Get();
		UNavigationSystemV1* Nav = World ? FNavigationSystem::GetCurrent<UNavigationSystemV1>(World) : nullptr;
		if (!TestNotNull(TEXT("ナビの仕組みがある"), Nav))
		{
			*bFailed = true;
			return true;
		}
		const double BuildStart = FPlatformTime::Seconds();
		Nav->Build();
		S->BuildSeconds = FPlatformTime::Seconds() - BuildStart;
		const ARecastNavMesh* NavMesh = Cast<ARecastNavMesh>(Nav->GetDefaultNavDataInstance());
		if (!TestNotNull(TEXT("ナビメッシュができる"), NavMesh))
		{
			*bFailed = true;
			return true;
		}
		TestEqual(TEXT("人物の半径が設定どおり（40cm）"), NavMesh->AgentRadius, 40.f);
		TestEqual(TEXT("人物の高さが設定どおり（180cm）"), NavMesh->AgentHeight, 180.f);
		TestEqual(TEXT("段差が設定どおり（45cm）"), NavMesh->GetAgentMaxStepHeight(ENavigationDataResolution::Default), 45.f);

		// 建物の裏手（-X 側 10m）から、屋内の基準点へ。直線は背面の壁で塞がるので、正面へ回り込んで扉を通るはず。
		S->PathA = FindPath(World, S->StartA(), S->GoalA());
		S->bThroughDoorA = CrossesOpening(S->PathA.Points, S->FrontPlaneX(), S->HouseA.Y, S->Shape.DoorWidthM * 50.0);
		TestTrue(TEXT("扉 1.6m の建物：裏手から屋内への経路がある"), S->PathA.bFound);
		TestFalse(TEXT("扉 1.6m の建物：経路が途中で切れない"), S->PathA.bPartial);
		TestTrue(TEXT("扉 1.6m の建物：経路の終点が屋内の目標に届く（50cm 以内）"), S->PathA.bFound && S->PathA.EndGapCm <= 50.0);
		TestTrue(TEXT("扉 1.6m の建物：経路が扉の開口を通る"), S->bThroughDoorA);

		// 対照：扉 0.6m の建物には入れない（経路がないか、途中で切れる）。
		S->PathB = FindPath(World, FVector(S->HouseB.X - 1000.0, S->HouseB.Y, 50.0), S->GoalB());
		S->bReachedB = S->PathB.bFound && !S->PathB.bPartial && S->PathB.EndGapCm <= 50.0;
		TestFalse(TEXT("扉 0.6m の建物：屋内へは届かない（狭い扉を見逃さない）"), S->bReachedB);

		TestTrue(TEXT("マップを保存できる"), UEditorLoadingAndSavingUtils::SaveMap(World, S->PackagePath));
		TestTrue(TEXT("保存したファイルがある"), IFileManager::Get().FileExists(*S->MapFile));

		// 別のマップへ移り、保存したマップをメモリから消す。ディスクから読み直すことを確かめるため。
		UEditorLoadingAndSavingUtils::NewBlankMap(false);
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		TestNull(TEXT("保存したマップがメモリから消えている（読み直しはディスクから行われる）"), FindPackage(nullptr, *S->PackagePath));
		S->Loaded = UEditorLoadingAndSavingUtils::LoadMap(S->MapFile);
		if (!TestTrue(TEXT("保存したマップを開ける"), S->Loaded.IsValid()))
		{
			*bFailed = true;
		}
		return true;
	}));

	// 4. 開き直したマップの、ナビの鍵が外れるのを待つ。
	AddWaitForNavUnlock(this, [S]() { return S->Loaded.Get(); }, bFailed, WaitLoaded);

	// 5. 開き直したマップで、形・衝突・経路を確かめ、後片付けをして記録を書く。
	AddCommand(new FFunctionLatentCommand([this, S, bFailed, WaitNew, WaitLoaded]() -> bool
	{
		int32 LoadedTrianglesA = -1;
		bool bFloorHit = false;
		bool bDoorOpen = false;
		bool bWallHit = false;
		bool bReusedSavedNav = false;
		bool bRebuiltOk = false;
		if (!*bFailed)
		{
			UWorld* Loaded = S->Loaded.Get();
			AEvsGeneratedActor* LoadedA = FindBySemanticId(Loaded, TEXT("BLD-V3A"));
			TestNotNull(TEXT("開き直した後も建物 A がある（SemanticId で見つかる）"), LoadedA);
			LoadedTrianglesA = TriangleCount(LoadedA);
			TestEqual(TEXT("開き直した後も建物 A の形（三角形の数）が同じ"), LoadedTrianglesA, S->TrianglesA);

			// 衝突：屋根の下から屋内の床へ線を当てると床に当たる。正面の壁の高さで横から当てると、扉の位置は抜け、壁の位置は当たる。
			FCollisionQueryParams Params;
			FHitResult Hit;
			const double UnderRoofZ = S->HouseSizeM.Z * 100.0 - S->Shape.WallThicknessM * 100.0 - 10.0;
			bFloorHit = Loaded->LineTraceSingleByChannel(Hit, FVector(S->HouseA.X, S->HouseA.Y, UnderRoofZ), FVector(S->HouseA.X, S->HouseA.Y, -100.0), ECC_Visibility, Params)
				&& Hit.GetActor() == LoadedA && FMath::Abs(Hit.ImpactPoint.Z - S->FloorZ()) < 2.0;
			const double TraceZ = S->FloorZ() + 100.0;
			const double PlaneX = S->FrontPlaneX();
			FHitResult DoorHit;
			bDoorOpen = !Loaded->LineTraceSingleByChannel(DoorHit, FVector(PlaneX + 200.0, S->HouseA.Y, TraceZ), FVector(PlaneX - 100.0, S->HouseA.Y, TraceZ), ECC_Visibility, Params);
			FHitResult WallHit;
			bWallHit = Loaded->LineTraceSingleByChannel(WallHit, FVector(PlaneX + 200.0, S->HouseA.Y + 300.0, TraceZ), FVector(PlaneX - 100.0, S->HouseA.Y + 300.0, TraceZ), ECC_Visibility, Params)
				&& WallHit.GetActor() == LoadedA;
			TestTrue(TEXT("開き直した後：屋内の床に衝突がある"), bFloorHit);
			TestTrue(TEXT("開き直した後：扉の開口は抜けている"), bDoorOpen);
			TestTrue(TEXT("開き直した後：正面の壁に衝突がある"), bWallHit);

			// ナビメッシュ：保存したものがそのまま使えるかを記録し、組み立て直した後に扉を通る経路があることを確かめる。
			const FPathResult Before = FindPath(Loaded, S->StartA(), S->GoalA());
			bReusedSavedNav = Before.bFound && !Before.bPartial && Before.EndGapCm <= 50.0;
			if (UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(Loaded))
			{
				Nav->Build();
				const FPathResult After = FindPath(Loaded, S->StartA(), S->GoalA());
				bRebuiltOk = After.bFound && !After.bPartial && After.EndGapCm <= 50.0
					&& CrossesOpening(After.Points, S->FrontPlaneX(), S->HouseA.Y, S->Shape.DoorWidthM * 50.0);
			}
			TestTrue(TEXT("開き直して組み立て直した後も、扉を通る経路がある"), bRebuiltOk);
		}

		// 後片付け：空のマップへ移り、試験のために保存したファイルを消す。
		UEditorLoadingAndSavingUtils::NewBlankMap(false);
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		IFileManager::Get().DeleteDirectory(*FPaths::GetPath(S->MapFile), false, true);

		auto B = [](bool bValue) { return bValue ? TEXT("true") : TEXT("false"); };
		UE_LOG(LogTemp, Display, TEXT("V3：鍵の待ち %.2f 秒・%.2f 秒、ナビの組み立て %.2f 秒。扉1.6m：経路 %s・長さ %.0fcm・扉を通る %s。扉0.6m：届く %s。開き直し：三角形 %d→%d、床 %s・扉が抜ける %s・壁 %s、保存したナビで経路 %s、組み立て直して経路 %s"),
			*WaitNew, *WaitLoaded, S->BuildSeconds, B(S->PathA.bFound), S->PathA.LengthCm, B(S->bThroughDoorA), B(S->bReachedB),
			S->TrianglesA, LoadedTrianglesA, B(bFloorHit), B(bDoorOpen), B(bWallHit), B(bReusedSavedNav), B(bRebuiltOk));
		SaveReport(TEXT("v3_building_nav_latest.json"), FString::Printf(
			TEXT("{\n  \"test\": \"Evs.Risk.V3.BuildingNavSave\",\n  \"navUnlockWaitSeconds\": [%.3f, %.3f],\n  \"navBuildSeconds\": %.3f,\n")
			TEXT("  \"door16\": {\"found\": %s, \"partial\": %s, \"lengthCm\": %.1f, \"endGapCm\": %.1f, \"throughDoor\": %s},\n")
			TEXT("  \"door06\": {\"reached\": %s, \"found\": %s, \"partial\": %s, \"endGapCm\": %.1f},\n")
			TEXT("  \"reload\": {\"trianglesBefore\": %d, \"trianglesAfter\": %d, \"floorHit\": %s, \"doorOpen\": %s, \"wallHit\": %s, \"savedNavPathUsable\": %s, \"rebuiltNavPathOk\": %s}\n}\n"),
			*WaitNew, *WaitLoaded, S->BuildSeconds,
			B(S->PathA.bFound), B(S->PathA.bPartial), S->PathA.LengthCm, S->PathA.EndGapCm, B(S->bThroughDoorA),
			B(S->bReachedB), B(S->PathB.bFound), B(S->PathB.bPartial), S->PathB.EndGapCm,
			S->TrianglesA, LoadedTrianglesA, B(bFloorHit), B(bDoorOpen), B(bWallHit), B(bReusedSavedNav), B(bRebuiltOk)));
		return true;
	}));
	return true;
}

// V5：2km の通路で、端から端までの経路が途切れずに得られるか。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsRiskV5LongPathTest, "Evs.Risk.V5.LongPath", EvsRiskNav::TestFlags)
bool FEvsRiskV5LongPathTest::RunTest(const FString& Parameters)
{
	using namespace EvsRiskNav;

	ExpectCrowdManagerWarning(this, 1);	// 新しいマップで1回
	UWorld* NewWorld = UEditorLoadingAndSavingUtils::NewBlankMap(false);
	if (!TestNotNull(TEXT("新しい空のマップを作れる"), NewWorld))
	{
		return false;
	}
	TWeakObjectPtr<UWorld> WeakWorld = NewWorld;
	// 街道に見立てた通路：長さ 2100m・幅 60m の板。上面の高さ 0。
	if (AEvsGeneratedActor* Strip = SpawnGenerated(NewWorld, TEXT("V5-STRIP"), TEXT("Highway"), FVector(0.0, 0.0, -50.0), 0.0))
	{
		Strip->BuildSolidBox(FVector(2100.0, 60.0, 0.5), FLinearColor(0.5f, 0.4f, 0.3f));
	}
	// 通路の途中に、左右交互に障害物を置く（直線だけの経路にしない）。
	for (int32 Index = 0; Index < 20; ++Index)
	{
		const double X = -950.0 + Index * 100.0;
		const double Y = (Index % 2 == 0) ? 10.0 : -10.0;
		if (AEvsGeneratedActor* Block = SpawnGenerated(NewWorld, FString::Printf(TEXT("V5-BLOCK-%02d"), Index), TEXT("Building"), FVector(X * 100.0, Y * 100.0, 0.0), 0.0))
		{
			Block->BuildSolidBox(FVector(8.0, 40.0, 3.0), FLinearColor(0.6f, 0.6f, 0.6f));
		}
	}
	// ナビの範囲：仕様どおり 200m ごとに1つ（幅 60m、高さ ±40m）。隣と少し重ねる。
	TSharedRef<int32> VolumeCount = MakeShared<int32>(0);
	for (double X = -1000.0; X < 1050.0; X += 200.0)
	{
		SpawnNavBounds(NewWorld, FVector((X + 100.0) * 100.0, 0.0, 0.0), FVector(21000.0, 6000.0, 8000.0));
		++(*VolumeCount);
	}

	TSharedRef<bool> bFailed = MakeShared<bool>(false);
	TSharedRef<double> WaitSeconds = MakeShared<double>(0.0);
	AddWaitForNavUnlock(this, [WeakWorld]() { return WeakWorld.Get(); }, bFailed, WaitSeconds);

	AddCommand(new FFunctionLatentCommand([this, WeakWorld, bFailed, WaitSeconds, VolumeCount]() -> bool
	{
		if (*bFailed)
		{
			UEditorLoadingAndSavingUtils::NewBlankMap(false);
			return true;
		}
		UWorld* World = WeakWorld.Get();
		UNavigationSystemV1* Nav = World ? FNavigationSystem::GetCurrent<UNavigationSystemV1>(World) : nullptr;
		if (!TestNotNull(TEXT("ナビの仕組みがある"), Nav))
		{
			return true;
		}
		const double BuildStart = FPlatformTime::Seconds();
		Nav->Build();
		const double BuildSeconds = FPlatformTime::Seconds() - BuildStart;
		ARecastNavMesh* NavMesh = Cast<ARecastNavMesh>(Nav->GetDefaultNavDataInstance());
		if (!TestNotNull(TEXT("ナビメッシュができる"), NavMesh))
		{
			return true;
		}
		TestEqual(TEXT("経路探索の上限が設定どおり（65536）"), NavMesh->DefaultMaxSearchNodes, 65536.f);

		const FVector Start(-100000.0, 0.0, 50.0);
		const FVector Goal(100000.0, 0.0, 50.0);
		const double QueryStart = FPlatformTime::Seconds();
		const FPathResult Path = FindPath(World, Start, Goal);
		const double QuerySeconds = FPlatformTime::Seconds() - QueryStart;
		TestTrue(TEXT("2km の経路がある"), Path.bFound);
		TestFalse(TEXT("2km の経路が途中で切れない"), Path.bPartial);
		TestTrue(TEXT("経路の終点が目標に届く（50cm 以内）"), Path.bFound && Path.EndGapCm <= 50.0);
		TestTrue(TEXT("経路の長さが 2km 以上（障害物を避けた分だけ長い）"), Path.LengthCm >= 200000.0);

		// 対照：探索の上限を初期値 2048 に戻すとどうなるか（M1-06 は「部分経路になる」と見込んでいる）。結果は記録だけする。
		const float SavedNodes = NavMesh->DefaultMaxSearchNodes;
		NavMesh->DefaultMaxSearchNodes = 2048.f;
		NavMesh->RecreateDefaultFilter();
		const FPathResult Limited = FindPath(World, Start, Goal);
		NavMesh->DefaultMaxSearchNodes = SavedNodes;
		NavMesh->RecreateDefaultFilter();

		UEditorLoadingAndSavingUtils::NewBlankMap(false);

		auto B = [](bool bValue) { return bValue ? TEXT("true") : TEXT("false"); };
		UE_LOG(LogTemp, Display, TEXT("V5：範囲 %d 個、鍵の待ち %.2f 秒、ナビの組み立て %.2f 秒、経路 %s・切れ %s・長さ %.1fm・点 %d・探索 %.4f 秒。上限 2048 の対照：経路 %s・切れ %s・長さ %.1fm・終点のずれ %.0fcm"),
			*VolumeCount, *WaitSeconds, BuildSeconds, B(Path.bFound), B(Path.bPartial), Path.LengthCm / 100.0, Path.Points.Num(), QuerySeconds,
			B(Limited.bFound), B(Limited.bPartial), Limited.LengthCm / 100.0, Limited.EndGapCm);
		SaveReport(TEXT("v5_long_path_latest.json"), FString::Printf(
			TEXT("{\n  \"test\": \"Evs.Risk.V5.LongPath\",\n  \"boundsVolumes\": %d,\n  \"navUnlockWaitSeconds\": %.3f,\n  \"navBuildSeconds\": %.3f,\n  \"maxSearchNodes\": %.0f,\n")
			TEXT("  \"path\": {\"found\": %s, \"partial\": %s, \"lengthM\": %.2f, \"points\": %d, \"endGapCm\": %.1f, \"querySeconds\": %.5f},\n")
			TEXT("  \"limited2048\": {\"found\": %s, \"partial\": %s, \"lengthM\": %.2f, \"endGapCm\": %.1f}\n}\n"),
			*VolumeCount, *WaitSeconds, BuildSeconds, SavedNodes, B(Path.bFound), B(Path.bPartial), Path.LengthCm / 100.0, Path.Points.Num(), Path.EndGapCm, QuerySeconds,
			B(Limited.bFound), B(Limited.bPartial), Limited.LengthCm / 100.0, Limited.EndGapCm));
		return true;
	}));
	return true;
}

#endif
