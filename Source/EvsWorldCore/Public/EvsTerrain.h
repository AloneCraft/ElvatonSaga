#pragma once

#include "CoreMinimal.h"
#include "EvsTerrain.generated.h"

// 山地（粗い配置図の要素）。楕円で指定する。
USTRUCT()
struct EVSWORLDCORE_API FEvsMountainDef
{
	GENERATED_BODY()

	UPROPERTY() FString Id;
	UPROPERTY() FString Name;
	UPROPERTY() FVector2D Center = FVector2D::ZeroVector;      // m
	UPROPERTY() FVector2D RadiusM = FVector2D(500.0, 500.0);   // [長径方向, 短径方向]
	UPROPERTY() double YawDeg = 0.0;
	UPROPERTY() double PeakHeightM = 300.0;
};

// 基本地形の設定。数値は 03_生成規則.md の定数表と同じ。
USTRUCT()
struct EVSWORLDCORE_API FEvsTerrainSettings
{
	GENERATED_BODY()

	UPROPERTY() int64 Seed = 1;
	UPROPERTY() double PlainBaseHeightM = 20.0;
	UPROPERTY() double NoiseAmplitudeM = 12.0;
	UPROPERTY() double NoiseWavelengthM = 800.0;
	UPROPERTY() int32 NoiseOctaves = 5;
	UPROPERTY() double RidgeWavelengthM = 300.0;
};

// 基本地形の高さを、場所だけから計算する（生成規則 G1）。
// 作った後は中身を変えないので、どのスレッドから呼んでもよい。
class EVSWORLDCORE_API FEvsTerrainSampler
{
public:
	FEvsTerrainSampler() = default;
	FEvsTerrainSampler(const FEvsTerrainSettings& InSettings, const TArray<FEvsMountainDef>& InMountains);

	// 地点 (x, y)［m］の高さ［m］。
	double BaseHeight(double X, double Y) const;

	const FEvsTerrainSettings& GetSettings() const { return Settings; }

private:
	struct FMountain
	{
		double CenterX, CenterY, InvRadiusX, InvRadiusY, CosYaw, SinYaw, Peak;
	};

	double GradientNoise(double X, double Y, uint64 Layer) const;

	FEvsTerrainSettings Settings;
	TArray<FMountain> Mountains;
};
