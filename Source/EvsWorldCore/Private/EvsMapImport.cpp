#include "EvsMapImport.h"

namespace
{
	constexpr int32 ClassCount = static_cast<int32>(EEvsTerrainClass::Count);

	FORCEINLINE double SmoothStep01(double T)
	{
		T = FMath::Clamp(T, 0.0, 1.0);
		return T * T * (3.0 - 2.0 * T);
	}

	FORCEINLINE FColor FromRgb(uint32 Rgb)
	{
		return FColor(static_cast<uint8>((Rgb >> 16) & 255), static_cast<uint8>((Rgb >> 8) & 255), static_cast<uint8>(Rgb & 255), 255);
	}

	// 対象の分類の画素までの距離（画素単位）。対象の画素は 0。
	// 2 回走査の近似（縦横 1、斜め 1.4142）。対象が 1 つも無ければ非常に大きな値。
	template <typename TIsTarget>
	TArray<float> DistanceField(const FEvsTerrainMask& Mask, TIsTarget IsTarget)
	{
		constexpr float Far = 1.0e9f;
		constexpr float Diag = 1.41421356f;
		const int32 W = Mask.Width;
		const int32 H = Mask.Height;
		TArray<float> D;
		D.Init(Far, W * H);
		for (int32 Y = 0; Y < H; ++Y)
		{
			for (int32 X = 0; X < W; ++X)
			{
				if (IsTarget(Mask.Get(X, Y)))
				{
					D[Y * W + X] = 0.0f;
				}
			}
		}
		auto At = [&](int32 X, int32 Y) { return (X >= 0 && Y >= 0 && X < W && Y < H) ? D[Y * W + X] : Far; };
		for (int32 Y = 0; Y < H; ++Y)
		{
			for (int32 X = 0; X < W; ++X)
			{
				float V = D[Y * W + X];
				V = FMath::Min(V, At(X - 1, Y) + 1.0f);
				V = FMath::Min(V, At(X, Y - 1) + 1.0f);
				V = FMath::Min(V, At(X - 1, Y - 1) + Diag);
				V = FMath::Min(V, At(X + 1, Y - 1) + Diag);
				D[Y * W + X] = V;
			}
		}
		for (int32 Y = H - 1; Y >= 0; --Y)
		{
			for (int32 X = W - 1; X >= 0; --X)
			{
				float V = D[Y * W + X];
				V = FMath::Min(V, At(X + 1, Y) + 1.0f);
				V = FMath::Min(V, At(X, Y + 1) + 1.0f);
				V = FMath::Min(V, At(X + 1, Y + 1) + Diag);
				V = FMath::Min(V, At(X - 1, Y + 1) + Diag);
				D[Y * W + X] = V;
			}
		}
		return D;
	}
}

// ---- FEvsTerrainMask ----

void FEvsTerrainMask::Init(int32 InWidth, int32 InHeight, EEvsTerrainClass Fill)
{
	Width = FMath::Max(0, InWidth);
	Height = FMath::Max(0, InHeight);
	Classes.Init(static_cast<uint8>(Fill), Width * Height);
}

EEvsTerrainClass FEvsTerrainMask::Get(int32 X, int32 Y) const
{
	if (!InRange(X, Y) || Classes.Num() != Width * Height)
	{
		return EEvsTerrainClass::Unknown;
	}
	return static_cast<EEvsTerrainClass>(Classes[Y * Width + X]);
}

void FEvsTerrainMask::Set(int32 X, int32 Y, EEvsTerrainClass Value)
{
	if (InRange(X, Y) && Classes.Num() == Width * Height)
	{
		Classes[Y * Width + X] = static_cast<uint8>(Value);
	}
}

// ---- EvsMapImport ----

EvsMapImport::FPalette EvsMapImport::DefaultPalette()
{
	using C = EEvsTerrainClass;
	// 試作 classify.ps1 の Pal と同じ。例の画像で多く使われていた色から仮に決めたもの。
	static const struct { C Class; uint32 Rgb; } Entries[] = {
		{C::Sea, 0x3D3DFF}, {C::Sea, 0x4F4FFF}, {C::Sea, 0x4042F8}, {C::Sea, 0x4043F7}, {C::Sea, 0x4043F4},
		{C::Sea, 0x445BB5}, {C::Sea, 0x4352CD}, {C::Sea, 0x4355C7}, {C::Sea, 0x4357C1},
		{C::Lake, 0x202080}, {C::Lake, 0x1F1F7E},
		{C::Plain, 0x50A000}, {C::Plain, 0x49A400},
		{C::Forest, 0x408100}, {C::Forest, 0x3C7900}, {C::Forest, 0x244900}, {C::Forest, 0x071300},
		{C::Mountain, 0xC5C3C1}, {C::Mountain, 0x77797B}, {C::Mountain, 0xC8CDD2}, {C::Mountain, 0xC7C8C9}, {C::Mountain, 0x787A7D},
		{C::HighMountain, 0x483900}, {C::HighMountain, 0x504800}, {C::HighMountain, 0x504900}, {C::HighMountain, 0x412B00},
		{C::HighMountain, 0x3C2306}, {C::HighMountain, 0x1D1206}, {C::HighMountain, 0x795328},
		{C::Sand, 0xD9C31E},
		{C::Road, 0x877E3C}, {C::Road, 0x8D7943},
		{C::Label, 0xFFFFFF},
	};
	FPalette Result;
	Result.Reserve(UE_ARRAY_COUNT(Entries));
	for (const auto& E : Entries)
	{
		Result.Emplace(E.Class, FromRgb(E.Rgb));
	}
	return Result;
}

FEvsTerrainMask EvsMapImport::Classify(const TArray<FColor>& Pixels, int32 Width, int32 Height, const FPalette& Palette)
{
	FEvsTerrainMask Mask;
	Mask.Init(Width, Height, EEvsTerrainClass::Unknown);
	const int32 Count = FMath::Min(Pixels.Num(), Width * Height);
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const FColor& C = Pixels[Index];
		if (C.R < 24 && C.G < 24 && C.B < 24)
		{
			continue; // 黒は Unknown
		}
		EEvsTerrainClass Best = EEvsTerrainClass::Unknown;
		int64 BestDist = TNumericLimits<int64>::Max();
		for (const TPair<EEvsTerrainClass, FColor>& P : Palette)
		{
			const int64 DR = static_cast<int64>(C.R) - P.Value.R;
			const int64 DG = static_cast<int64>(C.G) - P.Value.G;
			const int64 DB = static_cast<int64>(C.B) - P.Value.B;
			const int64 Dist = DR * DR + DG * DG + DB * DB;
			if (Dist < BestDist)
			{
				BestDist = Dist;
				Best = P.Key;
			}
		}
		Mask.Classes[Index] = static_cast<uint8>(Best);
	}
	return Mask;
}

void EvsMapImport::MajorityFilter(FEvsTerrainMask& Mask, int32 Radius)
{
	const int32 W = Mask.Width;
	const int32 H = Mask.Height;
	if (W <= 0 || H <= 0 || Mask.Classes.Num() != W * H)
	{
		return;
	}
	Radius = FMath::Max(0, Radius);
	TArray<uint8> Out;
	Out.SetNumUninitialized(W * H);
	int32 Votes[ClassCount];
	for (int32 Y = 0; Y < H; ++Y)
	{
		for (int32 X = 0; X < W; ++X)
		{
			const uint8 Self = Mask.Classes[Y * W + X];
			if (Self == static_cast<uint8>(EEvsTerrainClass::Label) || Self == static_cast<uint8>(EEvsTerrainClass::Road))
			{
				Out[Y * W + X] = Self;
				continue;
			}
			FMemory::Memzero(Votes);
			for (int32 DY = -Radius; DY <= Radius; ++DY)
			{
				const int32 YY = Y + DY;
				if (YY < 0 || YY >= H) { continue; }
				for (int32 DX = -Radius; DX <= Radius; ++DX)
				{
					const int32 XX = X + DX;
					if (XX < 0 || XX >= W) { continue; }
					const uint8 K = Mask.Classes[YY * W + XX];
					if (K == static_cast<uint8>(EEvsTerrainClass::Unknown) || K == static_cast<uint8>(EEvsTerrainClass::Label) || K == static_cast<uint8>(EEvsTerrainClass::Road))
					{
						continue;
					}
					++Votes[K];
				}
			}
			int32 Best = 0; // 票が無ければ Unknown。同数なら番号の小さいほう（試作と同じ）
			for (int32 K = 1; K < ClassCount; ++K)
			{
				if (Votes[K] > Votes[Best]) { Best = K; }
			}
			Out[Y * W + X] = static_cast<uint8>(Best);
		}
	}
	Mask.Classes = MoveTemp(Out);
}

TArray<FEvsMapLabel> EvsMapImport::FindLabels(const FEvsTerrainMask& Mask, int32 MinSize, int32 MaxSize)
{
	TArray<FEvsMapLabel> Result;
	const int32 W = Mask.Width;
	const int32 H = Mask.Height;
	if (W <= 0 || H <= 0 || Mask.Classes.Num() != W * H)
	{
		return Result;
	}
	TArray<uint8> Visited;
	Visited.Init(0, W * H);
	TArray<FIntPoint> Stack;
	for (int32 StartY = 0; StartY < H; ++StartY)
	{
		for (int32 StartX = 0; StartX < W; ++StartX)
		{
			if (Visited[StartY * W + StartX] || Mask.Get(StartX, StartY) != EEvsTerrainClass::Label)
			{
				continue;
			}
			int32 MinX = StartX, MaxX = StartX, MinY = StartY, MaxY = StartY;
			Visited[StartY * W + StartX] = 1;
			Stack.Reset();
			Stack.Add(FIntPoint(StartX, StartY));
			while (Stack.Num() > 0)
			{
				const FIntPoint P = Stack.Pop(EAllowShrinking::No);
				MinX = FMath::Min(MinX, P.X); MaxX = FMath::Max(MaxX, P.X);
				MinY = FMath::Min(MinY, P.Y); MaxY = FMath::Max(MaxY, P.Y);
				static const FIntPoint Neighbors[4] = {FIntPoint(1, 0), FIntPoint(-1, 0), FIntPoint(0, 1), FIntPoint(0, -1)};
				for (const FIntPoint& N : Neighbors)
				{
					const int32 NX = P.X + N.X;
					const int32 NY = P.Y + N.Y;
					if (Mask.InRange(NX, NY) && !Visited[NY * W + NX] && Mask.Get(NX, NY) == EEvsTerrainClass::Label)
					{
						Visited[NY * W + NX] = 1;
						Stack.Add(FIntPoint(NX, NY));
					}
				}
			}
			const int32 RectW = MaxX - MinX + 1;
			const int32 RectH = MaxY - MinY + 1;
			if (RectW < MinSize || RectW > MaxSize || RectH < MinSize || RectH > MaxSize)
			{
				continue;
			}
			FEvsMapLabel Label;
			Label.Rect = FIntRect(MinX, MinY, MaxX + 1, MaxY + 1);
			Label.Center = FIntPoint((MinX + MaxX) / 2, (MinY + MaxY) / 2);
			Result.Add(Label);
		}
	}
	Result.Sort([](const FEvsMapLabel& A, const FEvsMapLabel& B)
	{
		if (A.Center.Y != B.Center.Y) { return A.Center.Y < B.Center.Y; }
		if (A.Center.X != B.Center.X) { return A.Center.X < B.Center.X; }
		// 中心が同じ別の札は通常ありえない。念のため矩形で決める。
		if (A.Rect.Min.Y != B.Rect.Min.Y) { return A.Rect.Min.Y < B.Rect.Min.Y; }
		return A.Rect.Min.X < B.Rect.Min.X;
	});
	return Result;
}

void EvsMapImport::FillLabels(FEvsTerrainMask& Mask)
{
	const int32 W = Mask.Width;
	const int32 H = Mask.Height;
	if (W <= 0 || H <= 0 || Mask.Classes.Num() != W * H)
	{
		return;
	}
	auto NeedsFill = [](uint8 K)
	{
		return K == static_cast<uint8>(EEvsTerrainClass::Label) || K == static_cast<uint8>(EEvsTerrainClass::Unknown);
	};
	auto IsVote = [](uint8 K)
	{
		return K != static_cast<uint8>(EEvsTerrainClass::Label) && K != static_cast<uint8>(EEvsTerrainClass::Unknown) && K != static_cast<uint8>(EEvsTerrainClass::Road);
	};
	int32 Votes[ClassCount];
	for (int32 Pass = 0; Pass < 64; ++Pass)
	{
		TArray<uint8> Out = Mask.Classes;
		bool bChanged = false;
		for (int32 Y = 0; Y < H; ++Y)
		{
			for (int32 X = 0; X < W; ++X)
			{
				if (!NeedsFill(Mask.Classes[Y * W + X]))
				{
					continue;
				}
				FMemory::Memzero(Votes);
				for (int32 DY = -1; DY <= 1; ++DY)
				{
					for (int32 DX = -1; DX <= 1; ++DX)
					{
						if ((DX == 0 && DY == 0) || !Mask.InRange(X + DX, Y + DY)) { continue; }
						const uint8 K = Mask.Classes[(Y + DY) * W + (X + DX)];
						if (IsVote(K)) { ++Votes[K]; }
					}
				}
				int32 Best = 0;
				for (int32 K = 1; K < ClassCount; ++K)
				{
					if (Votes[K] > Votes[Best]) { Best = K; }
				}
				if (Votes[Best] > 0)
				{
					Out[Y * W + X] = static_cast<uint8>(Best);
					bChanged = true;
				}
			}
		}
		Mask.Classes = MoveTemp(Out); // 同じ回の中では書き換えず、回の終わりに入れ替える
		// 変化が止まった、または全部埋まったら終わる。
		bool bAnyLeft = false;
		for (const uint8 K : Mask.Classes)
		{
			if (NeedsFill(K)) { bAnyLeft = true; break; }
		}
		if (!bChanged || !bAnyLeft)
		{
			break;
		}
	}
}

TArray<int32> EvsMapImport::CountClasses(const FEvsTerrainMask& Mask)
{
	TArray<int32> Counts;
	Counts.Init(0, ClassCount);
	for (const uint8 K : Mask.Classes)
	{
		if (K < ClassCount) { ++Counts[K]; }
	}
	return Counts;
}

// ---- FEvsMaskTerrain ----

FEvsMaskTerrain::FEvsMaskTerrain(const FEvsTerrainMask& InMask, double InWorldSizeM, const FEvsMaskTerrainSettings& InSettings)
	: Settings(InSettings)
	, Width(InMask.Width)
	, Height(InMask.Height)
	, WorldSizeM(InWorldSizeM)
{
	// 小さな凹凸は G1 の勾配ノイズを使う。山地を空にして平地の高さを 0 にすると、ノイズだけが返る。
	FEvsTerrainSettings NoiseSettings;
	NoiseSettings.Seed = Settings.Seed;
	NoiseSettings.PlainBaseHeightM = 0.0;
	NoiseSettings.NoiseAmplitudeM = Settings.NoiseAmplitudeM;
	NoiseSampler = FEvsTerrainSampler(NoiseSettings, TArray<FEvsMountainDef>());

	if (Width <= 0 || Height <= 0 || InMask.Classes.Num() != Width * Height || WorldSizeM <= 0.0)
	{
		Width = 0;
		Height = 0;
		return;
	}
	CellM = WorldSizeM / Width;

	using C = EEvsTerrainClass;
	const TArray<float> DistToNonMountain = DistanceField(InMask, [](C K) { return K != C::Mountain && K != C::HighMountain; });
	const TArray<float> DistToNonHigh = DistanceField(InMask, [](C K) { return K != C::HighMountain; });
	const TArray<float> DistToSea = DistanceField(InMask, [](C K) { return K == C::Sea; });

	const double SeaFloor = Settings.SeaLevelM - Settings.SeaDepthM;
	const double Ramp = FMath::Max(1.0, Settings.MountainRampM);
	const double Coast = FMath::Max(1.0e-6, Settings.CoastWidthM);

	BaseField.SetNumUninitialized(Width * Height);
	NoiseWeight.SetNumUninitialized(Width * Height);
	for (int32 Index = 0; Index < Width * Height; ++Index)
	{
		const C K = static_cast<C>(InMask.Classes[Index]);
		double Land = Settings.PlainHeightM;
		switch (K)
		{
		case C::Lake:
			Land = Settings.PlainHeightM - Settings.LakeDepthM;
			break;
		case C::Sand:
			Land = Settings.SandHeightM;
			break;
		case C::Mountain:
		case C::HighMountain:
			Land += Settings.MountainPeakM * SmoothStep01(DistToNonMountain[Index] * CellM / Ramp);
			if (K == C::HighMountain)
			{
				Land += Settings.HighExtraM * SmoothStep01(DistToNonHigh[Index] * CellM / Ramp);
			}
			break;
		default:
			break;
		}

		// 海からの距離でなめらかに海底とつなぐ（海の画素では 0）。
		const double CoastWeight = (K == C::Sea) ? 0.0 : SmoothStep01(DistToSea[Index] * CellM / Coast);
		BaseField[Index] = static_cast<float>(SeaFloor + (Land - SeaFloor) * CoastWeight);
		NoiseWeight[Index] = static_cast<float>(CoastWeight);
	}
}

double FEvsMaskTerrain::Bilinear(const TArray<float>& Field, double X, double Y) const
{
	// 画素 (px, py) の中心は X = (px + 0.5) * Cell - Size/2、Y = Size/2 - (py + 0.5) * Cell。
	const double U = FMath::Clamp((X + WorldSizeM * 0.5) / CellM - 0.5, 0.0, static_cast<double>(Width - 1));
	const double V = FMath::Clamp((WorldSizeM * 0.5 - Y) / CellM - 0.5, 0.0, static_cast<double>(Height - 1));
	const int32 X0 = FMath::Min(static_cast<int32>(FMath::FloorToDouble(U)), Width - 1);
	const int32 Y0 = FMath::Min(static_cast<int32>(FMath::FloorToDouble(V)), Height - 1);
	const int32 X1 = FMath::Min(X0 + 1, Width - 1);
	const int32 Y1 = FMath::Min(Y0 + 1, Height - 1);
	const double FX = U - X0;
	const double FY = V - Y0;
	const double A = Field[Y0 * Width + X0] + (Field[Y0 * Width + X1] - Field[Y0 * Width + X0]) * FX;
	const double B = Field[Y1 * Width + X0] + (Field[Y1 * Width + X1] - Field[Y1 * Width + X0]) * FX;
	return A + (B - A) * FY;
}

double FEvsMaskTerrain::HeightM(double X, double Y) const
{
	if (Width <= 0 || Height <= 0)
	{
		return Settings.SeaLevelM - Settings.SeaDepthM; // 空の画像からは作れない。海として返す。
	}
	double Result = Bilinear(BaseField, X, Y);
	if (Settings.NoiseAmplitudeM != 0.0)
	{
		Result += NoiseSampler.BaseHeight(X, Y) * Bilinear(NoiseWeight, X, Y);
	}
	return Result;
}
