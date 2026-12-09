#include "EvsMouseInput.h"

namespace EvsMouseInput
{
	void FButtonTracker::Press(const FVector2D& At, double NowSec)
	{
		bDown = true;
		bDragging = false;
		DownAt = At;
		DownSec = NowSec;
	}

	EGesture FButtonTracker::Move(const FVector2D& At)
	{
		if (!bDown || bDragging)
		{
			return EGesture::None;
		}
		if (FVector2D::Distance(At, DownAt) > DragPx)
		{
			bDragging = true;
			return EGesture::DragStart;
		}
		return EGesture::None;
	}

	EGesture FButtonTracker::Release(const FVector2D& At)
	{
		if (!bDown)
		{
			return EGesture::None;
		}
		// 離す直前の動きも数える（押して素早く動かして離したときも、ドラッグにする）。
		Move(At);
		const EGesture Result = bDragging ? EGesture::DragEnd : EGesture::Click;
		bDown = false;
		bDragging = false;
		return Result;
	}

	EGesture FButtonTracker::Cancel()
	{
		const EGesture Result = bDown && bDragging ? EGesture::DragEnd : EGesture::None;
		bDown = false;
		bDragging = false;
		return Result;
	}

	EMouseAct ResolveLeftClick(EPick Pick, bool bHasBall, bool bFree)
	{
		if (!bFree)
		{
			return EMouseAct::None;
		}
		switch (Pick)
		{
		case EPick::Ground: return EMouseAct::WalkTo;
		case EPick::Enemy: return bHasBall ? EMouseAct::ThrowAtEnemy : EMouseAct::ApproachEnemy;
		case EPick::Ally: return EMouseAct::SelectAlly;
		case EPick::Talkable: return EMouseAct::ApproachTalk;
		default: return EMouseAct::None;
		}
	}

	EMouseAct ResolveRightRelease(EGesture Gesture, bool bFree)
	{
		if (Gesture != EGesture::Click)
		{
			return EMouseAct::None;
		}
		return bFree ? EMouseAct::OpenMenu : EMouseAct::Back;
	}

	FBox2D MakeBox(const FVector2D& A, const FVector2D& B)
	{
		return FBox2D(FVector2D(FMath::Min(A.X, B.X), FMath::Min(A.Y, B.Y)), FVector2D(FMath::Max(A.X, B.X), FMath::Max(A.Y, B.Y)));
	}

	bool WalkDirection(const FVector2D& FromCm, const FVector2D& ToCm, FVector2D& OutDirection)
	{
		const FVector2D Delta = ToCm - FromCm;
		const double Length = Delta.Size();
		if (Length <= ArriveCm)
		{
			OutDirection = FVector2D::ZeroVector;
			return false;
		}
		OutDirection = Delta / Length;
		return true;
	}

	void ApplyClickSelect(TArray<int32>& InOutSelected, int32 PersonId, bool bShift)
	{
		if (!bShift)
		{
			InOutSelected.Reset();
			InOutSelected.Add(PersonId);
			return;
		}
		if (InOutSelected.Remove(PersonId) == 0)
		{
			InOutSelected.Add(PersonId);
		}
	}

	void ApplyBoxSelect(TArray<int32>& InOutSelected, const TArray<int32>& InBox, bool bShift)
	{
		if (!bShift)
		{
			InOutSelected.Reset();
		}
		for (const int32 Id : InBox)
		{
			InOutSelected.AddUnique(Id);
		}
	}
}
