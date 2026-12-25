#include "EvsGridWidget.h"
#include "EvsGameSubsystems.h"
#include "EvsGridSubsystem.h"
#include "EvsUiFont.h"
#include "Engine/GameInstance.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/IMenu.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SDPIScaler.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	constexpr int32 FontSize = 16;
	constexpr float DragPx = 6.f;		// これより動いたら、押しただけではなく引きずり
	constexpr float ButtonPx = 22.f;	// 見出しの右端の ▼ の幅
	constexpr float DashPx = 8.f, GapPx = 6.f, FlowPxPerSec = 28.f;

	const FSlateBrush* White() { return FCoreStyle::Get().GetBrush("WhiteBrush"); }

	UEvsGridSubsystem* GridOf(const TWeakObjectPtr<UGameInstance>& GameInstance)
	{
		return GameInstance.IsValid() ? GameInstance->GetSubsystem<UEvsGridSubsystem>() : nullptr;
	}
}

void SEvsGrid::Construct(const FArguments& InArgs)
{
	GameInstance = InArgs._GameInstance;
	MaxHeight = InArgs._MaxHeight;
	OnRowHover = InArgs._OnRowHover;
	OnRowClick = InArgs._OnRowClick;
	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left)
		[
			SAssignNew(Header, SHorizontalBox)
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SBox).MaxDesiredHeight_Lambda([this]() { return FOptionalSize(MaxHeight.Get(600.f)); })
			[
				SAssignNew(Scroll, SScrollBox)
				+ SScrollBox::Slot().HAlign(HAlign_Left)
				[
					SAssignNew(Rows, SVerticalBox)
				]
			]
		]
	];
}

void SEvsGrid::Leave()
{
	if (const TSharedPtr<IMenu> Open = Menu.Pin())
	{
		Open->Dismiss();
	}
	if (UEvsGridSubsystem* Grid = GridOf(GameInstance))
	{
		Grid->ClearSelection();
	}
	bPressed = bDragging = false;
}

bool SEvsGrid::Refresh()
{
	UEvsGridSubsystem* Grid = GridOf(GameInstance);
	const FName Screen = EvsMenuGrid::ScreenOf(GameInstance.Get());
	if (!Grid || !EvsMenuGrid::Build(GameInstance.Get(), Screen, Model))
	{
		return false;
	}
	const EvsGrid::FView& View = Grid->View(Screen);
	const UEvsPartySubsystem* Party = GameInstance->GetSubsystem<UEvsPartySubsystem>();
	const int32 Slot = Screen == EvsMenuGrid::Equip && Party ? Party->GetEquipSlot() + 1 : -1;	// [ ] キーで選んでいる装備の欄

	FString Now = Screen.ToString() + View.SortColumn.ToString() + (View.bDescending ? TEXT("d") : TEXT("a")) + FString::FromInt(Slot);
	for (const int32 Id : Model.Shown)
	{
		Now += FString::Printf(TEXT("#%d"), Id);
		for (const EvsGrid::FCell& Cell : Model.Find(Id)->Cells)
		{
			Now += TEXT("|") + Cell.Text;
		}
	}
	for (int32 Column = 0; Column < Model.Columns.Num(); ++Column)
	{
		const TSet<FString>* Hidden = View.Hidden.Find(Model.Columns[Column].Id);
		Now += Hidden && Hidden->Num() > 0 ? TEXT("*") : TEXT(".");
	}
	if (Now == Key)
	{
		return false;
	}
	Key = Now;

	// 列の幅：見出し（並べ替えの印と ▼ の分を足す）と、全部の行の中で、いちばん広いもの。
	const FSlateFontInfo Font = EvsUi::Font(FontSize);
	const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	TArray<float> Widths;
	for (int32 Column = 0; Column < Model.Columns.Num(); ++Column)
	{
		float Width = Measure->Measure(Model.Columns[Column].Title + TEXT(" ▲"), Font).X + ButtonPx;
		for (const EvsGrid::FRow& Row : Model.Rows)
		{
			Width = FMath::Max(Width, Measure->Measure(Row.Cells.IsValidIndex(Column) ? Row.Cells[Column].Text : FString(), Font).X);
		}
		Widths.Add(Width * 1.06f + 4.f);
	}

	auto Cell = [&Font](const TSharedRef<SWidget>& Content, float Width, TAttribute<FSlateColor> Back)
	{
		return SNew(SBorder).BorderImage(White()).BorderBackgroundColor(Back).Padding(FMargin(6.f, 2.f))
			[
				SNew(SBox).WidthOverride(Width)[Content]
			];
	};
	auto Label = [&Font](const FString& Text, TAttribute<FSlateColor> Color, bool bRight)
	{
		return SNew(SBox).HAlign(bRight ? HAlign_Right : HAlign_Left)
			[
				SNew(STextBlock).Font(Font).ColorAndOpacity(Color).Text(FText::FromString(Text))
			];
	};

	Header->ClearChildren();
	HeaderCells.Reset();
	for (int32 Column = 0; Column < Model.Columns.Num(); ++Column)
	{
		const EvsGrid::FColumn& Info = Model.Columns[Column];
		const TSet<FString>* Hidden = View.Hidden.Find(Info.Id);
		const bool bFiltered = Hidden && Hidden->Num() > 0;
		const FString Mark = View.SortColumn == Info.Id ? (View.bDescending ? TEXT(" ▼") : TEXT(" ▲")) : TEXT("");
		const TSharedRef<SWidget> Title = SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f)
			[
				Label(Info.Title + Mark, FSlateColor(Column == Slot ? FLinearColor(1.f, 0.9f, 0.5f) : FLinearColor::White), false)
			]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				// 絞り込んでいる列は、▽ を塗って色を変える。
				Label(bFiltered ? TEXT("▼") : TEXT("▽"), FSlateColor(bFiltered ? FLinearColor(1.f, 0.6f, 0.2f) : FLinearColor(0.6f, 0.6f, 0.7f)), true)
			];
		const TSharedRef<SWidget> Head = Cell(Title, Widths[Column], FSlateColor(FLinearColor(0.10f, 0.14f, 0.30f, 0.95f)));
		HeaderCells.Add(Head);
		Header->AddSlot().AutoWidth().Padding(0.f, 0.f, 2.f, 2.f)[Head];
	}

	Rows->ClearChildren();
	RowWidgets.Reset();
	for (const int32 Id : Model.Shown)
	{
		const EvsGrid::FRow& Row = *Model.Find(Id);
		const TAttribute<FSlateColor> Back = TAttribute<FSlateColor>::CreateLambda([this, Id]()
		{
			const UEvsGridSubsystem* Sub = GridOf(GameInstance);
			if (Sub && Sub->GetSelection(Model.Screen).Contains(Id))
			{
				return FSlateColor(FLinearColor(0.07f, 0.14f, 0.34f, 0.95f));
			}
			return FSlateColor(Id == Model.Cursor ? FLinearColor(0.20f, 0.17f, 0.05f, 0.95f) : FLinearColor(0.02f, 0.02f, 0.05f, 0.85f));
		});
		const TAttribute<FSlateColor> Color = TAttribute<FSlateColor>::CreateLambda([this, Id]()
		{
			return FSlateColor(Id == Model.Cursor ? FLinearColor(1.f, 0.9f, 0.5f) : FLinearColor::White);
		});
		TSharedRef<SHorizontalBox> Line = SNew(SHorizontalBox);
		for (int32 Column = 0; Column < Model.Columns.Num(); ++Column)
		{
			const bool bNumber = Row.Cells.IsValidIndex(Column) && Row.Cells[Column].bNumber;
			Line->AddSlot().AutoWidth().Padding(0.f, 0.f, 2.f, 2.f)
			[
				Cell(Label(Row.Cells.IsValidIndex(Column) ? Row.Cells[Column].Text : FString(), Color, bNumber), Widths[Column], Back)
			];
		}
		RowWidgets.Add(Line);
		Rows->AddSlot().AutoHeight()[Line];
	}
	return true;
}

void SEvsGrid::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
	if (Refresh())
	{
		SlatePrepass(AllottedGeometry.Scale);	// 測り直さないと、作り直したコマだけ字が重なる
	}
	// 矢印キーで選びが動いたら、その行が見える所まで巻く。
	const int32 At = Model.Shown.Find(Model.Cursor);
	if (Model.Cursor != ScrolledTo && RowWidgets.IsValidIndex(At))
	{
		ScrolledTo = Model.Cursor;
		Scroll->ScrollDescendantIntoView(RowWidgets[At], false);
	}
}

int32 SEvsGrid::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	int32 Layer = SCompoundWidget::OnPaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);
	const UEvsGridSubsystem* Grid = GridOf(GameInstance);
	if (!Grid)
	{
		return Layer;
	}
	++Layer;
	const double Offset = FSlateApplication::Get().GetCurrentTime() * FlowPxPerSec;
	auto Outline = [&](const FVector2D& Min, const FVector2D& Max)
	{
		for (const TPair<FVector2D, FVector2D>& Dash : EvsGrid::Dashes(Min, Max, DashPx, GapPx, Offset))
		{
			FSlateDrawElement::MakeLines(OutDrawElements, Layer, AllottedGeometry.ToPaintGeometry(),
				TArray<FVector2D>{ Dash.Key, Dash.Value }, ESlateDrawEffect::None, FLinearColor(1.f, 0.95f, 0.6f), true, 2.f);
		}
	};
	// 巻ける範囲（この部品の座標）。外に巻かれた行には線を引かない。
	const FGeometry& View = Scroll->GetPaintSpaceGeometry();
	const double Top = AllottedGeometry.AbsoluteToLocal(View.GetAbsolutePosition()).Y;
	const double Bottom = Top + Scroll->GetPaintSpaceGeometry().GetLocalSize().Y;

	// 選んだ行は、続いている分をまとめて 1 つの枠で囲む。
	const TSet<int32>& Selected = Grid->GetSelection(Model.Screen);
	for (int32 Index = 0; Index < RowWidgets.Num();)
	{
		if (!Model.Shown.IsValidIndex(Index) || !Selected.Contains(Model.Shown[Index]))
		{
			++Index;
			continue;
		}
		int32 Last = Index;
		while (Model.Shown.IsValidIndex(Last + 1) && RowWidgets.IsValidIndex(Last + 1) && Selected.Contains(Model.Shown[Last + 1]))
		{
			++Last;
		}
		const FGeometry& A = RowWidgets[Index]->GetPaintSpaceGeometry();
		const FGeometry& B = RowWidgets[Last]->GetPaintSpaceGeometry();
		const FVector2D Min = AllottedGeometry.AbsoluteToLocal(A.GetAbsolutePosition());
		const FVector2D Max = AllottedGeometry.AbsoluteToLocal(B.GetAbsolutePositionAtCoordinates(FVector2D(1.0, 1.0)));
		if (Max.Y > Top && Min.Y < Bottom)
		{
			Outline(FVector2D(Min.X, FMath::Max(Min.Y, Top)), FVector2D(Max.X, FMath::Min(Max.Y, Bottom)));
		}
		Index = Last + 1;
	}
	// 引きずっている間の矩形。
	if (bDragging)
	{
		const FVector2D A = AllottedGeometry.AbsoluteToLocal(DownAt + Args.GetWindowToDesktopTransform() * -1.0);
		const FVector2D B = AllottedGeometry.AbsoluteToLocal(DragAt + Args.GetWindowToDesktopTransform() * -1.0);
		Outline(FVector2D::Min(A, B), FVector2D::Max(A, B));
	}
	return Layer;
}

int32 SEvsGrid::RowAt(const FVector2D& Screen) const
{
	if (!Scroll->GetTickSpaceGeometry().IsUnderLocation(Screen))
	{
		return INDEX_NONE;
	}
	for (int32 Index = 0; Index < RowWidgets.Num(); ++Index)
	{
		if (RowWidgets[Index]->GetTickSpaceGeometry().IsUnderLocation(Screen))
		{
			return Index;
		}
	}
	return INDEX_NONE;
}

int32 SEvsGrid::ColumnAt(const FVector2D& Screen) const
{
	for (int32 Column = 0; Column < HeaderCells.Num(); ++Column)
	{
		const FGeometry& Geometry = HeaderCells[Column]->GetTickSpaceGeometry();
		const double Left = Geometry.GetAbsolutePosition().X;
		if (Screen.X >= Left && Screen.X < Left + Geometry.GetAbsoluteSize().X)
		{
			return Column;
		}
	}
	return INDEX_NONE;
}

FReply SEvsGrid::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Unhandled();	// 右クリックは「戻る」（HUD が受ける）
	}
	bPressed = true;
	bDragging = false;
	DownAt = DragAt = MouseEvent.GetScreenSpacePosition();
	return FReply::Handled().CaptureMouse(SharedThis(this));
}

FReply SEvsGrid::OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	const FVector2D At = MouseEvent.GetScreenSpacePosition();
	if (!bPressed)
	{
		const int32 Row = RowAt(At);
		if (Model.Shown.IsValidIndex(Row))
		{
			OnRowHover.ExecuteIfBound(Model.Shown[Row]);
		}
		return FReply::Unhandled();
	}
	DragAt = At;
	bDragging |= FVector2D::Distance(DownAt, DragAt) > DragPx;
	UEvsGridSubsystem* Grid = GridOf(GameInstance);
	if (bDragging && Grid)
	{
		const FGeometry& View = Scroll->GetTickSpaceGeometry();
		const double Top = View.GetAbsolutePosition().Y, Bottom = Top + View.GetAbsoluteSize().Y;
		const double Low = FMath::Max(FMath::Min(DownAt.Y, DragAt.Y), Top), High = FMath::Min(FMath::Max(DownAt.Y, DragAt.Y), Bottom);
		TArray<FVector2D> Spans;
		for (const TSharedPtr<SWidget>& Row : RowWidgets)
		{
			const FGeometry& Geometry = Row->GetTickSpaceGeometry();
			const double Y = Geometry.GetAbsolutePosition().Y;
			Spans.Emplace(Y, Y + Geometry.GetAbsoluteSize().Y);
		}
		TSet<int32> Ids;
		if (Low <= High)
		{
			for (const int32 Index : EvsGrid::RowsInRange(Spans, Low, High))
			{
				if (Model.Shown.IsValidIndex(Index))
				{
					Ids.Add(Model.Shown[Index]);
				}
			}
		}
		Grid->SetSelection(Model.Screen, Ids);
	}
	return FReply::Handled();
}

FReply SEvsGrid::OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton || !bPressed)
	{
		return FReply::Unhandled();
	}
	const bool bWasDrag = bDragging;
	bPressed = bDragging = false;
	if (!bWasDrag)
	{
		Click(MouseEvent.GetScreenSpacePosition());
	}
	return FReply::Handled().ReleaseMouseCapture();
}

void SEvsGrid::OnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent)
{
	bPressed = bDragging = false;
}

void SEvsGrid::Click(const FVector2D& Screen)
{
	UEvsGridSubsystem* Grid = GridOf(GameInstance);
	const int32 Column = ColumnAt(Screen);
	if (!Grid)
	{
		return;
	}
	if (HeaderCells.IsValidIndex(Column) && HeaderCells[Column]->GetTickSpaceGeometry().IsUnderLocation(Screen))
	{
		const FGeometry& Geometry = HeaderCells[Column]->GetTickSpaceGeometry();
		const double Right = Geometry.GetAbsolutePosition().X + Geometry.GetAbsoluteSize().X;
		if (Screen.X >= Right - ButtonPx * Geometry.Scale - 6.0)
		{
			ShowMenu(Screen, MakeHeaderMenu(Column));
		}
		else
		{
			EvsGrid::ClickHeader(Grid->View(Model.Screen), Model.Columns[Column].Id);
		}
		return;
	}
	const int32 Row = RowAt(Screen);
	if (!Model.Shown.IsValidIndex(Row))
	{
		Grid->ClearSelection();
		return;
	}
	const int32 Id = Model.Shown[Row];
	if (Model.Screen == EvsMenuGrid::Items)
	{
		Grid->SetSelection(Model.Screen, { Id });
		OnRowClick.ExecuteIfBound(Id);	// 持ち物は、押すと使う
		return;
	}
	if (!Grid->GetSelection(Model.Screen).Contains(Id))
	{
		Grid->SetSelection(Model.Screen, { Id });
	}
	OnRowClick.ExecuteIfBound(Id);
	const TArray<EvsMenuGrid::FChoice> Choices = Column == INDEX_NONE ? TArray<EvsMenuGrid::FChoice>()
		: EvsMenuGrid::CellChoices(GameInstance.Get(), Model, Id, Column);
	if (Choices.Num() > 0)
	{
		ShowMenu(Screen, MakeChoiceMenu(Choices));
	}
}

void SEvsGrid::ShowMenu(const FVector2D& Screen, const TSharedRef<SWidget>& Content)
{
	// 選択肢の字を、表の字と同じ大きさにする（表は画面の大きさと設定で拡大・縮小されている）。
	const float Scale = GetTickSpaceGeometry().Scale / FSlateApplication::Get().GetApplicationScale();
	const TSharedRef<SWidget> Inner = SNew(SBorder).BorderImage(White()).BorderBackgroundColor(FLinearColor(0.7f, 0.7f, 0.8f)).Padding(2.f)
		[
			SNew(SBorder).BorderImage(White()).BorderBackgroundColor(FLinearColor(0.01f, 0.01f, 0.04f)).Padding(4.f)
			[
				SNew(SBox).MaxDesiredHeight(420.f)
				[
					SNew(SScrollBox) + SScrollBox::Slot()[Content]
				]
			]
		];
	const TSharedRef<SWidget> Framed = SNew(SDPIScaler).DPIScale(Scale)[Inner];
	// キーの入力は、遊びの側に残す（focus を取らない）。
	Menu = FSlateApplication::Get().PushMenu(SharedThis(this), FWidgetPath(), Framed, Screen, FPopupTransitionEffect(FPopupTransitionEffect::None), false);
}

TSharedRef<SWidget> SEvsGrid::MakeChoiceMenu(const TArray<EvsMenuGrid::FChoice>& Choices, const TSharedPtr<SVerticalBox>& Into)
{
	const TSharedRef<SVerticalBox> Box = Into.IsValid() ? Into.ToSharedRef() : SNew(SVerticalBox);
	HoverPreview.Reset();
	const TWeakPtr<SEvsGrid> WeakThis = SharedThis(this);
	for (const EvsMenuGrid::FChoice& Choice : Choices)
	{
		const TFunction<void()> Run = Choice.Run;
		const FString Preview = Choice.Preview.IsEmpty() ? FString() : Choice.Label + TEXT("\n") + Choice.Preview;
		Box->AddSlot().AutoHeight()
		[
			SNew(SButton).ButtonStyle(FCoreStyle::Get(), "NoBorder").ContentPadding(FMargin(10.f, 3.f))
			.OnHovered_Lambda([WeakThis, Preview]() { if (const TSharedPtr<SEvsGrid> This = WeakThis.Pin()) { This->HoverPreview = Preview; } })
			.OnClicked_Lambda([Run]()
			{
				Run();
				FSlateApplication::Get().DismissAllMenus();
				return FReply::Handled();
			})
			[
				SNew(STextBlock).Font(EvsUi::Font(FontSize)).ColorAndOpacity(FLinearColor::White).Text(FText::FromString(Choice.Label))
			]
		];
	}
	return Box;
}

TSharedRef<SWidget> SEvsGrid::MakeHeaderMenu(int32 Column)
{
	const TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
	UEvsGridSubsystem* Grid = GridOf(GameInstance);
	const FName Screen = Model.Screen;
	const FName ColumnId = Model.Columns[Column].Id;
	const FSlateFontInfo Font = EvsUi::Font(FontSize);
	auto Caption = [&Box, &Font](const TCHAR* Text)
	{
		Box->AddSlot().AutoHeight().Padding(4.f, 4.f, 4.f, 2.f)
		[
			SNew(STextBlock).Font(Font).ColorAndOpacity(FLinearColor(1.f, 0.9f, 0.5f)).Text(FText::FromString(Text))
		];
	};
	// 「行動」の見出し：上は号令、下は絞り込み。
	const TArray<EvsMenuGrid::FChoice> Orders = EvsMenuGrid::HeaderChoices(GameInstance.Get(), Model, Column);
	if (Orders.Num() > 0)
	{
		const TSet<int32>& Selected = Grid->GetSelection(Screen);
		Caption(Selected.Num() > 0 ? TEXT("選んだ人へ号令") : TEXT("表の全員へ号令"));
		MakeChoiceMenu(Orders, Box);
		Caption(TEXT("絞り込み"));
	}
	const TArray<FString> Values = EvsGrid::Values(Model.Rows, Column);
	const TWeakObjectPtr<UGameInstance> Weak = GameInstance;
	auto Check = [&Box, &Font](const FString& Text, TFunction<bool()> Get, TFunction<void(bool)> Set)
	{
		Box->AddSlot().AutoHeight().Padding(4.f, 1.f)
		[
			SNew(SCheckBox)
			.IsChecked_Lambda([Get]() { return Get() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
			.OnCheckStateChanged_Lambda([Set](ECheckBoxState State) { Set(State == ECheckBoxState::Checked); })
			[
				SNew(STextBlock).Font(Font).ColorAndOpacity(FLinearColor::White).Text(FText::FromString(Text))
			]
		];
	};
	Check(TEXT("（すべて）"),
		[Weak, Screen, ColumnId]()
		{
			UEvsGridSubsystem* Sub = GridOf(Weak);
			const TSet<FString>* Hidden = Sub ? Sub->View(Screen).Hidden.Find(ColumnId) : nullptr;
			return !Hidden || Hidden->Num() == 0;
		},
		[Weak, Screen, ColumnId, Values](bool bOn)
		{
			if (UEvsGridSubsystem* Sub = GridOf(Weak))
			{
				Sub->View(Screen).Hidden.Remove(ColumnId);
				for (const FString& Value : Values)
				{
					EvsGrid::SetShown(Sub->View(Screen), ColumnId, Value, bOn);
				}
				Sub->ClearSelection();
			}
		});
	for (const FString& Value : Values)
	{
		Check(Value.IsEmpty() ? FString(TEXT("（空白）")) : Value,
			[Weak, Screen, ColumnId, Value]()
			{
				UEvsGridSubsystem* Sub = GridOf(Weak);
				return Sub && EvsGrid::IsShown(Sub->View(Screen), ColumnId, Value);
			},
			[Weak, Screen, ColumnId, Value](bool bOn)
			{
				if (UEvsGridSubsystem* Sub = GridOf(Weak))
				{
					EvsGrid::SetShown(Sub->View(Screen), ColumnId, Value, bOn);
					Sub->ClearSelection();	// 見えなくなった人を、選んだままにしない
				}
			});
	}
	return Box;
}
