// 歩行格子（G8）。仕様は 03_生成規則.md の「G8 歩行格子」。
#include "EvsWalkGrid.h"

namespace
{
	// 升目の印。
	constexpr uint8 EvsWalkCovered = 1;	// 作る範囲の内側
	constexpr uint8 EvsWalkRaw = 2;		// 縮める前に歩ける（範囲内・勾配が緩い・水面下でない・建物の底面でない）
	constexpr uint8 EvsWalkWalk = 4;	// 縮めた後も歩ける
	constexpr uint8 EvsWalkWater = 8;	// 川の水面下
	constexpr uint8 EvsWalkBuilding = 16;	// 建物の底面に重なる
	constexpr uint8 EvsWalkSteep = 32;	// 勾配が急

	constexpr int32 EvsWalkTileShift = 6;
	constexpr int32 EvsWalkTileSize = 1 << EvsWalkTileShift;	// 64
	constexpr int32 EvsWalkTileMask = EvsWalkTileSize - 1;
	constexpr int32 EvsWalkTileCells = EvsWalkTileSize * EvsWalkTileSize;
	constexpr int32 EvsWalkHaloStride = EvsWalkTileSize + 2;	// 高さの表（周りに 1 升目ずつ余分）

	int64 EvsWalkTileKey(int32 TX, int32 TY)
	{
		return (static_cast<int64>(static_cast<uint32>(TX)) << 32) | static_cast<int64>(static_cast<uint32>(TY));
	}

	int32 EvsWalkLocalIndex(int32 IX, int32 IY)
	{
		return ((IY & EvsWalkTileMask) << EvsWalkTileShift) | (IX & EvsWalkTileMask);
	}

	double EvsWalkSegDistSq(const FVector2D& P, const FVector2D& A, const FVector2D& B)
	{
		const FVector2D AB = B - A;
		const double L2 = AB.SizeSquared();
		const double T = L2 > 1e-12 ? FMath::Clamp(FVector2D::DotProduct(P - A, AB) / L2, 0.0, 1.0) : 0.0;
		return (P - (A + AB * T)).SizeSquared();
	}

	// 折れ線から Radius 以内（升目の中心で測る）の升目を、決まった順で巡る。同じ升目を重ねて巡ることがある。
	template <typename FuncType>
	void EvsWalkForCellsNearPolyline(const TArray<FVector2D>& Points, double Radius, FuncType&& Func)
	{
		if (Points.Num() == 0)
		{
			return;
		}
		const double R2 = Radius * Radius;
		const int32 Segments = FMath::Max(1, Points.Num() - 1);
		for (int32 Index = 0; Index < Segments; ++Index)
		{
			const FVector2D A = Points[Index];
			const FVector2D B = Points.Num() > 1 ? Points[Index + 1] : Points[Index];
			const int32 X0 = FMath::FloorToInt32(FMath::Min(A.X, B.X) - Radius);
			const int32 X1 = FMath::FloorToInt32(FMath::Max(A.X, B.X) + Radius);
			const int32 Y0 = FMath::FloorToInt32(FMath::Min(A.Y, B.Y) - Radius);
			const int32 Y1 = FMath::FloorToInt32(FMath::Max(A.Y, B.Y) + Radius);
			for (int32 IY = Y0; IY <= Y1; ++IY)
			{
				for (int32 IX = X0; IX <= X1; ++IX)
				{
					if (EvsWalkSegDistSq(FVector2D(IX + 0.5, IY + 0.5), A, B) <= R2)
					{
						Func(IX, IY);
					}
				}
			}
		}
	}

	// 向き付きの長方形（中心 P、軸 U と V、半分の長さ HU・HV）と、升目（1m の正方形）が重なるか。接するだけなら重ならない。
	bool EvsWalkCellOverlapsBox(int32 IX, int32 IY, const FVector2D& P, const FVector2D& U, const FVector2D& V, double HU, double HV)
	{
		constexpr double Eps = 1e-9;
		const FVector2D D(IX + 0.5 - P.X, IY + 0.5 - P.Y);
		// 世界の軸
		if (FMath::Abs(D.X) >= 0.5 + HU * FMath::Abs(U.X) + HV * FMath::Abs(V.X) - Eps)
		{
			return false;
		}
		if (FMath::Abs(D.Y) >= 0.5 + HU * FMath::Abs(U.Y) + HV * FMath::Abs(V.Y) - Eps)
		{
			return false;
		}
		// 長方形の軸
		if (FMath::Abs(FVector2D::DotProduct(D, U)) >= HU + 0.5 * (FMath::Abs(U.X) + FMath::Abs(U.Y)) - Eps)
		{
			return false;
		}
		if (FMath::Abs(FVector2D::DotProduct(D, V)) >= HV + 0.5 * (FMath::Abs(V.X) + FMath::Abs(V.Y)) - Eps)
		{
			return false;
		}
		return true;
	}

	// 辺を合わせるための素集合。小さい番号を代表にするので、順序によらず結果が決まる。
	struct FEvsWalkUnionFind
	{
		TArray<int32> Parent;

		void Init(int32 Count)
		{
			Parent.SetNumUninitialized(Count);
			for (int32 Index = 0; Index < Count; ++Index)
			{
				Parent[Index] = Index;
			}
		}
		int32 Find(int32 Index)
		{
			while (Parent[Index] != Index)
			{
				Parent[Index] = Parent[Parent[Index]];
				Index = Parent[Index];
			}
			return Index;
		}
		void Union(int32 A, int32 B)
		{
			A = Find(A);
			B = Find(B);
			if (A == B)
			{
				return;
			}
			if (A < B)
			{
				Parent[B] = A;
			}
			else
			{
				Parent[A] = B;
			}
		}
	};

	// 作る側。板の探索は直前の板を覚えて速くする。
	struct FEvsWalkBuilder
	{
		FEvsWalkGrid& G;
		bool bHasLast = false;
		int64 LastKey = 0;
		int32 LastIndex = INDEX_NONE;

		explicit FEvsWalkBuilder(FEvsWalkGrid& InGrid) : G(InGrid) {}

		int32 Lookup(int32 TX, int32 TY)
		{
			const int64 Key = EvsWalkTileKey(TX, TY);
			if (bHasLast && Key == LastKey)
			{
				return LastIndex;
			}
			const int32* Found = G.TileIndex.Find(Key);
			bHasLast = true;
			LastKey = Key;
			LastIndex = Found ? *Found : INDEX_NONE;
			return LastIndex;
		}

		int32 LookupOrAdd(int32 TX, int32 TY)
		{
			int32 Index = Lookup(TX, TY);
			if (Index == INDEX_NONE)
			{
				Index = G.Tiles.AddDefaulted();
				FEvsWalkGrid::FTile& Tile = G.Tiles[Index];
				Tile.TX = TX;
				Tile.TY = TY;
				Tile.Flags.SetNumZeroed(EvsWalkTileCells);
				G.TileIndex.Add(EvsWalkTileKey(TX, TY), Index);
				LastIndex = Index;
			}
			return Index;
		}

		void MarkCovered(int32 IX, int32 IY)
		{
			const int32 T = LookupOrAdd(IX >> EvsWalkTileShift, IY >> EvsWalkTileShift);
			G.Tiles[T].Flags[EvsWalkLocalIndex(IX, IY)] |= EvsWalkCovered;
		}

		// 既にある板の升目にだけ印を付ける。
		void MarkExisting(int32 IX, int32 IY, uint8 Flag)
		{
			const int32 T = Lookup(IX >> EvsWalkTileShift, IY >> EvsWalkTileShift);
			if (T != INDEX_NONE)
			{
				G.Tiles[T].Flags[EvsWalkLocalIndex(IX, IY)] |= Flag;
			}
		}

		// 板 T の局所 (LX, LY) から (DX, DY) だけ離れた升目が EvsWalkRaw か。板の外なら隣の板を探す。
		bool RawNeighbour(int32 T, int32 LX, int32 LY, int32 DX, int32 DY)
		{
			const int32 NX = LX + DX;
			const int32 NY = LY + DY;
			if (NX >= 0 && NX < EvsWalkTileSize && NY >= 0 && NY < EvsWalkTileSize)
			{
				return (G.Tiles[T].Flags[(NY << EvsWalkTileShift) | NX] & EvsWalkRaw) != 0;
			}
			const int32 TX = G.Tiles[T].TX + (NX < 0 ? -1 : (NX >= EvsWalkTileSize ? 1 : 0));
			const int32 TY = G.Tiles[T].TY + (NY < 0 ? -1 : (NY >= EvsWalkTileSize ? 1 : 0));
			const int32 NT = Lookup(TX, TY);
			if (NT == INDEX_NONE)
			{
				return false;
			}
			return (G.Tiles[NT].Flags[((NY & EvsWalkTileMask) << EvsWalkTileShift) | (NX & EvsWalkTileMask)] & EvsWalkRaw) != 0;
		}
	};

	// 辺を合わせる前の、歩ける升目の連結成分の番号（歩けなければ 0）。
	int32 EvsWalkRawLabelAt(const FEvsWalkGrid& Grid, int32 IX, int32 IY)
	{
		const int32 T = Grid.FindTileIndex(IX >> EvsWalkTileShift, IY >> EvsWalkTileShift);
		if (T == INDEX_NONE)
		{
			return 0;
		}
		const int32 Local = EvsWalkLocalIndex(IX, IY);
		const FEvsWalkGrid::FTile& Tile = Grid.Tiles[T];
		return (Tile.Flags[Local] & EvsWalkWalk) != 0 && Tile.Label.IsValidIndex(Local) ? Tile.Label[Local] : 0;
	}

	// 点に近い歩ける升目の、辺を合わせる前の成分の番号。寄せられなければ 0。
	int32 EvsWalkSnapLabel(const FEvsWalkGrid& Grid, const FVector2D& PointM, int32 RadiusCells)
	{
		FVector2D Center;
		if (!Grid.FindNearestWalkable(PointM, RadiusCells, Center))
		{
			return 0;
		}
		return EvsWalkRawLabelAt(Grid, FMath::FloorToInt32(Center.X), FMath::FloorToInt32(Center.Y));
	}

	int32 EvsWalkPlazaComponent(const FEvsWalkGrid& Grid, const FEvsTownDef* Town)
	{
		FVector2D Center;
		// 広場の点は計画の広場の中心（無ければ町の中心）を、近くの歩ける升目へ寄せたもの。
		const FVector2D* Plaza = Town ? Grid.PlazaCenters.Find(Town->Id) : nullptr;
		if (Town == nullptr || !Grid.FindNearestWalkable(Plaza ? *Plaza : Town->Center, EvsWalkGrid::PlazaSnapCells, Center))
		{
			return -1;
		}
		return Grid.ComponentAt(Center);
	}
}

// ---- FEvsWalkGrid の問い合わせ ----

int32 FEvsWalkGrid::FindTileIndex(int32 TX, int32 TY) const
{
	const int32* Found = TileIndex.Find(EvsWalkTileKey(TX, TY));
	return Found ? *Found : INDEX_NONE;
}

uint8 FEvsWalkGrid::FlagsAtCell(int32 IX, int32 IY) const
{
	const int32 T = FindTileIndex(IX >> EvsWalkTileShift, IY >> EvsWalkTileShift);
	return T == INDEX_NONE ? 0 : Tiles[T].Flags[EvsWalkLocalIndex(IX, IY)];
}

int32 FEvsWalkGrid::ComponentAtCell(int32 IX, int32 IY) const
{
	const int32 Label = EvsWalkRawLabelAt(*this, IX, IY);
	return Label > 0 && ComponentRoot.IsValidIndex(Label) ? ComponentRoot[Label] : -1;
}

bool FEvsWalkGrid::IsWalkable(FVector2D PointM) const
{
	return (FlagsAtCell(FMath::FloorToInt32(PointM.X), FMath::FloorToInt32(PointM.Y)) & EvsWalkWalk) != 0;
}

int32 FEvsWalkGrid::ComponentAt(FVector2D PointM) const
{
	return ComponentAtCell(FMath::FloorToInt32(PointM.X), FMath::FloorToInt32(PointM.Y));
}

bool FEvsWalkGrid::Reachable(FVector2D FromM, FVector2D ToM) const
{
	const int32 A = ComponentAt(FromM);
	return A >= 0 && A == ComponentAt(ToM);
}

bool FEvsWalkGrid::RoomReachable(const FString& BuildingId, FVector2D FromM) const
{
	const int32* Index = RoomIndex.Find(BuildingId);
	if (Index == nullptr)
	{
		return false;
	}
	const FRoom& Room = Rooms[*Index];
	const int32 From = ComponentAt(FromM);
	return Room.bLinked && From >= 0 && ComponentRoot.IsValidIndex(Room.Label) && ComponentRoot[Room.Label] == From;
}

bool FEvsWalkGrid::FindNearestWalkable(FVector2D PointM, int32 RadiusCells, FVector2D& OutCenterM) const
{
	const int32 CX = FMath::FloorToInt32(PointM.X);
	const int32 CY = FMath::FloorToInt32(PointM.Y);
	double BestSq = TNumericLimits<double>::Max();
	bool bFound = false;
	for (int32 IY = CY - RadiusCells; IY <= CY + RadiusCells; ++IY)
	{
		for (int32 IX = CX - RadiusCells; IX <= CX + RadiusCells; ++IX)
		{
			if ((FlagsAtCell(IX, IY) & EvsWalkWalk) == 0)
			{
				continue;
			}
			const double Sq = FVector2D::DistSquared(FVector2D(IX + 0.5, IY + 0.5), PointM);
			if (Sq < BestSq)	// 同じ距離なら先に見つけた（y、x の小さい）方を残す
			{
				BestSq = Sq;
				OutCenterM = FVector2D(IX + 0.5, IY + 0.5);
				bFound = true;
			}
		}
	}
	return bFound;
}

// ---- 作る ----

FEvsWalkGrid EvsWalkGrid::BuildWalkGrid(const FEvsWorldDoc& Doc, const FEvsGenPlan& Plan, const FEvsGenTerrain& Terrain)
{
	return BuildWalkGridWithHeight(Doc, Plan, [&Terrain](double X, double Y) { return Terrain.HeightM(X, Y); });
}

FEvsWalkGrid EvsWalkGrid::BuildWalkGridWithHeight(const FEvsWorldDoc& Doc, const FEvsGenPlan& Plan, TFunctionRef<double(double, double)> HeightM)
{
	FEvsWalkGrid Grid;
	FEvsWalkBuilder B(Grid);
	for (const FEvsGenPlaza& Plaza : Plan.Plazas)
	{
		Grid.PlazaCenters.Add(Plaza.TownId, Plaza.CenterM);
	}

	// 1. 作る範囲：町の円（半径 + 60m）と、街道の中心線から 30m 以内。
	for (const FEvsTownDef& Town : Doc.Towns)
	{
		const double R = Town.RadiusM + EvsWalkGrid::TownMarginM;
		const int32 Y0 = FMath::FloorToInt32(Town.Center.Y - R);
		const int32 Y1 = FMath::FloorToInt32(Town.Center.Y + R);
		for (int32 IY = Y0; IY <= Y1; ++IY)
		{
			const double DY = IY + 0.5 - Town.Center.Y;
			const double Rem = R * R - DY * DY;
			if (Rem < 0.0)
			{
				continue;
			}
			const double Half = FMath::Sqrt(Rem);
			const int32 X0 = FMath::CeilToInt32(Town.Center.X - Half - 0.5);
			const int32 X1 = FMath::FloorToInt32(Town.Center.X + Half - 0.5);
			for (int32 IX = X0; IX <= X1; ++IX)
			{
				B.MarkCovered(IX, IY);
			}
		}
	}
	for (const FEvsGenStrip& Strip : Plan.Highways)
	{
		EvsWalkForCellsNearPolyline(Strip.PointsM, EvsWalkGrid::HighwayCorridorM, [&B](int32 IX, int32 IY) { B.MarkCovered(IX, IY); });
	}

	// 峠と浅瀬（DEC-440）は、町や街道から離れていても調べる。
	for (const FEvsPassShape& Pass : Plan.Passes)
	{
		EvsWalkForCellsNearPolyline(Pass.PointsM, EvsWalkGrid::HighwayCorridorM, [&B](int32 IX, int32 IY) { B.MarkCovered(IX, IY); });
	}
	for (const FEvsGenRiver& River : Plan.Rivers)
	{
		for (const FEvsGenFord& Ford : River.Fords)
		{
			EvsWalkForCellsNearPolyline(TArray<FVector2D>({ Ford.AtM, Ford.AtM }), River.WidthM * 0.5 + EvsWalkGrid::HighwayCorridorM, [&B](int32 IX, int32 IY) { B.MarkCovered(IX, IY); });
		}
	}

	// 2. 川の水面下（中心線からの距離 <= 幅/2）と、建物の底面に重なる升目。
	for (const FEvsGenRiver& River : Plan.Rivers)
	{
		if (River.bDry)
		{
			continue;	// 干上がった川床は水が無いので、歩ける地面
		}
		EvsWalkForCellsNearPolyline(River.PointsM, River.WidthM * 0.5, [&B, &River](int32 IX, int32 IY)
		{
			if (!EvsWorldGen::IsOnFord(River, FVector2D(IX + 0.5, IY + 0.5)))	// 浅瀬（DEC-440）は歩いて渡れる
			{
				B.MarkExisting(IX, IY, EvsWalkWater);
			}
		});
	}
	// 倒木・大岩の列（DEC-317）は、建物の底面と同じく通れない升目にする。
	for (const FEvsBarrierDef& Barrier : Doc.Sketch.Barriers)
	{
		TArray<FVector2D> Pairs;
		EvsBarrier::AppendSegments(Barrier, Pairs);
		for (int32 Index = 0; Index + 1 < Pairs.Num(); Index += 2)
		{
			EvsWalkForCellsNearPolyline(TArray<FVector2D>({ Pairs[Index], Pairs[Index + 1] }), EvsBarrier::HalfThicknessM, [&B](int32 IX, int32 IY) { B.MarkExisting(IX, IY, EvsWalkBuilding); });
		}
	}
	for (const FEvsGenBuilding& Building : Plan.Buildings)
	{
		if (EvsWorldDocOps::IsWalkableStructure(Building.Type))
		{
			continue;	// 大階段は人が上を歩く（壁が無い）ので、底面を通れない升目にしない（DEC-324）
		}
		// 正面（扉の面）が向く方向を X とする。奥行 SizeM.X は正面の方向、幅 SizeM.Y はそれと直角。
		const double Yaw = FMath::DegreesToRadians(Building.WorldYawDeg);
		const FVector2D U(FMath::Cos(Yaw), FMath::Sin(Yaw));
		const FVector2D V(-U.Y, U.X);
		const double HU = Building.SizeM.X * 0.5;
		const double HV = Building.SizeM.Y * 0.5;
		const double ExtentX = HU * FMath::Abs(U.X) + HV * FMath::Abs(V.X);
		const double ExtentY = HU * FMath::Abs(U.Y) + HV * FMath::Abs(V.Y);
		const int32 X0 = FMath::FloorToInt32(Building.WorldPosM.X - ExtentX);
		const int32 X1 = FMath::FloorToInt32(Building.WorldPosM.X + ExtentX);
		const int32 Y0 = FMath::FloorToInt32(Building.WorldPosM.Y - ExtentY);
		const int32 Y1 = FMath::FloorToInt32(Building.WorldPosM.Y + ExtentY);
		for (int32 IY = Y0; IY <= Y1; ++IY)
		{
			for (int32 IX = X0; IX <= X1; ++IX)
			{
				if (EvsWalkCellOverlapsBox(IX, IY, Building.WorldPosM, U, V, HU, HV))
				{
					B.MarkExisting(IX, IY, EvsWalkBuilding);
				}
			}
		}
	}

	// 3. 板ごとに、勾配（8 近傍の高低差 / 距離 の最大）を求める。高さは板の周り 1 升目ぶんも含めて、板ごとに 1 度だけ計算する。
	TArray<double> Heights;
	Heights.SetNumUninitialized(EvsWalkHaloStride * EvsWalkHaloStride);
	for (FEvsWalkGrid::FTile& Tile : Grid.Tiles)
	{
		const int32 BaseX = Tile.TX * EvsWalkTileSize;
		const int32 BaseY = Tile.TY * EvsWalkTileSize;
		for (int32 LY = -1; LY <= EvsWalkTileSize; ++LY)
		{
			for (int32 LX = -1; LX <= EvsWalkTileSize; ++LX)
			{
				Heights[(LY + 1) * EvsWalkHaloStride + (LX + 1)] = HeightM(BaseX + LX + 0.5, BaseY + LY + 0.5);
			}
		}
		for (int32 LY = 0; LY < EvsWalkTileSize; ++LY)
		{
			for (int32 LX = 0; LX < EvsWalkTileSize; ++LX)
			{
				uint8& Flags = Tile.Flags[(LY << EvsWalkTileShift) | LX];
				if ((Flags & EvsWalkCovered) == 0)
				{
					continue;
				}
				++Grid.CoveredCellCount;
				const double Here = Heights[(LY + 1) * EvsWalkHaloStride + (LX + 1)];
				bool bSteep = false;
				for (int32 DY = -1; DY <= 1 && !bSteep; ++DY)
				{
					for (int32 DX = -1; DX <= 1; ++DX)
					{
						if (DX == 0 && DY == 0)
						{
							continue;
						}
						const double Other = Heights[(LY + 1 + DY) * EvsWalkHaloStride + (LX + 1 + DX)];
						const double Distance = (DX != 0 && DY != 0) ? 1.4142135623730951 : 1.0;
						if (FMath::Abs(Other - Here) / Distance > EvsWalkGrid::MaxSlope)
						{
							bSteep = true;
							break;
						}
					}
				}
				if (bSteep)
				{
					Flags |= EvsWalkSteep;
				}
				else if ((Flags & (EvsWalkWater | EvsWalkBuilding)) == 0)
				{
					Flags |= EvsWalkRaw;
				}
			}
		}
	}

	// 4. 1 升目縮める（4 近傍の全部が縮める前に歩ける升目のときだけ残す。範囲の外・板の無い所は歩けない扱い）。
	for (int32 T = 0; T < Grid.Tiles.Num(); ++T)
	{
		for (int32 LY = 0; LY < EvsWalkTileSize; ++LY)
		{
			for (int32 LX = 0; LX < EvsWalkTileSize; ++LX)
			{
				const int32 Local = (LY << EvsWalkTileShift) | LX;
				if ((Grid.Tiles[T].Flags[Local] & EvsWalkRaw) == 0)
				{
					continue;
				}
				if (B.RawNeighbour(T, LX, LY, -1, 0) && B.RawNeighbour(T, LX, LY, 1, 0)
					&& B.RawNeighbour(T, LX, LY, 0, -1) && B.RawNeighbour(T, LX, LY, 0, 1))
				{
					Grid.Tiles[T].Flags[Local] |= EvsWalkWalk;
					++Grid.WalkableCellCount;
				}
			}
		}
	}

	// 5. 歩ける升目の連結成分（4 近傍）。番号は 1 から。板と升目の順に付けるので、結果は決まる。
	for (FEvsWalkGrid::FTile& Tile : Grid.Tiles)
	{
		Tile.Label.SetNumZeroed(EvsWalkTileCells);
	}
	int32 LabelCount = 0;
	TArray<int64> Stack;
	for (int32 T = 0; T < Grid.Tiles.Num(); ++T)
	{
		for (int32 Local = 0; Local < EvsWalkTileCells; ++Local)
		{
			if ((Grid.Tiles[T].Flags[Local] & EvsWalkWalk) == 0 || Grid.Tiles[T].Label[Local] != 0)
			{
				continue;
			}
			const int32 Label = ++LabelCount;
			Grid.Tiles[T].Label[Local] = Label;
			Stack.Reset();
			Stack.Add((static_cast<int64>(T) << 16) | Local);
			while (Stack.Num() > 0)
			{
				const int64 Item = Stack.Pop(EAllowShrinking::No);
				const int32 CT = static_cast<int32>(Item >> 16);
				const int32 CL = static_cast<int32>(Item & 0xFFFF);
				const int32 LX = CL & EvsWalkTileMask;
				const int32 LY = CL >> EvsWalkTileShift;
				static constexpr int32 Dirs[4][2] = { { -1, 0 }, { 1, 0 }, { 0, -1 }, { 0, 1 } };
				for (const auto& Dir : Dirs)
				{
					const int32 NX = LX + Dir[0];
					const int32 NY = LY + Dir[1];
					int32 NT = CT;
					if (NX < 0 || NX >= EvsWalkTileSize || NY < 0 || NY >= EvsWalkTileSize)
					{
						NT = B.Lookup(Grid.Tiles[CT].TX + (NX < 0 ? -1 : (NX >= EvsWalkTileSize ? 1 : 0)),
							Grid.Tiles[CT].TY + (NY < 0 ? -1 : (NY >= EvsWalkTileSize ? 1 : 0)));
						if (NT == INDEX_NONE)
						{
							continue;
						}
					}
					const int32 NL = ((NY & EvsWalkTileMask) << EvsWalkTileShift) | (NX & EvsWalkTileMask);
					if ((Grid.Tiles[NT].Flags[NL] & EvsWalkWalk) != 0 && Grid.Tiles[NT].Label[NL] == 0)
					{
						Grid.Tiles[NT].Label[NL] = Label;
						Stack.Add((static_cast<int64>(NT) << 16) | NL);
					}
				}
			}
		}
	}

	// 6. 部屋の点（建物ごとに 1 つ）。扉は正面（+X 面）にあるので、外側の基準点 = 中心 + 正面の向き * (奥行/2 + 1m)。
	for (const FEvsGenBuilding& Building : Plan.Buildings)
	{
		FEvsWalkGrid::FRoom Room;
		Room.BuildingId = Building.Id;
		Room.TownId = Building.TownId;
		const double Yaw = FMath::DegreesToRadians(Building.WorldYawDeg);
		const FVector2D Facing(FMath::Cos(Yaw), FMath::Sin(Yaw));
		Room.DoorOutsideM = Building.WorldPosM + Facing * (Building.SizeM.X * 0.5 + EvsWalkGrid::DoorOutsideM);
		Room.Label = ++LabelCount;
		Grid.RoomIndex.Add(Room.BuildingId, Grid.Rooms.Num());
		Grid.Rooms.Add(MoveTemp(Room));
	}

	// 7. 辺を合わせる（部屋 - 扉の外の升目、橋の両端）。
	FEvsWalkUnionFind Union;
	Union.Init(LabelCount + 1);
	for (FEvsWalkGrid::FRoom& Room : Grid.Rooms)
	{
		const int32 Label = EvsWalkSnapLabel(Grid, Room.DoorOutsideM, EvsWalkGrid::RoomSnapCells);
		if (Label > 0)
		{
			Union.Union(Room.Label, Label);
			Room.bLinked = true;
		}
	}
	for (const FEvsGenBridge& Bridge : Plan.Bridges)
	{
		const int32 LabelA = EvsWalkSnapLabel(Grid, Bridge.StartM, EvsWalkGrid::BridgeSnapCells);
		const int32 LabelB = EvsWalkSnapLabel(Grid, Bridge.EndM, EvsWalkGrid::BridgeSnapCells);
		if (LabelA > 0 && LabelB > 0)
		{
			Union.Union(LabelA, LabelB);
		}
		else
		{
			Grid.UnlinkedBridgeIds.Add(Bridge.Id);
		}
	}
	Grid.ComponentRoot.SetNumUninitialized(LabelCount + 1);
	for (int32 Index = 0; Index <= LabelCount; ++Index)
	{
		Grid.ComponentRoot[Index] = Union.Find(Index);
	}
	return Grid;
}

// ---- CHK-09 向けの確認 ----

TArray<FString> EvsWalkGrid::FindUnreachableConnections(const FEvsWorldDoc& Doc, const FEvsWalkGrid& Grid)
{
	TArray<FString> Result;
	for (const FEvsConnectionDef& Connection : Doc.Roads.Connections)
	{
		const int32 A = EvsWalkPlazaComponent(Grid, Doc.FindTown(Connection.FromTown));
		int32 B = -1;
		FVector2D EndM;
		if (!Connection.HasToPoint)
		{
			B = EvsWalkPlazaComponent(Grid, Doc.FindTown(Connection.ToTown));
		}
		else if (Grid.FindNearestWalkable(Connection.ToPoint, EvsWalkGrid::PlazaSnapCells, EndM))
		{
			B = Grid.ComponentAt(EndM);	// 点で終わる道（DEC-437）は、その点まで歩いて行けるか
		}
		if (A < 0 || A != B)
		{
			Result.Add(Connection.Id);
		}
	}
	return Result;
}

TArray<FString> EvsWalkGrid::FindUnreachableRooms(const FEvsWorldDoc& Doc, const FEvsWalkGrid& Grid)
{
	TArray<FString> Result;
	TMap<FString, int32> PlazaCache;
	for (const FEvsWalkGrid::FRoom& Room : Grid.Rooms)
	{
		int32* Cached = PlazaCache.Find(Room.TownId);
		if (Cached == nullptr)
		{
			Cached = &PlazaCache.Add(Room.TownId, EvsWalkPlazaComponent(Grid, Doc.FindTown(Room.TownId)));
		}
		const bool bOk = Room.bLinked && *Cached >= 0 && Grid.ComponentRoot.IsValidIndex(Room.Label) && Grid.ComponentRoot[Room.Label] == *Cached;
		if (!bOk)
		{
			Result.Add(Room.BuildingId);
		}
	}
	return Result;
}

TArray<TArray<FString>> EvsWalkGrid::GroupTownsByReachability(const FEvsWorldDoc& Doc, const FEvsWalkGrid& Grid)
{
	TArray<TArray<FString>> Groups;
	TMap<int32, int32> ComponentToGroup;
	for (const FEvsTownDef& Town : Doc.Towns)
	{
		const int32 Component = EvsWalkPlazaComponent(Grid, &Town);
		if (Component >= 0)
		{
			if (const int32* Found = ComponentToGroup.Find(Component))
			{
				Groups[*Found].Add(Town.Id);
				continue;
			}
			ComponentToGroup.Add(Component, Groups.Num());
		}
		TArray<FString>& NewGroup = Groups.AddDefaulted_GetRef();
		NewGroup.Add(Town.Id);
	}
	return Groups;
}
