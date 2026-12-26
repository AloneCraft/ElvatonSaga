// 毒の 7 段の名前（仕様書 07.13.04、DEC-228）の受入の試験をゲームの流れで：ミニサコ（重さ 3）の毒の仲間に、持ち物のどくけしを 1 つずつ使うと、
// 状態の欄が「どく（ミニサコ）」→「どく（レクトコ）」→「どく（ドヌイ）」→ 治る、の順に変わり、お知らせに名前の変化が出る。
// 確かめるのは外から見える結果だけ：状態の欄の文・お知らせの文・どくけしの数。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "EvsMassTypes.h"
#include "EvsGameSubsystems.h"
#include "EvsBattleSubsystem.h"
#include "EvsUnitSubsystem.h"
#include "EvsGameFramework.h"
#include "HAL/FileManager.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsPoisonNameAcceptance
{
	const EAutomationTestFlags PoisonFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPoisonNameAcceptanceTest, "Evs.Game.Poison.Acceptance.Names", EvsPoisonNameAcceptance::PoisonFlags)
bool FEvsPoisonNameAcceptanceTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper Wrapper;
	if (!TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)) ||
		!TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithPair(Wrapper)))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	UWorld* World = Wrapper.GetTestWorld();
	UEvsUnitSubsystem* Units = World->GetSubsystem<UEvsUnitSubsystem>();
	UEvsBattleSubsystem* Battle = World->GetSubsystem<UEvsBattleSubsystem>();
	UEvsInventorySubsystem* Inventory = World->GetGameInstance()->GetSubsystem<UEvsInventorySubsystem>();
	if (!TestNotNull(TEXT("人物の仕組み"), Units) || !TestNotNull(TEXT("戦闘の仕組み"), Battle) || !TestNotNull(TEXT("持ち物"), Inventory))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	// 場面のデータから遠い所に、動かない仲間を 1 人出し、ミニサコ（重さ 3）の毒にする。
	FEvsUnitSpawnParams Params;
	Params.Team = EEvsTeam::Ally;
	Params.Location = FVector(-200000.0, -200000.0, 0.0);
	Params.MaxHp = 100000.f;
	Params.Attack = 0.f;
	Params.SpeedCm = 0.f;
	const int32 Ally = Units->SpawnUnit(Params);
	if (!TestTrue(TEXT("仲間を出せる"), Ally != 0) || !TestTrue(TEXT("ミニサコの毒にできる"), Units->AddUnitStatus(Ally, EEvsStatusKind::Poison, EvsPoison::PersistentSec, 3.f)))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	FEvsInventoryState Bag;
	Bag.Items.Add(TEXT("antidote"), 4);
	Inventory->SetState(Bag);
	TestEqual(TEXT("はじめは どく（ミニサコ）"), Units->GetUnitStatusText(Ally), FString(TEXT("どく（ミニサコ）")));

	struct FStep
	{
		const TCHAR* Status;	// どくけしの後の状態の欄（空なら治った）
		const TCHAR* Notice;	// お知らせに出る名前の変化（空なら出ない）
	};
	const FStep Steps[] = {
		{ TEXT("どく（レクトコ）"), TEXT("ミニサコが レクトコに なった") },
		{ TEXT("どく（ドヌイ）"), TEXT("レクトコが ドヌイに なった") },
		{ TEXT(""), TEXT("") },
	};
	int32 Left = 4;
	for (const FStep& Step : Steps)
	{
		FString Message;
		TestTrue(FString::Printf(TEXT("どくけしを使える（%s）"), *Message), Battle->UseHealItemOnUnits(TEXT("antidote"), { Ally }, Message));
		--Left;
		TestEqual(FString::Printf(TEXT("使った後の状態の欄（%s）"), Step.Status), Units->GetUnitStatusText(Ally), FString(Step.Status));
		if (FCString::Strlen(Step.Notice) > 0)
		{
			TestTrue(FString::Printf(TEXT("お知らせに「%s」（%s）"), Step.Notice, *Message), Message.Contains(Step.Notice));
		}
		TestEqual(TEXT("どくけしは 1 つずつ減る"), Inventory->GetCount(TEXT("antidote")), Left);
	}
	TestEqual(TEXT("治った後は毒が無い"), Units->GetUnitPoisonLevel(Ally), 0);
	FString Message;
	TestFalse(FString::Printf(TEXT("治った人には、どくけしを使わない（%s）"), *Message), Battle->UseHealItemOnUnits(TEXT("antidote"), { Ally }, Message));
	TestEqual(TEXT("使わなかったときは、どくけしが減らない"), Inventory->GetCount(TEXT("antidote")), Left);

	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

// 07.13.04.01 の 2 つ目：レクトコの印は保存しない。保存して読み込むと、同じ重さ 2 の毒は「レクト」と出る（原作の癖は、その場だけ）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPoisonNameSaveAcceptanceTest, "Evs.Game.Poison.Acceptance.SaveLoad", EvsPoisonNameAcceptance::PoisonFlags)
bool FEvsPoisonNameSaveAcceptanceTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper Wrapper;
	if (!TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)) ||
		!TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithPair(Wrapper)))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	UWorld* World = Wrapper.GetTestWorld();
	UEvsUnitSubsystem* Units = World->GetSubsystem<UEvsUnitSubsystem>();
	UEvsBattleSubsystem* Battle = World->GetSubsystem<UEvsBattleSubsystem>();
	AEvsGameMode* GameMode = World->GetAuthGameMode<AEvsGameMode>();
	UEvsInventorySubsystem* Inventory = World->GetGameInstance()->GetSubsystem<UEvsInventorySubsystem>();
	UEvsSaveSubsystem* Save = World->GetGameInstance()->GetSubsystem<UEvsSaveSubsystem>();
	const int32 JinoId = 3;	// 名簿の仲間ジノー
	if (GameMode)
	{
		GameMode->AddPeopleToRoster({ JinoId });	// 始めの名簿にはいない（DEC-355(1)）
	}
	const int32 Jino = GameMode ? GameMode->FindCompanionUnitId(JinoId) : 0;
	if (!TestNotNull(TEXT("記録"), Save) || !TestNotNull(TEXT("戦闘の仕組み"), Battle) || !TestNotNull(TEXT("持ち物"), Inventory) || !TestTrue(TEXT("ジノーがワールドにいる"), Jino != 0))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	auto DeleteSlots = []()
	{
		for (int32 Index = 0; Index < EvsSave::SlotCount; ++Index)
		{
			IFileManager::Get().Delete(*UEvsSaveSubsystem::GetSlotPath(UEvsSaveSubsystem::SlotName(Index)), false, true, true);
		}
	};
	DeleteSlots();
	TestTrue(TEXT("ジノーをミニサコの毒にできる"), Units->AddUnitStatus(Jino, EEvsStatusKind::Poison, EvsPoison::PersistentSec, 3.f));
	FEvsInventoryState Bag;
	Bag.Items.Add(TEXT("antidote"), 1);
	Inventory->SetState(Bag);
	FString Message;
	TestTrue(FString::Printf(TEXT("どくけしを使える（%s）"), *Message), Battle->UseHealItemOnUnits(TEXT("antidote"), { Jino }, Message));
	TestEqual(TEXT("その場では どく（レクトコ）"), Units->GetUnitStatusText(Jino), FString(TEXT("どく（レクトコ）")));
	// ゲームと同じ記録の入口（保管所・ギルドと同じ）。記録の前に、仲間の毒の重さを名簿へ写す（DEC-209）。
	TestTrue(FString::Printf(TEXT("記録できる（%s）"), *Message), GameMode->SaveToSlotIndex(0, Message));
	TestTrue(FString::Printf(TEXT("読み込める（%s）"), *Message), GameMode->LoadFromSlotIndex(0, Message));
	const int32 JinoAfter = GameMode->FindCompanionUnitId(JinoId);
	TestEqual(TEXT("読み込んだ後も、毒の重さは 2"), Units->GetUnitPoisonLevel(JinoAfter), 2);
	TestEqual(TEXT("読み込んだ後は どく（レクト）（レクトコの印は保存しない）"), Units->GetUnitStatusText(JinoAfter), FString(TEXT("どく（レクト）")));
	DeleteSlots();
	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

#endif
