#include "Misc/AutomationTest.h"
#include "HAL/FileManager.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "EvsMapImportEditor.h"
#include "EvsWorldDoc.h"

#if WITH_DEV_AUTOMATION_TESTS

// 地図画像の取り込みの、画面なしの入口（UEvsWorldCommandlet の op=importmap。EvsMapImportEditor::RunImportCli）の試験。
// 画像は試験の中で小さく作る。世界は Work/ の下の一時の場所へ書き、WorldData には何も書かない。

namespace
{
	const EAutomationTestFlags ImcTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	FString ImcRoot()
	{
		return FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Work") / TEXT("TestTemp") / TEXT("MapImportCli"));
	}

	// 64 × 64 の画像：外側は海、内側は平地、平地に白い札（8 × 8）が 2 つ。
	bool ImcWritePng(const FString& Path, int32 Size, bool bWithLabels)
	{
		TArray<FColor> Pixels;
		Pixels.Init(FColor(0x3D, 0x3D, 0xFF, 255), Size * Size);
		for (int32 Y = 8; Y < Size - 8; ++Y)
		{
			for (int32 X = 8; X < Size - 8; ++X)
			{
				Pixels[Y * Size + X] = FColor(0x50, 0xA0, 0x00, 255);
			}
		}
		if (bWithLabels)
		{
			const int32 Corners[2] = {16, 40};
			for (const int32 Corner : Corners)
			{
				for (int32 Y = Corner; Y < Corner + 8; ++Y)
				{
					for (int32 X = Corner; X < Corner + 8; ++X)
					{
						Pixels[Y * Size + X] = FColor(255, 255, 255, 255);
					}
				}
			}
		}
		IImageWrapperModule& Module = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
		const TSharedPtr<IImageWrapper> Wrapper = Module.CreateImageWrapper(EImageFormat::PNG);
		if (!Wrapper.IsValid() || !Wrapper->SetRaw(Pixels.GetData(), Pixels.Num() * sizeof(FColor), Size, Size, ERGBFormat::BGRA, 8))
		{
			return false;
		}
		const TArray64<uint8>& Compressed = Wrapper->GetCompressed();
		return FFileHelper::SaveArrayToFile(Compressed, *Path);
	}

	FEvsCliResult ImcRun(const FString& ImagePath, const FString& OutId)
	{
		TMap<FString, FString> Args;
		Args.Add(TEXT("op"), TEXT("importmap"));
		Args.Add(TEXT("image"), ImagePath);
		Args.Add(TEXT("out"), OutId);
		return EvsMapImportEditor::RunImportCli(ImcRoot(), Args);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEditorMapImportCliTest, "Evs.Editor.MapImport.Cli", ImcTestFlags)
bool FEvsEditorMapImportCliTest::RunTest(const FString& Parameters)
{
	const FString Root = ImcRoot();
	IFileManager::Get().DeleteDirectory(*Root, false, true);
	const FString GoodImage = Root / TEXT("good.png");
	const FString BrokenImage = Root / TEXT("broken.png");
	if (!TestTrue(TEXT("試験用の画像を書ける"), ImcWritePng(GoodImage, 64, true)))
	{
		return false;
	}
	FFileHelper::SaveStringToFile(TEXT("これは PNG ではありません"), *BrokenImage);

	// 1. 小さな画像から新しい世界ができる。
	const FEvsCliResult Ok = ImcRun(GoodImage, TEXT("IMC1"));
	for (const FString& Message : Ok.Messages)
	{
		AddInfo(Message);
	}
	TestEqual(TEXT("取り込みは終了コード 0"), Ok.ExitCode, 0);
	TestTrue(TEXT("世界のフォルダーができる"), FPaths::DirectoryExists(Root / TEXT("IMC1")));
	TestTrue(TEXT("world.json がある"), FPaths::FileExists(Root / TEXT("IMC1") / TEXT("world.json")));
	TestTrue(TEXT("分類ファイルがある"), FPaths::FileExists(Root / TEXT("IMC1") / EvsMapImportEditor::MaskFileName));
	if (Ok.Report.IsValid())
	{
		bool bReportOk = false;
		Ok.Report->TryGetBoolField(TEXT("ok"), bReportOk);
		TestTrue(TEXT("報告の ok が true"), bReportOk);
		TestEqual(TEXT("報告の worldId"), Ok.Report->GetStringField(TEXT("worldId")), FString(TEXT("IMC1")));
		TestEqual(TEXT("札が 2 つ見つかる"), static_cast<int32>(Ok.Report->GetNumberField(TEXT("labelsFound"))), 2);
		TestTrue(TEXT("報告に出力先がある"), Ok.Report->GetStringField(TEXT("worldDir")).EndsWith(TEXT("IMC1")));
	}
	FEvsWorldDoc Doc;
	TArray<FString> LoadErrors;
	const bool bLoaded = EvsWorldDocIO::Load(Root / TEXT("IMC1"), Doc, LoadErrors);
	for (const FString& Error : LoadErrors)
	{
		AddError(Error);
	}
	if (TestTrue(TEXT("できた世界を読み込める（検査を通る）"), bLoaded))
	{
		TestEqual(TEXT("worldId"), Doc.World.WorldId, FString(TEXT("IMC1")));
		TestTrue(TEXT("札から町ができる"), Doc.Towns.Num() >= 1);
	}

	// 2. すでにある世界 ID は断り、中身を変えない。
	FString BeforeWorldJson;
	FFileHelper::LoadFileToString(BeforeWorldJson, *(Root / TEXT("IMC1") / TEXT("world.json")));
	const FEvsCliResult Again = ImcRun(GoodImage, TEXT("IMC1"));
	TestEqual(TEXT("同じ ID は断る（終了コード 2）"), Again.ExitCode, 2);
	FString AfterWorldJson;
	FFileHelper::LoadFileToString(AfterWorldJson, *(Root / TEXT("IMC1") / TEXT("world.json")));
	TestTrue(TEXT("断ったあとも既存の世界は変わらない"), BeforeWorldJson == AfterWorldJson && !BeforeWorldJson.IsEmpty());
	TestEqual(TEXT("大文字小文字だけ違う ID も断る"), ImcRun(GoodImage, TEXT("imc1")).ExitCode, 2);

	// 3. 正本の T1 は断る（T1 のフォルダーが無い場所でも）。
	TestEqual(TEXT("T1 は断る"), ImcRun(GoodImage, TEXT("T1")).ExitCode, 2);
	TestFalse(TEXT("T1 のフォルダーを作らない"), FPaths::DirectoryExists(Root / TEXT("T1")));
	TestEqual(TEXT("t1 も断る"), ImcRun(GoodImage, TEXT("t1")).ExitCode, 2);
	TestEqual(TEXT("日本語など半角英数字でない ID は断る"), ImcRun(GoodImage, TEXT("新しい世界")).ExitCode, 2);

	// 4. 壊れた画像・無い画像は断り、作りかけを残さない。
	const FEvsCliResult Broken = ImcRun(BrokenImage, TEXT("IMC2"));
	TestEqual(TEXT("壊れた画像は断る"), Broken.ExitCode, 2);
	TestFalse(TEXT("壊れた画像では世界のフォルダーを残さない"), FPaths::DirectoryExists(Root / TEXT("IMC2")));
	if (Broken.Report.IsValid())
	{
		bool bReportOk = true;
		Broken.Report->TryGetBoolField(TEXT("ok"), bReportOk);
		TestFalse(TEXT("失敗の報告の ok は false"), bReportOk);
		TestTrue(TEXT("失敗の理由が出る"), Broken.Messages.Num() > 0 && !Broken.Messages[0].IsEmpty());
	}
	TestEqual(TEXT("無い画像は断る"), ImcRun(Root / TEXT("nothing.png"), TEXT("IMC3")).ExitCode, 2);
	TestFalse(TEXT("無い画像では世界のフォルダーを残さない"), FPaths::DirectoryExists(Root / TEXT("IMC3")));

	// 5. 引数が足りなければ断る。
	TMap<FString, FString> NoImage;
	NoImage.Add(TEXT("out"), TEXT("IMC4"));
	TestEqual(TEXT("画像の指定が無ければ断る"), EvsMapImportEditor::RunImportCli(Root, NoImage).ExitCode, 2);
	TMap<FString, FString> NoOut;
	NoOut.Add(TEXT("image"), GoodImage);
	TestEqual(TEXT("新しい世界 ID の指定が無ければ断る"), EvsMapImportEditor::RunImportCli(Root, NoOut).ExitCode, 2);

	IFileManager::Get().DeleteDirectory(*Root, false, true);
	return true;
}

#endif
