#pragma once

#include "CoreMinimal.h"
#include "EvsChapters.h"
#include "EvsFootingData.h"
#include "EvsMountainBreak.generated.h"

// 塞ぐ山と、品を使って崩す決まり（ドルフの山崩し。DEC-406〜408・441・442。手引き 38）。GameData/mountain_breaks.json。
// 目印の人（石碑）の前で品を使うと、品が 1 つ減り、印が立ち、山が開いて、台詞が出る。印だけを保存し、読み込むたびに世界へ当て直す。
// talker と polygon の無い行は、場所がまだ決まっていない。世界には出ず、どこで使っても何も起きない。

USTRUCT()
struct ELVATONSAGA_API FEvsMountainBreakDef
{
	GENERATED_BODY()

	UPROPERTY() FName Id;							// dolf など。生成物の SemanticId「<id>/mountain_before」「<id>/mountain_after」にも使う
	UPROPERTY() FString World;						// 世界の ID（W1 など）
	UPROPERTY() FName Talker;						// 目印（石碑）。話せる人の ID。空なら場所がまだ無い
	UPROPERTY() double UseRadiusM = 3.0;			// 目印の前とみなす距離【仮】
	UPROPERTY() FString From;						// 使える時期（話せる人の from と同じ形。空ならいつでも）
	UPROPERTY() TArray<FName> NeedFlags;			// 全部立つまで使えない（山にいる人を下ろした印）
	UPROPERTY() FString NeedText;					// NeedFlags がそろわないときの断りの文
	UPROPERTY() FName Item;							// 使う品（1 つ減る）
	UPROPERTY() FName Flag;							// 崩した印（story. で始まる）
	UPROPERTY() TArray<FEvsFootingPoint> Polygon;	// 塞ぐ範囲（世界の m。X が北・Y が東）。空なら場所がまだ無い
	UPROPERTY() TArray<FEvsChapterLineDef> Scene;	// 崩したあとの台詞（camera と mark は使えない）

	bool HasPlace() const { return !Talker.IsNone() && Polygon.Num() >= 3; }
};

USTRUCT()
struct ELVATONSAGA_API FEvsMountainBreakFile
{
	GENERATED_BODY()

	UPROPERTY() TArray<FEvsMountainBreakDef> Breaks;
};

namespace EvsMountainBreak
{
	// 検査。1 行だけで分かる誤りと、品が ItemIds にあるかを確かめる。誤りがあれば false。
	ELVATONSAGA_API bool Validate(const FEvsMountainBreakFile& File, const TSet<FName>& ItemIds, TArray<FString>& OutErrors);

	// その世界に置く行（場所のある行だけ）。
	ELVATONSAGA_API TArray<const FEvsMountainBreakDef*> Select(const FEvsMountainBreakFile& File, const FString& WorldId);

	// この品を使う行があるか（場所の無い行も含む）。
	ELVATONSAGA_API bool UsesItem(const FEvsMountainBreakFile& File, FName ItemId);

	enum class EUse : uint8
	{
		Ready,			// 使える
		Nothing,		// 何も起きない（目印から遠い・時期の前・もう崩れている）
		NeedPeople,		// まだ山に人がいる（NeedText を出す）
	};
	// 目印から DistanceM の所で使うとどうなるか。bInTime は From の時期に入っているか。
	ELVATONSAGA_API EUse CheckUse(const FEvsMountainBreakDef& Def, double DistanceM, bool bInTime, TFunctionRef<bool(FName)> HasFlag);

	// 仮の岩山の形（DEC-444）。割れる山の部品がレベルに無い間だけ使う。ふもとは塞ぐ範囲の線にぴったり合い、そこから中心へ切り立つ。
	// GroundM は (x, y)［m］の地面の高さ［m］。返すのは三角形の角（世界の m。3 点で 1 枚）で、表は外と上を向く。
	// 同じ範囲と地面なら、いつも同じ形になる。範囲が 3 点未満なら空。へこんだ形の範囲は考えていない。
	ELVATONSAGA_API TArray<FVector> StandInRock(const TArray<FEvsFootingPoint>& Polygon, TFunctionRef<double(double, double)> GroundM);
}
