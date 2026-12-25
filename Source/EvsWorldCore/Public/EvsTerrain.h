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

// 山崩れ（DEC-316）：土と岩の小山。地形の高さに、中心ほど高い盛り上がりを足し、上に大岩を置く。
// 意味データの sketch.json の "landslides"（空なら書かない）。
USTRUCT()
struct EVSWORLDCORE_API FEvsLandslideDef
{
	GENERATED_BODY()

	UPROPERTY() FString Id;
	UPROPERTY() FString Name;
	UPROPERTY() FVector2D Center = FVector2D::ZeroVector;	// m
	UPROPERTY() double RadiusM = 40.0;		// 盛り上がりの半径（10〜200）
	UPROPERTY() double HeightM = 12.0;		// 中心の高さ（1〜60）
	UPROPERTY() int32 Boulders = 6;			// 上に置く大岩の数（0〜30）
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

// 地図画像から作る高さの計算の設定（EvsMapImport.h の FEvsMaskTerrain が使う）。数値の山 420m・+200m は決定記録 DEC-112。
// 他は仮の値（NoiseAmplitudeM も仮）。レベルの世界情報にも保存するので USTRUCT にしてある。
USTRUCT()
struct EVSWORLDCORE_API FEvsMaskTerrainSettings
{
	GENERATED_BODY()

	UPROPERTY() double SeaLevelM = 0.0;
	UPROPERTY() double SeaDepthM = 20.0;
	UPROPERTY() double LakeDepthM = 6.0;
	UPROPERTY() double PlainHeightM = 20.0;
	UPROPERTY() double SandHeightM = 16.0;
	UPROPERTY() double MountainPeakM = 420.0;
	UPROPERTY() double HighExtraM = 200.0;
	UPROPERTY() double CoastWidthM = 60.0;
	UPROPERTY() double MountainRampM = 250.0;
	UPROPERTY() double NoiseAmplitudeM = 4.0; // 小さな凹凸（G1 の勾配ノイズ）の大きさ。0 で凹凸なし
	UPROPERTY() int64 Seed = 1;

	// ---- 自然なゆがみ（決定記録 DEC-119。地図画像は「言われてみれば似る」程度のイメージ）----
	// 輪郭のゆがみ：分類の表を読む位置を、勾配ノイズでこの量までずらす。0 でゆがめない。
	UPROPERTY() double WarpAmplitudeM = 200.0;
	UPROPERTY() double WarpWavelengthM = 1200.0; // ゆがみの大きな波の長さ（細かい波は 1/2、1/4）
	// 海岸の距離に足す細かいノイズの大きさ［m］と波長［m］。0 で足さない。海の中は動かさない。
	UPROPERTY() double CoastNoiseM = 20.0;
	UPROPERTY() double CoastNoiseWavelengthM = 150.0;
	// 谷：山の高さを最大でこの割合だけ下げる筋を刻む（0〜1）。0 で刻まない。山の高い所ほど深く刻まれる。
	UPROPERTY() double ValleyDepthFraction = 0.25;
	UPROPERTY() double ValleyWavelengthM = 500.0;
	// 起伏のノイズの原点（世界の m。DEC-439）。別の世界の地形をずらして置いた世界で、元と同じ起伏にするために使う。0 なら世界の中心。
	UPROPERTY() FVector2D NoiseOriginM = FVector2D::ZeroVector;
};

// 地形の分類から作った高さ（EvsMapImport.h）。作った後は中身を変えないので、共有して使う。
class FEvsMaskTerrain;
using FEvsMaskTerrainPtr = TSharedPtr<const FEvsMaskTerrain, ESPMode::ThreadSafe>;

// 基本地形の高さを、場所だけから計算する（生成規則 G1）。
// 作った後は中身を変えないので、どのスレッドから呼んでもよい。
class EVSWORLDCORE_API FEvsTerrainSampler
{
public:
	FEvsTerrainSampler() = default;
	FEvsTerrainSampler(const FEvsTerrainSettings& InSettings, const TArray<FEvsMountainDef>& InMountains);

	// 分類つき。InMaskTerrain が有効なら、BaseHeight はその高さを返す（山地の楕円は使わない）。無効なら 2 引数の版と同じ。
	FEvsTerrainSampler(const FEvsTerrainSettings& InSettings, const TArray<FEvsMountainDef>& InMountains, FEvsMaskTerrainPtr InMaskTerrain);

	// 地点 (x, y)［m］の高さ［m］。
	double BaseHeight(double X, double Y) const;

	bool HasMaskTerrain() const { return MaskTerrain.IsValid(); }
	const FEvsMaskTerrain* GetMaskTerrain() const { return MaskTerrain.Get(); }

	const FEvsTerrainSettings& GetSettings() const { return Settings; }

	// 山崩れの盛り上がりを足す（DEC-316）。作った直後、共有する前に呼ぶ。
	void SetLandslides(const TArray<FEvsLandslideDef>& InLandslides) { Landslides = InLandslides; }
	const TArray<FEvsLandslideDef>& GetLandslides() const { return Landslides; }
	// 山崩れの盛り上がりの高さ［m］（どの山崩れにもかからなければ 0）。
	double LandslideHeightM(double X, double Y) const;

	// 尾根の筋の値（0〜1）。G1 の Ridge と同じ式（1 − |勾配ノイズ|、波長 RidgeWavelengthM）。
	double RidgeValue(double X, double Y) const;

	// 波長 WavelengthM の勾配ノイズ（値は −1〜1 ほど）。Layer を変えると別のノイズになる。種は Settings.Seed。
	double NoiseValue(double X, double Y, double WavelengthM, uint64 Layer) const;

private:
	struct FMountain
	{
		double CenterX, CenterY, InvRadiusX, InvRadiusY, CosYaw, SinYaw, Peak;
	};

	double GradientNoise(double X, double Y, uint64 Layer) const;

	FEvsTerrainSettings Settings;
	TArray<FMountain> Mountains;
	FEvsMaskTerrainPtr MaskTerrain; // 作った後は変えない
	TArray<FEvsLandslideDef> Landslides;
};
