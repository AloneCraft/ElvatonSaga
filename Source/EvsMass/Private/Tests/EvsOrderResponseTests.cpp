// 号令と回復が、決めた時間のうちに行動へ現れるかの試験（DEC-348 の【仮】の目安：号令は 0.5 秒以内、回復は 1 秒以内）。
// 測るのはゲームの中の時間（1/60 秒ずつ進める）。実際の処理時間の長さでは落とさない（DEC-259(6)）。
#include "EvsAcceptanceCommon.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsOrderResponseFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
	constexpr int32 OrFramesPerSec = 60;

	// 仲間の行動プログラム：待機の号令ならその場に残り、攻撃の号令なら 30m 以内の敵を攻め、それ以外は付いていく（GameData の仲間のプログラムと同じ形）。
	FEvsBehaviorProgram OrCompanionProgram()
	{
		auto If = [](int32 Id, EEvsCondition Condition, float Param, TArray<int32> Then, TArray<int32> Else)
		{
			FEvsBehaviorBlock Block;
			Block.Id = Id;
			Block.Kind = EEvsBlockKind::If;
			Block.Condition = Condition;
			Block.Param = Param;
			Block.Then = MoveTemp(Then);
			Block.Else = MoveTemp(Else);
			return Block;
		};
		auto Do = [](int32 Id, EEvsAction Action)
		{
			FEvsBehaviorBlock Block;
			Block.Id = Id;
			Block.Kind = EEvsBlockKind::Action;
			Block.Action = Action;
			return Block;
		};
		FEvsBehaviorProgram Program;
		Program.Name = TEXT("or_companion");
		Program.Root = { 1 };
		Program.Blocks = {
			If(1, EEvsCondition::OrderIs, static_cast<float>(EEvsPartyOrder::Hold), { 2 }, { 3 }),
			Do(2, EEvsAction::HoldPosition),
			If(3, EEvsCondition::OrderIs, static_cast<float>(EEvsPartyOrder::Attack), { 4 }, { 6 }),
			If(4, EEvsCondition::EnemyWithin, 30.f, { 5 }, { 6 }),
			Do(5, EEvsAction::AttackNearest),
			Do(6, EEvsAction::FollowLeader),
		};
		return Program;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsOrderResponseTest, "Evs.Mass.Sim.OrderResponse", EvsOrderResponseFlags)
bool FEvsOrderResponseTest::RunTest(const FString& Parameters)
{
	EvsAcc::FWorld World;
	if (!TestTrue(TEXT("試験用のワールドを開始できる"), World.Start()))
	{
		World.Wrapper.ForwardErrorMessages(this);
		return false;
	}
	UEvsUnitSubsystem* Units = World.Units();
	if (!TestNotNull(TEXT("人物のサブシステムがある"), Units))
	{
		return false;
	}
	const int32 CompanionIndex = EvsAcc::Register(*Units, OrCompanionProgram());
	const int32 IdleIndex = EvsAcc::Register(*Units, EvsAcc::OneAction(TEXT("or_idle"), EEvsAction::HoldPosition));
	const int32 HealerIndex = EvsAcc::Register(*Units, EvsAcc::ConditionOr(TEXT("or_healer"), EEvsCondition::AllyHpBelow, 50.f, EEvsAction::HealWeakestAlly, EEvsAction::HoldPosition));
	if (!TestTrue(TEXT("行動プログラムを登録できる"), CompanionIndex != INDEX_NONE && IdleIndex != INDEX_NONE && HealerIndex != INDEX_NONE))
	{
		return false;
	}

	// (1) 仲間 100 人・敵 200 体（誰も倒れない）。号令を変えてから、全員の行動が変わるまでの時間。
	const int32 CompanionCount = 100;
	const int32 EnemyCount = 200;
	TArray<int32> Companions;
	for (int32 I = 0; I < CompanionCount; ++I)
	{
		FEvsUnitSpawnParams Params = EvsAcc::Unit(EEvsTeam::Ally, 120.0 * (I / 10), 120.0 * (I % 10), CompanionIndex);
		Params.PersonId = 1000 + I;
		Params.MaxHp = 1.0e6f;
		Companions.Add(Units->SpawnUnit(Params));
	}
	for (int32 I = 0; I < EnemyCount; ++I)
	{
		FEvsUnitSpawnParams Params = EvsAcc::Unit(EEvsTeam::Enemy, 2000.0 + 120.0 * (I / 20), -600.0 + 120.0 * (I % 20), IdleIndex);
		Params.MaxHp = 1.0e6f;
		Units->SpawnUnit(Params);
	}
	Units->SetPartyOrder(EEvsPartyOrder::Follow);
	World.Tick(OrFramesPerSec);

	struct FStep
	{
		EEvsPartyOrder Order;
		EEvsAction Action;
		const TCHAR* Name;
	};
	const FStep Steps[] = {
		{ EEvsPartyOrder::Attack, EEvsAction::AttackNearest, TEXT("攻撃") },
		{ EEvsPartyOrder::Hold, EEvsAction::HoldPosition, TEXT("待機") },
		{ EEvsPartyOrder::Follow, EEvsAction::FollowLeader, TEXT("追従") },
		{ EEvsPartyOrder::Guard, EEvsAction::GuardLeader, TEXT("守れ") },
		{ EEvsPartyOrder::Attack, EEvsAction::AttackNearest, TEXT("攻撃（もう一度）") },
	};
	const int32 OrderLimit = OrFramesPerSec / 2;	// 0.5 秒
	for (const FStep& Step : Steps)
	{
		Units->SetPartyOrder(Step.Order);
		int32 Frames = 0;
		int32 Changed = 0;
		while (Changed < CompanionCount && Frames < OrFramesPerSec * 3)
		{
			World.Tick(1);
			++Frames;
			Changed = 0;
			for (const int32 Id : Companions)
			{
				Changed += EvsAcc::ActionOf(*Units, Id) == Step.Action ? 1 : 0;
			}
		}
		TestEqual(FString::Printf(TEXT("(1) 号令「%s」に全員が従う"), Step.Name), Changed, CompanionCount);
		TestTrue(FString::Printf(TEXT("(1) 号令「%s」から 0.5 秒以内に、全員の行動が変わる（%d コマ＝%.2f 秒）"), Step.Name, Frames, Frames / static_cast<float>(OrFramesPerSec)), Frames <= OrderLimit);
		World.Tick(20);
	}

	// 1 人だけへの号令も、同じ時間のうちに現れる。ほかの人は変わらない。
	Units->SetPersonOrders({ { 1000, EEvsPartyOrder::Hold } });
	int32 OneFrames = 0;
	while (EvsAcc::ActionOf(*Units, Companions[0]) != EEvsAction::HoldPosition && OneFrames < OrFramesPerSec * 3)
	{
		World.Tick(1);
		++OneFrames;
	}
	TestTrue(FString::Printf(TEXT("(1) 1 人への号令も 0.5 秒以内（%d コマ）"), OneFrames), OneFrames <= OrderLimit);
	TestEqual(TEXT("(1) ほかの人は攻撃のまま"), EvsAcc::ActionOf(*Units, Companions[1]), EEvsAction::AttackNearest);

	// (2) 味方の体力が条件（50% 未満）を下回ってから、支援役が回復するまでの時間。探す間隔のどこで傷ついても間に合うよう、ずらして 6 回測る。
	Units->DespawnAllUnits();
	FEvsUnitSpawnParams Healer = EvsAcc::Unit(EEvsTeam::Ally, 0.0, 0.0, HealerIndex);
	Healer.HealPower = 1000.f;
	Healer.HealCooldownSec = 1.f;
	Healer.RangeCm = 1500.f;
	const int32 HealerId = Units->SpawnUnit(Healer);
	const int32 PatientId = Units->SpawnUnit(EvsAcc::Unit(EEvsTeam::Ally, 400.0, 0.0, IdleIndex));
	World.Tick(OrFramesPerSec);
	TestEqual(TEXT("(2) 誰も傷ついていなければ、支援役は待機"), EvsAcc::ActionOf(*Units, HealerId), EEvsAction::HoldPosition);
	for (int32 Round = 0; Round < 6; ++Round)
	{
		World.Tick(OrFramesPerSec * 2 + Round * 5);	// 前の回復の待ち時間（1 秒）を終え、測り始めるコマをずらす
		FEvsDamageRequest Hurt;
		if (!TestTrue(TEXT("(2) 実体を引ける"), Units->GetUnitEntityHandle(PatientId, Hurt.Target)))
		{
			return false;
		}
		Hurt.Input.Attack = 60.f;
		Hurt.bFixedDamage = true;
		Units->DamageRequests.Add(Hurt);
		World.Tick(1);
		TestTrue(TEXT("(2) 体力が 50% を下回った"), EvsAcc::HpOf(*Units, PatientId) < 50.f);
		int32 ActionFrames = 0;
		int32 HealFrames = 0;
		for (int32 Frame = 1; Frame <= OrFramesPerSec * 3 && HealFrames == 0; ++Frame)
		{
			World.Tick(1);
			if (ActionFrames == 0 && EvsAcc::ActionOf(*Units, HealerId) == EEvsAction::HealWeakestAlly)
			{
				ActionFrames = Frame;
			}
			if (EvsAcc::HpOf(*Units, PatientId) >= 100.f)
			{
				HealFrames = Frame;
			}
		}
		TestTrue(FString::Printf(TEXT("(2) %d 回目：1 秒以内に回復の行動を始める（%d コマ）"), Round + 1, ActionFrames), ActionFrames > 0 && ActionFrames <= OrFramesPerSec);
		TestTrue(FString::Printf(TEXT("(2) %d 回目：1 秒以内に体力が戻る（%d コマ）"), Round + 1, HealFrames), HealFrames > 0 && HealFrames <= OrFramesPerSec);
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
