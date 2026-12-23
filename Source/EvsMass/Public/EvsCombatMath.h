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

	// デスアイの即死（仕様書/02_世界設定/説明書の伝承.md 0 章の (2)）。
	// 目が光って WarnSec 秒後に、その時の正面 RangeCm 以内の相手へ即死を試す。主人公にも起きる。
	// 防ぐ確率 = 速さ ÷ ResistDivisor（上限 MaxResistChance）。【仮】待ち時間・向きの幅は決まっていない。
	namespace Gaze
	{
		constexpr float WarnSec = 2.f;			// 目が光ってから当たるまで
		constexpr float RangeCm = 1000.f;		// 正面 10m
		constexpr float HalfAngleDeg = 30.f;	// 【仮】正面の幅（左右それぞれ。合わせて 60 度）
		constexpr float CooldownSec = 6.f;		// 【仮】当てたあと、次に目が光るまでの待ち時間
		constexpr float ResistDivisor = 400.f;	// 防ぐ確率 = 速さ ÷ 400（速さ 100 で 25%）
		constexpr float MaxResistChance = 0.6f;
		inline float ResistChance(float Agility)
		{
			return FMath::Clamp(Agility / ResistDivisor, 0.f, MaxResistChance);
		}
		// 目の位置から Dir（水平・長さ 1）の向きの正面に、Victim がいるか（水平の距離と向きの幅で見る）。
		inline bool IsInFront(const FVector2D& From, const FVector2D& Dir, const FVector2D& Victim)
		{
			const FVector2D To = Victim - From;
			const double Dist = To.Size();
			if (Dist > RangeCm)
			{
				return false;
			}
			if (Dist < 1.0)
			{
				return true;
			}
			return FVector2D::DotProduct(To / Dist, Dir) >= FMath::Cos(FMath::DegreesToRadians(HalfAngleDeg));
		}
	}

	// 大きい体の敵（中ボス。DEC-423）。体の半径が BigBodyCm を超える分だけ、相手との距離を短く数える
	// （体の中心ではなく、体の表面に触れる・ぶつかる・矢印で拾えるように）。普通の大きさの人物では 0 で、何も変わらない。
	constexpr float BigBodyCm = 90.f;
	inline float BigBodyExtraCm(float RadiusCm) { return FMath::Max(0.f, RadiusCm - BigBodyCm); }
	// From から見て「触れる点」。中心 Center を、BigBodyExtraCm だけ From の方へ寄せた点。
	// すでに体の中にいるときは、中心の側へ 2cm の点（奥へは進めず、外へは出られる）。
	inline FVector TouchPoint(const FVector& From, const FVector& Center, float RadiusCm)
	{
		const double Extra = BigBodyExtraCm(RadiusCm);
		const FVector2D Off(Center - From);
		const double Dist = Off.Size();
		if (Extra <= 0.0 || Dist <= 2.0)
		{
			return Center;
		}
		const FVector2D Near = Off / Dist * FMath::Max(2.0, Dist - Extra);
		return FVector(From.X + Near.X, From.Y + Near.Y, Center.Z);
	}

	// エレメンタルの荷電粒子砲（DEC-421）。溜めの始まりに向きを決め、ChargeSec 秒後に、正面へまっすぐ貫く光線を撃つ。
	// 光に近い速さの粒子なので、撃ってからは速さで避けられない。溜めの間に線の上から離れれば当たらない。値はすべて【仮】。
	namespace ParticleBeam
	{
		constexpr float ChargeSec = 2.f;		// 溜め（形が変わる間）。動かず、向きも変えない。前ぶれのある大技の既定の 2 秒（DEC-344）
		constexpr float FireSec = 0.6f;			// 光線が出ている間
		constexpr float RecoverSec = 0.6f;		// 撃ち終えて、もとの形に戻るまで（動かない）
		constexpr float TotalSec = ChargeSec + FireSec + RecoverSec;	// 動きの素材（AS_名前_Beam）もこの長さで作る
		constexpr int32 Pulses = 4;				// 光線が出ている間に当たる回数
		constexpr float PulsePower = 0.7f;		// 1 回の威力（攻撃の強さに掛ける）
		constexpr float RangeCm = 1800.f;		// 届く距離
		constexpr float HalfWidthCm = 60.f;		// 光線の中心から左右へ当たる幅
		constexpr float CooldownSec = 8.f;		// 撃ち終えてから、次に溜め始めるまで
		// From から Dir（水平・長さ 1）へ伸びる光線の中に、Victim がいるか。
		inline bool IsInside(const FVector2D& From, const FVector2D& Dir, const FVector2D& Victim)
		{
			const FVector2D To = Victim - From;
			const double Along = FVector2D::DotProduct(To, Dir);
			return Along >= 0.0 && Along <= RangeCm && FMath::Abs(FVector2D::CrossProduct(Dir, To)) <= HalfWidthCm;
		}
	}

	// Roll は 0〜1 の一様な乱数。VarianceMin〜VarianceMax のゆらぎに引き伸ばす。
	// 攻撃・威力・受ける側の倍率のどれかが 0 以下なら 0 を返す（当たっても被害がない）。
	EVSMASS_API float ComputeDamage(const FDamageInput& In, float Roll);
}
