#include "Misc/AutomationTest.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "EvsMapImport.h"
#include "EvsMapImportEditor.h"
#include "EvsWorldDoc.h"

#if WITH_DEV_AUTOMATION_TESTS

// 地図画像の取り込みの試験（画面は要らない。-nullrhi で動く）。
// 実際の画像 WorldData/Sources/world_map_reference.png は読むだけ。出力は Saved の下へ書く。WorldData には何も書かない。

namespace
{
	const EAutomationTestFlags EvsMapImportEditorTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	FString MieTestOutDir(const TCHAR* Name)
	{
		return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("EvsTests") / TEXT("MapImport") / Name);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEditorMapImportRealImageTest, "Evs.Editor.MapImport.RealImage", EvsMapImportEditorTestFlags)
bool FEvsEditorMapImportRealImageTest::RunTest(const FString& Parameters)
{
	const FString ImagePath = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData") / TEXT("Sources") / TEXT("world_map_reference.png"));
	if (!TestTrue(TEXT("地図の画像がある"), FPaths::FileExists(ImagePath)))
	{
		return false;
	}

	// 正本への書き込みは拒否する（何も書かれない）。
	{
		FEvsMapImportRequest Protected;
		Protected.ImagePath = ImagePath;
		Protected.OutputDir = FPaths::ProjectDir() / TEXT("WorldData") / TEXT("T1");
		Protected.WorldId = TEXT("T1");
		const FEvsMapImportResult Refused = EvsMapImportEditor::ImportMapImage(Protected);
		TestFalse(TEXT("出力先が WorldData/T1 なら拒否する"), Refused.bOk);
		TestTrue(TEXT("WorldData/T1 は保護された出力先"), EvsMapImportEditor::IsProtectedOutputDir(FPaths::ProjectDir() / TEXT("WorldData") / TEXT("T1")));
		TestTrue(TEXT("WorldData/T1 の中も保護された出力先"), EvsMapImportEditor::IsProtectedOutputDir(FPaths::ProjectDir() / TEXT("WorldData") / TEXT("T1") / TEXT("towns")));
		TestFalse(TEXT("Saved の下は保護されない"), EvsMapImportEditor::IsProtectedOutputDir(MieTestOutDir(TEXT("RealImage"))));
	}

	const FString OutDir = MieTestOutDir(TEXT("RealImage"));
	const FString OutDir2 = MieTestOutDir(TEXT("RealImage2"));
	IFileManager::Get().DeleteDirectory(*OutDir, false, true);
	IFileManager::Get().DeleteDirectory(*OutDir2, false, true);

	FEvsMapImportRequest Request;
	Request.ImagePath = ImagePath;
	Request.OutputDir = OutDir;
	Request.WorldId = TEXT("MAPTEST");
	Request.Name = TEXT("取り込み試験");
	Request.SizeM = 8064;
	Request.Seed = 20261128;
	const FEvsMapImportResult Result = EvsMapImportEditor::ImportMapImage(Request);
	AddInfo(Result.MakeSummary());
	for (const FString& Error : Result.Errors)
	{
		AddError(Error);
	}
	if (!TestTrue(TEXT("取り込める"), Result.bOk))
	{
		return false;
	}

	// 分類ごとの画素の数が、試作に近い（大まかに）。
	TestEqual(TEXT("画像の幅"), Result.ImageWidth, 1024);
	TestEqual(TEXT("画像の高さ"), Result.ImageHeight, 1024);
	const TArray<int32>& Counts = Result.ClassCounts;
	if (TestEqual(TEXT("分類の数"), Counts.Num(), static_cast<int32>(EEvsTerrainClass::Count)))
	{
		int32 Total = 0;
		int32 MostIndex = 0;
		for (int32 Index = 0; Index < Counts.Num(); ++Index)
		{
			Total += Counts[Index];
			if (Counts[Index] > Counts[MostIndex])
			{
				MostIndex = Index;
			}
		}
		TestEqual(TEXT("分類ごとの数の合計が画素の数と合う"), Total, 1024 * 1024);
		TestEqual(TEXT("海がいちばん多い"), MostIndex, static_cast<int32>(EEvsTerrainClass::Sea));
		TestTrue(TEXT("平地がある"), Counts[static_cast<int32>(EEvsTerrainClass::Plain)] > 0);
		TestTrue(TEXT("山がある"), Counts[static_cast<int32>(EEvsTerrainClass::Mountain)] > 0);
		const int32 Leftover = Counts[static_cast<int32>(EEvsTerrainClass::Unknown)] + Counts[static_cast<int32>(EEvsTerrainClass::Label)];
		TestTrue(TEXT("札と「どれでもない」は 1% 未満しか残らない"), Leftover < Total / 100);
	}

	TestTrue(TEXT("札が 10 個以上見つかる"), Result.LabelsFound >= 10);
	TestEqual(TEXT("札は町になるか、町にしなかった一覧に残る"), Result.TownsCreated + Result.Skipped.Num(), Result.LabelsFound);
	TestTrue(TEXT("町が 1 つ以上できる"), Result.TownsCreated >= 1);

	// 書いた世界を Load できて、検査を通る（Load は検査を通す）。
	FEvsWorldDoc Doc;
	TArray<FString> LoadErrors;
	const bool bLoaded = EvsWorldDocIO::Load(OutDir, Doc, LoadErrors);
	for (const FString& Error : LoadErrors)
	{
		AddError(Error);
	}
	if (!TestTrue(TEXT("書いた世界を読み込める（検査を通る）"), bLoaded))
	{
		return false;
	}
	TestEqual(TEXT("worldId"), Doc.World.WorldId, FString(TEXT("MAPTEST")));
	TestEqual(TEXT("sizeM"), Doc.World.SizeM, 8064);
	TestEqual(TEXT("海面"), Doc.Terrain.SeaLevelM, 0.0);
	TestEqual(TEXT("分類ファイルの名前"), Doc.Terrain.TerrainMask, FString(EvsMapImportEditor::MaskFileName));
	TestEqual(TEXT("町の数が結果と合う"), Doc.Towns.Num(), Result.TownsCreated);
	TestEqual(TEXT("山は空"), Doc.Sketch.Mountains.Num(), 0);
	TestEqual(TEXT("森は空"), Doc.Sketch.Forests.Num(), 0);
	TestEqual(TEXT("川は空"), Doc.Sketch.Rivers.Num(), 0);
	if (TestTrue(TEXT("分類の画素を読んだ"), Doc.TerrainMaskData.IsValid()))
	{
		TestTrue(TEXT("読んだ分類の画素の数が結果と合う"), EvsMapImport::CountClasses(*Doc.TerrainMaskData) == Result.ClassCounts);
	}
	for (const FEvsTownDef& Town : Doc.Towns)
	{
		TestTrue(*FString::Printf(TEXT("%s は仮の名前（札 N）"), *Town.Id), Town.Name.StartsWith(TEXT("札 ")));
	}

	// 南の2つの角は海で、海面より低い（元の画像は南の端が海、北の端は陸）。座標は +X が北、+Y が東。
	const FEvsTerrainSampler Sampler = Doc.MakeTerrainSampler();
	TestTrue(TEXT("サンプラーは分類つき"), Sampler.HasMaskTerrain());
	const double Edge = Doc.World.SizeM * 0.5 - 1.0;
	const FVector2D Corners[] = {FVector2D(-Edge, -Edge), FVector2D(-Edge, Edge)};
	for (const FVector2D& Corner : Corners)
	{
		const double Height = Sampler.BaseHeight(Corner.X, Corner.Y);
		TestTrue(*FString::Printf(TEXT("南の角 (%.0f, %.0f) の高さ %.1fm は海面 %.1fm より低い"), Corner.X, Corner.Y, Height, Doc.Terrain.SeaLevelM), Height < Doc.Terrain.SeaLevelM);
	}

	// 同じ画像と同じ設定からは、いつも同じ意味データができる。
	{
		FEvsMapImportRequest Again = Request;
		Again.OutputDir = OutDir2;
		const FEvsMapImportResult Result2 = EvsMapImportEditor::ImportMapImage(Again);
		if (TestTrue(TEXT("もう一度取り込める"), Result2.bOk))
		{
			TArray<uint8> A;
			TArray<uint8> B;
			const bool bRead = FFileHelper::LoadFileToArray(A, *(OutDir / EvsMapImportEditor::MaskFileName)) && FFileHelper::LoadFileToArray(B, *(OutDir2 / EvsMapImportEditor::MaskFileName));
			TestTrue(TEXT("分類ファイルを 2 つとも読める"), bRead);
			TestTrue(TEXT("分類ファイルが同じ"), A == B);
			for (const TCHAR* File : {TEXT("world.json"), TEXT("sketch.json")})
			{
				FString TextA;
				FString TextB;
				FFileHelper::LoadFileToString(TextA, *(OutDir / File));
				FFileHelper::LoadFileToString(TextB, *(OutDir2 / File));
				TestTrue(*FString::Printf(TEXT("%s が同じ"), File), !TextA.IsEmpty() && TextA == TextB);
			}
			TArray<FString> TownsA;
			TArray<FString> TownsB;
			IFileManager::Get().FindFiles(TownsA, *(OutDir / TEXT("towns") / TEXT("*.json")), true, false);
			IFileManager::Get().FindFiles(TownsB, *(OutDir2 / TEXT("towns") / TEXT("*.json")), true, false);
			TownsA.Sort();
			TownsB.Sort();
			TestTrue(TEXT("町のファイルの名前が同じ"), TownsA == TownsB);
			bool bTownsSame = true;
			for (const FString& File : TownsA)
			{
				FString TextA;
				FString TextB;
				FFileHelper::LoadFileToString(TextA, *(OutDir / TEXT("towns") / File));
				FFileHelper::LoadFileToString(TextB, *(OutDir2 / TEXT("towns") / File));
				bTownsSame &= (TextA == TextB);
			}
			TestTrue(TEXT("町のファイルの中身が同じ"), bTownsSame);
		}
	}

	IFileManager::Get().DeleteDirectory(*OutDir, false, true);
	IFileManager::Get().DeleteDirectory(*OutDir2, false, true);
	return true;
}

#endif
