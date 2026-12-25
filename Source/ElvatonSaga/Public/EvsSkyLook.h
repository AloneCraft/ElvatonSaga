#pragma once

#include "CoreMinimal.h"
#include "EvsGameRules.h"

// 空と明るさと雨の見た目（仕様書 04.11・04.12、利用者の決定 2026-12-06）。時刻と天候から見た目の値を決める純粋な関数。
// 見た目だけで、遊びの数値（命中・移動・戦闘）には効かせない。値はすべて【仮】。
// 明るさは「基準に対する倍率」で持つ。基準（世界のレベルの太陽や霧に元から設定された強さ）は、適用する側（UEvsWorldTimeSubsystem）が持つ。
namespace EvsSkyLook
{
	// 天候の見た目の度合い。移り変わりの途中は、前と後の間の値を取る。
	struct FWeatherParams
	{
		double SunScale = 1.0;		// 太陽と月の光の通り（雲が遮る）
		double SkyScale = 1.0;		// 空の光の通り
		double Gray = 0.0;			// 光と霧の色を灰色へ寄せる度合い 0..1
		double FogScale = 1.0;		// 霧の濃さの倍率
		double RainAmount = 0.0;	// 雨の量 0..1
	};

	// 時刻と天候から決まる見た目。
	struct FLook
	{
		double SunScale = 1.0;			// 太陽の強さの倍率（基準 = 1）
		FLinearColor SunColor = FLinearColor::White;
		double MoonScale = 0.0;			// 月の光の倍率（太陽の基準強さに対する割合）。夜でも遊べる明るさを残す
		FLinearColor MoonColor = FLinearColor::White;
		double SkyScale = 1.0;			// 空の光の強さの倍率
		FLinearColor SkyColor = FLinearColor::White;
		FLinearColor FogColor = FLinearColor::White;	// 霧が空気に足す光の色
		double FogDensityScale = 1.0;	// 霧の濃さの倍率
		double RainAmount = 0.0;		// 雨の量 0..1
	};

	// 天候が変わるときに移り変わる秒数【仮】。
	inline constexpr double TransitionSeconds = 4.0;
	// 雨粒の最大数【仮。控えめ】と、雨の降る範囲（主人公の周り）。
	inline constexpr int32 MaxRainDrops = 160;
	inline constexpr double RainRadiusCm = 1800.0;
	inline constexpr double RainHeightCm = 1400.0;
	// 夜でも残す明るさの下限（明るさの指標 Brightness がこれを下回らない）【仮】。
	inline constexpr double NightBrightnessFloor = 0.10;

	ELVATONSAGA_API FWeatherParams ParamsFor(EEvsWeather Weather);
	// Alpha = 0 で A、1 で B。0..1 の外は丸める。
	ELVATONSAGA_API FWeatherParams Lerp(const FWeatherParams& A, const FWeatherParams& B, double Alpha);
	// 時刻と天候の度合いから見た目の値を決める。同じ入力なら同じ値。
	ELVATONSAGA_API FLook Compute(double Hours, const FWeatherParams& Weather);
	inline FLook Compute(double Hours, EEvsWeather Weather) { return Compute(Hours, ParamsFor(Weather)); }
	// 明るさの目安（試験と調整用）。太陽 + 月 + 空の光の重みつき和。
	ELVATONSAGA_API double Brightness(const FLook& Look);
	// 雨の量 0..1 から、降らせる雨粒の数。0 のときだけ 0。
	ELVATONSAGA_API int32 RainDropCount(double RainAmount);
	// 屋根の下（建物・ダンジョンの中）なら 0（DEC-346(10)）。
	inline int32 RainDropCountUnder(double RainAmount, bool bUnderRoof) { return bUnderRoof ? 0 : RainDropCount(RainAmount); }
	inline constexpr double RoofCheckUpCm = 5000.0;			// 頭の上を調べる高さ
	inline constexpr float RoofCheckIntervalSec = 0.1f;		// 調べる間隔
	// 色の相の赤み（赤 - 青）。朝夕の赤みの確認に使う。
	inline double Warmth(const FLinearColor& Color) { return static_cast<double>(Color.R) - static_cast<double>(Color.B); }
}
