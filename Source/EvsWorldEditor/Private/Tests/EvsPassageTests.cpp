// 通行検査（実装仕様 M1_レベルエディター/07、受入 P8）の試験。T1 を反映してナビメッシュを組み立て、人物を歩かせる。
// 短い版（町B の広場 → 門 → 橋を渡って 100m 先）と全行程（町A → B → C、先頭の 10 人は宿の屋内）。受入に使うのは全行程。
// Landscape へ書くので、名前を「EvsGpu.」で始め、Tools/test_gpu.bat で実行する（仕様書 08 の Evs.Mass.Passage.* の名前を、この決まりに合わせた。DEC-139）。
#include "Misc/AutomationTest.h"
#include "Editor.h"
#include "FileHelpers.h"
#include "HAL/PlatformTime.h"
#include "Misc/Paths.h"
#include "NavigationSystem.h"
#include "RHIGlobals.h"
#include "HAL/IConsoleManager.h"
#include "Tests/AutomationCommon.h"
#include "EvsPassageCheck.h"
#include "EvsPassagePie.h"
#include "EvsWorldEditorSubsystem.h"
#include "EvsWorldPanel.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsPassageTest
{
	const EAutomationTestFlags TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	// T1 を反映し、ナビを組み立ててから、通行検査を行って結果を確かめる（遅れて走る処理に積む）。
	bool Start(FAutomationTestBase& Test, const FEvsPassageSettings& Settings, TFunction<void(FAutomationTestBase&, const FEvsPassageReport&)> Verify)
	{
		if (GUsingNullRHI)
		{
			Test.AddError(TEXT("この試験は GPU が要る。-nullrhi ではなく -RenderOffscreen で実行する（Tools/test_gpu.bat）"));
			return false;
		}
		UEvsWorldEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UEvsWorldEditorSubsystem>() : nullptr;
		UWorld* World = UEditorLoadingAndSavingUtils::NewBlankMap(false);
		TArray<FString> Errors;
		if (!Test.TestNotNull(TEXT("サブシステム"), Subsystem) || !World || !Test.TestTrue(TEXT("T1 を開ける"), Subsystem->OpenWorld(TEXT("T1"), Errors)))
		{
			return false;
		}
		if (!Test.TestTrue(TEXT("反映できる"), Subsystem->ApplyToLevel().bOk))
		{
			Subsystem->CloseWorld();
			return false;
		}
		TWeakObjectPtr<UWorld> WeakWorld = World;
		TSharedRef<double> Begin = MakeShared<double>(FPlatformTime::Seconds());
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([&Test, WeakWorld, Begin, Subsystem, Settings, Verify]() -> bool
		{
			UWorld* W = WeakWorld.Get();
			UNavigationSystemV1* Nav = W ? FNavigationSystem::GetCurrent<UNavigationSystemV1>(W) : nullptr;
			const uint8 BlockingFlags = static_cast<uint8>(~ENavigationBuildLock::NoUpdateInEditor);
			if (Nav && Nav->IsNavigationBuildingLocked(BlockingFlags))
			{
				if (FPlatformTime::Seconds() - *Begin < 60.0)
				{
					return false;	// 読み込み待ちの鍵が外れるのを待つ
				}
				Test.AddError(TEXT("ナビの組み立ての鍵が 60 秒たっても外れない"));
				Subsystem->CloseWorld();
				return true;
			}
			if (!Test.TestNotNull(TEXT("ナビの仕組みがある"), Nav))
			{
				Subsystem->CloseWorld();
				return true;
			}
			Nav->Build();
			const double T0 = FPlatformTime::Seconds();
			const FEvsPassageReport Report = EvsPassageCheck::Run(W, Subsystem->GetDoc(), Settings);
			Test.AddInfo(FString::Printf(TEXT("通行検査にかかった実時間 %.1f 秒（1 歩の平均 %.2fms・最悪 1%% %.2fms・最大 %.2fms）"), FPlatformTime::Seconds() - T0, Report.StepMsAvg, Report.StepMsWorst1, Report.StepMsMax));
			Test.AddInfo(Report.Summary());
			for (int32 I = 0; I < FMath::Min(8, Report.Issues.Num()); ++I)
			{
				Test.AddInfo(Report.Issues[I].ToString());
			}
			for (const FEvsPassagePoint& P : Report.Points)
			{
				Test.AddInfo(FString::Printf(TEXT("通過：%s %s・%d 人・%.0f〜%.0f 秒"), *P.Kind, *P.Id, P.Passed, P.FirstSec, P.LastSec));
			}
			Verify(Test, Report);
			Subsystem->ClearGenerated();
			Subsystem->CloseWorld();
			return true;
		}));
		return true;
	}

	void VerifyCommon(FAutomationTestBase& Test, const FEvsPassageReport& Report)
	{
		if (!Test.TestTrue(FString::Printf(TEXT("通行検査を実行できる（%s）"), *Report.Error), Report.bRan))
		{
			return;
		}
		Test.TestTrue(TEXT("PAS-1：全員が自分の目的地に着く"), Report.Pas1);
		if (!Report.Pas2)
		{
			// 落ちたときだけ、15 秒を超えて止まった人の位置・周り・壁までの距離・目的地を残す（進捗管理 U17）。判定の基準は変えない。
			for (const FString& Detail : Report.StopDetails)
			{
				Test.AddInfo(Detail);
			}
			for (const FEvsPassageStop& Stop : Report.Stops)
			{
				Test.AddInfo(FString::Printf(TEXT("PAS-2 の記録：5 秒を超えて止まった場所 (%.1f, %.1f)m・%d 人・最長 %.1f 秒"), Stop.PosM.X, Stop.PosM.Y, Stop.People, Stop.LongestSec));
			}
		}
		Test.TestTrue(TEXT("PAS-2：誰も 15 秒を超えて止まらない"), Report.Pas2);
		Test.TestTrue(TEXT("PAS-3：最後の人が上限の時間までに着く"), Report.Pas3);
		Test.TestTrue(TEXT("PAS-5：Mass の誤り・警告が出ない"), Report.Pas5);
		Test.TestTrue(TEXT("報告の JSON が出力される"), !Report.JsonPath.IsEmpty() && FPaths::FileExists(Report.JsonPath));
		Test.TestTrue(TEXT("報告に橋の通過が入っている"), Report.Points.ContainsByPredicate([](const FEvsPassagePoint& P) { return P.Kind == TEXT("Bridge") && P.Passed > 0; }));
		Test.TestTrue(TEXT("報告に門の通過が入っている"), Report.Points.ContainsByPredicate([](const FEvsPassagePoint& P) { return P.Kind == TEXT("Gate") && P.Passed > 0; }));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPassageShortTest, "EvsGpu.Mass.Passage.Short", EvsPassageTest::TestFlags)
bool FEvsPassageShortTest::RunTest(const FString& Parameters)
{
	FEvsPassageSettings Settings;
	Settings.bShort = true;
	return EvsPassageTest::Start(*this, Settings, [](FAutomationTestBase& Test, const FEvsPassageReport& Report)
	{
		EvsPassageTest::VerifyCommon(Test, Report);
		Test.TestEqual(TEXT("100 人で歩く"), Report.People.Num(), 100);
	});
}

// 検査が失敗を見つけられることの確認（受入 P8）：扉の幅を 0.6m（人の直径 0.8m より狭い）にした世界で、宿の屋内へ入る 10 人が到達不能として報告される。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPassageNarrowDoorTest, "EvsGpu.Mass.Passage.NarrowDoor", EvsPassageTest::TestFlags)
bool FEvsPassageNarrowDoorTest::RunTest(const FString& Parameters)
{
	IConsoleVariable* Door = IConsoleManager::Get().FindConsoleVariable(TEXT("Evs.Debug.DoorWidthM"));
	if (!TestNotNull(TEXT("扉の幅の試験用の調整がある"), Door))
	{
		return false;
	}
	Door->Set(0.6f);
	FEvsPassageSettings Settings;
	const bool bStarted = EvsPassageTest::Start(*this, Settings, [Door](FAutomationTestBase& Test, const FEvsPassageReport& Report)
	{
		Door->Set(0.f);
		if (!Test.TestTrue(FString::Printf(TEXT("通行検査を実行できる（%s）"), *Report.Error), Report.bRan))
		{
			return;
		}
		const TArray<FEvsPassagePerson> Unreachable = Report.People.FilterByPredicate([](const FEvsPassagePerson& P) { return !P.bReachable; });
		Test.TestEqual(TEXT("屋内へ入る 10 人が到達不能になる"), Unreachable.Num(), 10);
		Test.TestTrue(TEXT("到達不能なのは、屋内へ行く人だけ"), !Unreachable.ContainsByPredicate([](const FEvsPassagePerson& P) { return P.Destination != TEXT("Indoor"); }));
		Test.TestFalse(TEXT("PAS-1 は不合格になる"), Report.Pas1);
		Test.TestTrue(TEXT("到達不能の人は「到達不能」と報告される"), Report.Issues.ContainsByPredicate([](const FEvsCheckIssue& I) { return I.CheckId == TEXT("PAS-1") && I.Message.Contains(TEXT("到達不能")); }));
	});
	if (!bStarted)
	{
		Door->Set(0.f);
	}
	return bStarted;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPassageT1Test, "EvsGpu.Mass.Passage.T1", EvsPassageTest::TestFlags)
bool FEvsPassageT1Test::RunTest(const FString& Parameters)
{
	FEvsPassageSettings Settings;
	return EvsPassageTest::Start(*this, Settings, [](FAutomationTestBase& Test, const FEvsPassageReport& Report)
	{
		EvsPassageTest::VerifyCommon(Test, Report);
		Test.TestEqual(TEXT("100 人で歩く"), Report.People.Num(), 100);
		Test.TestEqual(TEXT("先頭の 10 人は宿の屋内へ行く"), Report.People.FilterByPredicate([](const FEvsPassagePerson& P) { return P.Destination == TEXT("Indoor"); }).Num(), 10);
		Test.TestTrue(TEXT("報告に宿の扉の通過が入っている（10 人）"), Report.Points.ContainsByPredicate([](const FEvsPassagePoint& P) { return P.Kind == TEXT("Door") && P.Passed >= 10; }));
	});
}

// 専用タブの「通行検査」ボタン（07「専用タブの『通行検査』ボタンで実行でき、終わると検査結果の一覧に要約が出る」）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPassagePanelTest, "EvsGpu.Mass.Passage.PanelButton", EvsPassageTest::TestFlags)
bool FEvsPassagePanelTest::RunTest(const FString& Parameters)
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
	TSharedRef<SEvsWorldPanel> Panel = SNew(SEvsWorldPanel);
	Panel->ClickPassage();
	TestTrue(TEXT("世界を開く前は、通行検査できない旨が出る"), Panel->GetStatusText().Contains(TEXT("実行できません")));
	TArray<FString> Errors;
	if (!TestTrue(TEXT("T1 を開ける"), Subsystem->OpenWorld(TEXT("T1"), Errors)) || !TestTrue(TEXT("反映できる"), Subsystem->ApplyToLevel().bOk))
	{
		Subsystem->CloseWorld();
		return false;
	}
	TSharedRef<double> Begin = MakeShared<double>(FPlatformTime::Seconds());
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Panel, Subsystem, Begin]() -> bool
	{
		UWorld* W = GEditor->GetEditorWorldContext().World();
		UNavigationSystemV1* Nav = W ? FNavigationSystem::GetCurrent<UNavigationSystemV1>(W) : nullptr;
		if (Nav && Nav->IsNavigationBuildingLocked(static_cast<uint8>(~ENavigationBuildLock::NoUpdateInEditor)) && FPlatformTime::Seconds() - *Begin < 60.0)
		{
			return false;
		}
		Panel->ClickPassage();
		const FString Status = Panel->GetStatusText();
		AddInfo(Status);
		TestTrue(TEXT("ボタンを押すと、通行検査の要約が状態の文に出る"), Status.Contains(TEXT("通行検査（全行程")));
		TestTrue(TEXT("T1 の通行検査は合格する"), Status.Contains(TEXT("：合格")) && Subsystem->GetLastPassage().Passed());
		TestTrue(TEXT("報告の JSON の場所が出る"), Status.Contains(TEXT("報告：")) && FPaths::FileExists(Subsystem->GetLastPassage().JsonPath));
		Subsystem->ClearGenerated();
		Subsystem->CloseWorld();
		return true;
	}));
	return true;
}

// 通行検査を PIE で見せる（DEC-148）：専用タブのボタンで PIE を始め、人を円柱で描いて歩かせ、終わると PIE が止まる。
// フレーム時間（PAS-4）が報告に入る。画面なしの実行で測った値なので、PAS-4 の合否は見ない（基準機での測定は手での確認 H-128）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPassagePieTest, "EvsGpu.Mass.Passage.Pie", EvsPassageTest::TestFlags)
bool FEvsPassagePieTest::RunTest(const FString& Parameters)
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
	TSharedRef<SEvsWorldPanel> Panel = SNew(SEvsWorldPanel);
	TArray<FString> Errors;
	if (!TestTrue(TEXT("T1 を開ける"), Subsystem->OpenWorld(TEXT("T1"), Errors)) || !TestTrue(TEXT("反映できる"), Subsystem->ApplyToLevel().bOk))
	{
		Subsystem->CloseWorld();
		return false;
	}
	TSharedRef<double> Begin = MakeShared<double>(FPlatformTime::Seconds());
	TSharedRef<int32> Phase = MakeShared<int32>(0);
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Panel, Subsystem, Begin, Phase]() -> bool
	{
		if (*Phase == 0)
		{
			UWorld* W = GEditor->GetEditorWorldContext().World();
			UNavigationSystemV1* Nav = W ? FNavigationSystem::GetCurrent<UNavigationSystemV1>(W) : nullptr;
			if (Nav && Nav->IsNavigationBuildingLocked(static_cast<uint8>(~ENavigationBuildLock::NoUpdateInEditor)) && FPlatformTime::Seconds() - *Begin < 60.0)
			{
				return false;
			}
			Panel->ClickPassagePie(true);
			AddInfo(Panel->GetStatusText());
			if (!TestTrue(TEXT("ボタンで PIE の通行検査を始められる"), EvsPassagePie::IsRunning()))
			{
				Subsystem->CloseWorld();
				return true;
			}
			*Phase = 1;
			*Begin = FPlatformTime::Seconds();
			return false;
		}
		if (*Phase == 1)
		{
			if (EvsPassagePie::IsRunning() || GEditor->PlayWorld)
			{
				if (FPlatformTime::Seconds() - *Begin < 900.0)
				{
					return false;	// 歩き終わって PIE が止まるのを待つ
				}
				AddError(TEXT("PIE の通行検査が 900 秒で終わらない"));
				EvsPassagePie::Stop();
				*Phase = 2;
				return false;
			}
			const FEvsPassageReport& Report = Subsystem->GetLastPassage();
			AddInfo(FString::Printf(TEXT("PIE の通行検査にかかった実時間 %.1f 秒"), FPlatformTime::Seconds() - *Begin));
			AddInfo(Report.Summary());
			EvsPassageTest::VerifyCommon(*this, Report);
			TestTrue(TEXT("フレーム時間が測られる（PAS-4 の材料）"), Report.bFrameMeasured && Report.Frames > 30 && Report.FrameMsAvg > 0.0);
			TestEqual(TEXT("人が 100 人描かれる"), EvsPassagePie::GetMaxShownWalkers(), 100);
			TestTrue(TEXT("視点を出発地点の上空へ置ける"), EvsPassagePie::WasViewPlaced());
			TestTrue(TEXT("終わると、要約が状態の文に出る"), Panel->GetStatusText().Contains(TEXT("PIE のフレーム時間")));
			TestTrue(TEXT("終わると PIE が止まる"), GEditor->PlayWorld == nullptr);
			*Phase = 2;
			return false;
		}
		if (GEditor->PlayWorld)
		{
			return false;	// PIE が閉じるのを待ってから片付ける
		}
		Subsystem->ClearGenerated();
		Subsystem->CloseWorld();
		return true;
	}));
	return true;
}

#endif
