// 先行検証 V2：Landscape の編集レイヤーへ、コードから高さを書けるか（実装計画「先行検証の項目」）。
// 仕様は M1-06「高さの書き込み」。ここで確かめた呼び出し方を、後で正式な反映処理（FEvsApplier）に使う。
// レイヤーの合成に GPU を使うため、-nullrhi ではなく -RenderOffscreen で実行する（Tools/test_gpu.bat）。
// -nullrhi では合成が行われず、衝突の面が平らなまま残ることを確かめてある（2026-11-27）。
// そのため名前を「EvsGpu.」で始め、GPU を使わない普段の試験（Tools/test.bat、絞り込み「Evs.」）に含めない。
#include "Misc/AutomationTest.h"
#include "Editor.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "Landscape.h"
#include "LandscapeInfo.h"
#include "LandscapeEdit.h"
#include "LandscapeDataAccess.h"
#include "LandscapeEditLayer.h"
#include "LandscapeHeightfieldCollisionComponent.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "RHIGlobals.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsRiskV2
{
	const EAutomationTestFlags TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	// M1-06 の高さの変換式：値 = round((高さcm − 位置Z) / 縮尺Z × 128) + 32768（0〜65535 に切る）。
	uint16 Rv2HeightCmToValue(double HeightCm, double LandscapeZ, double ScaleZ)
	{
		const double Value = FMath::RoundHalfFromZero((HeightCm - LandscapeZ) / ScaleZ * 128.0) + 32768.0;
		return static_cast<uint16>(FMath::Clamp(Value, 0.0, 65535.0));
	}

	double ValueToHeightCm(uint16 Value, double LandscapeZ, double ScaleZ)
	{
		return LandscapeZ + (static_cast<double>(Value) - 32768.0) / 128.0 * ScaleZ;
	}

	// GPU を使わない実行（-nullrhi）では、Landscape のレイヤーの合成が行われない。紛らわしい失敗にせず、理由をはっきり出す。
	bool RequireGpu(FAutomationTestBase* Test)
	{
		if (GUsingNullRHI)
		{
			Test->AddError(TEXT("この試験は GPU が要る。-nullrhi ではなく -RenderOffscreen で実行する（Tools/test_gpu.bat）"));
			return false;
		}
		return true;
	}

	// 試験だけで使うエディター用のワールド。利用者が開いているレベルには触れない。
	struct FScopedEditorWorld
	{
		UWorld* World = nullptr;

		FScopedEditorWorld()
		{
			World = UWorld::CreateWorld(EWorldType::Editor, false, TEXT("EvsRiskV2World"));
			FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Editor);
			Context.SetCurrentWorld(World);
			World->UpdateWorldComponents(true, true);
		}

		~FScopedEditorWorld()
		{
			if (World)
			{
				GEngine->DestroyWorldContext(World);
				World->DestroyWorld(false);
				World = nullptr;
			}
		}
	};

	// 平らな Landscape を作る。頂点の数は (コンポーネント数 × 1コンポーネントの升 + 1)。
	ALandscape* CreateFlatLandscape(UWorld* World, const FVector& Location, const FVector& Scale, int32 ComponentsPerSide, int32 Rv2NumSubsections, int32 Rv2SubsectionSizeQuads)
	{
		const int32 Rv2ComponentSizeQuads = Rv2NumSubsections * Rv2SubsectionSizeQuads;
		const int32 SizeVerts = ComponentsPerSide * Rv2ComponentSizeQuads + 1;
		TArray<uint16> Heights;
		Heights.Init(32768, SizeVerts * SizeVerts);

		FActorSpawnParameters SpawnParams;
		SpawnParams.ObjectFlags = RF_Transient;
		ALandscape* Landscape = World->SpawnActor<ALandscape>(Location, FRotator::ZeroRotator, SpawnParams);
		if (!Landscape)
		{
			return nullptr;
		}
		Landscape->SetActorScale3D(Scale);

		TMap<FGuid, TArray<uint16>> HeightDataPerLayer;
		HeightDataPerLayer.Add(FGuid(), MoveTemp(Heights));
		TMap<FGuid, TArray<FLandscapeImportLayerInfo>> MaterialLayerDataPerLayer;
		MaterialLayerDataPerLayer.Add(FGuid(), TArray<FLandscapeImportLayerInfo>());
		Landscape->Import(FGuid::NewGuid(), 0, 0, SizeVerts - 1, SizeVerts - 1, Rv2NumSubsections, Rv2SubsectionSizeQuads,
			HeightDataPerLayer, nullptr, MaterialLayerDataPerLayer, ELandscapeImportAlphamapType::Additive, MakeArrayView<const FLandscapeLayer>({}));
		Landscape->CreateLandscapeInfo();
		return Landscape;
	}

	// 試験用の高さ：矩形の中で、x と y に沿って変わる形（同じ値が並ぶだけの形では、書く位置のずれを見逃すため）。
	double PatternHeightCm(int32 X, int32 Y)
	{
		return 500.0 + X * 37.0 - Y * 23.0 + ((X * 7 + Y * 13) % 11) * 15.0;
	}
}

// 小さな地形で、書く・読み返す・合成後の衝突の高さを確かめる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsRiskV2LandscapeEditLayerTest, "EvsGpu.Risk.V2.LandscapeEditLayer", EvsRiskV2::TestFlags)
bool FEvsRiskV2LandscapeEditLayerTest::RunTest(const FString& Parameters)
{
	using namespace EvsRiskV2;
	if (!RequireGpu(this))
	{
		return false;
	}

	// M1-06 と同じ縮尺と高さの位置。広さだけ小さくする（2×2 コンポーネント、1コンポーネント 2×2 セクション・63 升）。
	const FVector Location(0.0, 0.0, 40000.0);
	const FVector Scale(100.0, 100.0, 200.0);
	const int32 SizeVerts = 2 * 126 + 1;

	// 仕様の変換式が、エンジンの変換と一致すること（式を自作したまま食い違わないように）。
	for (const double LocalZ : { -11200.0, -150.0, 0.0, 37.5, 1234.0, 91199.0 })
	{
		const uint16 Ours = Rv2HeightCmToValue(Location.Z + LocalZ, Location.Z, Scale.Z);
		const uint16 Engine = LandscapeDataAccess::GetTexHeight(static_cast<float>(LocalZ / Scale.Z));
		if (FMath::Abs(static_cast<int32>(Ours) - static_cast<int32>(Engine)) > 1)
		{
			AddError(FString::Printf(TEXT("高さの変換式がエンジンと食い違う：高さ %.1fcm で 仕様 %u・エンジン %u"), LocalZ, Ours, Engine));
		}
	}

	FScopedEditorWorld Scoped;
	if (!TestNotNull(TEXT("試験用のワールドを作れる"), Scoped.World))
	{
		return false;
	}
	ALandscape* Landscape = CreateFlatLandscape(Scoped.World, Location, Scale, 2, 2, 63);
	if (!TestNotNull(TEXT("Landscape を作れる"), Landscape))
	{
		return false;
	}
	ULandscapeInfo* Info = Landscape->GetLandscapeInfo();
	if (!TestNotNull(TEXT("Landscape の情報がある"), Info))
	{
		return false;
	}
	TestEqual(TEXT("コンポーネントの升の数が指定どおり"), Info->ComponentSizeQuads, 126);

	// 生成用の編集レイヤーを足す。
	const int32 LayerIndex = Landscape->CreateLayer(FName(TEXT("EVS_Generated")));
	const FLandscapeLayer* Layer = Landscape->GetLayerConst(LayerIndex);
	if (!TestNotNull(TEXT("編集レイヤー EVS_Generated を足せる"), Layer))
	{
		return false;
	}
	const FGuid LayerGuid = Layer->EditLayer->GetGuid();
	TestTrue(TEXT("名前でレイヤーを引ける"), Landscape->GetLayerIndex(FName(TEXT("EVS_Generated"))) == LayerIndex);

	// 矩形へ書く。コンポーネントの境目（126）をまたぐ範囲にする。
	const int32 X1 = 90, Y1 = 100, X2 = 170, Y2 = 160;
	const int32 Width = X2 - X1 + 1;
	const int32 Height = Y2 - Y1 + 1;
	TArray<uint16> Written;
	Written.SetNumUninitialized(Width * Height);
	for (int32 Y = Y1; Y <= Y2; ++Y)
	{
		for (int32 X = X1; X <= X2; ++X)
		{
			Written[(Y - Y1) * Width + (X - X1)] = Rv2HeightCmToValue(Location.Z + PatternHeightCm(X, Y), Location.Z, Scale.Z);
		}
	}
	const double WriteStart = FPlatformTime::Seconds();
	{
		FLandscapeEditDataInterface Edit(Info, LayerGuid);
		Edit.SetHeightData(X1, Y1, X2, Y2, Written.GetData(), 0, true);
		Edit.Flush();
	}
	const double WriteSeconds = FPlatformTime::Seconds() - WriteStart;

	// 同じレイヤーから読み返す。
	TArray<uint16> ReadBack;
	ReadBack.SetNumZeroed(Width * Height);
	{
		FLandscapeEditDataInterface Edit(Info, LayerGuid);
		Edit.GetHeightDataFast(X1, Y1, X2, Y2, ReadBack.GetData(), 0);
	}
	int32 Mismatch = 0;
	for (int32 Index = 0; Index < Written.Num(); ++Index)
	{
		Mismatch += (Written[Index] != ReadBack[Index]) ? 1 : 0;
	}
	TestEqual(TEXT("レイヤーから読み返した高さが、書いた値と完全に一致する"), Mismatch, 0);

	// 元のレイヤー（Import で作られた層）は書き換わっていない。
	{
		const FGuid BaseGuid = Landscape->GetLayerConst(0)->EditLayer->GetGuid();
		TArray<uint16> Base;
		Base.SetNumZeroed(Width * Height);
		FLandscapeEditDataInterface Edit(Info, BaseGuid);
		Edit.GetHeightDataFast(X1, Y1, X2, Y2, Base.GetData(), 0);
		int32 Changed = 0;
		for (const uint16 Value : Base)
		{
			Changed += (Value != 32768) ? 1 : 0;
		}
		TestEqual(TEXT("ほかのレイヤーは変わらない"), Changed, 0);
	}

	// 合成の前の衝突の高さ（対照）。書いただけで衝突が変わるなら、合成を待つ処理は要らないことになる。
	int32 ChangedBeforeMerge = 0;
	int32 CheckedBeforeMerge = 0;
	for (int32 Y = Y1; Y <= Y2; Y += 5)
	{
		for (int32 X = X1; X <= X2; X += 5)
		{
			const TOptional<float> Before = Landscape->GetHeightAtLocation(FVector(Location.X + X * Scale.X, Location.Y + Y * Scale.Y, Location.Z + 50000.0), EHeightfieldSource::Complex);
			++CheckedBeforeMerge;
			ChangedBeforeMerge += (Before.IsSet() && FMath::Abs(Before.GetValue() - Location.Z) > 0.8) ? 1 : 0;
		}
	}

	// レイヤーを合成し、衝突の形まで更新させる。M1-06 の「どの関数で確実に待てるか」をここで確かめる。
	const double MergeStart = FPlatformTime::Seconds();
	Landscape->ForceLayersFullUpdate();
	const double MergeSeconds = FPlatformTime::Seconds() - MergeStart;

	// 合成後の衝突の高さ。頂点の真上で測る。高さの刻み（縮尺 200 で約 1.6cm）の半分まで許す。
	int32 Checked = 0;
	int32 CollisionMismatch = 0;
	int32 Missing = 0;
	double WorstErrorCm = 0.0;
	for (int32 Y = Y1; Y <= Y2; Y += 5)
	{
		for (int32 X = X1; X <= X2; X += 5)
		{
			const double Expected = ValueToHeightCm(Written[(Y - Y1) * Width + (X - X1)], Location.Z, Scale.Z);
			const FVector Probe(Location.X + X * Scale.X, Location.Y + Y * Scale.Y, Expected + 5000.0);
			const TOptional<float> Actual = Landscape->GetHeightAtLocation(Probe, EHeightfieldSource::Complex);
			++Checked;
			if (!Actual.IsSet())
			{
				++Missing;
				continue;
			}
			const double Error = FMath::Abs(Actual.GetValue() - Expected);
			WorstErrorCm = FMath::Max(WorstErrorCm, Error);
			CollisionMismatch += (Error > 0.8) ? 1 : 0;
		}
	}
	TestEqual(TEXT("衝突の高さを全点で読める"), Missing, 0);
	TestEqual(TEXT("合成後の衝突の高さが、書いた高さと一致する（誤差 0.8cm 以内）"), CollisionMismatch, 0);

	// 書いていない場所は平らなまま。
	{
		const TOptional<float> Outside = Landscape->GetHeightAtLocation(FVector(Location.X + 20 * Scale.X, Location.Y + 20 * Scale.Y, Location.Z + 5000.0), EHeightfieldSource::Complex);
		TestTrue(TEXT("書いていない場所の高さは変わらない"), Outside.IsSet() && FMath::Abs(Outside.GetValue() - Location.Z) < 0.8);
	}

	UE_LOG(LogTemp, Display, TEXT("V2：書き込み %.3f 秒（%d×%d 頂点）、合成 %.3f 秒、衝突の点検 %d 点・最大誤差 %.3fcm、読み返しの不一致 %d、合成の前に衝突が変わっていた点 %d/%d"),
		WriteSeconds, Width, Height, MergeSeconds, Checked, WorstErrorCm, Mismatch, ChangedBeforeMerge, CheckedBeforeMerge);

	const FString Report = FString::Printf(
		TEXT("{\n  \"test\": \"EvsGpu.Risk.V2.LandscapeEditLayer\",\n  \"sizeVerts\": %d,\n  \"writeVerts\": [%d, %d],\n  \"writeSeconds\": %.4f,\n  \"mergeSeconds\": %.4f,\n")
		TEXT("  \"readBackMismatch\": %d,\n  \"collisionChecked\": %d,\n  \"collisionMismatch\": %d,\n  \"collisionMissing\": %d,\n  \"worstErrorCm\": %.4f,\n  \"collisionChangedBeforeMerge\": %d,\n  \"collisionCheckedBeforeMerge\": %d\n}\n"),
		SizeVerts, Width, Height, WriteSeconds, MergeSeconds, Mismatch, Checked, CollisionMismatch, Missing, WorstErrorCm, ChangedBeforeMerge, CheckedBeforeMerge);
	FFileHelper::SaveStringToFile(Report, *(FPaths::ProjectDir() / TEXT("Work") / TEXT("Risk") / TEXT("v2_editlayer_latest.json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	return true;
}

// 仕様の大きさ（4033×4033 頂点）で、書き込みの時間を測る。M1-08 P0 の受入条件：256m 四方で 1 秒以内、全面で 120 秒以内。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsRiskV2LandscapeFullSizeTest, "EvsGpu.Risk.V2.LandscapeFullSize", EvsRiskV2::TestFlags)
bool FEvsRiskV2LandscapeFullSizeTest::RunTest(const FString& Parameters)
{
	using namespace EvsRiskV2;
	if (!RequireGpu(this))
	{
		return false;
	}

	// M1-06 の設定：位置 (-201600, -201600, 40000)、縮尺 (100, 100, 200)、32×32 コンポーネント、2×2 セクション・63 升。
	const FVector Location(-201600.0, -201600.0, 40000.0);
	const FVector Scale(100.0, 100.0, 200.0);
	const int32 SizeVerts = 32 * 126 + 1;

	FScopedEditorWorld Scoped;
	const double CreateStart = FPlatformTime::Seconds();
	ALandscape* Landscape = CreateFlatLandscape(Scoped.World, Location, Scale, 32, 2, 63);
	const double CreateSeconds = FPlatformTime::Seconds() - CreateStart;
	if (!TestNotNull(TEXT("4033×4033 の Landscape を作れる"), Landscape))
	{
		return false;
	}
	ULandscapeInfo* Info = Landscape->GetLandscapeInfo();
	if (!TestNotNull(TEXT("Landscape の情報がある"), Info))
	{
		return false;
	}
	const int32 LayerIndex = Landscape->CreateLayer(FName(TEXT("EVS_Generated")));
	const FGuid LayerGuid = Landscape->GetLayerConst(LayerIndex)->EditLayer->GetGuid();

	auto WriteRect = [&](int32 X1, int32 Y1, int32 X2, int32 Y2) -> double
	{
		const int32 Width = X2 - X1 + 1;
		TArray<uint16> Data;
		Data.SetNumUninitialized(Width * (Y2 - Y1 + 1));
		for (int32 Y = Y1; Y <= Y2; ++Y)
		{
			for (int32 X = X1; X <= X2; ++X)
			{
				Data[(Y - Y1) * Width + (X - X1)] = Rv2HeightCmToValue(Location.Z + PatternHeightCm(X % 200, Y % 200), Location.Z, Scale.Z);
			}
		}
		const double Start = FPlatformTime::Seconds();
		FLandscapeEditDataInterface Edit(Info, LayerGuid);
		Edit.SetHeightData(X1, Y1, X2, Y2, Data.GetData(), 0, true);
		Edit.Flush();
		return FPlatformTime::Seconds() - Start;
	};

	// 256m 四方（257×257 頂点）。コンポーネントの境目をまたぐ位置。
	const double TileSeconds = WriteRect(1000, 1000, 1256, 1256);
	// 全面。
	const double FullSeconds = WriteRect(0, 0, SizeVerts - 1, SizeVerts - 1);
	const double MergeStart = FPlatformTime::Seconds();
	Landscape->ForceLayersFullUpdate();
	const double MergeSeconds = FPlatformTime::Seconds() - MergeStart;

	// 合成後の衝突を、決まった 1000 点で調べる。
	int32 Mismatch = 0;
	int32 Missing = 0;
	for (int32 Index = 0; Index < 1000; ++Index)
	{
		const int32 X = (Index * 7919) % SizeVerts;
		const int32 Y = (Index * 104729) % SizeVerts;
		const double Expected = ValueToHeightCm(Rv2HeightCmToValue(Location.Z + PatternHeightCm(X % 200, Y % 200), Location.Z, Scale.Z), Location.Z, Scale.Z);
		const TOptional<float> Actual = Landscape->GetHeightAtLocation(FVector(Location.X + X * Scale.X, Location.Y + Y * Scale.Y, Expected + 5000.0), EHeightfieldSource::Complex);
		if (!Actual.IsSet())
		{
			++Missing;
			continue;
		}
		Mismatch += (FMath::Abs(Actual.GetValue() - Expected) > 0.8) ? 1 : 0;
	}
	TestEqual(TEXT("衝突の高さを全点で読める"), Missing, 0);
	TestEqual(TEXT("合成後の衝突の高さが、書いた高さと一致する（1000 点）"), Mismatch, 0);
	TestTrue(FString::Printf(TEXT("256m 四方の書き込みが 1 秒以内（%.3f 秒）"), TileSeconds), TileSeconds <= 1.0);
	TestTrue(FString::Printf(TEXT("全面の書き込みが 120 秒以内（%.3f 秒）"), FullSeconds), FullSeconds <= 120.0);

	UE_LOG(LogTemp, Display, TEXT("V2 全面：作成 %.2f 秒、256m 四方の書き込み %.3f 秒、全面の書き込み %.2f 秒、合成 %.2f 秒、衝突の不一致 %d・読めない点 %d"),
		CreateSeconds, TileSeconds, FullSeconds, MergeSeconds, Mismatch, Missing);
	const FString Report = FString::Printf(
		TEXT("{\n  \"test\": \"EvsGpu.Risk.V2.LandscapeFullSize\",\n  \"sizeVerts\": %d,\n  \"createSeconds\": %.3f,\n  \"tileWriteSeconds\": %.4f,\n  \"fullWriteSeconds\": %.3f,\n  \"mergeSeconds\": %.3f,\n  \"collisionMismatch\": %d,\n  \"collisionMissing\": %d\n}\n"),
		SizeVerts, CreateSeconds, TileSeconds, FullSeconds, MergeSeconds, Mismatch, Missing);
	FFileHelper::SaveStringToFile(Report, *(FPaths::ProjectDir() / TEXT("Work") / TEXT("Risk") / TEXT("v2_fullsize_latest.json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	return true;
}

#endif
