#include "EvsWorldGen.h"
#include "EvsTownLayout.h"
#include "EvsWorldComplete.h"
#include "EvsWorldGenInternal.h"
#include "Algo/Reverse.h"
#include "Hash/CityHash.h"

namespace
{
	double SmoothStep01(double T)
	{
		T = FMath::Clamp(T, 0.0, 1.0);
		return T * T * (3.0 - 2.0 * T);
	}

	// 段々の町の基準面の、ハッシュに入れる文。段々でない町は空（既存の世界のハッシュを変えないため）。
	FString TerraceHashText(const FEvsGenTownPad& Pad)
	{
		if (Pad.TerraceCount < 2)
		{
			return FString();
		}
		auto Mm = [](double ValueM) { return FMath::RoundToInt64(ValueM * 1000.0); };
		FString Text = FString::Printf(TEXT("T|%d|%lld|%lld"), Pad.TerraceCount, Mm(Pad.TerraceDir.X * 1000.0), Mm(Pad.TerraceDir.Y * 1000.0));
		for (const double Height : Pad.TerraceHeightsM)
		{
			Text += FString::Printf(TEXT("|%lld"), Mm(Height));
		}
		return Text + TEXT("\n");
	}

	// 川の浅瀬の、ハッシュに入れる文。浅瀬の無い川は空（既存の世界のハッシュを変えないため）。
	FString FordHashText(const FEvsGenRiver& River)
	{
		FString Text;
		for (const FEvsGenFord& Ford : River.Fords)
		{
			Text += FString::Printf(TEXT("|ford%lld,%lld,%lld"), FMath::RoundToInt64(Ford.AtS * 1000.0), FMath::RoundToInt64(Ford.HalfLengthM * 1000.0), FMath::RoundToInt64(Ford.WaterDepthM * 1000.0));
		}
		return Text;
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

	// G2 1〜2：制御点から中心線（5m 間隔）と道のりを作る（水面は作らない）。点が足りなければ false。
	// 町が川の岸を避けて建物を置くときも、同じ中心線を使う（EvsWorldGen::RiverCenterline）。
	bool EvsRiverBuildLine(const FEvsRiverDef& Def, FEvsGenRiver& Out)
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
		Out.bDry = Def.Dry;
		Out.bRefillable = Def.Dry && Def.Refillable;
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
		for (const FEvsFordDef& FordDef : Def.Fords)
		{
			FEvsGenFord Ford;
			Ford.AtS = EvsWorldGen::RiverNearestS(Out, FordDef.At, Ford.OffsetM);
			const int32 I = FMath::Clamp(FMath::FloorToInt32(Ford.AtS / EvsWorldGen::RiverSpacingM), 0, Out.PointsM.Num() - 2);
			Ford.AtM = FMath::Lerp(Out.PointsM[I], Out.PointsM[I + 1], FMath::Clamp((Ford.AtS - Out.DistM[I]) / (Out.DistM[I + 1] - Out.DistM[I]), 0.0, 1.0));
			Ford.HalfLengthM = FordDef.LengthM * 0.5;
			Ford.WaterDepthM = FordDef.WaterDepthM;
			Out.Fords.Add(Ford);
		}
		Out.Fords.Sort([](const FEvsGenFord& A, const FEvsGenFord& B) { return A.AtS < B.AtS; });
		return true;
	}

	// G2 1〜3：制御点から中心線（5m 間隔）と水面の高さを作る。点が足りなければ false。
	bool EvsRiverBuild(const FEvsRiverDef& Def, const FEvsTerrainSampler& BaseTerrain, FEvsGenRiver& Out)
	{
		if (!EvsRiverBuildLine(Def, Out))
		{
			return false;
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

double EvsWorldGen::RiverDepthAt(const FEvsGenRiver& River, double S)
{
	double Depth = River.DepthM;
	for (const FEvsGenFord& Ford : River.Fords)
	{
		const double Out = FMath::Abs(S - Ford.AtS) - Ford.HalfLengthM;
		Depth = FMath::Min(Depth, FMath::Lerp(Ford.WaterDepthM, River.DepthM, SmoothStep01(Out / FordBlendM)));
	}
	return Depth;
}

double EvsWorldGen::RiverNearestS(const FEvsGenRiver& River, const FVector2D& P, double& OutDistanceM)
{
	OutDistanceM = TNumericLimits<double>::Max();
	double Best = 0.0;
	for (int32 I = 0; I + 1 < River.PointsM.Num(); ++I)
	{
		const FVector2D AB = River.PointsM[I + 1] - River.PointsM[I];
		const double LengthSq = AB.SizeSquared();
		const double T = LengthSq > 0.0 ? FMath::Clamp(FVector2D::DotProduct(P - River.PointsM[I], AB) / LengthSq, 0.0, 1.0) : 0.0;
		const double D = FVector2D::Distance(P, River.PointsM[I] + AB * T);
		if (D < OutDistanceM)
		{
			OutDistanceM = D;
			Best = FMath::Lerp(River.DistM[I], River.DistM[I + 1], T);
		}
	}
	return Best;
}

bool EvsWorldGen::IsOnFord(const FEvsGenRiver& River, const FVector2D& P)
{
	if (!River.Fords.ContainsByPredicate([&P, &River](const FEvsGenFord& Ford) { return FVector2D::Distance(P, Ford.AtM) <= Ford.HalfLengthM + River.WidthM; }))
	{
		return false;
	}
	double Distance = 0.0;
	const double S = RiverNearestS(River, P, Distance);
	return River.Fords.ContainsByPredicate([S](const FEvsGenFord& Ford) { return FMath::Abs(S - Ford.AtS) <= Ford.HalfLengthM; });
}

TArray<FEvsGenWaterSpan> EvsWorldGen::RiverWaterSpans(const FEvsGenRiver& River, double MaxLengthM)
{
	TArray<FEvsGenWaterSpan> Result;
	const double Extra = River.WidthM * 0.5;	// 曲がりの外側を取りこぼさないよう、区間を前後へ延ばす長さ
	auto PointAt = [&River](int32 First, int32 Last, double S)
	{
		int32 I = First;
		while (I + 1 < Last && River.DistM[I + 1] < S) { ++I; }
		const double Span = River.DistM[I + 1] - River.DistM[I];
		return FMath::Lerp(River.PointsM[I], River.PointsM[I + 1], Span > 0.0 ? FMath::Clamp((S - River.DistM[I]) / Span, 0.0, 1.0) : 0.0);
	};
	int32 Start = 0;
	while (Start + 1 < River.PointsM.Num())
	{
		int32 End = Start + 1;
		while (End + 1 < River.PointsM.Num() && River.DistM[End] - River.DistM[Start] < MaxLengthM)
		{
			++End;
		}
		// 区間から浅瀬を除いた残り。延ばした先も浅瀬へ入れない（Fords は道のりの順）。
		double From = River.DistM[Start];
		double Room = Extra;	// 手前へ延ばしてよい長さ
		auto Add = [&](double To, double RoomAfter)
		{
			if (To > From)
			{
				FEvsGenWaterSpan Span;
				Span.A = PointAt(Start, End, From);
				Span.B = PointAt(Start, End, To);
				Span.ExtraA = FMath::Clamp(Room, 0.0, Extra);
				Span.ExtraB = FMath::Clamp(RoomAfter, 0.0, Extra);
				Span.First = Start;
				Span.Last = End;
				Result.Add(Span);
			}
		};
		bool bDone = false;
		for (const FEvsGenFord& Ford : River.Fords)
		{
			const double In = Ford.AtS - Ford.HalfLengthM;
			const double Out = Ford.AtS + Ford.HalfLengthM;
			if (Out <= From)
			{
				Room = FMath::Min(Extra, From - Out);
			}
			else if (In >= River.DistM[End])
			{
				Add(River.DistM[End], In - River.DistM[End]);
				bDone = true;
				break;
			}
			else
			{
				Add(In, 0.0);
				From = Out;
				Room = 0.0;
			}
		}
		if (!bDone)
		{
			Add(River.DistM[End], Extra);
		}
		Start = End;
	}
	return Result;
}

// ---------------- FEvsGenTerrain ----------------

FEvsGenTerrain::FEvsGenTerrain(const FEvsTerrainSettings& Settings, const TArray<FEvsMountainDef>& Mountains, const TArray<FEvsGenTownPad>& InPads, const TArray<FEvsGenRiver>& InRivers)
	: Base(Settings, Mountains)
	, Pads(InPads)
	, Rivers(InRivers)
{
	BuildRiverGrids();
	BuildCrossingCarves();
}

FEvsGenTerrain::FEvsGenTerrain(const FEvsTerrainSampler& InBase, const TArray<FEvsGenTownPad>& InPads, const TArray<FEvsGenRiver>& InRivers)
	: Base(InBase)
	, Pads(InPads)
	, Rivers(InRivers)
{
	BuildRiverGrids();
	BuildCrossingCarves();
}

void FEvsGenTerrain::BuildCrossingCarves()
{
	CrossingCarves.Reset();
	for (int32 PadIndex = 0; PadIndex < Pads.Num(); ++PadIndex)
	{
		for (const FString& RiverId : Pads[PadIndex].RiverCrossings)
		{
			const int32 RiverIndex = Rivers.IndexOfByPredicate([&RiverId](const FEvsGenRiver& R) { return R.RiverId == RiverId; });
			if (RiverIndex != INDEX_NONE)
			{
				CrossingCarves.Add(TPair<int32, int32>(PadIndex, RiverIndex));
			}
		}
	}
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
double FEvsGenTerrain::ApplyRiver(int32 RiverIndex, double X, double Y, double Height, double BankBlendM) const
{
	const double Blend = BankBlendM >= 0.0 ? BankBlendM : EvsWorldGen::RiverBankBlendM;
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
	double Depth = River.DepthM;
	// 浅瀬の近くだけ、川の道のりを求めて深さを変える（遠い所では全線分を調べない）。
	if (BestDistance <= Half + Blend && River.Fords.ContainsByPredicate([&P, &River, Blend](const FEvsGenFord& Ford)
		{ return FVector2D::Distance(P, Ford.AtM) <= Ford.HalfLengthM + EvsWorldGen::FordBlendM + River.WidthM + Blend; }))
	{
		double Distance = 0.0;
		Depth = EvsWorldGen::RiverDepthAt(River, EvsWorldGen::RiverNearestS(River, P, Distance));
	}
	const double Bed = BestSurface - Depth;
	if (BestDistance <= Half)
	{
		return Bed;
	}
	if (BestDistance > Half + Blend)
	{
		return Height;
	}
	// 岸：元の高さが水面 + 0.5m より低ければ、そこまで盛った高さへ戻す（水があふれない岸）。
	const double Target = FMath::Max(Height, BestSurface + EvsWorldGen::RiverBankRaiseM);
	return FMath::Lerp(Bed, Target, SmoothStep01((BestDistance - Half) / Blend));
}

FEvsGenTerrain::FEvsGenTerrain(const FEvsTerrainSampler& InBase, const FEvsGenPlan& Plan)
	: Base(InBase)
	, Pads(Plan.Pads)
	, Rivers(Plan.Rivers)
	, Highways(Plan.Highways)
	, Bridges(Plan.Bridges)
{
	BuildRiverGrids();
	BuildCrossingCarves();
	for (const FEvsGenBuilding& Building : Plan.Buildings)
	{
		if (Building.bHasPad)
		{
			PadBuildings.Add(Building);
		}
	}
	BuildPadGrid();
	KeepAreas = Plan.KeepAreas;
	for (const TArray<FVector2D>& Poly : KeepAreas)
	{
		FBox2D Box(ForceInit);
		for (const FVector2D& P : Poly) { Box += P; }
		KeepBounds.Add(Box.ExpandBy(EvsWorldGen::KeepTerrainBlendM));
	}
	Highways.RemoveAll([](const FEvsGenStrip& Strip) { return Strip.ProfileM.Num() != Strip.PointsM.Num() || Strip.PointsM.Num() < 2; });
	Highways.Sort([](const FEvsGenStrip& A, const FEvsGenStrip& B) { return A.OwnerId < B.OwnerId; });
	BuildHighwayGrid();
}

namespace
{
	constexpr double EvsPadCellM = 64.0;
	int64 EvsPadCellKey(int32 CX, int32 CY) { return (static_cast<int64>(CX) << 32) ^ static_cast<uint32>(CY); }

	// 建物の向きの座標（正面方向 F、横方向 R）で、底面の中心からの距離 (|f|, |r|) を返す。
	FVector2D EvsPadLocal(const FEvsGenBuilding& B, double X, double Y)
	{
		const double Yaw = FMath::DegreesToRadians(B.WorldYawDeg);
		const FVector2D F(FMath::Cos(Yaw), FMath::Sin(Yaw));
		const FVector2D R(-F.Y, F.X);
		const FVector2D D(X - B.WorldPosM.X, Y - B.WorldPosM.Y);
		return FVector2D(FMath::Abs(FVector2D::DotProduct(D, F)), FMath::Abs(FVector2D::DotProduct(D, R)));
	}
}

void FEvsGenTerrain::BuildPadGrid()
{
	for (int32 Index = 0; Index < PadBuildings.Num(); ++Index)
	{
		const FEvsGenBuilding& B = PadBuildings[Index];
		const double Reach = 0.5 * FMath::Sqrt(B.SizeM.X * B.SizeM.X + B.SizeM.Y * B.SizeM.Y) + EvsWorldGen::BuildingPadMarginM + EvsWorldGen::BuildingPadBlendM;
		const int32 X0 = FMath::FloorToInt32((B.WorldPosM.X - Reach) / EvsPadCellM);
		const int32 X1 = FMath::FloorToInt32((B.WorldPosM.X + Reach) / EvsPadCellM);
		const int32 Y0 = FMath::FloorToInt32((B.WorldPosM.Y - Reach) / EvsPadCellM);
		const int32 Y1 = FMath::FloorToInt32((B.WorldPosM.Y + Reach) / EvsPadCellM);
		for (int32 CY = Y0; CY <= Y1; ++CY)
		{
			for (int32 CX = X0; CX <= X1; ++CX)
			{
				PadCells.FindOrAdd(EvsPadCellKey(CX, CY)).Add(Index);
			}
		}
	}
}

double FEvsGenTerrain::ApplyBuildingPads(double X, double Y, double Height) const
{
	if (PadBuildings.Num() == 0)
	{
		return Height;
	}
	const TArray<int32>* Cell = PadCells.Find(EvsPadCellKey(FMath::FloorToInt32(X / EvsPadCellM), FMath::FloorToInt32(Y / EvsPadCellM)));
	if (!Cell)
	{
		return Height;
	}
	// 同じ種類が重なるときは ID の小さい方を先に（建物は ID の順に並んでいる前提にせず、ここで並べる）。
	TArray<int32, TInlineAllocator<8>> Hits;
	for (const int32 Index : *Cell)
	{
		const FEvsGenBuilding& B = PadBuildings[Index];
		const FVector2D L = EvsPadLocal(B, X, Y);
		const double Ox = FMath::Max(0.0, L.X - (B.SizeM.X * 0.5 + EvsWorldGen::BuildingPadMarginM));
		const double Oy = FMath::Max(0.0, L.Y - (B.SizeM.Y * 0.5 + EvsWorldGen::BuildingPadMarginM));
		if (FMath::Sqrt(Ox * Ox + Oy * Oy) < EvsWorldGen::BuildingPadBlendM)
		{
			Hits.Add(Index);
		}
	}
	// 建物の底面の内側は、その建物の段の高さそのもの（隣の段の戻しが底面へ入り込んで、床が傾かないように。DEC-127）。
	for (const int32 Index : Hits)
	{
		const FEvsGenBuilding& B = PadBuildings[Index];
		const FVector2D L = EvsPadLocal(B, X, Y);
		if (L.X <= B.SizeM.X * 0.5 + 0.05 && L.Y <= B.SizeM.Y * 0.5 + 0.05)	// 縁の上の点も含める（計算の誤差で外と判定しない）
		{
			return B.PadHeightM;
		}
	}
	Hits.Sort([this](int32 A, int32 B) { return PadBuildings[A].Id < PadBuildings[B].Id; });
	for (const int32 Index : Hits)
	{
		const FEvsGenBuilding& B = PadBuildings[Index];
		const FVector2D L = EvsPadLocal(B, X, Y);
		const double Ox = FMath::Max(0.0, L.X - (B.SizeM.X * 0.5 + EvsWorldGen::BuildingPadMarginM));
		const double Oy = FMath::Max(0.0, L.Y - (B.SizeM.Y * 0.5 + EvsWorldGen::BuildingPadMarginM));
		const double Out = FMath::Sqrt(Ox * Ox + Oy * Oy);	// 段の縁からの距離（内側は 0）
		const double Weight = 1.0 - SmoothStep01(Out / EvsWorldGen::BuildingPadBlendM);
		Height = FMath::Lerp(Height, B.PadHeightM, Weight);
	}
	return Height;
}

void FEvsGenTerrain::BuildHighwayGrid()
{
	constexpr double CellM = 64.0;
	if (Highways.Num() == 0)
	{
		return;
	}
	FBox2D Bounds(ForceInit);
	for (const FEvsGenStrip& Strip : Highways)
	{
		for (const FVector2D& P : Strip.PointsM)
		{
			Bounds += P;
		}
	}
	const double Reach = 32.0;	// 幅/2 + 1 + 8 の上限より大きく取る
	HighwayGridMin = Bounds.Min - FVector2D(Reach, Reach);
	HighwayCellsX = FMath::Max(1, FMath::CeilToInt32((Bounds.Max.X - Bounds.Min.X + 2.0 * Reach) / CellM));
	HighwayCellsY = FMath::Max(1, FMath::CeilToInt32((Bounds.Max.Y - Bounds.Min.Y + 2.0 * Reach) / CellM));
	HighwayCells.SetNum(HighwayCellsX * HighwayCellsY);
	for (int32 H = 0; H < Highways.Num(); ++H)
	{
		const FEvsGenStrip& Strip = Highways[H];
		const double StripReach = Strip.WidthM * 0.5 + EvsWorldGen::RoadShoulderM + EvsWorldGen::RoadBlendM;
		for (int32 I = 0; I + 1 < Strip.PointsM.Num(); ++I)
		{
			const FVector2D A = Strip.PointsM[I];
			const FVector2D B = Strip.PointsM[I + 1];
			const int32 X0 = FMath::Clamp(FMath::FloorToInt32((FMath::Min(A.X, B.X) - StripReach - HighwayGridMin.X) / CellM), 0, HighwayCellsX - 1);
			const int32 X1 = FMath::Clamp(FMath::FloorToInt32((FMath::Max(A.X, B.X) + StripReach - HighwayGridMin.X) / CellM), 0, HighwayCellsX - 1);
			const int32 Y0 = FMath::Clamp(FMath::FloorToInt32((FMath::Min(A.Y, B.Y) - StripReach - HighwayGridMin.Y) / CellM), 0, HighwayCellsY - 1);
			const int32 Y1 = FMath::Clamp(FMath::FloorToInt32((FMath::Max(A.Y, B.Y) + StripReach - HighwayGridMin.Y) / CellM), 0, HighwayCellsY - 1);
			for (int32 CY = Y0; CY <= Y1; ++CY)
			{
				for (int32 CX = X0; CX <= X1; ++CX)
				{
					HighwayCells[CY * HighwayCellsX + CX].Add((H << 20) | I);
				}
			}
		}
	}
}

double FEvsGenTerrain::ApplyHighways(double X, double Y, double Height) const
{
	if (HighwayCells.Num() == 0)
	{
		return Height;
	}
	constexpr double CellM = 64.0;
	const int32 CX = FMath::FloorToInt32((X - HighwayGridMin.X) / CellM);
	const int32 CY = FMath::FloorToInt32((Y - HighwayGridMin.Y) / CellM);
	if (CX < 0 || CY < 0 || CX >= HighwayCellsX || CY >= HighwayCellsY)
	{
		return Height;
	}
	const TArray<int32>& Cell = HighwayCells[CY * HighwayCellsX + CX];
	if (Cell.Num() == 0)
	{
		return Height;
	}
	const FVector2D P(X, Y);
	// 町の半径の内側には作用させない（町のならしの高さのまま）。
	for (const FEvsGenTownPad& Pad : Pads)
	{
		if (FVector2D::DistSquared(P, Pad.CenterM) < Pad.RadiusM * Pad.RadiusM)
		{
			return Height;
		}
	}
	// 街道ごとに（ID の小さい順に）、いちばん近い線分を探して作用させる。登録は街道の番号の順に並んでいる。
	int32 Index = 0;
	while (Index < Cell.Num())
	{
		const int32 H = Cell[Index] >> 20;
		const FEvsGenStrip& Strip = Highways[H];
		double Best = TNumericLimits<double>::Max();
		double BestProfile = 0.0;
		// 山道は、近い線分の縦断を距離で重みづけして混ぜる（急な曲がりの内側で、最も近い線分が切り替わる所に段ができないように）。
		TArray<TTuple<double, double, int32>, TInlineAllocator<16>> Near;	// （距離、縦断の高さ、線分の番号）
		int32 BestIndex = 0;
		for (; Index < Cell.Num() && (Cell[Index] >> 20) == H; ++Index)
		{
			const int32 I = Cell[Index] & 0xFFFFF;
			const FVector2D A = Strip.PointsM[I];
			const FVector2D B = Strip.PointsM[I + 1];
			const FVector2D AB = B - A;
			const double Len2 = AB.SizeSquared();
			const double T = Len2 > 0.0 ? FMath::Clamp(FVector2D::DotProduct(P - A, AB) / Len2, 0.0, 1.0) : 0.0;
			const double D = FVector2D::Distance(P, A + AB * T);
			const double Profile = FMath::Lerp(Strip.ProfileM[I], Strip.ProfileM[I + 1], T);
			if (D < Best)
			{
				Best = D;
				BestProfile = Profile;
				BestIndex = I;
			}
			if (Strip.bTrail)
			{
				Near.Add(TTuple<double, double, int32>(D, Profile, I));
			}
		}
		if (Strip.bTrail && Near.Num() > 1)
		{
			double WeightSum = 0.0;
			double ProfileSum = 0.0;
			for (const TTuple<double, double, int32>& N : Near)
			{
				// 道のりで遠い線分（別の折り返しの脚）は混ぜない。混ぜると、近くの脚の高さに引かれて道の脇が崖になる。
				if (FMath::Abs(N.Get<2>() - BestIndex) > EvsWorldGen::TrailBlendSegments)
				{
					continue;
				}
				const double W = FMath::Max(0.0, 1.0 - (N.Get<0>() - Best) / EvsWorldGen::TrailBlendM);
				WeightSum += W;
				ProfileSum += W * N.Get<1>();
			}
			BestProfile = ProfileSum / WeightSum;
		}
		const double Inner = Strip.WidthM * 0.5 + EvsWorldGen::RoadShoulderM;
		if (Best > Inner + EvsWorldGen::RoadBlendM)
		{
			continue;
		}
		// 川を渡る区間（橋台を除いた、橋の線から 幅/2 + 9m 以内）には作用させない。橋の下は川のままにする。
		// 両岸の橋台（4m）の地面は縦断の高さ（橋面）まで上げる。上げないと、橋の端の地面と道の間に段ができ、歩いて渡れない（DEC-127）。
		bool bOnBridge = false;
		for (const FEvsGenBridge& Bridge : Bridges)
		{
			if (Bridge.ConnectionId != Strip.OwnerId)
			{
				continue;
			}
			const FVector2D Seg = Bridge.EndM - Bridge.StartM;
			const double Len2 = Seg.SizeSquared();
			const double T = Len2 > 0.0 ? FVector2D::DotProduct(P - Bridge.StartM, Seg) / Len2 : 0.0;
			const double Abut = Bridge.LengthM > 0.0 ? FMath::Min(0.5, EvsWorldGen::BridgeAbutmentM / Bridge.LengthM) : 0.0;
			if (T >= Abut && T <= 1.0 - Abut && FVector2D::Distance(P, Bridge.StartM + Seg * T) <= Inner + EvsWorldGen::RoadBlendM)
			{
				bOnBridge = true;
				break;
			}
		}
		if (bOnBridge)
		{
			continue;
		}
		const double Weight = Best <= Inner ? 1.0 : 1.0 - SmoothStep01((Best - Inner) / EvsWorldGen::RoadBlendM);
		Height = FMath::Lerp(Height, BestProfile, Weight);
	}
	return Height;
}

double FEvsGenTerrain::HeightM(double X, double Y) const
{
	const double Height = ApplyHighways(X, Y, ApplyBuildingPads(X, Y, HeightBeforeBuildingPads(X, Y)));
	if (KeepAreas.Num() == 0)
	{
		return Height;
	}
	const double W = KeepWeight(X, Y);
	return W > 0.0 ? FMath::Lerp(Height, Base.BaseHeight(X, Y), W) : Height;
}

double FEvsGenTerrain::KeepWeight(double X, double Y) const
{
	const FVector2D P(X, Y);
	double Best = 0.0;
	for (int32 A = 0; A < KeepAreas.Num(); ++A)
	{
		if (!KeepBounds[A].IsInside(P))
		{
			continue;
		}
		const TArray<FVector2D>& Poly = KeepAreas[A];
		const int32 N = Poly.Num();
		bool bInside = false;
		double Dist = TNumericLimits<double>::Max();
		for (int32 I = 0, J = N - 1; I < N; J = I++)
		{
			const FVector2D& PA = Poly[I];
			const FVector2D& PB = Poly[J];
			if ((PA.Y > P.Y) != (PB.Y > P.Y) && P.X < (PB.X - PA.X) * (P.Y - PA.Y) / (PB.Y - PA.Y) + PA.X)
			{
				bInside = !bInside;
			}
			const FVector2D AB = PB - PA;
			const double Len2 = AB.SizeSquared();
			const double T = Len2 > 1e-12 ? FMath::Clamp(FVector2D::DotProduct(P - PA, AB) / Len2, 0.0, 1.0) : 0.0;
			Dist = FMath::Min(Dist, FVector2D::Distance(P, PA + AB * T));
		}
		if (bInside)
		{
			return 1.0;
		}
		if (Dist < EvsWorldGen::KeepTerrainBlendM)
		{
			Best = FMath::Max(Best, 1.0 - SmoothStep01(Dist / EvsWorldGen::KeepTerrainBlendM));
		}
	}
	return Best;
}

double FEvsGenTerrain::HeightBeforeBuildingPads(double X, double Y) const
{
	double Height = Base.BaseHeight(X, Y);
	for (int32 RiverIndex = 0; RiverIndex < Rivers.Num(); ++RiverIndex)
	{
		Height = ApplyRiver(RiverIndex, X, Y, Height);
	}
	for (const FEvsGenTownPad& Pad : Pads)
	{
		const double Distance = FVector2D::Distance(FVector2D(X, Y), Pad.CenterM);
		const double Flat = Pad.RadiusM;
		if (Distance >= Flat + EvsWorldGen::PadBlendM)
		{
			continue;
		}
		const double Weight = 1.0 - SmoothStep01((Distance - Flat) / EvsWorldGen::PadBlendM);
		Height = FMath::Lerp(Height, Pad.GroundHeightAt(FVector2D(X, Y)), Weight);
	}
	// 町を横切る川（riverCrossings）は、町のならしで埋まらないよう、ならしのあとでもう一度掘る（DEC-322）。
	// 川の水面は計画を作るときに町の基準面より 1.0m 低くそろえてあるので、岸は盛り上がらない。
	// 町の中の岸は、自動の建物が避ける幅（RiverCrossingKeepoutM）の内側に収める（水路の石垣のような急な岸）。
	for (const TPair<int32, int32>& Carve : CrossingCarves)
	{
		const FEvsGenTownPad& Pad = Pads[Carve.Key];
		if (FVector2D::Distance(FVector2D(X, Y), Pad.CenterM) < Pad.RadiusM + EvsWorldGen::PadBlendM + EvsWorldGen::RiverCrossingKeepoutM + Rivers[Carve.Value].WidthM)
		{
			Height = ApplyRiver(Carve.Value, X, Y, Height, EvsWorldGen::RiverCrossingKeepoutM);
		}
	}
	return Height;
}

// ---------------- EvsWorldGen ----------------

bool EvsWorldGen::RiverCenterline(const FEvsRiverDef& River, TArray<FVector2D>& OutPointsM)
{
	FEvsGenRiver Line;
	if (!EvsRiverBuildLine(River, Line))
	{
		OutPointsM.Reset();
		return false;
	}
	OutPointsM = MoveTemp(Line.PointsM);
	return true;
}

bool EvsWorldGen::ParseBuildingType(const FString& Name, EEvsBuildingType& OutType)
{
	static const TPair<const TCHAR*, EEvsBuildingType> Names[] = {
		{ TEXT("House"), EEvsBuildingType::House },
		{ TEXT("Shop"), EEvsBuildingType::Shop },
		{ TEXT("Inn"), EEvsBuildingType::Inn },
		{ TEXT("Temple"), EEvsBuildingType::Temple },
		{ TEXT("Hall"), EEvsBuildingType::Hall },
		{ TEXT("Castle"), EEvsBuildingType::Castle },
		{ TEXT("GrandStair"), EEvsBuildingType::GrandStair },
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
	case EEvsBuildingType::Castle: return TEXT("Castle");
	case EEvsBuildingType::GrandStair: return TEXT("GrandStair");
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

	// 段々の町で、町座標の点 LocalP を中心とする半径 Radius の円が、段の境目（壁）か階段の道の近く（TerraceKeepoutM 以内）にかかるか。
	// 普通の町は常に false。EvsTownLayout の CanPlace と同じ規則（円で控えめに見る）。
	bool TerraceBlocks(const FEvsGenPlan& Plan, const FEvsTownDef& Town, const FVector2D& LocalP, double Radius)
	{
		const FEvsGenTownPad* Pad = Plan.Pads.FindByPredicate([&Town](const FEvsGenTownPad& P) { return P.TownId == Town.Id; });
		if (!Pad || Pad->TerraceCount < 2)
		{
			return false;
		}
		const double Rad = FMath::DegreesToRadians(Town.YawDeg);
		const double Cs = FMath::Cos(Rad);
		const double Sn = FMath::Sin(Rad);
		const FVector2D Axis = FVector2D(Pad->TerraceDir.X * Cs + Pad->TerraceDir.Y * Sn, -Pad->TerraceDir.X * Sn + Pad->TerraceDir.Y * Cs);
		const FVector2D Perp(-Axis.Y, Axis.X);
		const double U = FVector2D::DotProduct(LocalP, Axis);
		const double V = FVector2D::DotProduct(LocalP, Perp);
		const double Width = 2.0 * Town.RadiusM / Pad->TerraceCount;
		for (int32 J = 1; J < Pad->TerraceCount; ++J)
		{
			if (FMath::Abs(U - (-Town.RadiusM + J * Width)) < Radius + EvsWorldGen::TerraceKeepoutM)
			{
				return true;
			}
		}
		return FMath::Abs(V) < Radius + EvsWorldGen::StairLaneHalfWidthM + EvsWorldGen::TerraceKeepoutM;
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
		bool bFree = !TerraceBlocks(Plan, *Town, P, Radius);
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
		// 広場（G4）にも置かない。長方形の広場は、外接する円で避ける。
		for (const FEvsGenPlaza& Plaza : Plan.Plazas)
		{
			if (bFree && Plaza.TownId == TownId)
			{
				const double PlazaRadius = Plaza.bCircle ? Plaza.RadiusM : Plaza.HalfSizeM.Size();
				bFree = FVector2D::Distance(P, EvsWorldDocOps::WorldToTown(*Town, Plaza.CenterM)) >= PlazaRadius + BuildingSetbackM + Radius;
			}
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
	if (TerraceBlocks(Plan, *Town, P, Radius))
	{
		OutError = TEXT("段の境目か階段の道に近すぎます（境目と階段の道の縁から 3m 以上、建物の大きさの分だけ離してください）");
		return false;
	}
	for (const FEvsGenStrip& Strip : Plan.Streets)
	{
		// その建物自身の支道（扉から街路へ引く道）は、建物がかかっても構わない。
		if (!Strip.OwnerId.StartsWith(Town->Id + TEXT("/")) || Strip.OwnerId.EndsWith(TEXT("/ACCESS/") + BuildingId))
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
	// 広場（G4）にかからない。
	for (const FEvsGenPlaza& Plaza : Plan.Plazas)
	{
		if (Plaza.TownId != Town->Id)
		{
			continue;
		}
		const FVector2D C = EvsWorldDocOps::WorldToTown(*Town, Plaza.CenterM);
		const double PlazaRadius = Plaza.bCircle ? Plaza.RadiusM : Plaza.HalfSizeM.Size();
		if (FVector2D::Distance(P, C) < PlazaRadius + BuildingSetbackM + Radius * 0.5)
		{
			OutError = TEXT("広場にかかります");
			return false;
		}
	}
	// ほかの建物：両方の底面に 1.5m の余白を付けた長方形が重ならない（編集の検査 CHK-04 と同じ）。
	auto Obb = [](const FEvsGenBuilding& B, FVector2D& OutC, FVector2D& OutU, FVector2D& OutV, FVector2D& OutHalf)
	{
		const double Yaw = FMath::DegreesToRadians(B.WorldYawDeg);
		OutC = B.WorldPosM;
		OutU = FVector2D(FMath::Cos(Yaw), FMath::Sin(Yaw));
		OutV = FVector2D(-OutU.Y, OutU.X);
		OutHalf = FVector2D(B.SizeM.X * 0.5 + 1.5, B.SizeM.Y * 0.5 + 1.5);
	};
	FVector2D TC, TU, TV, TH;
	Obb(*Target, TC, TU, TV, TH);
	for (const FEvsGenBuilding& Other : Plan.Buildings)
	{
		if (Other.Id == BuildingId || Other.TownId != Town->Id)
		{
			continue;
		}
		FVector2D OC, OU, OV, OH;
		Obb(Other, OC, OU, OV, OH);
		bool bSeparated = false;
		for (const FVector2D& Axis : { TU, TV, OU, OV })
		{
			const double RA = FMath::Abs(FVector2D::DotProduct(TU, Axis)) * TH.X + FMath::Abs(FVector2D::DotProduct(TV, Axis)) * TH.Y;
			const double RB = FMath::Abs(FVector2D::DotProduct(OU, Axis)) * OH.X + FMath::Abs(FVector2D::DotProduct(OV, Axis)) * OH.Y;
			if (FMath::Abs(FVector2D::DotProduct(OC - TC, Axis)) > RA + RB)
			{
				bSeparated = true;
				break;
			}
		}
		if (!bSeparated)
		{
			OutError = FString::Printf(TEXT("%s建物 %s と重なります"), Other.bAuto ? TEXT("自動で並べた") : TEXT(""), *Other.Id);
			return false;
		}
	}
	return true;
}

// ---------------- 街道の経路探索（G6） ----------------

namespace
{
	constexpr double EvsRouteCellM = 8.0;				// 費用格子の升目
	constexpr double EvsRouteImpassableSlope = 0.20;	// 通れない勾配
	constexpr double EvsRouteSlopeRef = 0.08;			// 費用の勾配の基準
	constexpr double EvsRouteTownMarginM = 50.0;		// 他の町の半径に足す幅
	constexpr double EvsRouteOwnTownMarginM = 4.0;		// 両端の町の半径に足す幅（門の近くの外は通れない。DEC-158）
	constexpr double EvsRouteGateOpenM = 12.0;			// 両端の町の中でも通れる、門からの距離
	constexpr double EvsRouteGateAttachM = EvsWorldGen::RouteGateAttachM;	// 門の前後で、地面の勾配では通れなくしない距離（DEC-158）
	constexpr double EvsRouteEdgeM = 16.0;				// 世界の端から通れない幅
	constexpr double EvsRouteRiverMarginM = 4.0;		// 川の升目：中心線から widthM/2 + 4
	constexpr double EvsRouteRiverCost = 400.0;			// 川の升目へ入る費用
	constexpr double EvsRouteBridgeAtM = 24.0;			// bridgeAt の点から、川の升目を通れる距離
	constexpr double EvsRouteRiverAngleCos = 0.5;		// 川との角度 60〜120 度 = |cos| が 0.5 以下
	constexpr double EvsRouteSimplifyM = 6.0;			// 間引きの許容
	constexpr double EvsRouteSampleM = 4.0;				// 仕上げの点の間隔
	constexpr double EvsRouteCellReachM = 5.7;			// 升目の中心から角までの距離（半対角 5.66m の切り上げ）
	constexpr double EvsRouteTownSlackM = 0.5;			// 他の町の円の外へ余分にとる幅（升目の間を結ぶ弦が円へ食い込む分）

	bool EvsRoutePointInPolygon(const FVector2D& P, const TArray<FVector2D>& Poly)
	{
		bool bInside = false;
		for (int32 I = 0, J = Poly.Num() - 1; I < Poly.Num(); J = I++)
		{
			const FVector2D& A = Poly[I];
			const FVector2D& B = Poly[J];
			if ((A.Y > P.Y) != (B.Y > P.Y) && P.X < (B.X - A.X) * (P.Y - A.Y) / (B.Y - A.Y) + A.X)
			{
				bInside = !bInside;
			}
		}
		return bInside;
	}

	double EvsRouteDistanceToPolygonEdges(const FVector2D& P, const TArray<FVector2D>& Poly)
	{
		double Best = TNumericLimits<double>::Max();
		for (int32 I = 0; I < Poly.Num(); ++I)
		{
			Best = FMath::Min(Best, DistanceToSegment(P, Poly[I], Poly[(I + 1) % Poly.Num()]));
		}
		return Best;
	}

	// 2本の線分が内側で交わるか。
	bool EvsRouteSegmentsCross(const FVector2D& A, const FVector2D& B, const FVector2D& C, const FVector2D& D)
	{
		auto Cross = [](const FVector2D& U, const FVector2D& V) { return U.X * V.Y - U.Y * V.X; };
		const double O1 = Cross(B - A, C - A);
		const double O2 = Cross(B - A, D - A);
		const double O3 = Cross(D - C, A - C);
		const double O4 = Cross(D - C, B - C);
		return ((O1 > 0.0 && O2 < 0.0) || (O1 < 0.0 && O2 > 0.0)) && ((O3 > 0.0 && O4 < 0.0) || (O3 < 0.0 && O4 > 0.0));
	}

	// 折れ線 Pts の Lo〜Hi を Douglas-Peucker で間引き、残す点を Keep に立てる（Lo と Hi は必ず残す）。
	void EvsRouteSimplify(const TArray<FVector2D>& Pts, double Tolerance, TArray<bool>& Keep)
	{
		Keep.Init(false, Pts.Num());
		if (Pts.Num() == 0)
		{
			return;
		}
		Keep[0] = true;
		Keep[Pts.Num() - 1] = true;
		TArray<TPair<int32, int32>> Stack;
		Stack.Add({ 0, Pts.Num() - 1 });
		while (Stack.Num() > 0)
		{
			const TPair<int32, int32> Range = Stack.Pop();
			double Worst = -1.0;
			int32 WorstIndex = -1;
			for (int32 K = Range.Key + 1; K < Range.Value; ++K)
			{
				const double D = DistanceToSegment(Pts[K], Pts[Range.Key], Pts[Range.Value]);
				if (D > Worst)
				{
					Worst = D;
					WorstIndex = K;
				}
			}
			if (WorstIndex >= 0 && Worst > Tolerance)
			{
				Keep[WorstIndex] = true;
				Stack.Add({ Range.Key, WorstIndex });
				Stack.Add({ WorstIndex, Range.Value });
			}
		}
	}

	// A から B までの線（まっすぐ、または P0・P3 を隣の点にした Catmull-Rom）を、ほぼ 4m 間隔の点にして Out へ足す。A は足さず、B は必ず足す。
	void EvsRouteAppendSegment(TArray<FVector2D>& Out, const FVector2D& P0, const FVector2D& A, const FVector2D& B, const FVector2D& P3, bool bStraight)
	{
		const double Chord = FVector2D::Distance(A, B);
		if (Chord < 1.0e-9)
		{
			return;
		}
		TArray<FVector2D> Dense;
		Dense.Add(A);
		if (bStraight)
		{
			Dense.Add(B);
		}
		else
		{
			const int32 Steps = FMath::Max(8, FMath::CeilToInt32(Chord / 2.0));
			for (int32 Step = 1; Step <= Steps; ++Step)
			{
				Dense.Add(EvsRiverCatmullRom(P0, A, B, P3, static_cast<double>(Step) / Steps));
			}
		}
		TArray<double> Cumulative;
		Cumulative.Add(0.0);
		for (int32 I = 1; I < Dense.Num(); ++I)
		{
			Cumulative.Add(Cumulative.Last() + FVector2D::Distance(Dense[I - 1], Dense[I]));
		}
		const double Total = Cumulative.Last();
		const int32 Pieces = FMath::Max(1, FMath::CeilToInt32(Total / EvsRouteSampleM));
		int32 Segment = 1;
		for (int32 K = 1; K < Pieces; ++K)
		{
			const double Target = Total * static_cast<double>(K) / static_cast<double>(Pieces);
			while (Segment < Dense.Num() - 1 && Cumulative[Segment] < Target)
			{
				++Segment;
			}
			const double Span = Cumulative[Segment] - Cumulative[Segment - 1];
			const double T = Span > 0.0 ? FMath::Clamp((Target - Cumulative[Segment - 1]) / Span, 0.0, 1.0) : 0.0;
			Out.Add(FMath::Lerp(Dense[Segment - 1], Dense[Segment], T));
		}
		Out.Add(B);
	}

	struct FEvsRouteNode
	{
		double F = 0.0;
		double G = 0.0;
		int32 Idx = 0;
	};

	// 費用格子。世界全体を 8m の升目にする。勾配は川を掘る前の高さ（基本地形 + 町のならし）から求める
	// （川の升目は橋でだけ通り、橋の前後の道は G7 の街道の層が地面と無関係に作るので、川の掘り込みの斜面は見ない）。
	class FEvsRouteGrid
	{
	public:
		const FEvsWorldDoc& Doc;
		FEvsGenTerrain Terrain;
		double Half;
		int32 N;
		TArray<uint8> Blocked;		// 1：noRoad の保護範囲にかかる升目
		TArray<int16> TownAt;		// 町の周り（radiusM + 50）に入る升目の、町の番号 + 1
		FVector2D GateStart = FVector2D::ZeroVector;	// いま探している接続の両端の門（両端の町の中は、門の近くだけ通れる。DEC-158）
		FVector2D GateEnd = FVector2D::ZeroVector;
		TArray<int16> RiverAt;		// 川の升目の、計画の川の番号 + 1（川が無ければ空）
		TArray<float> RiverDist;	// 川の中心線までの距離（RiverAt と対）
		TArray<float> RiverDirX;
		TArray<float> RiverDirY;
		TArray<float> Slope;		// 勾配（まだ計算していなければ負）
		TArray<double> GCost;
		TArray<int32> Parent;
		TArray<int32> Stamp;
		int32 Generation = 0;
		TArray<FEvsRouteNode> Heap;

		FEvsRouteGrid(const FEvsWorldDoc& InDoc, const FEvsTerrainSampler& Base, const FEvsGenPlan& Plan)
			: Doc(InDoc)
			, Terrain(Base, Plan.Pads)
			, Half(InDoc.World.SizeM * 0.5)
			, N(FMath::Max(1, FMath::CeilToInt32(InDoc.World.SizeM / EvsRouteCellM)))
		{
			Blocked.SetNumZeroed(N * N);
			TownAt.SetNumZeroed(N * N);
			Slope.Init(-1.0f, N * N);
			for (const FEvsProtectArea& Area : Doc.Protect.Areas)
			{
				if (!Area.NoRoad || Area.Polygon.Num() < 3)
				{
					continue;
				}
				FVector2D Min = Area.Polygon[0];
				FVector2D Max = Area.Polygon[0];
				for (const FVector2D& P : Area.Polygon)
				{
					Min = FVector2D(FMath::Min(Min.X, P.X), FMath::Min(Min.Y, P.Y));
					Max = FVector2D(FMath::Max(Max.X, P.X), FMath::Max(Max.Y, P.Y));
				}
				int32 I0, J0, I1, J1;
				CellRange(Min, Max, EvsRouteCellReachM, I0, J0, I1, J1);
				for (int32 J = J0; J <= J1; ++J)
				{
					for (int32 I = I0; I <= I1; ++I)
					{
						const FVector2D C = Center(I, J);
						if (EvsRoutePointInPolygon(C, Area.Polygon) || EvsRouteDistanceToPolygonEdges(C, Area.Polygon) < EvsRouteCellReachM)
						{
							Blocked[J * N + I] = 1;
						}
					}
				}
			}
			for (int32 TownIndex = 0; TownIndex < Doc.Towns.Num(); ++TownIndex)
			{
				const FEvsTownDef& Town = Doc.Towns[TownIndex];
				const double Reach = Town.RadiusM + EvsRouteTownMarginM + EvsRouteTownSlackM;
				int32 I0, J0, I1, J1;
				CellRange(Town.Center, Town.Center, Reach, I0, J0, I1, J1);
				for (int32 J = J0; J <= J1; ++J)
				{
					for (int32 I = I0; I <= I1; ++I)
					{
						if (TownAt[J * N + I] == 0 && FVector2D::Distance(Center(I, J), Town.Center) < Reach)
						{
							TownAt[J * N + I] = static_cast<int16>(TownIndex + 1);
						}
					}
				}
			}
			if (Plan.Rivers.Num() > 0)
			{
				RiverAt.SetNumZeroed(N * N);
				RiverDist.Init(TNumericLimits<float>::Max(), N * N);
				RiverDirX.SetNumZeroed(N * N);
				RiverDirY.SetNumZeroed(N * N);
				for (int32 RiverIndex = 0; RiverIndex < Plan.Rivers.Num(); ++RiverIndex)
				{
					const FEvsGenRiver& River = Plan.Rivers[RiverIndex];
					const double Reach = River.WidthM * 0.5 + EvsRouteRiverMarginM;
					for (int32 Segment = 0; Segment + 1 < River.PointsM.Num(); ++Segment)
					{
						const FVector2D A = River.PointsM[Segment];
						const FVector2D B = River.PointsM[Segment + 1];
						const FVector2D Direction = (B - A).GetSafeNormal();
						int32 I0, J0, I1, J1;
						CellRange(FVector2D(FMath::Min(A.X, B.X), FMath::Min(A.Y, B.Y)), FVector2D(FMath::Max(A.X, B.X), FMath::Max(A.Y, B.Y)), Reach, I0, J0, I1, J1);
						for (int32 J = J0; J <= J1; ++J)
						{
							for (int32 I = I0; I <= I1; ++I)
							{
								const double D = DistanceToSegment(Center(I, J), A, B);
								const int32 Cell = J * N + I;
								if (D <= Reach && D < RiverDist[Cell])
								{
									RiverDist[Cell] = static_cast<float>(D);
									RiverAt[Cell] = static_cast<int16>(RiverIndex + 1);
									RiverDirX[Cell] = static_cast<float>(Direction.X);
									RiverDirY[Cell] = static_cast<float>(Direction.Y);
								}
							}
						}
					}
				}
			}
		}

		FVector2D Center(int32 I, int32 J) const
		{
			return FVector2D(-Half + (I + 0.5) * EvsRouteCellM, -Half + (J + 0.5) * EvsRouteCellM);
		}

		int32 CellIndexOf(const FVector2D& P) const
		{
			const int32 I = FMath::Clamp(FMath::FloorToInt32((P.X + Half) / EvsRouteCellM), 0, N - 1);
			const int32 J = FMath::Clamp(FMath::FloorToInt32((P.Y + Half) / EvsRouteCellM), 0, N - 1);
			return J * N + I;
		}

		bool IsRiverCell(int32 Cell) const
		{
			return RiverAt.Num() > 0 && RiverAt[Cell] != 0;
		}

		// 地点の勾配（8m 前後の高さの差から。仕様 G6 の費用格子と同じ式）。
		double SlopeAtPoint(const FVector2D& P) const
		{
			const double Gx = (Terrain.HeightM(P.X + EvsRouteCellM, P.Y) - Terrain.HeightM(P.X - EvsRouteCellM, P.Y)) / (2.0 * EvsRouteCellM);
			const double Gy = (Terrain.HeightM(P.X, P.Y + EvsRouteCellM) - Terrain.HeightM(P.X, P.Y - EvsRouteCellM)) / (2.0 * EvsRouteCellM);
			return FMath::Sqrt(Gx * Gx + Gy * Gy);
		}

		double SlopeOfCell(int32 I, int32 J)
		{
			float& Value = Slope[J * N + I];
			if (Value < 0.0f)
			{
				Value = static_cast<float>(SlopeAtPoint(Center(I, J)));
			}
			return Value;
		}

		// 世界の端から 16m 以内（升目の中心で）。
		bool NearWorldEdge(const FVector2D& P) const
		{
			return FMath::Abs(P.X) > Half - EvsRouteEdgeM || FMath::Abs(P.Y) > Half - EvsRouteEdgeM;
		}

		// 仕様 G6 の経路探索（A*）。StartIdx から GoalIdx までの升目の番号の列を返す。
		// 同じ費用の候補は、升目の番号の小さい方を先に取り出す（結果が一意になる）。OutClosest は、目標へ最も近づいた升目。
		bool Search(int32 StartIdx, int32 GoalIdx, const FEvsConnectionDef& Connection, int32 TownA, int32 TownB, TArray<int32>& OutCells, int32& OutClosest)
		{
			OutCells.Reset();
			OutClosest = StartIdx;
			if (GCost.Num() == 0)
			{
				GCost.SetNumUninitialized(N * N);
				Parent.SetNumUninitialized(N * N);
				Stamp.SetNumZeroed(N * N);
			}
			++Generation;
			Heap.Reset();
			const int32 GoalI = GoalIdx % N;
			const int32 GoalJ = GoalIdx / N;
			auto Heuristic = [GoalI, GoalJ](int32 I, int32 J)
			{
				return FMath::Sqrt(static_cast<double>((I - GoalI) * (I - GoalI) + (J - GoalJ) * (J - GoalJ))) * EvsRouteCellM;
			};
			// 目標の升目も、通れない升目なら着けない（経由点を通れない場所へ置いた接続は、経路が無い）。
			if (IsBlockedCell(GoalIdx % N, GoalIdx / N, TownA, TownB))
			{
				OutClosest = StartIdx;
				return false;
			}
			Stamp[StartIdx] = Generation;
			GCost[StartIdx] = 0.0;
			Parent[StartIdx] = -1;
			HeapPush({ Heuristic(StartIdx % N, StartIdx / N), 0.0, StartIdx });
			double BestH = TNumericLimits<double>::Max();
			while (Heap.Num() > 0)
			{
				const FEvsRouteNode Node = HeapPop();
				if (Stamp[Node.Idx] != Generation || Node.G > GCost[Node.Idx] + 1.0e-9)
				{
					continue;	// 古い候補
				}
				const int32 I = Node.Idx % N;
				const int32 J = Node.Idx / N;
				const double H = Heuristic(I, J);
				if (H < BestH)
				{
					BestH = H;
					OutClosest = Node.Idx;
				}
				if (Node.Idx == GoalIdx)
				{
					for (int32 Cell = GoalIdx; Cell >= 0; Cell = Parent[Cell])
					{
						OutCells.Add(Cell);
					}
					for (int32 Low = 0, High = OutCells.Num() - 1; Low < High; ++Low, --High)
					{
						Swap(OutCells[Low], OutCells[High]);
					}
					return true;
				}
				const double SlopeFrom = SlopeOfCell(I, J);
				for (int32 DJ = -1; DJ <= 1; ++DJ)
				{
					for (int32 DI = -1; DI <= 1; ++DI)
					{
						const int32 NI = I + DI;
						const int32 NJ = J + DJ;
						if ((DI == 0 && DJ == 0) || NI < 0 || NJ < 0 || NI >= N || NJ >= N)
						{
							continue;
						}
						if (IsBlockedCell(NI, NJ, TownA, TownB))
						{
							continue;
						}
						const int32 NextIdx = NJ * N + NI;
						const double MoveLength = (DI != 0 && DJ != 0) ? EvsRouteCellM * FMath::Sqrt(2.0) : EvsRouteCellM;
						const double MoveX = DI * EvsRouteCellM / MoveLength;
						const double MoveY = DJ * EvsRouteCellM / MoveLength;
						// 川の升目：川と 60〜120 度で交わる移動だけを許す。bridgeAt があれば、その点から 24m 以内の升目だけ。
						double Extra = 0.0;
						if (RiverAt.Num() > 0)
						{
							if (RiverBlocksMove(Node.Idx, MoveX, MoveY, Connection) || RiverBlocksMove(NextIdx, MoveX, MoveY, Connection))
							{
								continue;
							}
							Extra = RiverAt[NextIdx] != 0 ? EvsRouteRiverCost : 0.0;
						}
						const double SlopeAverage = 0.5 * (SlopeFrom + SlopeOfCell(NI, NJ));
						const double Ratio = SlopeAverage / EvsRouteSlopeRef;
						const double NewG = Node.G + MoveLength * (1.0 + Ratio * Ratio) + Extra;
						if (Stamp[NextIdx] == Generation && NewG >= GCost[NextIdx])
						{
							continue;
						}
						Stamp[NextIdx] = Generation;
						GCost[NextIdx] = NewG;
						Parent[NextIdx] = Node.Idx;
						HeapPush({ NewG + Heuristic(NI, NJ), NewG, NextIdx });
					}
				}
			}
			return false;
		}

	private:
		void CellRange(const FVector2D& Min, const FVector2D& Max, double Reach, int32& I0, int32& J0, int32& I1, int32& J1) const
		{
			I0 = FMath::Clamp(FMath::FloorToInt32((Min.X - Reach + Half) / EvsRouteCellM), 0, N - 1);
			J0 = FMath::Clamp(FMath::FloorToInt32((Min.Y - Reach + Half) / EvsRouteCellM), 0, N - 1);
			I1 = FMath::Clamp(FMath::FloorToInt32((Max.X + Reach + Half) / EvsRouteCellM), 0, N - 1);
			J1 = FMath::Clamp(FMath::FloorToInt32((Max.Y + Reach + Half) / EvsRouteCellM), 0, N - 1);
		}

		// 通れない升目：世界の端、noRoad の保護範囲、他の町（接続の両端以外）の周り、両端の町の内側、勾配 20% 超。
		bool IsBlockedCell(int32 I, int32 J, int32 TownA, int32 TownB)
		{
			const int32 Cell = J * N + I;
			if (Blocked[Cell] != 0 || NearWorldEdge(Center(I, J)))
			{
				return true;
			}
			const int32 Town = TownAt[Cell] - 1;
			if (Town >= 0 && Town != TownA && Town != TownB)
			{
				return true;
			}
			// 両端の町の円の内側（半径 + 4m まで）は、この接続の門から 12m 以内だけ通れる。街道は必ず門から外へ出る。
			// これが無いと、街道が門から外へ出ずに自分の町の中や縁を通り、自動で並べた建物にかかった（W1 の CHK-05。DEC-158）。
			const FVector2D P = Center(I, J);
			for (const int32 End : { TownA, TownB })
			{
				if (Doc.Towns.IsValidIndex(End) && FVector2D::Distance(P, Doc.Towns[End].Center) < Doc.Towns[End].RadiusM + EvsRouteOwnTownMarginM
					&& FVector2D::Distance(P, GateStart) > EvsRouteGateOpenM && FVector2D::Distance(P, GateEnd) > EvsRouteGateOpenM)
				{
					return true;
				}
			}
			// 門から 48m（町のならしを元の地面へ戻す幅 40m + 升目 1 つ）は、地面の勾配では通れなくしない。
			// 戻す所は作った地面で急になりやすく、町の中を通れなくした後、門から外へ出る道がこの帯でふさがった（DEC-158）。
			// 街道の坂は、縦断（門の前後 30m を 12% 以下で取り付ける。DEC-125）と CHK-07（20m ごとに 15% 以下）が受け持つ。
			if (FVector2D::Distance(P, GateStart) <= EvsRouteGateAttachM || FVector2D::Distance(P, GateEnd) <= EvsRouteGateAttachM)
			{
				return false;
			}
			return SlopeOfCell(I, J) > EvsRouteImpassableSlope;
		}

		// 川の升目を、この向きの移動で通れないか。
		bool RiverBlocksMove(int32 Cell, double MoveX, double MoveY, const FEvsConnectionDef& Connection) const
		{
			if (RiverAt[Cell] == 0)
			{
				return false;
			}
			if (Connection.HasBridgeAt && FVector2D::Distance(Center(Cell % N, Cell / N), Connection.BridgeAt) > EvsRouteBridgeAtM)
			{
				return true;
			}
			return FMath::Abs(MoveX * RiverDirX[Cell] + MoveY * RiverDirY[Cell]) > EvsRouteRiverAngleCos + 1.0e-9;
		}

		static bool NodeBefore(const FEvsRouteNode& A, const FEvsRouteNode& B)
		{
			return A.F < B.F || (A.F == B.F && A.Idx < B.Idx);
		}

		void HeapPush(const FEvsRouteNode& Node)
		{
			int32 Index = Heap.Add(Node);
			while (Index > 0)
			{
				const int32 ParentIndex = (Index - 1) / 2;
				if (!NodeBefore(Heap[Index], Heap[ParentIndex]))
				{
					break;
				}
				Swap(Heap[Index], Heap[ParentIndex]);
				Index = ParentIndex;
			}
		}

		FEvsRouteNode HeapPop()
		{
			const FEvsRouteNode Top = Heap[0];
			const FEvsRouteNode Last = Heap.Pop();
			if (Heap.Num() > 0)
			{
				Heap[0] = Last;
				int32 Index = 0;
				for (;;)
				{
					const int32 Left = Index * 2 + 1;
					const int32 Right = Left + 1;
					int32 Smallest = Index;
					if (Left < Heap.Num() && NodeBefore(Heap[Left], Heap[Smallest]))
					{
						Smallest = Left;
					}
					if (Right < Heap.Num() && NodeBefore(Heap[Right], Heap[Smallest]))
					{
						Smallest = Right;
					}
					if (Smallest == Index)
					{
						break;
					}
					Swap(Heap[Index], Heap[Smallest]);
					Index = Smallest;
				}
			}
			return Top;
		}
	};

	// 仕上げた線が、通れない所（世界の端・他の町・noRoad・通れない勾配）へ入っていないか。
	// 川の升目（橋）の中は、勾配を見ない。
	// To は、点で終わる道（DEC-437）なら nullptr。
	bool EvsRouteLineOk(FEvsRouteGrid& Grid, const FEvsTownDef& From, const FEvsTownDef* To, const TArray<FVector2D>& Line)
	{
		const FEvsWorldDoc& Doc = Grid.Doc;
		for (const FVector2D& P : Line)
		{
			if (Grid.NearWorldEdge(P))
			{
				return false;
			}
			if (!Grid.IsRiverCell(Grid.CellIndexOf(P)) && Grid.SlopeAtPoint(P) > EvsRouteImpassableSlope + 1.0e-6)
			{
				return false;
			}
		}
		// 両端の町の円の内側（半径 + 2m まで）へ、門から 12m より離れて入る線は通れない（DEC-158）。
		for (const FEvsTownDef* End : { &From, To })
		{
			if (!End)
			{
				continue;
			}
			for (const FVector2D& P : Line)
			{
				if (FVector2D::Distance(P, End->Center) < End->RadiusM + 2.0
					&& FVector2D::Distance(P, Grid.GateStart) > EvsRouteGateOpenM && FVector2D::Distance(P, Grid.GateEnd) > EvsRouteGateOpenM)
				{
					return false;
				}
			}
		}
		for (const FEvsTownDef& Town : Doc.Towns)
		{
			if (Town.Id == From.Id || (To && Town.Id == To->Id))
			{
				continue;
			}
			for (int32 I = 1; I < Line.Num(); ++I)
			{
				if (DistanceToSegment(Town.Center, Line[I - 1], Line[I]) < Town.RadiusM + EvsRouteTownMarginM)
				{
					return false;
				}
			}
		}
		for (const FEvsProtectArea& Area : Doc.Protect.Areas)
		{
			if (!Area.NoRoad || Area.Polygon.Num() < 3)
			{
				continue;
			}
			for (int32 I = 0; I < Line.Num(); ++I)
			{
				if (EvsRoutePointInPolygon(Line[I], Area.Polygon))
				{
					return false;
				}
				for (int32 K = 0; I > 0 && K < Area.Polygon.Num(); ++K)
				{
					if (EvsRouteSegmentsCross(Line[I - 1], Line[I], Area.Polygon[K], Area.Polygon[(K + 1) % Area.Polygon.Num()]))
					{
						return false;
					}
				}
			}
		}
		return true;
	}

	struct FEvsRoutePoint
	{
		FVector2D P = FVector2D::ZeroVector;
		bool bFixed = false;		// 動かさない点（門・経由点・橋の前後の点）
		bool bRiver = false;		// 川の升目の点
		bool bStraightNext = false;	// この点から次の点まで直線（橋）
		bool bRemoved = false;
	};

	// 1つの接続の街道を作る。経路が無ければ false（OutFail に記録）。To は、点で終わる道（DEC-437）なら nullptr（End がその点）。
	bool EvsRouteConnection(FEvsRouteGrid& Grid, const FEvsConnectionDef& Connection, const FEvsTownDef& From, const FEvsTownDef* To,
		const FVector2D& Start, const FVector2D& End, FEvsGenStrip& OutStrip, FEvsGenUnrouted& OutFail, bool& bOutFallback)
	{
		bOutFallback = false;
		const FEvsWorldDoc& Doc = Grid.Doc;
		const int32 TownA = static_cast<int32>(&From - Doc.Towns.GetData());
		const int32 TownB = To ? static_cast<int32>(To - Doc.Towns.GetData()) : INDEX_NONE;

		// 門 → 経由点 → 相手の門。
		TArray<int32> Targets;
		Grid.GateStart = Start;
		Grid.GateEnd = End;
		Targets.Add(Grid.CellIndexOf(Start));
		for (const FVector2D& Waypoint : Connection.Waypoints)
		{
			Targets.Add(Grid.CellIndexOf(Waypoint));
		}
		Targets.Add(Grid.CellIndexOf(End));

		TArray<int32> Chain;
		TMap<int32, FVector2D> Joints;	// 鎖の番号 → 経由点の位置
		// 山道（DEC-331）は探索しない：門 → 経由点（折れ点）→ 相手の門を、そのとおりに結ぶ（急な面を折り返して登る道は、升目の探索では見つけられない）。
		for (int32 Leg = 0; !Connection.Trail && Leg + 1 < Targets.Num(); ++Leg)
		{
			TArray<int32> LegCells;
			int32 Closest = Targets[Leg];
			if (!Grid.Search(Targets[Leg], Targets[Leg + 1], Connection, TownA, TownB, LegCells, Closest))
			{
				OutFail = FEvsGenUnrouted();
				OutFail.ConnectionId = Connection.Id;
				OutFail.ClosestM = Grid.Center(Closest % Grid.N, Closest / Grid.N);
				OutFail.Reason = FString::Printf(TEXT("通れる升目をたどって、%s へ着けません"),
					Leg + 2 != Targets.Num() ? *FString::Printf(TEXT("経由点 %d"), Leg + 1)
					: To ? *FString::Printf(TEXT("町「%s」の門"), *To->Name) : TEXT("道の終わりの点"));
				return false;
			}
			for (int32 K = (Leg == 0 ? 0 : 1); K < LegCells.Num(); ++K)
			{
				Chain.Add(LegCells[K]);
			}
			if (Leg + 2 < Targets.Num())
			{
				Joints.Add(Chain.Num() - 1, Connection.Waypoints[Leg]);
			}
		}

		// 升目の列を点の列にする。門の両端は、升目の中心でなく門の位置そのもの。
		TArray<FEvsRoutePoint> Pts;
		if (Connection.Trail)
		{
			FEvsRoutePoint Gate;
			Gate.P = Start;
			Pts.Add(Gate);
			for (const FVector2D& Waypoint : Connection.Waypoints)
			{
				FEvsRoutePoint Joint;
				Joint.P = Waypoint;
				Joint.bFixed = true;
				Pts.Add(Joint);
			}
			Gate.P = End;
			Pts.Add(Gate);
		}
		else if (Chain.Num() < 2)
		{
			Pts.AddDefaulted(2);
			Pts[0].P = Start;
			Pts[1].P = End;
		}
		else
		{
			for (const int32 Cell : Chain)
			{
				FEvsRoutePoint Point;
				Point.P = Grid.Center(Cell % Grid.N, Cell / Grid.N);
				Point.bRiver = Grid.IsRiverCell(Cell);
				Pts.Add(Point);
			}
			for (const TPair<int32, FVector2D>& Joint : Joints)
			{
				if (Joint.Key > 0 && Joint.Key < Pts.Num() - 1)
				{
					Pts[Joint.Key].P = Joint.Value;
					Pts[Joint.Key].bFixed = true;
				}
			}
			Pts[0].P = Start;
			Pts.Last().P = End;
		}
		Pts[0].bFixed = true;
		Pts.Last().bFixed = true;
		// 出発・到着の町の中へ入っている升目の点は、門の位置から外へ出るまで取り除く。
		while (Pts.Num() > 2 && !Pts[1].bFixed && FVector2D::Distance(Pts[1].P, From.Center) < From.RadiusM)
		{
			Pts.RemoveAt(1);
		}
		while (To && Pts.Num() > 2 && !Pts[Pts.Num() - 2].bFixed && FVector2D::Distance(Pts[Pts.Num() - 2].P, To->Center) < To->RadiusM)
		{
			Pts.RemoveAt(Pts.Num() - 2);
		}
		TArray<FVector2D> Raw;
		for (const FEvsRoutePoint& Point : Pts)
		{
			Raw.Add(Point.P);
		}

		// 橋：川の升目が続く区間は、その前後の升目の点を結ぶ直線にする（間引き・曲線化の対象にしない）。
		for (int32 I = 0; I < Pts.Num();)
		{
			if (!Pts[I].bRiver)
			{
				++I;
				continue;
			}
			int32 J = I;
			bool bAnyFixed = false;
			while (J < Pts.Num() && Pts[J].bRiver)
			{
				bAnyFixed |= Pts[J].bFixed;
				++J;
			}
			if (!bAnyFixed && I >= 1 && J < Pts.Num())
			{
				Pts[I - 1].bFixed = true;
				Pts[I - 1].bStraightNext = true;
				Pts[J].bFixed = true;
				for (int32 K = I; K < J; ++K)
				{
					Pts[K].bRemoved = true;
				}
			}
			I = J;
		}
		TArray<FEvsRoutePoint> Work;
		for (const FEvsRoutePoint& Point : Pts)
		{
			if (!Point.bRemoved)
			{
				Work.Add(Point);
			}
		}

		// 動かさない点の間ごとに間引く（許容 6m）。
		TArray<FVector2D> Keys;
		TArray<bool> KeyStraight;	// 鍵の点 k から k+1 までが直線か
		int32 PieceStart = 0;
		for (int32 K = 1; K < Work.Num(); ++K)
		{
			if (!Work[K].bFixed)
			{
				continue;
			}
			if (Keys.Num() == 0)
			{
				Keys.Add(Work[PieceStart].P);
			}
			if (Work[PieceStart].bStraightNext)
			{
				Keys.Add(Work[K].P);
				KeyStraight.Add(true);
			}
			else
			{
				TArray<FVector2D> Piece;
				for (int32 M = PieceStart; M <= K; ++M)
				{
					Piece.Add(Work[M].P);
				}
				TArray<bool> Keep;
				EvsRouteSimplify(Piece, EvsRouteSimplifyM, Keep);
				for (int32 M = 1; M < Piece.Num(); ++M)
				{
					if (Keep[M])
					{
						Keys.Add(Piece[M]);
						KeyStraight.Add(false);
					}
				}
			}
			PieceStart = K;
		}

		// なめらかにして、4m 間隔の点列にする（門・経由点・橋の前後の点は通る）。
		TArray<FVector2D> Line;
		if (Keys.Num() >= 2)
		{
			Line.Add(Keys[0]);
			for (int32 K = 0; K + 1 < Keys.Num(); ++K)
			{
				const FVector2D P0 = K > 0 ? Keys[K - 1] : Keys[0] * 2.0 - Keys[1];
				const FVector2D P3 = K + 2 < Keys.Num() ? Keys[K + 2] : Keys.Last() * 2.0 - Keys[Keys.Num() - 2];
				EvsRouteAppendSegment(Line, P0, Keys[K], Keys[K + 1], P3, KeyStraight[K]);
			}
		}
		// 仕上げた線が通れない所へ入ったら、升目の点を結んだ線に戻す（升目の列は、通れる升目だけを通っている）。
		if (Line.Num() < 2 || !EvsRouteLineOk(Grid, From, To, Line))
		{
			bOutFallback = Raw.Num() >= 2;	// 理由を計画に残し、検査（CHK-07）が注意として出す（DEC-158）
			Line.Reset();
			Line.Add(Raw[0]);
			for (int32 K = 0; K + 1 < Raw.Num(); ++K)
			{
				EvsRouteAppendSegment(Line, Raw[K], Raw[K], Raw[K + 1], Raw[K + 1], true);
			}
		}
		OutStrip = FEvsGenStrip();
		OutStrip.OwnerId = Connection.Id;
		OutStrip.Kind = TEXT("Highway");
		OutStrip.WidthM = Connection.WidthM;
		OutStrip.bTrail = Connection.Trail;
		OutStrip.PointsM = MoveTemp(Line);
		if (OutStrip.PointsM.Num() < 2)
		{
			OutFail = FEvsGenUnrouted();
			OutFail.ConnectionId = Connection.Id;
			OutFail.ClosestM = Start;
			OutFail.Reason = TEXT("門どうしが同じ場所で、線を作れません");
			return false;
		}
		return true;
	}
}

namespace
{
	// 街道の縦断の高さを作る。橋の区間は橋面、門（両端）は町の基準面に固定し、それ以外は 40m の移動平均。
	// 固定した点から 30m 以内は、固定した高さから 12% 以下の勾配に収める（橋の取り付け。門にも同じく掛ける）。
	// 30m より先も、固定した高さから「30m × 12% ＋ 超えた分 × 14%」の範囲に収める（縦断勾配の上限 15% より少し緩く。30m の所で段にしない）。
	void EvsRouteProfile(FEvsGenStrip& Highway, const FEvsGenPlan& Plan, const FEvsWorldDoc& Doc, const FEvsGenTerrain& RoadGround)
	{
		const TArray<FVector2D>& Pts = Highway.PointsM;
		const int32 Count = Pts.Num();
		Highway.ProfileM.Reset();
		if (Count == 0)
		{
			return;
		}
		TArray<double> Along;	// 各点までの道のり
		Along.SetNumUninitialized(Count);
		Along[0] = 0.0;
		for (int32 I = 1; I < Count; ++I)
		{
			Along[I] = Along[I - 1] + FVector2D::Distance(Pts[I - 1], Pts[I]);
		}
		TArray<double> Raw;
		TArray<double> Pin;		// 固定する高さ（固定しない点は NaN の代わりに大きな負の値）
		constexpr double NoPin = -1.0e30;
		Raw.SetNumUninitialized(Count);
		Pin.Init(NoPin, Count);
		for (int32 I = 0; I < Count; ++I)
		{
			Raw[I] = RoadGround.HeightM(Pts[I].X, Pts[I].Y);
			for (const FEvsGenBridge& Bridge : Plan.Bridges)
			{
				if (Bridge.ConnectionId != Highway.OwnerId)
				{
					continue;
				}
				if (EvsWorldGen::IsOnBridge(Bridge, Pts[I]))
				{
					Raw[I] = Bridge.DeckHeightM;
					Pin[I] = Bridge.DeckHeightM;
					break;
				}
			}
		}
		// 門（両端）は町の基準面の高さ。
		const FEvsConnectionDef* Connection = Doc.Roads.Connections.FindByPredicate([&Highway](const FEvsConnectionDef& C) { return C.Id == Highway.OwnerId; });
		auto PadHeight = [&Plan](const FString& TownId, const FVector2D& At, double Fallback)
		{
			const FEvsGenTownPad* Pad = Plan.Pads.FindByPredicate([&TownId](const FEvsGenTownPad& P) { return P.TownId == TownId; });
			return Pad ? Pad->GroundHeightAt(At) : Fallback;
		};
		if (Connection)
		{
			Pin[0] = PadHeight(Connection->FromTown, Pts[0], Raw[0]);
			Pin[Count - 1] = PadHeight(Connection->ToTown, Pts[Count - 1], Raw[Count - 1]);
		}
		// 山道（DEC-331）：地面の凹凸に沿わず、折れ点の地面の高さを道のりで直線につないだ高さを設計の高さにする（凹凸は切土・盛土でならす）。
		// 折れ点に近い点（3m 以内）を錨にし、両端の錨は門の高さ。
		if (Connection && Connection->Trail && Count >= 3)
		{
			TArray<int32> Anchors;
			Anchors.Add(0);
			for (const FVector2D& Waypoint : Connection->Waypoints)
			{
				int32 Best = INDEX_NONE;
				double BestDistance = 3.0;
				for (int32 I = Anchors.Last() + 1; I + 1 < Count; ++I)
				{
					const double Distance = FVector2D::Distance(Pts[I], Waypoint);
					if (Distance < BestDistance)
					{
						BestDistance = Distance;
						Best = I;
					}
				}
				if (Best != INDEX_NONE)
				{
					Anchors.Add(Best);
				}
			}
			Anchors.Add(Count - 1);
			TArray<double> AnchorHeights;
			for (const int32 Anchor : Anchors)
			{
				AnchorHeights.Add(Pin[Anchor] > NoPin ? Pin[Anchor] : RoadGround.HeightM(Pts[Anchor].X, Pts[Anchor].Y));
			}
			for (int32 K = 0; K + 1 < Anchors.Num(); ++K)
			{
				const double Span = Along[Anchors[K + 1]] - Along[Anchors[K]];
				for (int32 I = Anchors[K]; I <= Anchors[K + 1]; ++I)
				{
					Raw[I] = Span > 1.0e-6 ? FMath::Lerp(AnchorHeights[K], AnchorHeights[K + 1], (Along[I] - Along[Anchors[K]]) / Span) : AnchorHeights[K];
				}
			}
		}
		// 40m の移動平均（道のりで ±20m の点の平均）。
		TArray<double> Smooth;
		Smooth.SetNumUninitialized(Count);
		const double HalfWindow = EvsWorldGen::RoadProfileWindowM * 0.5;
		int32 Lo = 0;
		int32 Hi = 0;
		double Sum = 0.0;
		for (int32 I = 0; I < Count; ++I)
		{
			while (Hi < Count && Along[Hi] <= Along[I] + HalfWindow)
			{
				Sum += Raw[Hi];
				++Hi;
			}
			while (Lo < Hi && Along[Lo] < Along[I] - HalfWindow)
			{
				Sum -= Raw[Lo];
				++Lo;
			}
			Smooth[I] = Sum / FMath::Max(1, Hi - Lo);
		}
		// 固定した点と、その前後の取り付け。
		auto Allowance = [](double Distance)
		{
			return Distance <= EvsWorldGen::RoadApproachM
				? EvsWorldGen::RoadApproachSlope * Distance
				: EvsWorldGen::RoadApproachSlope * EvsWorldGen::RoadApproachM + EvsWorldGen::RoadProfileConeSlope * (Distance - EvsWorldGen::RoadApproachM);
		};
		// 門（両端）を先に、橋を後に掛ける。近くで食い違うときは、後に掛けた橋の取り付けを守る。
		TArray<int32> PinOrder;
		for (int32 P : { 0, Count - 1 })
		{
			if (Pin[P] > NoPin) { PinOrder.AddUnique(P); }
		}
		for (int32 P = 1; P + 1 < Count; ++P)
		{
			if (Pin[P] > NoPin) { PinOrder.Add(P); }
		}
		for (const int32 P : PinOrder)
		{
			Smooth[P] = Pin[P];
			for (int32 I = 0; I < Count; ++I)
			{
				if (I == P || Pin[I] > NoPin)
				{
					continue;
				}
				const double Rise = Allowance(FMath::Abs(Along[I] - Along[P]));
				Smooth[I] = FMath::Clamp(Smooth[I], Pin[P] - Rise, Pin[P] + Rise);
			}
		}
		Highway.ProfileM = MoveTemp(Smooth);
	}
}

bool EvsWorldGen::IsOnBridge(const FEvsGenBridge& Bridge, const FVector2D& P)
{
	const FVector2D Seg = Bridge.EndM - Bridge.StartM;
	const double Len2 = Seg.SizeSquared();
	const double T = Len2 > 0.0 ? FVector2D::DotProduct(P - Bridge.StartM, Seg) / Len2 : 0.0;
	return T >= -1.0e-6 && T <= 1.0 + 1.0e-6 && FVector2D::Distance(P, Bridge.StartM + Seg * FMath::Clamp(T, 0.0, 1.0)) <= Bridge.WidthM * 0.5 + 1.0;
}

double FEvsGenTownPad::GroundHeightAt(const FVector2D& P) const
{
	if (TerraceCount < 2 || TerraceHeightsM.Num() != TerraceCount)
	{
		return PlaneHeightAt(P);
	}
	const FVector2D Rel = P - CenterM;
	const double U = FVector2D::DotProduct(Rel, TerraceDir);
	const double V = Rel.X * -TerraceDir.Y + Rel.Y * TerraceDir.X;	// 登る向きに直角な座標
	const double Width = 2.0 * RadiusM / TerraceCount;
	const double FromStart = U + RadiusM;

	// 平らな段の高さ（境目の前後 TerraceWallBlendM の間だけ、隣の段へ移る）。
	double Flat = 0.0;
	{
		const int32 Band = FMath::Clamp(FMath::FloorToInt32(FromStart / Width), 0, TerraceCount - 1);
		Flat = TerraceHeightsM[Band];
		const double Half = 0.5 * EvsWorldGen::TerraceWallBlendM;
		for (int32 J = 1; J < TerraceCount; ++J)
		{
			const double Boundary = J * Width;
			if (FMath::Abs(FromStart - Boundary) < Half)
			{
				Flat = FMath::Lerp(TerraceHeightsM[J - 1], TerraceHeightsM[J], SmoothStep01((FromStart - Boundary + Half) / EvsWorldGen::TerraceWallBlendM));
				break;
			}
		}
	}

	const double AbsV = FMath::Abs(V);
	const double LaneHalf = EvsWorldGen::StairLaneHalfWidthM;
	if (AbsV >= LaneHalf + EvsWorldGen::TerraceWallBlendM)
	{
		return Flat;
	}

	// 階段の道：段の中心の高さを直線でつなぐ坂（外側の中心より先は端の高さのまま）。
	double Lane = TerraceHeightsM[0];
	{
		const double Pos = FromStart / Width - 0.5;	// 段の中心を整数にした位置
		if (Pos >= TerraceCount - 1)
		{
			Lane = TerraceHeightsM[TerraceCount - 1];
		}
		else if (Pos > 0.0)
		{
			const int32 K = FMath::Min(FMath::FloorToInt32(Pos), TerraceCount - 2);
			Lane = FMath::Lerp(TerraceHeightsM[K], TerraceHeightsM[K + 1], Pos - K);
		}
	}
	if (AbsV <= LaneHalf)
	{
		return Lane;
	}
	return FMath::Lerp(Lane, Flat, SmoothStep01((AbsV - LaneHalf) / EvsWorldGen::TerraceWallBlendM));
}

FEvsGenTownPad EvsWorldGen::FitTownPad(const FEvsTerrainSampler& Base, const FEvsTownDef& Town)
{
	FEvsGenTownPad Pad;
	Pad.TownId = Town.Id;
	Pad.CenterM = Town.Center;
	Pad.RadiusM = Town.RadiusM;
	// 半径内の Base を 8m 間隔で標本にとる（中心について対称な格子なので、傾きは軸ごとの最小二乗で求まる）。
	struct FSample { double Dx, Dy, H; };
	TArray<FSample> Samples;
	double SlopeSum = 0.0;
	const double Step = PadSampleStepM;
	const int32 N = FMath::FloorToInt32(Town.RadiusM / Step);
	for (int32 Ix = -N; Ix <= N; ++Ix)
	{
		for (int32 Iy = -N; Iy <= N; ++Iy)
		{
			const double Dx = Ix * Step;
			const double Dy = Iy * Step;
			if (Dx * Dx + Dy * Dy > Town.RadiusM * Town.RadiusM)
			{
				continue;
			}
			const double X = Town.Center.X + Dx;
			const double Y = Town.Center.Y + Dy;
			Samples.Add({ Dx, Dy, Base.BaseHeight(X, Y) });
			const double Gx = (Base.BaseHeight(X + Step, Y) - Base.BaseHeight(X - Step, Y)) / (2.0 * Step);
			const double Gy = (Base.BaseHeight(X, Y + Step) - Base.BaseHeight(X, Y - Step)) / (2.0 * Step);
			SlopeSum += FMath::Sqrt(Gx * Gx + Gy * Gy);
		}
	}
	if (Samples.Num() == 0)
	{
		Pad.HeightM = Base.BaseHeight(Town.Center.X, Town.Center.Y);
		return Pad;
	}
	double SumXX = 0.0, SumYY = 0.0, SumXH = 0.0, SumYH = 0.0;
	TArray<double> Heights;
	for (const FSample& S : Samples)
	{
		SumXX += S.Dx * S.Dx;
		SumYY += S.Dy * S.Dy;
		SumXH += S.Dx * S.H;
		SumYH += S.Dy * S.H;
		Heights.Add(S.H);
	}
	double Bx = SumXX > 0.0 ? SumXH / SumXX : 0.0;
	double By = SumYY > 0.0 ? SumYH / SumYY : 0.0;
	const double Tilt = FMath::Sqrt(Bx * Bx + By * By);
	// 段々の町：切り詰める前の最小二乗の傾きの向きを、登る向きにする。
	FVector2D TerraceDirection(1.0, 0.0);
	if (Tilt > 1.0e-9)
	{
		TerraceDirection = FVector2D(Bx / Tilt, By / Tilt);
	}
	if (Tilt > PadPlaneSlopeMax)
	{
		Bx *= PadPlaneSlopeMax / Tilt;	// 向きを保って 4% に切り詰める
		By *= PadPlaneSlopeMax / Tilt;
	}
	Heights.Sort();
	const int32 Mid = Heights.Num() / 2;
	Pad.HeightM = (Heights.Num() % 2 == 1) ? Heights[Mid] : 0.5 * (Heights[Mid - 1] + Heights[Mid]);	// 標本の中央値
	Pad.SlopeX = Bx;
	Pad.SlopeY = By;
	Pad.MeanSlope = SlopeSum / Samples.Num();
	for (const FSample& S : Samples)
	{
		Pad.MaxCutFillM = FMath::Max(Pad.MaxCutFillM, FMath::Abs(S.H - (Pad.HeightM + Bx * S.Dx + By * S.Dy)));
	}
	if (Town.Terraces >= 2)
	{
		const int32 Count = Town.Terraces;
		const double Width = 2.0 * Town.RadiusM / Count;
		TArray<TArray<double>> BandHeights;
		BandHeights.SetNum(Count);
		for (const FSample& S : Samples)
		{
			const double U = S.Dx * TerraceDirection.X + S.Dy * TerraceDirection.Y;
			const int32 Band = FMath::Clamp(FMath::FloorToInt32((U + Town.RadiusM) / Width), 0, Count - 1);
			BandHeights[Band].Add(S.H);
		}
		TArray<double> Medians;
		TArray<bool> Valid;
		for (TArray<double>& Band : BandHeights)
		{
			if (Band.Num() == 0)
			{
				Medians.Add(0.0);
				Valid.Add(false);
				continue;
			}
			Band.Sort();
			const int32 BandMid = Band.Num() / 2;
			Medians.Add((Band.Num() % 2 == 1) ? Band[BandMid] : 0.5 * (Band[BandMid - 1] + Band[BandMid]));
			Valid.Add(true);
		}
		// 標本の無い段は、前後の標本のある段から直線でうめる（端なら近い方と同じ高さ）。
		for (int32 K = 0; K < Count; ++K)
		{
			if (Valid[K])
			{
				continue;
			}
			int32 Lo = K - 1;
			while (Lo >= 0 && !Valid[Lo])
			{
				--Lo;
			}
			int32 Hi = K + 1;
			while (Hi < Count && !Valid[Hi])
			{
				++Hi;
			}
			if (Lo >= 0 && Hi < Count)
			{
				Medians[K] = FMath::Lerp(Medians[Lo], Medians[Hi], static_cast<double>(K - Lo) / static_cast<double>(Hi - Lo));
			}
			else
			{
				Medians[K] = Lo >= 0 ? Medians[Lo] : Medians[Hi];
			}
		}
		Pad.TerraceCount = Count;
		Pad.TerraceDir = TerraceDirection;
		Pad.TerraceHeightsM = Medians;
		Pad.MaxCutFillM = 0.0;
		for (const FSample& S : Samples)
		{
			const double U = S.Dx * TerraceDirection.X + S.Dy * TerraceDirection.Y;
			const int32 Band = FMath::Clamp(FMath::FloorToInt32((U + Town.RadiusM) / Width), 0, Count - 1);
			Pad.MaxCutFillM = FMath::Max(Pad.MaxCutFillM, FMath::Abs(S.H - Medians[Band]));
		}
		for (int32 K = 0; K + 1 < Count; ++K)
		{
			Pad.MaxTerraceWallM = FMath::Max(Pad.MaxTerraceWallM, FMath::Abs(Medians[K + 1] - Medians[K]));
		}
	}
	return Pad;
}

FEvsGenPlan EvsWorldGen::BuildPlan(const FEvsWorldDoc& Doc)
{
	// 計画は補完した文書から作る（仕様書 M1-03「補完と生成」）。渡された文書は変えず、写しを補完する（DEC-128）。
	FEvsWorldDoc Completed = Doc;
	FEvsGenPlan Plan;
	EvsWorldComplete::CompleteAndPlan(Completed, Plan);
	return Plan;
}

FEvsGenPlan EvsWorldGenInternal::BuildPlanCompleted(const FEvsWorldDoc& Doc, const TMap<FString, FEvsTownLayout>& Layouts)
{
	using namespace EvsWorldGen;	// 定数と関数（FitTownPad など）を、名前空間の外から使う
	FEvsGenPlan Plan;
	const FEvsTerrainSampler BaseTerrain = Doc.MakeTerrainSampler(); // 分類があればその高さ、なければ楕円の山地
	Plan.Passes = BaseTerrain.GetPasses();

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

	// 町を横切る川（riverCrossings）の水面を、町のならしの基準面より 1.0m 低くそろえる（DEC-322）。
	// 町の中でも川を掘るので、水面が町の地面より高いと岸が盛り上がる。下げたあとも上流から下流へ上がらないようにする。
	for (const FEvsTownDef* TownPtr : Towns)
	{
		if (TownPtr->RiverCrossings.Num() == 0)
		{
			continue;
		}
		const FEvsGenTownPad Pad = FitTownPad(BaseTerrain, *TownPtr);
		for (FEvsGenRiver& River : Plan.Rivers)
		{
			if (!TownPtr->RiverCrossings.Contains(River.RiverId))
			{
				continue;
			}
			for (int32 I = 0; I < River.PointsM.Num(); ++I)
			{
				if (FVector2D::Distance(River.PointsM[I], Pad.CenterM) < Pad.RadiusM + PadBlendM)
				{
					River.SurfaceM[I] = FMath::Min(River.SurfaceM[I], Pad.PlaneHeightAt(River.PointsM[I]) - RiverFreeboardM);
				}
				if (I > 0)
				{
					River.SurfaceM[I] = FMath::Min(River.SurfaceM[I], River.SurfaceM[I - 1]);
				}
				const double Ground = BaseTerrain.BaseHeight(River.PointsM[I].X, River.PointsM[I].Y);
				River.MaxCutM = FMath::Max(River.MaxCutM, Ground - (River.SurfaceM[I] - River.DepthM));
			}
		}
	}

	TMap<FString, double> GateAngles;	// 「町ID|接続ID」→ 門の角度（町座標）。街道の起点に使う
	for (const FEvsTownDef* TownPtr : Towns)
	{
		const FEvsTownDef& Town = *TownPtr;

		Plan.Pads.Add(FitTownPad(BaseTerrain, Town));
		Plan.Pads.Last().RiverCrossings = Town.RiverCrossings;

		// 街路と区画（G4）：補完した文書の街路と建物を使う。広場・支道・置けなかった数は、補完で作った町の配置から読む。
		for (const FEvsGateDef& Gate : Town.Gates)
		{
			GateAngles.Add(Town.Id + TEXT("|") + Gate.ConnectionId, Gate.AngleDeg);
		}
		const FEvsTownLayout* Layout = Layouts.Find(Town.Id);
		if (Layout)
		{
			FEvsGenPlaza Plaza;
			Plaza.TownId = Town.Id;
			Plaza.bCircle = Layout->Plaza.bCircle;
			Plaza.CenterM = EvsWorldDocOps::TownToWorld(Town, Layout->Plaza.CenterLocal);
			Plaza.RadiusM = Layout->Plaza.RadiusM;
			Plaza.HalfSizeM = Layout->Plaza.HalfSizeM;
			Plaza.YawDeg = Town.YawDeg;
			Plan.Plazas.Add(Plaza);
		}
		for (const FEvsStreetDef& Street : Town.Streets)
		{
			FEvsGenStrip Strip;
			Strip.OwnerId = Town.Id + TEXT("/") + Street.Id;
			Strip.Kind = TEXT("Street");
			Strip.WidthM = Street.WidthM;
			Strip.PointsM = ToWorld(Town, Street.Points);
			Plan.Streets.Add(MoveTemp(Strip));
		}
		if (Layout)
		{
			for (const FEvsLayoutStreet& Street : Layout->Streets)
			{
				if (Street.Kind != TEXT("access"))
				{
					continue;	// 支道だけは保存しないので、配置から読む
				}
				FEvsGenStrip Strip;
				Strip.OwnerId = Town.Id + TEXT("/") + Street.Key;
				Strip.Kind = TEXT("Street");
				Strip.WidthM = Street.WidthM;
				Strip.PointsM = ToWorld(Town, Street.PointsLocal);
				Plan.Streets.Add(MoveTemp(Strip));
			}
		}
		for (const FEvsBuildingDef& Def : Town.Buildings)
		{
			FEvsGenBuilding Gen;
			Gen.Id = Def.Id;
			Gen.TownId = Town.Id;
			Gen.Type = Def.Type;
			Gen.bAuto = Def.Placement == EEvsPlacement::Auto;
			if (Def.Placement == EEvsPlacement::WorldFixed)
			{
				Gen.WorldPosM = Def.WorldPos;
				Gen.WorldYawDeg = Def.WorldYawDeg;
			}
			else
			{
				Gen.WorldPosM = EvsWorldDocOps::TownToWorld(Town, Def.LocalPos);
				Gen.WorldYawDeg = Town.YawDeg + Def.LocalYawDeg;
			}
			const FVector Size = EvsWorldDocOps::BuildingSizeM(Def.Type);	// （幅, 奥行, 高さ）
			Gen.SizeM = FVector(Size.Y, Size.X, Size.Z);
			Plan.Buildings.Add(Gen);
		}
		if (Layout)
		{
			int32 UnplacedCount = 0;
			for (const TPair<EEvsBuildingType, int32>& Pair : Layout->Unplaced)
			{
				UnplacedCount += Pair.Value;
			}
			if (UnplacedCount > 0)
			{
				Plan.Unplaced.Add(Town.Id, UnplacedCount);
				Plan.SuggestedRadiusM.Add(Town.Id, Layout->SuggestedRadiusM);
			}
			for (const FString& Failed : Layout->AccessFailures)
			{
				Plan.AccessFailures.Add(Failed);
			}
		}
	}

	// 建物の段（G5）：扉の外側の基準点（正面から 1.5m）での町の基準面の高さ。扉から街路までの勾配は町の基準面の傾き（4% 以下）だけになり、
	// 高さの差は建物の裏側の戻しで吸収する（底面の中心の高さにすると、上り側を向いた扉の前が 22% になった。DEC-149）。
	for (FEvsGenBuilding& Building : Plan.Buildings)
	{
		const FEvsGenTownPad* Pad = Plan.Pads.FindByPredicate([&Building](const FEvsGenTownPad& P) { return P.TownId == Building.TownId; });
		if (Pad)
		{
			Building.bHasPad = true;
			const double DoorYaw = FMath::DegreesToRadians(Building.WorldYawDeg);
			const FVector2D DoorOut = Building.WorldPosM + FVector2D(FMath::Cos(DoorYaw), FMath::Sin(DoorYaw)) * (Building.SizeM.X * 0.5 + EvsWorldGen::EntranceOutsideM);
			Building.PadHeightM = Pad->GroundHeightAt(DoorOut);
		}
	}

	// 街道（G6）：門 → 経由点 → 相手の門を、費用格子の A* で探す。接続は ID の順（結果は順序に依存しない）。
	// 経路が無い接続は街道を作らず、Unrouted に記録する。
	TArray<const FEvsConnectionDef*> Connections;
	for (const FEvsConnectionDef& Connection : Doc.Roads.Connections)
	{
		Connections.Add(&Connection);
	}
	Connections.Sort([](const FEvsConnectionDef& A, const FEvsConnectionDef& B) { return A.Id < B.Id; });
	TUniquePtr<FEvsRouteGrid> RouteGrid;	// 接続があるときだけ作る
	for (const FEvsConnectionDef* Connection : Connections)
	{
		const FEvsTownDef* From = Doc.FindTown(Connection->FromTown);
		const FEvsTownDef* To = Connection->HasToPoint ? nullptr : Doc.FindTown(Connection->ToTown);	// 点で終わる道（DEC-437）は町を持たない
		FVector2D EndM;
		if (!From || !EvsWorldDocOps::ConnectionEndM(Doc, *Connection, EndM))
		{
			continue;
		}
		TArray<FVector2D> Middle = Connection->Waypoints;
		const FVector2D FirstTarget = Middle.Num() > 0 ? Middle[0] : EndM;
		const FVector2D LastSource = Middle.Num() > 0 ? Middle.Last() : From->Center;
		// 門（G4）があればその位置から。無ければ（町の配置に無い接続）町の縁の、最初の目標へ向かう点。
		const double* FromGate = GateAngles.Find(From->Id + TEXT("|") + Connection->Id);
		const double* ToGate = To ? GateAngles.Find(To->Id + TEXT("|") + Connection->Id) : nullptr;
		const FVector2D Start = FromGate ? EvsTownLayout::GateWorldPos(*From, *FromGate) : From->Center + (FirstTarget - From->Center).GetSafeNormal() * From->RadiusM;
		const FVector2D End = !To ? EndM : ToGate ? EvsTownLayout::GateWorldPos(*To, *ToGate) : To->Center + (LastSource - To->Center).GetSafeNormal() * To->RadiusM;
		if (!RouteGrid.IsValid())
		{
			RouteGrid = MakeUnique<FEvsRouteGrid>(Doc, BaseTerrain, Plan);
		}
		FEvsGenStrip Strip;
		FEvsGenUnrouted Failure;
		bool bFallback = false;
		if (EvsRouteConnection(*RouteGrid, *Connection, *From, To, Start, End, Strip, Failure, bFallback))
		{
			if (bFallback)
			{
				Plan.RouteFallbacks.Add(Connection->Id);
			}
			Plan.Highways.Add(MoveTemp(Strip));
		}
		else
		{
			Plan.Unrouted.Add(MoveTemp(Failure));
		}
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
					Bridge.RemovableSpanM = Stored ? FMath::Max(0.0, Stored->RemovableSpanM) : 0.0;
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

		// 町を横切る川（riverCrossings）の橋：町の中心にいちばん近い川の中心線の点に、川と直交する橋を 1 本架ける（DEC-314）。
		// 町の街路が南岸と北岸を行き来できるようにする暫定の形で、街路の線形そのものは橋へ寄せない【暫定】。幅は支道と同じ 5m。
		for (const FEvsTownDef* TownPtr : Towns)
		{
			for (const FString& RiverId : TownPtr->RiverCrossings)
			{
				const FEvsGenRiver* River = Plan.Rivers.FindByPredicate([&RiverId](const FEvsGenRiver& R) { return R.RiverId == RiverId; });
				if (!River || River->PointsM.Num() < 2)
				{
					continue;
				}
				int32 Nearest = 0;
				double Best = TNumericLimits<double>::Max();
				for (int32 I = 0; I < River->PointsM.Num(); ++I)
				{
					const double D = FVector2D::Distance(River->PointsM[I], TownPtr->Center);
					if (D < Best)
					{
						Best = D;
						Nearest = I;
					}
				}
				const FVector2D Tangent = (River->PointsM[FMath::Min(Nearest + 1, River->PointsM.Num() - 1)] - River->PointsM[FMath::Max(Nearest - 1, 0)]).GetSafeNormal();
				const FVector2D Dir(-Tangent.Y, Tangent.X);
				const FVector2D Entry = River->PointsM[Nearest] - Dir * (River->WidthM * 0.5);
				const FVector2D Exit = River->PointsM[Nearest] + Dir * (River->WidthM * 0.5);
				FEvsGenBridge Bridge;
				Bridge.Id = TownPtr->Id + TEXT("/") + River->RiverId;
				Bridge.ConnectionId = TownPtr->Id;
				Bridge.RiverId = River->RiverId;
				Bridge.bTownStreet = true;
				if (const FEvsBridgeDef* StoredTown = Doc.Roads.Bridges.FindByPredicate([&Bridge](const FEvsBridgeDef& B) { return B.ConnectionId == Bridge.ConnectionId && B.RiverId == Bridge.RiverId; }))
				{
					Bridge.RemovableSpanM = FMath::Max(0.0, StoredTown->RemovableSpanM);	// 物語の途中で外せる真ん中（DEC-321）
				}
				Bridge.StartM = Entry - Dir * BridgeAbutmentM;
				Bridge.EndM = Exit + Dir * BridgeAbutmentM;
				Bridge.WidthM = SubStreetWidthM;
				Bridge.LengthM = River->WidthM + 2.0 * BridgeAbutmentM;
				double WaterMax = -TNumericLimits<double>::Max();
				const int32 Steps = FMath::Max(1, FMath::CeilToInt32(Bridge.LengthM));
				for (int32 Step = 0; Step <= Steps; ++Step)
				{
					double Surface = 0.0;
					EvsRiverNearest(*River, FMath::Lerp(Bridge.StartM, Bridge.EndM, static_cast<double>(Step) / Steps), Surface);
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

	// 街道の縦断（G6 の線形の仕上げ 3）。高さは川を掘る前の地面（基本地形 → 町のならし。経路探索の費用格子と同じ）から取る。
	{
		const FEvsGenTerrain RoadGround(BaseTerrain, Plan.Pads);
		for (FEvsGenStrip& Highway : Plan.Highways)
		{
			EvsRouteProfile(Highway, Plan, Doc, RoadGround);
		}
	}
	Plan.InputText = EvsWorldGenInternal::DescribeTerrainInputs(Doc);
	for (const FEvsProtectArea& Area : Doc.Protect.Areas)
	{
		if (Area.KeepTerrain && Area.Polygon.Num() >= 3)
		{
			Plan.KeepAreas.Add(Area.Polygon);
		}
	}
	if (Plan.KeepAreas.Num() > 0)
	{
		Plan.InputText += TEXT("G7KEEP|1\n");	// 地形を残す保護範囲を高さに当てる（DEC-162）。前の版の生成物を「古い」と分かるように
	}
	return Plan;
}

FString EvsWorldGenInternal::DescribeTerrainInputs(const FEvsWorldDoc& Doc)
{
	auto Mm = [](double ValueM) { return FMath::RoundToInt64(ValueM * 1000.0); };
	FString Text = FString::Printf(TEXT("W|%lld|%d|%lld|%lld|%d\n"), Doc.World.Seed, Doc.World.SizeM, Mm(Doc.World.GridSpacingM), Mm(Doc.World.PlainBaseHeightM), Doc.World.GeneratorVersion);
	uint64 MaskHash = 0;
	if (Doc.TerrainMaskData.IsValid() && Doc.TerrainMaskData->Classes.Num() > 0)
	{
		MaskHash = CityHash64(reinterpret_cast<const char*>(Doc.TerrainMaskData->Classes.GetData()), Doc.TerrainMaskData->Classes.Num());
		Text += FString::Printf(TEXT("T|%s|%lld|%dx%d|%016llx\n"), *Doc.Terrain.TerrainMask, Mm(Doc.Terrain.SeaLevelM), Doc.TerrainMaskData->Width, Doc.TerrainMaskData->Height, MaskHash);
		if (!Doc.Terrain.NoiseOriginM.IsZero())
		{
			Text += FString::Printf(TEXT("N|%lld|%lld\n"), Mm(Doc.Terrain.NoiseOriginM.X), Mm(Doc.Terrain.NoiseOriginM.Y));	// 使う世界だけ（ほかの世界の計画ハッシュを変えない）
		}
	}
	TArray<const FEvsMountainDef*> Mountains;
	for (const FEvsMountainDef& M : Doc.Sketch.Mountains) { Mountains.Add(&M); }
	Mountains.Sort([](const FEvsMountainDef& A, const FEvsMountainDef& B) { return A.Id < B.Id; });
	for (const FEvsMountainDef* M : Mountains)
	{
		Text += FString::Printf(TEXT("M|%s|%lld,%lld|%lld,%lld|%lld|%lld\n"), *M->Id, Mm(M->Center.X), Mm(M->Center.Y), Mm(M->RadiusM.X), Mm(M->RadiusM.Y), Mm(M->YawDeg), Mm(M->PeakHeightM));
	}
	for (const FEvsPassDef& Pass : Doc.Sketch.Passes)	// 峠（DEC-440）。使う世界だけ
	{
		Text += FString::Printf(TEXT("PASS|%s|%lld"), *Pass.Id, Mm(Pass.WidthM));
		for (const FVector2D& P : Pass.Points)
		{
			Text += FString::Printf(TEXT("|%lld,%lld"), Mm(P.X), Mm(P.Y));
		}
		Text += TEXT("\n");
	}
	TArray<const FEvsForestDef*> Forests;
	for (const FEvsForestDef& F : Doc.Sketch.Forests) { Forests.Add(&F); }
	Forests.Sort([](const FEvsForestDef& A, const FEvsForestDef& B) { return A.Id < B.Id; });
	for (const FEvsForestDef* F : Forests)
	{
		Text += FString::Printf(TEXT("F|%s|%lld,%lld|%lld,%lld|%lld|%lld\n"), *F->Id, Mm(F->Center.X), Mm(F->Center.Y), Mm(F->RadiusM.X), Mm(F->RadiusM.Y), Mm(F->YawDeg), Mm(F->Density));
	}
	TArray<const FEvsProtectArea*> Areas;
	for (const FEvsProtectArea& A : Doc.Protect.Areas) { Areas.Add(&A); }
	Areas.Sort([](const FEvsProtectArea& A, const FEvsProtectArea& B) { return A.Id < B.Id; });
	for (const FEvsProtectArea* A : Areas)
	{
		Text += FString::Printf(TEXT("A|%s|%d%d%d%d"), *A->Id, A->KeepTerrain ? 1 : 0, A->NoRoad ? 1 : 0, A->NoVegetation ? 1 : 0, A->NoBuilding ? 1 : 0);
		for (const FVector2D& P : A->Polygon)
		{
			Text += FString::Printf(TEXT("|%lld,%lld"), Mm(P.X), Mm(P.Y));
		}
		Text += TEXT("\n");
	}
	return Text;
}

FString EvsWorldGen::PlanHash(const FEvsGenPlan& Plan)
{
	FString Text;
	auto Mm = [](double ValueM) { return FMath::RoundToInt64(ValueM * 1000.0); };
	for (const FEvsGenTownPad& Pad : Plan.Pads)
	{
		Text += FString::Printf(TEXT("P|%s|%lld|%lld|%lld|%lld|%lld|%lld\n"), *Pad.TownId, Mm(Pad.CenterM.X), Mm(Pad.CenterM.Y), Mm(Pad.RadiusM), Mm(Pad.HeightM), Mm(Pad.SlopeX * 1000.0), Mm(Pad.SlopeY * 1000.0));
		Text += TerraceHashText(Pad);
	}
	// 川と橋は、ある世界だけ書く（持たない世界の計画ハッシュは、川を足す前と変わらない）。
	for (const FEvsGenRiver& River : Plan.Rivers)
	{
		Text += FString::Printf(TEXT("R|%s|%lld|%lld|%d%s"), *River.RiverId, Mm(River.WidthM), Mm(River.DepthM), River.PointsM.Num(), (River.bDry ? (River.bRefillable ? TEXT("|dry|refill") : TEXT("|dry")) : TEXT("")));	// 干上がった川だけ印を足す（普通の川のハッシュは変えない）
		for (int32 Index = 0; Index < River.PointsM.Num(); ++Index)
		{
			Text += FString::Printf(TEXT("|%lld,%lld,%lld"), Mm(River.PointsM[Index].X), Mm(River.PointsM[Index].Y), Mm(River.SurfaceM[Index]));
		}
		Text += FordHashText(River) + TEXT("\n");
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
			for (const double Height : Strip.ProfileM)
			{
				Text += FString::Printf(TEXT("|h%lld"), Mm(Height));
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
		if (Bridge.RemovableSpanM > 0.0)
		{
			Text += FString::Printf(TEXT("GS|%s|%lld\n"), *Bridge.Id, Mm(Bridge.RemovableSpanM));	// 外せる橋だけ足す（ほかの橋のハッシュは変えない）
		}
	}
	for (const FEvsGenUnrouted& Unrouted : Plan.Unrouted)
	{
		Text += FString::Printf(TEXT("U|%s|%lld,%lld\n"),*Unrouted.ConnectionId, Mm(Unrouted.ClosestM.X), Mm(Unrouted.ClosestM.Y));
	}
	for (const FEvsGenBuilding& Building : Plan.Buildings)
	{
		Text += FString::Printf(TEXT("B|%s|%d|%lld|%lld|%lld\n"), *Building.Id, static_cast<int32>(Building.Type),
			Mm(Building.WorldPosM.X), Mm(Building.WorldPosM.Y), Mm(Building.WorldYawDeg));
	}
	Text += Plan.InputText;	// 高さと植生を決める入力（DEC-151）
	const FTCHARToUTF8 Utf8(*Text);
	return FString::Printf(TEXT("%016llx"), CityHash64(Utf8.Get(), Utf8.Length()));
}

FString EvsWorldGen::PlanHashInRect(const FEvsWorldDoc& Doc, const FEvsGenPlan& Plan, const FBox2D& RectM)
{
	auto Mm = [](double ValueM) { return FMath::RoundToInt64(ValueM * 1000.0); };
	auto Touches = [&RectM](const FBox2D& Box) { return RectM.Intersect(Box); };
	auto BoxOf = [](const TArray<FVector2D>& Points, double Pad)
	{
		FBox2D Box(ForceInit);
		for (const FVector2D& P : Points) { Box += P; }
		return Box.ExpandBy(Pad);
	};
	FString Text = FString::Printf(TEXT("RECT|%lld,%lld|%lld,%lld\n"), Mm(RectM.Min.X), Mm(RectM.Min.Y), Mm(RectM.Max.X), Mm(RectM.Max.Y));
	for (const FEvsGenTownPad& Pad : Plan.Pads)
	{
		if (Touches(FBox2D(Pad.CenterM, Pad.CenterM).ExpandBy(Pad.RadiusM + PadBlendM)))
		{
			Text += FString::Printf(TEXT("P|%s|%lld|%lld|%lld|%lld|%lld|%lld\n"), *Pad.TownId, Mm(Pad.CenterM.X), Mm(Pad.CenterM.Y), Mm(Pad.RadiusM), Mm(Pad.HeightM), Mm(Pad.SlopeX * 1000.0), Mm(Pad.SlopeY * 1000.0));
			Text += TerraceHashText(Pad);
		}
	}
	auto AddStrips = [&](const TArray<FEvsGenStrip>& Strips)
	{
		for (const FEvsGenStrip& Strip : Strips)
		{
			if (Strip.PointsM.Num() == 0 || !Touches(BoxOf(Strip.PointsM, Strip.WidthM)))
			{
				continue;
			}
			Text += FString::Printf(TEXT("S|%s|%s|%lld"), *Strip.OwnerId, *Strip.Kind, Mm(Strip.WidthM));
			for (const FVector2D& Point : Strip.PointsM) { Text += FString::Printf(TEXT("|%lld,%lld"), Mm(Point.X), Mm(Point.Y)); }
			for (const double Height : Strip.ProfileM) { Text += FString::Printf(TEXT("|h%lld"), Mm(Height)); }
			Text += TEXT("\n");
		}
	};
	AddStrips(Plan.Streets);
	AddStrips(Plan.Highways);
	for (const FEvsGenBridge& Bridge : Plan.Bridges)
	{
		if (Touches(BoxOf({ Bridge.StartM, Bridge.EndM }, Bridge.WidthM)))
		{
			Text += FString::Printf(TEXT("G|%s|%lld,%lld|%lld,%lld|%lld|%lld\n"), *Bridge.Id, Mm(Bridge.StartM.X), Mm(Bridge.StartM.Y), Mm(Bridge.EndM.X), Mm(Bridge.EndM.Y), Mm(Bridge.WidthM), Mm(Bridge.DeckHeightM));
			if (Bridge.RemovableSpanM > 0.0)
			{
				Text += FString::Printf(TEXT("GS|%s|%lld\n"), *Bridge.Id, Mm(Bridge.RemovableSpanM));
			}
		}
	}
	for (const FEvsGenRiver& River : Plan.Rivers)
	{
		if (River.PointsM.Num() == 0 || !Touches(BoxOf(River.PointsM, River.WidthM)))
		{
			continue;
		}
		Text += FString::Printf(TEXT("R|%s|%lld|%lld%s"), *River.RiverId, Mm(River.WidthM), Mm(River.DepthM), (River.bDry ? (River.bRefillable ? TEXT("|dry|refill") : TEXT("|dry")) : TEXT("")));
		for (int32 I = 0; I < River.PointsM.Num(); ++I) { Text += FString::Printf(TEXT("|%lld,%lld,%lld"), Mm(River.PointsM[I].X), Mm(River.PointsM[I].Y), Mm(River.SurfaceM[I])); }
		Text += FordHashText(River) + TEXT("\n");
	}
	for (const FEvsPassShape& Pass : Plan.Passes)
	{
		if (Touches(Pass.Box))
		{
			Text += FString::Printf(TEXT("PASS|%s|%lld"), *Pass.Id, Mm(Pass.HalfWidthM));
			for (int32 I = 0; I < Pass.PointsM.Num(); ++I) { Text += FString::Printf(TEXT("|%lld,%lld,%lld"), Mm(Pass.PointsM[I].X), Mm(Pass.PointsM[I].Y), Mm(Pass.ProfileM[I])); }
			Text += TEXT("\n");
		}
	}
	for (const FEvsGenBuilding& Building : Plan.Buildings)
	{
		if (Touches(FBox2D(Building.WorldPosM, Building.WorldPosM).ExpandBy(FMath::Max(Building.SizeM.X, Building.SizeM.Y))))
		{
			Text += FString::Printf(TEXT("B|%s|%d|%lld|%lld|%lld|%lld\n"), *Building.Id, static_cast<int32>(Building.Type), Mm(Building.WorldPosM.X), Mm(Building.WorldPosM.Y), Mm(Building.WorldYawDeg), Mm(Building.PadHeightM));
		}
	}
	for (const FEvsGenPlaza& Plaza : Plan.Plazas)
	{
		if (Touches(FBox2D(Plaza.CenterM, Plaza.CenterM).ExpandBy(Plaza.bCircle ? Plaza.RadiusM : Plaza.HalfSizeM.Size())))
		{
			Text += FString::Printf(TEXT("Z|%s|%lld,%lld\n"), *Plaza.TownId, Mm(Plaza.CenterM.X), Mm(Plaza.CenterM.Y));
		}
	}
	// 範囲の中の最終の地面の高さ（16m おき）。
	{
		const FEvsTerrainSampler Base = Doc.MakeTerrainSampler();
		const FEvsGenTerrain Final(Base, Plan);
		const double Step = 16.0;
		for (double Y = FMath::CeilToDouble(RectM.Min.Y / Step) * Step; Y <= RectM.Max.Y; Y += Step)
		{
			for (double X = FMath::CeilToDouble(RectM.Min.X / Step) * Step; X <= RectM.Max.X; X += Step)
			{
				Text += FString::Printf(TEXT("%lld,"), Mm(Final.HeightM(X, Y)));
			}
		}
	}
	const FTCHARToUTF8 Utf8(*Text);
	return FString::Printf(TEXT("%016llx"), CityHash64(Utf8.Get(), Utf8.Length()));
}

TArray<TArray<FEvsGenTerraceWallPoint>> EvsWorldGen::TerraceWallRuns(const FEvsGenTownPad& Pad, const FEvsGenTerrain& Terrain)
{
	TArray<TArray<FEvsGenTerraceWallPoint>> Runs;
	if (Pad.TerraceCount < 2)
	{
		return Runs;
	}
	const FVector2D Dir = Pad.TerraceDir;
	const FVector2D Side(-Dir.Y, Dir.X);	// v が増える向き（GroundHeightAt と同じ）
	const double Width = 2.0 * Pad.RadiusM / Pad.TerraceCount;
	const double StartV = StairLaneHalfWidthM + TerraceWallBlendM;
	const double EndV = Pad.RadiusM + PadBlendM;
	for (int32 J = 1; J < Pad.TerraceCount; ++J)
	{
		const FVector2D Boundary = Pad.CenterM + Dir * (-Pad.RadiusM + J * Width);
		for (const double Sign : { -1.0, 1.0 })
		{
			TArray<FEvsGenTerraceWallPoint> Run;
			for (double V = StartV; V <= EndV; V += TerraceWallSampleStepM)
			{
				const FVector2D P = Boundary + Side * (Sign * V);
				FEvsGenTerraceWallPoint Point;
				Point.BoundaryM = P;
				Point.LowM = Terrain.HeightM((P - Dir * TerraceWallProbeM).X, (P - Dir * TerraceWallProbeM).Y);
				Point.HighM = Terrain.HeightM((P + Dir * TerraceWallProbeM).X, (P + Dir * TerraceWallProbeM).Y);
				if (Point.HighM - Point.LowM < TerraceWallMinRiseM)
				{
					break;
				}
				Run.Add(Point);
			}
			if (Sign < 0.0)
			{
				Algo::Reverse(Run);	// v が増える向きに揃える
			}
			if (Run.Num() >= 2)
			{
				Runs.Add(MoveTemp(Run));
			}
		}
	}
	return Runs;
}

TMap<FString, FString> EvsWorldGen::ActorInputHashes(const FEvsGenPlan& Plan, const FEvsGenTerrain& Terrain)
{
	auto Mm = [](double ValueM) { return FMath::RoundToInt64(ValueM * 1000.0); };
	auto Finish = [](const FString& Text)
	{
		const FTCHARToUTF8 Utf8(*Text);
		return FString::Printf(TEXT("%016llx"), CityHash64(Utf8.Get(), Utf8.Length()));
	};
	auto Ground = [&Terrain, &Mm](const FVector2D& P) { return FString::Printf(TEXT("|g%lld"), Mm(Terrain.HeightM(P.X, P.Y))); };
	// 帯：計画の値と、反映（BuildStrip）が頂点を置く点（中心線を 4m おきに区切った点の左右）の地面の高さ。
	auto StripText = [&Mm, &Ground](const FEvsGenStrip& Strip)
	{
		FString T = FString::Printf(TEXT("S|%s|%s|%lld"), *Strip.OwnerId, *Strip.Kind, Mm(Strip.WidthM));
		for (const FVector2D& Point : Strip.PointsM)
		{
			T += FString::Printf(TEXT("|%lld,%lld"), Mm(Point.X), Mm(Point.Y));
		}
		for (const double Height : Strip.ProfileM)
		{
			T += FString::Printf(TEXT("|h%lld"), Mm(Height));
		}
		T += TEXT("\nG");
		const double Half = Strip.WidthM * 0.5;
		for (int32 Segment = 1; Segment < Strip.PointsM.Num(); ++Segment)
		{
			const FVector2D A = Strip.PointsM[Segment - 1];
			const FVector2D B = Strip.PointsM[Segment];
			const double Length = FVector2D::Distance(A, B);
			if (Length < 0.01)
			{
				continue;
			}
			const FVector2D Dir = (B - A) / Length;
			const FVector2D Side(-Dir.Y, Dir.X);
			const int32 Steps = FMath::Max(1, FMath::CeilToInt32(Length / 4.0));
			for (int32 Step = 0; Step <= Steps; ++Step)
			{
				const FVector2D P = A + Dir * (Length * Step / Steps);
				T += Ground(P + Side * Half);
				T += Ground(P - Side * Half);
			}
		}
		return T + TEXT("\n");
	};
	auto BridgeText = [&Mm](const FEvsGenBridge& Bridge)
	{
		return FString::Printf(TEXT("G|%s|%s|%lld,%lld|%lld,%lld|%lld|%lld|%lld\n"), *Bridge.Id, *Bridge.RiverId,
			Mm(Bridge.StartM.X), Mm(Bridge.StartM.Y), Mm(Bridge.EndM.X), Mm(Bridge.EndM.Y), Mm(Bridge.WidthM), Mm(Bridge.DeckHeightM), Mm(Bridge.LengthM))
			+ (Bridge.RemovableSpanM > 0.0 ? FString::Printf(TEXT("GS|%lld\n"), Mm(Bridge.RemovableSpanM)) : FString());	// 外せる橋だけ足す（ほかの橋のハッシュは変えない）
	};

	TMap<FString, FString> Result;
	for (const FEvsGenStrip& Strip : Plan.Streets)
	{
		Result.Add(Strip.OwnerId, Finish(StripText(Strip)));
	}
	for (const FEvsGenStrip& Strip : Plan.Highways)
	{
		FString T = StripText(Strip);
		for (const FEvsGenBridge& Bridge : Plan.Bridges)
		{
			if (Bridge.ConnectionId == Strip.OwnerId)
			{
				T += BridgeText(Bridge);	// 街道の帯は、橋の上では橋面の高さに沿う
			}
		}
		Result.Add(Strip.OwnerId, Finish(T));
	}
	for (const FEvsGenRiver& River : Plan.Rivers)
	{
		FString T = FString::Printf(TEXT("R|%lld|%lld|%d%s"), Mm(River.WidthM), Mm(River.DepthM), River.PointsM.Num(), (River.bDry ? (River.bRefillable ? TEXT("|dry|refill") : TEXT("|dry")) : TEXT("")));
		for (int32 Index = 0; Index < River.PointsM.Num(); ++Index)
		{
			T += FString::Printf(TEXT("|%lld,%lld,%lld"), Mm(River.PointsM[Index].X), Mm(River.PointsM[Index].Y), Mm(River.SurfaceM[Index]));
		}
		Result.Add(River.RiverId, Finish(T));	// 水面は川の値だけで決まる（地面の高さは使わない）
		if (River.bRefillable)
		{
			Result.Add(River.RiverId + TEXT("/refill"), Finish(T + TEXT("REFILL\n")));	// 戻る水の水面（DEC-321）
		}
	}
	for (const FEvsGenBridge& Bridge : Plan.Bridges)
	{
		// 橋：両端と橋脚（中央から 20m おき）の下の地面の高さ。
		FString T = BridgeText(Bridge) + TEXT("G");
		const FVector2D Center = (Bridge.StartM + Bridge.EndM) * 0.5;
		const FVector2D Dir = (Bridge.EndM - Bridge.StartM).GetSafeNormal();
		T += Ground(Bridge.StartM);
		T += Ground(Bridge.EndM);
		const double Inner = Bridge.LengthM * 0.5 - EvsWorldGen::BridgeAbutmentM;
		for (double X = 0.0; X < Inner; X += 20.0)
		{
			for (const double Side : { 1.0, -1.0 })
			{
				if (X == 0.0 && Side < 0.0)
				{
					continue;
				}
				T += Ground(Center + Dir * (Side * X));
			}
		}
		Result.Add(Bridge.Id, Finish(T));
		if (Bridge.RemovableSpanM > 0.0)
		{
			Result.Add(Bridge.Id + TEXT("/span"), Finish(T + TEXT("SPAN\n")));	// 外せる真ん中は、橋の形が変われば作り直す（DEC-321）
		}
	}
	for (const FEvsGenPlaza& Plaza : Plan.Plazas)
	{
		// 広場：円は中心から 2m おきの輪（48 点）、四角は 2m おきの格子。
		FString T = FString::Printf(TEXT("Z|%s|%d|%lld,%lld|%lld|%lld,%lld|%lld\nG"), *Plaza.TownId, Plaza.bCircle ? 1 : 0, Mm(Plaza.CenterM.X), Mm(Plaza.CenterM.Y),
			Mm(Plaza.RadiusM), Mm(Plaza.HalfSizeM.X), Mm(Plaza.HalfSizeM.Y), Mm(Plaza.YawDeg));
		const double Yaw = FMath::DegreesToRadians(Plaza.YawDeg);
		const FVector2D U(FMath::Cos(Yaw), FMath::Sin(Yaw));
		const FVector2D V(-U.Y, U.X);
		if (Plaza.bCircle)
		{
			const int32 Rings = FMath::Max(1, FMath::CeilToInt32(Plaza.RadiusM / 2.0));
			T += Ground(Plaza.CenterM);
			for (int32 R = 1; R <= Rings; ++R)
			{
				for (int32 K = 0; K < 48; ++K)
				{
					const double Angle = 2.0 * UE_DOUBLE_PI * K / 48;
					T += Ground(Plaza.CenterM + (U * FMath::Cos(Angle) + V * FMath::Sin(Angle)) * (Plaza.RadiusM * R / Rings));
				}
			}
		}
		else
		{
			const int32 NX = FMath::Max(1, FMath::CeilToInt32(Plaza.HalfSizeM.X));
			const int32 NY = FMath::Max(1, FMath::CeilToInt32(Plaza.HalfSizeM.Y));
			for (int32 Y = 0; Y <= NY; ++Y)
			{
				for (int32 X = 0; X <= NX; ++X)
				{
					const double FX = -Plaza.HalfSizeM.X + 2.0 * Plaza.HalfSizeM.X * X / NX;
					const double FY = -Plaza.HalfSizeM.Y + 2.0 * Plaza.HalfSizeM.Y * Y / NY;
					T += Ground(Plaza.CenterM + U * FX + V * FY);
				}
			}
		}
		Result.Add(Plaza.TownId + TEXT("/plaza"), Finish(T));
	}
	for (const FEvsGenTownPad& Pad : Plan.Pads)
	{
		if (Pad.TerraceCount < 2)
		{
			continue;
		}
		// 段々の町の石垣：断面の寸法は定数（変えたらこの版の印も変える）、位置と高さは標本から。
		FString T = FString::Printf(TEXT("W1|%s|%d"), *Pad.TownId, Pad.TerraceCount);
		for (const TArray<FEvsGenTerraceWallPoint>& Run : TerraceWallRuns(Pad, Terrain))
		{
			T += TEXT("\nR");
			for (const FEvsGenTerraceWallPoint& Point : Run)
			{
				T += FString::Printf(TEXT("|%lld,%lld,%lld,%lld"), Mm(Point.BoundaryM.X), Mm(Point.BoundaryM.Y), Mm(Point.LowM), Mm(Point.HighM));
			}
		}
		T += FString::Printf(TEXT("\nD|%lld,%lld"), Mm(Pad.TerraceDir.X), Mm(Pad.TerraceDir.Y));
		Result.Add(Pad.TownId + TEXT("/terrace"), Finish(T));
	}
	for (const FEvsGenBuilding& Building : Plan.Buildings)
	{
		// 建物：段の上に置く（段が無ければ中心の地面の高さ）。形は種類と寸法で決まる。
		const double BaseZ = Building.bHasPad ? Building.PadHeightM : Terrain.HeightM(Building.WorldPosM.X, Building.WorldPosM.Y);
		FString T = FString::Printf(TEXT("B|%s|%d|%lld,%lld|%lld|%lld,%lld,%lld|%lld"), *Building.Id, static_cast<int32>(Building.Type), Mm(Building.WorldPosM.X), Mm(Building.WorldPosM.Y),
			Mm(Building.WorldYawDeg), Mm(Building.SizeM.X), Mm(Building.SizeM.Y), Mm(Building.SizeM.Z), Mm(BaseZ));
		Result.Add(Building.Id, Finish(T));
	}
	return Result;
}

TMap<FString, FString> EvsWorldGen::PlanHashParts(const FEvsGenPlan& Plan)
{
	auto Mm = [](double ValueM) { return FMath::RoundToInt64(ValueM * 1000.0); };
	TMap<FString, FString> Texts;
	auto StripText = [&Mm](const FEvsGenStrip& Strip)
	{
		FString T = FString::Printf(TEXT("S|%s|%s|%lld"), *Strip.OwnerId, *Strip.Kind, Mm(Strip.WidthM));
		for (const FVector2D& Point : Strip.PointsM)
		{
			T += FString::Printf(TEXT("|%lld,%lld"), Mm(Point.X), Mm(Point.Y));
		}
		for (const double Height : Strip.ProfileM)
		{
			T += FString::Printf(TEXT("|h%lld"), Mm(Height));
		}
		return T + TEXT("\n");
	};
	for (const FEvsGenTownPad& Pad : Plan.Pads)
	{
		Texts.FindOrAdd(TEXT("town:") + Pad.TownId) += FString::Printf(TEXT("P|%lld|%lld|%lld|%lld|%lld|%lld\n"), Mm(Pad.CenterM.X), Mm(Pad.CenterM.Y), Mm(Pad.RadiusM), Mm(Pad.HeightM), Mm(Pad.SlopeX * 1000.0), Mm(Pad.SlopeY * 1000.0)) + TerraceHashText(Pad);
	}
	for (const FEvsGenStrip& Strip : Plan.Streets)
	{
		int32 Slash = INDEX_NONE;
		const FString TownId = Strip.OwnerId.FindChar(TEXT('/'), Slash) ? Strip.OwnerId.Left(Slash) : Strip.OwnerId;
		Texts.FindOrAdd(TEXT("town:") + TownId) += StripText(Strip);
	}
	for (const FEvsGenBuilding& Building : Plan.Buildings)
	{
		Texts.FindOrAdd(TEXT("town:") + Building.TownId) += FString::Printf(TEXT("B|%s|%d|%lld|%lld|%lld\n"), *Building.Id, static_cast<int32>(Building.Type),
			Mm(Building.WorldPosM.X), Mm(Building.WorldPosM.Y), Mm(Building.WorldYawDeg));
	}
	for (const FEvsGenStrip& Strip : Plan.Highways)
	{
		Texts.FindOrAdd(TEXT("highway:") + Strip.OwnerId) += StripText(Strip);
	}
	for (const FEvsGenBridge& Bridge : Plan.Bridges)
	{
		Texts.FindOrAdd(TEXT("highway:") + Bridge.ConnectionId) += FString::Printf(TEXT("G|%s|%s|%lld,%lld|%lld,%lld|%lld|%lld\n"), *Bridge.Id, *Bridge.RiverId,
			Mm(Bridge.StartM.X), Mm(Bridge.StartM.Y), Mm(Bridge.EndM.X), Mm(Bridge.EndM.Y), Mm(Bridge.WidthM), Mm(Bridge.DeckHeightM));
	}
	for (const FEvsGenUnrouted& Unrouted : Plan.Unrouted)
	{
		Texts.FindOrAdd(TEXT("highway:") + Unrouted.ConnectionId) += FString::Printf(TEXT("U|%lld,%lld\n"), Mm(Unrouted.ClosestM.X), Mm(Unrouted.ClosestM.Y));
	}
	for (const FEvsGenRiver& River : Plan.Rivers)
	{
		FString& T = Texts.FindOrAdd(TEXT("river:") + River.RiverId);
		T += FString::Printf(TEXT("R|%lld|%lld|%d%s"), Mm(River.WidthM), Mm(River.DepthM), River.PointsM.Num(), (River.bDry ? (River.bRefillable ? TEXT("|dry|refill") : TEXT("|dry")) : TEXT("")));
		for (int32 Index = 0; Index < River.PointsM.Num(); ++Index)
		{
			T += FString::Printf(TEXT("|%lld,%lld,%lld"), Mm(River.PointsM[Index].X), Mm(River.PointsM[Index].Y), Mm(River.SurfaceM[Index]));
		}
		T += FordHashText(River);
	}
	for (const FEvsPassShape& Pass : Plan.Passes)
	{
		FString& T = Texts.FindOrAdd(TEXT("pass:") + Pass.Id);
		T += FString::Printf(TEXT("PASS|%lld"), Mm(Pass.HalfWidthM));
		for (int32 Index = 0; Index < Pass.PointsM.Num(); ++Index)
		{
			T += FString::Printf(TEXT("|%lld,%lld,%lld"), Mm(Pass.PointsM[Index].X), Mm(Pass.PointsM[Index].Y), Mm(Pass.ProfileM[Index]));
		}
	}
	TMap<FString, FString> Result;
	for (const TPair<FString, FString>& Pair : Texts)
	{
		const FTCHARToUTF8 Utf8(*Pair.Value);
		Result.Add(Pair.Key, FString::Printf(TEXT("%016llx"), CityHash64(Utf8.Get(), Utf8.Length())));
	}
	return Result;
}
