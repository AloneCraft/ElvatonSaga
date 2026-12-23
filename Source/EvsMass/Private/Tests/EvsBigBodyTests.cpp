// 大きい体の敵（中ボス。DEC-423）の試験。体の表面で触れる・大勢が体の外へ押し出される・範囲の攻撃が体の端に当たる。
// 注意：同じ名前の入れ物が他の試験のファイルとぶつからないよう（まとめ読み込みのため）、このファイルの補助には Bb の頭を付ける。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "HAL/IConsoleManager.h"
#include "Engine/World.h"
#include "EvsCombatMath.h"
#include "EvsUnitSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	// 場面を組み立てない素のゲーム用ワールド（人物の処理だけが動く）。
	struct FBbWorld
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

		~FBbWorld()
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

	FEvsUnitSpawnParams BbUnit(EEvsTeam Team, const FVector& Location, float RadiusCm, float SpeedCm = 0.f)
	{
		FEvsUnitSpawnParams P;
		P.Team = Team;
		P.Location = Location;
		P.MaxHp = 100000.f;
		P.Attack = 60.f;
		P.SpeedCm = SpeedCm;
		P.RadiusCm = RadiusCm;
		P.BehaviorIndex = INDEX_NONE;
		return P;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMassBigBodyTest, "Evs.Mass.Sim.BigBody", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FEvsMassBigBodyTest::RunTest(const FString& Parameters)
{
	constexpr float Big = 480.f;
	const FVector Center(1000.0, 0.0, 0.0);
	TestTrue(TEXT("普通の体では、触れる点は中心のまま"), EvsCombat::TouchPoint(FVector::ZeroVector, Center, 72.f).Equals(Center));
	TestTrue(TEXT("大きい体では、触れる点が手前へ寄る（1000 - (480 - 90)）"), EvsCombat::TouchPoint(FVector::ZeroVector, Center, Big).Equals(FVector(610.0, 0.0, 0.0), 0.01));
	TestTrue(TEXT("体の中にいるときは、中心の側のすぐ近くの点"), EvsCombat::TouchPoint(FVector(900.0, 0.0, 0.0), Center, Big).Equals(FVector(902.0, 0.0, 0.0), 0.01));

	FBbWorld World;
	if (!TestTrue(TEXT("試験の世界を作れる"), World.Start()))
	{
		return false;
	}
	UEvsUnitSubsystem* Units = World.Units();
	const int32 BigId = Units->SpawnUnit(BbUnit(EEvsTeam::Enemy, Center, Big));
	const int32 AllyId = Units->SpawnUnit(BbUnit(EEvsTeam::Ally, Center - FVector(300.0, 0.0, 0.0), 40.f, 380.f));	// 体の中に出す
	World.Tick(2);

	int32 Found = 0;
	FVector At;
	TestTrue(TEXT("中心から 5.1m でも、体に触れる（1.3m の内）"), Units->FindNearestUnit(Center - FVector(510.0, 0.0, 0.0), 130.f, EEvsTeam::Enemy, Found, At) && Found == BigId);
	TestFalse(TEXT("中心から 5.5m では、まだ触れない"), Units->FindNearestUnit(Center - FVector(550.0, 0.0, 0.0), 130.f, EEvsTeam::Enemy, Found, At));
	TArray<FVector> Near;
	Units->FindUnitsInRadius(Center - FVector(470.0, 0.0, 0.0), 90.f, EEvsTeam::Enemy, Near);
	TestEqual(TEXT("中心から 4.7m で、体に当たって止まる"), Near.Num(), 1);

	float Before = 0.f, After = 0.f, Max = 0.f;
	Units->GetUnitHealth(BigId, Before, Max);
	Units->QueueAreaAttack(Center - FVector(530.0, 0.0, 0.0), 70.f, EEvsTeam::Ally, 60.f, AllyId);
	World.Tick(3);
	Units->GetUnitHealth(BigId, After, Max);
	TestTrue(TEXT("体の端への攻撃が当たる（中心から 5.3m・範囲 0.7m）"), After < Before);

	World.Tick(300);
	FVector Ally, Boss;
	Units->GetUnitLocation(AllyId, Ally);
	Units->GetUnitLocation(BigId, Boss);
	const double Gap = FVector::Dist2D(Ally, Boss);
	TestTrue(FString::Printf(TEXT("体の中にいた仲間が、体の外まで押し出される（%.0fcm）"), Gap), Gap >= Big + 20.0);
	return true;
}

#endif
