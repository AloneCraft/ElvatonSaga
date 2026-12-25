#pragma once

// 【検証用】計測の起動の中身：場面の計測（歩く・町・戦闘の人数の段階）、30 分の周、待ち時間。
// 引数の説明は EvsGameModeVerify.cpp の SetupAutoShot の前、手順の決まりは EvsBenchPlan.h にある。
// 結果は Work/CombatProto の下へ書く。記録は「bench_」の付いた枠だけを使い、利用者の記録と設定に触らない。

#include "CoreMinimal.h"
#include "EvsPerfRecord.h"

#if !UE_BUILD_SHIPPING

class AEvsGameMode;
class FJsonObject;

namespace EvsBenchRun
{
	// -EvsBenchScene=・-EvsBenchPeople= があれば、その計測を始めて true（引数が誤りなら、測らずに終わらせて true）。無ければ何もせず false。
	bool StartScene(AEvsGameMode* GameMode);
	// -EvsBenchWait があれば、待ち時間の計測を始めて true。題名画面を出した後に呼ぶ。
	bool StartWait(AEvsGameMode* GameMode);

	// -EvsBenchGpu：エンジンの CSV の記録（FCsvProfiler）を始める・止める。出力は Work/CombatProto/bench_gpu.csv。頼まれていなければ何もしない。
	// 表にするのは Tools/bench_gpu.py。
	bool IsGpuCaptureRequested();
	void BeginGpuCapture();
	void EndGpuCapture();
	// 記録を書き終わったか（頼まれていなければ true）。止めてから書き終わるまで数コマかかるので、終わる前に確かめる。
	bool IsGpuCaptureDone();
	// GPU の内訳を取る起動の、合否を付けない理由。
	inline const TCHAR* const GpuNotJudgedReason = TEXT("GPU の内訳を取る記録が重いので、合否を付けない");

	// Work/CombatProto の下の場所。
	FString OutputPath(const FString& FileName);
	void WriteJson(const TSharedRef<FJsonObject>& Object, const FString& Path);
	// いま描いている画面の大きさ（画素）。画面が無ければ 0。
	FVector2D ScreenSize();
	// 測り始める前に呼ぶ。画面の大きさが条件と違えば、測らずに、合否なしと理由を LatestPath（と 2 回測るときの記録）へ書き、終わりの番号 2 で閉じて true。
	bool StopIfScreenDiffers(const FString& LatestPath);
	// 2 回の記録が同じ条件かを、Tools/bench_judge.py が見分けるための欄：画面の大きさと、出した人数。描く細かさ（screenPercentage）も残す。
	void AddRunFields(const TSharedRef<FJsonObject>& Object, int32 SpawnedAllies, int32 SpawnedEnemies);
	// いまのメモリを 1 点読む。BeginAt は計測を始めた時刻（FPlatformTime::Seconds）。
	FEvsMemorySample TakeMemorySample(double BeginAt);
	// 標本を判定して、結果の欄にする。
	TSharedRef<FJsonObject> MakeMemoryJson(const TArray<FEvsMemorySample>& Samples, const TCHAR* Note, FEvsMemoryVerdict* OutVerdict = nullptr);
	// 1 分ごとの記録を 1 行書き足す（途中で落ちても、そこまでが残る）。
	void AppendMinuteLine(const FString& Path, const AEvsGameMode* GameMode, const FEvsMemorySample& Sample, int32 Lap, const FString& Doing);
	// 待ち時間の回ごとの記録（wait_run1〜3.json）から、中央値と合否を作る。
	TSharedRef<FJsonObject> MakeWaitSummary(const TArray<TSharedPtr<FJsonObject>>& Runs);
}

#endif	// !UE_BUILD_SHIPPING
