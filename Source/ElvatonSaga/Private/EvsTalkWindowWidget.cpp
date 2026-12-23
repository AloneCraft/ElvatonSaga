#include "EvsTalkWindowWidget.h"
#include "EvsGameRules.h"
#include "EvsUiFont.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "Types/PaintArgs.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/STextBlock.h"

float EvsWindowFrame::RevealWidth(float FullWidth, double Elapsed)
{
	const float Progress = static_cast<float>(FMath::Clamp(Elapsed / OpenSeconds, 0.0, 1.0));
	return FullWidth * FMath::Lerp(0.06f, 1.f, Progress);
}

namespace
{
	constexpr int32 TalkFontSize = 21;
	constexpr float TalkLineHeight = 1.15f;
	// 行の頭に置けない字（読点・「……」など）は、字数を超えても行の終わりに付く（SplitPages）。その分の余り。
	constexpr int32 TalkHangingChars = 2;
}

float EvsWindowFrame::MeasureTalkText(const FString& Line)
{
	return static_cast<float>(FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Line, EvsUi::Font(TalkFontSize)).X);
}

FVector2D EvsWindowFrame::TalkTextSize()
{
	// 字の幅は書体で違うので、ひらがなと漢字の広い方で測る。
	constexpr int32 Chars = EvsTalkWindow::CharsPerLine + TalkHangingChars;
	const float Kana = MeasureTalkText(FString::ChrN(Chars, TEXT('あ')));
	const float Kanji = MeasureTalkText(FString::ChrN(Chars, TEXT('国')));
	const float LineHeight = FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->GetMaxCharacterHeight(EvsUi::Font(TalkFontSize)) * TalkLineHeight;
	return FVector2D(FMath::CeilToFloat(FMath::Max(Kana, Kanji)), FMath::CeilToFloat(LineHeight * EvsTalkWindow::LinesPerPage));
}

void SEvsRetroWindow::Construct(const FArguments& InArgs)
{
	WindowVisibility = InArgs._WindowVisibility;
	bAnimate = InArgs._Animate;
	ForceVolatile(bAnimate);
	SetVisibility(TAttribute<EVisibility>::Create(
		TAttribute<EVisibility>::FGetter::CreateSP(this, &SEvsRetroWindow::GetWindowVisibility)));
	ChildSlot.Padding(InArgs._Padding)[InArgs._Content.Widget];
}

EVisibility SEvsRetroWindow::GetWindowVisibility() const
{
	const EVisibility Visibility = WindowVisibility.Get();
	if (!Visibility.IsVisible())
	{
		OpenedAt = -1.0;
	}
	return Visibility;
}

int32 SEvsRetroWindow::OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect,
	FSlateWindowElementList& DrawElements, int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const
{
	using namespace EvsWindowFrame;
	const double Now = Args.GetCurrentTime();
	if (OpenedAt < 0.0)
	{
		OpenedAt = Now;
	}
	const FVector2D Size = Geometry.GetLocalSize();
	const double Elapsed = bAnimate ? Now - OpenedAt : OpenSeconds;
	const float Width = RevealWidth(Size.X, Elapsed);
	const float Left = (Size.X - Width) * 0.5f;
	const FSlateBrush* White = FCoreStyle::Get().GetBrush("WhiteBrush");
	auto Fill = [&](float X, float Y, float W, float H, const FLinearColor& Color, int32 Offset)
	{
		if (W > 0.f && H > 0.f)
		{
			FSlateDrawElement::MakeBox(DrawElements, Layer + Offset,
				Geometry.ToPaintGeometry(FVector2D(W, H), FSlateLayoutTransform(FVector2D(X, Y))),
				White, ESlateDrawEffect::None, Color * Style.GetColorAndOpacityTint());
		}
	};
	// 細い線を画素に丸め、正面の白枠をその4倍にする。
	const float Scale = Geometry.GetAccumulatedLayoutTransform().GetScale();
	const float ThinLine = FMath::Max(1.f, FMath::RoundToFloat(Thin * Scale)) / Scale;
	const float ThickLine = ThinLine * (Thick / Thin);
	const float GapWidth = ThinLine * (Gap / Thin);
	const float Depth = GapWidth + ThinLine;
	const float FrontWidth = Width - Depth;
	const float FrontHeight = Size.Y - Depth;
	if (FrontWidth <= 2.f * ThickLine || FrontHeight <= 2.f * ThickLine)
	{
		Fill(Left, 0.f, Width, Size.Y, FLinearColor::Black, 0);
		return Layer;
	}

	const FLinearColor Line = FLinearColor::White;
	const float Inner = ThickLine + GapWidth;
	const float Right = Left + FrontWidth;
	Fill(Left + Depth, Depth, FrontWidth, FrontHeight, FLinearColor::Black, 0);
	Fill(Left, 0.f, FrontWidth, FrontHeight, FLinearColor::Black, 0);

	// 正面の四辺。開く途中は水平線だけを見せる。
	Fill(Left, 0.f, FrontWidth, ThickLine, Line, 1);
	Fill(Left, FrontHeight - ThickLine, FrontWidth, ThickLine, Line, 1);
	Fill(Left + Inner, Inner, FrontWidth - Inner - ThickLine, ThinLine, Line, 1);
	Fill(Left + Depth, Size.Y - ThinLine, FrontWidth, ThinLine, Line, 1);
	if (Elapsed < OpenSeconds)
	{
		return Layer + 1;
	}

	Fill(Left, ThickLine, ThickLine, FrontHeight - 2.f * ThickLine, Line, 1);
	Fill(Right - ThickLine, ThickLine, ThickLine, FrontHeight - 2.f * ThickLine, Line, 1);
	Fill(Left + Inner, Inner + ThinLine, ThinLine, FrontHeight - Inner - ThinLine - ThickLine, Line, 1);
	Fill(Left + Width - ThinLine, Depth, ThinLine, FrontHeight - ThinLine, Line, 1);

	// 右上・左下を段状に結び、背面の右辺と下辺を正面の枠につなぐ。
	const int32 Steps = FMath::RoundToInt(Depth / ThinLine);
	for (int32 Step = 0; Step < Steps; ++Step)
	{
		const float Offset = Step * ThinLine;
		Fill(Right - ThinLine + Offset, Offset, 2.f * ThinLine, ThinLine, Line, 1);
		Fill(Left + Offset, FrontHeight - ThinLine + Offset, 2.f * ThinLine, ThinLine, Line, 1);
	}
	return SCompoundWidget::OnPaint(Args, Geometry, CullingRect, DrawElements, Layer + 2, Style, bParentEnabled);
}

void SEvsTalkWindow::Construct(const FArguments& InArgs)
{
	auto Font = [](int32 Size) { return EvsUi::Font(Size); };
	const FVector2D TextSize = EvsWindowFrame::TalkTextSize();
	SetVisibility(EVisibility::SelfHitTestInvisible);
	ChildSlot
	[
		SNew(SEvsRetroWindow)
		.WindowVisibility(InArgs._WindowVisibility)
		.Animate(InArgs._Animate)
		.Padding(FMargin(26.f, 20.f, 26.f, 17.f))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(0.f, 0.f, 0.f, 7.f)
			[
				SNew(SEvsRetroWindow).Padding(FMargin(15.f, 7.f, 13.f, 15.f))
				[
					SNew(STextBlock).Font(Font(16)).ColorAndOpacity(FLinearColor::White).Text(InArgs._Speaker)
				]
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				// 1 枚分の字が入る大きさ。表示倍率はゲーム側の設定に従う。
				SNew(SBox).WidthOverride(TextSize.X).MinDesiredHeight(TextSize.Y)
				[
					SNew(SOverlay)
					+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top)
					[
						SNew(STextBlock).Font(Font(TalkFontSize)).ColorAndOpacity(FLinearColor::White).LineHeightPercentage(TalkLineHeight).Text(InArgs._Text)
					]
					+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Bottom)
					[
						SNew(STextBlock).Font(Font(16)).ColorAndOpacity(FLinearColor::White)
						.Text(FText::FromString(TEXT("▼"))).Visibility(InArgs._ArrowVisibility)
					]
				]
			]
		]
	];
}
