#pragma once

#include "CoreMinimal.h"
#include "EvsGameTypes.h"

struct FEvsInventoryState;

// 船（せいなるふね）の決まりと、桟橋の仮の形の計算（手引き 22。DEC-372(3)・459）。画面とワールドを使わない。
// 桟橋を調べて行き先を選ぶと、一行全員が移る。海の上を自由に走る船は無い。
namespace EvsShip
{
	inline const FName ShipItem(TEXT("key_seinaru_fune"));
	inline const FName SeaFogFlag(TEXT("story.ch09_sea_fog"));	// 沖の霧が晴れた印（DEC-441）

	// せいなるふねを持っているか。持っていなければ OutError に理由。品は減らさない。
	ELVATONSAGA_API bool CanBoard(const FEvsInventoryState& Inventory, FString& OutError);

	// FromPier（施設の ID）から行ける桟橋。施設の並び順で、いまの桟橋と、印の立っていない桟橋を除く。
	// 返す点は Services の中を指す。Services を変えたら使わない。
	ELVATONSAGA_API TArray<const FEvsServiceDef*> Destinations(const TArray<FEvsServiceDef>& Services, FName FromPier, TFunctionRef<bool(FName Flag)> HasFlag);

	// 行き先の一覧の見出し。沖の霧が晴れるまでは、出られないことを添える。
	ELVATONSAGA_API FString ChoiceHeader(bool bSeaFogged);

	// 桟橋の仮の形（m）。X は調べる所から水の方への道のり、Y は右、Z は世界の高さ。
	struct FPierShape
	{
		bool bReachesWater = false;	// 水ぎわが見つからなければ偽で、ほかは空
		double ShoreM = 0.0;		// 水ぎわまでの道のり
		TArray<FVector> Steps;		// 岸を下りる石段（上の面の中心）
		TArray<FVector> Planks;		// 水の上の板（上の面の中心）
		TArray<FVector> Posts;		// 板を支える杭（上の端）
		FVector Boat = FVector::ZeroVector;	// 舟の底の中心
	};
	inline constexpr double SearchM = 60.0;		// 【仮】水ぎわを探す長さ
	inline constexpr double StepM = 0.6;		// 【仮】石段の間
	inline constexpr double DeckM = 8.0;		// 【仮】水の上へ出す長さ
	inline constexpr double WidthM = 2.4;		// 【仮】幅
	// GroundM は、調べる所から水の方へ道のり AlongM 進んだ所の地面の高さ（m）。
	ELVATONSAGA_API FPierShape MakePierShape(double WaterM, TFunctionRef<double(double AlongM)> GroundM);
}
