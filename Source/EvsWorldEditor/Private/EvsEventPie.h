#pragma once

#include "CoreMinimal.h"
#include "EvsEvents.h"

// イベントの編集画面の「流す」「ここから流す」（DEC-291(5)。イベントと会話の作り 7 節）：いま開いているマップで試しの場（PIE）を始め、渡されたイベントを流す。
// 流し方はゲームの側（AEvsGameMode::StartEventTrial）が持ち、ここは始まりを待つ・時間切れ・終わったあとの問い・片付けだけを行う。
namespace EvsEventPie
{
	// 状態の文が変わるたびに呼ぶ（流し始めた・流し終わった・止めた理由）。
	using FOnStatus = TFunction<void(const FString&)>;

	// 試しの場を頼む。もう何かが動いていれば始めずに false。OutMessage は状態の文。
	bool Start(const FEvsEventTrial& Trial, FOnStatus OnStatus, FString& OutMessage);
	// やめる（試しの場も止める）。動いていなければ何もしない。
	void Stop();
}
