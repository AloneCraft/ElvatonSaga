#include "EvsPaperMarks.h"

FString EvsPaperMarks::CleanNote(const FString& Note)
{
	FString Out = Note;
	Out.ReplaceInline(TEXT("\r"), TEXT(""));
	Out.ReplaceInline(TEXT("\n"), TEXT(""));
	return Out.Left(MaxNote);
}

bool EvsPaperMarks::Add(TArray<FEvsPaperMark>& Marks, const FVector2D& AtM, const FString& Note)
{
	if (Marks.Num() >= MaxMarks)
	{
		return false;
	}
	FEvsPaperMark& Mark = Marks.AddDefaulted_GetRef();
	Mark.At = AtM;
	Mark.Note = CleanNote(Note);
	return true;
}

int32 EvsPaperMarks::Clamp(TArray<FEvsPaperMark>& Marks)
{
	int32 Fixed = 0;
	if (Marks.Num() > MaxMarks)
	{
		Fixed += Marks.Num() - MaxMarks;
		Marks.SetNum(MaxMarks);
	}
	for (FEvsPaperMark& Mark : Marks)
	{
		const FString Clean = CleanNote(Mark.Note);
		if (Clean != Mark.Note)
		{
			Mark.Note = Clean;
			++Fixed;
		}
	}
	return Fixed;
}

double FEvsPaperProjector::Unit() const
{
	return FMath::Min(Size.Y, Size.X / FMath::Max(0.1, Shape.Aspect));
}

FEvsPaperSurface FEvsPaperProjector::MakeSurface() const
{
	return EvsPaperUnfold::MakeSurface(Shape, Pose, Settings, View);
}

FVector2D FEvsPaperProjector::UvToScreen(const FVector2D& Uv) const
{
	return Size * 0.5 + MakeSurface().Project(Uv) * Unit();
}

bool FEvsPaperProjector::ScreenToUv(const FVector2D& Screen, FVector2D& OutUv) const
{
	const double Length = Unit();
	return Length > 0.0 && MakeSurface().Unproject((Screen - Size * 0.5) / Length, OutUv);
}

FVector2D FEvsPaperProjector::WorldToUv(const FVector2D& AtM) const
{
	const FVector2D In = (AtM + WorldOffsetM) / WorldSizeM;	// X が北、Y が東
	return FVector2D(FMath::Lerp(MapRect.X, MapRect.Z, In.Y + 0.5), FMath::Lerp(MapRect.Y, MapRect.W, 0.5 - In.X));
}

FVector2D FEvsPaperProjector::UvToWorld(const FVector2D& Uv) const
{
	const double East = (Uv.X - MapRect.X) / (MapRect.Z - MapRect.X) - 0.5;
	const double North = 0.5 - (Uv.Y - MapRect.Y) / (MapRect.W - MapRect.Y);
	return FVector2D(North, East) * WorldSizeM - WorldOffsetM;
}

FVector2D FEvsPaperProjector::WorldToScreen(const FVector2D& AtM) const
{
	return UvToScreen(WorldToUv(AtM));
}

bool FEvsPaperProjector::IsOnMap(const FVector2D& AtM) const
{
	const FVector2D In = (AtM + WorldOffsetM).GetAbs();
	return FMath::Max(In.X, In.Y) <= WorldSizeM * 0.5 + 0.01;	// 端の丸が、計算の丸めで消えない分だけ広げる
}

bool FEvsPaperProjector::ScreenToWorld(const FVector2D& Screen, FVector2D& OutAtM) const
{
	FVector2D Uv;
	if (!ScreenToUv(Screen, Uv))
	{
		return false;
	}
	const FVector2D AtM = UvToWorld(Uv);
	if (!IsOnMap(AtM))
	{
		return false;
	}
	OutAtM = AtM;
	return true;
}

int32 FEvsPaperProjector::MarkAt(const TArray<FEvsPaperMark>& Marks, const FVector2D& Screen) const
{
	const FEvsPaperSurface Surface = MakeSurface();
	for (int32 Index = Marks.Num() - 1; Index >= 0; --Index)
	{
		if (IsOnMap(Marks[Index].At)
			&& FVector2D::Distance(Size * 0.5 + Surface.Project(WorldToUv(Marks[Index].At)) * Unit(), Screen) <= EvsPaperMarks::DiameterPx * 0.5)
		{
			return Index;
		}
	}
	return INDEX_NONE;
}
