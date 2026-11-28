#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Engine/World.h"
#include "EvsBehavior.h"
#include "EvsUnitSubsystem.h"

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

				const double WallStart = FPlatformTime::Seconds();
				const int32 MaxFrames = 120 * 60;
				double SteadyMax = 0.0;
				double PreviousTotal = 0.0;
				while (Result.Frames < MaxFrames && Units->GetAliveCount(EEvsTeam::Ally) > 0 && Units->GetAliveCount(EEvsTeam::Enemy) > 0)
				{
					TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
					++Result.Frames;
					const double FrameMs = Units->Stats.TotalMs - PreviousTotal;
					PreviousTotal = Units->Stats.TotalMs;
					if (Result.Frames > 30)
					{
						SteadyMax = FMath::Max(SteadyMax, FrameMs);
					}
				}
				TestWorld.Wrapper.TickTestWorld(1.f / 60.f);
				const double WallSeconds = FPlatformTime::Seconds() - WallStart;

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

	AddInfo(FString::Printf(TEXT("V1 表示あり: %d フレームで決着。残り 味方 %d・敵 %d。人物の処理 平均 %.3f ms / 最大 %.3f ms（%d フレーム目）/ 30 フレーム目以降の最大 %.3f ms。ワールド全体 %.3f ms/フレーム"),
		WithVisuals.Frames, WithVisuals.AllyAlive, WithVisuals.EnemyAlive, WithVisuals.ProcessorAvgMs, WithVisuals.ProcessorMaxMs, WithVisuals.ProcessorMaxFrame, WithVisuals.SteadyMaxMs, WithVisuals.WallMsPerFrame));
	AddInfo(FString::Printf(TEXT("V1 表示なし: 人物の処理 平均 %.3f ms / 最大 %.3f ms（%d フレーム目）。ワールド全体 %.3f ms/フレーム。空のワールド %.3f ms/フレーム"),
		NoVisuals.ProcessorAvgMs, NoVisuals.ProcessorMaxMs, NoVisuals.ProcessorMaxFrame, NoVisuals.WallMsPerFrame, EmptyWorldMsPerFrame));
	return true;
}

#endif
