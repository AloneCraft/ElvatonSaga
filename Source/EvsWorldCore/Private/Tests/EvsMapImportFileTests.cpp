#include "Misc/AutomationTest.h"
#include "JsonObjectConverter.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "HAL/FileManager.h"
#include "EvsMapImport.h"
#include "EvsTerrain.h"
#include "EvsWorldDoc.h"
#include "EvsWorldGen.h"

#if WITH_DEV_AUTOMATION_TESTS

// 地形の分類のファイル・分類つきの地形の計算・意味データの読み書き（新しい項目）の試験。
// 試験の出力は Saved の下へ書く。WorldData は読むだけ。

namespace
{
	const EAutomationTestFlags EvsMapImportFileTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	// 左 1/3 が海、真ん中が平地、右 1/3 が山（その中に高い山）、下の行は砂地、1 画素だけ道。
	FEvsTerrainMask MifMakeSmallMask(int32 Size)
	{
		using C = EEvsTerrainClass;
		FEvsTerrainMask Mask;
		Mask.Init(Size, Size, C::Plain);
		for (int32 Y = 0; Y < Size; ++Y)
		{
			for (int32 X = 0; X < Size; ++X)
			{
				if (X < Size / 3)
				{
					Mask.Set(X, Y, C::Sea);
				}
				else if (X >= Size * 2 / 3)
				{
					Mask.Set(X, Y, (X >= Size * 5 / 6 && Y > Size / 4 && Y < Size * 3 / 4) ? C::HighMountain : C::Mountain);
				}
				else if (Y >= Size - 4)
				{
					Mask.Set(X, Y, C::Sand);
				}
			}
		}
		Mask.Set(Size / 2, Size / 2, C::Road);
		return Mask;
	}

	FString MifTempDir(const TCHAR* Name)
	{
		return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("EvsTests") / TEXT("CoreMapImport") / Name);
	}

	FString MifT1Dir()
	{
		return FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData") / TEXT("T1"));
	}

	// 改行を LF にそろえて読む。
	bool MifReadText(const FString& Path, FString& OutText)
	{
		if (!FFileHelper::LoadFileToString(OutText, *Path))
		{
			return false;
		}
		OutText.ReplaceInline(TEXT("\r\n"), TEXT("\n"));
		return true;
	}
}

// 分類ファイルの書き・読みの往復と、壊れたファイルの拒否。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMapImportFileTest, "Evs.Core.MapImport.File", EvsMapImportFileTestFlags)
bool FEvsMapImportFileTest::RunTest(const FString& Parameters)
{
	const FString Dir = MifTempDir(TEXT("File"));
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	IFileManager::Get().MakeDirectory(*Dir, true);

	// 幅と高さが違う画像で往復する（行と列の取り違えを見つけるため）。
	FEvsTerrainMask Mask;
	Mask.Init(37, 21, EEvsTerrainClass::Sea);
	for (int32 Y = 0; Y < Mask.Height; ++Y)
	{
		for (int32 X = 0; X < Mask.Width; ++X)
		{
			Mask.Set(X, Y, static_cast<EEvsTerrainClass>((X * 3 + Y * 7) % static_cast<int32>(EEvsTerrainClass::Count)));
		}
	}
	const FString Path = Dir / TEXT("mask.evsmask");
	FString Error;
	TestTrue(TEXT("書ける"), EvsMapImport::WriteMaskFile(Path, Mask, Error));

	TArray<uint8> Bytes;
	if (TestTrue(TEXT("書いたファイルを読める"), FFileHelper::LoadFileToArray(Bytes, *Path)))
	{
		TestEqual(TEXT("ファイルの長さ = 先頭の印 8 + 幅高さ 8 + 画素"), Bytes.Num(), 16 + 37 * 21);
		TestTrue(TEXT("先頭の印が EVSMASK1"), Bytes.Num() >= 8 && FMemory::Memcmp(Bytes.GetData(), "EVSMASK1", 8) == 0);
		TestEqual(TEXT("幅（リトルエンディアン）"), Bytes.Num() > 8 ? static_cast<int32>(Bytes[8]) : -1, 37);
		TestEqual(TEXT("高さ（リトルエンディアン）"), Bytes.Num() > 12 ? static_cast<int32>(Bytes[12]) : -1, 21);
	}
	TestFalse(TEXT("一時ファイルが残らない"), FPaths::FileExists(Path + TEXT(".tmp")));

	FEvsTerrainMask Back;
	if (TestTrue(TEXT("読める"), EvsMapImport::ReadMaskFile(Path, Back, Error)))
	{
		TestEqual(TEXT("幅が同じ"), Back.Width, Mask.Width);
		TestEqual(TEXT("高さが同じ"), Back.Height, Mask.Height);
		TestTrue(TEXT("画素がすべて同じ"), Back.Classes == Mask.Classes);
	}

	// 壊れたファイルは拒否し、出力を変えない。
	FEvsTerrainMask Untouched;
	Untouched.Init(2, 2, EEvsTerrainClass::Forest);
	{
		TArray<uint8> BadMagic = Bytes;
		BadMagic[7] = '2';
		FFileHelper::SaveArrayToFile(BadMagic, *(Dir / TEXT("bad_magic.evsmask")));
		TestFalse(TEXT("先頭の印が違うと拒否"), EvsMapImport::ReadMaskFile(Dir / TEXT("bad_magic.evsmask"), Untouched, Error));

		TArray<uint8> Short = Bytes;
		Short.SetNum(Short.Num() - 1);
		FFileHelper::SaveArrayToFile(Short, *(Dir / TEXT("short.evsmask")));
		TestFalse(TEXT("長さが足りないと拒否"), EvsMapImport::ReadMaskFile(Dir / TEXT("short.evsmask"), Untouched, Error));

		TArray<uint8> BadClass = Bytes;
		BadClass.Last() = static_cast<uint8>(EEvsTerrainClass::Count);
		FFileHelper::SaveArrayToFile(BadClass, *(Dir / TEXT("bad_class.evsmask")));
		TestFalse(TEXT("分類の番号が範囲外だと拒否"), EvsMapImport::ReadMaskFile(Dir / TEXT("bad_class.evsmask"), Untouched, Error));

		TestFalse(TEXT("無いファイルは拒否"), EvsMapImport::ReadMaskFile(Dir / TEXT("none.evsmask"), Untouched, Error));
		TestTrue(TEXT("拒否したとき出力は変わらない"), Untouched.Width == 2 && Untouched.Height == 2 && Untouched.Classes.Num() == 4 && Untouched.Classes[0] == static_cast<uint8>(EEvsTerrainClass::Forest));
	}
	{
		FEvsTerrainMask Empty;
		TestFalse(TEXT("空の画像は書かない"), EvsMapImport::WriteMaskFile(Dir / TEXT("empty.evsmask"), Empty, Error));
	}

	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	return true;
}

// 分類つきの FEvsTerrainSampler は FEvsMaskTerrain と同じ高さを返す。分類なしなら今までの高さ。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMapImportSamplerTest, "Evs.Core.MapImport.Sampler", EvsMapImportFileTestFlags)
bool FEvsMapImportSamplerTest::RunTest(const FString& Parameters)
{
	const FEvsTerrainMask Mask = MifMakeSmallMask(48);
	FEvsMaskTerrainSettings MaskSettings;
	MaskSettings.Seed = 777;
	constexpr double WorldSizeM = 4032.0;
	const FEvsMaskTerrain Direct(Mask, WorldSizeM, MaskSettings);

	FEvsTerrainSettings TerrainSettings;
	TerrainSettings.Seed = 777;
	FEvsMountainDef Mountain; // 分類があるときは使われないはず
	Mountain.Center = FVector2D(0.0, 0.0);
	Mountain.RadiusM = FVector2D(900.0, 900.0);
	Mountain.PeakHeightM = 800.0;
	const TArray<FEvsMountainDef> Mountains = {Mountain};

	const FEvsTerrainSampler WithMask(TerrainSettings, Mountains, EvsMapImport::MakeMaskTerrain(Mask, WorldSizeM, MaskSettings));
	TestTrue(TEXT("分類つきと分かる"), WithMask.HasMaskTerrain());

	bool bAllSame = true;
	for (double Y = -2000.0; Y <= 2000.0; Y += 333.0)
	{
		for (double X = -2000.0; X <= 2000.0; X += 291.0)
		{
			bAllSame &= (WithMask.BaseHeight(X, Y) == Direct.HeightM(X, Y));
		}
	}
	TestTrue(TEXT("分類つきのサンプラーは FEvsMaskTerrain と同じ高さを返す"), bAllSame);
	// 座標は +X が北、+Y が東。画像の左（西）は Y が負の側。
	TestTrue(TEXT("海（西の端）は海面より低い"), WithMask.BaseHeight(0.0, -1900.0) < MaskSettings.SeaLevelM);
	TestTrue(TEXT("高い山（東）は平地より高い"), WithMask.BaseHeight(0.0, 1800.0) > MaskSettings.PlainHeightM + 100.0);

	// 分類が空の共有ポインターなら、今までどおり。
	const FEvsTerrainSampler WithNull(TerrainSettings, Mountains, FEvsMaskTerrainPtr());
	const FEvsTerrainSampler Plain2Args(TerrainSettings, Mountains);
	TestFalse(TEXT("空の分類は分類なし"), WithNull.HasMaskTerrain());
	bool bNullSame = true;
	for (double Y = -1500.0; Y <= 1500.0; Y += 500.0)
	{
		for (double X = -1500.0; X <= 1500.0; X += 500.0)
		{
			bNullSame &= (WithNull.BaseHeight(X, Y) == Plain2Args.BaseHeight(X, Y));
		}
	}
	TestTrue(TEXT("分類が空なら 2 引数の版と同じ高さ"), bNullSame);
	TestTrue(TEXT("楕円の山の中心は高い（分類なしの式）"), Plain2Args.BaseHeight(0.0, 0.0) > TerrainSettings.PlainBaseHeightM + 300.0);

	// 試験世界 T1（分類なし）：MakeTerrainSampler は今までの式と同じ高さを返す。
	FEvsWorldDoc T1;
	TArray<FString> Errors;
	if (TestTrue(TEXT("T1 を読める"), EvsWorldDocIO::Load(MifT1Dir(), T1, Errors)))
	{
		TestFalse(TEXT("T1 は分類を持たない"), T1.TerrainMaskData.IsValid());
		const FEvsTerrainSampler Old(T1.MakeTerrainSettings(), T1.Sketch.Mountains);
		const FEvsTerrainSampler New = T1.MakeTerrainSampler();
		TestFalse(TEXT("T1 のサンプラーは分類なし"), New.HasMaskTerrain());
		const FVector2D Points[] = {
			FVector2D(0.0, 0.0), FVector2D(1400.0, -1400.0), FVector2D(-1400.0, 1400.0), FVector2D(300.0, -800.0),
			FVector2D(-2000.0, 2000.0), FVector2D(1234.5, 678.9),
		};
		bool bSameAsOld = true;
		for (const FVector2D& P : Points)
		{
			bSameAsOld &= (New.BaseHeight(P.X, P.Y) == Old.BaseHeight(P.X, P.Y));
		}
		TestTrue(TEXT("T1 の高さが今までの式と同じ"), bSameAsOld);
		TestTrue(TEXT("T1 の北西山地の中心は高い"), New.BaseHeight(1400.0, -1400.0) > T1.World.PlainBaseHeightM + 200.0);
	}
	for (const FString& Error : Errors)
	{
		AddError(Error);
	}
	return true;
}

// 湖（DEC-315）：IsLakeAt は高さと同じゆがめた位置で読む。湖と判定した所は、必ず湖の水面より低い（水が張られる）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMapImportLakeTest, "Evs.Core.MapImport.Lake", EvsMapImportFileTestFlags)
bool FEvsMapImportLakeTest::RunTest(const FString& Parameters)
{
	using C = EEvsTerrainClass;
	constexpr int32 Size = 64;
	constexpr double WorldSizeM = 4032.0;	// 1 画素 63m
	FEvsTerrainMask Mask;
	Mask.Init(Size, Size, C::Plain);
	for (int32 Y = 24; Y < 40; ++Y)
	{
		for (int32 X = 24; X < 40; ++X)
		{
			Mask.Set(X, Y, C::Lake);	// 中央の約 1km 四方が湖
		}
	}
	{
		// 入れない水の境目：水面より 0.3m 低い所から（DEC-316）。湖の外では湖の水面を見ない。
		FEvsMaskTerrainSettings Flat;
		Flat.NoiseAmplitudeM = 0.0;
		Flat.WarpAmplitudeM = 0.0;
		const FEvsMaskTerrain Terrain(Mask, WorldSizeM, Flat);
		const double Lake = Terrain.LakeWaterLevelM();
		TestTrue(TEXT("湖の中：水面より 0.3m 低ければ入れない、0.2m なら入れる"), Terrain.IsBlockedWaterAt(0.0, 0.0, Lake - 0.301) && !Terrain.IsBlockedWaterAt(0.0, 0.0, Lake - 0.2));
		TestFalse(TEXT("湖の外：湖の水面より低くても陸"), Terrain.IsBlockedWaterAt(1500.0, 1500.0, Lake - 1.0));
		TestTrue(TEXT("海面より 0.3m 低ければ、どこでも入れない"), Terrain.IsBlockedWaterAt(1500.0, 1500.0, Flat.SeaLevelM - 0.301));
	}
	for (const double Warp : {0.0, 200.0})
	{
		FEvsMaskTerrainSettings Settings;
		Settings.Seed = 31;
		Settings.NoiseAmplitudeM = 0.0;	// 凹凸なし（湖の底の高さだけを見る）
		Settings.WarpAmplitudeM = Warp;
		const FEvsMaskTerrain Terrain(Mask, WorldSizeM, Settings);
		const FString Tag = FString::Printf(TEXT("ゆがみ %.0fm："), Warp);
		TestTrue(Tag + TEXT("水面は湖の底より高く、平地より低い"),
			Terrain.LakeWaterLevelM() > Settings.PlainHeightM - Settings.LakeDepthM && Terrain.LakeWaterLevelM() < Settings.PlainHeightM);
		if (Warp == 0.0)
		{
			TestTrue(Tag + TEXT("湖の中心は湖"), Terrain.IsLakeAt(0.0, 0.0));
			TestFalse(Tag + TEXT("遠い平地は湖でない"), Terrain.IsLakeAt(1500.0, 1500.0));
		}
		int32 LakePoints = 0;
		int32 DryLake = 0;
		for (double X = -1000.0; X <= 1000.0; X += 10.0)
		{
			for (double Y = -1000.0; Y <= 1000.0; Y += 10.0)
			{
				if (Terrain.IsLakeAt(X, Y))
				{
					++LakePoints;
					DryLake += Terrain.HeightM(X, Y) >= Terrain.LakeWaterLevelM() ? 1 : 0;
				}
			}
		}
		TestTrue(Tag + TEXT("湖と判定する所がある"), LakePoints > 1000);
		TestEqual(Tag + TEXT("湖と判定した所で、地面が水面以上の点の数"), DryLake, 0);
	}
	return true;
}

// 海までの距離（DEC-417(1)。しおかぜのふえが使う）：画素から求めた近似なので、1 画素の誤差の中で合えばよい。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMapImportSeaDistanceTest, "Evs.Core.MapImport.SeaDistance", EvsMapImportFileTestFlags)
bool FEvsMapImportSeaDistanceTest::RunTest(const FString& Parameters)
{
	using C = EEvsTerrainClass;
	constexpr int32 Size = 64;
	constexpr double WorldSizeM = 4032.0;
	constexpr double CellM = WorldSizeM / Size;	// 63m
	FEvsMaskTerrainSettings Flat;
	Flat.NoiseAmplitudeM = 0.0;
	Flat.WarpAmplitudeM = 0.0;

	FEvsTerrainMask Mask;
	Mask.Init(Size, Size, C::Plain);
	for (int32 Row = 0; Row < Size; ++Row)
	{
		Mask.Set(0, Row, C::Sea);	// 西の端の 2 列だけが海
		Mask.Set(1, Row, C::Sea);
	}
	const FEvsMaskTerrain Terrain(Mask, WorldSizeM, Flat);
	const double ShoreY = -WorldSizeM * 0.5 + 2.0 * CellM;	// 海の画素の東の端
	TestEqual(TEXT("海の中は 0"), Terrain.SeaDistanceM(0.0, -WorldSizeM * 0.5 + CellM), 0.0);
	double Last = -1.0;
	double Worst = 0.0;
	bool bGrows = true;
	for (double Y = ShoreY + CellM; Y < 1900.0; Y += CellM)
	{
		const double Got = Terrain.SeaDistanceM(100.0, Y);
		bGrows &= Got > Last;
		Worst = FMath::Max(Worst, FMath::Abs(Got - (Y - ShoreY)));
		Last = Got;
	}
	TestTrue(TEXT("離れるほど大きい"), bGrows);
	TestTrue(FString::Printf(TEXT("誤差は 1 画素の中（最大 %.1fm）"), Worst), Worst <= CellM);

	FEvsTerrainMask LakeOnly;
	LakeOnly.Init(Size, Size, C::Plain);
	LakeOnly.Set(32, 32, C::Lake);
	TestTrue(TEXT("湖だけの地図は、とても遠い"), FEvsMaskTerrain(LakeOnly, WorldSizeM, Flat).SeaDistanceM(0.0, 0.0) > 1.0e5);
	TestTrue(TEXT("空の地図は、とても遠い"), FEvsMaskTerrain(FEvsTerrainMask(), WorldSizeM, Flat).SeaDistanceM(0.0, 0.0) > 1.0e5);
	return true;
}

// 起伏のノイズの原点（DEC-467）：小さい世界を大きい世界へずらして置き、原点をずらした先に合わせると、同じ地形になる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMapImportNoiseOriginTest, "Evs.Core.MapImport.NoiseOrigin", EvsMapImportFileTestFlags)
bool FEvsMapImportNoiseOriginTest::RunTest(const FString& Parameters)
{
	// 小さい世界（64 画素・4032m）を、大きい世界（128 画素・8064m）の右下（南東）に置く。左上は全部、平地。
	constexpr int32 SmallSize = 64;
	constexpr double SmallM = 4032.0;
	const FVector2D Origin(-SmallM * 0.5, SmallM * 0.5);
	const FEvsTerrainMask Small = MifMakeSmallMask(SmallSize);
	FEvsTerrainMask Big;
	Big.Init(SmallSize * 2, SmallSize * 2, EEvsTerrainClass::Plain);
	for (int32 Y = 0; Y < SmallSize; ++Y)
	{
		for (int32 X = 0; X < SmallSize; ++X)
		{
			Big.Set(X + SmallSize, Y + SmallSize, Small.Get(X, Y));
		}
	}
	FEvsMaskTerrainSettings Settings;
	Settings.Seed = 5;
	const FEvsMaskTerrain A(Small, SmallM, Settings);
	FEvsMaskTerrainSettings Moved = Settings;
	Moved.NoiseOriginM = Origin;
	const FEvsMaskTerrain B(Big, SmallM * 2.0, Moved);
	const FEvsMaskTerrain C(Big, SmallM * 2.0, Settings);

	double WorstMoved = 0.0;
	double WorstPlain = 0.0;
	int32 Mountains = 0;
	int32 ClassMismatch = 0;
	int32 LowMountains = 0;
	// 世界の端の近くは、隣の分類が入るので比べない。
	for (double X = -1000.0; X <= 1000.0; X += 40.0)
	{
		for (double Y = -1000.0; Y <= 1000.0; Y += 40.0)
		{
			const double Height = A.HeightM(X, Y);
			WorstMoved = FMath::Max(WorstMoved, FMath::Abs(B.HeightM(X + Origin.X, Y + Origin.Y) - Height));
			WorstPlain = FMath::Max(WorstPlain, FMath::Abs(C.HeightM(X + Origin.X, Y + Origin.Y) - Height));
			const bool bMountain = A.IsMountainAt(X, Y);
			Mountains += bMountain ? 1 : 0;
			ClassMismatch += (bMountain != B.IsMountainAt(X + Origin.X, Y + Origin.Y) || A.IsLakeAt(X, Y) != B.IsLakeAt(X + Origin.X, Y + Origin.Y)) ? 1 : 0;
			// 高い所（平地の高さ＋60m より上）は、山と判定される。
			LowMountains += (Height > Settings.PlainHeightM + 60.0 && !bMountain) ? 1 : 0;
		}
	}
	TestTrue(FString::Printf(TEXT("原点を合わせると同じ高さ（差の最大 %.6fm）"), WorstMoved), WorstMoved < 1.0e-3);
	TestTrue(FString::Printf(TEXT("原点を合わせないと違う地形になる（差の最大 %.1fm）"), WorstPlain), WorstPlain > 1.0);
	TestTrue(TEXT("山と判定する所がある"), Mountains > 0);
	TestEqual(TEXT("山と湖の判定が、ずらした先でも同じ"), ClassMismatch, 0);
	TestEqual(TEXT("高い所は山と判定する"), LowMountains, 0);

	// 原点は terrain.json に往復し、0 なら書かない。地形の入力（計画ハッシュの元）にも入る。
	const FString Dir = MifTempDir(TEXT("NoiseOrigin"));
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	FEvsWorldDoc Doc;
	Doc.World.WorldId = TEXT("MIN");
	Doc.World.SizeM = 8064;
	Doc.Terrain.TerrainMask = TEXT("terrain_mask.evsmask");
	Doc.TerrainMaskData = MakeShared<const FEvsTerrainMask>(Big);
	TArray<FString> Errors;
	FString Text;
	TestTrue(TEXT("原点 0 で保存できる"), EvsWorldDocIO::Save(Dir, Doc, Errors));
	MifReadText(Dir / TEXT("terrain.json"), Text);
	TestFalse(TEXT("原点が 0 なら書かない"), Text.Contains(TEXT("noiseOriginM")));
	auto TerrainHash = [&Doc]()
	{
		return EvsWorldGen::PlanHashInRect(Doc, EvsWorldGen::BuildPlan(Doc), FBox2D(FVector2D(-500.0, -500.0), FVector2D(500.0, 500.0)));
	};
	const FString HashBefore = TerrainHash();
	Doc.Terrain.NoiseOriginM = Origin;
	TestNotEqual(TEXT("原点を変えると計画ハッシュが変わる"), TerrainHash(), HashBefore);
	TestTrue(TEXT("原点つきで保存できる"), EvsWorldDocIO::Save(Dir, Doc, Errors));
	FEvsWorldDoc Back;
	if (TestTrue(TEXT("原点つきを読める"), EvsWorldDocIO::Load(Dir, Back, Errors)))
	{
		TestTrue(TEXT("原点が往復する"), Back.Terrain.NoiseOriginM == Origin && Back.MakeMaskTerrainSettings().NoiseOriginM == Origin);
	}
	for (const FString& Error : Errors) { AddError(Error); }
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	return true;
}

// 意味データ（新しい項目つき）の保存と読み込みの往復。既定のままなら項目を書かない。T1 のファイルは変わらない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMapImportDocTest, "Evs.Core.MapImport.Doc", EvsMapImportFileTestFlags)
bool FEvsMapImportDocTest::RunTest(const FString& Parameters)
{
	const FString Dir = MifTempDir(TEXT("Doc"));
	IFileManager::Get().DeleteDirectory(*Dir, false, true);

	FEvsWorldDoc Doc;
	Doc.World.WorldId = TEXT("MIF");
	Doc.World.Name = TEXT("分類つき");
	Doc.World.Seed = 99;
	Doc.World.SizeM = 4032;
	Doc.Terrain.SeaLevelM = 3.5;
	Doc.Terrain.TerrainMask = TEXT("terrain_mask.evsmask");
	const FEvsTerrainMask Mask = MifMakeSmallMask(40);
	Doc.TerrainMaskData = MakeShared<const FEvsTerrainMask>(Mask);

	TArray<FString> Errors;
	if (!TestTrue(TEXT("保存できる"), EvsWorldDocIO::Save(Dir, Doc, Errors)))
	{
		for (const FString& Error : Errors) { AddError(Error); }
		return false;
	}
	TestTrue(TEXT("分類ファイルが書かれた"), FPaths::FileExists(Dir / TEXT("terrain_mask.evsmask")));

	// 新しい項目は terrain.json に書き、world.json・sketch.json には足さない（DEC-114）。
	FString TerrainText;
	FString WorldText;
	MifReadText(Dir / TEXT("terrain.json"), TerrainText);
	MifReadText(Dir / TEXT("world.json"), WorldText);
	TestTrue(TEXT("terrain.json に seaLevelM がある"), TerrainText.Contains(TEXT("\"seaLevelM\": 3.5")));
	TestTrue(TEXT("terrain.json に terrainMask がある"), TerrainText.Contains(TEXT("\"terrainMask\": \"terrain_mask.evsmask\"")));
	TestFalse(TEXT("world.json には seaLevelM を足さない"), WorldText.Contains(TEXT("seaLevelM")));

	FEvsWorldDoc Back;
	Errors.Reset();
	if (TestTrue(TEXT("読める"), EvsWorldDocIO::Load(Dir, Back, Errors)))
	{
		TestEqual(TEXT("seaLevelM が往復する"), Back.Terrain.SeaLevelM, 3.5);
		TestEqual(TEXT("terrainMask の名前が往復する"), Back.Terrain.TerrainMask, Doc.Terrain.TerrainMask);
		if (TestTrue(TEXT("分類の画素を読んだ"), Back.TerrainMaskData.IsValid()))
		{
			TestTrue(TEXT("分類の画素が往復する"), Back.TerrainMaskData->Classes == Mask.Classes && Back.TerrainMaskData->Width == Mask.Width);
		}
		const FEvsTerrainSampler A = Doc.MakeTerrainSampler();
		const FEvsTerrainSampler B = Back.MakeTerrainSampler();
		TestTrue(TEXT("読んだ世界のサンプラーは分類つき"), B.HasMaskTerrain());
		TestTrue(TEXT("海（西）は海面 3.5 より低い"), B.BaseHeight(0.0, -1900.0) < 3.5);
		TestTrue(TEXT("保存前と読み直しで高さが同じ"), A.BaseHeight(1500.0, 300.0) == B.BaseHeight(1500.0, 300.0) && A.BaseHeight(-1700.0, -200.0) == B.BaseHeight(-1700.0, -200.0));
	}
	else
	{
		for (const FString& Error : Errors) { AddError(Error); }
	}

	// 分類のファイルが無い・壊れていると、読み込みを拒否する（自動で直さない）。
	IFileManager::Get().Delete(*(Dir / TEXT("terrain_mask.evsmask")));
	{
		FEvsWorldDoc Rejected;
		TArray<FString> RejectErrors;
		TestFalse(TEXT("分類のファイルが無いと読み込みを拒否"), EvsWorldDocIO::Load(Dir, Rejected, RejectErrors));
		TestTrue(TEXT("理由が出る"), RejectErrors.Num() > 0);
	}

	// フォルダの外を指す名前は保存できない。
	{
		FEvsWorldDoc Bad = Doc;
		Bad.Terrain.TerrainMask = TEXT("../escape.evsmask");
		TArray<FString> BadErrors;
		TestFalse(TEXT("フォルダの外を指す terrainMask は拒否"), EvsWorldDocIO::Save(Dir, Bad, BadErrors));
	}

	// 既定のまま（分類なし・海面 0）なら、新しい項目を書かない。
	{
		FEvsWorldDoc Plain = Doc;
		Plain.Terrain.SeaLevelM = 0.0;
		Plain.Terrain.TerrainMask.Reset();
		Plain.TerrainMaskData.Reset();
		const FString PlainDir = MifTempDir(TEXT("DocPlain"));
		IFileManager::Get().DeleteDirectory(*PlainDir, false, true);
		TArray<FString> PlainErrors;
		if (TestTrue(TEXT("分類なしを保存できる"), EvsWorldDocIO::Save(PlainDir, Plain, PlainErrors)))
		{
			FString PlainWorld;
			FString PlainSketch;
			MifReadText(PlainDir / TEXT("world.json"), PlainWorld);
			MifReadText(PlainDir / TEXT("sketch.json"), PlainSketch);
			TestFalse(TEXT("seaLevelM を書かない"), PlainWorld.Contains(TEXT("seaLevelM")));
			TestFalse(TEXT("terrainMask を書かない"), PlainSketch.Contains(TEXT("terrainMask")));
			TestFalse(TEXT("分類なしなら terrain.json を書かない"), FPaths::FileExists(PlainDir / TEXT("terrain.json")));
			FEvsWorldDoc PlainBack;
			TestTrue(TEXT("分類なしを読み直せる"), EvsWorldDocIO::Load(PlainDir, PlainBack, PlainErrors) && !PlainBack.TerrainMaskData.IsValid());
		}
		IFileManager::Get().DeleteDirectory(*PlainDir, false, true);
	}

	// T1 を読んで別の場所へ書き、読み直しても、中身（値）は変わらない。terrain.json は書かない（正本の WorldData/T1 には書かない）。
	// 文字の並び（数の書き方・波かっこの位置）は、T1 のファイルがこの書き出しで作られたものではないので一致しない（もとからの動き）。
	{
		FEvsWorldDoc T1;
		TArray<FString> T1Errors;
		const FString T1Out = MifTempDir(TEXT("DocT1"));
		IFileManager::Get().DeleteDirectory(*T1Out, false, true);
		if (TestTrue(TEXT("T1 を読める"), EvsWorldDocIO::Load(MifT1Dir(), T1, T1Errors)) && TestTrue(TEXT("T1 を別の場所へ保存できる"), EvsWorldDocIO::Save(T1Out, T1, T1Errors)))
		{
			TestFalse(TEXT("T1 には terrain.json を書かない"), FPaths::FileExists(T1Out / TEXT("terrain.json")));
			FEvsWorldDoc T1Back;
			if (TestTrue(TEXT("書いた T1 を読み直せる"), EvsWorldDocIO::Load(T1Out, T1Back, T1Errors)))
			{
				auto ToJson = [](const auto& Value)
				{
					FString Text;
					FJsonObjectConverter::UStructToJsonObjectString(Value, Text, 0, 0, 0, nullptr, false);
					return Text;
				};
				TestEqual(TEXT("T1 の world は読み書きで変わらない"), ToJson(T1Back.World), ToJson(T1.World));
				TestEqual(TEXT("T1 の sketch は読み書きで変わらない"), ToJson(T1Back.Sketch), ToJson(T1.Sketch));
				TestEqual(TEXT("T1 の roads は読み書きで変わらない"), ToJson(T1Back.Roads), ToJson(T1.Roads));
				TestEqual(TEXT("T1 の protect は読み書きで変わらない"), ToJson(T1Back.Protect), ToJson(T1.Protect));
				TestEqual(TEXT("T1 の町の数は変わらない"), T1Back.Towns.Num(), T1.Towns.Num());
				for (int32 Index = 0; Index < FMath::Min(T1Back.Towns.Num(), T1.Towns.Num()); ++Index)
				{
					TestEqual(*FString::Printf(TEXT("T1 の町 %s は読み書きで変わらない"), *T1.Towns[Index].Id), ToJson(T1Back.Towns[Index]), ToJson(T1.Towns[Index]));
				}
			}
		}
		for (const FString& Error : T1Errors) { AddError(Error); }
		IFileManager::Get().DeleteDirectory(*T1Out, false, true);
	}

	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	return true;
}

#endif
