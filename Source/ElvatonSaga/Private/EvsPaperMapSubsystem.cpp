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

bool EvsPaperMapView::ParseConfig(const FString& JsonText, FString& OutAssetPath, FString& OutError, double* OutWorldSizeM)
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
	double WorldSizeM = 0.0;
	if (OutWorldSizeM && Object->TryGetNumberField(TEXT("worldSizeM"), WorldSizeM) && WorldSizeM > 0.0)
	{
		*OutWorldSizeM = WorldSizeM;
	}
	return true;
}

FString EvsPaperMapView::MakeConfigText(const FString& AssetPath, double WorldSizeM)
{
	FString Text;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Text);
	Writer->WriteObjectStart();
	Writer->WriteValue(TEXT("asset"), AssetPath);
	if (WorldSizeM > 0.0)
	{
		Writer->WriteValue(TEXT("worldSizeM"), WorldSizeM);
	}
	Writer->WriteObjectEnd();
	Writer->Close();
	return Text;
}

bool EvsPaperMapView::WriteConfig(const FString& FilePath, const FString& AssetPath, FString& OutError, double WorldSizeM)
{
	FString Check;
	if (!ParseConfig(MakeConfigText(AssetPath), Check, OutError))
	{
		return false;
	}
	const FString TempPath = FilePath + TEXT(".tmp");
	IFileManager& Files = IFileManager::Get();
	Files.MakeDirectory(*FPaths::GetPath(FilePath), true);
	if (!FFileHelper::SaveStringToFile(MakeConfigText(AssetPath, WorldSizeM), *TempPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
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
	Projector.WorldSizeM = FEvsPaperProjector().WorldSizeM;

	FString Text;
	if (!IFileManager::Get().FileExists(*ConfigFilePath))
	{
		State = EEvsPaperMapState::NotConfigured;
		Message = TEXT("紙の地図は、まだ焼かれていません。\n【仮】エディターのコンソールで Evs.BakePaperMap <世界ID> を実行すると、焼けます（仕様書 14.08.04）。");
		return;
	}
	FString Error;
	if (!FFileHelper::LoadFileToString(Text, *ConfigFilePath) || !EvsPaperMapView::ParseConfig(Text, AssetPath, Error, &Projector.WorldSizeM))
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
	Message = FString::Printf(TEXT("紙の地図（%s）"), *FPackageName::GetShortName(AssetPath));
	UE_LOG(LogEvsGame, Log, TEXT("紙の地図を開きました：%s"), *AssetPath);
}

TArray<FEvsPaperMark>* UEvsPaperMapSubsystem::FindMarks() const
{
	UEvsProgressSubsystem* Progress = GetGameInstance() ? GetGameInstance()->GetSubsystem<UEvsProgressSubsystem>() : nullptr;
	return Progress ? &Progress->PaperMarks : nullptr;
}

const TArray<FEvsPaperMark>& UEvsPaperMapSubsystem::GetMarks() const
{
	static const TArray<FEvsPaperMark> None;
	const TArray<FEvsPaperMark>* Marks = FindMarks();
	return Marks ? *Marks : None;
}

void UEvsPaperMapSubsystem::SetSheetOpen(bool bInOpen)
{
	if (bSheetOpen && !bInOpen)
	{
		EndNote(true);
		Projector.View = FEvsPaperView();
		bPadCursor = false;
		NoticeUntilSec = 0.0;
	}
	bSheetOpen = bInOpen;
}

void UEvsPaperMapSubsystem::SetSheetPose(const FEvsPaperPose& Pose, const FEvsPaperUnfoldSettings& Settings, const FVector2D& Size)
{
	Projector.Pose = Pose;
	Projector.Settings = Settings;
	Projector.Size = Size;
}

bool UEvsPaperMapSubsystem::Click(const FVector2D& At)
{
	TArray<FEvsPaperMark>* Marks = FindMarks();
	if (!bSheetOpen || !Marks)
	{
		return false;
	}
	if (EditingMark != INDEX_NONE)
	{
		EndNote(true);	// 書いている途中のクリックは、書き終えるだけ（続けて丸を増やさない）
		return true;
	}
	int32 Index = Projector.MarkAt(*Marks, At);
	if (Index == INDEX_NONE)
	{
		FVector2D AtM;
		if (!Projector.ScreenToWorld(At, AtM))
		{
			return false;
		}
		if (!EvsPaperMarks::Add(*Marks, AtM))
		{
			Notice = TEXT("これ以上　つけられない");
			NoticeUntilSec = FPlatformTime::Seconds() + 2.0;
			return false;
		}
		Index = Marks->Num() - 1;
	}
	EditingMark = Index;
	PendingNote = (*Marks)[Index].Note;
	return true;
}

bool UEvsPaperMapSubsystem::RemoveAt(const FVector2D& At)
{
	TArray<FEvsPaperMark>* Marks = FindMarks();
	if (!bSheetOpen || !Marks)
	{
		return false;
	}
	if (EditingMark != INDEX_NONE)
	{
		EndNote(true);
		return true;
	}
	const int32 Index = Projector.MarkAt(*Marks, At);
	if (Index == INDEX_NONE)
	{
		return false;
	}
	Marks->RemoveAt(Index);
	return true;
}

void UEvsPaperMapSubsystem::Drag(const FVector2D& From, const FVector2D& To)
{
	FVector2D FromUv, ToUv;
	if (bSheetOpen && Projector.ScreenToUv(From, FromUv) && Projector.ScreenToUv(To, ToUv))
	{
		EndNote(true);	// 書いている途中にずらしたら、書き終える（クリックと同じ）
		Projector.View.Center += FromUv - ToUv;
		Projector.View = EvsPaperUnfold::ClampView(Projector.View);
	}
}

void UEvsPaperMapSubsystem::ZoomAt(const FVector2D& At, double Notches)
{
	FVector2D Uv;
	if (bSheetOpen && Projector.ScreenToUv(At, Uv))
	{
		Projector.View = EvsPaperUnfold::ZoomAt(Projector.View, Uv, Notches);
	}
}

FString UEvsPaperMapSubsystem::GetNoteAt(const FVector2D& At) const
{
	const TArray<FEvsPaperMark>& Marks = GetMarks();
	const int32 Index = bSheetOpen ? Projector.MarkAt(Marks, At) : INDEX_NONE;
	return Index != INDEX_NONE && Index != EditingMark ? Marks[Index].Note : FString();
}

void UEvsPaperMapSubsystem::EndNote(bool bKeep)
{
	if (TArray<FEvsPaperMark>* Marks = FindMarks(); bKeep && Marks && Marks->IsValidIndex(EditingMark))
	{
		(*Marks)[EditingMark].Note = PendingNote;
	}
	EditingMark = INDEX_NONE;
	PendingNote.Reset();
}

void UEvsPaperMapSubsystem::MovePadCursor(const FVector2D& Delta)
{
	if (!bSheetOpen || EditingMark != INDEX_NONE)
	{
		return;
	}
	const FVector2D Size = Projector.Size;
	if (!bPadCursor)
	{
		bPadCursor = true;
		PadCursor = Size * 0.5;
	}
	const FVector2D Wanted = PadCursor + Delta;
	PadCursor = FVector2D(FMath::Clamp(Wanted.X, 0.0, Size.X), FMath::Clamp(Wanted.Y, 0.0, Size.Y));
	const FVector2D Over = Wanted - PadCursor;
	if (!Over.IsNearlyZero())
	{
		Drag(PadCursor, PadCursor - Over);
	}
}

void UEvsPaperMapSubsystem::PadClick()
{
	if (EditingMark != INDEX_NONE)
	{
		EndNote(true);
	}
	else if (bPadCursor)
	{
		Click(PadCursor);
	}
	else
	{
		MovePadCursor(FVector2D::ZeroVector);	// まず矢印を出す
	}
}

void UEvsPaperMapSubsystem::PadRemove()
{
	if (bPadCursor)
	{
		RemoveAt(PadCursor);
	}
}

void UEvsPaperMapSubsystem::PadZoom(double Notches)
{
	ZoomAt(bPadCursor ? PadCursor : Projector.Size * 0.5, Notches);
}

void UEvsPaperMapSubsystem::EnsureLoaded()
{
	if (!bLoadAttempted)
	{
		Reload();
	}
}
