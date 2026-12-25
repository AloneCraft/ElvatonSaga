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

	// 印刷用：別の大きさの PNG がもう 1 枚出る。ふだんの PNG の大きさは変わらない（DEC-374(6)）。
	TestTrue(TEXT("頼まなければ印刷用は出ない"), Second.PrintPngPath.IsEmpty());
	FEvsPaperMapBakeOptions PrintOptions = Options;
	PrintOptions.PrintImageSize = 600;
	const FEvsPaperMapBakeResult Print = EvsPaperMapBake::Bake(Doc, PrintOptions);
	TestTrue(TEXT("印刷用は、頼んだ大きさ"), Print.bOk && ReadPngSize(Print.PrintPngPath, Width, Height) && Width == 600 && Height == 600);
	TestTrue(TEXT("ふだんの PNG は、いつもの大きさ"), ReadPngSize(Print.PngPath, Width, Height) && Width == 300);
	FEvsPaperMapSettings Large;
	Large.ImageSize = EvsPaperMapBake::DefaultPrintImageSize;
	TestEqual(TEXT("印刷用でも、高さの格子は 2048 まで"), EvsPaperMap::GridSizeFor(Large), 2048);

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

// 札に書く町の名前：世界の「ラゴン城」は、画面に出す名前「アルデラ」になる（DEC-364）。ほかの町と、もとの文書は変わらない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEditorPaperMapShownNameTest, "Evs.Editor.PaperMap.ShownName", EvsPaperMapBakeTestFlags)
bool FEvsEditorPaperMapShownNameTest::RunTest(const FString& Parameters)
{
	FEvsWorldDoc Doc;
	for (const TCHAR* Name : { TEXT("ラゴン城"), TEXT("ミレト"), TEXT("データに無い町") })
	{
		Doc.Towns.AddDefaulted_GetRef().Name = Name;
	}
	const FEvsWorldDoc Shown = EvsPaperMapBake::WithShownTownNames(Doc);
	if (TestEqual(TEXT("町の数は同じ"), Shown.Towns.Num(), 3))
	{
		TestEqual(TEXT("ラゴン城は アルデラ と書く"), Shown.Towns[0].Name, FString(TEXT("アルデラ")));
		TestEqual(TEXT("ほかの町は変わらない"), Shown.Towns[1].Name, FString(TEXT("ミレト")));
		TestEqual(TEXT("町のデータに無い町は、世界の名前のまま"), Shown.Towns[2].Name, FString(TEXT("データに無い町")));
	}
	TestEqual(TEXT("もとの文書は変えない"), Doc.Towns[0].Name, FString(TEXT("ラゴン城")));
	return true;
}

// 町名の札（DEC-195）：実際の文字の描き手（Slate）で札を焼く。札あり・なしの PNG を作り、違う絵になることを確かめる。
// 画面を使わない通常の試験（-nullrhi）では文字を描けないので、GPU の試験（test_gpu.bat）に置く。描けない環境では札なしで焼けるだけなので、この試験は失敗になる（出たふりをしない）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEditorPaperMapTownLabelTest, "EvsGpu.Editor.PaperMap.TownLabel", EvsPaperMapBakeTestFlags)
bool FEvsEditorPaperMapTownLabelTest::RunTest(const FString& Parameters)
{
	const FString Dir = PaperMapTestDir(TEXT("TownLabel"));
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	FEvsWorldDoc Doc;
	TArray<FString> Errors;
	if (!TestTrue(TEXT("世界 W1 を読める（読むだけ）"), EvsWorldDocIO::Load(UEvsWorldEditorSubsystem::GetWorldDirectory(TEXT("W1")), Doc, Errors)))
	{
		return false;
	}
	FEvsPaperMapBakeOptions Options;
	Options.WorldId = TEXT("W1");
	Options.ImageSize = 2048;
	Options.PngDir = Dir;
	Options.bWriteAsset = false;
	Options.bTownLabels = false;
	const FEvsPaperMapBakeResult Plain = EvsPaperMapBake::Bake(Doc, Options);
	Options.bTownLabels = true;
	const FEvsPaperMapBakeResult Labeled = EvsPaperMapBake::Bake(Doc, Options);
	if (!TestTrue(TEXT("札なしで焼ける"), Plain.bOk) || !TestTrue(TEXT("札ありで焼ける"), Labeled.bOk))
	{
		return false;
	}
	TArray<uint8> A;
	TArray<uint8> B;
	FFileHelper::LoadFileToArray(A, *Plain.PngPath);
	FFileHelper::LoadFileToArray(B, *Labeled.PngPath);
	TestTrue(TEXT("札ありの PNG は札なしと違う（文字が描けている）"), A != B);
	AddInfo(Labeled.PngPath);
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

// 専用タブの「紙の地図を焼く」ボタンの中身（BakeOpenDoc）。開いていなければ焼かない。開いていれば文書の世界 ID で焼き、
// お知らせの文に版の番号と保存先が入る。作りかけの文書でも焼ける。失敗のお知らせには理由が入る。画面（タブ）は使わない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEditorPaperMapButtonTest, "Evs.Editor.PaperMap.Button", EvsPaperMapBakeTestFlags)
bool FEvsEditorPaperMapButtonTest::RunTest(const FString& Parameters)
{
	const FString Dir = PaperMapTestDir(TEXT("Button"));
	IFileManager::Get().DeleteDirectory(*Dir, false, true);

	FEvsPaperMapBakeOptions Base;
	Base.ImageSize = 96;
	Base.PngDir = Dir;
	Base.bWriteAsset = false;	// 試験なのでアセットは作らず、ゲームで使う版の設定も変えない

	// 世界を開いていない：焼かずに、開くよう伝える。
	FEvsWorldDoc Doc;
	Doc.World.WorldId = TEXT("PMB_BUTTON");
	FEvsPaperMapBakeResult Closed;
	const FString ClosedNotice = EvsPaperMapBake::BakeOpenDoc(Doc, false, Base, Closed);
	TestFalse(TEXT("開いていないと焼けない"), Closed.bOk);
	TestTrue(TEXT("開くよう伝える"), ClosedNotice.Contains(TEXT("世界を開いて")));
	TestFalse(TEXT("開いていないと PNG が増えない"), IFileManager::Get().DirectoryExists(*Dir));

	// 開いている（作りかけの空の文書）：文書の世界 ID で焼け、お知らせに版と PNG の場所が入る。
	FEvsPaperMapBakeResult First;
	const FString FirstNotice = EvsPaperMapBake::BakeOpenDoc(Doc, true, Base, First);
	if (!TestTrue(TEXT("空の文書でも焼ける"), First.bOk))
	{
		AddError(FirstNotice);
		return false;
	}
	TestEqual(TEXT("最初の版は 1"), First.Version, 1);
	TestTrue(TEXT("PNG の名前に文書の世界 ID が入る"), First.PngPath.Contains(TEXT("PMB_BUTTON")));
	TestTrue(TEXT("お知らせに版の番号"), FirstNotice.Contains(TEXT("版 1")));
	TestTrue(TEXT("お知らせに PNG の場所"), FirstNotice.Contains(First.PngPath));
	TestTrue(TEXT("使う版にしていないと伝える"), !First.bActivated && FirstNotice.Contains(TEXT("変えていません")));

	// もう一度押すと新しい版が足され、前の版は残る。
	FEvsPaperMapBakeResult Second;
	const FString SecondNotice = EvsPaperMapBake::BakeOpenDoc(Doc, true, Base, Second);
	TestEqual(TEXT("次の版は 2"), Second.Version, 2);
	TestTrue(TEXT("お知らせは新しい版"), SecondNotice.Contains(TEXT("版 2")));
	TestTrue(TEXT("前の版の PNG は残る"), IFileManager::Get().FileExists(*First.PngPath));

	// 失敗（使えない世界 ID）：お知らせに理由が入り、PNG は書かない。
	FEvsWorldDoc BadDoc;
	BadDoc.World.WorldId = TEXT("../x");
	FEvsPaperMapBakeResult Bad;
	const FString BadNotice = EvsPaperMapBake::BakeOpenDoc(BadDoc, true, Base, Bad);
	TestFalse(TEXT("使えない世界 ID は焼けない"), Bad.bOk);
	TestTrue(TEXT("失敗のお知らせに理由が入る"), BadNotice.Contains(TEXT("焼けませんでした")) && !Bad.Error.IsEmpty() && BadNotice.Contains(Bad.Error));
	TestTrue(TEXT("失敗では PNG を書かない"), Bad.PngPath.IsEmpty());
	return true;
}

#endif
