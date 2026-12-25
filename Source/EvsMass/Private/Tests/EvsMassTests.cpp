#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Engine/World.h"
#include "EvsBehavior.h"
#include "EvsGroundSubsystem.h"
#include "EvsMonsterTraits.h"
#include "EvsPerfRecord.h"
#include "EvsUnitSubsystem.h"
#include "EvsUnitVisualizer.h"
#include "NiagaraComponent.h"
#include "EvsWorldActors.h"
#include "EngineUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsMassTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	FEvsBehaviorBlock MakeIf(int32 Id, EEvsCondition Condition, float Param, TArray<int32> Then, TArray<int32> Else)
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

	FEvsBehaviorBlock MakeAction(int32 Id, EEvsAction Action)
	{
		FEvsBehaviorBlock Block;
		Block.Id = Id;
		Block.Kind = EEvsBlockKind::Action;
		Block.Action = Action;
		return Block;
	}

	// 「敵が近ければ攻撃、いなければ主人公に追従」。
	FEvsBehaviorProgram MakeAttackOrFollow(const TCHAR* Name, float WithinM)
	{
		FEvsBehaviorProgram Program;
		Program.Name = Name;
		Program.Root = { 1 };
		Program.Blocks = { MakeIf(1, EEvsCondition::EnemyWithin, WithinM, { 2 }, { 3 }), MakeAction(2, EEvsAction::AttackNearest), MakeAction(3, EEvsAction::FollowLeader) };
		return Program;
	}

	// 場面を組み立てない素のゲーム用ワールド。人物の処理（Mass）だけが動く。
	struct FEvsMassTestWorld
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

		~FEvsMassTestWorld()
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
	};

	void SpawnLine(UEvsUnitSubsystem& Units, EEvsTeam Team, int32 Count, double X, int32 BehaviorIndex, float Hp, float Attack)
	{
		const int32 PerRow = 20;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			FEvsUnitSpawnParams Params;
			Params.Team = Team;
			Params.Location = FVector(X + (Index / PerRow) * (Team == EEvsTeam::Ally ? -150.0 : 150.0), ((Index % PerRow) - PerRow * 0.5) * 150.0, 0.0);
			Params.MaxHp = Hp;
			Params.Attack = Attack;
			Params.Defense = 0.f;
			Params.RangeCm = 150.f;
			Params.IntervalSec = 1.f;
			Params.SpeedCm = 450.f;
			Params.RadiusCm = 40.f;
			Params.AggroCm = 20000.f;
			Params.BehaviorIndex = BehaviorIndex;
			Units.SpawnUnit(Params);
		}
	}
}

// ---------------- 行動ブロック ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMassBehaviorEvaluateTest, "Evs.Mass.Behavior.Evaluate", EvsMassTestFlags)
bool FEvsMassBehaviorEvaluateTest::RunTest(const FString& Parameters)
{
	// IF が2段に入れ子になったプログラム（決定記録 DEC-004 の目安）。
	FEvsBehaviorProgram Program;
	Program.Name = TEXT("nested");
	Program.Root = { 1, 9 };
	Program.Blocks = {
		MakeIf(1, EEvsCondition::OrderIs, static_cast<float>(EEvsPartyOrder::Attack), { 2 }, {}),
		MakeIf(2, EEvsCondition::EnemyWithin, 30.f, { 3 }, { 4 }),
		MakeAction(3, EEvsAction::AttackNearest),
		MakeAction(4, EEvsAction::FollowLeader),
		MakeAction(9, EEvsAction::HoldPosition),
	};
	FEvsCompiledProgram Compiled;
	TArray<FString> Errors;
	TestTrue(TEXT("正しいプログラムは変換できる"), EvsBehavior::Compile(Program, Compiled, Errors));

	FEvsBehaviorInput Input;
	Input.Order = EEvsPartyOrder::Attack;
	Input.bHasEnemy = true;
	Input.EnemyDistanceCm = 1000.f;
	FEvsBehaviorResult Result = EvsBehavior::Evaluate(Compiled, Input);
	TestEqual(TEXT("号令が攻撃で敵が近い → 攻撃"), Result.Action, EEvsAction::AttackNearest);
	TestEqual(TEXT("選んだブロックの ID が返る"), Result.BlockId, 3);

	Input.EnemyDistanceCm = 5000.f;
	TestEqual(TEXT("号令が攻撃で敵が遠い → 追従"), EvsBehavior::Evaluate(Compiled, Input).Action, EEvsAction::FollowLeader);

	Input.Order = EEvsPartyOrder::Follow;
	Result = EvsBehavior::Evaluate(Compiled, Input);
	TestEqual(TEXT("外側の IF が不成立で else が空 → 次のブロックへ進む"), Result.Action, EEvsAction::HoldPosition);
	TestEqual(TEXT("そのときのブロックの ID"), Result.BlockId, 9);

	// 回復は実装済みなので選ばれる（仕様書 07.07）。
	FEvsBehaviorProgram Support;
	Support.Name = TEXT("support");
	Support.Root = { 1, 3 };
	Support.Blocks = { MakeIf(1, EEvsCondition::AllyHpBelow, 50.f, { 2 }, {}), MakeAction(2, EEvsAction::HealWeakestAlly), MakeAction(3, EEvsAction::FollowLeader) };
	TestTrue(TEXT("回復を含むプログラムを変換できる"), EvsBehavior::Compile(Support, Compiled, Errors));
	FEvsBehaviorInput Weak;
	Weak.WeakestAllyHpPct = 20.f;
	Result = EvsBehavior::Evaluate(Compiled, Weak);
	TestEqual(TEXT("弱った味方がいれば回復を選ぶ"), Result.Action, EEvsAction::HealWeakestAlly);
	TestEqual(TEXT("飛ばした行動はない"), Result.SkippedUnsupported, 0);
	TestTrue(TEXT("回復は実装済みとして報告される"), EvsBehavior::IsActionSupported(EEvsAction::HealWeakestAlly));
	// 行動のブロックに「何もしない」は置けない（変換で拒否する）。
	Support.Blocks[1].Action = EEvsAction::None;
	TestFalse(TEXT("何もしない行動のブロックは変換で拒否される"), EvsBehavior::Compile(Support, Compiled, Errors));

	// 不正なプログラムを拒否する。
	{
		FEvsBehaviorProgram Bad = Program;
		Bad.Blocks[4].Id = 3;
		TArray<FString> BadErrors;
		TestFalse(TEXT("ID の重複を拒否する"), EvsBehavior::Compile(Bad, Compiled, BadErrors));
	}
	{
		FEvsBehaviorProgram Bad = Program;
		Bad.Blocks[1].Then = { 99 };
		TArray<FString> BadErrors;
		TestFalse(TEXT("存在しないブロックへの参照を拒否する"), EvsBehavior::Compile(Bad, Compiled, BadErrors));
	}
	{
		FEvsBehaviorProgram Bad = Program;
		Bad.Blocks[1].Then = { 1 };
		TArray<FString> BadErrors;
		TestFalse(TEXT("循環を拒否する"), EvsBehavior::Compile(Bad, Compiled, BadErrors));
	}
	{
		FEvsBehaviorProgram Deep;
		Deep.Name = TEXT("deep");
		Deep.Root = { 1 };
		for (int32 Id = 1; Id <= 9; ++Id)
		{
			Deep.Blocks.Add(MakeIf(Id, EEvsCondition::Always, 0.f, { Id + 1 }, {}));
		}
		Deep.Blocks.Add(MakeAction(10, EEvsAction::HoldPosition));
		TArray<FString> BadErrors;
		TestFalse(TEXT("深さ 8 段を超える入れ子を拒否する"), EvsBehavior::Compile(Deep, Compiled, BadErrors));
	}
	{
		FEvsBehaviorProgram Empty;
		Empty.Name = TEXT("empty");
		TArray<FString> BadErrors;
		TestFalse(TEXT("中身のないプログラムを拒否する"), EvsBehavior::Compile(Empty, Compiled, BadErrors));
	}
	return true;
}

// ---------------- 升目の表 ----------------

// 被害の計算（DEC-103）：割合式、ゆらぎ 0.9〜1.1、四捨五入、最低 1、倍率 0 なら被害なし。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMassCombatDamageTest, "Evs.Mass.Combat.Damage", EvsMassTestFlags)
bool FEvsMassCombatDamageTest::RunTest(const FString& Parameters)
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
	TestEqual(TEXT("防御 0・ゆらぎの中央なら、攻撃そのまま"), ComputeDamage(Make(100.f, 0.f), 0.5f), 100.f);
	TestEqual(TEXT("防御が基準と同じなら半分"), ComputeDamage(Make(100.f, DefenseScale), 0.5f), 50.f);
	TestEqual(TEXT("ゆらぎの下限は 0.9 倍"), ComputeDamage(Make(100.f, 0.f), 0.f), 90.f);
	TestEqual(TEXT("ゆらぎの上限は 1.1 倍"), ComputeDamage(Make(100.f, 0.f), 1.f), 110.f);
	TestEqual(TEXT("威力の倍率がかかる"), ComputeDamage(Make(100.f, 0.f, 1.5f), 0.5f), 150.f);
	TestEqual(TEXT("受ける側の倍率がかかる"), ComputeDamage(Make(100.f, 0.f, 1.f, 0.5f), 0.5f), 50.f);
	TestEqual(TEXT("四捨五入する（28 × 100 ÷ 106 = 26.4）"), ComputeDamage(Make(28.f, 6.f), 0.5f), 26.f);
	TestEqual(TEXT("どんなに防御が高くても最低 1"), ComputeDamage(Make(1.f, 100000.f), 0.f), 1.f);
	TestEqual(TEXT("負の防御は 0 とみなす"), ComputeDamage(Make(100.f, -50.f), 0.5f), 100.f);
	TestEqual(TEXT("受ける側の倍率 0 なら被害なし（回避の無敵など）"), ComputeDamage(Make(100.f, 0.f, 1.f, 0.f), 0.5f), 0.f);
	TestEqual(TEXT("攻撃 0 なら被害なし"), ComputeDamage(Make(0.f, 0.f), 0.5f), 0.f);
	// 防御が上がるほど被害は減り続け、0 にはならない（引き算式のように急に 1 へ落ちない）。
	float Prev = ComputeDamage(Make(50.f, 0.f), 0.5f);
	for (float Def = 10.f; Def <= 200.f; Def += 10.f)
	{
		const float Now = ComputeDamage(Make(50.f, Def), 0.5f);
		TestTrue(FString::Printf(TEXT("防御 %.0f で被害が増えない"), Def), Now <= Prev);
		TestTrue(FString::Printf(TEXT("防御 %.0f でも 1 以上"), Def), Now >= 1.f);
		Prev = Now;
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMassSpatialHashTest, "Evs.Mass.SpatialHash.Query", EvsMassTestFlags)
bool FEvsMassSpatialHashTest::RunTest(const FString& Parameters)
{
	FEvsSpatialHash Hash;
	for (int32 Index = 0; Index < 200; ++Index)
	{
		FEvsSpatialEntry Entry;
		Entry.Entity = FMassEntityHandle(Index + 1, 1);
		Entry.UnitId = Index + 1;
		Entry.Location = FVector((Index % 20) * 300.0 - 3000.0, (Index / 20) * 300.0 - 1500.0, 0.0);
		Hash.Add(Entry);
	}
	const FVector Center(-100.0, 50.0, 0.0);
	const double Radius = 1000.0;
	int32 Expected = 0;
	for (int32 Index = 0; Index < 200; ++Index)
	{
		const FVector Location((Index % 20) * 300.0 - 3000.0, (Index / 20) * 300.0 - 1500.0, 0.0);
		Expected += FVector::DistSquaredXY(Location, Center) <= Radius * Radius ? 1 : 0;
	}
	int32 Found = 0;
	Hash.ForEachInRadius(Center, Radius, [&Found](const FEvsSpatialEntry&, double) { ++Found; });
	TestEqual(TEXT("半径以内の人数が、総当たりの結果と一致する"), Found, Expected);
	TestTrue(TEXT("Entity から記録を引ける"), Hash.Find(FMassEntityHandle(5, 1)) != nullptr);
	Hash.Reset();
	TestEqual(TEXT("作り直すと空になる"), Hash.Num(), 0);
	Found = 0;
	Hash.ForEachInRadius(Center, Radius, [&Found](const FEvsSpatialEntry&, double) { ++Found; });
	TestEqual(TEXT("空の表からは誰も見つからない"), Found, 0);
	return true;
}

// ---------------- 小さな戦闘（処理のつながりの確認）----------------

// 回復（仕様書 07.07・08.05）：支援役は、弱った味方へ近づいて回復し、最大の体力を超えない。待ち時間を守る。
// 回復は 1 回ごとに四捨五入して当てる（DEC-344）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMassHealRoundTest, "Evs.Mass.Sim.HealRound", EvsMassTestFlags)
bool FEvsMassHealRoundTest::RunTest(const FString& Parameters)
{
	for (const TPair<float, float>& Case : { TPair<float, float>(24.6f, 65.f), TPair<float, float>(24.4f, 64.f) })
	{
		FEvsMassTestWorld TestWorld;
		if (!TestTrue(TEXT("試験用のワールドを開始できる"), TestWorld.Start()))
		{
			TestWorld.Wrapper.ForwardErrorMessages(this);
			return false;
		}
		UEvsUnitSubsystem* Units = TestWorld.Units();
		FEvsBehaviorProgram HealProgram;
		HealProgram.Name = TEXT("test_heal_round");
		HealProgram.Root = { 1, 3 };
		HealProgram.Blocks = { MakeIf(1, EEvsCondition::AllyHpBelow, 100.f, { 2 }, {}), MakeAction(2, EEvsAction::HealWeakestAlly), MakeAction(3, EEvsAction::HoldPosition) };
		TArray<FString> Errors;
		FEvsUnitSpawnParams Params;
		Params.Team = EEvsTeam::Ally;
		Params.MaxHp = 100.f;
		Params.RangeCm = 300.f;
		Params.SpeedCm = 450.f;
		Params.RadiusCm = 40.f;
		Params.AggroCm = 2000.f;
		Params.HealPower = Case.Key;
		Params.HealCooldownSec = 1.f;
		Params.BehaviorIndex = Units->RegisterBehaviorProgram(HealProgram, Errors);
		Units->SpawnUnit(Params);
		Params.Location = FVector(200.0, 0.0, 0.0);
		Params.HealPower = 0.f;
		const int32 Hurt = Units->SpawnUnit(Params);
		Units->SetUnitHealth(Hurt, 40.f);
		for (int32 Frame = 0; Frame < 60 * 10 && Units->HealCount == 0; ++Frame)
		{
			TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
		}
		float Hp = 0.f;
		float MaxHp = 0.f;
		TestTrue(*FString::Printf(TEXT("回復 %.1f は四捨五入され、体力 40 → %.0f"), Case.Key, Case.Value), Units->HealCount == 1 && Units->GetUnitHealth(Hurt, Hp, MaxHp) && Hp == Case.Value);
		Units->DespawnAllUnits();
	}
	return true;
}

// 1 コマでゲームの時間が進むのは 0.1 秒まで（DEC-348。Config/DefaultGame.ini の MaxUndilatedFrameTime）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMassFrameCapTest, "Evs.Mass.Sim.FrameTimeCap", EvsMassTestFlags)
bool FEvsMassFrameCapTest::RunTest(const FString& Parameters)
{
	FEvsMassTestWorld TestWorld;
	if (!TestTrue(TEXT("試験用のワールドを開始できる"), TestWorld.Start()))
	{
		TestWorld.Wrapper.ForwardErrorMessages(this);
		return false;
	}
	UWorld* World = TestWorld.Wrapper.GetTestWorld();
	TestWorld.Wrapper.TickTestWorld(1.f);
	TestTrue(*FString::Printf(TEXT("1 秒かかったコマでも、ゲームの時間は 0.1 秒まで（%.3f）"), World->GetDeltaSeconds()), World->GetDeltaSeconds() <= 0.1f + UE_KINDA_SMALL_NUMBER);
	TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	TestTrue(TEXT("ふつうのコマは縮まない"), FMath::IsNearlyEqual(World->GetDeltaSeconds(), 1.f / 60.f, 0.001f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMassHealTest, "Evs.Mass.Sim.Heal", EvsMassTestFlags)
bool FEvsMassHealTest::RunTest(const FString& Parameters)
{
	FEvsMassTestWorld TestWorld;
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
	FEvsBehaviorProgram HealProgram;
	HealProgram.Name = TEXT("test_heal");
	HealProgram.Root = { 1, 3 };
	HealProgram.Blocks = { MakeIf(1, EEvsCondition::AllyHpBelow, 100.f, { 2 }, {}), MakeAction(2, EEvsAction::HealWeakestAlly), MakeAction(3, EEvsAction::HoldPosition) };
	FEvsBehaviorProgram Idle;
	Idle.Name = TEXT("test_idle");
	Idle.Root = { 1 };
	Idle.Blocks = { MakeAction(1, EEvsAction::HoldPosition) };
	TArray<FString> Errors;
	const int32 HealIndex = Units->RegisterBehaviorProgram(HealProgram, Errors);
	const int32 IdleIndex = Units->RegisterBehaviorProgram(Idle, Errors);
	TestTrue(TEXT("行動プログラムを登録できる"), HealIndex != INDEX_NONE && IdleIndex != INDEX_NONE);

	auto Spawn = [Units](const FVector& Location, int32 Behavior, float HealPower)
	{
		FEvsUnitSpawnParams Params;
		Params.Team = EEvsTeam::Ally;
		Params.Location = Location;
		Params.MaxHp = 100.f;
		Params.RangeCm = 300.f;
		Params.SpeedCm = 450.f;
		Params.RadiusCm = 40.f;
		Params.AggroCm = 2000.f;
		Params.HealPower = HealPower;
		Params.HealCooldownSec = 1.f;
		Params.BehaviorIndex = Behavior;
		return Units->SpawnUnit(Params);
	};
	// 支援役から 15m 離れた所に、けが人（体力 40/100）と、満たんの人を置く。
	const int32 Healer = Spawn(FVector(0.0, 0.0, 0.0), HealIndex, 25.f);
	const int32 Hurt = Spawn(FVector(1500.0, 0.0, 0.0), IdleIndex, 0.f);
	const int32 Full = Spawn(FVector(-1500.0, 0.0, 0.0), IdleIndex, 0.f);
	Units->SetUnitHealth(Hurt, 40.f);

	FVector HealerStart;
	Units->GetUnitLocation(Healer, HealerStart);
	float Hp = 0.f;
	float MaxHp = 0.f;
	int32 FirstHealFrame = -1;
	for (int32 Frame = 0; Frame < 60 * 10; ++Frame)
	{
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
		if (FirstHealFrame < 0 && Units->HealCount > 0)
		{
			FirstHealFrame = Frame;
		}
	}
	FVector HealerEnd;
	Units->GetUnitLocation(Healer, HealerEnd);
	TestTrue(TEXT("支援役は、けが人の方へ近づいた"), FVector::DistXY(HealerEnd, FVector(1500.0, 0.0, 0.0)) < FVector::DistXY(HealerStart, FVector(1500.0, 0.0, 0.0)) - 500.0);
	TestTrue(TEXT("回復が起きた"), Units->HealCount > 0);
	TestTrue(TEXT("けが人の体力が戻った（最大を超えない）"), Units->GetUnitHealth(Hurt, Hp, MaxHp) && Hp == MaxHp);
	// 40 → 100 には 25 ずつ 3 回要る（最後の 1 回は 15 だけ戻る）。待ち時間が 1 秒なので、3 回で止まる。
	TestEqual(TEXT("回復の回数は、満たんになるまでの 3 回"), Units->HealCount, 3);
	TestEqual(TEXT("回復した量の合計は、減っていた 60"), Units->TotalHealed, 60.f);
	TestTrue(TEXT("満たんの人は回復されない（体力は最大のまま）"), Units->GetUnitHealth(Full, Hp, MaxHp) && Hp == MaxHp);
	AddInfo(FString::Printf(TEXT("最初の回復は %d フレーム目。回復 %d 回・合計 %.0f"), FirstHealFrame, Units->HealCount, Units->TotalHealed));

	// 倒れた人（体力 0）は回復で戻さない。
	Units->SetUnitHealth(Hurt, 0.f);
	const int32 CountBefore = Units->HealCount;
	for (int32 Frame = 0; Frame < 60 * 3; ++Frame)
	{
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	}
	TestEqual(TEXT("体力 0 の人には回復しない"), Units->HealCount, CountBefore);

	Units->DespawnAllUnits();
	return true;
}

// 何も選ばれなかったときの既定（DEC-208）：仲間は主人公に付いていき、敵はその場で待つ。主人公自身は付いていかない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMassFallbackTest, "Evs.Mass.Sim.FallbackFollow", EvsMassTestFlags)
bool FEvsMassFallbackTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("仲間は付いていく"), EvsBehavior::FallbackAction(EEvsTeam::Ally, 5, false), EEvsAction::FollowLeader);
	TestEqual(TEXT("主人公自身は付いていかない"), EvsBehavior::FallbackAction(EEvsTeam::Ally, 1, true), EEvsAction::None);
	TestEqual(TEXT("名簿にいない味方は待つ"), EvsBehavior::FallbackAction(EEvsTeam::Ally, 0, false), EEvsAction::None);
	TestEqual(TEXT("敵は待つ"), EvsBehavior::FallbackAction(EEvsTeam::Enemy, 0, false), EEvsAction::None);

	FEvsMassTestWorld TestWorld;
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
	// 敵がいなければ何もしないプログラム（どの条件も当てはまらない）。
	FEvsBehaviorProgram Program;
	Program.Name = TEXT("test_nothing");
	Program.Root = { 1 };
	Program.Blocks = { MakeIf(1, EEvsCondition::EnemyWithin, 5.f, { 2 }, {}), MakeAction(2, EEvsAction::AttackNearest) };
	TArray<FString> Errors;
	const int32 Index = Units->RegisterBehaviorProgram(Program, Errors);
	if (!TestTrue(TEXT("行動プログラムを登録できる"), Index != INDEX_NONE))
	{
		return false;
	}
	auto Spawn = [Units, Index](const FVector& Location, EEvsTeam Team, int32 PersonId)
	{
		FEvsUnitSpawnParams Params;
		Params.Team = Team;
		Params.PersonId = PersonId;
		Params.Location = Location;
		Params.MaxHp = 100.f;
		Params.Attack = 10.f;
		Params.RangeCm = 200.f;
		Params.SpeedCm = 450.f;
		Params.RadiusCm = 40.f;
		Params.AggroCm = 300.f;
		Params.BehaviorIndex = Index;
		return Units->SpawnUnit(Params);
	};
	const FVector LeaderAt(0.0, 0.0, 0.0);
	Units->SetLeaderLocation(LeaderAt);
	Units->SetLeaderForward(FVector2D(1.0, 0.0));
	const int32 Companion = Spawn(FVector(2000.0, 0.0, 0.0), EEvsTeam::Ally, 7);
	const int32 Enemy = Spawn(FVector(-4000.0, 3000.0, 0.0), EEvsTeam::Enemy, 0);
	const FVector EnemyStart(-4000.0, 3000.0, 0.0);
	for (int32 Frame = 0; Frame < 60 * 6; ++Frame)
	{
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	}
	EEvsAction Action = EEvsAction::None;
	int32 BlockId = 0;
	TestTrue(TEXT("仲間の行動は「付いていく」"), Units->GetUnitAction(Companion, Action, BlockId) && Action == EEvsAction::FollowLeader);
	TestEqual(TEXT("ブロックは選ばれていない"), BlockId, -1);
	FVector At = FVector::ZeroVector;
	TestTrue(TEXT("仲間の位置が読める"), Units->GetUnitLocation(Companion, At));
	TestTrue(TEXT("仲間は主人公の近くまで来た（20m → 5m 以内）"), FVector::Dist2D(At, LeaderAt) < 500.0);
	TestTrue(TEXT("敵の行動は何も無い（待つ）"), Units->GetUnitAction(Enemy, Action, BlockId) && Action == EEvsAction::None);
	FVector EnemyAt = FVector::ZeroVector;
	TestTrue(TEXT("敵は動かない"), Units->GetUnitLocation(Enemy, EnemyAt) && FVector::Dist2D(EnemyAt, EnemyStart) < 10.0);
	Units->DespawnAllUnits();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMassFollowBarrierTest, "Evs.Mass.Behavior.FollowAroundBarrier", EvsMassTestFlags)
bool FEvsMassFollowBarrierTest::RunTest(const FString& Parameters)
{
	FEvsMassTestWorld TestWorld;
	if (!TestTrue(TEXT("試験用ワールドを開始できる"), TestWorld.Start()))
	{
		TestWorld.Wrapper.ForwardErrorMessages(this);
		return false;
	}
	UEvsUnitSubsystem* Units = TestWorld.Units();
	UEvsGroundSubsystem* Ground = TestWorld.Wrapper.GetTestWorld()->GetSubsystem<UEvsGroundSubsystem>();
	if (!TestNotNull(TEXT("人物の仕組み"), Units) || !TestNotNull(TEXT("地面の仕組み"), Ground))
	{
		return false;
	}
	Ground->SetBarrierSegments({ FVector2D(0.0, -5.0), FVector2D(0.0, 5.0) });
	const FVector2D From(-400.0, 0.0);
	const FVector2D Slot(350.0, 0.0);
	// 主人公は列の端より外を歩き、反対側へ移動した。
	for (const FVector2D& Point : { From, FVector2D(-400.0, 400.0), FVector2D(-400.0, 700.0),
		FVector2D(0.0, 700.0), FVector2D(400.0, 700.0), FVector2D(400.0, 350.0), FVector2D(400.0, 0.0) })
	{
		Units->SetLeaderLocation(FVector(Point, 0.0));
	}
	const FVector2D First = Units->GetFollowGoal(From, Slot, *Ground);
	TestTrue(TEXT("列の向こうの隊列位置へ直進せず、主人公が通った端へ行く"), First.Equals(FVector2D(-400.0, 700.0)));
	TestTrue(TEXT("主人公と列で隔てられた隊列位置でも、主人公の通った端へ行く"),
		Units->GetFollowGoal(From, FVector2D(-300.0, 0.0), *Ground).Equals(First));
	TestTrue(TEXT("端まで来たら、列を回り込んだ地点へ進む"),
		Units->GetFollowGoal(First, Slot, *Ground).Equals(FVector2D(400.0, 700.0)));
	TestTrue(TEXT("回り込んだ後は隊列位置に戻る"),
		Units->GetFollowGoal(FVector2D(400.0, 700.0), Slot, *Ground).Equals(Slot));
	Units->SetLeaderLocation(FVector(1800.0, 0.0, 0.0));
	TestTrue(TEXT("場面移動後は古い道をたどらない"), Units->GetFollowGoal(From, Slot, *Ground).Equals(From));
	return true;
}

// 支援の治療と強化（仕様書 07.08、決定記録 DEC-202）：毒にかかった味方へ近づいて毒を下げ、近くの味方を強める。
// 2 人の支援役が同じ人を同じ時に治さない・強めない。強化は攻撃を上げ、続く時間で切れる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMassSupportTest, "Evs.Mass.Sim.SupportCureBuff", EvsMassTestFlags)
bool FEvsMassSupportTest::RunTest(const FString& Parameters)
{
	FEvsMassTestWorld TestWorld;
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
	// 支援役：味方が状態異常なら治す。そうでなければ待つ。
	FEvsBehaviorProgram CureProgram;
	CureProgram.Name = TEXT("test_cure");
	CureProgram.Root = { 1, 3 };
	CureProgram.Blocks = { MakeIf(1, EEvsCondition::AllyHasStatus, 0.f, { 2 }, {}), MakeAction(2, EEvsAction::CureAlly), MakeAction(3, EEvsAction::HoldPosition) };
	FEvsBehaviorProgram BuffProgram;
	BuffProgram.Name = TEXT("test_buff");
	BuffProgram.Root = { 1 };
	BuffProgram.Blocks = { MakeAction(1, EEvsAction::BuffAllies) };
	FEvsBehaviorProgram Idle;
	Idle.Name = TEXT("test_idle");
	Idle.Root = { 1 };
	Idle.Blocks = { MakeAction(1, EEvsAction::HoldPosition) };
	TArray<FString> Errors;
	const int32 CureIndex = Units->RegisterBehaviorProgram(CureProgram, Errors);
	const int32 BuffIndex = Units->RegisterBehaviorProgram(BuffProgram, Errors);
	const int32 IdleIndex = Units->RegisterBehaviorProgram(Idle, Errors);
	if (!TestTrue(TEXT("行動プログラムを登録できる"), CureIndex != INDEX_NONE && BuffIndex != INDEX_NONE && IdleIndex != INDEX_NONE))
	{
		return false;
	}
	auto Spawn = [Units](const FVector& Location, int32 Behavior, float HealPower)
	{
		FEvsUnitSpawnParams Params;
		Params.Team = EEvsTeam::Ally;
		Params.Location = Location;
		Params.MaxHp = 100.f;
		Params.Attack = 10.f;
		Params.RangeCm = 300.f;
		Params.SpeedCm = 450.f;
		Params.RadiusCm = 40.f;
		Params.AggroCm = 2000.f;
		Params.HealPower = HealPower;
		Params.HealCooldownSec = 1.f;
		Params.BehaviorIndex = Behavior;
		return Units->SpawnUnit(Params);
	};

	// ---- 治療 ----
	// 支援役 2 人の 12m 先に、毒（重さ 1）にかかった人を 1 人置く。
	const int32 CurerA = Spawn(FVector(0.0, 0.0, 0.0), CureIndex, 20.f);
	Spawn(FVector(0.0, 200.0, 0.0), CureIndex, 20.f);
	const int32 Sick = Spawn(FVector(1200.0, 0.0, 0.0), IdleIndex, 0.f);
	TestTrue(TEXT("毒を付けられる"), Units->AddUnitStatus(Sick, EEvsStatusKind::Poison, 60.f, 1.f));
	TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	float Remaining = 0.f;
	EEvsAction Action = EEvsAction::None;
	int32 BlockId = -1;
	// 人物の処理が回り始めるまで数フレームかかるので、選ぶまで少し待つ（探す間隔 0.5 秒の内）。
	bool bChoseCure = false;
	for (int32 Frame = 0; Frame < 30 && !bChoseCure; ++Frame)
	{
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
		bChoseCure = Units->GetUnitAction(CurerA, Action, BlockId) && Action == EEvsAction::CureAlly;
	}
	TestTrue(TEXT("支援役は「治す」を選ぶ"), bChoseCure);
	int32 CuredFrame = -1;
	for (int32 Frame = 0; Frame < 60 * 8 && CuredFrame < 0; ++Frame)
	{
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
		CuredFrame = Units->CureCount > 0 ? Frame : -1;
	}
	TestTrue(TEXT("治療が起きた"), CuredFrame >= 0);
	TestEqual(TEXT("2 人の支援役が同じ人を重ねて治さない（1 回だけ）"), Units->CureCount, 1);
	TestFalse(TEXT("毒（重さ 1）は 1 回の治療で消えた"), Units->GetUnitStatus(Sick, EEvsStatusKind::Poison, Remaining));
	for (int32 Frame = 0; Frame < 60; ++Frame)
	{
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	}
	TestTrue(TEXT("治った後は、支援役は待つに戻る"), Units->GetUnitAction(CurerA, Action, BlockId) && Action == EEvsAction::HoldPosition);
	TestEqual(TEXT("治った人を治し続けない"), Units->CureCount, 1);
	AddInfo(FString::Printf(TEXT("治療は %d フレーム目"), CuredFrame));
	Units->DespawnAllUnits();

	// ---- 強化 ----
	// 支援役 2 人の近く（8m 以内）に 3 人、遠く（20m）に 1 人。
	const int32 BufferA = Spawn(FVector(0.0, 0.0, 0.0), BuffIndex, 20.f);
	const int32 BufferB = Spawn(FVector(0.0, 200.0, 0.0), BuffIndex, 20.f);
	const TArray<int32> Near = { Spawn(FVector(300.0, 0.0, 0.0), IdleIndex, 0.f), Spawn(FVector(-300.0, 0.0, 0.0), IdleIndex, 0.f), Spawn(FVector(0.0, 500.0, 0.0), IdleIndex, 0.f) };
	const int32 Far = Spawn(FVector(2000.0, 0.0, 0.0), IdleIndex, 0.f);
	for (int32 Frame = 0; Frame < 60 * 2; ++Frame)
	{
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	}
	bool bAllNearBuffed = Units->GetUnitStatus(BufferA, EEvsStatusKind::AttackUp, Remaining) && Units->GetUnitStatus(BufferB, EEvsStatusKind::AttackUp, Remaining);
	for (const int32 Id : Near)
	{
		bAllNearBuffed &= Units->GetUnitStatus(Id, EEvsStatusKind::AttackUp, Remaining);
	}
	TestTrue(TEXT("近くの味方（支援役自身を含む）がみな強められた"), bAllNearBuffed);
	TestFalse(TEXT("範囲の外の味方は強められない"), Units->GetUnitStatus(Far, EEvsStatusKind::AttackUp, Remaining));
	TestEqual(TEXT("強化は 1 人に 1 回ずつ（2 人の支援役が重ねない）"), Units->BuffCount, 5);
	TestTrue(TEXT("強化で攻撃の倍率が上がる"), FMath::IsNearlyEqual(Units->GetUnitAttackScale(Near[0]), 1.f + EvsSupport::BuffMagnitude));
	TestEqual(TEXT("範囲の外の人の攻撃の倍率は 1"), Units->GetUnitAttackScale(Far), 1.f);
	// 強化の続く時間を過ぎると切れる。切れたら、また強める。
	for (int32 Frame = 0; Frame < FMath::CeilToInt32(EvsSupport::BuffSec * 60.f) + 30; ++Frame)
	{
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	}
	TestTrue(TEXT("切れた後に、また強めた"), Units->BuffCount >= 10);
	AddInfo(FString::Printf(TEXT("強化した延べ人数 %d"), Units->BuffCount));
	Units->DespawnAllUnits();
	return true;
}

namespace
{
	FEvsBehaviorProgram MakeSingleAction(const TCHAR* Name, EEvsAction Action)
	{
		FEvsBehaviorProgram Program;
		Program.Name = Name;
		Program.Root = { 1 };
		Program.Blocks = { MakeAction(1, Action) };
		return Program;
	}

	FEvsUnitSpawnParams MakeTestUnit(EEvsTeam Team, const FVector& Location, int32 Behavior)
	{
		FEvsUnitSpawnParams Params;
		Params.Team = Team;
		Params.Location = Location;
		Params.MaxHp = 100.f;
		Params.Attack = 10.f;
		Params.RangeCm = 150.f;
		Params.IntervalSec = 1.f;
		Params.SpeedCm = 450.f;
		Params.RadiusCm = 40.f;
		Params.AggroCm = 3000.f;
		Params.BehaviorIndex = Behavior;
		return Params;
	}
}

// 遠距離攻撃（仕様書 07.03）：離れた所から当て、近づかれすぎたら下がる。
// 号令「待機」で仲間がその場に止まり、「追従」に戻すと主人公の所へ集まる（仕様書 06.08。進捗管理の「待機は未検証」を埋める。DEC-160）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMassOrderHoldTest, "Evs.Mass.Sim.OrderHold", EvsMassTestFlags)
bool FEvsMassOrderHoldTest::RunTest(const FString& Parameters)
{
	FEvsMassTestWorld TestWorld;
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
	// 仲間の行動：号令が待機なら、その場で待つ。そうでなければ主人公についていく（behaviors.json の仲間の作りと同じ形）。
	FEvsBehaviorProgram Program;
	Program.Name = TEXT("test_order");
	Program.Root = { 1 };
	Program.Blocks = { MakeIf(1, EEvsCondition::OrderIs, static_cast<float>(EEvsPartyOrder::Hold), { 2 }, { 3 }), MakeAction(2, EEvsAction::HoldPosition), MakeAction(3, EEvsAction::FollowLeader) };
	TArray<FString> Errors;
	const int32 Index = Units->RegisterBehaviorProgram(Program, Errors);
	if (!TestTrue(TEXT("行動プログラムを登録できる"), Index != INDEX_NONE))
	{
		return false;
	}
	TArray<int32> Allies;
	for (int32 I = 0; I < 6; ++I)
	{
		FEvsUnitSpawnParams Params;
		Params.Team = EEvsTeam::Ally;
		Params.Location = FVector(I * 150.0, 0.0, 0.0);
		Params.MaxHp = 100.f;
		Params.SpeedCm = 450.f;
		Params.RadiusCm = 40.f;
		Params.BehaviorIndex = Index;
		Allies.Add(Units->SpawnUnit(Params));
	}
	auto Locations = [&]()
	{
		TArray<FVector> Out;
		for (const int32 Id : Allies)
		{
			FVector L = FVector::ZeroVector;
			Units->GetUnitLocation(Id, L);
			Out.Add(L);
		}
		return Out;
	};
	Units->SetLeaderLocation(FVector(4000.0, 0.0, 0.0));	// 主人公は 40m 先
	Units->SetPartyOrder(EEvsPartyOrder::Hold);
	const TArray<FVector> Before = Locations();
	for (int32 Frame = 0; Frame < 60 * 5; ++Frame)
	{
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	}
	const TArray<FVector> Held = Locations();
	double MaxMoved = 0.0;
	for (int32 I = 0; I < Allies.Num(); ++I)
	{
		MaxMoved = FMath::Max(MaxMoved, FVector::Dist2D(Before[I], Held[I]));
	}
	TestTrue(FString::Printf(TEXT("待機の間は、主人公が 40m 先にいても動かない（最大 %.0fcm。押し合いの分の 1m まで）"), MaxMoved), MaxMoved < 100.0);
	Units->SetPartyOrder(EEvsPartyOrder::Follow);
	for (int32 Frame = 0; Frame < 60 * 15; ++Frame)
	{
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	}
	double MaxDist = 0.0;
	for (const FVector& L : Locations())
	{
		MaxDist = FMath::Max(MaxDist, FVector::Dist2D(L, FVector(4000.0, 0.0, 0.0)));
	}
	TestTrue(FString::Printf(TEXT("追従に戻すと、主人公の 10m 以内へ集まる（最も遠い人 %.0fcm）"), MaxDist), MaxDist < 1000.0);
	// 並びは V の字（DEC-193）：主人公の正面は既定の +X。全員が主人公より後ろにいて、左右の両側に分かれる。
	int32 Behind = 0;
	int32 Left = 0;
	int32 Right = 0;
	for (const FVector& L : Locations())
	{
		Behind += (L.X < 4000.0 - 100.0) ? 1 : 0;
		Left += (L.Y < -100.0) ? 1 : 0;
		Right += (L.Y > 100.0) ? 1 : 0;
	}
	TestTrue(FString::Printf(TEXT("全員が主人公の後ろにいて、左右に分かれる（後ろ %d 人・左 %d 人・右 %d 人／%d 人）"), Behind, Left, Right, Allies.Num()),
		Behind == Allies.Num() && Left >= 2 && Right >= 2);
	return true;
}

// 号令「守れ」（DEC-365・366）：仲間は主人公のまわりの輪（半径 3m・並びの番号 × 45°）に立ち、守りの構えの印を持つ。輪の中では攻撃しない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMassGuardRingTest, "Evs.Mass.Sim.GuardRing", EvsMassTestFlags)
bool FEvsMassGuardRingTest::RunTest(const FString& Parameters)
{
	FEvsMassTestWorld TestWorld;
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
	// 仲間の行動は「攻撃」。号令「守れ」のときだけ、輪で守る形に変わる（攻撃は選ばれない）。
	FEvsBehaviorProgram Program;
	Program.Name = TEXT("test_guard_ring");
	Program.Root = { 1 };
	Program.Blocks = { MakeAction(1, EEvsAction::AttackNearest) };
	TArray<FString> Errors;
	const int32 Index = Units->RegisterBehaviorProgram(Program, Errors);
	if (!TestTrue(TEXT("行動プログラムを登録できる"), Index != INDEX_NONE))
	{
		return false;
	}
	Units->SetLeaderLocation(FVector(0.0, 0.0, 0.0));
	TArray<int32> Mates;
	for (int32 I = 0; I < 4; ++I)
	{
		FEvsUnitSpawnParams Params;
		Params.PersonId = 100 + I;
		Params.Team = EEvsTeam::Ally;
		Params.Location = FVector(-600.0 - I * 50.0, I * 40.0, 0.0);
		Params.MaxHp = 100.f;
		Params.SpeedCm = 450.f;
		Params.RadiusCm = 40.f;
		Params.BehaviorIndex = Index;
		Mates.Add(Units->SpawnUnit(Params));
	}
	// 輪の位置にいるか（主人公から 200〜400cm、並びの番号 × 45° に ±20°）と、守りの構えの印を、全員について確かめる。
	auto CheckRing = [&](const FVector& Center, const TCHAR* Label)
	{
		bool bDistOk = true;
		bool bAngleOk = true;
		bool bGuardOk = true;
		for (const int32 Id : Mates)
		{
			FVector L = FVector::ZeroVector;
			Units->GetUnitLocation(Id, L);
			const FVector2D Rel(L.X - Center.X, L.Y - Center.Y);
			const double Expected = 45.0 * Units->GetUnitFormationSlot(Id);
			const double Actual = FMath::RadiansToDegrees(FMath::Atan2(Rel.Y, Rel.X));
			const double Delta = FMath::Fmod(Actual - Expected + 540.0, 360.0) - 180.0;
			bDistOk = bDistOk && Rel.Size() >= 200.0 && Rel.Size() <= 400.0;
			bAngleOk = bAngleOk && FMath::Abs(Delta) <= 20.0;
			bGuardOk = bGuardOk && Units->IsUnitGuarding(Id);
		}
		TestTrue(FString::Printf(TEXT("%s：仲間は主人公から 300cm（±100cm）の輪に立つ"), Label), bDistOk);
		TestTrue(FString::Printf(TEXT("%s：並びの番号 × 45° の向きに立つ（±20°）"), Label), bAngleOk);
		TestTrue(FString::Printf(TEXT("%s：4 人とも守りの構えの印を持つ"), Label), bGuardOk);
	};
	Units->SetPartyOrder(EEvsPartyOrder::Guard);
	for (int32 Frame = 0; Frame < 60 * 10; ++Frame)
	{
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	}
	CheckRing(FVector(0.0, 0.0, 0.0), TEXT("守れ・10 秒後"));

	// 輪の中に敵を 1 体置いても、仲間は攻撃せず、輪から出ない（敵は動かない人物として置く）。
	FVector FirstLocation = FVector::ZeroVector;
	Units->GetUnitLocation(Mates[0], FirstLocation);
	FEvsUnitSpawnParams EnemyParams;
	EnemyParams.Team = EEvsTeam::Enemy;
	EnemyParams.Location = FirstLocation + FVector(400.0, 0.0, 0.0);
	EnemyParams.MaxHp = 100.f;
	EnemyParams.BehaviorIndex = INDEX_NONE;
	const int32 Enemy = Units->SpawnUnit(EnemyParams);
	for (int32 Frame = 0; Frame < 60 * 5; ++Frame)
	{
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	}
	float EnemyHp = 0.f;
	float EnemyMaxHp = 0.f;
	Units->GetUnitHealth(Enemy, EnemyHp, EnemyMaxHp);
	TestEqual(TEXT("輪の仲間は、400cm の所の敵を攻撃しない（敵の体力は減らない）"), EnemyHp, EnemyMaxHp);
	CheckRing(FVector(0.0, 0.0, 0.0), TEXT("敵がいても"));
	Units->DespawnUnit(Enemy);

	// 主人公が 500cm 動いても、輪も付いてくる。
	Units->SetLeaderLocation(FVector(500.0, 0.0, 0.0));
	for (int32 Frame = 0; Frame < 60 * 10; ++Frame)
	{
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	}
	CheckRing(FVector(500.0, 0.0, 0.0), TEXT("主人公が動いた後"));

	// 追従に戻すと、守りの構えの印が外れる（次の 1 コマで外れる）。
	Units->SetPartyOrder(EEvsPartyOrder::Follow);
	TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	bool bAllOff = true;
	for (const int32 Id : Mates)
	{
		bAllOff = bAllOff && !Units->IsUnitGuarding(Id);
	}
	TestTrue(TEXT("追従に戻すと、守りの構えの印が外れる"), bAllOff);
	return true;
}

// 足した条件（DEC-196）：MP・敵の数・敵の種類。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMassBehaviorNewConditionsTest, "Evs.Mass.Behavior.NewConditions", EvsMassTestFlags)
bool FEvsMassBehaviorNewConditionsTest::RunTest(const FString& Parameters)
{
	auto CompileOne = [this](EEvsCondition Condition, float Param, FName EnemyType, FEvsCompiledProgram& Out)
	{
		FEvsBehaviorProgram Program;
		Program.Name = TEXT("new_conditions");
		Program.Root = { 1, 3 };
		FEvsBehaviorBlock If = MakeIf(1, Condition, Param, { 2 }, {});
		If.EnemyType = EnemyType;
		Program.Blocks = { If, MakeAction(2, EEvsAction::Retreat), MakeAction(3, EEvsAction::AttackWeakest) };
		TArray<FString> Errors;
		return EvsBehavior::Compile(Program, Out, Errors);
	};
	FEvsCompiledProgram Mp;
	FEvsCompiledProgram Count;
	FEvsCompiledProgram Type;
	FEvsCompiledProgram Untyped;
	TestTrue(TEXT("MP・敵の数・敵の種類の条件を作れる"), CompileOne(EEvsCondition::SelfMpBelow, 30.f, NAME_None, Mp)
		&& CompileOne(EEvsCondition::EnemiesAtLeast, 3.f, NAME_None, Count) && CompileOne(EEvsCondition::NearestEnemyTypeIs, 0.f, TEXT("worm"), Type));
	TestFalse(TEXT("敵の種類が未設定の条件は拒否する"), CompileOne(EEvsCondition::NearestEnemyTypeIs, 0.f, NAME_None, Untyped));

	FEvsBehaviorInput Input;
	Input.SelfMpPct = -1.f;
	TestEqual(TEXT("MP を持たない人では、MP の条件は成り立たない（いちばん弱った敵を攻撃へ進む）"), EvsBehavior::Evaluate(Mp, Input).Action, EEvsAction::AttackWeakest);
	Input.SelfMpPct = 20.f;
	TestEqual(TEXT("MP 20% は 30% 未満 → 下がる"), EvsBehavior::Evaluate(Mp, Input).Action, EEvsAction::Retreat);
	Input.SelfMpPct = 30.f;
	TestEqual(TEXT("MP 30% は 30% 未満ではない"), EvsBehavior::Evaluate(Mp, Input).Action, EEvsAction::AttackWeakest);

	Input.EnemiesNear = 2;
	TestEqual(TEXT("敵 2 人は 3 人以上ではない"), EvsBehavior::Evaluate(Count, Input).Action, EEvsAction::AttackWeakest);
	Input.EnemiesNear = 3;
	TestEqual(TEXT("敵 3 人は 3 人以上"), EvsBehavior::Evaluate(Count, Input).Action, EEvsAction::Retreat);

	Input.NearestEnemyType = TEXT("bat");
	TestEqual(TEXT("近い敵が別の種類なら成り立たない"), EvsBehavior::Evaluate(Type, Input).Action, EEvsAction::AttackWeakest);
	Input.NearestEnemyType = TEXT("worm");
	TestEqual(TEXT("近い敵が同じ種類なら成り立つ"), EvsBehavior::Evaluate(Type, Input).Action, EEvsAction::Retreat);
	Input.NearestEnemyType = NAME_None;
	TestEqual(TEXT("敵がいなければ成り立たない"), EvsBehavior::Evaluate(Type, Input).Action, EEvsAction::AttackWeakest);
	return true;
}

// 足した行動（DEC-196）：「下がる」は近い敵から離れる。「いちばん弱った敵を攻撃」は、近い敵より弱った敵を先に攻める。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMassSimRetreatWeakestTest, "Evs.Mass.Sim.RetreatWeakest", EvsMassTestFlags)
bool FEvsMassSimRetreatWeakestTest::RunTest(const FString& Parameters)
{
	FEvsMassTestWorld TestWorld;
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
	auto Register = [Units](const TCHAR* Name, EEvsAction Action)
	{
		FEvsBehaviorProgram Program;
		Program.Name = Name;
		Program.Root = { 1 };
		Program.Blocks = { MakeAction(1, Action) };
		TArray<FString> Errors;
		return Units->RegisterBehaviorProgram(Program, Errors);
	};
	const int32 RetreatIndex = Register(TEXT("test_retreat"), EEvsAction::Retreat);
	const int32 WeakestIndex = Register(TEXT("test_weakest"), EEvsAction::AttackWeakest);
	const int32 IdleIndex = Register(TEXT("test_idle"), EEvsAction::HoldPosition);
	if (!TestTrue(TEXT("行動プログラムを登録できる"), RetreatIndex != INDEX_NONE && WeakestIndex != INDEX_NONE && IdleIndex != INDEX_NONE))
	{
		return false;
	}
	auto Spawn = [Units](EEvsTeam Team, const FVector& Location, int32 Behavior, float Attack)
	{
		FEvsUnitSpawnParams Params;
		Params.Team = Team;
		Params.Location = Location;
		Params.MaxHp = 100.f;
		Params.Attack = Attack;
		Params.RangeCm = 150.f;
		Params.IntervalSec = 0.5f;
		Params.SpeedCm = 450.f;
		Params.RadiusCm = 40.f;
		Params.AggroCm = 3000.f;
		Params.BehaviorIndex = Behavior;
		return Units->SpawnUnit(Params);
	};
	// 下がる人：敵から 5m の所に置く。
	const int32 Runner = Spawn(EEvsTeam::Ally, FVector(0.0, 0.0, 0.0), RetreatIndex, 0.f);
	const int32 Chaser = Spawn(EEvsTeam::Enemy, FVector(500.0, 0.0, 0.0), IdleIndex, 0.f);
	// 弱った敵を狙う人：近い敵（満たん、3m）と、遠い敵（体力 30、8m）。
	const int32 Striker = Spawn(EEvsTeam::Ally, FVector(0.0, 5000.0, 0.0), WeakestIndex, 20.f);
	const int32 NearFull = Spawn(EEvsTeam::Enemy, FVector(300.0, 5000.0, 0.0), IdleIndex, 0.f);
	const int32 FarHurt = Spawn(EEvsTeam::Enemy, FVector(-800.0, 5000.0, 0.0), IdleIndex, 0.f);
	Units->SetUnitHealth(FarHurt, 30.f);

	// 3 秒：弱った敵（7m 先）へ着いて 2 回で倒すには足り、そのあと近い敵（11m 先）へ着くには足りない。
	for (int32 Frame = 0; Frame < 60 * 3; ++Frame)
	{
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	}
	FVector RunnerAt;
	FVector ChaserAt;
	Units->GetUnitLocation(Runner, RunnerAt);
	Units->GetUnitLocation(Chaser, ChaserAt);
	const double Gap = FVector::Dist2D(RunnerAt, ChaserAt);
	TestTrue(FString::Printf(TEXT("下がる人は敵から離れる（5m → %.0fcm）"), Gap), Gap > 1000.0);
	TestTrue(FString::Printf(TEXT("下がる向きは敵と反対（x %.0f）"), RunnerAt.X), RunnerAt.X < -300.0);

	float NearHp = 0.f;
	float FarHp = 0.f;
	float MaxHp = 0.f;
	Units->GetUnitHealth(NearFull, NearHp, MaxHp);
	const bool bFarGone = !Units->GetUnitHealth(FarHurt, FarHp, MaxHp) || FarHp <= 0.f;
	TestTrue(FString::Printf(TEXT("遠くの弱った敵を先に攻め、近くの満たんの敵には手を出していない（近い敵 %.0f・弱った敵 %s）"), NearHp, bFarGone ? TEXT("倒れた") : *FString::Printf(TEXT("%.0f"), FarHp)),
		bFarGone && NearHp >= 100.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMassFormationSlotsTest, "Evs.Mass.Formation.Slots", EvsMassTestFlags)
bool FEvsMassFormationSlotsTest::RunTest(const FString& Parameters)
{
	// 正面が +X のとき：+Y が右。
	const FVector2D Forward(1.0, 0.0);
	const FVector2D A = EvsFormation::SlotOffset(0, Forward);
	const FVector2D B = EvsFormation::SlotOffset(1, Forward);
	const FVector2D C = EvsFormation::SlotOffset(2, Forward);
	TestTrue(TEXT("0 番は左の斜め後ろ"), A.X < 0.0 && A.Y < 0.0);
	TestTrue(TEXT("1 番は右の斜め後ろ（0 番と左右が逆で、同じ列）"), B.X < 0.0 && B.Y > 0.0 && FMath::IsNearlyEqual(A.X, B.X) && FMath::IsNearlyEqual(A.Y, -B.Y));
	TestTrue(TEXT("2 番は 0 番より後ろで、より外へ広がる"), C.X < A.X && C.Y < A.Y);
	bool bWidening = true;
	for (int32 Slot = 2; Slot < EvsFormation::VRows * 2; ++Slot)
	{
		const FVector2D Now = EvsFormation::SlotOffset(Slot, Forward);
		const FVector2D Front = EvsFormation::SlotOffset(Slot - 2, Forward);
		bWidening &= Now.X < Front.X && FMath::Abs(Now.Y) > FMath::Abs(Front.Y);
	}
	TestTrue(TEXT("V の中では、後ろの列ほど後ろで、横へ広がる"), bWidening);
	// 主人公が向きを変えると、並びもいっしょに回る（正面が +Y なら、0 番は -Y 側の後ろ・+X 側）。
	const FVector2D Turned = EvsFormation::SlotOffset(0, FVector2D(0.0, 1.0));
	TestTrue(FString::Printf(TEXT("正面を +Y に向けると並びも回る（0 番 %.0f, %.0f）"), Turned.X, Turned.Y), Turned.Y < 0.0 && Turned.X > 0.0);
	TestTrue(TEXT("正面の長さが 0 なら +X とみなす"), EvsFormation::SlotOffset(0, FVector2D::ZeroVector).Equals(A));
	// V に入りきらない人は、V の後ろに固まる（主人公より前へ出ない）。
	bool bAllBehind = true;
	for (int32 Slot = 0; Slot < 200; ++Slot)
	{
		bAllBehind &= EvsFormation::SlotOffset(Slot, Forward).X < 0.0;
	}
	TestTrue(TEXT("200 人まで、全員が主人公より後ろ"), bAllBehind);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMassLocomotionPickTest, "Evs.Mass.Visual.LocomotionPick", EvsMassTestFlags)
bool FEvsMassLocomotionPickTest::RunTest(const FString& Parameters)
{
	// 主人公の体のアニメーション（DEC-192）：止まる → 待機、構えの速さ（300cm/秒）→ 歩き、ふだんの速さ（600cm/秒）→ 走り。
	TestEqual(TEXT("止まっていれば待機"), FString(EvsVisual::PickLocomotionAnim(0.f)), FString(TEXT("Idle")));
	TestEqual(TEXT("構えの速さは歩き"), FString(EvsVisual::PickLocomotionAnim(300.f)), FString(TEXT("Walk")));
	TestEqual(TEXT("ふだんの速さは走り"), FString(EvsVisual::PickLocomotionAnim(600.f)), FString(TEXT("Jog")));
	TestEqual(TEXT("境目：歩き始め"), FString(EvsVisual::PickLocomotionAnim(EvsVisual::IdleBelowCm)), FString(TEXT("Walk")));
	TestEqual(TEXT("境目：走り始め"), FString(EvsVisual::PickLocomotionAnim(EvsVisual::JogFromCm)), FString(TEXT("Jog")));
	for (const TCHAR* Name : { TEXT("Idle"), TEXT("Walk"), TEXT("Jog") })
	{
		TestNotNull(FString::Printf(TEXT("アニメーション %s を読める"), Name), EvsVisual::LoadMannequinAnim(Name));
	}
	return true;
}

// 人ごとの号令（仕様書 06.08、DEC-171）：全体は追従のまま、1 人だけ「待機」を上書きすると、その人だけがその場に残る。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMassPersonOrderTest, "Evs.Mass.Sim.PersonOrder", EvsMassTestFlags)
bool FEvsMassPersonOrderTest::RunTest(const FString& Parameters)
{
	FEvsMassTestWorld TestWorld;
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
	FEvsBehaviorProgram Program;
	Program.Name = TEXT("test_person_order");
	Program.Root = { 1 };
	Program.Blocks = { MakeIf(1, EEvsCondition::OrderIs, static_cast<float>(EEvsPartyOrder::Hold), { 2 }, { 3 }), MakeAction(2, EEvsAction::HoldPosition), MakeAction(3, EEvsAction::FollowLeader) };
	TArray<FString> Errors;
	const int32 Index = Units->RegisterBehaviorProgram(Program, Errors);
	if (!TestTrue(TEXT("行動プログラムを登録できる"), Index != INDEX_NONE))
	{
		return false;
	}
	TArray<int32> Allies;
	for (int32 I = 0; I < 4; ++I)
	{
		FEvsUnitSpawnParams Params;
		Params.PersonId = 100 + I;
		Params.Team = EEvsTeam::Ally;
		Params.Location = FVector(I * 150.0, 0.0, 0.0);
		Params.MaxHp = 100.f;
		Params.SpeedCm = 450.f;
		Params.RadiusCm = 40.f;
		Params.BehaviorIndex = Index;
		Allies.Add(Units->SpawnUnit(Params));
	}
	FVector HeldStart = FVector::ZeroVector;
	Units->GetUnitLocation(Allies[0], HeldStart);
	Units->SetLeaderLocation(FVector(4000.0, 0.0, 0.0));
	Units->SetPartyOrder(EEvsPartyOrder::Follow);
	Units->SetPersonOrders({ { 100, EEvsPartyOrder::Hold } });
	TestEqual(TEXT("上書きした人の号令は待機"), Units->GetOrderFor(100), EEvsPartyOrder::Hold);
	TestEqual(TEXT("上書きの無い人は全体の号令"), Units->GetOrderFor(101), EEvsPartyOrder::Follow);
	for (int32 Frame = 0; Frame < 60 * 15; ++Frame)
	{
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	}
	FVector Held = FVector::ZeroVector;
	Units->GetUnitLocation(Allies[0], Held);
	TestTrue(FString::Printf(TEXT("待機を上書きした人は動かない（%.0fcm）"), FVector::Dist2D(Held, HeldStart)), FVector::Dist2D(Held, HeldStart) < 100.0);
	double MaxDist = 0.0;
	for (int32 I = 1; I < Allies.Num(); ++I)
	{
		FVector L = FVector::ZeroVector;
		Units->GetUnitLocation(Allies[I], L);
		MaxDist = FMath::Max(MaxDist, FVector::Dist2D(L, FVector(4000.0, 0.0, 0.0)));
	}
	TestTrue(FString::Printf(TEXT("ほかの人は全体の号令（追従）で主人公の 10m 以内へ集まる（最も遠い人 %.0fcm）"), MaxDist), MaxDist < 1000.0);
	TestFalse(TEXT("無いプログラムには付け替えない"), Units->SetUnitProgram(Allies[1], 999));
	TestTrue(TEXT("ある人物のプログラムは付け替えられる"), Units->SetUnitProgram(Allies[1], Index));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMassRangedTest, "Evs.Mass.Sim.Ranged", EvsMassTestFlags)
bool FEvsMassRangedTest::RunTest(const FString& Parameters)
{
	FEvsMassTestWorld TestWorld;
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
	const int32 AttackIndex = Units->RegisterBehaviorProgram(MakeSingleAction(TEXT("test_attack_only"), EEvsAction::AttackNearest), Errors);
	const int32 IdleIndex = Units->RegisterBehaviorProgram(MakeSingleAction(TEXT("test_idle_only"), EEvsAction::HoldPosition), Errors);

	// 届く距離 10m の射手と、9m 先の動かない的。
	FEvsUnitSpawnParams Archer = MakeTestUnit(EEvsTeam::Ally, FVector(0.0, 0.0, 0.0), AttackIndex);
	Archer.RangeCm = 1000.f;
	const int32 ArcherId = Units->SpawnUnit(Archer);
	const int32 FarId = Units->SpawnUnit(MakeTestUnit(EEvsTeam::Enemy, FVector(900.0, 0.0, 0.0), IdleIndex));
	FVector ArcherStart;
	Units->GetUnitLocation(ArcherId, ArcherStart);
	for (int32 Frame = 0; Frame < 60 * 3; ++Frame)
	{
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	}
	float Hp = 0.f;
	float MaxHp = 0.f;
	FVector ArcherNow;
	Units->GetUnitLocation(ArcherId, ArcherNow);
	TestTrue(TEXT("離れた所から当たる（的の体力が減った）"), Units->GetUnitHealth(FarId, Hp, MaxHp) && Hp < MaxHp);
	TestTrue(TEXT("届く距離の中なので、射手は近づかない"), FVector::DistXY(ArcherNow, ArcherStart) < 100.0);
	Units->DespawnAllUnits();

	// 2m まで近づかれた射手は、届く距離の 4 割（4m）より遠くへ下がる。
	const int32 ArcherId2 = Units->SpawnUnit(Archer);
	Units->SpawnUnit(MakeTestUnit(EEvsTeam::Enemy, FVector(200.0, 0.0, 0.0), IdleIndex));
	for (int32 Frame = 0; Frame < 60 * 3; ++Frame)
	{
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	}
	Units->GetUnitLocation(ArcherId2, ArcherNow);
	TestTrue(TEXT("近づかれすぎた射手は下がる"), FVector::DistXY(ArcherNow, FVector(200.0, 0.0, 0.0)) > 400.0);
	AddInfo(FString::Printf(TEXT("下がった後の的までの距離 %.0fcm"), FVector::DistXY(ArcherNow, FVector(200.0, 0.0, 0.0))));
	Units->DespawnAllUnits();
	return true;
}

// 弾（DEC-197）：矢は撃つと飛び、着いてから当たる。相手が先に倒れたら、矢は当たらずに消える。弾は見た目にも出る。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMassProjectileTest, "Evs.Mass.Sim.Projectile", EvsMassTestFlags)
bool FEvsMassProjectileTest::RunTest(const FString& Parameters)
{
	FEvsMassTestWorld TestWorld;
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
	const int32 AttackIndex = Units->RegisterBehaviorProgram(MakeSingleAction(TEXT("test_attack_only"), EEvsAction::AttackNearest), Errors);
	const int32 IdleIndex = Units->RegisterBehaviorProgram(MakeSingleAction(TEXT("test_idle_only"), EEvsAction::HoldPosition), Errors);
	// 届く距離 10m の射手と、9m 先の動かない的。矢は 30m/秒なので、着くまで約 0.3 秒。
	FEvsUnitSpawnParams Archer = MakeTestUnit(EEvsTeam::Ally, FVector(0.0, 0.0, 0.0), AttackIndex);
	Archer.RangeCm = 1000.f;
	Archer.IntervalSec = 5.f;
	Units->SpawnUnit(Archer);
	const int32 FarId = Units->SpawnUnit(MakeTestUnit(EEvsTeam::Enemy, FVector(900.0, 0.0, 0.0), IdleIndex));
	int32 FiredFrame = -1;
	int32 HitFrame = -1;
	bool bHpWhileFlying = true;
	int32 MaxVisible = 0;
	for (int32 Frame = 0; Frame < 60 * 2 && HitFrame < 0; ++Frame)
	{
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
		float Hp = 0.f;
		float MaxHp = 0.f;
		Units->GetUnitHealth(FarId, Hp, MaxHp);
		if (FiredFrame < 0 && Units->Projectiles.Num() > 0)
		{
			FiredFrame = Frame;
		}
		if (FiredFrame >= 0 && Units->Projectiles.Num() > 0)
		{
			bHpWhileFlying &= Hp >= MaxHp;
		}
		if (Hp < MaxHp)
		{
			HitFrame = Frame;
		}
		for (TActorIterator<AEvsUnitVisualizer> It(TestWorld.Wrapper.GetTestWorld()); It; ++It)
		{
			MaxVisible = FMath::Max(MaxVisible, It->GetProjectileInstanceCount());
		}
	}
	TestTrue(FString::Printf(TEXT("撃つと矢が飛ぶ（%d フレーム目）"), FiredFrame), FiredFrame >= 0);
	TestTrue(TEXT("飛んでいる間は、まだ当たらない"), bHpWhileFlying);
	TestTrue(FString::Printf(TEXT("着いてから当たる（撃って %d フレーム後。0.3 秒前後）"), HitFrame - FiredFrame), HitFrame - FiredFrame >= 10 && HitFrame - FiredFrame <= 30);
	TestTrue(TEXT("当たった矢は消える"), Units->Projectiles.Num() == 0);
	TestTrue(FString::Printf(TEXT("飛んでいる矢が見た目に出る（最大 %d 本）"), MaxVisible), MaxVisible >= 1);
	Units->DespawnAllUnits();

	// 撃った直後に的が倒れたら、矢は当たらずに消える。
	Units->SpawnUnit(Archer);
	const int32 Gone = Units->SpawnUnit(MakeTestUnit(EEvsTeam::Enemy, FVector(900.0, 0.0, 0.0), IdleIndex));
	for (int32 Frame = 0; Frame < 60 && Units->Projectiles.Num() == 0; ++Frame)
	{
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	}
	TestTrue(TEXT("矢が飛んでいる"), Units->Projectiles.Num() == 1);
	Units->DespawnUnit(Gone);
	for (int32 Frame = 0; Frame < 30; ++Frame)
	{
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	}
	TestTrue(TEXT("相手が消えたら、矢も消える（ほかの誰にも当たらない）"), Units->Projectiles.Num() == 0 && Units->DamageRequests.Num() == 0);
	Units->DespawnAllUnits();
	return true;
}

// たま（DEC-223・230）：被害の倍率 0 の無敵の敵に、ふつうのたま（アダンのみ）は 0、守りを引かないたま（けむりだま）は被害が通る。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMassBallInvulnerableTest, "Evs.Mass.Sim.BallInvulnerable", EvsMassTestFlags)
bool FEvsMassBallInvulnerableTest::RunTest(const FString& Parameters)
{
	FEvsMassTestWorld TestWorld;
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
	const int32 IdleIndex = Units->RegisterBehaviorProgram(MakeSingleAction(TEXT("test_idle_only"), EEvsAction::HoldPosition), Errors);
	FEvsUnitSpawnParams Guard = MakeTestUnit(EEvsTeam::Enemy, FVector(1000.0, 0.0, 0.0), IdleIndex);
	Guard.MaxHp = 1000.f;
	const int32 GuardId = Units->SpawnUnit(Guard);
	Units->SetUnitDamageTakenScale(GuardId, 0.f);
	FEvsUnitSpawnParams Normal = Guard;
	Normal.Location = FVector(1000.0, 400.0, 0.0);
	const int32 NormalId = Units->SpawnUnit(Normal);
	auto Throw = [&](int32 TargetId, float Damage, bool bPierce)
	{
		TestTrue(TEXT("たまを投げられる"), Units->QueueThrownBall(FVector::ZeroVector, TargetId, Damage, 2500.f, 0, bPierce));
		for (int32 Frame = 0; Frame < 60 * 2; ++Frame)
		{
			TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
		}
	};
	auto Lost = [&](int32 UnitId)
	{
		float Hp = 0.f;
		float MaxHp = 0.f;
		Units->GetUnitHealth(UnitId, Hp, MaxHp);
		return MaxHp - Hp;
	};
	Throw(GuardId, 20.f, false);
	TestEqual(TEXT("無敵の敵に、ふつうのたま（被害 20）は 0"), Lost(GuardId), 0.f);
	Throw(GuardId, 200.f, true);
	TestEqual(TEXT("無敵の敵にも、けむりだま（被害 200）は 200"), Lost(GuardId), 200.f);
	Throw(NormalId, 20.f, false);
	TestEqual(TEXT("ふつうの敵には、ふつうのたまは 20（これまでどおり）"), Lost(NormalId), 20.f);
	Units->DespawnAllUnits();
	return true;
}

// MP（DEC-177）：MP が足りる間だけ唱え、唱えるたびに減る。「なにもつかわない」の間は味方は唱えない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMassSpellMpTest, "Evs.Mass.Sim.SpellMp", EvsMassTestFlags)
bool FEvsMassSpellMpTest::RunTest(const FString& Parameters)
{
	FEvsMassTestWorld TestWorld;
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
	const int32 CastIndex = Units->RegisterBehaviorProgram(MakeSingleAction(TEXT("test_cast_mp"), EEvsAction::CastSpell), Errors);
	const int32 IdleIndex = Units->RegisterBehaviorProgram(MakeSingleAction(TEXT("test_idle_mp"), EEvsAction::HoldPosition), Errors);
	FEvsUnitSpawnParams Mage = MakeTestUnit(EEvsTeam::Ally, FVector(0.0, 0.0, 0.0), CastIndex);
	Mage.SpellPower = 1.f;
	Mage.SpellRangeCm = 1500.f;
	Mage.SpellCooldownSec = 0.5f;
	Mage.MaxMp = 10.f;
	Mage.SpellMpCost = 4.f;
	const int32 MageId = Units->SpawnUnit(Mage);
	FEvsUnitSpawnParams Dummy = MakeTestUnit(EEvsTeam::Enemy, FVector(800.0, 0.0, 0.0), IdleIndex);
	Dummy.MaxHp = 100000.f;
	Units->SpawnUnit(Dummy);
	float Mp = 0.f, MaxMp = 0.f;
	TestTrue(TEXT("始めは MP が満タン"), Units->GetUnitMp(MageId, Mp, MaxMp) && Mp == 10.f && MaxMp == 10.f);
	const int32 CastsBefore = Units->SpellCastCount;
	for (int32 Frame = 0; Frame < 60 * 4; ++Frame)
	{
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	}
	Units->GetUnitMp(MageId, Mp, MaxMp);
	TestEqual(TEXT("MP 10・1 回 4 なら 2 回だけ唱える"), Units->SpellCastCount - CastsBefore, 2);
	TestEqual(TEXT("残りの MP は 2"), Mp, 2.f);
	TestTrue(TEXT("MP を戻せる（クコの水・宿）"), Units->SetUnitMp(MageId, 100.f) && Units->GetUnitMp(MageId, Mp, MaxMp) && Mp == 10.f);
	Units->SetAllySpellsAllowed(false);
	const int32 CastsHeld = Units->SpellCastCount;
	for (int32 Frame = 0; Frame < 60 * 2; ++Frame)
	{
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	}
	TestEqual(TEXT("「なにもつかわない」の間は唱えない"), Units->SpellCastCount, CastsHeld);
	Units->SetAllySpellsAllowed(true);
	float EnemyMp = 0.f, EnemyMax = 0.f;
	TestFalse(TEXT("MP を持たない人は MP を読めない"), Units->GetUnitMp(MageId + 1, EnemyMp, EnemyMax));
	return true;
}

// 種類ごとの仮の見た目（DEC-178）：見た目を決めた種類は、その種類の束で描く。決めていない種類は、いまどおり陣営の束。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMassTypeVisualTest, "Evs.Mass.Sim.TypeVisual", EvsMassTestFlags)
bool FEvsMassTypeVisualTest::RunTest(const FString& Parameters)
{
	FEvsMassTestWorld TestWorld;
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
	// 種類の番号は、ゲームのデータ（図鑑の敵にも見た目がある）と重ならない値にする。
	TArray<FString> Errors;
	const int32 IdleIndex = Units->RegisterBehaviorProgram(MakeSingleAction(TEXT("test_idle_tv"), EEvsAction::HoldPosition), Errors);
	FEvsTypeVisual Visual;
	Visual.Shape = EEvsShape::Cone;
	Visual.Color = FLinearColor(0.2f, 0.8f, 0.3f);
	Visual.Scale = 1.5f;
	Units->SetTypeVisual(9000, Visual);
	TestTrue(TEXT("見た目を決めた種類が分かる"), Units->HasTypeVisual(9000) && !Units->HasTypeVisual(9001));
	for (int32 I = 0; I < 3; ++I)
	{
		FEvsUnitSpawnParams Typed = MakeTestUnit(EEvsTeam::Enemy, FVector(I * 300.0, 2000.0, 0.0), IdleIndex);
		Typed.TypeIndex = 9000;
		Units->SpawnUnit(Typed);
	}
	FEvsUnitSpawnParams Plain = MakeTestUnit(EEvsTeam::Enemy, FVector(0.0, -2000.0, 0.0), IdleIndex);
	Plain.TypeIndex = 9001;
	Units->SpawnUnit(Plain);
	for (int32 Frame = 0; Frame < 5; ++Frame)
	{
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	}
	const AEvsUnitVisualizer* Visualizer = nullptr;
	for (TActorIterator<AEvsUnitVisualizer> It(TestWorld.Wrapper.GetTestWorld()); It; ++It)
	{
		Visualizer = *It;
	}
	if (!UEvsUnitSubsystem::ShouldShowVisuals())
	{
		AddInfo(TEXT("この起動では見た目を作らない（画面なし）。束の数は確かめない"));
		return true;
	}
	if (TestNotNull(TEXT("見た目の部品がある"), Visualizer))
	{
		TestEqual(TEXT("見た目を決めた種類は、その種類の束で 3 体"), Visualizer->GetTypedInstanceCount(9000), 3);
		TestEqual(TEXT("決めていない種類は、陣営の束で 1 体"), Visualizer->GetInstanceCount(EEvsTeam::Enemy), 1);
	}
	return true;
}

// 専用のモデルを持つ敵（DEC-391）：1 体ずつモデルで描き、攻撃で動きを替え、倒れたら倒れる動きのあとで消える。読めないモデルは仮の形で描く。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMassCreatureVisualTest, "Evs.Mass.Sim.CreatureVisual", EvsMassTestFlags)
bool FEvsMassCreatureVisualTest::RunTest(const FString& Parameters)
{
	const FString EldaPath(TEXT("/Game/Characters/Creatures/Elda/Meshes/SK_Elda"));
	TestEqual(TEXT("動きの場所は、モデルの場所から決まる"), EvsVisual::CreatureClipPath(EldaPath, TEXT("Walk")), FString(TEXT("/Game/Characters/Creatures/Elda/Animations/AS_Elda_Walk")));
	TestTrue(TEXT("骨付きモデルの名前でなければ、動きの場所は空"), EvsVisual::CreatureClipPath(TEXT("/Game/Characters/Creatures/Ido/NS_Ido"), TEXT("Walk")).IsEmpty() && EvsVisual::CreatureClipPath(TEXT("SK_Elda"), TEXT("Walk")).IsEmpty());
	TestEqual(TEXT("体に付ける炎の場所は、モデルの場所から決まる"), EvsVisual::CreatureEffectPath(TEXT("/Game/Characters/Creatures/Freya/Meshes/SK_Freya")), FString(TEXT("/Game/Characters/Creatures/Freya/NS_Freya")));
	TestTrue(TEXT("骨付きモデルの名前でなければ、体に付ける炎の場所は空"), EvsVisual::CreatureEffectPath(TEXT("/Game/Characters/Creatures/Ido/NS_Ido")).IsEmpty());
	FEvsMassTestWorld TestWorld;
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
	const int32 AttackIndex = Units->RegisterBehaviorProgram(MakeSingleAction(TEXT("test_attack_cv"), EEvsAction::AttackNearest), Errors);
	const int32 IdleIndex = Units->RegisterBehaviorProgram(MakeSingleAction(TEXT("test_idle_cv"), EEvsAction::HoldPosition), Errors);
	FEvsTypeVisual Elda;
	Elda.Model = EldaPath;
	Elda.ModelHeightM = 1.65f;
	Elda.Scale = 2.f;
	TestEqual(TEXT("専用のモデルの高さは、モデルの高さ × 大きさ"), Elda.HeightCm(), 330.f);
	FEvsTypeVisual Ido;
	Ido.Model = TEXT("/Game/Characters/Creatures/Ido/NS_Ido");
	FEvsTypeVisual Plain;
	Plain.Scale = 2.f;
	TestEqual(TEXT("仮の形の高さは、1m × 大きさ"), Plain.HeightCm(), 200.f);
	Units->SetTypeVisual(9100, Elda);
	Units->SetTypeVisual(9101, Ido);
	Units->SetTypeVisual(9102, Plain);
	FEvsTypeVisual Worm;
	Worm.Model = TEXT("/Game/Characters/Creatures/EyelessWorm/Meshes/SK_EyelessWorm");
	Worm.ModelHeightM = 1.1f;
	Units->SetTypeVisual(9103, Worm);
	FEvsTypeVisual Freya;
	Freya.Model = TEXT("/Game/Characters/Creatures/Freya/Meshes/SK_Freya");
	Freya.ModelHeightM = 1.7f;
	Units->SetTypeVisual(9104, Freya);
	auto Spawn = [&](EEvsTeam Team, const FVector& At, int32 Type, int32 Behavior)
	{
		FEvsUnitSpawnParams Params = MakeTestUnit(Team, At, Behavior);
		Params.TypeIndex = Type;
		return Units->SpawnUnit(Params);
	};
	const int32 EldaId = Spawn(EEvsTeam::Enemy, FVector(0.0, 0.0, 0.0), 9100, AttackIndex);
	const int32 EldaFarId = Spawn(EEvsTeam::Enemy, FVector(9000.0, 0.0, 0.0), 9100, IdleIndex);
	const int32 IdoId = Spawn(EEvsTeam::Enemy, FVector(-9000.0, 0.0, 0.0), 9101, IdleIndex);
	Spawn(EEvsTeam::Enemy, FVector(-9000.0, 4000.0, 0.0), 9102, IdleIndex);
	const int32 WormId = Spawn(EEvsTeam::Enemy, FVector(-9000.0, 9000.0, 0.0), 9103, IdleIndex);
	const int32 FreyaId = Spawn(EEvsTeam::Enemy, FVector(-9000.0, -9000.0, 0.0), 9104, IdleIndex);
	auto Step = [&](int32 Frames) { for (int32 I = 0; I < Frames; ++I) { TestWorld.Wrapper.TickTestWorld(1.f / 60.f); } };
	Step(5);
	const AEvsUnitVisualizer* Visualizer = nullptr;
	for (TActorIterator<AEvsUnitVisualizer> It(TestWorld.Wrapper.GetTestWorld()); It; ++It)
	{
		Visualizer = *It;
	}
	if (!UEvsUnitSubsystem::ShouldShowVisuals())
	{
		AddInfo(TEXT("この起動では見た目を作らない。モデルの数は確かめない"));
		return true;
	}
	if (!TestNotNull(TEXT("見た目の部品がある"), Visualizer))
	{
		return false;
	}
	TestEqual(TEXT("エルダは 2 体ともモデルで描く"), Visualizer->GetCreatureCount(9100), 2);
	TestEqual(TEXT("イドは煙のモデルで描く"), Visualizer->GetCreatureCount(9101), 1);
	const FEvsCreatureBody* FreyaBody = Visualizer->FindCreature(FreyaId);
	if (TestTrue(TEXT("フレイヤは、骨付きの顔に炎が付く"), FreyaBody && FreyaBody->Component && FreyaBody->Effect && FreyaBody->Effect != FreyaBody->Component))
	{
		TestTrue(TEXT("炎は顔の骨に付いている"), FreyaBody->Effect->GetAttachParent() == FreyaBody->Component && FreyaBody->Effect->GetAttachSocketName() == FName(TEXT("body")));
		TestTrue(TEXT("待機の間、炎の原点は顔のモデルの原点の近くにある"), FVector::Dist(FreyaBody->Effect->GetComponentLocation(), FreyaBody->Component->GetComponentLocation()) < 25.0);
	}
	const FEvsCreatureBody* PlainBody = Visualizer->FindCreature(WormId);
	TestTrue(TEXT("炎の無いモデルには、何も付かない"), PlainBody && !PlainBody->Effect);
	TestTrue(TEXT("モデルで描く種類は、仮の形を重ねない"), Visualizer->GetTypedInstanceCount(9100) == 0 && Visualizer->GetTypedInstanceCount(9101) == 0);
	TestEqual(TEXT("モデルの無い種類は、いままでどおり仮の形"), Visualizer->GetTypedInstanceCount(9102), 1);
	auto Playing = [&](int32 UnitId) { const FEvsCreatureBody* Body = Visualizer->FindCreature(UnitId); return Body && Body->Playing ? Body->Playing->GetName() : FString(); };
	TestEqual(TEXT("止まっている間は待機の動き"), Playing(EldaFarId), FString(TEXT("AS_Elda_Idle")));
	// 攻撃を受けると食らいの動きになり、終わると待機へ戻る。毒では動かない。イド（煙）は、後ろへ押されて戻る。
	auto Hit = [&](int32 UnitId)
	{
		FEvsDamageRequest Request;
		TestTrue(TEXT("実体を引ける"), Units->GetUnitEntityHandle(UnitId, Request.Target));
		Request.Input.Attack = 1.f;
		Request.bFixedDamage = true;
		Units->DamageRequests.Add(Request);
	};
	auto HurtStart = [&](int32 UnitId) { const FEvsCreatureBody* Body = Visualizer->FindCreature(UnitId); return Body ? Body->HurtStart : 0.0; };
	const double NeverHurt = HurtStart(WormId);
	TestTrue(TEXT("毒を付けられる"), Units->AddUnitStatus(WormId, EEvsStatusKind::Poison, 1.f, 2.f));
	Step(1);
	for (int32 I = 1; I <= 9; ++I)
	{
		Units->SetUnitLocation(WormId, FVector(-9000.0 + I * 100.0, 9000.0, 0.0));
		Step(1);
	}
	Step(3);
	float WormHp = 0.f;
	float WormMaxHp = 0.f;
	Units->GetUnitHealth(WormId, WormHp, WormMaxHp);
	TestTrue(TEXT("歩くと、毒で体力が減っている"), WormHp < WormMaxHp);
	TestEqual(TEXT("毒の被害では、食らいの動きにならない"), HurtStart(WormId), NeverHurt);
	Units->CureUnitPoison(WormId, 100);
	Units->SetUnitDamageTakenScale(WormId, 0.f);
	Hit(WormId);
	Step(3);
	TestEqual(TEXT("被害が 0 なら、食らいの動きにならない"), HurtStart(WormId), NeverHurt);
	Units->SetUnitDamageTakenScale(WormId, 1.f);
	Hit(WormId);
	Hit(EldaFarId);
	Hit(IdoId);
	const double IdoRest = Visualizer->FindCreature(IdoId)->Component->GetComponentLocation().X;
	Step(3);
	TestEqual(TEXT("攻撃を受けると、食らいの動きになる"), Playing(WormId), FString(TEXT("AS_EyelessWorm_Hurt")));
	TestEqual(TEXT("エルダも、食らいの動きになる"), Playing(EldaFarId), FString(TEXT("AS_Elda_Hurt")));
	Step(1);
	TestTrue(TEXT("イドは、攻撃を受けると後ろへ押される"), Visualizer->FindCreature(IdoId)->Component->GetComponentLocation().X < IdoRest - 15.0);
	const double FirstHurt = HurtStart(WormId);
	Hit(WormId);
	Step(3);
	TestEqual(TEXT("食らいの途中で当たっても、始めから流し直さない"), HurtStart(WormId), FirstHurt);
	Step(60);
	TestEqual(TEXT("食らいが終わると、待機へ戻る"), Playing(WormId), FString(TEXT("AS_EyelessWorm_Idle")));
	TestTrue(TEXT("イドも、元の場所へ戻る"), FMath::Abs(Visualizer->FindCreature(IdoId)->Component->GetComponentLocation().X - IdoRest) < 1.0);
	// 相手をすぐそばに出すと、攻撃の動きになる。
	FEvsUnitSpawnParams Dummy = MakeTestUnit(EEvsTeam::Ally, FVector(100.0, 0.0, 0.0), IdleIndex);
	Dummy.MaxHp = 1.0e6f;
	Units->SpawnUnit(Dummy);
	bool bAttacked = false;
	for (int32 I = 0; I < 180 && !bAttacked; ++I)
	{
		Step(1);
		bAttacked = Playing(EldaId) == TEXT("AS_Elda_Attack");
	}
	TestTrue(TEXT("攻撃を出すと、攻撃の動きになる"), bAttacked);
	TestEqual(TEXT("離れたもう 1 体は待機のまま"), Playing(EldaFarId), FString(TEXT("AS_Elda_Idle")));
	// 攻撃と食らいの前後：攻撃を出した直後は中断しない。当たる瞬間を過ぎれば食らいになる。次の攻撃は食らいより優先する。
	const int32 BiterId = Spawn(EEvsTeam::Enemy, FVector(-30000.0, 0.0, 0.0), 9103, AttackIndex);
	FEvsUnitSpawnParams Prey = MakeTestUnit(EEvsTeam::Ally, FVector(-29900.0, 0.0, 0.0), IdleIndex);
	Prey.MaxHp = 1.0e6f;
	Units->SpawnUnit(Prey);
	Step(2);
	auto NextAttack = [&]()
	{
		const FEvsCreatureBody* Before = Visualizer->FindCreature(BiterId);
		const double Old = Before ? Before->AttackStart : 0.0;
		for (int32 I = 1; I <= 300; ++I)
		{
			Step(1);
			const FEvsCreatureBody* Body = Visualizer->FindCreature(BiterId);
			if (Body && Body->AttackStart > Old)
			{
				return I;
			}
		}
		return 0;
	};
	NextAttack();
	TestEqual(TEXT("ワームも攻撃の動きになる"), Playing(BiterId), FString(TEXT("AS_EyelessWorm_Attack")));
	Hit(BiterId);
	Step(3);
	TestEqual(TEXT("攻撃を出した直後に当たっても、攻撃を続ける"), Playing(BiterId), FString(TEXT("AS_EyelessWorm_Attack")));
	const int32 Interval = NextAttack();
	if (TestTrue(FString::Printf(TEXT("次の攻撃まで間がある（%d こま）"), Interval), Interval > 30))
	{
		// 3 こま進めた後から数えたので、攻撃の間隔は Interval + 3。次の攻撃の少し前に当てる。
		Step(Interval - 3);
		Hit(BiterId);
		Step(2);
		TestEqual(TEXT("攻撃の合間に当たると、食らいの動きになる"), Playing(BiterId), FString(TEXT("AS_EyelessWorm_Hurt")));
		TestTrue(TEXT("すぐ次の攻撃が来る"), NextAttack() < 15);
		TestEqual(TEXT("食らいの途中でも、次の攻撃を流す"), Playing(BiterId), FString(TEXT("AS_EyelessWorm_Attack")));
		Step(18);
		Hit(BiterId);
		Step(2);
		TestEqual(TEXT("当たる瞬間を過ぎた後に当たると、食らいの動きになる"), Playing(BiterId), FString(TEXT("AS_EyelessWorm_Hurt")));
	}
	// 片付けた人物は、倒れる動きを流さず、すぐ消える。
	Units->DespawnUnit(EldaFarId);
	Step(2);
	TestTrue(TEXT("片付けた人物はすぐ消える"), Visualizer->GetCreatureCount(9100) == 1 && Visualizer->GetCreatureCount(9100, true) == 0);
	// 種類 9100・9101 はゲームのデータに無いので、報酬の警告が 1 回ずつ出る。
	AddExpectedMessage(TEXT("がマスターデータにありません"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2, false);
	// 倒れた人物は、倒れる動きの間だけ残り、そのあと消える。
	for (const int32 Id : { EldaId, IdoId })
	{
		FEvsDamageRequest Kill;
		TestTrue(TEXT("実体を引ける"), Units->GetUnitEntityHandle(Id, Kill.Target));
		Kill.Input.Attack = 1.0e7f;
		Kill.bFixedDamage = true;
		Kill.AttackerAgility = -1.f;
		Units->DamageRequests.Add(Kill);
	}
	Step(3);
	TestTrue(TEXT("倒れた直後は、倒れる動きのまま残る"), Visualizer->GetCreatureCount(9100, true) == 1 && Visualizer->GetCreatureCount(9101, true) == 1 && Visualizer->GetCreatureCount(9100) == 0);
	Step(200);
	TestTrue(TEXT("倒れる動きが終わると消える"), Visualizer->GetCreatureCount(9100, true) == 0 && Visualizer->GetCreatureCount(9101, true) == 0);
	return true;
}

// 弓と剣（DEC-174）：剣も持つ射手は、近づかれても下がらず、剣の強さで斬る。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMassBowAndSwordTest, "Evs.Mass.Sim.BowAndSword", EvsMassTestFlags)
bool FEvsMassBowAndSwordTest::RunTest(const FString& Parameters)
{
	FEvsMassTestWorld TestWorld;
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
	const int32 AttackIndex = Units->RegisterBehaviorProgram(MakeSingleAction(TEXT("test_attack_bs"), EEvsAction::AttackNearest), Errors);
	const int32 IdleIndex = Units->RegisterBehaviorProgram(MakeSingleAction(TEXT("test_idle_bs"), EEvsAction::HoldPosition), Errors);
	FEvsUnitSpawnParams Archer = MakeTestUnit(EEvsTeam::Ally, FVector(0.0, 0.0, 0.0), AttackIndex);
	Archer.RangeCm = 1000.f;
	Archer.Attack = 1.f;			// 弓は弱い
	Archer.MeleeAttack = 60.f;		// 剣は強い
	Archer.MeleeRangeCm = 150.f;
	const int32 ArcherId = Units->SpawnUnit(Archer);
	FEvsUnitSpawnParams Dummy = MakeTestUnit(EEvsTeam::Enemy, FVector(100.0, 0.0, 0.0), IdleIndex);
	Dummy.MaxHp = 10000.f;
	const int32 DummyId = Units->SpawnUnit(Dummy);
	for (int32 Frame = 0; Frame < 60 * 2; ++Frame)
	{
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	}
	float Hp = 0.f, MaxHp = 0.f;
	Units->GetUnitHealth(DummyId, Hp, MaxHp);
	FVector Now;
	Units->GetUnitLocation(ArcherId, Now);
	TestTrue(FString::Printf(TEXT("剣も持つ射手は、近づかれても下がらない（的まで %.0fcm）"), FVector::DistXY(Now, FVector(100.0, 0.0, 0.0))), FVector::DistXY(Now, FVector(100.0, 0.0, 0.0)) < 250.0);
	TestTrue(FString::Printf(TEXT("近くでは剣の強さで斬る（減った体力 %.0f。弓なら 1 回 1 程度）"), MaxHp - Hp), MaxHp - Hp >= 40.f);
	float Range = 0.f, Melee = 0.f, MeleeRange = 0.f;
	TestTrue(TEXT("届く距離と近くの攻撃を読める"), Units->GetUnitAttackModes(ArcherId, Range, Melee, MeleeRange) && Range == 1000.f && Melee == 60.f);
	TestTrue(TEXT("付け替えで剣を外すと、近くの攻撃が無くなる"), Units->SetUnitAttackModes(ArcherId, 1000.f, 0.f, 150.f) && Units->GetUnitAttackModes(ArcherId, Range, Melee, MeleeRange) && Melee == 0.f);
	Units->DespawnAllUnits();
	return true;
}

// 魔法と状態異常（仕様書 07.04・07.13）：範囲に当たり、耐性で減り、毒になる。毒は時間では消えず、止まっていれば体力は減らない（DEC-209）。
// 受ける被害の倍率 0（回避の無敵）では、被害も状態異常も受けない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMassSpellStatusTest, "Evs.Mass.Sim.SpellStatus", EvsMassTestFlags)
bool FEvsMassSpellStatusTest::RunTest(const FString& Parameters)
{
	FEvsMassTestWorld TestWorld;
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
	const int32 CastIndex = Units->RegisterBehaviorProgram(MakeSingleAction(TEXT("test_cast_only"), EEvsAction::CastSpell), Errors);
	const int32 IdleIndex = Units->RegisterBehaviorProgram(MakeSingleAction(TEXT("test_idle_only2"), EEvsAction::HoldPosition), Errors);
	TestTrue(TEXT("行動プログラムを登録できる"), CastIndex != INDEX_NONE && IdleIndex != INDEX_NONE);

	// 術者（火・毒の重さ 2）と、12m 先に固まった 3 人（普通・火に強い・無敵）。
	FEvsUnitSpawnParams Caster = MakeTestUnit(EEvsTeam::Enemy, FVector(0.0, 0.0, 0.0), CastIndex);
	Caster.Attack = 40.f;
	Caster.SpellPower = 1.f;
	Caster.SpellRadiusCm = 400.f;
	Caster.SpellRangeCm = 1500.f;
	Caster.SpellCooldownSec = 30.f;
	Caster.SpellElement = EEvsElement::Fire;
	Caster.SpellStatus = EEvsStatusKind::Poison;
	Caster.SpellStatusSec = 4.f;	// 毒は時間で消えないので、この値は使われない
	Caster.SpellStatusMagnitude = 2.f;
	// 待ち時間の間は近い敵を攻撃しに行くので、試験では動かないようにする（毒の被害だけを数えるため）。
	Caster.SpeedCm = 0.f;
	Units->SpawnUnit(Caster);
	FEvsUnitSpawnParams Normal = MakeTestUnit(EEvsTeam::Ally, FVector(1200.0, 0.0, 0.0), IdleIndex);
	Normal.MaxHp = 1000.f;
	const int32 NormalId = Units->SpawnUnit(Normal);
	FEvsUnitSpawnParams Resist = Normal;
	Resist.Location = FVector(1200.0, 150.0, 0.0);
	Resist.ResistFire = 0.5f;
	const int32 ResistId = Units->SpawnUnit(Resist);
	FEvsUnitSpawnParams Guard = Normal;
	Guard.Location = FVector(1200.0, -150.0, 0.0);
	const int32 GuardId = Units->SpawnUnit(Guard);
	Units->SetUnitDamageTakenScale(GuardId, 0.f);

	// 最初の魔法が当たるまで進める。
	int32 Frame = 0;
	while (Frame < 60 * 3 && Units->SpellCastCount == 0)
	{
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
		++Frame;
	}
	// 魔法の玉が飛んで着くまで進める（12m を 20m/秒で約 0.6 秒。DEC-197）。
	for (int32 Wait = 0; Wait < 60 * 2 && Units->Projectiles.Num() > 0; ++Wait)
	{
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	}
	TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	TestEqual(TEXT("魔法を 1 回使った"), Units->SpellCastCount, 1);
	float Hp = 0.f;
	float MaxHp = 0.f;
	Units->GetUnitHealth(NormalId, Hp, MaxHp);
	const float NormalHit = MaxHp - Hp;
	Units->GetUnitHealth(ResistId, Hp, MaxHp);
	const float ResistHit = MaxHp - Hp;
	Units->GetUnitHealth(GuardId, Hp, MaxHp);
	const float GuardHit = MaxHp - Hp;
	// 攻撃 40・防御 0・威力 1 → 36〜44。火に強い人は半分の 18〜22。
	TestTrue(FString::Printf(TEXT("普通の人は 36〜44 の被害（%.0f）"), NormalHit), NormalHit >= 36.f && NormalHit <= 44.f);
	TestTrue(FString::Printf(TEXT("火に強い人は半分ほど（%.0f）"), ResistHit), ResistHit >= 18.f && ResistHit <= 22.f);
	TestEqual(TEXT("無敵の人は被害を受けない"), GuardHit, 0.f);
	float Remaining = 0.f;
	TestTrue(TEXT("当たった人は毒になる"), Units->GetUnitStatus(NormalId, EEvsStatusKind::Poison, Remaining) && Remaining > 3.5f);
	TestFalse(TEXT("無敵の人は毒にならない"), Units->GetUnitStatus(GuardId, EEvsStatusKind::Poison, Remaining));

	// 毒は時間では消えず、止まっている間は体力が減らない（原作どおり、歩くたびに減る。DEC-209）。
	Units->GetUnitHealth(NormalId, Hp, MaxHp);
	const float AfterHit = Hp;
	for (int32 I = 0; I < 60 * 5; ++I)
	{
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	}
	Units->GetUnitHealth(NormalId, Hp, MaxHp);
	TestEqual(TEXT("止まっている間は、毒で体力が減らない"), Hp, AfterHit);
	TestEqual(TEXT("5 秒たっても毒は消えず、重さは 2"), Units->GetUnitPoisonLevel(NormalId), 2);
	TestEqual(TEXT("待ち時間の間は、二度目の魔法を使わない"), Units->SpellCastCount, 1);
	Units->DespawnAllUnits();
	return true;
}

// 毒（原作どおり。仕様書 07.13、決定記録 DEC-209）：歩くたびに体力が減り、時間では消えず、治すと 1 段ずつ軽くなる。
// 原作の図鑑で毒を持つ敵の攻撃が当たると毒になる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMassPoisonWalkTest, "Evs.Mass.Sim.PoisonWalk", EvsMassTestFlags)
bool FEvsMassPoisonWalkTest::RunTest(const FString& Parameters)
{
	FEvsMassTestWorld TestWorld;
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
	const int32 IdleIndex = Units->RegisterBehaviorProgram(MakeSingleAction(TEXT("test_idle_poison"), EEvsAction::HoldPosition), Errors);
	const int32 AttackIndex = Units->RegisterBehaviorProgram(MakeSingleAction(TEXT("test_attack_poison"), EEvsAction::AttackNearest), Errors);
	if (!TestTrue(TEXT("行動プログラムを登録できる"), IdleIndex != INDEX_NONE && AttackIndex != INDEX_NONE))
	{
		return false;
	}

	// 歩く人は自分では動かない（速さ 0）。位置を少しずつ動かして、歩いたことにする。
	FEvsUnitSpawnParams Walker = MakeTestUnit(EEvsTeam::Ally, FVector(0.0, 0.0, 0.0), IdleIndex);
	Walker.SpeedCm = 0.f;
	Walker.MaxHp = 1000.f;
	const int32 WalkerId = Units->SpawnUnit(Walker);
	TestTrue(TEXT("毒（重さ 2）を付けられる"), Units->AddUnitStatus(WalkerId, EEvsStatusKind::Poison, 1.f, 2.f));
	TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	TestEqual(TEXT("毒の重さは 2"), Units->GetUnitPoisonLevel(WalkerId), 2);
	// 30m を 1 フレームに 1m ずつ歩く。3m ごとに 1 回、重さ 2 の被害（ゆらぎで 2）→ 10 回で約 20。
	for (int32 Step = 1; Step <= 30; ++Step)
	{
		Units->SetUnitLocation(WalkerId, FVector(Step * 100.0, 0.0, 0.0));
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	}
	TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	float Hp = 0.f;
	float MaxHp = 0.f;
	Units->GetUnitHealth(WalkerId, Hp, MaxHp);
	TestTrue(FString::Printf(TEXT("30m 歩くと、毒の被害は 10 回分の約 20（%.0f）"), MaxHp - Hp), MaxHp - Hp >= 18.f && MaxHp - Hp <= 22.f);
	// 移し替え（読み込みなど）は歩いたとみなさない。
	const float BeforeJump = Hp;
	Units->SetUnitLocation(WalkerId, FVector(50000.0, 0.0, 0.0));
	TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	Units->GetUnitHealth(WalkerId, Hp, MaxHp);
	TestEqual(TEXT("大きく移し替えても、毒の被害は出ない"), Hp, BeforeJump);
	// 止まっていれば、長い時間がたっても減らず、毒も消えない。
	for (int32 Frame = 0; Frame < 60 * 10; ++Frame)
	{
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	}
	Units->GetUnitHealth(WalkerId, Hp, MaxHp);
	TestEqual(TEXT("止まっていれば、10 秒たっても体力は減らない"), Hp, BeforeJump);
	TestEqual(TEXT("10 秒たっても毒は消えない"), Units->GetUnitPoisonLevel(WalkerId), 2);
	// 治すと 1 段ずつ軽くなる（原作の「重い毒は何回か塗る」）。
	TestEqual(TEXT("1 段治す"), Units->CureUnitPoison(WalkerId, 1), 1);
	TestEqual(TEXT("重さは 1 になる"), Units->GetUnitPoisonLevel(WalkerId), 1);
	TestEqual(TEXT("全部治す（残りは 1 段）"), Units->CureUnitPoison(WalkerId, 100), 1);
	TestEqual(TEXT("毒が消えた"), Units->GetUnitPoisonLevel(WalkerId), 0);
	TestEqual(TEXT("毒の無い人は治せない"), Units->CureUnitPoison(WalkerId, 1), 0);
	Units->DespawnAllUnits();

	// 毒を持つ敵（重さ 3）の近接攻撃が当たると毒になる。毒を持たない敵の攻撃では毒にならない。
	FEvsUnitSpawnParams Venom = MakeTestUnit(EEvsTeam::Enemy, FVector(0.0, 0.0, 0.0), AttackIndex);
	Venom.SpeedCm = 0.f;
	Venom.HitPoisonLevel = 3;
	Units->SpawnUnit(Venom);
	FEvsUnitSpawnParams Plain = Venom;
	Plain.Location = FVector(0.0, 3000.0, 0.0);
	Plain.HitPoisonLevel = 0;
	Units->SpawnUnit(Plain);
	FEvsUnitSpawnParams Victim = MakeTestUnit(EEvsTeam::Ally, FVector(150.0, 0.0, 0.0), IdleIndex);
	Victim.SpeedCm = 0.f;
	Victim.MaxHp = 1000.f;
	const int32 BittenId = Units->SpawnUnit(Victim);
	Victim.Location = FVector(150.0, 3000.0, 0.0);
	const int32 HitId = Units->SpawnUnit(Victim);
	for (int32 Frame = 0; Frame < 60 * 3; ++Frame)
	{
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	}
	Units->GetUnitHealth(BittenId, Hp, MaxHp);
	TestTrue(TEXT("毒を持つ敵の攻撃が当たった"), Hp < MaxHp);
	TestEqual(TEXT("毒を持つ敵の攻撃で、重さ 3 の毒になる"), Units->GetUnitPoisonLevel(BittenId), 3);
	Units->GetUnitHealth(HitId, Hp, MaxHp);
	TestTrue(TEXT("毒を持たない敵の攻撃も当たった"), Hp < MaxHp);
	TestEqual(TEXT("毒を持たない敵の攻撃では毒にならない"), Units->GetUnitPoisonLevel(HitId), 0);
	Units->DespawnAllUnits();
	return true;
}

// ストップ（原作の魔法「かなしばり」。仕様書 07.09、決定記録 DEC-209）：被害の無い魔法で、当たった敵は決めた時間、
// 動けず攻撃もしない。攻撃を受けても解けない。無敵の敵には効かない。時間が過ぎると元に戻る。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMassStopSpellTest, "Evs.Mass.Sim.StopSpell", EvsMassTestFlags)
bool FEvsMassStopSpellTest::RunTest(const FString& Parameters)
{
	FEvsMassTestWorld TestWorld;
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
	const int32 CastIndex = Units->RegisterBehaviorProgram(MakeSingleAction(TEXT("test_cast_stop"), EEvsAction::CastSpell), Errors);
	const int32 AttackIndex = Units->RegisterBehaviorProgram(MakeSingleAction(TEXT("test_attack_stop"), EEvsAction::AttackNearest), Errors);
	const int32 IdleIndex = Units->RegisterBehaviorProgram(MakeSingleAction(TEXT("test_idle_stop"), EEvsAction::HoldPosition), Errors);
	if (!TestTrue(TEXT("行動プログラムを登録できる"), CastIndex != INDEX_NONE && AttackIndex != INDEX_NONE && IdleIndex != INDEX_NONE))
	{
		return false;
	}
	// 神官（被害の無いストップだけを持つ。動かない）。
	FEvsUnitSpawnParams Priest = MakeTestUnit(EEvsTeam::Ally, FVector(0.0, 0.0, 0.0), CastIndex);
	Priest.SpeedCm = 0.f;
	Priest.SpellPower = 0.f;
	Priest.SpellRadiusCm = 300.f;
	Priest.SpellRangeCm = 1500.f;
	Priest.SpellCooldownSec = 30.f;
	Priest.SpellStatus = EEvsStatusKind::Stop;
	Priest.SpellStatusSec = 5.f;
	Units->SpawnUnit(Priest);
	// 10m 先の敵は、隣の仲間（戦士）を殴る。戦士も敵を殴り返す。無敵の敵は待つだけ。
	FEvsUnitSpawnParams Brute = MakeTestUnit(EEvsTeam::Enemy, FVector(1000.0, 0.0, 0.0), AttackIndex);
	Brute.MaxHp = 1000.f;
	const int32 BruteId = Units->SpawnUnit(Brute);
	FEvsUnitSpawnParams Guard = MakeTestUnit(EEvsTeam::Enemy, FVector(1000.0, -150.0, 0.0), IdleIndex);
	const int32 GuardId = Units->SpawnUnit(Guard);
	Units->SetUnitDamageTakenScale(GuardId, 0.f);
	FEvsUnitSpawnParams Fighter = MakeTestUnit(EEvsTeam::Ally, FVector(1000.0, 120.0, 0.0), AttackIndex);
	Fighter.SpeedCm = 0.f;
	Fighter.MaxHp = 1000.f;
	Fighter.AggroCm = 200.f;	// 無敵の敵（2.7m 先）には気づかせない。仲間は、止まった敵より動ける敵を先に狙うため（DEC-379(4)）
	const int32 FighterId = Units->SpawnUnit(Fighter);

	for (int32 Frame = 0; Frame < 60 * 3 && Units->SpellCastCount == 0; ++Frame)
	{
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	}
	for (int32 Wait = 0; Wait < 60 * 2 && Units->Projectiles.Num() > 0; ++Wait)
	{
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	}
	TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	TestEqual(TEXT("神官はストップを 1 回唱えた（威力 0 でも唱えられる）"), Units->SpellCastCount, 1);
	float Remaining = 0.f;
	TestTrue(TEXT("当たった敵はストップにかかる"), Units->GetUnitStatus(BruteId, EEvsStatusKind::Stop, Remaining));
	TestEqual(TEXT("ストップの間、歩く速さは 0"), Units->GetUnitSpeedScale(BruteId), 0.f);
	TestFalse(TEXT("無敵の敵はストップにかからない"), Units->GetUnitStatus(GuardId, EEvsStatusKind::Stop, Remaining));
	float Hp = 0.f;
	float MaxHp = 0.f;
	Units->GetUnitHealth(BruteId, Hp, MaxHp);
	const float BruteHpAtStop = Hp;
	Units->GetUnitHealth(FighterId, Hp, MaxHp);
	const float FighterHpAtStop = Hp;
	FVector StopAt = FVector::ZeroVector;
	Units->GetUnitLocation(BruteId, StopAt);

	// 3 秒たっても、止まった敵は動かず、殴らない。殴られても解けない。
	for (int32 Frame = 0; Frame < 60 * 3; ++Frame)
	{
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	}
	FVector Now = FVector::ZeroVector;
	Units->GetUnitLocation(BruteId, Now);
	TestTrue(FString::Printf(TEXT("止まった敵は動かない（%.0fcm）"), FVector::Dist2D(Now, StopAt)), FVector::Dist2D(Now, StopAt) < 30.0);
	Units->GetUnitHealth(FighterId, Hp, MaxHp);
	TestEqual(TEXT("止まった敵は殴らない（戦士の体力が減らない）"), Hp, FighterHpAtStop);
	Units->GetUnitHealth(BruteId, Hp, MaxHp);
	TestTrue(FString::Printf(TEXT("止まった敵は殴られる（%.0f → %.0f）"), BruteHpAtStop, Hp), Hp < BruteHpAtStop);
	TestTrue(TEXT("殴られてもストップは解けない"), Units->GetUnitStatus(BruteId, EEvsStatusKind::Stop, Remaining));

	// 5 秒が過ぎると解け、また殴り始める。
	for (int32 Frame = 0; Frame < 60 * 3; ++Frame)
	{
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	}
	TestFalse(TEXT("時間が過ぎるとストップは解ける"), Units->GetUnitStatus(BruteId, EEvsStatusKind::Stop, Remaining));
	TestEqual(TEXT("解けると歩く速さが戻る"), Units->GetUnitSpeedScale(BruteId), 1.f);
	Units->GetUnitHealth(FighterId, Hp, MaxHp);
	TestTrue(TEXT("解けると、また殴る（戦士の体力が減る）"), Hp < FighterHpAtStop);
	Units->DespawnAllUnits();
	return true;
}

// すでに止まっている敵への、ストップの重ねがけ（仕様書 07.09）：範囲の敵がすでに全員止まっていれば唱えず、解けたら唱える。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMassStopAlreadyStoppedTest, "Evs.Mass.Sim.StopAlreadyStopped", EvsMassTestFlags)
bool FEvsMassStopAlreadyStoppedTest::RunTest(const FString& Parameters)
{
	FEvsMassTestWorld TestWorld;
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
	const int32 CastIndex = Units->RegisterBehaviorProgram(MakeSingleAction(TEXT("test_cast_stop2"), EEvsAction::CastSpell), Errors);
	const int32 IdleIndex = Units->RegisterBehaviorProgram(MakeSingleAction(TEXT("test_idle_stop2"), EEvsAction::HoldPosition), Errors);
	if (!TestTrue(TEXT("行動プログラムを登録できる"), CastIndex != INDEX_NONE && IdleIndex != INDEX_NONE))
	{
		return false;
	}
	auto MakeStopCaster = [&](const FVector& At)
	{
		FEvsUnitSpawnParams Priest = MakeTestUnit(EEvsTeam::Ally, At, CastIndex);
		Priest.SpeedCm = 0.f;
		Priest.MaxHp = 100000.f;
		Priest.SpellPower = 0.f;
		Priest.SpellRadiusCm = 300.f;
		Priest.SpellRangeCm = 1500.f;
		Priest.SpellCooldownSec = 30.f;
		Priest.SpellStatus = EEvsStatusKind::Stop;
		Priest.SpellStatusSec = 5.f;
		return Priest;
	};
	// 動かない敵（動かないので、止まったかどうかは状態だけで見る）。
	FEvsUnitSpawnParams Brute = MakeTestUnit(EEvsTeam::Enemy, FVector(1000.0, 0.0, 0.0), IdleIndex);
	Brute.MaxHp = 100000.f;
	const int32 BruteId = Units->SpawnUnit(Brute);
	Units->SpawnUnit(MakeStopCaster(FVector(0.0, 0.0, 0.0)));

	for (int32 Frame = 0; Frame < 60 * 3 && Units->SpellCastCount == 0; ++Frame)
	{
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	}
	for (int32 Wait = 0; Wait < 60 * 2 && Units->Projectiles.Num() > 0; ++Wait)
	{
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	}
	TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	float Remaining = 0.f;
	TestEqual(TEXT("1 人目がストップを 1 回唱えた"), Units->SpellCastCount, 1);
	TestTrue(TEXT("敵が止まった"), Units->GetUnitStatus(BruteId, EEvsStatusKind::Stop, Remaining));

	// 2 人目（まだ唱えていない）が来ても、敵は全員止まっているので、唱えない。
	Units->SpawnUnit(MakeStopCaster(FVector(0.0, 100.0, 0.0)));
	for (int32 Frame = 0; Frame < 60 * 2; ++Frame)
	{
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	}
	TestTrue(TEXT("まだ止まっている"), Units->GetUnitStatus(BruteId, EEvsStatusKind::Stop, Remaining));
	TestEqual(TEXT("すでに全員止まっている間は、2 人目は唱えない"), Units->SpellCastCount, 1);

	// 解けたら、2 人目が唱える。
	for (int32 Frame = 0; Frame < 60 * 6 && Units->SpellCastCount < 2; ++Frame)
	{
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	}
	TestEqual(TEXT("ストップが解けたら、2 人目が唱える"), Units->SpellCastCount, 2);
	Units->DespawnAllUnits();
	return true;
}

// 頭上の状態の印（決定記録 DEC-226）：毒は紫、ストップは灰、攻撃が上がるは赤。治る・時間が過ぎると消える。
// 印の数は、状態にかかっている人の数と合う。複数の状態があれば優先の 1 つだけ（ストップ > 毒 > 攻撃が上がる）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMassStatusMarkTest, "Evs.Mass.Sim.StatusMark", EvsMassTestFlags)
bool FEvsMassStatusMarkTest::RunTest(const FString& Parameters)
{
	// 純粋な関数：状態から、印の種類と色を決める。
	{
		FEvsStatusFragment None;
		TestEqual(TEXT("状態が無ければ印は無い"), EvsStatusMark::Pick(None), EEvsStatusKind::None);
		FEvsStatusFragment Poison;
		Poison.Effects[0].Kind = EEvsStatusKind::Poison;
		Poison.Effects[0].RemainingSec = EvsPoison::PersistentSec;
		TestEqual(TEXT("毒の印"), EvsStatusMark::Pick(Poison), EEvsStatusKind::Poison);
		FEvsStatusFragment Buff;
		Buff.Effects[0].Kind = EEvsStatusKind::AttackUp;
		Buff.Effects[0].RemainingSec = 5.f;
		TestEqual(TEXT("攻撃が上がるの印"), EvsStatusMark::Pick(Buff), EEvsStatusKind::AttackUp);
		Buff.Effects[1] = Poison.Effects[0];
		TestEqual(TEXT("毒と攻撃が上がるなら、毒を出す"), EvsStatusMark::Pick(Buff), EEvsStatusKind::Poison);
		Buff.Effects[2].Kind = EEvsStatusKind::Stop;
		Buff.Effects[2].RemainingSec = 3.f;
		TestEqual(TEXT("ストップがあれば、ストップを出す"), EvsStatusMark::Pick(Buff), EEvsStatusKind::Stop);
		TestEqual(TEXT("名前は優先の順につなぐ"), EvsStatusMark::Names(Buff), FString(TEXT("ストップ・どく・こうげきアップ")));
		Buff.Effects[2].RemainingSec = 0.f;
		TestEqual(TEXT("残り時間が尽きた状態は数えない"), EvsStatusMark::Pick(Buff), EEvsStatusKind::Poison);
		TestTrue(TEXT("毒は紫（青が赤・緑より強い）"), EvsStatusMark::ColorOf(EEvsStatusKind::Poison).B > EvsStatusMark::ColorOf(EEvsStatusKind::Poison).R);
		const FLinearColor Gray = EvsStatusMark::ColorOf(EEvsStatusKind::Stop);
		TestTrue(TEXT("ストップは灰（赤・緑・青がほぼ同じ）"), FMath::Abs(Gray.R - Gray.G) < 0.1f && FMath::Abs(Gray.G - Gray.B) < 0.1f);
		const FLinearColor Red = EvsStatusMark::ColorOf(EEvsStatusKind::AttackUp);
		TestTrue(TEXT("攻撃が上がるは赤"), Red.R > 0.8f && Red.G < 0.3f && Red.B < 0.3f);
	}

	FEvsMassTestWorld TestWorld;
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
	const int32 IdleIndex = Units->RegisterBehaviorProgram(MakeSingleAction(TEXT("test_idle_mark"), EEvsAction::HoldPosition), Errors);
	if (!TestTrue(TEXT("行動プログラムを登録できる"), IdleIndex != INDEX_NONE))
	{
		return false;
	}
	// 離れた 4 人（味方 2・敵 2）。誰も動かない。
	TArray<int32> Ids;
	for (int32 I = 0; I < 4; ++I)
	{
		FEvsUnitSpawnParams Params = MakeTestUnit(I < 2 ? EEvsTeam::Ally : EEvsTeam::Enemy, FVector(I * 20000.0, 0.0, 0.0), IdleIndex);
		Params.SpeedCm = 0.f;
		Params.MaxHp = 1000.f;
		Ids.Add(Units->SpawnUnit(Params));
	}
	TArray<FEvsStatusMark> Marks;
	TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	Units->CollectStatusMarks(Marks);
	TestEqual(TEXT("状態が無ければ、印は 0 個"), Marks.Num(), 0);

	// 毒・ストップ・攻撃が上がる・毒とストップの両方。
	Units->AddUnitStatus(Ids[0], EEvsStatusKind::Poison, 1.f, 1.f);
	Units->AddUnitStatus(Ids[1], EEvsStatusKind::Stop, 2.f, 0.f);
	Units->AddUnitStatus(Ids[2], EEvsStatusKind::AttackUp, 30.f, 0.3f);
	TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	Units->CollectStatusMarks(Marks);
	TestEqual(TEXT("状態にかかっている 3 人に印が 3 個"), Marks.Num(), 3);
	int32 Poisons = 0, Stops = 0, Buffs = 0;
	for (const FEvsStatusMark& Mark : Marks)
	{
		Poisons += Mark.Kind == EEvsStatusKind::Poison;
		Stops += Mark.Kind == EEvsStatusKind::Stop;
		Buffs += Mark.Kind == EEvsStatusKind::AttackUp;
		TestTrue(TEXT("印は頭より上（足元から 180cm より高い）"), Mark.Location.Z > EvsStatusMark::DefaultHeightCm);
	}
	TestTrue(TEXT("毒・ストップ・攻撃が上がるが 1 個ずつ"), Poisons == 1 && Stops == 1 && Buffs == 1);
	TestEqual(TEXT("画面に出す名前（毒。重さ 1 はドヌイ）"), Units->GetUnitStatusText(Ids[0]), FString(TEXT("どく（ドヌイ）")));
	TestEqual(TEXT("画面に出す名前（ストップ）"), Units->GetUnitStatusText(Ids[1]), FString(TEXT("ストップ")));
	TestEqual(TEXT("状態の無い人の名前は空"), Units->GetUnitStatusText(Ids[3]), FString());
	Units->AddUnitStatus(Ids[0], EEvsStatusKind::Stop, 2.f, 0.f);
	Units->CollectStatusMarks(Marks);
	TestEqual(TEXT("1 人に毒とストップがあっても、印は 1 人に 1 個"), Marks.Num(), 3);

	// 見た目の部品に渡った数（画面なしでも作れる場合だけ調べる）。
	const AEvsUnitVisualizer* Visualizer = nullptr;
	for (TActorIterator<AEvsUnitVisualizer> It(TestWorld.Wrapper.GetTestWorld()); It; ++It)
	{
		Visualizer = *It;
	}
	TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	if (Visualizer && UEvsUnitSubsystem::ShouldShowVisuals())
	{
		TestEqual(TEXT("見た目の部品の印の数が、状態の人数と合う"), Visualizer->GetStatusMarkInstanceCount(), 3);
	}

	// ストップは 2 秒で消える。毒は治すと消える。攻撃が上がるは残る。
	for (int32 Frame = 0; Frame < 60 * 3; ++Frame)
	{
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	}
	Units->CollectStatusMarks(Marks);
	TestEqual(TEXT("ストップが切れても、毒のある人と攻撃が上がる人に印が残る（2 個）"), Marks.Num(), 2);
	TestEqual(TEXT("毒の人は、毒の名前が残る"), Units->GetUnitStatusText(Ids[0]), FString(TEXT("どく（ドヌイ）")));
	Units->CureUnitPoison(Ids[0], 100);
	Units->CollectStatusMarks(Marks);
	TestEqual(TEXT("毒を治すと、その人の印は消える（1 個）"), Marks.Num(), 1);
	TestTrue(TEXT("残る印は攻撃が上がる（赤）"), Marks.Num() == 1 && Marks[0].Kind == EEvsStatusKind::AttackUp);

	// 人物がいなくなれば印も無い。
	Units->DespawnAllUnits();
	Units->CollectStatusMarks(Marks);
	TestEqual(TEXT("全員を片づけると、印は 0 個"), Marks.Num(), 0);
	return true;
}

// 毒の 7 段の名前（決定記録 DEC-228）：重さ 1〜7 の名前、範囲外は空、ミニサコからどくけしで軽くなったときだけレクトコ。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMassPoisonNameTest, "Evs.Mass.Sim.PoisonName", EvsMassTestFlags)
bool FEvsMassPoisonNameTest::RunTest(const FString& Parameters)
{
	const TCHAR* Expected[] = { TEXT("ドヌイ"), TEXT("レクト"), TEXT("ミニサコ"), TEXT("ファナン"), TEXT("ソルバ"), TEXT("ランバ"), TEXT("シーサン") };
	for (int32 Level = 1; Level <= 7; ++Level)
	{
		TestEqual(FString::Printf(TEXT("重さ %d の名前"), Level), FString(EvsPoison::NameOf(Level)), FString(Expected[Level - 1]));
	}
	TestTrue(TEXT("範囲外（0・8・負）は空"), FCString::Strlen(EvsPoison::NameOf(0)) == 0 && FCString::Strlen(EvsPoison::NameOf(8)) == 0 && FCString::Strlen(EvsPoison::NameOf(-1)) == 0);
	TestEqual(TEXT("印があっても、重さ 2 以外は普通の名前"), EvsPoison::DisplayName(3, true), FString(TEXT("ミニサコ")));
	TestEqual(TEXT("重さ 2 で印が無ければレクト"), EvsPoison::DisplayName(2, false), FString(TEXT("レクト")));
	TestEqual(TEXT("重さ 2 で印があればレクトコ"), EvsPoison::DisplayName(2, true), FString(TEXT("レクトコ")));

	// どくけしで 3 から 2 になったときだけレクトコ。4 から 3、2 から 1 では付かない。ほかの理由で変わったら外れる。
	FEvsStatusFragment Status;
	Status.Effects[0].Kind = EEvsStatusKind::Poison;
	Status.Effects[0].RemainingSec = EvsPoison::PersistentSec;
	Status.Effects[0].Magnitude = 3.f;
	EvsPoison::CureByAntidote(Status, 1);
	TestTrue(TEXT("ミニサコから 1 段軽くなるとレクトコ"), EvsPoison::Level(Status) == 2 && EvsPoison::DisplayName(EvsPoison::Level(Status), Status.bPoisonEasedFromThree) == TEXT("レクトコ"));
	TestEqual(TEXT("状態の名前も、どく（レクトコ）"), EvsStatusMark::NamesWithPoisonName(Status), FString(TEXT("どく（レクトコ）")));
	EvsPoison::CureByAntidote(Status, 1);
	TestTrue(TEXT("もう 1 段軽くなればドヌイ（印は外れる）"), EvsPoison::Level(Status) == 1 && !Status.bPoisonEasedFromThree && EvsStatusMark::NamesWithPoisonName(Status) == TEXT("どく（ドヌイ）"));
	Status.Effects[0].Magnitude = 4.f;
	Status.bPoisonEasedFromThree = false;
	EvsPoison::CureByAntidote(Status, 1);
	TestEqual(TEXT("ファナンから軽くなったらミニサコ"), EvsStatusMark::NamesWithPoisonName(Status), FString(TEXT("どく（ミニサコ）")));
	Status.Effects[0].Magnitude = 3.f;
	EvsPoison::CureByAntidote(Status, 2);
	TestTrue(TEXT("ミニサコから 2 段軽くなればドヌイで、レクトコではない"), EvsPoison::Level(Status) == 1 && !Status.bPoisonEasedFromThree);
	return true;
}

// 速さで攻撃が外れる（原作。仕様書 07.06、決定記録 DEC-213）：受ける人が速いと近接・矢・体当たりが外れることがあり、
// よけている間を知らせる。遅い人・同じ速さの人は外れない。魔法と毒は外れない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMassEvadeTest, "Evs.Mass.Sim.Evade", EvsMassTestFlags)
bool FEvsMassEvadeTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("速さ 55 の人は、速さ 0 の攻撃を 13.75% 外す"), FMath::IsNearlyEqual(EvsCombat::EvadeChance(55.f, 0.f), 0.1375f));
	TestEqual(TEXT("攻撃する人のほうが速ければ外れない"), EvsCombat::EvadeChance(0.f, 55.f), 0.f);
	TestEqual(TEXT("同じ速さなら外れない"), EvsCombat::EvadeChance(60.f, 60.f), 0.f);
	TestEqual(TEXT("外れる確率は 35% まで"), EvsCombat::EvadeChance(1000.f, 0.f), EvsCombat::MaxEvadeChance);

	FEvsMassTestWorld TestWorld;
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
	const int32 AttackIndex = Units->RegisterBehaviorProgram(MakeSingleAction(TEXT("test_attack_evade"), EEvsAction::AttackNearest), Errors);
	const int32 IdleIndex = Units->RegisterBehaviorProgram(MakeSingleAction(TEXT("test_idle_evade"), EEvsAction::HoldPosition), Errors);
	const int32 CastIndex = Units->RegisterBehaviorProgram(MakeSingleAction(TEXT("test_cast_evade"), EEvsAction::CastSpell), Errors);
	if (!TestTrue(TEXT("行動プログラムを登録できる"), AttackIndex != INDEX_NONE && IdleIndex != INDEX_NONE && CastIndex != INDEX_NONE))
	{
		return false;
	}
	auto Make = [&](EEvsTeam Team, const FVector& At, int32 Behavior, float Agility)
	{
		FEvsUnitSpawnParams P = MakeTestUnit(Team, At, Behavior);
		P.SpeedCm = 0.f;
		P.MaxHp = 100000.f;
		P.IntervalSec = 0.2f;
		P.Agility = Agility;
		return Units->SpawnUnit(P);
	};
	// 速い人（速さ 1000 → 35%）と、遅い人（速さ 0 → 0%）を、それぞれ速さ 0 の敵に殴らせる。
	Make(EEvsTeam::Enemy, FVector(0.0, 0.0, 0.0), AttackIndex, 0.f);
	const int32 Fast = Make(EEvsTeam::Ally, FVector(150.0, 0.0, 0.0), IdleIndex, 1000.f);
	Make(EEvsTeam::Enemy, FVector(0.0, 3000.0, 0.0), AttackIndex, 0.f);
	const int32 Slow = Make(EEvsTeam::Ally, FVector(150.0, 3000.0, 0.0), IdleIndex, 0.f);
	TestEqual(TEXT("速さを読める"), Units->GetUnitAgility(Fast), 1000.f);
	bool bSawDodging = false;
	for (int32 Frame = 0; Frame < 60 * 20; ++Frame)
	{
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
		bSawDodging |= Units->IsUnitDodging(Fast);
		TestFalse(TEXT("遅い人はよけない"), Units->IsUnitDodging(Slow));
	}
	float Hp = 0.f, MaxHp = 0.f;
	Units->GetUnitHealth(Fast, Hp, MaxHp);
	const float FastTaken = MaxHp - Hp;
	Units->GetUnitHealth(Slow, Hp, MaxHp);
	const float SlowTaken = MaxHp - Hp;
	// 0.2 秒ごとに 20 秒で約 100 回。速い人は 35% ほどをよける。
	TestTrue(FString::Printf(TEXT("速い人は 100 回ほどのうち 15〜55 回よける（%d 回）"), Units->DodgeCount), Units->DodgeCount >= 15 && Units->DodgeCount <= 55);
	TestTrue(TEXT("よけている間を知らせる"), bSawDodging);
	TestTrue(FString::Printf(TEXT("速い人の受けた被害は、遅い人より少ない（%.0f < %.0f）"), FastTaken, SlowTaken), FastTaken > 0.f && FastTaken < SlowTaken);
	Units->DespawnAllUnits();

	// 魔法は速さで外れない。
	const int32 DodgesBeforeSpell = Units->DodgeCount;
	FEvsUnitSpawnParams Caster = MakeTestUnit(EEvsTeam::Enemy, FVector(0.0, 0.0, 0.0), CastIndex);
	Caster.SpeedCm = 0.f;
	Caster.SpellPower = 1.f;
	Caster.SpellRadiusCm = 200.f;
	Caster.SpellRangeCm = 1500.f;
	Caster.SpellCooldownSec = 0.5f;
	Units->SpawnUnit(Caster);
	const int32 Target = Make(EEvsTeam::Ally, FVector(1000.0, 0.0, 0.0), IdleIndex, 1000.f);
	for (int32 Frame = 0; Frame < 60 * 5; ++Frame)
	{
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	}
	Units->GetUnitHealth(Target, Hp, MaxHp);
	TestTrue(FString::Printf(TEXT("魔法が何度も当たった（%d 回唱え、被害 %.0f）"), Units->SpellCastCount, MaxHp - Hp), Units->SpellCastCount >= 5 && MaxHp - Hp > 0.f);
	TestEqual(TEXT("魔法は速さで外れない"), Units->DodgeCount, DodgesBeforeSpell);
	Units->DespawnAllUnits();

	// 主人公の体当たり（範囲の攻撃）は、速い相手に外れることがある。
	const int32 Bumper = Make(EEvsTeam::Ally, FVector(0.0, 0.0, 0.0), IdleIndex, 0.f);
	const int32 Quick = Make(EEvsTeam::Enemy, FVector(100.0, 0.0, 0.0), IdleIndex, 1000.f);
	TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	const int32 DodgesBeforeBump = Units->DodgeCount;
	for (int32 Frame = 0; Frame < 100; ++Frame)
	{
		Units->QueueAreaAttack(FVector(100.0, 0.0, 0.0), 80.f, EEvsTeam::Ally, 10.f, Bumper);
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	}
	const int32 BumpDodges = Units->DodgeCount - DodgesBeforeBump;
	TestTrue(FString::Printf(TEXT("体当たり 100 回のうち 15〜55 回は外れる（%d 回）"), BumpDodges), BumpDodges >= 15 && BumpDodges <= 55);
	Units->GetUnitHealth(Quick, Hp, MaxHp);
	TestTrue(TEXT("外れなかった体当たりは当たる"), Hp < MaxHp);
	Units->DespawnAllUnits();
	return true;
}

// デスゲイズの即死（説明書の伝承 0 章の (2)）：目が光って 2 秒後に、その時の正面 10m の相手が即死する。
// 前ぶれの間に正面から外れれば当たらない。防ぐ確率 = 速さ ÷ 400（上限 0.6）。無敵の相手には効かない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMassDeathGazeTest, "Evs.Mass.Sim.DeathGaze", EvsMassTestFlags)
bool FEvsMassDeathGazeTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("速さ 0 は防げない"), EvsCombat::Gaze::ResistChance(0.f), 0.f);
	TestTrue(TEXT("速さ 100 は 25% 防ぐ"), FMath::IsNearlyEqual(EvsCombat::Gaze::ResistChance(100.f), 0.25f));
	TestTrue(TEXT("速さ 240 は 60% 防ぐ"), FMath::IsNearlyEqual(EvsCombat::Gaze::ResistChance(240.f), 0.6f));
	TestTrue(TEXT("防ぐ確率は 60% まで"), FMath::IsNearlyEqual(EvsCombat::Gaze::ResistChance(1000.f), 0.6f));

	FEvsMassTestWorld TestWorld;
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
	const int32 IdleIndex = Units->RegisterBehaviorProgram(MakeSingleAction(TEXT("test_idle_gaze"), EEvsAction::HoldPosition), Errors);
	if (!TestTrue(TEXT("行動プログラムを登録できる"), IdleIndex != INDEX_NONE))
	{
		return false;
	}

	struct FOutcome
	{
		bool bCharged = false;		// 目が光った
		bool bAliveMidway = false;	// 光って 1 秒後は生きている
		bool bAliveAtEnd = false;	// 光って 2 秒余り後に生きている
		int32 GazerId = 0;
		bool bMarkSeen = false;		// 前ぶれの間、頭上に白い印が出た
		bool bMarkGone = false;		// 撃ったあと、印が消えた
	};
	// 目の持ち主（原点）と、正面（+X）に Victim を置き、前ぶれの間に VictimAfter へ動かす（動かさないなら同じ位置）。
	auto Run = [&](const FVector& VictimAt, const FVector& VictimAfter, float Agility, float Roll, bool bInvulnerable)
	{
		Units->DespawnAllUnits();
		Units->GazeRollOverride = Roll;
		Units->GazeStartCount = 0;
		Units->GazeKillCount = 0;
		Units->GazeResistCount = 0;
		FOutcome Out;
		FEvsUnitSpawnParams Eye = MakeTestUnit(EEvsTeam::Enemy, FVector::ZeroVector, IdleIndex);
		Eye.SpeedCm = 0.f;
		Eye.bDeathGaze = true;
		Out.GazerId = Units->SpawnUnit(Eye);
		FEvsUnitSpawnParams V = MakeTestUnit(EEvsTeam::Ally, VictimAt, IdleIndex);
		V.SpeedCm = 0.f;
		V.MaxHp = 100000.f;
		V.Agility = Agility;
		const int32 VictimId = Units->SpawnUnit(V);
		if (bInvulnerable)
		{
			Units->SetUnitDamageTakenScale(VictimId, 0.f);
		}
		for (int32 Frame = 0; Frame < 60 && !Units->IsUnitGazeCharging(Out.GazerId); ++Frame)
		{
			TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
		}
		Out.bCharged = Units->IsUnitGazeCharging(Out.GazerId);
		TArray<FEvsStatusMark> Marks;
		Units->CollectStatusMarks(Marks);
		Out.bMarkSeen = Marks.ContainsByPredicate([](const FEvsStatusMark& M) { return M.Kind == EEvsStatusKind::DeathGaze; });
		Units->SetUnitLocation(VictimId, VictimAfter);
		auto IsAlive = [&]()
		{
			float Hp = 0.f, MaxHp = 0.f;
			return Units->GetUnitHealth(VictimId, Hp, MaxHp) && Hp > 0.f;
		};
		for (int32 Frame = 0; Frame < 60; ++Frame)
		{
			TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
		}
		Out.bAliveMidway = IsAlive();
		for (int32 Frame = 0; Frame < 70; ++Frame)
		{
			TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
		}
		Out.bAliveAtEnd = IsAlive();
		Units->CollectStatusMarks(Marks);
		Out.bMarkGone = !Marks.ContainsByPredicate([](const FEvsStatusMark& M) { return M.Kind == EEvsStatusKind::DeathGaze; });
		return Out;
	};

	// 正面 5m の相手：目が光り、1 秒後はまだ生きていて、2 秒余り後に即死する。
	const FVector Front(500.0, 0.0, 0.0);
	FOutcome Hit = Run(Front, Front, 0.f, -1.f, false);
	TestTrue(TEXT("正面 10m 以内に相手がいると、目が光る"), Hit.bCharged);
	TestTrue(TEXT("目が光っている間、頭上に白い印が出る"), Hit.bMarkSeen);
	TestTrue(TEXT("前ぶれの 1 秒後は、まだ生きている"), Hit.bAliveMidway);
	TestFalse(TEXT("前ぶれから 2 秒余り後に、正面の相手が倒れる"), Hit.bAliveAtEnd);
	TestEqual(TEXT("即死が 1 回"), Units->GazeKillCount, 1);
	TestTrue(TEXT("撃ったあとは、印が消える"), Hit.bMarkGone);

	// 前ぶれの間に横へ動いた相手は、当たらない。
	FOutcome Dodged = Run(Front, FVector(0.0, 900.0, 0.0), 0.f, -1.f, false);
	TestTrue(TEXT("横へ動く前に、目が光った"), Dodged.bCharged);
	TestTrue(TEXT("前ぶれの間に正面から外れた相手は、倒れない"), Dodged.bAliveAtEnd);
	TestEqual(TEXT("外れたので、即死は 0 回"), Units->GazeKillCount, 0);

	// 正面でも 10m より遠い相手には、目が光らない。
	FOutcome Far = Run(FVector(1200.0, 0.0, 0.0), FVector(1200.0, 0.0, 0.0), 0.f, -1.f, false);
	TestFalse(TEXT("10m より遠い相手には、目が光らない"), Far.bCharged);
	TestEqual(TEXT("遠い相手には前ぶれが起きない"), Units->GazeStartCount, 0);
	TestTrue(TEXT("遠い相手は倒れない"), Far.bAliveAtEnd);

	// 速さ 240（防ぐ確率 0.6）：乱数 0.5 は防ぎ、乱数 0.7 は防げない。
	FOutcome Resisted = Run(Front, Front, 240.f, 0.5f, false);
	TestTrue(TEXT("速さ 240 で乱数 0.5 なら、防ぐ（倒れない）"), Resisted.bAliveAtEnd);
	TestEqual(TEXT("防いだ数が 1"), Units->GazeResistCount, 1);
	TestEqual(TEXT("防いだので、即死は 0 回"), Units->GazeKillCount, 0);
	FOutcome NotResisted = Run(Front, Front, 240.f, 0.7f, false);
	TestFalse(TEXT("速さ 240 でも乱数 0.7 なら防げず、倒れる"), NotResisted.bAliveAtEnd);

	// 無敵（受ける被害の倍率 0）の相手には効かない。
	FOutcome Invulnerable = Run(Front, Front, 0.f, -1.f, true);
	TestTrue(TEXT("無敵の相手にも、目は光る"), Invulnerable.bCharged);
	TestTrue(TEXT("無敵の相手は、倒れない"), Invulnerable.bAliveAtEnd);
	TestEqual(TEXT("無敵の相手には、即死を試さない扱い（即死 0・防いだ 0）"), Units->GazeKillCount + Units->GazeResistCount, 0);

	Units->GazeRollOverride = -1.f;
	Units->DespawnAllUnits();
	return true;
}

// 複数の魔法（DEC-213）：ブロックで選んだ魔法を唱え、選ばなければ自動（固まった敵には範囲の広い魔法、
// そうでなければ威力の強い魔法。MP が足りて待ち時間の明けたものを先に。ストップは自動では選ばない）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMassSpellChoiceTest, "Evs.Mass.Sim.SpellChoice", EvsMassTestFlags)
bool FEvsMassSpellChoiceTest::RunTest(const FString& Parameters)
{
	FEvsSpellFragment S;
	auto Slot = [](const TCHAR* Id, float Power, float RadiusCm, float MpCost, EEvsStatusKind Status = EEvsStatusKind::None)
	{
		FEvsSpellSlot Out;
		Out.Id = Id;
		Out.Power = Power;
		Out.RadiusCm = RadiusCm;
		Out.MpCost = MpCost;
		Out.Status = Status;
		Out.StatusSec = Status != EEvsStatusKind::None ? 5.f : 0.f;
		return Out;
	};
	S.Slots[0] = Slot(TEXT("flare"), 1.6f, 100.f, 8.f);
	S.Slots[1] = Slot(TEXT("meta_flare"), 1.2f, 600.f, 30.f);
	S.Slots[2] = Slot(TEXT("stop"), 0.f, 300.f, 6.f, EEvsStatusKind::Stop);
	S.SlotCount = 3;
	S.MaxMp = 100.f;
	S.Mp = 100.f;
	TestEqual(TEXT("敵が少なければ、威力の強い単発（フレア）"), EvsSpell::ChooseSlot(S, NAME_None, 1, 0.0), 0);
	TestEqual(TEXT("敵が 3 人以上固まっていれば、範囲の広い魔法（メタフレア）"), EvsSpell::ChooseSlot(S, NAME_None, 3, 0.0), 1);
	TestEqual(TEXT("ブロックで選んだ魔法（ストップ）"), EvsSpell::ChooseSlot(S, TEXT("stop"), 5, 0.0), 2);
	TestEqual(TEXT("持っていない魔法を選ぶと、唱えない"), EvsSpell::ChooseSlot(S, TEXT("zan"), 1, 0.0), INDEX_NONE);
	S.Mp = 10.f;
	TestEqual(TEXT("MP が足りなければ、足りる魔法（フレア）"), EvsSpell::ChooseSlot(S, NAME_None, 3, 0.0), 0);
	S.Mp = 100.f;
	S.Slots[0].NextTime = 10.0;
	TestEqual(TEXT("強い魔法が待ち時間なら、明けている魔法を先に"), EvsSpell::ChooseSlot(S, NAME_None, 1, 1.0), 1);
	S.Mp = 0.f;
	TestEqual(TEXT("どれも MP が足りなければ、唱えない"), EvsSpell::ChooseSlot(S, NAME_None, 1, 0.0), INDEX_NONE);
	FEvsSpellFragment StopOnly;
	StopOnly.Slots[0] = Slot(TEXT("stop"), 0.f, 300.f, 6.f, EEvsStatusKind::Stop);
	StopOnly.SlotCount = 1;
	TestEqual(TEXT("被害を出す魔法を持たない人は、最初の魔法"), EvsSpell::ChooseSlot(StopOnly, NAME_None, 1, 0.0), 0);
	EvsSpell::Activate(S, 1);
	TestTrue(TEXT("選んだ魔法の値が写る"), S.ActiveSlot == 1 && S.Power == 1.2f && S.RadiusCm == 600.f && S.MpCost == 30.f);
	EvsSpell::Activate(S, INDEX_NONE);
	TestTrue(TEXT("選ばなければ唱えない"), !EvsSpell::HasSpell(S.Power, S.Status));

	// ワールドで：神官（フレアとストップ）に、ブロックでストップを選ばせると、ストップを唱える（被害は出ない）。
	FEvsMassTestWorld TestWorld;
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
	FEvsBehaviorProgram StopProgram = MakeSingleAction(TEXT("test_cast_stop_choice"), EEvsAction::CastSpell);
	StopProgram.Blocks[0].Spell = TEXT("stop");
	TArray<FString> Errors;
	const int32 StopIndex = Units->RegisterBehaviorProgram(StopProgram, Errors);
	const int32 IdleIndex = Units->RegisterBehaviorProgram(MakeSingleAction(TEXT("test_idle_choice"), EEvsAction::HoldPosition), Errors);
	if (!TestTrue(TEXT("行動プログラムを登録できる"), StopIndex != INDEX_NONE && IdleIndex != INDEX_NONE))
	{
		return false;
	}
	FEvsUnitSpawnParams Priest = MakeTestUnit(EEvsTeam::Ally, FVector(0.0, 0.0, 0.0), StopIndex);
	Priest.SpeedCm = 0.f;
	Priest.MaxMp = 100.f;
	FEvsSpellSlot Flare = Slot(TEXT("flare"), 1.6f, 100.f, 8.f);
	Flare.RangeCm = 1500.f;
	Flare.CooldownSec = 3.f;
	FEvsSpellSlot Stop = Slot(TEXT("stop"), 0.f, 300.f, 6.f, EEvsStatusKind::Stop);
	Stop.RangeCm = 1500.f;
	Stop.CooldownSec = 30.f;
	Priest.Spells = { Flare, Stop };
	const int32 PriestId = Units->SpawnUnit(Priest);
	FEvsUnitSpawnParams Foe = MakeTestUnit(EEvsTeam::Enemy, FVector(1000.0, 0.0, 0.0), IdleIndex);
	Foe.MaxHp = 1000.f;
	const int32 FoeId = Units->SpawnUnit(Foe);
	for (int32 Frame = 0; Frame < 60 * 3 && Units->SpellCastCount == 0; ++Frame)
	{
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	}
	for (int32 Wait = 0; Wait < 60 * 2 && Units->Projectiles.Num() > 0; ++Wait)
	{
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	}
	TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	float Remaining = 0.f, Hp = 0.f, MaxHp = 0.f, Mp = 0.f, MaxMp = 0.f;
	TestTrue(TEXT("選んだストップを唱えて、敵が止まる"), Units->GetUnitStatus(FoeId, EEvsStatusKind::Stop, Remaining));
	TestTrue(TEXT("フレアは唱えていない（被害が無い）"), Units->GetUnitHealth(FoeId, Hp, MaxHp) && Hp == MaxHp);
	TestTrue(FString::Printf(TEXT("ストップの MP（6）だけ減る（%.0f）"), Mp), Units->GetUnitMp(PriestId, Mp, MaxMp) && Mp == 94.f);
	Units->DespawnAllUnits();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMassSmallBattleTest, "Evs.Mass.Sim.SmallBattle", EvsMassTestFlags)
bool FEvsMassSmallBattleTest::RunTest(const FString& Parameters)
{
	FEvsMassTestWorld TestWorld;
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
	const int32 Program = Units->RegisterBehaviorProgram(MakeAttackOrFollow(TEXT("test_attack"), 200.f), Errors);
	TestTrue(TEXT("行動プログラムを登録できる"), Program != INDEX_NONE);

	int32 Deaths = 0;
	Units->OnUnitDied.AddLambda([&Deaths](const FEvsUnitDeath&) { ++Deaths; });

	SpawnLine(*Units, EEvsTeam::Ally, 10, -1000.0, Program, 100.f, 20.f);
	SpawnLine(*Units, EEvsTeam::Enemy, 10, 1000.0, Program, 60.f, 10.f);
	TestEqual(TEXT("味方の人数"), Units->GetAliveCount(EEvsTeam::Ally), 10);
	TestEqual(TEXT("敵の人数"), Units->GetAliveCount(EEvsTeam::Enemy), 10);

	FVector FirstLocation;
	Units->GetUnitLocation(1, FirstLocation);

	int32 Frames = 0;
	while (Frames < 60 * 60 && Units->GetAliveCount(EEvsTeam::Ally) > 0 && Units->GetAliveCount(EEvsTeam::Enemy) > 0)
	{
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
		++Frames;
		if (Frames == 60)
		{
			FVector Moved;
			TestTrue(TEXT("人物の処理が動いている（1秒後に位置が変わる）"), Units->GetUnitLocation(1, Moved) && !Moved.Equals(FirstLocation, 1.0));
		}
	}
	// 倒れた知らせは、フレームの終わりに配られる。最後のフレームの分を配らせる。
	TestWorld.Wrapper.TickTestWorld(1.f / 60.f);

	const int32 Alive = Units->GetAliveCount(EEvsTeam::Ally) + Units->GetAliveCount(EEvsTeam::Enemy);
	TestTrue(TEXT("60 秒以内にどちらかが全滅する"), Units->GetAliveCount(EEvsTeam::Ally) == 0 || Units->GetAliveCount(EEvsTeam::Enemy) == 0);
	TestEqual(TEXT("倒れた知らせの数が、減った人数と一致する"), Deaths, 20 - Alive);
	TestTrue(TEXT("人物の処理の時間が記録されている"), Units->Stats.Frames > 0);
	AddInfo(FString::Printf(TEXT("%d フレームで決着。残り 味方 %d・敵 %d。人物の処理 平均 %.3f ms / 最大 %.3f ms"),
		Frames, Units->GetAliveCount(EEvsTeam::Ally), Units->GetAliveCount(EEvsTeam::Enemy), Units->Stats.GetAverageMs(), Units->Stats.MaxMs));

	Units->DespawnAllUnits();
	TestEqual(TEXT("全員を破棄できる"), Units->GetAliveCount(EEvsTeam::Ally) + Units->GetAliveCount(EEvsTeam::Enemy), 0);
	return true;
}

// ---------------- 先行検証 V1：味方100・敵200 ----------------
// 仕様書/実装仕様/実装計画.md「先行検証の項目」V1、決定記録 DEC-063。
// 画面なしで、人物の処理（Processor）の時間だけを測る。fps の確認は利用者の画面で行う。

namespace
{
	struct FEvsCombatRunResult
	{
		bool bStarted = false;
		int32 Frames = 0;
		int32 AllyAlive = 0;
		int32 EnemyAlive = 0;
		int32 Deaths = 0;
		double ProcessorAvgMs = 0.0;
		double ProcessorMaxMs = 0.0;
		int32 ProcessorMaxFrame = -1;
		double SteadyMaxMs = 0.0;	// 最初の 30 フレームを除いた最大
		double WallMsPerFrame = 0.0;
		double ByProcessorMs[FEvsFrameStats::NumProcessors] = {};
		double MaxByProcessorMs[FEvsFrameStats::NumProcessors] = {};
		int32 MaxFrameByProcessor[FEvsFrameStats::NumProcessors] = {};
		FEvsPerfRecord Perf;	// 1 コマずつの列・条件・除外・集計（仕様書 20.01・19.12。EvsPerfRecord.h）
	};

	// 味方と敵を向かい合わせに並べ、どちらかが全滅するか 120 秒ぶんたつまで進める。
	FEvsCombatRunResult RunCombat(int32 AllyCount, int32 EnemyCount, bool bShowVisuals)
	{
		FEvsCombatRunResult Result;
		IConsoleVariable* ShowVisuals = IConsoleManager::Get().FindConsoleVariable(TEXT("evs.Units.ShowVisuals"));
		const int32 SavedShowVisuals = ShowVisuals ? ShowVisuals->GetInt() : 1;
		if (ShowVisuals)
		{
			ShowVisuals->Set(bShowVisuals ? 1 : 0);
		}
		{
			FEvsMassTestWorld TestWorld;
			UEvsUnitSubsystem* Units = TestWorld.Start() ? TestWorld.Units() : nullptr;
			if (Units)
			{
				Result.bStarted = true;
				TArray<FString> Errors;
				const int32 Program = Units->RegisterBehaviorProgram(MakeAttackOrFollow(TEXT("risk_attack"), 200.f), Errors);
				Units->OnUnitDied.AddLambda([&Result](const FEvsUnitDeath&) { ++Result.Deaths; });

				// 能力は「戦闘の最小試作」の指定と同じ（体力100・威力10・間隔1秒・届く距離1.5m）。
				SpawnLine(*Units, EEvsTeam::Ally, AllyCount, -3000.0, Program, 100.f, 10.f);
				SpawnLine(*Units, EEvsTeam::Enemy, EnemyCount, 3000.0, Program, 100.f, 10.f);
				Units->Stats.Reset();
				Units->Stats.bRecordSeries = true;

				// 世界を 1 コマ進めるのにかかった実時間（人物の処理の列と同じ番号で並べる。人物の処理が動いたコマだけ入れる）。
				TArray<float> WallSeries;
				const auto TickAndRecord = [&]()
				{
					const double TickStart = FPlatformTime::Seconds();
					TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
					if (Units->Stats.TotalSeries.Num() > WallSeries.Num())
					{
						WallSeries.Add(static_cast<float>((FPlatformTime::Seconds() - TickStart) * 1000.0));
					}
				};

				const double WallStart = FPlatformTime::Seconds();
				const int32 MaxFrames = 120 * 60;
				double SteadyMax = 0.0;
				double PreviousTotal = 0.0;
				while (Result.Frames < MaxFrames && Units->GetAliveCount(EEvsTeam::Ally) > 0 && Units->GetAliveCount(EEvsTeam::Enemy) > 0)
				{
					TickAndRecord();
					++Result.Frames;
					const double FrameMs = Units->Stats.TotalMs - PreviousTotal;
					PreviousTotal = Units->Stats.TotalMs;
					if (Result.Frames > 30)
					{
						SteadyMax = FMath::Max(SteadyMax, FrameMs);
					}
				}
				TickAndRecord();
				const double WallSeconds = FPlatformTime::Seconds() - WallStart;

				// 記録を作る。最初の 30 コマは立ち上がりとして集計から外す（理由つき）。長いコマの閾値は【仮】（目標の数値が決まるまで）。
				FEvsPerfCondition Condition;
				EvsPerf::FillEnvironment(Condition);
				Condition.Scene = TEXT("戦闘（向かい合って並ぶ）");
				Condition.Allies = AllyCount;
				Condition.Enemies = EnemyCount;
				Condition.bVisuals = bShowVisuals;
				Condition.Note = FString::Printf(TEXT("画面なし。人物の処理のコマごとの時間（内訳つき）と、世界を 1 コマ進めた実時間（wall。別枠）。計測の道具 1 回あたり %.6f ms。長いコマの閾値は仮の値"), EvsPerf::MeasureTimerOverheadMs());
				TArray<FEvsPerfExclusion> Exclusions;
				FEvsPerfExclusion Warmup;
				Warmup.StartFrame = 0;
				Warmup.Length = FMath::Min(30, Units->Stats.TotalSeries.Num());
				Warmup.Reason = TEXT("立ち上がり（最初の 30 コマ）");
				Exclusions.Add(Warmup);
				Result.Perf = FEvsPerfRecord::FromFrameStats(Units->Stats, Condition, Exclusions, 8.0);
				FEvsPerfChannel Wall;
				Wall.Name = TEXT("worldTickWall");
				Wall.bPartOfTotal = false;
				Wall.Series = MoveTemp(WallSeries);
				Result.Perf.Channels.Add(MoveTemp(Wall));
				Result.Perf.Recompute();

				Result.AllyAlive = Units->GetAliveCount(EEvsTeam::Ally);
				Result.EnemyAlive = Units->GetAliveCount(EEvsTeam::Enemy);
				Result.ProcessorAvgMs = Units->Stats.GetAverageMs();
				Result.ProcessorMaxMs = Units->Stats.MaxMs;
				Result.ProcessorMaxFrame = Units->Stats.MaxFrameIndex;
				Result.SteadyMaxMs = SteadyMax;
				Result.WallMsPerFrame = Result.Frames > 0 ? WallSeconds * 1000.0 / Result.Frames : 0.0;
				for (int32 Index = 0; Index < FEvsFrameStats::NumProcessors; ++Index)
				{
					Result.ByProcessorMs[Index] = Units->Stats.GetAverageMs(static_cast<EEvsProcessorId>(Index));
					Result.MaxByProcessorMs[Index] = Units->Stats.MaxMsByProcessor[Index];
					Result.MaxFrameByProcessor[Index] = Units->Stats.MaxFrameByProcessor[Index];
				}
				Units->DespawnAllUnits();
			}
		}
		if (ShowVisuals)
		{
			ShowVisuals->Set(SavedShowVisuals);
		}
		return Result;
	}

	FString RunToJson(const TCHAR* Name, const FEvsCombatRunResult& Run)
	{
		FString Breakdown;
		FString MaxBreakdown;
		for (int32 Index = 0; Index < FEvsFrameStats::NumProcessors; ++Index)
		{
			const TCHAR* ProcessorName = FEvsFrameStats::GetProcessorName(static_cast<EEvsProcessorId>(Index));
			Breakdown += FString::Printf(TEXT("%s\"%s\": %.4f"), Index > 0 ? TEXT(", ") : TEXT(""), ProcessorName, Run.ByProcessorMs[Index]);
			MaxBreakdown += FString::Printf(TEXT("%s\"%s\": [%.4f, %d]"), Index > 0 ? TEXT(", ") : TEXT(""), ProcessorName, Run.MaxByProcessorMs[Index], Run.MaxFrameByProcessor[Index]);
		}
		return FString::Printf(
			TEXT("  \"%s\": {\n    \"frames\": %d, \"simulatedSeconds\": %.2f, \"alliesAlive\": %d, \"enemiesAlive\": %d, \"deaths\": %d,\n")
			TEXT("    \"processorAvgMs\": %.4f, \"processorMaxMs\": %.4f, \"processorMaxFrame\": %d, \"processorSteadyMaxMs\": %.4f,\n")
			TEXT("    \"worldTickWallMsPerFrame\": %.4f, \"otherThanProcessorsMsPerFrame\": %.4f,\n    \"processorAvgMsByName\": { %s },\n    \"processorMaxMsAndFrameByName\": { %s }\n  }"),
			Name, Run.Frames, Run.Frames / 60.0, Run.AllyAlive, Run.EnemyAlive, Run.Deaths,
			Run.ProcessorAvgMs, Run.ProcessorMaxMs, Run.ProcessorMaxFrame, Run.SteadyMaxMs,
			Run.WallMsPerFrame, Run.WallMsPerFrame - Run.ProcessorAvgMs, *Breakdown, *MaxBreakdown);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsRiskMassCombatTest, "Evs.Risk.V1.MassCombat100v200", EvsMassTestFlags)
bool FEvsRiskMassCombatTest::RunTest(const FString& Parameters)
{
	const int32 AllyCount = 100;
	const int32 EnemyCount = 200;
	// 表示あり・なしの2回を走らせ、表示にかかる時間を切り分ける。
	const FEvsCombatRunResult WithVisuals = RunCombat(AllyCount, EnemyCount, true);
	const FEvsCombatRunResult NoVisuals = RunCombat(AllyCount, EnemyCount, false);
	// 人物が誰もいない空のワールドを同じ方法で進め、ワールドそのものにかかる時間を測る（切り分け用）。
	double EmptyWorldMsPerFrame = 0.0;
	{
		FEvsMassTestWorld EmptyWorld;
		if (EmptyWorld.Start())
		{
			const double EmptyStart = FPlatformTime::Seconds();
			for (int32 Frame = 0; Frame < 300; ++Frame)
			{
				EmptyWorld.Wrapper.TickTestWorld(1.f / 60.f);
			}
			EmptyWorldMsPerFrame = (FPlatformTime::Seconds() - EmptyStart) * 1000.0 / 300.0;
		}
	}
	if (!TestTrue(TEXT("試験用のワールドを開始できる"), WithVisuals.bStarted && NoVisuals.bStarted))
	{
		return false;
	}

	TestTrue(TEXT("120 秒以内にどちらかが全滅する"), WithVisuals.AllyAlive == 0 || WithVisuals.EnemyAlive == 0);
	TestEqual(TEXT("倒れた知らせの数が、減った人数と一致する"), WithVisuals.Deaths, AllyCount + EnemyCount - WithVisuals.AllyAlive - WithVisuals.EnemyAlive);
	TestEqual(TEXT("表示の有無で、戦闘の結果（残った人数）が変わらない"), NoVisuals.AllyAlive * 1000 + NoVisuals.EnemyAlive, WithVisuals.AllyAlive * 1000 + WithVisuals.EnemyAlive);
	TestEqual(TEXT("表示の有無で、決着までのフレーム数が変わらない"), NoVisuals.Frames, WithVisuals.Frames);
	TestTrue(FString::Printf(TEXT("人物の処理の合計が、平均で1フレームあたり 4ms 以下（実測 %.3f ms）"), WithVisuals.ProcessorAvgMs), WithVisuals.ProcessorAvgMs <= 4.0);

	const FString Report = FString::Printf(
		TEXT("{\n  \"test\": \"Evs.Risk.V1.MassCombat100v200\",\n  \"allies\": %d,\n  \"enemies\": %d,\n%s,\n%s,\n  \"emptyWorldMsPerFrame\": %.4f,\n")
		TEXT("  \"note\": \"画面なし（-nullrhi）。GPU での描画の時間は含まない。fps は未検証\"\n}\n"),
		AllyCount, EnemyCount, *RunToJson(TEXT("withVisuals"), WithVisuals), *RunToJson(TEXT("noVisuals"), NoVisuals), EmptyWorldMsPerFrame);
	const FString ReportPath = FPaths::ProjectDir() / TEXT("Work") / TEXT("CombatProto") / TEXT("v1_latest.json");
	FFileHelper::SaveStringToFile(Report, *ReportPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);

	// コマごとの列つきの記録（仕様書 20.01.03・19.12.02）。集計から元の列へたどれ、読み戻して同じ集計をやり直せる。
	// 時間の長さでは合否を決めない（機械で揺れる）。記録の形が正しいことだけを確かめる。
	TestTrue(TEXT("記録の列の長さが、人物の処理を数えたコマ数と合う"), WithVisuals.Perf.TotalSeries.Num() == WithVisuals.Perf.TotalSummary.TotalFrames && !WithVisuals.Perf.bSeriesTruncated && WithVisuals.Perf.TotalSeries.Num() > 30);
	TestTrue(TEXT("世界を進めた実時間の列も、同じ長さで並ぶ"), WithVisuals.Perf.Channels.Num() == FEvsFrameStats::NumProcessors + 1 && WithVisuals.Perf.Channels.Last().Series.Num() == WithVisuals.Perf.TotalSeries.Num());
	const FString PerfDir = FPaths::ProjectDir() / TEXT("Work") / TEXT("CombatProto");
	FFileHelper::SaveStringToFile(WithVisuals.Perf.ToJson(true), *(PerfDir / TEXT("perf_v1_withVisuals_latest.json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	FFileHelper::SaveStringToFile(NoVisuals.Perf.ToJson(true), *(PerfDir / TEXT("perf_v1_noVisuals_latest.json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	FFileHelper::SaveStringToFile(WithVisuals.Perf.ToJson(false), *(PerfDir / TEXT("perf_v1_withVisuals_summary_latest.json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	FEvsPerfRecord Reread;
	TestTrue(TEXT("保存した記録を読み戻すと、同じ集計になる"), FEvsPerfRecord::FromJson(WithVisuals.Perf.ToJson(true), Reread) && Reread.TotalSummary.MaxFrame == WithVisuals.Perf.TotalSummary.MaxFrame
		&& FMath::IsNearlyEqual(Reread.TotalSummary.MeanMs, WithVisuals.Perf.TotalSummary.MeanMs, 1e-6));

	AddInfo(FString::Printf(TEXT("V1 表示あり: %d フレームで決着。残り 味方 %d・敵 %d。人物の処理 平均 %.3f ms / 最大 %.3f ms（%d フレーム目）/ 30 フレーム目以降の最大 %.3f ms。ワールド全体 %.3f ms/フレーム"),
		WithVisuals.Frames, WithVisuals.AllyAlive, WithVisuals.EnemyAlive, WithVisuals.ProcessorAvgMs, WithVisuals.ProcessorMaxMs, WithVisuals.ProcessorMaxFrame, WithVisuals.SteadyMaxMs, WithVisuals.WallMsPerFrame));
	AddInfo(FString::Printf(TEXT("V1 表示なし: 人物の処理 平均 %.3f ms / 最大 %.3f ms（%d フレーム目）。ワールド全体 %.3f ms/フレーム。空のワールド %.3f ms/フレーム"),
		NoVisuals.ProcessorAvgMs, NoVisuals.ProcessorMaxMs, NoVisuals.ProcessorMaxFrame, NoVisuals.WallMsPerFrame, EmptyWorldMsPerFrame));
	return true;
}


// ---------------- 説明書にある敵の性質（仕様書 05.07.04）----------------

// 性質の計算（純粋な関数）。気づく距離・見失う距離・持ち場・現れる距離・守りの効き・後ろからの判定・唱え始める距離・群れの数。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMassMonsterTraitMathTest, "Evs.Mass.Sim.MonsterTraitMath", EvsMassTestFlags)
bool FEvsMassMonsterTraitMathTest::RunTest(const FString& Parameters)
{
	// 気づく距離：止まっている相手には、倍率を掛けた距離でしか気づかない（倍率 1 なら変わらない）。
	TestTrue(TEXT("動いている相手には、ふつうの距離で気づく"), FMath::IsNearlyEqual(EvsTrait::NoticeCm(3500.f, 0.5f, true), 3500.f));
	TestTrue(TEXT("止まっている相手には、半分の距離でしか気づかない"), FMath::IsNearlyEqual(EvsTrait::NoticeCm(3500.f, 0.5f, false), 1750.f));
	TestTrue(TEXT("倍率 1 なら、止まっていても変わらない"), FMath::IsNearlyEqual(EvsTrait::NoticeCm(3500.f, 1.f, false), 3500.f));
	// 見失う距離：1 以下の倍率は気づく距離のまま。
	TestTrue(TEXT("見失う距離は気づく距離の 1.5 倍"), FMath::IsNearlyEqual(EvsTrait::KeepCm(6000.f, 1.5f), 9000.f));
	TestTrue(TEXT("倍率 1 未満でも、気づく距離より短くならない"), FMath::IsNearlyEqual(EvsTrait::KeepCm(6000.f, 0.5f), 6000.f));
	// 持ち場。
	const FVector2D Home(100.0, 200.0);
	TestTrue(TEXT("持ち場から 20m 以内なら追える"), EvsTrait::WithinLeash(2000.f, Home, Home + FVector2D(1900.0, 0.0)));
	TestFalse(TEXT("持ち場から 20m より遠い相手は追えない"), EvsTrait::WithinLeash(2000.f, Home, Home + FVector2D(0.0, 2100.0)));
	TestTrue(TEXT("上限が 0 なら、どこまでも追える"), EvsTrait::WithinLeash(0.f, Home, Home + FVector2D(99999.0, 0.0)));
	// 現れる距離。
	TestTrue(TEXT("5m 以内に近づくと現れる"), EvsTrait::ShouldReveal(500.f, 499.0));
	TestFalse(TEXT("5m より遠いと現れない"), EvsTrait::ShouldReveal(500.f, 501.0));
	TestFalse(TEXT("隠れない敵（0）は「現れる」の対象にならない"), EvsTrait::ShouldReveal(0.f, 0.0));
	// 守りの効き。
	TestTrue(TEXT("守りの半分だけ効かせる"), FMath::IsNearlyEqual(EvsTrait::EffectiveDefense(100.f, 0.5f), 50.f));
	TestTrue(TEXT("倍率 1 なら守りのまま"), FMath::IsNearlyEqual(EvsTrait::EffectiveDefense(100.f, 1.f), 100.f));
	// 後ろからの攻撃：正面が +X のとき、-X 側（後ろ）と、横・前を分ける。
	const FVector2D Victim(0.0, 0.0);
	const FVector2D Front(1.0, 0.0);
	TestTrue(TEXT("真後ろからの攻撃は後ろからと数える"), EvsTrait::IsBehind(Victim, Front, FVector2D(-300.0, 0.0)));
	TestTrue(TEXT("後ろ斜め 45 度も後ろからと数える"), EvsTrait::IsBehind(Victim, Front, FVector2D(-300.0, 300.0)));
	TestFalse(TEXT("真横からは後ろからと数えない"), EvsTrait::IsBehind(Victim, Front, FVector2D(0.0, 300.0)));
	TestFalse(TEXT("正面からは後ろからと数えない"), EvsTrait::IsBehind(Victim, Front, FVector2D(300.0, 0.0)));
	TestFalse(TEXT("同じ位置（向きが決まらない）は後ろからと数えない"), EvsTrait::IsBehind(Victim, Front, Victim));
	// 唱え始める距離。
	TestTrue(TEXT("6m 以内なら唱え始められる"), EvsTrait::CanCast(600.f, 600.f));
	TestFalse(TEXT("6m より遠いと唱え始められない"), EvsTrait::CanCast(600.f, 700.f));
	TestTrue(TEXT("距離の指定が無ければ、いつでも唱えられる"), EvsTrait::CanCast(0.f, 99999.f));
	TestTrue(TEXT("唱え始める距離があれば、その手前まで寄る"), EvsTrait::CastApproachCm(1400.f, 600.f) < 600.f);
	TestTrue(TEXT("唱え始める距離が無ければ、届く距離の 8 割まで寄る"), FMath::IsNearlyEqual(EvsTrait::CastApproachCm(1400.f, 0.f), 1120.f));
	// 群れの数：8〜12 体。場面の数が範囲内ならそのまま、外なら種から決める（同じ種なら同じ数）。
	TestEqual(TEXT("群れでない敵は、場面に書いた数のまま"), EvsTrait::PackCount(0, 0, 3, 77), 3);
	TestEqual(TEXT("場面の数が 8〜12 の中ならそのまま"), EvsTrait::PackCount(8, 12, 10, 77), 10);
	TSet<int32> Seen;
	bool bAllInRange = true;
	bool bStable = true;
	for (int32 Seed = -50; Seed <= 50; ++Seed)
	{
		const int32 Count = EvsTrait::PackCount(8, 12, 3, Seed);
		bAllInRange &= Count >= 8 && Count <= 12;
		bStable &= Count == EvsTrait::PackCount(8, 12, 3, Seed);
		Seen.Add(Count);
	}
	TestTrue(TEXT("群れの数はどの種でも 8〜12 に入る"), bAllInRange);
	TestTrue(TEXT("同じ種なら、何度求めても同じ数になる"), bStable);
	TestTrue(TEXT("種が変わると、群れの数もばらける（3 通り以上）"), Seen.Num() >= 3);
	return true;
}

// 敵の性質が、動きとして効いている：隠れて待つ・動かない・動いている者だけを狙う・持ち場から離れない・長く追う・
// 守りを半分だけ効かせる・後ろからの攻撃で被害が増える・音の攻撃・魔法を唱え始める距離。
// 各場面で、性質を付けた敵と付けない敵（対照）を並べて、違いが性質から来ていることを確かめる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMassMonsterTraitsTest, "Evs.Mass.Sim.MonsterTraits", EvsMassTestFlags)
bool FEvsMassMonsterTraitsTest::RunTest(const FString& Parameters)
{
	FEvsMassTestWorld TestWorld;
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
	const int32 HoldIdx = Units->RegisterBehaviorProgram(MakeSingleAction(TEXT("trait_hold"), EEvsAction::HoldPosition), Errors);
	// 敵の既定の動き（100m 以内に敵がいれば攻撃、いなければ待つ）と、魔法を唱える版。
	FEvsBehaviorProgram ChaseProgram;
	ChaseProgram.Name = TEXT("trait_chase");
	ChaseProgram.Root = { 1 };
	ChaseProgram.Blocks = { MakeIf(1, EEvsCondition::EnemyWithin, 100.f, { 2 }, { 3 }), MakeAction(2, EEvsAction::AttackNearest), MakeAction(3, EEvsAction::HoldPosition) };
	const int32 ChaseIdx = Units->RegisterBehaviorProgram(ChaseProgram, Errors);
	FEvsBehaviorProgram CastProgram = ChaseProgram;
	CastProgram.Name = TEXT("trait_cast");
	CastProgram.Blocks[1] = MakeAction(2, EEvsAction::CastSpell);
	const int32 CastIdx = Units->RegisterBehaviorProgram(CastProgram, Errors);
	if (!TestTrue(TEXT("行動プログラムを登録できる"), HoldIdx != INDEX_NONE && ChaseIdx != INDEX_NONE && CastIdx != INDEX_NONE))
	{
		return false;
	}

	auto Tick = [&](int32 Frames)
	{
		for (int32 Frame = 0; Frame < Frames; ++Frame)
		{
			TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
		}
	};
	auto PosOf = [&](int32 UnitId)
	{
		FVector At = FVector::ZeroVector;
		Units->GetUnitLocation(UnitId, At);
		return At;
	};
	auto HpOf = [&](int32 UnitId)
	{
		float Hp = 0.f, MaxHp = 0.f;
		Units->GetUnitHealth(UnitId, Hp, MaxHp);
		return Hp;
	};
	auto MakeEnemy = [&](const FVector& At, int32 Program)
	{
		FEvsUnitSpawnParams P = MakeTestUnit(EEvsTeam::Enemy, At, Program);
		P.MaxHp = 100000.f;
		return P;
	};
	auto MakeAlly = [&](const FVector& At)
	{
		FEvsUnitSpawnParams P = MakeTestUnit(EEvsTeam::Ally, At, HoldIdx);
		P.MaxHp = 100000.f;
		P.SpeedCm = 0.f;
		return P;
	};

	// ---- 隠れて待つ（サンドマン 5m・サンドワーム 2m）----
	{
		Units->DespawnAllUnits();
		FEvsUnitSpawnParams Sand = MakeEnemy(FVector::ZeroVector, ChaseIdx);
		Sand.HiddenRevealCm = 500.f;
		const int32 SandId = Units->SpawnUnit(Sand);
		const int32 AllyId = Units->SpawnUnit(MakeAlly(FVector(1500.0, 0.0, 0.0)));
		Tick(60);
		TestFalse(TEXT("サンドマンは、15m 先の相手には現れない"), Units->IsUnitRevealed(SandId));
		TestTrue(TEXT("隠れている間は動かない（相手が見えていても追わない）"), PosOf(SandId).Equals(FVector::ZeroVector, 1.0));
		int32 FoundId = 0;
		FVector FoundAt = FVector::ZeroVector;
		TestFalse(TEXT("隠れている間は、主人公の体当たりの相手に探されない"), Units->FindNearestUnit(FVector::ZeroVector, 300.f, EEvsTeam::Enemy, FoundId, FoundAt));
		Units->QueueAreaAttack(FVector::ZeroVector, 200.f, EEvsTeam::Ally, 500.f, AllyId);
		Tick(2);
		TestEqual(TEXT("隠れている間は、範囲の攻撃も当たらない"), HpOf(SandId), 100000.f);
		Units->SetUnitLocation(AllyId, FVector(400.0, 0.0, 0.0));
		Tick(3);
		TestTrue(TEXT("5m 以内に近づくと現れる"), Units->IsUnitRevealed(SandId));
		Tick(60);
		TestTrue(TEXT("現れたあとは、相手へ向かって動く"), PosOf(SandId).X > 50.0);
		TestTrue(TEXT("現れたあとは、探される・攻撃も当たる"), Units->FindNearestUnit(PosOf(SandId), 300.f, EEvsTeam::Enemy, FoundId, FoundAt) && FoundId == SandId);
	}
	{
		// サンドワーム：2m まで近づくまで本体が出ない。
		Units->DespawnAllUnits();
		FEvsUnitSpawnParams Worm = MakeEnemy(FVector::ZeroVector, ChaseIdx);
		Worm.HiddenRevealCm = 200.f;
		const int32 WormId = Units->SpawnUnit(Worm);
		const int32 AllyId = Units->SpawnUnit(MakeAlly(FVector(400.0, 0.0, 0.0)));
		Tick(40);
		TestFalse(TEXT("サンドワームは、4m 先の相手には出てこない（5m 以内でも 2m までは出ない）"), Units->IsUnitRevealed(WormId));
		Units->SetUnitLocation(AllyId, FVector(150.0, 0.0, 0.0));
		Tick(3);
		TestTrue(TEXT("2m 以内に近づくと、本体が出る"), Units->IsUnitRevealed(WormId));
	}

	// ---- 動かない（トリフィード）----
	{
		auto Run = [&](bool bStationary, FVector& OutAt, float& OutAllyHp)
		{
			Units->DespawnAllUnits();
			FEvsUnitSpawnParams Plant = MakeEnemy(FVector::ZeroVector, ChaseIdx);
			Plant.bStationary = bStationary;
			const int32 PlantId = Units->SpawnUnit(Plant);
			const int32 AllyId = Units->SpawnUnit(MakeAlly(FVector(1000.0, 0.0, 0.0)));
			Tick(120);
			OutAt = PosOf(PlantId);
			const bool bFarHurt = HpOf(AllyId) < 100000.f;
			Units->SetUnitLocation(AllyId, FVector(100.0, 0.0, 0.0));	// 届く距離まで来た者
			Tick(120);
			OutAllyHp = HpOf(AllyId);
			return bFarHurt;
		};
		FVector At = FVector::ZeroVector;
		float AllyHp = 0.f;
		Run(false, At, AllyHp);
		TestTrue(TEXT("対照：ふつうの敵は、遠くの相手へ歩いていく"), At.X > 300.0);
		const bool bFarHurt = Run(true, At, AllyHp);
		TestTrue(TEXT("動かない敵は、遠くの相手へ歩いていかない"), At.Equals(FVector::ZeroVector, 1.0));
		TestFalse(TEXT("動かない敵は、遠くの相手を攻撃できない"), bFarHurt);
		TestTrue(TEXT("動かない敵は、近くへ来た者だけを攻撃する"), AllyHp < 100000.f);
	}

	// ---- 動いている者だけを狙う（ヒュージマウス：止まっている相手に気づく距離が半分）----
	{
		auto Run = [&](float StillScale, bool bAllyMoves)
		{
			Units->DespawnAllUnits();
			FEvsUnitSpawnParams Mouse = MakeEnemy(FVector::ZeroVector, ChaseIdx);
			Mouse.StillAggroScale = StillScale;	// 気づく距離は 30m、止まっている相手には 15m
			const int32 MouseId = Units->SpawnUnit(Mouse);
			const int32 AllyId = Units->SpawnUnit(MakeAlly(FVector(2000.0, 0.0, 0.0)));	// 20m 先
			for (int32 Frame = 0; Frame < 90; ++Frame)
			{
				if (bAllyMoves)
				{
					Units->SetUnitLocation(AllyId, FVector(2000.0 + (Frame % 2) * 20.0, 0.0, 0.0));	// 小刻みに動く（毎秒 12m 相当）
				}
				Tick(1);
			}
			return PosOf(MouseId).X;
		};
		TestTrue(TEXT("対照：ふつうの敵は、止まっている 20m 先の相手にも気づいて歩く"), Run(1.f, false) > 100.f);
		TestTrue(TEXT("ヒュージマウスは、止まっている 20m 先の相手に気づかない"), Run(0.5f, false) < 20.f);
		TestTrue(TEXT("ヒュージマウスは、動いている 20m 先の相手には気づいて歩く"), Run(0.5f, true) > 100.f);
	}

	// ---- 持ち場から離れない（ガーディアン：追う距離の上限 20m）----
	{
		auto Run = [&](float LeashCm, float& OutMaxX, float& OutReturnX)
		{
			Units->DespawnAllUnits();
			FEvsUnitSpawnParams Guard = MakeEnemy(FVector::ZeroVector, ChaseIdx);
			Guard.AggroCm = 6000.f;
			Guard.LeashCm = LeashCm;
			const int32 GuardId = Units->SpawnUnit(Guard);
			const int32 AllyId = Units->SpawnUnit(MakeAlly(FVector(3000.0, 0.0, 0.0)));	// 持ち場から 30m：上限の外
			OutMaxX = 0.f;
			for (int32 Frame = 0; Frame < 120; ++Frame)
			{
				Tick(1);
				OutMaxX = FMath::Max(OutMaxX, static_cast<float>(PosOf(GuardId).X));
			}
			// 上限の内（15m）へ来た相手は追う。そのあと上限の外（50m）へ出たら、追うのをやめて持ち場へ戻る。
			Units->SetUnitLocation(AllyId, FVector(1500.0, 0.0, 0.0));
			Tick(240);
			const float InsideX = static_cast<float>(PosOf(GuardId).X);
			Units->SetUnitLocation(AllyId, FVector(5000.0, 0.0, 0.0));
			Tick(600);
			OutReturnX = static_cast<float>(PosOf(GuardId).X);
			return InsideX;
		};
		float MaxX = 0.f, ReturnX = 0.f;
		Run(0.f, MaxX, ReturnX);
		TestTrue(TEXT("対照：上限の無い敵は、30m 先の相手を追う"), MaxX > 300.f);
		const float InsideX = Run(2000.f, MaxX, ReturnX);
		TestTrue(TEXT("ガーディアンは、持ち場から 30m 先の相手を追わない"), MaxX < 20.f);
		TestTrue(TEXT("ガーディアンは、持ち場から 15m の相手は追う"), InsideX > 900.f);
		TestTrue(TEXT("相手が上限の外へ出たら、追うのをやめて持ち場へ戻る"), ReturnX < 400.f);
	}

	// ---- 一度気づくと長く追う（アイスナイト：気づく距離 60m）----
	{
		auto Run = [&](float KeepScale)
		{
			Units->DespawnAllUnits();
			FEvsUnitSpawnParams Knight = MakeEnemy(FVector::ZeroVector, ChaseIdx);
			Knight.AggroCm = 3000.f;
			Knight.AggroKeepScale = KeepScale;
			const int32 KnightId = Units->SpawnUnit(Knight);
			const int32 AllyId = Units->SpawnUnit(MakeAlly(FVector(2500.0, 0.0, 0.0)));	// 気づく距離（30m）の内
			Tick(40);
			Units->SetUnitLocation(AllyId, FVector(3800.0, 0.0, 0.0));	// 気づく距離の外へ逃げる（見失う距離 45m の内）
			Tick(150);
			return PosOf(KnightId).X;
		};
		const double ControlX = Run(1.f);
		const double KeepX = Run(1.5f);
		TestTrue(FString::Printf(TEXT("気づく距離の外へ逃げた相手を、長く追う（長く追う敵 X=%.0f、ふつうの敵 X=%.0f）"), KeepX, ControlX), KeepX > ControlX + 300.0);
	}

	// ---- 守りを半分だけ効かせる（アイアンナックル）----
	{
		auto DamageWith = [&](float DefenseScale)
		{
			Units->DespawnAllUnits();
			Units->DamageRandom = FRandomStream(11);
			FEvsUnitSpawnParams Fist = MakeEnemy(FVector::ZeroVector, ChaseIdx);
			Fist.Attack = 100.f;
			Fist.IntervalSec = 1000.f;	// 最初の 1 発だけ当たる
			Fist.DefenseEffectScale = DefenseScale;
			Units->SpawnUnit(Fist);
			FEvsUnitSpawnParams Target = MakeAlly(FVector(100.0, 0.0, 0.0));
			Target.Defense = 100.f;
			const int32 TargetId = Units->SpawnUnit(Target);
			Tick(120);
			return 100000.f - HpOf(TargetId);
		};
		const float Plain = DamageWith(1.f);
		const float Pierce = DamageWith(0.5f);
		TestTrue(FString::Printf(TEXT("守り 100 の相手に、ふつうの攻撃は当たる（被害 %.0f）"), Plain), Plain > 0.f);
		// 被害 = 攻撃 × 100 ÷ (100 + 守り)。守りが 100 なら 50、50 なら 66.7（ゆらぎは同じ）。
		TestTrue(FString::Printf(TEXT("アイアンナックルは、守りの半分しか効かず、被害が約 1.33 倍になる（%.0f → %.0f）"), Plain, Pierce), Plain > 0.f && Pierce / Plain > 1.28f && Pierce / Plain < 1.38f);
	}

	// ---- 後ろからの攻撃で被害が増える（ロックヒューマノイド）----
	{
		auto DamageFrom = [&](bool bDecoyInFront, float BackScale)
		{
			Units->DespawnAllUnits();
			FEvsUnitSpawnParams Rock = MakeEnemy(FVector::ZeroVector, HoldIdx);
			Rock.MaxHp = 1000000.f;
			Rock.BackDamageScale = BackScale;
			const int32 RockId = Units->SpawnUnit(Rock);
			const int32 AttackerId = Units->SpawnUnit(MakeAlly(FVector(-300.0, 0.0, 0.0)));
			if (bDecoyInFront)
			{
				Units->SpawnUnit(MakeAlly(FVector(200.0, 0.0, 0.0)));	// ロックヒューマノイドが狙う（向く）相手。攻撃する人は、その反対側
			}
			Tick(40);	// 狙う相手が決まる
			Units->DamageRandom = FRandomStream(5);
			Units->QueueAreaAttack(FVector::ZeroVector, 100.f, EEvsTeam::Ally, 1000.f, AttackerId);
			Tick(1);
			float Hp = 0.f, MaxHp = 0.f;
			Units->GetUnitHealth(RockId, Hp, MaxHp);
			return MaxHp - Hp;
		};
		const float Front = DamageFrom(false, 1.5f);	// 狙う相手が攻撃した人だけ：向き合っている
		const float Back = DamageFrom(true, 1.5f);		// 別の相手を向いていて、攻撃した人は背中側
		const float BackPlain = DamageFrom(true, 1.f);	// 対照：ふつうの敵は、背中側からでも変わらない
		TestTrue(FString::Printf(TEXT("向き合った攻撃は、ふつうの被害（%.0f）"), Front), Front > 0.f && FMath::IsNearlyEqual(Front, BackPlain, 1.f));
		TestTrue(FString::Printf(TEXT("ロックヒューマノイドは、背中側からの攻撃で被害が 1.5 倍になる（%.0f → %.0f）"), Front, Back), Front > 0.f && Back / Front > 1.45f && Back / Front < 1.55f);
	}

	// ---- 離れた所へ届く音の攻撃（スカルヘッド 8m）----
	{
		auto Run = [&](bool bSonic, bool& bSawProjectile, float& OutX)
		{
			Units->DespawnAllUnits();
			FEvsUnitSpawnParams Skull = MakeEnemy(FVector::ZeroVector, ChaseIdx);
			Skull.RangeCm = 800.f;
			Skull.bSonic = bSonic;
			const int32 SkullId = Units->SpawnUnit(Skull);
			const int32 AllyId = Units->SpawnUnit(MakeAlly(FVector(300.0, 0.0, 0.0)));	// 3m：弓の敵なら下がる近さ
			bSawProjectile = false;
			bool bHurt = false;
			for (int32 Frame = 0; Frame < 150; ++Frame)
			{
				Tick(1);
				bSawProjectile |= Units->Projectiles.Num() > 0;
				bHurt |= HpOf(AllyId) < 100000.f;
			}
			OutX = static_cast<float>(PosOf(SkullId).X);
			return bHurt;
		};
		bool bArrow = false;
		float X = 0.f;
		Run(false, bArrow, X);
		TestTrue(TEXT("対照：届く距離 8m のふつうの敵は、弾（矢）を飛ばし、近づかれたら下がる"), bArrow && X < -50.f);
		const bool bHurt = Run(true, bArrow, X);
		TestTrue(TEXT("スカルヘッドの音の攻撃は、その場で相手に届く"), bHurt);
		TestFalse(TEXT("音の攻撃は、弾を飛ばさない"), bArrow);
		TestTrue(TEXT("音の攻撃の敵は、近づかれても下がらない"), FMath::Abs(X) < 50.f);
		// 8m 先でも届く。
		Units->DespawnAllUnits();
		FEvsUnitSpawnParams Skull = MakeEnemy(FVector::ZeroVector, ChaseIdx);
		Skull.RangeCm = 800.f;
		Skull.bSonic = true;
		Units->SpawnUnit(Skull);
		const int32 FarAlly = Units->SpawnUnit(MakeAlly(FVector(750.0, 0.0, 0.0)));	// 体の端から端まで約 6.7m
		Tick(120);
		TestTrue(TEXT("音の攻撃は、6.7m 先の相手にも届く"), HpOf(FarAlly) < 100000.f);
	}

	// ---- 魔法を唱え始める距離（フレイヤ 6m）と、魔法を唱える敵（ロック）----
	{
		auto FirstCastGapCm = [&](float StartCm, int32& OutCasts)
		{
			Units->DespawnAllUnits();
			Units->SpellCastCount = 0;
			FEvsUnitSpawnParams Mage = MakeEnemy(FVector::ZeroVector, CastIdx);
			FEvsSpellSlot Flare;
			Flare.Id = TEXT("flare");
			Flare.Power = 1.f;
			Flare.RadiusCm = 100.f;
			Flare.RangeCm = 1400.f;
			Flare.CooldownSec = 3.f;
			Flare.Element = EEvsElement::Fire;
			Mage.Spells.Add(Flare);
			Mage.SpellStartCm = StartCm;
			const int32 MageId = Units->SpawnUnit(Mage);
			const int32 AllyId = Units->SpawnUnit(MakeAlly(FVector(1200.0, 0.0, 0.0)));
			float Gap = -1.f;
			for (int32 Frame = 0; Frame < 900 && Units->SpellCastCount == 0; ++Frame)
			{
				Tick(1);
			}
			OutCasts = Units->SpellCastCount;
			if (OutCasts > 0)
			{
				Gap = static_cast<float>(PosOf(AllyId).X - PosOf(MageId).X) - 80.f;	// 体の端から端まで
			}
			return Gap;
		};
		int32 Casts = 0;
		const float ControlGap = FirstCastGapCm(0.f, Casts);
		TestTrue(TEXT("ロック：魔法を持つ敵は、フレアを唱える"), Casts > 0);
		TestTrue(FString::Printf(TEXT("対照：距離の指定が無い敵は、遠くから唱える（%.0f cm）"), ControlGap), ControlGap > 800.f);
		const float Gap = FirstCastGapCm(600.f, Casts);
		TestTrue(TEXT("フレイヤ：近づいてから、魔法を唱える"), Casts > 0);
		TestTrue(FString::Printf(TEXT("フレイヤは、6m まで近づくまで唱えない（最初に唱えた距離 %.0f cm）"), Gap), Gap > 0.f && Gap <= 620.f);
	}

	Units->DespawnAllUnits();
	return true;
}

// 号令の輪の「ここへ行く」「この敵を攻める」（DEC-293）：待機の人は指した点へ歩いて止まり、攻撃の人は気づく距離の外でも指した敵を狙う。
// 号令が変わると指図は消える。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMassPersonCommandTest, "Evs.Mass.Sim.PersonCommand", EvsMassTestFlags)
bool FEvsMassPersonCommandTest::RunTest(const FString& Parameters)
{
	FEvsMassTestWorld TestWorld;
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
	FEvsBehaviorProgram Program;
	Program.Name = TEXT("test_person_command");
	Program.Root = { 1 };
	Program.Blocks = {
		MakeIf(1, EEvsCondition::OrderIs, static_cast<float>(EEvsPartyOrder::Hold), { 2 }, { 3 }),
		MakeAction(2, EEvsAction::HoldPosition),
		MakeIf(3, EEvsCondition::OrderIs, static_cast<float>(EEvsPartyOrder::Attack), { 4 }, { 5 }),
		MakeAction(4, EEvsAction::AttackNearest),
		MakeAction(5, EEvsAction::FollowLeader) };
	TArray<FString> Errors;
	const int32 Index = Units->RegisterBehaviorProgram(Program, Errors);
	const int32 IdleIndex = Units->RegisterBehaviorProgram(MakeSingleAction(TEXT("test_idle_only"), EEvsAction::HoldPosition), Errors);
	if (!TestTrue(TEXT("行動プログラムを登録できる"), Index != INDEX_NONE && IdleIndex != INDEX_NONE))
	{
		return false;
	}
	FEvsUnitSpawnParams Walker = MakeTestUnit(EEvsTeam::Ally, FVector(0.0, 0.0, 0.0), Index);
	Walker.PersonId = 100;
	const int32 WalkerId = Units->SpawnUnit(Walker);
	FEvsUnitSpawnParams Fighter = MakeTestUnit(EEvsTeam::Ally, FVector(0.0, -3000.0, 0.0), Index);
	Fighter.PersonId = 101;
	Fighter.AggroCm = 1000.f;	// 遠い敵には自分では気づかない
	const int32 FighterId = Units->SpawnUnit(Fighter);
	FEvsUnitSpawnParams NearFoe = MakeTestUnit(EEvsTeam::Enemy, FVector(0.0, -2500.0, 0.0), IdleIndex);
	NearFoe.MaxHp = 100000.f;
	const int32 NearId = Units->SpawnUnit(NearFoe);
	FEvsUnitSpawnParams FarFoe = MakeTestUnit(EEvsTeam::Enemy, FVector(2500.0, -3000.0, 0.0), IdleIndex);
	FarFoe.MaxHp = 100000.f;
	const int32 FarId = Units->SpawnUnit(FarFoe);
	Units->SetLeaderLocation(FVector(-4000.0, 0.0, 0.0));
	Units->SetPartyOrder(EEvsPartyOrder::Follow);
	Units->SetPersonOrders({ { 100, EEvsPartyOrder::Hold }, { 101, EEvsPartyOrder::Attack } });
	const FVector GoalAt(0.0, 2000.0, 0.0);
	Units->SetPersonGoal(100, GoalAt);
	TestFalse(TEXT("味方は狙う敵にできない"), Units->SetPersonFocus(101, WalkerId));
	TestTrue(TEXT("敵は狙う敵にできる"), Units->SetPersonFocus(101, FarId));
	TestEqual(TEXT("狙う敵の単位を引ける"), Units->GetPersonFocusUnitId(101), FarId);
	for (int32 Frame = 0; Frame < 60 * 10; ++Frame)
	{
		TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
	}
	FVector WalkerAt = FVector::ZeroVector, FighterAt = FVector::ZeroVector, NearAt = FVector::ZeroVector, FarAt = FVector::ZeroVector;
	Units->GetUnitLocation(WalkerId, WalkerAt);
	Units->GetUnitLocation(FighterId, FighterAt);
	Units->GetUnitLocation(NearId, NearAt);
	Units->GetUnitLocation(FarId, FarAt);
	TestTrue(FString::Printf(TEXT("待機の人は指した点へ歩いて止まる（行き先まで %.0fcm）"), FVector::Dist2D(WalkerAt, GoalAt)), FVector::Dist2D(WalkerAt, GoalAt) < 150.0);
	TestTrue(FString::Printf(TEXT("攻撃の人は、近い敵ではなく指した遠い敵へ行く（指した敵まで %.0fcm・近い敵まで %.0fcm）"), FVector::Dist2D(FighterAt, FarAt), FVector::Dist2D(FighterAt, NearAt)),
		FVector::Dist2D(FighterAt, FarAt) < 400.0 && FVector::Dist2D(FighterAt, NearAt) > 1500.0);
	float FarHp = 0.f, FarMax = 0.f;
	Units->GetUnitHealth(FarId, FarHp, FarMax);
	TestTrue(FString::Printf(TEXT("指した敵を攻撃している（体力 %.0f / %.0f）"), FarHp, FarMax), FarHp < FarMax);
	// 号令を追従へ戻すと、行き先も狙う敵も消える。
	Units->SetPersonOrders({});
	TestEqual(TEXT("号令が待機でなくなると行き先は消える"), Units->GetPersonGoals().Num(), 0);
	TestEqual(TEXT("号令が攻撃でなくなると狙う敵は消える"), Units->GetPersonFocus().Num(), 0);
	return true;
}

#endif
