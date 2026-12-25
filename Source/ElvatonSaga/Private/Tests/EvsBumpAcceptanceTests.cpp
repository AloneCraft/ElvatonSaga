// 主人公の攻撃（体当たり。仕様書 07.02、DEC-201）の受入の試験。利用者の決定（2026-12-06）：主人公は敵の体に当たって止まる（すり抜けない）。
// 触れる距離 1.3m・間隔 0.45 秒・正面から 60 度以内は、いまの値で決める（原作の資料に値が無いので【仮】の印は残す）。
// 仲間と敵の防御は守りの値だけで、構える動作は無い（07.05）。回避は速さで外れる決まり（07.06、DEC-213。`Evs.Mass.Sim.*` が確かめる）。
// 確かめるのは外から見える結果だけ：歩く向き・主人公と敵の距離・攻撃の回数・敵の体力。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsGameFramework.h"
#include "EvsUnitSubsystem.h"
#include "EvsTestTiming.h"
#include "EvsTestParty.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsBumpAcceptance
{
	const EAutomationTestFlags BumpFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	FVector2D BumpAt(double DistCm, double AngleDeg)
	{
		const double Rad = FMath::DegreesToRadians(AngleDeg);
		return FVector2D(FMath::Cos(Rad), FMath::Sin(Rad)) * DistCm;
	}
}

// 07.02.01：間合いと向き（内側・境界・外側）、止まる距離と、敵の方へ進む分だけを消す決まり。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsBumpAcceptanceRulesTest, "Evs.Game.Bump.Acceptance.Rules", EvsBumpAcceptance::BumpFlags)
bool FEvsBumpAcceptanceRulesTest::RunTest(const FString& Parameters)
{
	using namespace EvsBumpAcceptance;
	const FVector2D Hero(0.0, 0.0);
	const FVector2D East(1.0, 0.0);
	// 間合い：触れる距離 1.3m の内側と境界は当たり、外側は当たらない。
	TestTrue(TEXT("1.29m は当たる"), EvsBump::IsBumping(Hero, East, BumpAt(129.0, 0.0)));
	TestTrue(TEXT("1.3m ちょうどは当たる"), EvsBump::IsBumping(Hero, East, BumpAt(EvsBump::ReachCm, 0.0)));
	TestFalse(TEXT("1.31m は当たらない"), EvsBump::IsBumping(Hero, East, BumpAt(131.0, 0.0)));
	// 向き：正面から 60 度以内は当たり、それより横は当たらない。
	TestTrue(TEXT("59 度は当たる"), EvsBump::IsBumping(Hero, East, BumpAt(100.0, 59.0)));
	TestFalse(TEXT("61 度は当たらない"), EvsBump::IsBumping(Hero, East, BumpAt(100.0, 61.0)));
	// 止まる距離は触れる距離より短い（押し続ければ攻撃が出続ける）。
	TestTrue(TEXT("止まる距離 0.9m は触れる距離 1.3m より短い"), EvsBump::BlockCm < EvsBump::ReachCm);

	// 止まる：正面の敵が止まる距離の中にいれば、前へは進まない。
	TestTrue(TEXT("正面 0.8m の敵へは進まない"), EvsBump::BlockMove(Hero, East, { BumpAt(80.0, 0.0) }).IsNearlyZero());
	TestTrue(TEXT("止まる距離の外（1m）の敵では、そのまま進む"), EvsBump::BlockMove(Hero, East, { BumpAt(100.0, 0.0) }).Equals(East));
	TestTrue(TEXT("敵から離れる向きは、そのまま"), EvsBump::BlockMove(Hero, -East, { BumpAt(80.0, 0.0) }).Equals(-East));
	// 横へずれる分は残る：斜め前の敵に当たっても、群れの縁に沿って動ける。
	const FVector2D Slide = EvsBump::BlockMove(Hero, FVector2D(1.0, 1.0).GetSafeNormal(), { BumpAt(80.0, 0.0) });
	TestTrue(FString::Printf(TEXT("斜めに歩けば、前へは止まり、横へは進む（%.2f, %.2f）"), Slide.X, Slide.Y), FMath::IsNearlyZero(Slide.X, 1e-6) && Slide.Y > 0.5);
	// 左右前の 2 体に挟まれれば、前へは進まない。
	const FVector2D Pinched = EvsBump::BlockMove(Hero, East, { BumpAt(80.0, 40.0), BumpAt(80.0, -40.0) });
	TestTrue(FString::Printf(TEXT("左右前の 2 体の間へは進まない（前へ %.2f）"), Pinched.X), Pinched.X <= 1e-6);
	return true;
}

// 07.02.01〜03 をゲームの中で：動かない敵へ歩き続けると、敵の手前で止まり（すり抜けない）、間隔ごとに攻撃して敵の体力が減る。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsBumpAcceptanceWorldTest, "Evs.Game.Bump.Acceptance.World", EvsBumpAcceptance::BumpFlags)
bool FEvsBumpAcceptanceWorldTest::RunTest(const FString& Parameters)
{
	using EvsTestTiming::FrameSec;
	FTestWorldWrapper Wrapper;
	if (!TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)) ||
		!TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithEveryone(Wrapper)))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	UWorld* World = Wrapper.GetTestWorld();
	UEvsUnitSubsystem* Units = World->GetSubsystem<UEvsUnitSubsystem>();
	const UEvsMasterDataSubsystem* Master = World->GetGameInstance()->GetSubsystem<UEvsMasterDataSubsystem>();
	int32 GruntIndex = INDEX_NONE;
	const FEvsUnitTypeDef* Grunt = Master ? Master->Get().FindUnitType(TEXT("enemy_grunt"), &GruntIndex) : nullptr;
	// 場面のデータの敵や物から遠い所（2km 先）の空中で確かめる（落ちないよう、飛ぶ動きで歩かせる）。
	const FVector Here(-200000.0, 200000.0, 5000.0);
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AEvsPlayerCharacter* Hero = World->SpawnActor<AEvsPlayerCharacter>(AEvsPlayerCharacter::StaticClass(), Here, FRotator::ZeroRotator, Params);
	AEvsPlayerController* Controller = World->SpawnActor<AEvsPlayerController>(AEvsPlayerController::StaticClass(), Here, FRotator::ZeroRotator, Params);
	if (!TestNotNull(TEXT("人物の仕組み"), Units) || !TestNotNull(TEXT("敵の種類 enemy_grunt"), Grunt) || !TestNotNull(TEXT("主人公"), Hero) || !TestNotNull(TEXT("操作役"), Controller))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	Controller->Possess(Hero);
	Controller->SetControlRotation(FRotator(-35.0, 0.0, 0.0));	// 東を向く
	Hero->GetCharacterMovement()->SetMovementMode(MOVE_Flying);
	Hero->GetCharacterMovement()->GravityScale = 0.f;
	// 主人公の 3m 東に、動かず攻めもしない、とても丈夫な敵。
	const FVector Feet = Hero->GetFeetLocation();
	FEvsUnitSpawnParams Enemy;
	Enemy.Team = EEvsTeam::Enemy;
	Enemy.TypeIndex = GruntIndex;
	Enemy.Location = Feet + FVector(300.0, 0.0, 0.0);
	Enemy.MaxHp = 1000000.f;
	Enemy.Attack = 0.f;
	Enemy.SpeedCm = 0.f;
	const int32 EnemyId = Units->SpawnUnit(Enemy);
	if (!TestTrue(TEXT("敵を出せる"), EnemyId != 0) || !TestTrue(TEXT("主人公が人物として登録されている"), Hero->GetUnitId() != 0))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	float HpBefore = 0.f;
	float MaxHp = 0.f;
	Units->GetUnitHealth(EnemyId, HpBefore, MaxHp);
	const int32 AttacksBefore = Hero->GetBumpAttackCount();
	// 3 秒、東へ歩き続ける（W を押し続けるのと同じ）。
	double ClosestCm = TNumericLimits<double>::Max();
	// 試験の操作役は手元の利用者につながっていないので、エンジンは歩く入力を体の動きに使わない。そこで、ゲームと同じ決まり
	// （近くの敵を探し、敵の方へ進む分を差し引く）で向きを決めて、主人公を毎コマ動かす。体当たりの判定は主人公の毎コマの処理（ゲームと同じ）。
	// 歩く入力が体の動きになる部分は、遊びの試験（Tools/playtest.bat の体当たりの段）が確かめる。
	const double WalkCmPerSec = AEvsPlayerCharacter::BaseWalkSpeedCm;
	for (float T = 0.f; T < 3.f; T += FrameSec)
	{
		Hero->MoveInput(FVector2D(0.0, 1.0));	// 「いま東へ歩いている」を体当たりの判定に渡す
		const FVector Now = Hero->GetFeetLocation();
		TArray<FVector> Near;
		Units->FindUnitsInRadius(Now, EvsBump::BlockCm, EEvsTeam::Enemy, Near);
		TArray<FVector2D> Near2D;
		for (const FVector& At : Near)
		{
			Near2D.Add(FVector2D(At));
		}
		const FVector2D Step = EvsBump::BlockMove(FVector2D(Now), EvsInput::MoveDirection(FVector2D(0.0, 1.0), 0.f), Near2D) * WalkCmPerSec * FrameSec;
		Hero->SetActorLocation(Hero->GetActorLocation() + FVector(Step.X, Step.Y, 0.0), false, nullptr, ETeleportType::TeleportPhysics);
		Wrapper.TickTestWorld(FrameSec);
		FVector EnemyAt;
		if (Units->GetUnitLocation(EnemyId, EnemyAt))
		{
			ClosestCm = FMath::Min(ClosestCm, FVector::Dist2D(Hero->GetFeetLocation(), EnemyAt));
		}
	}
	FVector EnemyAt;
	Units->GetUnitLocation(EnemyId, EnemyAt);
	const FVector End = Hero->GetFeetLocation();
	float HpAfter = 0.f;
	Units->GetUnitHealth(EnemyId, HpAfter, MaxHp);
	const int32 Attacks = Hero->GetBumpAttackCount() - AttacksBefore;
	AddInfo(FString::Printf(TEXT("敵までの距離 %.0fcm（いちばん近づいたとき %.0fcm）・攻撃 %d 回・敵の体力 %.0f → %.0f"), FVector::Dist2D(End, EnemyAt), ClosestCm, Attacks, HpBefore, HpAfter));
	TestTrue(TEXT("敵をすり抜けない（敵より東へ行かない）"), End.X < EnemyAt.X);
	TestTrue(FString::Printf(TEXT("敵の手前で止まる（いちばん近づいて %.0fcm。止まる距離 %.0fcm の少し内側まで）"), ClosestCm, EvsBump::BlockCm), ClosestCm >= EvsBump::BlockCm - 15.0 && ClosestCm <= EvsBump::ReachCm);
	TestTrue(FString::Printf(TEXT("押し続けると、繰り返し攻撃する（%d 回）"), Attacks), Attacks >= 3);
	TestTrue(FString::Printf(TEXT("攻撃は間隔 0.45 秒より速く重ならない（3 秒で %d 回）"), Attacks), Attacks <= FMath::CeilToInt32(3.f / AEvsPlayerCharacter::AttackIntervalSec) + 1);
	TestTrue(TEXT("敵の体力が減る"), HpAfter < HpBefore);

	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

#endif
