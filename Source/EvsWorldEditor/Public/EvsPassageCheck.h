#pragma once

#include "CoreMinimal.h"
#include "EvsWorldDoc.h"
#include "EvsWorldCheck.h"
#include "EvsPassage.h"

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
	double StepMsAvg = 0.0, StepMsWorst1 = 0.0, StepMsMax = 0.0;	// 1 歩の処理時間（参考。PAS-4 には使わない）
	// PIE で見せたときのフレーム時間（PAS-4）。基準機・1920×1080 で測ったときだけ合否に使う（07「合格の条件」）。
	bool bFrameMeasured = false;
	int32 Frames = 0;
	double FrameMsAvg = 0.0, FrameMsWorst1 = 0.0, FrameMsMax = 0.0;
	bool Pas4 = false;
	bool Pas1 = false, Pas2 = false, Pas3 = false, Pas5 = false;
	int32 MassErrors = 0;
	int32 Replans = 0;		// 進めなくなって経路を引き直した回数
	FString JsonPath;
	TArray<FEvsCheckIssue> Issues;	// 不合格の PAS と、5 秒を超えた停止（注意）。専用タブの検査の一覧に出す
	// PAS-2（15 秒を超えて止まった人）が出たとき、その人が 15 秒に達した瞬間の位置・周りの人数・壁までの距離・目的地（PAS-2 が落ちた原因を絞る記録。U17 の調べで足した）。出なければ空
	TArray<FString> StopDetails;

	bool Passed() const { return bRan && Pas1 && Pas2 && Pas3 && Pas5; }
	FString Summary() const;
};

struct FEvsPassageRunState;

// 通行検査を「始める・進める・終える」に分けたもの（PIE で毎フレーム進めて見せるため。DEC-148）。
// 画面なしの Run も、これを決まった刻み（Settings.DtSec）で回す。
class EVSWORLDEDITOR_API FEvsPassageRun
{
public:
	FEvsPassageRun();
	~FEvsPassageRun();

	// 町 A・B・C と出発・行き先を決め、経路を解いて人を置く。できなければ false（理由は GetReport().Error）。
	bool Begin(UWorld* World, const FEvsWorldDoc& Doc, const FEvsPassageSettings& Settings);
	// DtSec だけ進める（Settings.DtSec より長ければ分けて進める）。まだ歩いている人がいて、制限時間の内なら true。
	bool Tick(float DtSec);
	// PIE の 1 フレームの時間を足す（PAS-4）。
	void AddFrameMs(double Ms);
	// 判定して報告を作る（JSON も書く）。人を片付ける。
	const FEvsPassageReport& Finish();
	// 途中でやめる（理由を Error に入れて Finish する）。
	const FEvsPassageReport& Abort(const FString& Why);

	bool IsRunning() const;
	const FEvsPassageReport& GetReport() const { return Report; }
	TArray<FEvsWalkerState> GetWalkers() const;
	// 出発の位置の真ん中（cm）。見下ろす視点を置くのに使う。
	FVector GetStartCenterCm() const;

private:
	void Check();
	FEvsPassageReport Report;
	TUniquePtr<FEvsPassageRunState> State;
};

namespace EvsPassageCheck
{
	// World は、Doc を反映してナビメッシュを組み立て終えたレベル。
	EVSWORLDEDITOR_API FEvsPassageReport Run(UWorld* World, const FEvsWorldDoc& Doc, const FEvsPassageSettings& Settings);
}
