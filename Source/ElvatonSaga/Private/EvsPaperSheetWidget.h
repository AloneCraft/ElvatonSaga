#pragma once

#include "CoreMinimal.h"
#include "Widgets/SLeafWidget.h"
#include "Styling/SlateBrush.h"
#include "Fonts/SlateFontInfo.h"
#include "EvsMouseInput.h"
#include "EvsPaperUnfold.h"

class UEvsPaperMapSubsystem;

// 紙の地図を、画面の手前に持ち上げて傾けた、折り目のある紙として描く部品（仕様書 14.08.04・決定記録 DEC-451）。
// 後ろの景色を暗くしてから、折り目で折れた面の集まり（UI の自前の頂点描画）を、紙の材質（M_PaperMap）で出す。
// 面ごとの明暗は、頂点の色で渡す。手は出さない（モデルの手で広げる場面は将来の目標）。
class SEvsPaperSheet : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SEvsPaperSheet) {}
		SLATE_ATTRIBUTE(const FSlateBrush*, Brush)
		SLATE_ATTRIBUTE(FEvsPaperPose, Pose)
		SLATE_ARGUMENT(FEvsPaperUnfoldSettings, Settings)
		SLATE_ATTRIBUTE(UEvsPaperMapSubsystem*, Map)	// 丸・拡大・ずらしの持ち主。無ければ絵だけ
		SLATE_ARGUMENT(FSlateFontInfo, Font)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(100.0, 100.0); }
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;
	// 左：押して離すと丸、押したまま動かすと紙をずらす。右：丸の上なら消す（丸が無ければ「戻る」へ渡す）。ホイール：拡大。
	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseWheel(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual void OnMouseLeave(const FPointerEvent& MouseEvent) override;
	virtual void OnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent) override;

private:
	void PaintMarks(const UEvsPaperMapSubsystem& Sheet, const FGeometry& AllottedGeometry, FSlateWindowElementList& OutDrawElements, int32 LayerId) const;

	TAttribute<UEvsPaperMapSubsystem*> Map;
	FSlateFontInfo Font;
	EvsMouseInput::FButtonTracker LeftButton;
	FVector2D LastDrag = FVector2D::ZeroVector;
	TOptional<FVector2D> Hover;
	TAttribute<const FSlateBrush*> Brush;
	TAttribute<FEvsPaperPose> Pose;
	FEvsPaperUnfoldSettings Settings;
};
