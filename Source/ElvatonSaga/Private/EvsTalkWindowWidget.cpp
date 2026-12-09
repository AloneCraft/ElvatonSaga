#include "EvsTalkWindowWidget.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/STextBlock.h"

void SEvsTalkWindow::Construct(const FArguments& InArgs)
{
	auto Font = [](int32 Size) { return FCoreStyle::GetDefaultFontStyle("Regular", Size); };
	const FSlateBrush* White = FCoreStyle::Get().GetBrush("WhiteBrush");
	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(18.f, 0.f, 0.f, 0.f)
		[
			// 名前の札：白い縁の小さな黒い箱を、窓の上の縁に重ねる。
			SNew(SBorder).BorderImage(White).BorderBackgroundColor(FLinearColor::White).Padding(3.f)
			[
				SNew(SBorder).BorderImage(White).BorderBackgroundColor(FLinearColor::Black).Padding(FMargin(10.f, 2.f))
				[
					SNew(STextBlock).Font(Font(16)).ColorAndOpacity(FLinearColor::White).Text(InArgs._Speaker)
				]
			]
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SBorder).BorderImage(White).BorderBackgroundColor(FLinearColor::White).Padding(4.f)
			[
				SNew(SBorder).BorderImage(White).BorderBackgroundColor(FLinearColor::Black).Padding(FMargin(22.f, 16.f, 22.f, 10.f))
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
		]
	];
}
