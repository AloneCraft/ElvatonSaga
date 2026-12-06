#include "Misc/AutomationTest.h"
#include "HAL/FileManager.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "EvsPaperMapBake.h"
#include "EvsWorldDoc.h"
#include "EvsWorldEditorSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

// 紙の地図を焼く処理の試験（仕様書 14.08.04・DEC-200）。PNG だけを書く（アセットは作らない・ゲームで使う版の設定は書き換えない）。
// 出力は Work/ の下。WorldData には何も書かない（世界は読むだけ）。

namespace
{
	const EAutomationTestFlags EvsPaperMapBakeTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	FString PaperMapTestDir(const TCHAR* Name)
	{
		return FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Work") / TEXT("PaperMapTest") / Name);
	}

	bool ReadPngSize(const FString& Path, int32& OutWidth, int32& OutHeight)
	{
		TArray<uint8> Bytes;
		if (!FFileHelper::LoadFileToArray(Bytes, *Path))
		{
			return false;
		}
		IImageWrapperModule& Module = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
		const TSharedPtr<IImageWrapper> Wrapper = Module.CreateImageWrapper(EImageFormat::PNG);
		if (!Wrapper.IsValid() || !Wrapper->SetCompressed(Bytes.GetData(), Bytes.Num()))
		{
			return false;
		}
		OutWidth = Wrapper->GetWidth();
		OutHeight = Wrapper->GetHeight();
		return true;
	}
}

// (d) 書き出した PNG の大きさが約束どおり（一辺が指定の画素数の正方形）。焼き直しは新しい版として足し、前の版を消さない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEditorPaperMapPngTest, "Evs.Editor.PaperMap.PngSize", EvsPaperMapBakeTestFlags)
bool FEvsEditorPaperMapPngTest::RunTest(const FString& Parameters)
{
	const FString Dir = PaperMapTestDir(TEXT("PngSize"));
	IFileManager::Get().DeleteDirectory(*Dir, false, true);

	FEvsWorldDoc Doc;
	TArray<FString> Errors;
	if (!TestTrue(TEXT("試験世界 T1 を読める（読むだけ）"), EvsWorldDocIO::Load(UEvsWorldEditorSubsystem::GetWorldDirectory(TEXT("T1")), Doc, Errors)))
	{
		return false;
	}

	FEvsPaperMapBakeOptions Options;
	Options.WorldId = TEXT("T1");
	Options.ImageSize = 300;
	Options.PngDir = Dir;
	Options.bWriteAsset = false;
	const FEvsPaperMapBakeResult First = EvsPaperMapBake::Bake(Doc, Options);
	if (!TestTrue(TEXT("焼ける"), First.bOk))
	{
		AddError(First.Error);
		return false;
	}
	TestEqual(TEXT("最初の版は 1"), First.Version, 1);
	TestFalse(TEXT("アセットを作らない設定ではゲームで使う版にしない"), First.bActivated);
	int32 Width = 0;
	int32 Height = 0;
	if (TestTrue(TEXT("PNG を読める"), ReadPngSize(First.PngPath, Width, Height)))
	{
		TestEqual(TEXT("PNG の幅は指定どおり"), Width, 300);
		TestEqual(TEXT("PNG の高さは指定どおり"), Height, 300);
	}

	// 焼き直し：新しい版として足し、前の版（ファイル）は残る。
	const FEvsPaperMapBakeResult Second = EvsPaperMapBake::Bake(Doc, Options);
	TestTrue(TEXT("焼き直せる"), Second.bOk);
	TestEqual(TEXT("次の版は 2"), Second.Version, 2);
	TestTrue(TEXT("前の版の PNG は残っている"), IFileManager::Get().FileExists(*First.PngPath));
	TestTrue(TEXT("新しい版の PNG がある"), IFileManager::Get().FileExists(*Second.PngPath) && Second.PngPath != First.PngPath);

	// 世界 ID に使えない文字は断る（アセット名・ファイル名に使うので、パスの区切りなどを通さない）。
	FEvsPaperMapBakeOptions Bad = Options;
	Bad.WorldId = TEXT("../T1");
	TestFalse(TEXT("パスの区切りを含む世界 ID は断る"), EvsPaperMapBake::Bake(Doc, Bad).bOk);
	Bad.WorldId = TEXT("");
	TestFalse(TEXT("空の世界 ID は断る"), EvsPaperMapBake::Bake(Doc, Bad).bOk);
	TestTrue(TEXT("英数字と _ - は通る"), EvsPaperMapBake::IsValidWorldId(TEXT("W1_a-2")));
	TestEqual(TEXT("アセット名"), EvsPaperMapBake::AssetNameFor(TEXT("W1"), 3), FString(TEXT("T_PaperMap_W1_v003")));
	return true;
}

// 作りかけの世界（何も無い文書）でも焼ける。存在しない世界は、落ちずに失敗を返す。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEditorPaperMapPartialTest, "Evs.Editor.PaperMap.Partial", EvsPaperMapBakeTestFlags)
bool FEvsEditorPaperMapPartialTest::RunTest(const FString& Parameters)
{
	const FString Dir = PaperMapTestDir(TEXT("Partial"));
	IFileManager::Get().DeleteDirectory(*Dir, false, true);

	FEvsWorldDoc Empty;
	FEvsPaperMapBakeOptions Options;
	Options.WorldId = TEXT("EMPTY");
	Options.ImageSize = 128;
	Options.PngDir = Dir;
	Options.bWriteAsset = false;
	const FEvsPaperMapBakeResult Result = EvsPaperMapBake::Bake(Empty, Options);
	if (TestTrue(TEXT("空の文書でも焼ける"), Result.bOk))
	{
		int32 Width = 0;
		int32 Height = 0;
		TestTrue(TEXT("書き出した PNG の大きさは指定どおり"), ReadPngSize(Result.PngPath, Width, Height) && Width == 128 && Height == 128);
	}
	else
	{
		AddError(Result.Error);
	}

	Options.WorldId = TEXT("NO_SUCH_WORLD");
	const FEvsPaperMapBakeResult Missing = EvsPaperMapBake::BakeWorld(FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData")), Options);
	TestFalse(TEXT("存在しない世界は焼けない"), Missing.bOk);
	TestFalse(TEXT("理由が入っている"), Missing.Error.IsEmpty());
	TestTrue(TEXT("存在しない世界では PNG を書かない"), Missing.PngPath.IsEmpty());
	return true;
}

#endif
