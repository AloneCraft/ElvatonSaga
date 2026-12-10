#include "EvsTalkWindowWidget.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/STextBlock.h"

const FSlateBrush* EvsWindowFrame::Brush()
{
	static const FSlateRoundedBoxBrush Frame(FLinearColor::Black, EvsWindowFrame::CornerPx, FLinearColor::White, EvsWindowFrame::LinePx);
	return &Frame;
}

void SEvsTalkWindow::Construct(const FArguments& InArgs)
{
	auto Font = [](int32 Size) { return FCoreStyle::GetDefaultFontStyle("Regular", Size); };
	const FSlateBrush* Frame = EvsWindowFrame::Brush();
	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(18.f, 0.f, 0.f, 0.f)
		[
			// 名前の札：窓と同じ枠の小さな箱を、窓の上の縁に重ねる。
			SNew(SBorder).BorderImage(Frame).Padding(FMargin(13.f, 5.f))
			[
				SNew(STextBlock).Font(Font(16)).ColorAndOpacity(FLinearColor::White).Text(InArgs._Speaker)
			]
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SBorder).BorderImage(Frame).Padding(FMargin(26.f, 20.f, 26.f, 14.f))
			[
				// 1 行 20 字・3 行が入る大きさ（ゲームでは、字の大きさの設定が画面の表示全体の倍率で効く）。
				SNew(SBox).WidthOverride(500.f).MinDesiredHeight(112.f)
				[
					SNew(SOverlay)
					+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top)
					[
						SNew(STextBlock).Font(Font(21)).ColorAndOpacity(FLinearColor::White).LineHeightPercentage(1.15f).Text(InArgs._Text)
					]
					+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Bottom)
					[
						SNew(STextBlock).Font(Font(16)).ColorAndOpacity(FLinearColor::White)
						.Text(FText::FromString(TEXT("▼")))
						.Visibility(InArgs._ArrowVisibility)
					]
				]
			]
		]
	];
}
