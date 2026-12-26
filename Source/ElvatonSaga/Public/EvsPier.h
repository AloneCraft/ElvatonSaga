#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "EvsGameTypes.h"
#include "EvsPier.generated.h"

class UInstancedStaticMeshComponent;

// 桟橋の仮の形の計算（m）。画面とワールドを使わない。船に乗る決まりは EvsShip（EvsGameRules.h）。
namespace EvsPierShape
{
	// X は調べる所から水の方への道のり、Y は右、Z は世界の高さ。
	struct FShape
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
	ELVATONSAGA_API FShape Make(double WaterM, TFunctionRef<double(double AlongM)> GroundM);
}

// 桟橋の見た目（手引き 22。DEC-487）：岸を下りる石段・水の上の板と杭・つないだ舟。桟橋 1 つにつき 1 つ置く。
// 調べて乗るのは、岸の上の目印の杭（AEvsServicePoint）。ここは見た目だけで、当たりは無い（水へは、歩く決まりが入れない）。
// 【暫定】形はエンジンの基本の箱。本物の桟橋と舟の美術ができたら、置き換える。
UCLASS()
class ELVATONSAGA_API AEvsPier : public AActor
{
	GENERATED_BODY()
public:
	AEvsPier();

	// PlaceM は調べる所（世界の m）。GroundZ は、位置（cm）から地面の高さ（cm）。
	void Setup(const FEvsServiceDef& Def, const FVector2D& PlaceM, TFunctionRef<double(double XCm, double YCm)> GroundZ);

	// 水ぎわまで届いて、石段と板を出したか。
	bool HasShape() const { return bHasShape; }

private:
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Stone;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Wood;
	bool bHasShape = false;
};
