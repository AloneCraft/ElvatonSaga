#pragma once

#include "CoreMinimal.h"

// 説明書にある敵の性質の計算（仕様書 05.07.04、説明書の伝承 0 章の (13)）。
// 値の【仮】は、説明書にも原作の ROM にも無く、補った数値。計算だけを純粋な関数にして、Processor と試験の両方から使う。
namespace EvsTrait
{
	// 後ろからの攻撃とみなす幅（相手の正面と反対の向きから、左右それぞれこの角度まで）。【仮】
	constexpr float BackHalfAngleDeg = 60.f;
	// 「動いている」とみなす速さ（cm/秒）と、止まってもしばらく動いているとみなす時間（秒）。【仮】
	constexpr float MovingSpeedCm = 60.f;
	constexpr double MovingHoldSec = 0.4;
	// 近づく止まりを、唱え始める距離のこの割合にする（唱え始める距離の少し手前まで寄る）。
	constexpr float CastApproachRatio = 0.8f;

	// 気づく距離。止まっている相手には StillScale 倍の距離でしか気づかない（ビッグマウス：動いている者だけを狙う）。
	inline float NoticeCm(float AggroCm, float StillScale, bool bTargetMoving)
	{
		return (!bTargetMoving && StillScale < 1.f) ? AggroCm * FMath::Max(0.f, StillScale) : AggroCm;
	}

	// 一度気づいた相手を見失う距離（気づく距離の KeepScale 倍。1 以下なら気づく距離と同じ。アイスナイト）。
	inline float KeepCm(float AggroCm, float KeepScale)
	{
		return AggroCm * FMath::Max(1.f, KeepScale);
	}

	// 持ち場（Home）から LeashCm 以内にいるか（0 以下なら制限なし。ガールデン）。
	inline bool WithinLeash(float LeashCm, const FVector2D& Home, const FVector2D& Pos)
	{
		return LeashCm <= 0.f || FVector2D::Distance(Home, Pos) <= LeashCm;
	}

	// 隠れている敵が現れるか（相手との水平の距離が RevealCm 以内。サンドマン・サンドワーム）。
	inline bool ShouldReveal(float RevealCm, double DistCm)
	{
		return RevealCm > 0.f && DistCm <= RevealCm;
	}

	// 守りを Scale 倍だけ効かせたあとの守り（アイアンフィスト：0.5 なら守りの半分）。
	inline float EffectiveDefense(float Defense, float Scale)
	{
		return Defense * FMath::Clamp(Scale, 0.f, 1.f);
	}

	// 攻撃する人が、受ける人の背中側にいるか。Facing は受ける人の正面（水平・長さ 1）。
	inline bool IsBehind(const FVector2D& Victim, const FVector2D& Facing, const FVector2D& Attacker)
	{
		const FVector2D To = Attacker - Victim;
		const double Dist = To.Size();
		if (Dist < 1.0)
		{
			return false;
		}
		return FVector2D::DotProduct(To / Dist, Facing) <= -FMath::Cos(FMath::DegreesToRadians(BackHalfAngleDeg));
	}

	// 魔法を唱え始められる距離（体の端から端）か。StartCm が 0 以下なら制限なし（フレイア：6m まで近づくと唱え始める）。
	inline bool CanCast(float StartCm, float DistCm)
	{
		return StartCm <= 0.f || DistCm <= StartCm;
	}

	// 魔法を唱える前に近づく距離。唱え始める距離があれば、その手前まで寄る。
	inline float CastApproachCm(float SpellRangeCm, float StartCm)
	{
		const float Normal = SpellRangeCm * 0.8f;
		return StartCm > 0.f ? FMath::Min(Normal, StartCm * CastApproachRatio) : Normal;
	}

	// 群れの数（イルガルーン：8〜12 体）。MaxCount が 0 以下なら群れでないので、場面に書いた数のまま。
	// 場面の数が [Min, Max] に入っていればそのまま、外なら Seed から決める（同じ Seed なら同じ数。保存・読み込みで変わらない）。
	inline int32 PackCount(int32 MinCount, int32 MaxCount, int32 Authored, int32 Seed)
	{
		if (MaxCount <= 0)
		{
			return Authored;
		}
		const int32 Lo = FMath::Max(1, FMath::Min(MinCount, MaxCount));
		if (Authored >= Lo && Authored <= MaxCount)
		{
			return Authored;
		}
		const uint32 Span = static_cast<uint32>(MaxCount - Lo + 1);
		return Lo + static_cast<int32>(static_cast<uint32>(Seed) * 2654435761u % Span);
	}
}
