#include "EvsPaperMarks.h"
#include "EvsPaperMap.h"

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

FVector2D FEvsPaperProjector::UvToScreen(const FVector2D& Uv) const
{
	return Size * 0.5 + EvsPaperUnfold::ProjectView(Pose, Settings, View, Uv) * FMath::Min(Size.X, Size.Y);
}

bool FEvsPaperProjector::ScreenToUv(const FVector2D& Screen, FVector2D& OutUv) const
{
	const double Unit = FMath::Min(Size.X, Size.Y);
	return Unit > 0.0 && EvsPaperUnfold::UnprojectView(Pose, Settings, View, (Screen - Size * 0.5) / Unit, OutUv);
}

FVector2D FEvsPaperProjector::WorldToScreen(const FVector2D& AtM) const
{
	const FEvsPaperMapSettings Map;
	return UvToScreen(EvsPaperMap::WorldToPixel(Map, WorldSizeM, AtM) / EvsPaperMap::ClampedImageSize(Map));
}

bool FEvsPaperProjector::ScreenToWorld(const FVector2D& Screen, FVector2D& OutAtM) const
{
	FVector2D Uv;
	if (!ScreenToUv(Screen, Uv) || Uv.X < 0.0 || Uv.X > 1.0 || Uv.Y < 0.0 || Uv.Y > 1.0)
	{
		return false;
	}
	const FEvsPaperMapSettings Map;
	OutAtM = EvsPaperMap::PixelToWorld(Map, WorldSizeM, Uv * EvsPaperMap::ClampedImageSize(Map));
	return true;
}

int32 FEvsPaperProjector::MarkAt(const TArray<FEvsPaperMark>& Marks, const FVector2D& Screen) const
{
	for (int32 Index = Marks.Num() - 1; Index >= 0; --Index)
	{
		if (FVector2D::Distance(WorldToScreen(Marks[Index].At), Screen) <= EvsPaperMarks::DiameterPx * 0.5)
		{
			return Index;
		}
	}
	return INDEX_NONE;
}
