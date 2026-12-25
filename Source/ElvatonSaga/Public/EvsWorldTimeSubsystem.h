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
	// 時刻から決まる自然な天候（固定は含まない）。種・日・時刻だけで決まる。
	EEvsWeather GetWeather() const;
	// いまの天候（固定していればそれ、していなければ自然な天候）。画面の表示と見た目はこちらを使う。
	EEvsWeather GetEffectiveWeather() const;
	// 天候の固定（物語や演出が天候を決める。【仮】固定している間は、時刻による自然な変化で上書きしない）。
	// 固定すると、いまの見た目から 4 秒かけてその天候へ移る。もう固定していれば天候だけを替える。
	void FixWeather(EEvsWeather Weather);
	// 主人公が屋根の下（ダンジョンの中か、頭の上に物がある）にいるか。雨粒の出し方だけに使う（DEC-346(10)）。
	bool IsUnderRoof() const { return bUnderRoof; }
	void SetUnderRoofOverride(TOptional<bool> Value) { UnderRoofOverride = Value; }	// 試験用
	// 固定を解く。その時刻の自然な天候へ、同じく 4 秒かけて戻る。固定していなければ何もしない。
	void ReleaseWeatherFix();
	bool IsWeatherFixed() const { return FixedWeather.IsSet(); }
	// 読み込み・はじめからで世界の状態が丸ごと替わった後に呼ぶ。固定は保存しないので解き、見た目を移り変わりなしで合わせる。
	void OnWorldStateReplaced();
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
	// 外の光の目安：いまの時刻と天候の太陽・月・空の光を合わせた強さ。中の暗さが、主人公のまわりの光をこれに合わせる（DEC-436）。
	double GetOutdoorLight() const { return BaseSunIntensity * EvsSkyLook::Brightness(GetCurrentLook()); }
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
	void UpdateRoofCheck(float DeltaTime);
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
	TOptional<EEvsWeather> FixedWeather;	// 保存しない（読み込み・はじめからで解く）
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
	bool bUnderRoof = false;
	float RoofCheckTimer = 0.f;
	TOptional<bool> UnderRoofOverride;
	bool bRainMeshMissing = false;
};
