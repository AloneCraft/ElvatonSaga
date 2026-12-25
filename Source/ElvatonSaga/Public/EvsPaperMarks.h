#pragma once

#include "CoreMinimal.h"
#include "EvsGameTypes.h"
#include "EvsPaperUnfold.h"

// 紙の地図に書く丸とひとこと（仕様書 14.08.04・決定記録 DEC-374(5)・376(7)）。純粋な計算だけ。
namespace EvsPaperMarks
{
	inline constexpr int32 MaxMarks = 100;
	inline constexpr int32 MaxNote = 40;
	inline constexpr double DiameterPx = 24.0;	// 画面の上の大きさ（拡大しても変わらない。DEC-378）

	// 改行を除き、40 文字で切る。
	ELVATONSAGA_API FString CleanNote(const FString& Note);
	// 100 個あれば断る。
	ELVATONSAGA_API bool Add(TArray<FEvsPaperMark>& Marks, const FVector2D& AtM, const FString& Note = FString());
	// 記録から読んだものを決まりに合わせる。直した数を返す。
	ELVATONSAGA_API int32 Clamp(TArray<FEvsPaperMark>& Marks);
}

// 画面に出ている紙と、世界の位置をつなぐ。画面の点は、紙の部品の左上からの長さ。
struct ELVATONSAGA_API FEvsPaperProjector
{
	FEvsPaperPose Pose;
	FEvsPaperUnfoldSettings Settings;
	FEvsPaperView View;
	FVector2D Size = FVector2D(1280.0, 720.0);	// 紙の部品の大きさ
	double WorldSizeM = 4032.0;					// 絵にした世界の一辺

	FVector2D UvToScreen(const FVector2D& Uv) const;
	bool ScreenToUv(const FVector2D& Screen, FVector2D& OutUv) const;
	FVector2D WorldToScreen(const FVector2D& AtM) const;
	// 紙の外なら false。
	bool ScreenToWorld(const FVector2D& Screen, FVector2D& OutAtM) const;
	// 画面の点に重なる丸。重なっていれば後から書いた（上にある）もの。無ければ INDEX_NONE。
	int32 MarkAt(const TArray<FEvsPaperMark>& Marks, const FVector2D& Screen) const;
};
