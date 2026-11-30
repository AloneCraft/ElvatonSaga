// 反映の後の検査 CHK-U1（DEC-131）：T1 を反映し、ナビの範囲を置いて組み立て、CHK-09 と同じ組の経路をナビメッシュで調べる。
// 受入 P6「建物の屋内に、扉を通るナビメッシュの経路がある（全棟）」。GPU が要るので「EvsGpu.」で始める（Tools/test_gpu.bat）。
#include "Misc/AutomationTest.h"
#include "Editor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FileHelpers.h"
#include "HAL/PlatformTime.h"
#include "NavigationSystem.h"
#include "NavMesh/NavMeshBoundsVolume.h"
#include "NavMesh/RecastNavMesh.h"
#include "RHIGlobals.h"
#include "Tests/AutomationCommon.h"
#include "EvsWorldApplier.h"
#include "EvsWorldEditorSubsystem.h"
#include "EvsWorldGen.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsNavPathsTest, "EvsGpu.Editor.WorldGen.NavPaths", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FEvsNavPathsTest::RunTest(const FString& Parameters)
{
	if (GUsingNullRHI)
	{
		AddError(TEXT("この試験は GPU が要る。-nullrhi ではなく -RenderOffscreen で実行する（Tools/test_gpu.bat）"));
		return false;
	}
	UEvsWorldEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UEvsWorldEditorSubsystem>() : nullptr;
	UWorld* World = UEditorLoadingAndSavingUtils::NewBlankMap(false);
	TArray<FString> Errors;
	if (!TestNotNull(TEXT("サブシステム"), Subsystem) || !TestNotNull(TEXT("空のマップ"), World) || !TestTrue(TEXT("T1 を開ける"), Subsystem->OpenWorld(TEXT("T1"), Errors)))
	{
		return false;
	}
	const FEvsApplyResult Applied = Subsystem->ApplyToLevel();
	if (!TestTrue(TEXT("反映できる"), Applied.bOk))
	{
		Subsystem->CloseWorld();
		return false;
	}
	int32 Volumes = 0;
	for (TActorIterator<ANavMeshBoundsVolume> It(World); It; ++It)
	{
		Volumes += It->Tags.Contains(EvsWorldApplier::GeneratedTag()) ? 1 : 0;
	}
	const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Subsystem->GetDoc());
	TestTrue(FString::Printf(TEXT("ナビの範囲が町ごとと街道に置かれる（%d 個）"), Volumes), Volumes >= Plan.Pads.Num() + Plan.Highways.Num());

	// ナビの組み立ての鍵（マップを作った直後の読み込み待ち）が外れるまでフレームを進めて待ち、組み立てて調べる。
	TWeakObjectPtr<UWorld> WeakWorld = World;
	TSharedRef<double> Start = MakeShared<double>(FPlatformTime::Seconds());
	AddCommand(new FFunctionLatentCommand([this, WeakWorld, Start, Subsystem]() -> bool
	{
		UWorld* W = WeakWorld.Get();
		UNavigationSystemV1* Nav = W ? FNavigationSystem::GetCurrent<UNavigationSystemV1>(W) : nullptr;
		const uint8 BlockingFlags = static_cast<uint8>(~ENavigationBuildLock::NoUpdateInEditor);
		if (Nav && Nav->IsNavigationBuildingLocked(BlockingFlags))
		{
			if (FPlatformTime::Seconds() - *Start < 60.0)
			{
				return false;	// まだ鍵がかかっている
			}
			AddError(TEXT("ナビの組み立ての鍵が 60 秒たっても外れない"));
			Subsystem->CloseWorld();
			return true;
		}
		if (!TestNotNull(TEXT("ナビの仕組みがある"), Nav))
		{
			Subsystem->CloseWorld();
			return true;
		}
		const double BuildStart = FPlatformTime::Seconds();
		Nav->Build();
		AddInfo(FString::Printf(TEXT("ナビメッシュの組み立て %.1f 秒"), FPlatformTime::Seconds() - BuildStart));
		int32 Pairs = 0;
		// 不変条件：人物の半径が升目の大きさで割り切れる。割り切れないと、Recast は壁から升目単位に切り上げて削るので、
		// 幅 1.6m の扉の通り道（0.8m）が斜めの向きで消える（升目 19cm・半径 40cm で、向き -71 度・146 度の扉が通れなかった。DEC-131）。
		if (const UNavigationSystemV1* InvNav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(W))
		{
			if (const ARecastNavMesh* Recast = Cast<ARecastNavMesh>(InvNav->GetDefaultNavDataInstance()))
			{
				const double Cell = Recast->GetCellSize(ENavigationDataResolution::Default);
				const double Cells = Recast->AgentRadius / Cell;
				TestTrue(FString::Printf(TEXT("人物の半径 %.1fcm が升目 %.1fcm で割り切れる"), Recast->AgentRadius, Cell), FMath::Abs(Cells - FMath::RoundToDouble(Cells)) < 0.01);
			}
		}
		const TArray<FEvsCheckIssue> Issues = EvsWorldApplier::CheckNavPaths(W, Subsystem->GetDoc(), Pairs);
		for (int32 I = 0; I < FMath::Min(5, Issues.Num()); ++I)
		{
			AddInfo(Issues[I].ToString());
		}
		// 調べるための記録：誤りの建物について、扉の開口のナビメッシュの有無を図で書く（DEC-131。升目と半径の関係で開口が消えていないかを見る）。
		const FEvsGenPlan Dbg = EvsWorldGen::BuildPlan(Subsystem->GetDoc());
		UNavigationSystemV1* DbgNav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(W);
		for (const FEvsCheckIssue& Issue : Issues)
		{
			const FEvsGenBuilding* Bad = Dbg.Buildings.FindByPredicate([&Issue](const FEvsGenBuilding& B) { return B.Id == Issue.TargetId; });
			if (!Bad || !DbgNav)
			{
				continue;
			}
			const double Yaw = FMath::DegreesToRadians(Bad->WorldYawDeg);
			const FVector2D F(FMath::Cos(Yaw), FMath::Sin(Yaw));
			const double Floor = Bad->bHasPad ? Bad->PadHeightM + EvsWorldGen::BuildingFloorRiseM : 0.0;
			if (const ARecastNavMesh* Recast = Cast<ARecastNavMesh>(DbgNav->GetDefaultNavDataInstance()))
			{
				AddInfo(FString::Printf(TEXT("ナビの升目 %.1fcm・半径 %.1fcm・タイル %.0fcm"), Recast->GetCellSize(ENavigationDataResolution::Default), Recast->AgentRadius, Recast->TileSizeUU));
			}
			// 扉の開口を横方向に 0.2m ごと、奥行きを 0.25m ごとに見る（# = ナビあり、. = なし）。
			for (double D = -1.0; D <= 1.01; D += 0.25)
			{
				FString Row;
				for (double L = -1.4; L <= 1.41; L += 0.2)
				{
					const FVector2D Side(-F.Y, F.X);
					const FVector2D P = Bad->WorldPosM + F * (Bad->SizeM.X * 0.5 + D) + Side * L;
					FNavLocation NavLoc;
					const bool bNav = DbgNav->ProjectPointToNavigation(FVector(P.X * 100.0, P.Y * 100.0, Floor * 100.0), NavLoc, FVector(5.0, 5.0, 60.0));
					Row += bNav ? TEXT("#") : TEXT(".");
				}
				AddInfo(FString::Printf(TEXT("扉の開口 %s 外へ %+.2fm：%s"), *Bad->Id, D, *Row));
			}
		}
		TestEqual(TEXT("調べた組は、街道の数と建物の数の和"), Pairs, Dbg.Highways.Num() + Dbg.Buildings.Num());
		TestEqual(FString::Printf(TEXT("CHK-U1：すべての組でナビメッシュの経路が見つかる（%d 組）"), Pairs), Issues.Num(), 0);
		Subsystem->CloseWorld();
		return true;
	}));
	return true;
}

// 専用タブの反映の後に、ナビの組み立てを待って CHK-U1 が自動で走る（06「反映の順序」7。DEC-151）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsNavCheckAutoTest, "EvsGpu.Editor.WorldGen.NavCheckAuto", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FEvsNavCheckAutoTest::RunTest(const FString& Parameters)
{
	if (GUsingNullRHI)
	{
		AddError(TEXT("この試験は GPU が要る（Tools/test_gpu.bat）"));
		return false;
	}
	UEvsWorldEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UEvsWorldEditorSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("サブシステム"), Subsystem) || !UEditorLoadingAndSavingUtils::NewBlankMap(false))
	{
		return false;
	}
	Subsystem->CloseWorld();
	TArray<FString> Errors;
	if (!TestTrue(TEXT("T1 を開ける"), Subsystem->OpenWorld(TEXT("T1"), Errors)) || !TestTrue(TEXT("反映できる"), Subsystem->ApplyToLevel().bOk))
	{
		Subsystem->CloseWorld();
		return false;
	}
	TestTrue(TEXT("反映の後、CHK-U1 がナビの組み立てを待つ"), Subsystem->GetNavCheck().bPending);
	TSharedRef<double> Begin = MakeShared<double>(FPlatformTime::Seconds());
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Subsystem, Begin]() -> bool
	{
		const FEvsNavCheckState& Nav = Subsystem->GetNavCheck();
		if (Nav.bPending && FPlatformTime::Seconds() - *Begin < 400.0)
		{
			return false;
		}
		AddInfo(FString::Printf(TEXT("CHK-U1：%d 組・待ち %.1f 秒・未確認 %d・不具合 %d"), Nav.Pairs, Nav.WaitedSeconds, Nav.bTimedOut ? 1 : 0, Nav.Issues.Num()));
		TestTrue(TEXT("CHK-U1 が自動で走り終える"), Nav.bDone && !Nav.bPending);
		TestFalse(TEXT("300 秒以内に組み立てが終わる"), Nav.bTimedOut);
		TestTrue(TEXT("確かめた組がある"), Nav.Pairs > 0);
		TestEqual(TEXT("T1 では CHK-U1 の不具合が無い"), Nav.Issues.Num(), 0);
		Subsystem->ClearGenerated();
		Subsystem->CloseWorld();
		return true;
	}));
	return true;
}

#endif
