#pragma once

#include "CoreMinimal.h"
#include "EvsRumor.generated.h"

struct FEvsTownFacilityDef;

// うわさの広がり（GameData/rumors.json。DEC-349(13)・433。手引き 46）。
// 出来事は、起きた日から町ごとに決めた日数がたつと、その町の人に伝わる。町に伝わったかは保存せず、そのつど日を数えて決める。

// うわさが 1 つの町へ伝わる日数。
USTRUCT()
struct ELVATONSAGA_API FEvsRumorTownDef
{
	GENERATED_BODY()

	UPROPERTY() int32 Tag = 0;	// 町の札（towns.json の tag）
	UPROPERTY() FString Name;	// 町の名前（towns.json の name と同じ。読む人のためと、札の書き誤りを見つけるため）
	UPROPERTY() int32 Days = 0;	// 出来事の日から何日目に伝わるか（1〜3）
};

USTRUCT()
struct ELVATONSAGA_API FEvsRumorDef
{
	GENERATED_BODY()

	UPROPERTY() FName Id;		// 半角の英字だけ
	UPROPERTY() FString Title;	// 何のうわさか（読む人のための名前。画面には出さない）
	UPROPERTY() FName Flag;		// 出来事が起きると立つ物語の印
	UPROPERTY() TArray<FEvsRumorTownDef> Towns;	// 伝わる町。ここに無い町には、いつまでも伝わらない
};

USTRUCT()
struct ELVATONSAGA_API FEvsRumorFile
{
	GENERATED_BODY()

	UPROPERTY() TArray<FEvsRumorDef> Rumors;
};

namespace EvsRumor
{
	inline constexpr int32 MaxDays = 3;	// 【仮】いちばん遅い町（DEC-349(13)）

	// イベントの条件に書く印：story.rumor_<うわさ>_town<札>。進行の印には残さず、読むたびに日を数えて答える。
	ELVATONSAGA_API FName TownFlag(FName RumorId, int32 TownTag);
	ELVATONSAGA_API bool IsTownFlag(FName Flag);
	// 表にある町の印を全部足す（イベントの読み込みの検査で、書いてよい条件にする）。
	ELVATONSAGA_API void CollectTownFlags(const FEvsRumorFile& File, TSet<FName>& OutFlags);

	// うわさの元の印が立った日を残す、進行の印：rumor.day.<うわさ>.<日>。元の印でなければ None。
	ELVATONSAGA_API FName DayMark(const FEvsRumorFile& File, FName SourceFlag, int32 Day);
	// 町の印 Flag（TownFlag の形）の町に伝わったか。Marks は進行の印の全部、Today は今日。
	// 元の印があって日の印が無いとき（この仕組みより前の記録）は、もう伝わったとする。
	ELVATONSAGA_API bool HasReached(const FEvsRumorFile& File, FName Flag, const TArray<FName>& Marks, int32 Today);
	// 施設（town<札>_…）のある町に、元の印の出来事が伝わったか。町の札の無い施設（仮の場面）では、元の印だけで決める【仮】。
	ELVATONSAGA_API bool HasReachedService(const FEvsRumorFile& File, FName SourceFlag, FName ServiceId, const TArray<FName>& Marks, int32 Today);

	// 名前の形・重なり・町の札と名前・日数の誤りを断る（ファイル名は付けない）。
	ELVATONSAGA_API bool Validate(const FEvsRumorFile& File, const TArray<FEvsTownFacilityDef>& Towns, TArray<FString>& OutErrors);
	// 元の印をどれかのイベントが立てるか、町の印をイベントが立てていないか。EventFlags はイベントとゲームが立てる印。
	ELVATONSAGA_API bool ValidateLinks(const FEvsRumorFile& File, const TSet<FName>& EventFlags, TArray<FString>& OutErrors);
}
