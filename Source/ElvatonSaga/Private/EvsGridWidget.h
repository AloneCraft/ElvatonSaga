#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "EvsMenuGrid.h"

class IMenu;
class SScrollBox;
class SVerticalBox;
class SHorizontalBox;

// 仲間・装備・持ち物の表（DEC-428）。見出しを押すと並べ替え、見出しの ▼ で絞り込み、引きずると矩形で選ぶ。
class SEvsGrid : public SCompoundWidget
{
public:
	DECLARE_DELEGATE_OneParam(FOnRow, int32);
	SLATE_BEGIN_ARGS(SEvsGrid) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UGameInstance>, GameInstance)
		SLATE_ATTRIBUTE(float, MaxHeight)
		SLATE_EVENT(FOnRow, OnRowHover)
		SLATE_EVENT(FOnRow, OnRowClick)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	// 表を出さない画面になったら、開いている選択肢と選びをやめる。
	void Leave();
	// 中身を読み直す（変わったときだけ作り直す）。
	bool Refresh();	// 作り直したら true
	// 開いている選択肢のうち、矢印を乗せている候補の説明（装備の能力の変わり方）。無ければ空。
	FString GetHoverPreview() const { return Menu.IsValid() ? HoverPreview : FString(); }

	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual void OnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent) override;

private:
	// 画面の座標にある行（見えている順の番号）と列。無ければ INDEX_NONE。
	int32 RowAt(const FVector2D& Screen) const;
	int32 ColumnAt(const FVector2D& Screen) const;
	void Click(const FVector2D& Screen);
	void ShowMenu(const FVector2D& Screen, const TSharedRef<SWidget>& Content);
	TSharedRef<SWidget> MakeChoiceMenu(const TArray<EvsMenuGrid::FChoice>& Choices, const TSharedPtr<SVerticalBox>& Into = nullptr);
	TSharedRef<SWidget> MakeHeaderMenu(int32 Column);

	TWeakObjectPtr<UGameInstance> GameInstance;
	TAttribute<float> MaxHeight;
	FOnRow OnRowHover;
	FOnRow OnRowClick;

	EvsMenuGrid::FModel Model;
	FString Key;
	int32 ScrolledTo = -1;
	TSharedPtr<SHorizontalBox> Header;
	TSharedPtr<SScrollBox> Scroll;
	TSharedPtr<SVerticalBox> Rows;
	TArray<TSharedPtr<SWidget>> HeaderCells;
	TArray<TSharedPtr<SWidget>> RowWidgets;
	TWeakPtr<IMenu> Menu;
	FString HoverPreview;

	bool bPressed = false;
	bool bDragging = false;
	FVector2D DownAt = FVector2D::ZeroVector;
	FVector2D DragAt = FVector2D::ZeroVector;
};
