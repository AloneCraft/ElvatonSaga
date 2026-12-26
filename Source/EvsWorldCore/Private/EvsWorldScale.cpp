#include "EvsWorldScale.h"

namespace
{
	bool EvsScaleCheckSize(const FEvsWorldDoc& Doc, int32 NewSizeM, FString& OutError)
	{
		if (Doc.TerrainMaskData.IsValid() && Doc.TerrainMaskData->Width > 0)
		{
			OutError = TEXT("地図画像から作った世界は、まだ広げられません（分類の画像が引き伸ばされ、旧範囲の高さが保てないため）");
			return false;
		}
		if (NewSizeM != 8064 && NewSizeM != 16128)
		{
			OutError = FString::Printf(TEXT("広げた後の大きさは 8064 か 16128 です: %d"), NewSizeM);
			return false;
		}
		if (NewSizeM <= Doc.World.SizeM)
		{
			OutError = FString::Printf(TEXT("今の大きさ %d より大きくしてください: %d"), Doc.World.SizeM, NewSizeM);
			return false;
		}
		return true;
	}
}

bool EvsWorldScale::ExpandBorder(FEvsWorldDoc& Doc, int32 NewSizeM, FString& OutError)
{
	if (!EvsScaleCheckSize(Doc, NewSizeM, OutError))
	{
		return false;
	}
	Doc.World.SizeM = NewSizeM;
	// 川の両端は世界の外になければならない（CHK-12）。既存の点は変えず、端の向きのまま新しい世界の外まで点を足す（DEC-129）。
	const double Half = NewSizeM * 0.5;
	auto Outside = [Half](const FVector2D& P) { return FMath::Abs(P.X) > Half || FMath::Abs(P.Y) > Half; };
	for (FEvsRiverDef& River : Doc.Sketch.Rivers)
	{
		if (River.Points.Num() < 2)
		{
			continue;
		}
		auto Extend = [&](const FVector2D& Inner, const FVector2D& End) -> TOptional<FVector2D>
		{
			if (Outside(End))
			{
				return TOptional<FVector2D>();
			}
			const FVector2D Dir = (End - Inner).GetSafeNormal();
			if (Dir.IsNearlyZero())
			{
				return TOptional<FVector2D>();
			}
			// 端から、新しい世界の外へ 50m 出るまで延ばす。
			double T = 0.0;
			for (int32 Axis = 0; Axis < 2; ++Axis)
			{
				const double D = Axis == 0 ? Dir.X : Dir.Y;
				const double P = Axis == 0 ? End.X : End.Y;
				if (FMath::Abs(D) > 1e-9)
				{
					const double Edge = D > 0.0 ? Half + 50.0 : -Half - 50.0;
					const double Ta = (Edge - P) / D;
					T = T == 0.0 ? Ta : FMath::Min(T, Ta);
				}
			}
			return EvsWorldDocOps::QuantizePoint(End + Dir * T);
		};
		if (const TOptional<FVector2D> NewLast = Extend(River.Points[River.Points.Num() - 2], River.Points.Last()))
		{
			River.Points.Add(NewLast.GetValue());
		}
		if (const TOptional<FVector2D> NewFirst = Extend(River.Points[1], River.Points[0]))
		{
			River.Points.Insert(NewFirst.GetValue(), 0);
		}
	}
	return true;
}

bool EvsWorldScale::ExpandSpacing(FEvsWorldDoc& Doc, int32 Factor, FString& OutError)
{
	if (Factor != 2 && Factor != 4)
	{
		OutError = FString::Printf(TEXT("倍率は 2 か 4 です: %d"), Factor);
		return false;
	}
	if (!EvsScaleCheckSize(Doc, Doc.World.SizeM * Factor, OutError))
	{
		return false;
	}
	const double K = static_cast<double>(Factor);
	auto Q = [](const FVector2D& P) { return EvsWorldDocOps::QuantizePoint(P); };
	FEvsWorldDoc Out = Doc;
	Out.World.SizeM = Doc.World.SizeM * Factor;
	for (FEvsTownDef& Town : Out.Towns)
	{
		const FVector2D OldCenter = Town.Center;
		Town.Center = Q(OldCenter * K);
		for (FEvsBuildingDef& Building : Town.Buildings)
		{
			if (Building.Placement == EEvsPlacement::WorldFixed)
			{
				Building.WorldPos = Q(Town.Center + (Building.WorldPos - OldCenter));
			}
		}
	}
	for (FEvsMountainDef& Mountain : Out.Sketch.Mountains)
	{
		Mountain.Center = Q(Mountain.Center * K);
		Mountain.RadiusM = Q(Mountain.RadiusM * K);
	}
	for (FEvsForestDef& Forest : Out.Sketch.Forests)
	{
		Forest.Center = Q(Forest.Center * K);
		Forest.RadiusM = Q(Forest.RadiusM * K);
	}
	for (FEvsRiverDef& River : Out.Sketch.Rivers)
	{
		for (FVector2D& P : River.Points)
		{
			P = Q(P * K);
		}
		for (FEvsFordDef& Ford : River.Fords)
		{
			Ford.At = Q(Ford.At * K);	// 長さと水の深さは、川の幅と同じく変えない
		}
	}
	for (FEvsPassDef& Pass : Out.Sketch.Passes)
	{
		for (FVector2D& P : Pass.Points)
		{
			P = Q(P * K);
		}
	}
	for (FEvsProtectArea& Area : Out.Protect.Areas)
	{
		if (Area.Polygon.Num() == 0)
		{
			continue;
		}
		FVector2D Centroid = FVector2D::ZeroVector;
		for (const FVector2D& P : Area.Polygon)
		{
			Centroid += P;
		}
		Centroid /= Area.Polygon.Num();
		const FVector2D Shift = Centroid * (K - 1.0);
		for (FVector2D& P : Area.Polygon)
		{
			P = Q(P + Shift);
		}
	}
	for (FEvsConnectionDef& Connection : Out.Roads.Connections)
	{
		for (FVector2D& P : Connection.Waypoints)
		{
			P = Q(P * K);
		}
		Connection.BridgeAt = Q(Connection.BridgeAt * K);
		Connection.ToPoint = Q(Connection.ToPoint * K);
	}
	for (FEvsWorldEnemyGroup& Group : Out.Enemies.Groups)
	{
		Group.Center = Q(Group.Center * K);	// 位置は町や川と同じ倍率で動かす。散らばりの半径と数は変えない
	}
	Doc = MoveTemp(Out);
	return true;
}
