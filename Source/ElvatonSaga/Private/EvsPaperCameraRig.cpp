#include "EvsPaperCameraRig.h"
#include "EvsGameFramework.h"
#include "Camera/CameraComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"

FEvsPaperCameraRig::~FEvsPaperCameraRig()
{
	Release();
}

void FEvsPaperCameraRig::Update(APlayerController* Controller, bool bWantOpen, float DeltaSec, float OpenLimit)
{
	Settings.Unfold.OpenLimit = OpenLimit;
	EvsPaperScene::Step(Scene, bWantOpen, DeltaSec, Settings);

	AEvsPlayerCharacter* Hero = Controller ? Cast<AEvsPlayerCharacter>(Controller->GetPawn()) : nullptr;
	if (bEngaged && (HeldHero.Get() != Hero || !Hero))
	{
		Release();	// 主人公が変わった・いなくなった：預かりを返す（段階はそのまま）
	}
	if (Scene.Phase == EEvsPaperScenePhase::Idle)
	{
		Release();
		return;
	}
	if (!Hero)
	{
		return;
	}
	if (!bEngaged)
	{
		Engage(Hero);
	}
	if (bEngaged)
	{
		Apply(Controller, Hero);
	}
}

void FEvsPaperCameraRig::Engage(AEvsPlayerCharacter* Hero)
{
	USpringArmComponent* Arm = Hero->FindComponentByClass<USpringArmComponent>();
	UCameraComponent* Camera = Hero->FindComponentByClass<UCameraComponent>();
	if (!Arm || !Camera)
	{
		return;	// カメラが無い：預からない（段階だけ進む）
	}
	HeldHero = Hero;
	HeldArm = Arm;
	HeldCamera = Camera;
	SavedCameraRelative = Camera->GetRelativeTransform();
	bSavedArmTick = Arm->IsComponentTickEnabled();
	bSavedHidden = Hero->IsHidden();
	Hero->SetCameraHeld(true);
	Arm->SetComponentTickEnabled(false);	// 預かっている間は、腕がカメラの位置を決めない
	bEngaged = true;
}

void FEvsPaperCameraRig::Apply(APlayerController* Controller, AEvsPlayerCharacter* Hero)
{
	USpringArmComponent* Arm = HeldArm.Get();
	UCameraComponent* Camera = HeldCamera.Get();
	if (!Arm || !Camera)
	{
		Release();
		return;
	}
	// 三人称の姿勢は、いまの支点・操作の向き・腕の長さ（ホイールで決めた距離）から毎コマ出す。これらは書き換えない。
	const FEvsPaperCameraPose Third = EvsPaperScene::ThirdPersonPose(Arm->GetComponentLocation(), Controller->GetControlRotation(), Arm->TargetArmLength);
	const FEvsPaperCameraPose Eye = EvsPaperScene::EyePose(Hero->GetActorLocation(), Hero->GetActorRotation().Yaw, Settings);
	FEvsPaperCameraPose Pose = EvsPaperScene::BlendPose(Third, Eye, Scene.CameraBlend);

	// 途中で壁を抜けないよう、目の位置（いつも開けている）からカメラの位置へ球を飛ばし、当たったらそこで止める。
	if (UWorld* World = Hero->GetWorld())
	{
		FCollisionQueryParams Params(SCENE_QUERY_STAT(EvsPaperCamera), false, Hero);
		FHitResult Hit;
		if (World->SweepSingleByChannel(Hit, Eye.Location, Pose.Location, FQuat::Identity, ECC_Camera, FCollisionShape::MakeSphere(12.f), Params))
		{
			Pose.Location = Hit.Location;
		}
	}
	Camera->SetWorldLocationAndRotation(Pose.Location, Pose.Rotation);
	Hero->SetActorHiddenInGame(EvsPaperScene::ShouldHideBody(Scene, Settings) ? true : bSavedHidden);
}

void FEvsPaperCameraRig::Release()
{
	if (!bEngaged)
	{
		return;
	}
	bEngaged = false;
	if (UCameraComponent* Camera = HeldCamera.Get())
	{
		Camera->SetRelativeTransform(SavedCameraRelative);
	}
	if (USpringArmComponent* Arm = HeldArm.Get())
	{
		Arm->SetComponentTickEnabled(bSavedArmTick);	// 腕の更新が、次のコマから元の三人称の位置を決める
	}
	if (AEvsPlayerCharacter* Hero = HeldHero.Get())
	{
		Hero->SetActorHiddenInGame(bSavedHidden);
		Hero->SetCameraHeld(false);
	}
	HeldHero.Reset();
	HeldArm.Reset();
	HeldCamera.Reset();
}
