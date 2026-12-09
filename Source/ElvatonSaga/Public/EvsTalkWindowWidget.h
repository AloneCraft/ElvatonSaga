#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

// 会話の窓（DEC-291）：原作（ファミコン版）の雰囲気を借りた、黒地に白い縁の窓。縁の上に話す人の名前の札。
// 1 行 20 字・3 行が入る大きさで、右下に ▼。ゲームの画面（SEvsHudWidget）と、イベントの編集画面の窓のプレビューが同じものを使う。
// 出す文（1 文字ずつ出した途中の文）と ▼ を出すかは、使う側が決める。
class ELVATONSAGA_API SEvsTalkWindow : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SEvsTalkWindow) {}
		SLATE_ATTRIBUTE(FText, Speaker)
		SLATE_ATTRIBUTE(FText, Text)
		SLATE_ATTRIBUTE(EVisibility, ArrowVisibility)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
};
