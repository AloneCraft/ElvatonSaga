#pragma once

#include "CoreMinimal.h"

// ラゴンの影との封印の戦い（手引き 01 封印の戦い。決定記録 DEC-365）の数字。
// 数字は手引きの値をそのまま使う。ここに書くのは、その手順で使う分だけ（手順 2 以降の数字は、その手順で足す）。
namespace EvsSeal
{
	// 霧になる時間（秒）。倒せない人物の体力が 0 になったあと、この間は攻撃も被害も受けず、狙われず、見えない。
	constexpr double MistSec = 5.0;
	// 号令「守れ」の輪の半径（主人公から。DEC-365・366）。輪は 8 人で 1 周し、9 人目からは 1.5m ずつ外へ広がる。
	constexpr float GuardRingCm = 300.f;
	// 守りの構えのとき、重い 1 撃の被害を半分にする（DEC-365・366。手引き 01 の手順 3）。
	constexpr float GuardHitScale = 0.5f;
	// 重い 1 撃の薙ぎ：狙いまでが SweepRangeCm 以内なら、影の前方 SweepHalfAngleDeg の内側（前方 180°）の味方全員へ。
	constexpr float SweepRangeCm = 600.f;
	constexpr float SweepHalfAngleDeg = 90.f;
	// 重い 1 撃の闇の玉：狙いまでが SweepRangeCm より遠く OrbRangeCm 以内なら、狙った 1 人へ。OrbRangeCm より遠いと撃たない。
	constexpr float OrbRangeCm = 2500.f;
	// 封印の祈り（手引き 01 の手順 5）：祈れる範囲（封印の中心から。cm）・祈りの長さ・攻撃を受けたとき進みが止まる時間・掛け合いの間（秒）。
	constexpr float PrayRangeCm = 1500.f;
	constexpr double PrayerSec = 30.0;
	constexpr double PrayerHitPauseSec = 2.0;
	constexpr double BanterGapSec = 2.5;
}
