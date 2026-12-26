#include "EvsVegetation.h"
#include "EvsRng.h"
#include "EvsMapImport.h"

// 植生の世界の決まり（G9 の立たない条件と森の濃さ）と、植生の干渉の検査（CHK-11）。置き場所は PCG が決める（EvsPcgVegetation。DEC-288）。
// 仕様：仕様書/実装仕様/M1_レベルエディター/03_生成規則.md「G9 植生」、04_自動整合と検査.md の CHK-11。

namespace
{
	FORCEINLINE double EvsVegSmoothStep01(double T)
	{
		T = FMath::Clamp(T, 0.0, 1.0);
		return T * T * (3.0 - 2.0 * T);
	}

	// 立たない理由。None は「立ってよい」。
	enum class EEvsVegWhy : uint8
	{
		None,
		Sea,
		Town,
		Protect,
		Dungeon,
		Building,
		Highway,
		River,
		Height,
		Slope,
		Landslide,
		Barrier,
		Pass,
	};

	const TCHAR* EvsVegWhyText(EEvsVegWhy Why)
	{
		switch (Why)
		{
		case EEvsVegWhy::Sea:		return TEXT("海（水面より低い所、または海・湖の分類）");
		case EEvsVegWhy::Town:		return TEXT("町の範囲（半径 + 10m 以内）");
		case EEvsVegWhy::Protect:	return TEXT("植生を禁じた保護範囲");
		case EEvsVegWhy::Dungeon:	return TEXT("ダンジョンの並びの範囲（DEC-290）");
		case EEvsVegWhy::Building:	return TEXT("建物の底面から 3m 以内");
		case EEvsVegWhy::Highway:	return TEXT("街道の中心線から 幅/2 + 4m 以内");
		case EEvsVegWhy::River:		return TEXT("川の中心線から 幅/2 + 2m 以内");
		case EEvsVegWhy::Height:	return TEXT("高さ 500m 以上");
		case EEvsVegWhy::Slope:		return TEXT("勾配 35% 超");
		case EEvsVegWhy::Landslide:	return TEXT("山崩れの小山の上（DEC-316）");
		case EEvsVegWhy::Barrier:	return TEXT("倒木・大岩の列から 2m 以内（DEC-317）");
		case EEvsVegWhy::Pass:		return TEXT("峠の中心線から 幅/2 + 2m 以内（DEC-468）");
		default:					return TEXT("");
		}
	}

	struct FEvsVegForest
	{
		double Cx = 0.0;
		double Cy = 0.0;
		double CosYaw = 1.0;
		double SinYaw = 0.0;
		double InvRx = 1.0;
		double InvRy = 1.0;
		double Density = 0.0;
		double Bound2 = 0.0;	// 外接円の半径の 2 乗（これより遠ければ楕円の外）
	};

	// 線分（街道・川の中心線）。Limit 以内なら立てない。
	struct FEvsVegSeg
	{
		FVector2D A = FVector2D::ZeroVector;
		FVector2D B = FVector2D::ZeroVector;
		double Limit = 0.0;
		EEvsVegWhy Why = EEvsVegWhy::None;
	};

	struct FEvsVegBox
	{
		FVector2D Center = FVector2D::ZeroVector;
		FVector2D Axis = FVector2D(1.0, 0.0);
		FVector2D Perp = FVector2D(0.0, 1.0);
		double HalfU = 0.0;	// 奥行 / 2（正面の向き）
		double HalfV = 0.0;	// 幅 / 2
	};

	struct FEvsVegProtect
	{
		const TArray<FVector2D>* Polygon = nullptr;
		FVector2D Min = FVector2D::ZeroVector;
		FVector2D Max = FVector2D::ZeroVector;
	};

	double EvsVegDistSqToSegment(const FVector2D& P, const FVector2D& A, const FVector2D& B)
	{
		const FVector2D AB = B - A;
		const double Len2 = AB.SizeSquared();
		double T = 0.0;
		if (Len2 > 1e-12)
		{
			T = FMath::Clamp(FVector2D::DotProduct(P - A, AB) / Len2, 0.0, 1.0);
		}
		return FVector2D::DistSquared(P, A + AB * T);
	}

	bool EvsVegPointInPolygon(const FVector2D& P, const TArray<FVector2D>& Poly)
	{
		bool bInside = false;
		const int32 Count = Poly.Num();
		for (int32 I = 0, J = Count - 1; I < Count; J = I++)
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

	// 計算の道具。町・街道・川・建物・保護範囲を持ち、点が「立たない条件」に当たるかを答える。
	// 街道・川・建物は 64m の升目へ登録し、点のある升目だけを調べる。
	class FEvsVegContext
	{
	public:
		FEvsVegContext(const FEvsWorldDoc& InDoc, const FEvsGenPlan& InPlan, const FEvsGenTerrain& InTerrain);

		EEvsVegWhy Reason(const FVector2D& P) const;
		double HalfM() const { return Half; }
		double KeepProbability(const FVector2D& P, uint8 Kind) const;
		double HeightM(const FVector2D& P) const { return Terrain.HeightM(P.X, P.Y); }

	private:
		static constexpr double GridM = 64.0;

		int32 CellIndex(double X, double Y) const;
		void RegisterBox(int32 Index, const FVector2D& Min, const FVector2D& Max, TArray<TArray<int32>>& Cells) const;
		// 森の内側か。内側なら OutValue に「density × S(1 − d)」の最大（地図画像の世界は【暫定】の値）を入れる。
		bool ForestValue(double X, double Y, bool bNeedValue, double& OutValue) const;
		EEvsTerrainClass MaskClassAt(double X, double Y) const;
		bool GeometryBlocks(const FVector2D& P, EEvsVegWhy& OutWhy) const;

		const FEvsWorldDoc& Doc;
		const FEvsGenPlan& Plan;
		const FEvsGenTerrain& Terrain;
		double Half = 0.0;

		TArray<FEvsVegForest> Forests;
		TArray<FVector2D> BarrierPairs;	// 倒木・大岩の列の線分（DEC-317）
		const FEvsTerrainMask* Mask = nullptr;
		double MaskCellX = 1.0;
		double MaskCellY = 1.0;
		double SeaLevelM = 0.0;

		int32 GridN = 1;
		TArray<FEvsVegSeg> Segs;
		TArray<TArray<int32>> SegCells;
		TArray<FEvsVegBox> Boxes;
		TArray<TArray<int32>> BoxCells;
		TArray<FEvsVegProtect> Protects;
		TArray<FBox2D> DungeonBoxes;	// ダンジョンの並び全体の長方形（DEC-290）
	};

	FEvsVegContext::FEvsVegContext(const FEvsWorldDoc& InDoc, const FEvsGenPlan& InPlan, const FEvsGenTerrain& InTerrain)
		: Doc(InDoc)
		, Plan(InPlan)
		, Terrain(InTerrain)
	{
		Half = Doc.World.SizeM * 0.5;
		SeaLevelM = Doc.Terrain.SeaLevelM;
		for (const FEvsBarrierDef& Barrier : Doc.Sketch.Barriers)
		{
			EvsBarrier::AppendSegments(Barrier, BarrierPairs);
		}

		for (const FEvsForestDef& Def : Doc.Sketch.Forests)
		{
			FEvsVegForest F;
			F.Cx = Def.Center.X;
			F.Cy = Def.Center.Y;
			const double Rad = FMath::DegreesToRadians(Def.YawDeg);
			F.CosYaw = FMath::Cos(Rad);
			F.SinYaw = FMath::Sin(Rad);
			const double Rx = FMath::Max(1.0, Def.RadiusM.X);
			const double Ry = FMath::Max(1.0, Def.RadiusM.Y);
			F.InvRx = 1.0 / Rx;
			F.InvRy = 1.0 / Ry;
			F.Density = Def.Density;
			F.Bound2 = FMath::Square(FMath::Max(Rx, Ry));
			Forests.Add(F);
		}

		if (Doc.TerrainMaskData.IsValid() && Doc.TerrainMaskData->Width > 0 && Doc.TerrainMaskData->Height > 0)
		{
			Mask = Doc.TerrainMaskData.Get();
			MaskCellX = Doc.World.SizeM / Mask->Width;
			MaskCellY = Doc.World.SizeM / Mask->Height;
		}

		GridN = FMath::Max(1, FMath::CeilToInt32(Doc.World.SizeM / GridM) + 1);
		SegCells.SetNum(GridN * GridN);
		BoxCells.SetNum(GridN * GridN);

		const auto AddStrips = [this](const TArray<FEvsGenStrip>& Strips, double Margin, EEvsVegWhy Why)
		{
			for (const FEvsGenStrip& Strip : Strips)
			{
				const double Limit = Strip.WidthM * 0.5 + Margin;
				for (int32 I = 0; I + 1 < Strip.PointsM.Num(); ++I)
				{
					FEvsVegSeg Seg;
					Seg.A = Strip.PointsM[I];
					Seg.B = Strip.PointsM[I + 1];
					Seg.Limit = Limit;
					Seg.Why = Why;
					const int32 Index = Segs.Add(Seg);
					RegisterBox(Index, FVector2D(FMath::Min(Seg.A.X, Seg.B.X) - Limit, FMath::Min(Seg.A.Y, Seg.B.Y) - Limit),
						FVector2D(FMath::Max(Seg.A.X, Seg.B.X) + Limit, FMath::Max(Seg.A.Y, Seg.B.Y) + Limit), SegCells);
				}
			}
		};
		AddStrips(Plan.Highways, EvsVegetation::HighwayMarginM, EEvsVegWhy::Highway);
		// 峠（DEC-468）。通り道の真ん中に木が立って、通れなくならないように。
		TArray<FEvsGenStrip> PassStrips;
		for (const FEvsPassShape& Pass : Plan.Passes)
		{
			FEvsGenStrip& Strip = PassStrips.AddDefaulted_GetRef();
			Strip.WidthM = Pass.HalfWidthM * 2.0;
			Strip.PointsM = Pass.PointsM;
		}
		AddStrips(PassStrips, EvsVegetation::RiverMarginM, EEvsVegWhy::Pass);
		for (const FEvsGenRiver& River : Plan.Rivers)
		{
			const double Limit = River.WidthM * 0.5 + EvsVegetation::RiverMarginM;
			for (int32 I = 0; I + 1 < River.PointsM.Num(); ++I)
			{
				FEvsVegSeg Seg;
				Seg.A = River.PointsM[I];
				Seg.B = River.PointsM[I + 1];
				Seg.Limit = Limit;
				Seg.Why = EEvsVegWhy::River;
				const int32 Index = Segs.Add(Seg);
				RegisterBox(Index, FVector2D(FMath::Min(Seg.A.X, Seg.B.X) - Limit, FMath::Min(Seg.A.Y, Seg.B.Y) - Limit),
					FVector2D(FMath::Max(Seg.A.X, Seg.B.X) + Limit, FMath::Max(Seg.A.Y, Seg.B.Y) + Limit), SegCells);
			}
		}

		for (const FEvsGenBuilding& Building : Plan.Buildings)
		{
			FEvsVegBox Box;
			const double Rad = FMath::DegreesToRadians(Building.WorldYawDeg);
			Box.Center = Building.WorldPosM;
			Box.Axis = FVector2D(FMath::Cos(Rad), FMath::Sin(Rad));
			Box.Perp = FVector2D(-Box.Axis.Y, Box.Axis.X);
			Box.HalfU = Building.SizeM.X * 0.5;	// SizeM は（奥行, 幅, 高さ）
			Box.HalfV = Building.SizeM.Y * 0.5;
			const int32 Index = Boxes.Add(Box);
			const double R = FMath::Sqrt(Box.HalfU * Box.HalfU + Box.HalfV * Box.HalfV) + EvsVegetation::BuildingMarginM;
			RegisterBox(Index, Box.Center - FVector2D(R, R), Box.Center + FVector2D(R, R), BoxCells);
		}

		for (const FEvsProtectArea& Area : Doc.Protect.Areas)
		{
			if (!Area.NoVegetation || Area.Polygon.Num() < 3)
			{
				continue;
			}
			FEvsVegProtect Protect;
			Protect.Polygon = &Area.Polygon;
			Protect.Min = Area.Polygon[0];
			Protect.Max = Area.Polygon[0];
			for (const FVector2D& Point : Area.Polygon)
			{
				Protect.Min = FVector2D(FMath::Min(Protect.Min.X, Point.X), FMath::Min(Protect.Min.Y, Point.Y));
				Protect.Max = FVector2D(FMath::Max(Protect.Max.X, Point.X), FMath::Max(Protect.Max.Y, Point.Y));
			}
			Protects.Add(Protect);
		}
		for (const FEvsWorldDungeon& Dungeon : Doc.Dungeons.Dungeons)
		{
			const FVector2D Center = EvsDungeon::BoundsCenterM(Dungeon.Layout);
			const FVector2D HalfSize = EvsDungeon::BoundsHalfSizeM(Dungeon.Layout);
			DungeonBoxes.Add(FBox2D(Center - HalfSize, Center + HalfSize));
		}
	}

	int32 FEvsVegContext::CellIndex(double X, double Y) const
	{
		const int32 IX = FMath::Clamp(FMath::FloorToInt32((X + Half) / GridM), 0, GridN - 1);
		const int32 IY = FMath::Clamp(FMath::FloorToInt32((Y + Half) / GridM), 0, GridN - 1);
		return IX * GridN + IY;
	}

	void FEvsVegContext::RegisterBox(int32 Index, const FVector2D& Min, const FVector2D& Max, TArray<TArray<int32>>& Cells) const
	{
		const int32 X0 = FMath::Clamp(FMath::FloorToInt32((Min.X + Half) / GridM), 0, GridN - 1);
		const int32 X1 = FMath::Clamp(FMath::FloorToInt32((Max.X + Half) / GridM), 0, GridN - 1);
		const int32 Y0 = FMath::Clamp(FMath::FloorToInt32((Min.Y + Half) / GridM), 0, GridN - 1);
		const int32 Y1 = FMath::Clamp(FMath::FloorToInt32((Max.Y + Half) / GridM), 0, GridN - 1);
		// 世界の外にだけある物は、端の升目へ寄せない。
		if (Max.X < -Half || Min.X > Half + GridM || Max.Y < -Half || Min.Y > Half + GridM)
		{
			return;
		}
		for (int32 IX = X0; IX <= X1; ++IX)
		{
			for (int32 IY = Y0; IY <= Y1; ++IY)
			{
				Cells[IX * GridN + IY].Add(Index);
			}
		}
	}

	EEvsTerrainClass FEvsVegContext::MaskClassAt(double X, double Y) const
	{
		if (Mask == nullptr)
		{
			return EEvsTerrainClass::Unknown;
		}
		// 画素の式は FEvsMaskTerrain::Bilinear と同じ（行 0 が北 = +X、列 0 が西 = -Y）。
		const int32 PX = FMath::FloorToInt32((Y + Half) / MaskCellX);
		const int32 PY = FMath::FloorToInt32((Half - X) / MaskCellY);
		return Mask->Get(PX, PY);
	}

	bool FEvsVegContext::ForestValue(double X, double Y, bool bNeedValue, double& OutValue) const
	{
		bool bInside = false;
		OutValue = 0.0;
		for (const FEvsVegForest& F : Forests)
		{
			const double DX = X - F.Cx;
			const double DY = Y - F.Cy;
			if (DX * DX + DY * DY >= F.Bound2)
			{
				continue;
			}
			const double LX = (DX * F.CosYaw + DY * F.SinYaw) * F.InvRx;
			const double LY = (-DX * F.SinYaw + DY * F.CosYaw) * F.InvRy;
			const double D = FMath::Sqrt(LX * LX + LY * LY);
			if (D < 1.0)
			{
				bInside = true;
				OutValue = FMath::Max(OutValue, F.Density * EvsVegSmoothStep01(1.0 - D));
			}
		}
		if (Mask != nullptr && MaskClassAt(X, Y) == EEvsTerrainClass::Forest)
		{
			bInside = true;
			if (bNeedValue)
			{
				// 【暫定】分類が Forest の点は密度 0.8 の森。縁は、周り 8 方向（画素 2 つ分の距離）の Forest の割合で近似する。
				static const double Dirs[8][2] = { { 1, 0 }, { 0.7071067811865476, 0.7071067811865476 }, { 0, 1 }, { -0.7071067811865476, 0.7071067811865476 },
					{ -1, 0 }, { -0.7071067811865476, -0.7071067811865476 }, { 0, -1 }, { 0.7071067811865476, -0.7071067811865476 } };
				const double RingM = 2.0 * FMath::Max(MaskCellX, MaskCellY);
				int32 ForestCount = 0;
				for (const double (&Dir)[2] : Dirs)
				{
					ForestCount += (MaskClassAt(X + Dir[0] * RingM, Y + Dir[1] * RingM) == EEvsTerrainClass::Forest) ? 1 : 0;
				}
				OutValue = FMath::Max(OutValue, EvsVegetation::MaskForestDensity * EvsVegSmoothStep01(static_cast<double>(ForestCount) / 8.0));
			}
		}
		return bInside;
	}

	// 高さ以外の条件（海の分類・町・保護範囲・建物・街道・川）。
	bool FEvsVegContext::GeometryBlocks(const FVector2D& P, EEvsVegWhy& OutWhy) const
	{
		if (Mask != nullptr)
		{
			const EEvsTerrainClass Class = MaskClassAt(P.X, P.Y);
			if (Class == EEvsTerrainClass::Sea || Class == EEvsTerrainClass::Lake)
			{
				OutWhy = EEvsVegWhy::Sea;
				return true;
			}
		}
		// 山崩れの小山の上には草木を置かない（崩れたばかりの土と岩。大岩は別に置く。DEC-316）。
		for (const FEvsLandslideDef& Landslide : Terrain.GetBase().GetLandslides())
		{
			if (FVector2D::DistSquared(P, Landslide.Center) < Landslide.RadiusM * Landslide.RadiusM)
			{
				OutWhy = EEvsVegWhy::Landslide;
				return true;
			}
		}
		// 倒木・大岩の列のそばには草木を置かない（列の見た目と通れなさをはっきりさせる。DEC-317）。
		for (int32 Index = 0; Index + 1 < BarrierPairs.Num(); Index += 2)
		{
			if (FMath::PointDistToSegment(FVector(P, 0.0), FVector(BarrierPairs[Index], 0.0), FVector(BarrierPairs[Index + 1], 0.0)) < EvsBarrier::HalfThicknessM + 2.0)
			{
				OutWhy = EEvsVegWhy::Barrier;
				return true;
			}
		}
		// 湖は、地形の高さと同じゆがめた位置で読む（分類の画素だけで見ると、ゆがんだ湖の上に木が残った。DEC-315）。
		if (const FEvsMaskTerrain* MaskTerrain = Terrain.GetBase().GetMaskTerrain(); MaskTerrain && MaskTerrain->IsLakeAt(P.X, P.Y))
		{
			OutWhy = EEvsVegWhy::Sea;
			return true;
		}
		for (const FEvsGenTownPad& Pad : Plan.Pads)
		{
			const double Limit = Pad.RadiusM + EvsVegetation::TownMarginM;
			if (FVector2D::DistSquared(P, Pad.CenterM) <= Limit * Limit)
			{
				OutWhy = EEvsVegWhy::Town;
				return true;
			}
		}
		for (const FEvsVegProtect& Protect : Protects)
		{
			if (P.X >= Protect.Min.X && P.X <= Protect.Max.X && P.Y >= Protect.Min.Y && P.Y <= Protect.Max.Y && EvsVegPointInPolygon(P, *Protect.Polygon))
			{
				OutWhy = EEvsVegWhy::Protect;
				return true;
			}
		}
		for (const FBox2D& Box : DungeonBoxes)
		{
			if (Box.IsInside(P))
			{
				OutWhy = EEvsVegWhy::Dungeon;
				return true;
			}
		}
		const int32 Cell = CellIndex(P.X, P.Y);
		for (const int32 BoxIndex : BoxCells[Cell])
		{
			const FEvsVegBox& Box = Boxes[BoxIndex];
			const FVector2D D = P - Box.Center;
			const double U = FMath::Max(0.0, FMath::Abs(FVector2D::DotProduct(D, Box.Axis)) - Box.HalfU);
			const double V = FMath::Max(0.0, FMath::Abs(FVector2D::DotProduct(D, Box.Perp)) - Box.HalfV);
			if (U * U + V * V <= EvsVegetation::BuildingMarginM * EvsVegetation::BuildingMarginM)
			{
				OutWhy = EEvsVegWhy::Building;
				return true;
			}
		}
		for (const int32 SegIndex : SegCells[Cell])
		{
			const FEvsVegSeg& Seg = Segs[SegIndex];
			if (EvsVegDistSqToSegment(P, Seg.A, Seg.B) <= Seg.Limit * Seg.Limit)
			{
				OutWhy = Seg.Why;
				return true;
			}
		}
		return false;
	}

	EEvsVegWhy FEvsVegContext::Reason(const FVector2D& P) const
	{
		EEvsVegWhy Why = EEvsVegWhy::None;
		if (GeometryBlocks(P, Why))
		{
			return Why;
		}
		const double H = Terrain.HeightM(P.X, P.Y);
		if (H < SeaLevelM)
		{
			return EEvsVegWhy::Sea;
		}
		if (H >= EvsVegetation::MaxHeightM)
		{
			return EEvsVegWhy::Height;
		}
		// 勾配：1m 離れた中央差分の大きさ。
		const double GX = (Terrain.HeightM(P.X + 1.0, P.Y) - Terrain.HeightM(P.X - 1.0, P.Y)) * 0.5;
		const double GY = (Terrain.HeightM(P.X, P.Y + 1.0) - Terrain.HeightM(P.X, P.Y - 1.0)) * 0.5;
		if (FMath::Sqrt(GX * GX + GY * GY) > EvsVegetation::MaxSlope)
		{
			return EEvsVegWhy::Slope;
		}
		return EEvsVegWhy::None;
	}

	double FEvsVegContext::KeepProbability(const FVector2D& P, uint8 Kind) const
	{
		const EvsVegetation::FKindRule& Rule = EvsVegetation::KindRule(Kind);
		double ForestDensityValue = 0.0;
		const bool bInForest = ForestValue(P.X, P.Y, Kind == EvsVegetation::KindTree, ForestDensityValue);
		if (Kind == EvsVegetation::KindTree)
		{
			return bInForest ? FMath::Max(ForestDensityValue, Rule.OutsideProbability) : Rule.OutsideProbability;	// 森の縁で森の外より薄くしない（DEC-126）
		}
		return bInForest ? Rule.InsideProbability : Rule.OutsideProbability;
	}

}

const EvsVegetation::FKindRule& EvsVegetation::KindRule(uint8 Kind)
{
	// 木と低木は G9 の値。小物は【仮】（利用者の決定 2026-12-08。原作の資料に無い）。
	static const FKindRule Rules[KindCount] = {
		{ TreeCellM, 0.0, OutsideTreeProbability, 0.8, 1.3 },
		{ ShrubCellM, InsideShrubProbability, OutsideShrubProbability, 0.7, 1.2 },
		{ 8.0, 0.04, 0.02, 0.6, 1.4 },
		{ 10.0, 0.05, 0.0, 0.8, 1.2 },
		{ 3.0, 0.20, 0.03, 0.7, 1.3 },
	};
	return Rules[FMath::Clamp<int32>(Kind, 0, KindCount - 1)];
}

const TCHAR* EvsVegetation::KindName(uint8 Kind)
{
	switch (Kind)
	{
	case KindTree: return TEXT("木");
	case KindShrub: return TEXT("低木");
	case KindRock: return TEXT("岩");
	case KindLog: return TEXT("倒木");
	case KindGroundPlant: return TEXT("下草");
	default: return TEXT("植生");
	}
}

struct EvsVegetation::FRules::FImpl
{
	FImpl(const FEvsWorldDoc& Doc, const FEvsGenPlan& Plan, const FEvsGenTerrain& Terrain) : Context(Doc, Plan, Terrain) {}
	FEvsVegContext Context;
};

EvsVegetation::FRules::FRules(const FEvsWorldDoc& Doc, const FEvsGenPlan& Plan, const FEvsGenTerrain& Terrain)
	: Impl(MakeUnique<FImpl>(Doc, Plan, Terrain))
{
}

EvsVegetation::FRules::~FRules() = default;

TArray<FEvsVegInstance> EvsVegetation::LandslideBoulders(const FEvsLandslideDef& Landslide, int64 WorldSeed)
{
	// 大岩は小山の中心から半径の 7 割までに、種で決まる位置に置く（同じ世界と山崩れなら、毎回同じ）。
	TArray<FEvsVegInstance> Out;
	FRandomStream Random(static_cast<int32>(HashCombine(GetTypeHash(WorldSeed), GetTypeHash(Landslide.Id))));
	for (int32 Index = 0; Index < Landslide.Boulders; ++Index)
	{
		const double Angle = Random.FRandRange(0.0, 2.0 * UE_DOUBLE_PI);
		const double Dist = Landslide.RadiusM * 0.7 * FMath::Sqrt(Random.FRand());
		FEvsVegInstance Rock;
		Rock.PosM = Landslide.Center + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Dist;
		Rock.YawDeg = Random.FRandRange(0.0, 360.0);
		Rock.Scale = Random.FRandRange(BoulderScaleMin, BoulderScaleMax);
		Rock.Kind = KindRock;
		Out.Add(Rock);
	}
	return Out;
}

TArray<FEvsVegInstance> EvsVegetation::BarrierPieces(const FEvsBarrierDef& Barrier, int64 WorldSeed)
{
	// 線に沿って BarrierSpacingM ごとに 1 つ。大岩は向きも大きさも種で散らし、倒木は線の向きにそろえる（DEC-317）。
	TArray<FEvsVegInstance> Out;
	TArray<FVector2D> Pairs;
	EvsBarrier::AppendSegments(Barrier, Pairs);
	const bool bLog = Barrier.Kind == TEXT("log");
	FRandomStream Random(static_cast<int32>(HashCombine(GetTypeHash(WorldSeed), GetTypeHash(Barrier.Id))));
	for (int32 Index = 0; Index + 1 < Pairs.Num(); Index += 2)
	{
		const FVector2D A = Pairs[Index];
		const FVector2D B = Pairs[Index + 1];
		const double Length = FVector2D::Distance(A, B);
		const int32 Steps = FMath::Max(1, FMath::CeilToInt32(Length / BarrierSpacingM));
		const double AlongDeg = FMath::RadiansToDegrees(FMath::Atan2(B.Y - A.Y, B.X - A.X));
		for (int32 Step = 0; Step < Steps; ++Step)
		{
			FEvsVegInstance Piece;
			Piece.PosM = FMath::Lerp(A, B, (Step + 0.5) / Steps);
			Piece.Kind = bLog ? KindLog : KindRock;
			Piece.YawDeg = bLog ? AlongDeg + Random.FRandRange(-8.0, 8.0) : Random.FRandRange(0.0, 360.0);
			Piece.Scale = Random.FRandRange(BarrierScaleMin, BarrierScaleMax);
			Out.Add(Piece);
		}
	}
	return Out;
}

FString EvsVegetation::FRules::BlockReason(const FVector2D& PosM) const
{
	const EEvsVegWhy Why = Impl->Context.Reason(PosM);
	return Why == EEvsVegWhy::None ? FString() : FString(EvsVegWhyText(Why));
}

double EvsVegetation::FRules::KeepProbability(const FVector2D& PosM, uint8 Kind) const
{
	return Impl->Context.KeepProbability(PosM, Kind);
}

double EvsVegetation::FRules::HeightM(const FVector2D& PosM) const
{
	return Impl->Context.HeightM(PosM);
}

double EvsVegetation::FRules::WorldHalfM() const
{
	return Impl->Context.HalfM();
}

TArray<FString> EvsVegetation::FindViolations(const FEvsWorldDoc& Doc, const FEvsGenPlan& Plan, const FEvsGenTerrain& Terrain, const FEvsVegetation& Veg, int32 MaxReports)
{
	TArray<FString> Reports;
	const FEvsVegContext Context(Doc, Plan, Terrain);

	TArray<FIntPoint> Keys;
	Veg.Tiles.GetKeys(Keys);
	Keys.Sort([](const FIntPoint& A, const FIntPoint& B) { return A.X != B.X ? A.X < B.X : A.Y < B.Y; });

	int32 Total = 0;
	for (const FIntPoint& Key : Keys)
	{
		for (const FEvsVegInstance& Instance : Veg.Tiles[Key])
		{
			const EEvsVegWhy Why = Context.Reason(Instance.PosM);
			if (Why == EEvsVegWhy::None)
			{
				continue;
			}
			++Total;
			if (Reports.Num() < MaxReports)
			{
				Reports.Add(FString::Printf(TEXT("植生が立たない範囲にある：%s（%.2f, %.2f）が %s に入っている（タイル %d, %d）"),
					KindName(Instance.Kind), Instance.PosM.X, Instance.PosM.Y, EvsVegWhyText(Why), Key.X, Key.Y));
			}
		}
	}
	if (Total > Reports.Num())
	{
		Reports.Add(FString::Printf(TEXT("植生が立たない範囲にある：ほか %d 件"), Total - Reports.Num()));
	}
	return Reports;
}

TArray<FString> EvsVegetation::FindViolations(const FEvsWorldDoc& Doc, const FEvsGenPlan& Plan, const FEvsVegetation& Veg, int32 MaxReports)
{
	const FEvsGenTerrain Terrain(Doc.MakeTerrainSampler(), Plan);
	return FindViolations(Doc, Plan, Terrain, Veg, MaxReports);
}
