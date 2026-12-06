#pragma once

#include "CoreMinimal.h"
#include "Widgets/SLeafWidget.h"
#include "Styling/SlateBrush.h"
#include "EvsPaperUnfold.h"

// 紙の地図を、画面の手前に持ち上げて傾けた 1 枚の板として描く部品（仕様書 14.08.04）。
// 後ろの景色を暗くしてから、紙の絵を遠近をつけた格子の面（UI の自前の頂点描画）として出す。
// 新しいマテリアルのアセットは使わない。手は出さない（モデルの手で広げる場面は将来の目標）。
class SEvsPaperSheet : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SEvsPaperSheet) {}
		SLATE_ATTRIBUTE(const FSlateBrush*, Brush)
		SLATE_ATTRIBUTE(FEvsPaperPose, Pose)
		SLATE_ARGUMENT(FEvsPaperUnfoldSettings, Settings)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(100.0, 100.0); }

private:
	TAttribute<const FSlateBrush*> Brush;
	TAttribute<FEvsPaperPose> Pose;
	FEvsPaperUnfoldSettings Settings;
};
