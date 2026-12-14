#pragma once

#include "CoreMinimal.h"
#include "EvsChapters.generated.h"

// 物語の章（実装計画 段階5・DEC-318）。正本は GameData/chapters.json。
// 章は手順の並び。手順は「物語の印が立った」か「ある場所に着いた」で済み、済むと次の手順へ進む。
// 画面の隅には、章の名前といまの手順の目的を 1 行で出す。
// ここはデータの型と、ゲームの世界に触れない決まり（確かめる・済んだか・条件）だけを持つ。

// 場面の台詞 1 行。who が "hero" なら主人公の名前、空なら地の文（話す人の名前を出さない）。
USTRUCT()
struct ELVATONSAGA_API FEvsChapterLineDef
{
	GENERATED_BODY()

	UPROPERTY() FString Who;
	UPROPERTY() FString Text;
};

// 手順。flags のどれかが立つか、place の場所（radiusM 以内）に主人公が着くと済む（どちらか一方だけを使う）。
// 済んだとき scene があれば、会話の窓に順に出す（ゲームの画で簡単に。DEC-312）。
USTRUCT()
struct ELVATONSAGA_API FEvsChapterStepDef
{
	GENERATED_BODY()

	UPROPERTY() FString Goal;				// 画面の隅に出す、いまの目的
	UPROPERTY() TArray<FName> Flags;		// どれか 1 つが立てば済む（story. で始まる印）
	UPROPERTY() FVector2D Place = FVector2D::ZeroVector;	// 着く場所（m。world が偽なら章の町の中心からのずれ）
	UPROPERTY() bool World = false;
	UPROPERTY() double RadiusM = 0.0;		// 0 なら場所を使わない
	UPROPERTY() TArray<FEvsChapterLineDef> Scene;
	// 済んだとき、ゲームの中の時刻を送る（脚本の「その日の夜」「翌朝」。DEC-318 の (6)）。
	// setHours が 0 以上ならその時刻（0〜24 未満）にし、nextDay が真なら日を 1 つ進める。
	UPROPERTY() double SetHours = -1.0;
	UPROPERTY() bool NextDay = false;
};

USTRUCT()
struct ELVATONSAGA_API FEvsChapterDef
{
	GENERATED_BODY()

	UPROPERTY() FName Id;					// ch01 など
	UPROPERTY() int32 Number = 1;			// 第何章か
	UPROPERTY() FString Title;				// 章の名前（「舟の出ない朝」）
	UPROPERTY() FString Town;				// 章の町（世界の町の ID）。場所と出発点の基準
	UPROPERTY() FVector2D Start = FVector2D::ZeroVector;	// はじめからの出発点（m。町の中心からのずれ）
	UPROPERTY() TArray<FEvsChapterStepDef> Steps;
	UPROPERTY() FString EndText;			// 章を終えたとき、画面の隅に出す文
};

USTRUCT()
struct ELVATONSAGA_API FEvsChapterFile
{
	GENERATED_BODY()

	UPROPERTY() TArray<FEvsChapterDef> Chapters;
};

namespace EvsChapter
{
	// はじめからの章。
	inline const FName FirstChapter(TEXT("ch01"));

	// 章のデータを確かめる：ID の重なり・空の名前・手順が無い・目的が空・印と場所の両方か、どちらも無い・
	// 印が story. で始まらない・半径が負。StoryFlags が空でなければ、手順の印がイベントで立つかも確かめる。誤りがあれば false。
	ELVATONSAGA_API bool Validate(const FEvsChapterFile& File, const TSet<FName>& StoryFlags, TArray<FString>& OutErrors);

	ELVATONSAGA_API const FEvsChapterDef* Find(const FEvsChapterFile& File, FName ChapterId);
	// 並びで次の章（最後の章なら nullptr）。章を終えたら、ゲームは次の章の最初の手順へ進む。
	ELVATONSAGA_API const FEvsChapterDef* Next(const FEvsChapterFile& File, FName ChapterId);

	// 手順が済んだか。HeroM は主人公の位置（m）、TownCenterM は章の町の中心（町が無ければ bHasTown を偽に）。
	ELVATONSAGA_API bool IsStepDone(const FEvsChapterStepDef& Step, TFunctionRef<bool(FName)> HasFlag, const FVector2D& HeroM, const FVector2D& TownCenterM, bool bHasTown);

	// 手順の場所（世界の m）。町を基準にする場所で町が無ければ false。
	ELVATONSAGA_API bool PlaceWorldM(const FEvsChapterStepDef& Step, const FVector2D& TownCenterM, bool bHasTown, FVector2D& OutM);

	// イベントの条件「chapter:<章>.<手順の番号>」（1 から数える）：いまの章が <章> より後か、<章> で、いまの手順がその番号以上か。
	// 章を終えたあと（Step が手順の数）は、その章のどの番号でも真。Step は 0 から数える、いまの手順。
	ELVATONSAGA_API bool AtLeast(const FEvsChapterFile& File, FName CurrentChapter, int32 CurrentStep, FName Chapter, int32 StepNumber);
	// 条件の文を分ける。形が違えば false。
	ELVATONSAGA_API bool ParseCondition(const FString& Cond, FName& OutChapter, int32& OutStepNumber);
	inline const TCHAR* ConditionPrefix = TEXT("chapter:");

	// 画面の隅の 1 行（「第 1 章　舟の出ない朝｜魚屋と話す」）。章を終えていれば EndText。
	ELVATONSAGA_API FString HudLine(const FEvsChapterDef& Chapter, int32 Step);
}
