// 取り込んだ世界 W1（WorldData/W1。読むだけ）を試験の世界へ反映し、見た目を確かめる画像を 5 枚撮る。
// 地面の色は仮の色付け（EvsTerrainPaint。見た目の確認のための仮で、正式な地表の材質ではない）。
// Landscape の合成と画像の描画に GPU が要るので、名前を「EvsGpu.」で始め、Tools/test_gpu.bat で実行する（決定記録 DEC-076）。
// 画像は Work/Screens/<世界>_<名前>.png へ書く（Work は git に入らない）。T1 も同じ撮り方で撮る（EvsGpu.Editor.WorldGen.ShotT1）。
#include "Misc/AutomationTest.h"
#include "AssetCompilingManager.h"
#include "Components/LightComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/SkyLightComponent.h"
#include "Editor.h"
#include "Engine/DirectionalLight.h"
#include "Engine/SceneCapture2D.h"
#include "Engine/SkyLight.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "Landscape.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "RHIGlobals.h"
#include "RenderingThread.h"
#include "ShaderCompiler.h"
#include "TextureResource.h"
#include "EvsMapImport.h"
#include "EvsWorldApplier.h"
#include "EvsWorldDoc.h"
#include "EvsWorldGen.h"
#include "EvsGroundSubsystem.h"
#include "EvsStoryWorld.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsShotW1Test
{
	const EAutomationTestFlags TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	constexpr int32 ShotWidth = 1600;
	constexpr int32 ShotHeight = 900;
	// 光の強さは仮の値（露出を固定にしているので、暗い・明るすぎるときはここを調整する）。
	constexpr float SunIntensity = 3.0f;
	constexpr float FillIntensity = 0.6f;
	constexpr float SkyIntensity = 1.0f;

	struct FShotView
	{
		FString Name;
		FVector LocationCm = FVector::ZeroVector;
		FRotator Rotation = FRotator::ZeroRotator;
		float FovDeg = 60.0f;
		double OrthoWidthCm = 0.0;	// 0 より大きければ正射影
	};

	struct FShotStats
	{
		double Mean = 0.0;
		double StdDev = 0.0;
		int32 Min = 255;
		int32 Max = 0;
	};

	// 画素（列 Col・行 Row。行 0 が北）の中心を世界座標［m］へ。+X が北、+Y が東。
	FVector2D PixelToWorldM(const FEvsTerrainMask& Mask, double SizeM, double Col, double Row)
	{
		const double CellM = SizeM / Mask.Width;
		return FVector2D(SizeM * 0.5 - (Row + 0.5) * CellM, (Col + 0.5) * CellM - SizeM * 0.5);
	}

	// 注視点から見て、方位 AzimuthDeg（北 +X を 0 度、東 +Y を 90 度。180 が南、225 が南西）の側へ、距離・仰角で離れた位置から注視点を見る視点。
	FShotView ObliqueView(const FString& Name, const FVector& TargetCm, double DistanceM, double ElevationDeg, double AzimuthDeg, float FovDeg)
	{
		const double Az = FMath::DegreesToRadians(AzimuthDeg);
		const double El = FMath::DegreesToRadians(ElevationDeg);
		const double Dist = DistanceM * 100.0;
		const FVector Offset(FMath::Cos(El) * FMath::Cos(Az) * Dist, FMath::Cos(El) * FMath::Sin(Az) * Dist, FMath::Sin(El) * Dist);
		FShotView View;
		View.Name = Name;
		View.LocationCm = TargetCm + Offset;
		View.Rotation = (-Offset).Rotation();
		View.FovDeg = FovDeg;
		return View;
	}

	// 4 近傍のつながりで、いちばん大きな塊（Class の画素）を探す。見つかれば true で、重心の画素と画素数を返す。
	bool FindLargestRegion(const FEvsTerrainMask& Mask, EEvsTerrainClass Class, FVector2D& OutCenterPx, int32& OutCount)
	{
		TArray<uint8> Visited;
		Visited.SetNumZeroed(Mask.Width * Mask.Height);
		TArray<int32> Stack;
		OutCount = 0;
		for (int32 Start = 0; Start < Mask.Width * Mask.Height; ++Start)
		{
			if (Visited[Start] || Mask.Classes[Start] != static_cast<uint8>(Class))
			{
				continue;
			}
			int32 Count = 0;
			double SumX = 0.0;
			double SumY = 0.0;
			Stack.Reset();
			Stack.Add(Start);
			Visited[Start] = 1;
			while (Stack.Num() > 0)
			{
				const int32 Index = Stack.Pop();
				const int32 X = Index % Mask.Width;
				const int32 Y = Index / Mask.Width;
				++Count;
				SumX += X;
				SumY += Y;
				const int32 Next[4][2] = {{X - 1, Y}, {X + 1, Y}, {X, Y - 1}, {X, Y + 1}};
				for (const int32* N : Next)
				{
					if (Mask.InRange(N[0], N[1]))
					{
						const int32 NextIndex = N[1] * Mask.Width + N[0];
						if (!Visited[NextIndex] && Mask.Classes[NextIndex] == static_cast<uint8>(Class))
						{
							Visited[NextIndex] = 1;
							Stack.Add(NextIndex);
						}
					}
				}
			}
			if (Count > OutCount)
			{
				OutCount = Count;
				OutCenterPx = FVector2D(SumX / Count, SumY / Count);
			}
		}
		return OutCount > 0;
	}

	// 画像を描いて PNG に書き、明るさの統計を返す。失敗したら false。
	bool CaptureShot(UWorld* World, const FShotView& View, FString& OutPath, FShotStats& OutStats)
	{
		UTextureRenderTarget2D* Target = NewObject<UTextureRenderTarget2D>();
		Target->InitCustomFormat(ShotWidth, ShotHeight, PF_B8G8R8A8, false);
		Target->UpdateResourceImmediate(true);
		ASceneCapture2D* Capture = World->SpawnActor<ASceneCapture2D>(View.LocationCm, View.Rotation);
		if (!Capture)
		{
			return false;
		}
		USceneCaptureComponent2D* Component = Capture->GetCaptureComponent2D();
		Component->TextureTarget = Target;
		Component->CaptureSource = ESceneCaptureSource::SCS_FinalColorLDR;
		Component->FOVAngle = View.FovDeg;
		if (View.OrthoWidthCm > 0.0)
		{
			Component->ProjectionType = ECameraProjectionMode::Orthographic;
			Component->OrthoWidth = static_cast<float>(View.OrthoWidthCm);
		}
		Component->bCaptureEveryFrame = false;
		Component->bCaptureOnMovement = false;
		// 露出を固定にする（撮るたびに明るさが変わらないように）。
		Component->ShowFlags.SetEyeAdaptation(false);
		// 材質のシェーダーなどの用意が済むのを待ってから、2 回描く（1 回目は用意の途中のことがある）。
		if (GShaderCompilingManager)
		{
			GShaderCompilingManager->FinishAllCompilation();
		}
		FAssetCompilingManager::Get().FinishAllCompilation();
		Component->CaptureScene();
		Component->CaptureScene();
		FlushRenderingCommands();
		TArray<FColor> Pixels;
		FTextureRenderTargetResource* Resource = Target->GameThread_GetRenderTargetResource();
		const bool bRead = Resource && Resource->ReadPixels(Pixels);
		World->EditorDestroyActor(Capture, false);
		if (!bRead || Pixels.Num() != ShotWidth * ShotHeight)
		{
			return false;
		}
		double Sum = 0.0;
		double SumSq = 0.0;
		OutStats = FShotStats();
		for (FColor& Pixel : Pixels)
		{
			const double Luma = 0.299 * Pixel.R + 0.587 * Pixel.G + 0.114 * Pixel.B;
			Sum += Luma;
			SumSq += Luma * Luma;
			OutStats.Min = FMath::Min(OutStats.Min, static_cast<int32>(Luma));
			OutStats.Max = FMath::Max(OutStats.Max, static_cast<int32>(Luma));
			Pixel.A = 255;
		}
		OutStats.Mean = Sum / Pixels.Num();
		OutStats.StdDev = FMath::Sqrt(FMath::Max(0.0, SumSq / Pixels.Num() - OutStats.Mean * OutStats.Mean));
		TArray64<uint8> Png;
		FImageUtils::PNGCompressImageArray(ShotWidth, ShotHeight, TArrayView64<const FColor>(Pixels.GetData(), Pixels.Num()), Png);
		const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Work") / TEXT("Screens"));
		IFileManager::Get().MakeDirectory(*Dir, true);
		OutPath = Dir / (View.Name + TEXT(".png"));	// 名前に世界の ID を含める（W1_Top など）
		return FFileHelper::SaveArrayToFile(Png, *OutPath);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldGenShotW1Test, "EvsGpu.Editor.WorldGen.ShotW1", EvsShotW1Test::TestFlags)
bool FEvsWorldGenShotW1Test::RunTest(const FString& Parameters)
{
	using namespace EvsShotW1Test;
	if (GUsingNullRHI)
	{
		AddError(TEXT("この試験は GPU が要る。-nullrhi ではなく -RenderOffscreen で実行する（Tools/test_gpu.bat）"));
		return false;
	}
	UWorld* World = UEditorLoadingAndSavingUtils::NewBlankMap(false);
	if (!TestNotNull(TEXT("新しい空のマップ"), World))
	{
		return false;
	}

	// 1. W1 を読む（書き換えない）。
	const FString WorldDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData") / TEXT("W1"));
	FEvsWorldDoc Doc;
	TArray<FString> LoadErrors;
	const bool bLoaded = EvsWorldDocIO::Load(WorldDir, Doc, LoadErrors);
	for (const FString& Error : LoadErrors)
	{
		AddError(Error);
	}
	if (!TestTrue(TEXT("W1 を読み込める"), bLoaded) || !TestTrue(TEXT("W1 は分類つき"), Doc.TerrainMaskData.IsValid() && Doc.TerrainMaskData->Width > 0))
	{
		return false;
	}
	const FEvsTerrainMask& Mask = *Doc.TerrainMaskData;
	const double SizeM = static_cast<double>(Doc.World.SizeM);

	// 2. 試験の世界へ反映する。
	const FEvsApplyResult Applied = EvsWorldApplier::Apply(World, Doc);
	if (!TestTrue(FString::Printf(TEXT("反映できる（%s）"), *Applied.Error), Applied.bOk))
	{
		return false;
	}
	ALandscape* Landscape = EvsWorldApplier::FindLandscape(World);
	if (TestNotNull(TEXT("Landscape ができる"), Landscape))
	{
		TestTrue(TEXT("Landscape に仮の色付けの材質が付く"), Landscape->LandscapeMaterial != nullptr);
	}

	// 3. 光。太陽（北西から南東へ、斜め上から）、向かい側の弱い補助の光、空の光。
	ADirectionalLight* Sun = World->SpawnActor<ADirectionalLight>(FVector::ZeroVector, FRotator(-40.0, 135.0, 0.0));
	ADirectionalLight* Fill = World->SpawnActor<ADirectionalLight>(FVector::ZeroVector, FRotator(-30.0, -45.0, 0.0));
	ASkyLight* Sky = World->SpawnActor<ASkyLight>(FVector(0.0, 0.0, 100000.0), FRotator::ZeroRotator);
	if (!TestNotNull(TEXT("太陽の光"), Sun) || !TestNotNull(TEXT("補助の光"), Fill) || !TestNotNull(TEXT("空の光"), Sky))
	{
		return false;
	}
	Sun->GetLightComponent()->SetMobility(EComponentMobility::Movable);
	Sun->GetLightComponent()->SetIntensity(SunIntensity);
	Fill->GetLightComponent()->SetMobility(EComponentMobility::Movable);
	Fill->GetLightComponent()->SetIntensity(FillIntensity);
	Fill->GetLightComponent()->SetCastShadows(false);
	Sky->GetLightComponent()->SetMobility(EComponentMobility::Movable);
	Sky->GetLightComponent()->SetIntensity(SkyIntensity);
	Sky->GetLightComponent()->RecaptureSky();

	// 4. 視点を決める（高さの計算は、基本地形 ＋ 町のならし）。
	const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
	const FEvsTerrainSampler BaseSampler = Doc.MakeTerrainSampler();
	const FEvsGenTerrain Terrain(BaseSampler, Plan.Pads);
	auto TargetCm = [&](const FVector2D& PointM, double LiftM)
	{
		return FVector(PointM.X * 100.0, PointM.Y * 100.0, (FMath::Max(Terrain.HeightM(PointM.X, PointM.Y), Doc.Terrain.SeaLevelM) + LiftM) * 100.0);
	};

	TArray<FShotView> Views;
	{	// (a) 真上から全体（画像の上が北、右が東）。正射影は真っ黒に写ったので、高い所から画角 30 度で撮る。
		FShotView View;
		View.Name = TEXT("W1_Top");
		View.FovDeg = 30.0f;
		const double WidthM = SizeM * static_cast<double>(ShotWidth) / ShotHeight * 1.05;
		View.LocationCm = FVector(0.0, 0.0, WidthM * 0.5 / FMath::Tan(FMath::DegreesToRadians(15.0)) * 100.0);
		View.Rotation = FRotator(-90.0, 0.0, 0.0);
		Views.Add(View);
	}
	// (b) 南西の上空から斜めに全体。
	Views.Add(ObliqueView(TEXT("W1_SouthWest"), FVector(0.0, 0.0, 0.0), 9500.0, 40.0, 225.0, 70.0f));

	// (c) 北の山脈：画像の上 40% にある山・高い山の画素の重心を、南から斜めに。
	{
		double SumCol = 0.0;
		double SumRow = 0.0;
		int32 Count = 0;
		for (int32 Row = 0; Row < Mask.Height * 4 / 10; ++Row)
		{
			for (int32 Col = 0; Col < Mask.Width; ++Col)
			{
				const EEvsTerrainClass Class = Mask.Get(Col, Row);
				if (Class == EEvsTerrainClass::Mountain || Class == EEvsTerrainClass::HighMountain)
				{
					SumCol += Col;
					SumRow += Row;
					++Count;
				}
			}
		}
		if (!TestTrue(TEXT("北の山の画素がある"), Count > 0))
		{
			return false;
		}
		const FVector2D CenterM = PixelToWorldM(Mask, SizeM, SumCol / Count, SumRow / Count);
		AddInfo(FString::Printf(TEXT("北の山脈の重心 (%.0f, %.0f)m、画素 %d"), CenterM.X, CenterM.Y, Count));
		Views.Add(ObliqueView(TEXT("W1_NorthRange"), TargetCm(CenterM, 0.0), 2800.0, 25.0, 180.0, 60.0f));
	}

	// (d) いちばん大きな砂地。
	{
		FVector2D CenterPx = FVector2D(Mask.Width * 0.25, Mask.Height * 0.25);
		int32 Count = 0;
		FVector2D CenterM = FVector2D::ZeroVector;
		if (FindLargestRegion(Mask, EEvsTerrainClass::Sand, CenterPx, Count))
		{
			CenterM = PixelToWorldM(Mask, SizeM, CenterPx.X, CenterPx.Y);
		}
		else
		{
			AddWarning(TEXT("砂地の画素が無いので、世界の中心を撮る"));
		}
		AddInfo(FString::Printf(TEXT("最大の砂地の重心 画素 (%.0f, %.0f)・世界 (%.0f, %.0f)m、画素 %d"), CenterPx.X, CenterPx.Y, CenterM.X, CenterM.Y, Count));
		Views.Add(ObliqueView(TEXT("W1_Sand"), TargetCm(CenterM, 0.0), 1800.0, 30.0, 180.0, 60.0f));
	}

	// (e) 町を 1 つ近くから（最初の町）。
	if (!TestTrue(TEXT("町がある"), Doc.Towns.Num() > 0))
	{
		return false;
	}
	{
		const FEvsTownDef& Town = Doc.Towns[0];
		AddInfo(FString::Printf(TEXT("撮る町 %s %s (%.0f, %.0f)m"), *Town.Id, *Town.Name, Town.Center.X, Town.Center.Y));
		Views.Add(ObliqueView(TEXT("W1_Town"), TargetCm(Town.Center, 5.0), 320.0, 30.0, 180.0, 60.0f));
	}

	// (e2) ガレリアの南西：手置きの中央神殿・療養所と、市場の下の共同井戸のあたり（DEC-323）。北東の上空から斜めに。
	if (const FEvsTownDef* Galeria = Doc.FindTown(TEXT("TWN-000008")))
	{
		Views.Add(ObliqueView(TEXT("W1_Galeria"), TargetCm(Galeria->Center + FVector2D(-36.0, -24.0), 0.0), 110.0, 40.0, 45.0, 60.0f));
		// 大階段（DEC-324）：石段の下（西）と脇の荷車坂が見えるよう、南西の斜め上から。
		Views.Add(ObliqueView(TEXT("W1_GrandStair"), TargetCm(Galeria->Center + FVector2D(-39.0, 6.0), 1.0), 45.0, 30.0, 225.0, 60.0f));
	}
	else
	{
		AddError(TEXT("ガレリア（TWN-000008）が世界に無い"));
	}

	// (f) サイナス城下と、山崩れの湖へ続く川（DEC-314）。町と湖の中ほどを、南東の上空から斜めに。
	if (const FEvsTownDef* Sinas = Doc.FindTown(TEXT("TWN-000801")))
	{
		const FVector2D Mid = (Sinas->Center + FVector2D(-686.0, -3196.0)) * 0.5;
		Views.Add(ObliqueView(TEXT("W1_SinasRiver"), TargetCm(Mid, 0.0), 900.0, 40.0, 135.0, 60.0f));
	}
	else
	{
		AddWarning(TEXT("サイナス城下（TWN-000801）が無いので、川の画像を省いた"));
	}

	// (g) 南東の山の中の段々の町アルデラ（仕様書の呼び名はラゴン城。DEC-330・483）。段と壁と坂の道が見えるよう、2 方向の斜め上から。
	if (const FEvsTownDef* Ragon = Doc.FindTown(TEXT("TWN-001602")))
	{
		Views.Add(ObliqueView(TEXT("W1_RagonCastle"), TargetCm(Ragon->Center, 0.0), 230.0, 35.0, 135.0, 60.0f));
		Views.Add(ObliqueView(TEXT("W1_RagonCastleBack"), TargetCm(Ragon->Center, 0.0), 230.0, 35.0, 315.0, 60.0f));
	}
	else
	{
		AddWarning(TEXT("アルデラ（TWN-001602）が無いので、段々の城の画像を省いた"));
	}

	// (h) ミレトからアルデラへ登る山道（DEC-332）。山の斜面の折り返しが見えるよう、2 方向の斜め上から。
	{
		const FEvsTownDef* Miret = Doc.FindTown(TEXT("TWN-000036"));
		const FEvsTownDef* RagonTown = Doc.FindTown(TEXT("TWN-001602"));
		if (Miret && RagonTown)
		{
			const FVector2D Mid = (Miret->Center + RagonTown->Center) * 0.5;
			Views.Add(ObliqueView(TEXT("W1_MountainTrail"), TargetCm(Mid, 0.0), 700.0, 40.0, 135.0, 60.0f));
			Views.Add(ObliqueView(TEXT("W1_MountainTrailBack"), TargetCm(Mid, 0.0), 700.0, 40.0, 315.0, 60.0f));
		}
		else
		{
			AddWarning(TEXT("ミレト（TWN-000036）かアルデラが無いので、山道の画像を省いた"));
		}
	}

	// 5. 撮って、画像ができて、真っ黒・真っ白でないことを確かめる。
	for (const FShotView& View : Views)
	{
		FString Path;
		FShotStats Stats;
		const bool bShot = CaptureShot(World, View, Path, Stats);
		if (!TestTrue(FString::Printf(TEXT("%s：画像を撮って書ける"), *View.Name), bShot))
		{
			continue;
		}
		TestTrue(FString::Printf(TEXT("%s：ファイルがある"), *View.Name), IFileManager::Get().FileSize(*Path) > 0);
		TestTrue(FString::Printf(TEXT("%s：真っ黒でも真っ白でもない（平均 %.1f・ばらつき %.1f・最小 %d・最大 %d）"), *View.Name, Stats.Mean, Stats.StdDev, Stats.Min, Stats.Max),
			Stats.Mean > 3.0 && Stats.Mean < 252.0 && Stats.StdDev >= 2.0 && Stats.Max - Stats.Min >= 16);
		AddInfo(FString::Printf(TEXT("撮れた画像：%s（明るさ 平均 %.1f・ばらつき %.1f）"), *Path, Stats.Mean, Stats.StdDev));
	}

	// 6. 第 4 章で留め具を抜いたあとの古い橋（DEC-321）：前と後を同じ所から撮る。真ん中が無くなり、町の川に水が見えること。
	if (const FEvsGenBridge* OldBridge = Plan.Bridges.FindByPredicate([](const FEvsGenBridge& B) { return B.Id == TEXT("TWN-000801/RIV-001642"); }))
	{
		const FVector2D Mid = (OldBridge->StartM + OldBridge->EndM) * 0.5;
		const FVector Target(Mid.X * 100.0, Mid.Y * 100.0, OldBridge->DeckHeightM * 100.0);
		TArray<FEvsStoryRiver> StoryRivers;
		TArray<FEvsStoryBridge> StoryBridges;
		EvsStoryWorld::CollectFromPlan(Plan, StoryRivers, StoryBridges);
		UEvsGroundSubsystem* Ground = World->GetSubsystem<UEvsGroundSubsystem>();
		if (TestNotNull(TEXT("地面の問い合わせがある"), Ground))
		{
			Ground->SetStoryGeometry(StoryRivers, StoryBridges);
			for (const bool bOut : { false, true })
			{
				TestTrue(FString::Printf(TEXT("古い橋の真ん中を%s"), bOut ? TEXT("外せる") : TEXT("戻せる")), EvsStoryWorld::SetBridgeSpanRemoved(World, OldBridge->Id, bOut));
				TestTrue(FString::Printf(TEXT("町の川に水を%s"), bOut ? TEXT("戻せる") : TEXT("戻さずにおける")), EvsStoryWorld::SetRiverRefilled(World, TEXT("RIV-001642"), bOut));
				const FShotView View = ObliqueView(bOut ? TEXT("W1_OldBridgeOut") : TEXT("W1_OldBridge"), Target, 70.0, 30.0, 135.0, 60.0f);
				FString Path;
				FShotStats Stats;
				if (TestTrue(FString::Printf(TEXT("%s：画像を撮って書ける"), *View.Name), CaptureShot(World, View, Path, Stats)))
				{
					AddInfo(FString::Printf(TEXT("撮れた画像：%s（明るさ 平均 %.1f・ばらつき %.1f）"), *Path, Stats.Mean, Stats.StdDev));
				}
			}
		}
	}
	else
	{
		AddError(TEXT("古い橋（TWN-000801/RIV-001642）が計画に無い"));
	}

	// 後片付け：保存せずに閉じる（画像は残す）。
	EvsWorldApplier::ClearGeneratedActors(World);
	UEditorLoadingAndSavingUtils::NewBlankMap(false);
	return true;
}

// 試験世界 T1 の絵（町 3 つ・川・街道・橋・植生）。W1 と同じ光と撮り方。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldGenShotT1Test, "EvsGpu.Editor.WorldGen.ShotT1", EvsShotW1Test::TestFlags)
bool FEvsWorldGenShotT1Test::RunTest(const FString& Parameters)
{
	using namespace EvsShotW1Test;
	if (GUsingNullRHI)
	{
		AddError(TEXT("この試験は GPU が要る。-nullrhi ではなく -RenderOffscreen で実行する（Tools/test_gpu.bat）"));
		return false;
	}
	UWorld* World = UEditorLoadingAndSavingUtils::NewBlankMap(false);
	FEvsWorldDoc Doc;
	TArray<FString> LoadErrors;
	if (!TestNotNull(TEXT("新しい空のマップ"), World) || !TestTrue(TEXT("T1 を読み込める"), EvsWorldDocIO::Load(FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData") / TEXT("T1")), Doc, LoadErrors)))
	{
		return false;
	}
	const FEvsApplyResult Applied = EvsWorldApplier::Apply(World, Doc);
	if (!TestTrue(FString::Printf(TEXT("反映できる（%s）"), *Applied.Error), Applied.bOk))
	{
		return false;
	}
	ADirectionalLight* Sun = World->SpawnActor<ADirectionalLight>(FVector::ZeroVector, FRotator(-40.0, 135.0, 0.0));
	ADirectionalLight* Fill = World->SpawnActor<ADirectionalLight>(FVector::ZeroVector, FRotator(-30.0, -45.0, 0.0));
	ASkyLight* Sky = World->SpawnActor<ASkyLight>(FVector(0.0, 0.0, 100000.0), FRotator::ZeroRotator);
	if (!Sun || !Fill || !Sky)
	{
		return false;
	}
	Sun->GetLightComponent()->SetMobility(EComponentMobility::Movable);
	Sun->GetLightComponent()->SetIntensity(SunIntensity);
	Fill->GetLightComponent()->SetMobility(EComponentMobility::Movable);
	Fill->GetLightComponent()->SetIntensity(FillIntensity);
	Fill->GetLightComponent()->SetCastShadows(false);
	Sky->GetLightComponent()->SetMobility(EComponentMobility::Movable);
	Sky->GetLightComponent()->SetIntensity(SkyIntensity);
	Sky->GetLightComponent()->RecaptureSky();

	const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
	const FEvsTerrainSampler BaseSampler = Doc.MakeTerrainSampler();
	const FEvsGenTerrain Terrain(BaseSampler, Plan);
	auto TargetCm = [&](const FVector2D& PointM, double LiftM) { return FVector(PointM.X * 100.0, PointM.Y * 100.0, (Terrain.HeightM(PointM.X, PointM.Y) + LiftM) * 100.0); };
	TArray<FShotView> Views;
	Views.Add(ObliqueView(TEXT("T1_Overview"), TargetCm(FVector2D(0.0, 0.0), 0.0), 3200.0, 45.0, 225.0, 70.0f));
	for (int32 I = 0; I < Doc.Towns.Num(); ++I)
	{
		const FEvsTownDef& Town = Doc.Towns[I];
		Views.Add(ObliqueView(FString::Printf(TEXT("T1_Town%d"), I + 1), TargetCm(Town.Center, 0.0), Town.RadiusM * 2.6, 40.0, 200.0, 60.0f));
	}
	for (int32 I = 0; I < Plan.Bridges.Num(); ++I)
	{
		const FEvsGenBridge& Bridge = Plan.Bridges[I];
		const FVector2D Mid = (Bridge.StartM + Bridge.EndM) * 0.5;
		Views.Add(ObliqueView(FString::Printf(TEXT("T1_Bridge%d"), I + 1), FVector(Mid.X * 100.0, Mid.Y * 100.0, Bridge.DeckHeightM * 100.0), 90.0, 25.0, 160.0, 60.0f));
	}
	for (const FShotView& View : Views)
	{
		FString Path;
		FShotStats Stats;
		if (TestTrue(FString::Printf(TEXT("%s：画像を撮って書ける"), *View.Name), CaptureShot(World, View, Path, Stats)))
		{
			TestTrue(FString::Printf(TEXT("%s：真っ黒でも真っ白でもない（平均 %.1f・ばらつき %.1f）"), *View.Name, Stats.Mean, Stats.StdDev), Stats.Mean > 3.0 && Stats.Mean < 252.0 && Stats.StdDev >= 2.0);
			AddInfo(FString::Printf(TEXT("撮れた画像：%s"), *Path));
		}
	}
	EvsWorldApplier::ClearGeneratedActors(World);
	UEditorLoadingAndSavingUtils::NewBlankMap(false);
	return true;
}

#endif
