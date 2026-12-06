#include "EvsPaperScene.h"

void EvsPaperScene::Step(FEvsPaperSceneState& State, bool bWantOpen, float DeltaSec, const FEvsPaperSceneSettings& Settings)
{
	// カメラは、開きたいとき、または紙がまだ出ている（たたみ終えていない）間は目の位置にいたい。
	const bool bCameraWantsIn = bWantOpen || State.Unfold.Progress > 0.f;
	if (DeltaSec > 0.f)
	{
		const float Rate = DeltaSec / FMath::Max(0.01f, Settings.MoveSec);
		State.CameraBlend = FMath::Clamp(State.CameraBlend + (bCameraWantsIn ? Rate : -Rate), 0.f, 1.f);
	}
	// 紙は、開きたくて、カメラが着いているときだけ開く向き。
	const bool bPaperWantsOpen = bWantOpen && State.CameraBlend >= 1.f;
	EvsPaperUnfold::Step(State.Unfold, bPaperWantsOpen, DeltaSec, Settings.Unfold);

	const bool bPaperOut = bWantOpen || State.Unfold.Progress > 0.f;
	if (State.CameraBlend <= 0.f && !bPaperOut)
	{
		State.Phase = EEvsPaperScenePhase::Idle;
	}
	else if (State.CameraBlend >= 1.f && bPaperOut)
	{
		State.Phase = EEvsPaperScenePhase::Paper;
	}
	else if (bPaperOut)
	{
		State.Phase = EEvsPaperScenePhase::MovingIn;
	}
	else
	{
		State.Phase = EEvsPaperScenePhase::MovingOut;
	}
}

FEvsPaperCameraPose EvsPaperScene::ThirdPersonPose(const FVector& Pivot, const FRotator& ControlRotation, float ArmLengthCm)
{
	FEvsPaperCameraPose Pose;
	Pose.Location = Pivot - ControlRotation.Vector() * ArmLengthCm;
	Pose.Rotation = ControlRotation.Quaternion();
	return Pose;
}

FEvsPaperCameraPose EvsPaperScene::EyePose(const FVector& HeroCenter, float HeroYawDeg, const FEvsPaperSceneSettings& Settings)
{
	const FRotator Facing(Settings.EyePitchDeg, HeroYawDeg, 0.f);
	FEvsPaperCameraPose Pose;
	Pose.Location = HeroCenter + FVector(0.0, 0.0, Settings.EyeHeightCm) + FRotator(0.f, HeroYawDeg, 0.f).Vector() * Settings.EyeForwardCm;
	Pose.Rotation = Facing.Quaternion();
	return Pose;
}

FEvsPaperCameraPose EvsPaperScene::BlendPose(const FEvsPaperCameraPose& A, const FEvsPaperCameraPose& B, float Blend)
{
	const float T = FMath::SmoothStep(0.f, 1.f, FMath::Clamp(Blend, 0.f, 1.f));
	FEvsPaperCameraPose Pose;
	Pose.Location = FMath::Lerp(A.Location, B.Location, static_cast<double>(T));
	Pose.Rotation = FQuat::Slerp(A.Rotation, B.Rotation, T).GetNormalized();
	return Pose;
}

bool EvsPaperScene::ShouldHideBody(const FEvsPaperSceneState& State, const FEvsPaperSceneSettings& Settings)
{
	return State.CameraBlend >= Settings.HideBodyBlend;
}
