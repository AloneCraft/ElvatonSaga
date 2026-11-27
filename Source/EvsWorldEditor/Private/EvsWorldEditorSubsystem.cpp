#include "EvsWorldEditorSubsystem.h"
#include "EvsWorldEdit.h"
#include "EvsWorldActors.h"
#include "Editor.h"
#include "Engine/World.h"
#include "Misc/Paths.h"
#include "Misc/Parse.h"

DEFINE_LOG_CATEGORY(LogEvsEditor);

namespace
{
	FLinearColor BuildingColor(EEvsBuildingType Type)
	{
		switch (Type)
		{
		case EEvsBuildingType::Shop: return FLinearColor(0.85f, 0.75f, 0.15f);
		case EEvsBuildingType::Inn: return FLinearColor(0.90f, 0.45f, 0.10f);
		case EEvsBuildingType::Temple: return FLinearColor(0.90f, 0.90f, 0.90f);
		case EEvsBuildingType::Hall: return FLinearColor(0.50f, 0.25f, 0.70f);
		case EEvsBuildingType::House:
		default: return FLinearColor(0.70f, 0.55f, 0.38f);
		}
	}
}

FString UEvsWorldEditorSubsystem::GetWorldDirectory(const FString& WorldId)
{
	return FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData") / WorldId);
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
	ClearPreviewActors();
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
	if (!EvsWorldEdit::FindFreeSpot(Doc, TownId, Type, Spot))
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
	if (!EvsWorldEdit::MoveBuilding(Doc, BuildingId, NewLocalPos, NewLocalYawDeg, OutError))
	{
		return false;
	}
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

void UEvsWorldEditorSubsystem::ClearPreviewActors()
{
	for (const TWeakObjectPtr<AEvsGeneratedActor>& Actor : PreviewActors)
	{
		if (Actor.IsValid())
		{
			Actor->Destroy();
		}
	}
	PreviewActors.Reset();
}

int32 UEvsWorldEditorSubsystem::SyncPreviewActors()
{
	ClearPreviewActors();
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	if (!World || !bOpen)
	{
		return 0;
	}
	// 【暫定】高さは基本地形（G1）だけから求める。町のならしや建物の段はまだ無い。
	const FEvsTerrainSampler Sampler(Doc.MakeTerrainSettings(), Doc.Sketch.Mountains);
	for (const FEvsTownDef& Town : Doc.Towns)
	{
		for (const FEvsBuildingDef& Building : Town.Buildings)
		{
			const bool bFixed = Building.Placement == EEvsPlacement::WorldFixed;
			const FVector2D Pos = bFixed ? Building.WorldPos : EvsWorldDocOps::TownToWorld(Town, Building.LocalPos);
			const double Yaw = bFixed ? Building.WorldYawDeg : Town.YawDeg + Building.LocalYawDeg;
			const FVector Location(Pos.X * 100.0, Pos.Y * 100.0, Sampler.BaseHeight(Pos.X, Pos.Y) * 100.0);
			FActorSpawnParameters SpawnParams;
			SpawnParams.ObjectFlags |= RF_Transient;	// レベルへ保存しない
			AEvsGeneratedActor* Actor = World->SpawnActor<AEvsGeneratedActor>(Location, FRotator(0.0, Yaw, 0.0), SpawnParams);
			if (!Actor)
			{
				continue;
			}
			Actor->SemanticId = Building.Id;
			Actor->Kind = TEXT("Building");
			Actor->SetActorLabel(FString::Printf(TEXT("EVS_Building_%s"), *Building.Id));
			// アクターの X が正面の向き。底面は「奥行 × 幅」になる。
			const FVector Size = EvsWorldDocOps::BuildingSizeM(Building.Type);
			Actor->BuildBuilding(FVector(Size.Y, Size.X, Size.Z), FEvsBuildingShape(), BuildingColor(Building.Type));
			PreviewActors.Add(Actor);
		}
	}
	return PreviewActors.Num();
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
