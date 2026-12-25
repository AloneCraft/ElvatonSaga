#include "EvsPaperMapBake.h"
#include "EvsGameSubsystems.h"
#include "EvsPaperMapMaterial.h"
#include "EvsPaperMapSubsystem.h"
#include "EvsTownData.h"
#include "EvsWorldDoc.h"
#include "EvsWorldEditorSubsystem.h"
#include "Dom/JsonObject.h"
#include "Engine/Texture2D.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopedSlowTask.h"
#include "Modules/ModuleManager.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/Package.h"

namespace
{
	const TCHAR* EvsPaperMapStainSuffix = TEXT("_Stain");
	const TCHAR* EvsPaperMapReliefSuffix = TEXT("_Relief");

	// ゲームの中で開く地図。題・向き・折り目などは台本（make.py の MAPS と draw.js）が決める。
	struct FEvsPaperMapKind
	{
		const TCHAR* WorldId;
		const TCHAR* Id;
		const TCHAR* NeedItem;		// 持っていると開ける物。空なら、はじめから
		FVector2D WorldOffsetM;		// いま遊ぶ世界（W1）の点を、その地図の世界の点へ直す足し算（Tools/WorldPlan/make_w2.py の DX・DY）
	};

	const FEvsPaperMapKind* EvsPaperMapFindKind(const FString& WorldId)
	{
		static const FEvsPaperMapKind Kinds[] = {
			{ TEXT("W1"), TEXT("south"), TEXT(""), FVector2D::ZeroVector },
			{ TEXT("W2"), TEXT("world"), TEXT("key_world_map"), FVector2D(-4032.0, 4032.0) },
		};
		for (const FEvsPaperMapKind& Kind : Kinds)
		{
			if (WorldId.Equals(Kind.WorldId, ESearchCase::CaseSensitive))
			{
				return &Kind;
			}
		}
		return nullptr;
	}

	FString EvsPaperMapDefaultPngDir()
	{
		return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("PaperMap"));
	}

	FString EvsPaperMapPngPath(const FString& Dir, const FString& WorldId, int32 Version, bool bPrint = false)
	{
		return Dir / FString::Printf(TEXT("PaperMap_%s_v%03d%s.png"), *WorldId, Version, bPrint ? TEXT("_print") : TEXT(""));
	}

	// 抜けるときに一時フォルダーを消す。
	struct FEvsPaperMapTempDir
	{
		FString Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectIntermediateDir() / TEXT("PaperMap") / FGuid::NewGuid().ToString());
		~FEvsPaperMapTempDir() { IFileManager::Get().DeleteDirectory(*Path, false, true); }
	};

	// 台本を動かして、終わるまで待つ。失敗したら、台本が書いた「失敗：…」の行を理由にする。
	bool EvsPaperMapRunScript(const FString& Python, const FString& Params, double TimeoutSeconds, FString& OutError)
	{
		void* ReadPipe = nullptr;
		void* WritePipe = nullptr;
		if (!FPlatformProcess::CreatePipe(ReadPipe, WritePipe))
		{
			OutError = TEXT("台本の返事を受け取る用意ができません");
			return false;
		}
		FProcHandle Process = FPlatformProcess::CreateProc(*Python, *Params, false, true, true, nullptr, 0, nullptr, WritePipe);
		if (!Process.IsValid())
		{
			FPlatformProcess::ClosePipe(ReadPipe, WritePipe);
			OutError = FString::Printf(TEXT("Python を動かせません: %s"), *Python);
			return false;
		}
		FScopedSlowTask Task(1.f, NSLOCTEXT("EvsPaperMap", "Drawing", "紙の地図を描いています（1 分ほど）"));
		Task.MakeDialog();
		TArray<uint8> Output;
		auto Drain = [&Output, ReadPipe]()
		{
			TArray<uint8> Piece;
			if (FPlatformProcess::ReadPipeToArray(ReadPipe, Piece))
			{
				Output.Append(Piece);
			}
		};
		const double Start = FPlatformTime::Seconds();
		bool bTimedOut = false;
		while (FPlatformProcess::IsProcRunning(Process))
		{
			Drain();
			if (FPlatformTime::Seconds() - Start > TimeoutSeconds)
			{
				bTimedOut = true;
				FPlatformProcess::TerminateProc(Process, true);	// 自分が動かした物（とその子）だけを止める
				FPlatformProcess::WaitForProc(Process);
				break;
			}
			Task.EnterProgressFrame(0.f);
			FPlatformProcess::Sleep(0.05f);
		}
		Drain();
		int32 Code = -1;
		FPlatformProcess::GetProcReturnCode(Process, &Code);
		FPlatformProcess::CloseProc(Process);
		FPlatformProcess::ClosePipe(ReadPipe, WritePipe);
		if (bTimedOut)
		{
			OutError = FString::Printf(TEXT("%.0f 秒たっても描き終わりません"), TimeoutSeconds);
			return false;
		}
		if (Code == 0)
		{
			return true;
		}
		Output.Add(0);
		FString Text = FString(UTF8_TO_TCHAR(reinterpret_cast<const char*>(Output.GetData()))).TrimStartAndEnd();
		if (!Text.Split(TEXT("失敗："), nullptr, &OutError, ESearchCase::CaseSensitive, ESearchDir::FromEnd))
		{
			OutError = FString::Printf(TEXT("描く台本が止まりました（番号 %d）：%s"), Code, *Text.Right(600));
		}
		return false;
	}

	struct FEvsPaperMapPixels
	{
		int32 Width = 0;
		int32 Height = 0;
		TArray64<uint8> Bgra;
	};

	bool EvsPaperMapReadPng(const FString& Path, FEvsPaperMapPixels& Out, FString& OutError)
	{
		TArray64<uint8> Bytes;
		IImageWrapperModule& Module = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
		const TSharedPtr<IImageWrapper> Wrapper = Module.CreateImageWrapper(EImageFormat::PNG);
		if (!FFileHelper::LoadFileToArray(Bytes, *Path) || !Wrapper.IsValid() || !Wrapper->SetCompressed(Bytes.GetData(), Bytes.Num()) || !Wrapper->GetRaw(ERGBFormat::BGRA, 8, Out.Bgra))
		{
			OutError = FString::Printf(TEXT("描いた絵を読めません: %s"), *Path);
			return false;
		}
		Out.Width = static_cast<int32>(Wrapper->GetWidth());
		Out.Height = static_cast<int32>(Wrapper->GetHeight());
		if (Out.Width <= 0 || Out.Height <= 0 || Out.Bgra.Num() != static_cast<int64>(Out.Width) * Out.Height * 4)
		{
			OutError = FString::Printf(TEXT("描いた絵の大きさが合いません: %s"), *Path);
			return false;
		}
		return true;
	}

	bool EvsPaperMapSaveTexture(const FString& AssetName, const FEvsPaperMapPixels& Pixels, EvsPaperMapMaterial::ELayer Layer, FString& OutError)
	{
		const FString PackageName = EvsPaperMapBake::PackageFolder() / AssetName;
		UPackage* Package = CreatePackage(*PackageName);
		UTexture2D* Texture = Package ? NewObject<UTexture2D>(Package, *AssetName, RF_Public | RF_Standalone) : nullptr;
		if (!Texture)
		{
			OutError = FString::Printf(TEXT("素材を作れません: %s"), *PackageName);
			return false;
		}
		EvsPaperMapMaterial::SetUpTexture(*Texture, Pixels.Width, Pixels.Height, Pixels.Bgra.GetData(), Layer);
		return EvsPaperMapMaterial::SaveAsset(*Texture, OutError);
	}

	bool EvsPaperMapCopyFile(const FString& From, const FString& To, FString& OutError)
	{
		IFileManager& Files = IFileManager::Get();
		Files.MakeDirectory(*FPaths::GetPath(To), true);
		const FString TempPath = To + TEXT(".tmp");
		if (Files.Copy(*TempPath, *From) != COPY_OK || !Files.Move(*To, *TempPath, true, true))
		{
			Files.Delete(*TempPath);
			OutError = FString::Printf(TEXT("PNG を書けません: %s"), *To);
			return false;
		}
		return true;
	}

	// その地図の使う版が、もう設定にあるか。
	bool EvsPaperMapHasEntry(const FString& ConfigPath, const FString& WorldId)
	{
		FString Text;
		FString Error;
		TArray<FEvsPaperMapEntry> Entries;
		return FFileHelper::LoadFileToString(Text, *ConfigPath) && EvsPaperMapView::ParseConfig(Text, Entries, Error)
			&& Entries.ContainsByPredicate([&WorldId](const FEvsPaperMapEntry& Entry) { return Entry.WorldId == WorldId; });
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

FLinearColor EvsPaperMapBake::DefaultLightDir()
{
	return FLinearColor(-0.6f, -0.6f, 1.f, 0.f);	// 台本の LIGHT と同じ
}

bool EvsPaperMapBake::IsValidWorldId(const FString& WorldId)
{
	if (WorldId.IsEmpty())
	{
		return false;
	}
	for (const TCHAR Ch : WorldId)
	{
		if (Ch > 127 || (!FChar::IsAlnum(Ch) && Ch != TEXT('_') && Ch != TEXT('-')))
		{
			return false;
		}
	}
	return true;
}

int32 EvsPaperMapBake::NextVersion(const FString& WorldId, bool bCheckAsset, const FString& PngDir)
{
	const FString Dir = PngDir.IsEmpty() ? EvsPaperMapDefaultPngDir() : PngDir;
	for (int32 Version = 1; Version < 10000; ++Version)
	{
		const FString Package = PackageFolder() / AssetNameFor(WorldId, Version);
		const bool bAssetTaken = bCheckAsset && (FPackageName::DoesPackageExist(Package)
			|| FPackageName::DoesPackageExist(Package + EvsPaperMapStainSuffix) || FPackageName::DoesPackageExist(Package + EvsPaperMapReliefSuffix));
		const bool bPngTaken = IFileManager::Get().FileExists(*EvsPaperMapPngPath(Dir, WorldId, Version))
			|| IFileManager::Get().FileExists(*EvsPaperMapPngPath(Dir, WorldId, Version, true));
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

bool EvsPaperMapBake::IsGameMap(const FString& WorldId)
{
	return EvsPaperMapFindKind(WorldId) != nullptr;
}

bool EvsPaperMapBake::MakeEntry(const FString& WorldId, const FString& PackageName, const FString& InfoJson, FEvsPaperMapEntry& OutEntry, FString& OutError)
{
	const FEvsPaperMapKind* Kind = EvsPaperMapFindKind(WorldId);
	if (!Kind)
	{
		OutError = FString::Printf(TEXT("世界 %s は、ゲームの中で開く地図ではありません"), *WorldId);
		return false;
	}
	TSharedPtr<FJsonObject> Info;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(InfoJson), Info) || !Info.IsValid())
	{
		OutError = TEXT("描く台本の返事（info.json）を読めません");
		return false;
	}
	auto ReadNumbers = [&Info](const TCHAR* Field)
	{
		TArray<double> Numbers;
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (Info->TryGetArrayField(Field, Values))
		{
			for (const TSharedPtr<FJsonValue>& Value : *Values)
			{
				Numbers.Add(Value->AsNumber());
			}
		}
		return Numbers;
	};
	FEvsPaperMapEntry Entry;
	Entry.Id = Kind->Id;
	Entry.WorldId = WorldId;
	Entry.Asset = PackageName;
	Entry.NeedItem = Kind->NeedItem;
	Entry.WorldOffsetM = Kind->WorldOffsetM;
	Entry.FoldsV = ReadNumbers(TEXT("foldsV"));
	Entry.FoldsH = ReadNumbers(TEXT("foldsH"));
	const TArray<double> Rect = ReadNumbers(TEXT("mapRect"));
	if (!Info->TryGetStringField(TEXT("title"), Entry.Title) || !Info->TryGetNumberField(TEXT("aspect"), Entry.Aspect)
		|| !Info->TryGetNumberField(TEXT("worldSizeM"), Entry.WorldSizeM) || !Info->TryGetNumberField(TEXT("age"), Entry.Age)
		|| Rect.Num() != 4 || Entry.FoldsV.IsEmpty() || Entry.FoldsH.IsEmpty())
	{
		OutError = TEXT("描く台本の返事（info.json）に、要る項目がありません");
		return false;
	}
	Entry.MapRect = FVector4(Rect[0], Rect[1], Rect[2], Rect[3]);
	OutEntry = Entry;
	return true;
}

FEvsPaperMapBakeResult EvsPaperMapBake::Bake(const FEvsWorldDoc& Doc, const FEvsPaperMapBakeOptions& Options)
{
	FEvsPaperMapBakeResult Result;
	if (!IsValidWorldId(Options.WorldId))
	{
		Result.Error = FString::Printf(TEXT("世界 ID に使えない文字があります（英数字・_・- だけ）: %s"), *Options.WorldId);
		return Result;
	}
	if (Options.bActivate && Options.bWriteAsset && !IsGameMap(Options.WorldId))
	{
		Result.Error = FString::Printf(TEXT("世界 %s は、ゲームの中で開く地図ではないので、ゲームで使う版にできません"), *Options.WorldId);
		return Result;
	}
	const FString PngDir = Options.PngDir.IsEmpty() ? EvsPaperMapDefaultPngDir() : Options.PngDir;
	const int32 Version = NextVersion(Options.WorldId, Options.bWriteAsset, PngDir);
	if (Version <= 0)
	{
		Result.Error = TEXT("空いている版の番号がありません");
		return Result;
	}
	const FString Python = Options.PythonPath.IsEmpty()
		? FPaths::ConvertRelativePathToFull(FPaths::EngineDir() / TEXT("Binaries/ThirdParty/Python3/Win64/python.exe")) : Options.PythonPath;
	const FString Script = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Tools/PaperMap/make.py"));
	for (const FString& Needed : { Python, Script })
	{
		if (!IFileManager::Get().FileExists(*Needed))
		{
			Result.Error = FString::Printf(TEXT("絵を描くのに要る物がありません: %s"), *Needed);
			return Result;
		}
	}

	// 世界の文書を、世界のフォルダーの形で書き出す（保存前の編集も入る。正本は触らない）。
	FEvsPaperMapTempDir Temp;
	const FString WorldDir = Temp.Path / TEXT("world");
	const FString OutDir = Options.LayerDir.IsEmpty() ? Temp.Path / TEXT("out") : FPaths::ConvertRelativePathToFull(Options.LayerDir);
	FEvsWorldDoc Drawn = WithShownTownNames(Doc);
	Drawn.World.WorldId = Options.WorldId;
	TArray<FString> Errors;
	if (!EvsWorldDocIO::Save(WorldDir, Drawn, Errors))
	{
		Result.Error = TEXT("世界を台本へ渡せません：") + FString::Join(Errors, TEXT(" / "));
		return Result;
	}
	const int32 PrintWidth = FMath::Max(0, Options.PrintImageSize);
	const bool bTwice = PrintWidth > 0 && PrintWidth != Options.ImageSize;	// 大きさが違えば、2 回描く
	FString Params = FString::Printf(TEXT("-I -B -X utf8 \"%s\" %s --world-dir \"%s\" --out \"%s\" --width %d --print-width %d --timeout %d"),
		*Script, *Options.WorldId, *WorldDir, *OutDir, Options.ImageSize, PrintWidth, FMath::Max(1, FMath::FloorToInt32(Options.TimeoutSeconds * (bTwice ? 0.45 : 0.9))));
	if (!Options.FontPath.IsEmpty())
	{
		Params += FString::Printf(TEXT(" --font \"%s\""), *Options.FontPath);
	}
	if (!Options.BrowserPath.IsEmpty())
	{
		Params += FString::Printf(TEXT(" --browser \"%s\""), *Options.BrowserPath);
	}
	if (!EvsPaperMapRunScript(Python, Params, Options.TimeoutSeconds, Result.Error))
	{
		return Result;
	}
	const FString CleanPath = OutDir / TEXT("clean.png");
	FEvsPaperMapPixels Clean;
	FString Info;
	if (!EvsPaperMapReadPng(CleanPath, Clean, Result.Error))
	{
		return Result;
	}
	if (!FFileHelper::LoadFileToString(Info, *(OutDir / TEXT("info.json"))))
	{
		Result.Error = TEXT("描く台本の返事（info.json）がありません");
		return Result;
	}
	Result.Version = Version;
	Result.ImageSize = Clean.Width;
	Result.ImageHeight = Clean.Height;

	if (Options.bWritePng)
	{
		const FString PngPath = EvsPaperMapPngPath(PngDir, Options.WorldId, Version);
		if (!EvsPaperMapCopyFile(CleanPath, PngPath, Result.Error))
		{
			return Result;
		}
		Result.PngPath = PngPath;
	}
	if (PrintWidth > 0)
	{
		const FString PrintPath = EvsPaperMapPngPath(PngDir, Options.WorldId, Version, true);
		if (!EvsPaperMapCopyFile(OutDir / TEXT("print.png"), PrintPath, Result.Error))
		{
			return Result;
		}
		Result.PrintPngPath = PrintPath;
	}

	if (Options.bWriteAsset)
	{
		const FString AssetName = AssetNameFor(Options.WorldId, Version);
		FEvsPaperMapPixels Stain;
		FEvsPaperMapPixels Relief;
		if (!EvsPaperMapReadPng(OutDir / TEXT("stain.png"), Stain, Result.Error) || !EvsPaperMapReadPng(OutDir / TEXT("relief.png"), Relief, Result.Error)
			|| !EvsPaperMapMaterial::EnsureSaved(Result.Error)
			|| !EvsPaperMapSaveTexture(AssetName + EvsPaperMapStainSuffix, Stain, EvsPaperMapMaterial::ELayer::Stain, Result.Error)
			|| !EvsPaperMapSaveTexture(AssetName + EvsPaperMapReliefSuffix, Relief, EvsPaperMapMaterial::ELayer::Relief, Result.Error)
			|| !EvsPaperMapSaveTexture(AssetName, Clean, EvsPaperMapMaterial::ELayer::Clean, Result.Error))
		{
			return Result;
		}
		Result.PackageName = PackageFolder() / AssetName;

		// ゲームで使う版：頼まれたとき、または、その地図の使う版がまだ決まっていないとき。
		const FString ConfigPath = EvsPaperMapView::ConfigPath();
		if (IsGameMap(Options.WorldId) && (Options.bActivate || !EvsPaperMapHasEntry(ConfigPath, Options.WorldId)))
		{
			FEvsPaperMapEntry Entry;
			if (!MakeEntry(Options.WorldId, Result.PackageName, Info, Entry, Result.Error) || !EvsPaperMapView::WriteEntry(ConfigPath, Entry, Result.Error))
			{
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

TArray<FString> EvsPaperMapBake::CookPackages(const FString& ConfigText, TFunctionRef<bool(const FString& PackageName)> Exists, TArray<FString>& OutMissing)
{
	TArray<FString> Out;
	if (ConfigText.IsEmpty())
	{
		return Out;
	}
	TArray<FEvsPaperMapEntry> Entries;
	FString Error;
	if (!EvsPaperMapView::ParseConfig(ConfigText, Entries, Error))
	{
		OutMissing.Add(Error);
		return Out;
	}
	TArray<FString> Wanted = { EvsPaperMapMaterial::PackageName() };
	for (const FEvsPaperMapEntry& Entry : Entries)
	{
		Wanted.Add(Entry.Asset);
		Wanted.Add(Entry.Asset + EvsPaperMapStainSuffix);
		Wanted.Add(Entry.Asset + EvsPaperMapReliefSuffix);
	}
	for (const FString& Package : Wanted)
	{
		(Exists(Package) ? Out : OutMissing).AddUnique(Package);
	}
	return Out;
}

FString EvsPaperMapBake::DescribeResult(const FEvsPaperMapBakeResult& Result)
{
	if (!Result.bOk)
	{
		return TEXT("紙の地図を焼けませんでした：") + (Result.Error.IsEmpty() ? FString(TEXT("理由が分かりません")) : Result.Error);
	}
	FString Text = FString::Printf(TEXT("紙の地図を焼きました：版 %d（%d×%d 画素）"), Result.Version, Result.ImageSize, Result.ImageHeight);
	if (!Result.PackageName.IsEmpty())
	{
		Text += TEXT("・素材 ") + Result.PackageName;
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

// 使い方：Evs.BakePaperMap <世界ID> [横の画素の数] [PNG の書き出し先] [activate]
// 紙の地図を新しい版として焼く（素材＋PNG）。WorldData は読むだけ。
static FAutoConsoleCommand GEvsBakePaperMapCommand(
	TEXT("Evs.BakePaperMap"),
	TEXT("紙の地図を焼く（14.08.04）。使い方: Evs.BakePaperMap <世界ID> [横の画素の数=4096] [PNG の書き出し先] [activate]"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		if (Args.Num() < 1)
		{
			UE_LOG(LogEvsEditor, Error, TEXT("使い方: Evs.BakePaperMap <世界ID> [横の画素の数] [PNG の書き出し先] [activate]"));
			return;
		}
		FEvsPaperMapBakeOptions Options;
		Options.WorldId = Args[0];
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
			UE_LOG(LogEvsEditor, Display, TEXT("%s"), *EvsPaperMapBake::DescribeResult(Result));
		}
		else
		{
			UE_LOG(LogEvsEditor, Error, TEXT("%s"), *EvsPaperMapBake::DescribeResult(Result));
		}
	}));
