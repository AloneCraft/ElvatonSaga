#include "EvsPaperMapSubsystem.h"
#include "EvsGameTypes.h"
#include "EvsGameSubsystems.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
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

namespace EvsPaperMapViewDetail
{
	bool ReadNumbers(const FJsonObject& Object, const TCHAR* Name, TArray<double>& Out)
	{
		Out.Reset();
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!Object.TryGetArrayField(Name, Values))
		{
			return false;
		}
		for (const TSharedPtr<FJsonValue>& Value : *Values)
		{
			double Number = 0.0;
			if (!Value.IsValid() || !Value->TryGetNumber(Number) || !FMath::IsFinite(Number))
			{
				return false;
			}
			Out.Add(Number);
		}
		return true;
	}

	// 折り目は、紙の内側（0〜1）に、小さい順で並ぶ。
	bool IsFoldList(const TArray<double>& Folds)
	{
		constexpr int32 MaxFolds = 8;
		constexpr double MinPanel = 0.02;	// 折り目と折り目（端）の間の、いちばん狭い割合
		double Previous = 0.0;
		for (const double Fold : Folds)
		{
			if (Fold < Previous + MinPanel || Fold > 1.0 - MinPanel)
			{
				return false;
			}
			Previous = Fold;
		}
		return Folds.Num() <= MaxFolds;
	}

	// 1 枚分の値が正しいか。違うところの名前と理由を返す。正しければ空。
	FString FindProblem(const FEvsPaperMapEntry& Entry)
	{
		if (Entry.Id.IsEmpty())
		{
			return TEXT("id（地図の名前）がありません");
		}
		if (Entry.WorldId.IsEmpty() || Entry.Title.IsEmpty())
		{
			return TEXT("worldId（世界）か title（見出し）がありません");
		}
		// 素材の置き場の外・オブジェクト名つきの形・空白は断る（ゲームフォルダーの外を読まない）。
		if (!Entry.Asset.StartsWith(TEXT("/Game/")) || Entry.Asset.Contains(TEXT(".")) || Entry.Asset.Contains(TEXT(" ")) || Entry.Asset.Contains(TEXT("//")) || Entry.Asset.EndsWith(TEXT("/")))
		{
			return FString::Printf(TEXT("asset の形が違います（/Game/… のパッケージ名だけを書く）：%s"), *Entry.Asset);
		}
		if (Entry.Aspect < 0.2 || Entry.Aspect > 5.0)
		{
			return TEXT("aspect（紙の横 ÷ 縦）は 0.2〜5 です");
		}
		const FVector4& Rect = Entry.MapRect;
		if (Rect.X < 0.0 || Rect.Y < 0.0 || Rect.Z > 1.0 || Rect.W > 1.0 || Rect.Z - Rect.X < 0.01 || Rect.W - Rect.Y < 0.01)
		{
			return TEXT("mapRect（世界の絵がある四角）は [左, 上, 右, 下] を 0〜1 で書きます");
		}
		if (Entry.WorldSizeM <= 0.0)
		{
			return TEXT("worldSizeM（世界の一辺）は 0 より大きい数です");
		}
		if (!IsFoldList(Entry.FoldsV) || !IsFoldList(Entry.FoldsH))
		{
			return TEXT("foldsV・foldsH（折り目）は 0〜1 の間に小さい順で書きます");
		}
		if (Entry.Age < 0.0)
		{
			return TEXT("age（紙の古び）は 0 以上です");
		}
		return FString();
	}

	FString ReadEntry(const FJsonObject& Object, FEvsPaperMapEntry& Out)
	{
		Object.TryGetStringField(TEXT("id"), Out.Id);
		Object.TryGetStringField(TEXT("worldId"), Out.WorldId);
		Object.TryGetStringField(TEXT("title"), Out.Title);
		Object.TryGetStringField(TEXT("asset"), Out.Asset);
		Object.TryGetStringField(TEXT("needItem"), Out.NeedItem);
		TArray<double> Rect, Offset;
		if (!Object.TryGetNumberField(TEXT("aspect"), Out.Aspect) || !Object.TryGetNumberField(TEXT("worldSizeM"), Out.WorldSizeM) || !Object.TryGetNumberField(TEXT("age"), Out.Age))
		{
			return TEXT("aspect・worldSizeM・age（数）がそろっていません");
		}
		if (!ReadNumbers(Object, TEXT("mapRect"), Rect) || Rect.Num() != 4 || !ReadNumbers(Object, TEXT("worldOffsetM"), Offset) || Offset.Num() != 2)
		{
			return TEXT("mapRect（数 4 つ）か worldOffsetM（数 2 つ）の形が違います");
		}
		if (!ReadNumbers(Object, TEXT("foldsV"), Out.FoldsV) || !ReadNumbers(Object, TEXT("foldsH"), Out.FoldsH))
		{
			return TEXT("foldsV・foldsH（折り目）の形が違います");
		}
		Out.MapRect = FVector4(Rect[0], Rect[1], Rect[2], Rect[3]);
		Out.WorldOffsetM = FVector2D(Offset[0], Offset[1]);
		return FindProblem(Out);
	}
}

bool EvsPaperMapView::ParseConfig(const FString& Json, TArray<FEvsPaperMapEntry>& Out, FString& OutError)
{
	Out.Reset();
	OutError.Reset();
	TSharedPtr<FJsonObject> Object;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
	if (!FJsonSerializer::Deserialize(Reader, Object) || !Object.IsValid())
	{
		OutError = TEXT("paper_map.json を JSON として読めません");
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* Maps = nullptr;
	if (!Object->TryGetArrayField(TEXT("maps"), Maps) || Maps->Num() == 0)
	{
		OutError = TEXT("paper_map.json に maps（地図の並び）がありません");
		return false;
	}
	TArray<FEvsPaperMapEntry> Read;
	for (int32 Index = 0; Index < Maps->Num(); ++Index)
	{
		const TSharedPtr<FJsonObject>* Map = nullptr;
		FEvsPaperMapEntry Entry;
		FString Problem = (*Maps)[Index].IsValid() && (*Maps)[Index]->TryGetObject(Map) ? EvsPaperMapViewDetail::ReadEntry(**Map, Entry) : TEXT("地図の形ではありません");
		if (Problem.IsEmpty() && Read.ContainsByPredicate([&Entry](const FEvsPaperMapEntry& Other) { return Other.Id == Entry.Id; }))
		{
			Problem = TEXT("同じ id の地図が 2 つあります");
		}
		if (!Problem.IsEmpty())
		{
			OutError = FString::Printf(TEXT("paper_map.json の %d 枚目（%s）：%s"), Index + 1, *Entry.Id, *Problem);
			return false;
		}
		Read.Add(MoveTemp(Entry));
	}
	Out = MoveTemp(Read);
	return true;
}

FString EvsPaperMapView::MakeConfigText(const TArray<FEvsPaperMapEntry>& Entries)
{
	FString Text;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Text);
	const auto WriteNumbers = [&Writer](const TCHAR* Name, const TArray<double>& Numbers) { Writer->WriteValue(Name, Numbers); };
	Writer->WriteObjectStart();
	Writer->WriteArrayStart(TEXT("maps"));
	for (const FEvsPaperMapEntry& Entry : Entries)
	{
		Writer->WriteObjectStart();
		Writer->WriteValue(TEXT("id"), Entry.Id);
		Writer->WriteValue(TEXT("worldId"), Entry.WorldId);
		Writer->WriteValue(TEXT("title"), Entry.Title);
		Writer->WriteValue(TEXT("asset"), Entry.Asset);
		Writer->WriteValue(TEXT("aspect"), Entry.Aspect);
		WriteNumbers(TEXT("mapRect"), { Entry.MapRect.X, Entry.MapRect.Y, Entry.MapRect.Z, Entry.MapRect.W });
		Writer->WriteValue(TEXT("worldSizeM"), Entry.WorldSizeM);
		WriteNumbers(TEXT("worldOffsetM"), { Entry.WorldOffsetM.X, Entry.WorldOffsetM.Y });
		WriteNumbers(TEXT("foldsV"), Entry.FoldsV);
		WriteNumbers(TEXT("foldsH"), Entry.FoldsH);
		Writer->WriteValue(TEXT("age"), Entry.Age);
		Writer->WriteValue(TEXT("needItem"), Entry.NeedItem);
		Writer->WriteObjectEnd();
	}
	Writer->WriteArrayEnd();
	Writer->WriteObjectEnd();
	Writer->Close();
	return Text;
}

bool EvsPaperMapView::WriteEntry(const FString& FilePath, const FEvsPaperMapEntry& Entry, FString& OutError)
{
	OutError = EvsPaperMapViewDetail::FindProblem(Entry);
	if (!OutError.IsEmpty())
	{
		return false;
	}
	IFileManager& Files = IFileManager::Get();
	TArray<FEvsPaperMapEntry> Entries;
	if (Files.FileExists(*FilePath))
	{
		FString Now;
		if (!FFileHelper::LoadFileToString(Now, *FilePath))
		{
			OutError = FString::Printf(TEXT("読めません：%s"), *FilePath);
			return false;
		}
		if (!ParseConfig(Now, Entries, OutError))
		{
			return false;
		}
	}
	if (FEvsPaperMapEntry* Same = Entries.FindByPredicate([&Entry](const FEvsPaperMapEntry& Other) { return Other.Id == Entry.Id; }))
	{
		*Same = Entry;
	}
	else
	{
		Entries.Add(Entry);
	}
	const FString TempPath = FilePath + TEXT(".tmp");
	Files.MakeDirectory(*FPaths::GetPath(FilePath), true);
	if (!FFileHelper::SaveStringToFile(MakeConfigText(Entries), *TempPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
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
	Material = nullptr;
	LoadedAsset.Reset();
	Brush = FSlateBrush();
	Entries.Reset();
	Opened = INDEX_NONE;
	ListCursor = 0;
	Message.Reset();

	FString Text;
	if (!IFileManager::Get().FileExists(*ConfigFilePath))
	{
		State = EEvsPaperMapState::NotConfigured;
		Message = TEXT("紙の地図は、まだ焼かれていません。\n【仮】エディターのコンソールで Evs.BakePaperMap <世界ID> を実行すると、焼けます（仕様書 14.08.04）。");
		return;
	}
	FString Error;
	if (!FFileHelper::LoadFileToString(Text, *ConfigFilePath) || !EvsPaperMapView::ParseConfig(Text, Entries, Error))
	{
		State = EEvsPaperMapState::ConfigBroken;
		Message = FString::Printf(TEXT("紙の地図の設定（paper_map.json）を読めません。%s"), *Error);
		UE_LOG(LogEvsGame, Warning, TEXT("紙の地図：%s"), *Message);
		return;
	}
	State = EEvsPaperMapState::NotOpened;
}

TArray<int32> UEvsPaperMapSubsystem::GetOwnedEntries() const
{
	TArray<int32> Out;
	for (int32 Index = 0; Index < Entries.Num(); ++Index)
	{
		if (!Entries[Index].NeedItem.IsEmpty())
		{
			const UEvsInventorySubsystem* Inventory = GetGameInstance() ? GetGameInstance()->GetSubsystem<UEvsInventorySubsystem>() : nullptr;
			if (!Inventory || Inventory->GetCount(FName(*Entries[Index].NeedItem)) <= 0)
			{
				continue;
			}
		}
		Out.Add(Index);
	}
	return Out;
}

bool UEvsPaperMapSubsystem::ShowInMenu(bool bOnTab, bool bSheetGone)
{
	if (!bOnTab)
	{
		// 紙をたたみ終えてから、開いていた地図を忘れる（たたんでいる途中で絵が消えないように）。
		if (bSheetGone && Opened != INDEX_NONE)
		{
			Opened = INDEX_NONE;
			State = EEvsPaperMapState::NotOpened;
			Message.Reset();
		}
		return false;
	}
	EnsureLoaded();
	if (State == EEvsPaperMapState::NotOpened)
	{
		const TArray<int32> Owned = GetOwnedEntries();
		if (Owned.Num() == 1)
		{
			Open(Owned[0]);
		}
		else if (Owned.Num() == 0)
		{
			Message = TEXT("地図を持っていない");
		}
		else
		{
			Message.Reset();
			ListCursor = FMath::Clamp(ListCursor, 0, Owned.Num() - 1);
		}
	}
	return IsReady();
}

void UEvsPaperMapSubsystem::SetListCursor(int32 Row)
{
	ListCursor = FMath::Clamp(Row, 0, FMath::Max(0, GetOwnedEntries().Num() - 1));
}

void UEvsPaperMapSubsystem::MoveListCursor(int32 Delta)
{
	if (const int32 Num = GetOwnedEntries().Num(); Num > 0)
	{
		ListCursor = ((ListCursor + Delta) % Num + Num) % Num;
	}
}

void UEvsPaperMapSubsystem::OpenAtCursor()
{
	if (const TArray<int32> Owned = GetOwnedEntries(); IsChoosing() && Owned.IsValidIndex(ListCursor))
	{
		Open(Owned[ListCursor]);
	}
}

void UEvsPaperMapSubsystem::Open(int32 EntryIndex)
{
	const FEvsPaperMapEntry& Entry = Entries[EntryIndex];
	Opened = EntryIndex;
	Projector.View = FEvsPaperView();
	Projector.Shape.Aspect = Entry.Aspect;
	Projector.Shape.FoldsV = Entry.FoldsV;
	Projector.Shape.FoldsH = Entry.FoldsH;
	Projector.MapRect = Entry.MapRect;
	Projector.WorldSizeM = Entry.WorldSizeM;
	Projector.WorldOffsetM = Entry.WorldOffsetM;
	if (!LoadAssets(Entry))
	{
		UE_LOG(LogEvsGame, Warning, TEXT("紙の地図：%s"), *Message);
		return;
	}
	State = EEvsPaperMapState::Ready;
	Message.Reset();
	UE_LOG(LogEvsGame, Log, TEXT("紙の地図を開きました：%s（%s）"), *Entry.Title, *Entry.Asset);
}

bool UEvsPaperMapSubsystem::LoadAssets(const FEvsPaperMapEntry& Entry)
{
	if (Material && LoadedAsset == Entry.Asset)
	{
		return true;
	}
	Material = nullptr;
	LoadedAsset.Reset();
	Brush = FSlateBrush();

	const auto Load = [](const FString& PackageName) -> UTexture2D*
	{
		return FPackageName::DoesPackageExist(PackageName) ? LoadObject<UTexture2D>(nullptr, *EvsPaperMapView::ObjectPathFor(PackageName), nullptr, LOAD_NoWarn) : nullptr;
	};
	UTexture2D* const Clean = Load(Entry.Asset);
	if (!Clean)
	{
		State = EEvsPaperMapState::AssetMissing;
		Message = FString::Printf(TEXT("%sは、まだ焼かれていません。絵がありません：%s"), *Entry.Title, *Entry.Asset);
		return false;
	}
	TArray<FString> Missing;
	UTexture2D* const Stain = Load(Entry.Asset + TEXT("_Stain"));
	UTexture2D* const Relief = Load(Entry.Asset + TEXT("_Relief"));
	if (!Stain)
	{
		Missing.Add(TEXT("しみの絵（_Stain）"));
	}
	if (!Relief)
	{
		Missing.Add(TEXT("でこぼこの絵（_Relief）"));
	}
	const FString MaterialPackage(EvsPaperMapView::MaterialPath);
	UMaterialInterface* const Base = FPackageName::DoesPackageExist(MaterialPackage) ? LoadObject<UMaterialInterface>(nullptr, *EvsPaperMapView::ObjectPathFor(MaterialPackage), nullptr, LOAD_NoWarn) : nullptr;
	if (!Base)
	{
		Missing.Add(TEXT("紙の材質（M_PaperMap）"));
	}
	else
	{
		for (const TCHAR* Name : { TEXT("Clean"), TEXT("Stain"), TEXT("Relief") })
		{
			UTexture* Ignored = nullptr;
			if (!Base->GetTextureParameterValue(FName(Name), Ignored))
			{
				Missing.Add(FString::Printf(TEXT("紙の材質の引数 %s"), Name));
			}
		}
	}
	if (Missing.Num() > 0)
	{
		State = EEvsPaperMapState::NeedsRebake;
		Message = FString::Printf(TEXT("%sは、焼き直しが要ります。足りない物：%s"), *Entry.Title, *FString::Join(Missing, TEXT("、")));
		return false;
	}
	for (UTexture2D* Texture : { Clean, Stain, Relief })
	{
		Texture->bForceMiplevelsToBeResident = true;	// 画面の部品だけが使う絵は、世界の側の見積もりでぼやけた段が選ばれるため
	}
	Material = UMaterialInstanceDynamic::Create(Base, this);
	Material->SetTextureParameterValue(TEXT("Clean"), Clean);
	Material->SetTextureParameterValue(TEXT("Stain"), Stain);
	Material->SetTextureParameterValue(TEXT("Relief"), Relief);
	Material->SetScalarParameterValue(TEXT("ReliefStrength"), 1.f);
	Material->SetScalarParameterValue(TEXT("Age"), static_cast<float>(Entry.Age));
	Brush.DrawAs = ESlateBrushDrawType::Image;
	Brush.SetResourceObject(Material);
	Brush.SetImageSize(FVector2D(Clean->GetSizeX(), Clean->GetSizeY()));
	LoadedAsset = Entry.Asset;
	return true;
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
