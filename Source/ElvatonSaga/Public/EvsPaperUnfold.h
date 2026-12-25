#pragma once

#include "CoreMinimal.h"

// 紙の地図を「一人称で広げる」見せ方の計算（仕様書 14.08.04・決定記録 DEC-195・246・451）。
// 紙は、折り目で折れた面の集まり。純粋な計算だけ（エンジンの絵の部品に依存しない）。画面に出すのは SEvsPaperSheet（EvsPaperSheetWidget）。
// 長さの単位は「紙が画面にちょうど入る高さを 1 とした長さ」（FEvsPaperProjector::Unit）。画面の中心が原点、+X が右、+Y が下、+Z が奥。
// 数値はすべて【仮】（見た目を見て利用者が決める）。

struct ELVATONSAGA_API FEvsPaperUnfoldSettings
{
	float DurationSec = 0.9f;		// 開く・閉じるにかかる時間【仮】
	float RestHeight = 0.86f;		// 開ききったときの紙の高さ（画面に入る高さに対する割合）【仮】。画面の大部分を占めるが、いっぱいにはしない
	float CameraDistance = 2.5f;	// 目から紙までの距離【仮】。小さいほど遠近が強い
	float TiltYawDeg = 4.f;			// 開いた紙の左右の傾き（正で右の縁が奥へ）【仮】
	float TiltPitchDeg = 7.f;		// 開いた紙の前後の傾き（正で上の縁が奥へ）【仮】
	float LiftFraction = 0.95f;		// 開き始めの位置の低さ（紙の高さに対する割合。たたんだ紙が画面の下から持ち上がる）【仮】
	float BreathDeg = 0.35f;		// 息づかいの揺れの大きさ［度］【仮】
	float BreathPeriodSec = 4.5f;	// 息づかいの 1 周期［秒］【仮】
	float DimMax = 0.62f;			// 後ろの景色を暗くする濃さ（0〜1）【仮】
	float FoldRestDegV = 6.f;		// 開ききったときに、縦の折り目の両側の面に残る傾き［度］。面ごとに互い違いになる【仮】
	float FoldRestDegH = 4.f;		// 同じく、横の折り目の両側の面に残る傾き［度］【仮】
	float ShadeGain = 1.f;			// 面の傾きで付ける明暗の強さ【仮】
	float OpenLimit = 1.f;			// 開くのを、ここの進みで止める。1 より小さくするのは、途中の画を撮る検証のときだけ
};

// 紙の形：縦横の比と、折り目の位置（0〜1。小さい順）。地図の設定（paper_map.json）から来る。
struct ELVATONSAGA_API FEvsPaperShape
{
	double Aspect = 1.4142;		// 横 ÷ 縦
	TArray<double> FoldsV;		// 縦の折り目（左からの割合）
	TArray<double> FoldsH;		// 横の折り目（上からの割合）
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
	float Scale = 0.f;			// 広げたときの紙の高さ（開いている途中でも同じ。0 なら紙を出さない）
	float OpenV = 0.f;			// 縦の折り目の開き（0 たたんで重なっている 〜 1 開ききった）
	float OpenH = 0.f;			// 横の折り目の開き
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

// 折り目で区切られた、紙の 1 つの面。面そのものは平ら。
struct ELVATONSAGA_API FEvsPaperPanel
{
	int32 Col = 0;
	int32 Row = 0;
	FVector2D UvMin = FVector2D::ZeroVector;	// 面の左上の、紙の点（0〜1）
	FVector2D UvMax = FVector2D(1.0, 1.0);		// 右下
	FVector Corner = FVector::ZeroVector;		// 面の左上の位置（傾き・拡大・ずらしを入れたあと）
	FVector AxisU = FVector::ZeroVector;		// 左上から右上へ
	FVector AxisV = FVector::ZeroVector;		// 左上から左下へ
	double Shade = 1.0;							// 面の明るさ（1 がいちばん明るい）
	double Depth = 0.0;							// 重なりの順（大きいほど奥）
	bool bFront = true;							// 絵のある側が見えている
};

// ある瞬間の、折れた紙の形。描く・画面の点から紙の点を求める、の両方が、これを使う。
struct ELVATONSAGA_API FEvsPaperSurface
{
	TArray<FEvsPaperPanel> Panels;	// 奥から手前の順
	double Distance = 2.5;
	double OffsetY = 0.0;

	// 面の上の点を、画面の位置へ。面の外の点は、面を延ばした所の位置。
	FVector2D ProjectOn(const FEvsPaperPanel& Panel, const FVector2D& Uv) const;
	// 紙の点を、画面の位置へ。紙の外の点は、端の面を延ばした所の位置。
	FVector2D Project(const FVector2D& Uv) const;
	// Project の逆。面ごとに解くので、折り目の上でも往復で合う。紙の外の点は、端の面を延ばした所の値で返す（0〜1 の外になる）。
	// 紙が出ていないときは false。
	bool Unproject(const FVector2D& Screen, FVector2D& OutUv) const;
};

namespace EvsPaperUnfold
{
	inline constexpr double MaxZoom = 3.0;
	inline constexpr double ZoomPerNotch = 1.15;	// ホイール 1 目盛りの拡大【仮】

	// 拡大を 1〜3 に収め、紙が画面から離れすぎない中心にする（1 倍では動かせない）。
	ELVATONSAGA_API FEvsPaperView ClampView(const FEvsPaperView& View);
	// Anchor（紙の点）を画面の同じ所に置いたまま、Notches 目盛り拡大する（負で縮小）。
	ELVATONSAGA_API FEvsPaperView ZoomAt(const FEvsPaperView& View, const FVector2D& Anchor, double Notches);

	// 0〜1 のなめらかな進み（出だしが速く、終わりがゆるやか）。範囲外は 0・1 に収める。
	ELVATONSAGA_API float Ease(float T);

	// 時間を進める。bWantOpen が真なら開く向き、偽なら閉じる向き。DeltaSec が 0 以下なら進めない（向きの状態だけ整える）。
	// 閉じている途中で開く向きになれば、いまの進みから開き直す。
	ELVATONSAGA_API void Step(FEvsPaperUnfoldState& State, bool bWantOpen, float DeltaSec, const FEvsPaperUnfoldSettings& Settings);

	// 状態から姿勢を出す。横の折り目が先に、縦の折り目があとに開く。
	ELVATONSAGA_API FEvsPaperPose MakePose(const FEvsPaperUnfoldState& State, const FEvsPaperUnfoldSettings& Settings);

	// 折れた紙の形を作る。Pose.Scale が 0 なら、面の無い形を返す。
	ELVATONSAGA_API FEvsPaperSurface MakeSurface(const FEvsPaperShape& Shape, const FEvsPaperPose& Pose, const FEvsPaperUnfoldSettings& Settings, const FEvsPaperView& View);

	// 画面に出してよい状態か（出ていないときは出さない）。
	ELVATONSAGA_API bool IsVisible(const FEvsPaperUnfoldState& State);
}
