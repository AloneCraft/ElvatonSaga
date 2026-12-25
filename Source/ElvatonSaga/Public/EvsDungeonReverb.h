#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "EvsGameRules.h"
#include "Subsystems/WorldSubsystem.h"
#include "EvsDungeonReverb.generated.h"

class UReverbEffect;

// ダンジョンの中の音の響き（DEC-345・446、仕様書 17.06.03、手引き 50）。
// エンジンの響きの効果を、起動中にコードで作って使う（素材は要らない）。響くのは位置付きの音だけで、曲と画面の音には掛からない。

// 設定の欄（プロジェクトの設定 → プラグイン → Elvaton ダンジョンの響き）。値はどれも【仮】。
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Elvaton ダンジョンの響き"))
class ELVATONSAGA_API UEvsDungeonReverbSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UEvsDungeonReverbSettings();

	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }

	UPROPERTY(Config, EditAnywhere, Category = "ダンジョンの響き", meta = (DisplayName = "響きの強さ", ClampMin = "0.0", ClampMax = "1.0"))
	float ReverbVolume = 0.6f;

	UPROPERTY(Config, EditAnywhere, Category = "ダンジョンの響き", meta = (DisplayName = "響きが消えるまでの長さ（秒）", ClampMin = "0.1", ClampMax = "20.0"))
	float DecaySec = 2.5f;

	// 入口を通ってから、響きが付き終わる・消え終わるまで。
	UPROPERTY(Config, EditAnywhere, Category = "ダンジョンの響き", meta = (DisplayName = "移る時間（秒）", ClampMin = "0.0", ClampMax = "1.0"))
	float FadeSec = 1.f;
};

// 値を決める純粋な関数。
namespace EvsDungeonReverb
{
	inline constexpr float MaxFadeSec = 1.f;	// 移る時間の上限（DEC-345 の 1 秒【仮】）

	// エンジンへ渡す目標：この強さへ、この秒数で移す。
	struct FTarget
	{
		float Volume = 0.f;
		float FadeSec = 0.f;
	};

	// 響かせるか。ダンジョンの中だけ（建物の中は響かない）。飛んでいる間と、場面のカメラが別の地点を映している間は、響かせない【仮】。
	ELVATONSAGA_API bool WantsReverb(EEvsPlaceKind Place, bool bFlying, bool bSceneCameraAway);
	// 目標を決める。始めの 1 回（bFirst）は、移り変わりを付けずにすぐ合わせる。設定のおかしな値は丸める。
	ELVATONSAGA_API FTarget TargetFor(bool bWant, bool bFirst, float ReverbVolume, float FadeSec);
}

// 主人公がダンジョンにいる間だけ、響きを付ける役。世界に 1 つ。音を出す装置が無い起動では、状態だけが変わる。
UCLASS()
class ELVATONSAGA_API UEvsDungeonReverbSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual void Deinitialize() override;
	// 入口の暗転やメニューで止まっていても、移り変わりを始められるようにする。
	virtual bool IsTickableWhenPaused() const override { return true; }

	// いまの状態（試験用）。
	bool IsReverbOn() const { return bReverbOn; }
	EvsDungeonReverb::FTarget GetTarget() const { return Target; }
	const UReverbEffect* GetEffect() const { return Effect; }

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	UPROPERTY(Transient)
	TObjectPtr<UReverbEffect> Effect;

	EvsDungeonReverb::FTarget Target;
	bool bStarted = false;	// 始めの 1 回を済ませた
	bool bReverbOn = false;
};
