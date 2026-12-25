#include "EvsPaperMapBake.h"
#include "EvsGameSubsystems.h"
#include "EvsPaperMap.h"
#include "EvsPaperMapSubsystem.h"
#include "EvsTownData.h"
#include "EvsWorldDoc.h"
#include "EvsWorldEditorSubsystem.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/Texture2D.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/SlateRenderer.h"
#include "RenderingThread.h"
#include "Slate/WidgetRenderer.h"
#include "Styling/CoreStyle.h"
#include "TextureResource.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	FString EvsPaperMapDefaultPngDir()
	{
		return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("PaperMap"));
	}

	// 町名の札用：文字を Slate で描き、黒地に白の絵の明るさを濃淡にする。画面の描画ができない環境（Slate が無い・描き手が無い）では false を返す。
	// 字の大きさは Slate の点数で決まるので、高さは「だいたい」（出来た絵の大きさが札の大きさになる）。
	bool EvsPaperMapRasterizeText(const FString& Text, int32 HeightPx, FEvsPaperMapGlyphMask& Out)
	{
		if (!FSlateApplication::IsInitialized() || !FSlateApplication::Get().GetRenderer())
		{
			return false;
		}
		const FSlateFontInfo Font = FCoreStyle::GetDefaultFontStyle("Bold", FMath::Max(6, FMath::RoundToInt32(HeightPx * 0.75f)));
		const FVector2D Measured = FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Text, Font);
		const int32 W = FMath::CeilToInt32(Measured.X) + 4;
		const int32 H = FMath::CeilToInt32(Measured.Y) + 4;
		if (W <= 4 || H <= 4 || W > 1024 || H > 256)
		{
			return false;
		}
		const TSharedRef<SWidget> Widget = SNew(SBorder)
			.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
			.BorderBackgroundColor(FLinearColor::Black)
			.Padding(2.f)
			[
				SNew(STextBlock).Text(FText::FromString(Text)).Font(Font).ColorAndOpacity(FLinearColor::White)
			];
		const FVector2D Size(W, H);
		const TSharedRef<FWidgetRenderer> Renderer = MakeShared<FWidgetRenderer>(true);
		UTextureRenderTarget2D* Target = FWidgetRenderer::CreateTargetFor(Size, TF_Bilinear, true);
		if (!Target)
		{
			return false;
		}
		Target->AddToRoot();
		Renderer->DrawWidget(Target, Widget, Size, 0.016f);	// 1 回目は並べ方を決めるだけなので 2 回描く
		Renderer->DrawWidget(Target, Widget, Size, 0.016f);
		FlushRenderingCommands();
		TArray<FColor> Pixels;
		const bool bRead = Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels);
		Target->RemoveFromRoot();
		if (!bRead || Pixels.Num() != W * H)
		{
			return false;
		}
		Out.Width = W;
		Out.Height = H;
		Out.Alpha.SetNumUninitialized(W * H);
		for (int32 I = 0; I < W * H; ++I)
		{
			Out.Alpha[I] = Pixels[I].R;
		}
		return true;
	}

	FString EvsPaperMapPngPath(const FString& Dir, const FString& WorldId, int32 Version)
	{
		return Dir / FString::Printf(TEXT("PaperMap_%s_v%03d.png"), *WorldId, Version);
	}
}

FString EvsPaperMapBake::PackageFolder()
{
	return TEXT("/Game/Evs/Maps/PaperMap");
}

FString EvsPaperMapBake::AssetNameFor(const FString& WorldId, int32 Version)
{
	return FString::Printf(TEXT("T_PaperMap_%s_v%03d"), *WorldId, Version);
}

bool EvsPaperMapBake::IsValidWorldId(const FString& WorldId)
{
	if (WorldId.IsEmpty())
	{
		return false;
	}
	for (const TCHAR Ch : WorldId)
	{
		if (!FChar::IsAlnum(Ch) && Ch != TEXT('_') && Ch != TEXT('-'))
		{
			return false;
		}
	}
	return true;
}

bool EvsPaperMapBake::WritePng(const FEvsPaperMapImage& Image, const FString& Path, FString& OutError)
{
	if (Image.Width <= 0 || Image.Height <= 0 || Image.Pixels.Num() != Image.Width * Image.Height)
	{
		OutError = TEXT("画像の大きさと画素の数が合いません");
		return false;
	}
	IImageWrapperModule& Module = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	const TSharedPtr<IImageWrapper> Wrapper = Module.CreateImageWrapper(EImageFormat::PNG);
	if (!Wrapper.IsValid() || !Wrapper->SetRaw(Image.Pixels.GetData(), static_cast<int64>(Image.Pixels.Num()) * sizeof(FColor), Image.Width, Image.Height, ERGBFormat::BGRA, 8))
	{
		OutError = TEXT("PNG の形にできません");
		return false;
	}
	const TArray64<uint8> Bytes = Wrapper->GetCompressed();
	IFileManager& Files = IFileManager::Get();
	Files.MakeDirectory(*FPaths::GetPath(Path), true);
	const FString TempPath = Path + TEXT(".tmp");
	if (Bytes.Num() == 0 || !FFileHelper::SaveArrayToFile(Bytes, *TempPath))
	{
		OutError = FString::Printf(TEXT("PNG を書けません: %s"), *TempPath);
		return false;
	}
	if (!Files.Move(*Path, *TempPath, true, true))
	{
		Files.Delete(*TempPath);
		OutError = FString::Printf(TEXT("PNG を置き換えられません: %s"), *Path);
		return false;
	}
	return true;
}

int32 EvsPaperMapBake::NextVersion(const FString& WorldId, bool bCheckAsset, const FString& PngDir)
{
	const FString Dir = PngDir.IsEmpty() ? EvsPaperMapDefaultPngDir() : PngDir;
	for (int32 Version = 1; Version < 10000; ++Version)
	{
		const bool bAssetTaken = bCheckAsset && FPackageName::DoesPackageExist(PackageFolder() / AssetNameFor(WorldId, Version));
		const bool bPngTaken = IFileManager::Get().FileExists(*EvsPaperMapPngPath(Dir, WorldId, Version));
		if (!bAssetTaken && !bPngTaken)
		{
			return Version;
		}
	}
	return 0;
}

FEvsWorldDoc EvsPaperMapBake::WithShownTownNames(const FEvsWorldDoc& Doc)
{
	FEvsMasterData Data;
	TArray<FString> Errors;
	Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors);	// 読めなければ町のデータは空で、世界の名前のまま
	FEvsWorldDoc Shown = Doc;
	for (FEvsTownDef& Town : Shown.Towns)
	{
		Town.Name = EvsTownData::ShownTownName(Data.Towns, Town.Name);
	}
	return Shown;
}

FEvsPaperMapBakeResult EvsPaperMapBake::Bake(const FEvsWorldDoc& Doc, const FEvsPaperMapBakeOptions& Options)
{
	FEvsPaperMapBakeResult Result;
	if (!IsValidWorldId(Options.WorldId))
	{
		Result.Error = FString::Printf(TEXT("世界 ID に使えない文字があります（英数字・_・- だけ）: %s"), *Options.WorldId);
		return Result;
	}
	const FString PngDir = Options.PngDir.IsEmpty() ? EvsPaperMapDefaultPngDir() : Options.PngDir;
	const int32 Version = NextVersion(Options.WorldId, Options.bWriteAsset, PngDir);
	if (Version <= 0)
	{
		Result.Error = TEXT("空いている版の番号がありません");
		return Result;
	}

	FEvsPaperMapSettings Settings;
	Settings.ImageSize = Options.ImageSize;
	const FEvsWorldDoc Drawn = Options.bTownLabels ? WithShownTownNames(Doc) : Doc;
	const FEvsPaperMapImage Image = EvsPaperMap::Bake(Drawn, Settings, Options.bTownLabels ? FEvsPaperMapTextRasterizer(&EvsPaperMapRasterizeText) : FEvsPaperMapTextRasterizer());
	Result.Version = Version;
	Result.ImageSize = Image.Width;

	if (Options.bWritePng)
	{
		const FString PngPath = EvsPaperMapPngPath(PngDir, Options.WorldId, Version);
		if (!WritePng(Image, PngPath, Result.Error))
		{
			return Result;
		}
		Result.PngPath = PngPath;
	}
	if (Options.PrintImageSize > 0)
	{
		FEvsPaperMapSettings Print = Settings;
		Print.ImageSize = Options.PrintImageSize;
		const FEvsPaperMapImage PrintImage = EvsPaperMap::Bake(Drawn, Print, Options.bTownLabels ? FEvsPaperMapTextRasterizer(&EvsPaperMapRasterizeText) : FEvsPaperMapTextRasterizer());
		const FString PrintPath = EvsPaperMapPngPath(PngDir, Options.WorldId, Version).Replace(TEXT(".png"), TEXT("_print.png"));
		if (!WritePng(PrintImage, PrintPath, Result.Error))
		{
			return Result;
		}
		Result.PrintPngPath = PrintPath;
	}

	if (Options.bWriteAsset)
	{
		const FString AssetName = AssetNameFor(Options.WorldId, Version);
		const FString PackageName = PackageFolder() / AssetName;
		UPackage* Package = CreatePackage(*PackageName);
		if (!Package)
		{
			Result.Error = FString::Printf(TEXT("パッケージを作れません: %s"), *PackageName);
			return Result;
		}
		UTexture2D* Texture = NewObject<UTexture2D>(Package, *AssetName, RF_Public | RF_Standalone);
		if (!Texture)
		{
			Result.Error = FString::Printf(TEXT("テクスチャを作れません: %s"), *PackageName);
			return Result;
		}
		Texture->Source.Init(Image.Width, Image.Height, 1, 1, TSF_BGRA8, reinterpret_cast<const uint8*>(Image.Pixels.GetData()));
		// 地図は拡大して見るので、縮小画像（ミップ）も圧縮もしない。画面の部品（UI）用の扱い。
		Texture->SRGB = true;
		Texture->CompressionSettings = TC_EditorIcon;
		Texture->MipGenSettings = TMGS_NoMipmaps;
		Texture->LODGroup = TEXTUREGROUP_UI;
		Texture->NeverStream = true;
		Texture->PostEditChange();
		Package->MarkPackageDirty();
		FAssetRegistryModule::AssetCreated(Texture);

		const FString Filename = FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension());
		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		SaveArgs.SaveFlags = SAVE_NoError;
		if (!UPackage::SavePackage(Package, Texture, *Filename, SaveArgs))
		{
			Result.Error = FString::Printf(TEXT("アセットを保存できません: %s"), *Filename);
			return Result;
		}
		Result.PackageName = PackageName;

		// ゲームで使う版：頼まれたとき、または、まだ使う版が決まっていないとき。
		const FString ConfigPath = EvsPaperMapView::ConfigPath();
		if (Options.bActivate || !IFileManager::Get().FileExists(*ConfigPath))
		{
			FString ConfigError;
			if (!EvsPaperMapView::WriteConfig(ConfigPath, PackageName, ConfigError, Doc.World.SizeM))
			{
				Result.Error = ConfigError;
				return Result;
			}
			Result.bActivated = true;
		}
	}
	Result.bOk = true;
	return Result;
}

FEvsPaperMapBakeResult EvsPaperMapBake::BakeWorld(const FString& WorldsRoot, const FEvsPaperMapBakeOptions& Options)
{
	FEvsPaperMapBakeResult Result;
	if (!IsValidWorldId(Options.WorldId))
	{
		Result.Error = FString::Printf(TEXT("世界 ID に使えない文字があります（英数字・_・- だけ）: %s"), *Options.WorldId);
		return Result;
	}
	FEvsWorldDoc Doc;
	TArray<FString> Errors;
	if (!EvsWorldDocIO::Load(WorldsRoot / Options.WorldId, Doc, Errors))
	{
		Result.Error = FString::Printf(TEXT("世界 %s を読めません：%s"), *Options.WorldId, *FString::Join(Errors, TEXT(" / ")));
		return Result;
	}
	return Bake(Doc, Options);
}

FString EvsPaperMapBake::DescribeResult(const FEvsPaperMapBakeResult& Result)
{
	if (!Result.bOk)
	{
		return TEXT("紙の地図を焼けませんでした：") + (Result.Error.IsEmpty() ? FString(TEXT("理由が分かりません")) : Result.Error);
	}
	FString Text = FString::Printf(TEXT("紙の地図を焼きました：版 %d（%d 画素）"), Result.Version, Result.ImageSize);
	if (!Result.PackageName.IsEmpty())
	{
		Text += TEXT("・アセット ") + Result.PackageName;
	}
	if (!Result.PngPath.IsEmpty())
	{
		Text += TEXT("・PNG ") + Result.PngPath;
	}
	if (!Result.PrintPngPath.IsEmpty())
	{
		Text += TEXT("・印刷用 PNG ") + Result.PrintPngPath;
	}
	Text += Result.bActivated ? TEXT("・ゲームで使う版にしました") : TEXT("・ゲームで使う版は変えていません");
	return Text;
}

FString EvsPaperMapBake::BakeOpenDoc(const FEvsWorldDoc& Doc, bool bWorldOpen, const FEvsPaperMapBakeOptions& BaseOptions, FEvsPaperMapBakeResult& OutResult)
{
	OutResult = FEvsPaperMapBakeResult();
	if (!bWorldOpen)
	{
		OutResult.Error = TEXT("先に世界を開いてください");
		return OutResult.Error;
	}
	FEvsPaperMapBakeOptions Options = BaseOptions;
	Options.WorldId = Doc.World.WorldId;
	OutResult = Bake(Doc, Options);
	return DescribeResult(OutResult);
}

// 使い方：Evs.BakePaperMap <世界ID> [一辺の画素数] [PNG の書き出し先] [activate]
// 紙の地図を新しい版として焼く（アセット＋PNG）。WorldData は読むだけ。
static FAutoConsoleCommand GEvsBakePaperMapCommand(
	TEXT("Evs.BakePaperMap"),
	TEXT("紙の地図を焼く（14.08.04）。使い方: Evs.BakePaperMap <世界ID> [一辺の画素数=2048] [PNG の書き出し先] [activate]"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		if (Args.Num() < 1)
		{
			UE_LOG(LogEvsEditor, Error, TEXT("使い方: Evs.BakePaperMap <世界ID> [一辺の画素数] [PNG の書き出し先] [activate]"));
			return;
		}
		FEvsPaperMapBakeOptions Options;
		Options.WorldId = Args[0];
		Options.PrintImageSize = EvsPaperMapBake::DefaultPrintImageSize;
		if (Args.Num() >= 2 && FCString::Atoi(*Args[1]) > 0)
		{
			Options.ImageSize = FCString::Atoi(*Args[1]);
		}
		if (Args.Num() >= 3 && !Args[2].Equals(TEXT("activate"), ESearchCase::IgnoreCase))
		{
			Options.PngDir = Args[2];
		}
		Options.bActivate = Args.Last().Equals(TEXT("activate"), ESearchCase::IgnoreCase);
		const FEvsPaperMapBakeResult Result = EvsPaperMapBake::BakeWorld(FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData")), Options);
		if (Result.bOk)
		{
			UE_LOG(LogEvsEditor, Display, TEXT("紙の地図を焼きました：版 %d・%d 画素・アセット %s・PNG %s・ゲームで使う版にした %s"),
				Result.Version, Result.ImageSize, *Result.PackageName, *Result.PngPath, Result.bActivated ? TEXT("はい") : TEXT("いいえ"));
		}
		else
		{
			UE_LOG(LogEvsEditor, Error, TEXT("紙の地図を焼けませんでした：%s"), *Result.Error);
		}
	}));
