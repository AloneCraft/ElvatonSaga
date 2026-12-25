#include "Misc/AutomationTest.h"
#include "HAL/FileManager.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "MaterialDomain.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "RenderingThread.h"
#include "ShaderCompiler.h"
#include "Slate/WidgetRenderer.h"
#include "Styling/SlateBrush.h"
#include "TextureCompiler.h"
#include "TextureResource.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Images/SImage.h"
#include "EvsPaperMapBake.h"
#include "EvsPaperMapMaterial.h"
#include "EvsPaperMapSubsystem.h"
#include "EvsWorldDoc.h"
#include "EvsWorldEditorSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

// 紙の地図を焼く処理の試験（仕様書 14.08.04・DEC-200・450）。アセットは作らない・ゲームで使う版の設定は書き換えない。
// 出力は Work/ の下。WorldData には何も書かない（世界は読むだけ）。
// 絵を描く台本そのものの試験は Tools/tests/test_paper_map.py。Edge で本当に描く試験と材質で描く試験は、時間がかかるので EvsGpu. に置く。

namespace
{
	const EAutomationTestFlags EvsPaperMapBakeTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	FString PaperMapTestDir(const TCHAR* Name)
	{
		return FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Work") / TEXT("PaperMapTest") / Name);
	}

	bool PaperMapReadPng(const FString& Path, int32& OutWidth, int32& OutHeight, TArray64<uint8>* OutBgra = nullptr)
	{
		TArray64<uint8> Bytes;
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
		OutWidth = static_cast<int32>(Wrapper->GetWidth());
		OutHeight = static_cast<int32>(Wrapper->GetHeight());
		return !OutBgra || Wrapper->GetRaw(ERGBFormat::BGRA, 8, *OutBgra);
	}

	// 試験の材質（保存しない）。無地の素材は小さい物をその場で作る。
	UMaterial* PaperMapTestMaterial()
	{
		TArray<FColor> White;
		White.Init(FColor(255, 255, 255, 0), 16);
		TArray<FColor> Flat;
		Flat.Init(FColor(128, 128, 232, 255), 16);
		UTexture2D* Plain = NewObject<UTexture2D>(GetTransientPackage());
		EvsPaperMapMaterial::SetUpTexture(*Plain, 4, 4, reinterpret_cast<const uint8*>(White.GetData()), EvsPaperMapMaterial::ELayer::Stain, false);
		UTexture2D* PlainRelief = NewObject<UTexture2D>(GetTransientPackage());
		EvsPaperMapMaterial::SetUpTexture(*PlainRelief, 4, 4, reinterpret_cast<const uint8*>(Flat.GetData()), EvsPaperMapMaterial::ELayer::Relief, false);
		return EvsPaperMapMaterial::Build(GetTransientPackage(), NAME_None, RF_Transient, Plain, PlainRelief);
	}
}

// 描けないときは理由を返し、PNG を書かない：使えない世界 ID・無い世界・Python が無い・字体が無い（台本まで通る）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEditorPaperMapRefuseTest, "Evs.Editor.PaperMap.Refuse", EvsPaperMapBakeTestFlags)
bool FEvsEditorPaperMapRefuseTest::RunTest(const FString& Parameters)
{
	const FString Dir = PaperMapTestDir(TEXT("Refuse"));
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	FEvsWorldDoc Doc;	// 何も無い世界
	FEvsPaperMapBakeOptions Options;
	Options.WorldId = TEXT("PMB_REFUSE");
	Options.ImageSize = 128;
	Options.PrintImageSize = 0;
	Options.PngDir = Dir;
	Options.bWriteAsset = false;
	Options.TimeoutSeconds = 60.0;

	auto Refused = [this, &Doc](const TCHAR* What, const FEvsPaperMapBakeOptions& Bad, const TCHAR* Reason)
	{
		const FEvsPaperMapBakeResult Result = EvsPaperMapBake::Bake(Doc, Bad);
		TestFalse(What, Result.bOk);
		TestTrue(FString::Printf(TEXT("%s：理由が分かる（%s）"), What, *Result.Error), Result.Error.Contains(Reason));
		TestTrue(FString::Printf(TEXT("%s：PNG は書かない"), What), Result.PngPath.IsEmpty() && Result.PackageName.IsEmpty() && !Result.bActivated);
	};
	FEvsPaperMapBakeOptions Bad = Options;
	Bad.WorldId = TEXT("../T1");
	Refused(TEXT("パスの区切りを含む世界 ID"), Bad, TEXT("世界 ID"));
	Bad.WorldId = TEXT("");
	Refused(TEXT("空の世界 ID"), Bad, TEXT("世界 ID"));
	Bad = Options;
	Bad.bWriteAsset = true;
	Bad.bActivate = true;
	Refused(TEXT("ゲームの地図でない世界を、使う版にする"), Bad, TEXT("ゲームの中で開く地図ではない"));
	Bad = Options;
	Bad.PythonPath = Dir / TEXT("no_python.exe");
	Refused(TEXT("Python が無い"), Bad, TEXT("no_python.exe"));
	Bad = Options;
	Bad.FontPath = Dir / TEXT("no_font.ttf");
	Refused(TEXT("字体が無い"), Bad, TEXT("字体がありません"));

	Options.WorldId = TEXT("NO_SUCH_WORLD");
	const FEvsPaperMapBakeResult Missing = EvsPaperMapBake::BakeWorld(FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData")), Options);
	TestTrue(TEXT("無い世界は、理由を返して焼かない"), !Missing.bOk && Missing.Error.Contains(TEXT("NO_SUCH_WORLD")) && Missing.PngPath.IsEmpty());
	TestFalse(TEXT("書き出し先に何も出ない"), IFileManager::Get().DirectoryExists(*Dir));

	TestTrue(TEXT("英数字と _ - は通る"), EvsPaperMapBake::IsValidWorldId(TEXT("W1_a-2")));
	TestFalse(TEXT("日本語は通らない"), EvsPaperMapBake::IsValidWorldId(TEXT("世界")));
	TestEqual(TEXT("アセット名"), EvsPaperMapBake::AssetNameFor(TEXT("W1"), 3), FString(TEXT("T_PaperMap_W1_v003")));
	return true;
}

// 次の版の番号：きれいな絵か印刷用の PNG がある番号は飛ばす。ほかの世界の版は関係ない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEditorPaperMapVersionTest, "Evs.Editor.PaperMap.Version", EvsPaperMapBakeTestFlags)
bool FEvsEditorPaperMapVersionTest::RunTest(const FString& Parameters)
{
	const FString Dir = PaperMapTestDir(TEXT("Version"));
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	TestEqual(TEXT("何も無ければ 1"), EvsPaperMapBake::NextVersion(TEXT("PMB_A"), false, Dir), 1);
	FFileHelper::SaveStringToFile(TEXT("x"), *(Dir / TEXT("PaperMap_PMB_A_v001.png")));
	FFileHelper::SaveStringToFile(TEXT("x"), *(Dir / TEXT("PaperMap_PMB_A_v002_print.png")));
	TestEqual(TEXT("ある版の次"), EvsPaperMapBake::NextVersion(TEXT("PMB_A"), false, Dir), 3);
	TestEqual(TEXT("ほかの世界は 1 から"), EvsPaperMapBake::NextVersion(TEXT("PMB_B"), false, Dir), 1);
	return true;
}

// 地図に書く町の名前：世界の「ラゴン城」は、画面に出す名前「アルデラ」になる（DEC-364）。ほかの町と、もとの文書は変わらない。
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

// ゲームの設定に入れる中身：南（W1）ははじめから、世界（W2）は世界地図を持っているとき。設定の文にして読み直しても同じ。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEditorPaperMapEntryTest, "Evs.Editor.PaperMap.Entry", EvsPaperMapBakeTestFlags)
bool FEvsEditorPaperMapEntryTest::RunTest(const FString& Parameters)
{
	const FString Info = TEXT("{\"mapRect\":[0.1,0.2,0.8,0.9],\"foldsV\":[0.25,0.5,0.75],\"foldsH\":[0.5],\"aspect\":1.4144,\"worldSizeM\":8064,\"age\":0.34,\"title\":\"試し\"}");
	FString Error;
	FEvsPaperMapEntry South;
	FEvsPaperMapEntry World;
	if (!TestTrue(TEXT("南の 1 件を作れる"), EvsPaperMapBake::MakeEntry(TEXT("W1"), TEXT("/Game/Evs/Maps/PaperMap/T_PaperMap_W1_v001"), Info, South, Error))
		|| !TestTrue(TEXT("世界の 1 件を作れる"), EvsPaperMapBake::MakeEntry(TEXT("W2"), TEXT("/Game/Evs/Maps/PaperMap/T_PaperMap_W2_v001"), Info, World, Error)))
	{
		AddError(Error);
		return false;
	}
	TestTrue(TEXT("南は、はじめから開ける"), South.Id == TEXT("south") && South.WorldId == TEXT("W1") && South.NeedItem.IsEmpty() && South.WorldOffsetM.IsZero());
	TestTrue(TEXT("世界は、世界地図が要る"), World.Id == TEXT("world") && World.NeedItem == TEXT("key_world_map") && World.WorldOffsetM.Equals(FVector2D(-4032.0, 4032.0)));

	TArray<FEvsPaperMapEntry> Read;
	if (TestTrue(TEXT("設定の文にして読み直せる"), EvsPaperMapView::ParseConfig(EvsPaperMapView::MakeConfigText({ South, World }), Read, Error)) && TestEqual(TEXT("2 件"), Read.Num(), 2))
	{
		TestTrue(TEXT("題・素材・大きさ"), Read[0].Title == TEXT("試し") && Read[0].Asset == South.Asset && FMath::IsNearlyEqual(Read[0].WorldSizeM, 8064.0) && FMath::IsNearlyEqual(Read[0].Aspect, 1.4144, 1e-4) && FMath::IsNearlyEqual(Read[0].Age, 0.34, 1e-4));
		TestTrue(TEXT("折り目と地図の枠"), Read[0].FoldsV.Num() == 3 && Read[0].FoldsH.Num() == 1 && FMath::IsNearlyEqual(Read[0].MapRect.W, 0.9, 1e-4));
		TestTrue(TEXT("ずれと要る物"), Read[1].WorldOffsetM.Equals(World.WorldOffsetM, 0.01) && Read[1].NeedItem == World.NeedItem);
	}
	else
	{
		AddError(Error);
	}

	FEvsPaperMapEntry None;
	TestFalse(TEXT("試験の世界は、ゲームの地図にしない"), EvsPaperMapBake::MakeEntry(TEXT("T1"), TEXT("/Game/X"), Info, None, Error));
	TestFalse(TEXT("壊れた返事は断る"), EvsPaperMapBake::MakeEntry(TEXT("W1"), TEXT("/Game/X"), TEXT("{"), None, Error));
	TestFalse(TEXT("項目の足りない返事は断る"), EvsPaperMapBake::MakeEntry(TEXT("W1"), TEXT("/Game/X"), TEXT("{\"title\":\"a\"}"), None, Error));
	return true;
}

// 配布物へ入れる物：設定が指す版の素材 3 枚ずつと材質だけ。古い版は入らない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEditorPaperMapCookTest, "Evs.Editor.PaperMap.Cook", EvsPaperMapBakeTestFlags)
bool FEvsEditorPaperMapCookTest::RunTest(const FString& Parameters)
{
	FString Error;
	FEvsPaperMapEntry South;
	const FString Asset = TEXT("/Game/Evs/Maps/PaperMap/T_PaperMap_W1_v002");
	EvsPaperMapBake::MakeEntry(TEXT("W1"), Asset, TEXT("{\"mapRect\":[0,0,1,1],\"foldsV\":[0.5],\"foldsH\":[0.5],\"aspect\":1.4,\"worldSizeM\":8064,\"age\":1,\"title\":\"a\"}"), South, Error);
	const FString Config = EvsPaperMapView::MakeConfigText({ South });
	TArray<FString> Missing;
	const TArray<FString> All = EvsPaperMapBake::CookPackages(Config, [](const FString&) { return true; }, Missing);
	TestTrue(FString::Printf(TEXT("素材 3 枚と材質（%s）"), *FString::Join(All, TEXT("、"))), All.Num() == 4 && All.Contains(Asset) && All.Contains(Asset + TEXT("_Stain")) && All.Contains(Asset + TEXT("_Relief")) && All.Contains(EvsPaperMapMaterial::PackageName()));
	TestEqual(TEXT("足りない物は無い"), Missing.Num(), 0);
	const TArray<FString> Part = EvsPaperMapBake::CookPackages(Config, [](const FString& Package) { return !Package.EndsWith(TEXT("_Stain")); }, Missing);
	TestTrue(TEXT("無い素材は、名前を残して入れない"), Part.Num() == 3 && Missing.Num() == 1 && Missing[0] == Asset + TEXT("_Stain"));
	Missing.Reset();
	TestTrue(TEXT("設定が無ければ、入れる物は無く、誤りでもない"), EvsPaperMapBake::CookPackages(FString(), [](const FString&) { return true; }, Missing).IsEmpty() && Missing.IsEmpty());
	TestTrue(TEXT("壊れた設定は、誤りを残す"), EvsPaperMapBake::CookPackages(TEXT("{"), [](const FString&) { return true; }, Missing).IsEmpty() && Missing.Num() == 1);
	return true;
}

// 材質 M_PaperMap：画面の部品用の半透明で、決めた名前の引数を持つ。素材は、色の扱いが 3 枚それぞれの約束どおり。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEditorPaperMapMaterialTest, "Evs.Editor.PaperMap.Material", EvsPaperMapBakeTestFlags)
bool FEvsEditorPaperMapMaterialTest::RunTest(const FString& Parameters)
{
	const TStrongObjectPtr<UMaterial> Material(PaperMapTestMaterial());
	if (!TestNotNull(TEXT("材質を作れる"), Material.Get()))
	{
		return false;
	}
	TestTrue(TEXT("画面の部品用"), Material->MaterialDomain == MD_UI);
	TestTrue(TEXT("半透明"), Material->BlendMode == BLEND_Translucent);
	for (const TCHAR* Name : { TEXT("Clean"), TEXT("Stain"), TEXT("Relief") })
	{
		UTexture* Texture = nullptr;
		if (TestTrue(FString::Printf(TEXT("素材の引数 %s"), Name), Material->GetTextureParameterDefaultValue(FName(Name), Texture) && Texture))
		{
			TestEqual(FString::Printf(TEXT("%s の色の扱い"), Name), static_cast<bool>(Texture->SRGB), FName(Name) != FName(TEXT("Relief")));
		}
	}
	float Value = 0.f;
	TestTrue(TEXT("ReliefStrength は 1 から"), Material->GetScalarParameterDefaultValue(FName(TEXT("ReliefStrength")), Value) && Value == 1.f);
	TestTrue(TEXT("Age は 1 から"), Material->GetScalarParameterDefaultValue(FName(TEXT("Age")), Value) && Value == 1.f);
	FLinearColor Light;
	TestTrue(TEXT("LightDir は左上から"), Material->GetVectorParameterDefaultValue(FName(TEXT("LightDir")), Light) && Light.Equals(EvsPaperMapBake::DefaultLightDir()));

	TArray<FColor> Pixels;
	Pixels.Init(FColor::White, 16);
	UTexture2D* Texture = NewObject<UTexture2D>(GetTransientPackage());
	EvsPaperMapMaterial::SetUpTexture(*Texture, 4, 4, reinterpret_cast<const uint8*>(Pixels.GetData()), EvsPaperMapMaterial::ELayer::Relief);
	TestTrue(TEXT("本番の素材は圧縮し、縮小画像を持つ"), Texture->CompressionSettings == TC_BC7 && Texture->MipGenSettings == TMGS_SimpleAverage && Texture->Filter == TF_Trilinear && Texture->NeverStream);
	return true;
}

// 専用タブの「紙の地図を焼く」ボタンの中身（BakeOpenDoc）。開いていなければ焼かない。開いていれば文書の世界 ID で焼く。
// お知らせの文に、出来たときは版の番号と保存先、失敗したときは理由が入る。画面（タブ）は使わない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEditorPaperMapButtonTest, "Evs.Editor.PaperMap.Button", EvsPaperMapBakeTestFlags)
bool FEvsEditorPaperMapButtonTest::RunTest(const FString& Parameters)
{
	const FString Dir = PaperMapTestDir(TEXT("Button"));
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	FEvsPaperMapBakeOptions Base;
	Base.ImageSize = 128;
	Base.PngDir = Dir;
	Base.bWriteAsset = false;	// 試験なのでアセットは作らず、ゲームで使う版の設定も変えない
	Base.FontPath = Dir / TEXT("no_font.ttf");	// 字体が無いので、台本は描く前に断る（Edge を使わない）

	FEvsWorldDoc Doc;
	Doc.World.WorldId = TEXT("PMB_BUTTON");
	FEvsPaperMapBakeResult Closed;
	const FString ClosedNotice = EvsPaperMapBake::BakeOpenDoc(Doc, false, Base, Closed);
	TestTrue(TEXT("開いていなければ焼かずに、開くよう伝える"), !Closed.bOk && ClosedNotice.Contains(TEXT("世界を開いて")));

	FEvsPaperMapBakeResult Failed;
	const FString FailedNotice = EvsPaperMapBake::BakeOpenDoc(Doc, true, Base, Failed);
	TestTrue(FString::Printf(TEXT("失敗のお知らせに理由が入る（%s）"), *FailedNotice), !Failed.bOk && FailedNotice.Contains(TEXT("焼けませんでした")) && FailedNotice.Contains(TEXT("字体がありません")));
	TestTrue(TEXT("失敗では PNG を書かない"), Failed.PngPath.IsEmpty() && !IFileManager::Get().DirectoryExists(*Dir));

	FEvsPaperMapBakeResult Done;
	Done.bOk = true;
	Done.Version = 2;
	Done.ImageSize = 4096;
	Done.ImageHeight = 2896;
	Done.PngPath = TEXT("C:/x/PaperMap_W1_v002.png");
	const FString DoneNotice = EvsPaperMapBake::DescribeResult(Done);
	TestTrue(TEXT("出来たお知らせに版・大きさ・場所"), DoneNotice.Contains(TEXT("版 2")) && DoneNotice.Contains(TEXT("4096×2896")) && DoneNotice.Contains(Done.PngPath) && DoneNotice.Contains(TEXT("変えていません")));
	return true;
}

// 本当に焼く：W1 を小さく描き、大きさ・版・前の版が残ることを見る。続けて、出た 3 枚を材質で重ねて描き、
// 台本が重ねた印刷用の絵と同じ見た目になるかを比べる（材質の式と台本の式がずれたら落ちる）。Edge と字体と GPU が要る。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEditorPaperMapDrawTest, "EvsGpu.Editor.PaperMap.Draw", EvsPaperMapBakeTestFlags)
bool FEvsEditorPaperMapDrawTest::RunTest(const FString& Parameters)
{
	const FString Dir = PaperMapTestDir(TEXT("Draw"));
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	if (!TestTrue(TEXT("絵を描ける起動か（GPU が要る。-nullrhi では流せない）"), FApp::CanEverRender()))
	{
		return false;
	}
	FEvsWorldDoc Doc;
	TArray<FString> Errors;
	if (!TestTrue(TEXT("世界 W1 を読める（読むだけ）"), EvsWorldDocIO::Load(UEvsWorldEditorSubsystem::GetWorldDirectory(TEXT("W1")), Doc, Errors)))
	{
		return false;
	}
	FEvsPaperMapBakeOptions Options;
	Options.WorldId = TEXT("W1");
	Options.ImageSize = 1024;
	Options.PrintImageSize = 1024;
	Options.PngDir = Dir;
	Options.bWriteAsset = false;
	Options.LayerDir = Dir / TEXT("Layers");
	const FEvsPaperMapBakeResult First = EvsPaperMapBake::Bake(Doc, Options);
	if (!TestTrue(TEXT("焼ける"), First.bOk))
	{
		AddError(First.Error);
		return false;
	}
	int32 W = 0;
	int32 H = 0;
	TArray64<uint8> Want;
	TestTrue(TEXT("きれいな絵の大きさ"), PaperMapReadPng(First.PngPath, W, H) && W == 1024 && H == 724);
	if (!TestTrue(TEXT("印刷用の絵の大きさ"), PaperMapReadPng(First.PrintPngPath, W, H, &Want) && W == 1024 && H == 724))
	{
		return false;
	}
	TestTrue(TEXT("最初の版は 1 で、使う版にはしない"), First.Version == 1 && !First.bActivated);
	TestEqual(TEXT("次に焼けば版 2"), EvsPaperMapBake::NextVersion(TEXT("W1"), false, Dir), 2);

	const TStrongObjectPtr<UMaterial> Material(PaperMapTestMaterial());
	if (!TestNotNull(TEXT("材質を作れる"), Material.Get()))
	{
		return false;
	}
	const TStrongObjectPtr<UMaterialInstanceDynamic> Paper(UMaterialInstanceDynamic::Create(Material.Get(), GetTransientPackage()));
	const TPair<const TCHAR*, EvsPaperMapMaterial::ELayer> Layers[] = {
		{ TEXT("Clean"), EvsPaperMapMaterial::ELayer::Clean }, { TEXT("Stain"), EvsPaperMapMaterial::ELayer::Stain }, { TEXT("Relief"), EvsPaperMapMaterial::ELayer::Relief } };
	for (const TPair<const TCHAR*, EvsPaperMapMaterial::ELayer>& Layer : Layers)
	{
		TArray64<uint8> Pixels;
		if (!TestTrue(FString::Printf(TEXT("%s を読める"), Layer.Key), PaperMapReadPng(Options.LayerDir / (FString(Layer.Key).ToLower() + TEXT(".png")), W, H, &Pixels)))
		{
			return false;
		}
		UTexture2D* Texture = NewObject<UTexture2D>(GetTransientPackage());
		EvsPaperMapMaterial::SetUpTexture(*Texture, W, H, Pixels.GetData(), Layer.Value);
		Paper->SetTextureParameterValue(Layer.Key, Texture);
	}
	FTextureCompilingManager::Get().FinishAllCompilation();

	FSlateBrush Brush;
	Brush.SetResourceObject(Paper.Get());
	Brush.ImageSize = FVector2D(W, H);
	const FVector2D Size(W, H);
	const TSharedRef<SWidget> Widget = SNew(SImage).Image(&Brush);
	const TSharedRef<FWidgetRenderer> Renderer = MakeShared<FWidgetRenderer>(true);
	// 画面と同じく、見た目の値への変換はシェーダーが 1 回だけ行う。
	// FWidgetRenderer::CreateTargetFor の描く先は、書き込むときにもう 1 回変換して白っぽくなるので、使わない。
	const TStrongObjectPtr<UTextureRenderTarget2D> Target(NewObject<UTextureRenderTarget2D>(GetTransientPackage()));
	Target->ClearColor = FLinearColor::Transparent;
	Target->InitCustomFormat(W, H, PF_B8G8R8A8, true);
	Target->UpdateResourceImmediate(true);
	// 1 回目は並べ方を決めるだけ。材質のシェーダーは、描いてから組み立てが始まることがあるので、終わるのを待って描き直す。
	for (int32 Pass = 0; Pass < 3; ++Pass)
	{
		Renderer->DrawWidget(Target.Get(), Widget, Size, 0.016f);
		FlushRenderingCommands();
		GShaderCompilingManager->FinishAllCompilation();
	}
	FlushRenderingCommands();
	TArray<FColor> Got;
	if (!TestTrue(TEXT("描いた絵を読める"), Target->GameThread_GetRenderTargetResource()->ReadPixels(Got) && Got.Num() == W * H))
	{
		return false;
	}
	double Sum = 0.0;
	int64 Count = 0;
	for (int32 I = 0; I < Got.Num(); ++I)
	{
		if (Want[I * 4 + 3] == 255)	// 紙の縁の透けた所は、画面との混ぜ方が違うので比べない
		{
			Sum += FMath::Abs(Got[I].B - Want[I * 4]) + FMath::Abs(Got[I].G - Want[I * 4 + 1]) + FMath::Abs(Got[I].R - Want[I * 4 + 2]);
			Count += 3;
		}
	}
	const double Mean = Count > 0 ? Sum / Count : 255.0;
	AddInfo(FString::Printf(TEXT("材質と台本の差の平均 %.2f（0〜255）。%s"), Mean, *First.PrintPngPath));
	TestTrue(TEXT("紙がある所を比べている"), Count > int64(W) * H);
	TestTrue(FString::Printf(TEXT("材質で描いた絵は、台本が重ねた絵と同じ見た目（差の平均 %.2f）"), Mean), Mean < 3.0);

	TArray64<uint8> Png;
	const TSharedPtr<IImageWrapper> Wrapper = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper")).CreateImageWrapper(EImageFormat::PNG);
	if (Wrapper.IsValid() && Wrapper->SetRaw(Got.GetData(), static_cast<int64>(Got.Num()) * sizeof(FColor), W, H, ERGBFormat::BGRA, 8))
	{
		Png = Wrapper->GetCompressed();
		FFileHelper::SaveArrayToFile(Png, *(Dir / TEXT("material.png")));
	}
	return true;
}

#endif
