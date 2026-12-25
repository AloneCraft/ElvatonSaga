#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "EvsGameTypes.h"
#include "EvsPier.generated.h"

class UInstancedStaticMeshComponent;

// 桟橋の見た目（手引き 22。DEC-459）：岸を下りる石段・水の上の板と杭・つないだ舟。桟橋 1 つにつき 1 つ置く。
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
