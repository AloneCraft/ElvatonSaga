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

namespace EvsWorldCheck
{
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
