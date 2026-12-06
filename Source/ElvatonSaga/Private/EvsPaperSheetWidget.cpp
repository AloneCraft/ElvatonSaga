#include "EvsPaperSheetWidget.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"
#include "Textures/SlateShaderResource.h"

void SEvsPaperSheet::Construct(const FArguments& InArgs)
{
	Brush = InArgs._Brush;
	Pose = InArgs._Pose;
	Settings = InArgs._Settings;
}

int32 SEvsPaperSheet::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	const FEvsPaperPose P = Pose.Get(FEvsPaperPose());
	const FVector2f Size = AllottedGeometry.GetLocalSize();

	// 1) 後ろの景色を暗くする。
	if (P.Dim > KINDA_SMALL_NUMBER)
	{
		FSlateDrawElement::MakeBox(OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(),
			FCoreStyle::Get().GetBrush("WhiteBrush"), ESlateDrawEffect::None, FLinearColor(0.f, 0.f, 0.f, P.Dim));
	}

	// 2) 紙の板。絵が無い・つぶれているときは描かない。
	const FSlateBrush* PaperBrush = Brush.Get(nullptr);
	if (!PaperBrush || !PaperBrush->GetResourceObject() || P.HeightScale < 0.01f || !FSlateApplication::IsInitialized())
	{
		return LayerId + 1;
	}
	FSlateRenderer* Renderer = FSlateApplication::Get().GetRenderer();
	if (!Renderer)
	{
		return LayerId + 1;
	}
	const FSlateResourceHandle Handle = Renderer->GetResourceHandle(*PaperBrush);
	const FSlateShaderResourceProxy* Proxy = Handle.IsValid() ? Handle.GetResourceProxy() : nullptr;
	if (!Proxy)
	{
		return LayerId + 1;
	}

	constexpr int32 Cells = 12;	// 遠近の歪みが目立たないように格子にする
	const float Unit = FMath::Min(Size.X, Size.Y);
	const FVector2f Center(Size.X * 0.5f, Size.Y * 0.5f);
	const FSlateRenderTransform& RenderTransform = AllottedGeometry.GetAccumulatedRenderTransform();

	TArray<FSlateVertex> Verts;
	TArray<SlateIndex> Indices;
	Verts.Reserve((Cells + 1) * (Cells + 1));
	Indices.Reserve(Cells * Cells * 6);
	for (int32 Row = 0; Row <= Cells; ++Row)
	{
		for (int32 Col = 0; Col <= Cells; ++Col)
		{
			const float U = static_cast<float>(Col) / Cells;
			const float V = static_cast<float>(Row) / Cells;
			const FVector2D Screen = EvsPaperUnfold::ProjectPoint(P, Settings, U, V);
			const FVector2f Local(Center.X + static_cast<float>(Screen.X) * Unit, Center.Y + static_cast<float>(Screen.Y) * Unit);
			const FVector2f Uv(Proxy->StartUV.X + Proxy->SizeUV.X * U, Proxy->StartUV.Y + Proxy->SizeUV.Y * V);
			Verts.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(RenderTransform, Local, Uv, FColor::White));
		}
	}
	for (int32 Row = 0; Row < Cells; ++Row)
	{
		for (int32 Col = 0; Col < Cells; ++Col)
		{
			const SlateIndex I0 = static_cast<SlateIndex>(Row * (Cells + 1) + Col);
			const SlateIndex I1 = static_cast<SlateIndex>(I0 + 1);
			const SlateIndex I2 = static_cast<SlateIndex>(I0 + (Cells + 1));
			const SlateIndex I3 = static_cast<SlateIndex>(I2 + 1);
			Indices.Add(I0); Indices.Add(I1); Indices.Add(I2);
			Indices.Add(I1); Indices.Add(I3); Indices.Add(I2);
		}
	}
	FSlateDrawElement::MakeCustomVerts(OutDrawElements, LayerId + 1, Handle, Verts, Indices, nullptr, 0, 0);
	return LayerId + 2;
}
