// 戦闘のコマンド「ようへい」（仕様書 07、DEC-175・176）の受入の試験。利用者の決定（2026-12-06）：原作の「ようへいモード」のように、
// 主人公と傭兵でない仲間は下がって戦わず、傭兵だけが戦う。もう一度「ようへい」を選ぶか、戦闘が終わると戻る。傭兵がいなければ入らない。
// 確かめるのは外から見える結果だけ：人物が選んだ行動・下がる人の一覧・お知らせの文。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "EvsBehavior.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsGameFramework.h"
#include "EvsBattleSubsystem.h"
#include "EvsUnitSubsystem.h"
#include "EvsTestTiming.h"
#include "EvsTestParty.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsMercenaryAcceptance
{
	const EAutomationTestFlags MercFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	FEvsPartyMember MercMember(int32 PersonId, bool bHero, bool bMercenary, EEvsMemberState State = EEvsMemberState::Active)
	{
		FEvsPartyMember Member;
		Member.PersonId = PersonId;
		Member.Protagonist = bHero;
		Member.bMercenary = bMercenary;
		Member.State = State;
		return Member;
	}
}

// 決まり：下がる人の行動の置き換えと、名簿から下がる人と傭兵の数を決める。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMercenaryAcceptanceRulesTest, "Evs.Game.Mercenary.Acceptance.Rules", EvsMercenaryAcceptance::MercFlags)
bool FEvsMercenaryAcceptanceRulesTest::RunTest(const FString& Parameters)
{
	using namespace EvsMercenaryAcceptance;
	// 攻撃にあたる行動は付いていくへ。回復・治療・待機・下がる・付いていくはそのまま。
	for (const EEvsAction Attack : { EEvsAction::AttackNearest, EEvsAction::AttackWeakest, EEvsAction::CastSpell, EEvsAction::BuffAllies })
	{
		TestEqual(FString::Printf(TEXT("攻撃にあたる行動 %d は付いていくになる"), static_cast<int32>(Attack)), EvsBehavior::StandDownAction(Attack), EEvsAction::FollowLeader);
	}
	for (const EEvsAction Kept : { EEvsAction::HealWeakestAlly, EEvsAction::CureAlly, EEvsAction::HoldPosition, EEvsAction::Retreat, EEvsAction::FollowLeader, EEvsAction::None })
	{
		TestEqual(FString::Printf(TEXT("行動 %d はそのまま"), static_cast<int32>(Kept)), EvsBehavior::StandDownAction(Kept), Kept);
	}
	// 名簿：主人公 1・物語の仲間 2・戦える傭兵 1・倒れた傭兵 1。
	FEvsPartyRoster Roster;
	Roster.Members = { MercMember(1, true, false), MercMember(2, false, false), MercMember(3, false, false), MercMember(10, false, true), MercMember(11, false, true, EEvsMemberState::Down) };
	int32 Mercenaries = 0;
	const TSet<int32> StandDown = EvsBattleCommand::MercenaryStandDown(Roster, Mercenaries);
	TestEqual(TEXT("戦える傭兵は 1 人（倒れた傭兵は数えない）"), Mercenaries, 1);
	TestTrue(TEXT("下がるのは物語の仲間 2 人だけ（主人公と傭兵は入らない）"), StandDown.Num() == 2 && StandDown.Contains(2) && StandDown.Contains(3));
	// 傭兵がいなければ 0 人。
	Roster.Members = { MercMember(1, true, false), MercMember(2, false, false) };
	EvsBattleCommand::MercenaryStandDown(Roster, Mercenaries);
	TestEqual(TEXT("傭兵がいなければ 0 人"), Mercenaries, 0);
	return true;
}

// ゲームの中で：下がる人は敵が目の前でも攻撃を選ばず付いていき、傭兵は攻撃する。モードを抜けると、下がっていた人も攻撃に戻る。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMercenaryAcceptanceWorldTest, "Evs.Game.Mercenary.Acceptance.World", EvsMercenaryAcceptance::MercFlags)
bool FEvsMercenaryAcceptanceWorldTest::RunTest(const FString& Parameters)
{
	using EvsTestTiming::FrameSec;
	FTestWorldWrapper Wrapper;
	if (!TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)) ||
		!TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithEveryone(Wrapper)))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	UWorld* World = Wrapper.GetTestWorld();
	UEvsUnitSubsystem* Units = World->GetSubsystem<UEvsUnitSubsystem>();
	UEvsBattleSubsystem* Battle = World->GetSubsystem<UEvsBattleSubsystem>();
	AEvsGameMode* GameMode = World->GetAuthGameMode<AEvsGameMode>();
	const UEvsMasterDataSubsystem* Master = World->GetGameInstance()->GetSubsystem<UEvsMasterDataSubsystem>();
	int32 GruntIndex = INDEX_NONE;
	const FEvsUnitTypeDef* Grunt = Master ? Master->Get().FindUnitType(TEXT("enemy_grunt"), &GruntIndex) : nullptr;
	if (!TestNotNull(TEXT("人物の仕組み"), Units) || !TestNotNull(TEXT("戦闘の仕組み"), Battle) || !TestNotNull(TEXT("進行役"), GameMode) || !TestNotNull(TEXT("敵の種類"), Grunt))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	// 試験の名簿には傭兵がいないので、「ようへい」は理由を出して入らない。
	FString Message;
	TestFalse(FString::Printf(TEXT("傭兵がいなければ、ようへいモードに入らない（%s）"), *Message), GameMode->ExecuteBattleCommand(EEvsBattleCommand::Mercenary, Message));
	TestTrue(FString::Printf(TEXT("入れない理由を出す（%s）"), *Message), Message.Contains(TEXT("ようへいが いない")) && !Battle->IsMercenaryMode());

	// 場面のデータから遠い所（2km 先）に、物語の仲間（人物 901）・傭兵（人物 902）と、その目の前の動かない敵。
	const FVector Here(200000.0, 0.0, 0.0);
	Units->SetLeaderLocation(Here + FVector(-300.0, 0.0, 0.0));
	FEvsBehaviorProgram AttackOnly;
	AttackOnly.Name = TEXT("merc_accept_attack");
	{
		FEvsBehaviorBlock Attack;
		Attack.Id = 1;
		Attack.Kind = EEvsBlockKind::Action;
		Attack.Action = EEvsAction::AttackNearest;
		AttackOnly.Root = { 1 };
		AttackOnly.Blocks = { Attack };
	}
	TArray<FString> Errors;
	const int32 ProgramIndex = Units->RegisterBehaviorProgram(AttackOnly, Errors);
	auto SpawnAt = [Units, GruntIndex](EEvsTeam Team, int32 PersonId, const FVector& At)
	{
		FEvsUnitSpawnParams Params;
		Params.Team = Team;
		Params.TypeIndex = GruntIndex;
		Params.PersonId = PersonId;
		Params.Location = At;
		Params.MaxHp = 1000000.f;
		Params.Attack = 0.f;
		Params.SpeedCm = 0.f;
		return Units->SpawnUnit(Params);
	};
	const int32 Story = SpawnAt(EEvsTeam::Ally, 901, Here + FVector(0.0, -100.0, 0.0));
	const int32 Merc = SpawnAt(EEvsTeam::Ally, 902, Here + FVector(0.0, 100.0, 0.0));
	const int32 Enemy = SpawnAt(EEvsTeam::Enemy, 0, Here + FVector(150.0, 0.0, 0.0));
	if (!TestTrue(TEXT("攻撃だけのプログラムを登録できる"), ProgramIndex != INDEX_NONE) || !TestTrue(TEXT("人物を出せる"), Story != 0 && Merc != 0 && Enemy != 0))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	Units->SetUnitProgram(Story, ProgramIndex);
	Units->SetUnitProgram(Merc, ProgramIndex);
	auto ActionOf = [Units](int32 UnitId)
	{
		EEvsAction Action = EEvsAction::None;
		int32 BlockId = 0;
		Units->GetUnitAction(UnitId, Action, BlockId);
		return Action;
	};
	auto Tick = [&Wrapper](float Sec)
	{
		for (float T = 0.f; T < Sec; T += FrameSec)
		{
			Wrapper.TickTestWorld(FrameSec);
		}
	};
	Tick(0.5f);
	TestTrue(TEXT("ふだんは、物語の仲間も傭兵も目の前の敵を攻撃する"), ActionOf(Story) == EEvsAction::AttackNearest && ActionOf(Merc) == EEvsAction::AttackNearest);

	// ようへいモード：物語の仲間（901）を下がらせる。
	Battle->EnterMercenaryMode({ 901 });
	Tick(0.5f);
	TestTrue(TEXT("ようへいモードの印が立つ"), Battle->IsMercenaryMode());
	TestEqual(TEXT("下がる物語の仲間は、敵が目の前でも付いていく"), ActionOf(Story), EEvsAction::FollowLeader);
	TestEqual(TEXT("傭兵は攻撃を続ける"), ActionOf(Merc), EEvsAction::AttackNearest);

	// 抜けると、下がっていた人も攻撃に戻る。
	Battle->ExitMercenaryMode();
	Tick(0.5f);
	TestTrue(TEXT("抜けると、下がる人の一覧は空"), Units->GetStandDownPersons().Num() == 0 && !Battle->IsMercenaryMode());
	TestEqual(TEXT("抜けると、物語の仲間も攻撃に戻る"), ActionOf(Story), EEvsAction::AttackNearest);

	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

#endif
