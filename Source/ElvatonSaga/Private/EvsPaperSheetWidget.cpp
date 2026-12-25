#include "EvsPaperSheetWidget.h"
#include "EvsPaperMapSubsystem.h"
#include "Fonts/FontMeasure.h"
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
	Map = InArgs._Map;
	Font = InArgs._Font;
}

void SEvsPaperSheet::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	if (UEvsPaperMapSubsystem* Sheet = Map.Get(nullptr))
	{
		Sheet->SetSheetPose(Pose.Get(FEvsPaperPose()), Settings, FVector2D(AllottedGeometry.GetLocalSize()));
	}
}

FReply SEvsPaperSheet::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	UEvsPaperMapSubsystem* Sheet = Map.Get(nullptr);
	if (!Sheet || !Sheet->IsSheetOpen())
	{
		return FReply::Unhandled();
	}
	const FVector2D At(MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition()));
	if (MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		LeftButton.Press(At, 0.0);
		LastDrag = At;
		return FReply::Handled().CaptureMouse(SharedThis(this));
	}
	if (MouseEvent.GetEffectingButton() == EKeys::RightMouseButton && Sheet->RemoveAt(At))
	{
		return FReply::Handled();
	}
	return FReply::Unhandled();
}

FReply SEvsPaperSheet::OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton || !LeftButton.IsDown())
	{
		return FReply::Unhandled();
	}
	const FVector2D At(MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition()));
	if (LeftButton.Release(At) == EvsMouseInput::EGesture::Click)
	{
		if (UEvsPaperMapSubsystem* Sheet = Map.Get(nullptr))
		{
			Sheet->Click(At);
		}
	}
	return FReply::Handled().ReleaseMouseCapture();
}

FReply SEvsPaperSheet::OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	const FVector2D At(MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition()));
	Hover = At;
	if (!LeftButton.IsDown())
	{
		return FReply::Unhandled();
	}
	LeftButton.Move(At);
	if (LeftButton.IsDragging())
	{
		if (UEvsPaperMapSubsystem* Sheet = Map.Get(nullptr))
		{
			Sheet->Drag(LastDrag, At);
		}
		LastDrag = At;
	}
	return FReply::Handled();
}

FReply SEvsPaperSheet::OnMouseWheel(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	UEvsPaperMapSubsystem* Sheet = Map.Get(nullptr);
	if (!Sheet || !Sheet->IsSheetOpen())
	{
		return FReply::Unhandled();
	}
	Sheet->ZoomAt(FVector2D(MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition())), MouseEvent.GetWheelDelta());
	return FReply::Handled();
}

void SEvsPaperSheet::OnMouseLeave(const FPointerEvent& MouseEvent)
{
	Hover.Reset();
}

void SEvsPaperSheet::OnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent)
{
	LeftButton.Cancel();
}

void SEvsPaperSheet::PaintMarks(const UEvsPaperMapSubsystem& Sheet, const FGeometry& AllottedGeometry, FSlateWindowElementList& OutDrawElements, int32 LayerId) const
{
	const FLinearColor Ink = FLinearColor::FromSRGBColor(FColor(74, 40, 20));		// 濃い茶色のインク【仮】
	const FLinearColor Paper = FLinearColor::FromSRGBColor(FColor(240, 228, 200));
	const FVector2D Size(AllottedGeometry.GetLocalSize());
	auto Lines = [&](const TArray<FVector2D>& Points, float Thickness)
	{
		FSlateDrawElement::MakeLines(OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(), Points, ESlateDrawEffect::None, Ink, true, Thickness);
	};
	const FEvsPaperProjector& Projector = Sheet.GetProjector();
	for (const FEvsPaperMark& Mark : Sheet.GetMarks())
	{
		if (!Projector.IsOnMap(Mark.At))
		{
			continue;	// ほかの地図にだけある所の丸
		}
		const FVector2D At = Projector.WorldToScreen(Mark.At);
		constexpr int32 Sides = 24;
		TArray<FVector2D> Ring;
		for (int32 Side = 0; Side <= Sides; ++Side)
		{
			const double Angle = 2.0 * UE_DOUBLE_PI * Side / Sides;
			Ring.Add(At + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * (EvsPaperMarks::DiameterPx * 0.5 - 1.5));
		}
		Lines(Ring, 3.f);
	}
	// 紙の色の札に書いた字。At の右へ出し、はみ出すなら左へ寄せる。
	auto Label = [&](const FString& Text, FVector2D At)
	{
		const FVector2D TextSize(FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Text, Font));
		const FVector2D Box = TextSize + FVector2D(16.0, 8.0);
		At.X = FMath::Clamp(At.X, 0.0, FMath::Max(0.0, Size.X - Box.X));
		At.Y = FMath::Clamp(At.Y, 0.0, FMath::Max(0.0, Size.Y - Box.Y));
		FSlateDrawElement::MakeBox(OutDrawElements, LayerId + 1, AllottedGeometry.ToPaintGeometry(FVector2f(Box), FSlateLayoutTransform(FVector2f(At))),
			FCoreStyle::Get().GetBrush("WhiteBrush"), ESlateDrawEffect::None, Paper);
		FSlateDrawElement::MakeText(OutDrawElements, LayerId + 2, AllottedGeometry.ToPaintGeometry(FVector2f(TextSize), FSlateLayoutTransform(FVector2f(At + FVector2D(8.0, 4.0)))),
			Text, Font, ESlateDrawEffect::None, Ink);
	};
	const TOptional<FVector2D> Pointer = Sheet.IsPadCursorShown() ? TOptional<FVector2D>(Sheet.GetPadCursor()) : Hover;
	if (Pointer)
	{
		if (const FString Note = Sheet.GetNoteAt(*Pointer); !Note.IsEmpty())
		{
			Label(Note, *Pointer + FVector2D(EvsPaperMarks::DiameterPx, -EvsPaperMarks::DiameterPx));
		}
	}
	if (Sheet.IsPadCursorShown())
	{
		const FVector2D At = Sheet.GetPadCursor();
		Lines({ At - FVector2D(10.0, 0.0), At + FVector2D(10.0, 0.0) }, 2.f);
		Lines({ At - FVector2D(0.0, 10.0), At + FVector2D(0.0, 10.0) }, 2.f);
	}
	if (const FString Notice = Sheet.GetNotice(FPlatformTime::Seconds()); !Notice.IsEmpty())
	{
		Label(Notice, FVector2D(Size.X * 0.5 - 100.0, Size.Y * 0.88));
	}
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

	// 2) 折れた紙。絵が無い・まだ出ていないときは描かない。
	const FSlateBrush* PaperBrush = Brush.Get(nullptr);
	if (!PaperBrush || !PaperBrush->GetResourceObject() || P.Scale < 0.01f || !FSlateApplication::IsInitialized())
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

	const UEvsPaperMapSubsystem* Sheet = Map.Get(nullptr);
	FEvsPaperProjector Projector = Sheet ? Sheet->GetProjector() : FEvsPaperProjector();	// 折り目・拡大は、開いている地図のもの
	Projector.Pose = P;
	Projector.Settings = Settings;
	Projector.Size = FVector2D(Size);
	const FEvsPaperSurface Surface = Projector.MakeSurface();
	const double Unit = Projector.Unit();
	const FSlateRenderTransform& RenderTransform = AllottedGeometry.GetAccumulatedRenderTransform();

	// 面ごとに頂点を分ける：格子の線が必ず折り目の上に来て、明暗が折り目で切り替わる。面は奥から手前の順に並んでいる。
	constexpr int32 Cells = 8;	// 1 つの面を分ける数。遠近の歪みが目立たないように格子にする
	TArray<FSlateVertex> Verts;
	TArray<SlateIndex> Indices;
	Verts.Reserve(Surface.Panels.Num() * (Cells + 1) * (Cells + 1));
	Indices.Reserve(Surface.Panels.Num() * Cells * Cells * 6);
	for (const FEvsPaperPanel& Panel : Surface.Panels)
	{
		if (!Panel.bFront)
		{
			continue;	// 裏が見えている面。すぐ手前か奥に、表の面が重なっている
		}
		const int32 First = Verts.Num();
		const uint8 Bright = static_cast<uint8>(FMath::RoundToInt(255.0 * Panel.Shade));
		const FColor Tint(Bright, Bright, Bright);
		for (int32 Row = 0; Row <= Cells; ++Row)
		{
			for (int32 Col = 0; Col <= Cells; ++Col)
			{
				const FVector2D At = Panel.UvMin + (Panel.UvMax - Panel.UvMin) * FVector2D(static_cast<double>(Col) / Cells, static_cast<double>(Row) / Cells);
				const FVector2f Local(Projector.Size * 0.5 + Surface.ProjectOn(Panel, At) * Unit);
				const FVector2f Uv(Proxy->StartUV.X + Proxy->SizeUV.X * static_cast<float>(At.X), Proxy->StartUV.Y + Proxy->SizeUV.Y * static_cast<float>(At.Y));
				Verts.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(RenderTransform, Local, Uv, Tint));
			}
		}
		for (int32 Row = 0; Row < Cells; ++Row)
		{
			for (int32 Col = 0; Col < Cells; ++Col)
			{
				const SlateIndex I0 = static_cast<SlateIndex>(First + Row * (Cells + 1) + Col);
				const SlateIndex I1 = static_cast<SlateIndex>(I0 + 1);
				const SlateIndex I2 = static_cast<SlateIndex>(I0 + (Cells + 1));
				const SlateIndex I3 = static_cast<SlateIndex>(I2 + 1);
				Indices.Add(I0); Indices.Add(I1); Indices.Add(I2);
				Indices.Add(I1); Indices.Add(I3); Indices.Add(I2);
			}
		}
	}
	if (Verts.Num() == 0)
	{
		return LayerId + 1;
	}
	FSlateDrawElement::MakeCustomVerts(OutDrawElements, LayerId + 1, Handle, Verts, Indices, nullptr, 0, 0);
	if (Sheet && Sheet->IsSheetOpen())
	{
		PaintMarks(*Sheet, AllottedGeometry, OutDrawElements, LayerId + 2);
	}
	return LayerId + 5;
}
