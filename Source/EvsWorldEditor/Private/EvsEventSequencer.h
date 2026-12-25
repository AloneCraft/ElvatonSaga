#pragma once

#include "CoreMinimal.h"
#include "Misc/FrameNumber.h"

class ULevelSequence;

// イベントの編集画面から、シーケンサーを開く・台詞の目印を置く（DEC-291(5)(7)。イベントと会話の作り.md の 5 節、手引き 43）。
// シーケンスの資産は保存しない（保存は、利用者がシーケンサーで行う）。
namespace EvsEventSequencer
{
	// 映像の名前（命令に書いた名前）のシーケンス。無ければ、理由を入れて nullptr。
	ULevelSequence* FindOrExplain(const FString& Name, FString& OutMessage);
	// シーケンサーで開く。開けなければ、理由を入れて false。
	bool Open(const FString& Name, FString& OutMessage);
	// 台詞の目印（line:<台詞の ID>）を、その時刻に置く。同じ名前の目印があれば、そこへ動かす。元に戻す操作（Ctrl+Z）が効く。
	bool PlaceMark(ULevelSequence& Sequence, FName Line, FFrameNumber Tick, FString& OutMessage);
	// シーケンサーで開いているシーケンスの、今の時間に置く。開いていなければ、理由を入れて false。
	bool PlaceMarkNow(const FString& Name, FName Line, FString& OutMessage);
}
