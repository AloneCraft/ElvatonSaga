#include "EvsTerrain.h"
#include "EvsRng.h"
#include "EvsMapImport.h"

namespace
{
	// 0〜1 に切ってからの 3t^2 - 2t^3。
	FORCEINLINE double EvsTerSmoothStep01(double T)
	{
		T = FMath::Clamp(T, 0.0, 1.0);
		return T * T * (3.0 - 2.0 * T);
	}

	// 5 次の補間（勾配ノイズ用。格子点で 2 階微分まで 0 になる）。
	FORCEINLINE double Fade(double T)
	{
		return T * T * T * (T * (T * 6.0 - 15.0) + 10.0);
	}
}

uint64 EvsRng::HashString(const FString& Text)
{
	uint64 H = 0xCBF29CE484222325ULL;
	for (const TCHAR Ch : Text)
	{
		H = Mix(H ^ static_cast<uint64>(Ch));
	}
	return H;
}

FEvsTerrainSampler::FEvsTerrainSampler(const FEvsTerrainSettings& InSettings, const TArray<FEvsMountainDef>& InMountains)
	: Settings(InSettings)
{
	Mountains.Reserve(InMountains.Num());
	for (const FEvsMountainDef& Def : InMountains)
	{
		FMountain M;
		M.CenterX = Def.Center.X;
		M.CenterY = Def.Center.Y;
		M.InvRadiusX = 1.0 / FMath::Max(1.0, Def.RadiusM.X);
		M.InvRadiusY = 1.0 / FMath::Max(1.0, Def.RadiusM.Y);
		const double Rad = FMath::DegreesToRadians(Def.YawDeg);
		M.CosYaw = FMath::Cos(Rad);
		M.SinYaw = FMath::Sin(Rad);
		M.Peak = Def.PeakHeightM;
		Mountains.Add(M);
	}
}

FEvsTerrainSampler::FEvsTerrainSampler(const FEvsTerrainSettings& InSettings, const TArray<FEvsMountainDef>& InMountains, FEvsMaskTerrainPtr InMaskTerrain)
	: FEvsTerrainSampler(InSettings, InMountains)
{
	MaskTerrain = MoveTemp(InMaskTerrain);
}

double FEvsTerrainSampler::GradientNoise(double X, double Y, uint64 Layer) const
{
	const double FloorX = FMath::FloorToDouble(X);
	const double FloorY = FMath::FloorToDouble(Y);
	const int64 IX = static_cast<int64>(FloorX);
	const int64 IY = static_cast<int64>(FloorY);
	const double FX = X - FloorX;
	const double FY = Y - FloorY;

	auto Corner = [this, Layer](int64 CX, int64 CY, double DX, double DY)
	{
		const uint64 H = EvsRng::Hash(static_cast<uint64>(Settings.Seed), static_cast<uint64>(CX), static_cast<uint64>(CY), Layer);
		const double Angle = EvsRng::Unit(H) * (2.0 * UE_DOUBLE_PI);
		return FMath::Cos(Angle) * DX + FMath::Sin(Angle) * DY;
	};

	const double N00 = Corner(IX, IY, FX, FY);
	const double N10 = Corner(IX + 1, IY, FX - 1.0, FY);
	const double N01 = Corner(IX, IY + 1, FX, FY - 1.0);
	const double N11 = Corner(IX + 1, IY + 1, FX - 1.0, FY - 1.0);
	const double U = Fade(FX);
	const double V = Fade(FY);
	const double A = N00 + (N10 - N00) * U;
	const double B = N01 + (N11 - N01) * U;
	// 勾配ノイズの値域はおよそ ±0.707。±1 へそろえる。
	return (A + (B - A) * V) * 1.41421356237;
}

double FEvsTerrainSampler::RidgeValue(double X, double Y) const
{
	const double RidgeScale = 1.0 / FMath::Max(1.0, Settings.RidgeWavelengthM);
	return 1.0 - FMath::Abs(GradientNoise(X * RidgeScale, Y * RidgeScale, 1000));
}

double FEvsTerrainSampler::NoiseValue(double X, double Y, double WavelengthM, uint64 Layer) const
{
	const double Scale = 1.0 / FMath::Max(1.0, WavelengthM);
	return GradientNoise(X * Scale, Y * Scale, Layer);
}

void FEvsTerrainSampler::SetPasses(const TArray<FEvsPassDef>& InPasses)
{
	Passes.Reset();
	const double MinHeight = MaskTerrain.IsValid() ? MaskTerrain->GetSettings().SeaLevelM + EvsPass::AboveSeaM : TNumericLimits<double>::Lowest();
	TArray<FEvsPassShape> Built;
	for (const FEvsPassDef& Def : InPasses)
	{
		FEvsPassShape Shape;
		Shape.Id = Def.Id;
		Shape.Name = Def.Name;
		Shape.HalfWidthM = Def.WidthM * 0.5;
		TArray<double> Along;	// 始点からの道のり
		for (int32 I = 0; I < Def.Points.Num(); ++I)
		{
			const FVector2D A = Def.Points[FMath::Max(0, I - 1)];
			const double Length = FVector2D::Distance(A, Def.Points[I]);
			if (I > 0 && Length < 1.0e-6)
			{
				continue;
			}
			const int32 Steps = I == 0 ? 1 : FMath::Max(1, FMath::CeilToInt32(Length / EvsPass::SpacingM));
			for (int32 K = 1; K <= Steps; ++K)
			{
				Shape.PointsM.Add(FMath::Lerp(A, Def.Points[I], static_cast<double>(K) / Steps));
				Along.Add(I == 0 ? 0.0 : Along.Last() + Length / Steps);
				Shape.Box += Shape.PointsM.Last();
			}
		}
		const int32 Count = Shape.PointsM.Num();
		if (Count < 2)
		{
			continue;
		}
		// 通り道の高さ：いまの地面（海のある世界では水面の少し上まで）を、坂が上限に収まるまで削る（下側の包み。前からと後ろからの 2 回で求まる）。
		TArray<double> Cut;
		for (const FVector2D& P : Shape.PointsM)
		{
			Cut.Add(FMath::Max(HeightWithoutPasses(P.X, P.Y), MinHeight));
		}
		for (int32 I = 1; I < Count; ++I)
		{
			Cut[I] = FMath::Min(Cut[I], Cut[I - 1] + EvsPass::Slope * (Along[I] - Along[I - 1]));
		}
		for (int32 I = Count - 2; I >= 0; --I)
		{
			Cut[I] = FMath::Min(Cut[I], Cut[I + 1] + EvsPass::Slope * (Along[I + 1] - Along[I]));
		}
		// 坂の変わり目を丸める。窓は前後同じ幅で、端では短くする（両端の高さは変わらず、坂も上限を超えない）。
		const int32 Window = FMath::RoundToInt32(EvsPass::SmoothM / EvsPass::SpacingM);
		for (int32 I = 0; I < Count; ++I)
		{
			const int32 W = FMath::Min3(Window, I, Count - 1 - I);
			double Sum = 0.0;
			for (int32 K = I - W; K <= I + W; ++K)
			{
				Sum += Cut[K];
			}
			Shape.ProfileM.Add(Sum / (2 * W + 1));
		}
		Shape.Box = Shape.Box.ExpandBy(Shape.HalfWidthM + EvsPass::ReachM);
		Built.Add(MoveTemp(Shape));
	}
	Passes = MoveTemp(Built);
}

double FEvsTerrainSampler::BaseHeight(double X, double Y) const
{
	double Height = HeightWithoutPasses(X, Y);
	const FVector2D P(X, Y);
	for (const FEvsPassShape& Pass : Passes)
	{
		if (!Pass.Box.IsInside(P))
		{
			continue;
		}
		double Best = TNumericLimits<double>::Max();
		double Profile = 0.0;
		TArray<TPair<double, double>, TInlineAllocator<256>> Near;	// 線分ごとの（距離、いちばん近い点の通り道の高さ）
		for (int32 I = 0; I + 1 < Pass.PointsM.Num(); ++I)
		{
			const FVector2D AB = Pass.PointsM[I + 1] - Pass.PointsM[I];
			const double T = FMath::Clamp(FVector2D::DotProduct(P - Pass.PointsM[I], AB) / AB.SizeSquared(), 0.0, 1.0);
			const double D = FVector2D::Distance(P, Pass.PointsM[I] + AB * T);
			const double H = FMath::Lerp(Pass.ProfileM[I], Pass.ProfileM[I + 1], T);
			Near.Emplace(D, H);
			if (D < Best)
			{
				Best = D;
				Profile = H;
			}
		}
		const double Edge = FMath::Max(0.0, Best - Pass.HalfWidthM);
		if (Edge < EvsPass::ReachM)
		{
			// 縁から離れるほど、いまの地面へ近づけてよい量を増やす。もとの地面がその中に入った所からは、もとのまま。
			// 縁の外では、近い線分の高さを距離で重みづけして混ぜる。曲がりの内側で、いちばん近い線分が切り替わる所に段ができないように。
			if (Edge > 0.0)
			{
				double WeightSum = 0.0;
				double Sum = 0.0;
				for (const TPair<double, double>& N : Near)
				{
					const double W = FMath::Max(0.0, 1.0 - (N.Key - Best) / (EvsPass::SideMix * Edge));
					WeightSum += W;
					Sum += W * N.Value;
				}
				Profile = Sum / WeightSum;
			}
			const double Allow = Edge * (EvsPass::SideSlope + EvsPass::SideCurve * Edge);
			Height = FMath::Clamp(Height, Profile - Allow, Profile + Allow);
		}
	}
	return Height;
}

double FEvsTerrainSampler::HeightWithoutPasses(double X, double Y) const
{
	// 地形の分類があれば、高さはそれだけで決まる（楕円の山地の式は使わない）。
	if (MaskTerrain.IsValid())
	{
		return MaskTerrain->HeightM(X, Y) + LandslideHeightM(X, Y);
	}

	// 山地の寄与と、山の中ほど凹凸を大きくするための係数。
	double MountainMask = 0.0;
	double MountainSum = 0.0;
	if (Mountains.Num() > 0)
	{
		const double RidgeScale = 1.0 / FMath::Max(1.0, Settings.RidgeWavelengthM);
		const double Ridge = 1.0 - FMath::Abs(GradientNoise(X * RidgeScale, Y * RidgeScale, 1000));
		for (const FMountain& M : Mountains)
		{
			const double DX = X - M.CenterX;
			const double DY = Y - M.CenterY;
			const double LX = (DX * M.CosYaw + DY * M.SinYaw) * M.InvRadiusX;
			const double LY = (-DX * M.SinYaw + DY * M.CosYaw) * M.InvRadiusY;
			const double D = FMath::Sqrt(LX * LX + LY * LY);
			const double S = EvsTerSmoothStep01(1.0 - D);
			if (S > 0.0)
			{
				MountainSum += M.Peak * S * (0.65 + 0.35 * Ridge);
				MountainMask = FMath::Max(MountainMask, S);
			}
		}
	}

	double Noise = 0.0;
	double Amplitude = Settings.NoiseAmplitudeM;
	double Frequency = 1.0 / FMath::Max(1.0, Settings.NoiseWavelengthM);
	for (int32 Octave = 0; Octave < Settings.NoiseOctaves; ++Octave)
	{
		Noise += GradientNoise(X * Frequency, Y * Frequency, static_cast<uint64>(Octave)) * Amplitude;
		Amplitude *= 0.5;
		Frequency *= 2.0;
	}

	return Settings.PlainBaseHeightM + MountainSum + Noise * (1.0 + 2.0 * MountainMask) + LandslideHeightM(X, Y);
}

double FEvsTerrainSampler::LandslideHeightM(double X, double Y) const
{
	// 中心ほど高いなめらかな盛り上がり（S(1 − d/R)）に、土砂のでこぼこ（波長 12m・振れ幅は高さの 15%）を重ねる。DEC-316。
	double Sum = 0.0;
	for (const FEvsLandslideDef& L : Landslides)
	{
		const double R = FMath::Max(1.0, L.RadiusM);
		const double D = FVector2D::Distance(FVector2D(X, Y), L.Center) / R;
		if (D >= 1.0)
		{
			continue;
		}
		const double S = EvsTerSmoothStep01(1.0 - D);
		const double Lumps = GradientNoise(X / 12.0, Y / 12.0, 4000);
		Sum += L.HeightM * S * (0.85 + 0.15 * Lumps);
	}
	return Sum;
}
