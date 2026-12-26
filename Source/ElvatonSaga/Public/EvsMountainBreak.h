#pragma once

#include "CoreMinimal.h"
#include "EvsChapters.h"
#include "EvsFootingData.h"
#include "EvsMountainBreak.generated.h"

struct FEvsPersonDef;
struct FEvsTalkerDef;
struct FEvsEventDef;

// 塞ぐ山の表（GameData/mountain_breaks.json。DEC-406〜408・439）。石碑を調べて「はい」を選ぶと、仲間が自分の札で山を割り、以後ずっと通れる。
// 札はその仲間の物なので、持ち物（主人公の札）は見ないし、減らさない。
// 場所（talker と polygon）を書くまで、世界には何も出ない。

USTRUCT()
struct ELVATONSAGA_API FEvsMountainBreakDef
{
	GENERATED_BODY()

	UPROPERTY() FName Id;
	UPROPERTY() FString World;						// 世界の ID（W1 など）
	UPROPERTY() FName Talker;						// 石碑（話せる人の ID）。空なら、場所がまだ無い
	UPROPERTY() int32 Person = 0;					// 自分の札で崩す仲間（人物 ID）
	UPROPERTY() FString From;						// 使える時期（話せる人の from と同じ形。空ならいつでも）
	UPROPERTY() TArray<FName> NeedFlags;			// 全部立つまで使えない
	UPROPERTY() FString AskText;					// 「はい／いいえ」の窓の、上の文
	UPROPERTY() FName Flag;							// 崩した印
	UPROPERTY() TArray<FEvsFootingPoint> Polygon;	// 塞ぐ範囲（世界の m）。空なら、場所がまだ無い
	UPROPERTY() TArray<FEvsChapterLineDef> AbsentScene;	// 仲間だが、いま動けない（戦闘不能・離脱中）ときの台詞
	UPROPERTY() TArray<FEvsChapterLineDef> NeedScene;	// NeedFlags がそろわないときの台詞
	UPROPERTY() TArray<FEvsChapterLineDef> Scene;	// 割れたあとの台詞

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
	// 石碑の台本のきっかけ（start.by）。
	inline const FName UseTrigger(TEXT("use"));

	ELVATONSAGA_API const FEvsMountainBreakDef* Find(const FEvsMountainBreakFile& File, FName Id);
	// 崩した印か、先に人を下ろした印か。
	ELVATONSAGA_API bool IsStoryFlag(const FEvsMountainBreakFile& File, FName Flag);
	// 表だけで分かる誤り。
	ELVATONSAGA_API bool Validate(const FEvsMountainBreakFile& File, const TArray<FEvsPersonDef>& People, TArray<FString>& OutErrors);
	// 場所のある行が指す先（石碑・台本・章・印）の誤り。
	ELVATONSAGA_API bool ValidateLinks(const FEvsMountainBreakFile& File, const TArray<FEvsTalkerDef>& Talkers, const TArray<FEvsEventDef>& Events, const FEvsChapterFile& Chapters, TArray<FString>& OutErrors);

	// 仮の岩山の形（DEC-472）。割れる山の部品がレベルに無い間だけ使う。ふもとは塞ぐ範囲の線にぴったり合い、そこから中心へ切り立つ。
	// GroundM は (x, y)［m］の地面の高さ［m］。返すのは三角形の角（世界の m。3 点で 1 枚）で、表は外と上を向く。
	// 同じ範囲と地面なら、いつも同じ形になる。範囲が 3 点未満なら空。へこんだ形の範囲は考えていない。
	ELVATONSAGA_API TArray<FVector> StandInRock(const TArray<FEvsFootingPoint>& Polygon, TFunctionRef<double(double, double)> GroundM);
}
