// まだ気づいていない敵（DEC-397(6)）の試験：近づくか傷つけるまで、敵も味方も手を出さない。
// 注意：まとめ読み込みで名前がぶつからないよう、補助の名前には Una の頭を付ける。
#include "EvsAcceptanceCommon.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags UnaFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	// 8m まで気づかない敵（種類の気づく距離は 35m）。
	FEvsUnitSpawnParams UnaFoe(int32 Behavior, float UnawareCm)
	{
		FEvsUnitSpawnParams Foe = EvsAcc::Unit(EEvsTeam::Enemy, 0.0, 0.0, Behavior);
		Foe.MaxHp = 1000.f;
		Foe.AggroCm = 3500.f;
		Foe.UnawareAggroCm = UnawareCm;
		return Foe;
	}

	// 動かず、25m まで届く矢を 1 秒おきに撃つ味方。
	FEvsUnitSpawnParams UnaArcher(double X, double Y, int32 Behavior)
	{
		FEvsUnitSpawnParams Archer = EvsAcc::Unit(EEvsTeam::Ally, X, Y, Behavior);
		Archer.MaxHp = 1000.f;
		Archer.RangeCm = 2500.f;
		Archer.SpeedCm = 0.f;
		return Archer;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsUnawareRuleTest, "Evs.Mass.Unaware.Rule", UnaFlags)
bool FEvsUnawareRuleTest::RunTest(const FString& Parameters)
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
	const int32 Attack = EvsAcc::Register(*Units, EvsAcc::OneAction(TEXT("una_attack"), EEvsAction::AttackNearest));
	const int32 Idle = EvsAcc::Register(*Units, EvsAcc::OneAction(TEXT("una_idle"), EEvsAction::HoldPosition));

	// (1) 11m：だれも攻撃しない。(2) 7m に入ると、敵が動き、離れた味方も戦う。
	Units->DespawnAllUnits();
	const int32 FoeId = Units->SpawnUnit(UnaFoe(Attack, 800.f));
	const int32 NearId = Units->SpawnUnit(UnaArcher(1100.0, 0.0, Attack));
	const int32 FarId = Units->SpawnUnit(UnaArcher(0.0, 1100.0, Attack));
	World.Tick(60 * 5);
	TestTrue(TEXT("(1) 11m では、5 秒たってもだれも傷つかない"), EvsAcc::HpLost(*Units, FoeId) == 0.f && EvsAcc::HpLost(*Units, NearId) == 0.f && EvsAcc::HpLost(*Units, FarId) == 0.f);
	TestTrue(TEXT("(1) 敵は動かない"), EvsAcc::LocationOf(*Units, FoeId).Size2D() < 10.0);
	Units->SetUnitLocation(NearId, FVector(700.0, 0.0, 0.0));
	World.Tick(60 * 4);
	TestTrue(FString::Printf(TEXT("(2) 7m に入ると、敵が動く（%.0fcm）"), EvsAcc::LocationOf(*Units, FoeId).Size2D()), EvsAcc::LocationOf(*Units, FoeId).Size2D() > 100.0);
	TestTrue(TEXT("(2) 味方も戦い、敵も殴る"), EvsAcc::HpLost(*Units, FoeId) > 0.f && EvsAcc::HpLost(*Units, NearId) > 0.f);

	// (3) 20m から矢を 1 本当てると、目を覚まして向かってくる。号令で指した敵は、気づいていなくても狙える。
	Units->DespawnAllUnits();
	const int32 SleepId = Units->SpawnUnit(UnaFoe(Attack, 800.f));
	FEvsUnitSpawnParams Sniper = UnaArcher(2000.0, 0.0, Attack);
	Sniper.PersonId = 101;
	Sniper.IntervalSec = 60.f;
	Units->SpawnUnit(Sniper);
	Units->SetPersonOrders({ { 101, EEvsPartyOrder::Attack } });
	World.Tick(60 * 2);
	TestTrue(TEXT("(3) 指さなければ、撃たない"), EvsAcc::HpLost(*Units, SleepId) == 0.f && EvsAcc::LocationOf(*Units, SleepId).Size2D() < 10.0);
	TestTrue(TEXT("(3) 気づいていない敵を、狙う敵に指せる"), Units->SetPersonFocus(101, SleepId));
	World.Tick(60 * 4);
	TestTrue(FString::Printf(TEXT("(3) 矢は 1 本（被害 %.1f）"), EvsAcc::HpLost(*Units, SleepId)), EvsAcc::InRange(EvsAcc::HpLost(*Units, SleepId), 1.f, 15.f));
	TestTrue(FString::Printf(TEXT("(3) 敵が目を覚まして向かってくる（%.0fcm）"), EvsAcc::LocationOf(*Units, SleepId).X), EvsAcc::LocationOf(*Units, SleepId).X > 100.0);
	Units->SetPersonOrders({});

	// (4) ふつうの敵は、いままでどおり 30m で味方に狙われる。
	Units->DespawnAllUnits();
	FEvsUnitSpawnParams Plain = UnaFoe(Idle, 0.f);
	Plain.SpeedCm = 0.f;
	Units->SpawnUnit(Plain);
	const int32 WalkerId = Units->SpawnUnit(EvsAcc::Unit(EEvsTeam::Ally, 2950.0, 0.0, Attack));
	Units->SetLeaderLocation(FVector(2950.0, 0.0, 0.0));
	World.Tick(60 * 3);
	TestTrue(FString::Printf(TEXT("(4) ふつうの敵へは、味方が自分から向かう（%.0fcm）"), EvsAcc::LocationOf(*Units, WalkerId).X), EvsAcc::LocationOf(*Units, WalkerId).X < 2500.0);
	Units->DespawnAllUnits();
	return true;
}

#endif
