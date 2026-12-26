// 題名画面（仕様書 14.01）とメニュー（14.03）の受入の試験。各節の「受入条件案」のうち、いまの実装（DEC-176・186・188・171 と
// 利用者の決定 2026-12-06：題名の右下に版を出す・選んでいた人が一覧から消えたら知らせて先頭へ移す）で外から確かめられるものを確かめる。
// 確かめるのは外から見える結果だけ：画面の状態・ゲームを止める要求・記録のファイル・選んでいる人・お知らせ。
// 確かめない案：言語の変更と表示倍率での欠落・重なり（ローカライズが無い。表示の大きさは手での確認 H-11〜H-18）、
// 未適用の編集を保持する期間（行動の編集は即時に反映する。DEC-110）。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsGameFramework.h"
#include "EvsScreenFlowSubsystem.h"
#include "EvsPlayerControllerTestAccess.h"
#include "EvsUnitSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsTitleMenuAcceptance
{
	const EAutomationTestFlags Flags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	void DeleteTestSlots()
	{
		for (int32 Index = 0; Index < EvsSave::SlotCount; ++Index)
		{
			IFileManager::Get().Delete(*UEvsSaveSubsystem::GetSlotPath(UEvsSaveSubsystem::SlotName(Index)), false, true, true);
		}
	}

	// 試験用のゲーム世界と、よく使う仕組み。
	struct FRig
	{
		FTestWorldWrapper Wrapper;
		UWorld* World = nullptr;
		AEvsGameMode* GameMode = nullptr;
		UEvsScreenFlowSubsystem* Flow = nullptr;
		UEvsSaveSubsystem* Save = nullptr;
		UEvsPartySubsystem* Party = nullptr;
		UEvsNoticeSubsystem* Notice = nullptr;
		UEvsInventorySubsystem* Inventory = nullptr;

		bool Open(FAutomationTestBase& Test)
		{
			if (!Test.TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)) ||
				!Test.TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithPair(Wrapper)))
			{
				Wrapper.ForwardErrorMessages(&Test);
				Wrapper.DestroyTestWorld(true);
				return false;
			}
			World = Wrapper.GetTestWorld();
			UGameInstance* GameInstance = World->GetGameInstance();
			GameMode = World->GetAuthGameMode<AEvsGameMode>();
			Flow = World->GetSubsystem<UEvsScreenFlowSubsystem>();
			Save = GameInstance ? GameInstance->GetSubsystem<UEvsSaveSubsystem>() : nullptr;
			Party = GameInstance ? GameInstance->GetSubsystem<UEvsPartySubsystem>() : nullptr;
			Notice = GameInstance ? GameInstance->GetSubsystem<UEvsNoticeSubsystem>() : nullptr;
			Inventory = GameInstance ? GameInstance->GetSubsystem<UEvsInventorySubsystem>() : nullptr;
			if (!(Test.TestNotNull(TEXT("進行役"), GameMode) && Test.TestNotNull(TEXT("画面の流れ"), Flow) && Test.TestNotNull(TEXT("記録"), Save)
				&& Test.TestNotNull(TEXT("名簿"), Party) && Test.TestNotNull(TEXT("お知らせ"), Notice) && Test.TestNotNull(TEXT("持ち物"), Inventory)))
			{
				Close(Test);
				return false;
			}
			DeleteTestSlots();
			return true;
		}

		void Close(FAutomationTestBase& Test)
		{
			DeleteTestSlots();
			Wrapper.ForwardErrorMessages(&Test);
			Wrapper.DestroyTestWorld(true);
		}

		// 遊ぶ画面から、設定の「題名へ戻る」で題名へ移る（DEC-186 ⑤）。
		bool ToTitle()
		{
			return Flow->OpenMenu(EEvsMenuTab::Settings) && Flow->ReturnToTitle() && Flow->GetState().Screen == EEvsScreen::Title;
		}

		FString SlotPath(int32 Index) const { return UEvsSaveSubsystem::GetSlotPath(UEvsSaveSubsystem::SlotName(Index)); }

		bool LatestNoticeIs(const FString& Expected) const
		{
			TArray<FString> Recent;
			Notice->GetRecent(1, Recent);
			return Recent.Num() == 1 && Recent[0] == Expected;
		}
	};

	FEvsPersonDef MakePerson(int32 Id, const FString& Name, bool bProtagonist)
	{
		FEvsPersonDef Person;
		Person.PersonId = Id;
		Person.Name = Name;
		Person.UnitType = bProtagonist ? FName(TEXT("hero")) : FName(TEXT("ally_fighter"));
		Person.Protagonist = bProtagonist;
		return Person;
	}
}

using namespace EvsTitleMenuAcceptance;

// 14.01.01.01：記録が無い・正しい記録がある・読めない記録がある、の 3 つで正しい案内が出て、ほかの記録を上書きせずに始められる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTitleAcceptancePathsTest, "Evs.Game.Title.Acceptance.Paths", Flags)
bool FEvsTitleAcceptancePathsTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	FString Message;
	TestTrue(TEXT("設定の「題名へ戻る」で題名へ移り、ゲームを止める"), Rig.ToTitle() && Rig.Flow->IsHoldingGame());

	// 記録が無い：「つづきから」はできず、理由が出て、題名のまま。
	TestFalse(TEXT("記録が無ければ「つづきから」は選べない"), Rig.Flow->CanContinue());
	TestFalse(TEXT("記録が無いとき「つづきから」は始まらない"), Rig.Flow->ContinueGame(Message));
	TestEqual(TEXT("記録が無いときの案内"), Message, FString(TEXT("つづきから始められる記録がありません")));
	TestTrue(TEXT("記録が無いときは題名のまま"), Rig.Flow->GetState().Screen == EEvsScreen::Title);

	// 読めない記録：一覧には「読めない」と出し、選んでも何も変えず、消さない（DEC-186 ④）。
	const FString Broken = TEXT("{ これは記録ではない");
	// 読めない記録を読むたびに、JSON の読み取りが警告を出す（題名へ移る 1 回・一覧を開く 2 回・一覧の要約・選んだときの読み込み）。数が変われば気づけるよう、回数を決めて宣言する。
	AddExpectedMessage(TEXT("Unable to parse"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 5, false);
	TestTrue(TEXT("1 の枠に読めない記録を置ける"), FFileHelper::SaveStringToFile(Broken, *Rig.SlotPath(0), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));
	TestTrue(TEXT("読めない記録でも、在ることは分かるので「つづきから」で一覧を開ける"), Rig.Flow->CanContinue() && Rig.Flow->ContinueGame(Message)
		&& Rig.Flow->GetState().Screen == EEvsScreen::SaveSlots && Rig.Flow->GetState().bSlotsLoad);
	const FEvsSaveSummary BrokenSummary = Rig.Save->ReadSummary(UEvsSaveSubsystem::SlotName(0));
	TestTrue(TEXT("一覧の要約で、1 の枠は「在るが読めない」"), BrokenSummary.bExists && !BrokenSummary.bReadable);
	TestFalse(FString::Printf(TEXT("読めない記録を選んでも始まらない（%s）"), *Message), Rig.GameMode->ConfirmSaveSlot(Message));
	TestTrue(TEXT("読めない記録を選んだ後も、枠の画面のまま（ほかの枠を選べる）"), Rig.Flow->GetState().Screen == EEvsScreen::SaveSlots);
	TestTrue(TEXT("枠の画面を閉じると題名へ戻る"), Rig.Flow->CloseSaveSlots() && Rig.Flow->GetState().Screen == EEvsScreen::Title);
	TestTrue(TEXT("「はじめから」で遊ぶ画面へ移り、止める要求も解ける"), Rig.Flow->StartNewGame() && Rig.Flow->GetState().Screen == EEvsScreen::Playing && !Rig.Flow->IsHoldingGame());
	FString After;
	TestTrue(TEXT("「はじめから」は読めない記録を消さず、書き換えない"), FFileHelper::LoadFileToString(After, *Rig.SlotPath(0)) && After == Broken);
	for (int32 Index = 1; Index < EvsSave::SlotCount; ++Index)
	{
		TestFalse(FString::Printf(TEXT("「はじめから」はほかの枠（%d）に記録を作らない"), Index + 1), Rig.Save->DoesSlotExist(UEvsSaveSubsystem::SlotName(Index)));
	}

	// 正しい記録：選ぶとその記録から始まり、読めない記録はそのまま残る。
	FString Error;
	Rig.Inventory->AddGold(13);
	const int32 SavedGold = Rig.Inventory->GetState().Gold;
	TestTrue(FString::Printf(TEXT("2 の枠に記録できる（%s）"), *Error), Rig.Save->SaveToSlot(UEvsSaveSubsystem::SlotName(1), FVector::ZeroVector, Error));
	Rig.Inventory->AddGold(5);
	TestTrue(TEXT("題名へ戻れる"), Rig.ToTitle());
	TestTrue(TEXT("正しい記録があれば「つづきから」で一覧を開ける"), Rig.Flow->ContinueGame(Message) && Rig.Flow->GetState().Screen == EEvsScreen::SaveSlots);
	TestTrue(TEXT("一覧の要約で、2 の枠は読める"), Rig.Save->ReadSummary(UEvsSaveSubsystem::SlotName(1)).bReadable);
	TestEqual(TEXT("一覧は、読める記録のうちいちばん新しい 2 の枠を選んで始まる"), Rig.Flow->GetState().SlotCursor, 1);
	TestTrue(FString::Printf(TEXT("2 の枠を選ぶとその記録から始まる（%s）"), *Message), Rig.GameMode->ConfirmSaveSlot(Message) && Rig.Flow->GetState().Screen == EEvsScreen::Playing);
	TestEqual(TEXT("所持金が記録したときに戻る"), Rig.Inventory->GetState().Gold, SavedGold);
	TestTrue(TEXT("読み込んでも、読めない記録はそのまま"), FFileHelper::LoadFileToString(After, *Rig.SlotPath(0)) && After == Broken);
	Rig.Close(*this);
	return true;
}

// 19.07.03・20.08.02（DEC-348）：GameData が読めないときは、題名に理由を出し、「はじめから」も「つづきから」も始めない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTitleAcceptanceDataErrorTest, "Evs.Game.Title.Acceptance.DataError", Flags)
bool FEvsTitleAcceptanceDataErrorTest::RunTest(const FString& Parameters)
{
	// 出す文の決まり。
	TestEqual(TEXT("読めていれば、何も出さない"), EvsScreenFlow::DataErrorLines(true, {}).Num(), 0);
	TArray<FString> Lines = EvsScreenFlow::DataErrorLines(false, {});
	TestTrue(TEXT("理由が無くても、始められないことは出す"), Lines.Num() == 1 && !Lines[0].IsEmpty());
	Lines = EvsScreenFlow::DataErrorLines(false, { TEXT("a"), TEXT("b\nc"), FString::ChrN(500, TEXT('x')), TEXT("d"), TEXT("e") });
	if (TestEqual(TEXT("見出し・理由 3 つ・残りの数"), Lines.Num(), 5))
	{
		TestTrue(TEXT("理由は読んだ順。改行は 1 行に収める"), Lines[1] == TEXT("a") && Lines[2] == TEXT("b c"));
		TestTrue(TEXT("長い理由は切る"), Lines[3].Len() == EvsScreenFlow::DataErrorMaxChars + 1);
		TestTrue(TEXT("残りの数を出す"), Lines[4].Contains(TEXT("2")));
	}

	FRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	UEvsMasterDataSubsystem* Master = Rig.World->GetGameInstance()->GetSubsystem<UEvsMasterDataSubsystem>();
	FString Message;
	TestTrue(TEXT("つづきから始められる記録を置ける"), Rig.GameMode->SaveToSlotIndex(0, Message));
	TestEqual(TEXT("ふだんは理由が出ない"), Rig.Flow->GetDataErrorLines().Num(), 0);
	TestTrue(TEXT("題名へ移れる"), Rig.ToTitle());

	// データの無いフォルダーを読ませる（利用者の GameData には触れない）。
	AddExpectedMessagePlain(TEXT("マスターデータ: "), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 0);
	TestFalse(TEXT("データの無いフォルダーは読めない"), Master->LoadFromDirectory(FPaths::ProjectDir() / TEXT("Work/TestTemp/NoSuchGameData")));
	const TArray<FString> Reason = Rig.Flow->GetDataErrorLines();
	TestTrue(TEXT("見出しと、読めなかった理由が出る"), Reason.Num() > 1 && Reason[1].Contains(TEXT("読めません")));
	const int32 Gold = Rig.Inventory->GetState().Gold;
	TestFalse(TEXT("「はじめから」は始まらない"), Rig.Flow->StartNewGame());
	TestFalse(TEXT("記録があっても「つづきから」は始まらない"), Rig.Flow->ContinueGame(Message));
	TestTrue(FString::Printf(TEXT("「つづきから」で出る文は、題名の見出しと同じ（%s）"), *Message), Reason.Num() > 0 && Message == Reason[0]);
	TestTrue(TEXT("題名のまま、ゲームは止まったまま"), Rig.Flow->GetState().Screen == EEvsScreen::Title && Rig.Flow->IsHoldingGame());
	TestEqual(TEXT("ゲームの状態は変わらない"), Rig.Inventory->GetState().Gold, Gold);

	// 読めるようになれば、ふだんどおり始められる。
	TestTrue(TEXT("データを読み直せる"), Master->LoadFromDirectory(UEvsMasterDataSubsystem::GetGameDataDirectory()));
	TestEqual(TEXT("理由は消える"), Rig.Flow->GetDataErrorLines().Num(), 0);
	TestTrue(TEXT("「はじめから」で遊べる"), Rig.Flow->StartNewGame() && Rig.Flow->GetState().Screen == EEvsScreen::Playing);
	Rig.Close(*this);
	return true;
}

// 14.01.03.01：決定の連打・設定からの復帰・読み込みの失敗で、画面が移るのは 1 回だけで、失敗の後も操作できる画面へ戻り、止めたままにしない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTitleAcceptanceOnceTest, "Evs.Game.Title.Acceptance.Once", Flags)
bool FEvsTitleAcceptanceOnceTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	FString Message;
	TestTrue(TEXT("題名へ移れる"), Rig.ToTitle());
	TestTrue(TEXT("「はじめから」の 1 回目で遊ぶ画面へ移る"), Rig.Flow->StartNewGame());
	int32 Extra = 0;
	for (int32 I = 0; I < 5; ++I)
	{
		Extra += Rig.Flow->StartNewGame() ? 1 : 0;
	}
	TestEqual(TEXT("「はじめから」を続けて押しても、2 回目からは何も起きない"), Extra, 0);
	TestTrue(TEXT("連打の後も遊ぶ画面で、遊びの入力を受け、止める要求は無い"), Rig.Flow->GetState().Screen == EEvsScreen::Playing && Rig.Flow->AllowsGameplayInput() && !Rig.Flow->IsHoldingGame());

	// 設定からの復帰：題名へ戻るのは 1 回だけ。題名では「題名へ戻る」もメニューも効かない。
	TestTrue(TEXT("設定から題名へ戻れる"), Rig.ToTitle());
	TestFalse(TEXT("題名でもう一度「題名へ戻る」は効かない"), Rig.Flow->ReturnToTitle());
	TestFalse(TEXT("題名からメニューは開けない（してはいけない操作を始めない）"), Rig.Flow->OpenMenu(EEvsMenuTab::Items));
	TestFalse(TEXT("題名では遊びの入力を受けない"), Rig.Flow->AllowsGameplayInput());

	// 読み込みの失敗：読めない記録を選んでも題名へ戻れ、そこから始められる。決定の処理中のまま残らない。
	// 読めない記録を読むたびに JSON の読み取りが警告を出す（下の連打で 3 回・一覧を開く 2 回・題名へ移る 1 回）。数が変われば気づけるよう、回数を決めて宣言する。
	AddExpectedMessage(TEXT("Unable to parse"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 6, false);
	FFileHelper::SaveStringToFile(FString(TEXT("壊れた記録")), *Rig.SlotPath(0), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	TestTrue(TEXT("「つづきから」で一覧を開ける"), Rig.Flow->ContinueGame(Message));
	int32 Loaded = 0;
	for (int32 I = 0; I < 3; ++I)
	{
		Loaded += Rig.GameMode->ConfirmSaveSlot(Message) ? 1 : 0;
	}
	TestEqual(TEXT("読めない記録を何度選んでも、始まらない"), Loaded, 0);
	TestTrue(TEXT("失敗の後も枠の画面のまま（カーソルを動かせる）"), Rig.Flow->GetState().Screen == EEvsScreen::SaveSlots && Rig.Flow->MoveSlotCursor(1));
	TestTrue(TEXT("閉じると題名へ戻る"), Rig.Flow->CloseSaveSlots() && Rig.Flow->GetState().Screen == EEvsScreen::Title);
	TestTrue(TEXT("失敗の後も「はじめから」で始められ、止めたままにならない"), Rig.Flow->StartNewGame() && Rig.Flow->AllowsGameplayInput() && !Rig.Flow->IsHoldingGame());

	// 読み込みの成功の後、続けて選んでも 2 回目は効かない。
	FString Error;
	TestTrue(FString::Printf(TEXT("2 の枠に記録できる（%s）"), *Error), Rig.Save->SaveToSlot(UEvsSaveSubsystem::SlotName(1), FVector::ZeroVector, Error));
	TestTrue(TEXT("題名へ戻り、一覧を開ける"), Rig.ToTitle() && Rig.Flow->ContinueGame(Message));
	Rig.Flow->SetSlotCursor(1);
	TestTrue(TEXT("2 の枠から始まる"), Rig.GameMode->ConfirmSaveSlot(Message));
	TestFalse(TEXT("始まった後に続けて選んでも、もう一度読み込まない"), Rig.GameMode->ConfirmSaveSlot(Message) || Rig.Flow->ContinueFromSlot(1, Message));
	TestTrue(TEXT("遊ぶ画面のまま"), Rig.Flow->GetState().Screen == EEvsScreen::Playing && !Rig.Flow->IsHoldingGame());
	Rig.Close(*this);
	return true;
}

namespace EvsTitleMenuAcceptance
{
	AEvsPlayerController* SpawnController(UWorld* World)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		return World->SpawnActor<AEvsPlayerController>(AEvsPlayerController::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, Params);
	}
}

// 14.01・DEC-186：遠くまで歩いてから題名へ戻り、「はじめから」を選ぶと、主人公も始めの仲間も出発点にそろう。
// 前は、仲間が前に遊んでいた場所に取り残された（2 時間の遊びの試験の 2 周目で見つかった）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTitleAcceptanceRestartPartyTest, "Evs.Game.Title.Acceptance.RestartParty", Flags)
bool FEvsTitleAcceptanceRestartPartyTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	UEvsUnitSubsystem* Units = Rig.World->GetSubsystem<UEvsUnitSubsystem>();
	const FVector Start = Units ? Units->GetLeaderLocation() : FVector::ZeroVector;
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AEvsPlayerCharacter* Hero = Rig.World->SpawnActor<AEvsPlayerCharacter>(AEvsPlayerCharacter::StaticClass(), Start + FVector(0.0, 0.0, 200.0), FRotator::ZeroRotator, Params);
	if (TestNotNull(TEXT("人物の仕組み"), Units) && TestNotNull(TEXT("主人公"), Hero) && TestTrue(TEXT("遊ぶ画面から始まる"), Rig.Flow->GetState().Screen == EEvsScreen::Playing))
	{
		Hero->SetActorLocation(Start + FVector(300000.0, 200000.0, 200.0), false, nullptr, ETeleportType::TeleportPhysics);
		TestTrue(TEXT("題名へ戻り、もう一度はじめから"), Rig.ToTitle() && Rig.Flow->StartNewGame());
		TestTrue(TEXT("主人公は出発点にいる"), FVector::Dist2D(Hero->GetActorLocation(), Start) < 100.0);
		EvsTestParty::JoinPair(Rig.World);	// 始めは主人公 1 人なので、加えてから確かめる
		int32 Companions = 0;
		for (const FEvsPartyMember& Member : Rig.Party->GetRoster().Members)
		{
			if (Member.Protagonist)
			{
				continue;
			}
			++Companions;
			FVector At = FVector::ZeroVector;
			const bool bFound = Units->GetUnitLocation(Rig.GameMode->FindCompanionUnitId(Member.PersonId), At);
			TestTrue(FString::Printf(TEXT("人物 %d は主人公のそばにいる（%.0f cm）"), Member.PersonId, FVector::Dist2D(At, Hero->GetActorLocation())),
				bFound && FVector::Dist2D(At, Hero->GetActorLocation()) < 2000.0);
		}
		TestEqual(TEXT("加えた仲間は 2 人"), Companions, 2);
		float Hp = 0.f, MaxHp = 0.f;
		TestTrue(TEXT("主人公の体力は満ちている"), Units->GetUnitHealth(Hero->GetUnitId(), Hp, MaxHp) && Hp > 0.f && FMath::IsNearlyEqual(Hp, MaxHp));
	}
	Rig.Close(*this);
	return true;
}

// 14.01.03（DEC-345(1)・DEC-370(3)）：題名の 2 行を ↑↓ で選び、選んだ行を決める。読める記録があれば「つづきから」から始まる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTitleAcceptanceCursorTest, "Evs.Game.Title.Acceptance.Cursor", Flags)
bool FEvsTitleAcceptanceCursorTest::RunTest(const FString& Parameters)
{
	using FAccess = FEvsPlayerControllerTestAccess;
	FRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	AEvsPlayerController* Controller = SpawnController(Rig.World);
	if (!TestNotNull(TEXT("操作役"), Controller))
	{
		Rig.Close(*this);
		return false;
	}
	auto Cursor = [&Rig]() { return Rig.Flow->GetState().TitleCursor; };
	TestFalse(TEXT("題名でなければ動かない"), Rig.Flow->MoveTitleCursor(1));
	Rig.Flow->EnterTitle();
	TestEqual(TEXT("記録が無ければ「はじめから」を選んで始まる"), Cursor(), 0);
	TestTrue(TEXT("↓ で「つづきから」、もう一度 ↓ で「はじめから」へ回る"), Rig.Flow->MoveTitleCursor(1) && Cursor() == 1 && Rig.Flow->MoveTitleCursor(1) && Cursor() == 0);
	TestTrue(TEXT("↑ でも回る"), Rig.Flow->MoveTitleCursor(-1) && Cursor() == 1 && Rig.Flow->MoveTitleCursor(-1) && Cursor() == 0);
	FAccess::CursorDown(*Controller);
	TestEqual(TEXT("↓ のキーで動く"), Cursor(), 1);
	FAccess::CursorUp(*Controller);
	TestEqual(TEXT("↑ のキーで戻る"), Cursor(), 0);
	FAccess::Pad(*Controller, EvsPadInput::EPadAct::CursorDown);
	TestEqual(TEXT("コントローラーの下でも動く"), Cursor(), 1);
	FAccess::CursorUp(*Controller);
	FAccess::Confirm(*Controller);
	FAccess::EndOfFrame(*Controller);
	TestTrue(TEXT("「はじめから」を選んで Enter を押すと、遊び始める"), Rig.Flow->GetState().Screen == EEvsScreen::Playing);

	FString Error;
	TestTrue(FString::Printf(TEXT("1 の枠に記録できる（%s）"), *Error), Rig.Save->SaveToSlot(UEvsSaveSubsystem::SlotName(0), FVector::ZeroVector, Error));
	TestTrue(TEXT("題名へ戻れる"), Rig.ToTitle());
	TestEqual(TEXT("読める記録があれば「つづきから」を選んで始まる"), Cursor(), 1);
	TestTrue(TEXT("「はじめから」を選んだまま記録の一覧を開き、閉じると「つづきから」に戻る"),
		Rig.Flow->MoveTitleCursor(-1) && Cursor() == 0 && Rig.Flow->OpenSaveSlots(true) && Rig.Flow->CloseSaveSlots() && Cursor() == 1);
	FAccess::Confirm(*Controller);
	FAccess::EndOfFrame(*Controller);
	TestTrue(TEXT("「つづきから」を選んで Enter を押すと、記録の一覧が開き、新しく始まらない"), Rig.Flow->GetState().Screen == EEvsScreen::SaveSlots && Rig.Flow->GetState().bSlotsLoad);
	Rig.Close(*this);
	return true;
}

// 14.01.03（DEC-345(1)）：記録の一覧は、いちばん新しい記録の枠を選んで始まる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsScreenAcceptanceSlotNewestTest, "Evs.Game.Screen.Acceptance.SlotNewest", Flags)
bool FEvsScreenAcceptanceSlotNewestTest::RunTest(const FString& Parameters)
{
	auto Make = [](const TCHAR* At, bool bReadable = true) { FEvsSaveSummary S; S.bExists = true; S.bReadable = bReadable; S.SavedAt = At; return S; };
	const TCHAR* Old = TEXT("2026-12-01T10:00:00.000Z");
	const TCHAR* Mid = TEXT("2026-12-02T10:00:00.000Z");
	const TCHAR* New = TEXT("2026-12-03T10:00:00.000Z");
	TestEqual(TEXT("いちばん新しい枠"), EvsSave::NewestSlot({ Make(Old), Make(New), Make(Mid) }), 1);
	TestEqual(TEXT("自動の枠が新しければ自動の枠"), EvsSave::NewestSlot({ Make(Old), Make(Mid), FEvsSaveSummary(), Make(New) }), 3);
	TestEqual(TEXT("読めない枠は、新しくても選ばない"), EvsSave::NewestSlot({ Make(Old), Make(New, false), Make(Mid) }), 2);
	TestEqual(TEXT("日時が読めない枠は選ばない"), EvsSave::NewestSlot({ Make(TEXT("あした")), Make(Old) }), 1);
	TestEqual(TEXT("同じ日時なら番号の小さい方"), EvsSave::NewestSlot({ FEvsSaveSummary(), Make(New), Make(New) }), 1);
	TestEqual(TEXT("読める記録が無ければ、無し"), EvsSave::NewestSlot({ FEvsSaveSummary(), Make(New, false) }), (int32)INDEX_NONE);
	TestEqual(TEXT("枠が無くても落ちない"), EvsSave::NewestSlot({}), (int32)INDEX_NONE);

	FRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	// 記録のファイルの日時だけを書き換えて、枠ごとの新しさを決める。
	auto Write = [&Rig, this](int32 Index, const TCHAR* At)
	{
		FString Error, Json;
		FEvsSaveData Data;
		const FString Path = Rig.SlotPath(Index);
		return TestTrue(FString::Printf(TEXT("%d の枠に記録できる（%s）"), Index + 1, *Error), Rig.Save->SaveToSlot(UEvsSaveSubsystem::SlotName(Index), FVector::ZeroVector, Error)
			&& FFileHelper::LoadFileToString(Json, *Path) && EvsSave::FromJson(Json, Data, Error))
			&& (Data.SavedAt = At, EvsSave::ToJson(Data, Json)) && FFileHelper::SaveStringToFile(Json, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	};
	TestTrue(TEXT("3 つの枠を用意できる"), Write(0, Old) && Write(2, Mid) && Write(EvsSave::AutoSlotIndex, New));
	TestTrue(TEXT("記録する一覧を開ける"), Rig.Flow->OpenSaveSlots(false));
	TestEqual(TEXT("記録するときは、自動の枠が新しくても、手動の枠の中から選ぶ"), Rig.Flow->GetState().SlotCursor, 2);
	Rig.Flow->CloseSaveSlots();
	Rig.Flow->EnterTitle();
	TestTrue(TEXT("読み込む一覧を開ける"), Rig.Flow->OpenSaveSlots(true));
	TestEqual(TEXT("読み込むときは、自動の枠も比べる"), Rig.Flow->GetState().SlotCursor, EvsSave::AutoSlotIndex);
	Rig.Close(*this);
	return true;
}

// DEC-345(12)：決定と取消が同じコマに届いたら、取消を優先する。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsScreenAcceptanceCancelFirstTest, "Evs.Game.Screen.Acceptance.CancelFirst", Flags)
bool FEvsScreenAcceptanceCancelFirstTest::RunTest(const FString& Parameters)
{
	using FAccess = FEvsPlayerControllerTestAccess;
	FRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	AEvsPlayerController* Controller = SpawnController(Rig.World);
	if (!TestNotNull(TEXT("操作役"), Controller))
	{
		Rig.Close(*this);
		return false;
	}
	auto OpenTitleRow = [&Rig]()
	{
		Rig.Flow->OpenMenu(EEvsMenuTab::Settings);
		Rig.Flow->SetSettingsCursor(EvsSettings::TitleRow());
	};
	OpenTitleRow();
	FAccess::Confirm(*Controller);
	FAccess::Menu(*Controller);
	FAccess::EndOfFrame(*Controller);
	TestTrue(TEXT("決定のあとに取消が来たら、題名へ戻らず、メニューが閉じる"), Rig.Flow->GetState().Screen == EEvsScreen::Playing);
	OpenTitleRow();
	Controller->BackFromScreen();
	FAccess::Confirm(*Controller);
	FAccess::EndOfFrame(*Controller);
	TestTrue(TEXT("取消（右クリック）のあとに決定が来ても、取消が勝つ"), Rig.Flow->GetState().Screen == EEvsScreen::Playing);

	// 次のコマ：前のコマの取消は、もう関係しない。
	const uint64 Saved = GFrameCounter;
	++GFrameCounter;
	OpenTitleRow();
	FAccess::Confirm(*Controller);
	TestTrue(TEXT("決定は、コマの終わりまで待つ"), Rig.Flow->GetState().Screen == EEvsScreen::Menu);
	FAccess::EndOfFrame(*Controller);
	TestTrue(TEXT("決定だけなら題名へ戻る"), Rig.Flow->GetState().Screen == EEvsScreen::Title);
	// 1 コマに 2 回来ても、決定は 1 回だけ。2 回動けば、題名から記録の一覧か遊ぶ画面へ進む。
	Rig.Flow->StartNewGame();
	OpenTitleRow();
	FAccess::Confirm(*Controller);
	FAccess::Confirm(*Controller);
	FAccess::EndOfFrame(*Controller);
	FAccess::EndOfFrame(*Controller);
	TestTrue(TEXT("同じコマに 2 回来ても、決定は 1 回だけ"), Rig.Flow->GetState().Screen == EEvsScreen::Title);
	GFrameCounter = Saved;
	Rig.Close(*this);
	return true;
}

// DEC-345：台本のカメラ・紙の地図・空を飛んでいる間は、メニューを開けない。開いているメニューは閉じられる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsScreenAcceptanceMenuLockTest, "Evs.Game.Screen.Acceptance.MenuLock", Flags)
bool FEvsScreenAcceptanceMenuLockTest::RunTest(const FString& Parameters)
{
	using FAccess = FEvsPlayerControllerTestAccess;
	FRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	AEvsPlayerController* Controller = SpawnController(Rig.World);
	if (!TestNotNull(TEXT("操作役"), Controller))
	{
		Rig.Close(*this);
		return false;
	}
	auto IsPlaying = [&Rig]() { return Rig.Flow->GetState().Screen == EEvsScreen::Playing && !Rig.Flow->IsHoldingGame(); };
	auto IsMenu = [&Rig]() { return Rig.Flow->GetState().Screen == EEvsScreen::Menu; };
	Rig.GameMode->SetSceneCameraAwayForTest(true);
	FAccess::Menu(*Controller);
	TestTrue(TEXT("台本のカメラの間、Esc でメニューは開かず、ゲームも止まらない"), IsPlaying());
	FAccess::Inventory(*Controller);
	TestTrue(TEXT("台本のカメラの間、持ち物も開かない"), IsPlaying());
	Rig.GameMode->SetSceneCameraAwayForTest(false);
	FAccess::Menu(*Controller);
	TestTrue(TEXT("カメラが戻れば開く"), IsMenu());
	Rig.GameMode->SetSceneCameraAwayForTest(true);
	FAccess::Menu(*Controller);
	TestTrue(TEXT("開いているメニューは、台本のカメラの間でも閉じられる"), IsPlaying());
	Rig.GameMode->SetSceneCameraAwayForTest(false);

	Controller->SetPaperCameraBusy(true);
	FAccess::Menu(*Controller);
	FAccess::Inventory(*Controller);
	TestTrue(TEXT("紙の地図のカメラが動いている間は開かない"), IsPlaying());
	Controller->SetPaperCameraBusy(false);
	FAccess::Inventory(*Controller);
	TestTrue(TEXT("動き終われば持ち物が開く"), IsMenu());
	Controller->SetPaperCameraBusy(true);
	FAccess::Inventory(*Controller);
	TestTrue(TEXT("開いている持ち物は閉じられる"), IsPlaying());
	Controller->SetPaperCameraBusy(false);

	Rig.Flow->OpenFlight();
	FAccess::Menu(*Controller);
	TestTrue(TEXT("空を飛んでいる間は開かない"), Rig.Flow->GetState().Screen == EEvsScreen::Flying);
	Rig.Flow->CloseFlight();
	Rig.Close(*this);
	return true;
}

// 14.01.02：題名に出す版は、設定ファイルの版と同じ（利用者の決定 2026-12-06：右下に小さく出す）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTitleAcceptanceVersionTest, "Evs.Game.Title.Acceptance.Version", Flags)
bool FEvsTitleAcceptanceVersionTest::RunTest(const FString& Parameters)
{
	FString Ini;
	if (!TestTrue(TEXT("設定ファイル（Config/DefaultGame.ini）を読める"), FFileHelper::LoadFileToString(Ini, *FPaths::Combine(FPaths::ProjectConfigDir(), TEXT("DefaultGame.ini")))))
	{
		return false;
	}
	FString InFile;
	TArray<FString> Lines;
	Ini.ParseIntoArrayLines(Lines);
	for (const FString& Line : Lines)
	{
		if (Line.StartsWith(TEXT("ProjectVersion=")))
		{
			InFile = Line.Mid(15).TrimStartAndEnd();
		}
	}
	TestFalse(TEXT("設定ファイルに版がある"), InFile.IsEmpty());
	TestEqual(TEXT("題名が読む版は、設定ファイルの版"), EvsScreenFlow::ProjectVersion(), InFile);
	TestEqual(TEXT("題名に出す文"), EvsScreenFlow::VersionText(InFile), FString::Printf(TEXT("版 %s"), *InFile));
	TestTrue(TEXT("版が空なら何も出さない"), EvsScreenFlow::VersionText(FString()).IsEmpty());
	return true;
}

// 14.03.01.01：メニューの項目と入口を照らし合わせられ、どれも正しい画面へつながり、開けない場面からは始められない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMenuAcceptanceEntriesTest, "Evs.Game.Menu.Acceptance.Entries", Flags)
bool FEvsMenuAcceptanceEntriesTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	const TCHAR* Expected[] = { TEXT("仲間"), TEXT("持ち物"), TEXT("装備"), TEXT("クエスト"), TEXT("会話"), TEXT("行動"), TEXT("地図"), TEXT("設定") };
	TestEqual(TEXT("メニューの項目は 8 つ"), static_cast<int32>(EEvsMenuTab::Count), static_cast<int32>(UE_ARRAY_COUNT(Expected)));
	for (int32 I = 0; I < FMath::Min(static_cast<int32>(EEvsMenuTab::Count), static_cast<int32>(UE_ARRAY_COUNT(Expected))); ++I)
	{
		const EEvsMenuTab Tab = static_cast<EEvsMenuTab>(I);
		TestEqual(FString::Printf(TEXT("項目 %d の名前"), I + 1), FString(EvsScreenFlow::TabName(Tab)), FString(Expected[I]));
		TestTrue(FString::Printf(TEXT("「%s」で開くと、その項目の画面になり、ゲームを止める"), Expected[I]), Rig.Flow->OpenMenu(Tab)
			&& Rig.Flow->GetState().Screen == EEvsScreen::Menu && Rig.Flow->GetState().Tab == Tab && Rig.Flow->IsHoldingGame() && !Rig.Flow->AllowsGameplayInput());
		TestTrue(TEXT("閉じると遊びへ戻る"), Rig.Flow->CloseMenu() && Rig.Flow->GetState().Screen == EEvsScreen::Playing && !Rig.Flow->IsHoldingGame());
	}
	TestFalse(TEXT("項目の範囲の外は開けない"), Rig.Flow->OpenMenu(EEvsMenuTab::Count));
	TestTrue(TEXT("範囲の外を開こうとしても遊ぶ画面のまま"), Rig.Flow->GetState().Screen == EEvsScreen::Playing);
	Rig.Flow->OpenMenu(EEvsMenuTab::Settings);
	TestTrue(TEXT("→ で最後の「設定」から最初の「仲間」へ回る"), Rig.Flow->CycleTab(1) && Rig.Flow->GetState().Tab == EEvsMenuTab::Party);
	TestTrue(TEXT("← で「仲間」から「設定」へ回る"), Rig.Flow->CycleTab(-1) && Rig.Flow->GetState().Tab == EEvsMenuTab::Settings);
	Rig.Flow->CloseMenu();
	TestTrue(TEXT("店の一覧を開ける"), Rig.Flow->OpenShop(TEXT("shop_a")) && Rig.Flow->GetState().Screen == EEvsScreen::Shop);
	TestFalse(TEXT("店の一覧を開いている間は、メニューを開けない"), Rig.Flow->OpenMenu(EEvsMenuTab::Items));
	Rig.Flow->CloseShop();
	TestTrue(TEXT("題名へ移れる"), Rig.ToTitle());
	TestFalse(TEXT("題名からは、どの項目も開けない"), Rig.Flow->OpenMenu(EEvsMenuTab::Party) || Rig.Flow->OpenMenu(EEvsMenuTab::Equipment));
	Rig.Close(*this);
	return true;
}

// 14.03.02.01：選びは人物そのもので持ち、装備・行動の項目へ移っても、並べ替えても同じ人を指す。選んでいた人が一覧から消えたら、
// 知らせてから先頭の人へ移す（利用者の決定 2026-12-06）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMenuAcceptanceSelectionTest, "Evs.Game.Menu.Acceptance.Selection", Flags)
bool FEvsMenuAcceptanceSelectionTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	FEvsPartyRoster Roster;
	FString Error;
	EvsParty::AddMember(Roster, MakePerson(1, TEXT("主人公"), true), Error);
	EvsParty::AddMember(Roster, MakePerson(201, TEXT("ユラト"), false), Error);
	EvsParty::AddMember(Roster, MakePerson(202, TEXT("ケイン"), false), Error);
	EvsParty::AddMember(Roster, MakePerson(203, TEXT("アルス"), false), Error);
	for (FEvsPartyMember& Member : Roster.Members)
	{
		Member.bMercenary = Member.PersonId != 1;
	}
	Rig.Party->SetRoster(Roster);
	TestTrue(TEXT("ケインを選べる"), Rig.Party->SelectPerson(202));
	TestTrue(TEXT("仲間の項目を開ける"), Rig.Flow->OpenMenu(EEvsMenuTab::Party));
	for (int32 I = 0; I < static_cast<int32>(EEvsPartySort::Count); ++I)
	{
		Rig.Party->CycleSort();
		TestEqual(FString::Printf(TEXT("並べ替え（%d 回目）の後もケインを指す"), I + 1), Rig.Party->GetSelectedPersonId(), 202);
	}
	Rig.Flow->CycleTab(1);
	Rig.Flow->CycleTab(1);
	TestTrue(TEXT("装備の項目へ移れる"), Rig.Flow->GetState().Tab == EEvsMenuTab::Equipment);
	TestEqual(TEXT("装備の項目でもケインを指す"), Rig.Party->GetSelectedPersonId(), 202);
	Rig.Flow->SelectTab(EEvsMenuTab::Behavior);
	TestEqual(TEXT("行動の項目でもケインを指す"), Rig.Party->GetSelectedPersonId(), 202);
	Rig.Flow->SelectTab(EEvsMenuTab::Party);
	TestEqual(TEXT("仲間の項目へ戻ってもケインを指す"), Rig.Party->GetSelectedPersonId(), 202);

	// 選んでいたケインが倒れて名簿から外れる（傭兵。DEC-174）：知らせてから先頭の人へ移す。
	bool bRemoved = false;
	Rig.Party->MarkFallen(202, bRemoved);
	TestTrue(TEXT("ケインが名簿から外れる"), bRemoved);
	const TArray<int32> Rows = Rig.Party->GetRows();
	TestTrue(TEXT("選びは一覧の先頭の人へ移る"), Rows.Num() > 0 && Rig.Party->GetSelectedPersonId() == Rows[0]);
	TestTrue(TEXT("「ケイン は 一覧に いません」と知らせる"), Rig.LatestNoticeIs(TEXT("ケイン は 一覧に いません")));
	TestFalse(TEXT("外れた人はもう選べない（古い選びから操作を始めない）"), Rig.Party->SelectPerson(202));

	// 選んでいない人が外れたときは、選びも変えず、知らせない。
	TestTrue(TEXT("ユラトを選べる"), Rig.Party->SelectPerson(201));
	TArray<FString> Before;
	Rig.Notice->GetRecent(8, Before);
	Rig.Party->MarkFallen(203, bRemoved);
	TArray<FString> AfterNotices;
	Rig.Notice->GetRecent(8, AfterNotices);
	TestEqual(TEXT("選んでいない人が外れても、ユラトを指したまま"), Rig.Party->GetSelectedPersonId(), 201);
	TestFalse(TEXT("選んでいない人が外れても、選びのお知らせは出ない"), AfterNotices.ContainsByPredicate([](const FString& M) { return M.Contains(TEXT("一覧に いません")); }) && AfterNotices.Num() > Before.Num());

	// 絞り込みで見えなくなったときも知らせる。絞り込みを一回りさせて、元の一覧へ戻す。
	TestEqual(TEXT("お知らせの文（名前が分からないとき）"), EvsPartyView::LostSelectionNotice(FString()), FString(TEXT("選んでいた人 は 一覧に いません")));
	bool bLost = false;
	TestEqual(TEXT("まだ誰も選んでいないときは、先頭へ移しても知らせない"), EvsPartyView::SettleSelection({ 5, 6 }, 0, bLost), 5);
	TestFalse(TEXT("（知らせない）"), bLost);
	TestEqual(TEXT("一覧が空なら誰も選ばない"), EvsPartyView::SettleSelection({}, 7, bLost), 0);
	TestTrue(TEXT("（選んでいた人がいたので知らせる）"), bLost);
	Rig.Flow->CloseMenu();
	Rig.Close(*this);
	return true;
}

// 14.03.03.01：メニューを続けて開け閉めしても、閉じれば遊びの入力へ戻り、止める要求が残らない。外れた人の古い選びから操作しない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMenuAcceptanceOpenCloseTest, "Evs.Game.Menu.Acceptance.OpenClose", Flags)
bool FEvsMenuAcceptanceOpenCloseTest::RunTest(const FString& Parameters)
{
	FRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	int32 Bad = 0;
	for (int32 I = 0; I < 30; ++I)
	{
		const EEvsMenuTab Tab = static_cast<EEvsMenuTab>(I % static_cast<int32>(EEvsMenuTab::Count));
		Rig.Flow->ToggleMenu(Tab);	// 閉じていれば開き、同じ項目なら閉じる
		Rig.Flow->ToggleMenu(Tab);
		Bad += (Rig.Flow->GetState().Screen != EEvsScreen::Playing || Rig.Flow->IsHoldingGame() || !Rig.Flow->AllowsGameplayInput()) ? 1 : 0;
	}
	TestEqual(TEXT("30 回続けて開け閉めしても、毎回、遊びの入力へ戻り、止める要求が残らない"), Bad, 0);
	Rig.Flow->ToggleMenu(EEvsMenuTab::Items);
	Rig.Flow->ToggleMenu(EEvsMenuTab::Quests);
	TestTrue(TEXT("開いたまま別の項目を選ぶと、閉じずにその項目へ移る"), Rig.Flow->GetState().Screen == EEvsScreen::Menu && Rig.Flow->GetState().Tab == EEvsMenuTab::Quests);
	TestTrue(TEXT("閉じると遊びへ戻る"), Rig.Flow->CloseMenu() && Rig.Flow->AllowsGameplayInput() && !Rig.Flow->IsHoldingGame());
	TestFalse(TEXT("閉じたメニューをもう一度閉じても何も起きない"), Rig.Flow->CloseMenu());

	// 閉じている間に選んでいた傭兵が外れ、開き直したとき、選びは一覧の中の人で、外れた人ではない。
	FEvsPartyRoster Roster = Rig.Party->GetRoster();
	FString Error;
	EvsParty::AddMember(Roster, MakePerson(301, TEXT("ラム"), false), Error);
	if (FEvsPartyMember* Lam = EvsParty::Find(Roster, 301))
	{
		Lam->bMercenary = true;
	}
	Rig.Party->SetRoster(Roster);
	TestTrue(TEXT("ラムを選べる"), Rig.Party->SelectPerson(301));
	bool bRemoved = false;
	Rig.Party->MarkFallen(301, bRemoved);
	TestTrue(TEXT("開き直せる"), Rig.Flow->OpenMenu(EEvsMenuTab::Party));
	TestTrue(TEXT("開き直したとき、選びは一覧の中の人"), Rig.Party->GetRows().Contains(Rig.Party->GetSelectedPersonId()));
	TestNotEqual(TEXT("開き直したとき、外れたラムを指していない"), Rig.Party->GetSelectedPersonId(), 301);
	Rig.Flow->CloseMenu();
	Rig.Close(*this);
	return true;
}

#endif
