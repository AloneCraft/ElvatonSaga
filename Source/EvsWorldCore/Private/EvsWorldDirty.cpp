#include "EvsWorldDirty.h"
#include "EvsVegetation.h"

// 汚れ範囲の計算（EvsWorldDirty.h）。要素どうしを値で比べ、変わった要素の変更前・変更後の影響範囲を集める。
// 生成の中心はいつも計画の全体を作るので、ここで間違えて広めに取っても結果は変わらない（再生成が増えるだけ）。
// 逆に狭く取ると増分と全再生成が食い違うので、迷ったら広い側に倒してある。

namespace
{
	constexpr double EvsDirtyTol = EvsWorldDirty::CompareToleranceM;
	constexpr double EvsDirtyBlendBuildingM = 12.0;	// 建物・橋・街道・街路・広場・保護区のなじませる幅
	constexpr double EvsDirtyBlendTownM = 60.0;		// 町のならしの戻し（40m）に余裕を足した幅
	constexpr double EvsDirtyBlendRiverM = 20.0;	// 川の岸のなじませる幅

	bool EvsDirtyNear(double A, double B, double Tol = EvsDirtyTol)
	{
		return FMath::Abs(A - B) <= Tol;
	}

	bool EvsDirtyNearV(const FVector2D& A, const FVector2D& B)
	{
		return EvsDirtyNear(A.X, B.X) && EvsDirtyNear(A.Y, B.Y);
	}

	bool EvsDirtyNearPoints(const TArray<FVector2D>& A, const TArray<FVector2D>& B)
	{
		if (A.Num() != B.Num())
		{
			return false;
		}
		for (int32 Index = 0; Index < A.Num(); ++Index)
		{
			if (!EvsDirtyNearV(A[Index], B[Index]))
			{
				return false;
			}
		}
		return true;
	}

	bool EvsDirtyNearValues(const TArray<double>& A, const TArray<double>& B)
	{
		if (A.Num() != B.Num())
		{
			return false;
		}
		for (int32 Index = 0; Index < A.Num(); ++Index)
		{
			if (!EvsDirtyNear(A[Index], B[Index]))
			{
				return false;
			}
		}
		return true;
	}

	// ---- 矩形の作り方 ----

	FBox2D EvsDirtyBox(const FVector2D& Min, const FVector2D& Max, double MarginM)
	{
		return FBox2D(Min - FVector2D(MarginM, MarginM), Max + FVector2D(MarginM, MarginM));
	}

	FBox2D EvsDirtyAroundPoint(const FVector2D& Center, const FVector2D& HalfExtent, double MarginM)
	{
		return FBox2D(Center - HalfExtent - FVector2D(MarginM, MarginM), Center + HalfExtent + FVector2D(MarginM, MarginM));
	}

	// 点列の外接矩形 + 余白。点が無ければ無効（bIsValid が偽）の矩形。
	FBox2D EvsDirtyBoundsOfPoints(const TArray<FVector2D>& Points, double MarginM)
	{
		if (Points.Num() == 0)
		{
			return FBox2D(ForceInit);
		}
		FVector2D Min = Points[0];
		FVector2D Max = Points[0];
		for (const FVector2D& Point : Points)
		{
			Min.X = FMath::Min(Min.X, Point.X);
			Min.Y = FMath::Min(Min.Y, Point.Y);
			Max.X = FMath::Max(Max.X, Point.X);
			Max.Y = FMath::Max(Max.Y, Point.Y);
		}
		return EvsDirtyBox(Min, Max, MarginM);
	}

	// 楕円（山・森）の外接矩形。【暫定】長径・短径と向きの対応を問わず安全な側へ、横縦とも大きい方を使う。
	FBox2D EvsDirtyEllipseBox(const FVector2D& Center, const FVector2D& RadiusM, double YawDeg)
	{
		const double Rad = FMath::DegreesToRadians(YawDeg);
		const double C = FMath::Cos(Rad);
		const double S = FMath::Sin(Rad);
		const double HalfA = FMath::Sqrt(FMath::Square(RadiusM.X * C) + FMath::Square(RadiusM.Y * S));
		const double HalfB = FMath::Sqrt(FMath::Square(RadiusM.X * S) + FMath::Square(RadiusM.Y * C));
		const double Half = FMath::Max(HalfA, HalfB);
		return EvsDirtyAroundPoint(Center, FVector2D(Half, Half), 0.0);
	}

	// ---- 要素ごとの影響範囲 ----

	FBox2D EvsDirtyRectPad(const FEvsGenTownPad& Pad)
	{
		const double Half = Pad.RadiusM + EvsDirtyBlendTownM;
		return EvsDirtyAroundPoint(Pad.CenterM, FVector2D(Half, Half), 0.0);
	}

	FBox2D EvsDirtyRectStrip(const FEvsGenStrip& Strip)
	{
		return EvsDirtyBoundsOfPoints(Strip.PointsM, Strip.WidthM * 0.5 + EvsDirtyBlendBuildingM);
	}

	FBox2D EvsDirtyRectBuilding(const FEvsGenBuilding& Building)
	{
		// 底面を囲む円の外接（向きによらない）。
		const double Radius = 0.5 * FMath::Sqrt(FMath::Square(Building.SizeM.X) + FMath::Square(Building.SizeM.Y));
		return EvsDirtyAroundPoint(Building.WorldPosM, FVector2D(Radius, Radius), EvsDirtyBlendBuildingM);
	}

	FBox2D EvsDirtyRectBridge(const FEvsGenBridge& Bridge)
	{
		TArray<FVector2D> Ends;
		Ends.Add(Bridge.StartM);
		Ends.Add(Bridge.EndM);
		return EvsDirtyBoundsOfPoints(Ends, EvsDirtyBlendBuildingM);
	}

	FBox2D EvsDirtyRectRiver(const FEvsGenRiver& River)
	{
		return EvsDirtyBoundsOfPoints(River.PointsM, River.WidthM * 0.5 + EvsDirtyBlendRiverM);
	}

	FBox2D EvsDirtyRectPlaza(const FEvsGenPlaza& Plaza)
	{
		const double Radius = Plaza.bCircle ? Plaza.RadiusM : Plaza.HalfSizeM.Size();
		return EvsDirtyAroundPoint(Plaza.CenterM, FVector2D(Radius, Radius), EvsDirtyBlendBuildingM);
	}

	// ダンジョンの並び全体の長方形（ここには植生が立たない。DEC-290）。
	FBox2D EvsDirtyRectDungeon(const FEvsWorldDungeon& Dungeon)
	{
		const FVector2D Center = EvsDungeon::BoundsCenterM(Dungeon.Layout);
		const FVector2D HalfSize = EvsDungeon::BoundsHalfSizeM(Dungeon.Layout);
		return FBox2D(Center - HalfSize, Center + HalfSize);
	}

	// ---- 値の比較 ----

	// ダンジョンは生成物を持たない（中はゲームが作る）。レベルに効くのは、植生が立たない範囲だけ。
	bool EvsDirtySame(const FEvsWorldDungeon& A, const FEvsWorldDungeon& B)
	{
		const FBox2D BoxA = EvsDirtyRectDungeon(A);
		const FBox2D BoxB = EvsDirtyRectDungeon(B);
		return EvsDirtyNearV(BoxA.Min, BoxB.Min) && EvsDirtyNearV(BoxA.Max, BoxB.Max);
	}

	bool EvsDirtySame(const FEvsGenTownPad& A, const FEvsGenTownPad& B)
	{
		return A.TownId == B.TownId && EvsDirtyNearV(A.CenterM, B.CenterM) && EvsDirtyNear(A.RadiusM, B.RadiusM)
			&& EvsDirtyNear(A.HeightM, B.HeightM) && EvsDirtyNear(A.SlopeX, B.SlopeX, 1e-6) && EvsDirtyNear(A.SlopeY, B.SlopeY, 1e-6)
			&& A.TerraceCount == B.TerraceCount && (A.TerraceCount < 2 || (EvsDirtyNearV(A.TerraceDir, B.TerraceDir) && EvsDirtyNearValues(A.TerraceHeightsM, B.TerraceHeightsM)));
	}

	bool EvsDirtySame(const FEvsGenStrip& A, const FEvsGenStrip& B)
	{
		return A.OwnerId == B.OwnerId && A.Kind == B.Kind && EvsDirtyNear(A.WidthM, B.WidthM)
			&& EvsDirtyNearPoints(A.PointsM, B.PointsM) && EvsDirtyNearValues(A.ProfileM, B.ProfileM);
	}

	bool EvsDirtySame(const FEvsGenBuilding& A, const FEvsGenBuilding& B)
	{
		return A.Id == B.Id && A.TownId == B.TownId && A.Type == B.Type && A.bAuto == B.bAuto
			&& EvsDirtyNearV(A.WorldPosM, B.WorldPosM) && EvsDirtyNear(A.WorldYawDeg, B.WorldYawDeg)
			&& EvsDirtyNear(A.SizeM.X, B.SizeM.X) && EvsDirtyNear(A.SizeM.Y, B.SizeM.Y) && EvsDirtyNear(A.SizeM.Z, B.SizeM.Z)
			&& A.bHasPad == B.bHasPad && EvsDirtyNear(A.PadHeightM, B.PadHeightM);
	}

	bool EvsDirtySame(const FEvsGenBridge& A, const FEvsGenBridge& B)
	{
		return A.Id == B.Id && A.ConnectionId == B.ConnectionId && A.RiverId == B.RiverId
			&& EvsDirtyNearV(A.StartM, B.StartM) && EvsDirtyNearV(A.EndM, B.EndM)
			&& EvsDirtyNear(A.WidthM, B.WidthM) && EvsDirtyNear(A.LengthM, B.LengthM)
			&& EvsDirtyNear(A.DeckHeightM, B.DeckHeightM) && EvsDirtyNear(A.WaterMaxM, B.WaterMaxM) && EvsDirtyNear(A.RemovableSpanM, B.RemovableSpanM);
	}

	bool EvsDirtySameFords(const TArray<FEvsGenFord>& A, const TArray<FEvsGenFord>& B)
	{
		if (A.Num() != B.Num())
		{
			return false;
		}
		for (int32 I = 0; I < A.Num(); ++I)
		{
			if (!EvsDirtyNear(A[I].AtS, B[I].AtS) || !EvsDirtyNear(A[I].HalfLengthM, B[I].HalfLengthM) || !EvsDirtyNear(A[I].WaterDepthM, B[I].WaterDepthM))
			{
				return false;
			}
		}
		return true;
	}

	bool EvsDirtySame(const FEvsPassShape& A, const FEvsPassShape& B)
	{
		return A.Id == B.Id && EvsDirtyNear(A.HalfWidthM, B.HalfWidthM) && EvsDirtyNearPoints(A.PointsM, B.PointsM) && EvsDirtyNearValues(A.ProfileM, B.ProfileM);
	}

	bool EvsDirtySame(const FEvsGenRiver& A, const FEvsGenRiver& B)
	{
		return A.RiverId == B.RiverId && EvsDirtyNear(A.WidthM, B.WidthM) && EvsDirtyNear(A.DepthM, B.DepthM) && A.bDry == B.bDry && A.bRefillable == B.bRefillable && EvsDirtySameFords(A.Fords, B.Fords)
			&& EvsDirtyNearPoints(A.PointsM, B.PointsM) && EvsDirtyNearValues(A.SurfaceM, B.SurfaceM);
	}

	bool EvsDirtySame(const FEvsGenPlaza& A, const FEvsGenPlaza& B)
	{
		return A.TownId == B.TownId && A.bCircle == B.bCircle && EvsDirtyNearV(A.CenterM, B.CenterM)
			&& EvsDirtyNear(A.RadiusM, B.RadiusM) && EvsDirtyNearV(A.HalfSizeM, B.HalfSizeM) && EvsDirtyNear(A.YawDeg, B.YawDeg);
	}

	bool EvsDirtySame(const FEvsMountainDef& A, const FEvsMountainDef& B)
	{
		return A.Id == B.Id && EvsDirtyNearV(A.Center, B.Center) && EvsDirtyNearV(A.RadiusM, B.RadiusM)
			&& EvsDirtyNear(A.YawDeg, B.YawDeg) && EvsDirtyNear(A.PeakHeightM, B.PeakHeightM);
	}

	bool EvsDirtySame(const FEvsLandslideDef& A, const FEvsLandslideDef& B)
	{
		return A.Id == B.Id && EvsDirtyNearV(A.Center, B.Center) && EvsDirtyNear(A.RadiusM, B.RadiusM)
			&& EvsDirtyNear(A.HeightM, B.HeightM) && A.Boulders == B.Boulders;
	}

	bool EvsDirtySame(const FEvsBarrierDef& A, const FEvsBarrierDef& B)
	{
		if (A.Id != B.Id || A.Kind != B.Kind || A.Closed != B.Closed || A.Points.Num() != B.Points.Num())
		{
			return false;
		}
		for (int32 Index = 0; Index < A.Points.Num(); ++Index)
		{
			if (!EvsDirtyNearV(A.Points[Index], B.Points[Index]))
			{
				return false;
			}
		}
		return true;
	}

	bool EvsDirtySame(const FEvsForestDef& A, const FEvsForestDef& B)
	{
		return A.Id == B.Id && EvsDirtyNearV(A.Center, B.Center) && EvsDirtyNearV(A.RadiusM, B.RadiusM)
			&& EvsDirtyNear(A.YawDeg, B.YawDeg) && EvsDirtyNear(A.Density, B.Density, 1e-6);
	}

	bool EvsDirtySame(const FEvsProtectArea& A, const FEvsProtectArea& B)
	{
		return A.Id == B.Id && EvsDirtyNearPoints(A.Polygon, B.Polygon) && A.KeepTerrain == B.KeepTerrain
			&& A.NoRoad == B.NoRoad && A.NoVegetation == B.NoVegetation && A.NoBuilding == B.NoBuilding;
	}

	// 地形の分類の中身が同じか（同じ共有ポインタなら同じ）。
	bool EvsDirtySameMask(const TSharedPtr<const FEvsTerrainMask>& A, const TSharedPtr<const FEvsTerrainMask>& B)
	{
		if (A.Get() == B.Get())
		{
			return true;
		}
		if (!A.IsValid() || !B.IsValid())
		{
			return false;
		}
		return A->Width == B->Width && A->Height == B->Height && A->Classes == B->Classes;
	}

	// 分類の違いが、狭い範囲の高さの違いに収まるか。収まるなら、その範囲を返す（同じ分類なら無効な矩形のまま true）。
	// 山の高さは縁からの距離で決まる（MountainRampM まで）ので、変わった画素から、その幅と、読む位置のずれの分だけ広げる。
	// 海の画素が変わると、海岸までの距離が遠くまで変わるので、全再生成にする。
	bool EvsDirtyMaskBox(const FEvsWorldDoc& Before, const FEvsWorldDoc& After, FBox2D& OutBox)
	{
		OutBox = FBox2D(ForceInit);
		if (EvsDirtySameMask(Before.TerrainMaskData, After.TerrainMaskData))
		{
			return true;
		}
		const FEvsTerrainMask* A = Before.TerrainMaskData.Get();
		const FEvsTerrainMask* B = After.TerrainMaskData.Get();
		if (!A || !B || A->Width <= 0 || A->Width != B->Width || A->Height != B->Height || A->Classes.Num() != B->Classes.Num() || A->Classes.Num() != A->Width * A->Height)
		{
			return false;
		}
		const double SizeM = static_cast<double>(After.World.SizeM);
		const double CellM = SizeM / A->Width;
		constexpr uint8 Sea = static_cast<uint8>(EEvsTerrainClass::Sea);
		for (int32 Index = 0; Index < A->Classes.Num(); ++Index)
		{
			if (A->Classes[Index] == B->Classes[Index])
			{
				continue;
			}
			if (A->Classes[Index] == Sea || B->Classes[Index] == Sea)
			{
				return false;
			}
			OutBox += FVector2D(SizeM * 0.5 - (Index / A->Width + 0.5) * CellM, (Index % A->Width + 0.5) * CellM - SizeM * 0.5);
		}
		const FEvsMaskTerrainSettings Settings = After.MakeMaskTerrainSettings();
		OutBox = OutBox.ExpandBy(Settings.MountainRampM + FMath::Abs(Settings.WarpAmplitudeM) * 2.0 + CellM * 2.0);
		return true;
	}

	// 世界の種・大きさ・地形の設定が違えば、増分にせず全再生成にする。
	bool EvsDirtyWorldLevelChanged(const FEvsWorldDoc& Before, const FEvsWorldDoc& After)
	{
		return Before.World.Seed != After.World.Seed
			|| Before.World.SizeM != After.World.SizeM
			|| !EvsDirtyNear(Before.World.PlainBaseHeightM, After.World.PlainBaseHeightM)
			|| !EvsDirtyNear(Before.World.GridSpacingM, After.World.GridSpacingM)
			|| !EvsDirtyNear(Before.Terrain.SeaLevelM, After.Terrain.SeaLevelM)
			|| Before.Terrain.TerrainMask != After.Terrain.TerrainMask
			|| !Before.Terrain.NoiseOriginM.Equals(After.Terrain.NoiseOriginM, 1e-6);
	}

	// ---- 集めた矩形 ----

	struct FEvsDirtyCollector
	{
		TArray<FBox2D> Rects;
		TSet<FString> Ids;

		void AddRect(const FBox2D& Rect)
		{
			if (Rect.bIsValid)
			{
				Rects.Add(Rect);
			}
		}
	};

	// 同じキーが何度も出ても区別できるよう、出現の順に「#番号」を付けたキーの並びを返す。
	template <typename T, typename KeyFn>
	TArray<FString> EvsDirtyUniqueKeys(const TArray<T>& Items, KeyFn Key)
	{
		TMap<FString, int32> Counts;
		TArray<FString> Keys;
		Keys.Reserve(Items.Num());
		for (const T& Item : Items)
		{
			const FString Base = Key(Item);
			int32& Count = Counts.FindOrAdd(Base);
			Keys.Add(FString::Printf(TEXT("%s#%d"), *Base, Count));
			++Count;
		}
		return Keys;
	}

	// 変更前と変更後の配列を、キーで突き合わせて比べる。
	//   同じ     → 何もしない
	//   変わった → 変更前と変更後の矩形・ID を足す
	//   足された → 変更後だけ、消えた → 変更前だけ
	// RectFn は FBox2D を、IdFn は ID（空なら足さない）を返す。
	template <typename T, typename KeyFn, typename RectFn, typename IdFn>
	void EvsDirtyDiff(const TArray<T>& Before, const TArray<T>& After, KeyFn Key, RectFn Rect, IdFn Id, FEvsDirtyCollector& Out)
	{
		const TArray<FString> BeforeKeys = EvsDirtyUniqueKeys(Before, Key);
		const TArray<FString> AfterKeys = EvsDirtyUniqueKeys(After, Key);
		TMap<FString, int32> AfterIndex;
		for (int32 Index = 0; Index < AfterKeys.Num(); ++Index)
		{
			AfterIndex.Add(AfterKeys[Index], Index);
		}
		TSet<int32> Matched;

		auto AddOne = [&](const T& Item)
		{
			Out.AddRect(Rect(Item));
			const FString ItemId = Id(Item);
			if (!ItemId.IsEmpty())
			{
				Out.Ids.Add(ItemId);
			}
		};

		for (int32 Index = 0; Index < Before.Num(); ++Index)
		{
			const int32* Found = AfterIndex.Find(BeforeKeys[Index]);
			if (Found == nullptr)
			{
				AddOne(Before[Index]);	// 消えた
				continue;
			}
			Matched.Add(*Found);
			if (!EvsDirtySame(Before[Index], After[*Found]))
			{
				AddOne(Before[Index]);
				AddOne(After[*Found]);
			}
		}
		for (int32 Index = 0; Index < After.Num(); ++Index)
		{
			if (!Matched.Contains(Index))
			{
				AddOne(After[Index]);	// 足された
			}
		}
	}

	bool EvsDirtyOverlap(const FBox2D& A, const FBox2D& B)
	{
		return A.Min.X <= B.Max.X && B.Min.X <= A.Max.X && A.Min.Y <= B.Max.Y && B.Min.Y <= A.Max.Y;
	}

	// 重なる矩形を、外接の矩形へまとめる。落ち着くまで繰り返す（先頭から調べるので順序は決まっている）。
	void EvsDirtyMerge(TArray<FBox2D>& Rects)
	{
		bool bMerged = true;
		while (bMerged)
		{
			bMerged = false;
			for (int32 I = 0; I < Rects.Num() && !bMerged; ++I)
			{
				for (int32 J = I + 1; J < Rects.Num(); ++J)
				{
					if (EvsDirtyOverlap(Rects[I], Rects[J]))
					{
						Rects[I] += Rects[J];
						Rects.RemoveAt(J);
						bMerged = true;
						break;
					}
				}
			}
		}
		Rects.Sort([](const FBox2D& A, const FBox2D& B)
		{
			if (A.Min.X != B.Min.X) { return A.Min.X < B.Min.X; }
			if (A.Min.Y != B.Min.Y) { return A.Min.Y < B.Min.Y; }
			if (A.Max.X != B.Max.X) { return A.Max.X < B.Max.X; }
			return A.Max.Y < B.Max.Y;
		});
	}

	// 世界の範囲（原点中心の正方形）へ切り詰める。面積が無くなったら捨てる。
	void EvsDirtyClamp(TArray<FBox2D>& Rects, double HalfWorldM)
	{
		TArray<FBox2D> Clamped;
		for (const FBox2D& Rect : Rects)
		{
			const FVector2D Min(FMath::Max(Rect.Min.X, -HalfWorldM), FMath::Max(Rect.Min.Y, -HalfWorldM));
			const FVector2D Max(FMath::Min(Rect.Max.X, HalfWorldM), FMath::Min(Rect.Max.Y, HalfWorldM));
			if (Max.X > Min.X && Max.Y > Min.Y)
			{
				Clamped.Add(FBox2D(Min, Max));
			}
		}
		Rects = MoveTemp(Clamped);
	}

	// 矩形に重なる 256m タイルの範囲。上端がちょうど境界のときは、その先のタイルを含めない。
	void EvsDirtyTileRange(const FBox2D& Rect, FIntPoint& OutMin, FIntPoint& OutMax)
	{
		const double Tile = EvsVegetation::TileM;
		OutMin = FIntPoint(FMath::FloorToInt(Rect.Min.X / Tile), FMath::FloorToInt(Rect.Min.Y / Tile));
		OutMax = FIntPoint(FMath::FloorToInt((Rect.Max.X - 1e-6) / Tile), FMath::FloorToInt((Rect.Max.Y - 1e-6) / Tile));
		OutMax.X = FMath::Max(OutMax.X, OutMin.X);
		OutMax.Y = FMath::Max(OutMax.Y, OutMin.Y);
	}
}

FEvsDirtyArea EvsWorldDirty::Compute(const FEvsWorldDoc& Before, const FEvsGenPlan& PlanBefore, const FEvsWorldDoc& After, const FEvsGenPlan& PlanAfter)
{
	FEvsDirtyArea Result;
	const double WorldSizeM = static_cast<double>(After.World.SizeM);
	const double HalfWorldM = WorldSizeM * 0.5;

	// 世界の種・大きさ・地形の設定が変わったら、範囲を絞らず全再生成にする。
	FBox2D MaskBox(ForceInit);
	if (EvsDirtyWorldLevelChanged(Before, After) || !EvsDirtyMaskBox(Before, After, MaskBox))
	{
		Result.bFull = true;
		Result.Rects.Add(FBox2D(FVector2D(-HalfWorldM, -HalfWorldM), FVector2D(HalfWorldM, HalfWorldM)));
		Result.AreaFraction = 1.0;
		return Result;
	}

	FEvsDirtyCollector Dirty;
	Dirty.AddRect(MaskBox);	// 地形の分類が狭い範囲だけ変わった所（DEC-494）
	const auto NoId = [](const auto&) { return FString(); };

	// 町のならし（ID は持たない。高さの変化は範囲で表す）。
	EvsDirtyDiff(PlanBefore.Pads, PlanAfter.Pads,
		[](const FEvsGenTownPad& Item) { return Item.TownId; },
		[](const FEvsGenTownPad& Item) { return EvsDirtyRectPad(Item); },
		[](const FEvsGenTownPad& Item) { return Item.TownId + TEXT("/terrace"); }, Dirty);	// 段々の町の石垣の生成物（DEC-331。段の無い町では該当の生成物が無いだけ）
	// 街路（SemanticId は Strip.OwnerId）。
	EvsDirtyDiff(PlanBefore.Streets, PlanAfter.Streets,
		[](const FEvsGenStrip& Item) { return Item.OwnerId; },
		[](const FEvsGenStrip& Item) { return EvsDirtyRectStrip(Item); },
		[](const FEvsGenStrip& Item) { return Item.OwnerId; }, Dirty);
	// 街道（接続の ID）。縦断は地形に依るので、遠くの町を動かすと街道の形が変わりうる。その街道は「変わった」として前後を足す。
	EvsDirtyDiff(PlanBefore.Highways, PlanAfter.Highways,
		[](const FEvsGenStrip& Item) { return Item.OwnerId; },
		[](const FEvsGenStrip& Item) { return EvsDirtyRectStrip(Item); },
		[](const FEvsGenStrip& Item) { return Item.OwnerId; }, Dirty);
	// 建物。
	EvsDirtyDiff(PlanBefore.Buildings, PlanAfter.Buildings,
		[](const FEvsGenBuilding& Item) { return Item.Id; },
		[](const FEvsGenBuilding& Item) { return EvsDirtyRectBuilding(Item); },
		[](const FEvsGenBuilding& Item) { return Item.Id; }, Dirty);
	// 橋。
	EvsDirtyDiff(PlanBefore.Bridges, PlanAfter.Bridges,
		[](const FEvsGenBridge& Item) { return Item.Id; },
		[](const FEvsGenBridge& Item) { return EvsDirtyRectBridge(Item); },
		[](const FEvsGenBridge& Item) { return Item.Id; }, Dirty);
	// 川。
	EvsDirtyDiff(PlanBefore.Rivers, PlanAfter.Rivers,
		[](const FEvsGenRiver& Item) { return Item.RiverId; },
		[](const FEvsGenRiver& Item) { return EvsDirtyRectRiver(Item); },
		[](const FEvsGenRiver& Item) { return Item.RiverId; }, Dirty);
	// 峠（DEC-468。生成物は無く、地面だけ）。
	EvsDirtyDiff(PlanBefore.Passes, PlanAfter.Passes,
		[](const FEvsPassShape& Item) { return Item.Id; },
		[](const FEvsPassShape& Item) { return Item.Box; },
		NoId, Dirty);
	// 広場（ID は持たない）。
	EvsDirtyDiff(PlanBefore.Plazas, PlanAfter.Plazas,
		[](const FEvsGenPlaza& Item) { return Item.TownId; },
		[](const FEvsGenPlaza& Item) { return EvsDirtyRectPlaza(Item); },
		[](const FEvsGenPlaza& Item) { return Item.TownId + TEXT("/plaza"); }, Dirty);	// 広場の生成物（DEC-151）

	// 文書の粗い配置図の要素（山・森・保護区）は文書の値で比べる。
	EvsDirtyDiff(Before.Sketch.Mountains, After.Sketch.Mountains,
		[](const FEvsMountainDef& Item) { return Item.Id; },
		[](const FEvsMountainDef& Item) { return EvsDirtyEllipseBox(Item.Center, Item.RadiusM, Item.YawDeg); },
		NoId, Dirty);
	EvsDirtyDiff(Before.Sketch.Landslides, After.Sketch.Landslides,
		[](const FEvsLandslideDef& Item) { return Item.Id; },
		[](const FEvsLandslideDef& Item) { return EvsDirtyEllipseBox(Item.Center, FVector2D(Item.RadiusM, Item.RadiusM), 0.0); },
		[](const FEvsLandslideDef& Item) { return Item.Id; }, Dirty);	// 大岩の生成物（DEC-316）
	EvsDirtyDiff(Before.Sketch.Barriers, After.Sketch.Barriers,
		[](const FEvsBarrierDef& Item) { return Item.Id; },
		[](const FEvsBarrierDef& Item) { return EvsDirtyBoundsOfPoints(Item.Points, EvsBarrier::HalfThicknessM + 4.0); },
		[](const FEvsBarrierDef& Item) { return Item.Id; }, Dirty);	// 大岩・倒木の生成物（DEC-317）
	EvsDirtyDiff(Before.Sketch.Forests, After.Sketch.Forests,
		[](const FEvsForestDef& Item) { return Item.Id; },
		[](const FEvsForestDef& Item) { return EvsDirtyEllipseBox(Item.Center, Item.RadiusM, Item.YawDeg); },
		NoId, Dirty);
	EvsDirtyDiff(Before.Protect.Areas, After.Protect.Areas,
		[](const FEvsProtectArea& Item) { return Item.Id; },
		[](const FEvsProtectArea& Item) { return EvsDirtyBoundsOfPoints(Item.Polygon, EvsDirtyBlendBuildingM); },
		NoId, Dirty);

	EvsDirtyDiff(Before.Dungeons.Dungeons, After.Dungeons.Dungeons,
		[](const FEvsWorldDungeon& Item) { return Item.Id; },
		[](const FEvsWorldDungeon& Item) { return EvsDirtyRectDungeon(Item); },
		NoId, Dirty);

	// 世界の範囲へ切り詰めてから、重なりをまとめる。
	EvsDirtyClamp(Dirty.Rects, HalfWorldM);
	EvsDirtyMerge(Dirty.Rects);

	double Area = 0.0;
	for (const FBox2D& Rect : Dirty.Rects)
	{
		Area += (Rect.Max.X - Rect.Min.X) * (Rect.Max.Y - Rect.Min.Y);
	}
	Result.AreaFraction = WorldSizeM > 0.0 ? Area / (WorldSizeM * WorldSizeM) : 0.0;
	Result.Rects = MoveTemp(Dirty.Rects);
	Result.ActorIds = MoveTemp(Dirty.Ids);
	// 外せる橋の真ん中（「橋ID/span」）と、水が戻る川の水面（「川ID/refill」）は、橋・川と一緒に作り直す（DEC-321）。
	{
		TArray<FString> Extra;
		for (const FString& Id : Result.ActorIds)
		{
			for (const FEvsGenPlan* Plan : { &PlanBefore, &PlanAfter })
			{
				if (Plan->Bridges.ContainsByPredicate([&Id](const FEvsGenBridge& B) { return B.Id == Id && B.RemovableSpanM > 0.0; }))
				{
					Extra.AddUnique(Id + TEXT("/span"));
				}
				if (Plan->Rivers.ContainsByPredicate([&Id](const FEvsGenRiver& R) { return R.RiverId == Id && R.bRefillable; }))
				{
					Extra.AddUnique(Id + TEXT("/refill"));
				}
			}
		}
		Result.ActorIds.Append(Extra);
	}

	// 地面の高さだけが変わった所の生成物も作り直す（DEC-153）。街路・広場・街道・建物・橋は描くときに最終の地面の高さを使うので、
	// 要素そのものが変わっていなくても、下の地面が変われば古い高さが残る（町の近くに山を足して、町のならしの高さが変わったときなど）。
	// 変更の前と後で生成物ごとの入力ハッシュ（EvsWorldGen::ActorInputHashes。形が沿う地面の高さを含む）を比べ、違えば作り直す。
	// 反映は「ハッシュが同じなら残す」ので、ここも同じハッシュで決める（点や丸めを別に持つと、端だけ変わった道が古いまま残る）。
	// 変わっていない生成物は入れない（範囲に重なるだけで足すと、街道の大きな囲みの四角のせいで遠くの町の建物まで作り直す）。
	if (!Result.bFull && Result.Rects.Num() > 0)
	{
		const FEvsTerrainSampler SamplerBefore = Before.MakeTerrainSampler();
		const FEvsTerrainSampler SamplerAfter = After.MakeTerrainSampler();
		const FEvsGenTerrain GroundBefore(SamplerBefore, PlanBefore);
		const FEvsGenTerrain GroundAfter(SamplerAfter, PlanAfter);
		const TMap<FString, FString> HashesBefore = EvsWorldGen::ActorInputHashes(PlanBefore, GroundBefore);
		const TMap<FString, FString> HashesAfter = EvsWorldGen::ActorInputHashes(PlanAfter, GroundAfter);
		for (const TPair<FString, FString>& Pair : HashesAfter)
		{
			const FString* Old = HashesBefore.Find(Pair.Key);
			if (!Old || *Old != Pair.Value)
			{
				Result.ActorIds.Add(Pair.Key);
			}
		}
	}

	// 世界の 60% を超えたら全再生成（範囲と ID は参考として残す）。
	if (Result.AreaFraction > EvsWorldDirty::FullRegenFraction)
	{
		Result.bFull = true;
	}

	// 高さ・歩行格子・植生は、汚れ範囲に重なる 256m タイルごとに作り直す。植生の ID は "VEG_<x>_<y>"。
	for (const FBox2D& Rect : Result.Rects)
	{
		FIntPoint TileMin;
		FIntPoint TileMax;
		EvsDirtyTileRange(Rect, TileMin, TileMax);
		for (int32 X = TileMin.X; X <= TileMax.X; ++X)
		{
			for (int32 Y = TileMin.Y; Y <= TileMax.Y; ++Y)
			{
				Result.Tiles.Add(FIntPoint(X, Y));
				Result.ActorIds.Add(FString::Printf(TEXT("VEG_%d_%d"), X, Y));
			}
		}
	}
	return Result;
}

bool EvsWorldDirty::Contains(const FEvsDirtyArea& Dirty, const FVector2D& PointM)
{
	if (Dirty.bFull)
	{
		return true;
	}
	for (const FBox2D& Rect : Dirty.Rects)
	{
		if (PointM.X >= Rect.Min.X && PointM.X <= Rect.Max.X && PointM.Y >= Rect.Min.Y && PointM.Y <= Rect.Max.Y)
		{
			return true;
		}
	}
	return false;
}
