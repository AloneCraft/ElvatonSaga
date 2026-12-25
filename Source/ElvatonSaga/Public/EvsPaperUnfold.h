#pragma once

#include "CoreMinimal.h"

// 紙の地図を「一人称で広げる」見せ方の計算（仕様書 14.08.04・決定記録 DEC-195・246）。
// 純粋な計算だけ（エンジンの絵の部品に依存しない）。画面に出すのは SEvsPaperSheet（EvsPaperSheetWidget）。
// 長さの単位は「画面の短い辺を 1 とした長さ」。画面の中心が原点、+X が右、+Y が下。
// 数値はすべて【仮】（見た目を見て利用者が決める）。

struct ELVATONSAGA_API FEvsPaperUnfoldSettings
{
	float DurationSec = 0.5f;		// 開く・閉じるにかかる時間【仮】
	float RestHeight = 0.86f;		// 開ききったときの紙の高さ（画面の短い辺に対する割合）【仮】。画面の大部分を占めるが、いっぱいにはしない
	float CameraDistance = 2.5f;	// 紙の大きさを 1 として、目から紙までの距離【仮】。小さいほど遠近が強い
	float TiltYawDeg = 4.f;			// 開いた紙の左右の傾き（正で右の縁が奥へ）【仮】
	float TiltPitchDeg = 7.f;		// 開いた紙の前後の傾き（正で上の縁が奥へ）【仮】
	float LiftFraction = 0.30f;		// 開き始めの位置の低さ（紙の高さに対する割合。下から持ち上がる）【仮】
	float BreathDeg = 0.35f;		// 息づかいの揺れの大きさ［度］【仮】
	float BreathPeriodSec = 4.5f;	// 息づかいの 1 周期［秒］【仮】
	float DimMax = 0.62f;			// 後ろの景色を暗くする濃さ（0〜1）【仮】
};

enum class EEvsPaperUnfoldPhase : uint8
{
	Closed,		// 出ていない
	Opening,	// 開いている途中
	Open,		// 開ききった
	Closing,	// 閉じている途中
};

struct ELVATONSAGA_API FEvsPaperUnfoldState
{
	EEvsPaperUnfoldPhase Phase = EEvsPaperUnfoldPhase::Closed;
	float Progress = 0.f;	// 0（たたんだ）〜 1（開ききった）
	float Clock = 0.f;		// 出ている間に進む時計［秒］（息づかい用）
};

// ある瞬間の紙の姿勢。
struct ELVATONSAGA_API FEvsPaperPose
{
	float WidthScale = 0.f;		// 横の大きさ（開ききりで RestHeight）
	float HeightScale = 0.f;	// 縦の大きさ（0 から伸びて、開ききりで RestHeight）
	float OffsetY = 0.f;		// 縦の位置のずれ（正で下）
	float YawDeg = 0.f;
	float PitchDeg = 0.f;
	float RollDeg = 0.f;
	float Dim = 0.f;			// 後ろを暗くする濃さ（0〜1）
};

// 紙のどこを、どれだけ近くで見ているか（DEC-345）。
struct ELVATONSAGA_API FEvsPaperView
{
	double Zoom = 1.0;								// 1〜3
	FVector2D Center = FVector2D(0.5, 0.5);			// 画面のまん中に来る紙の点（0〜1）
};

namespace EvsPaperUnfold
{
	inline constexpr double MaxZoom = 3.0;
	inline constexpr double ZoomPerNotch = 1.15;	// ホイール 1 目盛りの拡大【仮】

	// 拡大を 1〜3 に収め、紙が画面から離れすぎない中心にする（1 倍では動かせない）。
	ELVATONSAGA_API FEvsPaperView ClampView(const FEvsPaperView& View);
	// Anchor（紙の点）を画面の同じ所に置いたまま、Notches 目盛り拡大する（負で縮小）。
	ELVATONSAGA_API FEvsPaperView ZoomAt(const FEvsPaperView& View, const FVector2D& Anchor, double Notches);
	// 拡大とずらしを入れて、紙の点を画面の位置へ。
	ELVATONSAGA_API FVector2D ProjectView(const FEvsPaperPose& Pose, const FEvsPaperUnfoldSettings& Settings, const FEvsPaperView& View, const FVector2D& Uv);
	// ProjectView の逆。紙が潰れているときは false。紙の外の点も、紙の面を延長した所の値で返す（0〜1 の外になる）。
	ELVATONSAGA_API bool UnprojectView(const FEvsPaperPose& Pose, const FEvsPaperUnfoldSettings& Settings, const FEvsPaperView& View, const FVector2D& Screen, FVector2D& OutUv);

	// 0〜1 のなめらかな進み（出だしが速く、終わりがゆるやか）。範囲外は 0・1 に収める。
	ELVATONSAGA_API float Ease(float T);

	// 時間を進める。bWantOpen が真なら開く向き、偽なら閉じる向き。DeltaSec が 0 以下なら進めない（向きの状態だけ整える）。
	// 閉じている途中で開く向きになれば、いまの進みから開き直す。
	ELVATONSAGA_API void Step(FEvsPaperUnfoldState& State, bool bWantOpen, float DeltaSec, const FEvsPaperUnfoldSettings& Settings);

	// 状態から姿勢を出す。
	ELVATONSAGA_API FEvsPaperPose MakePose(const FEvsPaperUnfoldState& State, const FEvsPaperUnfoldSettings& Settings);

	// 紙の上の点（U・V は 0〜1。U が左から右、V が上から下）を画面の位置へ。遠近をつけて投影する。
	ELVATONSAGA_API FVector2D ProjectPoint(const FEvsPaperPose& Pose, const FEvsPaperUnfoldSettings& Settings, float U, float V);

	// 画面に出してよい状態か（出ていないとき・縦が潰れているときは出さない）。
	ELVATONSAGA_API bool IsVisible(const FEvsPaperUnfoldState& State);
}
