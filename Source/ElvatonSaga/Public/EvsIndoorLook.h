#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Subsystems/WorldSubsystem.h"
#include "EvsIndoorLook.generated.h"

class UPointLightComponent;
class UPostProcessComponent;

// ダンジョンと建物の中の暗さ（DEC-345・436、仕様書 16.06.02、手引き 47）。
// 中では景色を暗くし、主人公のまわりだけ補助の光で見せる。見た目だけで、遊びの数値には効かせない。
// 太陽・空・霧・露出の補正には触らない。景色の色に掛ける倍率と、影を落とさない光を 1 つ足すだけ。

// 暗さの値。
USTRUCT()
struct ELVATONSAGA_API FEvsIndoorDarknessDef
{
	GENERATED_BODY()

	FEvsIndoorDarknessDef() = default;
	FEvsIndoorDarknessDef(float InSceneBrightness, float InSightRadiusM) : SceneBrightness(InSceneBrightness), SightRadiusM(InSightRadiusM) {}

	// 景色の明るさ（外を 1 とする倍率）。
	UPROPERTY(EditAnywhere, Category = "中の暗さ", meta = (DisplayName = "景色の明るさ（外を 1 とする）", ClampMin = "0.05", ClampMax = "1.0"))
	float SceneBrightness = 0.2f;

	// 主人公のまわりを見せる広さ（光の届く半径。端へ向かって弱くなる）。
	UPROPERTY(EditAnywhere, Category = "中の暗さ", meta = (DisplayName = "まわりを見せる広さ（m）", ClampMin = "1.0", ClampMax = "50.0"))
	float SightRadiusM = 10.f;
};

// 設定の欄（プロジェクトの設定 → プラグイン → Elvaton 中の暗さ）。Darkness の 2 つは決まった値（DEC-436）。ほかは【仮】。
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Elvaton 中の暗さ"))
class ELVATONSAGA_API UEvsIndoorLookSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UEvsIndoorLookSettings();

	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }

	// 3 通りの画を見比べて、利用者が「中くらい」に決めた（DEC-436）。
	UPROPERTY(Config, EditAnywhere, Category = "中の暗さ", meta = (DisplayName = "暗さ"))
	FEvsIndoorDarknessDef Darkness;

	// 暗くなる・戻るのにかける時間。0.9 秒より長くはしない（調べる間隔と合わせて 1 秒以内）。
	UPROPERTY(Config, EditAnywhere, Category = "中の暗さ", meta = (DisplayName = "暗くなる・戻る時間（秒）", ClampMin = "0.0", ClampMax = "0.9"))
	float FadeSec = 0.8f;

	UPROPERTY(Config, EditAnywhere, Category = "中の暗さ", meta = (DisplayName = "光の高さ（足元から m）", ClampMin = "0.5", ClampMax = "10.0"))
	float LampHeightM = 2.5f;

	// 天井のある所は、もとの明るさが低いので、光も弱くする。
	UPROPERTY(Config, EditAnywhere, Category = "中の暗さ", meta = (DisplayName = "天井のある所の光の強さ（天井の無い所を 1 とする）", ClampMin = "0.0", ClampMax = "1.0"))
	float CoveredLampShare = 0.15f;

	// 中にいる間の、明るさの自動調整の速さ。エンジンの初めの値では、外へ出たあとに調整が遅れて残る。
	UPROPERTY(Config, EditAnywhere, Category = "中の暗さ", meta = (DisplayName = "明るさの自動調整の速さ（1 秒に何段）", ClampMin = "0.02", ClampMax = "20.0"))
	float ExposureSpeed = 4.f;
};

// 値を決める純粋な関数。
namespace EvsIndoorLook
{
	inline constexpr float PlaceCheckIntervalSec = 0.1f;	// 中かどうかを調べる間隔
	inline constexpr float MaxFadeSec = 0.9f;				// 移り変わりの上限。調べる間隔と合わせて、1 秒以内に移り終える【仮】

	// 主人公のいる所。
	struct FPlace
	{
		bool bInside = false;	// ダンジョンか建物の中
		bool bCovered = false;	// 頭の上に天井がある（中のときだけ意味がある）
	};

	// Weight（0 外 〜 1 中）を目標へ 1 刻み進める。
	ELVATONSAGA_API float StepWeight(float Weight, bool bWantDark, float DeltaSec, float FadeSec);
	// なめらかな出だしと終わりにした重み。
	ELVATONSAGA_API float Ease(float Weight);
	// 景色に掛ける倍率（設定のおかしな値は丸める）。
	ELVATONSAGA_API float SceneScale(const FEvsIndoorDarknessDef& Def);
	// 主人公のまわりの光の強さ。暗くした分を足し戻す：外の光の目安 × 天井の割合 ×（1 ÷ 倍率 − 1）× 重み。
	ELVATONSAGA_API float LampIntensity(const FEvsIndoorDarknessDef& Def, double OutdoorLight, float LampShare, float EasedWeight);
	ELVATONSAGA_API float LampRadiusCm(const FEvsIndoorDarknessDef& Def);
}

// 主人公が中にいる間だけ、暗さとまわりの光を出す役。世界に 1 つ。
UCLASS()
class ELVATONSAGA_API UEvsIndoorLookSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	// 紙の地図を開くとゲームが止まる。その間も戻せるように、止まっていても進める。
	virtual bool IsTickableWhenPaused() const override { return true; }

	// いまの状態（試験用）。
	float GetDarkWeight() const { return DarkWeight; }	// 0 外と同じ 〜 1 中の暗さ
	EvsIndoorLook::FPlace GetPlace() const { return Place; }
	const UPointLightComponent* GetLamp() const { return Lamp; }
	const UPostProcessComponent* GetSceneTint() const { return SceneTint; }

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	EvsIndoorLook::FPlace FindPlace() const;
	// 中にいても暗くしない間：飛んでいる・場面のカメラが別の地点を映している・紙の地図を開いている。
	bool IsViewAway() const;
	void EnsureParts();
	void ApplyParts();

	UPROPERTY(Transient)
	TObjectPtr<UPointLightComponent> Lamp;
	UPROPERTY(Transient)
	TObjectPtr<UPostProcessComponent> SceneTint;

	EvsIndoorLook::FPlace Place;
	float PlaceTimer = EvsIndoorLook::PlaceCheckIntervalSec;	// 最初のコマで調べる
	float DarkWeight = 0.f;
	float LampShare = 1.f;	// 天井の有る無しで光の強さがぱっと変わらないよう、動かしていく
};
