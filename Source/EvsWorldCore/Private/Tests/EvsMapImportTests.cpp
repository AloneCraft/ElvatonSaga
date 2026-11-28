#include "Misc/AutomationTest.h"
#include "EvsMapImport.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsMapImportTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	using C = EEvsTerrainClass;

	FColor Rgb3(int32 R, int32 G, int32 B)
	{
		return FColor(static_cast<uint8>(R), static_cast<uint8>(G), static_cast<uint8>(B), 255);
	}

	FColor Rgb(uint32 Value)
	{
		return Rgb3(static_cast<int32>((Value >> 16) & 255), static_cast<int32>((Value >> 8) & 255), static_cast<int32>(Value & 255));
	}

	// 全体を 1 色で塗った Size × Size の画像。
	TArray<FColor> FilledImage(int32 Size, const FColor& Color)
	{
		TArray<FColor> Pixels;
		Pixels.Init(Color, Size * Size);
		return Pixels;
	}

	void FillRect(TArray<FColor>& Pixels, int32 Size, int32 X0, int32 Y0, int32 X1, int32 Y1, const FColor& Color)
	{
		for (int32 Y = Y0; Y <= Y1; ++Y)
		{
			for (int32 X = X0; X <= X1; ++X)
			{
				Pixels[Y * Size + X] = Color;
			}
		}
	}

	void FillMaskRect(FEvsTerrainMask& Mask, int32 X0, int32 Y0, int32 X1, int32 Y1, EEvsTerrainClass Value)
	{
		for (int32 Y = Y0; Y <= Y1; ++Y)
		{
			for (int32 X = X0; X <= X1; ++X)
			{
				Mask.Set(X, Y, Value);
			}
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMapImportClassifyTest, "Evs.Core.MapImport.Classify", EvsMapImportTestFlags)
bool FEvsMapImportClassifyTest::RunTest(const FString& Parameters)
{
	const EvsMapImport::FPalette Palette = EvsMapImport::DefaultPalette();
	TestTrue(TEXT("代表の色の表が空でない"), Palette.Num() > 0);

	// 代表の色そのものは、その分類になる。ただし R・G・B がどれも 24 未満の黒に近い色（0x071300）は Unknown になる規則。
	bool bAllOwn = true;
	for (const TPair<EEvsTerrainClass, FColor>& P : Palette)
	{
		const FColor& Color = P.Value;
		if (Color.R < 24 && Color.G < 24 && Color.B < 24)
		{
			continue;
		}
		const TArray<FColor> One = {Color};
		bAllOwn &= (EvsMapImport::Classify(One, 1, 1, Palette).Get(0, 0) == P.Key);
	}
	TestTrue(TEXT("代表の色そのものは、その分類になる"), bAllOwn);

	auto ClassOf = [&Palette](const FColor& Color)
	{
		const TArray<FColor> One = {Color};
		return EvsMapImport::Classify(One, 1, 1, Palette).Get(0, 0);
	};
	TestTrue(TEXT("黒は Unknown"), ClassOf(Rgb3(0, 0, 0)) == C::Unknown);
	TestTrue(TEXT("R・G・B がどれも 23 は Unknown"), ClassOf(Rgb3(23, 23, 23)) == C::Unknown);
	TestTrue(TEXT("1 つでも 24 以上なら黒ではない"), ClassOf(Rgb3(24, 0, 0)) != C::Unknown);
	TestTrue(TEXT("青に近い色は海"), ClassOf(Rgb3(0x3D + 3, 0x3D + 3, 0xFF - 3)) == C::Sea);
	TestTrue(TEXT("緑に近い色は平地"), ClassOf(Rgb3(0x50 - 2, 0xA0 + 3, 0x00 + 2)) == C::Plain);
	TestTrue(TEXT("黄に近い色は砂地"), ClassOf(Rgb3(0xD9 - 3, 0xC3 + 2, 0x1E + 3)) == C::Sand);
	TestTrue(TEXT("白に近い色は札"), ClassOf(Rgb3(250, 252, 255)) == C::Label);

	// 1 画素だけの別の色は、多数決で消える。1 画素だけの道（隣に道がない）も消える。道の線と札は消えない。
	constexpr int32 Size = 32;
	TArray<FColor> Pixels = FilledImage(Size, Rgb(0x50A000));
	Pixels[10 * Size + 10] = Rgb(0x3D3DFF); // 平地の中の海 1 画素
	Pixels[20 * Size + 20] = Rgb(0x877E3C); // 道 1 画素（隣に道がない）
	Pixels[25 * Size + 10] = Rgb(0x877E3C); // 道の線 3 画素
	Pixels[25 * Size + 11] = Rgb(0x877E3C);
	Pixels[25 * Size + 12] = Rgb(0x877E3C);
	Pixels[5 * Size + 5] = Rgb(0xFFFFFF);   // 札 1 画素
	Pixels[28 * Size + 3] = Rgb3(0, 0, 0); // 黒 1 画素
	FEvsTerrainMask Mask = EvsMapImport::Classify(Pixels, Size, Size, Palette);
	TestEqual(TEXT("多数決の前：海が 1 画素ある"), EvsMapImport::CountClasses(Mask)[static_cast<int32>(C::Sea)], 1);
	TestEqual(TEXT("多数決の前：Unknown が 1 画素ある"), EvsMapImport::CountClasses(Mask)[static_cast<int32>(C::Unknown)], 1);

	EvsMapImport::MajorityFilter(Mask, 2);
	const TArray<int32> After = EvsMapImport::CountClasses(Mask);
	TestEqual(TEXT("多数決の後：1 画素の海は消える"), After[static_cast<int32>(C::Sea)], 0);
	TestEqual(TEXT("多数決の後：1 画素の Unknown は消える"), After[static_cast<int32>(C::Unknown)], 0);
	TestEqual(TEXT("多数決の後：道の線（3 画素）は残り、1 画素だけの道は消える"), After[static_cast<int32>(C::Road)], 3);
	TestTrue(TEXT("1 画素だけの道は周りの平地になる"), Mask.Get(20, 20) == C::Plain);
	TestEqual(TEXT("多数決の後：札は残る"), After[static_cast<int32>(C::Label)], 1);
	TestTrue(TEXT("消えた画素は周りの平地になる"), Mask.Get(10, 10) == C::Plain && Mask.Get(3, 28) == C::Plain);
	TestEqual(TEXT("画素の数は変わらない"), After[static_cast<int32>(C::Plain)] + 4, Size * Size);

	// 票がない（周りが道と札だけ）の画素は Unknown になる。
	FEvsTerrainMask Isolated;
	Isolated.Init(3, 3, C::Road);
	Isolated.Set(1, 1, C::Plain);
	EvsMapImport::MajorityFilter(Isolated, 1);
	TestTrue(TEXT("票が無ければ Unknown ではなく自分の票で決まる（自分は Plain に投票する）"), Isolated.Get(1, 1) == C::Plain);
	Isolated.Set(1, 1, C::Unknown);
	EvsMapImport::MajorityFilter(Isolated, 1);
	TestTrue(TEXT("周りが道だけの Unknown は Unknown のまま"), Isolated.Get(1, 1) == C::Unknown);

	// その場で書き換えない：1 本の線（幅 1）が両側の多数で決まり、走査の順序に依らない。
	FEvsTerrainMask Stripe;
	Stripe.Init(8, 8, C::Plain);
	FillMaskRect(Stripe, 0, 3, 7, 3, C::Forest);
	FEvsTerrainMask Stripe2 = Stripe;
	EvsMapImport::MajorityFilter(Stripe, 1);
	EvsMapImport::MajorityFilter(Stripe2, 1);
	TestTrue(TEXT("同じ入力から同じ結果"), Stripe.Classes == Stripe2.Classes);
	TestTrue(TEXT("幅 1 の線は消える"), EvsMapImport::CountClasses(Stripe)[static_cast<int32>(C::Forest)] == 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMapImportLabelsTest, "Evs.Core.MapImport.Labels", EvsMapImportTestFlags)
bool FEvsMapImportLabelsTest::RunTest(const FString& Parameters)
{
	const EvsMapImport::FPalette Palette = EvsMapImport::DefaultPalette();
	constexpr int32 Size = 32;
	const FColor White = Rgb(0xFFFFFF);

	TArray<FColor> Pixels = FilledImage(Size, Rgb(0x50A000));
	FillRect(Pixels, Size, 4, 4, 11, 11, White);   // A：8×8、中心 (7,7)
	FillRect(Pixels, Size, 20, 4, 27, 11, White);  // B：8×8、中心 (23,7)
	FillRect(Pixels, Size, 12, 18, 19, 25, White); // C：8×8、中心 (15,21)
	FillRect(Pixels, Size, 28, 28, 29, 29, White); // 2×2 の点：札にしない
	const FEvsTerrainMask Mask = EvsMapImport::Classify(Pixels, Size, Size, Palette);

	const TArray<FEvsMapLabel> Labels = EvsMapImport::FindLabels(Mask);
	TestEqual(TEXT("札は 3 つ（小さな点は札にしない）"), Labels.Num(), 3);
	if (Labels.Num() == 3)
	{
		TestTrue(TEXT("1 つ目の外接矩形"), Labels[0].Rect == FIntRect(4, 4, 12, 12));
		TestTrue(TEXT("1 つ目の中心"), Labels[0].Center == FIntPoint(7, 7));
		TestTrue(TEXT("2 つ目（同じ Y なら X の小さい順）"), Labels[1].Center == FIntPoint(23, 7) && Labels[1].Rect == FIntRect(20, 4, 28, 12));
		TestTrue(TEXT("3 つ目"), Labels[2].Center == FIntPoint(15, 21) && Labels[2].Rect == FIntRect(12, 18, 20, 26));
	}

	const TArray<FEvsMapLabel> Again = EvsMapImport::FindLabels(Mask);
	bool bSame = (Again.Num() == Labels.Num());
	for (int32 Index = 0; bSame && Index < Labels.Num(); ++Index)
	{
		bSame &= (Again[Index].Rect == Labels[Index].Rect && Again[Index].Center == Labels[Index].Center);
	}
	TestTrue(TEXT("並びが一意（同じ入力から同じ並び）"), bSame);

	TestEqual(TEXT("大きさの下限を 2 にすると点も札になる"), EvsMapImport::FindLabels(Mask, 2, 48).Num(), 4);
	TestEqual(TEXT("大きさの上限を 7 にすると 8×8 は札にならない"), EvsMapImport::FindLabels(Mask, 2, 7).Num(), 1);

	// 4 近傍のつながり：斜めだけでつながる画素は別の札として数える。
	FEvsTerrainMask Diagonal;
	Diagonal.Init(16, 16, C::Plain);
	FillMaskRect(Diagonal, 0, 0, 5, 5, C::Label);
	FillMaskRect(Diagonal, 6, 6, 11, 11, C::Label);
	TestEqual(TEXT("斜めにだけ接する 2 つの四角は別の札"), EvsMapImport::FindLabels(Diagonal).Num(), 2);

	// 札と Unknown を、周りの地形で埋める。道は残す。
	TArray<FColor> Pixels2 = FilledImage(Size, Rgb(0x50A000));
	FillRect(Pixels2, Size, 16, 0, 31, 31, Rgb(0x408100)); // 右半分は森
	FillRect(Pixels2, Size, 4, 4, 11, 11, White);          // 平地の中の札
	FillRect(Pixels2, Size, 14, 20, 17, 23, White);        // 平地と森の境目の札
	Pixels2[28 * Size + 3] = Rgb3(0, 0, 0);         // Unknown
	FillRect(Pixels2, Size, 0, 16, 7, 16, Rgb(0x877E3C));  // 道
	FEvsTerrainMask Mask2 = EvsMapImport::Classify(Pixels2, Size, Size, Palette);
	const TArray<int32> Before = EvsMapImport::CountClasses(Mask2);
	TestTrue(TEXT("埋める前は札と Unknown がある"), Before[static_cast<int32>(C::Label)] > 0 && Before[static_cast<int32>(C::Unknown)] > 0);
	EvsMapImport::FillLabels(Mask2);
	const TArray<int32> After = EvsMapImport::CountClasses(Mask2);
	TestEqual(TEXT("埋めた後は札が残らない"), After[static_cast<int32>(C::Label)], 0);
	TestEqual(TEXT("埋めた後は Unknown が残らない"), After[static_cast<int32>(C::Unknown)], 0);
	TestEqual(TEXT("道は残る"), After[static_cast<int32>(C::Road)], Before[static_cast<int32>(C::Road)]);
	TestTrue(TEXT("平地の中の札は平地になる"), Mask2.Get(7, 7) == C::Plain && Mask2.Get(4, 4) == C::Plain);
	TestTrue(TEXT("境目の札は、平地か森のどちらかになる"), Mask2.Get(15, 21) == C::Plain || Mask2.Get(15, 21) == C::Forest);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMapImportHeightTest, "Evs.Core.MapImport.Height", EvsMapImportTestFlags)
bool FEvsMapImportHeightTest::RunTest(const FString& Parameters)
{
	// 32×32 画素、一辺 3200m（1 画素 100m）。
	//   海：列 0〜3（西）／山：列 10〜29・行 2〜21（北東寄り）／高い山：その中の列 17〜22・行 9〜14／他は平地
	constexpr int32 Size = 32;
	constexpr double WorldSizeM = 3200.0;
	FEvsTerrainMask Mask;
	Mask.Init(Size, Size, C::Plain);
	FillMaskRect(Mask, 0, 0, 3, Size - 1, C::Sea);
	FillMaskRect(Mask, 10, 2, 29, 21, C::Mountain);
	FillMaskRect(Mask, 17, 9, 22, 14, C::HighMountain);

	FEvsMaskTerrainSettings Settings;
	Settings.NoiseAmplitudeM = 0.0; // 形を確かめるときは凹凸を足さない
	Settings.MountainRampM = 250.0;
	Settings.CoastWidthM = 300.0;
	// この試験は画素どおりの形を確かめるので、自然なゆがみ（DEC-119）は切る。ゆがみの試験は Evs.Core.MapImport.Natural。
	Settings.WarpAmplitudeM = 0.0;
	Settings.CoastNoiseM = 0.0;
	Settings.ValleyDepthFraction = 0.0;
	const FEvsMaskTerrain Terrain(Mask, WorldSizeM, Settings);
	// 世界の座標は +X が北、+Y が東。この試験は (東, 北) の順で書くので、入れ替えて渡す。
	auto HeightEN = [&Terrain](double East, double North) { return Terrain.HeightM(North, East); };

	// 画素 (px, py) の中心の世界座標：東 = (px + 0.5) * 100 - 1600、北 = 1600 - (py + 0.5) * 100
	auto WorldX = [](int32 Px) { return (Px + 0.5) * 100.0 - 1600.0; };
	auto WorldY = [](int32 Py) { return 1600.0 - (Py + 0.5) * 100.0; };

	const double SeaH = HeightEN(WorldX(1), WorldY(16));
	const double PlainH = HeightEN(WorldX(8), WorldY(28));
	const double MountainH = HeightEN(WorldX(13), WorldY(11));
	const double HighH = HeightEN(WorldX(19), WorldY(11));
	TestTrue(TEXT("海は SeaLevelM より低い"), SeaH < Settings.SeaLevelM);
	TestTrue(TEXT("海の高さは SeaLevelM - SeaDepthM"), FMath::IsNearlyEqual(SeaH, Settings.SeaLevelM - Settings.SeaDepthM, 0.01));
	TestTrue(TEXT("平地は PlainHeightM 付近"), FMath::IsNearlyEqual(PlainH, Settings.PlainHeightM, 0.5));
	TestTrue(TEXT("山の真ん中は平地より十分高い"), MountainH > PlainH + 300.0);
	// 山の高さは、尾根の筋で頂上の 0.65〜1 倍の間になる（頂上が平らにならない。DEC-118）。
	TestTrue(FString::Printf(TEXT("山の真ん中は、平地 + 420m の 0.65〜1 倍（%.0fm）"), MountainH), MountainH >= Settings.PlainHeightM + 0.65 * Settings.MountainPeakM - 1.0 && MountainH <= Settings.PlainHeightM + Settings.MountainPeakM + 1.0);
	TestTrue(FString::Printf(TEXT("高い山の真ん中は、平地 + (420 + 200)m の 0.65〜1 倍（%.0fm）"), HighH), HighH >= Settings.PlainHeightM + 0.65 * (Settings.MountainPeakM + Settings.HighExtraM) - 1.0 && HighH <= Settings.PlainHeightM + Settings.MountainPeakM + Settings.HighExtraM + 1.0);
	// 尾根の筋で、山の中の高さは場所ごとに変わる（平らな台地にならない）。
	double MinTop = 1.0e9;
	double MaxTop = -1.0e9;
	for (int32 Px = 12; Px <= 15; ++Px)
	{
		for (int32 Py = 4; Py <= 19; ++Py)
		{
			const double H = HeightEN(WorldX(Px), WorldY(Py));
			MinTop = FMath::Min(MinTop, H);
			MaxTop = FMath::Max(MaxTop, H);
		}
	}
	TestTrue(FString::Printf(TEXT("山の中の高さは場所ごとに変わる（%.0f〜%.0fm）"), MinTop, MaxTop), MaxTop - MinTop > 20.0);

	// 向き：画像の上が北（+X）、右が東（+Y）。山は画像の上寄り・右寄りにあるので、北・東の側が高い。
	TestTrue(TEXT("北の山は高い"), HeightEN(WorldX(19), WorldY(11)) > 300.0 && WorldY(11) > 0.0);
	TestTrue(TEXT("南の同じ東西の位置は平地"), HeightEN(WorldX(19), WorldY(28)) < 60.0);
	TestTrue(TEXT("西の海は東の座標が負の側"), WorldX(1) < 0.0);

	// 海岸はなめらか：海から陸へ 1m おきに歩いて、高さが単調に上がり、隣との差が小さい。
	double Previous = HeightEN(-1500.0, WorldY(16));
	double MaxStep = 0.0;
	bool bMonotonic = true;
	for (int32 Step = 1; Step <= 500; ++Step)
	{
		const double H = HeightEN(-1500.0 + Step, WorldY(16));
		MaxStep = FMath::Max(MaxStep, FMath::Abs(H - Previous));
		bMonotonic &= (H >= Previous - 1.0e-9);
		Previous = H;
	}
	TestTrue(TEXT("海岸は 1m あたりの高さの差が 0.5m 未満"), MaxStep < 0.5);
	TestTrue(TEXT("海から陸へ向かって高さが下がらない"), bMonotonic);
	TestTrue(TEXT("海岸のすぐ陸側は、平地より低く海より高い"), HeightEN(WorldX(4), WorldY(16)) > SeaH && HeightEN(WorldX(4), WorldY(16)) < PlainH);

	// 山の縁もなめらか：山の縁から中へ 1m おきに歩く。
	double MaxMountainStep = 0.0;
	double PrevM = HeightEN(-600.0, WorldY(11));
	for (int32 Step = 1; Step <= 600; ++Step)
	{
		const double H = HeightEN(-600.0 + Step, WorldY(11));
		MaxMountainStep = FMath::Max(MaxMountainStep, FMath::Abs(H - PrevM));
		PrevM = H;
	}
	TestTrue(FString::Printf(TEXT("山の斜面は 1m あたりの高さの差が 4m 未満（%.2fm）"), MaxMountainStep), MaxMountainStep < 4.0);

	// 湖・砂地・世界の外。
	FEvsTerrainMask Misc;
	Misc.Init(8, 8, C::Plain);
	FillMaskRect(Misc, 0, 0, 3, 7, C::Lake);
	FillMaskRect(Misc, 4, 0, 7, 7, C::Sand);
	FEvsMaskTerrainSettings MiscSettings;
	MiscSettings.NoiseAmplitudeM = 0.0;
	MiscSettings.WarpAmplitudeM = 0.0;
	MiscSettings.CoastNoiseM = 0.0;
	MiscSettings.ValleyDepthFraction = 0.0;
	const FEvsMaskTerrain MiscTerrain(Misc, 800.0, MiscSettings);
	auto MiscHeightEN = [&MiscTerrain](double East, double North) { return MiscTerrain.HeightM(North, East); };
	TestTrue(TEXT("湖は PlainHeightM - LakeDepthM"), FMath::IsNearlyEqual(MiscHeightEN(-350.0, 0.0), MiscSettings.PlainHeightM - MiscSettings.LakeDepthM, 0.01));
	TestTrue(TEXT("砂地は SandHeightM"), FMath::IsNearlyEqual(MiscHeightEN(350.0, 0.0), MiscSettings.SandHeightM, 0.01));
	TestTrue(TEXT("世界の外は端の値"), FMath::IsNearlyEqual(MiscHeightEN(5000.0, 0.0), MiscHeightEN(399.0, 0.0), 0.5));

	// 同じ入力から同じ高さ。種を変えると凹凸が変わる。
	FEvsMaskTerrainSettings Noisy;
	Noisy.Seed = 20261128;
	Noisy.WarpAmplitudeM = 0.0;
	Noisy.CoastNoiseM = 0.0;
	Noisy.ValleyDepthFraction = 0.0;
	const FEvsMaskTerrain NoisyA(Mask, WorldSizeM, Noisy);
	const FEvsMaskTerrain NoisyB(Mask, WorldSizeM, Noisy);
	Noisy.Seed = 20261129;
	const FEvsMaskTerrain NoisyC(Mask, WorldSizeM, Noisy);
	bool bSame = true;
	bool bSeaFlat = true;
	bool bSeedDiffers = false;
	for (int32 Index = 0; Index < 500; ++Index)
	{
		const double X = -1500.0 + (Index * 37) % 3000;
		const double Y = -1500.0 + (Index * 91) % 3000;
		const double HA = NoisyA.HeightM(X, Y);
		bSame &= (HA == NoisyB.HeightM(X, Y));
		bSeedDiffers |= (HA != NoisyC.HeightM(X, Y));
		if (Y < -1450.0)
		{
			bSeaFlat &= FMath::IsNearlyEqual(HA, -20.0, 0.01); // 海（西＝東の座標が負の側）の中は凹凸を足さない
		}
	}
	TestTrue(TEXT("同じ入力から同じ高さ"), bSame);
	TestTrue(TEXT("種を変えると高さが変わる"), bSeedDiffers);
	TestTrue(TEXT("海の中には凹凸を足さない"), bSeaFlat);
	const double NoisyPlain = NoisyA.HeightM(WorldY(28), WorldX(8));
	TestTrue(TEXT("凹凸を足しても平地は PlainHeightM から 10m 以内"), FMath::Abs(NoisyPlain - Noisy.PlainHeightM) < 10.0);

	return true;
}

// 自然なゆがみ（輪郭のゆがみ・海岸の細かいノイズ・谷。決定記録 DEC-119）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMapImportNaturalTest, "Evs.Core.MapImport.Natural", EvsMapImportTestFlags)
bool FEvsMapImportNaturalTest::RunTest(const FString& Parameters)
{
	// 64×64 画素、一辺 6400m（1 画素 100m）。
	//   海：列 0〜19（西。海岸は東 -1200m のまっすぐな線）／山：列 36〜60・行 8〜55／他は平地
	constexpr int32 Size = 64;
	constexpr double WorldSizeM = 6400.0;
	FEvsTerrainMask Mask;
	Mask.Init(Size, Size, C::Plain);
	FillMaskRect(Mask, 0, 0, 19, Size - 1, C::Sea);
	FillMaskRect(Mask, 36, 8, 60, 55, C::Mountain);

	// 形の確認には、小さな凹凸は足さない。
	FEvsMaskTerrainSettings Straight;
	Straight.NoiseAmplitudeM = 0.0;
	Straight.WarpAmplitudeM = 0.0;
	Straight.CoastNoiseM = 0.0;
	Straight.ValleyDepthFraction = 0.0;
	FEvsMaskTerrainSettings Natural = Straight;
	Natural.WarpAmplitudeM = 200.0;
	Natural.CoastNoiseM = 20.0;
	Natural.ValleyDepthFraction = 0.25;
	const FEvsMaskTerrain StraightTerrain(Mask, WorldSizeM, Straight);
	const FEvsMaskTerrain NaturalTerrain(Mask, WorldSizeM, Natural);
	// 世界の座標は +X が北、+Y が東。この試験は (東, 北) の順で書く。
	auto HeightEN = [](const FEvsMaskTerrain& T, double East, double North) { return T.HeightM(North, East); };

	// 1. 海岸線：北の位置ごとに、東へ歩いて高さが海面を越える所（海岸）を探し、その東の位置のばらつきを見る。
	auto CoastSpread = [&HeightEN](const FEvsMaskTerrain& T, const FEvsMaskTerrainSettings& S, int32& OutFound)
	{
		double MinEast = 1.0e9;
		double MaxEast = -1.0e9;
		OutFound = 0;
		for (double North = -1500.0; North <= 1500.0; North += 75.0)
		{
			for (double East = -2400.0; East <= 0.0; East += 2.0)
			{
				if (HeightEN(T, East, North) > S.SeaLevelM)
				{
					MinEast = FMath::Min(MinEast, East);
					MaxEast = FMath::Max(MaxEast, East);
					++OutFound;
					break;
				}
			}
		}
		return OutFound > 0 ? MaxEast - MinEast : 0.0;
	};
	int32 FoundStraight = 0;
	int32 FoundNatural = 0;
	const double SpreadStraight = CoastSpread(StraightTerrain, Straight, FoundStraight);
	const double SpreadNatural = CoastSpread(NaturalTerrain, Natural, FoundNatural);
	TestEqual(TEXT("ゆがめない海岸は、どの北の位置でも見つかる"), FoundStraight, 41);
	TestEqual(TEXT("ゆがめた海岸も、どの北の位置でも見つかる"), FoundNatural, 41);
	TestTrue(FString::Printf(TEXT("ゆがめない海岸はまっすぐ（東西のばらつき %.0fm）"), SpreadStraight), SpreadStraight <= 6.0);
	TestTrue(FString::Printf(TEXT("ゆがめた海岸はまっすぐでない（東西のばらつき %.0fm、40m 以上）"), SpreadNatural), SpreadNatural >= 40.0);
	TestTrue(FString::Printf(TEXT("ゆがめた海岸のずれは数百 m 以内（%.0fm、700m 未満）"), SpreadNatural), SpreadNatural < 700.0);

	// 2. 大きな形：海岸から 1km 以上離れた海は海面より低く、山の真ん中は平地より十分高い。
	// 海岸は東 -1200m 付近（ゆがみで ±数百 m）。東 -3100〜-2500m は 1.3km 以上離れている。
	bool bSeaLow = true;
	double MaxSea = -1.0e9;
	for (double East = -3100.0; East <= -2500.0; East += 100.0)
	{
		for (double North = -3100.0; North <= 3100.0; North += 200.0)
		{
			const double H = HeightEN(NaturalTerrain, East, North);
			MaxSea = FMath::Max(MaxSea, H);
			bSeaLow &= (H < Natural.SeaLevelM);
		}
	}
	TestTrue(FString::Printf(TEXT("海岸から 1km 以上離れた海は海面より低い（最大 %.1fm）"), MaxSea), bSeaLow);
	// 山は東 400〜2900m・北 -2400〜2400m。真ん中あたり（縁から 1km 以上）を見る。
	// 谷で最大 25%、尾根の筋で 0.65 倍まで下がるので、頂上の 0.65 × 0.75 ≒ 0.49 倍は残る（約 205m。余裕を見て 150m）。
	double MinMountain = 1.0e9;
	for (double East = 1400.0; East <= 1900.0; East += 100.0)
	{
		for (double North = -1000.0; North <= 1000.0; North += 100.0)
		{
			MinMountain = FMath::Min(MinMountain, HeightEN(NaturalTerrain, East, North));
		}
	}
	TestTrue(FString::Printf(TEXT("山の真ん中は平地より 150m 以上高い（最低 %.0fm）"), MinMountain), MinMountain > Natural.PlainHeightM + 150.0);

	// 3. 同じ入力から同じ高さ。種を変えると変わる（小さな凹凸も含めた既定の設定で）。
	FEvsMaskTerrainSettings Defaults;
	Defaults.Seed = 4242;
	const FEvsMaskTerrain DefaultsA(Mask, WorldSizeM, Defaults);
	const FEvsMaskTerrain DefaultsB(Mask, WorldSizeM, Defaults);
	Defaults.Seed = 4243;
	const FEvsMaskTerrain DefaultsC(Mask, WorldSizeM, Defaults);
	bool bSame = true;
	int32 DifferCount = 0;
	for (int32 Index = 0; Index < 400; ++Index)
	{
		const double X = -3000.0 + (Index * 53) % 6000;
		const double Y = -3000.0 + (Index * 97) % 6000;
		const double HA = DefaultsA.HeightM(X, Y);
		bSame &= (HA == DefaultsB.HeightM(X, Y));
		if (HA != DefaultsC.HeightM(X, Y)) { ++DifferCount; }
	}
	TestTrue(TEXT("同じ入力から同じ高さ"), bSame);
	TestTrue(FString::Printf(TEXT("種を変えると高さが変わる（%d / 400 点）"), DifferCount), DifferCount > 100);

	// 4. 谷：山の中の高さのばらつきが増え、どの点も刻まないときより高くならない（山の高さの最大も超えない）。
	FEvsMaskTerrainSettings NoValley = Natural;
	NoValley.ValleyDepthFraction = 0.0;
	const FEvsMaskTerrain NoValleyTerrain(Mask, WorldSizeM, NoValley);
	double SumA = 0.0, SumSqA = 0.0, SumB = 0.0, SumSqB = 0.0, MaxA = -1.0e9, MaxB = -1.0e9;
	bool bNeverHigher = true;
	int32 Count = 0;
	for (double East = 700.0; East <= 2600.0; East += 20.0)
	{
		for (double North = -2000.0; North <= 2000.0; North += 40.0)
		{
			const double WithValley = HeightEN(NaturalTerrain, East, North);
			const double Without = HeightEN(NoValleyTerrain, East, North);
			bNeverHigher &= (WithValley <= Without + 1.0e-9);
			SumA += Without; SumSqA += Without * Without; MaxA = FMath::Max(MaxA, Without);
			SumB += WithValley; SumSqB += WithValley * WithValley; MaxB = FMath::Max(MaxB, WithValley);
			++Count;
		}
	}
	const double VarA = SumSqA / Count - FMath::Square(SumA / Count);
	const double VarB = SumSqB / Count - FMath::Square(SumB / Count);
	TestTrue(TEXT("谷を刻んでも、どの点も刻まないときより高くならない"), bNeverHigher);
	TestTrue(FString::Printf(TEXT("谷の最大の高さは刻まないときを超えない（%.0fm <= %.0fm）"), MaxB, MaxA), MaxB <= MaxA + 1.0e-9);
	TestTrue(FString::Printf(TEXT("谷を刻むと山の高さのばらつきが増える（分散 %.0f -> %.0f）"), VarA, VarB), VarB > VarA);
	TestTrue(TEXT("谷を刻むと山の平均の高さが下がる"), SumB < SumA);

	// 5. 斜面が無限に急にならない：海から平地・山まで、1m おきに歩いて隣との差の最大を見る。
	// 理屈の上の上限：山の高さ（最大 620m）に、尾根の筋・谷・山の縁の傾きと、ゆがみで位置がずれる分（傾きが 1 + 約 2.6 倍まで）を掛けても、
	// 1m あたりおよそ 60m 以内。実際の傾きはこれよりずっと小さいので、余裕を見て 30m とする。
	double MaxStep = 0.0;
	for (const double North : {-1000.0, 0.0, 1000.0})
	{
		double Previous = HeightEN(NaturalTerrain, -3000.0, North);
		for (int32 Step = 1; Step <= 6000; ++Step)
		{
			const double H = HeightEN(NaturalTerrain, -3000.0 + Step, North);
			MaxStep = FMath::Max(MaxStep, FMath::Abs(H - Previous));
			Previous = H;
		}
	}
	TestTrue(FString::Printf(TEXT("1m おきの高さの差は 30m 未満（最大 %.2fm）"), MaxStep), MaxStep < 30.0);

	return true;
}

// アレンジ（DEC-124）：陸と島の並びと札の位置関係を残し、形を作り直す。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMapImportArrangeTest, "Evs.Core.MapImport.Arrange", EvsMapImportTestFlags)
bool FEvsMapImportArrangeTest::RunTest(const FString& Parameters)
{
	// 256 画素 × 8064m（1 画素 31.5m）。西に大陸（中に山脈・湖・砂地・森）、東に島。
	constexpr int32 Size = 256;
	constexpr double WorldM = 8064.0;
	FEvsTerrainMask Source;
	Source.Init(Size, Size, C::Sea);
	for (int32 Y = 0; Y < Size; ++Y)
	{
		for (int32 X = 0; X < Size; ++X)
		{
			const double DX = (X - 80) / 60.0, DY = (Y - 128) / 100.0;
			if (DX * DX + DY * DY <= 1.0)
			{
				C K = C::Plain;
				if (X >= 70 && X <= 84 && Y >= 60 && Y <= 200) { K = (X >= 75 && X <= 79) ? C::HighMountain : C::Mountain; }
				else if (X >= 40 && X <= 55 && Y >= 110 && Y <= 125) { K = C::Lake; }
				else if (X >= 95 && X <= 120 && Y >= 150 && Y <= 190) { K = C::Sand; }
				else if (X >= 30 && X <= 60 && Y >= 150 && Y <= 190) { K = C::Forest; }
				Source.Set(X, Y, K);
			}
			const double IX = (X - 200) / 30.0, IY = (Y - 70) / 30.0;
			if (IX * IX + IY * IY <= 1.0)
			{
				Source.Set(X, Y, C::Plain);
			}
		}
	}
	// 札：大陸の北、大陸の南、東の島。
	const TArray<FIntPoint> Labels = { FIntPoint(100, 60), FIntPoint(100, 200), FIntPoint(200, 70) };

	FEvsArrangeSettings Off;
	const FEvsArrangeResult Same = EvsMapImport::Arrange(Source, WorldM, Labels, Off);
	TestTrue(TEXT("混ぜ具合 0 なら画像のまま"), Same.Mask.Classes == Source.Classes && Same.LabelCenters == Labels);

	FEvsArrangeSettings Strong;
	Strong.Strength = 1.0;
	Strong.Seed = 7;
	const FEvsArrangeResult A = EvsMapImport::Arrange(Source, WorldM, Labels, Strong);
	const FEvsArrangeResult A2 = EvsMapImport::Arrange(Source, WorldM, Labels, Strong);
	TestTrue(TEXT("同じ種なら同じ結果"), A.Mask.Classes == A2.Mask.Classes && A.LabelCenters == A2.LabelCenters);
	FEvsArrangeSettings Other = Strong;
	Other.Seed = 8;
	const FEvsArrangeResult B = EvsMapImport::Arrange(Source, WorldM, Labels, Other);
	TestTrue(FString::Printf(TEXT("種を変えると別の形（重なり %.2f）"), EvsMapImport::LandOverlap(A.Mask, B.Mask)), EvsMapImport::LandOverlap(A.Mask, B.Mask) < 0.95);

	// 分類ごとの画素の数は元と同じ（陸の広さと、山・湖・砂地・森の割合を保つ）。
	TestTrue(TEXT("分類ごとの画素の数が元と同じ"), EvsMapImport::CountClasses(A.Mask) == EvsMapImport::CountClasses(Source));

	// 形は離れ、並びは残る。
	const double Overlap = A.LandOverlap;
	const double Coarse = EvsMapImport::CoarseLandCorrelation(Source, A.Mask, 8);
	TestTrue(FString::Printf(TEXT("陸の形は元と離れる（重なり %.2f が 0.9 未満）"), Overlap), Overlap < 0.9);
	TestTrue(FString::Printf(TEXT("陸はおおむね同じ所に残る（重なり %.2f が 0.3 以上）"), Overlap), Overlap >= 0.3);
	TestTrue(FString::Printf(TEXT("大まかな陸の並びは似ている（相関 %.2f が 0.5 以上）"), Coarse), Coarse >= 0.5);
	// 東の島は東に、西の大陸は西に残る（区画の陸の割合で見る）。
	auto LandIn = [](const FEvsTerrainMask& M, int32 X0, int32 X1)
	{
		int32 Count = 0;
		for (int32 Y = 0; Y < M.Height; ++Y)
		{
			for (int32 X = X0; X < X1; ++X)
			{
				Count += M.Get(X, Y) != C::Sea ? 1 : 0;
			}
		}
		return Count;
	};
	TestTrue(TEXT("東の端（列 170〜256）に陸がある（島が残る）"), LandIn(A.Mask, 170, 256) > 0);
	TestTrue(TEXT("陸の多くは西半分にある"), LandIn(A.Mask, 0, 128) > 2 * LandIn(A.Mask, 128, 256));

	// 札は平らな陸の上にあり、東西・南北の順が保たれる。
	for (int32 I = 0; I < Labels.Num(); ++I)
	{
		const C K = A.Mask.Get(A.LabelCenters[I].X, A.LabelCenters[I].Y);
		TestTrue(FString::Printf(TEXT("札 %d は平地・森・砂地の上（%d）"), I + 1, static_cast<int32>(K)), K == C::Plain || K == C::Forest || K == C::Sand);
	}
	TestTrue(TEXT("北の札は南の札より北"), A.LabelCenters[0].Y < A.LabelCenters[1].Y);
	TestTrue(TEXT("島の札は大陸の札より東"), A.LabelCenters[2].X > A.LabelCenters[0].X && A.LabelCenters[2].X > A.LabelCenters[1].X);
	return true;
}

#endif
