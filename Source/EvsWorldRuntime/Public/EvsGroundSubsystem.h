#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "EvsTerrain.h"
#include "EvsGroundSubsystem.generated.h"

// 歩く面の高さの表（世界座標 m の格子。値は m）。反映のときに最終の地面の高さと橋の上面を書き込んだもの（DEC-143）。
struct FEvsHeightGrid
{
	double OriginXM = 0.0;	// 升目 (0, 0) の位置
	double OriginYM = 0.0;
	double CellM = 4.0;
	int32 Width = 0;
	int32 Height = 0;
	TArray<float> HeightsM;	// 行の順（Y が小さい行から）

	bool IsValid() const { return Width > 1 && Height > 1 && HeightsM.Num() == Width * Height && CellM > 0.0; }
	// 双一次の補間。表の外は端の値。
	double Sample(double XM, double YM) const
	{
		const double FX = FMath::Clamp((XM - OriginXM) / CellM, 0.0, static_cast<double>(Width - 1));
		const double FY = FMath::Clamp((YM - OriginYM) / CellM, 0.0, static_cast<double>(Height - 1));
		const int32 X0 = FMath::Min(static_cast<int32>(FX), Width - 2);
		const int32 Y0 = FMath::Min(static_cast<int32>(FY), Height - 2);
		const double TX = FX - X0;
		const double TY = FY - Y0;
		const double A = HeightsM[Y0 * Width + X0];
		const double B = HeightsM[Y0 * Width + X0 + 1];
		const double C = HeightsM[(Y0 + 1) * Width + X0];
		const double D = HeightsM[(Y0 + 1) * Width + X0 + 1];
		return FMath::Lerp(FMath::Lerp(A, B, TX), FMath::Lerp(C, D, TX), TY);
	}
};

// 地面の高さを答える。人物（MassEntity）の移動が、どのスレッドからでも問い合わせる。
// 地形の計算式（FEvsTerrainSampler）をそのまま使うので、ナビメッシュが無い野外でも高さが分かる。
//
// レベルの世界情報に高さの表（FEvsHeightGrid）があれば、それを使う（最終の地面と橋の上面。DEC-143）。
// 無ければ基本地形（G1）の高さを返す【暫定】（コードで組み立てる小さな場面など。町のならし・川・街道・橋を含まない）。
UCLASS()
class EVSWORLDRUNTIME_API UEvsGroundSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	// ゲームスレッドから、人物の処理が動いていないときに呼ぶ。
	void SetSampler(TSharedPtr<const FEvsTerrainSampler, ESPMode::ThreadSafe> InSampler);
	void ClearSampler();

	void SetHeightGrid(TSharedPtr<const FEvsHeightGrid, ESPMode::ThreadSafe> InGrid);
	bool HasHeightGrid() const { return Grid.IsValid(); }

	bool HasTerrain() const { return Sampler.IsValid() || Grid.IsValid(); }

	// 位置［cm］から地面の高さ［cm］を返す。地形が無ければ 0。
	double GetGroundZ(double XCm, double YCm) const;

	TSharedPtr<const FEvsTerrainSampler, ESPMode::ThreadSafe> GetSampler() const { return Sampler; }

private:
	TSharedPtr<const FEvsTerrainSampler, ESPMode::ThreadSafe> Sampler;
	TSharedPtr<const FEvsHeightGrid, ESPMode::ThreadSafe> Grid;
};
