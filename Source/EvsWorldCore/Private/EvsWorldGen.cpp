#include "EvsWorldGen.h"
#include "Hash/CityHash.h"

namespace
{
	double SmoothStep01(double T)
	{
		T = FMath::Clamp(T, 0.0, 1.0);
		return T * T * (3.0 - 2.0 * T);
	}

	// 町座標の点を世界座標へ。
	TArray<FVector2D> ToWorld(const FEvsTownDef& Town, const TArray<FVector2D>& LocalPoints)
	{
		TArray<FVector2D> Result;
		for (const FVector2D& Local : LocalPoints)
		{
			Result.Add(EvsWorldDocOps::TownToWorld(Town, Local));
		}
		return Result;
	}

	// 自動で建物を置く候補の列。街路の片側に沿って、決まった間隔で並べる。
	struct FSlotLine
	{
		FVector2D OriginLocal;	// 列の始まり（町座標）
		FVector2D AlongLocal;	// 列の向き（単位ベクトル）
		FVector2D FacingLocal;	// 建物の正面の向き（街路の方向）
		double OffsetM;			// 街路の中心から、建物の正面までの距離
		double LengthM;			// 列の長さ
		double CursorM = 0.0;	// 次に置く位置
	};
}

namespace
{
	constexpr double EvsRiverCellM = 64.0;	// 川の線分を引く升目の大きさ（G7：要素の検索は 64m 升目の表）

	// 川の線分（点 Index と Index+1）への最短距離。OutSurface は最も近い点の水面の高さ。
	double EvsRiverSegmentDistance(const FEvsGenRiver& River, int32 Index, const FVector2D& P, double& OutSurface)
	{
		const FVector2D A = River.PointsM[Index];
		const FVector2D AB = River.PointsM[Index + 1] - A;
		const double LengthSq = AB.SizeSquared();
		const double T = LengthSq > 0.0 ? FMath::Clamp(FVector2D::DotProduct(P - A, AB) / LengthSq, 0.0, 1.0) : 0.0;
		OutSurface = FMath::Lerp(River.SurfaceM[Index], River.SurfaceM[Index + 1], T);
		return FVector2D::Distance(P, A + AB * T);
	}

	// 川の中心線までの最短距離（全線分を調べる。計画を作るときの少数の点用）。
	double EvsRiverNearest(const FEvsGenRiver& River, const FVector2D& P, double& OutSurface)
	{
		double Best = TNumericLimits<double>::Max();
		OutSurface = 0.0;
		for (int32 Index = 0; Index + 1 < River.PointsM.Num(); ++Index)
		{
			double Surface = 0.0;
			const double D = EvsRiverSegmentDistance(River, Index, P, Surface);
			if (D < Best)
			{
				Best = D;
				OutSurface = Surface;
			}
		}
		return Best;
	}

	// 中心化（centripetal）Catmull-Rom 曲線上の点。P1 から P2 の間を T（0〜1）で指す。Barry-Goldman の式。
	FVector2D EvsRiverCatmullRom(const FVector2D& P0, const FVector2D& P1, const FVector2D& P2, const FVector2D& P3, double T)
	{
		auto Knot = [](double Prev, const FVector2D& A, const FVector2D& B) { return Prev + FMath::Max(FMath::Sqrt(FVector2D::Distance(A, B)), 1.0e-6); };
		const double T0 = 0.0;
		const double T1 = Knot(T0, P0, P1);
		const double T2 = Knot(T1, P1, P2);
		const double T3 = Knot(T2, P2, P3);
		const double U = FMath::Lerp(T1, T2, T);
		const FVector2D A1 = P0 * ((T1 - U) / (T1 - T0)) + P1 * ((U - T0) / (T1 - T0));
		const FVector2D A2 = P1 * ((T2 - U) / (T2 - T1)) + P2 * ((U - T1) / (T2 - T1));
		const FVector2D A3 = P2 * ((T3 - U) / (T3 - T2)) + P3 * ((U - T2) / (T3 - T2));
		const FVector2D B1 = A1 * ((T2 - U) / (T2 - T0)) + A2 * ((U - T0) / (T2 - T0));
		const FVector2D B2 = A2 * ((T3 - U) / (T3 - T1)) + A3 * ((U - T1) / (T3 - T1));
		return B1 * ((T2 - U) / (T2 - T1)) + B2 * ((U - T1) / (T2 - T1));
	}

	// G2 1〜3：制御点から中心線（5m 間隔）と水面の高さを作る。点が足りなければ false。
	bool EvsRiverBuild(const FEvsRiverDef& Def, const FEvsTerrainSampler& BaseTerrain, FEvsGenRiver& Out)
	{
		TArray<FVector2D> Control;
		for (const FVector2D& Point : Def.Points)
		{
			if (Control.Num() == 0 || FVector2D::Distance(Point, Control.Last()) > 1.0e-6)
			{
				Control.Add(Point);
			}
		}
		const int32 Count = Control.Num();
		if (Count < 2)
		{
			return false;
		}
		// 1m 間隔ほどの細かい点列にして、道のりを測る。両端は点を足して曲線を延ばす（端の点の外側へ鏡のように）。
		TArray<FVector2D> Dense;
		Dense.Add(Control[0]);
		for (int32 I = 0; I + 1 < Count; ++I)
		{
			const FVector2D P0 = I > 0 ? Control[I - 1] : Control[0] * 2.0 - Control[1];
			const FVector2D P3 = I + 2 < Count ? Control[I + 2] : Control[Count - 1] * 2.0 - Control[Count - 2];
			const int32 Steps = FMath::Max(4, FMath::CeilToInt32(FVector2D::Distance(Control[I], Control[I + 1])));
			for (int32 K = 1; K <= Steps; ++K)
			{
				Dense.Add(EvsRiverCatmullRom(P0, Control[I], Control[I + 1], P3, static_cast<double>(K) / Steps));
			}
		}
		TArray<double> Cumulative;
		Cumulative.Add(0.0);
		for (int32 I = 1; I < Dense.Num(); ++I)
		{
			Cumulative.Add(Cumulative.Last() + FVector2D::Distance(Dense[I - 1], Dense[I]));
		}
		const double Total = Cumulative.Last();
		if (Total < EvsWorldGen::RiverSpacingM)
		{
			return false;
		}
		// 道のり 5m ごとに取り直す（最後の点は終点）。
		Out = FEvsGenRiver();
		Out.RiverId = Def.Id;
		Out.Name = Def.Name;
		Out.WidthM = Def.WidthM;
		Out.DepthM = Def.DepthM;
		const int32 Whole = FMath::FloorToInt32(Total / EvsWorldGen::RiverSpacingM);
		int32 Cursor = 0;
		auto AddAt = [&](double S)
		{
			while (Cursor + 2 < Dense.Num() && Cumulative[Cursor + 1] < S)
			{
				++Cursor;
			}
			const double Span = Cumulative[Cursor + 1] - Cumulative[Cursor];
			const double T = Span > 0.0 ? FMath::Clamp((S - Cumulative[Cursor]) / Span, 0.0, 1.0) : 0.0;
			Out.PointsM.Add(FMath::Lerp(Dense[Cursor], Dense[Cursor + 1], T));
			Out.DistM.Add(S);
		};
		for (int32 K = 0; K <= Whole; ++K)
		{
			AddAt(K * EvsWorldGen::RiverSpacingM);
		}
		if (Total - Whole * EvsWorldGen::RiverSpacingM > 1.0e-6)
		{
			AddAt(Total);
		}
		// 水面：上流から順に、前の点より上がらず、基本地形より 1.0m 低い。
		double MaxCut = 0.0;
		for (int32 I = 0; I < Out.PointsM.Num(); ++I)
		{
			const double Ground = BaseTerrain.BaseHeight(Out.PointsM[I].X, Out.PointsM[I].Y);
			const double Limit = Ground - EvsWorldGen::RiverFreeboardM;
			const double Surface = I == 0 ? Limit : FMath::Min(Out.SurfaceM[I - 1], Limit);
			Out.SurfaceM.Add(Surface);
			MaxCut = FMath::Max(MaxCut, Ground - (Surface - Out.DepthM));
		}
		Out.MaxCutM = MaxCut;
		return true;
	}

	// 街道（折れ線）が川の幅の範囲（中心線から widthM/2）へ入る点と出る点の組を、道のりの順に返す。
	// 入る前に始まる（始点が川の中）、出る前に終わる組は返さない。
	void EvsRiverCrossings(const FEvsGenStrip& Highway, const FEvsGenRiver& River, TArray<TPair<FVector2D, FVector2D>>& OutRuns)
	{
		const double Half = River.WidthM * 0.5;
		auto Inside = [&River, Half](const FVector2D& P)
		{
			double Surface = 0.0;
			return EvsRiverNearest(River, P, Surface) <= Half;
		};
		// 境目を二分法で求める。From と To は状態が違う。
		auto Boundary = [&Inside](FVector2D From, FVector2D To)
		{
			const bool bFrom = Inside(From);
			for (int32 Iteration = 0; Iteration < 24; ++Iteration)
			{
				const FVector2D Mid = (From + To) * 0.5;
				if (Inside(Mid) == bFrom)
				{
					From = Mid;
				}
				else
				{
					To = Mid;
				}
			}
			return (From + To) * 0.5;
		};
		bool bHaveEntry = false;
		FVector2D Entry = FVector2D::ZeroVector;
		bool bPrevInside = false;
		FVector2D Prev = FVector2D::ZeroVector;
		bool bFirst = true;
		for (int32 Segment = 1; Segment < Highway.PointsM.Num(); ++Segment)
		{
			const FVector2D A = Highway.PointsM[Segment - 1];
			const FVector2D B = Highway.PointsM[Segment];
			const int32 Steps = FMath::Max(1, FMath::CeilToInt32(FVector2D::Distance(A, B) / 0.5));
			for (int32 Step = (Segment == 1 ? 0 : 1); Step <= Steps; ++Step)
			{
				const FVector2D P = FMath::Lerp(A, B, static_cast<double>(Step) / Steps);
				const bool bInside = Inside(P);
				if (!bFirst && bInside != bPrevInside)
				{
					const FVector2D Edge = Boundary(Prev, P);
					if (bInside)
					{
						Entry = Edge;
						bHaveEntry = true;
					}
					else if (bHaveEntry)
					{
						OutRuns.Add({ Entry, Edge });
						bHaveEntry = false;
					}
				}
				bFirst = false;
				bPrevInside = bInside;
				Prev = P;
			}
		}
	}
}

// ---------------- FEvsGenTerrain ----------------

FEvsGenTerrain::FEvsGenTerrain(const FEvsTerrainSettings& Settings, const TArray<FEvsMountainDef>& Mountains, const TArray<FEvsGenTownPad>& InPads, const TArray<FEvsGenRiver>& InRivers)
	: Base(Settings, Mountains)
	, Pads(InPads)
	, Rivers(InRivers)
{
	BuildRiverGrids();
}

FEvsGenTerrain::FEvsGenTerrain(const FEvsTerrainSampler& InBase, const TArray<FEvsGenTownPad>& InPads, const TArray<FEvsGenRiver>& InRivers)
	: Base(InBase)
	, Pads(InPads)
	, Rivers(InRivers)
{
	BuildRiverGrids();
}

void FEvsGenTerrain::BuildRiverGrids()
{
	RiverGrids.Reset();
	for (const FEvsGenRiver& River : Rivers)
	{
		FRiverGrid& Grid = RiverGrids.AddDefaulted_GetRef();
		const int32 Segments = River.PointsM.Num() - 1;
		if (Segments < 1 || River.SurfaceM.Num() != River.PointsM.Num())
		{
			continue;	// 線分が無い川は、何も変えない
		}
		const double Reach = River.WidthM * 0.5 + EvsWorldGen::RiverBankBlendM;
		auto CellRange = [Reach](const FVector2D& A, const FVector2D& B, int32& X0, int32& Y0, int32& X1, int32& Y1)
		{
			X0 = FMath::FloorToInt32((FMath::Min(A.X, B.X) - Reach) / EvsRiverCellM);
			Y0 = FMath::FloorToInt32((FMath::Min(A.Y, B.Y) - Reach) / EvsRiverCellM);
			X1 = FMath::FloorToInt32((FMath::Max(A.X, B.X) + Reach) / EvsRiverCellM);
			Y1 = FMath::FloorToInt32((FMath::Max(A.Y, B.Y) + Reach) / EvsRiverCellM);
		};
		int32 MinX = MAX_int32, MinY = MAX_int32, MaxX = MIN_int32, MaxY = MIN_int32;
		for (int32 I = 0; I < Segments; ++I)
		{
			int32 X0, Y0, X1, Y1;
			CellRange(River.PointsM[I], River.PointsM[I + 1], X0, Y0, X1, Y1);
			MinX = FMath::Min(MinX, X0);
			MinY = FMath::Min(MinY, Y0);
			MaxX = FMath::Max(MaxX, X1);
			MaxY = FMath::Max(MaxY, Y1);
		}
		Grid.CellX0 = MinX;
		Grid.CellY0 = MinY;
		Grid.CellsX = MaxX - MinX + 1;
		Grid.CellsY = MaxY - MinY + 1;
		Grid.Cells.SetNum(Grid.CellsX * Grid.CellsY);
		for (int32 I = 0; I < Segments; ++I)
		{
			int32 X0, Y0, X1, Y1;
			CellRange(River.PointsM[I], River.PointsM[I + 1], X0, Y0, X1, Y1);
			for (int32 Y = Y0; Y <= Y1; ++Y)
			{
				for (int32 X = X0; X <= X1; ++X)
				{
					Grid.Cells[(Y - Grid.CellY0) * Grid.CellsX + (X - Grid.CellX0)].Add(I);
				}
			}
		}
	}
}

// G2 4：川の中心線からの距離 d で、川床へ掘り、岸を元の高さへなめらかに戻す。
double FEvsGenTerrain::ApplyRiver(int32 RiverIndex, double X, double Y, double Height) const
{
	const FEvsGenRiver& River = Rivers[RiverIndex];
	const FRiverGrid& Grid = RiverGrids[RiverIndex];
	if (Grid.Cells.Num() == 0)
	{
		return Height;
	}
	const int32 CellX = FMath::FloorToInt32(X / EvsRiverCellM) - Grid.CellX0;
	const int32 CellY = FMath::FloorToInt32(Y / EvsRiverCellM) - Grid.CellY0;
	if (CellX < 0 || CellY < 0 || CellX >= Grid.CellsX || CellY >= Grid.CellsY)
	{
		return Height;
	}
	const FVector2D P(X, Y);
	double BestDistance = TNumericLimits<double>::Max();
	double BestSurface = 0.0;
	for (const int32 Index : Grid.Cells[CellY * Grid.CellsX + CellX])
	{
		double Surface = 0.0;
		const double D = EvsRiverSegmentDistance(River, Index, P, Surface);
		if (D < BestDistance)
		{
			BestDistance = D;
			BestSurface = Surface;
		}
	}
	const double Half = River.WidthM * 0.5;
	const double Bed = BestSurface - River.DepthM;
	if (BestDistance <= Half)
	{
		return Bed;
	}
	if (BestDistance > Half + EvsWorldGen::RiverBankBlendM)
	{
		return Height;
	}
	// 岸：元の高さが水面 + 0.5m より低ければ、そこまで盛った高さへ戻す（水があふれない岸）。
	const double Target = FMath::Max(Height, BestSurface + EvsWorldGen::RiverBankRaiseM);
	return FMath::Lerp(Bed, Target, SmoothStep01((BestDistance - Half) / EvsWorldGen::RiverBankBlendM));
}

double FEvsGenTerrain::HeightM(double X, double Y) const
{
	double Height = Base.BaseHeight(X, Y);
	for (int32 RiverIndex = 0; RiverIndex < Rivers.Num(); ++RiverIndex)
	{
		Height = ApplyRiver(RiverIndex, X, Y, Height);
	}
	for (const FEvsGenTownPad& Pad : Pads)
	{
		const double Distance = FVector2D::Distance(FVector2D(X, Y), Pad.CenterM);
		const double Flat = Pad.RadiusM + EvsWorldGen::PadFlatExtraM;
		if (Distance >= Flat + EvsWorldGen::PadBlendM)
		{
			continue;
		}
		const double Weight = 1.0 - SmoothStep01((Distance - Flat) / EvsWorldGen::PadBlendM);
		Height = FMath::Lerp(Height, Pad.HeightM, Weight);
	}
	return Height;
}

// ---------------- EvsWorldGen ----------------

bool EvsWorldGen::ParseBuildingType(const FString& Name, EEvsBuildingType& OutType)
{
	static const TPair<const TCHAR*, EEvsBuildingType> Names[] = {
		{ TEXT("House"), EEvsBuildingType::House },
		{ TEXT("Shop"), EEvsBuildingType::Shop },
		{ TEXT("Inn"), EEvsBuildingType::Inn },
		{ TEXT("Temple"), EEvsBuildingType::Temple },
		{ TEXT("Hall"), EEvsBuildingType::Hall },
	};
	for (const TPair<const TCHAR*, EEvsBuildingType>& Pair : Names)
	{
		if (Name.Equals(Pair.Key, ESearchCase::IgnoreCase))
		{
			OutType = Pair.Value;
			return true;
		}
	}
	return false;
}

const TCHAR* EvsWorldGen::BuildingTypeKey(EEvsBuildingType Type)
{
	switch (Type)
	{
	case EEvsBuildingType::Shop: return TEXT("Shop");
	case EEvsBuildingType::Inn: return TEXT("Inn");
	case EEvsBuildingType::Temple: return TEXT("Temple");
	case EEvsBuildingType::Hall: return TEXT("Hall");
	case EEvsBuildingType::House:
	default: return TEXT("House");
	}
}

void EvsWorldGen::AdjustQuota(FEvsTownDef& Town, EEvsBuildingType Type, int32 Delta)
{
	for (TPair<FString, int32>& Pair : Town.BuildingQuota)
	{
		EEvsBuildingType Parsed;
		if (ParseBuildingType(Pair.Key, Parsed) && Parsed == Type)
		{
			Pair.Value = FMath::Max(0, Pair.Value + Delta);
			return;
		}
	}
	if (Delta > 0)
	{
		Town.BuildingQuota.Add(BuildingTypeKey(Type), Delta);
	}
}

namespace
{
	double DistanceToSegment(const FVector2D& P, const FVector2D& A, const FVector2D& B)
	{
		const FVector2D AB = B - A;
		const double LengthSq = AB.SizeSquared();
		const double T = LengthSq > 0.0 ? FMath::Clamp(FVector2D::DotProduct(P - A, AB) / LengthSq, 0.0, 1.0) : 0.0;
		return FVector2D::Distance(P, A + AB * T);
	}

	// 建物の底面を囲む円の半径（余白 1.5m を含む）。重なりを控えめに判定するために使う。
	double FootprintRadius(const FVector& SizeM)
	{
		return 0.5 * FMath::Sqrt(SizeM.X * SizeM.X + SizeM.Y * SizeM.Y) + 1.5;
	}
}

bool EvsWorldGen::FindFreeSpot(const FEvsWorldDoc& Doc, const FString& TownId, EEvsBuildingType Type, FVector2D& OutLocalPos)
{
	const FEvsTownDef* Town = Doc.FindTown(TownId);
	if (!Town)
	{
		return false;
	}
	const FEvsGenPlan Plan = BuildPlan(Doc);
	const double Radius = FootprintRadius(EvsWorldDocOps::BuildingSizeM(Type));
	TArray<TPair<FVector2D, double>> Occupied;	// 町座標の中心と半径
	for (const FEvsGenBuilding& Building : Plan.Buildings)
	{
		if (Building.TownId == TownId)
		{
			Occupied.Add({ EvsWorldDocOps::WorldToTown(*Town, Building.WorldPosM), FootprintRadius(Building.SizeM) });
		}
	}
	TArray<TPair<TArray<FVector2D>, double>> Streets;	// 町座標の折れ線と、避ける幅
	for (const FEvsGenStrip& Strip : Plan.Streets)
	{
		if (Strip.OwnerId.StartsWith(TownId + TEXT("/")))
		{
			TArray<FVector2D> Local;
			for (const FVector2D& Point : Strip.PointsM)
			{
				Local.Add(EvsWorldDocOps::WorldToTown(*Town, Point));
			}
			Streets.Add({ Local, Strip.WidthM * 0.5 + BuildingSetbackM });
		}
	}
	const int32 MaxSteps = FMath::Square(FMath::CeilToInt32(Town->RadiusM / 4.0) * 2 + 1);
	for (int32 Step = 0; Step < MaxSteps; ++Step)
	{
		const double R = 4.0 * FMath::Sqrt(static_cast<double>(Step));
		const double Angle = Step * 2.39996322972865332;
		const FVector2D P = EvsWorldDocOps::QuantizePoint(FVector2D(R * FMath::Cos(Angle), R * FMath::Sin(Angle)));
		if (P.Size() + Radius > Town->RadiusM)
		{
			continue;
		}
		bool bFree = true;
		for (const TPair<TArray<FVector2D>, double>& Street : Streets)
		{
			for (int32 I = 1; I < Street.Key.Num() && bFree; ++I)
			{
				bFree = DistanceToSegment(P, Street.Key[I - 1], Street.Key[I]) >= Street.Value + Radius;
			}
		}
		for (int32 I = 0; I < Occupied.Num() && bFree; ++I)
		{
			bFree = FVector2D::Distance(P, Occupied[I].Key) >= Occupied[I].Value + Radius;
		}
		if (bFree)
		{
			OutLocalPos = P;
			return true;
		}
	}
	return false;
}

bool EvsWorldGen::CheckManualBuilding(const FEvsWorldDoc& Doc, const FString& BuildingId, FString& OutError)
{
	const FEvsGenPlan Plan = BuildPlan(Doc);
	const FEvsGenBuilding* Target = Plan.Buildings.FindByPredicate([&BuildingId](const FEvsGenBuilding& B) { return B.Id == BuildingId; });
	const FEvsTownDef* Town = Target ? Doc.FindTown(Target->TownId) : nullptr;
	if (!Target || !Town)
	{
		OutError = FString::Printf(TEXT("建物 %s がありません"), *BuildingId);
		return false;
	}
	const FVector2D P = EvsWorldDocOps::WorldToTown(*Town, Target->WorldPosM);
	const double Radius = FootprintRadius(Target->SizeM);
	if (P.Size() + Radius > Town->RadiusM)
	{
		OutError = FString::Printf(TEXT("町「%s」の範囲（半径 %.0fm）からはみ出します"), *Town->Name, Town->RadiusM);
		return false;
	}
	for (const FEvsGenStrip& Strip : Plan.Streets)
	{
		if (!Strip.OwnerId.StartsWith(Town->Id + TEXT("/")))
		{
			continue;
		}
		for (int32 I = 1; I < Strip.PointsM.Num(); ++I)
		{
			const FVector2D A = EvsWorldDocOps::WorldToTown(*Town, Strip.PointsM[I - 1]);
			const FVector2D B = EvsWorldDocOps::WorldToTown(*Town, Strip.PointsM[I]);
			if (DistanceToSegment(P, A, B) < Strip.WidthM * 0.5 + BuildingSetbackM + Radius)
			{
				OutError = TEXT("街路にかかります（街路の縁から 2m 以上、建物の大きさの分だけ離してください）");
				return false;
			}
		}
	}
	for (const FEvsGenBuilding& Other : Plan.Buildings)
	{
		if (Other.Id == BuildingId || Other.TownId != Town->Id)
		{
			continue;
		}
		const FVector2D Q = EvsWorldDocOps::WorldToTown(*Town, Other.WorldPosM);
		if (FVector2D::Distance(P, Q) < Radius + FootprintRadius(Other.SizeM))
		{
			OutError = FString::Printf(TEXT("%s建物 %s と重なります"), Other.bAuto ? TEXT("自動で並べた") : TEXT(""), *Other.Id);
			return false;
		}
	}
	return true;
}

FEvsGenPlan EvsWorldGen::BuildPlan(const FEvsWorldDoc& Doc)
{
	FEvsGenPlan Plan;
	const FEvsTerrainSampler BaseTerrain = Doc.MakeTerrainSampler(); // 分類があればその高さ、なければ楕円の山地

	// 川（G2）は基本地形（G1）だけに依存する。ID の順に扱う。
	{
		TArray<const FEvsRiverDef*> RiverDefs;
		for (const FEvsRiverDef& River : Doc.Sketch.Rivers)
		{
			RiverDefs.Add(&River);
		}
		RiverDefs.Sort([](const FEvsRiverDef& A, const FEvsRiverDef& B) { return A.Id < B.Id; });
		for (const FEvsRiverDef* Def : RiverDefs)
		{
			FEvsGenRiver River;
			if (EvsRiverBuild(*Def, BaseTerrain, River))
			{
				Plan.Rivers.Add(MoveTemp(River));
			}
		}
	}

	// 町は ID の順に扱う（文書の並び順に左右されないように）。
	TArray<const FEvsTownDef*> Towns;
	for (const FEvsTownDef& Town : Doc.Towns)
	{
		Towns.Add(&Town);
	}
	Towns.Sort([](const FEvsTownDef& A, const FEvsTownDef& B) { return A.Id < B.Id; });

	for (const FEvsTownDef* TownPtr : Towns)
	{
		const FEvsTownDef& Town = *TownPtr;
		const double R = Town.RadiusM;

		FEvsGenTownPad Pad;
		Pad.TownId = Town.Id;
		Pad.CenterM = Town.Center;
		Pad.RadiusM = R;
		Pad.HeightM = BaseTerrain.BaseHeight(Town.Center.X, Town.Center.Y);
		Plan.Pads.Add(Pad);

		// 街路：主街路は町の X 方向、横の街路は Y 方向。碁盤型は X 方向の平行な街路を2本足す。
		const double StreetHalf = R * 0.9;
		auto AddStreet = [&Plan, &Town](const TCHAR* Suffix, double Width, const FVector2D& A, const FVector2D& B)
		{
			FEvsGenStrip Strip;
			Strip.OwnerId = Town.Id + Suffix;
			Strip.Kind = TEXT("Street");
			Strip.WidthM = Width;
			Strip.PointsM = ToWorld(Town, { A, B });
			Plan.Streets.Add(Strip);
		};
		AddStreet(TEXT("/MAIN"), MainStreetWidthM, FVector2D(-StreetHalf, 0.0), FVector2D(StreetHalf, 0.0));
		AddStreet(TEXT("/CROSS"), SubStreetWidthM, FVector2D(0.0, -StreetHalf), FVector2D(0.0, StreetHalf));
		const bool bGrid = Town.Layout == EEvsTownLayout::Grid;
		const double ParallelY = R * 0.45;
		if (bGrid)
		{
			const double Half = FMath::Sqrt(FMath::Max(0.0, StreetHalf * StreetHalf - ParallelY * ParallelY));
			AddStreet(TEXT("/PARALLEL-N"), SubStreetWidthM, FVector2D(-Half, ParallelY), FVector2D(Half, ParallelY));
			AddStreet(TEXT("/PARALLEL-S"), SubStreetWidthM, FVector2D(-Half, -ParallelY), FVector2D(Half, -ParallelY));
		}

		// 利用者が置いた建物は、そのまま使う。
		TMap<EEvsBuildingType, int32> ManualCount;
		for (const FEvsBuildingDef& Building : Town.Buildings)
		{
			FEvsGenBuilding Gen;
			Gen.Id = Building.Id;
			Gen.TownId = Town.Id;
			Gen.Type = Building.Type;
			Gen.bAuto = false;
			const bool bWorldFixed = Building.Placement == EEvsPlacement::WorldFixed;
			Gen.WorldPosM = bWorldFixed ? Building.WorldPos : EvsWorldDocOps::TownToWorld(Town, Building.LocalPos);
			Gen.WorldYawDeg = bWorldFixed ? Building.WorldYawDeg : Town.YawDeg + Building.LocalYawDeg;
			const FVector Size = EvsWorldDocOps::BuildingSizeM(Building.Type);
			Gen.SizeM = FVector(Size.Y, Size.X, Size.Z);
			Plan.Buildings.Add(Gen);
			ManualCount.FindOrAdd(Building.Type)++;
		}

		// 自動で置く建物の一覧。大きい種類から置く（大きいものほど置ける所が少ないため）。
		TArray<EEvsBuildingType> ToPlace;
		for (const EEvsBuildingType Type : { EEvsBuildingType::Temple, EEvsBuildingType::Hall, EEvsBuildingType::Inn, EEvsBuildingType::Shop, EEvsBuildingType::House })
		{
			int32 Quota = 0;
			for (const TPair<FString, int32>& Pair : Town.BuildingQuota)
			{
				EEvsBuildingType Parsed;
				if (ParseBuildingType(Pair.Key, Parsed) && Parsed == Type)
				{
					Quota += Pair.Value;
				}
			}
			const int32 Count = FMath::Max(0, Quota - ManualCount.FindRef(Type));
			for (int32 Index = 0; Index < Count; ++Index)
			{
				ToPlace.Add(Type);
			}
		}

		// 候補の列：主街路の両側、横の街路の両側（碁盤型は平行な街路の外側も）。
		const double MainEdge = MainStreetWidthM * 0.5 + BuildingSetbackM;
		const double SubEdge = SubStreetWidthM * 0.5 + BuildingSetbackM;
		const double LargestDepthM = 26.0;	// 神殿の奥行 22m ＋ 両側の余白（1.5m ずつ）＋ 1m
		const double Clear = SubStreetWidthM * 0.5 + BuildingSetbackM + LargestDepthM;	// 交差点の付近は、いちばん大きな建物の奥行の分だけ空ける
		TArray<FSlotLine> Lines;
		Lines.Add({ FVector2D(Clear, 0.0), FVector2D(1, 0), FVector2D(0, -1), MainEdge, StreetHalf - Clear });
		Lines.Add({ FVector2D(Clear, 0.0), FVector2D(1, 0), FVector2D(0, 1), MainEdge, StreetHalf - Clear });
		Lines.Add({ FVector2D(-Clear, 0.0), FVector2D(-1, 0), FVector2D(0, -1), MainEdge, StreetHalf - Clear });
		Lines.Add({ FVector2D(-Clear, 0.0), FVector2D(-1, 0), FVector2D(0, 1), MainEdge, StreetHalf - Clear });
		const double CrossClear = MainStreetWidthM * 0.5 + BuildingSetbackM + LargestDepthM;
		const double CrossLength = (bGrid ? ParallelY - SubStreetWidthM * 0.5 - BuildingSetbackM : StreetHalf) - CrossClear;
		Lines.Add({ FVector2D(0.0, CrossClear), FVector2D(0, 1), FVector2D(-1, 0), SubEdge, CrossLength });
		Lines.Add({ FVector2D(0.0, CrossClear), FVector2D(0, 1), FVector2D(1, 0), SubEdge, CrossLength });
		Lines.Add({ FVector2D(0.0, -CrossClear), FVector2D(0, -1), FVector2D(-1, 0), SubEdge, CrossLength });
		Lines.Add({ FVector2D(0.0, -CrossClear), FVector2D(0, -1), FVector2D(1, 0), SubEdge, CrossLength });

		int32 AutoIndex = 0;
		int32 LineIndex = 0;
		for (const EEvsBuildingType Type : ToPlace)
		{
			const FVector Size = EvsWorldDocOps::BuildingSizeM(Type);	// （幅, 奥行, 高さ）
			const double Width = Size.X;
			const double Depth = Size.Y;
			bool bPlaced = false;
			// 列を順に回して、空きのある列へ置く（片側だけに偏らないように）。
			for (int32 Attempt = 0; Attempt < Lines.Num() && !bPlaced; ++Attempt)
			{
				FSlotLine& Line = Lines[(LineIndex + Attempt) % Lines.Num()];
				if (Line.CursorM + Width > Line.LengthM)
				{
					continue;
				}
				const double AlongM = Line.CursorM + Width * 0.5;
				// 建物の中心：街路から（正面までの距離 ＋ 奥行の半分）だけ、正面と逆向きへ下がる。
				const FVector2D Local = Line.OriginLocal + Line.AlongLocal * AlongM - Line.FacingLocal * (Line.OffsetM + Depth * 0.5);
				// 建物の角が町の半径に収まるか。
				const double Corner = Local.Size() + FMath::Sqrt(Width * Width + Depth * Depth) * 0.5;
				if (Corner > R)
				{
					Line.CursorM = Line.LengthM;	// この列は使い切った
					continue;
				}
				FEvsGenBuilding Gen;
				Gen.Id = FString::Printf(TEXT("%s/AUTO-%03d"), *Town.Id, AutoIndex++);
				Gen.TownId = Town.Id;
				Gen.Type = Type;
				Gen.bAuto = true;
				Gen.WorldPosM = EvsWorldDocOps::TownToWorld(Town, Local);
				Gen.WorldYawDeg = Town.YawDeg + FMath::RadiansToDegrees(FMath::Atan2(Line.FacingLocal.Y, Line.FacingLocal.X));
				Gen.SizeM = FVector(Depth, Width, Size.Z);
				Plan.Buildings.Add(Gen);
				Line.CursorM += Width + BuildingGapM;
				bPlaced = true;
				LineIndex = (LineIndex + Attempt + 1) % Lines.Num();
			}
			if (!bPlaced)
			{
				Plan.Unplaced.FindOrAdd(Town.Id)++;
			}
		}
	}

	// 街道：町の縁から縁まで、経由点を通る折れ線。接続は ID の順。
	TArray<const FEvsConnectionDef*> Connections;
	for (const FEvsConnectionDef& Connection : Doc.Roads.Connections)
	{
		Connections.Add(&Connection);
	}
	Connections.Sort([](const FEvsConnectionDef& A, const FEvsConnectionDef& B) { return A.Id < B.Id; });
	for (const FEvsConnectionDef* Connection : Connections)
	{
		const FEvsTownDef* From = Doc.FindTown(Connection->FromTown);
		const FEvsTownDef* To = Doc.FindTown(Connection->ToTown);
		if (!From || !To)
		{
			continue;
		}
		TArray<FVector2D> Middle = Connection->Waypoints;
		const FVector2D FirstTarget = Middle.Num() > 0 ? Middle[0] : To->Center;
		const FVector2D LastSource = Middle.Num() > 0 ? Middle.Last() : From->Center;
		const FVector2D Start = From->Center + (FirstTarget - From->Center).GetSafeNormal() * From->RadiusM;
		const FVector2D End = To->Center + (LastSource - To->Center).GetSafeNormal() * To->RadiusM;
		FEvsGenStrip Strip;
		Strip.OwnerId = Connection->Id;
		Strip.Kind = TEXT("Highway");
		Strip.WidthM = Connection->WidthM;
		Strip.PointsM.Add(Start);
		Strip.PointsM.Append(Middle);
		Strip.PointsM.Add(End);
		Plan.Highways.Add(Strip);
	}

	// 橋（G6）：街道が川の幅の範囲へ入る点と出る点の間を、橋台（両岸へ 4m）をつけた直線にする。
	// 橋面の高さは max(両岸の地面の高い方, 橋の下の水面の最大 + 3.0m)。川が無い世界では地形の写しを作らない。
	if (Plan.Rivers.Num() > 0)
	{
		const FEvsGenTerrain Terrain(BaseTerrain, Plan.Pads, Plan.Rivers);
		for (const FEvsGenStrip& Highway : Plan.Highways)
		{
			for (const FEvsGenRiver& River : Plan.Rivers)
			{
				TArray<TPair<FVector2D, FVector2D>> Runs;
				EvsRiverCrossings(Highway, River, Runs);
				for (int32 RunIndex = 0; RunIndex < Runs.Num(); ++RunIndex)
				{
					const FVector2D Entry = Runs[RunIndex].Key;
					const FVector2D Exit = Runs[RunIndex].Value;
					const double Chord = FVector2D::Distance(Entry, Exit);
					if (Chord < 1.0e-6)
					{
						continue;
					}
					const FVector2D Dir = (Exit - Entry) / Chord;
					FEvsGenBridge Bridge;
					const FEvsBridgeDef* Stored = RunIndex == 0 ? Doc.Roads.Bridges.FindByPredicate([&Highway, &River](const FEvsBridgeDef& B)
						{ return B.ConnectionId == Highway.OwnerId && B.RiverId == River.RiverId; }) : nullptr;
					Bridge.Id = Stored && !Stored->Id.IsEmpty() ? Stored->Id
						: (RunIndex == 0 ? FString::Printf(TEXT("%s/%s"), *Highway.OwnerId, *River.RiverId)
							: FString::Printf(TEXT("%s/%s#%d"), *Highway.OwnerId, *River.RiverId, RunIndex));
					Bridge.ConnectionId = Highway.OwnerId;
					Bridge.RiverId = River.RiverId;
					Bridge.StartM = Entry - Dir * BridgeAbutmentM;
					Bridge.EndM = Exit + Dir * BridgeAbutmentM;
					Bridge.WidthM = Highway.WidthM;
					Bridge.LengthM = Chord + 2.0 * BridgeAbutmentM;
					// 橋の下の水面の最大：橋の線に沿って 1m ごとに、最も近い川の点の水面を見る。
					double WaterMax = -TNumericLimits<double>::Max();
					const int32 Steps = FMath::Max(1, FMath::CeilToInt32(Bridge.LengthM));
					for (int32 Step = 0; Step <= Steps; ++Step)
					{
						double Surface = 0.0;
						EvsRiverNearest(River, FMath::Lerp(Bridge.StartM, Bridge.EndM, static_cast<double>(Step) / Steps), Surface);
						WaterMax = FMath::Max(WaterMax, Surface);
					}
					Bridge.WaterMaxM = WaterMax;
					Bridge.DeckHeightM = FMath::Max(
						FMath::Max(Terrain.HeightM(Bridge.StartM.X, Bridge.StartM.Y), Terrain.HeightM(Bridge.EndM.X, Bridge.EndM.Y)),
						WaterMax + BridgeClearanceM);
					Plan.Bridges.Add(MoveTemp(Bridge));
				}
			}
		}
	}
	return Plan;
}

FString EvsWorldGen::PlanHash(const FEvsGenPlan& Plan)
{
	FString Text;
	auto Mm = [](double ValueM) { return FMath::RoundToInt64(ValueM * 1000.0); };
	for (const FEvsGenTownPad& Pad : Plan.Pads)
	{
		Text += FString::Printf(TEXT("P|%s|%lld|%lld|%lld|%lld\n"), *Pad.TownId, Mm(Pad.CenterM.X), Mm(Pad.CenterM.Y), Mm(Pad.RadiusM), Mm(Pad.HeightM));
	}
	// 川と橋は、ある世界だけ書く（持たない世界の計画ハッシュは、川を足す前と変わらない）。
	for (const FEvsGenRiver& River : Plan.Rivers)
	{
		Text += FString::Printf(TEXT("R|%s|%lld|%lld|%d"), *River.RiverId, Mm(River.WidthM), Mm(River.DepthM), River.PointsM.Num());
		for (int32 Index = 0; Index < River.PointsM.Num(); ++Index)
		{
			Text += FString::Printf(TEXT("|%lld,%lld,%lld"), Mm(River.PointsM[Index].X), Mm(River.PointsM[Index].Y), Mm(River.SurfaceM[Index]));
		}
		Text += TEXT("\n");
	}
	auto AddStrips = [&Text, &Mm](const TArray<FEvsGenStrip>& Strips)
	{
		for (const FEvsGenStrip& Strip : Strips)
		{
			Text += FString::Printf(TEXT("S|%s|%s|%lld"), *Strip.OwnerId, *Strip.Kind, Mm(Strip.WidthM));
			for (const FVector2D& Point : Strip.PointsM)
			{
				Text += FString::Printf(TEXT("|%lld,%lld"), Mm(Point.X), Mm(Point.Y));
			}
			Text += TEXT("\n");
		}
	};
	AddStrips(Plan.Streets);
	AddStrips(Plan.Highways);
	for (const FEvsGenBridge& Bridge : Plan.Bridges)
	{
		Text += FString::Printf(TEXT("G|%s|%s|%s|%lld,%lld|%lld,%lld|%lld|%lld\n"), *Bridge.Id, *Bridge.ConnectionId, *Bridge.RiverId,
			Mm(Bridge.StartM.X), Mm(Bridge.StartM.Y), Mm(Bridge.EndM.X), Mm(Bridge.EndM.Y), Mm(Bridge.WidthM), Mm(Bridge.DeckHeightM));
	}
	for (const FEvsGenBuilding& Building : Plan.Buildings)
	{
		Text += FString::Printf(TEXT("B|%s|%d|%lld|%lld|%lld\n"), *Building.Id, static_cast<int32>(Building.Type),
			Mm(Building.WorldPosM.X), Mm(Building.WorldPosM.Y), Mm(Building.WorldYawDeg));
	}
	const FTCHARToUTF8 Utf8(*Text);
	return FString::Printf(TEXT("%016llx"), CityHash64(Utf8.Get(), Utf8.Length()));
}
