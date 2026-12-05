// 通行検査（実装仕様 M1_レベルエディター/07、受入 P8）の試験。T1 を反映してナビメッシュを組み立て、人物を歩かせる。
// 短い版（町B の広場 → 門 → 橋を渡って 100m 先）と全行程（町A → B → C、先頭の 10 人は宿の屋内）。受入に使うのは全行程。
// Landscape へ書くので、名前を「EvsGpu.」で始め、Tools/test_gpu.bat で実行する（仕様書 08 の Evs.Mass.Passage.* の名前を、この決まりに合わせた。DEC-139）。
#include "Misc/AutomationTest.h"
#include "Editor.h"
#include "FileHelpers.h"
#include "HAL/PlatformTime.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "NavigationSystem.h"
#include "NavigationPath.h"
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
			// 落ちたときだけ、15 秒を超えて止まった人の位置・周り・壁までの距離・目的地を残す（U17 の調べで足した）。判定の基準は変えない。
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

	// 08「報告の JSON が出力され、橋・門・扉の通過時間が入っている」：書き出した JSON を読み直し、橋・門・扉のそれぞれに、
	// 通った人数と最初・最後の時刻と幅が入り、検査の結果と同じ値であることを確かめる。人が通った点は 0 ≦ 最初 ≦ 最後 ≦ 終わりの時刻で幅が最後 − 最初、
	// 誰も通らなかった点は時刻と幅が −1。種類ごとに、人が通った点が 1 か所以上ある。
	void VerifyPassageTimesInJson(FAutomationTestBase& Test, const FEvsPassageReport& Report)
	{
		FString Text;
		TSharedPtr<FJsonObject> Root;
		if (!Test.TestTrue(TEXT("報告の JSON を読める"), FFileHelper::LoadFileToString(Text, *Report.JsonPath) && FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) && Root.IsValid()))
		{
			return;
		}
		const TArray<TSharedPtr<FJsonValue>>* Passages = nullptr;
		if (!Test.TestTrue(TEXT("報告の JSON に通過の一覧（passages）がある"), Root->TryGetArrayField(TEXT("passages"), Passages) && Passages && Passages->Num() == Report.Points.Num()))
		{
			return;
		}
		for (const TCHAR* Kind : { TEXT("Bridge"), TEXT("Gate"), TEXT("Door") })
		{
			int32 Found = 0;
			for (int32 K = 0; K < Passages->Num(); ++K)
			{
				const TSharedPtr<FJsonObject> O = (*Passages)[K]->AsObject();
				FString JsonKind;
				if (!O.IsValid() || !O->TryGetStringField(TEXT("kind"), JsonKind) || JsonKind != Kind)
				{
					continue;
				}
				const FEvsPassagePoint& P = Report.Points[K];
				double Passed = -1.0, First = -1.0, Last = -1.0, Span = -2.0;
				const bool bFields = O->TryGetNumberField(TEXT("passed"), Passed) && O->TryGetNumberField(TEXT("firstSec"), First) && O->TryGetNumberField(TEXT("lastSec"), Last) && O->TryGetNumberField(TEXT("spanSec"), Span);
				const FString What = FString::Printf(TEXT("%s %s"), Kind, *P.Id);
				if (!Test.TestTrue(FString::Printf(TEXT("%s：通った人数・最初と最後の時刻・幅が JSON にある"), *What), bFields))
				{
					continue;
				}
				Test.AddInfo(FString::Printf(TEXT("%s：%.0f 人・%.1f〜%.1f 秒（幅 %.1f 秒）"), *What, Passed, First, Last, Span));
				if (Passed > 0.0)
				{
					++Found;
					Test.TestTrue(FString::Printf(TEXT("%s：0 ≦ 最初 %.1f ≦ 最後 %.1f ≦ 終わり %.1f 秒"), *What, First, Last, Report.EndSec), First >= 0.0 && First <= Last && Last <= Report.EndSec + 0.01);
					Test.TestTrue(FString::Printf(TEXT("%s：幅 %.1f 秒が最後 − 最初"), *What, Span), FMath::IsNearlyEqual(Span, Last - First, 0.01));
				}
				else
				{
					// 誰も通らなかった点（街道の端を通らず野を横切って町を出る人ばかりのとき）は、時刻と幅を −1 と書く。
					Test.TestTrue(FString::Printf(TEXT("%s：誰も通らなかった点は、最初・最後・幅が −1"), *What), First == -1.0 && Last == -1.0 && Span == -1.0);
				}
				Test.TestTrue(FString::Printf(TEXT("%s：JSON の値が検査の結果と同じ"), *What), FMath::RoundToInt32(Passed) == P.Passed && FMath::IsNearlyEqual(First, static_cast<double>(P.FirstSec), 0.01) && FMath::IsNearlyEqual(Last, static_cast<double>(P.LastSec), 0.01));
			}
			Test.TestTrue(FString::Printf(TEXT("報告の JSON に、人が通った %s がある（通過時刻が入る）"), Kind), Found > 0);
		}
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
		EvsPassageTest::VerifyPassageTimesInJson(Test, Report);
	});
}

// U17 の再現：短い版で人物 72 が毎回止まった点 (299.27, -753.78)m に 1 人だけ置き、そこから短い版の行き先へ経路を求めて（引き直しと同じ形）、
// 10 秒で 3m 以上進むかを見る。直す前に落ちれば、地面の形だけで起きる罠（急な角の点を手前で飛ばして縁の上でつりあう）と確定する。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPassageCornerTrapTest, "EvsGpu.Mass.Passage.CornerTrap", EvsPassageTest::TestFlags)
bool FEvsPassageCornerTrapTest::RunTest(const FString& Parameters)
{
	if (GUsingNullRHI)
	{
		AddError(TEXT("この試験は GPU が要る（Tools/test_gpu.bat）"));
		return false;
	}
	UEvsWorldEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UEvsWorldEditorSubsystem>() : nullptr;
	UWorld* World = UEditorLoadingAndSavingUtils::NewBlankMap(false);
	TArray<FString> Errors;
	if (!TestNotNull(TEXT("サブシステム"), Subsystem) || !World || !TestTrue(TEXT("T1 を開ける"), Subsystem->OpenWorld(TEXT("T1"), Errors)) || !TestTrue(TEXT("反映できる"), Subsystem->ApplyToLevel().bOk))
	{
		if (Subsystem)
		{
			Subsystem->CloseWorld();
		}
		return false;
	}
	TWeakObjectPtr<UWorld> WeakWorld = World;
	TSharedRef<double> Begin = MakeShared<double>(FPlatformTime::Seconds());
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, WeakWorld, Begin, Subsystem]() -> bool
	{
		UWorld* W = WeakWorld.Get();
		UNavigationSystemV1* Nav = W ? FNavigationSystem::GetCurrent<UNavigationSystemV1>(W) : nullptr;
		if (Nav && Nav->IsNavigationBuildingLocked(static_cast<uint8>(~ENavigationBuildLock::NoUpdateInEditor)) && FPlatformTime::Seconds() - *Begin < 60.0)
		{
			return false;
		}
		UEvsPathSubsystem* Paths = W ? W->GetSubsystem<UEvsPathSubsystem>() : nullptr;
		if (!TestNotNull(TEXT("ナビの仕組みがある"), Nav) || !TestNotNull(TEXT("経路の預かりがある"), Paths))
		{
			Subsystem->CloseWorld();
			return true;
		}
		Nav->Build();
		// 位置は 3 回の落ちの記録（Work/Passage/T1_20261201_104417・20261204_133049・20261205_164415）、行き先は短い版の行き先（Short）。
		FNavLocation Start, Goal;
		const FVector Extent(100.0, 100.0, 100000.0);
		const bool bStart = Nav->ProjectPointToNavigation(FVector(29927.027, -75377.838, 0.0), Start, Extent);
		const bool bGoal = Nav->ProjectPointToNavigation(FVector(32210.0, 2860.0, 0.0), Goal, Extent);
		UNavigationPath* NavPath = (bStart && bGoal) ? UNavigationSystemV1::FindPathToLocationSynchronously(W, Start.Location, Goal.Location) : nullptr;
		if (!TestTrue(TEXT("止まった点と行き先がナビの面の上にあり、経路が求められる"), NavPath && NavPath->IsValid() && !NavPath->IsPartial() && NavPath->PathPoints.Num() >= 2))
		{
			Subsystem->CloseWorld();
			return true;
		}
		TArray<FVector> Points;
		Points.Add(Start.Location);
		for (int32 I = 1; I < NavPath->PathPoints.Num(); ++I)
		{
			Points.Add(NavPath->PathPoints[I]);
		}
		for (int32 I = 0; I < FMath::Min(4, Points.Num()); ++I)
		{
			AddInfo(FString::Printf(TEXT("経路点 %d = (%.2f, %.2f, %.2f)m・止まった点から %.2fm"), I, Points[I].X * 0.01, Points[I].Y * 0.01, Points[I].Z * 0.01, FVector::Dist2D(Points[I], Start.Location) * 0.01));
		}
		Paths->Clear();
		const int32 PathIndex = Paths->AddPath(MoveTemp(Points));
		if (!TestTrue(TEXT("人物を置ける"), Paths->SpawnWalker(0, PathIndex)))
		{
			Paths->Clear();
			Subsystem->CloseWorld();
			return true;
		}
		for (int32 I = 0; I < 600; ++I)
		{
			Paths->Step(1.f / 60.f);
		}
		const TArray<FEvsWalkerState> After = Paths->GetWalkers();
		const double Moved = After.Num() == 1 ? FVector::Dist2D(After[0].Location, Start.Location) * 0.01 : 0.0;
		AddInfo(FString::Printf(TEXT("10 秒後：位置 (%.2f, %.2f)m・止まった点から %.2fm・次の点 %d・最長の停止 %.1f 秒"), After.Num() == 1 ? After[0].Location.X * 0.01 : 0.0, After.Num() == 1 ? After[0].Location.Y * 0.01 : 0.0, Moved, After.Num() == 1 ? After[0].NextPoint : -1, After.Num() == 1 ? After[0].LongestStillSec : -1.f));
		TestTrue(TEXT("止まった点から、10 秒で 3m 以上進む（U17）"), Moved >= 3.0);
		Paths->Clear();
		Subsystem->ClearGenerated();
		Subsystem->CloseWorld();
		return true;
	}));
	return true;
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
