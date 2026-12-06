#include "EvsPaperMapSubsystem.h"
#include "EvsGameTypes.h"
#include "EvsGameSubsystems.h"
#include "Engine/Texture2D.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"

FString EvsPaperMapView::ConfigPath()
{
	return UEvsMasterDataSubsystem::GetGameDataDirectory() / TEXT("paper_map.json");
}

bool EvsPaperMapView::ParseConfig(const FString& JsonText, FString& OutAssetPath, FString& OutError)
{
	OutAssetPath.Reset();
	TSharedPtr<FJsonObject> Object;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonText);
	if (!FJsonSerializer::Deserialize(Reader, Object) || !Object.IsValid())
	{
		OutError = TEXT("paper_map.json を JSON として読めません");
		return false;
	}
	FString Asset;
	if (!Object->TryGetStringField(TEXT("asset"), Asset) || Asset.IsEmpty())
	{
		OutError = TEXT("paper_map.json に asset（使う版のアセット名）がありません");
		return false;
	}
	// アセットの置き場の外・オブジェクト名つきの形・空白は断る（ゲームフォルダーの外を読まない）。
	if (!Asset.StartsWith(TEXT("/Game/")) || Asset.Contains(TEXT("..")) || Asset.Contains(TEXT(".")) || Asset.Contains(TEXT(" ")))
	{
		OutError = FString::Printf(TEXT("paper_map.json の asset の形が違います（/Game/… のパッケージ名だけを書く）：%s"), *Asset);
		return false;
	}
	OutAssetPath = Asset;
	return true;
}

FString EvsPaperMapView::MakeConfigText(const FString& AssetPath)
{
	FString Text;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Text);
	Writer->WriteObjectStart();
	Writer->WriteValue(TEXT("asset"), AssetPath);
	Writer->WriteObjectEnd();
	Writer->Close();
	return Text;
}

bool EvsPaperMapView::WriteConfig(const FString& FilePath, const FString& AssetPath, FString& OutError)
{
	FString Check;
	if (!ParseConfig(MakeConfigText(AssetPath), Check, OutError))
	{
		return false;
	}
	const FString TempPath = FilePath + TEXT(".tmp");
	IFileManager& Files = IFileManager::Get();
	Files.MakeDirectory(*FPaths::GetPath(FilePath), true);
	if (!FFileHelper::SaveStringToFile(MakeConfigText(AssetPath), *TempPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		OutError = FString::Printf(TEXT("書けません：%s"), *TempPath);
		return false;
	}
	if (!Files.Move(*FilePath, *TempPath, true, true))
	{
		Files.Delete(*TempPath);
		OutError = FString::Printf(TEXT("置き換えられません：%s"), *FilePath);
		return false;
	}
	return true;
}

FString EvsPaperMapView::ObjectPathFor(const FString& PackageName)
{
	return PackageName + TEXT(".") + FPackageName::GetShortName(PackageName);
}

void UEvsPaperMapSubsystem::ReloadFrom(const FString& ConfigFilePath)
{
	bLoadAttempted = true;
	Texture = nullptr;
	Brush = FSlateBrush();
	AssetPath.Reset();

	FString Text;
	if (!IFileManager::Get().FileExists(*ConfigFilePath))
	{
		State = EEvsPaperMapState::NotConfigured;
		Message = TEXT("紙の地図は、まだ焼かれていません。\n【仮】エディターのコンソールで Evs.BakePaperMap <世界ID> を実行すると、焼けます（仕様書 14.08.04）。");
		return;
	}
	FString Error;
	if (!FFileHelper::LoadFileToString(Text, *ConfigFilePath) || !EvsPaperMapView::ParseConfig(Text, AssetPath, Error))
	{
		AssetPath.Reset();
		State = EEvsPaperMapState::ConfigBroken;
		Message = FString::Printf(TEXT("紙の地図の設定（paper_map.json）を読めません。%s"), *Error);
		UE_LOG(LogEvsGame, Warning, TEXT("紙の地図：%s"), *Message);
		return;
	}
	if (!FPackageName::DoesPackageExist(AssetPath))
	{
		State = EEvsPaperMapState::AssetMissing;
		Message = FString::Printf(TEXT("設定された紙の地図のアセットがありません：%s"), *AssetPath);
		UE_LOG(LogEvsGame, Warning, TEXT("紙の地図：%s"), *Message);
		AssetPath.Reset();
		return;
	}
	const FString ObjectPath = EvsPaperMapView::ObjectPathFor(AssetPath);
	UTexture2D* Loaded = LoadObject<UTexture2D>(nullptr, *ObjectPath, nullptr, LOAD_NoWarn);
	if (!Loaded)
	{
		State = EEvsPaperMapState::AssetMissing;
		Message = FString::Printf(TEXT("紙の地図のアセットを開けません：%s"), *AssetPath);
		UE_LOG(LogEvsGame, Warning, TEXT("紙の地図：%s"), *Message);
		AssetPath.Reset();
		return;
	}
	Texture = Loaded;
	Brush.DrawAs = ESlateBrushDrawType::Image;
	Brush.SetResourceObject(Loaded);
	Brush.SetImageSize(FVector2D(Loaded->GetSizeX(), Loaded->GetSizeY()));
	State = EEvsPaperMapState::Ready;
	Message = FString::Printf(TEXT("紙の地図（%s）。丸とコメントを書く機能は、まだありません（14.08.04）。"), *FPackageName::GetShortName(AssetPath));
	UE_LOG(LogEvsGame, Log, TEXT("紙の地図を開きました：%s"), *AssetPath);
}

void UEvsPaperMapSubsystem::EnsureLoaded()
{
	if (!bLoadAttempted)
	{
		Reload();
	}
}
