#include "Misc/AutomationTest.h"
#include "EvsPaperMap.h"
#include "EvsWorldDoc.h"

#if WITH_DEV_AUTOMATION_TESTS

// 紙の地図を描く計算の試験（仕様書 14.08.04・DEC-195・200）。画面もファイルも要らない。
// 見た目の細部（色の値そのもの）は【仮】なので、「違う色になる」「青っぽい」など外から見える性質だけを確かめる。

namespace
{
	const EAutomationTestFlags EvsPaperMapTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	// 西半分（列 0〜）が水、東半分が陸の、64 x 64 の格子。陸は川（東西に引いた 1 本）と町（1 つ）を持つ。
	FEvsPaperMapInput MakeHalfSeaInput()
	{
		FEvsPaperMapInput In;
		In.WorldSizeM = 4032.0;
		In.SeaLevelM = 0.0;
		In.GridN = 64;
		In.Heights.SetNumUninitialized(64 * 64);
		for (int32 Row = 0; Row < 64; ++Row)
		{
			for (int32 Col = 0; Col < 64; ++Col)
			{
				In.Heights[Row * 64 + Col] = Col < 32 ? -10.f : 30.f;
			}
		}
		FEvsPaperMapTown Town;
		Town.Center = FVector2D(0.0, 1000.0);	// 東（陸）の真ん中あたり
		Town.RadiusM = 80.0;
		In.Towns.Add(Town);
		FEvsPaperMapLine River;
		River.WidthM = 20.0;
		River.Points = { FVector2D(-1500.0, 1600.0), FVector2D(1500.0, 1600.0) };	// +Y（東）の 1600m を南北に走る
		In.Rivers.Add(River);
		return In;
	}

	FColor PixelAtWorld(const FEvsPaperMapImage& Image, const FEvsPaperMapSettings& Settings, double WorldSizeM, double X, double Y)
	{
		const FVector2D P = EvsPaperMap::WorldToPixel(Settings, WorldSizeM, FVector2D(X, Y));
		return Image.Pixels[FMath::FloorToInt32(P.Y) * Image.Width + FMath::FloorToInt32(P.X)];
	}

	bool SameColor(const FColor& A, const FColor& B)
	{
		return A.R == B.R && A.G == B.G && A.B == B.B;
	}

	// 紙の古び（折り目・しみ・縁の傷み）で少し明暗がつくので、色の一致は「各色が近い」で見る。
	bool EvsPaperMapTestNearColor(const FColor& A, const FColor& B, int32 Tolerance = 40)
	{
		return FMath::Abs(static_cast<int32>(A.R) - B.R) <= Tolerance && FMath::Abs(static_cast<int32>(A.G) - B.G) <= Tolerance && FMath::Abs(static_cast<int32>(A.B) - B.B) <= Tolerance;
	}

	// 紙だけの絵（高さなし）で、古びを切り替えられる設定。
	FEvsPaperMapSettings EvsPaperMapTestPaperOnly(bool bFold, bool bStain, bool bWear)
	{
		FEvsPaperMapSettings Settings;
		Settings.ImageSize = 512;
		if (!bFold) { Settings.FoldStrength = 0.0; }
		if (!bStain) { Settings.StainStrength = 0.0; }
		if (!bWear) { Settings.EdgeWear = 0.0; }
		return Settings;
	}

	// 一部の画素の明るさ（赤・緑・青の合計）の平均。
	double EvsPaperMapTestPatchBrightness(const FEvsPaperMapImage& Image, int32 X0, int32 Y0, int32 X1, int32 Y1)
	{
		double Sum = 0.0;
		int32 Count = 0;
		for (int32 Y = Y0; Y <= Y1; ++Y)
		{
			for (int32 X = X0; X <= X1; ++X)
			{
				const FColor C = Image.Pixels[Y * Image.Width + X];
				Sum += static_cast<int32>(C.R) + C.G + C.B;
				++Count;
			}
		}
		return Count > 0 ? Sum / Count : 0.0;
	}
}

// (a) 決まった入力から、いつも同じ画素になる。文書から作る経路（高さの計算・並列の計算を含む）でも同じ。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsCorePaperMapDeterminismTest, "Evs.Core.PaperMap.Determinism", EvsPaperMapTestFlags)
bool FEvsCorePaperMapDeterminismTest::RunTest(const FString& Parameters)
{
	FEvsPaperMapSettings Settings;
	Settings.ImageSize = 256;
	const FEvsPaperMapInput In = MakeHalfSeaInput();
	const FEvsPaperMapImage A = EvsPaperMap::Render(In, Settings);
	const FEvsPaperMapImage B = EvsPaperMap::Render(In, Settings);
	TestEqual(TEXT("画像の幅"), A.Width, 256);
	TestEqual(TEXT("画像の高さ"), A.Height, 256);
	TestEqual(TEXT("画素の数"), A.Pixels.Num(), 256 * 256);
	TestTrue(TEXT("同じ入力から、同じ画素が 2 回出る"), A.Pixels == B.Pixels);

	// 文書から作る経路：山地の楕円がある世界を 2 回作って描く。
	FEvsWorldDoc Doc;
	Doc.World.Seed = 777;
	FEvsMountainDef Mountain;
	Mountain.Id = TEXT("MTN-1");
	Mountain.Center = FVector2D(500.0, -300.0);
	Mountain.RadiusM = FVector2D(500.0, 350.0);
	Mountain.PeakHeightM = 320.0;
	Doc.Sketch.Mountains.Add(Mountain);
	Settings.ImageSize = 128;
	const FEvsPaperMapImage C = EvsPaperMap::Bake(Doc, Settings);
	const FEvsPaperMapImage D = EvsPaperMap::Bake(Doc, Settings);
	TestTrue(TEXT("文書から焼いても、同じ画素が 2 回出る"), C.Pixels == D.Pixels);

	// 入力が違えば、絵も変わる（描いたものが絵に反映される）。
	FEvsPaperMapInput Moved = In;
	Moved.Towns[0].Center = FVector2D(0.0, 1800.0);
	TestFalse(TEXT("町の位置が違えば、画素も違う"), EvsPaperMap::Render(Moved, Settings).Pixels == EvsPaperMap::Render(In, Settings).Pixels);
	return true;
}

// (b) 水・陸・町の円・川が、それぞれ違う色になる。座標の向き（+X が北＝上、+Y が東＝右）も確かめる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsCorePaperMapColorsTest, "Evs.Core.PaperMap.Colors", EvsPaperMapTestFlags)
bool FEvsCorePaperMapColorsTest::RunTest(const FString& Parameters)
{
	FEvsPaperMapSettings Settings;
	Settings.ImageSize = 512;
	const FEvsPaperMapInput In = MakeHalfSeaInput();
	const FEvsPaperMapImage Image = EvsPaperMap::Render(In, Settings);

	const FColor Water = PixelAtWorld(Image, Settings, In.WorldSizeM, 800.0, -1000.0);
	const FColor Land = PixelAtWorld(Image, Settings, In.WorldSizeM, 800.0, 800.0);
	const FColor Town = PixelAtWorld(Image, Settings, In.WorldSizeM, 0.0, 1000.0);
	const FColor River = PixelAtWorld(Image, Settings, In.WorldSizeM, 0.0, 1600.0);
	const FColor Margin = Image.Pixels[2 * Image.Width + 2];

	TestFalse(TEXT("水と陸は違う色"), SameColor(Water, Land));
	TestFalse(TEXT("町の円と陸は違う色"), SameColor(Town, Land));
	TestFalse(TEXT("町の円と水は違う色"), SameColor(Town, Water));
	TestFalse(TEXT("川と陸は違う色"), SameColor(River, Land));
	TestFalse(TEXT("川と水は違う色"), SameColor(River, Water));
	TestTrue(TEXT("水は青っぽい（青が赤より大きい）"), Water.B > Water.R + 10);
	TestTrue(TEXT("川は青っぽい"), River.B > River.R + 10);
	TestTrue(TEXT("陸は紙の色（赤が青より大きい）"), Land.R > Land.B + 10);
	TestTrue(TEXT("町の円の真ん中は、設定の町の色に近い（紙の古びで少し明暗がつく）"), EvsPaperMapTestNearColor(Town, Settings.TownFill) && !EvsPaperMapTestNearColor(Town, Land));
	TestFalse(TEXT("縁の余白は水の色と違う"), SameColor(Margin, Water));
	TestTrue(TEXT("縁の余白は紙の色（赤が青より大きい）"), Margin.R > Margin.B + 10);

	// 海岸線：水と陸の境（高さが水面を横切る所。格子の補間のため Y = 0 より少し西）の陸側に、陸の地より暗い線（インク）が引かれる。
	// 境の近く（Y = -150〜150m）を横に走査して、いちばん暗い画素を調べる。
	const int32 LandSum = static_cast<int32>(Land.R) + Land.G + Land.B;
	const FVector2D ScanFrom = EvsPaperMap::WorldToPixel(Settings, In.WorldSizeM, FVector2D(800.0, -150.0));
	const FVector2D ScanTo = EvsPaperMap::WorldToPixel(Settings, In.WorldSizeM, FVector2D(800.0, 150.0));
	int32 Darkest = 3 * 255;
	for (int32 X = FMath::FloorToInt32(ScanFrom.X); X <= FMath::FloorToInt32(ScanTo.X); ++X)
	{
		const FColor C = Image.Pixels[FMath::FloorToInt32(ScanFrom.Y) * Image.Width + X];
		Darkest = FMath::Min(Darkest, static_cast<int32>(C.R) + C.G + C.B);
	}
	TestTrue(TEXT("海岸線は陸の地より暗い"), Darkest < LandSum - 60);

	// 座標の向き：北（+X）は画像の上、東（+Y）は右。
	const FVector2D Origin = EvsPaperMap::WorldToPixel(Settings, In.WorldSizeM, FVector2D::ZeroVector);
	const FVector2D North = EvsPaperMap::WorldToPixel(Settings, In.WorldSizeM, FVector2D(1000.0, 0.0));
	const FVector2D East = EvsPaperMap::WorldToPixel(Settings, In.WorldSizeM, FVector2D(0.0, 1000.0));
	TestTrue(TEXT("世界の原点は画像の真ん中"), FMath::Abs(Origin.X - 256.0) < 1.0 && FMath::Abs(Origin.Y - 256.0) < 1.0);
	TestTrue(TEXT("北（+X）は画像の上へ"), North.Y < Origin.Y && FMath::Abs(North.X - Origin.X) < 0.01);
	TestTrue(TEXT("東（+Y）は画像の右へ"), East.X > Origin.X && FMath::Abs(East.Y - Origin.Y) < 0.01);
	return true;
}

// (c) 作りかけ（データが少ない）でも焼ける。町も川も山も地形の分類も無い文書、高さの無い入力でも、絵の大きさは約束どおり。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsCorePaperMapPartialTest, "Evs.Core.PaperMap.Partial", EvsPaperMapTestFlags)
bool FEvsCorePaperMapPartialTest::RunTest(const FString& Parameters)
{
	FEvsPaperMapSettings Settings;
	Settings.ImageSize = 128;

	// 何も無い文書（町・川・山・分類なし）。
	FEvsWorldDoc Empty;
	const FEvsPaperMapImage Image = EvsPaperMap::Bake(Empty, Settings);
	TestTrue(TEXT("空の文書でも焼ける：大きさは設定どおり"), Image.Width == 128 && Image.Height == 128 && Image.Pixels.Num() == 128 * 128);
	const FEvsPaperMapInput EmptyInput = EvsPaperMap::MakeInput(Empty, 32);
	TestTrue(TEXT("空の文書でも、高さの格子はできる"), EmptyInput.HasGrid() && EmptyInput.Towns.Num() == 0 && EmptyInput.Rivers.Num() == 0 && EmptyInput.Roads.Num() == 0);

	// 町だけある文書：町が絵に出る。
	FEvsWorldDoc OneTown;
	FEvsTownDef Town;
	Town.Id = TEXT("TWN-1");
	Town.Center = FVector2D(300.0, -400.0);
	Town.RadiusM = 80.0;
	OneTown.Towns.Add(Town);
	Settings.ImageSize = 256;
	const FEvsPaperMapImage WithTown = EvsPaperMap::Bake(OneTown, Settings);
	TestTrue(TEXT("町が 1 つだけの文書でも焼ける"), WithTown.Pixels.Num() == 256 * 256);
	TestTrue(TEXT("町の円が描かれる"), EvsPaperMapTestNearColor(PixelAtWorld(WithTown, Settings, 4032.0, 300.0, -400.0), Settings.TownFill));

	// 街道は「町の中心 → 経由点 → 町の中心」。片方の町が無い接続は飛ばす（作りかけの接続で落ちない）。
	FEvsTownDef Town2;
	Town2.Id = TEXT("TWN-2");
	Town2.Center = FVector2D(-600.0, 900.0);
	OneTown.Towns.Add(Town2);
	FEvsConnectionDef Good;
	Good.Id = TEXT("CON-1");
	Good.FromTown = TEXT("TWN-1");
	Good.ToTown = TEXT("TWN-2");
	Good.Waypoints.Add(FVector2D(0.0, 200.0));
	FEvsConnectionDef Dangling;
	Dangling.Id = TEXT("CON-2");
	Dangling.FromTown = TEXT("TWN-1");
	Dangling.ToTown = TEXT("TWN-9");	// 無い町
	OneTown.Roads.Connections = { Good, Dangling };
	const FEvsPaperMapInput WithRoads = EvsPaperMap::MakeInput(OneTown, 16);
	TestEqual(TEXT("つながっている接続だけが街道になる"), WithRoads.Roads.Num(), 1);
	TestEqual(TEXT("街道の折れ線は 町・経由点・町 の 3 点"), WithRoads.Roads.Num() > 0 ? WithRoads.Roads[0].Points.Num() : 0, 3);

	// 高さの無い入力（作りかけ以前）：紙と枠だけ。水の色は出ない。
	FEvsPaperMapInput NoGrid;
	TestFalse(TEXT("高さが無い入力は HasGrid が偽"), NoGrid.HasGrid());
	Settings.ImageSize = 128;
	const FEvsPaperMapImage Blank = EvsPaperMap::Render(NoGrid, Settings);
	TestTrue(TEXT("高さが無くても描ける"), Blank.Pixels.Num() == 128 * 128);
	const FColor Center = Blank.Pixels[64 * 128 + 64];
	TestTrue(TEXT("高さが無い入力の真ん中は紙の色（水ではない）"), Center.R > Center.B + 10);

	// 格子の大きさと高さの数が合わない入力も、落ちずに紙だけ描く。
	FEvsPaperMapInput Broken;
	Broken.GridN = 10;
	Broken.Heights.Add(1.f);
	TestFalse(TEXT("大きさの合わない格子は使わない"), Broken.HasGrid());
	TestEqual(TEXT("それでも描ける"), EvsPaperMap::Render(Broken, Settings).Pixels.Num(), 128 * 128);

	// 設定の範囲：小さすぎる・負の大きさは下限へ収める。
	FEvsPaperMapSettings Tiny;
	Tiny.ImageSize = -5;
	TestEqual(TEXT("画像の一辺の下限は 64"), EvsPaperMap::ClampedImageSize(Tiny), 64);
	TestEqual(TEXT("下限でも画像ができる"), EvsPaperMap::Render(MakeHalfSeaInput(), Tiny).Pixels.Num(), 64 * 64);
	return true;
}

// (e) 折り目：折り線の上は、紙の真ん中（折り目と折り目の間）より暗い。折り目を無効にすると同じ場所の差は消える。
// 町名の札（DEC-195）：文字を濃淡にする部品を渡されたときだけ、町の円の真下に文字（インクの色）が出る。渡さなければ何も増えない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsCorePaperMapTownLabelTest, "Evs.Core.PaperMap.TownLabel", EvsPaperMapTestFlags)
bool FEvsCorePaperMapTownLabelTest::RunTest(const FString& Parameters)
{
	FEvsPaperMapSettings Settings;
	Settings.ImageSize = 512;
	Settings.FoldStrength = 0.0;
	Settings.StainStrength = 0.0;
	Settings.EdgeWear = 0.0;
	FEvsPaperMapInput In = MakeHalfSeaInput();
	In.Towns[0].Name = TEXT("ミレト");
	const FEvsPaperMapImage Plain = EvsPaperMap::Render(In, Settings);

	// 部品：幅 40・高さ指定どおりの、全部が文字の長方形。呼ばれた文字と高さを覚える。
	FString SeenText;
	int32 SeenHeight = 0;
	In.TextRasterizer = [&](const FString& Text, int32 HeightPx, FEvsPaperMapGlyphMask& Out)
	{
		SeenText = Text;
		SeenHeight = HeightPx;
		Out.Width = 40;
		Out.Height = HeightPx;
		Out.Alpha.Init(255, Out.Width * Out.Height);
		return true;
	};
	const FEvsPaperMapImage Labeled = EvsPaperMap::Render(In, Settings);
	TestEqual(TEXT("部品に町の名前が渡る"), SeenText, FString(TEXT("ミレト")));
	TestTrue(TEXT("文字の高さは 12〜40 画素に収まる"), SeenHeight >= 12 && SeenHeight <= 40);
	TestTrue(TEXT("部品がなければ画像に札は付かない（付けたあとと違う）"), Plain.Pixels != Labeled.Pixels);

	// 札は円の真下：円の中心の画素（円の中）は変わらず、真下の少し先がインクの色になる。
	const FVector2D C = EvsPaperMap::WorldToPixel(Settings, In.WorldSizeM, In.Towns[0].Center);
	const int32 Cx = FMath::FloorToInt32(C.X);
	int32 Changed = 0;
	for (int32 Y = FMath::FloorToInt32(C.Y) + 6; Y < FMath::FloorToInt32(C.Y) + 6 + SeenHeight; ++Y)
	{
		if (!SameColor(Labeled.Pixels[Y * Labeled.Width + Cx], Plain.Pixels[Y * Plain.Width + Cx]))
		{
			++Changed;
		}
	}
	TestTrue(TEXT("円の真下に文字の画素が出る"), Changed > 0);
	TestTrue(TEXT("円の中心は札に塗られない"), SameColor(Labeled.Pixels[FMath::FloorToInt32(C.Y) * Labeled.Width + Cx], Plain.Pixels[FMath::FloorToInt32(C.Y) * Plain.Width + Cx]));

	// 部品ができない（false）ときと、名前が空のときは、札なしと同じ絵になる。
	In.TextRasterizer = [](const FString&, int32, FEvsPaperMapGlyphMask&) { return false; };
	TestTrue(TEXT("部品が false を返せば、札なしと同じ絵"), EvsPaperMap::Render(In, Settings).Pixels == Plain.Pixels);
	In.Towns[0].Name.Empty();
	In.TextRasterizer = [](const FString&, int32 H, FEvsPaperMapGlyphMask& Out) { Out.Width = 8; Out.Height = H; Out.Alpha.Init(255, 8 * H); return true; };
	TestTrue(TEXT("名前が空なら札は付かない"), EvsPaperMap::Render(In, Settings).Pixels == Plain.Pixels);

	// 同じ入力は同じ画素。
	In.Towns[0].Name = TEXT("ミレト");
	TestTrue(TEXT("札つきでも同じ入力から同じ画素"), EvsPaperMap::Render(In, Settings).Pixels == EvsPaperMap::Render(In, Settings).Pixels);
	return true;
}

// 町名の札のぶつかり回避（DEC-335 の【仮】を置き換える）：近い二つの町は、真下の札どうしが重なる。二つ目は別の候補へずれ、札どうし・円と重ならない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsCorePaperMapLabelSpacingTest, "Evs.Core.PaperMap.TownLabelSpacing", EvsPaperMapTestFlags)
bool FEvsCorePaperMapLabelSpacingTest::RunTest(const FString& Parameters)
{
	const int32 S = 512;
	const int32 Margin = 25;
	const TArray<FVector2D> Centers = { FVector2D(100, 100), FVector2D(110, 100) };
	const TArray<double> Radii = { 5.0, 5.0 };
	const TArray<FIntPoint> Sizes = { FIntPoint(40, 12), FIntPoint(40, 12) };
	const TArray<FIntPoint> Corners = EvsPaperMap::PlaceTownLabels(Centers, Radii, Sizes, S, Margin);
	TestEqual(TEXT("二つ分の位置が返る"), Corners.Num(), 2);
	if (Corners.Num() != 2)
	{
		return true;
	}
	TestEqual(TEXT("一つ目は円の真下（X）"), Corners[0].X, 80);
	TestEqual(TEXT("一つ目は円の真下（Y）"), Corners[0].Y, 108);
	TestTrue(TEXT("二つ目は真下からずれる"), Corners[1].Y != 108);

	// 二つの札は、縁の 2 画素を含めても重ならない。
	const FIntPoint A = Corners[0];
	const FIntPoint B = Corners[1];
	const bool bOverlap = A.X - 2 < B.X + 40 + 2 && B.X - 2 < A.X + 40 + 2 && A.Y - 2 < B.Y + 12 + 2 && B.Y - 2 < A.Y + 12 + 2;
	TestFalse(TEXT("二つの札は重ならない"), bOverlap);

	// 一つだけなら、真下のまま（既存の札と同じ位置）。
	const TArray<FIntPoint> Single = EvsPaperMap::PlaceTownLabels({ FVector2D(100, 100) }, { 5.0 }, { FIntPoint(40, 12) }, S, Margin);
	TestEqual(TEXT("一つだけなら真下（X）"), Single[0].X, 80);
	TestEqual(TEXT("一つだけなら真下（Y）"), Single[0].Y, 108);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsCorePaperMapFoldTest, "Evs.Core.PaperMap.Fold", EvsPaperMapTestFlags)
bool FEvsCorePaperMapFoldTest::RunTest(const FString& Parameters)
{
	const FEvsPaperMapInput Blank;	// 高さなし：紙と枠だけ
	const FEvsPaperMapSettings Folded = EvsPaperMapTestPaperOnly(true, false, false);
	const FEvsPaperMapImage Image = EvsPaperMap::Render(Blank, Folded);
	// 縦の折り線は、横を 3 等分する位置（x = 512 / 3 ≒ 171）の近く。折りぐせの曲がりを見込み、幅を持たせて走査する。
	double DarkestOnLine = 1.0e9;
	for (int32 X = 150; X <= 195; ++X)
	{
		DarkestOnLine = FMath::Min(DarkestOnLine, EvsPaperMapTestPatchBrightness(Image, X, 250, X, 262));
	}
	const double Middle = EvsPaperMapTestPatchBrightness(Image, 236, 236, 276, 276);	// 折り線から離れた紙の真ん中（縦横とも 171 と 341 の間）
	TestTrue(TEXT("縦の折り線の上は、紙の真ん中より暗い"), DarkestOnLine < Middle - 25.0);

	// 横の折り線も同じ。
	double DarkestOnRow = 1.0e9;
	for (int32 Y = 150; Y <= 195; ++Y)
	{
		DarkestOnRow = FMath::Min(DarkestOnRow, EvsPaperMapTestPatchBrightness(Image, 250, Y, 262, Y));
	}
	TestTrue(TEXT("横の折り線の上も、紙の真ん中より暗い"), DarkestOnRow < Middle - 25.0);

	// 折り目を無効にした絵では、同じ場所に暗い線が出ない。
	const FEvsPaperMapImage Flat = EvsPaperMap::Render(Blank, EvsPaperMapTestPaperOnly(false, false, false));
	double DarkestFlat = 1.0e9;
	for (int32 X = 150; X <= 195; ++X)
	{
		DarkestFlat = FMath::Min(DarkestFlat, EvsPaperMapTestPatchBrightness(Flat, X, 250, X, 262));
	}
	TestTrue(TEXT("折り目なしなら、同じ場所は紙の真ん中と同じ程度の明るさ"), DarkestFlat > EvsPaperMapTestPatchBrightness(Flat, 236, 236, 276, 276) - 12.0);
	TestFalse(TEXT("折り目の有無で絵が変わる"), Image.Pixels == Flat.Pixels);

	// 折り目の本数 0 なら、折り目の強さがあっても線は引かれない。
	FEvsPaperMapSettings NoLines = Folded;
	NoLines.FoldColumns = 0;
	NoLines.FoldRows = 0;
	TestTrue(TEXT("本数 0 の絵は、折り目なしの絵と同じ"), EvsPaperMap::Render(Blank, NoLines).Pixels == Flat.Pixels);
	return true;
}

// (f) 縁の傷み：縁は紙の真ん中より暗い。傷みを無効にすると縁の画素が明るくなる。しみは位置だけで決まり、紙を変える。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsCorePaperMapAgingTest, "Evs.Core.PaperMap.Aging", EvsPaperMapTestFlags)
bool FEvsCorePaperMapAgingTest::RunTest(const FString& Parameters)
{
	const FEvsPaperMapInput Blank;
	const FEvsPaperMapSettings Worn = EvsPaperMapTestPaperOnly(false, false, true);
	const FEvsPaperMapImage WornImage = EvsPaperMap::Render(Blank, Worn);
	const FEvsPaperMapImage CleanImage = EvsPaperMap::Render(Blank, EvsPaperMapTestPaperOnly(false, false, false));
	const double WornEdge = EvsPaperMapTestPatchBrightness(WornImage, 0, 200, 3, 300);
	const double WornCenter = EvsPaperMapTestPatchBrightness(WornImage, 236, 236, 276, 276);
	TestTrue(TEXT("縁は紙の真ん中より暗い"), WornEdge < WornCenter - 40.0);
	TestTrue(TEXT("傷みを無効にすると、縁は明るくなる"), EvsPaperMapTestPatchBrightness(CleanImage, 0, 200, 3, 300) > WornEdge + 40.0);
	TestTrue(TEXT("傷みは真ん中にはほとんど及ばない"), FMath::Abs(EvsPaperMapTestPatchBrightness(CleanImage, 236, 236, 276, 276) - WornCenter) < 12.0);

	// しみ：入れると絵が変わるが、同じ設定ならいつも同じ画素（位置だけで決まる）。
	const FEvsPaperMapSettings Stained = EvsPaperMapTestPaperOnly(false, true, false);
	const FEvsPaperMapImage S1 = EvsPaperMap::Render(Blank, Stained);
	const FEvsPaperMapImage S2 = EvsPaperMap::Render(Blank, Stained);
	TestTrue(TEXT("しみつきでも、同じ入力から同じ画素"), S1.Pixels == S2.Pixels);
	TestFalse(TEXT("しみを入れると絵が変わる"), S1.Pixels == CleanImage.Pixels);

	// 古びを全部入れた既定の設定でも決定的で、絵の大きさが変わらない。
	FEvsPaperMapSettings Defaults;
	Defaults.ImageSize = 256;
	const FEvsPaperMapImage D1 = EvsPaperMap::Render(MakeHalfSeaInput(), Defaults);
	const FEvsPaperMapImage D2 = EvsPaperMap::Render(MakeHalfSeaInput(), Defaults);
	TestTrue(TEXT("既定の古びつきでも、同じ入力から同じ画素"), D1.Pixels == D2.Pixels && D1.Pixels.Num() == 256 * 256);
	return true;
}

#endif
