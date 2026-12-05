#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "EvsGameRules.h"
#include "EvsWorldTimeSubsystem.generated.h"

class ADirectionalLight;

// 昼夜と天候を進める役（仕様書 04.11・04.12）。時刻は進行の役（UEvsProgressSubsystem）に持たせ、保存する。
// 【暫定】形だけ：太陽の向きを時刻に合わせて動かす。天候は印だけで、空・雲・雨の見た目は変えない。
// ゲームが止まっている間（一時停止・題名・メニュー）は進まない。
UCLASS()
class ELVATONSAGA_API UEvsWorldTimeSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickableWhenPaused() const override { return false; }

	// 太陽として動かす光。場面を組み立てるときに渡す。
	void SetSun(ADirectionalLight* InSun);
	double GetHours() const;
	int32 GetDay() const;
	EEvsWeather GetWeather() const;
	// 時刻を直接決める（検証用・読み込みの後）。太陽もすぐ合わせる。
	void SetHours(double Hours);
	// 宿に泊まる：次の朝まで進める。日が変わったら、ふだん日付が変わるときと同じく傭兵の維持費を払う（DEC-177）。進めた日数を返す。
	int32 SleepUntilMorning();
	// 太陽を、いまの時刻の向きにする。
	void UpdateSun();
	double GetSunPitchDeg() const;

	int64 WeatherSeed = 20261127;

private:
	void PayUpkeepSince(int32 DayBefore);
	TWeakObjectPtr<ADirectionalLight> Sun;
};
