#include "EvsWorldCheck.h"
#include "EvsMapImport.h"
#include "EvsWalkGrid.h"
#include "EvsVegetation.h"
#include "EvsMapImport.h"
#include "EvsCoreLog.h"

// 検査の規則は 04_自動整合と検査.md の「検査の一覧」と、03_生成規則.md の各段の「条件」に従う。
// 計画（FEvsGenPlan）はまだ形だけ（EvsWorldGen.h の冒頭）なので、計画に無いもの
// （広場・建物の段・支道・橋・歩行格子・植生）は検査しない。それは ListNotRun() が理由つきで返す。

namespace EvsWorldCheckImpl
{
	// ---------------- 定数（03_生成規則.md の定数表） ----------------
	constexpr double PadFlatnessMaxM = 0.05;		// 段の中の高さのばらつきの上限（CHK-05）
	constexpr double SiteMeanSlopeMax = 0.15;		// 町の立地：平均勾配の上限
	constexpr double SiteRiverMarginM = 20.0;		// 川との余裕
	constexpr double SiteWaterMarginM = 20.0;		// 町の円に足して、入れない水が無いかを調べる幅（DEC-342・378）
	constexpr double SiteWaterStepM = 10.0;			// そのとき調べる点の間隔
	constexpr double SiteTownGapM = 100.0;			// 町どうしの余裕
	constexpr double SiteBlendM = 40.0;				// 保護範囲との判定に足す幅
	constexpr double SiteWorldMarginM = 100.0;		// 世界の端までの余裕
	constexpr double DoorOutsideM = 1.5;			// 入口の外側の基準点までの距離
	constexpr double AccessNearM = 4.0;				// 支道が要らない距離（街路の縁から）
	constexpr double EntranceSlopeMax = 0.15;		// 扉から街路までの勾配の上限（CHK-06）
	constexpr double AccessWidthMinM = 2.0;			// 入口から街路までに必要な幅
	constexpr double RoadSlopeImpassable = 0.20;	// 通れない勾配
	constexpr double RoadProfileSlopeMax = 0.15;	// 縦断勾配の上限
	constexpr double TrailProfileSlopeMax = 0.22;	// 山道の縦断勾配の上限（急な山の面を折り返しが重ならずに登るため。DEC-331）
	constexpr double RoadOtherTownMarginM = 50.0;	// 他の町の半径に足す幅
	constexpr double RoadWorldEdgeM = 16.0;			// 世界の端から通れない幅
	constexpr double RoadSampleStepM = 4.0;			// 中心線の点の間隔
	constexpr double RoadCellM = 8.0;				// 費用格子の升目
	constexpr double RoadProfileSectionM = 20.0;	// 縦断勾配を見る区間
	constexpr double BridgeLengthMaxM = 60.0;
	constexpr double BridgeAbutmentM = 4.0;			// 橋台（両岸へ 4m ずつ）
	constexpr double BridgeApproachSlopeMax = 0.12;	// 取り付け勾配の上限
	constexpr double BridgeApproachM = 30.0;		// 橋の前後で取り付けを見る長さ
	constexpr double BridgeClearanceMinM = 3.0;		// 橋面と水面の間隔の下限
	constexpr double BridgeAngleMinDeg = 60.0;		// 川との角度の下限（上限は 120 度。折り返して 60〜90 で見る）
	constexpr double RiverSampleStepM = 5.0;
	constexpr double RiverDigMaxM = 30.0;
	constexpr double PassEndProbeM = 12.0;			// 峠の端の先を確かめる長さ
	constexpr double FordOffsetSlackM = 5.0;		// 浅瀬の点が、川の幅の外へ出てよい距離
	constexpr double RiverSurfaceBelowBaseM = 1.0;	// W(s) = min(W(前), Base − 1.0)
	constexpr double Eps = 1e-3;

	// ---------------- 幾何 ----------------
	double Cross(const FVector2D& A, const FVector2D& B)
	{
		return A.X * B.Y - A.Y * B.X;
	}

	double DistPointToSegment(const FVector2D& P, const FVector2D& A, const FVector2D& B)
	{
		const FVector2D AB = B - A;
		const double LengthSq = AB.SizeSquared();
		const double T = LengthSq > 0.0 ? FMath::Clamp(FVector2D::DotProduct(P - A, AB) / LengthSq, 0.0, 1.0) : 0.0;
		return FVector2D::Distance(P, A + AB * T);
	}

	double DistPointToPolyline(const FVector2D& P, const TArray<FVector2D>& Pts)
	{
		if (Pts.Num() == 0)
		{
			return TNumericLimits<double>::Max();
		}
		if (Pts.Num() == 1)
		{
			return FVector2D::Distance(P, Pts[0]);
		}
		double Best = TNumericLimits<double>::Max();
		for (int32 I = 1; I < Pts.Num(); ++I)
		{
			Best = FMath::Min(Best, DistPointToSegment(P, Pts[I - 1], Pts[I]));
		}
		return Best;
	}

	// 折れ線の上で P にいちばん近い点。
	FVector2D ClosestOnPolyline(const FVector2D& P, const TArray<FVector2D>& Pts)
	{
		if (Pts.Num() == 1)
		{
			return Pts[0];
		}
		FVector2D Best = Pts.Num() > 0 ? Pts[0] : P;
		double BestD = TNumericLimits<double>::Max();
		for (int32 I = 1; I < Pts.Num(); ++I)
		{
			const FVector2D AB = Pts[I] - Pts[I - 1];
			const double Len2 = AB.SizeSquared();
			const double T = Len2 > 1e-12 ? FMath::Clamp(FVector2D::DotProduct(P - Pts[I - 1], AB) / Len2, 0.0, 1.0) : 0.0;
			const FVector2D Q = Pts[I - 1] + AB * T;
			const double D = FVector2D::DistSquared(P, Q);
			if (D < BestD)
			{
				BestD = D;
				Best = Q;
			}
		}
		return Best;
	}

	// 2本の線分が内側で交わるか（端点が触れるだけの場合は含めない）。交点は Out へ。
	bool SegmentCrossing(const FVector2D& A, const FVector2D& B, const FVector2D& C, const FVector2D& D, FVector2D* Out = nullptr)
	{
		const double O1 = Cross(B - A, C - A);
		const double O2 = Cross(B - A, D - A);
		const double O3 = Cross(D - C, A - C);
		const double O4 = Cross(D - C, B - C);
		const bool bCross = ((O1 > 0.0 && O2 < 0.0) || (O1 < 0.0 && O2 > 0.0)) && ((O3 > 0.0 && O4 < 0.0) || (O3 < 0.0 && O4 > 0.0));
		if (bCross && Out)
		{
			const double Denominator = Cross(B - A, D - C);
			const double T = Denominator != 0.0 ? Cross(C - A, D - C) / Denominator : 0.0;
			*Out = A + (B - A) * T;
		}
		return bCross;
	}

	bool PointInPolygon(const FVector2D& P, const TArray<FVector2D>& Poly)
	{
		bool bInside = false;
		const int32 N = Poly.Num();
		for (int32 I = 0, J = N - 1; I < N; J = I++)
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

	bool CircleIntersectsPolygon(const FVector2D& Center, double Radius, const TArray<FVector2D>& Poly)
	{
		if (Poly.Num() < 3)
		{
			return false;
		}
		if (PointInPolygon(Center, Poly))
		{
			return true;
		}
		for (int32 I = 0; I < Poly.Num(); ++I)
		{
			if (DistPointToSegment(Center, Poly[I], Poly[(I + 1) % Poly.Num()]) < Radius)
			{
				return true;
			}
		}
		return false;
	}

	bool PolylineIntersectsPolygon(const TArray<FVector2D>& Pts, const TArray<FVector2D>& Poly)
	{
		if (Poly.Num() < 3 || Pts.Num() == 0)
		{
			return false;
		}
		for (const FVector2D& P : Pts)
		{
			if (PointInPolygon(P, Poly))
			{
				return true;
			}
		}
		for (int32 I = 1; I < Pts.Num(); ++I)
		{
			for (int32 K = 0; K < Poly.Num(); ++K)
			{
				if (SegmentCrossing(Pts[I - 1], Pts[I], Poly[K], Poly[(K + 1) % Poly.Num()]))
				{
					return true;
				}
			}
		}
		return false;
	}

	// 建物の底面（向きつきの長方形）。Axis は正面（扉の面）の向き。
	struct FObb
	{
		FVector2D Center = FVector2D::ZeroVector;
		FVector2D Axis = FVector2D(1.0, 0.0);
		FVector2D Perp = FVector2D(0.0, 1.0);
		double HalfU = 0.0;		// Axis 方向の半分（奥行 / 2）
		double HalfV = 0.0;		// Perp 方向の半分（幅 / 2）
	};

	FObb MakeObb(const FEvsGenBuilding& Building)
	{
		const double Rad = FMath::DegreesToRadians(Building.WorldYawDeg);
		FObb Box;
		Box.Center = Building.WorldPosM;
		Box.Axis = FVector2D(FMath::Cos(Rad), FMath::Sin(Rad));
		Box.Perp = FVector2D(-Box.Axis.Y, Box.Axis.X);
		Box.HalfU = Building.SizeM.X * 0.5;	// SizeM は（奥行, 幅, 高さ）
		Box.HalfV = Building.SizeM.Y * 0.5;
		return Box;
	}

	void ObbCorners(const FObb& Box, FVector2D Out[4])
	{
		const FVector2D U = Box.Axis * Box.HalfU;
		const FVector2D V = Box.Perp * Box.HalfV;
		Out[0] = Box.Center + U + V;
		Out[1] = Box.Center + U - V;
		Out[2] = Box.Center - U - V;
		Out[3] = Box.Center - U + V;
	}

	bool PointInObb(const FVector2D& P, const FObb& Box)
	{
		const FVector2D D = P - Box.Center;
		return FMath::Abs(FVector2D::DotProduct(D, Box.Axis)) <= Box.HalfU && FMath::Abs(FVector2D::DotProduct(D, Box.Perp)) <= Box.HalfV;
	}

	double DistPointToObb(const FVector2D& P, const FObb& Box)
	{
		const FVector2D D = P - Box.Center;
		const double DU = FMath::Max(FMath::Abs(FVector2D::DotProduct(D, Box.Axis)) - Box.HalfU, 0.0);
		const double DV = FMath::Max(FMath::Abs(FVector2D::DotProduct(D, Box.Perp)) - Box.HalfV, 0.0);
		return FMath::Sqrt(DU * DU + DV * DV);
	}

	// 線分と長方形の最短距離（交われば 0）。
	double DistSegmentToObb(const FVector2D& A, const FVector2D& B, const FObb& Box)
	{
		if (PointInObb(A, Box) || PointInObb(B, Box))
		{
			return 0.0;
		}
		FVector2D Corners[4];
		ObbCorners(Box, Corners);
		for (int32 I = 0; I < 4; ++I)
		{
			if (SegmentCrossing(A, B, Corners[I], Corners[(I + 1) % 4]))
			{
				return 0.0;
			}
		}
		double Best = FMath::Min(DistPointToObb(A, Box), DistPointToObb(B, Box));
		for (int32 I = 0; I < 4; ++I)
		{
			Best = FMath::Min(Best, DistPointToSegment(Corners[I], A, B));
		}
		return Best;
	}

	double DistPolylineToObb(const TArray<FVector2D>& Pts, const FObb& Box)
	{
		if (Pts.Num() == 0)
		{
			return TNumericLimits<double>::Max();
		}
		if (Pts.Num() == 1)
		{
			return DistPointToObb(Pts[0], Box);
		}
		double Best = TNumericLimits<double>::Max();
		for (int32 I = 1; I < Pts.Num(); ++I)
		{
			Best = FMath::Min(Best, DistSegmentToObb(Pts[I - 1], Pts[I], Box));
		}
		return Best;
	}

	// 2つの長方形の重なり（0.001m より深く食い込むとき）。
	bool ObbOverlap(const FObb& A, const FObb& B)
	{
		FVector2D CornersA[4];
		FVector2D CornersB[4];
		ObbCorners(A, CornersA);
		ObbCorners(B, CornersB);
		const FVector2D Axes[4] = { A.Axis, A.Perp, B.Axis, B.Perp };
		for (const FVector2D& Axis : Axes)
		{
			double MinA = TNumericLimits<double>::Max(), MaxA = TNumericLimits<double>::Lowest();
			double MinB = TNumericLimits<double>::Max(), MaxB = TNumericLimits<double>::Lowest();
			for (int32 I = 0; I < 4; ++I)
			{
				const double PA = FVector2D::DotProduct(CornersA[I], Axis);
				const double PB = FVector2D::DotProduct(CornersB[I], Axis);
				MinA = FMath::Min(MinA, PA);
				MaxA = FMath::Max(MaxA, PA);
				MinB = FMath::Min(MinB, PB);
				MaxB = FMath::Max(MaxB, PB);
			}
			if (MaxA - MinB <= Eps || MaxB - MinA <= Eps)
			{
				return false;
			}
		}
		return true;
	}

	bool ObbIntersectsPolygon(const FObb& Box, const TArray<FVector2D>& Poly)
	{
		if (Poly.Num() < 3)
		{
			return false;
		}
		FVector2D Corners[4];
		ObbCorners(Box, Corners);
		for (const FVector2D& Corner : Corners)
		{
			if (PointInPolygon(Corner, Poly))
			{
				return true;
			}
		}
		for (const FVector2D& Vertex : Poly)
		{
			if (PointInObb(Vertex, Box))
			{
				return true;
			}
		}
		for (int32 I = 0; I < 4; ++I)
		{
			for (int32 K = 0; K < Poly.Num(); ++K)
			{
				if (SegmentCrossing(Corners[I], Corners[(I + 1) % 4], Poly[K], Poly[(K + 1) % Poly.Num()]))
				{
					return true;
				}
			}
		}
		return false;
	}

	// 折れ線を、ほぼ一定の間隔（Step 以下）の点列にする。始点と終点は必ず含む。
	TArray<FVector2D> Resample(const TArray<FVector2D>& Pts, double Step)
	{
		TArray<FVector2D> Out;
		if (Pts.Num() == 0)
		{
			return Out;
		}
		TArray<double> Cumulative;
		Cumulative.Add(0.0);
		for (int32 I = 1; I < Pts.Num(); ++I)
		{
			Cumulative.Add(Cumulative.Last() + FVector2D::Distance(Pts[I - 1], Pts[I]));
		}
		const double Total = Cumulative.Last();
		if (Total <= 0.0)
		{
			Out.Add(Pts[0]);
			return Out;
		}
		const int32 Count = FMath::Max(1, FMath::CeilToInt32(Total / Step));
		int32 Segment = 1;
		for (int32 I = 0; I <= Count; ++I)
		{
			const double Target = Total * static_cast<double>(I) / static_cast<double>(Count);
			while (Segment < Pts.Num() - 1 && Cumulative[Segment] < Target)
			{
				++Segment;
			}
			const double SegLength = Cumulative[Segment] - Cumulative[Segment - 1];
			const double T = SegLength > 0.0 ? FMath::Clamp((Target - Cumulative[Segment - 1]) / SegLength, 0.0, 1.0) : 0.0;
			Out.Add(Pts[Segment - 1] + (Pts[Segment] - Pts[Segment - 1]) * T);
		}
		return Out;
	}

	// 川の中心線：制御点を中心化 Catmull-Rom 曲線で結び、5m 間隔ほどの点列にする（03 の G2 の 1）。
	TArray<FVector2D> SampleRiver(const FEvsRiverDef& River)
	{
		const TArray<FVector2D>& P = River.Points;
		const int32 N = P.Num();
		if (N < 2)
		{
			return P;
		}
		TArray<FVector2D> Out;
		for (int32 I = 0; I + 1 < N; ++I)
		{
			const FVector2D& P0 = P[FMath::Max(I - 1, 0)];
			const FVector2D& P1 = P[I];
			const FVector2D& P2 = P[I + 1];
			const FVector2D& P3 = P[FMath::Min(I + 2, N - 1)];
			const int32 Steps = FMath::Max(1, FMath::CeilToInt32(FVector2D::Distance(P1, P2) / RiverSampleStepM));
			for (int32 K = 0; K < Steps; ++K)
			{
				const double T = static_cast<double>(K) / static_cast<double>(Steps);
				const double T2 = T * T;
				const double T3 = T2 * T;
				Out.Add(((P1 * 2.0) + (P2 - P0) * T + (P0 * 2.0 - P1 * 5.0 + P2 * 4.0 - P3) * T2 + (P1 * 3.0 - P0 - P2 * 3.0 + P3) * T3) * 0.5);
			}
		}
		Out.Add(P[N - 1]);
		return Out;
	}

	// ---------------- 検査の入れ物 ----------------
	struct FContext
	{
		const FEvsWorldDoc& Doc;
		const FEvsGenPlan& Plan;
		FEvsTerrainSampler Base;
		FEvsGenTerrain RoadGround;			// 基本地形 ＋ 町のならし（川を掘る前。街道の勾配の評価に使う。経路探索の費用格子と同じ高さ）
		TArray<TArray<FVector2D>> RiverLines;	// Doc.Sketch.Rivers と同じ並び
		double Half;

		FContext(const FEvsWorldDoc& InDoc, const FEvsGenPlan& InPlan)
			: Doc(InDoc)
			, Plan(InPlan)
			, Base(InDoc.MakeTerrainSampler())
			, RoadGround(Base, InPlan.Pads)
			, Half(InDoc.World.SizeM * 0.5)
		{
			// 川の中心線は、生成の計画（G2）が作ったものを使う（同じ計算を 2 か所に持たない。DEC-122）。
			// 計画に無い川（作れなかった川）だけ、ここで点列にする。
			for (const FEvsRiverDef& River : InDoc.Sketch.Rivers)
			{
				const FEvsGenRiver* Planned = InPlan.Rivers.FindByPredicate([&River](const FEvsGenRiver& R) { return R.RiverId == River.Id; });
				RiverLines.Add(Planned && Planned->PointsM.Num() >= 2 ? Planned->PointsM : SampleRiver(River));
			}
		}
	};

	void AddIssue(TArray<FEvsCheckIssue>& Out, const TCHAR* CheckId, EEvsCheckSeverity Severity, const FString& TargetId, const TArray<FString>& Related, const FString& Message, const FVector2D* Location)
	{
		FEvsCheckIssue Issue;
		Issue.CheckId = CheckId;
		Issue.Severity = Severity;
		Issue.TargetId = TargetId;
		Issue.RelatedIds = Related;
		Issue.Message = Message;
		if (Location)
		{
			Issue.LocationM = *Location;
			Issue.bHasLocation = true;
		}
		Out.Add(Issue);
	}

	bool IsTownStrip(const FEvsGenStrip& Strip, const FString& TownId)
	{
		return Strip.OwnerId.StartsWith(TownId + TEXT("/"));
	}


	FString BuildingLabel(const FContext& Ctx, const FEvsGenBuilding& Building)
	{
		if (Building.bAuto)
		{
			return TEXT("自動で並べた建物");
		}
		const FEvsBuildingDef* Def = Ctx.Doc.FindBuilding(Building.Id);
		return (Def && Def->Placement == EEvsPlacement::WorldFixed) ? TEXT("世界固定の建物") : TEXT("手で置いた建物");
	}

	// ---------------- CHK-D1 多階建てのダンジョンの敷地（DEC-377）----------------
	void CheckDungeonFloors(const FContext& Ctx, TArray<FEvsCheckIssue>& Out)
	{
		if (!Ctx.Doc.Dungeons.Dungeons.ContainsByPredicate([](const FEvsWorldDungeon& D) { return EvsDungeon::FloorCount(D.Layout) > 1; }))
		{
			return;
		}
		const FEvsGenTerrain Final(Ctx.Base, Ctx.Plan);
		for (const FEvsWorldDungeon& Dungeon : Ctx.Doc.Dungeons.Dungeons)
		{
			const FEvsDungeonLayout& L = Dungeon.Layout;
			const TArray<FIntPoint> In = EvsDungeon::FindCells(L, EvsDungeon::Entrance);
			if (EvsDungeon::FloorCount(L) < 2 || In.Num() != 1)
			{
				continue;
			}
			const FVector2D EntranceM = EvsDungeon::CellCenterM(L, In[0]);
			const double Base = Final.HeightM(EntranceM.X, EntranceM.Y);
			double Worst = 0.0;
			FVector2D WorstM = EntranceM;
			for (int32 Y = 0; Y < L.Height; ++Y)
			{
				for (int32 X = 0; X < L.Width; ++X)
				{
					if (!EvsDungeon::IsWalkable(EvsDungeon::CellAt(L, X, Y)))
					{
						continue;
					}
					const FVector2D P = EvsDungeon::CellCenterM(L, FIntPoint(X, Y));
					const double Off = FMath::Abs(Final.HeightM(P.X, P.Y) - Base);
					if (Off > Worst)
					{
						Worst = Off;
						WorstM = P;
					}
				}
			}
			if (Worst > EvsDungeon::FlatToleranceM)
			{
				AddIssue(Out, TEXT("CHK-D1"), EEvsCheckSeverity::Error, Dungeon.Id, {},
					FString::Printf(TEXT("多階建てのダンジョン %s の敷地が平らでない（最大の差 %.2f m、許す差 %.2f m）"), *Dungeon.Name, Worst, EvsDungeon::FlatToleranceM), &WorstM);
			}
		}
	}

	// ---------------- CHK-03 町の立地 ----------------
	void CheckTownSites(const FContext& Ctx, TArray<FEvsCheckIssue>& Out)
	{
		const FEvsWorldDoc& Doc = Ctx.Doc;
		// 水は、町のならし・川・街道まで掛けた最終の地面で見る（ならす前の高さだと、湖の上の広場が陸に見える）。
		const FEvsMaskTerrain* MaskTerrain = Ctx.Base.GetMaskTerrain();
		const FEvsGenTerrain Final(Ctx.Base, Ctx.Plan);
		for (int32 TownIndex = 0; TownIndex < Doc.Towns.Num(); ++TownIndex)
		{
			const FEvsTownDef& Town = Doc.Towns[TownIndex];
			const double R = Town.RadiusM;
			const FVector2D& C = Town.Center;

			// 基準面（G3）は計画が作ったものを読む（同じ計算を 2 か所に持たない）。
			const FEvsGenTownPad* Pad = Ctx.Plan.Pads.FindByPredicate([&Town](const FEvsGenTownPad& P) { return P.TownId == Town.Id; });
			const FEvsGenTownPad Fitted = Pad ? *Pad : EvsWorldGen::FitTownPad(Ctx.Base, Town);
			const bool bTerraced = Fitted.TerraceCount >= 2;	// 段々の町は、平均勾配ではなく段の壁の高さで見る
			if (bTerraced && Fitted.MaxTerraceWallM > EvsWorldGen::TerraceWallMaxM)
			{
				AddIssue(Out, TEXT("CHK-03"), EEvsCheckSeverity::Error, Town.Id, {},
					FString::Printf(TEXT("町「%s」の段の壁が最大 %.1fm で、上限 %.0fm を超えています"), *Town.Name, Fitted.MaxTerraceWallM, EvsWorldGen::TerraceWallMaxM), &C);
			}
			if (!bTerraced && Fitted.MeanSlope > SiteMeanSlopeMax)
			{
				AddIssue(Out, TEXT("CHK-03"), EEvsCheckSeverity::Error, Town.Id, {},
					FString::Printf(TEXT("町「%s」の土地の平均勾配が %.1f%% で、上限 %.0f%% を超えています"), *Town.Name, Fitted.MeanSlope * 100.0, SiteMeanSlopeMax * 100.0), &C);
			}
			const double CutFillLimitM = EvsWorldGen::SiteCutFillLimitM(Fitted.TerraceCount);
			if (Fitted.MaxCutFillM > CutFillLimitM)
			{
				AddIssue(Out, TEXT("CHK-03"), EEvsCheckSeverity::Error, Town.Id, {},
					FString::Printf(TEXT("町「%s」を基準面にならすと、切土・盛土が最大 %.1fm になり、上限 %.0fm を超えています"), *Town.Name, Fitted.MaxCutFillM, CutFillLimitM), &C);
			}

			// 町の地面（ならした面の高さ）は、海・湖の水面より上にある（湖の底は平らで、傾きと高低差の検査を通ってしまうため。DEC-300）。
			if (Fitted.HeightM <= Doc.Terrain.SeaLevelM)
			{
				AddIssue(Out, TEXT("CHK-03"), EEvsCheckSeverity::Error, Town.Id, {},
					FString::Printf(TEXT("町「%s」の地面の高さ %.1fm が、水面 %.1fm より上にありません（水の上の町）"), *Town.Name, Fitted.HeightM, Doc.Terrain.SeaLevelM), &C);
			}

			// 町の円と、そのまわり 20m に、歩いて入れない水（海・湖）が無い（DEC-342）。点ごとではなく、町ごとに 1 件にまとめる。
			if (MaskTerrain)
			{
				const double Range = R + SiteWaterMarginM;
				const int32 Reach = FMath::FloorToInt32(Range / SiteWaterStepM);
				int32 Points = 0;
				int32 Wet = 0;
				FVector2D FirstWet = C;
				for (int32 I = -Reach; I <= Reach; ++I)
				{
					for (int32 J = -Reach; J <= Reach; ++J)
					{
						const FVector2D Offset(I * SiteWaterStepM, J * SiteWaterStepM);
						if (Offset.Size() > Range)
						{
							continue;
						}
						++Points;
						const FVector2D P = C + Offset;
						if (MaskTerrain->IsBlockedWaterAt(P.X, P.Y, Final.HeightM(P.X, P.Y)))
						{
							FirstWet = Wet == 0 ? P : FirstWet;
							++Wet;
						}
					}
				}
				if (Wet > 0)
				{
					AddIssue(Out, TEXT("CHK-03"), EEvsCheckSeverity::Error, Town.Id, {},
						FString::Printf(TEXT("町「%s」の中心から %.0fm の円の中に、入れない水の点が %d 点（全 %d 点中）あります"), *Town.Name, Range, Wet, Points), &FirstWet);
				}
			}

			// 川の中心線から radiusM + widthM/2 + 20 以上離れる。
			for (int32 RiverIndex = 0; RiverIndex < Doc.Sketch.Rivers.Num(); ++RiverIndex)
			{
				const FEvsRiverDef& River = Doc.Sketch.Rivers[RiverIndex];
				if (Town.RiverCrossings.Contains(River.Id))
				{
					// 町を横切ってよい川（DEC-314）。代わりに、自動の建物が川の岸から離れる（EvsWorldGen）。
					// ただし広場にはかからない：施設（店・雇い場など）は広場の中心のまわりに置くので、川床や橋に乗ると近づけなくなる。
					for (const FEvsGenPlaza& Plaza : Ctx.Plan.Plazas)
					{
						if (Plaza.TownId != Town.Id)
						{
							continue;
						}
						const double PlazaR = Plaza.bCircle ? Plaza.RadiusM : Plaza.HalfSizeM.Size();
						const double NeedPlaza = PlazaR + River.WidthM * 0.5 + EvsWorldGen::RiverCrossingKeepoutM;
						const double ToPlaza = DistPointToPolyline(Plaza.CenterM, Ctx.RiverLines[RiverIndex]);
						if (ToPlaza < NeedPlaza)
						{
							AddIssue(Out, TEXT("CHK-03"), EEvsCheckSeverity::Error, Town.Id, { River.Id },
								FString::Printf(TEXT("町「%s」を横切る川「%s」が広場にかかります（広場の中心から川の中心線まで %.0fm、必要 %.0fm 以上）"), *Town.Name, *River.Name, ToPlaza, NeedPlaza), &Plaza.CenterM);
						}
					}
					continue;
				}
				const double Need = R + River.WidthM * 0.5 + SiteRiverMarginM;
				const double Distance = DistPointToPolyline(C, Ctx.RiverLines[RiverIndex]);
				if (Distance < Need)
				{
					AddIssue(Out, TEXT("CHK-03"), EEvsCheckSeverity::Error, Town.Id, { River.Id },
						FString::Printf(TEXT("町「%s」が川「%s」に近すぎます（川の中心線まで %.0fm、必要 %.0fm 以上）"), *Town.Name, *River.Name, Distance, Need), &C);
				}
			}

			// ほかの町とは、中心間の距離が 半径の和 + 100 以上。組ごとに1回だけ出す。
			for (int32 Other = TownIndex + 1; Other < Doc.Towns.Num(); ++Other)
			{
				const FEvsTownDef& OtherTown = Doc.Towns[Other];
				const double Need = R + OtherTown.RadiusM + SiteTownGapM;
				const double Distance = FVector2D::Distance(C, OtherTown.Center);
				if (Distance < Need)
				{
					AddIssue(Out, TEXT("CHK-03"), EEvsCheckSeverity::Error, Town.Id, { OtherTown.Id },
						FString::Printf(TEXT("町「%s」と町「%s」が近すぎます（中心間 %.0fm、必要 %.0fm 以上）"), *Town.Name, *OtherTown.Name, Distance, Need), &C);
				}
			}

			// radiusM + 40 の範囲が keepTerrain の保護範囲と重ならない。
			for (const FEvsProtectArea& Area : Doc.Protect.Areas)
			{
				if (Area.KeepTerrain && CircleIntersectsPolygon(C, R + SiteBlendM, Area.Polygon))
				{
					AddIssue(Out, TEXT("CHK-03"), EEvsCheckSeverity::Error, Town.Id, { Area.Id },
						FString::Printf(TEXT("町「%s」のならす範囲が、地形を残す保護範囲「%s」にかかります"), *Town.Name, *Area.Name), &C);
				}
			}

			// 中心から radiusM + 100 が世界の内側にある。
			const double Margin = R + SiteWorldMarginM;
			if (FMath::Abs(C.X) + Margin > Ctx.Half || FMath::Abs(C.Y) + Margin > Ctx.Half)
			{
				AddIssue(Out, TEXT("CHK-03"), EEvsCheckSeverity::Error, Town.Id, {},
					FString::Printf(TEXT("町「%s」が世界の端に近すぎます（中心から %.0fm 先まで世界の内側に入る必要があります）"), *Town.Name, Margin), &C);
			}
		}
	}

	// ---------------- CHK-04 区画 ----------------
	void CheckLots(const FContext& Ctx, TArray<FEvsCheckIssue>& Out)
	{
		const FEvsWorldDoc& Doc = Ctx.Doc;
		const FEvsGenPlan& Plan = Ctx.Plan;

		// 指定数だけ置けている。
		for (const TPair<FString, int32>& Pair : Plan.Unplaced)
		{
			if (Pair.Value <= 0)
			{
				continue;
			}
			const FEvsTownDef* Town = Doc.FindTown(Pair.Key);
			const FVector2D* Location = Town ? &Town->Center : nullptr;
			AddIssue(Out, TEXT("CHK-04"), EEvsCheckSeverity::Error, Pair.Key, {},
				FString::Printf(TEXT("町「%s」に建物を %d 棟置けません（半径を広げるか、建物の数を減らしてください）"), Town ? *Town->Name : *Pair.Key, Pair.Value), Location);
		}

		TArray<FObb> Boxes;
		for (const FEvsGenBuilding& Building : Plan.Buildings)
		{
			Boxes.Add(MakeObb(Building));
		}

		for (int32 I = 0; I < Plan.Buildings.Num(); ++I)
		{
			const FEvsGenBuilding& Building = Plan.Buildings[I];
			const FEvsTownDef* Town = Doc.FindTown(Building.TownId);
			if (!Town)
			{
				continue;
			}
			const FString Label = BuildingLabel(Ctx, Building);

			// すべて町の半径内（世界固定の建物も、所属する町の半径内）。
			FVector2D Corners[4];
			ObbCorners(Boxes[I], Corners);
			double Farthest = 0.0;
			for (const FVector2D& Corner : Corners)
			{
				Farthest = FMath::Max(Farthest, FVector2D::Distance(Corner, Town->Center));
			}
			if (Farthest > Town->RadiusM + Eps && !EvsWorldDocOps::IsLandmarkBuilding(Building.Type))	// 城は町の外にまたがってよい
			{
				AddIssue(Out, TEXT("CHK-04"), EEvsCheckSeverity::Error, Building.Id, { Town->Id },
					FString::Printf(TEXT("%s %s が町「%s」の半径 %.0fm からはみ出しています（最も遠い角まで %.1fm）"), *Label, *Building.Id, *Town->Name, Town->RadiusM, Farthest), &Building.WorldPosM);
			}

			// 底面どうしが重ならない（同じ町の中で、組ごとに1回）。
			for (int32 J = I + 1; J < Plan.Buildings.Num(); ++J)
			{
				if (Plan.Buildings[J].TownId == Building.TownId && ObbOverlap(Boxes[I], Boxes[J]))
				{
					AddIssue(Out, TEXT("CHK-04"), EEvsCheckSeverity::Error, Building.Id, { Plan.Buildings[J].Id },
						FString::Printf(TEXT("%s %s が建物 %s と重なっています"), *Label, *Building.Id, *Plan.Buildings[J].Id), &Building.WorldPosM);
				}
			}

			// 広場（G4）と重ならない。円の広場は中心から箱までの距離、長方形の広場は箱どうしの重なりで見る。
			for (const FEvsGenPlaza& Plaza : Plan.Plazas)
			{
				if (Plaza.TownId != Town->Id)
				{
					continue;
				}
				bool bHit = false;
				if (Plaza.bCircle)
				{
					bHit = DistPointToObb(Plaza.CenterM, Boxes[I]) < Plaza.RadiusM - Eps;
				}
				else
				{
					FObb PlazaBox;
					PlazaBox.Center = Plaza.CenterM;
					const double Yaw = FMath::DegreesToRadians(Plaza.YawDeg);
					PlazaBox.Axis = FVector2D(FMath::Cos(Yaw), FMath::Sin(Yaw));
					PlazaBox.Perp = FVector2D(-PlazaBox.Axis.Y, PlazaBox.Axis.X);
					PlazaBox.HalfU = Plaza.HalfSizeM.X - Eps;
					PlazaBox.HalfV = Plaza.HalfSizeM.Y - Eps;
					bHit = ObbOverlap(PlazaBox, Boxes[I]);
				}
				if (bHit)
				{
					AddIssue(Out, TEXT("CHK-04"), EEvsCheckSeverity::Error, Building.Id, { Town->Id },
						FString::Printf(TEXT("%s %s が町の広場にかかっています"), *Label, *Building.Id), &Building.WorldPosM);
				}
			}

			// 街路と重ならない。
			for (const FEvsGenStrip& Street : Plan.Streets)
			{
				if (IsTownStrip(Street, Town->Id) && DistPolylineToObb(Street.PointsM, Boxes[I]) < Street.WidthM * 0.5 - Eps)
				{
					AddIssue(Out, TEXT("CHK-04"), EEvsCheckSeverity::Error, Building.Id, { Street.OwnerId },
						FString::Printf(TEXT("%s %s が街路 %s にかかっています"), *Label, *Building.Id, *Street.OwnerId), &Building.WorldPosM);
				}
			}

			// noBuilding の保護範囲と重ならない（03 の G4「区画の置き方」3）。
			for (const FEvsProtectArea& Area : Doc.Protect.Areas)
			{
				if (Area.NoBuilding && ObbIntersectsPolygon(Boxes[I], Area.Polygon))
				{
					AddIssue(Out, TEXT("CHK-04"), EEvsCheckSeverity::Error, Building.Id, { Area.Id },
						FString::Printf(TEXT("%s %s が、建物を置けない保護範囲「%s」にかかっています"), *Label, *Building.Id, *Area.Name), &Building.WorldPosM);
				}
			}
		}
	}

	// ---------------- CHK-05 建物の接地（底面の重なりの部分だけ） ----------------
	void CheckFootprints(const FContext& Ctx, TArray<FEvsCheckIssue>& Out)
	{
		const FEvsWorldDoc& Doc = Ctx.Doc;
		for (const FEvsGenBuilding& Building : Ctx.Plan.Buildings)
		{
			const FObb Box = MakeObb(Building);
			const FString Label = BuildingLabel(Ctx, Building);

			for (int32 RiverIndex = 0; RiverIndex < Doc.Sketch.Rivers.Num(); ++RiverIndex)
			{
				const FEvsRiverDef& River = Doc.Sketch.Rivers[RiverIndex];
				if (DistPolylineToObb(Ctx.RiverLines[RiverIndex], Box) < River.WidthM * 0.5)
				{
					AddIssue(Out, TEXT("CHK-05"), EEvsCheckSeverity::Error, Building.Id, { River.Id },
						FString::Printf(TEXT("%s %s の底面が川「%s」にかかっています"), *Label, *Building.Id, *River.Name), &Building.WorldPosM);
				}
			}
			for (const FEvsGenStrip& Highway : Ctx.Plan.Highways)
			{
				if (DistPolylineToObb(Highway.PointsM, Box) < Highway.WidthM * 0.5 - Eps)
				{
					AddIssue(Out, TEXT("CHK-05"), EEvsCheckSeverity::Error, Building.Id, { Highway.OwnerId },
						FString::Printf(TEXT("%s %s の底面が街道 %s にかかっています"), *Label, *Building.Id, *Highway.OwnerId), &Building.WorldPosM);
				}
			}
			for (const FEvsProtectArea& Area : Doc.Protect.Areas)
			{
				if (Area.KeepTerrain && ObbIntersectsPolygon(Box, Area.Polygon))
				{
					AddIssue(Out, TEXT("CHK-05"), EEvsCheckSeverity::Error, Building.Id, { Area.Id },
						FString::Printf(TEXT("%s %s の底面が、地形を残す保護範囲「%s」にかかっています"), *Label, *Building.Id, *Area.Name), &Building.WorldPosM);
				}
			}
		}
	}

	// ---------------- CHK-06 入口の接続（距離・幅・ふさがれていないか、だけ） ----------------
	void CheckEntrances(const FContext& Ctx, TArray<FEvsCheckIssue>& Out)
	{
		const FEvsGenPlan& Plan = Ctx.Plan;
		TArray<FObb> Boxes;
		for (const FEvsGenBuilding& Building : Plan.Buildings)
		{
			Boxes.Add(MakeObb(Building));
		}

		for (int32 I = 0; I < Plan.Buildings.Num(); ++I)
		{
			const FEvsGenBuilding& Building = Plan.Buildings[I];
			const FObb& Box = Boxes[I];
			const FString Label = BuildingLabel(Ctx, Building);
			const FVector2D DoorOutside = Box.Center + Box.Axis * (Box.HalfU + DoorOutsideM);	// 扉の外側の基準点

			// 扉の外側が、ほかの建物でふさがれていない。
			bool bBlocked = false;
			for (int32 J = 0; J < Plan.Buildings.Num() && !bBlocked; ++J)
			{
				if (J != I && PointInObb(DoorOutside, Boxes[J]))
				{
					bBlocked = true;
					AddIssue(Out, TEXT("CHK-06"), EEvsCheckSeverity::Error, Building.Id, { Plan.Buildings[J].Id },
						FString::Printf(TEXT("%s %s の入口の前が建物 %s でふさがれています"), *Label, *Building.Id, *Plan.Buildings[J].Id), &DoorOutside);
				}
			}
			if (bBlocked)
			{
				continue;
			}

			// 入口の外側から、同じ町の街路の縁までの距離。
			const FEvsGenStrip* Nearest = nullptr;
			double NearestEdge = TNumericLimits<double>::Max();
			for (const FEvsGenStrip& Street : Plan.Streets)
			{
				if (!IsTownStrip(Street, Building.TownId))
				{
					continue;
				}
				const double Edge = DistPointToPolyline(DoorOutside, Street.PointsM) - Street.WidthM * 0.5;
				if (Edge < NearestEdge)
				{
					NearestEdge = Edge;
					Nearest = &Street;
				}
			}
			// 広場（G4）の縁も、入口がつながる先として数える。
			double PlazaEdge = TNumericLimits<double>::Max();
			for (const FEvsGenPlaza& Plaza : Plan.Plazas)
			{
				if (Plaza.TownId != Building.TownId)
				{
					continue;
				}
				if (Plaza.bCircle)
				{
					PlazaEdge = FMath::Min(PlazaEdge, FVector2D::Distance(DoorOutside, Plaza.CenterM) - Plaza.RadiusM);
				}
				else
				{
					const double Yaw = FMath::DegreesToRadians(Plaza.YawDeg);
					const FVector2D U(FMath::Cos(Yaw), FMath::Sin(Yaw));
					const FVector2D V(-U.Y, U.X);
					const FVector2D D = DoorOutside - Plaza.CenterM;
					const double Ox = FMath::Max(0.0, FMath::Abs(FVector2D::DotProduct(D, U)) - Plaza.HalfSizeM.X);
					const double Oy = FMath::Max(0.0, FMath::Abs(FVector2D::DotProduct(D, V)) - Plaza.HalfSizeM.Y);
					PlazaEdge = FMath::Min(PlazaEdge, FMath::Sqrt(Ox * Ox + Oy * Oy));
				}
			}
			if (PlazaEdge <= AccessNearM && PlazaEdge <= NearestEdge)
			{
				continue;	// 広場に面している
			}
			const bool bAlreadyError = Out.ContainsByPredicate([&Building](const FEvsCheckIssue& I) { return I.Severity == EEvsCheckSeverity::Error && I.TargetId == Building.Id; });
			if (bAlreadyError)
			{
				continue;	// 町の外の建物など、前の検査がもう誤りにした建物は重ねて出さない
			}
			if (Ctx.Plan.AccessFailures.Contains(Building.Id))
			{
				AddIssue(Out, TEXT("CHK-06"), EEvsCheckSeverity::Error, Building.Id, { Building.TownId },
					FString::Printf(TEXT("%s %s の入口から街路へ、支道を作れません（ほかの建物にふさがれているか、道が見つからない）"), *Label, *Building.Id), &DoorOutside);
				continue;
			}
			if (!Nearest)
			{
				AddIssue(Out, TEXT("CHK-06"), EEvsCheckSeverity::Warning, Building.Id, { Building.TownId },
					FString::Printf(TEXT("%s %s：町に街路が無く、入口のつながりを確かめられません"), *Label, *Building.Id), &DoorOutside);
				continue;
			}
			if (Nearest->WidthM < AccessWidthMinM)
			{
				AddIssue(Out, TEXT("CHK-06"), EEvsCheckSeverity::Error, Building.Id, { Nearest->OwnerId },
					FString::Printf(TEXT("%s %s の入口につながる街路 %s の幅が %.1fm で、%.0fm 未満です"), *Label, *Building.Id, *Nearest->OwnerId, Nearest->WidthM, AccessWidthMinM), &DoorOutside);
			}
			else if (NearestEdge > AccessNearM)
			{
				// 4m を超える所は、生成が支道（03 の G4「区画の置き方」7）を作ってつなぐ。それでも離れていれば誤り。
				AddIssue(Out, TEXT("CHK-06"), EEvsCheckSeverity::Error, Building.Id, { Nearest->OwnerId },
					FString::Printf(TEXT("%s %s の入口が、街路・支道・広場のどれの縁からも %.1fm 離れています（上限 %.0fm）"), *Label, *Building.Id, FMath::Min(NearestEdge, PlazaEdge), AccessNearM), &DoorOutside);
			}
		}
	}

	// ---------------- CHK-07 街道 ----------------
	void CheckHighways(const FContext& Ctx, TArray<FEvsCheckIssue>& Out)
	{
		const FEvsWorldDoc& Doc = Ctx.Doc;
		const FEvsGenPlan& Plan = Ctx.Plan;

		// すべての接続に経路がある。
		for (const FEvsConnectionDef& Connection : Doc.Roads.Connections)
		{
			const FEvsTownDef* From = Doc.FindTown(Connection.FromTown);
			const FEvsTownDef* To = Connection.HasToPoint ? nullptr : Doc.FindTown(Connection.ToTown);
			if (!From || (!To && !Connection.HasToPoint))
			{
				continue;	// 参照切れは CHK-01（EvsWorldDocOps::Validate）の担当
			}
			// 終わりの呼び名：町の名前か、点で終わる道（DEC-465）の座標。
			const FString EndName = To ? FString::Printf(TEXT("町「%s」"), *To->Name) : FString::Printf(TEXT("点 (%.0f, %.0f)"), Connection.ToPoint.X, Connection.ToPoint.Y);
			TArray<FString> EndIds = { From->Id };
			if (To) { EndIds.Add(To->Id); }
			const bool bFound = Plan.Highways.ContainsByPredicate([&Connection](const FEvsGenStrip& Strip) { return Strip.OwnerId == Connection.Id; });
			if (!bFound)
			{
				// 経路探索が見つけられなかった接続（計画の「作れなかった接続」）は、その理由と、探索が最も近づいた点を示す。
				const FEvsGenUnrouted* Failure = Plan.Unrouted.FindByPredicate([&Connection](const FEvsGenUnrouted& U) { return U.ConnectionId == Connection.Id; });
				if (Failure)
				{
					AddIssue(Out, TEXT("CHK-07"), EEvsCheckSeverity::Error, Connection.Id, EndIds,
						FString::Printf(TEXT("街道 %s（町「%s」と%s）の経路がありません。%s（探索が最も近づいた点を示します）"), *Connection.Id, *From->Name, *EndName, *Failure->Reason), &Failure->ClosestM);
				}
				else
				{
					AddIssue(Out, TEXT("CHK-07"), EEvsCheckSeverity::Error, Connection.Id, EndIds,
						FString::Printf(TEXT("街道 %s（町「%s」と%s）の経路が計画にありません"), *Connection.Id, *From->Name, *EndName), &From->Center);
				}
			}
		}

		// なめらかな線にできず、8m 升目の折れ線を使った街道（通れる升目だけを通るので誤りではない）。DEC-158。
		for (const FString& ConnectionId : Plan.RouteFallbacks)
		{
			const FEvsGenStrip* Strip = Plan.Highways.FindByPredicate([&ConnectionId](const FEvsGenStrip& S) { return S.OwnerId == ConnectionId; });
			AddIssue(Out, TEXT("CHK-07"), EEvsCheckSeverity::Warning, ConnectionId, {},
				FString::Printf(TEXT("街道 %s は、なめらかにすると通れない所（急な坂・川・保護範囲・ほかの町）へ入るので、8m 升目の折れ線を使っています"), *ConnectionId),
				Strip && Strip->PointsM.Num() > 0 ? &Strip->PointsM[Strip->PointsM.Num() / 2] : nullptr);
		}

		for (const FEvsGenStrip& Strip : Plan.Highways)
		{
			if (Strip.PointsM.Num() < 2)
			{
				continue;
			}
			const FEvsConnectionDef* Connection = Doc.Roads.Connections.FindByPredicate([&Strip](const FEvsConnectionDef& C) { return C.Id == Strip.OwnerId; });

			// 通れない升目：他の町（接続の両端以外）の radiusM + 50 の内側。接続が文書に無い街道は両端が分からないので見ない。
			if (Connection)
			{
				for (const FEvsTownDef& Town : Doc.Towns)
				{
					if (Town.Id == Connection->FromTown || Town.Id == Connection->ToTown)
					{
						continue;
					}
					const double Need = Town.RadiusM + RoadOtherTownMarginM;
					const double Distance = DistPointToPolyline(Town.Center, Strip.PointsM);
					if (Distance < Need)
					{
						AddIssue(Out, TEXT("CHK-07"), EEvsCheckSeverity::Error, Strip.OwnerId, { Town.Id },
							FString::Printf(TEXT("街道 %s が町「%s」に近すぎます（町の中心まで %.0fm、必要 %.0fm 以上）"), *Strip.OwnerId, *Town.Name, Distance, Need), &Town.Center);
					}
				}
			}

			// 通れない升目：noRoad の保護範囲。
			for (const FEvsProtectArea& Area : Doc.Protect.Areas)
			{
				if (Area.NoRoad && PolylineIntersectsPolygon(Strip.PointsM, Area.Polygon))
				{
					AddIssue(Out, TEXT("CHK-07"), EEvsCheckSeverity::Error, Strip.OwnerId, { Area.Id },
						FString::Printf(TEXT("街道 %s が、道を通せない保護範囲「%s」を通ります"), *Strip.OwnerId, *Area.Name), &Strip.PointsM[0]);
				}
			}

			// 通れない升目：世界の端から 16m 以内。
			for (const FVector2D& P : Resample(Strip.PointsM, RoadSampleStepM))
			{
				if (FMath::Abs(P.X) > Ctx.Half - RoadWorldEdgeM || FMath::Abs(P.Y) > Ctx.Half - RoadWorldEdgeM)
				{
					AddIssue(Out, TEXT("CHK-07"), EEvsCheckSeverity::Error, Strip.OwnerId, {},
						FString::Printf(TEXT("街道 %s が世界の端から %.0fm 以内を通ります"), *Strip.OwnerId, RoadWorldEdgeM), &P);
					break;
				}
			}

			// 高さ：基本地形と町のならし（RoadGround）で、勾配を見る。川を掘る前の高さを使うのは、経路探索の費用格子と同じにするため
			// （川の掘り込みの斜面の上は橋と取り付けの道が通り、地面の斜面を登らない）。
			// 橋の区間は、橋が道を載せるので地面の勾配を見ない（仕様書 04 の CHK-07「川の升目は橋としてだけ通れる」）。
			const TArray<FVector2D> Samples = Resample(Strip.PointsM, RoadSampleStepM);
			const int32 Count = Samples.Num();
			auto OnBridge = [&Ctx, &Strip](const FVector2D& P)
			{
				for (const FEvsGenBridge& Bridge : Ctx.Plan.Bridges)
				{
					if (Bridge.ConnectionId != Strip.OwnerId)
					{
						continue;
					}
					const FVector2D Seg = Bridge.EndM - Bridge.StartM;
					const double Len2 = Seg.SizeSquared();
					const double T = Len2 > 0.0 ? FMath::Clamp(FVector2D::DotProduct(P - Bridge.StartM, Seg) / Len2, 0.0, 1.0) : 0.0;
					if (FVector2D::Distance(P, Bridge.StartM + Seg * T) <= Bridge.WidthM * 0.5 + 1.0)
					{
						return true;
					}
				}
				return false;
			};
			TArray<double> Heights;
			TArray<bool> Bridged;
			for (const FVector2D& P : Samples)
			{
				Heights.Add(Ctx.RoadGround.HeightM(P.X, P.Y));
				Bridged.Add(OnBridge(P));
			}
			// 橋の区間の高さは、両端（橋の外）の高さの間をまっすぐつなぐ。
			for (int32 I = 0; I < Count; )
			{
				if (!Bridged[I])
				{
					++I;
					continue;
				}
				int32 J = I;
				while (J < Count && Bridged[J])
				{
					++J;
				}
				const double H0 = I > 0 ? Heights[I - 1] : (J < Count ? Heights[J] : Heights[I]);
				const double H1 = J < Count ? Heights[J] : H0;
				for (int32 K = I; K < J; ++K)
				{
					const double T = static_cast<double>(K - I + 1) / static_cast<double>(J - I + 1);
					Heights[K] = FMath::Lerp(H0, H1, T);
				}
				I = J;
			}
			// 経路探索（G6）は通れない勾配を避けるので、勾配の指摘は誤りで出す。
			const EEvsCheckSeverity SlopeSeverity = EEvsCheckSeverity::Error;
			const TCHAR* SlopeNote = TEXT("");

			// 通れない升目：勾配 20% 超（8m の升目ごとに、前後 1 升目の高さの差から）。
			int32 SteepCount = 0;
			double SteepWorst = 0.0;
			FVector2D SteepAt = FVector2D::ZeroVector;
			// 升目は経路探索の費用格子と同じ（世界の西南の角から 8m ごと）。勾配は升目の中心で、前後 1 升目の高さの差から求める。
			TSet<int64> SeenCells;
			for (int32 I = 0; I < Count; ++I)
			{
				if (Bridged[I] || (Connection && Connection->Trail))
				{
					continue;	// 山道は、通れない升目を升目ごとの勾配では見ない（移動の向きの勾配で探索し、縦断で見る。DEC-331）
				}
				// 門の前後 48m は、経路探索も勾配で止めない（縦断の取り付けが受け持つ。DEC-158）。
				if (Strip.PointsM.Num() > 0 && (FVector2D::Distance(Samples[I], Strip.PointsM[0]) <= EvsWorldGen::RouteGateAttachM || FVector2D::Distance(Samples[I], Strip.PointsM.Last()) <= EvsWorldGen::RouteGateAttachM))
				{
					continue;
				}
				const int32 CellI = FMath::FloorToInt32((Samples[I].X + Ctx.Half) / RoadCellM);
				const int32 CellJ = FMath::FloorToInt32((Samples[I].Y + Ctx.Half) / RoadCellM);
				bool bSeen = false;
				SeenCells.Add((static_cast<int64>(CellI) << 32) ^ static_cast<uint32>(CellJ), &bSeen);
				if (bSeen)
				{
					continue;
				}
				const FVector2D P(-Ctx.Half + (CellI + 0.5) * RoadCellM, -Ctx.Half + (CellJ + 0.5) * RoadCellM);
				const double Gx = (Ctx.RoadGround.HeightM(P.X + RoadCellM, P.Y) - Ctx.RoadGround.HeightM(P.X - RoadCellM, P.Y)) / (2.0 * RoadCellM);
				const double Gy = (Ctx.RoadGround.HeightM(P.X, P.Y + RoadCellM) - Ctx.RoadGround.HeightM(P.X, P.Y - RoadCellM)) / (2.0 * RoadCellM);
				const double Slope = FMath::Sqrt(Gx * Gx + Gy * Gy);
				if (Slope > RoadSlopeImpassable)
				{
					++SteepCount;
					if (Slope > SteepWorst)
					{
						SteepWorst = Slope;
						SteepAt = P;
					}
				}
			}
			if (SteepCount > 0)
			{
				AddIssue(Out, TEXT("CHK-07"), SlopeSeverity, Strip.OwnerId, {},
					FString::Printf(TEXT("街道 %s が、勾配 %.0f%% を超える通れない升目を %d か所通ります（最大 %.0f%%）%s"), *Strip.OwnerId, RoadSlopeImpassable * 100.0, SteepCount, SteepWorst * 100.0, SlopeNote), &SteepAt);
			}

			// 縦断勾配：計画の縦断の高さ（G6。40m の移動平均、門と橋は固定、前後 30m を 12% 以下で取り付け）で、20m 区間の勾配が 15% 以下。
			if (Strip.ProfileM.Num() == Strip.PointsM.Num() && Strip.PointsM.Num() >= 2)
			{
				const int32 N = Strip.PointsM.Num();
				TArray<double> Along;
				Along.SetNumUninitialized(N);
				Along[0] = 0.0;
				for (int32 I = 1; I < N; ++I)
				{
					Along[I] = Along[I - 1] + FVector2D::Distance(Strip.PointsM[I - 1], Strip.PointsM[I]);
				}
				double Worst = 0.0;
				FVector2D WorstAt = Strip.PointsM[0];
				int32 J = 0;
				for (int32 I = 0; I < N; ++I)
				{
					J = FMath::Max(J, I);
					while (J + 1 < N && Along[J] - Along[I] < RoadProfileSectionM)
					{
						++J;
					}
					const double Run = Along[J] - Along[I];
					if (Run < RoadProfileSectionM * 0.5)
					{
						break;
					}
					const double Slope = FMath::Abs(Strip.ProfileM[J] - Strip.ProfileM[I]) / Run;
					if (Slope > Worst)
					{
						Worst = Slope;
						WorstAt = Strip.PointsM[I];
					}
				}
				const double SlopeMax = (Connection && Connection->Trail) ? TrailProfileSlopeMax : RoadProfileSlopeMax;
				if (Worst > SlopeMax)
				{
					AddIssue(Out, TEXT("CHK-07"), SlopeSeverity, Strip.OwnerId, {},
						FString::Printf(TEXT("街道 %s の縦断勾配が %.0f%% で、上限 %.0f%% を超えています"), *Strip.OwnerId, Worst * 100.0, SlopeMax * 100.0), &WorstAt);
				}
			}
			else
			{
				AddIssue(Out, TEXT("CHK-07"), SlopeSeverity, Strip.OwnerId, {},
					FString::Printf(TEXT("街道 %s に縦断の高さがありません（計画の誤り）"), *Strip.OwnerId), Strip.PointsM.Num() > 0 ? &Strip.PointsM[0] : nullptr);
			}
		}
	}

	// ---------------- CHK-08 橋（DEC-127） ----------------
	// 計画の橋（G6）ごとに、長さ 60m 以下・水面との間隔 3.0m 以上・川との角度 60〜120 度・取り付け勾配 12% 以下。
	// 街道が川を渡るのに、その所に橋が無いときも誤り。
	void CheckBridges(const FContext& Ctx, TArray<FEvsCheckIssue>& Out)
	{
		const FEvsWorldDoc& Doc = Ctx.Doc;
		auto RiverIndexOf = [&Doc](const FString& RiverId) { return Doc.Sketch.Rivers.IndexOfByPredicate([&RiverId](const FEvsRiverDef& R) { return R.Id == RiverId; }); };
		for (const FEvsGenBridge& Bridge : Ctx.Plan.Bridges)
		{
			const FVector2D Mid = (Bridge.StartM + Bridge.EndM) * 0.5;
			const int32 RiverIndex = RiverIndexOf(Bridge.RiverId);
			const FString RiverName = RiverIndex != INDEX_NONE ? Doc.Sketch.Rivers[RiverIndex].Name : Bridge.RiverId;
			if (Bridge.LengthM > BridgeLengthMaxM + 1.0e-6)
			{
				AddIssue(Out, TEXT("CHK-08"), EEvsCheckSeverity::Error, Bridge.ConnectionId, { Bridge.RiverId, Bridge.Id },
					FString::Printf(TEXT("街道 %s の橋（川「%s」）の長さが %.1fm で、上限 %.0fm を超えています"), *Bridge.ConnectionId, *RiverName, Bridge.LengthM, BridgeLengthMaxM), &Mid);
			}
			if (Bridge.DeckHeightM - Bridge.WaterMaxM < BridgeClearanceMinM - 1.0e-6)
			{
				AddIssue(Out, TEXT("CHK-08"), EEvsCheckSeverity::Error, Bridge.ConnectionId, { Bridge.RiverId, Bridge.Id },
					FString::Printf(TEXT("街道 %s の橋（川「%s」）と水面の間隔が %.2fm で、%.1fm に足りません"), *Bridge.ConnectionId, *RiverName, Bridge.DeckHeightM - Bridge.WaterMaxM, BridgeClearanceMinM), &Mid);
			}
			// 川との角度：橋の中ほどに最も近い川の線分の向きと比べる。
			if (RiverIndex != INDEX_NONE && Ctx.RiverLines.IsValidIndex(RiverIndex) && Ctx.RiverLines[RiverIndex].Num() >= 2)
			{
				const TArray<FVector2D>& Line = Ctx.RiverLines[RiverIndex];
				double Best = TNumericLimits<double>::Max();
				FVector2D RiverDir = FVector2D(1.0, 0.0);
				for (int32 K = 1; K < Line.Num(); ++K)
				{
					const double D = DistPointToSegment(Mid, Line[K - 1], Line[K]);
					if (D < Best)
					{
						Best = D;
						RiverDir = (Line[K] - Line[K - 1]).GetSafeNormal();
					}
				}
				const FVector2D BridgeDir = (Bridge.EndM - Bridge.StartM).GetSafeNormal();
				const double AngleDeg = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FMath::Abs(FVector2D::DotProduct(BridgeDir, RiverDir)), 0.0, 1.0)));
				if (AngleDeg < BridgeAngleMinDeg - 1.0e-6)
				{
					AddIssue(Out, TEXT("CHK-08"), EEvsCheckSeverity::Error, Bridge.ConnectionId, { Bridge.RiverId, Bridge.Id },
						FString::Printf(TEXT("街道 %s の橋（川「%s」）と川の角度が %.0f 度で、%.0f〜%.0f 度の範囲外です"), *Bridge.ConnectionId, *RiverName, AngleDeg, BridgeAngleMinDeg, 180.0 - BridgeAngleMinDeg), &Mid);
				}
			}
			// 取り付け勾配：橋の前後で、街道の道のり 30m 以内の縦断が、橋面から 12% 以下（道のりで測る。縦断の作り方と同じ）。
			const FEvsGenStrip* Highway = Ctx.Plan.Highways.FindByPredicate([&Bridge](const FEvsGenStrip& H) { return H.OwnerId == Bridge.ConnectionId; });
			if (Highway && Highway->ProfileM.Num() == Highway->PointsM.Num() && Highway->PointsM.Num() >= 2)
			{
				const TArray<FVector2D>& Pts = Highway->PointsM;
				const int32 N = Pts.Num();
				TArray<double> Along;
				Along.SetNumUninitialized(N);
				Along[0] = 0.0;
				for (int32 I = 1; I < N; ++I)
				{
					Along[I] = Along[I - 1] + FVector2D::Distance(Pts[I - 1], Pts[I]);
				}
				int32 First = INDEX_NONE;
				int32 Last = INDEX_NONE;
				for (int32 I = 0; I < N; ++I)
				{
					if (EvsWorldGen::IsOnBridge(Bridge, Pts[I]))
					{
						First = First == INDEX_NONE ? I : First;
						Last = I;
					}
				}
				double Worst = 0.0;
				FVector2D WorstAt = Mid;
				if (First != INDEX_NONE)
				{
					auto Look = [&](int32 I, int32 End)
					{
						const double Run = FMath::Abs(Along[End] - Along[I]);
						if (Run < 1.0 || Run > BridgeApproachM)
						{
							return;
						}
						const double Slope = FMath::Abs(Highway->ProfileM[I] - Bridge.DeckHeightM) / Run;
						if (Slope > Worst)
						{
							Worst = Slope;
							WorstAt = Pts[I];
						}
					};
					for (int32 I = First - 1; I >= 0; --I) { Look(I, First); }
					for (int32 I = Last + 1; I < N; ++I) { Look(I, Last); }
				}
				if (Worst > BridgeApproachSlopeMax + 1.0e-6)
				{
					AddIssue(Out, TEXT("CHK-08"), EEvsCheckSeverity::Error, Bridge.ConnectionId, { Bridge.RiverId, Bridge.Id },
						FString::Printf(TEXT("街道 %s の橋（川「%s」）の取り付け勾配が %.1f%% で、上限 %.0f%% を超えています"), *Bridge.ConnectionId, *RiverName, Worst * 100.0, BridgeApproachSlopeMax * 100.0), &WorstAt);
				}
			}
		}
		// 川を渡るのに橋が無い所。
		for (const FEvsGenStrip& Strip : Ctx.Plan.Highways)
		{
			for (int32 RiverIndex = 0; RiverIndex < Doc.Sketch.Rivers.Num(); ++RiverIndex)
			{
				const FEvsRiverDef& River = Doc.Sketch.Rivers[RiverIndex];
				const TArray<FVector2D>& Line = Ctx.RiverLines[RiverIndex];
				for (int32 I = 1; I < Strip.PointsM.Num(); ++I)
				{
					for (int32 K = 1; K < Line.Num(); ++K)
					{
						FVector2D At;
						if (!SegmentCrossing(Strip.PointsM[I - 1], Strip.PointsM[I], Line[K - 1], Line[K], &At))
						{
							continue;
						}
						const bool bCovered = Ctx.Plan.Bridges.ContainsByPredicate([&Strip, &River, &At](const FEvsGenBridge& B)
							{ return B.ConnectionId == Strip.OwnerId && B.RiverId == River.Id && DistPointToSegment(At, B.StartM, B.EndM) <= B.WidthM * 0.5 + 1.0; });
						if (!bCovered)
						{
							AddIssue(Out, TEXT("CHK-08"), EEvsCheckSeverity::Error, Strip.OwnerId, { River.Id },
								FString::Printf(TEXT("街道 %s が川「%s」を渡る所に橋がありません"), *Strip.OwnerId, *River.Name), &At);
						}
					}
				}
			}
		}
	}

	// 折れ線（幅 Width）が多角形にかかるか：線が多角形を横切るか、点が中にあるか、点が多角形の辺から幅の半分より近いか。
	bool StripTouchesPolygon(const TArray<FVector2D>& Pts, double Width, const TArray<FVector2D>& Poly)
	{
		if (PolylineIntersectsPolygon(Pts, Poly))
		{
			return true;
		}
		for (const FVector2D& P : Pts)
		{
			if (CircleIntersectsPolygon(P, Width * 0.5, Poly))
			{
				return true;
			}
		}
		return false;
	}

	// 地形を残す保護範囲を、川・街道が通る（範囲の中では川を掘れず、道もならせない）。自動で上書きせず誤りにする（02「protect.json」。DEC-162）。
	void CheckKeepTerrainConflicts(const FContext& Ctx, TArray<FEvsCheckIssue>& Out)
	{
		for (const FEvsProtectArea& Area : Ctx.Doc.Protect.Areas)
		{
			if (!Area.KeepTerrain || Area.Polygon.Num() < 3)
			{
				continue;
			}
			for (const FEvsGenRiver& River : Ctx.Plan.Rivers)
			{
				if (StripTouchesPolygon(River.PointsM, River.WidthM, Area.Polygon))
				{
					AddIssue(Out, TEXT("CHK-12"), EEvsCheckSeverity::Error, River.RiverId, { Area.Id },
						FString::Printf(TEXT("川 %s が、地形を残す保護範囲「%s」を通ります（範囲の中では川を掘れません）"), *River.RiverId, *Area.Name), &Area.Polygon[0]);
				}
			}
			for (const FEvsPassShape& Pass : Ctx.Plan.Passes)
			{
				if (StripTouchesPolygon(Pass.PointsM, Pass.HalfWidthM * 2.0, Area.Polygon))
				{
					AddIssue(Out, TEXT("CHK-13"), EEvsCheckSeverity::Error, Pass.Id, { Area.Id },
						FString::Printf(TEXT("峠「%s」が、地形を残す保護範囲「%s」を通ります"), *Pass.Name, *Area.Name), &Area.Polygon[0]);
				}
			}
			for (const FEvsGenStrip& Road : Ctx.Plan.Highways)
			{
				if (StripTouchesPolygon(Road.PointsM, Road.WidthM, Area.Polygon))
				{
					AddIssue(Out, TEXT("CHK-07"), EEvsCheckSeverity::Error, Road.OwnerId, { Area.Id },
						FString::Printf(TEXT("街道 %s が、地形を残す保護範囲「%s」を通ります（範囲の中では道の高さをならせません）"), *Road.OwnerId, *Area.Name), &Area.Polygon[0]);
				}
			}
		}
	}

	// ---------------- CHK-12 川の成立 ----------------
	void CheckRivers(const FContext& Ctx, TArray<FEvsCheckIssue>& Out)
	{
		const FEvsWorldDoc& Doc = Ctx.Doc;
		auto IsOutside = [&Ctx](const FVector2D& P) { return FMath::Abs(P.X) > Ctx.Half || FMath::Abs(P.Y) > Ctx.Half; };
		// 塗り分け（地形の分類）の無い世界（T1）では、下の 2 つは常に偽で、従来の決まり（両端が世界の外）のまま。
		const FEvsTerrainMask* Mask = Doc.TerrainMaskData.IsValid() && Doc.TerrainMaskData->Width > 0 && Doc.TerrainMaskData->Height > 0 ? Doc.TerrainMaskData.Get() : nullptr;
		auto IsSea = [&](const FVector2D& P)
		{
			return Mask && Ctx.Base.BaseHeight(P.X, P.Y) <= Doc.Terrain.SeaLevelM;
		};
		// 海・湖・山は、分類の表の画素でなく、出来上がる地形で見る（表は輪郭をゆがめて読むので、画素とは最大 200m ずれる。DEC-467）。
		const FEvsMaskTerrain* MaskTerrain = Mask ? Ctx.Base.GetMaskTerrain() : nullptr;
		auto IsLake = [MaskTerrain](const FVector2D& P)
		{
			return MaskTerrain && MaskTerrain->IsLakeAt(P.X, P.Y);
		};
		auto IsLakeOrMountain = [&](const FVector2D& P)
		{
			return MaskTerrain && (MaskTerrain->IsLakeAt(P.X, P.Y) || MaskTerrain->IsMountainAt(P.X, P.Y));
		};
		for (int32 RiverIndex = 0; RiverIndex < Doc.Sketch.Rivers.Num(); ++RiverIndex)
		{
			const FEvsRiverDef& River = Doc.Sketch.Rivers[RiverIndex];
			if (River.Points.Num() < 2)
			{
				AddIssue(Out, TEXT("CHK-12"), EEvsCheckSeverity::Error, River.Id, {},
					FString::Printf(TEXT("川「%s」の制御点が 2 つ未満です"), *River.Name), nullptr);
				continue;
			}

			// 両端が世界の外にある。塗り分けのある世界では、下流の端は海・湖で、上流の端は湖・山の上で終わってもよい（DEC-314）。
			if (!IsOutside(River.Points[0]) && !IsLakeOrMountain(River.Points[0]))
			{
				AddIssue(Out, TEXT("CHK-12"), EEvsCheckSeverity::Error, River.Id, {},
					FString::Printf(TEXT("川「%s」の上流の端が世界の内側にあります（世界の外、または湖・山の上から始める必要があります）"), *River.Name), &River.Points[0]);
			}
			if (!IsOutside(River.Points.Last()) && !IsSea(River.Points.Last()) && !IsLake(River.Points.Last()))
			{
				AddIssue(Out, TEXT("CHK-12"), EEvsCheckSeverity::Error, River.Id, {},
					FString::Printf(TEXT("川「%s」の下流の端が世界の内側にあります（世界の外へ出るか、海・湖で終わる必要があります）"), *River.Name), &River.Points.Last());
			}

			// 掘る深さ（Base − 川床）が 30m 以下。水面は W(s) = min(W(前), Base − 1.0)、川床は W − depthM（03 の G2）。
			// 水面は定義のうえで下流へ決して上がらないので、「水面が下流へ上がらない」は別に検査しない。
			const TArray<FVector2D>& Line = Ctx.RiverLines[RiverIndex];
			double Surface = TNumericLimits<double>::Max();
			double WorstDig = 0.0;
			FVector2D WorstAt = Line[0];
			for (const FVector2D& P : Line)
			{
				const double Base = Ctx.Base.BaseHeight(P.X, P.Y);
				Surface = FMath::Min(Surface, Base - RiverSurfaceBelowBaseM);
				const double Dig = Base - (Surface - River.DepthM);
				if (Dig > WorstDig)
				{
					WorstDig = Dig;
					WorstAt = P;
				}
			}
			if (WorstDig > RiverDigMaxM)
			{
				AddIssue(Out, TEXT("CHK-12"), EEvsCheckSeverity::Error, River.Id, {},
					FString::Printf(TEXT("川「%s」の掘る深さが最大 %.1fm で、上限 %.0fm を超えています（山や高い土地を貫いています）"), *River.Name, WorstDig, RiverDigMaxM), &WorstAt);
			}
		}
	}
}

// ---------------- 公開の関数 ----------------

FString FEvsCheckIssue::ToString() const
{
	FString Text = FString::Printf(TEXT("[%s %s] %s：%s"), *CheckId, Severity == EEvsCheckSeverity::Error ? TEXT("誤り") : TEXT("注意"), *TargetId, *Message);
	if (bHasLocation)
	{
		Text += FString::Printf(TEXT("（位置 X=%.0f, Y=%.0f）"), LocationM.X, LocationM.Y);
	}
	return Text;
}

namespace EvsWorldCheckImpl
{
	// ---------------- CHK-05 段の平らさ（G5） ----------------
	// 段のある建物ごとに、底面の中を 2m 間隔で最終の高さを見て、ばらつきが 0.05m 以下か。
	// 前の検査がもう誤りにした建物（重なり・入口がふさがれたなど）は、原因の方で直すので重ねて出さない。
	// CHK-06 の勾配：扉の外側の基準点から、同じ町のいちばん近い街路の中心線（広場の方が近ければ広場の縁）まで、
	// 最終の地面（川・ならし・段・街道を当てた後）を 1m おきにたどり、勾配が 15% を超えたら誤り（DEC-149）。
	void CheckEntranceSlopes(const FContext& Ctx, const FEvsGenTerrain& Final, TArray<FEvsCheckIssue>& Out)
	{
		const FEvsGenPlan& Plan = Ctx.Plan;
		for (const FEvsGenBuilding& Building : Plan.Buildings)
		{
			const bool bAlreadyError = Out.ContainsByPredicate([&Building](const FEvsCheckIssue& I) { return I.Severity == EEvsCheckSeverity::Error && (I.TargetId == Building.Id || I.RelatedIds.Contains(Building.Id)); });
			if (bAlreadyError)
			{
				continue;
			}
			const FObb Box = MakeObb(Building);
			const FVector2D Door = Box.Center + Box.Axis * (Box.HalfU + DoorOutsideM);
			FVector2D Target = Door;
			double Best = TNumericLimits<double>::Max();
			for (const FEvsGenStrip& Street : Plan.Streets)
			{
				if (IsTownStrip(Street, Building.TownId) && Street.PointsM.Num() > 0)
				{
					const FVector2D Q = ClosestOnPolyline(Door, Street.PointsM);
					const double D = FVector2D::Distance(Door, Q);
					if (D < Best)
					{
						Best = D;
						Target = Q;
					}
				}
			}
			for (const FEvsGenPlaza& Plaza : Plan.Plazas)
			{
				if (Plaza.TownId != Building.TownId)
				{
					continue;
				}
				FVector2D Q;
				if (Plaza.bCircle)
				{
					const FVector2D Dir = (Door - Plaza.CenterM).GetSafeNormal();
					Q = FVector2D::Distance(Door, Plaza.CenterM) <= Plaza.RadiusM ? Door : Plaza.CenterM + Dir * Plaza.RadiusM;
				}
				else
				{
					const double Yaw = FMath::DegreesToRadians(Plaza.YawDeg);
					const FVector2D U(FMath::Cos(Yaw), FMath::Sin(Yaw));
					const FVector2D V(-U.Y, U.X);
					const FVector2D D = Door - Plaza.CenterM;
					Q = Plaza.CenterM + U * FMath::Clamp(FVector2D::DotProduct(D, U), -Plaza.HalfSizeM.X, Plaza.HalfSizeM.X) + V * FMath::Clamp(FVector2D::DotProduct(D, V), -Plaza.HalfSizeM.Y, Plaza.HalfSizeM.Y);
				}
				const double Dist = FVector2D::Distance(Door, Q);
				if (Dist < Best)
				{
					Best = Dist;
					Target = Q;
				}
			}
			if (Best < 0.5 || Best == TNumericLimits<double>::Max())
			{
				continue;	// つながる先がすぐそこ（または無い。無いことは CheckEntrances が見る）
			}
			FVector2D At;
			const double Slope = EvsWorldCheck::MaxSlopeAlong([&Final](double X, double Y) { return Final.HeightM(X, Y); }, Door, Target, 1.0, At);
			if (Slope > EntranceSlopeMax + 1e-6)
			{
				AddIssue(Out, TEXT("CHK-06"), EEvsCheckSeverity::Error, Building.Id, { Building.TownId },
					FString::Printf(TEXT("%s %s の入口から街路までの地面の勾配が最大 %.0f%% で、15%% を超えています"), *BuildingLabel(Ctx, Building), *Building.Id, Slope * 100.0), &At);
			}
		}
	}

	void CheckBuildingPads(const FContext& Ctx, const FEvsGenTerrain& Final, TArray<FEvsCheckIssue>& Out)
	{
		for (const FEvsGenBuilding& Building : Ctx.Plan.Buildings)
		{
			const bool bAlreadyError = Out.ContainsByPredicate([&Building](const FEvsCheckIssue& I) { return I.Severity == EEvsCheckSeverity::Error && (I.TargetId == Building.Id || I.RelatedIds.Contains(Building.Id)); });
			if (!Building.bHasPad || bAlreadyError)
			{
				continue;
			}
			const double Yaw = FMath::DegreesToRadians(Building.WorldYawDeg);
			const FVector2D F(FMath::Cos(Yaw), FMath::Sin(Yaw));
			const FVector2D R(-F.Y, F.X);
			double Lo = TNumericLimits<double>::Max();
			double Hi = -TNumericLimits<double>::Max();
			FVector2D WorstAt = Building.WorldPosM;
			double WorstDiff = -1.0;
			const int32 NX = FMath::Max(1, FMath::CeilToInt32(Building.SizeM.X / 2.0));
			const int32 NY = FMath::Max(1, FMath::CeilToInt32(Building.SizeM.Y / 2.0));
			for (int32 I = 0; I <= NX; ++I)
			{
				for (int32 J = 0; J <= NY; ++J)
				{
					const FVector2D P = Building.WorldPosM + F * ((I / static_cast<double>(NX) - 0.5) * Building.SizeM.X) + R * ((J / static_cast<double>(NY) - 0.5) * Building.SizeM.Y);
					const double H = Final.HeightM(P.X, P.Y);
					if (FMath::Abs(H - Building.PadHeightM) > WorstDiff)
					{
						WorstDiff = FMath::Abs(H - Building.PadHeightM);
						WorstAt = P;
					}
					Lo = FMath::Min(Lo, H);
					Hi = FMath::Max(Hi, H);
				}
			}
			if (Hi - Lo > PadFlatnessMaxM)
			{
				AddIssue(Out, TEXT("CHK-05"), EEvsCheckSeverity::Error, Building.Id, { Building.TownId },
					FString::Printf(TEXT("建物 %s の段の中の高さが %.2fm ばらついています（上限 %.2fm。街道などの高さが段にかかっている）"), *Building.Id, Hi - Lo, PadFlatnessMaxM), &WorstAt);
			}
		}
	}

	// ---------------- CHK-13 峠と浅瀬（DEC-468） ----------------
	// 峠の通り道と、浅瀬の岸から岸までを、最終の高さと歩行格子で歩けるか。
	void CheckPassesAndFords(const FContext& Ctx, const FEvsGenTerrain& Final, const FEvsWalkGrid& Grid, TArray<FEvsCheckIssue>& Out)
	{
		auto HeightAt = [&Final](double X, double Y) { return Final.HeightM(X, Y); };
		for (const FEvsPassShape& Pass : Ctx.Plan.Passes)
		{
			double Worst = 0.0;
			FVector2D WorstAt = Pass.PointsM[0];
			for (int32 I = 1; I < Pass.PointsM.Num(); ++I)
			{
				FVector2D At;
				const double Slope = EvsWorldCheck::MaxSlopeAlong(HeightAt, Pass.PointsM[I - 1], Pass.PointsM[I], EvsPass::SpacingM, At);
				if (Slope > Worst)
				{
					Worst = Slope;
					WorstAt = At;
				}
			}
			if (Worst > TrailProfileSlopeMax)
			{
				AddIssue(Out, TEXT("CHK-13"), EEvsCheckSeverity::Error, Pass.Id, {},
					FString::Printf(TEXT("峠「%s」の坂が %.1f%% で、上限 %.0f%% を超えています"), *Pass.Name, Worst * 100.0, TrailProfileSlopeMax * 100.0), &WorstAt);
			}
			if (const FVector2D* Blocked = Pass.PointsM.FindByPredicate([&Grid](const FVector2D& P) { return !Grid.IsWalkable(P); }))
			{
				AddIssue(Out, TEXT("CHK-13"), EEvsCheckSeverity::Error, Pass.Id, {},
					FString::Printf(TEXT("峠「%s」の通り道に、歩けない所があります（水・急な坂・建物）"), *Pass.Name), Blocked);
			}
			// 両端の先：峠を出た所が崖だと、着いても先へ進めない。
			const int32 Last = Pass.PointsM.Num() - 1;
			for (const TPair<int32, int32>& End : { TPair<int32, int32>(0, 1), TPair<int32, int32>(Last, Last - 1) })
			{
				const FVector2D From = Pass.PointsM[End.Key];
				const FVector2D To = From + (From - Pass.PointsM[End.Value]).GetSafeNormal() * PassEndProbeM;
				FVector2D At;
				if (EvsWorldCheck::MaxSlopeAlong(HeightAt, From, To, 1.0, At) > EvsWalkGrid::MaxSlope)
				{
					AddIssue(Out, TEXT("CHK-13"), EEvsCheckSeverity::Error, Pass.Id, {},
						FString::Printf(TEXT("峠「%s」の端のすぐ先が、歩けない急な斜面です。端を平らな所まで延ばしてください"), *Pass.Name), &At);
				}
			}
		}
		for (const FEvsGenRiver& River : Ctx.Plan.Rivers)
		{
			for (const FEvsGenFord& Ford : River.Fords)
			{
				const double Half = River.WidthM * 0.5;
				if (Ford.OffsetM > Half + FordOffsetSlackM)
				{
					AddIssue(Out, TEXT("CHK-12"), EEvsCheckSeverity::Error, River.RiverId, {},
						FString::Printf(TEXT("川「%s」の浅瀬の点が、川の中心線から %.0fm 離れています（川の中の点を指定してください）"), *River.Name, Ford.OffsetM), &Ford.AtM);
					continue;
				}
				// 岸の外から反対の岸の外まで、1m ごとに歩けるか。
				const int32 I = FMath::Clamp(FMath::FloorToInt32(Ford.AtS / EvsWorldGen::RiverSpacingM), 0, River.PointsM.Num() - 2);
				const FVector2D Dir = (River.PointsM[I + 1] - River.PointsM[I]).GetSafeNormal();
				const FVector2D Side(-Dir.Y, Dir.X);
				const int32 Reach = FMath::CeilToInt32(Half + EvsWorldGen::RiverBankBlendM);
				for (int32 Step = -Reach; Step <= Reach; ++Step)
				{
					const FVector2D P = Ford.AtM + Side * static_cast<double>(Step);
					if (!Grid.IsWalkable(P))
					{
						AddIssue(Out, TEXT("CHK-13"), EEvsCheckSeverity::Error, River.RiverId, {},
							FString::Printf(TEXT("川「%s」の浅瀬を歩いて渡れません（岸が急か、ほかの物がふさいでいます）"), *River.Name), &P);
						break;
					}
				}
			}
		}
	}

	// ---------------- CHK-09 必須の経路（歩行格子 G8） ----------------
	// 広場の点は、計画の広場（G4）の中心を近くの歩ける升目へ寄せたもの（歩行格子が覚えている）。
	void CheckWalkPaths(const FContext& Ctx, TArray<FEvsCheckIssue>& Out)
	{
		const FEvsWorldDoc& Doc = Ctx.Doc;
		if (Doc.Towns.Num() == 0 && Ctx.Plan.Passes.Num() == 0 && !Ctx.Plan.Rivers.ContainsByPredicate([](const FEvsGenRiver& R) { return R.Fords.Num() > 0; }))
		{
			return;
		}
		// 段（CHK-05 の残り）も最終の高さで見るので、ここでまとめて作る。
		const FEvsGenTerrain Final(Ctx.Base, Ctx.Plan);	// 最終の高さ（川・町のならし・段・街道）
		CheckBuildingPads(Ctx, Final, Out);
		CheckEntranceSlopes(Ctx, Final, Out);
		// CHK-11 植生の干渉は、置き場所を PCG がエディターで決めるので、反映したあとに置かれた植生を読んで確かめる（EvsWorldApplier::CheckApplied）。
		const FEvsWalkGrid Grid = EvsWalkGrid::BuildWalkGrid(Doc, Ctx.Plan, Final);
		CheckPassesAndFords(Ctx, Final, Grid, Out);
		// 前の検査がもう誤りにした対象（経路の無い接続、町の外の建物、入口がふさがれた建物など）は、原因の方で直すので重ねて出さない。
		auto AlreadyError = [&Out](const FString& Id)
		{
			return Out.ContainsByPredicate([&Id](const FEvsCheckIssue& I) { return I.Severity == EEvsCheckSeverity::Error && I.TargetId == Id; });
		};
		// ① 接続のある町の広場どうし。
		for (const FString& ConnectionId : EvsWalkGrid::FindUnreachableConnections(Doc, Grid))
		{
			if (AlreadyError(ConnectionId))
			{
				continue;
			}
			const FEvsConnectionDef* Connection = Doc.Roads.Connections.FindByPredicate([&ConnectionId](const FEvsConnectionDef& C) { return C.Id == ConnectionId; });
			const FEvsTownDef* From = Connection ? Doc.FindTown(Connection->FromTown) : nullptr;
			const FEvsTownDef* To = Connection ? Doc.FindTown(Connection->ToTown) : nullptr;
			const FString EndName = Connection && Connection->HasToPoint ? FString::Printf(TEXT("点 (%.0f, %.0f)"), Connection->ToPoint.X, Connection->ToPoint.Y)
				: FString::Printf(TEXT("町「%s」"), To ? *To->Name : TEXT("?"));
			TArray<FString> Related;
			if (From) { Related.Add(From->Id); }
			if (To) { Related.Add(To->Id); }
			// 街道の中心線を門から順にたどり、最初に歩いて行けなくなる点を示す（途切れた場所）。
			FString BreakNote;
			FVector2D BreakAt = FVector2D::ZeroVector;
			bool bBreak = false;
			if (const FEvsGenStrip* Strip = Ctx.Plan.Highways.FindByPredicate([&ConnectionId](const FEvsGenStrip& S) { return S.OwnerId == ConnectionId; }))
			{
				for (int32 I = 1; I < Strip->PointsM.Num() && !bBreak; ++I)
				{
					if (!Grid.Reachable(Strip->PointsM[0], Strip->PointsM[I]))
					{
						bBreak = true;
						BreakAt = Strip->PointsM[I];
						BreakNote = FString::Printf(TEXT("。街道の中心線は、門から %d 番目の点（X=%.0f, Y=%.0f）で歩いて行けなくなります（%s）"), I, BreakAt.X, BreakAt.Y,
							Grid.IsWalkable(BreakAt) ? TEXT("その升目は歩けるが、手前とつながらない") : TEXT("その升目が歩けない"));
						BreakNote += FString::Printf(TEXT("。そこの地面の高さ：中心 %.2f、+X %.2f、-X %.2f、+Y %.2f、-Y %.2f"), Final.HeightM(BreakAt.X, BreakAt.Y),
							Final.HeightM(BreakAt.X + 1.0, BreakAt.Y), Final.HeightM(BreakAt.X - 1.0, BreakAt.Y), Final.HeightM(BreakAt.X, BreakAt.Y + 1.0), Final.HeightM(BreakAt.X, BreakAt.Y - 1.0));
						BreakNote += FString::Printf(TEXT("。街道の幅 %.1f、点 %d=(%.1f,%.1f) %d=(%.1f,%.1f) %d=(%.1f,%.1f) 縦断の高さ %.2f"), Strip->WidthM, I - 1, Strip->PointsM[I - 1].X, Strip->PointsM[I - 1].Y, I, BreakAt.X, BreakAt.Y,
							FMath::Min(I + 1, Strip->PointsM.Num() - 1), Strip->PointsM[FMath::Min(I + 1, Strip->PointsM.Num() - 1)].X, Strip->PointsM[FMath::Min(I + 1, Strip->PointsM.Num() - 1)].Y, Strip->ProfileM.IsValidIndex(I) ? Strip->ProfileM[I] : -1.0);
						{
							const FVector2D Q(BreakAt.X + 4.0, BreakAt.Y);
							for (const FEvsGenStrip& Other : Ctx.Plan.Highways)
							{
								double BestD = 1e9;
								double BestP = 0.0;
								for (int32 K = 0; K + 1 < Other.PointsM.Num(); ++K)
								{
									const FVector2D A2 = Other.PointsM[K];
									const FVector2D AB2 = Other.PointsM[K + 1] - A2;
									const double L2 = AB2.SizeSquared();
									const double T2 = L2 > 0.0 ? FMath::Clamp(FVector2D::DotProduct(Q - A2, AB2) / L2, 0.0, 1.0) : 0.0;
									const double D2 = FVector2D::Distance(Q, A2 + AB2 * T2);
									if (D2 < BestD) { BestD = D2; BestP = FMath::Lerp(Other.ProfileM[K], Other.ProfileM[K + 1], T2); }
								}
								if (BestD < 40.0)
								{
									BreakNote += FString::Printf(TEXT("。近い街道 %s：距離 %.1f、幅 %.1f、縦断 %.2f"), *Other.OwnerId, BestD, Other.WidthM, BestP);
								}
							}
							for (const FEvsGenTownPad& PadX : Ctx.Plan.Pads)
							{
								BreakNote += FString::Printf(TEXT("。町 %s の中心までの距離 %.1f、半径 %.1f"), *PadX.TownId, FVector2D::Distance(Q, PadX.CenterM), PadX.RadiusM);
							}
						}
						for (int32 DY = -6; DY <= 6; DY += 2)
						{
							BreakNote += TEXT("\n");
							for (int32 DX = -8; DX <= 8; DX += 2)
							{
								BreakNote += FString::Printf(TEXT("%.1f "), Final.HeightM(BreakAt.X + DX, BreakAt.Y + DY));
							}
						}
						BreakNote += FString::Printf(TEXT("。升目の印：中心 %d、+X %d、-X %d、+Y %d、-Y %d"), Grid.FlagsAtCell(FMath::FloorToInt32(BreakAt.X), FMath::FloorToInt32(BreakAt.Y)),
							Grid.FlagsAtCell(FMath::FloorToInt32(BreakAt.X) + 1, FMath::FloorToInt32(BreakAt.Y)), Grid.FlagsAtCell(FMath::FloorToInt32(BreakAt.X) - 1, FMath::FloorToInt32(BreakAt.Y)),
							Grid.FlagsAtCell(FMath::FloorToInt32(BreakAt.X), FMath::FloorToInt32(BreakAt.Y) + 1), Grid.FlagsAtCell(FMath::FloorToInt32(BreakAt.X), FMath::FloorToInt32(BreakAt.Y) - 1));
					}
				}
			}
			AddIssue(Out, TEXT("CHK-09"), EEvsCheckSeverity::Error, ConnectionId, Related,
				FString::Printf(TEXT("接続 %s：町「%s」と%sの間を歩いて行き来できません（歩行格子で到達できない）%s"), *ConnectionId,
					From ? *From->Name : TEXT("?"), *EndName, *BreakNote), bBreak ? &BreakAt : (From ? &From->Center : nullptr));
		}
		// ② 各建物の扉から、その町の広場。
		for (const FString& BuildingId : EvsWalkGrid::FindUnreachableRooms(Doc, Grid))
		{
			if (AlreadyError(BuildingId))
			{
				continue;
			}
			const FEvsGenBuilding* Building = Ctx.Plan.Buildings.FindByPredicate([&BuildingId](const FEvsGenBuilding& B) { return B.Id == BuildingId; });
			TArray<FString> Related;
			if (Building) { Related.Add(Building->TownId); }
			AddIssue(Out, TEXT("CHK-09"), EEvsCheckSeverity::Error, BuildingId, Related,
				FString::Printf(TEXT("建物 %s の扉から、町の広場へ歩いて行けません（歩行格子で到達できない）"), *BuildingId), Building ? &Building->WorldPosM : nullptr);
		}
	}
}

TArray<FEvsCheckIssue> EvsWorldCheck::Run(const FEvsWorldDoc& Doc, const FEvsGenPlan& Plan)
{
	TArray<FEvsCheckIssue> Issues;
	const EvsWorldCheckImpl::FContext Ctx(Doc, Plan);
	EvsWorldCheckImpl::CheckTownSites(Ctx, Issues);
	EvsWorldCheckImpl::CheckLots(Ctx, Issues);
	EvsWorldCheckImpl::CheckFootprints(Ctx, Issues);
	EvsWorldCheckImpl::CheckEntrances(Ctx, Issues);
	EvsWorldCheckImpl::CheckHighways(Ctx, Issues);
	EvsWorldCheckImpl::CheckBridges(Ctx, Issues);
	EvsWorldCheckImpl::CheckRivers(Ctx, Issues);
	EvsWorldCheckImpl::CheckKeepTerrainConflicts(Ctx, Issues);
	EvsWorldCheckImpl::CheckWalkPaths(Ctx, Issues);
	EvsWorldCheckImpl::CheckDungeonFloors(Ctx, Issues);
	return Issues;
}

bool EvsWorldCheck::HasError(const TArray<FEvsCheckIssue>& Issues)
{
	return Issues.ContainsByPredicate([](const FEvsCheckIssue& Issue) { return Issue.Severity == EEvsCheckSeverity::Error; });
}

double EvsWorldCheck::MaxSlopeAlong(TFunctionRef<double(double, double)> HeightM, const FVector2D& From, const FVector2D& To, double StepM, FVector2D& OutAtM)
{
	OutAtM = From;
	const double Length = FVector2D::Distance(From, To);
	if (Length < 1e-6 || StepM <= 0.0)
	{
		return 0.0;
	}
	const int32 Steps = FMath::Max(1, FMath::CeilToInt32(Length / StepM));
	double Max = 0.0;
	FVector2D Prev = From;
	double PrevH = HeightM(From.X, From.Y);
	for (int32 I = 1; I <= Steps; ++I)
	{
		const FVector2D P = FMath::Lerp(From, To, static_cast<double>(I) / Steps);
		const double H = HeightM(P.X, P.Y);
		const double Slope = FMath::Abs(H - PrevH) / FMath::Max(FVector2D::Distance(Prev, P), 1e-6);
		if (Slope > Max)
		{
			Max = Slope;
			OutAtM = Prev;
		}
		Prev = P;
		PrevH = H;
	}
	return Max;
}

TArray<FEvsCheckNotRun> EvsWorldCheck::ListNotRun()
{
	TArray<FEvsCheckNotRun> List;
	auto Add = [&List](const TCHAR* Id, const TCHAR* Reason)
	{
		FEvsCheckNotRun Item;
		Item.CheckId = Id;
		Item.Reason = Reason;
		List.Add(Item);
	};
	Add(TEXT("CHK-10"), TEXT("増分の境界の連続は、UE へ反映した後の検査（CHK-U2・U3 と一緒）で確かめます。生成コアだけでは判定しません"));
	return List;
}
