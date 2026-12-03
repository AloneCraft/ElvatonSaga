#pragma once

#include "CoreMinimal.h"

// 被害の計算（決定記録 DEC-103、仕様書 07.12）。近接・範囲・遠距離・魔法の被害は、すべてここを通る。
// 被害 = 攻撃 × DefenseScale ÷ (DefenseScale + 防御) × 行動の威力の倍率 × 受ける側の倍率 × ゆらぎ。
// 四捨五入し、最低 1。会心は設けない。
namespace EvsCombat
{
	// 防御が被害を減らす基準。防御がこの値と同じなら、被害は半分になる（仮の値）。
	constexpr float DefenseScale = 100.f;
	// ゆらぎの幅（仮の値）。
	constexpr float VarianceMin = 0.9f;
	constexpr float VarianceMax = 1.1f;

	struct FDamageInput
	{
		float Attack = 0.f;
		float Defense = 0.f;
		// 行動の威力の倍率（技や魔法ごとの強さ）。
		float PowerScale = 1.f;
		// 受ける側の倍率（属性の耐性、防御の構えなど）。0 なら被害を受けない。
		float TakenScale = 1.f;
	};

	// 速さで攻撃が外れる確率（原作の「すばやさが高いと、敵の攻撃を受けないことがある」。DEC-213）。
	// 【仮】（受ける人の速さ − 攻撃する人の速さ）÷ EvadeDivisor を、0〜MaxEvadeChance に収める。
	constexpr float EvadeDivisor = 400.f;
	constexpr float MaxEvadeChance = 0.35f;
	inline float EvadeChance(float DefenderAgility, float AttackerAgility)
	{
		return FMath::Clamp((DefenderAgility - AttackerAgility) / EvadeDivisor, 0.f, MaxEvadeChance);
	}
	// よけた動きを見せる時間（秒）。【仮】
	constexpr float DodgeShowSec = 0.5f;

	// Roll は 0〜1 の一様な乱数。VarianceMin〜VarianceMax のゆらぎに引き伸ばす。
	// 攻撃・威力・受ける側の倍率のどれかが 0 以下なら 0 を返す（当たっても被害がない）。
	EVSMASS_API float ComputeDamage(const FDamageInput& In, float Roll);
}
