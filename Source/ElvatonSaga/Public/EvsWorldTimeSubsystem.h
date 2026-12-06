#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "EvsGameRules.h"
#include "EvsSkyLook.h"
#include "EvsWorldTimeSubsystem.generated.h"

class ADirectionalLight;
class ASkyLight;
class AExponentialHeightFog;
class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;

// 昼夜と天候を進める役（仕様書 04.11・04.12）。時刻は進行の役（UEvsProgressSubsystem）に持たせ、保存する。
// 太陽の向きを時刻に合わせて動かし、時刻と天候から空と明るさ（太陽・月・空の光・霧）と雨粒の見た目を決める（見た目の値は EvsSkyLook の純粋な関数）。
// 見た目だけで、遊びの数値には効かせない。天候が変わるときは数秒かけてなめらかに移る。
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
	// 空の光・霧・月を集める（世界のレベルにあるものを探し、月は無ければコードで足す）。太陽を渡した後に呼ぶ。
	void CollectSky();
	double GetHours() const;
	int32 GetDay() const;
	// 時刻から決まる天候（検証用の固定は含まない）。
	EEvsWeather GetWeather() const;
	// 見た目に使う天候（検証用の固定があればそれ、無ければ時刻から決まる天候）。
	EEvsWeather GetEffectiveWeather() const;
	// 検証用：天候を固定して見た目を確かめる。解除は ClearWeatherOverride。
	void SetWeatherOverride(EEvsWeather Weather);
	void ClearWeatherOverride();
	// 時刻を直接決める（検証用・読み込みの後）。太陽もすぐ合わせる。
	void SetHours(double Hours);
	// 宿に泊まる：次の朝まで進める。日が変わったら、ふだん日付が変わるときと同じく傭兵の維持費を払う（DEC-177）。進めた日数を返す。
	int32 SleepUntilMorning();
	// 太陽を、いまの時刻の向きにする。
	void UpdateSun();
	double GetSunPitchDeg() const;

	// 見た目の状態（試験用）：いま適用している天候の度合い・見た目の値・降っている雨粒の数。
	const EvsSkyLook::FWeatherParams& GetCurrentWeatherParams() const { return CurrentParams; }
	EvsSkyLook::FLook GetCurrentLook() const { return EvsSkyLook::Compute(GetHours(), CurrentParams); }
	bool IsWeatherTransitioning() const { return TransitionAlpha < 1.0; }
	int32 GetActiveRainDrops() const { return ActiveRainDrops; }
	bool HasRainComponent() const { return RainMesh != nullptr; }
	// 天候の見た目を、移り変わりを待たずにいますぐ目標へ合わせる（読み込み・試験用）。
	void SnapLook();

	int64 WeatherSeed = 20261127;

private:
	void PayUpkeepSince(int32 DayBefore);
	void UpdateLook(float DeltaTime);
	void ApplyLook(const EvsSkyLook::FLook& Look);
	void EnsureMoon();
	void EnsureRain();
	void UpdateRain(float DeltaTime);
	FVector GetRainCenter() const;
	void CaptureBases();

	TWeakObjectPtr<ADirectionalLight> Sun;
	TWeakObjectPtr<ADirectionalLight> Moon;
	TWeakObjectPtr<ASkyLight> SkyLight;
	TWeakObjectPtr<AExponentialHeightFog> Fog;
	// レベルに元からある強さ（倍率をかける基準）。
	double BaseSunIntensity = 10.0;
	double BaseSkyIntensity = 1.0;
	double BaseFogDensity = 0.02;
	TWeakObjectPtr<ADirectionalLight> BasedSun;
	TWeakObjectPtr<ASkyLight> BasedSky;
	TWeakObjectPtr<AExponentialHeightFog> BasedFog;

	// 天候の移り変わり。TransitionSource から目標の天候の度合いへ、TransitionAlpha（0..1）で移る。
	TOptional<EEvsWeather> WeatherOverride;
	EvsSkyLook::FWeatherParams CurrentParams;
	EvsSkyLook::FWeatherParams TransitionSource;
	EEvsWeather TransitionTarget = EEvsWeather::Clear;
	double TransitionAlpha = 1.0;
	bool bLookInitialized = false;
	bool bApplyLookNow = true;
	float LookApplyTimer = 0.f;

	// 雨粒：細い円柱（/Engine/BasicShapes）のインスタンスを主人公の周りに並べて落とす。
	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> RainMesh;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> RainMaterial;
	TWeakObjectPtr<AActor> RainActor;
	TArray<FVector> RainOffsets;	// 中心から見た水平の位置（x, y）と、落ちている高さ（z。0 が中心の高さ、上に RainHeightCm まで）
	int32 ActiveRainDrops = 0;
	bool bRainMeshMissing = false;
};
