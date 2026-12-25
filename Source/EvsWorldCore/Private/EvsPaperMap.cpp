#include "EvsPaperMap.h"
#include "EvsWorldDoc.h"
#include "Async/ParallelFor.h"

namespace EvsPaperMapImpl
{
	FColor Mix(const FColor& A, const FColor& B, float T)
	{
		T = FMath::Clamp(T, 0.f, 1.f);
		return FColor(
			static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(FMath::Lerp(static_cast<float>(A.R), static_cast<float>(B.R), T)), 0, 255)),
			static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(FMath::Lerp(static_cast<float>(A.G), static_cast<float>(B.G), T)), 0, 255)),
			static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(FMath::Lerp(static_cast<float>(A.B), static_cast<float>(B.B), T)), 0, 255)),
			255);
	}

	FColor AddGrain(const FColor& C, int32 Offset)
	{
		return FColor(
			static_cast<uint8>(FMath::Clamp(static_cast<int32>(C.R) + Offset, 0, 255)),
			static_cast<uint8>(FMath::Clamp(static_cast<int32>(C.G) + Offset, 0, 255)),
			static_cast<uint8>(FMath::Clamp(static_cast<int32>(C.B) + Offset, 0, 255)),
			255);
	}

	// 紙のざらつき：画素の位置だけから決まる小さな明暗（乱数・時刻を使わない）。
	int32 Grain(int32 X, int32 Y)
	{
		uint32 H = static_cast<uint32>(X) * 73856093u ^ static_cast<uint32>(Y) * 19349663u;
		H ^= H >> 13;
		H *= 0x5bd1e995u;
		H ^= H >> 15;
		return static_cast<int32>(H & 7u) - 3;
	}

	struct FCanvas
	{
		TArray<FColor>& Px;
		int32 Size;
		int32 MinX, MinY, MaxX, MaxY;	// 描いてよい範囲（含む・含まない：Max は含まない）

		void Blend(int32 X, int32 Y, const FColor& C, float Alpha)
		{
			if (X < MinX || Y < MinY || X >= MaxX || Y >= MaxY)
			{
				return;
			}
			FColor& P = Px[Y * Size + X];
			P = Mix(P, C, Alpha);
		}

		void Disc(double Cx, double Cy, double Radius, const FColor& C, float Alpha)
		{
			const int32 X0 = FMath::FloorToInt32(Cx - Radius - 1.0);
			const int32 X1 = FMath::CeilToInt32(Cx + Radius + 1.0);
			const int32 Y0 = FMath::FloorToInt32(Cy - Radius - 1.0);
			const int32 Y1 = FMath::CeilToInt32(Cy + Radius + 1.0);
			for (int32 Y = Y0; Y <= Y1; ++Y)
			{
				for (int32 X = X0; X <= X1; ++X)
				{
					const double Dx = X + 0.5 - Cx;
					const double Dy = Y + 0.5 - Cy;
					if (Dx * Dx + Dy * Dy <= Radius * Radius)
					{
						Blend(X, Y, C, Alpha);
					}
				}
			}
		}

		// 折れ線を、円の判子を並べて描く。DashOn > 0 なら、DashOn 画素描いて DashOff 画素空ける。
		void Polyline(const TArray<FVector2D>& Pts, double Radius, const FColor& C, float Alpha, double DashOn, double DashOff)
		{
			double Travelled = 0.0;
			for (int32 Index = 0; Index + 1 < Pts.Num(); ++Index)
			{
				const FVector2D A = Pts[Index];
				const FVector2D B = Pts[Index + 1];
				const double Len = FVector2D::Distance(A, B);
				const int32 Steps = FMath::Max(1, FMath::CeilToInt32(Len / 0.5));
				for (int32 Step = 0; Step <= Steps; ++Step)
				{
					const double T = static_cast<double>(Step) / Steps;
					const FVector2D P = FMath::Lerp(A, B, T);
					const double At = Travelled + Len * T;
					if (DashOn > 0.0 && FMath::Fmod(At, DashOn + DashOff) >= DashOn)
					{
						continue;
					}
					Disc(P.X, P.Y, Radius, C, Alpha);
				}
				Travelled += Len;
			}
		}
	};

	double BilinearHeight(const FEvsPaperMapInput& In, double Gx, double Gy)
	{
		const int32 N = In.GridN;
		Gx = FMath::Clamp(Gx, 0.0, static_cast<double>(N - 1));
		Gy = FMath::Clamp(Gy, 0.0, static_cast<double>(N - 1));
		const int32 X0 = FMath::Min(static_cast<int32>(Gx), N - 1);
		const int32 Y0 = FMath::Min(static_cast<int32>(Gy), N - 1);
		const int32 X1 = FMath::Min(X0 + 1, N - 1);
		const int32 Y1 = FMath::Min(Y0 + 1, N - 1);
		const double Fx = Gx - X0;
		const double Fy = Gy - Y0;
		const double H00 = In.Heights[Y0 * N + X0];
		const double H10 = In.Heights[Y0 * N + X1];
		const double H01 = In.Heights[Y1 * N + X0];
		const double H11 = In.Heights[Y1 * N + X1];
		return FMath::Lerp(FMath::Lerp(H00, H10, Fx), FMath::Lerp(H01, H11, Fx), Fy);
	}

	void MakeBorder(TArray<FColor>& Px, int32 S, int32 Margin, const FColor& Ink)
	{
		if (Margin < 6)
		{
			return;
		}
		FCanvas Canvas{ Px, S, 0, 0, S, S };
		auto Rect = [&Canvas, &Ink](int32 X0, int32 Y0, int32 X1, int32 Y1, int32 Thick)
		{
			for (int32 T = 0; T < Thick; ++T)
			{
				for (int32 X = X0; X <= X1; ++X)
				{
					Canvas.Blend(X, Y0 + T, Ink, 1.f);
					Canvas.Blend(X, Y1 - T, Ink, 1.f);
				}
				for (int32 Y = Y0; Y <= Y1; ++Y)
				{
					Canvas.Blend(X0 + T, Y, Ink, 1.f);
					Canvas.Blend(X1 - T, Y, Ink, 1.f);
				}
			}
		};
		const int32 Outer = Margin / 3;
		Rect(Outer, Outer, S - 1 - Outer, S - 1 - Outer, 2);
		Rect(Margin - 1, Margin - 1, S - Margin, S - Margin, 1);
	}

	// 位置だけから決まる 0〜1 の値（格子の点ごとの擬似乱数。乱数・時刻を使わない）。
	float LatticeValue(int32 X, int32 Y, uint32 Seed)
	{
		uint32 H = static_cast<uint32>(X) * 374761393u + static_cast<uint32>(Y) * 668265263u + Seed * 2246822519u;
		H = (H ^ (H >> 13)) * 1274126177u;
		H ^= H >> 16;
		return static_cast<float>(H & 0xffffu) / 65535.f;
	}

	// なめらかな値のゆらぎ（0〜1）。Cell は格子 1 つの大きさ［画素］。
	float SmoothNoise(double X, double Y, double Cell, uint32 Seed)
	{
		const double Gx = X / FMath::Max(1.0, Cell);
		const double Gy = Y / FMath::Max(1.0, Cell);
		const int32 X0 = FMath::FloorToInt32(Gx);
		const int32 Y0 = FMath::FloorToInt32(Gy);
		const float Fx = FMath::SmoothStep(0.f, 1.f, static_cast<float>(Gx - X0));
		const float Fy = FMath::SmoothStep(0.f, 1.f, static_cast<float>(Gy - Y0));
		const float A = FMath::Lerp(LatticeValue(X0, Y0, Seed), LatticeValue(X0 + 1, Y0, Seed), Fx);
		const float B = FMath::Lerp(LatticeValue(X0, Y0 + 1, Seed), LatticeValue(X0 + 1, Y0 + 1, Seed), Fx);
		return FMath::Lerp(A, B, Fy);
	}

	// 紙の古び：折り目（縦横の折り線と両側の明暗）・しみ・縁の傷み。画像全体にかける。
	void AgePaper(TArray<FColor>& Px, int32 S, const FEvsPaperMapSettings& Settings)
	{
		const int32 Cols = FMath::Clamp(Settings.FoldColumns, 0, 16);
		const int32 Rows = FMath::Clamp(Settings.FoldRows, 0, 16);
		const float Fold = static_cast<float>(FMath::Clamp(Settings.FoldStrength, 0.0, 1.0));
		const float Stain = static_cast<float>(FMath::Clamp(Settings.StainStrength, 0.0, 1.0));
		const float Wear = static_cast<float>(FMath::Clamp(Settings.EdgeWear, 0.0, 1.0));
		if ((Fold <= 0.f || (Cols == 0 && Rows == 0)) && Stain <= 0.f && Wear <= 0.f)
		{
			return;
		}
		const double Size = static_cast<double>(S);
		const double LineHalf = FMath::Max(1.5, Size * 0.0035);	// 暗い折り線の半分の幅
		const double SoftFall = Size * 0.02;						// 両側の明暗の広がり

		// 折り目 1 本が、画素に与える明るさの変化（1 を基準にした差）。
		auto CreaseTerm = [&](double Along, double Across, double LinePos, int32 Index, uint32 Seed)
		{
			// 折り線は紙の折りぐせで、少し曲がり、濃さもむらがある。
			const double Wobble = (SmoothNoise(Along, 0.0, Size * 0.18, Seed) - 0.5) * Size * 0.012;
			const double D = Across + 0.5 - (LinePos + Wobble);
			const double Ad = FMath::Abs(D);
			const float Line = Ad < LineHalf ? static_cast<float>(1.0 - Ad / LineHalf) : 0.f;
			const float Soft = static_cast<float>(FMath::Exp(-Ad / SoftFall));
			const float Patchy = 0.6f + 0.6f * SmoothNoise(Along, 11.0, Size * 0.07, Seed + 5u);
			const float Side = (D > 0.0 ? 1.f : -1.f) * ((Index & 1) ? 1.f : -1.f);	// 山折りと谷折りが交互になるように
			return -Fold * 0.8f * Line * Patchy - Fold * 0.25f * Soft * Side;
		};

		ParallelFor(S, [&](int32 Y)
		{
			for (int32 X = 0; X < S; ++X)
			{
				const double Fx = X;
				const double Fy = Y;
				FColor C = Px[Y * S + X];
				if (Fold > 0.f)
				{
					float Factor = 1.f;
					for (int32 K = 1; K <= Cols; ++K)
					{
						Factor += CreaseTerm(Fy, Fx, Size * K / (Cols + 1), K, 101u);
					}
					for (int32 K = 1; K <= Rows; ++K)
					{
						Factor += CreaseTerm(Fx, Fy, Size * K / (Rows + 1), K, 211u);
					}
					Factor = FMath::Clamp(Factor, 0.4f, 1.15f);
					C = FColor(
						static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(C.R * Factor), 0, 255)),
						static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(C.G * Factor), 0, 255)),
						static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(C.B * Factor), 0, 255)), 255);
				}
				if (Stain > 0.f)
				{
					// 大きなむらと中くらいのむらを重ね、濃い所だけをしみにする。
					const float N = 0.6f * SmoothNoise(Fx, Fy, Size * 0.22, 31u) + 0.4f * SmoothNoise(Fx, Fy, Size * 0.07, 47u);
					const float Amount = FMath::SmoothStep(0.55f, 0.78f, N) * Stain;
					C = Mix(C, Settings.StainColor, Amount);
				}
				if (Wear > 0.f)
				{
					// 縁に近いほど濃く。境は少しゆらぐ。
					const double Edge = FMath::Min(FMath::Min(Fx + 0.5, Fy + 0.5), FMath::Min(Size - Fx - 0.5, Size - Fy - 0.5)) / Size;
					const double Reach = 0.14 * (0.6 + 0.8 * SmoothNoise(Fx, Fy, Size * 0.05, 83u));
					const float T = static_cast<float>(FMath::Clamp(1.0 - Edge / Reach, 0.0, 1.0));
					C = Mix(C, Settings.EdgeWearColor, T * T * Wear * 1.6f);
				}
				Px[Y * S + X] = C;
			}
		});
	}
}

int32 EvsPaperMap::ClampedImageSize(const FEvsPaperMapSettings& Settings)
{
	return FMath::Clamp(Settings.ImageSize, 64, 16384);
}

FVector2D EvsPaperMap::WorldToPixel(const FEvsPaperMapSettings& Settings, double WorldSizeM, const FVector2D& WorldPoint)
{
	const int32 S = ClampedImageSize(Settings);
	const int32 Margin = FMath::Clamp(FMath::RoundToInt(S * Settings.MarginFraction), 0, S / 4);
	const double Area = static_cast<double>(S - 2 * Margin);
	const double Size = FMath::Max(1.0, WorldSizeM);
	const double Half = Size * 0.5;
	// +X が北（画像の上）、+Y が東（画像の右）。
	return FVector2D(Margin + (WorldPoint.Y + Half) / Size * Area, Margin + (Half - WorldPoint.X) / Size * Area);
}

FVector2D EvsPaperMap::PixelToWorld(const FEvsPaperMapSettings& Settings, double WorldSizeM, const FVector2D& Pixel)
{
	const int32 S = ClampedImageSize(Settings);
	const int32 Margin = FMath::Clamp(FMath::RoundToInt(S * Settings.MarginFraction), 0, S / 4);
	const double Area = static_cast<double>(S - 2 * Margin);
	const double Size = FMath::Max(1.0, WorldSizeM);
	const double Half = Size * 0.5;
	return FVector2D(Half - (Pixel.Y - Margin) / Area * Size, (Pixel.X - Margin) / Area * Size - Half);
}

int32 EvsPaperMap::GridSizeFor(const FEvsPaperMapSettings& Settings)
{
	const int32 S = ClampedImageSize(Settings);
	const int32 Margin = FMath::Clamp(FMath::RoundToInt(S * Settings.MarginFraction), 0, S / 4);
	return FMath::Min(S - 2 * Margin, 2048);
}

FEvsPaperMapInput EvsPaperMap::MakeInput(const FEvsWorldDoc& Doc, int32 GridN)
{
	FEvsPaperMapInput Input;
	Input.WorldSizeM = static_cast<double>(FMath::Max(1, Doc.World.SizeM));
	Input.SeaLevelM = Doc.Terrain.SeaLevelM;
	const int32 N = FMath::Clamp(GridN, 8, 4096);
	Input.GridN = N;
	const double Size = Input.WorldSizeM;
	const double Half = Size * 0.5;

	const FEvsTerrainSampler Sampler = Doc.MakeTerrainSampler();
	Input.Heights.SetNumUninitialized(N * N);
	Input.Forest.SetNumZeroed(N * N);

	const FEvsTerrainMask* Mask = Doc.TerrainMaskData.IsValid() && Doc.TerrainMaskData->Width > 0 ? Doc.TerrainMaskData.Get() : nullptr;
	struct FForestEllipse { double Cx, Cy, InvRx, InvRy, Cos, Sin; };
	TArray<FForestEllipse> Ellipses;
	if (!Mask)
	{
		for (const FEvsForestDef& Def : Doc.Sketch.Forests)
		{
			const double Rad = FMath::DegreesToRadians(Def.YawDeg);
			Ellipses.Add({ Def.Center.X, Def.Center.Y, 1.0 / FMath::Max(1.0, Def.RadiusM.X), 1.0 / FMath::Max(1.0, Def.RadiusM.Y), FMath::Cos(Rad), FMath::Sin(Rad) });
		}
	}

	// 1 行ずつ別々に計算する（高さの計算は場所だけで決まるので、順序によらず同じ結果）。
	ParallelFor(N, [&](int32 Row)
	{
		const double X = Half - (Row + 0.5) / N * Size;	// +X が北
		for (int32 Col = 0; Col < N; ++Col)
		{
			const double Y = -Half + (Col + 0.5) / N * Size;
			Input.Heights[Row * N + Col] = static_cast<float>(Sampler.BaseHeight(X, Y));
			bool bForest = false;
			if (Mask)
			{
				const int32 Mx = FMath::Clamp(FMath::FloorToInt32((Y + Half) / Size * Mask->Width), 0, Mask->Width - 1);
				const int32 My = FMath::Clamp(FMath::FloorToInt32((Half - X) / Size * Mask->Height), 0, Mask->Height - 1);
				bForest = Mask->Get(Mx, My) == EEvsTerrainClass::Forest;
			}
			else
			{
				for (const FForestEllipse& E : Ellipses)
				{
					const double Dx = X - E.Cx;
					const double Dy = Y - E.Cy;
					const double Lx = (Dx * E.Cos + Dy * E.Sin) * E.InvRx;
					const double Ly = (-Dx * E.Sin + Dy * E.Cos) * E.InvRy;
					if (Lx * Lx + Ly * Ly <= 1.0)
					{
						bForest = true;
						break;
					}
				}
			}
			Input.Forest[Row * N + Col] = bForest ? 1 : 0;
		}
	});

	for (const FEvsRiverDef& River : Doc.Sketch.Rivers)
	{
		if (River.Points.Num() >= 2)
		{
			Input.Rivers.Add({ River.Points, River.WidthM });
		}
	}
	for (const FEvsTownDef& Town : Doc.Towns)
	{
		Input.Towns.Add({ Town.Center, Town.RadiusM, Town.Name });
	}
	for (const FEvsConnectionDef& Connection : Doc.Roads.Connections)
	{
		const FEvsTownDef* From = Doc.FindTown(Connection.FromTown);
		const FEvsTownDef* To = Doc.FindTown(Connection.ToTown);
		if (!From || !To)
		{
			continue;
		}
		FEvsPaperMapLine Line;
		Line.WidthM = Connection.WidthM;
		Line.Points.Add(From->Center);
		Line.Points.Append(Connection.Waypoints);
		Line.Points.Add(To->Center);
		Input.Roads.Add(MoveTemp(Line));
	}
	return Input;
}

FEvsPaperMapImage EvsPaperMap::Render(const FEvsPaperMapInput& Input, const FEvsPaperMapSettings& Settings)
{
	using namespace EvsPaperMapImpl;
	FEvsPaperMapImage Image;
	const int32 S = ClampedImageSize(Settings);
	const int32 Margin = FMath::Clamp(FMath::RoundToInt(S * Settings.MarginFraction), 0, S / 4);
	const int32 Area = S - 2 * Margin;
	Image.Width = S;
	Image.Height = S;
	Image.Pixels.SetNumUninitialized(S * S);

	// 縁の余白と、地図の部分の下地（紙）。
	for (int32 Y = 0; Y < S; ++Y)
	{
		for (int32 X = 0; X < S; ++X)
		{
			const bool bInside = X >= Margin && Y >= Margin && X < S - Margin && Y < S - Margin;
			Image.Pixels[Y * S + X] = AddGrain(bInside ? Settings.Paper : Settings.PaperMargin, Grain(X, Y));
		}
	}

	if (Input.HasGrid())
	{
		const double Sea = Input.SeaLevelM;
		const double CellM = Input.WorldSizeM / Area;

		// 地図の部分の画素ごとの高さ。
		TArray<float> HP;
		HP.SetNumUninitialized(Area * Area);
		const double Scale = static_cast<double>(Input.GridN) / Area;
		ParallelFor(Area, [&](int32 Ay)
		{
			for (int32 Ax = 0; Ax < Area; ++Ax)
			{
				HP[Ay * Area + Ax] = static_cast<float>(BilinearHeight(Input, (Ax + 0.5) * Scale - 0.5, (Ay + 0.5) * Scale - 0.5));
			}
		});
		auto HeightAt = [&HP, Area](int32 Ax, int32 Ay)
		{
			return HP[FMath::Clamp(Ay, 0, Area - 1) * Area + FMath::Clamp(Ax, 0, Area - 1)];
		};
		auto IsWater = [&](int32 Ax, int32 Ay) { return static_cast<double>(HeightAt(Ax, Ay)) < Sea; };

		const double Interval = Settings.ContourIntervalM;
		for (int32 Ay = 0; Ay < Area; ++Ay)
		{
			for (int32 Ax = 0; Ax < Area; ++Ax)
			{
				const double H = HP[Ay * Area + Ax];
				const int32 Px = Margin + Ax;
				const int32 Py = Margin + Ay;
				const int32 Grn = Grain(Px, Py);
				FColor C;
				if (H < Sea)
				{
					C = Mix(Settings.Water, Settings.WaterDeep, static_cast<float>((Sea - H) / 40.0) * 0.6f);
				}
				else
				{
					C = Settings.Paper;
					C = Mix(C, Settings.Mountain, static_cast<float>((H - Sea - 40.0) / 260.0) * 0.6f);
					const int32 Gx = FMath::Min(Input.GridN - 1, FMath::FloorToInt32((Ax + 0.5) * Scale));
					const int32 Gy = FMath::Min(Input.GridN - 1, FMath::FloorToInt32((Ay + 0.5) * Scale));
					if (Input.Forest.Num() == Input.GridN * Input.GridN && Input.Forest[Gy * Input.GridN + Gx] != 0)
					{
						C = Mix(C, Settings.Forest, 0.55f);
					}
					// 陰影：左上から光が当たる。上り坂の向きで明暗をつける（勾配を高さの差から出す）。
					const double Grad = ((HeightAt(Ax - 1, Ay) - HeightAt(Ax + 1, Ay)) + (HeightAt(Ax, Ay - 1) - HeightAt(Ax, Ay + 1))) / (4.0 * CellM);
					const float Shade = 1.f + static_cast<float>(FMath::Clamp(Grad * 1.5, -0.25, 0.25));
					C = FColor(
						static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(C.R * Shade), 0, 255)),
						static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(C.G * Shade), 0, 255)),
						static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(C.B * Shade), 0, 255)), 255);
					// 等高線：右か下の隣と、等高線の段が違うとき。
					if (Interval > 0.0 && Ax + 1 < Area && Ay + 1 < Area)
					{
						const double Hr = HP[Ay * Area + Ax + 1];
						const double Hd = HP[(Ay + 1) * Area + Ax];
						const double Band = FMath::FloorToDouble((H - Sea) / Interval);
						if (Hr >= Sea && Hd >= Sea && (FMath::FloorToDouble((Hr - Sea) / Interval) != Band || FMath::FloorToDouble((Hd - Sea) / Interval) != Band))
						{
							C = Mix(C, Settings.Ink, 0.30f);
						}
					}
					// 海岸線：水に接している陸の画素（8 近傍）。
					bool bCoast = false;
					for (int32 Dy = -1; Dy <= 1 && !bCoast; ++Dy)
					{
						for (int32 Dx = -1; Dx <= 1; ++Dx)
						{
							if ((Dx != 0 || Dy != 0) && IsWater(Ax + Dx, Ay + Dy))
							{
								bCoast = true;
								break;
							}
						}
					}
					if (bCoast)
					{
						C = Mix(C, Settings.Ink, 0.85f);
					}
				}
				Image.Pixels[Py * S + Px] = AddGrain(C, Grn);
			}
		}
	}

	// 川・街道・町（地図の部分の中にだけ描く）。
	FCanvas Canvas{ Image.Pixels, S, Margin, Margin, S - Margin, S - Margin };
	FEvsPaperMapSettings Placed = Settings;
	const double PxPerM = Area / FMath::Max(1.0, Input.WorldSizeM);
	auto ToPixels = [&](const TArray<FVector2D>& World)
	{
		TArray<FVector2D> Out;
		Out.Reserve(World.Num());
		for (const FVector2D& P : World)
		{
			Out.Add(WorldToPixel(Placed, Input.WorldSizeM, P));
		}
		return Out;
	};
	for (const FEvsPaperMapLine& River : Input.Rivers)
	{
		Canvas.Polyline(ToPixels(River.Points), FMath::Clamp(River.WidthM * PxPerM * 0.25, 1.0, 3.0), Settings.River, 0.9f, 0.0, 0.0);
	}
	for (const FEvsPaperMapLine& Road : Input.Roads)
	{
		Canvas.Polyline(ToPixels(Road.Points), 1.0, Settings.Road, 0.9f, 8.0, 5.0);
	}
	for (const FEvsPaperMapTown& Town : Input.Towns)
	{
		const FVector2D C = WorldToPixel(Placed, Input.WorldSizeM, Town.Center);
		const double R = FMath::Max(Town.RadiusM * PxPerM * 0.35, 5.0);
		Canvas.Disc(C.X, C.Y, R + 1.5, Settings.Ink, 1.f);
		Canvas.Disc(C.X, C.Y, R - 0.5, Settings.TownFill, 1.f);
	}
	// 町名の札：円の真下を第一の候補にし、ほかの札・町の円とぶつかるときは上・右・左の順に位置をずらす（PlaceTownLabels。全部ぶつかるときは真下）。
	if (Input.TextRasterizer)
	{
		const int32 LabelHeight = FMath::Clamp(FMath::RoundToInt32(S * Settings.TownLabelFraction), 12, 40);
		TArray<FEvsPaperMapGlyphMask> Masks;
		TArray<FVector2D> Centers;
		TArray<double> Radii;
		for (const FEvsPaperMapTown& Town : Input.Towns)
		{
			FEvsPaperMapGlyphMask Mask;
			if (Town.Name.IsEmpty() || !Input.TextRasterizer(Town.Name, LabelHeight, Mask) || Mask.Width <= 0 || Mask.Height <= 0 || Mask.Alpha.Num() != Mask.Width * Mask.Height)
			{
				continue;
			}
			Masks.Add(MoveTemp(Mask));
			Centers.Add(WorldToPixel(Placed, Input.WorldSizeM, Town.Center));
			Radii.Add(FMath::Max(Town.RadiusM * PxPerM * 0.35, 5.0));
		}
		TArray<FIntPoint> Sizes;
		for (const FEvsPaperMapGlyphMask& M : Masks)
		{
			Sizes.Add(FIntPoint(M.Width, M.Height));
		}
		const TArray<FIntPoint> Corners = EvsPaperMap::PlaceTownLabels(Centers, Radii, Sizes, S, Margin);
		for (int32 Index = 0; Index < Masks.Num(); ++Index)
		{
			const FEvsPaperMapGlyphMask& Mask = Masks[Index];
			const int32 X0 = Corners[Index].X;
			const int32 Y0 = Corners[Index].Y;
			const auto Put = [&](int32 Mx, int32 My, int32 Dx, int32 Dy, const FColor& Color, float Strength)
			{
				const int32 Px = X0 + Mx + Dx;
				const int32 Py = Y0 + My + Dy;
				if (Px < Margin || Py < Margin || Px >= S - Margin || Py >= S - Margin)
				{
					return;
				}
				const float A = Mask.Alpha[My * Mask.Width + Mx] / 255.f * Strength;
				if (A > 0.f)
				{
					FColor& Pixel = Image.Pixels[Py * S + Px];
					Pixel = Mix(Pixel, Color, FMath::Min(A, 1.f));
				}
			};
			for (int32 My = 0; My < Mask.Height; ++My)
			{
				for (int32 Mx = 0; Mx < Mask.Width; ++Mx)
				{
					for (int32 Dy = -1; Dy <= 1; ++Dy)
					{
						for (int32 Dx = -1; Dx <= 1; ++Dx)
						{
							if (Dx != 0 || Dy != 0)
							{
								Put(Mx, My, Dx, Dy, Settings.TownLabelHalo, 0.8f);
							}
						}
					}
				}
			}
			for (int32 My = 0; My < Mask.Height; ++My)
			{
				for (int32 Mx = 0; Mx < Mask.Width; ++Mx)
				{
					Put(Mx, My, 0, 0, Settings.Ink, 1.f);
				}
			}
		}
	}

	MakeBorder(Image.Pixels, S, Margin, Settings.Ink);
	AgePaper(Image.Pixels, S, Settings);
	return Image;
}

// 町名の札の位置（画素）。候補は、真下・真上・右・左の順。札と札、札と町の円（縁の 1.5 画素まで）が重ならず、縁（余白）の内に収まる最初の候補を使う。
// どれも収まらないときは真下（第一候補）にする。同じ入力なら同じ位置になる。札どうしは 2 画素あけて見る。
TArray<FIntPoint> EvsPaperMap::PlaceTownLabels(const TArray<FVector2D>& Centers, const TArray<double>& Radii, const TArray<FIntPoint>& Sizes, int32 S, int32 Margin)
{
	struct FBox
	{
		int32 X0, Y0, X1, Y1;	// 右と下は含まない
	};
	const auto Overlaps = [](const FBox& A, const FBox& B)
	{
		return A.X0 < B.X1 && B.X0 < A.X1 && A.Y0 < B.Y1 && B.Y0 < A.Y1;
	};
	const auto HitsDisc = [](const FBox& Box, double Cx, double Cy, double Rr)
	{
		const double Nx = FMath::Clamp(Cx, static_cast<double>(Box.X0), static_cast<double>(Box.X1));
		const double Ny = FMath::Clamp(Cy, static_cast<double>(Box.Y0), static_cast<double>(Box.Y1));
		return (Nx - Cx) * (Nx - Cx) + (Ny - Cy) * (Ny - Cy) < Rr * Rr;
	};
	constexpr double Gap = 3.0;		// 円の縁から札までの間隔（画素）
	constexpr int32 Halo = 2;		// 札どうしの最小のあけ（画素）
	constexpr double DiscMargin = 1.5;	// 町の円の縁の太さ分

	TArray<FBox> Chosen;
	TArray<FIntPoint> Corners;
	for (int32 I = 0; I < Sizes.Num(); ++I)
	{
		const int32 W = Sizes[I].X;
		const int32 H = Sizes[I].Y;
		const double Cx = Centers[I].X;
		const double Cy = Centers[I].Y;
		const double R = Radii[I];
		const int32 Xc = FMath::RoundToInt32(Cx - W * 0.5);
		const FBox Candidates[4] = {
			{ Xc, FMath::RoundToInt32(Cy + R + Gap), Xc + W, FMath::RoundToInt32(Cy + R + Gap) + H },
			{ Xc, FMath::RoundToInt32(Cy - R - Gap - H), Xc + W, FMath::RoundToInt32(Cy - R - Gap) },
			{ FMath::RoundToInt32(Cx + R + Gap), FMath::RoundToInt32(Cy - H * 0.5), FMath::RoundToInt32(Cx + R + Gap) + W, FMath::RoundToInt32(Cy - H * 0.5) + H },
			{ FMath::RoundToInt32(Cx - R - Gap - W), FMath::RoundToInt32(Cy - H * 0.5), FMath::RoundToInt32(Cx - R - Gap), FMath::RoundToInt32(Cy - H * 0.5) + H },
		};
		FBox Pick = Candidates[0];
		for (const FBox& Cand : Candidates)
		{
			if (Cand.X0 < Margin || Cand.Y0 < Margin || Cand.X1 > S - Margin || Cand.Y1 > S - Margin)
			{
				continue;
			}
			const FBox Padded = { Cand.X0 - Halo, Cand.Y0 - Halo, Cand.X1 + Halo, Cand.Y1 + Halo };
			bool bFree = true;
			for (const FBox& Other : Chosen)
			{
				if (Overlaps(Padded, Other))
				{
					bFree = false;
					break;
				}
			}
			for (int32 J = 0; bFree && J < Centers.Num(); ++J)
			{
				bFree = !HitsDisc(Cand, Centers[J].X, Centers[J].Y, Radii[J] + DiscMargin);
			}
			if (bFree)
			{
				Pick = Cand;
				break;
			}
		}
		Chosen.Add(Pick);
		Corners.Add(FIntPoint(Pick.X0, Pick.Y0));
	}
	return Corners;
}

FEvsPaperMapImage EvsPaperMap::Bake(const FEvsWorldDoc& Doc, const FEvsPaperMapSettings& Settings, const FEvsPaperMapTextRasterizer& TextRasterizer)
{
	FEvsPaperMapInput Input = MakeInput(Doc, GridSizeFor(Settings));
	Input.TextRasterizer = TextRasterizer;
	return Render(Input, Settings);
}
