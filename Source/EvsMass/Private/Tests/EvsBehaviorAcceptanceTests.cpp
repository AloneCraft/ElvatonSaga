// 行動AI（仕様書 08.02〜08.08）の受入の試験。各節の「受入条件案」のうち、いまの実装（DEC-196・202・208）で外から確かめられるものを確かめる。
// 採用していない案（同順位の規則・緊急時の優先・判定不能の三値・経路の再探索など）は、ここでは確かめない（DEC-208 ほか）。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "HAL/IConsoleManager.h"
#include "Misc/ScopeExit.h"
#include "Engine/World.h"
#include "EvsBehavior.h"
#include "EvsUnitSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsAcceptTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	FEvsBehaviorBlock AcceptIf(int32 Id, EEvsCondition Condition, float Param, TArray<int32> Then, TArray<int32> Else)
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

	FEvsBehaviorBlock AcceptAction(int32 Id, EEvsAction Action)
	{
		FEvsBehaviorBlock Block;
		Block.Id = Id;
		Block.Kind = EEvsBlockKind::Action;
		Block.Action = Action;
		return Block;
	}

	// 条件 1 つだけのプログラム（成り立てば攻撃、成り立たなければ待機）。
	bool CompileOne(EEvsCondition Condition, float Param, FEvsCompiledProgram& Out)
	{
		FEvsBehaviorProgram Program;
		Program.Name = TEXT("accept_one");
		Program.Root = { 1 };
		Program.Blocks = { AcceptIf(1, Condition, Param, { 2 }, { 3 }), AcceptAction(2, EEvsAction::AttackNearest), AcceptAction(3, EEvsAction::HoldPosition) };
		TArray<FString> Errors;
		return EvsBehavior::Compile(Program, Out, Errors);
	}

	bool Holds(const FEvsCompiledProgram& Program, const FEvsBehaviorInput& Input)
	{
		return EvsBehavior::Evaluate(Program, Input).Action == EEvsAction::AttackNearest;
	}

	bool ErrorsMention(const TArray<FString>& Errors, const TCHAR* Text)
	{
		return Errors.ContainsByPredicate([Text](const FString& Error) { return Error.Contains(Text); });
	}
}

// 08.08.01（境界値での真偽）・08.08.03（内側だけ偽になる分岐）・08.08.04（同じ入力の再評価）・08.03.01（同じ設定から同じ順位）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsBehaviorAcceptanceTest, "Evs.Mass.Behavior.Acceptance", EvsAcceptTestFlags)
bool FEvsBehaviorAcceptanceTest::RunTest(const FString& Parameters)
{
	// (1) 境界値：「以内」は境目を含み、「未満」は含まない。「以上」は境目を含む（仕様書/実装仕様/全体骨格.md「行動ブロックの型」）。
	FEvsCompiledProgram P;
	if (TestTrue(TEXT("(1) 敵が 5m 以内のプログラムを変換できる"), CompileOne(EEvsCondition::EnemyWithin, 5.f, P)))
	{
		FEvsBehaviorInput In;
		In.bHasEnemy = true;
		In.EnemyDistanceCm = 500.f;
		TestTrue(TEXT("(1) 敵がちょうど 5m なら「5m 以内」は成り立つ"), Holds(P, In));
		In.EnemyDistanceCm = 500.5f;
		TestFalse(TEXT("(1) 敵が 5m を少し超えたら成り立たない"), Holds(P, In));
		In.bHasEnemy = false;
		In.EnemyDistanceCm = 0.f;
		TestFalse(TEXT("(1) 敵がいなければ、距離の値が 0 でも成り立たない"), Holds(P, In));
	}
	if (TestTrue(TEXT("(1) 自分の体力が 50% 未満のプログラムを変換できる"), CompileOne(EEvsCondition::SelfHpBelow, 50.f, P)))
	{
		FEvsBehaviorInput In;
		In.SelfHpPct = 50.f;
		TestFalse(TEXT("(1) 体力がちょうど 50% なら「50% 未満」は成り立たない"), Holds(P, In));
		In.SelfHpPct = 49.9f;
		TestTrue(TEXT("(1) 49.9% なら成り立つ"), Holds(P, In));
	}
	if (TestTrue(TEXT("(1) 味方の体力が 30% 未満のプログラムを変換できる"), CompileOne(EEvsCondition::AllyHpBelow, 30.f, P)))
	{
		FEvsBehaviorInput In;
		In.WeakestAllyHpPct = 30.f;
		TestFalse(TEXT("(1) 味方がちょうど 30% なら成り立たない"), Holds(P, In));
		In.WeakestAllyHpPct = 29.f;
		TestTrue(TEXT("(1) 29% なら成り立つ"), Holds(P, In));
	}
	if (TestTrue(TEXT("(1) 自分の MP が 20% 未満のプログラムを変換できる"), CompileOne(EEvsCondition::SelfMpBelow, 20.f, P)))
	{
		FEvsBehaviorInput In;
		In.SelfMpPct = 20.f;
		TestFalse(TEXT("(1) MP がちょうど 20% なら成り立たない"), Holds(P, In));
		In.SelfMpPct = 0.f;
		TestTrue(TEXT("(1) MP 0% なら成り立つ"), Holds(P, In));
		In.SelfMpPct = -1.f;
		TestFalse(TEXT("(1) MP を持たない人（-1）では成り立たない（未観測の値を有利に補わない）"), Holds(P, In));
	}
	if (TestTrue(TEXT("(1) 10m 以内の敵が 3 人以上のプログラムを変換できる"), CompileOne(EEvsCondition::EnemiesAtLeast, 3.f, P)))
	{
		FEvsBehaviorInput In;
		In.EnemiesNear = 3;
		TestTrue(TEXT("(1) ちょうど 3 人なら「3 人以上」は成り立つ"), Holds(P, In));
		In.EnemiesNear = 2;
		TestFalse(TEXT("(1) 2 人なら成り立たない"), Holds(P, In));
	}

	// (2) 入れ子：外が真で内が偽のときは内の else へ、外が偽のときは外の else へ。行き着いたブロックの ID で照合できる。
	FEvsBehaviorProgram Nested;
	Nested.Name = TEXT("accept_nested");
	Nested.Root = { 1, 9 };
	Nested.Blocks = {
		AcceptIf(1, EEvsCondition::EnemyWithin, 10.f, { 2 }, { 5 }),
		AcceptIf(2, EEvsCondition::SelfHpBelow, 30.f, { 3 }, { 4 }),
		AcceptAction(3, EEvsAction::Retreat),
		AcceptAction(4, EEvsAction::AttackNearest),
		AcceptIf(5, EEvsCondition::AllyHpBelow, 50.f, { 6 }, {}),
		AcceptAction(6, EEvsAction::HealWeakestAlly),
		AcceptAction(9, EEvsAction::FollowLeader),
	};
	FEvsCompiledProgram NestedCompiled;
	TArray<FString> Errors;
	if (TestTrue(TEXT("(2) 入れ子のプログラムを変換できる"), EvsBehavior::Compile(Nested, NestedCompiled, Errors)))
	{
		FEvsBehaviorInput In;
		In.bHasEnemy = true;
		In.EnemyDistanceCm = 300.f;
		In.SelfHpPct = 80.f;
		FEvsBehaviorResult R = EvsBehavior::Evaluate(NestedCompiled, In);
		TestTrue(TEXT("(2) 外が真・内が偽 → 内の else（ブロック 4 の攻撃）"), R.Action == EEvsAction::AttackNearest && R.BlockId == 4);
		In.SelfHpPct = 10.f;
		R = EvsBehavior::Evaluate(NestedCompiled, In);
		TestTrue(TEXT("(2) 外も内も真 → 内の then（ブロック 3 の下がる）"), R.Action == EEvsAction::Retreat && R.BlockId == 3);
		In.bHasEnemy = false;
		In.WeakestAllyHpPct = 20.f;
		R = EvsBehavior::Evaluate(NestedCompiled, In);
		TestTrue(TEXT("(2) 外が偽 → 外の else の中（ブロック 6 の回復）"), R.Action == EEvsAction::HealWeakestAlly && R.BlockId == 6);
		In.WeakestAllyHpPct = 100.f;
		R = EvsBehavior::Evaluate(NestedCompiled, In);
		TestTrue(TEXT("(2) 外が偽で、else の中も偽 → 次の最上位のブロック（ブロック 9 の追従）"), R.Action == EEvsAction::FollowLeader && R.BlockId == 9);

		// (3) 同じ入力の再評価は同じ結果になる（評価は人物の状態を変えない。Evaluate は入力を const で受ける）。
		In.bHasEnemy = true;
		In.SelfHpPct = 10.f;
		const FEvsBehaviorResult First = EvsBehavior::Evaluate(NestedCompiled, In);
		bool bSame = true;
		for (int32 Repeat = 0; Repeat < 100; ++Repeat)
		{
			const FEvsBehaviorResult Again = EvsBehavior::Evaluate(NestedCompiled, In);
			bSame &= Again.Action == First.Action && Again.BlockId == First.BlockId && Again.SkippedUnsupported == First.SkippedUnsupported;
		}
		TestTrue(TEXT("(3) 同じ入力を 100 回評価しても、行動と選んだブロックが同じ"), bSame);

		// (4) 同じ設定から変換し直しても、同じ結果になる（ある人の設定の変更が別のプログラムへ混ざらない）。
		FEvsCompiledProgram Again;
		TArray<FString> AgainErrors;
		EvsBehavior::Compile(Nested, Again, AgainErrors);
		FEvsBehaviorProgram Other = Nested;
		Other.Name = TEXT("accept_other");
		Other.Blocks[3].Action = EEvsAction::HoldPosition;	// 別の人のプログラムだけ、ブロック 4 を待機に変える
		FEvsCompiledProgram OtherCompiled;
		EvsBehavior::Compile(Other, OtherCompiled, AgainErrors);
		In.SelfHpPct = 80.f;
		TestEqual(TEXT("(4) 変換し直したプログラムは同じ行動を選ぶ"), EvsBehavior::Evaluate(Again, In).Action, EEvsAction::AttackNearest);
		TestEqual(TEXT("(4) 別のプログラムの変更は、そのプログラムだけに効く"), EvsBehavior::Evaluate(OtherCompiled, In).Action, EEvsAction::HoldPosition);
		TestEqual(TEXT("(4) 元のプログラムは変わらない"), EvsBehavior::Evaluate(NestedCompiled, In).Action, EEvsAction::AttackNearest);
	}

	// (5) 不正なつなぎ方は、どのブロックかの ID 付きで報告し、黙って削らない（08.08.01・08.08.03）。
	{
		FEvsBehaviorProgram Bad = Nested;
		Bad.Blocks[1].Then = { 77 };
		TArray<FString> BadErrors;
		FEvsCompiledProgram Out;
		TestFalse(TEXT("(5) 存在しないブロックへのつなぎは拒否する"), EvsBehavior::Compile(Bad, Out, BadErrors));
		TestTrue(TEXT("(5) 報告に、つないだブロック 2 と、無いブロック 77 の ID が出る"), ErrorsMention(BadErrors, TEXT("ブロック 2")) && ErrorsMention(BadErrors, TEXT("77")));
	}
	{
		FEvsBehaviorProgram Bad = Nested;
		Bad.Blocks[1].Else = { 1 };
		TArray<FString> BadErrors;
		FEvsCompiledProgram Out;
		TestFalse(TEXT("(5) 循環は拒否する"), EvsBehavior::Compile(Bad, Out, BadErrors));
		TestTrue(TEXT("(5) 循環の報告にブロックの ID が出る"), ErrorsMention(BadErrors, TEXT("循環")));
	}
	{
		FEvsBehaviorProgram Bad = Nested;
		Bad.Blocks[2].Then = { 4 };
		TArray<FString> BadErrors;
		FEvsCompiledProgram Out;
		TestFalse(TEXT("(5) 行動ブロックに子を付けるつなぎは拒否する"), EvsBehavior::Compile(Bad, Out, BadErrors));
		TestTrue(TEXT("(5) その報告に、行動ブロック 3 の ID が出る"), ErrorsMention(BadErrors, TEXT("行動ブロック 3")));
	}
	return true;
}

// 04.01（範囲内の敵候補）・04.03（標的が倒れた直後）：味方は攻撃の対象にならない。標的が倒れたら、残る敵を選び直して攻める。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsBehaviorTargetLostTest, "Evs.Mass.Sim.TargetLost", EvsAcceptTestFlags)
bool FEvsBehaviorTargetLostTest::RunTest(const FString& Parameters)
{
	IConsoleVariable* AutoBuild = IConsoleManager::Get().FindConsoleVariable(TEXT("evs.Scenario.AutoBuild"));
	const int32 SavedAutoBuild = AutoBuild ? AutoBuild->GetInt() : 1;
	if (AutoBuild)
	{
		AutoBuild->Set(0);
	}
	ON_SCOPE_EXIT
	{
		if (AutoBuild)
		{
			AutoBuild->Set(SavedAutoBuild);
		}
	};
	FTestWorldWrapper Wrapper;
	if (!TestTrue(TEXT("試験用のワールドを開始できる"), Wrapper.CreateTestWorld(EWorldType::Game) && Wrapper.BeginPlayInTestWorld()))
	{
		Wrapper.ForwardErrorMessages(this);
		return false;
	}
	ON_SCOPE_EXIT
	{
		Wrapper.EndPlayInTestWorld();
		Wrapper.DestroyTestWorld(true);
	};
	UWorld* World = Wrapper.GetTestWorld();
	UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("人物のサブシステムがある"), Units))
	{
		return false;
	}
	auto Register = [Units](const TCHAR* Name, EEvsAction Action)
	{
		FEvsBehaviorProgram Program;
		Program.Name = Name;
		Program.Root = { 1 };
		Program.Blocks = { AcceptAction(1, Action) };
		TArray<FString> Errors;
		return Units->RegisterBehaviorProgram(Program, Errors);
	};
	const int32 AttackIndex = Register(TEXT("accept_attack"), EEvsAction::AttackNearest);
	const int32 IdleIndex = Register(TEXT("accept_idle"), EEvsAction::HoldPosition);
	if (!TestTrue(TEXT("行動プログラムを登録できる"), AttackIndex != INDEX_NONE && IdleIndex != INDEX_NONE))
	{
		return false;
	}
	auto Spawn = [Units](EEvsTeam Team, const FVector& Location, int32 Behavior, float Hp, float Attack)
	{
		FEvsUnitSpawnParams Params;
		Params.Team = Team;
		Params.Location = Location;
		Params.MaxHp = Hp;
		Params.Attack = Attack;
		Params.Defense = 0.f;
		Params.RangeCm = 150.f;
		Params.IntervalSec = 0.5f;
		Params.SpeedCm = 450.f;
		Params.RadiusCm = 40.f;
		Params.AggroCm = 3000.f;
		Params.BehaviorIndex = Behavior;
		return Units->SpawnUnit(Params);
	};
	// 攻める人のすぐ横に味方（待機）。近い敵は弱く（1 回で倒れる）、遠い敵は硬い。
	const int32 Striker = Spawn(EEvsTeam::Ally, FVector(0.0, 0.0, 0.0), AttackIndex, 100.f, 50.f);
	const int32 Friend = Spawn(EEvsTeam::Ally, FVector(0.0, 120.0, 0.0), IdleIndex, 100.f, 0.f);
	const int32 Weak = Spawn(EEvsTeam::Enemy, FVector(300.0, 0.0, 0.0), IdleIndex, 20.f, 0.f);
	const int32 Tough = Spawn(EEvsTeam::Enemy, FVector(-900.0, 0.0, 0.0), IdleIndex, 100000.f, 0.f);
	float Hp = 0.f, MaxHp = 0.f;
	for (int32 Frame = 0; Frame < 60 * 6; ++Frame)
	{
		Wrapper.TickTestWorld(1.f / 60.f);
	}
	const bool bWeakGone = !Units->GetUnitHealth(Weak, Hp, MaxHp) || Hp <= 0.f;
	TestTrue(TEXT("近い弱い敵を先に倒す"), bWeakGone);
	float ToughHp = 0.f;
	Units->GetUnitHealth(Tough, ToughHp, MaxHp);
	TestTrue(FString::Printf(TEXT("標的が倒れた後、残る敵を選び直して攻める（硬い敵の体力 %.0f / %.0f）"), ToughHp, MaxHp), ToughHp < MaxHp);
	float FriendHp = 0.f;
	TestTrue(TEXT("すぐ横の味方は攻撃の対象にならない（体力が減らない）"), Units->GetUnitHealth(Friend, FriendHp, MaxHp) && FriendHp >= 100.f);
	FVector StrikerAt;
	Units->GetUnitLocation(Striker, StrikerAt);
	TestTrue(FString::Printf(TEXT("倒れた敵の所に留まらず、残る敵の方へ動いた（x %.0f）"), StrikerAt.X), StrikerAt.X < -300.0);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
