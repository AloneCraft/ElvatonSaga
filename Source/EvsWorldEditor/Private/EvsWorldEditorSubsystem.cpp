#include "EvsWorldEditorSubsystem.h"
#include "EvsMapImportEditor.h"
#include "EvsWorldEdit.h"
#include "HAL/FileManager.h"
#include "EvsWorldGen.h"
#include "EvsWorldActors.h"
#include "Editor.h"
#include "Engine/World.h"
#include "Misc/Paths.h"
#include "Misc/Parse.h"

DEFINE_LOG_CATEGORY(LogEvsEditor);


FString UEvsWorldEditorSubsystem::GetWorldDirectory(const FString& WorldId)
{
	return FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData") / WorldId);
}

TArray<FString> UEvsWorldEditorSubsystem::ListWorldIds()
{
	TArray<FString> Folders;
	IFileManager::Get().FindFiles(Folders, *(FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData")) / TEXT("*")), false, true);
	TArray<FString> Ids;
	for (const FString& Folder : Folders)
	{
		if (FPaths::FileExists(GetWorldDirectory(Folder) / TEXT("world.json")))
		{
			Ids.Add(Folder);
		}
	}
	Ids.Sort();
	return Ids;
}

FString UEvsWorldEditorSubsystem::SuggestNewWorldId()
{
	for (int32 Number = 2; Number < 10000; ++Number)
	{
		const FString Id = FString::Printf(TEXT("W%d"), Number);
		if (!FPaths::DirectoryExists(GetWorldDirectory(Id)))
		{
			return Id;
		}
	}
	return FString();
}

bool UEvsWorldEditorSubsystem::IsValidNewWorldId(const FString& WorldId, FString& OutError)
{
	if (WorldId.IsEmpty())
	{
		OutError = TEXT("新しい世界ID が空です");
		return false;
	}
	for (const TCHAR Char : WorldId)
	{
		if (!FChar::IsAlnum(Char) || Char > 127)
		{
			OutError = FString::Printf(TEXT("世界ID（%s）は半角の英数字だけにしてください"), *WorldId);
			return false;
		}
	}
	if (WorldId.Equals(TEXT("T1"), ESearchCase::IgnoreCase))
	{
		OutError = TEXT("T1 は正本の世界なので、上書きできません");
		return false;
	}
	if (FPaths::DirectoryExists(GetWorldDirectory(WorldId)))
	{
		OutError = FString::Printf(TEXT("世界ID（%s）はすでにあります。上書きしません。別のIDにしてください"), *WorldId);
		return false;
	}
	return true;
}

bool UEvsWorldEditorSubsystem::ImportMapImageAsNewWorld(const FString& ImagePath, const FString& WorldId, FString& OutSummary, TArray<FString>& OutErrors)
{
	FString IdError;
	if (!IsValidNewWorldId(WorldId, IdError))
	{
		OutErrors.Add(IdError);
		return false;
	}
	FEvsMapImportRequest Request;
	Request.ImagePath = ImagePath;
	Request.OutputDir = GetWorldDirectory(WorldId);
	Request.WorldId = WorldId;
	Request.Name = WorldId;
	const FEvsMapImportResult Result = EvsMapImportEditor::ImportMapImage(Request);
	OutSummary = Result.MakeSummary();
	if (!Result.bOk)
	{
		OutErrors.Append(Result.Errors);
		// 上で「フォルダーが無い」ことを確かめてあるので、ここにあるのは今回の作りかけだけ。
		IFileManager::Get().DeleteDirectory(*Request.OutputDir, false, true);
		return false;
	}
	return OpenWorld(WorldId, OutErrors);
}

bool UEvsWorldEditorSubsystem::OpenWorld(const FString& WorldId, TArray<FString>& OutErrors)
{
	FEvsWorldDoc Loaded;
	if (!EvsWorldDocIO::Load(GetWorldDirectory(WorldId), Loaded, OutErrors))
	{
		return false;
	}
	if (Loaded.World.WorldId != WorldId)
	{
		OutErrors.Add(FString::Printf(TEXT("フォルダー名（%s）と worldId（%s）が一致しません"), *WorldId, *Loaded.World.WorldId));
		return false;
	}
	Doc = MoveTemp(Loaded);
	bOpen = true;
	bDirty = false;
	OnDocChanged.Broadcast();
	return true;
}

bool UEvsWorldEditorSubsystem::SaveWorld(TArray<FString>& OutErrors)
{
	if (!bOpen)
	{
		OutErrors.Add(TEXT("世界を開いていません"));
		return false;
	}
	if (!EvsWorldDocIO::Save(GetWorldDirectory(Doc.World.WorldId), Doc, OutErrors))
	{
		return false;
	}
	bDirty = false;
	OnDocChanged.Broadcast();
	return true;
}

void UEvsWorldEditorSubsystem::CloseWorld()
{
	Doc = FEvsWorldDoc();
	bOpen = false;
	bDirty = false;
	OnDocChanged.Broadcast();
}

void UEvsWorldEditorSubsystem::MarkChanged()
{
	bDirty = true;
	OnDocChanged.Broadcast();
}

bool UEvsWorldEditorSubsystem::AddBuilding(const FString& TownId, EEvsBuildingType Type, const FVector2D& LocalPos, double LocalYawDeg, FString& OutBuildingId, FString& OutError)
{
	if (!bOpen)
	{
		OutError = TEXT("世界を開いていません");
		return false;
	}
	if (!EvsWorldEdit::AddBuilding(Doc, TownId, Type, LocalPos, LocalYawDeg, OutBuildingId, OutError))
	{
		return false;
	}
	MarkChanged();
	return true;
}

bool UEvsWorldEditorSubsystem::AddBuildingAtFreeSpot(const FString& TownId, EEvsBuildingType Type, FString& OutBuildingId, FString& OutError)
{
	if (!bOpen)
	{
		OutError = TEXT("世界を開いていません");
		return false;
	}
	FVector2D Spot;
	if (!EvsWorldGen::FindFreeSpot(Doc, TownId, Type, Spot))
	{
		OutError = TEXT("町の中に空いている場所がありません");
		return false;
	}
	return AddBuilding(TownId, Type, Spot, 0.0, OutBuildingId, OutError);
}

bool UEvsWorldEditorSubsystem::MoveBuilding(const FString& BuildingId, const FVector2D& NewLocalPos, double NewLocalYawDeg, FString& OutError)
{
	if (!bOpen)
	{
		OutError = TEXT("世界を開いていません");
		return false;
	}
	// 写しの上で動かし、街路・自動で並べた建物にかからないことを確かめてから書き戻す（探索で、重なっても動いていたのを見つけた）。
	FEvsWorldDoc Moved = Doc;
	if (!EvsWorldEdit::MoveBuilding(Moved, BuildingId, NewLocalPos, NewLocalYawDeg, OutError) ||
		!EvsWorldGen::CheckManualBuilding(Moved, BuildingId, OutError))
	{
		return false;
	}
	Doc = MoveTemp(Moved);
	MarkChanged();
	return true;
}

bool UEvsWorldEditorSubsystem::RemoveBuilding(const FString& BuildingId, FString& OutError)
{
	if (!bOpen)
	{
		OutError = TEXT("世界を開いていません");
		return false;
	}
	if (!EvsWorldEdit::RemoveBuilding(Doc, BuildingId, OutError))
	{
		return false;
	}
	MarkChanged();
	return true;
}

bool UEvsWorldEditorSubsystem::MoveTown(const FString& TownId, const FVector2D& NewCenter, FString& OutError)
{
	if (!bOpen)
	{
		OutError = TEXT("世界を開いていません");
		return false;
	}
	if (!EvsWorldEdit::MoveTown(Doc, TownId, NewCenter, OutError))
	{
		return false;
	}
	MarkChanged();
	return true;
}

int32 UEvsWorldEditorSubsystem::ClearGenerated()
{
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	return EvsWorldApplier::ClearGeneratedActors(World);
}

FEvsApplyResult UEvsWorldEditorSubsystem::ApplyToLevel(bool bWriteLandscape)
{
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	if (!bOpen)
	{
		LastApply = FEvsApplyResult();
		LastApply.Error = TEXT("世界を開いていません");
		return LastApply;
	}
	LastApply = EvsWorldApplier::Apply(World, Doc, bWriteLandscape);
	return LastApply;
}

// ---------------- UEvsWorldCommandlet ----------------

int32 UEvsWorldCommandlet::Main(const FString& Params)
{
	FString WorldId;
	FString Op = TEXT("check");
	FParse::Value(*Params, TEXT("world="), WorldId);
	FParse::Value(*Params, TEXT("op="), Op);
	if (WorldId.IsEmpty())
	{
		UE_LOG(LogEvsEditor, Error, TEXT("-world=<世界ID> を指定してください"));
		return 2;
	}
	if (Op != TEXT("check"))
	{
		UE_LOG(LogEvsEditor, Error, TEXT("操作「%s」はまだ実装されていません（いま使えるのは check だけ）"), *Op);
		return 2;
	}
	FEvsWorldDoc Doc;
	TArray<FString> Errors;
	const FString Directory = UEvsWorldEditorSubsystem::GetWorldDirectory(WorldId);
	if (!FPaths::DirectoryExists(Directory))
	{
		UE_LOG(LogEvsEditor, Error, TEXT("世界のフォルダーがありません: %s"), *Directory);
		return 2;
	}
	bool bOk = EvsWorldDocIO::Load(Directory, Doc, Errors);
	if (bOk)
	{
		for (const FEvsTownDef& Town : Doc.Towns)
		{
			bOk &= EvsWorldEdit::CheckTownBuildings(Town, Errors);
		}
	}
	for (const FString& Error : Errors)
	{
		UE_LOG(LogEvsEditor, Error, TEXT("%s"), *Error);
	}
	if (bOk)
	{
		int32 Buildings = 0;
		for (const FEvsTownDef& Town : Doc.Towns)
		{
			Buildings += Town.Buildings.Num();
		}
		UE_LOG(LogEvsEditor, Display, TEXT("世界 %s：町 %d、建物 %d、街道 %d、川 %d、山地 %d。制約の検査に合格（自動整合の検査は未実装）"),
			*WorldId, Doc.Towns.Num(), Buildings, Doc.Roads.Connections.Num(), Doc.Sketch.Rivers.Num(), Doc.Sketch.Mountains.Num());
	}
	return bOk ? 0 : 1;
}
