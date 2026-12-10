#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

struct FSlateBrush;

// 窓の枠（原作のファミコン版の窓に合わせる。2026-12-10 の利用者の指示「ウィンドウ枠を原作に合わせて」）：
// 中は透けない黒、縁は白い線、角は丸い。会話・戦闘のコマンド・店・メニュー・画面の隅の表示が同じ枠を使う。
namespace EvsWindowFrame
{
	inline constexpr float LinePx = 3.f;	// 白い縁の太さ（横 1280 の画面で）
	inline constexpr float CornerPx = 8.f;	// 角の丸み
	// 枠の絵（黒の塗り・白の縁・丸い角）。SBorder の BorderImage に渡し、BorderBackgroundColor は白のままにする。
	ELVATONSAGA_API const FSlateBrush* Brush();
}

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
