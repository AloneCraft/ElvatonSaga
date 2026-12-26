// 人物の実体のデータの受け渡し（仕様書 19.02.02）：保存して読み込むと、ワールドの人物は作り直される（内部の番号が変わってよい）が、
// 同じ人物 ID の仲間が、記録したときの装備・組・毒の重さで戻り、ワールドの人物も同じ人物 ID を指す。
// 確かめるのは外から見える結果だけ：名簿の欄・人物 ID・人物の体力の最大。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "HAL/FileManager.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsGameFramework.h"
#include "EvsUnitSubsystem.h"
#include "EvsMassTypes.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsEntityHandoffAcceptance
{
	const EAutomationTestFlags HandoffFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEntityHandoffAcceptanceTest, "Evs.Game.Entity.Acceptance.SaveHandoff", EvsEntityHandoffAcceptance::HandoffFlags)
bool FEvsEntityHandoffAcceptanceTest::RunTest(const FString& Parameters)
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
	AEvsGameMode* GameMode = World->GetAuthGameMode<AEvsGameMode>();
	UEvsPartySubsystem* Party = World->GetGameInstance()->GetSubsystem<UEvsPartySubsystem>();
	if (!TestNotNull(TEXT("人物の仕組み"), Units) || !TestNotNull(TEXT("進行役"), GameMode) || !TestNotNull(TEXT("名簿"), Party))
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

	// 記録する前：ジノー（人物 3）を組 2 にし、毒の重さ 2 にする。
	const int32 JinoId = 3;
	GameMode->AddPeopleToRoster({ JinoId });	// 始めの名簿にはいない（DEC-355(1)）
	FEvsPartyRoster Roster = Party->GetRoster();
	FEvsPartyMember* Jino = Roster.Members.FindByPredicate([JinoId](const FEvsPartyMember& M) { return M.PersonId == JinoId; });
	if (!TestNotNull(TEXT("ジノーが名簿にいる"), Jino))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	Jino->Squad = 2;
	const FName Weapon = Jino->Weapon;
	Party->SetRoster(Roster);
	const int32 UnitBefore = GameMode->FindCompanionUnitId(JinoId);
	TestTrue(TEXT("ジノーがワールドにいる"), UnitBefore != 0 && Units->GetUnitPersonId(UnitBefore) == JinoId);
	Units->AddUnitStatus(UnitBefore, EEvsStatusKind::Poison, EvsPoison::PersistentSec, 2.f);
	float Hp = 0.f;
	float MaxHpBefore = 0.f;
	Units->GetUnitHealth(UnitBefore, Hp, MaxHpBefore);
	FString Message;
	TestTrue(FString::Printf(TEXT("記録できる（%s）"), *Message), GameMode->SaveToSlotIndex(0, Message));

	// 記録の後に名簿を変えてから読み込む：記録したときに戻る。
	Roster = Party->GetRoster();
	if (FEvsPartyMember* Changed = Roster.Members.FindByPredicate([JinoId](const FEvsPartyMember& M) { return M.PersonId == JinoId; }))
	{
		Changed->Squad = 3;
	}
	Party->SetRoster(Roster);
	TestTrue(FString::Printf(TEXT("読み込める（%s）"), *Message), GameMode->LoadFromSlotIndex(0, Message));
	const FEvsPartyMember* After = Party->GetRoster().Members.FindByPredicate([JinoId](const FEvsPartyMember& M) { return M.PersonId == JinoId; });
	const int32 UnitAfter = GameMode->FindCompanionUnitId(JinoId);
	AddInfo(FString::Printf(TEXT("ジノーのワールドの人物の番号：読み込む前 %d・後 %d"), UnitBefore, UnitAfter));
	if (TestNotNull(TEXT("読み込んだ後も、ジノーが名簿にいる"), After))
	{
		TestEqual(TEXT("組は記録したとき（2）に戻る"), After->Squad, 2);
		TestEqual(TEXT("武器は記録したときのまま"), After->Weapon, Weapon);
		TestEqual(TEXT("毒の重さは記録したとき（2）"), After->PoisonLevel, 2);
	}
	TestTrue(TEXT("読み込んだ後のワールドの人物も、人物 ID 3（ジノー）を指す"), UnitAfter != 0 && Units->GetUnitPersonId(UnitAfter) == JinoId);
	float MaxHpAfter = 0.f;
	Units->GetUnitHealth(UnitAfter, Hp, MaxHpAfter);
	TestEqual(TEXT("体力の最大も同じ（同じ人・同じ装備の能力）"), MaxHpAfter, MaxHpBefore);
	TestEqual(TEXT("ワールドの人物の毒も重さ 2"), Units->GetUnitPoisonLevel(UnitAfter), 2);
	DeleteSlots();
	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

#endif
