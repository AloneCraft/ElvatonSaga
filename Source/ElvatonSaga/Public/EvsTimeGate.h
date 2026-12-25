#pragma once

#include "CoreMinimal.h"
#include "EvsTimeGate.generated.h"

// 時の門の表（GameData/time_gates.json。DEC-349(13)・358・373(2)・376(4)）。2 つずつ対になり、印が立つと一行で行き来できる。

USTRUCT()
struct ELVATONSAGA_API FEvsTimeGateDef
{
	GENERATED_BODY()

	UPROPERTY() FName Id;
	UPROPERTY() FString Town;		// 町の名前（towns.json。世界の町の ID は、世界を作り直すと変わるので使わない）
	UPROPERTY() FName Link;			// 相手の門
	UPROPERTY() FName Flag;			// 門を開く印
	UPROPERTY() TArray<double> At;	// 町の広場の中心からのずれ [x, y]（m）。空なら置き場所がまだ無く、世界に出さない

	bool HasPlace() const { return At.Num() == 2; }
};

USTRUCT()
struct ELVATONSAGA_API FEvsTimeGateFile
{
	GENERATED_BODY()

	UPROPERTY() TArray<FEvsTimeGateDef> Gates;
};

namespace EvsTimeGate
{
	ELVATONSAGA_API const FEvsTimeGateDef* Find(const FEvsTimeGateFile& File, FName Id);
	ELVATONSAGA_API bool Validate(const FEvsTimeGateFile& File, const TSet<FString>& TownNames, TArray<FString>& OutErrors);
	ELVATONSAGA_API bool CanUse(const FEvsTimeGateDef& Gate, TFunctionRef<bool(FName)> HasFlag, FString& OutError);
}
