#pragma once

#include "CoreMinimal.h"
#include "EvsPaperUnfold.h"

// 紙の地図を開く一連の流れ：三人称のカメラが主人公の目の位置へ寄る → 紙が開く → 紙をたたむ → カメラが元の位置へ戻る
// （仕様書 14.08.04・決定記録 DEC-246 の続き。利用者の指示 2026-12-06）。
// 純粋な計算だけ（カメラの部品・世界に依存しない）。実際のカメラへの反映は EvsPaperCameraRig が行う。
// 数値はすべて【仮】。

struct ELVATONSAGA_API FEvsPaperSceneSettings
{
	float MoveSec = 0.6f;			// カメラが三人称と目の位置の間を動く時間【仮】
	float EyeHeightCm = 72.f;		// 主人公の中心（カプセルの中心）から目までの高さ［cm］【仮】
	float EyeForwardCm = 12.f;		// 目の位置を、主人公の向きへ少し前へ出す量［cm］【仮】
	float EyePitchDeg = -6.f;		// 着いたときの目線の上下（負で少し下向き。紙を見下ろす）【仮】
	float HideBodyBlend = 0.97f;	// カメラの動きがここまで進んだら、主人公の体を隠す（目の位置へほぼ着いたとき）
	FEvsPaperUnfoldSettings Unfold;
};

enum class EEvsPaperScenePhase : uint8
{
	Idle,		// 何もしていない（カメラは通常どおり）
	MovingIn,	// カメラが目の位置へ寄っている
	Paper,		// 目の位置にいて、紙が開く・開いた・たたむ
	MovingOut,	// カメラが元の位置へ戻っている
};

struct ELVATONSAGA_API FEvsPaperSceneState
{
	EEvsPaperScenePhase Phase = EEvsPaperScenePhase::Idle;
	float CameraBlend = 0.f;	// 0（三人称）〜 1（目の位置）
	FEvsPaperUnfoldState Unfold;
};

struct ELVATONSAGA_API FEvsPaperCameraPose
{
	FVector Location = FVector::ZeroVector;
	FQuat Rotation = FQuat::Identity;
};

namespace EvsPaperScene
{
	// 時間を進める。bWantOpen が真なら開く向き。
	// 紙はカメラが着いてから開き始め、カメラは紙をたたみきってから戻り始める。途中で向きが変わったら、いまの進みから逆へ進む。
	ELVATONSAGA_API void Step(FEvsPaperSceneState& State, bool bWantOpen, float DeltaSec, const FEvsPaperSceneSettings& Settings);

	// 三人称のときのカメラ：支点から、見ている向きの後ろへ腕の長さだけ離れる。
	ELVATONSAGA_API FEvsPaperCameraPose ThirdPersonPose(const FVector& Pivot, const FRotator& ControlRotation, float ArmLengthCm);

	// 一人称のときのカメラ：主人公の中心から、目の高さ・少し前。向きは主人公の向き（左右）と設定の上下。
	ELVATONSAGA_API FEvsPaperCameraPose EyePose(const FVector& HeroCenter, float HeroYawDeg, const FEvsPaperSceneSettings& Settings);

	// 2 つの姿勢の間（Blend 0 で A、1 で B。出だしと終わりがゆるやか。位置は直線、向きは球面補間）。
	ELVATONSAGA_API FEvsPaperCameraPose BlendPose(const FEvsPaperCameraPose& A, const FEvsPaperCameraPose& B, float Blend);

	// 主人公の体を隠すか（目の位置へほぼ着いているあいだだけ）。
	ELVATONSAGA_API bool ShouldHideBody(const FEvsPaperSceneState& State, const FEvsPaperSceneSettings& Settings);
}
