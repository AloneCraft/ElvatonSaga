#include "EvsFooting.h"

void FEvsFootingArea::SetPolygon(const TArray<FVector2D>& InPolygonM)
{
	PolygonM = InPolygonM;
	BoundsM = FBox2D(ForceInit);
	for (const FVector2D& Point : PolygonM)
	{
		BoundsM += Point;
	}
}

bool EvsFooting::PointInPolygon(const TArray<FVector2D>& PolygonM, const FVector2D& PointM)
{
	const int32 Count = PolygonM.Num();
	if (Count < 3)
	{
		return false;
	}
	bool bInside = false;
	for (int32 I = 0, J = Count - 1; I < Count; J = I++)
	{
		const FVector2D& A = PolygonM[I];
		const FVector2D& B = PolygonM[J];
		// 点から +X 方向へ伸ばした半直線が辺と交わる回数の偶奇。
		if ((A.Y > PointM.Y) != (B.Y > PointM.Y) && PointM.X < (B.X - A.X) * (PointM.Y - A.Y) / (B.Y - A.Y) + A.X)
		{
			bInside = !bInside;
		}
	}
	return bInside;
}

const FEvsFootingArea* EvsFooting::FindAt(const TArray<FEvsFootingArea>& Areas, double XM, double YM)
{
	const FVector2D Point(XM, YM);
	const FEvsFootingArea* Best = nullptr;
	for (const FEvsFootingArea& Area : Areas)
	{
		if (!Area.BoundsM.IsInsideOrOn(Point) || !PointInPolygon(Area.PolygonM, Point))
		{
			continue;
		}
		if (!Best || Area.SpeedScale < Best->SpeedScale)
		{
			Best = &Area;
		}
	}
	return Best;
}

float EvsFooting::ScaleAt(const TArray<FEvsFootingArea>& Areas, double XM, double YM)
{
	const FEvsFootingArea* Found = FindAt(Areas, XM, YM);
	return Found ? Found->SpeedScale : 1.f;
}
