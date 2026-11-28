// 地図画像から作った世界（分類つき・頂点の間隔 2m）を、レベルへ反映する試験。
// Landscape の合成に GPU が要るので、名前を「EvsGpu.」で始め、Tools/test_gpu.bat で実行する（決定記録 DEC-076）。
// 実画像 WorldData/Sources/world_map_reference.png は読むだけ。出力は Saved の下へ書き、正本の WorldData には何も書かない。
#include "Misc/AutomationTest.h"
#include "Editor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Landscape.h"
#include "LandscapeInfo.h"
#include "Misc/Paths.h"
#include "RHIGlobals.h"
#include "EvsGroundSubsystem.h"
#include "EvsMapImportEditor.h"
#include "EvsWorldActors.h"
#include "EvsWorldApplier.h"
#include "EvsWorldDoc.h"
#include "EvsWorldGen.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsApplyImportedTest
{
	const EAutomationTestFlags TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	// 地面（Landscape の衝突）の高さ［cm］。読めなければ大きな負の値。
	double ImportedGroundCm(ALandscape* Landscape, const FVector2D& PointM)
	{
		const TOptional<float> Height = Landscape ? Landscape->GetHeightAtLocation(FVector(PointM.X * 100.0, PointM.Y * 100.0, 200000.0), EHeightfieldSource::Complex) : TOptional<float>();
		return Height.IsSet() ? Height.GetValue() : -1.0e9;
	}

	// 偶数の m に丸める（頂点の間隔 2m、原点が -4032m なので、偶数の座標は頂点の真上になる）。
	FVector2D SnapToVertex(const FVector2D& PointM)
	{
		return FVector2D(FMath::RoundToDouble(PointM.X * 0.5) * 2.0, FMath::RoundToDouble(PointM.Y * 0.5) * 2.0);
	}

	// 画素（列 Col・行 Row。行 0 が北）の中心を世界座標［m］へ。+X が北、+Y が東。
	FVector2D PixelToWorldM(const FEvsTerrainMask& Mask, double SizeM, int32 Col, int32 Row)
	{
		const double CellM = SizeM / Mask.Width;
		return FVector2D(SizeM * 0.5 - (Row + 0.5) * CellM, (Col + 0.5) * CellM - SizeM * 0.5);
	}

	// Landscape の高さは 1.5625cm 刻みで、範囲外は端に丸まる。期待値を同じ範囲へ入れる（高さの位置 400m、縮尺 Z 200 → -112m〜912m）。
	double ExpectedLandscapeCm(double HeightM)
	{
		return FMath::Clamp(HeightM * 100.0, -11200.0, 91200.0);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldGenApplyImportedTest, "EvsGpu.Editor.WorldGen.ApplyImported", EvsApplyImportedTest::TestFlags)
bool FEvsWorldGenApplyImportedTest::RunTest(const FString& Parameters)
{
	using namespace EvsApplyImportedTest;
	if (GUsingNullRHI)
	{
		AddError(TEXT("この試験は GPU が要る。-nullrhi ではなく -RenderOffscreen で実行する（Tools/test_gpu.bat）"));
		return false;
	}
	const FString ImagePath = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData") / TEXT("Sources") / TEXT("world_map_reference.png"));
	if (!TestTrue(TEXT("地図の画像がある"), FPaths::FileExists(ImagePath)))
	{
		return false;
	}
	UWorld* World = UEditorLoadingAndSavingUtils::NewBlankMap(false);
	if (!TestNotNull(TEXT("新しい空のマップ"), World))
	{
		return false;
	}

	// 1. 取り込んで読み直す（Saved の下の一時のフォルダ）。
	const FString OutDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("EvsTests") / TEXT("ApplyImported") / TEXT("MAPAPPLY"));
	IFileManager::Get().DeleteDirectory(*OutDir, false, true);
	FEvsMapImportRequest Request;
	Request.ImagePath = ImagePath;
	Request.OutputDir = OutDir;
	Request.WorldId = TEXT("MAPAPPLY");
	Request.Name = TEXT("反映試験");
	Request.SizeM = 8064;
	Request.Seed = 20261128;
	const double ImportStart = FPlatformTime::Seconds();
	const FEvsMapImportResult Imported = EvsMapImportEditor::ImportMapImage(Request);
	const double ImportSeconds = FPlatformTime::Seconds() - ImportStart;
	for (const FString& Error : Imported.Errors)
	{
		AddError(Error);
	}
	if (!TestTrue(TEXT("取り込める"), Imported.bOk))
	{
		return false;
	}
	FEvsWorldDoc Doc;
	TArray<FString> LoadErrors;
	const bool bLoaded = EvsWorldDocIO::Load(OutDir, Doc, LoadErrors);
	for (const FString& Error : LoadErrors)
	{
		AddError(Error);
	}
	if (!TestTrue(TEXT("書いた世界を読み込める"), bLoaded))
	{
		IFileManager::Get().DeleteDirectory(*OutDir, false, true);
		return false;
	}
	TestEqual(TEXT("頂点の間隔は 2m"), Doc.World.GridSpacingM, 2.0);
	TestEqual(TEXT("世界の大きさ"), Doc.World.SizeM, 8064);
	if (!TestTrue(TEXT("分類の画素を読んだ"), Doc.TerrainMaskData.IsValid()))
	{
		IFileManager::Get().DeleteDirectory(*OutDir, false, true);
		return false;
	}

	// 2. 反映する。
	const double ApplyStart = FPlatformTime::Seconds();
	const FEvsApplyResult Applied = EvsWorldApplier::Apply(World, Doc);
	const double ApplySeconds = FPlatformTime::Seconds() - ApplyStart;
	if (!TestTrue(FString::Printf(TEXT("反映できる（%s）"), *Applied.Error), Applied.bOk))
	{
		IFileManager::Get().DeleteDirectory(*OutDir, false, true);
		return false;
	}

	// 3. Landscape の頂点の数と大きさ。
	ALandscape* Landscape = EvsWorldApplier::FindLandscape(World);
	if (!TestNotNull(TEXT("Landscape ができる"), Landscape))
	{
		IFileManager::Get().DeleteDirectory(*OutDir, false, true);
		return false;
	}
	ULandscapeInfo* Info = Landscape->GetLandscapeInfo();
	int32 MinX = 0;
	int32 MinY = 0;
	int32 MaxX = 0;
	int32 MaxY = 0;
	if (TestNotNull(TEXT("Landscape の情報がある"), Info) && TestTrue(TEXT("Landscape の範囲を読める"), Info->GetLandscapeExtent(MinX, MinY, MaxX, MaxY)))
	{
		TestEqual(TEXT("頂点の数（横）が 4033"), MaxX - MinX + 1, 4033);
		TestEqual(TEXT("頂点の数（縦）が 4033"), MaxY - MinY + 1, 4033);
		const double SizeM = (MaxX - MinX) * Landscape->GetActorScale3D().X * 0.01;
		TestTrue(FString::Printf(TEXT("Landscape の大きさが約 8064m（%.1fm）"), SizeM), FMath::Abs(SizeM - 8064.0) <= 1.0);
	}
	TestTrue(TEXT("頂点の間隔が 2m（縮尺 XY が 200）"), FMath::IsNearlyEqual(Landscape->GetActorScale3D().X, 200.0, 0.01) && FMath::IsNearlyEqual(Landscape->GetActorScale3D().Y, 200.0, 0.01));

	// 4. Landscape の高さが、世界の高さの計算（基本地形 ＋ 町のならし）と合う。頂点の真上（偶数の m）で測る。
	const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
	const FEvsTerrainSampler BaseSampler = Doc.MakeTerrainSampler();
	const FEvsGenTerrain Terrain(BaseSampler, Plan.Pads);
	TestTrue(TEXT("基本地形は分類つき"), BaseSampler.HasMaskTerrain());
	const double Tolerance = 3.0;	// cm。高さの刻み 1.56cm に余裕を見る
	auto CheckPoint = [&](const FString& Label, const FVector2D& RawPointM)
	{
		const FVector2D PointM = SnapToVertex(RawPointM);
		const double Expected = ExpectedLandscapeCm(Terrain.HeightM(PointM.X, PointM.Y));
		const double Ground = ImportedGroundCm(Landscape, PointM);
		TestTrue(FString::Printf(TEXT("%s (%.0f, %.0f)：Landscape の地面 %.1fcm が計算の高さ %.1fcm と合う"), *Label, PointM.X, PointM.Y, Ground, Expected), FMath::Abs(Ground - Expected) <= Tolerance);
	};

	// 南の 2 つの角は海で、海面より低い。
	const double Edge = Doc.World.SizeM * 0.5 - 2.0;
	for (const FVector2D& Corner : {FVector2D(-Edge, -Edge), FVector2D(-Edge, Edge)})
	{
		CheckPoint(TEXT("南の角"), Corner);
		const double Ground = ImportedGroundCm(Landscape, SnapToVertex(Corner));
		TestTrue(FString::Printf(TEXT("南の角の地面 %.1fcm は海面 %.1fcm より低い"), Ground, Doc.Terrain.SeaLevelM * 100.0), Ground < Doc.Terrain.SeaLevelM * 100.0);
	}

	// 山と平地：分類の画素から、山の中でいちばん高い点と、平地の点を探す。
	const FEvsTerrainMask& Mask = *Doc.TerrainMaskData;
	const double SizeM = static_cast<double>(Doc.World.SizeM);
	FVector2D HighPointM = FVector2D::ZeroVector;
	double HighHeightM = -1.0e9;
	FVector2D PlainPointM = FVector2D::ZeroVector;
	bool bFoundPlain = false;
	for (int32 Row = 0; Row < Mask.Height; Row += 8)
	{
		for (int32 Col = 0; Col < Mask.Width; Col += 8)
		{
			const EEvsTerrainClass Class = Mask.Get(Col, Row);
			const FVector2D PointM = PixelToWorldM(Mask, SizeM, Col, Row);
			if (Class == EEvsTerrainClass::Mountain || Class == EEvsTerrainClass::HighMountain)
			{
				const double Height = BaseSampler.BaseHeight(PointM.X, PointM.Y);
				if (Height > HighHeightM)
				{
					HighHeightM = Height;
					HighPointM = PointM;
				}
			}
			else if (Class == EEvsTerrainClass::Plain && !bFoundPlain)
			{
				PlainPointM = PointM;
				bFoundPlain = true;
			}
		}
	}
	if (TestTrue(TEXT("山の点がある"), HighHeightM > -1.0e8) && TestTrue(TEXT("平地の点がある"), bFoundPlain))
	{
		CheckPoint(TEXT("山の最高点"), HighPointM);
		CheckPoint(TEXT("平地"), PlainPointM);
		const double HighGround = ImportedGroundCm(Landscape, SnapToVertex(HighPointM));
		const double PlainGround = ImportedGroundCm(Landscape, SnapToVertex(PlainPointM));
		// 差 10m は仮の値（山の高さの設定が決まれば置き換える）。
		TestTrue(FString::Printf(TEXT("山の最高点 %.1fm は平地 %.1fm より十分高い（10m 以上）"), HighGround * 0.01, PlainGround * 0.01), HighGround > PlainGround + 1000.0);
	}
	// 町の中心（ならした高さ）。
	if (TestTrue(TEXT("ならす町がある"), Plan.Pads.Num() > 0))
	{
		CheckPoint(TEXT("町の中心"), Plan.Pads[0].CenterM);
	}

	// 5. 世界情報が分類を持ち、ゲームの中の地面の高さが同じ高さを返す（基本地形の高さ。町のならしは含まない）。
	AEvsWorldInfo* WorldInfo = nullptr;
	for (TActorIterator<AEvsWorldInfo> It(World); It; ++It)
	{
		WorldInfo = *It;
		break;
	}
	if (TestNotNull(TEXT("世界情報ができる"), WorldInfo))
	{
		TestTrue(TEXT("世界情報が分類を持つ"), WorldInfo->HasTerrainMask());
		TestEqual(TEXT("世界情報の分類の幅"), WorldInfo->MaskWidth, Mask.Width);
		TestEqual(TEXT("世界情報の分類の高さ"), WorldInfo->MaskHeight, Mask.Height);
		TestTrue(TEXT("世界情報の分類の画素が意味データと同じ"), WorldInfo->MaskClasses == Mask.Classes);
		TestEqual(TEXT("世界情報の世界の広さ"), WorldInfo->MaskWorldSizeM, SizeM);
		UEvsGroundSubsystem* Ground = World->GetSubsystem<UEvsGroundSubsystem>();
		if (Ground && Ground->HasTerrain())
		{
			int32 Mismatch = 0;
			const FVector2D Points[] = {HighPointM, PlainPointM, FVector2D(-Edge, -Edge), FVector2D(-Edge, Edge), FVector2D(0.0, 0.0)};
			for (const FVector2D& PointM : Points)
			{
				const double Expected = BaseSampler.BaseHeight(PointM.X, PointM.Y) * 100.0;
				Mismatch += FMath::Abs(Ground->GetGroundZ(PointM.X * 100.0, PointM.Y * 100.0) - Expected) > 1.0 ? 1 : 0;
			}
			TestEqual(TEXT("地面の高さの計算が、基本地形の高さと同じ（5 点）"), Mismatch, 0);
		}
		else
		{
			AddWarning(TEXT("編集中のワールドに地面の高さのサブシステムが無い（または地形が登録されていない）ため、地面の高さの比較を省いた"));
		}
	}

	// 6. 分類が無い世界に反映し直すと、世界情報の分類が空になる。
	{
		FEvsWorldDoc NoMask = Doc;
		NoMask.Terrain.TerrainMask.Reset();
		NoMask.TerrainMaskData.Reset();
		NoMask.World.GridSpacingM = 2.0;
		const FEvsApplyResult Again = EvsWorldApplier::Apply(World, NoMask, false);
		TestTrue(TEXT("分類なしで反映し直せる（建物などだけ）"), Again.bOk);
		if (WorldInfo)
		{
			TestFalse(TEXT("分類のない世界へ反映すると、世界情報の分類が空になる"), WorldInfo->HasTerrainMask());
		}
	}

	// 後片付け：保存せずに閉じる。
	EvsWorldApplier::ClearGeneratedActors(World);
	UEditorLoadingAndSavingUtils::NewBlankMap(false);
	IFileManager::Get().DeleteDirectory(*OutDir, false, true);

	TestTrue(FString::Printf(TEXT("高さの書き込みが 120 秒以内（%.2f 秒）"), Applied.HeightSeconds), Applied.HeightSeconds <= 120.0);
	AddInfo(FString::Printf(TEXT("取り込み %.2f 秒、反映の全体 %.2f 秒（高さ %.2f 秒・合成 %.2f 秒・生成物 %.2f 秒）。町 %d・街路 %d・街道 %d・建物 %d（置けなかった建物 %d）"),
		ImportSeconds, ApplySeconds, Applied.HeightSeconds, Applied.MergeSeconds, Applied.ActorSeconds, Imported.TownsCreated, Applied.Streets, Applied.Highways, Applied.Buildings, Applied.Unplaced));
	UE_LOG(LogTemp, Display, TEXT("地図画像の世界の反映：取り込み %.2f 秒、反映の全体 %.2f 秒（高さ %.2f 秒・合成 %.2f 秒・生成物 %.2f 秒）"),
		ImportSeconds, ApplySeconds, Applied.HeightSeconds, Applied.MergeSeconds, Applied.ActorSeconds);
	return true;
}

#endif
