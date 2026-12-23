#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

namespace EvsWindowFrame
{
	inline constexpr double OpenSeconds = 0.20;
	inline constexpr float Thick = 4.f;
	inline constexpr float Thin = 1.f;
	inline constexpr float Gap = 2.f;
	ELVATONSAGA_API float RevealWidth(float FullWidth, double Elapsed);
	// 会話の窓の本文が要る幅と高さ。いまの字体と大きさで、1 枚の字数と行数（EvsTalkWindow::CharsPerLine・LinesPerPage）が入る。
	ELVATONSAGA_API FVector2D TalkTextSize();
	ELVATONSAGA_API float MeasureTalkText(const FString& Line);
}

// 黒地と二重枠を描く。窓を開く場合は高さを保ち、内容は枠が開いてから出す。
class ELVATONSAGA_API SEvsRetroWindow : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SEvsRetroWindow)
		: _Padding(FMargin(14.f)), _WindowVisibility(EVisibility::Visible), _Animate(false) {}
		SLATE_ARGUMENT(FMargin, Padding)
		SLATE_ATTRIBUTE(EVisibility, WindowVisibility)
		SLATE_ARGUMENT(bool, Animate)
		SLATE_DEFAULT_SLOT(FArguments, Content)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect,
		FSlateWindowElementList& DrawElements, int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const override;

private:
	EVisibility GetWindowVisibility() const;
	TAttribute<EVisibility> WindowVisibility;
	bool bAnimate = false;
	mutable double OpenedAt = -1.0;
};

// ゲームとイベント編集画面で共通の会話窓。文字送りと ▼ の状態は使う側が決める。
class ELVATONSAGA_API SEvsTalkWindow : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SEvsTalkWindow) : _WindowVisibility(EVisibility::HitTestInvisible), _Animate(false) {}
		SLATE_ATTRIBUTE(FText, Speaker)
		SLATE_ATTRIBUTE(FText, Text)
		SLATE_ATTRIBUTE(EVisibility, ArrowVisibility)
		SLATE_ATTRIBUTE(EVisibility, WindowVisibility)
		SLATE_ARGUMENT(bool, Animate)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
};
