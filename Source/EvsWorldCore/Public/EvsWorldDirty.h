#pragma once

#include "CoreMinimal.h"
#include "EvsWorldDoc.h"
#include "EvsWorldGen.h"

// 汚れ範囲（増分の反映。仕様書 実装仕様/M1_レベルエディター/04_自動整合と検査.md「影響範囲の計算」）。
// 生成の中心はいつも計画の全体を作る。増分は「作り直す範囲を絞る」だけの最適化で、全再生成と同じ結果にならなければならない。
// 汚れ範囲は、変わった要素ごとの影響範囲を、変更の前と後の両方について合わせたもの。
// 影響範囲 = 要素の外接矩形 + なじませる幅（町は 中心 ± 半径+60m、建物は底面 + 12m、街道は 中心線 ± 幅/2+12m、
// 橋は外接 + 12m、川は 中心線 ± 幅/2+20m、山・森は楕円の外接、保護区は多角形の外接 + 12m）。
// 【暫定】街路と広場は仕様に幅の定めが無いので、街路は 中心線 ± 幅/2+12m、広場は円（または長方形）の外接 + 12m とした。
// 建物の底面は向きの定めを使わず、底面を囲む円の外接（余裕のある側）で測る。

struct FEvsDirtyArea
{
	bool bFull = false;                 // 全再生成に切り替える（世界の 60% 超、世界の種・大きさ・地形の設定が変わった、など）
	TArray<FBox2D> Rects;               // 世界座標［m］の矩形（重なりはまとめ済み、世界の範囲に切り詰め）
	TSet<FIntPoint> Tiles;              // 汚れ範囲に重なる 256m タイル（植生の EvsVegetation と同じ番号の付け方）
	TSet<FString> ActorIds;             // 作り直す生成物の SemanticId（街路は Strip.OwnerId、街道は接続 ID、建物は建物 ID、川は川 ID、橋は橋 ID、植生は "VEG_<x>_<y>"）。消えた要素の ID も入れる
	double AreaFraction = 0.0;          // 汚れ範囲の面積 ÷ 世界の面積
};

namespace EvsWorldDirty
{
	// 汚れ範囲が世界のこの割合を超えたら全再生成にする。
	inline constexpr double FullRegenFraction = 0.6;
	// 値の比較の許容（長さ・座標・高さ。1mm）。
	inline constexpr double CompareToleranceM = 0.001;

	// 変更前と変更後の（補完した）文書と計画を比べる。どちらの計画も EvsWorldGen::BuildPlan の結果。
	EVSWORLDCORE_API FEvsDirtyArea Compute(const FEvsWorldDoc& Before, const FEvsGenPlan& PlanBefore, const FEvsWorldDoc& After, const FEvsGenPlan& PlanAfter);
	// 点が汚れ範囲に入るか（bFull なら常に真）
	EVSWORLDCORE_API bool Contains(const FEvsDirtyArea& Dirty, const FVector2D& PointM);
}
