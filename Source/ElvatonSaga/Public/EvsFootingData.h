#pragma once

#include "CoreMinimal.h"
#include "EvsFooting.h"
#include "EvsFootingData.generated.h"

// 足場の悪い所のデータ（GameData/footing_areas.json。仕様書 11.03、決定記録 DEC-314 の (4)）。
// 座標は世界の座標（m。X が北・Y が東）。多角形の中で、歩く速さが speedScale 倍になる。判定は EvsMass の EvsFooting。

USTRUCT()
struct ELVATONSAGA_API FEvsFootingPoint
{
	GENERATED_BODY()

	UPROPERTY() double X = 0.0;
	UPROPERTY() double Y = 0.0;
};

USTRUCT()
struct ELVATONSAGA_API FEvsFootingAreaDef
{
	GENERATED_BODY()

	UPROPERTY() FName Id;
	UPROPERTY() FString World;				// 世界の ID（W1 など）。いまの世界と合うものだけを使う
	UPROPERTY() FString Kind;				// "mud"（ぬかるみ）・"rock"（岩場）・"marsh"（湿原。説明書の地形。船は入れない。DEC-327）
	UPROPERTY() float SpeedScale = 0.f;		// 歩く速さの倍率（0 より大きく 1 以下。書き忘れは 0 のままなので断る）
	UPROPERTY() TArray<FEvsFootingPoint> Polygon;	// 領域の形（点が 3 つ以上）
};

USTRUCT()
struct ELVATONSAGA_API FEvsFootingFile
{
	GENERATED_BODY()

	UPROPERTY() TArray<FEvsFootingAreaDef> Areas;
};

namespace EvsFootingData
{
	// 検査。点が 3 つ未満・speedScale が 0 より大きく 1 以下でない・kind が mud・rock・marsh のどれでもない・ID が空か重複・世界が空、を断る（ファイル名は付けない）。
	ELVATONSAGA_API bool Validate(const FEvsFootingFile& File, TArray<FString>& OutErrors);

	// 世界の ID が合う領域だけを、判定用の形（EvsMass の FEvsFootingArea）にして返す。
	ELVATONSAGA_API TArray<FEvsFootingArea> Select(const FEvsFootingFile& File, const FString& WorldId);
}
