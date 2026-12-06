#pragma once

#include "CoreMinimal.h"
#include "EvsWorldDoc.h"
#include "EvsWorldGen.h"

// 自動整合の検査（実装仕様 M1_レベルエディター/04_自動整合と検査.md の CHK-03〜12 のうち、
// 意味データと生成の計画（FEvsGenPlan）だけで判定できるもの）。
// 文書だけの検査 CHK-01・02 は EvsWorldDocOps::Validate が担当する。
//
// 重さ：
//   Error   = 誤り。仕様の「不合格」に当たる。
//   Warning = 注意。生成が未実装なために、仕様どおりには判定できない所（仮の評価）や、仕様が不合格としない所。
//
// 検査できない項目は黙って合格にしない。ListNotRun() が「未確認」の一覧を返す（04「未確認を合格に数えない」）。

enum class EEvsCheckSeverity : uint8
{
	Error,
	Warning,
};

struct EVSWORLDCORE_API FEvsCheckIssue
{
	FString CheckId;							// "CHK-03" など
	EEvsCheckSeverity Severity = EEvsCheckSeverity::Error;
	FString TargetId;							// 町・建物・街道（接続）・川などの ID
	TArray<FString> RelatedIds;					// 関係する ID（相手の町、重なった建物など）
	FString Message;							// 平易な日本語の説明
	FVector2D LocationM = FVector2D::ZeroVector;	// 世界座標［m］
	bool bHasLocation = false;

	// 一覧に出す1行の文。
	FString ToString() const;
};

// 検査できていない項目（未確認）。
struct EVSWORLDCORE_API FEvsCheckNotRun
{
	FString CheckId;
	FString Reason;
};

// 文書の中の「ある物の、ある項目が、別の物の ID を指している」という 1 本の参照。
struct EVSWORLDCORE_API FEvsRefEdge
{
	FString OwnerId;	// 指している物の ID（接続・門・街路・建物・橋など）
	FString Field;		// 指している項目の名前（"fromTown" など。文書の JSON の名前）
	FString TargetId;	// 指されている ID
};

namespace EvsWorldCheck
{
	// 文書の参照をすべて集める（空の参照は数えない）。順番は文書の並びのとおりで、いつも同じ。
	// 集めるのは：接続の fromTown・toTown → 町、門の connectionId → 接続、街路の gateId → 同じ町の門、
	// 建物の streetId → 同じ町の街路、橋の connectionId → 接続・riverId → 川。
	EVSWORLDCORE_API TArray<FEvsRefEdge> CollectReferences(const FEvsWorldDoc& Doc);

	// 参照の切れ（存在しない ID・別の種類の物・別の町の物を指す）と、参照の循環を調べる（CHK-01 の参照の整合）。
	// 文書だけで判定する（計画は要らない）。誤り（Error）だけを返す。同じ入力からは、いつも同じ並びを返す。
	// 結果は TargetId＝指している物、RelatedIds＝指されている ID（循環は輪の中のほかの物）、Message＝どの項目が何を指しているか。
	// 町をつなぐ接続が輪になる（A-B-C-A の環状の街道）のは、参照の循環ではない（町は接続を指さない）。
	EVSWORLDCORE_API TArray<FEvsCheckIssue> CheckReferences(const FEvsWorldDoc& Doc);

	// 参照の一覧から、たどると自分へ戻る輪を探す。1 つの輪は 1 件だけ返す（輪の中でいちばん小さい ID を TargetId にする）。
	EVSWORLDCORE_API TArray<FEvsCheckIssue> FindReferenceCycles(const TArray<FEvsRefEdge>& Edges);

	// 意味データ（Doc）と、それから作った計画（Plan）を検査する。同じ入力からは、いつも同じ結果の並びを返す。
	// Plan は EvsWorldGen::BuildPlan(Doc) の結果を渡す（Doc の revision と一致していること）。
	EVSWORLDCORE_API TArray<FEvsCheckIssue> Run(const FEvsWorldDoc& Doc, const FEvsGenPlan& Plan);

	// 誤り（Error）が1つでもあるか。仕様では、1つでもあれば反映しない。
	EVSWORLDCORE_API bool HasError(const TArray<FEvsCheckIssue>& Issues);

	// 今の計画では検査できない項目と理由。結果に「未確認」として添える。Run の結果が空でも、これを合格と読ませない。
	EVSWORLDCORE_API TArray<FEvsCheckNotRun> ListNotRun();
	// From から To までを StepM おきにたどり、隣り合う 2 点の高さの差 ÷ 水平距離の最大（勾配。0.15 が 15%）を返す。最大の所の始点を OutAtM へ。
	// CHK-06 の「扉から街路まで勾配 15% 以下」に使う（DEC-149）。
	EVSWORLDCORE_API double MaxSlopeAlong(TFunctionRef<double(double, double)> HeightM, const FVector2D& From, const FVector2D& To, double StepM, FVector2D& OutAtM);
}
