#pragma once

#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"
#include "Styling/SlateColor.h"
#include "Widgets/SCompoundWidget.h"

class SVerticalBox;

// 窓の中の列をそろえる部品。行の文の中の '\t' を列の区切りにし、同じ列の幅を行をまたいで合わせる。
// 書体は字ごとに幅が違うので、空白を足してもそろわない。'\t' の無い行は、そのまま 1 行で出す。
namespace EvsColumns
{
	struct FLayout
	{
		TArray<float> Widths;	// 列ごとの幅（すき間は含まない）。0 の列は出さない
		TArray<bool> Right;		// 数だけの列は右に寄せる
	};
	bool IsNumber(const FString& Cell);
	// 行の最後のマスは後ろに何も並ばないので幅を決めない（数だけの列は、右寄せのために含める）。
	FLayout Measure(const TArray<FString>& Lines, TFunctionRef<float(const FString&)> Width);
	FLayout Measure(const TArray<FString>& Lines, const FSlateFontInfo& Font);
	TSharedRef<SWidget> MakeLine(const FString& Line, const FLayout& Layout, const FSlateFontInfo& Font, const TAttribute<FSlateColor>& Color);
}

// 何行かの文を、列をそろえて出す（文が変わったときだけ作り直す）。
class SEvsColumnText : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SEvsColumnText) {}
		SLATE_ATTRIBUTE(FText, Text)
		SLATE_ARGUMENT(FSlateFontInfo, Font)
		SLATE_ARGUMENT(FSlateColor, ColorAndOpacity)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

private:
	bool Refresh();	// 作り直したら true

	TAttribute<FText> Text;
	FSlateFontInfo Font;
	FSlateColor Color;
	FString Shown;
	TSharedPtr<SVerticalBox> Rows;
};
