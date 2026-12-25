#pragma once

#include "CoreMinimal.h"
#include "EvsTimeGate.generated.h"

// 時の門（手引き 24・41。DEC-460）。GameData/time_gates.json。
// 町に立つ門を調べると、対になった町の門へ、一行全員が移る。女神ラナと 1 回目に話すまでは閉ざされている。お金も時間もかからない。

USTRUCT()
struct ELVATONSAGA_API FEvsTimeGateDef
{
	GENERATED_BODY()

	UPROPERTY() FName Id;
	UPROPERTY() FName Town;		// 立つ町の ID（TWN-000008 など）
	UPROPERTY() FName Link;		// 対になる門の ID
	UPROPERTY() FName Flag;		// この印が立つと開く
	UPROPERTY() FVector2D At = FVector2D::ZeroVector;	// 町の中心からのずれ（m）。書かなければ（0, 0 なら）場所がまだ無い：門を出さない

	bool HasPlace() const { return !At.IsZero(); }
};

USTRUCT()
struct ELVATONSAGA_API FEvsTimeGateFile
{
	GENERATED_BODY()

	UPROPERTY() TArray<FEvsTimeGateDef> Gates;
};

namespace EvsTimeGate
{
	inline constexpr double ArriveInM = 4.0;	// 抜けた先で立つ所：門から町の中心の方へこれだけ離れた所

	// 検査：ID の空と重なり・相手が無い・対になっていない・同じ町どうし・町か印が空、を断る。
	// TownIds が空でなければ、その中に無い町も断る（ゲームの読み込みでは世界の町がまだ分からないので空を渡し、試験が世界の町で確かめる）。
	ELVATONSAGA_API bool Validate(const FEvsTimeGateFile& File, const TSet<FName>& TownIds, TArray<FString>& OutErrors);

	ELVATONSAGA_API const FEvsTimeGateDef* Find(const FEvsTimeGateFile& File, FName GateId);

	// 通れるか。印が立っていなければ、理由の文を OutError に入れて false。
	ELVATONSAGA_API bool CanUse(const FEvsTimeGateDef& Gate, TFunctionRef<bool(FName)> HasFlag, FString& OutError);

	// この門から出てきた一行の立つ所（町の中心からのずれ m）。
	ELVATONSAGA_API FVector2D ArrivalOffsetM(const FEvsTimeGateDef& Gate);
}
