// カメラ（仕様書 15.05）の受入の試験。利用者の決定（2026-12-06）：上下は下向き 80 度〜上向き 30 度。壁や山が間に入れば主人公へ寄り、
// 無くなれば希望の距離へなめらかに戻る。視点を戻す操作（ホイールのクリック・右スティックの押し込み）で、主人公の後ろ・標準の高さへ 0.3 秒で戻り、
// 戻る途中でカメラを動かすと、戻るのをやめて手の操作に従う。
// 確かめるのは外から見える結果だけ：操作役の向き・腕の長さ（実際と希望）。
// 確かめない案：画面で見たなめらかさ（手での確認）、機器ごとの感度（設定のカメラの速さ 1 つ。DEC-188）、画角の変更（距離だけを変える）。
#include "Misc/AutomationTest.h"
#include "EvsTestTiming.h"
#include "EvsTestParty.h"
#include "Tests/AutomationCommon.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "EvsGameRules.h"
#include "EvsGameFramework.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsCameraAcceptance
{
	const EAutomationTestFlags Flags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
	using EvsTestTiming::FrameSec;	// 共通の刻み（EvsTestTiming.h）
}

// 15.05.01〜03 の決まり（ワールドに触れない関数）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsCameraAcceptanceRulesTest, "Evs.Game.Camera.Acceptance.Rules", EvsCameraAcceptance::Flags)
bool FEvsCameraAcceptanceRulesTest::RunTest(const FString& Parameters)
{
	using namespace EvsCameraAcceptance;
	// 上下の範囲：上下限の近くでも反転せず、範囲の外は端へ収める。0〜360 の値（330 は -30）も同じに扱う。
	TestEqual(TEXT("範囲の中はそのまま"), EvsCamera::ClampPitch(-35.f), -35.f);
	TestEqual(TEXT("下向き 89 度は 80 度へ"), EvsCamera::ClampPitch(-89.f), EvsCamera::PitchMin);
	TestEqual(TEXT("上向き 60 度は 30 度へ"), EvsCamera::ClampPitch(60.f), EvsCamera::PitchMax);
	TestEqual(TEXT("330 度は下向き 30 度"), EvsCamera::ClampPitch(330.f), -30.f);
	TestEqual(TEXT("271 度（下向き 89 度）は 80 度へ。上向きへ飛ばない"), EvsCamera::ClampPitch(271.f), EvsCamera::PitchMin);
	float Pitch = -70.f;
	float Previous = Pitch;
	bool bJumped = false;
	for (int32 Step = 0; Step < 40; ++Step)
	{
		Pitch = EvsCamera::ClampPitch(Pitch - 1.f);	// 下へ回し続ける
		bJumped |= Pitch > Previous;
		Previous = Pitch;
	}
	TestTrue(TEXT("下へ回し続けても 80 度で止まり、上へ飛ばない"), !bJumped && Pitch == EvsCamera::PitchMin);

	// 寄り引き：続けて回しても範囲を越えない。
	TestEqual(TEXT("通常の初期距離は 90cm"), EvsCamera::ArmDefaultCm, 90.f);
	float Desired = EvsCamera::ArmDefaultCm;
	for (int32 Notch = 0; Notch < 50; ++Notch)
	{
		Desired = EvsCamera::ZoomStep(Desired, 1.f);
	}
	TestEqual(TEXT("寄り続けても最短距離を下回らない"), Desired, EvsCamera::ArmMinCm);
	for (int32 Notch = 0; Notch < 50; ++Notch)
	{
		Desired = EvsCamera::ZoomStep(Desired, -1.f);
	}
	TestEqual(TEXT("引き続けても 40m より遠くならない"), Desired, EvsCamera::ArmMaxCm);
	TestEqual(TEXT("1 目盛りは 1.5m"), EvsCamera::ZoomStep(1100.f, 1.f), 950.f);

	// 壁：当たればすぐ手前まで寄り、無くなれば行き過ぎずに希望の距離へ戻る。
	TestEqual(TEXT("壁が 5m にあれば、すぐ 5m"), EvsCamera::NextArmLength(1100.f, 1100.f, 500.f, FrameSec), 500.f);
	TestEqual(TEXT("壁が希望より遠ければ、希望の距離"), EvsCamera::NextArmLength(1100.f, 1100.f, 2000.f, FrameSec), 1100.f);
	const float OneFrame = EvsCamera::NextArmLength(500.f, 1100.f, -1.f, FrameSec);
	TestTrue(TEXT("壁が無くなった次のコマは、少しだけ戻る（飛ばない）"), OneFrame > 500.f && OneFrame < 600.f);
	float Arm = 500.f;
	for (int32 Frame = 0; Frame < 120; ++Frame)
	{
		Arm = EvsCamera::NextArmLength(Arm, 1100.f, -1.f, FrameSec);
	}
	TestTrue(TEXT("2 秒で希望の距離へ戻り、行き過ぎない"), Arm <= 1100.f && Arm > 1099.f);
	TestEqual(TEXT("寄せたときは希望の距離へすぐ縮む"), EvsCamera::NextArmLength(1100.f, 950.f, -1.f, FrameSec), 950.f);

	// 視点を戻す：近い回り方で戻り、途中も上下は範囲の中。
	const FRotator Goal = EvsCamera::ResetTarget(170.f);
	TestTrue(TEXT("戻る先は主人公の向きと標準の高さ"), FMath::IsNearlyEqual(Goal.Yaw, 170.f) && FMath::IsNearlyEqual(Goal.Pitch, EvsCamera::DefaultPitch));
	const FRotator Start(10.f, -170.f, 0.f);
	const FRotator Half = EvsCamera::ResetStep(Start, Goal, 0.5f);
	TestTrue(FString::Printf(TEXT("-170 度から 170 度へは、180 度の側を回る（途中 %.1f 度）"), Half.Yaw), FMath::IsNearlyEqual(FMath::Abs(Half.Yaw), 180.f, 0.5f));
	const FRotator Done = EvsCamera::ResetStep(Start, Goal, 1.f);
	TestTrue(TEXT("終わりは戻る先と同じ"), FMath::IsNearlyEqual(Done.Yaw, 170.f, 0.01f) && FMath::IsNearlyEqual(Done.Pitch, EvsCamera::DefaultPitch, 0.01f));
	TestTrue(TEXT("1 を超えても戻る先で止まる"), EvsCamera::ResetStep(Start, Goal, 3.f).Equals(Done, 0.01f));
	return true;
}

// 15.05.01〜03 をゲームの中で：上下の範囲、壁で寄って戻る、視点を戻す途中で手で動かすとやめる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsCameraAcceptanceWorldTest, "Evs.Game.Camera.Acceptance.World", EvsCameraAcceptance::Flags)
bool FEvsCameraAcceptanceWorldTest::RunTest(const FString& Parameters)
{
	using namespace EvsCameraAcceptance;
	FTestWorldWrapper Wrapper;
	if (!TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)) ||
		!TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithEveryone(Wrapper)))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	UWorld* World = Wrapper.GetTestWorld();
	// 場面のデータの物から遠い所（2km 先）の空中で確かめる。
	const FVector Here(200000.0, -200000.0, 5000.0);
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AEvsPlayerCharacter* Hero = World->SpawnActor<AEvsPlayerCharacter>(AEvsPlayerCharacter::StaticClass(), Here, FRotator::ZeroRotator, Params);
	AEvsPlayerController* Controller = World->SpawnActor<AEvsPlayerController>(AEvsPlayerController::StaticClass(), Here, FRotator::ZeroRotator, Params);
	if (!TestNotNull(TEXT("主人公"), Hero) || !TestNotNull(TEXT("操作役"), Controller))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	Hero->GetCharacterMovement()->GravityScale = 0.f;	// 空中で落ちないように
	Controller->Possess(Hero);
	if (!TestTrue(TEXT("操作役が主人公を動かす"), Hero->GetController() == Controller))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	auto Tick = [&Wrapper](float Seconds)
	{
		for (float T = 0.f; T < Seconds; T += FrameSec)
		{
			Wrapper.TickTestWorld(FrameSec);
		}
	};

	// 上下の範囲：範囲の外の向きは、次のコマで端へ収まる。
	Controller->SetControlRotation(FRotator(60.0, 0.0, 0.0));
	Tick(FrameSec);
	TestTrue(FString::Printf(TEXT("上向き 60 度は 30 度へ（%.1f 度）"), FRotator::NormalizeAxis(Controller->GetControlRotation().Pitch)),
		FMath::IsNearlyEqual(FRotator::NormalizeAxis(Controller->GetControlRotation().Pitch), EvsCamera::PitchMax, 0.1f));
	Controller->SetControlRotation(FRotator(-89.0, 0.0, 0.0));
	Tick(FrameSec);
	TestTrue(TEXT("下向き 89 度は 80 度へ"), FMath::IsNearlyEqual(FRotator::NormalizeAxis(Controller->GetControlRotation().Pitch), EvsCamera::PitchMin, 0.1f));

	// カメラの希望距離の半分に壁を置く。壁を消すと、少しずつ希望の距離へ戻る。
	Controller->SetControlRotation(FRotator(0.0, 0.0, 0.0));
	Tick(0.2f);
	TestTrue(FString::Printf(TEXT("壁が無ければ希望の距離（%.0fcm）"), Hero->GetArmLength()), FMath::IsNearlyEqual(Hero->GetArmLength(), Hero->GetDesiredArmLength(), 1.f));
	const double WallCm = EvsCamera::ArmDefaultCm * 0.5;
	AStaticMeshActor* Wall = World->SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(), Here + FVector(-WallCm, 0.0, 60.0), FRotator::ZeroRotator, Params);
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (!TestNotNull(TEXT("壁を置ける"), Wall) || !TestNotNull(TEXT("箱の形を読める"), Cube))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	Wall->SetMobility(EComponentMobility::Movable);
	Wall->GetStaticMeshComponent()->SetStaticMesh(Cube);
	Wall->SetActorScale3D(FVector(0.2, 20.0, 20.0));	// 厚さ 20cm・幅と高さ 20m
	Wall->GetStaticMeshComponent()->SetCollisionProfileName(TEXT("BlockAll"));
	Tick(FrameSec * 2.f);
	const float Near = Hero->GetArmLength();
	TestTrue(FString::Printf(TEXT("壁の手前まですぐ寄る（%.0fcm）"), Near), Near < WallCm && Near > 0.f);
	TestEqual(TEXT("希望の距離は変わらない"), Hero->GetDesiredArmLength(), EvsCamera::ArmDefaultCm);
	Wall->Destroy();
	Tick(FrameSec);
	const float Step = Hero->GetArmLength();
	TestTrue(FString::Printf(TEXT("壁が無くなった直後は、少しだけ戻る（%.0fcm）"), Step), Step > Near && Step < Near + 100.f);
	Tick(2.f);
	TestTrue(FString::Printf(TEXT("2 秒で希望の距離へ戻る（%.0fcm）"), Hero->GetArmLength()), FMath::IsNearlyEqual(Hero->GetArmLength(), Hero->GetDesiredArmLength(), 1.f));

	// 寄り引き：続けて回しても範囲を越えない。
	for (int32 Notch = 0; Notch < 40; ++Notch)
	{
		Hero->ZoomInput(1.f);
	}
	TestEqual(TEXT("寄り続けても最短距離を下回らない"), Hero->GetDesiredArmLength(), EvsCamera::ArmMinCm);
	for (int32 Notch = 0; Notch < 40; ++Notch)
	{
		Hero->ZoomInput(-1.f);
	}
	TestEqual(TEXT("引き続けても 40m"), Hero->GetDesiredArmLength(), EvsCamera::ArmMaxCm);

	// 視点を戻す：主人公は東（0 度）を向く。カメラを横（120 度・上向き 10 度）へ向けてから戻すと、0.3 秒で後ろ・標準の高さ。
	Hero->SetActorRotation(FRotator(0.0, 0.0, 0.0));
	Controller->SetControlRotation(FRotator(10.0, 120.0, 0.0));
	Hero->BeginCameraReset();
	Tick(0.4f);
	const FRotator After = Controller->GetControlRotation();
	TestTrue(FString::Printf(TEXT("0.3 秒で後ろ・標準の高さへ戻る（左右 %.1f・上下 %.1f）"), FRotator::NormalizeAxis(After.Yaw), FRotator::NormalizeAxis(After.Pitch)),
		FMath::Abs(FRotator::NormalizeAxis(After.Yaw)) < 0.5f && FMath::IsNearlyEqual(FRotator::NormalizeAxis(After.Pitch), EvsCamera::DefaultPitch, 0.5f));
	TestFalse(TEXT("戻り終えたら、戻る途中ではない"), Hero->IsCameraResetting());

	// 戻る途中で手で動かす：戻るのをやめ、その後は手の操作に従う（戻り続けて取り合わない）。
	Hero->SetActorRotation(FRotator(0.0, 90.0, 0.0));	// 歩いて北を向いた
	Controller->SetControlRotation(FRotator(-35.0, -60.0, 0.0));
	Hero->BeginCameraReset();
	Tick(0.1f);
	const float Midway = FRotator::NormalizeAxis(Controller->GetControlRotation().Yaw);
	TestTrue(FString::Printf(TEXT("途中では、-60 度と 90 度の間（%.1f 度）"), Midway), Midway > -60.f && Midway < 90.f);
	Hero->LookInput(FVector2D(-1.0, 0.0));
	TestFalse(TEXT("手で動かすと、戻るのをやめる"), Hero->IsCameraResetting());
	const float Stopped = FRotator::NormalizeAxis(Controller->GetControlRotation().Yaw);
	Tick(0.5f);
	TestTrue(FString::Printf(TEXT("やめた後は北（90 度）へ戻り続けない（%.1f → %.1f 度）"), Stopped, FRotator::NormalizeAxis(Controller->GetControlRotation().Yaw)),
		FRotator::NormalizeAxis(Controller->GetControlRotation().Yaw) < 89.f);

	// 預かり：ほかの処理がカメラを預かる間は、腕の長さも上下の範囲も触らず、視点を戻す操作も始まらない。返せば決まりへ戻る。
	Hero->SetCameraHeld(true);
	Controller->SetControlRotation(FRotator(70.0, 0.0, 0.0));
	Hero->BeginCameraReset();
	Tick(0.2f);
	TestFalse(TEXT("預かっている間は、視点を戻す操作が始まらない"), Hero->IsCameraResetting());
	TestTrue(TEXT("預かっている間は、上下の範囲の外（上向き 70 度）でもそのまま"), FMath::IsNearlyEqual(FRotator::NormalizeAxis(Controller->GetControlRotation().Pitch), 70.f, 0.1f));
	Hero->SetCameraHeld(false);
	Tick(FrameSec);
	TestTrue(TEXT("返すと、上下は範囲の中（30 度）へ戻る"), FMath::IsNearlyEqual(FRotator::NormalizeAxis(Controller->GetControlRotation().Pitch), EvsCamera::PitchMax, 0.1f));

	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

// DEC-345：台本の場面の間は、カメラを手で動かせない。町の人との会話の間は動かせる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsCameraAcceptanceScriptLockTest, "Evs.Game.Camera.Acceptance.ScriptLock", EvsCameraAcceptance::Flags)
bool FEvsCameraAcceptanceScriptLockTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper Wrapper;
	if (!TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)) ||
		!TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithEveryone(Wrapper)))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	UWorld* World = Wrapper.GetTestWorld();
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const FVector Here(200000.0, -200000.0, 5000.0);
	AEvsGameMode* GameMode = World->GetAuthGameMode<AEvsGameMode>();
	AEvsPlayerCharacter* Hero = World->SpawnActor<AEvsPlayerCharacter>(AEvsPlayerCharacter::StaticClass(), Here, FRotator::ZeroRotator, Params);
	AEvsPlayerController* Controller = World->SpawnActor<AEvsPlayerController>(AEvsPlayerController::StaticClass(), Here, FRotator::ZeroRotator, Params);
	AEvsTalker* Villager = GameMode ? GameMode->FindTalker(TEXT("talker_a")) : nullptr;
	if (!TestNotNull(TEXT("進行役"), GameMode) || !TestNotNull(TEXT("主人公"), Hero) || !TestNotNull(TEXT("操作役"), Controller) || !TestNotNull(TEXT("仮の村人"), Villager))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	Controller->SetAsLocalPlayerController();	// 手元の遊び手でないと、エンジンが視点の入力を捨てる
	Controller->Possess(Hero);
	// カメラの操作を 1 回送り、向きへ足す量が入ったか。
	auto CanLook = [Hero, Controller]()
	{
		Controller->RotationInput = FRotator::ZeroRotator;
		Hero->LookInput(FVector2D(10.0, 0.0));
		const bool bMoved = !Controller->RotationInput.IsNearlyZero();
		Controller->RotationInput = FRotator::ZeroRotator;
		return bMoved;
	};
	TestTrue(TEXT("ふだんは動かせる"), CanLook());
	GameMode->SetSceneCameraAwayForTest(true);
	TestFalse(TEXT("台本がカメラを動かしている間は動かせない"), CanLook());
	GameMode->SetSceneCameraAwayForTest(false);
	TestTrue(TEXT("カメラが戻れば動かせる"), CanLook());

	const FVector Touch = Villager->GetActorLocation() - FVector(80.0, 0.0, 0.0);
	TestTrue(TEXT("町の人と話し始める"), GameMode->UpdateDialogue(Touch, FVector2D(1.0, 0.0)) && GameMode->IsDialogueOpen() && !GameMode->GetDialogueTalker().IsNone());
	TestTrue(TEXT("町の人との会話の間は動かせる"), CanLook());

	FEvsChapterLineDef Line;
	Line.Text = TEXT("鐘が鳴る。");
	GameMode->ShowScene({ Line });
	TestTrue(TEXT("場面の窓が開く（相手はいない）"), GameMode->IsDialogueOpen() && GameMode->GetDialogueTalker().IsNone());
	TestFalse(TEXT("場面の窓の間は、カメラが主人公の所にあっても動かせない"), CanLook());

	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

#endif
