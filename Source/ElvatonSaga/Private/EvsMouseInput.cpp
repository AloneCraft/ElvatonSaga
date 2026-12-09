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

	EAllyClick ResolveAllyClick(FAllyClickMemo& Memo, const TArray<int32>& Selected, int32 PersonId, const FVector2D& At, double NowSec, bool bShift)
	{
		// 2 回とも選んでいる仲間の上なら、別の人でもダブルクリックとみなす（固まっている仲間の上では、
		// 同じ所を押しても下の人が入れ替わることがある。遊びの試験で見つけた）。
		const bool bDouble = Memo.PersonId != 0 && Memo.Sec >= 0.0 && NowSec - Memo.Sec <= DoubleClickSec
			&& FVector2D::Distance(Memo.At, At) <= DoubleClickPx;
		if (bDouble && Selected.Contains(PersonId) && Selected.Contains(Memo.PersonId))
		{
			Memo = FAllyClickMemo();
			return EAllyClick::OpenRing;
		}
		Memo.PersonId = PersonId;
		Memo.Sec = NowSec;
		Memo.At = At;
		if (!bShift && Selected.Num() > 1 && Selected.Contains(PersonId))
		{
			return EAllyClick::NarrowLater;
		}
		return EAllyClick::Select;
	}

	const TCHAR* RingLabel(ERingItem Item)
	{
		switch (Item)
		{
		case ERingItem::Follow: return TEXT("追従");
		case ERingItem::Attack: return TEXT("攻撃");
		case ERingItem::Hold: return TEXT("待機");
		case ERingItem::GoHere: return TEXT("ここへ行く");
		case ERingItem::AttackThis: return TEXT("この敵を攻める");
		default: return TEXT("");
		}
	}

	FVector2D RingItemCenter(const FVector2D& RingCenter, int32 Index)
	{
		// いちばん上（画面の上向き = -Y）から時計回り。
		const double Angle = -HALF_PI + TWO_PI * Index / RingItemCount;
		return RingCenter + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * RingRadiusPx;
	}

	int32 RingItemAt(const FVector2D& RingCenter, const FVector2D& Point)
	{
		int32 Best = INDEX_NONE;
		double BestDist = RingItemPx;
		for (int32 I = 0; I < RingItemCount; ++I)
		{
			const double Dist = FVector2D::Distance(RingItemCenter(RingCenter, I), Point);
			if (Dist <= BestDist)
			{
				Best = I;
				BestDist = Dist;
			}
		}
		return Best;
	}

	FVector2D ClampRingCenter(const FVector2D& Wanted, const FVector2D& ViewSize)
	{
		const double Margin = RingRadiusPx + RingItemPx + 30.0;	// 項目の札の幅も見込む
		return FVector2D(
			ViewSize.X > Margin * 2.0 ? FMath::Clamp(Wanted.X, Margin, ViewSize.X - Margin) : ViewSize.X * 0.5,
			ViewSize.Y > Margin * 2.0 ? FMath::Clamp(Wanted.Y, Margin, ViewSize.Y - Margin) : ViewSize.Y * 0.5);
	}

	FVector2D GoalSpread(const FVector2D& PointCm, int32 Index)
	{
		if (Index <= 0)
		{
			return PointCm;
		}
		// 1 周目に 6 人、2 周目に 12 人、… と外へ広げる。
		int32 Ring = 1;
		int32 Rest = Index - 1;
		while (Rest >= 6 * Ring)
		{
			Rest -= 6 * Ring;
			++Ring;
		}
		const double Angle = TWO_PI * Rest / (6 * Ring);
		return PointCm + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * GoalSpacingCm * Ring;
	}
}
