#include "EvsMapImport.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "HAL/FileManager.h"

namespace
{
	constexpr int32 ClassCount = static_cast<int32>(EEvsTerrainClass::Count);

	FORCEINLINE double EvsMapSmoothStep01(double T)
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

namespace EvsArrangeImpl
{
	// 画素の値の表を、半径 R の箱で 1 回ならす（縦と横に分けて行う。端は端の値を伸ばす）。
	void BoxBlur(TArray<float>& F, int32 W, int32 H, int32 R)
	{
		if (R <= 0)
		{
			return;
		}
		TArray<float> Tmp;
		Tmp.SetNumUninitialized(W * H);
		TArray<double> Prefix;
		const float Inv = 1.0f / static_cast<float>(2 * R + 1);
		Prefix.SetNumUninitialized(FMath::Max(W, H) + 1);
		for (int32 Y = 0; Y < H; ++Y)
		{
			Prefix[0] = 0.0;
			for (int32 X = 0; X < W; ++X)
			{
				Prefix[X + 1] = Prefix[X] + F[Y * W + X];
			}
			for (int32 X = 0; X < W; ++X)
			{
				const int32 A = X - R;
				const int32 B = X + R;
				double Sum = Prefix[FMath::Min(B, W - 1) + 1] - Prefix[FMath::Max(A, 0)];
				if (A < 0) { Sum += static_cast<double>(-A) * F[Y * W]; }
				if (B > W - 1) { Sum += static_cast<double>(B - (W - 1)) * F[Y * W + W - 1]; }
				Tmp[Y * W + X] = static_cast<float>(Sum) * Inv;
			}
		}
		for (int32 X = 0; X < W; ++X)
		{
			Prefix[0] = 0.0;
			for (int32 Y = 0; Y < H; ++Y)
			{
				Prefix[Y + 1] = Prefix[Y] + Tmp[Y * W + X];
			}
			for (int32 Y = 0; Y < H; ++Y)
			{
				const int32 A = Y - R;
				const int32 B = Y + R;
				double Sum = Prefix[FMath::Min(B, H - 1) + 1] - Prefix[FMath::Max(A, 0)];
				if (A < 0) { Sum += static_cast<double>(-A) * Tmp[X]; }
				if (B > H - 1) { Sum += static_cast<double>(B - (H - 1)) * Tmp[(H - 1) * W + X]; }
				F[Y * W + X] = static_cast<float>(Sum) * Inv;
			}
		}
	}

	// 画素の座標（画素 i の中心が i）で双線形に読む。外は端の値。
	float Sample(const TArray<float>& F, int32 W, int32 H, double X, double Y)
	{
		X = FMath::Clamp(X, 0.0, static_cast<double>(W - 1));
		Y = FMath::Clamp(Y, 0.0, static_cast<double>(H - 1));
		const int32 X0 = FMath::Min(static_cast<int32>(X), W - 1);
		const int32 Y0 = FMath::Min(static_cast<int32>(Y), H - 1);
		const int32 X1 = FMath::Min(X0 + 1, W - 1);
		const int32 Y1 = FMath::Min(Y0 + 1, H - 1);
		const float TX = static_cast<float>(X - X0);
		const float TY = static_cast<float>(Y - Y0);
		const float A = FMath::Lerp(F[Y0 * W + X0], F[Y0 * W + X1], TX);
		const float B = FMath::Lerp(F[Y1 * W + X0], F[Y1 * W + X1], TX);
		return FMath::Lerp(A, B, TY);
	}

	// Candidates のうち Value の大きい順に K 個へ Class を付ける（同じ値なら番号の小さい方。結果を一意にする）。
	// 選んだ画素は Candidates から外す（残りは番号の順に並べ直す）。
	void TakeTop(const TArray<float>& Value, TArray<int32>& Candidates, int32 K, TArray<uint8>& Out, EEvsTerrainClass Class)
	{
		K = FMath::Clamp(K, 0, Candidates.Num());
		if (K == 0)
		{
			return;
		}
		Candidates.Sort([&Value](int32 A, int32 B) { return Value[A] != Value[B] ? Value[A] > Value[B] : A < B; });
		for (int32 I = 0; I < K; ++I)
		{
			Out[Candidates[I]] = static_cast<uint8>(Class);
		}
		Candidates.RemoveAt(0, K, EAllowShrinking::No);
		Candidates.Sort();
	}
}

FEvsArrangeResult EvsMapImport::Arrange(const FEvsTerrainMask& Source, double WorldSizeM, const TArray<FIntPoint>& LabelCenters, const FEvsArrangeSettings& Settings)
{
	using namespace EvsArrangeImpl;
	using C = EEvsTerrainClass;
	FEvsArrangeResult Result;
	Result.Mask = Source;
	Result.LabelCenters = LabelCenters;
	const int32 W = Source.Width;
	const int32 H = Source.Height;
	const double S = FMath::Clamp(Settings.Strength, 0.0, 1.0);
	if (S <= 0.0 || W <= 1 || H <= 1 || Source.Classes.Num() != W * H || WorldSizeM <= 0.0)
	{
		return Result;
	}
	const int32 N = W * H;
	const double CellM = WorldSizeM / W;

	FEvsTerrainSettings NoiseSettings;
	NoiseSettings.Seed = Settings.Seed;
	const FEvsTerrainSampler Noise(NoiseSettings, TArray<FEvsMountainDef>());
	auto Fbm = [&Noise](double X, double Y, double Wavelength, int32 Octaves, uint64 Layer)
	{
		double Sum = 0.0, Norm = 0.0, Amp = 1.0;
		for (int32 O = 0; O < Octaves; ++O)
		{
			Sum += Noise.NoiseValue(X, Y, Wavelength, Layer + O) * Amp;
			Norm += Amp;
			Amp *= 0.5;
			Wavelength *= 0.5;
		}
		return Sum / Norm;
	};
	// 画素の中心の位置［m］（ノイズを読むだけなので、向きは問わない）。
	auto PosM = [CellM](int32 I) { return (I + 0.5) * CellM; };

	// 1. 分類ごとの印（0/1）をぼかす。細かい形を捨て、大まかな並びだけを残す。
	const int32 BlurR = FMath::Max(0, FMath::RoundToInt32(S * Settings.BlurM / CellM * 0.5));
	auto Blurred = [&](TFunctionRef<bool(C)> Is)
	{
		TArray<float> F;
		F.SetNumUninitialized(N);
		for (int32 I = 0; I < N; ++I)
		{
			F[I] = Is(static_cast<C>(Source.Classes[I])) ? 1.0f : 0.0f;
		}
		BoxBlur(F, W, H, BlurR);
		BoxBlur(F, W, H, BlurR);	// 2 回で山形のならしに近づける
		return F;
	};
	const TArray<float> LandB = Blurred([](C K) { return K != C::Sea; });
	const TArray<float> MountB = Blurred([](C K) { return K == C::Mountain || K == C::HighMountain; });
	const TArray<float> HighB = Blurred([](C K) { return K == C::HighMountain; });
	const TArray<float> LakeB = Blurred([](C K) { return K == C::Lake; });
	const TArray<float> SandB = Blurred([](C K) { return K == C::Sand; });
	const TArray<float> ForestB = Blurred([](C K) { return K == C::Forest; });

	// 2. 全体を大きく曲げる（出力の画素 p は、元の p + D(p) を読む）。
	const double WarpPx = S * Settings.WarpAmplitudeM / CellM;
	TArray<float> Dx, Dy;
	Dx.SetNumUninitialized(N);
	Dy.SetNumUninitialized(N);
	for (int32 Y = 0; Y < H; ++Y)
	{
		for (int32 X = 0; X < W; ++X)
		{
			Dx[Y * W + X] = static_cast<float>(WarpPx * Fbm(PosM(X), PosM(Y), Settings.WarpWavelengthM, 3, 3000));
			Dy[Y * W + X] = static_cast<float>(WarpPx * Fbm(PosM(X), PosM(Y), Settings.WarpWavelengthM, 3, 3100));
		}
	}
	auto Warped = [&](const TArray<float>& F, int32 I) { return Sample(F, W, H, (I % W) + Dx[I], (I / W) + Dy[I]); };

	// 3. 陸と海：ぼかして曲げた陸の値に、海岸のノイズを足す。陸の画素の数は元と同じにする。
	const TArray<int32> Counts = CountClasses(Source);
	const int32 LandCount = N - Counts[static_cast<int32>(C::Sea)];
	TArray<float> Value;
	Value.SetNumUninitialized(N);
	for (int32 I = 0; I < N; ++I)
	{
		Value[I] = Warped(LandB, I) + static_cast<float>(S * Settings.CoastNoise * Fbm(PosM(I % W), PosM(I / W), Settings.CoastWavelengthM, 4, 3200));
	}
	TArray<uint8> Out;
	Out.Init(static_cast<uint8>(C::Sea), N);
	TArray<int32> Candidates;
	Candidates.Reserve(N);
	for (int32 I = 0; I < N; ++I)
	{
		Candidates.Add(I);
	}
	TakeTop(Value, Candidates, LandCount, Out, C::Plain);
	Candidates.Reset();
	for (int32 I = 0; I < N; ++I)
	{
		if (Out[I] != static_cast<uint8>(C::Sea))
		{
			Candidates.Add(I);
		}
	}
	FEvsTerrainMask Shape;
	Shape.Width = W;
	Shape.Height = H;
	Shape.Classes = Out;
	const TArray<float> SeaDist = DistanceField(Shape, [](C K) { return K == C::Sea; });
	auto CoastFade = [&](int32 I, double FromM, double ToM) { return static_cast<float>(EvsMapSmoothStep01((SeaDist[I] * CellM - FromM) / FMath::Max(1.0, ToM - FromM))); };

	// 4. 陸の中の分類を作り直す。元の割合を保ち、場所は「元の並び（ぼかして曲げた物）」と「新しいノイズ」を混ぜ具合で混ぜて決める。
	auto Mix = [S](float Original, double Fresh) { return static_cast<float>((1.0 - S) * Original + S * Fresh); };
	const int32 MountCount = Counts[static_cast<int32>(C::Mountain)] + Counts[static_cast<int32>(C::HighMountain)];
	// 山：尾根の筋（1 − |ノイズ|）と大きなうねり。海岸の近くには山を置きにくくする。
	TArray<float> MountValue;
	MountValue.SetNumZeroed(N);
	for (const int32 I : Candidates)
	{
		const double X = PosM(I % W), Y = PosM(I / W);
		const double Ridge = 1.0 - FMath::Abs(Noise.NoiseValue(X, Y, 2400.0, 4000));
		const double Fresh = (0.55 * Ridge * Ridge + 0.45 * (0.5 + 0.5 * Fbm(X, Y, 3000.0, 3, 4100))) * CoastFade(I, 60.0, 400.0);
		MountValue[I] = Mix(Warped(MountB, I), Fresh);
	}
	TArray<int32> MountPixels = Candidates;
	TakeTop(MountValue, Candidates, MountCount, Out, C::Mountain);
	MountPixels.RemoveAll([&Out](int32 I) { return Out[I] != static_cast<uint8>(C::Mountain); });
	// 高い山：山の中で、山の値の高い所。
	TArray<float> HighValue;
	HighValue.SetNumZeroed(N);
	for (const int32 I : MountPixels)
	{
		HighValue[I] = Mix(Warped(HighB, I), MountValue[I] + 0.15 * Fbm(PosM(I % W), PosM(I / W), 900.0, 2, 4200));
	}
	TakeTop(HighValue, MountPixels, Counts[static_cast<int32>(C::HighMountain)], Out, C::HighMountain);

	auto FillByNoise = [&](const TArray<float>& OriginalB, double Wavelength, int32 Octaves, uint64 Layer, double FadeFromM, double FadeToM, C Class)
	{
		TArray<float> V;
		V.SetNumZeroed(N);
		for (const int32 I : Candidates)
		{
			const double Fade = FadeToM > 0.0 ? CoastFade(I, FadeFromM, FadeToM) : 1.0;
			const double Fresh = (0.5 + 0.5 * Fbm(PosM(I % W), PosM(I / W), Wavelength, Octaves, Layer)) * Fade;
			V[I] = Mix(Warped(OriginalB, I), Fresh);
		}
		TakeTop(V, Candidates, Counts[static_cast<int32>(Class)], Out, Class);
	};
	FillByNoise(LakeB, 700.0, 3, 4300, 150.0, 450.0, C::Lake);		// 湖：海から離れた所の小さなまとまり
	FillByNoise(SandB, 2200.0, 3, 4400, 0.0, 0.0, C::Sand);			// 砂地：大きなまとまり
	FillByNoise(ForestB, 900.0, 4, 4500, 0.0, 0.0, C::Forest);		// 森
	// 残り（元の平地・道・わからない所の分）は平地。
	Result.Mask.Classes = MoveTemp(Out);

	// 5. 札の中心を新しい地図の上へ移す（p + D(p) = 元の中心 となる p を、繰り返しで求める）。
	//    そのあと、近く（600m 以内）の平らな陸（平地・森・砂地で、水から 64m、山から 120m 以上）へ寄せる。
	const TArray<float> WaterDist = DistanceField(Result.Mask, [](C K) { return K == C::Sea || K == C::Lake; });
	const TArray<float> MountDist = DistanceField(Result.Mask, [](C K) { return K == C::Mountain || K == C::HighMountain; });
	const int32 SearchPx = FMath::Max(1, FMath::RoundToInt32(600.0 / CellM));
	const float WaterMinPx = static_cast<float>(64.0 / CellM);
	const float MountMinPx = static_cast<float>(120.0 / CellM);
	for (FIntPoint& Center : Result.LabelCenters)
	{
		double PX = Center.X, PY = Center.Y;
		for (int32 Iter = 0; Iter < 16; ++Iter)
		{
			const double NX = Center.X - Sample(Dx, W, H, PX, PY);
			const double NY = Center.Y - Sample(Dy, W, H, PX, PY);
			PX = NX;
			PY = NY;
		}
		const int32 BX = FMath::Clamp(FMath::RoundToInt32(PX), 0, W - 1);
		const int32 BY = FMath::Clamp(FMath::RoundToInt32(PY), 0, H - 1);
		FIntPoint Best(BX, BY);
		int64 BestD2 = MAX_int64;
		const int64 Limit = static_cast<int64>(SearchPx) * SearchPx;
		for (int32 Y = FMath::Max(0, BY - SearchPx); Y <= FMath::Min(H - 1, BY + SearchPx); ++Y)
		{
			for (int32 X = FMath::Max(0, BX - SearchPx); X <= FMath::Min(W - 1, BX + SearchPx); ++X)
			{
				const int32 I = Y * W + X;
				const C K = static_cast<C>(Result.Mask.Classes[I]);
				if ((K != C::Plain && K != C::Forest && K != C::Sand) || WaterDist[I] < WaterMinPx || MountDist[I] < MountMinPx)
				{
					continue;
				}
				const int64 D2 = static_cast<int64>(X - BX) * (X - BX) + static_cast<int64>(Y - BY) * (Y - BY);
				if (D2 < BestD2 && D2 <= Limit)
				{
					BestD2 = D2;
					Best = FIntPoint(X, Y);
				}
			}
		}
		Center = Best;	// 見つからなければ移しただけの位置（町にするかは、取り込みの検査が決める）
	}

	Result.LandOverlap = LandOverlap(Source, Result.Mask);
	return Result;
}

double EvsMapImport::LandOverlap(const FEvsTerrainMask& A, const FEvsTerrainMask& B)
{
	if (A.Width != B.Width || A.Height != B.Height || A.Classes.Num() != B.Classes.Num())
	{
		return 0.0;
	}
	int64 Both = 0, Either = 0;
	const uint8 Sea = static_cast<uint8>(EEvsTerrainClass::Sea);
	for (int32 I = 0; I < A.Classes.Num(); ++I)
	{
		const bool LA = A.Classes[I] != Sea;
		const bool LB = B.Classes[I] != Sea;
		Both += (LA && LB) ? 1 : 0;
		Either += (LA || LB) ? 1 : 0;
	}
	return Either > 0 ? static_cast<double>(Both) / Either : 1.0;
}

double EvsMapImport::CoarseLandCorrelation(const FEvsTerrainMask& A, const FEvsTerrainMask& B, int32 Blocks)
{
	if (A.Width != B.Width || A.Height != B.Height || A.Classes.Num() != B.Classes.Num() || Blocks <= 0 || A.Width < Blocks || A.Height < Blocks)
	{
		return 0.0;
	}
	TArray<double> FA, FB;
	FA.Init(0.0, Blocks * Blocks);
	FB.Init(0.0, Blocks * Blocks);
	const uint8 Sea = static_cast<uint8>(EEvsTerrainClass::Sea);
	for (int32 Y = 0; Y < A.Height; ++Y)
	{
		for (int32 X = 0; X < A.Width; ++X)
		{
			const int32 Cell = (Y * Blocks / A.Height) * Blocks + (X * Blocks / A.Width);
			FA[Cell] += A.Classes[Y * A.Width + X] != Sea ? 1.0 : 0.0;
			FB[Cell] += B.Classes[Y * A.Width + X] != Sea ? 1.0 : 0.0;
		}
	}
	double MA = 0.0, MB = 0.0;
	for (int32 I = 0; I < FA.Num(); ++I)
	{
		MA += FA[I];
		MB += FB[I];
	}
	MA /= FA.Num();
	MB /= FB.Num();
	double SAB = 0.0, SAA = 0.0, SBB = 0.0;
	for (int32 I = 0; I < FA.Num(); ++I)
	{
		SAB += (FA[I] - MA) * (FB[I] - MB);
		SAA += (FA[I] - MA) * (FA[I] - MA);
		SBB += (FB[I] - MB) * (FB[I] - MB);
	}
	return (SAA > 0.0 && SBB > 0.0) ? SAB / FMath::Sqrt(SAA * SBB) : 0.0;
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
		{C::HighMountain, 0x3C2306}, {C::HighMountain, 0x1D1206},
		// 岩の模様（灰色）の中の茶色っぽい点。高い山や道に分けると、山がまだらに切れて高さが上がらなかった（DEC-117）。
		{C::Mountain, 0x795328}, {C::Mountain, 0x83725E},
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
			// 札と道は残す。ただし道は線なので、隣（8 近傍）に道が 1 つもない道の点は、ならす対象にする。
			// 岩の模様の中の明るい点が道に分けられ、山の中に点として残っていた（DEC-117）。
			bool bKeep = Self == static_cast<uint8>(EEvsTerrainClass::Label);
			if (Self == static_cast<uint8>(EEvsTerrainClass::Road))
			{
				for (int32 DY = -1; DY <= 1 && !bKeep; ++DY)
				{
					for (int32 DX = -1; DX <= 1 && !bKeep; ++DX)
					{
						const int32 XX = X + DX;
						const int32 YY = Y + DY;
						bKeep = (DX != 0 || DY != 0) && XX >= 0 && XX < W && YY >= 0 && YY < H && Mask.Classes[YY * W + XX] == Self;
					}
				}
			}
			if (bKeep)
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

// ---- 分類の画像のファイル ----

namespace
{
	// 先頭の印（8 バイト）と、続く幅・高さ（int32 を 2 つ）。
	constexpr int32 MaskFileMagicLength = 8;
	constexpr int32 MaskFileHeaderLength = MaskFileMagicLength + 8;
	const ANSICHAR MaskFileMagic[MaskFileMagicLength + 1] = "EVSMASK1";
}

bool EvsMapImport::WriteMaskFile(const FString& Path, const FEvsTerrainMask& Mask, FString& OutError)
{
	if (Mask.Width <= 0 || Mask.Height <= 0 || Mask.Classes.Num() != Mask.Width * Mask.Height)
	{
		OutError = FString::Printf(TEXT("分類の画像の大きさが正しくありません: %d x %d（画素 %d）"), Mask.Width, Mask.Height, Mask.Classes.Num());
		return false;
	}
	TArray<uint8> Bytes;
	Bytes.SetNumUninitialized(MaskFileHeaderLength + Mask.Classes.Num());
	FMemory::Memcpy(Bytes.GetData(), MaskFileMagic, MaskFileMagicLength);
	const int32 W = Mask.Width;
	const int32 H = Mask.Height;
	for (int32 I = 0; I < 4; ++I)
	{
		Bytes[MaskFileMagicLength + I] = static_cast<uint8>((static_cast<uint32>(W) >> (8 * I)) & 255); // リトルエンディアン
		Bytes[MaskFileMagicLength + 4 + I] = static_cast<uint8>((static_cast<uint32>(H) >> (8 * I)) & 255);
	}
	FMemory::Memcpy(Bytes.GetData() + MaskFileHeaderLength, Mask.Classes.GetData(), Mask.Classes.Num());

	// 一時ファイルへ書いてから置き換える（途中で落ちても壊れたファイルを残さない）。
	const FString TempPath = Path + TEXT(".tmp");
	if (!FFileHelper::SaveArrayToFile(Bytes, *TempPath))
	{
		OutError = FString::Printf(TEXT("書けません: %s"), *TempPath);
		return false;
	}
	if (!IFileManager::Get().Move(*Path, *TempPath, true, true))
	{
		OutError = FString::Printf(TEXT("置き換えられません: %s"), *Path);
		return false;
	}
	return true;
}

bool EvsMapImport::ReadMaskFile(const FString& Path, FEvsTerrainMask& OutMask, FString& OutError)
{
	// 無いファイルを読もうとすると、エンジンが警告を出すので、先に確かめる。
	if (!FPaths::FileExists(Path))
	{
		OutError = FString::Printf(TEXT("分類ファイルがありません: %s"), *Path);
		return false;
	}
	TArray<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *Path))
	{
		OutError = FString::Printf(TEXT("読めません: %s"), *Path);
		return false;
	}
	if (Bytes.Num() < MaskFileHeaderLength || FMemory::Memcmp(Bytes.GetData(), MaskFileMagic, MaskFileMagicLength) != 0)
	{
		OutError = FString::Printf(TEXT("分類の画像のファイルではありません（先頭の印が EVSMASK1 でない）: %s"), *Path);
		return false;
	}
	uint32 W = 0;
	uint32 H = 0;
	for (int32 I = 0; I < 4; ++I)
	{
		W |= static_cast<uint32>(Bytes[MaskFileMagicLength + I]) << (8 * I);
		H |= static_cast<uint32>(Bytes[MaskFileMagicLength + 4 + I]) << (8 * I);
	}
	if (W == 0 || H == 0 || W > 16384 || H > 16384)
	{
		OutError = FString::Printf(TEXT("分類の画像の大きさが正しくありません: %u x %u（%s）"), W, H, *Path);
		return false;
	}
	const int64 Expected = static_cast<int64>(W) * static_cast<int64>(H);
	if (static_cast<int64>(Bytes.Num() - MaskFileHeaderLength) != Expected)
	{
		OutError = FString::Printf(TEXT("分類の画像の長さが合いません: 画素 %lld 個のはずが %d バイト（%s）"), Expected, Bytes.Num() - MaskFileHeaderLength, *Path);
		return false;
	}
	for (int32 I = MaskFileHeaderLength; I < Bytes.Num(); ++I)
	{
		if (Bytes[I] >= ClassCount)
		{
			OutError = FString::Printf(TEXT("分類の番号が範囲外です: %d（%s）"), static_cast<int32>(Bytes[I]), *Path);
			return false;
		}
	}
	OutMask.Width = static_cast<int32>(W);
	OutMask.Height = static_cast<int32>(H);
	OutMask.Classes.SetNumUninitialized(static_cast<int32>(Expected));
	FMemory::Memcpy(OutMask.Classes.GetData(), Bytes.GetData() + MaskFileHeaderLength, static_cast<SIZE_T>(Expected));
	return true;
}

FEvsMaskTerrainPtr EvsMapImport::MakeMaskTerrain(const FEvsTerrainMask& Mask, double WorldSizeM, const FEvsMaskTerrainSettings& Settings)
{
	return MakeShared<const FEvsMaskTerrain, ESPMode::ThreadSafe>(Mask, WorldSizeM, Settings);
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

	const double Ramp = FMath::Max(1.0, Settings.MountainRampM);
	constexpr double FarM = 1.0e6; // 海が無いときの距離の上限（補間で桁あふれしない大きさ）

	LandField.SetNumUninitialized(Width * Height);
	LakeField.SetNumUninitialized(Width * Height);
	MountainField.SetNumUninitialized(Width * Height);
	HighField.SetNumUninitialized(Width * Height);
	SeaDistField.SetNumUninitialized(Width * Height);
	for (int32 Index = 0; Index < Width * Height; ++Index)
	{
		const C K = static_cast<C>(InMask.Classes[Index]);
		double Land = Settings.PlainHeightM;
		double Mountain = 0.0;
		double High = 0.0;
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
			// 山の分は、問い合わせのときに尾根の筋（0.65〜1 倍）を掛ける（G1 と同じ。頂上を平らにしない。DEC-118）。
			Mountain = Settings.MountainPeakM * EvsMapSmoothStep01(DistToNonMountain[Index] * CellM / Ramp);
			if (K == C::HighMountain)
			{
				High = Settings.HighExtraM * EvsMapSmoothStep01(DistToNonHigh[Index] * CellM / Ramp);
			}
			break;
		default:
			break;
		}

		LandField[Index] = static_cast<float>(Land);
		LakeField[Index] = (K == C::Lake) ? 1.0f : 0.0f;
		MountainField[Index] = static_cast<float>(Mountain);
		HighField[Index] = static_cast<float>(High);
		SeaDistField[Index] = (K == C::Sea) ? 0.0f : static_cast<float>(FMath::Min(DistToSea[Index] * CellM, FarM));
	}
}

double FEvsMaskTerrain::Fbm(double X, double Y, double WavelengthM, int32 Octaves, uint64 Layer) const
{
	const FVector2D N = NoisePoint(X, Y);
	double Sum = 0.0;
	double Norm = 0.0;
	double Amplitude = 1.0;
	double Wavelength = WavelengthM;
	for (int32 Octave = 0; Octave < Octaves; ++Octave)
	{
		// 段ごとに別の層（種の混ぜ方）を使う。
		Sum += NoiseSampler.NoiseValue(N.X, N.Y, Wavelength, Layer + static_cast<uint64>(Octave)) * Amplitude;
		Norm += Amplitude;
		Amplitude *= 0.5;
		Wavelength *= 0.5;
	}
	return Norm > 0.0 ? Sum / Norm : 0.0;
}

bool FEvsMaskTerrain::IsBlockedWaterAt(double X, double Y, double GroundM) const
{
	return GroundM <= Settings.SeaLevelM - WaterBlockDepthM || (GroundM <= LakeWaterLevelM() - WaterBlockDepthM && IsLakeAt(X, Y));
}

bool FEvsMaskTerrain::IsLakeAt(double InX, double InY) const
{
	if (Width <= 0 || Height <= 0 || LakeField.Num() != Width * Height)
	{
		return false;
	}
	double X = InX;
	double Y = InY;
	WarpPoint(InX, InY, X, Y);
	return Bilinear(LakeField, X, Y) >= 0.5;
}

double FEvsMaskTerrain::SeaDistanceM(double InX, double InY) const
{
	if (Width <= 0 || Height <= 0 || SeaDistField.Num() != Width * Height)
	{
		return 1.0e6;
	}
	double X = InX;
	double Y = InY;
	WarpPoint(InX, InY, X, Y);
	return Bilinear(SeaDistField, X, Y);
}

bool FEvsMaskTerrain::IsMountainAt(double InX, double InY) const
{
	if (Width <= 0 || Height <= 0 || MountainField.Num() != Width * Height)
	{
		return false;
	}
	double X = InX;
	double Y = InY;
	WarpPoint(InX, InY, X, Y);
	return Bilinear(MountainField, X, Y) > 0.0;
}

void FEvsMaskTerrain::WarpPoint(double X, double Y, double& OutX, double& OutY) const
{
	OutX = X;
	OutY = Y;
	if (Settings.WarpAmplitudeM != 0.0)
	{
		// 3 段重ね（波長 W、W/2、W/4）。X と Y で別のノイズを使う。ずれは最大でおよそ WarpAmplitudeM。
		OutX += Settings.WarpAmplitudeM * Fbm(X, Y, Settings.WarpWavelengthM, 3, 2000);
		OutY += Settings.WarpAmplitudeM * Fbm(X, Y, Settings.WarpWavelengthM, 3, 2100);
	}
}

double FEvsMaskTerrain::Bilinear(const TArray<float>& Field, double X, double Y) const
{
	// 座標は +X が北、+Y が東（仕様書 M1-01）。画像の行 0 が北の端、列 0 が西の端。
	// 画素 (px, py) の中心は X（北）= Size/2 - (py + 0.5) * Cell、Y（東）= (px + 0.5) * Cell - Size/2。
	const double U = FMath::Clamp((Y + WorldSizeM * 0.5) / CellM - 0.5, 0.0, static_cast<double>(Width - 1));
	const double V = FMath::Clamp((WorldSizeM * 0.5 - X) / CellM - 0.5, 0.0, static_cast<double>(Height - 1));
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

double FEvsMaskTerrain::HeightM(double InX, double InY) const
{
	const double SeaFloor = Settings.SeaLevelM - Settings.SeaDepthM;
	if (Width <= 0 || Height <= 0)
	{
		return SeaFloor; // 空の画像からは作れない。海として返す。
	}

	// 分類の表は、ゆがめた位置で読む。輪郭が画素の形でなく、入り江と岬になる。
	double X = InX;
	double Y = InY;
	WarpPoint(InX, InY, X, Y);
	const FVector2D N = NoisePoint(X, Y);

	// 海岸の重み（海 0、海岸でなめらかに 1 へ）。距離に細かいノイズを足して浜の形を崩す。
	// 足す量は、海に近いほど小さくして（海の画素の中では 0）、海の中が持ち上がらないようにする。
	double SeaDist = Bilinear(SeaDistField, X, Y);
	if (Settings.CoastNoiseM > 0.0 && SeaDist > 0.0)
	{
		const double Fade = EvsMapSmoothStep01(SeaDist / Settings.CoastNoiseM);
		SeaDist = FMath::Max(0.0, SeaDist + Settings.CoastNoiseM * Fbm(X, Y, Settings.CoastNoiseWavelengthM, 2, 3000) * Fade);
	}
	const double CoastWeight = EvsMapSmoothStep01(SeaDist / FMath::Max(1.0e-6, Settings.CoastWidthM));

	const double Land = Bilinear(LandField, X, Y);
	double Result = SeaFloor + (Land - SeaFloor) * CoastWeight;
	const double Mountain = Bilinear(MountainField, X, Y) * CoastWeight;
	const double High = Bilinear(HighField, X, Y) * CoastWeight;
	if (Mountain > 0.0 || High > 0.0)
	{
		// 尾根の筋で、山の高さを頂上の 0.65〜1 倍の間で変える（G1 と同じ式）。
		double Factor = 0.65 + 0.35 * NoiseSampler.RidgeValue(N.X, N.Y);
		if (Settings.ValleyDepthFraction > 0.0 && Settings.MountainPeakM > 0.0)
		{
			// 谷：|ノイズ| が 0 に近い筋を谷とし、山の高さを最大 ValleyDepthFraction だけ下げる。
			// 山が高い所ほど深く刻む（山の高さの割合を掛ける）。掛ける数は 1 以下なので、刻んで高くなることはない。
			const double Channel = 1.0 - EvsMapSmoothStep01(FMath::Abs(NoiseSampler.NoiseValue(N.X, N.Y, Settings.ValleyWavelengthM, 4000)) / 0.6);
			const double Share = FMath::Clamp(Mountain / Settings.MountainPeakM, 0.0, 1.0);
			Factor *= 1.0 - FMath::Clamp(Settings.ValleyDepthFraction, 0.0, 1.0) * Channel * Share;
		}
		Result += (Mountain + High) * Factor;
	}
	if (Settings.NoiseAmplitudeM != 0.0)
	{
		// 小さな凹凸は、山の中ほど大きくする（G1 と同じく最大 3 倍）。
		const double MountainMask = Settings.MountainPeakM > 0.0 ? FMath::Clamp(Mountain / Settings.MountainPeakM, 0.0, 1.0) : 0.0;
		Result += NoiseSampler.BaseHeight(N.X, N.Y) * CoastWeight * (1.0 + 2.0 * MountainMask);
	}
	return Result;
}
