// 章の映像のつなぎ（DEC-445、手引き 49）の試験：どの手順で流すか・一度だけか・流さない起動・終わりと飛ばしのあとの台詞・はじめからの暗転との順・始まりの映像に写る人。
// 映像は、保存しない一時のシーケンスを使う。本物の映像の絵は、画面で手で確かめる。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "EngineUtils.h"
#include "HAL/FileManager.h"
#include "EvsChapters.h"
#include "EvsGameFramework.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsScreenFlowSubsystem.h"
#include "EvsWorldActors.h"
#include "LevelSequence.h"
#include "LevelSequenceActor.h"
#include "LevelSequencePlayer.h"
#include "MovieScene.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsChapterFilm
{
	const EAutomationTestFlags Flags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
	const FName FishFlag(TEXT("story.ch01_fish"));

	struct FRig
	{
		FTestWorldWrapper Wrapper;
		UWorld* World = nullptr;
		AEvsGameMode* GameMode = nullptr;
		UEvsScreenFlowSubsystem* Flow = nullptr;
		UEvsProgressSubsystem* Progress = nullptr;
		UEvsAudioSubsystem* Audio = nullptr;
		FEvsChapterDef* One = nullptr;	// 第 1 章（この試験の世界だけのデータ）
		TStrongObjectPtr<ULevelSequence> Film;

		// bTown：第 1 章の町を 1 つ置く（町が無い世界には、章の人が出ない）。
		bool Open(FAutomationTestBase& Test, bool bTown = false)
		{
			if (!Test.TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)) || (bTown && !PlaceTown(Test))
				|| !Test.TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithPair(Wrapper)))
			{
				Close(Test);
				return false;
			}
			World = Wrapper.GetTestWorld();
			UGameInstance* Instance = World->GetGameInstance();
			GameMode = World->GetAuthGameMode<AEvsGameMode>();
			Flow = World->GetSubsystem<UEvsScreenFlowSubsystem>();
			Progress = Instance ? Instance->GetSubsystem<UEvsProgressSubsystem>() : nullptr;
			Audio = Instance ? Instance->GetSubsystem<UEvsAudioSubsystem>() : nullptr;
			UEvsMasterDataSubsystem* Master = Instance ? Instance->GetSubsystem<UEvsMasterDataSubsystem>() : nullptr;
			One = Master ? const_cast<FEvsChapterDef*>(EvsChapter::Find(Master->Get().Chapters, EvsChapter::FirstChapter)) : nullptr;
			if (!Test.TestTrue(TEXT("仕組みと第 1 章がそろう"), GameMode && Flow && Progress && Audio && One && One->Steps.Num() > 1 && One->Steps[0].Scene.Num() > 0))
			{
				Close(Test);
				return false;
			}
			// 中身の無い 0.2 秒の映像。
			ULevelSequence* Sequence = NewObject<ULevelSequence>(GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), ULevelSequence::StaticClass(), TEXT("LS_EvsChapterFilmTest")), RF_Transient);
			Sequence->Initialize();
			Sequence->GetMovieScene()->SetPlaybackRange(FFrameNumber(0), (0.2 * Sequence->GetMovieScene()->GetTickResolution()).FloorToFrame().Value);
			Film.Reset(Sequence);
			One->OpeningCinematic = Sequence->GetPathName();
			One->Steps[0].Cinematic = Sequence->GetPathName();
			return true;
		}
		bool PlaceTown(FAutomationTestBase& Test)
		{
			UWorld* TownWorld = Wrapper.GetTestWorld();
			const UEvsMasterDataSubsystem* Master = TownWorld->GetGameInstance() ? TownWorld->GetGameInstance()->GetSubsystem<UEvsMasterDataSubsystem>() : nullptr;
			AEvsWorldInfo* Info = TownWorld->SpawnActor<AEvsWorldInfo>();
			if (!Test.TestTrue(TEXT("町を置ける"), Master && Info))
			{
				return false;
			}
			FEvsTownAnchor Town;
			Town.TownId = TEXT("TWN-000801");
			Town.Name = TEXT("サイナス城下");
			Town.RadiusM = 40.0;
			Info->WorldId = Master->Get().Scenario.WorldId;
			Info->Towns = { Town };
			Info->StartTownId = Town.TownId;
			return true;
		}
		void Close(FAutomationTestBase& Test)
		{
			Wrapper.ForwardErrorMessages(&Test);
			Wrapper.DestroyTestWorld(true);
		}
		// 魚屋と話した直後（手順 1 が済む）から、章を 1 度更新する。
		bool FinishFirstStep()
		{
			GameMode->CloseDialogue();
			Progress->ChapterId = EvsChapter::FirstChapter;
			Progress->ChapterStep = 0;
			Progress->SetFlags({ FishFlag });
			return Update();
		}
		bool Update() { return GameMode->UpdateChapter(FVector(1.0e7, 1.0e7, 0.0)); }
		// 手順 1 の場面の、始めの台詞が窓に出ているか。
		bool ShowsScene()
		{
			FString Speaker, Text;
			bool bDone = false;
			return GameMode->GetDialogueView(Speaker, Text, bDone, FPlatformTime::Seconds() + 100.0) && !Text.IsEmpty() && One->Steps[0].Scene[0].Text.StartsWith(Text.Left(4));
		}
		ULevelSequencePlayer* Player() const
		{
			for (TActorIterator<ALevelSequenceActor> It(World); It; ++It)
			{
				ULevelSequencePlayer* Found = It->GetSequencePlayer();
				if (Found && Found->GetSequence() == Film.Get() && (Found->IsPlaying() || Found->IsPaused()))
				{
					return Found;
				}
			}
			return nullptr;
		}
		// 映像が終わるまで進める。
		bool RunFilm()
		{
			for (int32 Frame = 0; Frame < 60 && GameMode->IsCinematicPlaying(); ++Frame)
			{
				GameMode->UpdateCinematic();
				Wrapper.TickTestWorld(1.f / 30.f);
			}
			GameMode->UpdateCinematic();
			return !GameMode->IsCinematicPlaying();
		}
	};
}

// 決まりとデータ（ワールドなし）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsChapterFilmRulesTest, "Evs.Game.ChapterCinematic.Rules", EvsChapterFilm::Flags)
bool FEvsChapterFilmRulesTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	TArray<FString> Errors;
	if (!TestTrue(TEXT("GameData を読める"), Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors)))
	{
		return false;
	}
	const FEvsChapterDef* One = EvsChapter::Find(Data.Chapters, EvsChapter::FirstChapter);
	if (!TestTrue(TEXT("第 1 章がある"), One && One->Steps.Num() == 6))
	{
		return false;
	}
	TestEqual(TEXT("はじめからの直後は、市場の朝"), EvsChapter::OpeningCinematic(Data.Chapters, One->Id, 0), FString(TEXT("LS_Evs01_MarketMorning")));
	TestTrue(TEXT("手順を進めたあとは、始まりの映像を流さない"), EvsChapter::OpeningCinematic(Data.Chapters, One->Id, 1).IsEmpty());
	TestTrue(TEXT("ほかの章では、始まりの映像を流さない"), EvsChapter::OpeningCinematic(Data.Chapters, TEXT("ch02"), 0).IsEmpty());
	TestTrue(TEXT("章が無くても止まらない"), EvsChapter::OpeningCinematic(FEvsChapterFile(), One->Id, 0).IsEmpty());

	// 第 1 章を最初から歩く：手順が済むたびに指す映像は、舟と湖が 1 回ずつ。
	TArray<FString> Shown;
	TSet<FName> Raised;
	int32 Step = 0;
	auto Walk = [&](const FVector2D& HeroM)
	{
		const EvsChapter::FAdvance Done = EvsChapter::Advance(*One, Step, [&Raised](FName F) { return Raised.Contains(F); }, [&Raised](FName F) { Raised.Add(F); }, HeroM, FVector2D::ZeroVector, true);
		if (Done.Step && !Done.Step->Cinematic.IsEmpty())
		{
			Shown.Add(FString::Printf(TEXT("%d:%s"), Step, *Done.Step->Cinematic));
		}
	};
	for (const FEvsChapterStepDef& Def : One->Steps)
	{
		Raised.Append(Def.Flags);
		Walk(Def.RadiusM > 0.0 ? Def.Place : FVector2D(9.0e6, 9.0e6));
		Walk(Def.RadiusM > 0.0 ? Def.Place : FVector2D(9.0e6, 9.0e6));	// 同じ所に立ち続ける
	}
	TestTrue(FString::Printf(TEXT("舟の発見は手順 2、湖は手順 5 で、1 回ずつ（%s）"), *FString::Join(Shown, TEXT("、"))),
		Step == One->Steps.Num() && Shown == TArray<FString>({ TEXT("2:LS_Evs01_FerryDiscovery"), TEXT("5:LS_Evs01_LakeReveal") }));
	TestTrue(TEXT("章のデータが指すのは、この 3 本だけ"), EvsChapter::CollectCinematics(Data.Chapters)
		== TArray<FString>({ TEXT("LS_Evs01_MarketMorning"), TEXT("LS_Evs01_FerryDiscovery"), TEXT("LS_Evs01_LakeReveal") }));

	// 検査：まだ無い映像は通す。流れない所と、名前の形の誤りは断る。
	auto Check = [&](TFunctionRef<void(FEvsChapterFile&)> Change)
	{
		FEvsChapterFile File = Data.Chapters;
		Change(File);
		TArray<FString> Found;
		EvsChapter::Validate(File, {}, Found);
		return FString::Join(Found, TEXT("\n"));
	};
	TestTrue(TEXT("まだ無い映像の名前は、誤りにしない"), Check([](FEvsChapterFile& F) { F.Chapters[0].OpeningCinematic = TEXT("LS_NotThere"); F.Chapters[1].Steps[0].Cinematic = TEXT("LS_NotThere"); }).IsEmpty());
	TestTrue(TEXT("始まりの映像は、最初の章にだけ書ける"), Check([](FEvsChapterFile& F) { F.Chapters[1].OpeningCinematic = TEXT("LS_A"); }).Contains(TEXT("openingCinematic")));
	TestTrue(TEXT("始まりの映像の、名前の形の誤り"), Check([](FEvsChapterFile& F) { F.Chapters[0].OpeningCinematic = TEXT("LS_A//B"); }).Contains(TEXT("openingCinematic")));
	TestTrue(TEXT("手順の映像の、名前の形の誤り"), Check([](FEvsChapterFile& F) { F.Chapters[0].Steps[0].Cinematic = TEXT("LS A"); }).Contains(TEXT("（cinematic）")));

	// 検証用の起動では流さない。ふつうに遊ぶ起動と、確認の一覧を出す起動では流す。
	TestTrue(TEXT("ふつうの起動"), EvsChapter::AllowsCinematics(TEXT("ElvatonSaga.uproject -game -windowed -ResX=1920 -ResY=1080 -log")));
	TestTrue(TEXT("確認の一覧を出す起動"), EvsChapter::AllowsCinematics(TEXT("ElvatonSaga.uproject -game -EvsReview")));
	for (const TCHAR* Line : { TEXT("-game -unattended"), TEXT("-game -EvsPlayTest"), TEXT("-game -EvsBench -EvsBenchRun=2"), TEXT("-game -EvsBenchWait -EvsBenchWaitFrom=1.0"), TEXT("-game -EvsAutoShot"),
		TEXT("-game -EvsShotScreens"), TEXT("-game -EvsShotMaps"), TEXT("-game -EvsVerifyCinema"), TEXT("-game -EvsMeet=mon_r100"), TEXT("-game -EvsShotUnits=mon_r100"), TEXT("-game -EvsChapter01Preview=bank") })
	{
		TestFalse(FString::Printf(TEXT("検証用の起動（%s）"), Line), EvsChapter::AllowsCinematics(Line));
	}
	return true;
}

// 手順の場面の前に流す（ゲーム用のワールド）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsChapterFilmStepTest, "Evs.Game.ChapterCinematic.Step", EvsChapterFilm::Flags)
bool FEvsChapterFilmStepTest::RunTest(const FString& Parameters)
{
	EvsChapterFilm::FRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	// 自動試験と検証用の起動：映像があっても、すぐ台詞が出る。
	TestTrue(TEXT("手順が済む"), Rig.FinishFirstStep());
	TestTrue(TEXT("流さない実行では、すぐ台詞が出る"), !Rig.GameMode->IsCinematicPlaying() && Rig.ShowsScene());

	Rig.GameMode->SetChapterCinematicsForTest(true);
	const int32 History = Rig.GameMode->GetDialogueHistory().Num();
	if (TestTrue(TEXT("手順が済むと、映像が始まる。台詞はまだ出ない"), Rig.FinishFirstStep() && Rig.GameMode->IsCinematicPlaying() && !Rig.GameMode->IsDialogueOpen()))
	{
		TestEqual(TEXT("手順は、映像の前に進んでいる"), Rig.Progress->ChapterStep, 1);
		TestEqual(TEXT("見ていない台詞は、まだ読み返しに無い"), Rig.GameMode->GetDialogueHistory().Num(), History);
		TestTrue(TEXT("映像の間は、曲が止まる"), Rig.Audio->IsMusicSuspended());
		Rig.GameMode->UpdateStageHold();
		TestTrue(TEXT("映像の間は、世界の時間を止める"), Rig.Flow->IsHoldingForScene());
		TestFalse(TEXT("映像の間は、章を進めない"), Rig.Update());
		TestTrue(TEXT("終わると、場面の台詞が出る"), Rig.RunFilm() && Rig.ShowsScene());
		TestEqual(TEXT("台詞は 1 度だけ読み返しに入る"), Rig.GameMode->GetDialogueHistory().Num(), History + Rig.One->Steps[0].Scene.Num());
		TestFalse(TEXT("曲が戻る"), Rig.Audio->IsMusicSuspended());
		Rig.GameMode->UpdateStageHold();
		TestFalse(TEXT("台詞に移ると、時間が動く"), Rig.Flow->IsHoldingForScene());
	}
	Rig.GameMode->CloseDialogue();
	Rig.Update();
	Rig.GameMode->UpdateCinematic();
	TestTrue(TEXT("二度は流れない"), !Rig.GameMode->IsCinematicPlaying() && !Rig.GameMode->IsDialogueOpen());

	// 記録して読み直す。
	const FString SlotPath = UEvsSaveSubsystem::GetSlotPath(UEvsSaveSubsystem::SlotName(0));
	FString Message;
	TestTrue(TEXT("記録して読み直せる"), Rig.GameMode->SaveToSlotIndex(0, Message) && Rig.GameMode->LoadFromSlotIndex(0, Message));
	Rig.Update();
	TestTrue(TEXT("読み直しても、済んだ手順の映像は流れない"), Rig.Progress->ChapterStep == 1 && !Rig.GameMode->IsCinematicPlaying() && !Rig.GameMode->IsDialogueOpen());
	IFileManager::Get().Delete(*SlotPath, false, true, true);	// 「autotest_」の付いた枠だけ

	// 飛ばす：映像だけを飛ばし、台詞は出す。
	TestTrue(TEXT("飛ばすと、すぐ台詞が出る"), Rig.FinishFirstStep() && Rig.GameMode->SkipScript() && !Rig.GameMode->IsCinematicPlaying() && Rig.ShowsScene());
	TestFalse(TEXT("飛ばしても曲が戻る"), Rig.Audio->IsMusicSuspended());
	TestTrue(TEXT("続けて押しても、台詞は飛ばない"), !Rig.GameMode->SkipScript() && Rig.ShowsScene());

	// 途中で閉じる（戦闘・全滅・題名）：あとから台詞が出ない。
	TestTrue(TEXT("もう一度、映像が始まる"), Rig.FinishFirstStep() && Rig.GameMode->IsCinematicPlaying());
	Rig.GameMode->CloseDialogue();
	Rig.GameMode->UpdateCinematic();
	TestTrue(TEXT("途中で閉じると、台詞も出ない"), !Rig.GameMode->IsCinematicPlaying() && !Rig.GameMode->IsDialogueOpen() && !Rig.Audio->IsMusicSuspended());

	// コントローラーが抜けてメニューが開く：映像はやめるが、台詞は残る。
	TestTrue(TEXT("映像の途中でメニューが開く"), Rig.FinishFirstStep() && Rig.GameMode->IsCinematicPlaying() && Rig.Flow->OpenMenu(EEvsMenuTab::Party));
	Rig.GameMode->UpdateCinematic();
	TestTrue(TEXT("メニューを閉じると、場面の台詞が出ている"), Rig.Flow->CloseMenu() && !Rig.GameMode->IsCinematicPlaying() && Rig.ShowsScene() && !Rig.Audio->IsMusicSuspended());

	// 映像が無い：遊びを止めずに、すぐ台詞を出す。
	Rig.One->Steps[0].Cinematic = TEXT("LS_NotThere");
	TestTrue(TEXT("映像が無ければ、すぐ台詞が出る"), Rig.FinishFirstStep() && !Rig.GameMode->IsCinematicPlaying() && Rig.ShowsScene() && !Rig.Audio->IsMusicSuspended());
	Rig.Close(*this);
	return true;
}

// 題名の「はじめから」（ゲーム用のワールド）：まっ暗な間に用意し、明けてから流す。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsChapterFilmOpeningTest, "Evs.Game.ChapterCinematic.Opening", EvsChapterFilm::Flags)
bool FEvsChapterFilmOpeningTest::RunTest(const FString& Parameters)
{
	EvsChapterFilm::FRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AEvsPlayerController* Controller = Rig.World->SpawnActor<AEvsPlayerController>(AEvsPlayerController::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("操作役"), Controller))
	{
		Rig.Close(*this);
		return false;
	}
	Rig.GameMode->SetChapterCinematicsForTest(true);
	Rig.Flow->SetFadeForcedOnForTest(true);
	auto RunFade = [&Rig]()
	{
		for (int32 Frame = 0; Frame < 600 && Rig.Flow->IsFading(); ++Frame)
		{
			Rig.Flow->AdvanceFade(1.f / 60.f);
			Rig.GameMode->UpdateCinematic();
			if (Rig.Flow->IsFading() && Rig.Player() && Rig.Player()->IsPlaying())
			{
				return false;	// 明ける前に流れ出した
			}
			if (Rig.Flow->IsFading() && Rig.GameMode->HidesHudForCinematic())
			{
				return false;	// 黒い板ごと隠れ、暗い画面が急に消える
			}
		}
		return !Rig.Flow->IsFading();
	};
	// 物語を進めたあとに題名へ戻り、「はじめから」を選ぶ（状態は、まっ暗な間に最初へ戻る）。
	Rig.Progress->ChapterStep = 3;
	Rig.Flow->EnterGameOver();
	TestTrue(TEXT("題名にいる間は流れない"), Rig.Flow->GetState().Screen == EEvsScreen::Title && !Rig.GameMode->IsCinematicPlaying());
	Controller->StartNewFromTitle();
	Controller->StartNewFromTitle();	// 続けて押しても、始めるのは 1 回
	TestTrue(TEXT("暗くなるまでは用意しない"), Rig.Flow->IsFading() && !Rig.GameMode->IsCinematicPlaying());
	TestTrue(TEXT("暗転の間は、映像が進まず、黒い板も隠れない"), RunFade());
	if (TestTrue(TEXT("明けると、始まりの映像が流れる"), Rig.GameMode->IsCinematicPlaying() && Rig.Player() && Rig.Player()->IsPlaying()))
	{
		TestTrue(TEXT("流れている間は、画面の表示を隠す"), Rig.GameMode->HidesHudForCinematic());
		TestEqual(TEXT("最初の手順にいる"), Rig.Progress->ChapterStep, 0);
		TestTrue(TEXT("終わると、台詞なしで遊び始める"), Rig.RunFilm() && !Rig.GameMode->IsDialogueOpen() && Rig.Flow->AllowsGameplayInput());
		Rig.Update();
		Rig.GameMode->UpdateCinematic();
		TestFalse(TEXT("始まりの映像は、二度流れない"), Rig.GameMode->IsCinematicPlaying());
	}

	// 飛ばしても、同じ所から始まる。
	Rig.Flow->EnterGameOver();
	Controller->StartNewFromTitle();
	RunFade();
	TestTrue(TEXT("飛ばすと、すぐ遊び始める"), Rig.GameMode->IsCinematicPlaying() && Rig.GameMode->SkipScript() && !Rig.GameMode->IsCinematicPlaying() && !Rig.GameMode->IsDialogueOpen()
		&& Rig.Progress->ChapterStep == 0 && !Rig.Audio->IsMusicSuspended());

	// 記録を読むときは、最初の手順の記録でも流れない。
	const FString SlotPath = UEvsSaveSubsystem::GetSlotPath(UEvsSaveSubsystem::SlotName(0));
	FString Message;
	TestTrue(TEXT("記録して読み直せる"), Rig.GameMode->SaveToSlotIndex(0, Message) && Rig.GameMode->LoadFromSlotIndex(0, Message));
	Rig.GameMode->UpdateCinematic();
	TestFalse(TEXT("記録を読んでも、始まりの映像は流れない"), Rig.GameMode->IsCinematicPlaying());
	IFileManager::Get().Delete(*SlotPath, false, true, true);

	// 映像が無い：暗転が明けたら、すぐ遊べる。
	Rig.One->OpeningCinematic = TEXT("LS_NotThere");
	Rig.Flow->EnterGameOver();
	Controller->StartNewFromTitle();
	RunFade();
	TestTrue(TEXT("映像が無ければ、すぐ遊び始める"), !Rig.GameMode->IsCinematicPlaying() && Rig.Flow->AllowsGameplayInput() && !Rig.Audio->IsMusicSuspended());
	Rig.Close(*this);
	return true;
}

// 始まりの映像に写る人：映像が始まるときには、もう第 1 章の顔ぶれになっている。
// この世界に主人公はいないので、人の出し入れ（UpdateTalkerPresence）をほかから呼ぶ物は無い。確かめる前に、試験からも呼ばない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsChapterFilmOpeningPeopleTest, "Evs.Game.ChapterCinematic.OpeningPeople", EvsChapterFilm::Flags)
bool FEvsChapterFilmOpeningPeopleTest::RunTest(const FString& Parameters)
{
	EvsChapterFilm::FRig Rig;
	if (!Rig.Open(*this, true))
	{
		return false;
	}
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AEvsPlayerController* Controller = Rig.World->SpawnActor<AEvsPlayerController>(AEvsPlayerController::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	const AEvsTalker* Fishmonger = Rig.GameMode->FindTalker(TEXT("ch01_fishmonger"));	// 第 1・2 章
	const AEvsTalker* Ena = Rig.GameMode->FindTalker(TEXT("ch03_ena"));	// 第 3 章
	const AEvsTalker* Hull = Rig.GameMode->FindTalker(TEXT("ch04_boat_hull"));	// 第 4 章の途中（舟）
	if (!TestTrue(TEXT("操作役と、町の人がいる"), Controller && Fishmonger && Ena && Hull))
	{
		Rig.Close(*this);
		return false;
	}
	Rig.GameMode->SetChapterCinematicsForTest(true);
	Rig.Flow->SetFadeForcedOnForTest(true);
	auto StartAndCheck = [&](const TCHAR* Label)
	{
		Controller->StartNewFromTitle();
		for (int32 Frame = 0; Frame < 600 && Rig.Flow->IsFading(); ++Frame)
		{
			Rig.Flow->AdvanceFade(1.f / 60.f);
			Rig.GameMode->UpdateCinematic();
		}
		TestTrue(FString::Printf(TEXT("%s：始まりの映像が流れている"), Label), !Rig.Flow->IsFading() && Rig.GameMode->IsCinematicPlaying());
		TestTrue(FString::Printf(TEXT("%s：魚屋はいる"), Label), Fishmonger->IsPresent());
		TestFalse(FString::Printf(TEXT("%s：第 3 章のエナは、まだいない"), Label), Ena->IsPresent());
		TestFalse(FString::Printf(TEXT("%s：第 4 章の舟は、まだ無い"), Label), Hull->IsPresent());
	};
	// 起動してすぐ：人の出し入れはまだ一度も走らず、全員が「いる」のまま。
	Rig.Flow->EnterTitle();
	StartAndCheck(TEXT("起動してすぐ"));

	// 第 4 章の形で全滅し、題名から「はじめから」：前の遊びの顔ぶれを残さない。
	Rig.GameMode->CloseDialogue();
	Rig.Progress->ChapterId = TEXT("ch04");
	Rig.Progress->ChapterStep = 0;
	Rig.Progress->SetFlags({ FName(TEXT("story.ch04_boat_found")) });
	Rig.GameMode->UpdateTalkerPresence();
	TestTrue(TEXT("第 4 章では、舟があり、魚屋はいない"), Hull->IsPresent() && !Fishmonger->IsPresent());
	Rig.Flow->EnterGameOver();
	StartAndCheck(TEXT("題名へ戻ったあと"));
	Rig.Close(*this);
	return true;
}

#endif
