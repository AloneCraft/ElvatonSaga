#include "EvsGrid.h"
#include "Algo/StableSort.h"

namespace EvsGrid
{
	namespace
	{
		int32 Compare(const FCell& A, const FCell& B)
		{
			if (A.bNumber && B.bNumber)
			{
				return A.Number < B.Number ? -1 : A.Number > B.Number ? 1 : 0;
			}
			return A.Text.Compare(B.Text);
		}

		int32 IndexOfColumn(const TArray<FColumn>& Columns, FName Id)
		{
			return Columns.IndexOfByPredicate([Id](const FColumn& C) { return C.Id == Id; });
		}
	}

	bool FView::IsDefault() const
	{
		if (!SortColumn.IsNone())
		{
			return false;
		}
		for (const TPair<FName, TSet<FString>>& Pair : Hidden)
		{
			if (Pair.Value.Num() > 0)
			{
				return false;
			}
		}
		return true;
	}

	void ClickHeader(FView& View, FName Column)
	{
		if (View.SortColumn != Column)
		{
			View.SortColumn = Column;
			View.bDescending = false;
		}
		else if (!View.bDescending)
		{
			View.bDescending = true;
		}
		else
		{
			View.SortColumn = NAME_None;
			View.bDescending = false;
		}
	}

	void SetShown(FView& View, FName Column, const FString& Value, bool bShown)
	{
		if (bShown)
		{
			if (TSet<FString>* Set = View.Hidden.Find(Column))
			{
				Set->Remove(Value);
			}
		}
		else
		{
			View.Hidden.FindOrAdd(Column).Add(Value);
		}
	}

	bool IsShown(const FView& View, FName Column, const FString& Value)
	{
		const TSet<FString>* Set = View.Hidden.Find(Column);
		return !Set || !Set->Contains(Value);
	}

	TArray<int32> Apply(const TArray<FColumn>& Columns, const TArray<FRow>& Rows, const FView& View)
	{
		TArray<const FRow*> Picked;
		for (const FRow& Row : Rows)
		{
			bool bShow = true;
			for (int32 Column = 0; Column < Columns.Num() && bShow; ++Column)
			{
				const FString Text = Row.Cells.IsValidIndex(Column) ? Row.Cells[Column].Text : FString();
				bShow = IsShown(View, Columns[Column].Id, Text);
			}
			if (bShow)
			{
				Picked.Add(&Row);
			}
		}
		const int32 Sort = IndexOfColumn(Columns, View.SortColumn);
		if (Sort != INDEX_NONE)
		{
			const bool bDescending = View.bDescending;
			Algo::StableSort(Picked, [Sort, bDescending](const FRow* A, const FRow* B)
			{
				const FCell Empty;
				const FCell& CellA = A->Cells.IsValidIndex(Sort) ? A->Cells[Sort] : Empty;
				const FCell& CellB = B->Cells.IsValidIndex(Sort) ? B->Cells[Sort] : Empty;
				if (CellA.Text.IsEmpty() != CellB.Text.IsEmpty())
				{
					return CellB.Text.IsEmpty();
				}
				const int32 Order = Compare(CellA, CellB);
				return bDescending ? Order > 0 : Order < 0;
			});
		}
		TArray<int32> Out;
		for (const FRow* Row : Picked)
		{
			Out.Add(Row->Id);
		}
		return Out;
	}

	TArray<FString> Values(const TArray<FRow>& Rows, int32 Column)
	{
		TArray<FCell> Cells;
		for (const FRow& Row : Rows)
		{
			const FCell Cell = Row.Cells.IsValidIndex(Column) ? Row.Cells[Column] : FCell();
			if (!Cells.ContainsByPredicate([&Cell](const FCell& C) { return C.Text.Equals(Cell.Text, ESearchCase::CaseSensitive); }))
			{
				Cells.Add(Cell);
			}
		}
		Algo::StableSort(Cells, [](const FCell& A, const FCell& B) { return Compare(A, B) < 0; });
		TArray<FString> Out;
		for (const FCell& Cell : Cells)
		{
			Out.Add(Cell.Text);
		}
		return Out;
	}

	TArray<int32> RowsInRange(const TArray<FVector2D>& Spans, double Y0, double Y1)
	{
		const double Low = FMath::Min(Y0, Y1);
		const double High = FMath::Max(Y0, Y1);
		TArray<int32> Out;
		for (int32 Index = 0; Index < Spans.Num(); ++Index)
		{
			if (Spans[Index].X <= High && Spans[Index].Y >= Low)
			{
				Out.Add(Index);
			}
		}
		return Out;
	}

	TArray<TPair<FVector2D, FVector2D>> Dashes(const FVector2D& Min, const FVector2D& Max, double Dash, double Gap, double Offset)
	{
		TArray<TPair<FVector2D, FVector2D>> Out;
		const FVector2D Corners[5] = { Min, FVector2D(Max.X, Min.Y), Max, FVector2D(Min.X, Max.Y), Min };
		const double Period = Dash + Gap;
		if (Period <= 0.0 || Dash <= 0.0)
		{
			return Out;
		}
		// 周を 1 本の長さとして、刻みの位置を辺をまたいでつなげる。
		double Start = FMath::Fmod(Offset, Period) - Period;
		double Walked = 0.0;
		for (int32 Side = 0; Side < 4; ++Side)
		{
			const FVector2D From = Corners[Side];
			const double Length = FVector2D::Distance(From, Corners[Side + 1]);
			const FVector2D Way = (Corners[Side + 1] - From).GetSafeNormal();
			for (double At = Start; At < Walked + Length; At += Period)
			{
				const double A = FMath::Max(At - Walked, 0.0);
				const double B = FMath::Min(At + Dash - Walked, Length);
				if (B > A)
				{
					Out.Emplace(From + Way * A, From + Way * B);
				}
			}
			Walked += Length;
			Start += FMath::FloorToDouble((Walked - Start) / Period) * Period;
		}
		return Out;
	}
}
