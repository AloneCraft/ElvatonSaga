// 戦闘の出来事の知らせ（当たった・被弾・魔法。音へ渡す出口）の試験。
// 確かめるのは外から見える結果だけ：知らせが配られる種類と回数。同じコマの同じ種類は 1 回にまとまる（毎コマ大量には出ない）。
#include "EvsAcceptanceCommon.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsCeFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	struct FCeCounter
	{
		int32 Counts[static_cast<int32>(EEvsCombatEvent::Count)] = {};
		int32 Get(EEvsCombatEvent Kind) const { return Counts[static_cast<int32>(Kind)]; }
	};

	// 動かない術者（攻撃 40・威力 1・待ち時間 30 秒＝1 回だけ唱える）。範囲 4m。
	FEvsUnitSpawnParams CeCaster(EEvsTeam Team, int32 CastIndex)
	{
		FEvsUnitSpawnParams Caster = EvsAcc::Unit(Team, 0.0, 0.0, CastIndex);
		Caster.MaxHp = 1000.f;
		Caster.Attack = 40.f;
		Caster.SpellPower = 1.f;
		Caster.SpellRadiusCm = 400.f;
		Caster.SpellRangeCm = 3000.f;
		Caster.SpellCooldownSec = 30.f;
		Caster.SpeedCm = 0.f;
		return Caster;
	}

	// 術者（CasterTeam）が、1000cm 先にまとまっている相手 3 人へ 1 回だけ魔法を唱え、当たるまで進める。配られた知らせを数える。
	FCeCounter CeRun(EvsAcc::FWorld& World, UEvsUnitSubsystem& Units, int32 CastIndex, int32 IdleIndex, EEvsTeam CasterTeam)
	{
		const EEvsTeam Foe = CasterTeam == EEvsTeam::Ally ? EEvsTeam::Enemy : EEvsTeam::Ally;
		Units.DespawnAllUnits();
		Units.SpawnUnit(CeCaster(CasterTeam, CastIndex));
		for (const double Y : { -100.0, 0.0, 100.0 })
		{
			FEvsUnitSpawnParams Dummy = EvsAcc::Unit(Foe, 1000.0, Y, IdleIndex);
			Dummy.MaxHp = 1000.f;
			Units.SpawnUnit(Dummy);
		}
		FCeCounter Counter;
		const FDelegateHandle Handle = Units.OnCombatEvent.AddLambda([&Counter](EEvsCombatEvent Kind)
		{
			++Counter.Counts[static_cast<int32>(Kind)];
		});
		for (int32 Frame = 0; Frame < 60 * 8; ++Frame)
		{
			World.Tick(1);
		}
		Units.OnCombatEvent.Remove(Handle);
		return Counter;
	}
}

// 魔法を唱えると Spell が 1 回。味方の魔法が敵 3 人に同じコマで当たっても EnemyHit は 1 回にまとまり、AllyHurt は出ない。
// 敵の魔法が味方 3 人に当たると AllyHurt が 1 回で、EnemyHit は出ない。知らせは Tick の外では配られず、何も起きなければ出ない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsCombatEventTest, "Evs.Mass.CombatEvent", EvsCeFlags)
bool FEvsCombatEventTest::RunTest(const FString& Parameters)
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
	const int32 CastIndex = EvsAcc::Register(*Units, EvsAcc::OneAction(TEXT("ce_cast"), EEvsAction::CastSpell));
	const int32 IdleIndex = EvsAcc::Register(*Units, EvsAcc::OneAction(TEXT("ce_idle"), EEvsAction::HoldPosition));
	if (!TestTrue(TEXT("行動プログラムを登録できる"), CastIndex != INDEX_NONE && IdleIndex != INDEX_NONE))
	{
		return false;
	}

	const FCeCounter AllyCast = CeRun(World, *Units, CastIndex, IdleIndex, EEvsTeam::Ally);
	TestEqual(TEXT("味方の魔法：Spell は 1 回"), AllyCast.Get(EEvsCombatEvent::Spell), 1);
	TestEqual(TEXT("味方の魔法：敵 3 人に同じコマで当たっても EnemyHit は 1 回にまとまる"), AllyCast.Get(EEvsCombatEvent::EnemyHit), 1);
	TestEqual(TEXT("味方の魔法：AllyHurt は出ない"), AllyCast.Get(EEvsCombatEvent::AllyHurt), 0);

	const FCeCounter EnemyCast = CeRun(World, *Units, CastIndex, IdleIndex, EEvsTeam::Enemy);
	TestEqual(TEXT("敵の魔法：Spell は 1 回"), EnemyCast.Get(EEvsCombatEvent::Spell), 1);
	TestEqual(TEXT("敵の魔法：味方 3 人に当たっても AllyHurt は 1 回にまとまる"), EnemyCast.Get(EEvsCombatEvent::AllyHurt), 1);
	TestEqual(TEXT("敵の魔法：EnemyHit は出ない"), EnemyCast.Get(EEvsCombatEvent::EnemyHit), 0);

	// 何も起きないとき（術者がいない）は、何も配られない。
	Units->DespawnAllUnits();
	FCeCounter Quiet;
	const FDelegateHandle Handle = Units->OnCombatEvent.AddLambda([&Quiet](EEvsCombatEvent Kind) { ++Quiet.Counts[static_cast<int32>(Kind)]; });
	World.Tick(60);
	Units->OnCombatEvent.Remove(Handle);
	TestTrue(TEXT("何も起きなければ何も配られない"), Quiet.Get(EEvsCombatEvent::Spell) == 0 && Quiet.Get(EEvsCombatEvent::EnemyHit) == 0 && Quiet.Get(EEvsCombatEvent::AllyHurt) == 0);
	return true;
}

// 出来事の場所（DEC-345(15)）：同じコマに 2 か所で起きたら、主人公に近い方を残す。場所なしで記したものは、場所を持たない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsCombatEventLocationTest, "Evs.Mass.CombatEventLocation", EvsCeFlags)
bool FEvsCombatEventLocationTest::RunTest(const FString& Parameters)
{
	EvsAcc::FWorld World;
	if (!TestTrue(TEXT("試験用のワールドを開始できる"), World.Start()))
	{
		World.Wrapper.ForwardErrorMessages(this);
		return false;
	}
	UEvsUnitSubsystem* Units = World.Units();
	Units->SetLeaderLocation(FVector::ZeroVector);
	int32 Broadcasts = 0;
	const FDelegateHandle Handle = Units->OnCombatEvent.AddLambda([&Broadcasts](EEvsCombatEvent) { ++Broadcasts; });
	Units->NoteCombatEventAt(EEvsCombatEvent::EnemyHit, FVector(3000.0, 0.0, 0.0));
	Units->NoteCombatEventAt(EEvsCombatEvent::EnemyHit, FVector(1000.0, 0.0, 0.0));
	Units->NoteCombatEventAt(EEvsCombatEvent::EnemyHit, FVector(2000.0, 0.0, 0.0));
	World.Tick(1);
	FVector At;
	TestEqual(TEXT("1 回にまとまる"), Broadcasts, 1);
	TestTrue(TEXT("主人公に近い 10m の方の場所"), Units->GetCombatEventLocation(EEvsCombatEvent::EnemyHit, At) && At.Equals(FVector(1000.0, 0.0, 0.0)));
	Units->NoteCombatEvent(EEvsCombatEvent::EnemyHit);
	World.Tick(1);
	TestFalse(TEXT("場所なしで記したら、場所を持たない"), Units->GetCombatEventLocation(EEvsCombatEvent::EnemyHit, At));
	Units->OnCombatEvent.Remove(Handle);

	// 魔法と被害は、起きた場所を持つ。
	const int32 CastIndex = EvsAcc::Register(*Units, EvsAcc::OneAction(TEXT("cel_cast"), EEvsAction::CastSpell));
	const int32 IdleIndex = EvsAcc::Register(*Units, EvsAcc::OneAction(TEXT("cel_idle"), EEvsAction::HoldPosition));
	CeRun(World, *Units, CastIndex, IdleIndex, EEvsTeam::Ally);
	TestTrue(TEXT("魔法は、唱えた人（原点）の場所"), Units->GetCombatEventLocation(EEvsCombatEvent::Spell, At) && FVector2D(At).Size() < 200.0);
	TestTrue(TEXT("当たった音は、受けた敵（10m 先）の場所"), Units->GetCombatEventLocation(EEvsCombatEvent::EnemyHit, At) && FMath::Abs(At.X - 1000.0) < 200.0);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
