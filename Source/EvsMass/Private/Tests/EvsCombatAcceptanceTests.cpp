// 戦闘の被害・状態・回避・回復・支援の受入の試験。仕様書 07.02・05・06・07・08・12・13 の下位仕様にある受入条件案のうち、
// いまの実装（DEC-201：防御と回避のボタンは廃止、回避は速さで外れる方式、状態は毒・ストップ・強化）で外から確かめられるものを確かめる。
// 採用していない案（防御の構え・回避の資源・部隊移籍・戦闘不能者への復帰要求など）は、ここでは確かめない。
// すでに既存の試験で確かめているもの（Evs.Mass.Combat.Damage・Sim.Heal・Sim.SupportCureBuff・Sim.Evade・Sim.PoisonName・
// Sim.DeathGaze・Sim.MonsterTraits）は重ねず、足りない所だけを足す。
// 注意：同じ名前の入れ物が他の試験のファイルとぶつからないよう（まとめ読み込みのため）、このファイルの補助には Cb の頭を付ける。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "HAL/IConsoleManager.h"
#include "Engine/World.h"
#include "EvsBehavior.h"
#include "EvsCombatMath.h"
#include "EvsMonsterTraits.h"
#include "EvsUnitSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsCombatAcceptFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	FEvsBehaviorBlock CbIf(int32 Id, EEvsCondition Condition, float Param, TArray<int32> Then, TArray<int32> Else)
	{
		FEvsBehaviorBlock Block;
		Block.Id = Id;
		Block.Kind = EEvsBlockKind::If;
		Block.Condition = Condition;
		Block.Param = Param;
		Block.Then = MoveTemp(Then);
		Block.Else = MoveTemp(Else);
		return Block;
	}

	FEvsBehaviorBlock CbAction(int32 Id, EEvsAction Action)
	{
		FEvsBehaviorBlock Block;
		Block.Id = Id;
		Block.Kind = EEvsBlockKind::Action;
		Block.Action = Action;
		return Block;
	}

	FEvsBehaviorProgram CbSingleAction(const TCHAR* Name, EEvsAction Action)
	{
		FEvsBehaviorProgram Program;
		Program.Name = Name;
		Program.Root = { 1 };
		Program.Blocks = { CbAction(1, Action) };
		return Program;
	}

	// 「条件が成り立てば行動、そうでなければ待機」。
	FEvsBehaviorProgram CbIfThenHold(const TCHAR* Name, EEvsCondition Condition, float Param, EEvsAction Action)
	{
		FEvsBehaviorProgram Program;
		Program.Name = Name;
		Program.Root = { 1, 3 };
		Program.Blocks = { CbIf(1, Condition, Param, { 2 }, {}), CbAction(2, Action), CbAction(3, EEvsAction::HoldPosition) };
		return Program;
	}

	// 場面を組み立てない素のゲーム用ワールド（人物の処理だけが動く）。
	struct FCbWorld
	{
		FTestWorldWrapper Wrapper;
		IConsoleVariable* AutoBuild = nullptr;
		int32 SavedAutoBuild = 1;

		bool Start()
		{
			AutoBuild = IConsoleManager::Get().FindConsoleVariable(TEXT("evs.Scenario.AutoBuild"));
			if (AutoBuild)
			{
				SavedAutoBuild = AutoBuild->GetInt();
				AutoBuild->Set(0);
			}
			return Wrapper.CreateTestWorld(EWorldType::Game) && Wrapper.BeginPlayInTestWorld();
		}

		~FCbWorld()
		{
			if (Wrapper.GetTestWorld())
			{
				Wrapper.EndPlayInTestWorld();
				Wrapper.DestroyTestWorld(true);
			}
			if (AutoBuild)
			{
				AutoBuild->Set(SavedAutoBuild);
			}
		}

		UEvsUnitSubsystem* Units() const
		{
			UWorld* World = Wrapper.GetTestWorld();
			return World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
		}

		void Tick(int32 Frames)
		{
			for (int32 Frame = 0; Frame < Frames; ++Frame)
			{
				Wrapper.TickTestWorld(1.f / 60.f);
			}
		}
	};

	// 動かない人物の既定（体力が多く、その場にいる）。必要な欄だけ試験ごとに変える。
	FEvsUnitSpawnParams CbUnit(EEvsTeam Team, const FVector& Location, int32 Behavior)
	{
		FEvsUnitSpawnParams Params;
		Params.Team = Team;
		Params.Location = Location;
		Params.MaxHp = 100000.f;
		Params.Attack = 10.f;
		Params.RangeCm = 150.f;
		Params.IntervalSec = 1.f;
		Params.SpeedCm = 0.f;
		Params.RadiusCm = 40.f;
		Params.AggroCm = 3000.f;
		Params.BehaviorIndex = Behavior;
		return Params;
	}

	// 倍率などの浮動小数の比べ（1.f + 0.3f と 1.3f は 1 ulp ずれることがあるので、少しの幅を許す）。
	bool CbNear(float A, float B)
	{
		return FMath::Abs(A - B) <= 1.0e-4f;
	}

	float CbHp(UEvsUnitSubsystem& Units, int32 UnitId)
	{
		float Hp = 0.f;
		float MaxHp = 0.f;
		return Units.GetUnitHealth(UnitId, Hp, MaxHp) ? Hp : 0.f;
	}

	bool CbAlive(UEvsUnitSubsystem& Units, int32 UnitId)
	{
		float Hp = 0.f;
		float MaxHp = 0.f;
		return Units.GetUnitHealth(UnitId, Hp, MaxHp) && Hp > 0.f;
	}

	bool CbHasStatus(UEvsUnitSubsystem& Units, int32 UnitId, EEvsStatusKind Kind)
	{
		float Remaining = 0.f;
		return Units.GetUnitStatus(UnitId, Kind, Remaining);
	}
}

// ---------------- 12 ダメージ計算（式だけ。ワールドなし）----------------

// 12.02.01（複数補正の適用順）・12.03.01（端数と最小被害）・06.06（外れる確率の式）。
// 計算は「攻撃 × 守りの割合 × 威力 × 受ける側の倍率 × ゆらぎ」を 1 回で出し、最後に 1 回だけ四捨五入して最低 1 にする。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsCombatAcceptDamageTableTest, "Evs.Mass.Combat.Acceptance.DamageTable", EvsCombatAcceptFlags)
bool FEvsCombatAcceptDamageTableTest::RunTest(const FString& Parameters)
{
	using namespace EvsCombat;
	auto Make = [](float Attack, float Defense, float Power = 1.f, float Taken = 1.f)
	{
		FDamageInput In;
		In.Attack = Attack;
		In.Defense = Defense;
		In.PowerScale = Power;
		In.TakenScale = Taken;
		return In;
	};

	// 手計算：37 × 100 ÷ (100 + 25) = 29.6 → ×1.2 = 35.52 → ×0.75 = 26.64 → 27（ゆらぎの中央）。
	TestEqual(TEXT("守り・威力・受ける倍率が重なった代表入力（手計算 26.64 → 27）"), ComputeDamage(Make(37.f, 25.f, 1.2f, 0.75f), 0.5f), 27.f);
	// 威力と受ける倍率の積が同じなら、どちらに入れても同じ（掛け算の順は結果を変えない）。
	TestEqual(TEXT("威力 1.2 × 受ける 0.75 と、威力 0.9 × 受ける 1 は同じ被害"), ComputeDamage(Make(37.f, 25.f, 1.2f * 0.75f, 1.f), 0.5f), 27.f);
	// 四捨五入は途中でしない：10 × 1.45 × 0.5 = 7.25 → 7（途中で 14.5 → 15 にすると 7.5 → 8 になってしまう）。
	TestEqual(TEXT("四捨五入は最後に 1 回だけ（7.25 → 7）"), ComputeDamage(Make(10.f, 0.f, 1.45f, 0.5f), 0.5f), 7.f);
	// ゆらぎの両端（0.9〜1.1 倍）。範囲の外の乱数は端に収める。
	TestEqual(TEXT("ゆらぎ最小（26.64 × 0.9 = 23.98 → 24）"), ComputeDamage(Make(37.f, 25.f, 1.2f, 0.75f), 0.f), 24.f);
	TestEqual(TEXT("ゆらぎ最大（26.64 × 1.1 = 29.30 → 29）"), ComputeDamage(Make(37.f, 25.f, 1.2f, 0.75f), 1.f), 29.f);
	TestEqual(TEXT("乱数が 0 より小さくても最小のゆらぎ"), ComputeDamage(Make(37.f, 25.f, 1.2f, 0.75f), -3.f), 24.f);
	TestEqual(TEXT("乱数が 1 より大きくても最大のゆらぎ"), ComputeDamage(Make(37.f, 25.f, 1.2f, 0.75f), 9.f), 29.f);

	// 端数の境目と最低 1。
	TestEqual(TEXT("26.4 は 26 に切り捨てる"), ComputeDamage(Make(100.f, 0.f, 0.264f), 0.5f), 26.f);
	TestEqual(TEXT("26.6 は 27 に切り上げる"), ComputeDamage(Make(100.f, 0.f, 0.266f), 0.5f), 27.f);
	TestEqual(TEXT("0.4 は 0 にならず最低の 1"), ComputeDamage(Make(1.f, 0.f, 0.4f), 0.5f), 1.f);
	TestEqual(TEXT("1.4 は 1"), ComputeDamage(Make(1.f, 0.f, 1.4f), 0.5f), 1.f);
	TestEqual(TEXT("1.6 は 2"), ComputeDamage(Make(1.f, 0.f, 1.6f), 0.5f), 2.f);
	TestEqual(TEXT("守りが攻撃の 3 倍なら 4 分の 1（100 × 100 ÷ 400 = 25）"), ComputeDamage(Make(100.f, 300.f), 0.5f), 25.f);

	// 0 と負の入力：被害は 0（当たっても被害の無い扱い）。負の守りは 0 とみなす。
	TestEqual(TEXT("攻撃が 0 なら被害 0"), ComputeDamage(Make(0.f, 0.f), 0.5f), 0.f);
	TestEqual(TEXT("攻撃が負なら被害 0（体力が増えない）"), ComputeDamage(Make(-30.f, 0.f), 0.5f), 0.f);
	TestEqual(TEXT("威力が 0 なら被害 0"), ComputeDamage(Make(100.f, 0.f, 0.f), 0.5f), 0.f);
	TestEqual(TEXT("威力が負なら被害 0"), ComputeDamage(Make(100.f, 0.f, -1.f), 0.5f), 0.f);
	TestEqual(TEXT("受ける倍率が 0 なら被害 0"), ComputeDamage(Make(100.f, 0.f, 1.f, 0.f), 0.5f), 0.f);
	TestEqual(TEXT("受ける倍率が負なら被害 0（回復にならない）"), ComputeDamage(Make(100.f, 0.f, 1.f, -0.5f), 0.5f), 0.f);
	TestEqual(TEXT("負の守りは 0 とみなす（被害は守り 0 と同じ）"), ComputeDamage(Make(100.f, -500.f), 0.5f), ComputeDamage(Make(100.f, 0.f), 0.5f));

	// 大きな入力：桁あふれで被害が 1 に戻ったり負になったりしない（丸めの整数が 10 億あまりで溢れる前に収める）。
	const float Million = ComputeDamage(Make(1.0e6f, 0.f), 0.5f);
	TestTrue(FString::Printf(TEXT("攻撃 100 万の被害は 100 万ほど（%.0f）"), Million), Million >= 999000.f && Million <= 1001000.f);
	const float HundredMillion = ComputeDamage(Make(1.0e8f, 0.f), 0.5f);
	TestTrue(FString::Printf(TEXT("攻撃 1 億の被害は 1 億ほど（%.0f）"), HundredMillion), HundredMillion >= 9.9e7f && HundredMillion <= 1.01e8f);
	const float HugeAttack = ComputeDamage(Make(3.0e9f, 0.f), 0.5f);
	TestTrue(FString::Printf(TEXT("攻撃 30 億でも、被害が 1 に戻らず 1 億以上（%.0f）"), HugeAttack), HugeAttack >= 1.0e8f);
	const float HugeTaken = ComputeDamage(Make(100.f, 0.f, 1.f, 3.0e9f), 0.5f);
	TestTrue(FString::Printf(TEXT("受ける倍率が極端に大きくても、被害が 1 に戻らない（%.0f）"), HugeTaken), HugeTaken >= 1.0e8f);
	TestTrue(TEXT("大きい入力ほど被害が小さくなることはない"), HugeAttack >= HundredMillion && HundredMillion >= Million);

	// 06.06 外れる確率：差で決まり、0 〜 上限。
	TestTrue(TEXT("速さ 100 が 60 の攻撃を受けると 10%"), CbNear(EvadeChance(100.f, 60.f), 0.1f));
	TestTrue(TEXT("差が同じなら同じ確率（55−0 と 155−100）"), CbNear(EvadeChance(55.f, 0.f), EvadeChance(155.f, 100.f)));
	TestTrue(TEXT("差 140 でちょうど上限 35%"), CbNear(EvadeChance(140.f, 0.f), MaxEvadeChance));
	TestTrue(TEXT("差 139 は上限に届かない"), EvadeChance(139.f, 0.f) < MaxEvadeChance);
	TestEqual(TEXT("負の速さの人は外さない"), EvadeChance(-50.f, 0.f), 0.f);
	TestEqual(TEXT("極端に速くても上限まで"), EvadeChance(1.0e9f, 0.f), MaxEvadeChance);

	// 13.05 デスゲイズの正面：10m ちょうどを含み、正面の幅（左右 30 度）の外は含まない。
	const FVector2D Eye(0.0, 0.0);
	const FVector2D East(1.0, 0.0);
	TestTrue(TEXT("正面 10m ちょうどは正面"), Gaze::IsInFront(Eye, East, FVector2D(Gaze::RangeCm, 0.0)));
	TestFalse(TEXT("10m を少し超えたら正面でない"), Gaze::IsInFront(Eye, East, FVector2D(Gaze::RangeCm + 0.5, 0.0)));
	TestTrue(TEXT("左へ 29 度は正面"), Gaze::IsInFront(Eye, East, FVector2D(FMath::Cos(FMath::DegreesToRadians(29.0)), FMath::Sin(FMath::DegreesToRadians(29.0))) * 500.0));
	TestFalse(TEXT("左へ 31 度は正面でない"), Gaze::IsInFront(Eye, East, FVector2D(FMath::Cos(FMath::DegreesToRadians(31.0)), FMath::Sin(FMath::DegreesToRadians(31.0))) * 500.0));
	TestFalse(TEXT("真後ろは正面でない"), Gaze::IsInFront(Eye, East, FVector2D(-300.0, 0.0)));
	TestTrue(TEXT("目と重なっている相手は、向きによらず正面"), Gaze::IsInFront(Eye, East, FVector2D(0.5, 0.0)));
	return true;
}

// ---------------- 12 ダメージ計算（処理を通した補正の重なり）----------------

// 12.02.01：魔法・近接・体当たりの 3 つの道で、補正が重なった被害が、手計算の式と一致する。
// 補正は「強化（攻撃にかかる）→ 守り（アイアンナックルは半分）→ 受ける倍率（無敵・属性の耐性・後ろから）→ 威力 → ゆらぎ → 四捨五入 → 最低 1」。
// 乱数は種から同じ列を作って照合する（被害の処理は 1 回の要求につき 1 回だけ乱数を引く）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsCombatAcceptDamageOrderTest, "Evs.Mass.Combat.Acceptance.DamageOrder", EvsCombatAcceptFlags)
bool FEvsCombatAcceptDamageOrderTest::RunTest(const FString& Parameters)
{
	FCbWorld TestWorld;
	if (!TestTrue(TEXT("試験用のワールドを開始できる"), TestWorld.Start()))
	{
		TestWorld.Wrapper.ForwardErrorMessages(this);
		return false;
	}
	UEvsUnitSubsystem* Units = TestWorld.Units();
	if (!TestNotNull(TEXT("人物のサブシステムがある"), Units))
	{
		return false;
	}
	TArray<FString> Errors;
	const int32 IdleIdx = Units->RegisterBehaviorProgram(CbSingleAction(TEXT("cb_idle_order"), EEvsAction::HoldPosition), Errors);
	const int32 AttackIdx = Units->RegisterBehaviorProgram(CbSingleAction(TEXT("cb_attack_order"), EEvsAction::AttackNearest), Errors);
	const int32 CastIdx = Units->RegisterBehaviorProgram(CbSingleAction(TEXT("cb_cast_order"), EEvsAction::CastSpell), Errors);
	if (!TestTrue(TEXT("行動プログラムを登録できる"), IdleIdx != INDEX_NONE && AttackIdx != INDEX_NONE && CastIdx != INDEX_NONE))
	{
		return false;
	}
	constexpr int32 Seed = 7;
	const float Big = 100000.f;

	// (1) 魔法：強化 × 守り × 属性の耐性 × 受ける倍率 × 威力。
	{
		Units->DespawnAllUnits();
		Units->DamageRandom = FRandomStream(Seed);
		FRandomStream Mirror(Seed);
		const float Roll = Mirror.GetFraction();
		FEvsUnitSpawnParams Caster = CbUnit(EEvsTeam::Enemy, FVector::ZeroVector, CastIdx);
		Caster.Attack = 40.f;
		Caster.SpellPower = 1.5f;
		Caster.SpellElement = EEvsElement::Fire;
		Caster.SpellRadiusCm = 200.f;
		Caster.SpellRangeCm = 1500.f;
		Caster.SpellCooldownSec = 100.f;
		const int32 CasterId = Units->SpawnUnit(Caster);
		Units->AddUnitStatus(CasterId, EEvsStatusKind::AttackUp, 60.f, EvsSupport::BuffMagnitude);
		TestWorld.Tick(2);	// 強化が攻撃の倍率に反映される（相手はまだいないので唱えない）
		const float AttackScale = Units->GetUnitAttackScale(CasterId);
		TestTrue(TEXT("強化で攻撃が 1.3 倍になっている"), CbNear(AttackScale, 1.f + EvsSupport::BuffMagnitude));
		FEvsUnitSpawnParams Victim = CbUnit(EEvsTeam::Ally, FVector(1000.0, 0.0, 0.0), IdleIdx);
		Victim.Defense = 20.f;
		Victim.ResistFire = 0.5f;
		const int32 VictimId = Units->SpawnUnit(Victim);
		Units->SetUnitDamageTakenScale(VictimId, 0.8f);
		TestWorld.Tick(60 * 4);
		EvsCombat::FDamageInput In;
		In.Attack = 40.f * AttackScale;
		In.Defense = 20.f;
		In.PowerScale = 1.5f;
		In.TakenScale = 1.f * (0.8f * 0.5f);
		const float Expected = EvsCombat::ComputeDamage(In, Roll);
		const float Actual = Big - CbHp(*Units, VictimId);
		TestEqual(TEXT("魔法を唱えたのは 1 回"), Units->SpellCastCount, 1);
		TestTrue(FString::Printf(TEXT("魔法の被害が手計算と一致する（期待 %.0f・実際 %.0f）"), Expected, Actual), FMath::Abs(Actual - Expected) <= 1.f);
		// 手計算の目安：40 × 1.3 = 52 → 52 × 100 ÷ 120 = 43.3 → × 1.5 = 65 → × (0.8 × 0.5) = 26 のゆらぎ 0.9〜1.1 倍。
		TestTrue(FString::Printf(TEXT("被害は目安 26 のゆらぎの範囲（23〜29。実際 %.0f）"), Actual), Actual >= 23.f && Actual <= 29.f);
	}

	// (2) 近接：アイアンナックルは守りを半分だけ効かせ、受ける側の倍率も掛かる。
	{
		Units->DespawnAllUnits();
		Units->DamageRandom = FRandomStream(Seed);
		FRandomStream Mirror(Seed);
		const float Roll = Mirror.GetFraction();
		FEvsUnitSpawnParams Fist = CbUnit(EEvsTeam::Enemy, FVector::ZeroVector, AttackIdx);
		Fist.Attack = 100.f;
		Fist.IntervalSec = 1000.f;	// 最初の 1 発だけ当たる
		Fist.DefenseEffectScale = 0.5f;
		Units->SpawnUnit(Fist);
		FEvsUnitSpawnParams Victim = CbUnit(EEvsTeam::Ally, FVector(100.0, 0.0, 0.0), IdleIdx);
		Victim.Defense = 100.f;
		const int32 VictimId = Units->SpawnUnit(Victim);
		Units->SetUnitDamageTakenScale(VictimId, 0.6f);
		TestWorld.Tick(120);
		EvsCombat::FDamageInput In;
		In.Attack = 100.f;
		In.Defense = EvsTrait::EffectiveDefense(100.f, 0.5f);
		In.PowerScale = 1.f;
		In.TakenScale = 1.f * (0.6f * 1.f);
		const float Expected = EvsCombat::ComputeDamage(In, Roll);
		In.Defense = 100.f;
		const float FullDefense = EvsCombat::ComputeDamage(In, Roll);
		const float Actual = Big - CbHp(*Units, VictimId);
		TestTrue(FString::Printf(TEXT("近接の被害が手計算と一致する（守りは半分の 50。期待 %.0f・実際 %.0f）"), Expected, Actual), FMath::Abs(Actual - Expected) <= 1.f);
		TestTrue(FString::Printf(TEXT("守りを全部効かせた場合（%.0f）より被害が大きい"), FullDefense), Actual > FullDefense);
	}

	// (3) 体当たり：後ろから × 守り × 受ける倍率。向き合っているとき（対照）は後ろの倍率が掛からない。
	{
		auto DamageFrom = [&](bool bBehind, float& OutExpected)
		{
			Units->DespawnAllUnits();
			FEvsUnitSpawnParams Rock = CbUnit(EEvsTeam::Enemy, FVector::ZeroVector, IdleIdx);
			Rock.MaxHp = 1000000.f;
			Rock.Defense = 50.f;
			Rock.BackDamageScale = 1.5f;
			const int32 RockId = Units->SpawnUnit(Rock);
			Units->SetUnitDamageTakenScale(RockId, 0.5f);
			const int32 AttackerId = Units->SpawnUnit(CbUnit(EEvsTeam::Ally, FVector(-300.0, 0.0, 0.0), IdleIdx));
			if (bBehind)
			{
				Units->SpawnUnit(CbUnit(EEvsTeam::Ally, FVector(200.0, 0.0, 0.0), IdleIdx));	// 狙う（向く）相手。攻撃する人は反対側
			}
			TestWorld.Tick(40);	// 狙う相手が決まる
			Units->DamageRandom = FRandomStream(Seed);
			FRandomStream Mirror(Seed);
			const float Roll = Mirror.GetFraction();
			Units->QueueAreaAttack(FVector::ZeroVector, 100.f, EEvsTeam::Ally, 1000.f, AttackerId);
			TestWorld.Tick(1);
			EvsCombat::FDamageInput In;
			In.Attack = 1000.f;
			In.Defense = 50.f;
			In.PowerScale = 1.f;
			In.TakenScale = 1.f * (0.5f * 1.f) * (bBehind ? 1.5f : 1.f);
			OutExpected = EvsCombat::ComputeDamage(In, Roll);
			return 1000000.f - CbHp(*Units, RockId);
		};
		float ExpectedFront = 0.f;
		float ExpectedBack = 0.f;
		const float Front = DamageFrom(false, ExpectedFront);
		const float Back = DamageFrom(true, ExpectedBack);
		TestTrue(FString::Printf(TEXT("向き合った体当たり：守り × 受ける倍率だけ（期待 %.0f・実際 %.0f）"), ExpectedFront, Front), FMath::Abs(Front - ExpectedFront) <= 1.f);
		TestTrue(FString::Printf(TEXT("背中側からの体当たり：さらに 1.5 倍（期待 %.0f・実際 %.0f）"), ExpectedBack, Back), FMath::Abs(Back - ExpectedBack) <= 1.f);
		TestTrue(TEXT("背中側のほうが被害が大きい"), Back > Front);
	}
	Units->DespawnAllUnits();
	return true;
}

// ---------------- 12.04 攻撃の効かない敵（ラゴンの影）----------------

// 12.04.01：受ける被害の倍率が 0 の敵（ラゴンの影）には、剣・魔法・体当たり・ふつうのたまは被害 0（毒も付かない）で、
// 守りを引かないたま（けむりだま）だけ通る。対照のふつうの敵には、同じ攻撃が通る。ボアのたねの 3 倍は Evs.Game.Rules.Ball が確かめている。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsCombatAcceptInvulnerableTest, "Evs.Mass.Combat.Acceptance.Invulnerable", EvsCombatAcceptFlags)
bool FEvsCombatAcceptInvulnerableTest::RunTest(const FString& Parameters)
{
	FCbWorld TestWorld;
	if (!TestTrue(TEXT("試験用のワールドを開始できる"), TestWorld.Start()))
	{
		TestWorld.Wrapper.ForwardErrorMessages(this);
		return false;
	}
	UEvsUnitSubsystem* Units = TestWorld.Units();
	if (!TestNotNull(TEXT("人物のサブシステムがある"), Units))
	{
		return false;
	}
	TArray<FString> Errors;
	const int32 IdleIdx = Units->RegisterBehaviorProgram(CbSingleAction(TEXT("cb_idle_inv"), EEvsAction::HoldPosition), Errors);
	const int32 AttackIdx = Units->RegisterBehaviorProgram(CbSingleAction(TEXT("cb_attack_inv"), EEvsAction::AttackNearest), Errors);
	const int32 CastIdx = Units->RegisterBehaviorProgram(CbSingleAction(TEXT("cb_cast_inv"), EEvsAction::CastSpell), Errors);
	if (!TestTrue(TEXT("行動プログラムを登録できる"), IdleIdx != INDEX_NONE && AttackIdx != INDEX_NONE && CastIdx != INDEX_NONE))
	{
		return false;
	}
	const FVector ShadowAt(0.0, 0.0, 0.0);
	const FVector PlainAt(6000.0, 0.0, 0.0);
	auto SpawnPair = [&](int32& OutShadow, int32& OutPlain)
	{
		FEvsUnitSpawnParams Shadow = CbUnit(EEvsTeam::Enemy, ShadowAt, IdleIdx);
		Shadow.MaxHp = 1000.f;
		OutShadow = Units->SpawnUnit(Shadow);
		Units->SetUnitDamageTakenScale(OutShadow, 0.f);
		OutPlain = Units->SpawnUnit(CbUnit(EEvsTeam::Enemy, PlainAt, IdleIdx));
	};

	// (1) 剣（近接）：毒の剣でも、影には被害も毒も無い。
	{
		Units->DespawnAllUnits();
		int32 Shadow = 0, Plain = 0;
		SpawnPair(Shadow, Plain);
		for (const FVector& Base : { ShadowAt, PlainAt })
		{
			FEvsUnitSpawnParams Sword = CbUnit(EEvsTeam::Ally, Base + FVector(100.0, 0.0, 0.0), AttackIdx);
			Sword.Attack = 50.f;
			Sword.IntervalSec = 0.2f;
			Sword.HitPoisonLevel = 2;
			Units->SpawnUnit(Sword);
		}
		TestWorld.Tick(60 * 3);
		TestEqual(TEXT("剣は影に被害 0"), CbHp(*Units, Shadow), 1000.f);
		TestEqual(TEXT("毒の剣でも、影に毒は付かない"), Units->GetUnitPoisonLevel(Shadow), 0);
		TestTrue(TEXT("対照：ふつうの敵には剣が通る"), CbHp(*Units, Plain) < 100000.f);
		TestEqual(TEXT("対照：ふつうの敵には毒が付く"), Units->GetUnitPoisonLevel(Plain), 2);
	}

	// (2) 魔法。
	{
		Units->DespawnAllUnits();
		int32 Shadow = 0, Plain = 0;
		SpawnPair(Shadow, Plain);
		for (const FVector& Base : { ShadowAt, PlainAt })
		{
			FEvsUnitSpawnParams Mage = CbUnit(EEvsTeam::Ally, Base + FVector(-1000.0, 0.0, 0.0), CastIdx);
			Mage.Attack = 50.f;
			Mage.SpellPower = 1.f;
			Mage.SpellRadiusCm = 200.f;
			Mage.SpellRangeCm = 1500.f;
			Mage.SpellCooldownSec = 0.5f;
			Units->SpawnUnit(Mage);
		}
		TestWorld.Tick(60 * 4);
		TestTrue(FString::Printf(TEXT("魔法が何度も唱えられた（%d 回）"), Units->SpellCastCount), Units->SpellCastCount >= 4);
		TestEqual(TEXT("魔法は影に被害 0"), CbHp(*Units, Shadow), 1000.f);
		TestTrue(TEXT("対照：ふつうの敵には魔法が通る"), CbHp(*Units, Plain) < 100000.f);
	}

	// (3) 体当たり（範囲の攻撃）と、たま。
	{
		Units->DespawnAllUnits();
		int32 Shadow = 0, Plain = 0;
		SpawnPair(Shadow, Plain);
		const int32 Thrower = Units->SpawnUnit(CbUnit(EEvsTeam::Ally, FVector(-500.0, 3000.0, 0.0), IdleIdx));
		TestWorld.Tick(2);
		Units->QueueAreaAttack(ShadowAt, 80.f, EEvsTeam::Ally, 100.f, Thrower);
		Units->QueueAreaAttack(PlainAt, 80.f, EEvsTeam::Ally, 100.f, Thrower);
		TestWorld.Tick(2);
		TestEqual(TEXT("体当たりは影に被害 0"), CbHp(*Units, Shadow), 1000.f);
		TestTrue(TEXT("対照：ふつうの敵には体当たりが通る"), CbHp(*Units, Plain) < 100000.f);

		TestTrue(TEXT("ふつうのたま（守りを引く）を影へ投げられる"), Units->QueueThrownBall(FVector(-500.0, 0.0, 0.0), Shadow, 30.f, 2500.f, Thrower, false));
		TestWorld.Tick(60);
		TestEqual(TEXT("ふつうのたまは影に被害 0"), CbHp(*Units, Shadow), 1000.f);
		const float PlainBefore = CbHp(*Units, Plain);
		TestTrue(TEXT("対照のふつうの敵へ投げられる"), Units->QueueThrownBall(PlainAt + FVector(-500.0, 0.0, 0.0), Plain, 30.f, 2500.f, Thrower, false));
		TestWorld.Tick(60);
		TestEqual(TEXT("対照：ふつうの敵にはたまの被害 30 がそのまま通る"), PlainBefore - CbHp(*Units, Plain), 30.f);

		TestTrue(TEXT("けむりだま（守りを引かない）を影へ投げられる"), Units->QueueThrownBall(FVector(-500.0, 0.0, 0.0), Shadow, 200.f, 2500.f, Thrower, true));
		TestWorld.Tick(60);
		TestEqual(TEXT("けむりだまだけは影に通る（被害 200）"), CbHp(*Units, Shadow), 800.f);
		float Scale = -1.f;
		TestTrue(TEXT("けむりだまが当たっても、影の無敵（受ける倍率 0）は残る"), Units->GetUnitDamageTakenScale(Shadow, Scale) && Scale == 0.f);
		Units->QueueAreaAttack(ShadowAt, 80.f, EEvsTeam::Ally, 100.f, Thrower);
		TestWorld.Tick(2);
		TestEqual(TEXT("そのあとの体当たりも、また被害 0"), CbHp(*Units, Shadow), 800.f);
	}
	Units->DespawnAllUnits();
	return true;
}

// ---------------- 12.04.01 ラゴンの影（手引き 01 手順 1。DEC-365）----------------

// 影は、倒せない（体力 0 で霧になり、5 秒後に戻る）、状態異常と即死が効かない。受ける被害の倍率は 0.05（0 の無敵とは別の欄）。
// 霧の間は、攻撃も被害も受けず、狙われず、攻撃もしない。倒れた記録（OnUnitDied）は出さない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsCombatAcceptSealShadowTest, "Evs.Mass.Combat.Acceptance.SealShadow", EvsCombatAcceptFlags)
bool FEvsCombatAcceptSealShadowTest::RunTest(const FString& Parameters)
{
	FCbWorld TestWorld;
	if (!TestTrue(TEXT("試験用のワールドを開始できる"), TestWorld.Start()))
	{
		TestWorld.Wrapper.ForwardErrorMessages(this);
		return false;
	}
	UEvsUnitSubsystem* Units = TestWorld.Units();
	if (!TestNotNull(TEXT("人物のサブシステムがある"), Units))
	{
		return false;
	}
	TArray<FString> Errors;
	const int32 IdleIdx = Units->RegisterBehaviorProgram(CbSingleAction(TEXT("cb_idle_seal"), EEvsAction::HoldPosition), Errors);
	const int32 AttackIdx = Units->RegisterBehaviorProgram(CbSingleAction(TEXT("cb_attack_seal"), EEvsAction::AttackNearest), Errors);
	if (!TestTrue(TEXT("行動プログラムを登録できる"), IdleIdx != INDEX_NONE && AttackIdx != INDEX_NONE))
	{
		return false;
	}
	const FVector ShadowAt(0.0, 0.0, 0.0);
	const FVector PlainAt(6000.0, 0.0, 0.0);
	// 影（体力 1000・受ける被害の倍率 0.05・倒せない・状態異常と即死が効かない）と、対照のふつうの敵（体力は多い）。
	auto SpawnPair = [&](int32& OutShadow, int32& OutPlain)
	{
		FEvsUnitSpawnParams Shadow = CbUnit(EEvsTeam::Enemy, ShadowAt, IdleIdx);
		Shadow.MaxHp = 1000.f;
		OutShadow = Units->SpawnUnit(Shadow);
		Units->SetUnitDamageTakenScale(OutShadow, 0.05f);
		Units->SetUnitSealTraits(OutShadow, true, true, 0.f, 0.f);
		OutPlain = Units->SpawnUnit(CbUnit(EEvsTeam::Enemy, PlainAt, IdleIdx));
	};

	// (1) 剣：影には被害が 0.05 倍（ふつうの敵の約 20 分の 1）。毒の剣でも、影に毒は付かない。対照のふつうの敵には毒が付く。
	{
		Units->DespawnAllUnits();
		int32 Shadow = 0, Plain = 0;
		SpawnPair(Shadow, Plain);
		for (const FVector& Base : { ShadowAt, PlainAt })
		{
			FEvsUnitSpawnParams Sword = CbUnit(EEvsTeam::Ally, Base + FVector(100.0, 0.0, 0.0), AttackIdx);
			Sword.Attack = 1000.f;
			Sword.IntervalSec = 0.2f;
			Sword.HitPoisonLevel = 2;
			Units->SpawnUnit(Sword);
		}
		TestWorld.Tick(60 * 2);
		const float ShadowLost = 1000.f - CbHp(*Units, Shadow);
		const float PlainLost = 100000.f - CbHp(*Units, Plain);
		TestTrue(FString::Printf(TEXT("剣は影に当たる（被害が出る。影 %.1f）"), ShadowLost), ShadowLost > 0.f);
		TestTrue(FString::Printf(TEXT("剣の影への被害は、ふつうの敵の約 0.05 倍（影 %.1f、対照 %.1f）"), ShadowLost, PlainLost),
			ShadowLost > 0.f && PlainLost >= ShadowLost * 16.f && PlainLost <= ShadowLost * 24.f);
		TestEqual(TEXT("毒の剣でも、影に毒は付かない"), Units->GetUnitPoisonLevel(Shadow), 0);
		TestEqual(TEXT("対照：ふつうの敵には毒が付く"), Units->GetUnitPoisonLevel(Plain), 2);
	}

	// (2) けむりだま（守りを引かない）は、影にも被害 200 がそのまま通る（0.05 倍にならない）。
	{
		Units->DespawnAllUnits();
		int32 Shadow = 0, Plain = 0;
		SpawnPair(Shadow, Plain);
		const int32 Thrower = Units->SpawnUnit(CbUnit(EEvsTeam::Ally, FVector(-500.0, 3000.0, 0.0), IdleIdx));
		TestWorld.Tick(2);
		TestTrue(TEXT("けむりだまを影へ投げられる"), Units->QueueThrownBall(FVector(-500.0, 0.0, 0.0), Shadow, 200.f, 2500.f, Thrower, true));
		TestWorld.Tick(60);
		TestEqual(TEXT("けむりだまは影に被害 200 が通る"), CbHp(*Units, Shadow), 800.f);
	}

	// (3) 体力 0 で霧になり、体力は最大に戻る。霧の間は、攻撃も被害も受けず、味方を攻撃しない。倒れた記録は出ず、5 秒後に戻って攻撃する。
	{
		Units->DespawnAllUnits();
		FEvsUnitSpawnParams ShadowParams = CbUnit(EEvsTeam::Enemy, ShadowAt, AttackIdx);
		ShadowParams.MaxHp = 1000.f;
		ShadowParams.Attack = 1000.f;
		const int32 Shadow = Units->SpawnUnit(ShadowParams);
		Units->SetUnitDamageTakenScale(Shadow, 0.05f);
		Units->SetUnitSealTraits(Shadow, true, true, 0.f, 0.f);
		const int32 Dummy = Units->SpawnUnit(CbUnit(EEvsTeam::Ally, FVector(150.0, 0.0, 0.0), IdleIdx));
		const int32 Thrower = Units->SpawnUnit(CbUnit(EEvsTeam::Ally, FVector(-500.0, 3000.0, 0.0), IdleIdx));
		int32 Deaths = 0;
		const FDelegateHandle DiedHandle = Units->OnUnitDied.AddLambda([&Deaths, Shadow](const FEvsUnitDeath& Death)
		{
			if (Death.UnitId == Shadow)
			{
				++Deaths;
			}
		});
		TestWorld.Tick(2);
		// 体力を 0 より下へ（けむりだま 5000。守りを引かないので、影にも通る）。
		TestTrue(TEXT("けむりだまを影へ投げられる"), Units->QueueThrownBall(FVector(-500.0, 0.0, 0.0), Shadow, 5000.f, 2500.f, Thrower, true));
		TestWorld.Tick(60);
		float Hp = 0.f, MaxHp = 0.f;
		TestTrue(TEXT("体力 0 でも、影はいなくならない"), Units->GetUnitHealth(Shadow, Hp, MaxHp));
		TestEqual(TEXT("体力は最大に戻る"), Hp, 1000.f);
		TestEqual(TEXT("倒れた記録（OnUnitDied）は出ない"), Deaths, 0);

		// 霧の間（2 秒）：影は味方を攻撃しない。
		const float DummyAtMistStart = CbHp(*Units, Dummy);
		TestWorld.Tick(60 * 2);
		TestEqual(TEXT("霧の間、影は味方を攻撃しない"), CbHp(*Units, Dummy), DummyAtMistStart);

		// 霧の間（もう 1 秒）：ふつうのけむりでない被害（300 の投げたま）も、影には通らない。
		TestTrue(TEXT("霧の間に、たまを影へ投げられる"), Units->QueueThrownBall(FVector(-500.0, 0.0, 0.0), Shadow, 300.f, 2500.f, Thrower, false));
		TestWorld.Tick(60);
		TestEqual(TEXT("霧の間、影は被害を受けない（体力は最大のまま）"), CbHp(*Units, Shadow), 1000.f);

		// 霧が明けたあと（5 秒を過ぎ、さらに 2 秒）：影は戻り、味方を攻撃する。
		TestWorld.Tick(60 * 3);
		TestTrue(TEXT("5 秒のあと、影が戻って味方を攻撃する（味方の体力が減る）"), CbHp(*Units, Dummy) < DummyAtMistStart);
		TestTrue(TEXT("5 秒のあと、影は生きている"), CbAlive(*Units, Shadow));
		TestEqual(TEXT("倒れた記録は、最後まで出ない"), Deaths, 0);
		Units->OnUnitDied.Remove(DiedHandle);
	}

	// (4) 状態異常（ストップ）と即死が、影には付かない。対照のふつうの敵には、同じ要求で付く（即死も通る）。
	{
		Units->DespawnAllUnits();
		int32 Shadow = 0, Plain = 0;
		SpawnPair(Shadow, Plain);
		const int32 Thrower = Units->SpawnUnit(CbUnit(EEvsTeam::Ally, FVector(-500.0, 3000.0, 0.0), IdleIdx));
		TestWorld.Tick(2);
		FMassEntityHandle ShadowEntity;
		FMassEntityHandle PlainEntity;
		TestTrue(TEXT("影とふつうの敵の実体を引ける"), Units->GetUnitEntityHandle(Shadow, ShadowEntity) && Units->GetUnitEntityHandle(Plain, PlainEntity));
		auto StopRequest = [Thrower](const FMassEntityHandle& Target)
		{
			FEvsDamageRequest Req;
			Req.Target = Target;
			Req.Input.Attack = 50.f;
			Req.Input.PowerScale = 1.f;
			Req.AttackerUnitId = Thrower;
			Req.Status = EEvsStatusKind::Stop;
			Req.StatusSec = 5.f;
			return Req;
		};
		Units->DamageRequests.Add(StopRequest(ShadowEntity));
		Units->DamageRequests.Add(StopRequest(PlainEntity));
		TestWorld.Tick(2);
		TestTrue(TEXT("対照：ふつうの敵にはストップが付く"), CbHasStatus(*Units, Plain, EEvsStatusKind::Stop));
		TestFalse(TEXT("ストップは影に付かない"), CbHasStatus(*Units, Shadow, EEvsStatusKind::Stop));

		auto KillRequest = [Thrower](const FMassEntityHandle& Target)
		{
			FEvsDamageRequest Req;
			Req.Target = Target;
			Req.AttackerUnitId = Thrower;
			Req.bInstantKill = true;
			return Req;
		};
		const int32 KillsBefore = Units->GazeKillCount;
		Units->DamageRequests.Add(KillRequest(ShadowEntity));
		TestWorld.Tick(2);
		TestTrue(TEXT("即死は影に効かない（体力が残る）"), CbAlive(*Units, Shadow));
		TestEqual(TEXT("影への即死は数えられない"), Units->GazeKillCount, KillsBefore);
		Units->DamageRequests.Add(KillRequest(PlainEntity));
		TestWorld.Tick(2);
		TestEqual(TEXT("対照：ふつうの敵には即死が通る"), Units->GazeKillCount, KillsBefore + 1);
	}
	Units->DespawnAllUnits();
	return true;
}

// ---------------- 手引き 01 手順 3：影の溜めと重い 1 撃 ----------------

// 影は 6 秒に 1 回、2 秒溜めて撃つ。薙ぎ（6m 以内・前方 180°）と闇の玉（6m より遠く 25m 以内・1 人）。被害は最大体力の 0.9 倍、守りの構えなら半分。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsCombatAcceptSealShadowStrikeTest, "Evs.Mass.Combat.Acceptance.SealShadowStrike", EvsCombatAcceptFlags)
bool FEvsCombatAcceptSealShadowStrikeTest::RunTest(const FString& Parameters)
{
	FCbWorld TestWorld;
	if (!TestTrue(TEXT("試験用のワールドを開始できる"), TestWorld.Start()))
	{
		TestWorld.Wrapper.ForwardErrorMessages(this);
		return false;
	}
	UEvsUnitSubsystem* Units = TestWorld.Units();
	if (!TestNotNull(TEXT("人物のサブシステムがある"), Units))
	{
		return false;
	}
	TArray<FString> Errors;
	const int32 IdleIdx = Units->RegisterBehaviorProgram(CbSingleAction(TEXT("cb_idle_strike"), EEvsAction::HoldPosition), Errors);
	const int32 AttackIdx = Units->RegisterBehaviorProgram(CbSingleAction(TEXT("cb_attack_strike"), EEvsAction::AttackNearest), Errors);
	if (!TestTrue(TEXT("行動プログラムを登録できる"), IdleIdx != INDEX_NONE && AttackIdx != INDEX_NONE))
	{
		return false;
	}
	const FVector ShadowAt(0.0, 0.0, 0.0);

	// 影：届く距離 6m（rangeM 6）、6 秒に 1 回（intervalSec 6）、溜め 2 秒、1 撃は受けた者の最大体力の 0.9 倍（手引き 01 の 2 節）。
	auto SpawnShadow = [&](float SpeedCm)
	{
		FEvsUnitSpawnParams Params = CbUnit(EEvsTeam::Enemy, ShadowAt, AttackIdx);
		Params.RangeCm = 600.f;
		Params.IntervalSec = 6.f;
		Params.SpeedCm = SpeedCm;
		const int32 Shadow = Units->SpawnUnit(Params);
		Units->SetUnitDamageTakenScale(Shadow, 0.05f);
		Units->SetUnitSealTraits(Shadow, true, true, 2.f, 0.9f);
		return Shadow;
	};
	// 仲間：最大体力 1000。
	auto SpawnAlly = [&](const FVector& At, int32 PersonId, float SpeedCm)
	{
		FEvsUnitSpawnParams Params = CbUnit(EEvsTeam::Ally, At, IdleIdx);
		Params.MaxHp = 1000.f;
		Params.PersonId = PersonId;
		Params.SpeedCm = SpeedCm;
		return Units->SpawnUnit(Params);
	};
	// 溜めの印（頭上の紫の印）が出ているか。影だけが溜めるので、どれかに出ていれば影が溜めている。
	auto ChargingShown = [&]()
	{
		TArray<FEvsStatusMark> Marks;
		Units->CollectStatusMarks(Marks);
		for (const FEvsStatusMark& Mark : Marks)
		{
			if (Mark.Kind == EEvsStatusKind::Charging)
			{
				return true;
			}
		}
		return false;
	};

	// (1) 6m 以内の仲間（前方）は、被害 900（最大体力 1000 × 0.9）。溜めは 2 秒、溜めの始まりから次の溜めまで 6 秒。
	{
		Units->DespawnAllUnits();
		SpawnShadow(0.f);
		const int32 Ally = SpawnAlly(FVector(300.0, 0.0, 0.0), 0, 0.f);
		TArray<float> ChargeStarts;
		float FirstHitSec = -1.f;
		bool bWasCharging = false;
		float Hp = 1000.f;
		for (int32 Frame = 1; Frame <= 60 * 7; ++Frame)
		{
			TestWorld.Tick(1);
			const float Sec = Frame / 60.f;
			const bool bCharging = ChargingShown();
			if (bCharging && !bWasCharging)
			{
				ChargeStarts.Add(Sec);
			}
			bWasCharging = bCharging;
			const float NowHp = CbHp(*Units, Ally);
			if (NowHp < Hp && FirstHitSec < 0.f)
			{
				FirstHitSec = Sec;
			}
			Hp = NowHp;
		}
		TestTrue(TEXT("7 秒の間に溜めが 2 回始まる"), ChargeStarts.Num() >= 2);
		if (ChargeStarts.Num() >= 2)
		{
			const float Gap = ChargeStarts[1] - ChargeStarts[0];
			TestTrue(FString::Printf(TEXT("次の溜めは、前の溜めの始まりから 6 秒後（実際 %.2f 秒）"), Gap), Gap >= 5.9f && Gap <= 6.1f);
		}
		TestTrue(FString::Printf(TEXT("最初の被害は溜めの始まりから 2 秒後（実際 %.2f 秒後）"), ChargeStarts.Num() > 0 ? FirstHitSec - ChargeStarts[0] : -1.f),
			ChargeStarts.Num() > 0 && FirstHitSec >= 0.f && FirstHitSec - ChargeStarts[0] >= 1.95f && FirstHitSec - ChargeStarts[0] <= 2.1f);
		TestEqual(TEXT("6m 以内の仲間の被害は 900（最大体力 1000 × 0.9）"), CbHp(*Units, Ally), 100.f);
	}

	// (2) 守りの構えの仲間は、被害 450（900 の半分）。守りの構えは、号令「守れ」で主人公のまわりの輪に立ったときの印。
	{
		Units->DespawnAllUnits();
		Units->SetLeaderLocation(ShadowAt);
		SpawnShadow(0.f);
		const int32 Ally = SpawnAlly(FVector(300.0, 0.0, 0.0), 100, 450.f);
		Units->SetPartyOrder(EEvsPartyOrder::Guard);
		TestWorld.Tick(60);
		TestTrue(TEXT("前提：仲間は守りの構えの印を持つ"), Units->IsUnitGuarding(Ally));
		TestWorld.Tick(60 * 4);
		TestEqual(TEXT("守りの構えの仲間の被害は 450（900 の半分）"), CbHp(*Units, Ally), 550.f);
		Units->SetPartyOrder(EEvsPartyOrder::Follow);
	}

	// (3) 10m 離れた仲間には闇の玉が届き、1 人だけに当たる。溜めの間、影は動かない（影は届く距離より遠いので、溜めがなければ近づく）。
	{
		Units->DespawnAllUnits();
		const int32 Shadow = SpawnShadow(450.f);
		const int32 Far = SpawnAlly(FVector(1000.0, 0.0, 0.0), 0, 0.f);
		const int32 Other = SpawnAlly(FVector(1000.0, 300.0, 0.0), 0, 0.f);
		bool bPinnedSet = false;
		FVector Pinned = FVector::ZeroVector;
		int32 ChargeFrames = 0;
		int32 MovedWhileCharging = 0;
		for (int32 Frame = 1; Frame <= 60 * 4; ++Frame)
		{
			TestWorld.Tick(1);
			const bool bCharging = ChargingShown();
			FVector Loc = FVector::ZeroVector;
			Units->GetUnitLocation(Shadow, Loc);
			if (bCharging)
			{
				++ChargeFrames;
				if (!bPinnedSet)
				{
					Pinned = Loc;
					bPinnedSet = true;
				}
				else if (!Loc.Equals(Pinned, 0.5))
				{
					++MovedWhileCharging;
				}
			}
		}
		TestTrue(TEXT("影が溜める（紫の印が出る）"), bPinnedSet);
		TestTrue(FString::Printf(TEXT("溜めは約 2 秒（%d コマ）"), ChargeFrames), ChargeFrames >= 115 && ChargeFrames <= 125);
		TestEqual(TEXT("溜めの間、影は動かない（動いたコマ数）"), MovedWhileCharging, 0);
		TestEqual(TEXT("10m の仲間は闇の玉で被害 900"), CbHp(*Units, Far), 100.f);
		TestEqual(TEXT("闇の玉は 1 人だけに当たる（もう 1 人の仲間は無傷）"), CbHp(*Units, Other), 1000.f);
	}
	Units->DespawnAllUnits();
	return true;
}

// ---------------- 06 回避（速さで外れる）----------------

// 06.01〜03（DEC-201 後の読み替え）：回避の操作は無く、速さの差で近接・矢・体当たりが外れる。外れた攻撃には被害も毒も無い。
// 外れる確率は差だけで決まる（同じ速さ・遅い人は外れない）。魔法と毒の被害は外れない（Evs.Mass.Sim.Evade が確かめている）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsCombatAcceptEvadeTest, "Evs.Mass.Combat.Acceptance.Evade", EvsCombatAcceptFlags)
bool FEvsCombatAcceptEvadeTest::RunTest(const FString& Parameters)
{
	FCbWorld TestWorld;
	if (!TestTrue(TEXT("試験用のワールドを開始できる"), TestWorld.Start()))
	{
		TestWorld.Wrapper.ForwardErrorMessages(this);
		return false;
	}
	UEvsUnitSubsystem* Units = TestWorld.Units();
	if (!TestNotNull(TEXT("人物のサブシステムがある"), Units))
	{
		return false;
	}
	TArray<FString> Errors;
	const int32 IdleIdx = Units->RegisterBehaviorProgram(CbSingleAction(TEXT("cb_idle_evade"), EEvsAction::HoldPosition), Errors);
	const int32 AttackIdx = Units->RegisterBehaviorProgram(CbSingleAction(TEXT("cb_attack_evade"), EEvsAction::AttackNearest), Errors);
	if (!TestTrue(TEXT("行動プログラムを登録できる"), IdleIdx != INDEX_NONE && AttackIdx != INDEX_NONE))
	{
		return false;
	}
	// 3 組を離して置く。攻撃する側（敵）は攻撃 1・毒の重さ 3・0.2 秒ごと。被害は 1 回ごとにちょうど 1（攻撃 1 はゆらぎで 0.9〜1.1 → 四捨五入で 1）。
	struct FPair
	{
		int32 Attacker = 0;
		int32 Defender = 0;
	};
	auto SpawnPair = [&](double Y, float AttackerAgility, float DefenderAgility)
	{
		FPair Pair;
		FEvsUnitSpawnParams Attacker = CbUnit(EEvsTeam::Enemy, FVector(0.0, Y, 0.0), AttackIdx);
		Attacker.Attack = 1.f;
		Attacker.IntervalSec = 0.2f;
		Attacker.HitPoisonLevel = 3;
		Attacker.Agility = AttackerAgility;
		Pair.Attacker = Units->SpawnUnit(Attacker);
		FEvsUnitSpawnParams Defender = CbUnit(EEvsTeam::Ally, FVector(150.0, Y, 0.0), IdleIdx);
		Defender.Agility = DefenderAgility;
		Pair.Defender = Units->SpawnUnit(Defender);
		return Pair;
	};
	const FPair Fast = SpawnPair(0.0, 0.0, 1000.0);		// 差 1000 → 上限 35%
	const FPair Slow = SpawnPair(6000.0, 0.0, 0.0);		// 差 0 → 外れない
	const FPair Equal = SpawnPair(12000.0, 1000.0, 1000.0);	// 同じ速さ → 外れない
	bool bSlowDodged = false;
	bool bEqualDodged = false;
	for (int32 Frame = 0; Frame < 60 * 20; ++Frame)
	{
		TestWorld.Tick(1);
		bSlowDodged |= Units->IsUnitDodging(Slow.Defender);
		bEqualDodged |= Units->IsUnitDodging(Equal.Defender);
	}
	const float FastLost = 100000.f - CbHp(*Units, Fast.Defender);
	const float SlowLost = 100000.f - CbHp(*Units, Slow.Defender);
	const float EqualLost = 100000.f - CbHp(*Units, Equal.Defender);
	const int32 Dodges = Units->DodgeCount;
	const float Landed = FastLost + SlowLost + EqualLost;
	TestFalse(TEXT("速さが 0 の相手は、速さ 0 の攻撃を外させない"), bSlowDodged);
	TestFalse(TEXT("同じ速さ（1000 と 1000）なら外れない"), bEqualDodged);
	TestTrue(TEXT("速い相手はよけた"), Dodges > 0);
	// 外れた分だけ当たりが減る：3 組とも約 20 ÷ 0.2 = 90〜100 回ほど攻撃し、当たった数 = 失った体力（1 回 1）。
	const float FastTotal = FastLost + static_cast<float>(Dodges);
	TestTrue(FString::Printf(TEXT("速い相手への攻撃は約 100 回のうち 15〜55%% が外れた（当たり %.0f・外れ %d）"), FastLost, Dodges),
		FastTotal >= 70.f && FastTotal <= 105.f && Dodges >= FastTotal * 0.15f && Dodges <= FastTotal * 0.55f);
	TestTrue(FString::Printf(TEXT("遅い相手・同じ速さの相手は、ほぼ全部当たる（%.0f・%.0f）"), SlowLost, EqualLost), SlowLost >= 70.f && EqualLost >= 70.f);
	// 外れたら被害も毒も無い：毒を付ける攻撃が通った回数（被害が出た回数）と、付けた毒の数が一致する。
	TestEqual(TEXT("毒が付いた回数は、当たった数と同じ（外れた攻撃は毒も付けない）"), static_cast<float>(Units->StatusAppliedCount), Landed);
	// 連続して毒を付けられても、重さは重ならず、攻撃の重さ（3）のまま。
	TestEqual(TEXT("速い相手の毒の重さは 3 のまま（連続付与で重ならない）"), Units->GetUnitPoisonLevel(Fast.Defender), 3);
	TestEqual(TEXT("遅い相手の毒の重さも 3"), Units->GetUnitPoisonLevel(Slow.Defender), 3);
	Units->DespawnAllUnits();
	return true;
}

// ---------------- 07 回復 ----------------

// 07.01.01・07.02.01：満タン・瀕死・戦闘不能が混ざった場面。回復は体力の割合がいちばん低い人から順に、最大を超えず、
// 満タンの人・体力 0 の人には起きない。同じ人への 2 人分の回復は足し合わせ、最大で止まる。対象が離脱したら回復は止まる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsCombatAcceptHealTest, "Evs.Mass.Combat.Acceptance.Heal", EvsCombatAcceptFlags)
bool FEvsCombatAcceptHealTest::RunTest(const FString& Parameters)
{
	FCbWorld TestWorld;
	if (!TestTrue(TEXT("試験用のワールドを開始できる"), TestWorld.Start()))
	{
		TestWorld.Wrapper.ForwardErrorMessages(this);
		return false;
	}
	UEvsUnitSubsystem* Units = TestWorld.Units();
	if (!TestNotNull(TEXT("人物のサブシステムがある"), Units))
	{
		return false;
	}
	TArray<FString> Errors;
	const int32 HealIdx = Units->RegisterBehaviorProgram(CbIfThenHold(TEXT("cb_heal"), EEvsCondition::AllyHpBelow, 100.f, EEvsAction::HealWeakestAlly), Errors);
	const int32 IdleIdx = Units->RegisterBehaviorProgram(CbSingleAction(TEXT("cb_idle_heal"), EEvsAction::HoldPosition), Errors);
	if (!TestTrue(TEXT("行動プログラムを登録できる"), HealIdx != INDEX_NONE && IdleIdx != INDEX_NONE))
	{
		return false;
	}
	auto SpawnAlly = [&](const FVector& At, int32 Behavior, float HealPower, float CooldownSec)
	{
		FEvsUnitSpawnParams P = CbUnit(EEvsTeam::Ally, At, Behavior);
		P.MaxHp = 100.f;
		P.RangeCm = 300.f;
		P.HealPower = HealPower;
		P.HealCooldownSec = CooldownSec;
		return Units->SpawnUnit(P);
	};

	// (1) 満タン・瀕死・体力 60%・戦闘不能の 4 人と、支援役 1 人（1 回 30、待ち時間 1 秒）。
	{
		const int32 Healer = SpawnAlly(FVector(0.0, 0.0, 0.0), HealIdx, 30.f, 1.f);
		const int32 NearDeath = SpawnAlly(FVector(200.0, 0.0, 0.0), IdleIdx, 0.f, 1.f);
		const int32 Mid = SpawnAlly(FVector(-200.0, 0.0, 0.0), IdleIdx, 0.f, 1.f);
		const int32 Full = SpawnAlly(FVector(0.0, 200.0, 0.0), IdleIdx, 0.f, 1.f);
		const int32 Dead = SpawnAlly(FVector(0.0, -200.0, 0.0), IdleIdx, 0.f, 1.f);
		Units->SetUnitHealth(NearDeath, 1.f);
		Units->SetUnitHealth(Mid, 60.f);
		Units->SetUnitHealth(Dead, 0.f);
		bool bOverMax = false;
		bool bFirstHealWasNearDeath = false;
		bool bFirstChecked = false;
		for (int32 Frame = 0; Frame < 60 * 15; ++Frame)
		{
			TestWorld.Tick(1);
			for (const int32 Id : { Healer, NearDeath, Mid, Full })
			{
				float Hp = 0.f, MaxHp = 0.f;
				Units->GetUnitHealth(Id, Hp, MaxHp);
				bOverMax |= Hp > MaxHp;
			}
			if (!bFirstChecked && Units->HealCount >= 1)
			{
				bFirstChecked = true;
				bFirstHealWasNearDeath = CbHp(*Units, NearDeath) == 31.f && CbHp(*Units, Mid) == 60.f;
			}
		}
		TestFalse(TEXT("回復で最大の体力を超えた人はいない"), bOverMax);
		TestTrue(TEXT("最初の回復は、体力の割合がいちばん低い瀕死の人（1 → 31）。60% の人はまだ"), bFirstHealWasNearDeath);
		TestEqual(TEXT("瀕死だった人は満たん"), CbHp(*Units, NearDeath), 100.f);
		TestEqual(TEXT("60% だった人は満たん"), CbHp(*Units, Mid), 100.f);
		TestEqual(TEXT("満たんだった人はそのまま"), CbHp(*Units, Full), 100.f);
		TestEqual(TEXT("戦闘不能（体力 0）の人は回復で戻らない"), CbHp(*Units, Dead), 0.f);
		// 瀕死 1→31→61→91→100（4 回）、60% は 60→90→100（2 回）。回復の量の合計は欠けていた分だけ：99 + 40。
		TestEqual(TEXT("回復の回数は 6（満タンの人・体力 0 の人には起きない）"), Units->HealCount, 6);
		TestEqual(TEXT("回復した量の合計は、欠けていた分 139（最大を超えた分は数えない）"), Units->TotalHealed, 139.f);
	}

	// (2) 2 人の支援役が同じ人を回復する：足し合わせ、最大で止まる（50 + 30 + 30 は 100）。
	{
		Units->DespawnAllUnits();
		const float HealedBefore = Units->TotalHealed;
		SpawnAlly(FVector(0.0, 0.0, 0.0), HealIdx, 30.f, 100.f);
		SpawnAlly(FVector(0.0, 300.0, 0.0), HealIdx, 30.f, 100.f);
		const int32 Hurt = SpawnAlly(FVector(200.0, 150.0, 0.0), IdleIdx, 0.f, 1.f);
		Units->SetUnitHealth(Hurt, 50.f);
		TestWorld.Tick(60 * 5);
		TestEqual(TEXT("2 人分の回復で、体力は最大の 100 で止まる"), CbHp(*Units, Hurt), 100.f);
		TestEqual(TEXT("回復した量は欠けていた 50（60 ではない）"), Units->TotalHealed - HealedBefore, 50.f);
	}

	// (3) 対象が離脱（消えた）：そのあとは回復が起きず、何も壊れない。
	{
		Units->DespawnAllUnits();
		const int32 HealBase = Units->HealCount;
		SpawnAlly(FVector(0.0, 0.0, 0.0), HealIdx, 10.f, 1.f);
		const int32 Hurt = SpawnAlly(FVector(200.0, 0.0, 0.0), IdleIdx, 0.f, 1.f);
		Units->SetUnitHealth(Hurt, 10.f);
		int32 Frame = 0;
		while (Units->HealCount < HealBase + 1 && Frame++ < 60 * 5)
		{
			TestWorld.Tick(1);
		}
		TestTrue(TEXT("離脱の前に、回復が 1 回起きた"), Units->HealCount >= HealBase + 1);
		TestTrue(TEXT("対象を消せる"), Units->DespawnUnit(Hurt));
		const int32 CountAfterLeave = Units->HealCount;
		TestWorld.Tick(60 * 3);
		TestEqual(TEXT("対象が離脱したあとは回復が起きない"), Units->HealCount, CountAfterLeave);
		TestFalse(TEXT("離脱した人の体力は読めない"), CbAlive(*Units, Hurt));
	}
	Units->DespawnAllUnits();
	return true;
}

// ---------------- 08 支援 ----------------

// 08.01〜03：強化は範囲（支援役の中心から相手の中心まで 8m）の内側だけに付き、付いたあとは範囲を出ても時間まで残る。
// 同じ強化は重ならない（再付与は残り時間と強さの大きい方）。支援役が離脱しても、付いた強化は時間まで残る。
// 治療は 1 回で毒を 1 段だけ軽くし、強化は付けない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsCombatAcceptSupportTest, "Evs.Mass.Combat.Acceptance.Support", EvsCombatAcceptFlags)
bool FEvsCombatAcceptSupportTest::RunTest(const FString& Parameters)
{
	FCbWorld TestWorld;
	if (!TestTrue(TEXT("試験用のワールドを開始できる"), TestWorld.Start()))
	{
		TestWorld.Wrapper.ForwardErrorMessages(this);
		return false;
	}
	UEvsUnitSubsystem* Units = TestWorld.Units();
	if (!TestNotNull(TEXT("人物のサブシステムがある"), Units))
	{
		return false;
	}
	TArray<FString> Errors;
	const int32 IdleIdx = Units->RegisterBehaviorProgram(CbSingleAction(TEXT("cb_idle_support"), EEvsAction::HoldPosition), Errors);
	const int32 BuffIdx = Units->RegisterBehaviorProgram(CbSingleAction(TEXT("cb_buff_support"), EEvsAction::BuffAllies), Errors);
	const int32 CureIdx = Units->RegisterBehaviorProgram(CbIfThenHold(TEXT("cb_cure_support"), EEvsCondition::AllyHasStatus, 0.f, EEvsAction::CureAlly), Errors);
	if (!TestTrue(TEXT("行動プログラムを登録できる"), IdleIdx != INDEX_NONE && BuffIdx != INDEX_NONE && CureIdx != INDEX_NONE))
	{
		return false;
	}
	auto SpawnSupporter = [&](const FVector& At, int32 Behavior)
	{
		FEvsUnitSpawnParams P = CbUnit(EEvsTeam::Ally, At, Behavior);
		P.MaxHp = 100.f;
		P.RangeCm = 300.f;
		P.HealPower = 20.f;
		P.HealCooldownSec = 1.f;
		return Units->SpawnUnit(P);
	};

	// (1) 同種の強化の再付与：重ならず、残り時間と強さは大きい方を取る。
	{
		const int32 Id = Units->SpawnUnit(CbUnit(EEvsTeam::Ally, FVector::ZeroVector, IdleIdx));
		TestTrue(TEXT("強化を付けられる"), Units->AddUnitStatus(Id, EEvsStatusKind::AttackUp, 15.f, 0.3f));
		TestWorld.Tick(2);
		TestTrue(TEXT("攻撃が 1.3 倍"), CbNear(Units->GetUnitAttackScale(Id), 1.3f));
		TestTrue(TEXT("同じ強化をもう一度付けても付けられる"), Units->AddUnitStatus(Id, EEvsStatusKind::AttackUp, 15.f, 0.3f));
		TestWorld.Tick(2);
		TestTrue(TEXT("同じ強化は重ならない（1.69 倍にならず 1.3 倍のまま）"), CbNear(Units->GetUnitAttackScale(Id), 1.3f));
		TestWorld.Tick(60 * 5);
		float Remaining = 0.f;
		TestTrue(TEXT("5 秒たつと、残りは約 10 秒"), Units->GetUnitStatus(Id, EEvsStatusKind::AttackUp, Remaining) && Remaining > 9.5f && Remaining < 10.5f);
		Units->AddUnitStatus(Id, EEvsStatusKind::AttackUp, 15.f, 0.3f);
		TestTrue(TEXT("再付与で、残り時間が 15 秒へ延びる"), Units->GetUnitStatus(Id, EEvsStatusKind::AttackUp, Remaining) && Remaining > 14.5f);
		Units->AddUnitStatus(Id, EEvsStatusKind::AttackUp, 3.f, 0.1f);
		TestWorld.Tick(2);
		TestTrue(TEXT("短く弱い再付与は、残り時間も強さも下げない（15 秒・1.3 倍のまま）"),
			Units->GetUnitStatus(Id, EEvsStatusKind::AttackUp, Remaining) && Remaining > 14.f && CbNear(Units->GetUnitAttackScale(Id), 1.3f));
		Units->AddUnitStatus(Id, EEvsStatusKind::AttackUp, 3.f, 0.5f);
		TestWorld.Tick(2);
		TestTrue(TEXT("強い再付与は強さを上げる（1.5 倍）"), CbNear(Units->GetUnitAttackScale(Id), 1.5f));
		// 時間で切れて、倍率が 1 に戻る。
		Units->DespawnAllUnits();
		const int32 Short = Units->SpawnUnit(CbUnit(EEvsTeam::Ally, FVector::ZeroVector, IdleIdx));
		Units->AddUnitStatus(Short, EEvsStatusKind::AttackUp, 1.f, 0.3f);
		TestWorld.Tick(90);
		TestFalse(TEXT("1 秒の強化は 1.5 秒後に切れている"), CbHasStatus(*Units, Short, EEvsStatusKind::AttackUp));
		TestEqual(TEXT("切れたら攻撃の倍率は 1 に戻る"), Units->GetUnitAttackScale(Short), 1.f);
	}

	// (2) 範囲の境界と出入り、支援役の離脱。
	{
		Units->DespawnAllUnits();
		const int32 Buffer = SpawnSupporter(FVector::ZeroVector, BuffIdx);
		const int32 Edge = Units->SpawnUnit(CbUnit(EEvsTeam::Ally, FVector(EvsSupport::BuffRadiusCm, 0.0, 0.0), IdleIdx));
		const int32 Out = Units->SpawnUnit(CbUnit(EEvsTeam::Ally, FVector(-EvsSupport::BuffRadiusCm - 1.0, 0.0, 0.0), IdleIdx));
		const int32 Enemy = Units->SpawnUnit(CbUnit(EEvsTeam::Enemy, FVector(0.0, 400.0, 0.0), IdleIdx));
		TestWorld.Tick(60 * 3);
		TestTrue(TEXT("支援役自身も強まる"), CbHasStatus(*Units, Buffer, EEvsStatusKind::AttackUp));
		TestTrue(TEXT("ちょうど 8m（範囲の境目）の味方は強まる"), CbHasStatus(*Units, Edge, EEvsStatusKind::AttackUp));
		TestFalse(TEXT("8m をわずかに（1cm）超えた味方は強まらない"), CbHasStatus(*Units, Out, EEvsStatusKind::AttackUp));
		TestFalse(TEXT("範囲の中の敵は強まらない（味方だけ）"), CbHasStatus(*Units, Enemy, EEvsStatusKind::AttackUp));
		TestEqual(TEXT("強めた人数は 2（支援役と境目の味方）"), Units->BuffCount, 2);

		// 強まった味方が範囲を出ても、強化は時間まで残る（範囲の外で解けない）。範囲の外にいた味方が入れば、強まる。
		Units->SetUnitLocation(Edge, FVector(6000.0, 0.0, 0.0));
		Units->SetUnitLocation(Out, FVector(300.0, 0.0, 0.0));
		TestWorld.Tick(60 * 3);
		TestTrue(TEXT("範囲を出た味方の強化は、時間まで残っている"), CbHasStatus(*Units, Edge, EEvsStatusKind::AttackUp) && CbNear(Units->GetUnitAttackScale(Edge), 1.3f));
		TestTrue(TEXT("範囲へ入った味方は強まる"), CbHasStatus(*Units, Out, EEvsStatusKind::AttackUp));

		// 支援役が離脱しても、付いた強化は時間まで残り、時間で終わる（支援役につながっていない）。
		TestTrue(TEXT("支援役を離脱させられる"), Units->DespawnUnit(Buffer));
		TestWorld.Tick(60);
		TestTrue(TEXT("支援役が離脱しても強化は残る"), CbHasStatus(*Units, Out, EEvsStatusKind::AttackUp) && CbNear(Units->GetUnitAttackScale(Out), 1.3f));
		bool bEnded = false;
		for (int32 Frame = 0; Frame < 60 * 20 && !bEnded; ++Frame)
		{
			TestWorld.Tick(1);
			bEnded = !CbHasStatus(*Units, Out, EEvsStatusKind::AttackUp) && !CbHasStatus(*Units, Edge, EEvsStatusKind::AttackUp);
		}
		TestTrue(TEXT("残る支援役がいなければ、強化は時間（15 秒）で終わる"), bEnded);
		// 時間が尽きたフレームまでは効き目を数え、印はそのフレームの終わりに消える（ストップと同じ）。倍率は次のフレームで 1 に戻る。
		TestWorld.Tick(1);
		TestEqual(TEXT("終わった次のフレームで、攻撃の倍率は 1"), Units->GetUnitAttackScale(Out), 1.f);
	}

	// (3) 治療と強化の区別：治療は毒を 1 回に 1 段だけ軽くし、強化は付けない。毒は治療では「レクトコ」にならない（どくけしだけ）。
	{
		Units->DespawnAllUnits();
		SpawnSupporter(FVector::ZeroVector, CureIdx);
		FEvsUnitSpawnParams SickParams = CbUnit(EEvsTeam::Ally, FVector(200.0, 0.0, 0.0), IdleIdx);
		SickParams.MaxHp = 100.f;
		const int32 Sick = Units->SpawnUnit(SickParams);
		TestTrue(TEXT("重さ 3 の毒を付けられる"), Units->AddUnitStatus(Sick, EEvsStatusKind::Poison, 60.f, 3.f));
		TestEqual(TEXT("毒の名前はミニサコ"), Units->GetUnitPoisonName(Sick), FString(TEXT("ミニサコ")));
		auto WaitCures = [&](int32 Count)
		{
			int32 Frame = 0;
			while (Units->CureCount < Count && Frame++ < 60 * 8)
			{
				TestWorld.Tick(1);
			}
			return Units->CureCount >= Count;
		};
		TestTrue(TEXT("1 回目の治療が起きる"), WaitCures(1));
		TestEqual(TEXT("1 回の治療で毒は 1 段だけ軽くなる（3 → 2）"), Units->GetUnitPoisonLevel(Sick), 2);
		TestEqual(TEXT("治療で軽くなった毒はレクト（レクトコにならない）"), Units->GetUnitPoisonName(Sick), FString(TEXT("レクト")));
		TestFalse(TEXT("治療は強化を付けない"), CbHasStatus(*Units, Sick, EEvsStatusKind::AttackUp));
		TestTrue(TEXT("2 回目の治療が起きる"), WaitCures(2));
		TestEqual(TEXT("毒は重さ 1（ドヌイ）"), Units->GetUnitPoisonName(Sick), FString(TEXT("ドヌイ")));
		TestTrue(TEXT("3 回目の治療が起きる"), WaitCures(3));
		TestEqual(TEXT("毒が消えた"), Units->GetUnitPoisonLevel(Sick), 0);
		TestEqual(TEXT("状態の欄は空"), Units->GetUnitStatusText(Sick), FString());
		TestWorld.Tick(60 * 3);
		TestEqual(TEXT("治った人を治し続けない（治療は 3 回のまま）"), Units->CureCount, 3);
		TestEqual(TEXT("毒の治療では体力は変わらない"), CbHp(*Units, Sick), 100.f);
	}
	Units->DespawnAllUnits();
	return true;
}

// ---------------- 13 状態異常 ----------------

// 13.01〜04：状態は毒・ストップ・強化。毒だけを治しても、ほかの状態と、その結果（動けない・攻撃の倍率）は残る。
// ストップは攻撃を受けても解けない。毒の連続付与は重さの大きい方を取り、時間では消えない。毒の名前は
// ミニサコ →（どくけしで）レクトコ → ドヌイ → 治る。保存して読み込むとレクトコはレクトに戻る。
// 仲間は、ストップで止まった敵を後回しにする（DEC-379(4)）。敵の側は、相手の止まり方を見ない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsCombatAcceptStoppedLastTest, "Evs.Mass.Combat.Acceptance.StoppedLast", EvsCombatAcceptFlags)
bool FEvsCombatAcceptStoppedLastTest::RunTest(const FString& Parameters)
{
	FCbWorld TestWorld;
	UEvsUnitSubsystem* Units = TestWorld.Start() ? TestWorld.Units() : nullptr;
	if (!TestNotNull(TEXT("人物のサブシステムがある"), Units))
	{
		return false;
	}
	TArray<FString> Errors;
	const int32 IdleIdx = Units->RegisterBehaviorProgram(CbSingleAction(TEXT("cb_idle_stopped"), EEvsAction::HoldPosition), Errors);
	const int32 WeakIdx = Units->RegisterBehaviorProgram(CbSingleAction(TEXT("cb_weak_stopped"), EEvsAction::AttackWeakest), Errors);
	// 狙う人 1 人と、近い相手・遠い相手。止める相手を選んで、狙いを見る。
	auto Aim = [&](EEvsTeam Seeker, int32 Behavior, bool bStopNear, bool bStopFar, float StopSec = 60.f, int32 Frames = 90)
	{
		Units->DespawnAllUnits();
		const EEvsTeam Other = Seeker == EEvsTeam::Ally ? EEvsTeam::Enemy : EEvsTeam::Ally;
		const int32 Near = Units->SpawnUnit(CbUnit(Other, FVector(500.0, 0.0, 0.0), IdleIdx));
		const int32 Far = Units->SpawnUnit(CbUnit(Other, FVector(2000.0, 0.0, 0.0), IdleIdx));
		if (bStopNear) { Units->AddUnitStatus(Near, EEvsStatusKind::Stop, StopSec, 0.f); }
		if (bStopFar) { Units->AddUnitStatus(Far, EEvsStatusKind::Stop, StopSec, 0.f); }
		if (Behavior == WeakIdx)
		{
			Units->QueueAreaAttack(FVector(500.0, 0.0, 0.0), 80.f, Seeker, 50000.f, 0);	// 近い相手を弱らせる
		}
		TestWorld.Tick(2);
		const int32 Id = Units->SpawnUnit(CbUnit(Seeker, FVector::ZeroVector, Behavior));
		TestWorld.Tick(Frames);
		const int32 Target = Units->GetUnitTargetUnitId(Id);
		return Target == Near ? 1 : Target == Far ? 2 : 0;
	};
	const EEvsTeam Ally = EEvsTeam::Ally;
	TestEqual(TEXT("だれも止まっていなければ、近い敵"), Aim(Ally, IdleIdx, false, false), 1);
	TestEqual(TEXT("近い敵が止まっていれば、動いている遠い敵"), Aim(Ally, IdleIdx, true, false), 2);
	TestEqual(TEXT("みんな止まっていれば、近い敵"), Aim(Ally, IdleIdx, true, true), 1);
	TestEqual(TEXT("ストップが切れれば、近い敵へ戻る"), Aim(Ally, IdleIdx, true, false, 1.f, 180), 1);
	TestEqual(TEXT("弱った敵を狙う人：止まっていなければ、弱った近い敵"), Aim(Ally, WeakIdx, false, false), 1);
	TestEqual(TEXT("弱った敵を狙う人：弱った敵が止まっていれば、動いている敵"), Aim(Ally, WeakIdx, true, false), 2);
	TestEqual(TEXT("敵の側は、止まった相手でも近ければ狙う"), Aim(EEvsTeam::Enemy, IdleIdx, true, false), 1);
	Units->DespawnAllUnits();
	return true;
}

// 敵ごとの魔法の倍率（DEC-379(6)）：属性の倍率と両方かかる。0 なら被害も状態も受けない。魔法でない攻撃には掛からない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsCombatAcceptResistMagicTest, "Evs.Mass.Combat.Acceptance.ResistMagic", EvsCombatAcceptFlags)
bool FEvsCombatAcceptResistMagicTest::RunTest(const FString& Parameters)
{
	FCbWorld TestWorld;
	UEvsUnitSubsystem* Units = TestWorld.Start() ? TestWorld.Units() : nullptr;
	if (!TestNotNull(TEXT("人物のサブシステムがある"), Units))
	{
		return false;
	}
	TArray<FString> Errors;
	const int32 IdleIdx = Units->RegisterBehaviorProgram(CbSingleAction(TEXT("cb_idle_resist"), EEvsAction::HoldPosition), Errors);
	const int32 CastIdx = Units->RegisterBehaviorProgram(CbSingleAction(TEXT("cb_cast_resist"), EEvsAction::CastSpell), Errors);
	FEvsUnitSpawnParams Caster = CbUnit(EEvsTeam::Enemy, FVector::ZeroVector, CastIdx);
	Caster.Attack = 1000.f;
	Caster.SpellPower = 1.f;
	Caster.SpellElement = EEvsElement::Fire;
	Caster.SpellRadiusCm = 500.f;
	Caster.SpellRangeCm = 1500.f;
	Caster.SpellCooldownSec = 100.f;
	Caster.SpellStatus = EEvsStatusKind::Stop;
	Caster.SpellStatusSec = 60.f;
	Units->SpawnUnit(Caster);
	auto Target = [&](double Y, float Magic, float Fire)
	{
		FEvsUnitSpawnParams Params = CbUnit(EEvsTeam::Ally, FVector(1000.0, Y, 0.0), IdleIdx);
		Params.ResistMagic = Magic;
		Params.ResistFire = Fire;
		return Units->SpawnUnit(Params);
	};
	const int32 Normal = Target(0.0, 1.f, 1.f);
	const int32 Half = Target(100.0, 0.5f, 1.f);
	const int32 Quarter = Target(-100.0, 0.5f, 0.5f);
	const int32 Immune = Target(200.0, 0.f, 1.f);
	TestWorld.Tick(60 * 4);
	auto Lost = [&](int32 Id) { return 100000.f - CbHp(*Units, Id); };
	auto InRange = [&](const TCHAR* Who, int32 Id, float Scale)
	{
		const float Got = Lost(Id);
		TestTrue(FString::Printf(TEXT("%s：被害 %.0f は 1000 × %.2f の 0.9〜1.1 倍"), Who, Got, Scale), Got >= 1000.f * Scale * 0.9f - 1.f && Got <= 1000.f * Scale * 1.1f + 1.f);
	};
	InRange(TEXT("普通の人"), Normal, 1.f);
	InRange(TEXT("魔法に半分の人"), Half, 0.5f);
	InRange(TEXT("魔法にも火にも半分の人"), Quarter, 0.25f);
	TestTrue(TEXT("魔法を受けない人は、被害も状態も無い"), Lost(Immune) == 0.f && !CbHasStatus(*Units, Immune, EEvsStatusKind::Stop));
	TestTrue(TEXT("普通の人は止まる"), CbHasStatus(*Units, Normal, EEvsStatusKind::Stop));
	// 魔法でない攻撃（体当たりと同じ道）。
	const float Before = Lost(Immune);
	Units->QueueAreaAttack(FVector(1000.0, 200.0, 0.0), 60.f, EEvsTeam::Enemy, 1000.f, 0);
	TestWorld.Tick(2);
	TestTrue(TEXT("魔法でない攻撃は、そのまま受ける"), Lost(Immune) - Before >= 899.f);
	Units->DespawnAllUnits();
	return true;
}

// 水の被害の倍率（ウロコのよろい。DEC-417(3)・418）：魔法の倍率と両方かかる。雷と属性なしは減らない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsCombatAcceptWaterTakenTest, "Evs.Mass.Combat.Acceptance.WaterTaken", EvsCombatAcceptFlags)
bool FEvsCombatAcceptWaterTakenTest::RunTest(const FString& Parameters)
{
	FCbWorld TestWorld;
	UEvsUnitSubsystem* Units = TestWorld.Start() ? TestWorld.Units() : nullptr;
	if (!TestNotNull(TEXT("人物のサブシステムがある"), Units))
	{
		return false;
	}
	TArray<FString> Errors;
	const int32 IdleIdx = Units->RegisterBehaviorProgram(CbSingleAction(TEXT("cb_idle_water"), EEvsAction::HoldPosition), Errors);
	const int32 CastIdx = Units->RegisterBehaviorProgram(CbSingleAction(TEXT("cb_cast_water"), EEvsAction::CastSpell), Errors);
	// 1000 の魔法を 1 回当て、普通の人・よろいの人・よろいと魔法半分の人の被害を見る。
	auto CastOnce = [&](const TCHAR* Name, EEvsElement Element, float WornScale)
	{
		Units->DespawnAllUnits();
		FEvsUnitSpawnParams Caster = CbUnit(EEvsTeam::Enemy, FVector::ZeroVector, CastIdx);
		Caster.Attack = 1000.f;
		Caster.SpellPower = 1.f;
		Caster.SpellElement = Element;
		Caster.SpellRadiusCm = 500.f;
		Caster.SpellRangeCm = 1500.f;
		Caster.SpellCooldownSec = 100.f;
		Units->SpawnUnit(Caster);
		auto Target = [&](double Y, float Taken, float Magic)
		{
			FEvsUnitSpawnParams Params = CbUnit(EEvsTeam::Ally, FVector(1000.0, Y, 0.0), IdleIdx);
			Params.ResistFire = Taken;
			Params.ResistIce = Taken;
			Params.ResistWater = Taken;
			Params.ResistMagic = Magic;
			return Units->SpawnUnit(Params);
		};
		const int32 Normal = Target(0.0, 1.f, 1.f);
		const int32 Worn = Target(100.0, 0.75f, 1.f);
		const int32 Both = Target(-100.0, 0.75f, 0.5f);
		TestWorld.Tick(60 * 4);
		auto InRange = [&](const TCHAR* Who, int32 Id, float Scale)
		{
			const float Got = 100000.f - CbHp(*Units, Id);
			TestTrue(FString::Printf(TEXT("%s・%s：被害 %.0f は 1000 × %.3f の 0.9〜1.1 倍"), Name, Who, Got, Scale), Got >= 1000.f * Scale * 0.9f - 1.f && Got <= 1000.f * Scale * 1.1f + 1.f);
		};
		InRange(TEXT("普通の人"), Normal, 1.f);
		InRange(TEXT("よろいの人"), Worn, WornScale);
		InRange(TEXT("よろいと魔法半分の人"), Both, WornScale * 0.5f);
	};
	CastOnce(TEXT("水"), EEvsElement::Water, 0.75f);
	CastOnce(TEXT("雷"), EEvsElement::Lightning, 1.f);
	CastOnce(TEXT("属性なし"), EEvsElement::None, 1.f);

	// 付け替えのときに使う関数。負は 0 に収める。
	const int32 Changed = Units->SpawnUnit(CbUnit(EEvsTeam::Ally, FVector(5000.0, 0.0, 0.0), IdleIdx));
	float Fire = 0.f;
	float Ice = 0.f;
	float Water = 0.f;
	TestTrue(TEXT("倍率を変えて読める"), Units->SetUnitResists(Changed, 0.75f, 0.5f, -1.f) && Units->GetUnitResists(Changed, Fire, Ice, Water) && Fire == 0.75f && Ice == 0.5f && Water == 0.f);
	TestFalse(TEXT("いない人の倍率は変えられない"), Units->SetUnitResists(0, 1.f, 1.f, 1.f));
	Units->DespawnAllUnits();
	return true;
}

// 水の魔物への倍率（トライデント。DEC-417(2)）：近接と体当たりだけに効き、矢には効かない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsCombatAcceptAquaticScaleTest, "Evs.Mass.Combat.Acceptance.AquaticScale", EvsCombatAcceptFlags)
bool FEvsCombatAcceptAquaticScaleTest::RunTest(const FString& Parameters)
{
	FCbWorld TestWorld;
	UEvsUnitSubsystem* Units = TestWorld.Start() ? TestWorld.Units() : nullptr;
	if (!TestNotNull(TEXT("人物のサブシステムがある"), Units))
	{
		return false;
	}
	TArray<FString> Errors;
	const int32 IdleIdx = Units->RegisterBehaviorProgram(CbSingleAction(TEXT("cb_idle_aquatic"), EEvsAction::HoldPosition), Errors);
	const int32 AttackIdx = Units->RegisterBehaviorProgram(CbSingleAction(TEXT("cb_attack_aquatic"), EEvsAction::AttackNearest), Errors);
	auto Check = [&](const TCHAR* Name, float Got, float Scale)
	{
		TestTrue(FString::Printf(TEXT("%s：被害 %.0f は 1000 × %.1f の 0.9〜1.1 倍"), Name, Got, Scale), Got >= 1000.f * Scale * 0.9f - 1.f && Got <= 1000.f * Scale * 1.1f + 1.f);
	};
	// 弓と剣を持つ人が、Distance の敵へ始めの 1 撃を当てたときの被害。近ければ剣、遠ければ矢。
	auto FirstHit = [&](float Scale, bool bAquatic, double Distance)
	{
		Units->DespawnAllUnits();
		FEvsUnitSpawnParams Attacker = CbUnit(EEvsTeam::Ally, FVector::ZeroVector, AttackIdx);
		Attacker.Attack = 1000.f;
		Attacker.RangeCm = 1500.f;
		Attacker.MeleeAttack = 1000.f;
		Attacker.MeleeRangeCm = 150.f;
		Attacker.IntervalSec = 100.f;
		Attacker.AquaticScale = Scale;
		Units->SpawnUnit(Attacker);
		FEvsUnitSpawnParams Foe = CbUnit(EEvsTeam::Enemy, FVector(Distance, 0.0, 0.0), IdleIdx);
		Foe.Attack = 0.f;
		Foe.bAquatic = bAquatic;
		const int32 FoeId = Units->SpawnUnit(Foe);
		float Lost = 0.f;
		for (int32 Frame = 0; Frame < 60 * 5 && Lost <= 0.f; ++Frame)
		{
			TestWorld.Tick(1);
			Lost = 100000.f - CbHp(*Units, FoeId);
		}
		return Lost;
	};
	Check(TEXT("近接・水の魔物"), FirstHit(1.5f, true, 100.0), 1.5f);
	Check(TEXT("近接・ほかの敵"), FirstHit(1.5f, false, 100.0), 1.f);
	Check(TEXT("同じ人の矢・水の魔物"), FirstHit(1.5f, true, 1000.0), 1.f);
	Check(TEXT("倍率 1 の人の近接・水の魔物"), FirstHit(1.f, true, 100.0), 1.f);
	Check(TEXT("倍率 1 の人の近接・ほかの敵"), FirstHit(1.f, false, 100.0), 1.f);

	// 主人公の体当たり（範囲の攻撃）。1 回の攻撃に、水の魔物とほかの敵を両方入れる。
	auto Tackle = [&](float Scale, float& OutAquatic, float& OutOther)
	{
		Units->DespawnAllUnits();
		const int32 HeroId = Units->SpawnUnit(CbUnit(EEvsTeam::Ally, FVector::ZeroVector, IdleIdx));
		Units->SetUnitAquaticScale(HeroId, Scale);
		FEvsUnitSpawnParams Foe = CbUnit(EEvsTeam::Enemy, FVector(2000.0, 100.0, 0.0), IdleIdx);
		Foe.Attack = 0.f;
		const int32 Other = Units->SpawnUnit(Foe);
		Foe.Location.Y = -100.0;
		Foe.bAquatic = true;
		const int32 Aquatic = Units->SpawnUnit(Foe);
		TestWorld.Tick(2);
		Units->QueueAreaAttack(FVector(2000.0, 0.0, 0.0), 200.f, EEvsTeam::Ally, 1000.f, HeroId);
		TestWorld.Tick(2);
		OutAquatic = 100000.f - CbHp(*Units, Aquatic);
		OutOther = 100000.f - CbHp(*Units, Other);
	};
	float ToAquatic = 0.f;
	float ToOther = 0.f;
	Tackle(1.5f, ToAquatic, ToOther);
	Check(TEXT("体当たり・水の魔物"), ToAquatic, 1.5f);
	Check(TEXT("体当たり・ほかの敵"), ToOther, 1.f);
	Tackle(1.f, ToAquatic, ToOther);
	Check(TEXT("倍率 1 の体当たり・水の魔物"), ToAquatic, 1.f);
	Check(TEXT("倍率 1 の体当たり・ほかの敵"), ToOther, 1.f);
	TestEqual(TEXT("いない人の倍率は 1"), Units->GetUnitAquaticScale(0), 1.f);
	Units->DespawnAllUnits();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsCombatAcceptStatusTest, "Evs.Mass.Combat.Acceptance.Status", EvsCombatAcceptFlags)
bool FEvsCombatAcceptStatusTest::RunTest(const FString& Parameters)
{
	FCbWorld TestWorld;
	if (!TestTrue(TEXT("試験用のワールドを開始できる"), TestWorld.Start()))
	{
		TestWorld.Wrapper.ForwardErrorMessages(this);
		return false;
	}
	UEvsUnitSubsystem* Units = TestWorld.Units();
	if (!TestNotNull(TEXT("人物のサブシステムがある"), Units))
	{
		return false;
	}
	TArray<FString> Errors;
	const int32 IdleIdx = Units->RegisterBehaviorProgram(CbSingleAction(TEXT("cb_idle_status"), EEvsAction::HoldPosition), Errors);
	if (!TestTrue(TEXT("行動プログラムを登録できる"), IdleIdx != INDEX_NONE))
	{
		return false;
	}
	auto SpawnAlly = [&]() { return Units->SpawnUnit(CbUnit(EEvsTeam::Ally, FVector::ZeroVector, IdleIdx)); };

	// (1) 3 つの状態がかかった人から、毒だけを治す。
	{
		const int32 Victim = SpawnAlly();
		const int32 Attacker = Units->SpawnUnit(CbUnit(EEvsTeam::Enemy, FVector(5000.0, 0.0, 0.0), IdleIdx));
		Units->AddUnitStatus(Victim, EEvsStatusKind::Stop, 1.f, 0.f);
		Units->AddUnitStatus(Victim, EEvsStatusKind::AttackUp, 60.f, EvsSupport::BuffMagnitude);
		Units->AddUnitStatus(Victim, EEvsStatusKind::Poison, 60.f, 2.f);
		TestWorld.Tick(2);
		TestEqual(TEXT("状態の欄は優先の順（ストップ・どく・こうげきアップ）に並ぶ"), Units->GetUnitStatusText(Victim), FString(TEXT("ストップ・どく（レクト）・こうげきアップ")));
		TestEqual(TEXT("ストップの間は歩く速さの倍率が 0"), Units->GetUnitSpeedScale(Victim), 0.f);
		TestTrue(TEXT("強化で攻撃が 1.3 倍"), CbNear(Units->GetUnitAttackScale(Victim), 1.3f));

		// ストップは、攻撃を受けても解けない。
		Units->QueueAreaAttack(FVector::ZeroVector, 80.f, EEvsTeam::Enemy, 10.f, Attacker);
		TestWorld.Tick(1);
		TestTrue(TEXT("攻撃を受けて体力が減った"), CbHp(*Units, Victim) < 100000.f);
		TestTrue(TEXT("攻撃を受けても、ストップは解けない"), CbHasStatus(*Units, Victim, EEvsStatusKind::Stop));

		// 毒だけを治す。残る状態と、その結果が正しく再計算される。
		TestEqual(TEXT("毒を 2 段治す"), Units->CureUnitPoison(Victim, 99), 2);
		TestWorld.Tick(1);
		TestEqual(TEXT("毒が消えた"), Units->GetUnitPoisonLevel(Victim), 0);
		TestTrue(TEXT("ストップは残っている"), CbHasStatus(*Units, Victim, EEvsStatusKind::Stop));
		TestTrue(TEXT("強化は残っている"), CbHasStatus(*Units, Victim, EEvsStatusKind::AttackUp));
		TestEqual(TEXT("ストップが残るので、まだ動けない"), Units->GetUnitSpeedScale(Victim), 0.f);
		TestTrue(TEXT("強化が残るので、攻撃は 1.3 倍のまま"), CbNear(Units->GetUnitAttackScale(Victim), 1.3f));
		TestEqual(TEXT("状態の欄は「ストップ・こうげきアップ」"), Units->GetUnitStatusText(Victim), FString(TEXT("ストップ・こうげきアップ")));

		// ストップが時間で終わると動ける。強化は残る。
		TestWorld.Tick(80);
		TestFalse(TEXT("ストップが時間で終わった"), CbHasStatus(*Units, Victim, EEvsStatusKind::Stop));
		TestEqual(TEXT("動けるようになった（歩く速さの倍率 1）"), Units->GetUnitSpeedScale(Victim), 1.f);
		TestTrue(TEXT("強化は残っていて、攻撃は 1.3 倍"), CbNear(Units->GetUnitAttackScale(Victim), 1.3f));
		TestEqual(TEXT("状態の欄は「こうげきアップ」だけ"), Units->GetUnitStatusText(Victim), FString(TEXT("こうげきアップ")));
	}

	// (2) 毒の連続付与：重い方を取り、時間では消えず、7 段の名前が付く。どくけしで 1 段ずつ軽くなる。
	{
		Units->DespawnAllUnits();
		const int32 Id = SpawnAlly();
		Units->AddUnitStatus(Id, EEvsStatusKind::Poison, 1.f, 2.f);
		Units->AddUnitStatus(Id, EEvsStatusKind::Poison, 1.f, 1.f);
		TestEqual(TEXT("軽い毒を重ねても、重さは重い方の 2 のまま"), Units->GetUnitPoisonLevel(Id), 2);
		Units->AddUnitStatus(Id, EEvsStatusKind::Poison, 1.f, 5.f);
		TestEqual(TEXT("重い毒を付けられると、重さは 5"), Units->GetUnitPoisonLevel(Id), 5);
		float Remaining = 0.f;
		TestTrue(TEXT("毒は時間で消えない形（残り時間が十分に長い）"), Units->GetUnitStatus(Id, EEvsStatusKind::Poison, Remaining) && Remaining > 1.0e8f);
		TestWorld.Tick(60 * 3);
		TestEqual(TEXT("3 秒たっても毒は消えない"), Units->GetUnitPoisonLevel(Id), 5);
		TestEqual(TEXT("重さ 5 はソルバ"), Units->GetUnitPoisonName(Id), FString(TEXT("ソルバ")));
		const TCHAR* Expected[] = { TEXT("どく（ファナン）"), TEXT("どく（ミニサコ）"), TEXT("どく（レクトコ）"), TEXT("どく（ドヌイ）"), TEXT("") };
		for (const TCHAR* Text : Expected)
		{
			TestEqual(TEXT("どくけしを 1 回使うと 1 段軽くなる"), Units->CureUnitPoison(Id, 1), 1);
			TestEqual(FString::Printf(TEXT("状態の欄が「%s」になる"), Text), Units->GetUnitStatusText(Id), FString(Text));
		}
		TestEqual(TEXT("毒が治った"), Units->GetUnitPoisonLevel(Id), 0);
		TestFalse(TEXT("毒の状態が無い"), CbHasStatus(*Units, Id, EEvsStatusKind::Poison));
		TestEqual(TEXT("毒が無い人にどくけしを使っても何も下がらない"), Units->CureUnitPoison(Id, 1), 0);
	}

	// (3) 保存して読み込むと、レクトコはレクトと表示される（保存するのは重さだけで、どくけしの印は保存しない）。
	{
		Units->DespawnAllUnits();
		const int32 Id = SpawnAlly();
		Units->AddUnitStatus(Id, EEvsStatusKind::Poison, 1.f, 3.f);
		Units->CureUnitPoison(Id, 1);
		TestEqual(TEXT("どくけしのあとはレクトコ"), Units->GetUnitPoisonName(Id), FString(TEXT("レクトコ")));
		const int32 SavedLevel = Units->GetUnitPoisonLevel(Id);
		TestEqual(TEXT("保存される重さは 2"), SavedLevel, 2);
		// 読み込み：人物を作り直し、保存した重さの毒を付ける（AEvsGameMode::ApplyPoisonFromRoster と同じ呼び方）。
		TestTrue(TEXT("人物を片づけられる"), Units->DespawnUnit(Id));
		const int32 Loaded = SpawnAlly();
		Units->AddUnitStatus(Loaded, EEvsStatusKind::Poison, 1.f, static_cast<float>(SavedLevel));
		TestEqual(TEXT("読み込むと、毒の重さは同じ 2"), Units->GetUnitPoisonLevel(Loaded), 2);
		TestEqual(TEXT("読み込んだあとの毒の名前はレクト"), Units->GetUnitPoisonName(Loaded), FString(TEXT("レクト")));
		TestEqual(TEXT("状態の欄はどく（レクト）"), Units->GetUnitStatusText(Loaded), FString(TEXT("どく（レクト）")));

		// どくけし以外で毒が付け直されたときも、レクトコの印は外れる。
		const int32 Again = Units->SpawnUnit(CbUnit(EEvsTeam::Ally, FVector(500.0, 0.0, 0.0), IdleIdx));
		Units->AddUnitStatus(Again, EEvsStatusKind::Poison, 1.f, 3.f);
		Units->CureUnitPoison(Again, 1);
		TestEqual(TEXT("もう一人もレクトコ"), Units->GetUnitPoisonName(Again), FString(TEXT("レクトコ")));
		Units->AddUnitStatus(Again, EEvsStatusKind::Poison, 1.f, 1.f);
		TestEqual(TEXT("軽い毒を付け直されても重さは 2 のまま"), Units->GetUnitPoisonLevel(Again), 2);
		TestEqual(TEXT("毒を付け直されたら、レクトコの印は外れてレクト"), Units->GetUnitPoisonName(Again), FString(TEXT("レクト")));
	}
	Units->DespawnAllUnits();
	return true;
}

// ---------------- 13.05 デスゲイズ ----------------

// 13.05.01：既存の Evs.Mass.Sim.DeathGaze が確かめていない所。次に目が光るまでの待ち時間、正面に並んだ複数人（敵の仲間は撃たない）、
// ストップで前ぶれが消えること。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsCombatAcceptGazeTest, "Evs.Mass.Combat.Acceptance.Gaze", EvsCombatAcceptFlags)
bool FEvsCombatAcceptGazeTest::RunTest(const FString& Parameters)
{
	FCbWorld TestWorld;
	if (!TestTrue(TEXT("試験用のワールドを開始できる"), TestWorld.Start()))
	{
		TestWorld.Wrapper.ForwardErrorMessages(this);
		return false;
	}
	UEvsUnitSubsystem* Units = TestWorld.Units();
	if (!TestNotNull(TEXT("人物のサブシステムがある"), Units))
	{
		return false;
	}
	TArray<FString> Errors;
	const int32 IdleIdx = Units->RegisterBehaviorProgram(CbSingleAction(TEXT("cb_idle_gaze"), EEvsAction::HoldPosition), Errors);
	if (!TestTrue(TEXT("行動プログラムを登録できる"), IdleIdx != INDEX_NONE))
	{
		return false;
	}
	auto Reset = [&](float Roll)
	{
		Units->DespawnAllUnits();
		Units->GazeRollOverride = Roll;
		Units->GazeStartCount = 0;
		Units->GazeKillCount = 0;
		Units->GazeResistCount = 0;
	};
	auto SpawnEye = [&]()
	{
		FEvsUnitSpawnParams Eye = CbUnit(EEvsTeam::Enemy, FVector::ZeroVector, IdleIdx);
		Eye.bDeathGaze = true;
		return Units->SpawnUnit(Eye);
	};

	// (1) 次に目が光るまでの待ち時間：撃ったあと 6 秒は光らない（防がれ続けても、2 回目は最初の光りから 8 秒ほどあと）。
	{
		Reset(0.5f);
		SpawnEye();
		FEvsUnitSpawnParams V = CbUnit(EEvsTeam::Ally, FVector(500.0, 0.0, 0.0), IdleIdx);
		V.Agility = 240.f;	// 防ぐ確率 0.6。乱数 0.5 は防ぐ
		const int32 VictimId = Units->SpawnUnit(V);
		TestWorld.Tick(60 * 5);
		TestEqual(TEXT("5 秒の間に目が光ったのは 1 回"), Units->GazeStartCount, 1);
		TestWorld.Tick(60 * 7);
		TestEqual(TEXT("12 秒たつと 2 回目が光った（待ち時間 6 秒のあと）"), Units->GazeStartCount, 2);
		TestTrue(TEXT("防ぎ続けたので、相手は生きている"), CbAlive(*Units, VictimId) && Units->GazeResistCount >= 1 && Units->GazeKillCount == 0);
	}

	// (2) 正面に並んだ 2 人は、どちらも即死する。敵の仲間と、正面から外れた味方は撃たれない。
	{
		Reset(-1.f);
		SpawnEye();
		const int32 Front1 = Units->SpawnUnit(CbUnit(EEvsTeam::Ally, FVector(500.0, 0.0, 0.0), IdleIdx));
		const int32 Front2 = Units->SpawnUnit(CbUnit(EEvsTeam::Ally, FVector(700.0, 100.0, 0.0), IdleIdx));
		const int32 Mate = Units->SpawnUnit(CbUnit(EEvsTeam::Enemy, FVector(600.0, 0.0, 0.0), IdleIdx));
		const int32 Side = Units->SpawnUnit(CbUnit(EEvsTeam::Ally, FVector(0.0, 800.0, 0.0), IdleIdx));
		TestWorld.Tick(60 * 4);
		TestFalse(TEXT("正面の相手 1 が倒れた"), CbAlive(*Units, Front1));
		TestFalse(TEXT("正面の相手 2（少し斜め）も倒れた"), CbAlive(*Units, Front2));
		TestTrue(TEXT("正面にいた敵の仲間は撃たれない"), CbAlive(*Units, Mate));
		TestTrue(TEXT("横へ外れた味方は撃たれない"), CbAlive(*Units, Side));
		TestEqual(TEXT("即死は 2 人"), Units->GazeKillCount, 2);
	}

	// (3) 目が光っている間にストップを受けると、前ぶれが消えて誰も倒れない。
	{
		Reset(-1.f);
		const int32 EyeId = SpawnEye();
		const int32 VictimId = Units->SpawnUnit(CbUnit(EEvsTeam::Ally, FVector(500.0, 0.0, 0.0), IdleIdx));
		int32 Frame = 0;
		while (!Units->IsUnitGazeCharging(EyeId) && Frame++ < 120)
		{
			TestWorld.Tick(1);
		}
		TestTrue(TEXT("目が光った"), Units->IsUnitGazeCharging(EyeId));
		TestTrue(TEXT("ストップを付けられる"), Units->AddUnitStatus(EyeId, EEvsStatusKind::Stop, 5.f, 0.f));
		TestWorld.Tick(60 * 3);
		TestFalse(TEXT("ストップで前ぶれが消えた"), Units->IsUnitGazeCharging(EyeId));
		TestTrue(TEXT("正面にいた相手は倒れない"), CbAlive(*Units, VictimId));
		TestEqual(TEXT("即死は 0 回"), Units->GazeKillCount, 0);
		TestEqual(TEXT("止まっている間は、目が光り直さない（前ぶれは 1 回のまま）"), Units->GazeStartCount, 1);
	}
	Units->GazeRollOverride = -1.f;
	Units->DespawnAllUnits();
	return true;
}

#endif
