// レベルエディターの形（実装計画「段階1 の残り」3 番）：試験世界を開いて生成し、レベルへ反映する。
// Landscape の合成に GPU が要るので、名前を「EvsGpu.」で始め、Tools/test_gpu.bat で実行する（決定記録 DEC-076）。
#include "Misc/AutomationTest.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Editor.h"
#include "Engine/SceneCapture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "Landscape.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "RHIGlobals.h"
#include "RenderingThread.h"
#include "TextureResource.h"
#include "EvsWorldActors.h"
#include "EvsWorldApplier.h"
#include "EvsWorldEditorSubsystem.h"
#include "EvsWorldGen.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsWorldGenApplyTest
{
	const EAutomationTestFlags TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	int32 CountKind(UWorld* World, const TCHAR* Kind)
	{
		int32 Count = 0;
		for (TActorIterator<AEvsGeneratedActor> It(World); It; ++It)
		{
			Count += (It->Kind == FName(Kind) && It->Tags.Contains(EvsWorldApplier::GeneratedTag())) ? 1 : 0;
		}
		return Count;
	}

	// 地面（Landscape の衝突）の高さ［cm］。読めなければ大きな負の値。
	double GroundCm(ALandscape* Landscape, const FVector2D& PointM)
	{
		const TOptional<float> Height = Landscape ? Landscape->GetHeightAtLocation(FVector(PointM.X * 100.0, PointM.Y * 100.0, 200000.0), EHeightfieldSource::Complex) : TOptional<float>();
		return Height.IsSet() ? Height.GetValue() : -1.0e9;
	}

	// 色だけを写す撮り方（光がなくても形が見える）で画像を保存する。
	bool SaveCapture(UWorld* World, const FVector& LocationCm, const FRotator& Rotation, float FovDeg, const FString& FileName)
	{
		UTextureRenderTarget2D* Target = NewObject<UTextureRenderTarget2D>();
		Target->InitCustomFormat(1280, 720, PF_B8G8R8A8, true);
		Target->UpdateResourceImmediate(true);
		ASceneCapture2D* Capture = World->SpawnActor<ASceneCapture2D>(LocationCm, Rotation);
		if (!Capture)
		{
			return false;
		}
		USceneCaptureComponent2D* Component = Capture->GetCaptureComponent2D();
		Component->TextureTarget = Target;
		Component->CaptureSource = ESceneCaptureSource::SCS_BaseColor;
		Component->FOVAngle = FovDeg;
		Component->bCaptureEveryFrame = false;
		Component->CaptureScene();
		FlushRenderingCommands();
		TArray<FColor> Pixels;
		FTextureRenderTargetResource* Resource = Target->GameThread_GetRenderTargetResource();
		const bool bRead = Resource && Resource->ReadPixels(Pixels);
		World->EditorDestroyActor(Capture, false);
		if (!bRead || Pixels.Num() != 1280 * 720)
		{
			return false;
		}
		for (FColor& Pixel : Pixels)
		{
			Pixel.A = 255;
		}
		TArray64<uint8> Png;
		FImageUtils::PNGCompressImageArray(1280, 720, TArrayView64<const FColor>(Pixels.GetData(), Pixels.Num()), Png);
		const FString Path = FPaths::ProjectDir() / TEXT("Work") / TEXT("Screens") / FileName;
		return FFileHelper::SaveArrayToFile(Png, *Path);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldGenApplyTest, "EvsGpu.Editor.WorldGen.ApplyT1", EvsWorldGenApplyTest::TestFlags)
bool FEvsWorldGenApplyTest::RunTest(const FString& Parameters)
{
	using namespace EvsWorldGenApplyTest;
	if (GUsingNullRHI)
	{
		AddError(TEXT("この試験は GPU が要る。-nullrhi ではなく -RenderOffscreen で実行する（Tools/test_gpu.bat）"));
		return false;
	}
	UEvsWorldEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UEvsWorldEditorSubsystem>() : nullptr;
	UWorld* World = UEditorLoadingAndSavingUtils::NewBlankMap(false);
	if (!TestNotNull(TEXT("レベルエディターのサブシステム"), Subsystem) || !TestNotNull(TEXT("新しい空のマップ"), World))
	{
		return false;
	}
	TArray<FString> Errors;
	if (!TestTrue(TEXT("試験世界 T1 を開ける"), Subsystem->OpenWorld(TEXT("T1"), Errors)))
	{
		return false;
	}

	// 1. 反映する。
	const FEvsApplyResult First = Subsystem->ApplyToLevel();
	if (!TestTrue(FString::Printf(TEXT("反映できる（%s）"), *First.Error), First.bOk))
	{
		Subsystem->CloseWorld();
		return false;
	}
	const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Subsystem->GetDoc());
	ALandscape* Landscape = EvsWorldApplier::FindLandscape(World);
	TestNotNull(TEXT("Landscape ができる"), Landscape);
	TestEqual(TEXT("建物が計画の数だけ置かれる"), CountKind(World, TEXT("Building")), Plan.Buildings.Num());
	TestEqual(TEXT("街路が計画の数だけ置かれる"), CountKind(World, TEXT("Street")), Plan.Streets.Num());
	TestEqual(TEXT("街道が計画の数だけ置かれる"), CountKind(World, TEXT("Highway")), Plan.Highways.Num());
	TestEqual(TEXT("建物の数は、試験世界の3つの町の種類ごとの数の合計（30 + 20 + 10 棟）"), Plan.Buildings.Num(), 60);
	// 川（中央の川 1本）の水面と、街道が川を渡る橋（A–B と B–C の 2 つ）。街路・街道・建物の数は川を足す前と同じ（川は街路・街道・建物の数に影響しない）。
	TestEqual(TEXT("川の水面が計画の数だけ置かれる"), CountKind(World, TEXT("RiverSurface")), Plan.Rivers.Num());
	TestEqual(TEXT("橋が計画の数だけ置かれる"), CountKind(World, TEXT("Bridge")), Plan.Bridges.Num());
	TestEqual(TEXT("試験世界の川は 1 本"), Plan.Rivers.Num(), 1);
	TestEqual(TEXT("試験世界の橋は 2 つ（A–B と B–C）"), Plan.Bridges.Num(), 2);
	TestEqual(TEXT("反映の結果の川の数"), First.Rivers, Plan.Rivers.Num());
	TestEqual(TEXT("反映の結果の橋の数"), First.Bridges, Plan.Bridges.Num());

	// 2. 高さ。町の中心はならした高さ。頂点の真上で測る（町の中心は 1m 単位）。高さの刻み 1.6cm に余裕を見て 2cm まで許す。
	const FEvsGenTerrain Terrain(Subsystem->GetDoc().MakeTerrainSettings(), Subsystem->GetDoc().Sketch.Mountains, Plan.Pads, Plan.Rivers);
	for (const FEvsGenTownPad& Pad : Plan.Pads)
	{
		const double Ground = GroundCm(Landscape, Pad.CenterM);
		TestTrue(FString::Printf(TEXT("%s：町の中心の地面がならした高さ（地面 %.1fcm・計画 %.1fcm）"), *Pad.TownId, Ground, Pad.HeightM * 100.0),
			FMath::Abs(Ground - Pad.HeightM * 100.0) <= 2.0);
	}
	{
		const FVector2D Plain(0.0, 1500.0);
		const double Ground = GroundCm(Landscape, Plain);
		TestTrue(FString::Printf(TEXT("町の外の地面が基本地形の高さ（地面 %.1fcm・計画 %.1fcm）"), Ground, Terrain.HeightM(Plain.X, Plain.Y) * 100.0),
			FMath::Abs(Ground - Terrain.HeightM(Plain.X, Plain.Y) * 100.0) <= 2.0);
	}
	int32 FloatingBuildings = 0;
	for (TActorIterator<AEvsGeneratedActor> It(World); It; ++It)
	{
		if (It->Kind == FName(TEXT("Building")))
		{
			const FVector Location = It->GetActorLocation();
			FloatingBuildings += FMath::Abs(GroundCm(Landscape, FVector2D(Location.X, Location.Y) * 0.01) - Location.Z) > 3.0 ? 1 : 0;
		}
	}
	TestEqual(TEXT("建物が地面の高さに立っている（3cm 以内）"), FloatingBuildings, 0);
	const bool bShot1 = SaveCapture(World, FVector(300.0 * 100.0 - 30000.0, -800.0 * 100.0, Plan.Pads[0].HeightM * 100.0 + 25000.0), FRotator(-45.0, 0.0, 0.0), 70.f, TEXT("worldgen_1_townA.png"));
	const bool bShot2 = SaveCapture(World, FVector(-150.0 * 100.0, 200.0 * 100.0, 300000.0), FRotator(-90.0, 0.0, 0.0), 90.f, TEXT("worldgen_2_overview.png"));
	TestTrue(TEXT("画像を保存できる"), bShot1 && bShot2);

	// 3. 町を動かして反映する。
	const FEvsTownDef TownC = Subsystem->GetDoc().Towns.Last();
	const FVector2D OldCenter = TownC.Center;
	const FVector2D NewCenter = OldCenter + FVector2D(300.0, 0.0);
	FString Error;
	TestTrue(TEXT("町を動かせる"), Subsystem->MoveTown(TownC.Id, NewCenter, Error));
	const FEvsApplyResult Second = Subsystem->ApplyToLevel();
	TestTrue(TEXT("動かした後も反映できる"), Second.bOk);
	TestNotEqual(TEXT("動かすと計画が変わる"), Second.PlanHash, First.PlanHash);
	TestEqual(TEXT("動かしても建物の数は同じ"), CountKind(World, TEXT("Building")), Plan.Buildings.Num());
	const FEvsGenPlan MovedPlan = EvsWorldGen::BuildPlan(Subsystem->GetDoc());
	const FEvsGenTerrain MovedTerrain(Subsystem->GetDoc().MakeTerrainSettings(), Subsystem->GetDoc().Sketch.Mountains, MovedPlan.Pads, MovedPlan.Rivers);
	const FEvsGenTownPad* MovedPad = MovedPlan.Pads.FindByPredicate([&TownC](const FEvsGenTownPad& Pad) { return Pad.TownId == TownC.Id; });
	if (TestNotNull(TEXT("動かした町のならす範囲がある"), MovedPad))
	{
		TestTrue(TEXT("新しい場所がならされる"), FMath::Abs(GroundCm(Landscape, NewCenter) - MovedPad->HeightM * 100.0) <= 2.0);
		TestTrue(TEXT("元の場所は基本地形の高さへ戻る"), FMath::Abs(GroundCm(Landscape, OldCenter) - MovedTerrain.GetBase().BaseHeight(OldCenter.X, OldCenter.Y) * 100.0) <= 2.0);
	}

	// 4. 意味データを保存して読み直し、反映すると同じ計画になる（正本の WorldData/T1 は書き換えない）。
	const FString TempDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Work") / TEXT("TestTemp") / TEXT("WorldGenApply"));
	IFileManager::Get().DeleteDirectory(*TempDir, false, true);
	TArray<FString> SaveErrors;
	FEvsWorldDoc Reloaded;
	if (TestTrue(TEXT("意味データを保存できる"), EvsWorldDocIO::Save(TempDir, Subsystem->GetDoc(), SaveErrors)) &&
		TestTrue(TEXT("保存した意味データを読み直せる"), EvsWorldDocIO::Load(TempDir, Reloaded, SaveErrors)))
	{
		const FEvsApplyResult Third = EvsWorldApplier::Apply(World, Reloaded);
		TestEqual(TEXT("読み直して反映すると、同じ計画になる"), Third.PlanHash, Second.PlanHash);
		TestEqual(TEXT("読み直して反映しても、建物の数は同じ"), CountKind(World, TEXT("Building")), Plan.Buildings.Num());
		TestTrue(TEXT("読み直して反映しても、町の中心の高さは同じ"), FMath::Abs(GroundCm(Landscape, NewCenter) - MovedPad->HeightM * 100.0) <= 2.0);
	}
	IFileManager::Get().DeleteDirectory(*TempDir, false, true);

	// 後片付け：正本を書き換えないよう、保存せずに閉じる。
	TestTrue(TEXT("生成物を消せる"), Subsystem->ClearGenerated() > 0);
	TestEqual(TEXT("消した後は建物が残らない"), CountKind(World, TEXT("Building")), 0);
	Subsystem->CloseWorld();
	UEditorLoadingAndSavingUtils::NewBlankMap(false);

	UE_LOG(LogTemp, Display, TEXT("レベルエディターの形：1回目 高さ %.2f 秒・合成 %.2f 秒・生成物 %.2f 秒、2回目 高さ %.2f 秒・合成 %.2f 秒・生成物 %.2f 秒"),
		First.HeightSeconds, First.MergeSeconds, First.ActorSeconds, Second.HeightSeconds, Second.MergeSeconds, Second.ActorSeconds);
	return true;
}

#endif
