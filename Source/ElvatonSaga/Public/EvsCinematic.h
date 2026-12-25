#pragma once

#include "CoreMinimal.h"
#include "EvsEvents.h"
#include "Misc/FrameNumber.h"

class ULevelSequence;

// 台本とシーケンサーのつなぎ（DEC-291(7)。イベントと会話の作り.md の 5 節、手引き 43）。
// シーケンスから、役の名前（人物に付けた札）と台詞の目印（line:<台詞の ID>）を読む。検査・ゲーム・編集画面が同じものを呼ぶ。
namespace EvsCinematic
{
	// 台詞の目印の名前の頭。このあとに台詞の ID を書く。
	inline constexpr const TCHAR* LineMarkPrefix = TEXT("line:");

	struct FLineMark
	{
		FName Line;			// 台詞の ID
		FFrameNumber Tick;	// 時刻（シーケンスの細かい刻み）
	};

	// 映像の命令に書いた名前のシーケンス。無ければ（名前の形がおかしいときも）nullptr。
	ELVATONSAGA_API ULevelSequence* Find(const FString& Name);
	// シーケンスの役の名前（名前の順）。
	ELVATONSAGA_API TArray<FName> Roles(const ULevelSequence& Sequence);
	// 目印の名前が指す台詞の ID。台詞の目印でなければ空。
	ELVATONSAGA_API FName LineOfMark(const FString& Label);
	// 再生の範囲の中にある台詞の目印（早い順）。同じ台詞の目印が 2 つ以上あれば、いちばん早いものだけ。
	ELVATONSAGA_API TArray<FLineMark> LineMarks(const ULevelSequence& Sequence);
	// 検査に渡す形（役の名前と、目印のある台詞の ID）。シーケンスが無ければ false。
	ELVATONSAGA_API bool ReadNames(FName Name, EvsEvent::FCinematicNames& Out);
}
