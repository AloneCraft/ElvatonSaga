#pragma once

#include "CoreMinimal.h"
#include "EvsWorldDoc.h"
#include "EvsWorldCheck.h"

class UWorld;

// 通行検査（実装仕様 M1_レベルエディター/07、DEC-139）。反映してナビメッシュを組み立てたレベルで、多数の人物を歩かせ、通れるかを調べる。
// 全行程：町A の広場 → 街道 → 町B の広場 → 街道 → 町C の広場（先頭の 10 人は町C の宿の屋内）。
// 短い版：町B の広場 → 門 → 橋を渡って 100m 先。
// 地形や建物は直さない。報告するだけ（07「狭い場所が見つかったとき」）。
struct FEvsPassageSettings
{
	int32 Count = 100;		// 10〜300
	bool bShort = false;
	float DtSec = 0.1f;		// 1 歩の時間
	bool bWriteJson = true;	// Work/Passage/<世界ID>_<日時>.json
};

struct FEvsPassagePerson
{
	int32 PersonId = 0;
	FString Destination;		// "Plaza" / "Indoor" / "Short"
	double PathLengthM = 0.0;
	bool bReachable = true;		// 経路が最後まで見つかったか（部分経路なら false）
	bool bArrived = false;
	float ArrivalSec = -1.f;
	float LongestStillSec = 0.f;
	FVector LongestStillAtM = FVector::ZeroVector;
	int32 SnapMisses = 0;
};

// 橋・門・扉を通った人数と、通るのにかかった時間（最初の人が来てから最後の人が来るまで）。
struct FEvsPassagePoint
{
	FString Kind;			// "Bridge" / "Gate" / "Door"
	FString Id;
	FVector2D PosM = FVector2D::ZeroVector;
	double RadiusM = 3.0;
	int32 Passed = 0;
	float FirstSec = -1.f;
	float LastSec = -1.f;
};

// 止まった時間が 5 秒を超えた場所（2m の升目でまとめる）。
struct FEvsPassageStop
{
	FVector2D PosM = FVector2D::ZeroVector;
	int32 People = 0;
	float LongestSec = 0.f;
};

struct FEvsPassageReport
{
	bool bRan = false;
	FString Error;
	FString WorldId;
	FString PlanHash;
	FString TownA, TownB, TownC, InnId;
	bool bShort = false;
	int32 Count = 0;
	double LongestPathM = 0.0;
	double TimeLimitSec = 0.0;	// PAS-3 の上限
	float EndSec = 0.f;			// 打ち切ったか、全員が着いた時刻
	TArray<FEvsPassagePerson> People;
	TArray<FEvsPassagePoint> Points;
	TArray<FEvsPassageStop> Stops;
	double StepMsAvg = 0.0, StepMsWorst1 = 0.0, StepMsMax = 0.0;	// 画面なしの 1 歩の処理時間（参考。PAS-4 には使わない）
	bool Pas1 = false, Pas2 = false, Pas3 = false, Pas5 = false;
	int32 MassErrors = 0;
	int32 Replans = 0;		// 進めなくなって経路を引き直した回数
	FString JsonPath;
	TArray<FEvsCheckIssue> Issues;	// 不合格の PAS と、5 秒を超えた停止（注意）。専用タブの検査の一覧に出す

	bool Passed() const { return bRan && Pas1 && Pas2 && Pas3 && Pas5; }
	FString Summary() const;
};

namespace EvsPassageCheck
{
	// World は、Doc を反映してナビメッシュを組み立て終えたレベル。
	EVSWORLDEDITOR_API FEvsPassageReport Run(UWorld* World, const FEvsWorldDoc& Doc, const FEvsPassageSettings& Settings);
}
