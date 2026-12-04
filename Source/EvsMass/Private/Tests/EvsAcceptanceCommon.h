#pragma once

// 受入の試験（EvsRangedMagicAcceptanceTests.cpp・EvsSenseAcceptanceTests.cpp）が共有する道具。
// UE の unity ビルドでは同じモジュールの cpp が 1 つにまとまるので、名前は EvsAcc の中に閉じ込め、ほかの試験ファイルの名前とぶつけない。
#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "HAL/IConsoleManager.h"
#include "Engine/World.h"
#include "EvsBehavior.h"
#include "EvsUnitSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsAcc
{
	// 場面を組み立てない素のゲーム用ワールド。人物の処理（Mass）だけが動く。
	struct FWorld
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

		~FWorld()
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

		// 1/60 秒ずつ Frames 回進める。
		void Tick(int32 Frames)
		{
			for (int32 Frame = 0; Frame < Frames; ++Frame)
			{
				Wrapper.TickTestWorld(1.f / 60.f);
			}
		}
	};

	// 1 つの行動だけのプログラム。
	inline FEvsBehaviorProgram OneAction(const TCHAR* Name, EEvsAction Action)
	{
		FEvsBehaviorBlock Block;
		Block.Id = 1;
		Block.Kind = EEvsBlockKind::Action;
		Block.Action = Action;
		FEvsBehaviorProgram Program;
		Program.Name = Name;
		Program.Root = { 1 };
		Program.Blocks = { Block };
		return Program;
	}

	// 「条件 Condition（値 Param）が成り立てば Then、そうでなければ Else」のプログラム。
	inline FEvsBehaviorProgram ConditionOr(const TCHAR* Name, EEvsCondition Condition, float Param, EEvsAction Then, EEvsAction Else)
	{
		FEvsBehaviorBlock If;
		If.Id = 1;
		If.Kind = EEvsBlockKind::If;
		If.Condition = Condition;
		If.Param = Param;
		If.Then = { 2 };
		If.Else = { 3 };
		FEvsBehaviorBlock ThenBlock;
		ThenBlock.Id = 2;
		ThenBlock.Kind = EEvsBlockKind::Action;
		ThenBlock.Action = Then;
		FEvsBehaviorBlock ElseBlock;
		ElseBlock.Id = 3;
		ElseBlock.Kind = EEvsBlockKind::Action;
		ElseBlock.Action = Else;
		FEvsBehaviorProgram Program;
		Program.Name = Name;
		Program.Root = { 1 };
		Program.Blocks = { If, ThenBlock, ElseBlock };
		return Program;
	}

	// 「敵が Meters［m］以内なら Then、そうでなければ Else」のプログラム。
	inline FEvsBehaviorProgram EnemyWithinOr(const TCHAR* Name, float Meters, EEvsAction Then, EEvsAction Else)
	{
		return ConditionOr(Name, EEvsCondition::EnemyWithin, Meters, Then, Else);
	}

	inline int32 Register(UEvsUnitSubsystem& Units, const FEvsBehaviorProgram& Program)
	{
		TArray<FString> Errors;
		return Units.RegisterBehaviorProgram(Program, Errors);
	}

	// 体の半径 40cm・体力 100・攻撃 10・守り 0・気づく距離 30m の人物（ゆらぎで 9〜11 の被害になる）。
	inline FEvsUnitSpawnParams Unit(EEvsTeam Team, double X, double Y, int32 Behavior)
	{
		FEvsUnitSpawnParams Params;
		Params.Team = Team;
		Params.Location = FVector(X, Y, 0.0);
		Params.MaxHp = 100.f;
		Params.Attack = 10.f;
		Params.Defense = 0.f;
		Params.RangeCm = 150.f;
		Params.IntervalSec = 1.f;
		Params.SpeedCm = 450.f;
		Params.RadiusCm = 40.f;
		Params.AggroCm = 3000.f;
		Params.BehaviorIndex = Behavior;
		return Params;
	}

	// 減った体力。人物が（倒れて）いなければ、とても大きな値。
	inline float HpLost(const UEvsUnitSubsystem& Units, int32 UnitId)
	{
		float Hp = 0.f;
		float MaxHp = 0.f;
		return Units.GetUnitHealth(UnitId, Hp, MaxHp) ? MaxHp - Hp : 1.0e9f;
	}

	inline float HpOf(const UEvsUnitSubsystem& Units, int32 UnitId)
	{
		float Hp = 0.f;
		float MaxHp = 0.f;
		return Units.GetUnitHealth(UnitId, Hp, MaxHp) ? Hp : -1.f;
	}

	inline FVector LocationOf(const UEvsUnitSubsystem& Units, int32 UnitId)
	{
		FVector Location = FVector::ZeroVector;
		Units.GetUnitLocation(UnitId, Location);
		return Location;
	}

	inline EEvsAction ActionOf(const UEvsUnitSubsystem& Units, int32 UnitId)
	{
		EEvsAction Action = EEvsAction::None;
		int32 BlockId = 0;
		Units.GetUnitAction(UnitId, Action, BlockId);
		return Action;
	}

	inline bool InRange(float Value, float Low, float High)
	{
		return Value >= Low && Value <= High;
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS
