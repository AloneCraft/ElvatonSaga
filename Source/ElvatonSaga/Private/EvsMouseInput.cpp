#include "EvsMouseInput.h"
#include "EvsGameTypes.h"

namespace EvsMouseInput
{
	double PickScreenPxFor(double ViewWidthPx)
	{
		return PickScreenPx * FMath::Max(1.0, ViewWidthPx / PickReferenceWidthPx);
	}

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

	void DropUnavailable(TArray<int32>& InOutPersons, const FEvsPartyRoster& Roster)
	{
		InOutPersons.RemoveAll([&Roster](int32 PersonId)
		{
			return !Roster.Members.ContainsByPredicate([PersonId](const FEvsPartyMember& Member)
			{
				return Member.PersonId == PersonId && Member.State == EEvsMemberState::Active;
			});
		});
	}

	bool IsSecondAllyClick(const FAllyClickMemo& Memo, const TArray<int32>& Selected, const FVector2D& At, double NowSec)
	{
		return Memo.PersonId != 0 && Memo.Sec >= 0.0 && NowSec - Memo.Sec <= DoubleClickSec
			&& FVector2D::Distance(Memo.At, At) <= DoubleClickPx && Selected.Contains(Memo.PersonId);
	}

	EAllyClick ResolveAllyClick(FAllyClickMemo& Memo, const TArray<int32>& Selected, int32 PersonId, const FVector2D& At, double NowSec, bool bShift)
	{
		if (IsSecondAllyClick(Memo, Selected, At, NowSec))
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
		case ERingItem::Guard: return TEXT("守れ");
		default: return TEXT("");
		}
	}

	TOptional<EEvsPartyOrder> OrderForItem(ERingItem Item)
	{
		switch (Item)
		{
		case ERingItem::Follow: return EEvsPartyOrder::Follow;
		case ERingItem::Attack: return EEvsPartyOrder::Attack;
		case ERingItem::Hold: return EEvsPartyOrder::Hold;
		case ERingItem::Guard: return EEvsPartyOrder::Guard;
		default: return {};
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

namespace EvsPadCommand
{
	int32 RingItemFromStick(const FVector2D& Stick)
	{
		if (Stick.Size() < StickDeadZone)
		{
			return INDEX_NONE;
		}
		// 項目はいちばん上から時計回り。上（Y）から右（X）へ回る角度で決める。
		double Angle = FMath::Atan2(Stick.X, Stick.Y);
		if (Angle < 0.0)
		{
			Angle += TWO_PI;
		}
		const double Step = TWO_PI / EvsMouseInput::RingItemCount;
		return FMath::RoundToInt32(Angle / Step) % EvsMouseInput::RingItemCount;
	}

	int32 StepCandidate(const TArray<int32>& Ordered, int32 Current, int32 Step)
	{
		if (Ordered.Num() == 0)
		{
			return 0;
		}
		const int32 Index = Ordered.IndexOfByKey(Current);
		if (Index == INDEX_NONE)
		{
			return Step >= 0 ? Ordered[0] : Ordered.Last();
		}
		const int32 Count = Ordered.Num();
		return Ordered[((Index + (Step >= 0 ? 1 : -1)) % Count + Count) % Count];
	}

	TArray<int32> ComposeSelection(const TArray<int32>& Kept, int32 Candidate)
	{
		TArray<int32> Out;
		for (const int32 Id : Kept)
		{
			if (Id > 0)
			{
				Out.AddUnique(Id);
			}
		}
		if (Candidate > 0)
		{
			Out.AddUnique(Candidate);
		}
		return Out;
	}

	void ToggleKeep(TArray<int32>& Kept, int32& Candidate)
	{
		if (Candidate <= 0)
		{
			return;
		}
		if (Kept.Remove(Candidate) > 0)
		{
			Candidate = 0;
			return;
		}
		Kept.Add(Candidate);
	}

	FVector MoveMarker(const FVector& Marker, const FVector& Hero, const FVector2D& Stick, double YawDeg, double DeltaSec)
	{
		const double Yaw = FMath::DegreesToRadians(YawDeg);
		const FVector Forward(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.0);
		const FVector Right(-FMath::Sin(Yaw), FMath::Cos(Yaw), 0.0);
		const FVector2D Clamped = Stick.GetClampedToMaxSize(1.0);
		FVector Out = Marker + (Forward * Clamped.Y + Right * Clamped.X) * MarkerSpeedCmPerSec * DeltaSec;
		const FVector2D Offset(Out.X - Hero.X, Out.Y - Hero.Y);
		if (Offset.Size() > MarkerMaxCm)
		{
			const FVector2D Limited = Offset.GetSafeNormal() * MarkerMaxCm;
			Out.X = Hero.X + Limited.X;
			Out.Y = Hero.Y + Limited.Y;
		}
		return Out;
	}
}

namespace EvsKeyCommand
{
	int32 StepRingItem(int32 Current, int32 Step)
	{
		using EvsMouseInput::RingItemCount;
		if (Current < 0 || Current >= RingItemCount)
		{
			return Step >= 0 ? 0 : RingItemCount - 1;
		}
		return ((Current + Step) % RingItemCount + RingItemCount) % RingItemCount;
	}

	int32 RingItemForNumber(int32 Number)
	{
		return Number >= 1 && Number <= ShortcutCount ? Number - 1 : INDEX_NONE;
	}
}
