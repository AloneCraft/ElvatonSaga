#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "EvsTerrain.h"
#include "EvsGroundSubsystem.generated.h"

// 地面の高さを答える。人物（MassEntity）の移動が、どのスレッドからでも問い合わせる。
// 地形の計算式（FEvsTerrainSampler）をそのまま使うので、ナビメッシュが無い野外でも高さが分かる。
//
// 【暫定】いまは基本地形（G1）の高さだけを返す。町のならし・川・街道・橋・建物の床は含まない。
// 正式には、生成計画の最終の高さ（G7）と、橋・床の面を返す
// （仕様書/実装仕様/M1_レベルエディター/03_生成規則.md）。
UCLASS()
class EVSWORLDRUNTIME_API UEvsGroundSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	// ゲームスレッドから、人物の処理が動いていないときに呼ぶ。
	void SetSampler(TSharedPtr<const FEvsTerrainSampler, ESPMode::ThreadSafe> InSampler);
	void ClearSampler();

	bool HasTerrain() const { return Sampler.IsValid(); }

	// 位置［cm］から地面の高さ［cm］を返す。地形が無ければ 0。
	double GetGroundZ(double XCm, double YCm) const;

	TSharedPtr<const FEvsTerrainSampler, ESPMode::ThreadSafe> GetSampler() const { return Sampler; }

private:
	TSharedPtr<const FEvsTerrainSampler, ESPMode::ThreadSafe> Sampler;
};
