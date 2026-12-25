#include "EvsTownLayout.h"
#include "EvsRng.h"
#include "EvsWorldGen.h"

// 町の街路と区画（G4）。仕様は 03_生成規則.md「G4 町の街路と区画」。
// 乱数は EvsRng::Hash だけを使い、TMap の巡回順に結果を依存させない。
// Unity ビルドで他のファイルと名前がぶつからないよう、ファイル内の道具は EvsLay で始める。

namespace
{
	// ---- 定数（定数表） ----
	constexpr double EvsLayMainWidthM = 8.0;
	constexpr double EvsLaySubWidthM = 5.0;
	constexpr double EvsLayGridSubWidthM = 6.0;
	constexpr double EvsLayAccessWidthM = 3.0;
	constexpr double EvsLaySetbackM = 2.0;		// 街路の縁から建物の正面までの下がり
	constexpr double EvsLayMarginM = 1.5;		// 建物の底面の周りの余白
	constexpr double EvsLayGridBlockX = 40.0;	// 街区の X 方向の長さ
	constexpr double EvsLayGridBlockY = 30.0;	// 街区の Y 方向の長さ
	constexpr double EvsLayMinGateSepDeg = 30.0;
	constexpr double EvsLayGateKeepDeg = 45.0;
	constexpr double EvsLayAccessNearM = 4.0;	// 扉の外の点から街路の縁までの許容距離
	constexpr double EvsLayAccessStraightMaxM = 40.0;

	// ---- 角度 ----
	double EvsLayNormDeg(double A)
	{
		A = FMath::Fmod(A, 360.0);
		if (A > 180.0)
		{
			A -= 360.0;
		}
		else if (A <= -180.0)
		{
			A += 360.0;
		}
		return A;
	}

	FVector2D EvsLayDir(double AngleDeg)
	{
		const double Rad = FMath::DegreesToRadians(AngleDeg);
		return FVector2D(FMath::Cos(Rad), FMath::Sin(Rad));
	}

	double EvsLayAngleOf(const FVector2D& V)
	{
		return FMath::RadiansToDegrees(FMath::Atan2(V.Y, V.X));
	}

	// ---- 段々の町 ----
	// 段の軸は、基本地形から求めた基準面の登る向き（FitTownPad。EvsWorldGen と同じ計算）を町座標へ直したもの。
	// 町の地面と街路の並びが同じ軸を使うよう、配置の側でも同じ関数から引く（文書や呼び出しの形を変えずに済む）。
	struct FEvsLayTerrace
	{
		int32 Count = 0;			// 段の数。0 なら普通の町
		FVector2D Axis = FVector2D(1.0, 0.0);	// 登る向き（町座標の単位ベクトル）
		double AxisDeg = 0.0;		// 同じ向きの角度（0 度 = 町座標の +X）
		double R = 0.0;
		double Width = 0.0;			// 段の幅（軸の方向）

		FVector2D Perp() const { return FVector2D(-Axis.Y, Axis.X); }
		// 段 K の中心線の、軸の上の位置 u。
		double CenterU(int32 K) const { return -R + (K + 0.5) * Width; }
		// 段 K の横道の中心線の位置 u（段の下端の壁から離して、段の低い端に沿う）。
		double CrossU(int32 K) const { return EvsWorldGen::TerraceCrossStreetU(R, Count, K); }
	};

	FEvsLayTerrace EvsLayTerraceOf(const FEvsWorldDoc& Doc, const FEvsTownDef& Town)
	{
		FEvsLayTerrace T;
		if (Town.Terraces < 2)
		{
			return T;
		}
		const FEvsGenTownPad Pad = EvsWorldGen::FitTownPad(Doc.MakeTerrainSampler(), Town);
		if (Pad.TerraceCount < 2)
		{
			return T;
		}
		T.Count = Pad.TerraceCount;
		T.R = Town.RadiusM;
		T.Width = 2.0 * Town.RadiusM / T.Count;
		const double Rad = FMath::DegreesToRadians(Town.YawDeg);
		// 世界の向きを町座標へ（町の向きの逆回し）。
		const double Cs = FMath::Cos(Rad);
		const double Sn = FMath::Sin(Rad);
		T.Axis = FVector2D(Pad.TerraceDir.X * Cs + Pad.TerraceDir.Y * Sn, -Pad.TerraceDir.X * Sn + Pad.TerraceDir.Y * Cs).GetSafeNormal();
		T.AxisDeg = FMath::RadiansToDegrees(FMath::Atan2(T.Axis.Y, T.Axis.X));
		return T;
	}

	bool EvsLayParseType(const FString& Name, EEvsBuildingType& OutType)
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

	// ---- 幾何 ----
	// 向きのある長方形。AxF は正面の向き（奥行の方向）、AxW は幅の方向。
	struct FEvsLayRect
	{
		FVector2D C = FVector2D::ZeroVector;
		FVector2D AxF = FVector2D(1.0, 0.0);
		FVector2D AxW = FVector2D(0.0, 1.0);
		double HalfF = 0.0;	// 奥行の半分
		double HalfW = 0.0;	// 幅の半分
	};

	FEvsLayRect EvsLayMakeRect(const FVector2D& Center, double YawDeg, double Width, double Depth, double Margin)
	{
		FEvsLayRect Rc;
		Rc.C = Center;
		Rc.AxF = EvsLayDir(YawDeg);
		Rc.AxW = FVector2D(-Rc.AxF.Y, Rc.AxF.X);
		Rc.HalfF = Depth * 0.5 + Margin;
		Rc.HalfW = Width * 0.5 + Margin;
		return Rc;
	}

	void EvsLayCorners(const FEvsLayRect& Rc, FVector2D Out[4])
	{
		Out[0] = Rc.C + Rc.AxF * Rc.HalfF + Rc.AxW * Rc.HalfW;
		Out[1] = Rc.C + Rc.AxF * Rc.HalfF - Rc.AxW * Rc.HalfW;
		Out[2] = Rc.C - Rc.AxF * Rc.HalfF - Rc.AxW * Rc.HalfW;
		Out[3] = Rc.C - Rc.AxF * Rc.HalfF + Rc.AxW * Rc.HalfW;
	}

	FVector2D EvsLayToLocal(const FEvsLayRect& Rc, const FVector2D& P)
	{
		const FVector2D D = P - Rc.C;
		return FVector2D(FVector2D::DotProduct(D, Rc.AxF), FVector2D::DotProduct(D, Rc.AxW));
	}

	// 長方形どうしの重なり（分離軸）。接するだけなら重ならない。
	bool EvsLayRectsOverlap(const FEvsLayRect& A, const FEvsLayRect& B)
	{
		const FVector2D Axes[4] = { A.AxF, A.AxW, B.AxF, B.AxW };
		const FVector2D Delta = B.C - A.C;
		for (const FVector2D& Axis : Axes)
		{
			const double Dist = FMath::Abs(FVector2D::DotProduct(Delta, Axis));
			const double RA = A.HalfF * FMath::Abs(FVector2D::DotProduct(A.AxF, Axis)) + A.HalfW * FMath::Abs(FVector2D::DotProduct(A.AxW, Axis));
			const double RB = B.HalfF * FMath::Abs(FVector2D::DotProduct(B.AxF, Axis)) + B.HalfW * FMath::Abs(FVector2D::DotProduct(B.AxW, Axis));
			if (Dist >= RA + RB)
			{
				return false;
			}
		}
		return true;
	}

	FVector2D EvsLayClosestOnSeg(const FVector2D& P, const FVector2D& A, const FVector2D& B)
	{
		const FVector2D AB = B - A;
		const double L2 = AB.SizeSquared();
		if (L2 < 1e-18)
		{
			return A;
		}
		const double T = FMath::Clamp(FVector2D::DotProduct(P - A, AB) / L2, 0.0, 1.0);
		return A + AB * T;
	}

	double EvsLayPointSegDist(const FVector2D& P, const FVector2D& A, const FVector2D& B)
	{
		return FVector2D::Distance(P, EvsLayClosestOnSeg(P, A, B));
	}

	// 線分と長方形（中身を含む）の最短距離。交わるなら 0。
	double EvsLaySegRectDist(const FVector2D& A, const FVector2D& B, const FEvsLayRect& Rc)
	{
		const FVector2D P0 = EvsLayToLocal(Rc, A);
		const FVector2D P1 = EvsLayToLocal(Rc, B);
		const FVector2D D = P1 - P0;
		const double Lo[2] = { -Rc.HalfF, -Rc.HalfW };
		const double Hi[2] = { Rc.HalfF, Rc.HalfW };
		const double Pp[2] = { P0.X, P0.Y };
		const double Dd[2] = { D.X, D.Y };
		double T0 = 0.0;
		double T1 = 1.0;
		bool bHit = true;
		for (int32 Axis = 0; Axis < 2 && bHit; ++Axis)
		{
			if (FMath::Abs(Dd[Axis]) < 1e-12)
			{
				if (Pp[Axis] < Lo[Axis] || Pp[Axis] > Hi[Axis])
				{
					bHit = false;
				}
			}
			else
			{
				double Ta = (Lo[Axis] - Pp[Axis]) / Dd[Axis];
				double Tb = (Hi[Axis] - Pp[Axis]) / Dd[Axis];
				if (Ta > Tb)
				{
					Swap(Ta, Tb);
				}
				T0 = FMath::Max(T0, Ta);
				T1 = FMath::Min(T1, Tb);
				if (T0 > T1)
				{
					bHit = false;
				}
			}
		}
		if (bHit)
		{
			return 0.0;
		}
		auto BoxDist = [&Rc](const FVector2D& P)
		{
			const double DX = FMath::Max(FMath::Abs(P.X) - Rc.HalfF, 0.0);
			const double DY = FMath::Max(FMath::Abs(P.Y) - Rc.HalfW, 0.0);
			return FMath::Sqrt(DX * DX + DY * DY);
		};
		double Best = FMath::Min(BoxDist(P0), BoxDist(P1));
		for (int32 SX = -1; SX <= 1; SX += 2)
		{
			for (int32 SY = -1; SY <= 1; SY += 2)
			{
				const FVector2D Corner(Rc.HalfF * SX, Rc.HalfW * SY);
				Best = FMath::Min(Best, EvsLayPointSegDist(Corner, P0, P1));
			}
		}
		return Best;
	}

	bool EvsLayPointInRect(const FEvsLayRect& Rc, const FVector2D& P)
	{
		const FVector2D L = EvsLayToLocal(Rc, P);
		return FMath::Abs(L.X) <= Rc.HalfF && FMath::Abs(L.Y) <= Rc.HalfW;
	}

	bool EvsLayPointInPolygon(const TArray<FVector2D>& Poly, const FVector2D& P)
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

	bool EvsLayPolygonOverlapsRect(const TArray<FVector2D>& Poly, const FEvsLayRect& Rc)
	{
		if (Poly.Num() < 3)
		{
			return false;
		}
		for (int32 I = 0; I < Poly.Num(); ++I)
		{
			if (EvsLaySegRectDist(Poly[I], Poly[(I + 1) % Poly.Num()], Rc) < 1e-9)
			{
				return true;	// 辺が長方形に触れる・入る
			}
		}
		return EvsLayPointInPolygon(Poly, Rc.C);	// 長方形が多角形の内側にすっぽり入る
	}

	// ---- 作業の状態 ----
	struct FEvsLayStreetGeo
	{
		FString Key;
		TArray<FVector2D> Pts;
		double HalfW = 0.0;
	};

	struct FEvsLayCtx
	{
		double R = 0.0;
		bool bPlazaCircle = true;
		double PlazaR = 0.0;
		FVector2D PlazaC = FVector2D::ZeroVector;		// 円の広場の中心（普通は町の原点。段々の町は一番上の段の中心）
		FEvsLayRect PlazaRect;							// 長方形の広場（軸に平行）
		FEvsLayTerrace Terrace;							// 段々の町の軸（Count が 0 なら使わない）
		TArray<FEvsLayStreetGeo> Streets;
		TArray<FEvsLayRect> Built;						// 置いた建物（余白なし）
		TArray<TArray<FVector2D>> NoBuildPolys;			// 町座標へ直した noBuilding の範囲
		TArray<TArray<FVector2D>> RiverKeepLines;		// 町座標へ直した、町を横切る川（riverCrossings）の中心線
		TArray<double> RiverKeepDistM;					// 同じ並びの、中心線から底面までの最小の距離（川幅の半分 + 4m）

		// 余白つきの底面を、この位置に置いてよいか。
		// Slack は、他の建物との間に余分に空ける距離（置くときは 1cm。残すかどうかの確認では 0）。
		bool CanPlace(const FVector2D& Center, double YawDeg, double Width, double Depth, double Slack = 0.01) const
		{
			const FEvsLayRect Rc = EvsLayMakeRect(Center, YawDeg, Width, Depth, EvsLayMarginM);
			FVector2D Corners[4];
			EvsLayCorners(Rc, Corners);
			for (const FVector2D& Corner : Corners)
			{
				if (Corner.SizeSquared() > R * R)
				{
					return false;
				}
			}
			// 広場。
			if (bPlazaCircle)
			{
				const FVector2D L = EvsLayToLocal(Rc, PlazaC);
				const double DX = FMath::Max(FMath::Abs(L.X) - Rc.HalfF, 0.0);
				const double DY = FMath::Max(FMath::Abs(L.Y) - Rc.HalfW, 0.0);
				if (DX * DX + DY * DY < PlazaR * PlazaR)
				{
					return false;
				}
			}
			else if (EvsLayRectsOverlap(Rc, PlazaRect))
			{
				return false;
			}
			// 他の建物：両方の底面に 1.5m の余白を付けて重ならない（建物の間は 3m 以上。編集の検査 CHK-04 と同じ読み方。DEC-127）。
			for (const FEvsLayRect& Other : Built)
			{
				FEvsLayRect OtherMargin = Other;
				OtherMargin.HalfF += EvsLayMarginM + Slack;	// ちょうど接する（間がちょうど 3m）は、編集の検査が重なりとみなすので 1cm 余分に空ける
				OtherMargin.HalfW += EvsLayMarginM + Slack;
				if (EvsLayRectsOverlap(Rc, OtherMargin))
				{
					return false;
				}
			}
			// 保護範囲。
			for (const TArray<FVector2D>& Poly : NoBuildPolys)
			{
				if (EvsLayPolygonOverlapsRect(Poly, Rc))
				{
					return false;
				}
			}
			// 町を横切る川：中心線から（川幅の半分 + 4m）以内に底面を置かない（DEC-314）。
			{
				const FEvsLayRect Footprint = EvsLayMakeRect(Center, YawDeg, Width, Depth, 0.0);
				for (int32 K = 0; K < RiverKeepLines.Num(); ++K)
				{
					const TArray<FVector2D>& Line = RiverKeepLines[K];
					for (int32 I = 0; I + 1 < Line.Num(); ++I)
					{
						if (EvsLaySegRectDist(Line[I], Line[I + 1], Footprint) < RiverKeepDistM[K])
						{
							return false;
						}
					}
				}
			}
			// 段々の町：段の境目（壁）と階段の道から、余白つきの底面を TerraceKeepoutM 以上離す。
			if (Terrace.Count >= 2)
			{
				const FVector2D PerpAxis = Terrace.Perp();
				const double ExtentU = Rc.HalfF * FMath::Abs(FVector2D::DotProduct(Rc.AxF, Terrace.Axis)) + Rc.HalfW * FMath::Abs(FVector2D::DotProduct(Rc.AxW, Terrace.Axis));
				const double ExtentV = Rc.HalfF * FMath::Abs(FVector2D::DotProduct(Rc.AxF, PerpAxis)) + Rc.HalfW * FMath::Abs(FVector2D::DotProduct(Rc.AxW, PerpAxis));
				const double CenterU = FVector2D::DotProduct(Rc.C, Terrace.Axis);
				const double CenterV = FVector2D::DotProduct(Rc.C, PerpAxis);
				for (int32 J = 1; J < Terrace.Count; ++J)
				{
					const double Boundary = -Terrace.R + J * Terrace.Width;
					if (FMath::Abs(CenterU - Boundary) < ExtentU + EvsWorldGen::TerraceKeepoutM)
					{
						return false;
					}
				}
				if (FMath::Abs(CenterV) < ExtentV + EvsWorldGen::StairLaneHalfWidthM + EvsWorldGen::TerraceKeepoutM)
				{
					return false;
				}
			}
			// 街路。
			const double Reach = FMath::Sqrt(Rc.HalfF * Rc.HalfF + Rc.HalfW * Rc.HalfW);
			for (const FEvsLayStreetGeo& Street : Streets)
			{
				for (int32 I = 0; I + 1 < Street.Pts.Num(); ++I)
				{
					const FVector2D& A = Street.Pts[I];
					const FVector2D& B = Street.Pts[I + 1];
					// 外接円での素早い除外。
					if (EvsLayPointSegDist(Rc.C, A, B) > Reach + Street.HalfW)
					{
						continue;
					}
					if (EvsLaySegRectDist(A, B, Rc) < Street.HalfW)
					{
						return false;
					}
				}
			}
			return true;
		}
	};

	// 折れ線に沿って道のりで位置と向きを引く道具。
	struct FEvsLayPath
	{
		TArray<FVector2D> Pts;
		TArray<double> Cum;
		double Len = 0.0;

		explicit FEvsLayPath(const TArray<FVector2D>& InPts)
			: Pts(InPts)
		{
			Cum.Add(0.0);
			for (int32 I = 1; I < Pts.Num(); ++I)
			{
				Len += FVector2D::Distance(Pts[I - 1], Pts[I]);
				Cum.Add(Len);
			}
		}

		void Sample(double T, FVector2D& OutP, FVector2D& OutTan) const
		{
			int32 Seg = 0;
			while (Seg + 2 < Pts.Num() && Cum[Seg + 1] < T)
			{
				++Seg;
			}
			const FVector2D& A = Pts[Seg];
			const FVector2D& B = Pts[Seg + 1];
			const double SegLen = FMath::Max(Cum[Seg + 1] - Cum[Seg], 1e-9);
			const double U = FMath::Clamp((T - Cum[Seg]) / SegLen, 0.0, 1.0);
			OutP = A + (B - A) * U;
			OutTan = (B - A).GetSafeNormal();
		}
	};

	// ---- 門の解決の補助 ----
	struct FEvsLayGateItem
	{
		FString ConnectionId;
		FString GateId;
		double AngleDeg = 0.0;
		bool bFixed = false;
	};

	// ---- 区画の置き方 ----
	struct FEvsLayPlacer
	{
		FEvsLayCtx& Ctx;
		FEvsTownLayout& Out;
		TArray<int32> Order;		// 街路の並び（Ctx.Streets の添字）
		TArray<int32> LastSide;		// 街路ごとに、最後に置いた側（+1/-1）
		int32 AutoSerial = 0;

		FEvsLayPlacer(FEvsLayCtx& InCtx, FEvsTownLayout& InOut)
			: Ctx(InCtx)
			, Out(InOut)
		{
		}

		bool Commit(EEvsBuildingType Type, const FVector2D& Center, double YawDeg, const FString& StreetKey)
		{
			const FVector Size = EvsWorldDocOps::BuildingSizeM(Type);	// （幅, 奥行, 高さ）
			if (!Ctx.CanPlace(Center, YawDeg, Size.X, Size.Y))
			{
				return false;
			}
			FEvsLayoutBuilding B;
			B.Key = FString::Printf(TEXT("AUTO-%d"), AutoSerial++);
			B.Type = Type;
			B.LocalPos = Center;
			B.LocalYawDeg = YawDeg;
			B.StreetKey = StreetKey;
			Out.Buildings.Add(B);
			Ctx.Built.Add(EvsLayMakeRect(Center, YawDeg, Size.X, Size.Y, 0.0));
			return true;
		}

		// 広場の周り（広場に面する位置）を 1m 刻みで試す。
		bool TryPlaza(EEvsBuildingType Type)
		{
			const FVector Size = EvsWorldDocOps::BuildingSizeM(Type);
			const double Depth = Size.Y;
			if (Ctx.bPlazaCircle)
			{
				const double Rp = Ctx.PlazaR;
				const int32 Steps = FMath::Max(8, FMath::CeilToInt(2.0 * UE_DOUBLE_PI * Rp));
				for (int32 K = 0; K < Steps; ++K)
				{
					const double Ang = 2.0 * UE_DOUBLE_PI * K / Steps;
					const FVector2D N(FMath::Cos(Ang), FMath::Sin(Ang));
					const FVector2D Center = Ctx.PlazaC + N * (Rp + EvsLaySetbackM + Depth * 0.5);
					if (Commit(Type, Center, EvsLayAngleOf(-N), TEXT("PLAZA")))
					{
						return true;
					}
				}
				return false;
			}
			const double HX = Ctx.PlazaRect.HalfF;	// PlazaRect は AxF = +X
			const double HY = Ctx.PlazaRect.HalfW;
			struct FSide { FVector2D N; FVector2D T; double Edge; double HalfLen; };
			const FSide Sides[4] = {
				{ FVector2D(1, 0), FVector2D(0, 1), HX, HY },
				{ FVector2D(0, 1), FVector2D(-1, 0), HY, HX },
				{ FVector2D(-1, 0), FVector2D(0, -1), HX, HY },
				{ FVector2D(0, -1), FVector2D(1, 0), HY, HX },
			};
			for (const FSide& Side : Sides)
			{
				for (double S = -Side.HalfLen; S <= Side.HalfLen + 1e-9; S += 1.0)
				{
					const FVector2D Center = Side.N * (Side.Edge + EvsLaySetbackM + Depth * 0.5) + Side.T * S;
					if (Commit(Type, Center, EvsLayAngleOf(-Side.N), TEXT("PLAZA")))
					{
						return true;
					}
				}
			}
			return false;
		}

		// 街路に沿って始点から 1m 刻み。街路の両側を交互に試す。
		bool TryStreet(EEvsBuildingType Type, int32 StreetIndex)
		{
			const FVector Size = EvsWorldDocOps::BuildingSizeM(Type);
			const double Depth = Size.Y;
			const FEvsLayStreetGeo& Street = Ctx.Streets[StreetIndex];
			if (Street.Pts.Num() < 2)
			{
				return false;
			}
			const FEvsLayPath Path(Street.Pts);
			const int32 Pref = LastSide[StreetIndex] > 0 ? -1 : 1;
			for (double T = 0.0; T <= Path.Len + 1e-9; T += 1.0)
			{
				FVector2D P, Tan;
				Path.Sample(T, P, Tan);
				const FVector2D N(-Tan.Y, Tan.X);
				for (int32 K = 0; K < 2; ++K)
				{
					const int32 Side = K == 0 ? Pref : -Pref;
					const FVector2D Center = P + N * (Side * (Street.HalfW + EvsLaySetbackM + Depth * 0.5));
					if (Commit(Type, Center, EvsLayAngleOf(N * (-Side)), Street.Key))
					{
						LastSide[StreetIndex] = Side;
						return true;
					}
				}
			}
			return false;
		}

		bool PlaceOne(EEvsBuildingType Type)
		{
			if (TryPlaza(Type))
			{
				return true;
			}
			for (const int32 Index : Order)
			{
				if (TryStreet(Type, Index))
				{
					return true;
				}
			}
			return false;
		}
	};

	// ---- 街路の組み立て ----
	void EvsLayAddStreet(FEvsTownLayout& Out, const TCHAR* Key, const TCHAR* Kind, double Width, const TArray<FVector2D>& Pts)
	{
		FEvsLayoutStreet S;
		S.Key = Key;
		S.Kind = Kind;
		S.WidthM = Width;
		S.PointsLocal = Pts;
		Out.Streets.Add(MoveTemp(S));
	}

	// 広場中心型。Order には街路の並び（Out.Streets の添字）を入れる。
	void EvsLayBuildOrganic(const FEvsTownDef& Town, const TArray<FEvsLayoutGate>& Gates, FEvsTownLayout& Out, TArray<int32>& OutOrder)
	{
		const double R = Town.RadiusM;
		const double Rp = FMath::Clamp(R * 0.14, 14.0, 30.0);
		Out.Plaza.bCircle = true;
		Out.Plaza.RadiusM = Rp;

		TArray<double> Radials;
		TArray<int32> MainIdx;
		for (const FEvsLayoutGate& Gate : Gates)
		{
			// 名前とずれの種は接続 ID から決める（門 ID は補完で後から付くので、付く前後で街路が変わらないように。DEC-127）。
			const FString IdText = Gate.ConnectionId;
			const FVector2D D = EvsLayDir(Gate.AngleDeg);
			const FVector2D Perp(-D.Y, D.X);
			const FVector2D P0 = D * Rp;
			const FVector2D P2 = D * R;
			const double Unit = EvsRng::Unit(EvsRng::Hash(static_cast<uint64>(Town.Seed), EvsRng::HashString(IdText), 11));
			const double Offset = (Unit * 2.0 - 1.0) * R * 0.04;
			const FVector2D Mid = (P0 + P2) * 0.5 + Perp * Offset;
			FEvsLayoutStreet S;
			S.Key = FString(TEXT("MAIN/")) + IdText;
			S.Kind = TEXT("main");
			S.WidthM = EvsLayMainWidthM;
			S.PointsLocal = { P0, Mid, P2 };
			S.GateId = Gate.GateId;
			S.ConnectionId = Gate.ConnectionId;
			MainIdx.Add(Out.Streets.Add(MoveTemp(S)));
			Radials.Add(Gate.AngleDeg);
		}

		// 追加の放射路：放射路が 3 本になるまで、最も広い角度の中央へ。
		TArray<int32> ExtraIdx;
		while (Radials.Num() < 3)
		{
			double Angle = 0.0;
			if (Radials.Num() > 0)
			{
				TArray<double> Sorted;
				for (const double A : Radials)
				{
					Sorted.Add(EvsLayNormDeg(A) < 0.0 ? EvsLayNormDeg(A) + 360.0 : EvsLayNormDeg(A));
				}
				Sorted.Sort();
				double BestGap = -1.0;
				for (int32 I = 0; I < Sorted.Num(); ++I)
				{
					const double Next = I + 1 < Sorted.Num() ? Sorted[I + 1] : Sorted[0] + 360.0;
					const double Gap = Next - Sorted[I];
					if (Gap > BestGap + 1e-9)
					{
						BestGap = Gap;
						Angle = Sorted[I] + Gap * 0.5;
					}
				}
			}
			const FVector2D D = EvsLayDir(Angle);
			FEvsLayoutStreet S;
			S.Key = FString::Printf(TEXT("RADIAL-%d"), Radials.Num());
			S.Kind = TEXT("sub");
			S.WidthM = EvsLaySubWidthM;
			S.PointsLocal = { D * Rp, D * (R * 0.85) };
			ExtraIdx.Add(Out.Streets.Add(MoveTemp(S)));
			Radials.Add(Angle);
		}

		// 環状路：半径 R×0.55 で、隣り合う放射路を結ぶ多角形（1 周で閉じる）。
		int32 RingIdx = INDEX_NONE;
		if (R >= 110.0)
		{
			TArray<double> Sorted;
			for (const double A : Radials)
			{
				const double N = EvsLayNormDeg(A);
				Sorted.Add(N < 0.0 ? N + 360.0 : N);
			}
			Sorted.Sort();
			const double Rr = R * 0.55;
			TArray<FVector2D> Pts;
			for (int32 I = 0; I < Sorted.Num(); ++I)
			{
				const double Next = I + 1 < Sorted.Num() ? Sorted[I + 1] : Sorted[0] + 360.0;
				const double Gap = Next - Sorted[I];
				// 隣り合う放射路の間が広いときに、環が円の内側を横切らないよう 45 度ごとに頂点を入れる【暫定】。
				const int32 Steps = FMath::Max(1, FMath::CeilToInt(Gap / 45.0));
				for (int32 K = 0; K < Steps; ++K)
				{
					Pts.Add(EvsLayDir(Sorted[I] + Gap * K / Steps) * Rr);
				}
			}
			if (Pts.Num() > 0)
			{
				const FVector2D First = Pts[0];	// 自分の要素をそのまま足すと、配列が伸びたときに読む先が無くなる
				Pts.Add(First);
			}
			FEvsLayoutStreet S;
			S.Key = TEXT("RING");
			S.Kind = TEXT("sub");
			S.WidthM = EvsLaySubWidthM;
			S.PointsLocal = MoveTemp(Pts);
			RingIdx = Out.Streets.Add(MoveTemp(S));
		}

		// 区画の順：広場の周囲 → 主街路 → 環状路 → 追加の放射路。
		OutOrder = MainIdx;
		if (RingIdx != INDEX_NONE)
		{
			OutOrder.Add(RingIdx);
		}
		OutOrder.Append(ExtraIdx);
	}

	// 段々の町：登る向きの主街路（階段の道に重なる）と、段ごとの横道。広場は一番上の段の中心。
	// 門はすべて低い側の端にあるので、1 本目の主街路は低い端から広場の下の縁まで、2 本目以降の門は軸に直角な線で主街路へつなぐ。
	// 横道は各段の低い端（下の壁から 3m 離れた所）に引き、建物は坂の上側に並べる。
	// 広場は段の境目をまたがないよう、段の幅の半分より小さくする【仮】。
	void EvsLayBuildTerraced(const FEvsTownDef& Town, const FEvsLayTerrace& Terrace, const TArray<FEvsLayoutGate>& Gates, FEvsTownLayout& Out, TArray<int32>& OutOrder)
	{
		const double R = Town.RadiusM;
		const FVector2D Axis = Terrace.Axis;
		const FVector2D Perp = Terrace.Perp();
		const double TopU = Terrace.CenterU(Terrace.Count - 1);
		const FVector2D PlazaCenter = Axis * TopU;
		double Rp = FMath::Clamp(R * 0.14, 14.0, 30.0);
		Rp = FMath::Min(Rp, Terrace.Width * 0.5 - 1.0);
		Rp = FMath::Min(Rp, R - PlazaCenter.Size() - 1.0);
		Rp = FMath::Max(Rp, 5.0);
		Out.Plaza.bCircle = true;
		Out.Plaza.RadiusM = Rp;
		Out.Plaza.CenterLocal = PlazaCenter;

		// 主街路（階段の道に重なる）：低い端 → 広場の下の縁。広場の上に 5m 以上残るなら、上の縁 → 高い端も作る。
		TArray<int32> MainIdx;
		{
			FEvsLayoutStreet S;
			const FEvsLayoutGate* First = Gates.Num() > 0 ? &Gates[0] : nullptr;
			S.Key = First ? FString(TEXT("MAIN/")) + First->ConnectionId : FString(TEXT("MAIN"));
			S.Kind = TEXT("main");
			S.WidthM = EvsLayMainWidthM;
			S.PointsLocal = { Axis * -R, Axis * (TopU - Rp) };
			if (First)
			{
				S.GateId = First->GateId;
				S.ConnectionId = First->ConnectionId;
			}
			MainIdx.Add(Out.Streets.Add(MoveTemp(S)));
		}
		if (R - (TopU + Rp) >= 5.0)
		{
			FEvsLayoutStreet S;
			S.Key = TEXT("MAIN-HIGH");
			S.Kind = TEXT("main");
			S.WidthM = EvsLayMainWidthM;
			S.PointsLocal = { Axis * (TopU + Rp), Axis * R };
			MainIdx.Add(Out.Streets.Add(MoveTemp(S)));
		}
		// 2 本目以降の門：門から、同じ段の軸に直角な線で主街路へ。
		for (int32 G = 1; G < Gates.Num(); ++G)
		{
			const FEvsLayoutGate& Gate = Gates[G];
			const FVector2D GatePos = EvsLayDir(Gate.AngleDeg) * R;
			const double U = FVector2D::DotProduct(GatePos, Axis);
			FEvsLayoutStreet S;
			S.Key = FString(TEXT("MAIN/")) + Gate.ConnectionId;
			S.Kind = TEXT("main");
			S.WidthM = EvsLayMainWidthM;
			S.PointsLocal = { GatePos, Axis * U };
			S.GateId = Gate.GateId;
			S.ConnectionId = Gate.ConnectionId;
			MainIdx.Add(Out.Streets.Add(MoveTemp(S)));
		}

		// 段ごとの横道：各段の低い端（下の壁）に沿って、壁から TerraceKeepoutM 離して引く（中心線 u = 段の下端 + 3m + 幅/2）。
		// 建物は坂の上側（次の壁を背にする側）だけに並ぶ。下側は壁の keep-out で置けない。段の中心線に引くと、両側とも壁の keep-out で
		// 奥行きが足りず、1 棟も置けなかった。横道は主街路と端点を共有しなくてよい（置き場の判定も入口の判定も、街路との距離だけで見る）。
		// 一番上の段は、広場の円をよけて、広場の縁の外から弦の端までを、左右の 2 本にする。
		TArray<int32> CrossIdx;
		for (int32 K = Terrace.Count - 1; K >= 0; --K)
		{
			const double U = Terrace.CrossU(K);
			const double Half = FMath::Sqrt(FMath::Max(R * R - U * U, 0.0)) - 4.0;
			if (Half < 3.0)
			{
				continue;
			}
			if (K == Terrace.Count - 1)
			{
				// 広場の円と、横道の幅（±SubWidth/2）がいちばん近づく所の弦の半分。その外から始める。
				const double NearU = FMath::Max(FMath::Abs(TopU - U) - EvsLaySubWidthM * 0.5, 0.0);
				const double Start = (NearU < Rp ? FMath::Sqrt(Rp * Rp - NearU * NearU) : 0.0) + 0.5;
				for (int32 Side = 1; Side >= -1; Side -= 2)
				{
					if (Half - Start < 3.0)
					{
						continue;
					}
					FEvsLayoutStreet S;
					S.Key = FString::Printf(TEXT("TERRACE-%d-%s"), K, Side > 0 ? TEXT("P") : TEXT("N"));
					S.Kind = TEXT("sub");
					S.WidthM = EvsLaySubWidthM;
					S.PointsLocal = { Axis * U + Perp * (Side * Start), Axis * U + Perp * (Side * Half) };
					CrossIdx.Add(Out.Streets.Add(MoveTemp(S)));
				}
				continue;
			}
			FEvsLayoutStreet S;
			S.Key = FString::Printf(TEXT("TERRACE-%d"), K);
			S.Kind = TEXT("sub");
			S.WidthM = EvsLaySubWidthM;
			S.PointsLocal = { Axis * U - Perp * Half, Axis * U + Perp * Half };
			CrossIdx.Add(Out.Streets.Add(MoveTemp(S)));
		}

		// 区画の順：広場の周囲 → 上の段から順に横道 → 主街路。
		OutOrder = CrossIdx;
		OutOrder.Append(MainIdx);
	}

	// 街区の寸法の表。c, r は 1 以上の番号（中心から外へ）。
	double EvsLayGridX0(int32 C) { return 4.0 + (EvsLayGridBlockX + EvsLayGridSubWidthM) * (C - 1); }
	double EvsLayGridX1(int32 C) { return EvsLayGridX0(C) + EvsLayGridBlockX; }
	double EvsLayGridY0(int32 R) { return 4.0 + (EvsLayGridBlockY + EvsLayGridSubWidthM) * (R - 1); }
	double EvsLayGridY1(int32 R) { return EvsLayGridY0(R) + EvsLayGridBlockY; }

	// 碁盤の目型。門の寄せ（街路の端を円周まで延ばす）もここで行い、Out.Gates の角度を更新する。
	void EvsLayBuildGrid(const FEvsTownDef& Town, FEvsTownLayout& Out, TArray<int32>& OutOrder)
	{
		const double R = Town.RadiusM;
		const double R2 = R * R;
		Out.Plaza.bCircle = false;
		Out.Plaza.HalfSizeM = FVector2D(EvsLayGridBlockX * 0.5, EvsLayGridBlockY * 0.5);

		auto Valid = [R2](int32 C, int32 Rr)
		{
			const double X = EvsLayGridX1(C);
			const double Y = EvsLayGridY1(Rr);
			return X * X + Y * Y <= R2;
		};
		int32 MaxC = 0;
		while (Valid(MaxC + 1, 1))
		{
			++MaxC;
		}
		int32 MaxR = 0;
		while (Valid(1, MaxR + 1))
		{
			++MaxR;
		}

		const double PlazaHX = Out.Plaza.HalfSizeM.X;
		const double PlazaHY = Out.Plaza.HalfSizeM.Y;
		const double XReach = MaxC > 0 ? FMath::Min(EvsLayGridX1(MaxC) + EvsLayGridSubWidthM * 0.5, R) : R;
		const double YReach = MaxR > 0 ? FMath::Min(EvsLayGridY1(MaxR) + EvsLayGridSubWidthM * 0.5, R) : R;

		// 中心の十字（主街路 8m）：広場の縁から外へ4本。
		TArray<int32> MainIdx;
		auto AddMain = [&](const TCHAR* Key, const FVector2D& A, const FVector2D& B)
		{
			if (FVector2D::Distance(A, B) >= 5.0)
			{
				FEvsLayoutStreet S;
				S.Key = Key;
				S.Kind = TEXT("main");
				S.WidthM = EvsLayMainWidthM;
				S.PointsLocal = { A, B };
				MainIdx.Add(Out.Streets.Add(MoveTemp(S)));
			}
		};
		AddMain(TEXT("GRID-Y-0P"), FVector2D(PlazaHX, 0.0), FVector2D(XReach, 0.0));
		AddMain(TEXT("GRID-X-0P"), FVector2D(0.0, PlazaHY), FVector2D(0.0, YReach));
		AddMain(TEXT("GRID-Y-0N"), FVector2D(-PlazaHX, 0.0), FVector2D(-XReach, 0.0));
		AddMain(TEXT("GRID-X-0N"), FVector2D(0.0, -PlazaHY), FVector2D(0.0, -YReach));

		// 街区の間の支街路（6m）。X 一定の線（GRID-X）と Y 一定の線（GRID-Y）。
		TArray<int32> SubIdx;
		for (int32 C = 1; C <= MaxC; ++C)
		{
			const double X = EvsLayGridX1(C) + EvsLayGridSubWidthM * 0.5;
			if (X > R - 1.0)
			{
				continue;
			}
			int32 RMax = 0;
			while (Valid(C, RMax + 1))
			{
				++RMax;
			}
			if (RMax == 0)
			{
				continue;
			}
			const double Y = FMath::Min(EvsLayGridY1(RMax) + EvsLayGridSubWidthM * 0.5, FMath::Sqrt(FMath::Max(R2 - X * X, 0.0)));
			for (int32 Sign = 1; Sign >= -1; Sign -= 2)
			{
				FEvsLayoutStreet S;
				S.Key = FString::Printf(TEXT("GRID-X-%c%d"), Sign > 0 ? TEXT('P') : TEXT('N'), C);
				S.Kind = TEXT("sub");
				S.WidthM = EvsLayGridSubWidthM;
				S.PointsLocal = { FVector2D(Sign * X, -Y), FVector2D(Sign * X, Y) };
				SubIdx.Add(Out.Streets.Add(MoveTemp(S)));
			}
		}
		for (int32 Rr = 1; Rr <= MaxR; ++Rr)
		{
			const double Y = EvsLayGridY1(Rr) + EvsLayGridSubWidthM * 0.5;
			if (Y > R - 1.0)
			{
				continue;
			}
			int32 CMax = 0;
			while (Valid(CMax + 1, Rr))
			{
				++CMax;
			}
			if (CMax == 0)
			{
				continue;
			}
			const double X = FMath::Min(EvsLayGridX1(CMax) + EvsLayGridSubWidthM * 0.5, FMath::Sqrt(FMath::Max(R2 - Y * Y, 0.0)));
			for (int32 Sign = 1; Sign >= -1; Sign -= 2)
			{
				FEvsLayoutStreet S;
				S.Key = FString::Printf(TEXT("GRID-Y-%c%d"), Sign > 0 ? TEXT('P') : TEXT('N'), Rr);
				S.Kind = TEXT("sub");
				S.WidthM = EvsLayGridSubWidthM;
				S.PointsLocal = { FVector2D(-X, Sign * Y), FVector2D(X, Sign * Y) };
				SubIdx.Add(Out.Streets.Add(MoveTemp(S)));
			}
		}

		// 門：方向に最も近い街路の端へ寄せ、その街路を円周まで延ばす。1つの端に1つの門【暫定】。
		struct FEnd { int32 Street; int32 PointIndex; bool bUsed; };
		TArray<FEnd> Ends;
		for (const int32 Index : MainIdx)
		{
			Ends.Add({ Index, 1, false });	// 主街路は外側の端だけ
		}
		for (const int32 Index : SubIdx)
		{
			Ends.Add({ Index, 0, false });
			Ends.Add({ Index, 1, false });
		}
		for (FEvsLayoutGate& Gate : Out.Gates)
		{
			int32 Best = INDEX_NONE;
			double BestDiff = TNumericLimits<double>::Max();
			for (int32 E = 0; E < Ends.Num(); ++E)
			{
				if (Ends[E].bUsed)
				{
					continue;
				}
				const FVector2D P = Out.Streets[Ends[E].Street].PointsLocal[Ends[E].PointIndex];
				const double Diff = FMath::Abs(EvsLayNormDeg(EvsLayAngleOf(P) - Gate.AngleDeg));
				if (Diff < BestDiff - 1e-9)
				{
					BestDiff = Diff;
					Best = E;
				}
			}
			if (Best == INDEX_NONE)
			{
				continue;
			}
			Ends[Best].bUsed = true;
			FEvsLayoutStreet& Street = Out.Streets[Ends[Best].Street];
			FVector2D& End = Street.PointsLocal[Ends[Best].PointIndex];
			// 街路は軸に平行：円周との交点まで延ばす。
			if (FMath::Abs(End.X) > FMath::Abs(End.Y))
			{
				End.X = (End.X >= 0.0 ? 1.0 : -1.0) * FMath::Sqrt(FMath::Max(R2 - End.Y * End.Y, 0.0));
			}
			else
			{
				End.Y = (End.Y >= 0.0 ? 1.0 : -1.0) * FMath::Sqrt(FMath::Max(R2 - End.X * End.X, 0.0));
			}
			if (Street.GateId.IsEmpty() && Street.ConnectionId.IsEmpty())
			{
				Street.GateId = Gate.GateId;
				Street.ConnectionId = Gate.ConnectionId;
			}
			Gate.AngleDeg = EvsLayAngleOf(End);
		}

		// 区画の順：広場の周囲 → 主街路（中心から外へ）→ 中心に近い街区の支街路。
		OutOrder = MainIdx;
		TArray<TPair<double, int32>> SubSorted;
		for (const int32 Index : SubIdx)
		{
			const TArray<FVector2D>& Pts = Out.Streets[Index].PointsLocal;
			SubSorted.Add(TPair<double, int32>(EvsLayPointSegDist(FVector2D::ZeroVector, Pts[0], Pts[1]), Index));
		}
		SubSorted.StableSort([&Out](const TPair<double, int32>& A, const TPair<double, int32>& B)
		{
			if (!FMath::IsNearlyEqual(A.Key, B.Key, 1e-6))
			{
				return A.Key < B.Key;
			}
			return Out.Streets[A.Value].Key < Out.Streets[B.Value].Key;
		});
		for (const TPair<double, int32>& Pair : SubSorted)
		{
			OutOrder.Add(Pair.Value);
		}
	}

	// ---- 支道 ----
	struct FEvsLayNode
	{
		float F;
		int32 Idx;
	};
	struct FEvsLayNodeLess
	{
		bool operator()(const FEvsLayNode& A, const FEvsLayNode& B) const
		{
			return A.F < B.F || (A.F == B.F && A.Idx < B.Idx);
		}
	};

	bool EvsLayOnStreet(const FEvsLayCtx& Ctx, const FVector2D& P)
	{
		for (const FEvsLayStreetGeo& Street : Ctx.Streets)
		{
			for (int32 I = 0; I + 1 < Street.Pts.Num(); ++I)
			{
				if (EvsLayPointSegDist(P, Street.Pts[I], Street.Pts[I + 1]) <= Street.HalfW)
				{
					return true;
				}
			}
		}
		return false;
	}

	// 町の中の 1m 格子で経路を探す。費用は距離（推定値 0 の A*。最短）。8方向。
	// 建物（手置き）は半幅 1.5m の余白をつけて避ける。始点は扉の外の点。終点は街路の上のどこか。
	bool EvsLayGridSearch(const FEvsLayCtx& Ctx, const FVector2D& Start, TArray<FVector2D>& OutPath)
	{
		const int32 I0 = FMath::CeilToInt(-Ctx.R - Start.X);
		const int32 I1 = FMath::FloorToInt(Ctx.R - Start.X);
		const int32 J0 = FMath::CeilToInt(-Ctx.R - Start.Y);
		const int32 J1 = FMath::FloorToInt(Ctx.R - Start.Y);
		if (I1 < I0 || J1 < J0 || I0 > 0 || I1 < 0 || J0 > 0 || J1 < 0)
		{
			return false;
		}
		const int32 W = I1 - I0 + 1;
		const int32 H = J1 - J0 + 1;
		auto Index = [&](int32 I, int32 J) { return (J - J0) * W + (I - I0); };
		auto Point = [&](int32 I, int32 J) { return FVector2D(Start.X + I, Start.Y + J); };

		TArray<uint8> Blocked;
		Blocked.Init(0, W * H);
		for (const FEvsLayRect& B : Ctx.Built)
		{
			FEvsLayRect E = B;
			E.HalfF += EvsLayAccessWidthM * 0.5 - 1e-6;
			E.HalfW += EvsLayAccessWidthM * 0.5 - 1e-6;
			const double Reach = FMath::Sqrt(E.HalfF * E.HalfF + E.HalfW * E.HalfW);
			const int32 MinI = FMath::Max(I0, FMath::FloorToInt(B.C.X - Start.X - Reach));
			const int32 MaxI = FMath::Min(I1, FMath::CeilToInt(B.C.X - Start.X + Reach));
			const int32 MinJ = FMath::Max(J0, FMath::FloorToInt(B.C.Y - Start.Y - Reach));
			const int32 MaxJ = FMath::Min(J1, FMath::CeilToInt(B.C.Y - Start.Y + Reach));
			for (int32 J = MinJ; J <= MaxJ; ++J)
			{
				for (int32 I = MinI; I <= MaxI; ++I)
				{
					if (EvsLayPointInRect(E, Point(I, J)))
					{
						Blocked[Index(I, J)] = 1;
					}
				}
			}
		}
		Blocked[Index(0, 0)] = 0;

		TArray<float> Dist;
		Dist.Init(TNumericLimits<float>::Max(), W * H);
		TArray<int32> Parent;
		Parent.Init(-1, W * H);
		TArray<FEvsLayNode> Heap;
		Dist[Index(0, 0)] = 0.0f;
		Heap.HeapPush(FEvsLayNode{ 0.0f, Index(0, 0) }, FEvsLayNodeLess());
		int32 Goal = INDEX_NONE;
		while (Heap.Num() > 0)
		{
			FEvsLayNode Top;
			Heap.HeapPop(Top, FEvsLayNodeLess());
			if (Top.F > Dist[Top.Idx])
			{
				continue;
			}
			const int32 CI = Top.Idx % W + I0;
			const int32 CJ = Top.Idx / W + J0;
			if (EvsLayOnStreet(Ctx, Point(CI, CJ)))
			{
				Goal = Top.Idx;
				break;
			}
			for (int32 DJ = -1; DJ <= 1; ++DJ)
			{
				for (int32 DI = -1; DI <= 1; ++DI)
				{
					if (DI == 0 && DJ == 0)
					{
						continue;
					}
					const int32 NI = CI + DI;
					const int32 NJ = CJ + DJ;
					if (NI < I0 || NI > I1 || NJ < J0 || NJ > J1 || Blocked[Index(NI, NJ)])
					{
						continue;
					}
					if (DI != 0 && DJ != 0 && (Blocked[Index(CI + DI, CJ)] || Blocked[Index(CI, CJ + DJ)]))
					{
						continue;	// 角抜けをしない
					}
					const float Cost = Top.F + ((DI != 0 && DJ != 0) ? 1.41421356f : 1.0f);
					const int32 NIdx = Index(NI, NJ);
					if (Cost < Dist[NIdx])
					{
						Dist[NIdx] = Cost;
						Parent[NIdx] = Top.Idx;
						Heap.HeapPush(FEvsLayNode{ Cost, NIdx }, FEvsLayNodeLess());
					}
				}
			}
		}
		if (Goal == INDEX_NONE)
		{
			return false;
		}
		TArray<FVector2D> Rev;
		for (int32 Cur = Goal; Cur != -1; Cur = Parent[Cur])
		{
			Rev.Add(Point(Cur % W + I0, Cur / W + J0));
		}
		// 始点から終点の順にし、一直線に並ぶ点を省く。
		TArray<FVector2D> Path;
		for (int32 K = Rev.Num() - 1; K >= 0; --K)
		{
			Path.Add(Rev[K]);
		}
		OutPath.Reset();
		for (int32 K = 0; K < Path.Num(); ++K)
		{
			if (K > 0 && K + 1 < Path.Num())
			{
				const FVector2D A = Path[K] - Path[K - 1];
				const FVector2D B = Path[K + 1] - Path[K];
				if (FMath::Abs(A.X * B.Y - A.Y * B.X) < 1e-9)
				{
					continue;
				}
			}
			OutPath.Add(Path[K]);
		}
		return OutPath.Num() >= 2;
	}

	// 扉の外の点（正面から 1.5m）が、街路か広場の縁から 4m 以内か（CHK-06 と同じ）。補完で残す自動の建物の条件に使う。
	bool EvsLayDoorReaches(const FEvsLayCtx& Ctx, const FEvsLayRect& Footprint)
	{
		const FVector2D Door = Footprint.C + Footprint.AxF * (Footprint.HalfF + EvsLayMarginM);
		for (const FEvsLayStreetGeo& Street : Ctx.Streets)
		{
			for (int32 I = 0; I + 1 < Street.Pts.Num(); ++I)
			{
				if (FVector2D::Distance(Door, EvsLayClosestOnSeg(Door, Street.Pts[I], Street.Pts[I + 1])) - Street.HalfW <= EvsLayAccessNearM)
				{
					return true;
				}
			}
		}
		if (Ctx.bPlazaCircle)
		{
			return FVector2D::Distance(Door, Ctx.PlazaC) - Ctx.PlazaR <= EvsLayAccessNearM;
		}
		const FVector2D L = EvsLayToLocal(Ctx.PlazaRect, Door);
		const double DX = FMath::Max(FMath::Abs(L.X) - Ctx.PlazaRect.HalfF, 0.0);
		const double DY = FMath::Max(FMath::Abs(L.Y) - Ctx.PlazaRect.HalfW, 0.0);
		return FMath::Sqrt(DX * DX + DY * DY) <= EvsLayAccessNearM;
	}

	// 手置きの建物の入口が街路から遠いときの支道。作れなければ false。
	// 扉の外の点から最も近い街路上の点まで直線。他の建物と重なる・40m 超なら格子で探す。
	// 戻り値 true のとき、OutNeeded が偽なら支道は要らない。
	bool EvsLayMakeAccess(const FEvsLayCtx& Ctx, const FEvsLayRect& Footprint, bool& OutNeeded, TArray<FVector2D>& OutPts)
	{
		OutNeeded = false;
		const double Depth = Footprint.HalfF * 2.0;
		const FVector2D Door = Footprint.C + Footprint.AxF * (Depth * 0.5 + EvsLayMarginM);
		double NearestEdge = TNumericLimits<double>::Max();
		FVector2D NearestPoint = Door;
		for (const FEvsLayStreetGeo& Street : Ctx.Streets)
		{
			for (int32 I = 0; I + 1 < Street.Pts.Num(); ++I)
			{
				const FVector2D Q = EvsLayClosestOnSeg(Door, Street.Pts[I], Street.Pts[I + 1]);
				const double Edge = FVector2D::Distance(Door, Q) - Street.HalfW;
				if (Edge < NearestEdge - 1e-9)
				{
					NearestEdge = Edge;
					NearestPoint = Q;
				}
			}
		}
		if (NearestEdge <= EvsLayAccessNearM)
		{
			return true;
		}
		OutNeeded = true;
		const double Length = FVector2D::Distance(Door, NearestPoint);
		if (Length <= EvsLayAccessStraightMaxM)
		{
			bool bClear = true;
			for (const FEvsLayRect& B : Ctx.Built)
			{
				if (EvsLaySegRectDist(Door, NearestPoint, B) < EvsLayAccessWidthM * 0.5 - 1e-6)
				{
					bClear = false;
					break;
				}
			}
			if (bClear)
			{
				OutPts = { Door, NearestPoint };
				return true;
			}
		}
		TArray<FVector2D> Path;
		if (!EvsLayGridSearch(Ctx, Door, Path))
		{
			return false;
		}
		OutPts = MoveTemp(Path);
		return true;
	}
}

// ---------------- EvsTownLayout ----------------

TArray<FEvsLayoutGate> EvsTownLayout::ResolveGates(const FEvsWorldDoc& Doc, const FEvsTownDef& Town)
{
	TArray<FEvsLayGateItem> Items;
	for (const FEvsConnectionDef& Connection : Doc.Roads.Connections)
	{
		const bool bFrom = Connection.FromTown == Town.Id;
		const bool bTo = Connection.ToTown == Town.Id;
		if (bFrom == bTo)
		{
			continue;	// この町に触れない、または同じ町どうし
		}
		// 相手の位置：町の中心。点で終わる道（DEC-437）は、その点。
		const FEvsTownDef* Other = Doc.FindTown(bFrom ? Connection.ToTown : Connection.FromTown);
		FVector2D OtherM = Other ? Other->Center : FVector2D::ZeroVector;
		if (bFrom ? !EvsWorldDocOps::ConnectionEndM(Doc, Connection, OtherM) : Other == nullptr)
		{
			continue;
		}
		const FVector2D Delta = OtherM - Town.Center;
		const double Bearing = EvsLayNormDeg(EvsLayAngleOf(Delta) - Town.YawDeg);

		FEvsLayGateItem Item;
		Item.ConnectionId = Connection.Id;
		Item.AngleDeg = Bearing;
		const FEvsGateDef* Stored = Town.Gates.FindByPredicate([&Connection](const FEvsGateDef& G) { return G.ConnectionId == Connection.Id; });
		if (Stored)
		{
			Item.GateId = Stored->Id;
			Item.bFixed = Stored->AngleFixed;
			if (Stored->AngleFixed || FMath::Abs(EvsLayNormDeg(Stored->AngleDeg - Bearing)) <= EvsLayGateKeepDeg + 1e-9)
			{
				Item.AngleDeg = EvsLayNormDeg(Stored->AngleDeg);
			}
		}
		Items.Add(MoveTemp(Item));
	}
	Items.StableSort([](const FEvsLayGateItem& A, const FEvsLayGateItem& B) { return A.ConnectionId < B.ConnectionId; });

	// 段々の町：すべての門を、登る向きの反対（低い端）へ置く。複数あるときは最小の間隔ずつ左右へずらす（固定の門は動かさない）。
	const FEvsLayTerrace Terrace = EvsLayTerraceOf(Doc, Town);
	if (Terrace.Count >= 2)
	{
		for (int32 I = 0; I < Items.Num(); ++I)
		{
			if (Items[I].bFixed)
			{
				continue;
			}
			const int32 Step = (I + 1) / 2;
			const double Sign = (I % 2 == 1) ? 1.0 : -1.0;
			Items[I].AngleDeg = EvsLayNormDeg(Terrace.AxisDeg + 180.0 + Sign * Step * EvsLayMinGateSepDeg);
		}
	}

	// 30 度未満に近い門は、接続IDの小さい方を動かさず、大きい方を離す。
	for (int32 I = 1; I < Items.Num(); ++I)
	{
		if (Items[I].bFixed)
		{
			continue;	// 固定の門は動かさない【暫定】
		}
		for (int32 Pass = 0; Pass < 16; ++Pass)
		{
			bool bMoved = false;
			for (int32 J = 0; J < I; ++J)
			{
				const double D = EvsLayNormDeg(Items[I].AngleDeg - Items[J].AngleDeg);
				if (FMath::Abs(D) < EvsLayMinGateSepDeg - 1e-9)
				{
					Items[I].AngleDeg = EvsLayNormDeg(Items[J].AngleDeg + (D >= 0.0 ? 1.0 : -1.0) * EvsLayMinGateSepDeg);
					bMoved = true;
				}
			}
			if (!bMoved)
			{
				break;
			}
		}
	}

	TArray<FEvsLayoutGate> Result;
	for (const FEvsLayGateItem& Item : Items)
	{
		FEvsLayoutGate Gate;
		Gate.GateId = Item.GateId;
		Gate.ConnectionId = Item.ConnectionId;
		Gate.AngleDeg = EvsWorldDocOps::QuantizeAngle(Item.AngleDeg);	// 文書へ書く値と同じ 0.01 度に丸める（保存の前後で計画を変えない）
		Gate.bAngleFixed = Item.bFixed;
		Result.Add(MoveTemp(Gate));
	}
	return Result;
}

FVector2D EvsTownLayout::GateWorldPos(const FEvsTownDef& Town, double GateAngleDeg)
{
	const FVector2D Dir = EvsLayDir(Town.YawDeg + GateAngleDeg);
	return Town.Center + Dir * Town.RadiusM;
}

// 町だけ広げる（organic）【暫定】：保存の街路の点と ID をそのまま使い、半径が広がった分だけ延ばす。
// - 主街路：最後の点を、同じ門の方向のまま新しい円周へ。最後の区間がすでに放射方向なら最後の点を動かし、そうでなければ点を足す（古い形は変えない）。
// - 追加の放射路：同じ方向のまま、長さを新しい R×0.85 へ。
// - 環状路：保存のものはそのまま。保存に無く R ≥ 110 になったときだけ、いま作った環状路（ID なし）を使う。
// - 広場の半径：保存の主街路（無ければ放射路）の最初の点までの距離を使い、半径が広がっても広場は大きくしない。
// 半径が縮んだとき（DEC-129 の【暫定】を置き換え）：主街路は円の外へ出た点を切って新しい円周へつなぎ、放射路は R×0.85 へ縮める。
// 環状路が円の外へ出るなら捨て（R ≥ 110 なら、いま作った環状路を ID なしで使う）。始点（広場の縁）まで円の外へ出る縮め方と、
// 門や放射路の数・方向が合わないときは false（呼び出し側が町の街路を作り直す）。
// 成功したとき Out.Streets の点と DocId、Out.Plaza.RadiusM を書き換える。
static bool EvsLayTryGrowOrganic(const FEvsTownDef& Town, FEvsTownLayout& Out)
{
	const double R = Town.RadiusM;
	TArray<const FEvsStreetDef*> Mains;
	TArray<const FEvsStreetDef*> Radials;
	const FEvsStreetDef* Ring = nullptr;
	bool bRingOut = false;
	for (const FEvsStreetDef& S : Town.Streets)
	{
		if (S.Kind == TEXT("access"))
		{
			continue;
		}
		if (S.Points.Num() < 2)
		{
			return false;
		}
		bool bOutside = false;	// 半径が縮んで、街路の点が円の外へ出ているか
		for (const FVector2D& P : S.Points)
		{
			bOutside |= P.Size() > R + 0.01;
		}
		if (S.Kind == TEXT("main"))
		{
			if (S.Points[0].Size() > R + 0.01)
			{
				return false;	// 始点（広場の縁）まで円の外へ出る縮め方は切り詰められない
			}
			Mains.Add(&S);
		}
		else if (S.Kind == TEXT("sub") && S.Points.Num() >= 3 && S.Points[0].Equals(S.Points.Last(), 0.01))
		{
			if (Ring || bRingOut)
			{
				return false;
			}
			if (bOutside)
			{
				bRingOut = true;	// 環状路が円の外へ出る：切り詰められないので捨て、いま作った環状路（あれば）を使う
			}
			else
			{
				Ring = &S;
			}
		}
		else if (S.Kind == TEXT("sub") && S.Points.Num() == 2)
		{
			if (S.Points[0].Size() > R + 0.01)
			{
				return false;
			}
			Radials.Add(&S);
		}
		else
		{
			return false;
		}
	}
	if (Mains.Num() + Radials.Num() == 0)
	{
		return false;
	}

	TArray<FEvsLayoutStreet> NewStreets = Out.Streets;
	TArray<bool> UsedMain;
	UsedMain.Init(false, Mains.Num());
	TArray<bool> UsedRadial;
	UsedRadial.Init(false, Radials.Num());
	double OldRp = -1.0;
	int32 FreshMains = 0;
	int32 FreshRadials = 0;
	bool bFreshRing = false;
	for (FEvsLayoutStreet& F : NewStreets)
	{
		if (F.Kind == TEXT("main"))
		{
			++FreshMains;
			const FEvsLayoutGate* Gate = Out.Gates.FindByPredicate([&F](const FEvsLayoutGate& G) { return G.ConnectionId == F.ConnectionId; });
			if (!Gate)
			{
				return false;
			}
			int32 Found = INDEX_NONE;
			for (int32 J = 0; J < Mains.Num() && Found == INDEX_NONE; ++J)
			{
				if (!UsedMain[J] && FMath::Abs(EvsLayNormDeg(EvsLayAngleOf(Mains[J]->Points.Last()) - Gate->AngleDeg)) < 0.1)
				{
					Found = J;
				}
			}
			if (Found == INDEX_NONE)
			{
				return false;
			}
			UsedMain[Found] = true;
			const FEvsStreetDef& M = *Mains[Found];
			const double Rp = M.Points[0].Size();
			if (OldRp < 0.0)
			{
				OldRp = Rp;
			}
			else if (FMath::Abs(Rp - OldRp) > 0.02)
			{
				return false;
			}
			TArray<FVector2D> P = M.Points;
			const FVector2D D = EvsLayDir(Gate->AngleDeg);
			const FVector2D NewEnd = D * R;
			// 半径が縮んだとき：円の外へ出た点を切り、新しい円周へつなぐ（古い形は円の中のぶんだけ残す）。
			// 切ったあとの最後の点が新しい円周の 1m 以内なら、短い区間を作らないようにその点を捨てる。
			bool bTrimmed = false;
			while (P.Num() > 1 && P.Last().Size() > R + 0.01)
			{
				P.Pop();
				bTrimmed = true;
			}
			if (bTrimmed && P.Num() > 1 && FVector2D::Distance(P.Last(), NewEnd) < 1.0)
			{
				P.Pop();
			}
			const FVector2D LastSeg = P.Num() >= 2 ? P.Last() - P[P.Num() - 2] : FVector2D::ZeroVector;
			const bool bRadialTail = P.Num() >= 3 && LastSeg.Size() > 1e-6 && FMath::Abs(FVector2D::CrossProduct(LastSeg.GetSafeNormal(), D)) < 1e-3 && FVector2D::DotProduct(LastSeg, D) > 0.0;
			if (bRadialTail)
			{
				P.Last() = NewEnd;
			}
			else if (FVector2D::Distance(P.Last(), NewEnd) > 0.01)
			{
				P.Add(NewEnd);
			}
			F.PointsLocal = MoveTemp(P);
			F.DocId = M.Id;
		}
		else if (F.Key.StartsWith(TEXT("RADIAL-")))
		{
			++FreshRadials;
			if (F.PointsLocal.Num() < 2)
			{
				return false;
			}
			const double Angle = EvsLayAngleOf(F.PointsLocal[1]);
			int32 Found = INDEX_NONE;
			for (int32 J = 0; J < Radials.Num() && Found == INDEX_NONE; ++J)
			{
				if (!UsedRadial[J] && FMath::Abs(EvsLayNormDeg(EvsLayAngleOf(Radials[J]->Points.Last()) - Angle)) < 0.1)
				{
					Found = J;
				}
			}
			if (Found == INDEX_NONE)
			{
				return false;
			}
			UsedRadial[Found] = true;
			const FEvsStreetDef& S = *Radials[Found];
			if (OldRp < 0.0 && Mains.Num() == 0)
			{
				OldRp = S.Points[0].Size();
			}
			const double NewLen = R * 0.85;
			if (NewLen <= S.Points[0].Size() + 1.0)
			{
				return false;
			}
			F.PointsLocal = { S.Points[0], S.Points.Last().GetSafeNormal() * NewLen };
			F.DocId = S.Id;
		}
		else if (F.Key == TEXT("RING"))
		{
			bFreshRing = true;
			if (Ring)
			{
				F.PointsLocal = Ring->Points;
				F.DocId = Ring->Id;
			}
		}
	}
	if (FreshMains != Mains.Num() || FreshRadials != Radials.Num() || (Ring && !bFreshRing) || OldRp < 0.0)
	{
		return false;
	}
	Out.Streets = MoveTemp(NewStreets);
	Out.Plaza.RadiusM = OldRp;
	return true;
}

// 町だけ広げる（grid）【暫定】：保存の街路がすべて、いま作った街路の中に同じ線として残っていれば、その ID を引き継ぐ。
// 街路の線の位置は半径に依らない（街区の寸法で決まる）ので、半径が広がると、既存の線は同じ位置のまま延び、街区の線が足される。
// 線の同一性：向き（X 一定か Y 一定か）・一定の座標（0.01m 以内）・種類・幅。主街路は十字の4本を、延びる側の符号で区別する。
// 保存の線がいま作った街路に無いとき：半径が縮んでいれば（保存の点が円の外へ出ている）、街区が円に入らなくなった線として捨てる。
// 縮んでいなければ false。残った線が 1 本も無いときも false。
static bool EvsLayTryGrowGrid(const FEvsTownDef& Town, FEvsTownLayout& Out)
{
	TArray<bool> Used;
	Used.Init(false, Out.Streets.Num());
	TArray<FString> Ids;
	Ids.Init(FString(), Out.Streets.Num());
	int32 StoredCount = 0;
	int32 MatchedCount = 0;
	// 半径が縮んだか（保存の街路の点が、いまの円の外へ出ている）。縮んだときだけ、いま作った街路に無い線（街区が円に入らなくなった線）を捨てる。
	bool bShrunk = false;
	for (const FEvsStreetDef& S : Town.Streets)
	{
		if (S.Kind != TEXT("access"))
		{
			for (const FVector2D& P : S.Points)
			{
				bShrunk |= P.Size() > Town.RadiusM + 0.01;
			}
		}
	}
	for (const FEvsStreetDef& S : Town.Streets)
	{
		if (S.Kind == TEXT("access"))
		{
			continue;
		}
		++StoredCount;
		if (S.Points.Num() != 2)
		{
			return false;
		}
		const bool bVert = FMath::Abs(S.Points[0].X - S.Points[1].X) < 0.01;
		const bool bHorz = FMath::Abs(S.Points[0].Y - S.Points[1].Y) < 0.01;
		if (bVert == bHorz)
		{
			return false;
		}
		const double C = bVert ? S.Points[0].X : S.Points[0].Y;
		const double Mid = bVert ? (S.Points[0].Y + S.Points[1].Y) * 0.5 : (S.Points[0].X + S.Points[1].X) * 0.5;
		int32 Found = INDEX_NONE;
		for (int32 I = 0; I < Out.Streets.Num() && Found == INDEX_NONE; ++I)
		{
			const FEvsLayoutStreet& F = Out.Streets[I];
			if (Used[I] || F.Kind != S.Kind || F.PointsLocal.Num() != 2 || !FMath::IsNearlyEqual(F.WidthM, S.WidthM, 1e-3))
			{
				continue;
			}
			const bool bFVert = FMath::Abs(F.PointsLocal[0].X - F.PointsLocal[1].X) < 0.01;
			if (bFVert != bVert)
			{
				continue;
			}
			const double FC = bFVert ? F.PointsLocal[0].X : F.PointsLocal[0].Y;
			const double FMid = bFVert ? (F.PointsLocal[0].Y + F.PointsLocal[1].Y) * 0.5 : (F.PointsLocal[0].X + F.PointsLocal[1].X) * 0.5;
			if (FMath::Abs(FC - C) < 0.01 && (S.Kind != TEXT("main") || (FMid >= 0.0) == (Mid >= 0.0)))
			{
				Found = I;
			}
		}
		if (Found == INDEX_NONE)
		{
			if (bShrunk)
			{
				continue;	// 半径が縮んで街区が円に入らなくなった線：捨てる（ID は消える）
			}
			return false;
		}
		Used[Found] = true;
		Ids[Found] = S.Id;
		++MatchedCount;
	}
	if (StoredCount == 0 || MatchedCount == 0)
	{
		return false;
	}
	for (int32 I = 0; I < Out.Streets.Num(); ++I)
	{
		Out.Streets[I].DocId = Ids[I];
	}
	return true;
}

// Layout と LayoutKeep の本体。bKeep が真なら、保存された街路と自動の建物を、成り立つ限り使う。
static FEvsTownLayout EvsLayRun(const FEvsWorldDoc& Doc, const FEvsTownDef& Town, const TArray<FEvsLayoutGate>& Gates, bool bKeep, bool& bOutRebuilt)
{
	FEvsTownLayout Out;
	FEvsLayCtx Ctx;
	Ctx.R = Town.RadiusM;

	Out.Gates = Gates;
	Out.Gates.StableSort([](const FEvsLayoutGate& A, const FEvsLayoutGate& B)
	{
		return A.ConnectionId != B.ConnectionId ? A.ConnectionId < B.ConnectionId : A.GateId < B.GateId;
	});

	// 保護範囲（noBuilding）を町座標へ。
	for (const FEvsProtectArea& Area : Doc.Protect.Areas)
	{
		if (!Area.NoBuilding || Area.Polygon.Num() < 3)
		{
			continue;
		}
		TArray<FVector2D> Poly;
		for (const FVector2D& P : Area.Polygon)
		{
			Poly.Add(EvsWorldDocOps::WorldToTown(Town, P));
		}
		Ctx.NoBuildPolys.Add(MoveTemp(Poly));
	}

	// 町を横切ってよい川（riverCrossings）の中心線を町座標へ。自動の建物はこの川の岸を避ける。
	for (const FString& RiverId : Town.RiverCrossings)
	{
		const FEvsRiverDef* River = Doc.Sketch.Rivers.FindByPredicate([&RiverId](const FEvsRiverDef& R) { return R.Id == RiverId; });
		TArray<FVector2D> WorldLine;
		if (!River || !EvsWorldGen::RiverCenterline(*River, WorldLine))
		{
			continue;
		}
		TArray<FVector2D> LocalLine;
		for (const FVector2D& P : WorldLine)
		{
			LocalLine.Add(EvsWorldDocOps::WorldToTown(Town, P));
		}
		Ctx.RiverKeepLines.Add(MoveTemp(LocalLine));
		Ctx.RiverKeepDistM.Add(River->WidthM * 0.5 + EvsWorldGen::RiverCrossingKeepoutM);
	}

	// 街路と広場。
	TArray<int32> StreetOrder;
	const FEvsLayTerrace Terrace = EvsLayTerraceOf(Doc, Town);
	Ctx.Terrace = Terrace;
	if (Terrace.Count >= 2)
	{
		// 段々の町は、型（organic / grid）によらず段の街路を使う。
		EvsLayBuildTerraced(Town, Terrace, Out.Gates, Out, StreetOrder);
		Ctx.bPlazaCircle = true;
		Ctx.PlazaR = Out.Plaza.RadiusM;
		Ctx.PlazaC = Out.Plaza.CenterLocal;
	}
	else if (Town.Layout == EEvsTownLayout::Grid)
	{
		EvsLayBuildGrid(Town, Out, StreetOrder);
		Ctx.bPlazaCircle = false;
		Ctx.PlazaRect.C = FVector2D::ZeroVector;
		Ctx.PlazaRect.AxF = FVector2D(1.0, 0.0);
		Ctx.PlazaRect.AxW = FVector2D(0.0, 1.0);
		Ctx.PlazaRect.HalfF = Out.Plaza.HalfSizeM.X;
		Ctx.PlazaRect.HalfW = Out.Plaza.HalfSizeM.Y;
	}
	else
	{
		EvsLayBuildOrganic(Town, Out.Gates, Out, StreetOrder);
		Ctx.bPlazaCircle = true;
		Ctx.PlazaR = Out.Plaza.RadiusM;
	}

	// 保存された街路の再利用【暫定】：いま作った街路の組と、保存された街路（支道を除く）が、
	// 本数・種類・幅・点（0.01m 以内）まで一致するときだけ、保存された ID を引き継いで使う。
	// 一致しなければ（門が動いた・半径や型が変わった・門が増減した）、町の街路をすべて作り直した扱いにする。
	bOutRebuilt = true;
	if (bKeep)
	{
		TArray<const FEvsStreetDef*> Stored;
		for (const FEvsStreetDef& S : Town.Streets)
		{
			if (S.Kind != TEXT("access"))
			{
				Stored.Add(&S);
			}
		}
		TArray<int32> Match;
		Match.Init(INDEX_NONE, Out.Streets.Num());
		TArray<bool> Used;
		Used.Init(false, Stored.Num());
		bool bAll = Stored.Num() == Out.Streets.Num() && Stored.Num() > 0;
		for (int32 I = 0; bAll && I < Out.Streets.Num(); ++I)
		{
			const FEvsLayoutStreet& Fresh = Out.Streets[I];
			int32 Found = INDEX_NONE;
			for (int32 J = 0; J < Stored.Num() && Found == INDEX_NONE; ++J)
			{
				const FEvsStreetDef& S = *Stored[J];
				if (Used[J] || S.Kind != Fresh.Kind || !FMath::IsNearlyEqual(S.WidthM, Fresh.WidthM, 1e-3) || S.Points.Num() != Fresh.PointsLocal.Num())
				{
					continue;
				}
				bool bSame = true;
				for (int32 K = 0; bSame && K < S.Points.Num(); ++K)
				{
					bSame = S.Points[K].Equals(Fresh.PointsLocal[K], 0.01);
				}
				if (bSame)
				{
					Found = J;
				}
			}
			if (Found == INDEX_NONE)
			{
				bAll = false;
			}
			else
			{
				Used[Found] = true;
				Match[I] = Found;
			}
		}
		if (bAll)
		{
			for (int32 I = 0; I < Out.Streets.Num(); ++I)
			{
				Out.Streets[I].DocId = Stored[Match[I]]->Id;
			}
			bOutRebuilt = false;
		}
		else if (Terrace.Count < 2 && (Town.Layout == EEvsTownLayout::Grid ? EvsLayTryGrowGrid(Town, Out) : EvsLayTryGrowOrganic(Town, Out)))	// 段々の町は延ばし縮めをせず、作り直す
		{
			// 半径が広がっただけなら、保存の街路を延ばして使う（町だけ広げる）。
			bOutRebuilt = false;
			if (Town.Layout != EEvsTownLayout::Grid)
			{
				Ctx.PlazaR = Out.Plaza.RadiusM;	// 広場は大きくしない（既存の広場まわりの建物を動かさない）
			}
		}
	}

	for (const FEvsLayoutStreet& Street : Out.Streets)
	{
		FEvsLayStreetGeo Geo;
		Geo.Key = Street.Key;
		Geo.Pts = Street.PointsLocal;
		Geo.HalfW = Street.WidthM * 0.5;
		Ctx.Streets.Add(MoveTemp(Geo));
	}

	// 手置き・世界固定の建物：動かさない障害物。
	TMap<EEvsBuildingType, int32> ManualCount;
	TArray<FEvsLayRect> ManualRects;
	for (const FEvsBuildingDef& Building : Town.Buildings)
	{
		if (Building.Placement == EEvsPlacement::Auto)
		{
			continue;
		}
		const bool bWorldFixed = Building.Placement == EEvsPlacement::WorldFixed;
		FEvsLayoutBuilding B;
		B.Key = Building.Id;
		B.DocId = Building.Id;
		B.Type = Building.Type;
		B.LocalPos = bWorldFixed ? EvsWorldDocOps::WorldToTown(Town, Building.WorldPos) : Building.LocalPos;
		B.LocalYawDeg = bWorldFixed ? Building.WorldYawDeg - Town.YawDeg : Building.LocalYawDeg;
		B.StreetKey = Building.StreetId;
		B.bManual = true;
		const FVector Size = EvsWorldDocOps::BuildingSizeM(Building.Type);
		ManualRects.Add(EvsLayMakeRect(B.LocalPos, B.LocalYawDeg, Size.X, Size.Y, 0.0));
		Ctx.Built.Add(ManualRects.Last());
		Out.Buildings.Add(MoveTemp(B));
		ManualCount.FindOrAdd(Building.Type)++;
	}

	// 支道：自動の建物より先に作り、自動の建物が支道を避けるようにする【暫定】。
	// 保存された配置を保つとき（bKeep）は、保存された自動の建物も避けて支道を探す。避けて引けないときだけ、自動の建物を押し出してよい
	// （受入 S2：建物を 1 つ動かしたとき、新しい支道が別の自動の建物の上を通り、その建物が置き直された。DEC-142）。
	{
		FEvsLayCtx AccessCtx = Ctx;
		if (bKeep)
		{
			for (const FEvsBuildingDef& B : Town.Buildings)
			{
				if (B.Placement != EEvsPlacement::Auto)
				{
					continue;
				}
				const FVector Size = EvsWorldDocOps::BuildingSizeM(B.Type);
				if (AccessCtx.CanPlace(B.LocalPos, B.LocalYawDeg, Size.X, Size.Y, 0.0))
				{
					AccessCtx.Built.Add(EvsLayMakeRect(B.LocalPos, B.LocalYawDeg, Size.X, Size.Y, 0.0));
				}
			}
		}
		TArray<FEvsLayoutStreet> AccessStreets;
		for (int32 I = 0; I < ManualRects.Num(); ++I)
		{
			bool bNeeded = false;
			TArray<FVector2D> Pts;
			if (EvsLayMakeAccess(AccessCtx, ManualRects[I], bNeeded, Pts) || EvsLayMakeAccess(Ctx, ManualRects[I], bNeeded, Pts))
			{
				if (bNeeded)
				{
					FEvsLayoutStreet S;
					S.Key = FString(TEXT("ACCESS/")) + Out.Buildings[I].DocId;
					S.Kind = TEXT("access");
					S.WidthM = EvsLayAccessWidthM;
					S.PointsLocal = MoveTemp(Pts);
					AccessStreets.Add(MoveTemp(S));
				}
			}
			else
			{
				Out.AccessFailures.Add(Out.Buildings[I].DocId);
			}
		}
		for (FEvsLayoutStreet& S : AccessStreets)
		{
			FEvsLayStreetGeo Geo;
			Geo.Key = S.Key;
			Geo.Pts = S.PointsLocal;
			Geo.HalfW = S.WidthM * 0.5;
			Ctx.Streets.Add(MoveTemp(Geo));
			Out.Streets.Add(MoveTemp(S));
		}
	}

	// 置く建物の一覧：神殿 → 館 → 宿 → 店 → 民家。数は割り当てから手置きの分を引く。
	const EEvsBuildingType TypeOrder[5] = { EEvsBuildingType::Temple, EEvsBuildingType::Hall, EEvsBuildingType::Inn, EEvsBuildingType::Shop, EEvsBuildingType::House };
	auto TypeIndex = [&TypeOrder](EEvsBuildingType Type)
	{
		for (int32 I = 0; I < 5; ++I)
		{
			if (TypeOrder[I] == Type)
			{
				return I;
			}
		}
		return 4;
	};
	int32 Allowed[5] = { 0, 0, 0, 0, 0 };	// 種類ごとの、自動で置く数（割り当て − 手置き）
	for (int32 T = 0; T < 5; ++T)
	{
		int32 Quota = 0;
		for (const TPair<FString, int32>& Pair : Town.BuildingQuota)
		{
			EEvsBuildingType Parsed;
			if (EvsLayParseType(Pair.Key, Parsed) && Parsed == TypeOrder[T])
			{
				Quota += Pair.Value;
			}
		}
		Allowed[T] = FMath::Max(0, Quota - ManualCount.FindRef(TypeOrder[T]));
	}

	// 保存された自動の建物の再利用【暫定】：
	// 1. ID の小さい順に確かめ、半径の内側・広場・街路・保護範囲・手置きと残した建物（両方の余白）に問題が無いものだけ残す。
	//    残した建物どうしは、置いたときの順が分からないので余白の 1cm の余裕を求めない（接するだけなら可）。
	// 2. 残ったものが「割り当て − 手置き」を種類ごとに超えるなら、ID の大きい方から捨てる。
	int32 KeptCount[5] = { 0, 0, 0, 0, 0 };
	double AreaKept = 0.0;
	if (bKeep)
	{
		TArray<const FEvsBuildingDef*> Stored;
		for (const FEvsBuildingDef& B : Town.Buildings)
		{
			if (B.Placement == EEvsPlacement::Auto)
			{
				Stored.Add(&B);
			}
		}
		Stored.StableSort([](const FEvsBuildingDef& A, const FEvsBuildingDef& B) { return A.Id < B.Id; });
		const int32 BuiltBase = Ctx.Built.Num();
		TArray<const FEvsBuildingDef*> Valid;
		for (const FEvsBuildingDef* B : Stored)
		{
			const FVector Size = EvsWorldDocOps::BuildingSizeM(B->Type);
			if (!Ctx.CanPlace(B->LocalPos, B->LocalYawDeg, Size.X, Size.Y, 0.0)
				|| !EvsLayDoorReaches(Ctx, EvsLayMakeRect(B->LocalPos, B->LocalYawDeg, Size.X, Size.Y, 0.0)))
			{
				continue;	// 成り立たなくなった建物（重なる・入口が街路から遠くなった）は、あとで置き直す
			}
			Ctx.Built.Add(EvsLayMakeRect(B->LocalPos, B->LocalYawDeg, Size.X, Size.Y, 0.0));
			Valid.Add(B);
		}
		// 成り立つものの中で、割り当てを超える分を ID の大きい方から捨てる（先頭から Allowed 個まで残す）。
		Ctx.Built.SetNum(BuiltBase);
		int32 Seen[5] = { 0, 0, 0, 0, 0 };
		for (const FEvsBuildingDef* B : Valid)
		{
			const int32 T = TypeIndex(B->Type);
			if (Seen[T] >= Allowed[T])
			{
				continue;
			}
			++Seen[T];
			const FVector Size = EvsWorldDocOps::BuildingSizeM(B->Type);
			FEvsLayoutBuilding Kept;
			Kept.Key = B->Id;
			Kept.DocId = B->Id;
			Kept.Type = B->Type;
			Kept.LocalPos = B->LocalPos;
			Kept.LocalYawDeg = B->LocalYawDeg;
			Kept.StreetKey = B->StreetId;
			if (const FEvsLayoutStreet* Street = Out.Streets.FindByPredicate([B](const FEvsLayoutStreet& S) { return !S.DocId.IsEmpty() && S.DocId == B->StreetId; }))
			{
				Kept.StreetKey = Street->Key;
			}
			Out.Buildings.Add(MoveTemp(Kept));
			Ctx.Built.Add(EvsLayMakeRect(B->LocalPos, B->LocalYawDeg, Size.X, Size.Y, 0.0));
			++KeptCount[T];
			AreaKept += Size.X * Size.Y;
		}
	}

	TArray<EEvsBuildingType> ToPlace;
	for (int32 T = 0; T < 5; ++T)
	{
		for (int32 I = KeptCount[T]; I < Allowed[T]; ++I)
		{
			ToPlace.Add(TypeOrder[T]);
		}
	}

	FEvsLayPlacer Placer(Ctx, Out);
	Placer.Order = StreetOrder;
	Placer.LastSide.Init(0, Ctx.Streets.Num());
	double AreaAll = AreaKept;
	double AreaPlaced = AreaKept;
	for (const EEvsBuildingType Type : ToPlace)
	{
		const FVector Size = EvsWorldDocOps::BuildingSizeM(Type);
		AreaAll += Size.X * Size.Y;
		if (Placer.PlaceOne(Type))
		{
			AreaPlaced += Size.X * Size.Y;
		}
		else
		{
			Out.Unplaced.FindOrAdd(Type)++;
		}
	}

	// 置けない建物があるとき、必要な半径の概算：面積の比の平方根で半径を伸ばす【暫定】。
	if (Out.Unplaced.Num() > 0)
	{
		const double Ratio = AreaPlaced > 1e-6 ? AreaAll / AreaPlaced : 2.0;
		Out.SuggestedRadiusM = FMath::CeilToDouble(Town.RadiusM * FMath::Sqrt(Ratio) * 1.05 / 10.0) * 10.0;
		Out.SuggestedRadiusM = FMath::Max(Out.SuggestedRadiusM, Town.RadiusM + 10.0);
	}
	return Out;
}

FEvsTownLayout EvsTownLayout::Layout(const FEvsWorldDoc& Doc, const FEvsTownDef& Town, const TArray<FEvsLayoutGate>& Gates)
{
	bool bIgnored = false;
	return EvsLayRun(Doc, Town, Gates, false, bIgnored);
}

FEvsTownLayout EvsTownLayout::LayoutKeep(const FEvsWorldDoc& Doc, const FEvsTownDef& Town, const TArray<FEvsLayoutGate>& Gates, bool& bOutStreetsRebuilt)
{
	return EvsLayRun(Doc, Town, Gates, true, bOutStreetsRebuilt);
}

bool EvsTownLayout::CompleteGates(FEvsWorldDoc& Doc)
{
	bool bChanged = false;
	// 先にすべての町の門を決めてから書く（書いた結果が、ほかの町の決め方に影響しないように）。
	TArray<TArray<FEvsLayoutGate>> Resolved;
	for (const FEvsTownDef& Town : Doc.Towns)
	{
		Resolved.Add(ResolveGates(Doc, Town));
	}
	for (int32 TownIndex = 0; TownIndex < Doc.Towns.Num(); ++TownIndex)
	{
		TArray<FEvsGateDef> NewGates;
		for (const FEvsLayoutGate& Gate : Resolved[TownIndex])
		{
			FEvsGateDef Def;
			const FEvsGateDef* Old = Doc.Towns[TownIndex].Gates.FindByPredicate([&Gate](const FEvsGateDef& G) { return G.ConnectionId == Gate.ConnectionId; });
			Def.Id = Old && !Old->Id.IsEmpty() ? Old->Id : EvsWorldDocOps::IssueId(Doc, TEXT("GAT"));
			Def.ConnectionId = Gate.ConnectionId;
			Def.AngleDeg = EvsWorldDocOps::QuantizeAngle(Gate.AngleDeg);
			Def.AngleFixed = Old ? Old->AngleFixed : false;
			NewGates.Add(Def);
		}
		TArray<FEvsGateDef>& Gates = Doc.Towns[TownIndex].Gates;
		bool bSame = Gates.Num() == NewGates.Num();
		for (int32 I = 0; bSame && I < Gates.Num(); ++I)
		{
			bSame = Gates[I].Id == NewGates[I].Id && Gates[I].ConnectionId == NewGates[I].ConnectionId
				&& Gates[I].AngleDeg == NewGates[I].AngleDeg && Gates[I].AngleFixed == NewGates[I].AngleFixed;
		}
		if (!bSame)
		{
			Gates = MoveTemp(NewGates);
			bChanged = true;
		}
	}
	return bChanged;
}
