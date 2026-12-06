#include "EvsSkyLook.h"

namespace
{
	double SkyLookSmoothStep(double Edge0, double Edge1, double X)
	{
		const double T = FMath::Clamp((X - Edge0) / (Edge1 - Edge0), 0.0, 1.0);
		return T * T * (3.0 - 2.0 * T);
	}

	FLinearColor SkyLookMix(const FLinearColor& A, const FLinearColor& B, double Alpha)
	{
		return FLinearColor(
			static_cast<float>(FMath::Lerp<double>(A.R, B.R, Alpha)),
			static_cast<float>(FMath::Lerp<double>(A.G, B.G, Alpha)),
			static_cast<float>(FMath::Lerp<double>(A.B, B.B, Alpha)), 1.f);
	}

	FLinearColor SkyLookGrayed(const FLinearColor& Color, double Gray)
	{
		const double Luma = 0.2126 * Color.R + 0.7152 * Color.G + 0.0722 * Color.B;
		return SkyLookMix(Color, FLinearColor(static_cast<float>(Luma), static_cast<float>(Luma), static_cast<float>(Luma)), Gray);
	}
}

EvsSkyLook::FWeatherParams EvsSkyLook::ParamsFor(EEvsWeather Weather)
{
	FWeatherParams Params;
	switch (Weather)
	{
	case EEvsWeather::Cloudy:
		Params.SunScale = 0.45;
		Params.SkyScale = 0.85;
		Params.Gray = 0.6;
		Params.FogScale = 1.6;
		Params.RainAmount = 0.0;
		break;
	case EEvsWeather::Rain:
		Params.SunScale = 0.25;
		Params.SkyScale = 0.7;
		Params.Gray = 0.85;
		Params.FogScale = 3.0;
		Params.RainAmount = 1.0;
		break;
	case EEvsWeather::Clear:
	default:
		break;
	}
	return Params;
}

EvsSkyLook::FWeatherParams EvsSkyLook::Lerp(const FWeatherParams& A, const FWeatherParams& B, double Alpha)
{
	const double T = FMath::Clamp(Alpha, 0.0, 1.0);
	FWeatherParams Out;
	Out.SunScale = FMath::Lerp(A.SunScale, B.SunScale, T);
	Out.SkyScale = FMath::Lerp(A.SkyScale, B.SkyScale, T);
	Out.Gray = FMath::Lerp(A.Gray, B.Gray, T);
	Out.FogScale = FMath::Lerp(A.FogScale, B.FogScale, T);
	Out.RainAmount = FMath::Lerp(A.RainAmount, B.RainAmount, T);
	return Out;
}

EvsSkyLook::FLook EvsSkyLook::Compute(double Hours, const FWeatherParams& Weather)
{
	const double Elevation = EvsWorldTime::SunElevationDeg(Hours);	// 度。昼は正、夜は負
	// 昼の度合い：地平線の少し下（-6 度）から高さ 10 度まででなめらかに 0 → 1。地平線上の日の出・日の入りは、半分弱の明るさ。
	const double Day = SkyLookSmoothStep(-6.0, 10.0, Elevation);
	// 朝夕の赤み：地平線の近く（高さ 2 度を中心に ±20 度）で強い。
	const double Warm = FMath::Square(FMath::Clamp(1.0 - FMath::Abs(Elevation - 2.0) / 20.0, 0.0, 1.0));

	FLook Look;
	Look.RainAmount = Weather.RainAmount;

	// 太陽：昼は白っぽく、朝夕はオレンジへ。くもり・雨は灰色へ寄せる。
	Look.SunScale = Day * Weather.SunScale;
	Look.SunColor = SkyLookGrayed(SkyLookMix(FLinearColor(1.0f, 0.96f, 0.90f), FLinearColor(1.0f, 0.50f, 0.25f), Warm), Weather.Gray * 0.7);

	// 月：夜（昼の度合いの裏）に、青白く弱く。雲に遮られるが、完全には消さない。
	constexpr double MoonBase = 0.18;
	Look.MoonScale = (1.0 - Day) * MoonBase * FMath::Lerp(1.0, Weather.SunScale, 0.5);
	Look.MoonColor = SkyLookGrayed(FLinearColor(0.55f, 0.66f, 1.0f), Weather.Gray * 0.5);

	// 空の光：夜でも 0.7、昼は 1。夜は青、朝夕は赤みを足す。
	Look.SkyScale = FMath::Lerp(0.7, 1.0, Day) * Weather.SkyScale;
	const FLinearColor NightSky(0.55f, 0.65f, 1.0f);
	const FLinearColor DaySky(0.85f, 0.93f, 1.0f);
	const FLinearColor DuskSky(1.0f, 0.78f, 0.62f);
	Look.SkyColor = SkyLookGrayed(SkyLookMix(SkyLookMix(NightSky, DaySky, Day), DuskSky, Warm * 0.6), Weather.Gray * 0.6);

	// 霧：夜は暗い青、昼は空色、朝夕は赤み。雨・くもりは灰色で濃く。
	const FLinearColor NightFog(0.10f, 0.14f, 0.30f);
	const FLinearColor DayFog(0.45f, 0.62f, 0.95f);
	const FLinearColor DuskFog(0.95f, 0.50f, 0.32f);
	FLinearColor Fog = SkyLookMix(NightFog, DayFog, Day);
	Fog = SkyLookMix(Fog, DuskFog, Warm * 0.7);
	// 灰色へ寄せても、元の色の明るさ（昼は明るく夜は暗い）は保つ。
	Look.FogColor = SkyLookGrayed(Fog, Weather.Gray * 0.8);
	Look.FogDensityScale = Weather.FogScale;
	return Look;
}

double EvsSkyLook::Brightness(const FLook& Look)
{
	return Look.SunScale * 1.0 + Look.MoonScale * 1.0 + Look.SkyScale * 0.3;
}

int32 EvsSkyLook::RainDropCount(double RainAmount)
{
	if (RainAmount <= 0.0)
	{
		return 0;
	}
	return FMath::Clamp(FMath::CeilToInt32(RainAmount * MaxRainDrops), 1, MaxRainDrops);
}
