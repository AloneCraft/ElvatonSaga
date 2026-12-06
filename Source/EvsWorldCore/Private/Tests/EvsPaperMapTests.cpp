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
	TestTrue(TEXT("町の円の真ん中は、設定の町の色"), SameColor(Town, Settings.TownFill));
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
	TestTrue(TEXT("町の円が描かれる"), SameColor(PixelAtWorld(WithTown, Settings, 4032.0, 300.0, -400.0), Settings.TownFill));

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

#endif
