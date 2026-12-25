// 魔法だけに使う強さ（FEvsSpellFragment::SpellAttack）と、攻撃の強さが 0 の人が体当たりをしないこと（DEC-442）の試験。
// 注意：まとめ読み込みで名前がぶつからないよう、補助の名前には Spa の頭を付ける。
#include "EvsAcceptanceCommon.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags SpaFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	// 動かず、何もしない味方。
	FEvsUnitSpawnParams SpaDummy(double X, double Y, int32 Idle)
	{
		FEvsUnitSpawnParams Dummy = EvsAcc::Unit(EEvsTeam::Ally, X, Y, Idle);
		Dummy.MaxHp = 100000.f;
		Dummy.Attack = 0.f;
		Dummy.SpeedCm = 0.f;
		return Dummy;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsSpellAttackDamageTest, "Evs.Mass.SpellAttack.Damage", SpaFlags)
bool FEvsSpellAttackDamageTest::RunTest(const FString& Parameters)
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
	const int32 Cast = EvsAcc::Register(*Units, EvsAcc::OneAction(TEXT("spa_cast"), EEvsAction::CastSpell));
	const int32 Idle = EvsAcc::Register(*Units, EvsAcc::OneAction(TEXT("spa_idle"), EEvsAction::HoldPosition));

	// 威力 2 の魔法を 1 回、守り 100 の相手へ当てたときの被害。ゆらぎは毎回同じ。
	auto Hit = [&](float Attack, float SpellAttack)
	{
		Units->DespawnAllUnits();
		Units->SpellCastCount = 0;
		Units->DamageRandom = FRandomStream(7);
		FEvsUnitSpawnParams Caster = EvsAcc::Unit(EEvsTeam::Enemy, 0.0, 0.0, Cast);
		Caster.Attack = Attack;
		Caster.SpellAttack = SpellAttack;
		Caster.SpellPower = 2.f;
		Caster.SpellRadiusCm = 100.f;
		Caster.SpellRangeCm = 3000.f;
		Caster.SpellCooldownSec = 30.f;
		Caster.SpeedCm = 0.f;
		Units->SpawnUnit(Caster);
		FEvsUnitSpawnParams Target = SpaDummy(1000.0, 0.0, Idle);
		Target.Defense = 100.f;
		const int32 TargetId = Units->SpawnUnit(Target);
		World.Tick(60 * 3);
		TestEqual(TEXT("魔法は 1 回だけ唱えた"), Units->SpellCastCount, 1);
		return EvsAcc::HpLost(*Units, TargetId);
	};
	const float Plain = Hit(40.f, 0.f);
	TestTrue(FString::Printf(TEXT("魔法の強さが無ければ、攻撃 40 で計算する（36〜44。%.0f）"), Plain), EvsAcc::InRange(Plain, 36.f, 44.f));
	const float Strong = Hit(40.f, 120.f);
	TestTrue(FString::Printf(TEXT("魔法の強さ 120 があれば、そちらで計算する（108〜132。%.0f）"), Strong), EvsAcc::InRange(Strong, 108.f, 132.f));
	const float OnlySpell = Hit(0.f, 120.f);
	TestTrue(FString::Printf(TEXT("攻撃が 0 でも、魔法の強さだけで当たる（108〜132。%.0f）"), OnlySpell), EvsAcc::InRange(OnlySpell, 108.f, 132.f));
	TestEqual(TEXT("どちらも 0 なら、被害は無い"), Hit(0.f, 0.f), 0.f);
	Units->DespawnAllUnits();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsSpellAttackNoTouchTest, "Evs.Mass.SpellAttack.NoTouch", SpaFlags)
bool FEvsSpellAttackNoTouchTest::RunTest(const FString& Parameters)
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
	const int32 Attack = EvsAcc::Register(*Units, EvsAcc::OneAction(TEXT("spa_attack"), EEvsAction::AttackNearest));
	const int32 Idle = EvsAcc::Register(*Units, EvsAcc::OneAction(TEXT("spa_idle"), EEvsAction::HoldPosition));

	// 触れる近さに 10 秒。相手は速いので、体当たりが出ていれば、何度かよける。
	auto Touch = [&](float AttackPower, float MeleeAttack, bool& bOutDodged)
	{
		Units->DespawnAllUnits();
		Units->EvadeRandom = FRandomStream(3);
		bOutDodged = false;
		FEvsUnitSpawnParams Foe = EvsAcc::Unit(EEvsTeam::Enemy, 0.0, 0.0, Attack);
		Foe.Attack = AttackPower;
		Foe.MeleeAttack = MeleeAttack;
		Foe.HitPoisonLevel = 6;
		Foe.SpeedCm = 0.f;
		Units->SpawnUnit(Foe);
		FEvsUnitSpawnParams Target = SpaDummy(130.0, 0.0, Idle);
		Target.Agility = 1000.f;
		const int32 TargetId = Units->SpawnUnit(Target);
		for (int32 Frame = 0; Frame < 60 * 10; ++Frame)
		{
			World.Tick(1);
			bOutDodged |= Units->IsUnitDodging(TargetId);
		}
		return EvsAcc::HpLost(*Units, TargetId) + Units->GetUnitPoisonLevel(TargetId);
	};
	bool bDodged = false;
	TestTrue(TEXT("対照：攻撃 10 の敵は、体当たりを当てる"), Touch(10.f, 0.f, bDodged) > 0.f);
	TestTrue(TEXT("対照：速い相手は、体当たりをよけることがある"), bDodged);
	TestEqual(TEXT("攻撃 0 の敵は、触れても被害も毒も与えない"), Touch(0.f, 0.f, bDodged), 0.f);
	TestFalse(TEXT("攻撃 0 の敵に、相手はよける動きをしない（体当たりそのものが無い）"), bDodged);
	TestTrue(TEXT("近くの攻撃（剣）だけを持つ人は、いままでどおり当てる"), Touch(0.f, 10.f, bDodged) > 0.f);
	Units->DespawnAllUnits();
	return true;
}

#endif
