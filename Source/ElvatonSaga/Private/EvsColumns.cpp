#include "EvsColumns.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/SlateRenderer.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace EvsColumns
{
	namespace
	{
		constexpr float Gap = 14.f;		// 列の間のすき間
		constexpr float Slack = 1.06f;	// 画面の大きさで縮めて描くと字の幅が少し広がるので、欠けないように幅を広げる

		void Split(const FString& Line, TArray<FString>& Cells)
		{
			Line.ParseIntoArray(Cells, TEXT("\t"), false);
		}
	}

	bool IsNumber(const FString& Cell)
	{
		bool bDigit = false;
		for (const TCHAR C : Cell)
		{
			if (FChar::IsDigit(C))
			{
				bDigit = true;
			}
			else if (!FCString::Strchr(TEXT("+-/.,:% "), C))
			{
				return false;
			}
		}
		return bDigit;
	}

	FLayout Measure(const TArray<FString>& Lines, TFunctionRef<float(const FString&)> Width)
	{
		TArray<TArray<FString>> Table;
		int32 Columns = 0;
		for (const FString& Line : Lines)
		{
			if (Line.Contains(TEXT("\t")))
			{
				Split(Line, Table.AddDefaulted_GetRef());
				Columns = FMath::Max(Columns, Table.Last().Num());
			}
		}
		FLayout Layout;
		Layout.Widths.SetNumZeroed(Columns);
		Layout.Right.SetNumZeroed(Columns);
		for (int32 Column = 0; Column < Columns; ++Column)
		{
			bool bAny = false;
			bool bNumbers = true;
			for (const TArray<FString>& Cells : Table)
			{
				if (Cells.IsValidIndex(Column) && !Cells[Column].IsEmpty())
				{
					bAny = true;
					bNumbers &= IsNumber(Cells[Column]);
				}
			}
			Layout.Right[Column] = bAny && bNumbers;
			for (const TArray<FString>& Cells : Table)
			{
				if (Cells.IsValidIndex(Column) && !Cells[Column].IsEmpty() && (Layout.Right[Column] || Column + 1 < Cells.Num()))
				{
					Layout.Widths[Column] = FMath::Max(Layout.Widths[Column], Width(Cells[Column]));
				}
			}
		}
		return Layout;
	}

	FLayout Measure(const TArray<FString>& Lines, const FSlateFontInfo& Font)
	{
		const TSharedRef<FSlateFontMeasure> Service = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
		return Measure(Lines, [&](const FString& Cell) { return static_cast<float>(Service->Measure(Cell, Font).X); });
	}

	TSharedRef<SWidget> MakeLine(const FString& Line, const FLayout& Layout, const FSlateFontInfo& Font, const TAttribute<FSlateColor>& Color)
	{
		if (!Line.Contains(TEXT("\t")))
		{
			return SNew(STextBlock).Font(Font).ColorAndOpacity(Color).Text(FText::FromString(Line));
		}
		TArray<FString> Cells;
		Split(Line, Cells);
		TSharedRef<SHorizontalBox> Box = SNew(SHorizontalBox);
		for (int32 Column = 0; Column < Cells.Num(); ++Column)
		{
			const float Width = Layout.Widths.IsValidIndex(Column) ? Layout.Widths[Column] : 0.f;
			const bool bLast = Column + 1 == Cells.Num();
			if (Width <= 0.f && (!bLast || Cells[Column].IsEmpty()))
			{
				continue;	// どの行も使わない列は、すき間も取らない
			}
			const bool bRight = Layout.Right.IsValidIndex(Column) && Layout.Right[Column];
			Box->AddSlot().AutoWidth().Padding(0.f, 0.f, bLast ? 0.f : Gap, 0.f)
			[
				SNew(SBox)
				.WidthOverride(Width > 0.f ? FOptionalSize(Width * Slack + 2.f) : FOptionalSize())
				.HAlign(bRight ? HAlign_Right : HAlign_Left)
				[
					SNew(STextBlock).Font(Font).ColorAndOpacity(Color).Text(FText::FromString(Cells[Column]))
				]
			];
		}
		return Box;
	}
}

void SEvsColumnText::Construct(const FArguments& InArgs)
{
	Text = InArgs._Text;
	Font = InArgs._Font;
	Color = InArgs._ColorAndOpacity;
	ChildSlot
	[
		SAssignNew(Rows, SVerticalBox)
	];
	Refresh();
}

void SEvsColumnText::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
	if (Refresh())
	{
		// 刻みは、字の大きさを測ったあとに来る。測り直さないと、そのコマだけ全部の字が左上に重なる。
		SlatePrepass(AllottedGeometry.Scale);
	}
}

bool SEvsColumnText::Refresh()
{
	const FString Now = Text.Get().ToString();
	if (Now == Shown)
	{
		return false;
	}
	Shown = Now;
	Rows->ClearChildren();
	TArray<FString> Lines;
	Now.ParseIntoArray(Lines, TEXT("\n"), false);
	const EvsColumns::FLayout Layout = EvsColumns::Measure(Lines, Font);
	for (const FString& Line : Lines)
	{
		Rows->AddSlot().AutoHeight()
		[
			EvsColumns::MakeLine(Line, Layout, Font, Color)
		];
	}
	return true;
}
