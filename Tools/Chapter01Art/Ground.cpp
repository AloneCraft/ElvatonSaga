#include "CoreMinimal.h"
#include "Landscape.h"
#include "LandscapeUtils.h"
#include "LandscapeLayerInfoObject.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"

// 地表の塗装を保ったまま、更新した材質から草と小石の配置データを焼き直す。
extern "C" __declspec(dllexport) int BakeShingleGrass(const TCHAR* ActorPath, int32* Pending)
{
    if (!Pending || !IsInGameThread() || !FParse::Param(FCommandLine::Get(), TEXT("EvsBakeShingleGrass")) ||
        !FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()).Contains(TEXT("/Work/Scratch/PaintLab/"))) return -1;
    ALandscapeProxy* Landscape = FindObject<ALandscapeProxy>(nullptr, ActorPath);
    if (!Landscape || !Landscape->GetWorld() || Landscape->GetWorld()->WorldType != EWorldType::Editor) return -2;
    const int32 Before = Landscape->GetOutdatedGrassMapCount();
    Landscape->BuildGrassMaps();
    *Pending = Landscape->GetOutdatedGrassMapCount();
    return Before;
}

// UE標準の地形レイヤー作成を検証コピーの専用工程から呼ぶ。
extern "C" __declspec(dllexport) int RegisterGround(const TCHAR* ActorPath, const TCHAR* Name)
{
    if (!IsInGameThread() || !FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()).Contains(TEXT("/Work/Scratch/PaintLab/"))) return -1;
    const FString Key(Name);
    if (Key != TEXT("Riverbed") && Key != TEXT("ForestFloor") && Key != TEXT("RiverMoisture") && Key != TEXT("Meadow") && Key != TEXT("Trail") && Key != TEXT("BankGrowth")) return -2;
    ALandscape* Land = FindObject<ALandscape>(nullptr, ActorPath);
    if (!Land) return -3;
    const FName LayerName(Name);
    const FString Folder(TEXT("/Game/Evs/Art/Ground"));
    const FString Asset = TEXT("LI_") + Key;
    const FString Package = Folder / Asset;
    ULandscapeLayerInfoObject* Info = FindObject<ULandscapeLayerInfoObject>(nullptr, *(Package + TEXT(".") + Asset));
    if (!Info && FPackageName::DoesPackageExist(Package)) return -4;
    if (!Info) Info = UE::Landscape::CreateTargetLayerInfo(LayerName, Folder, Asset);
    if (!Info || Info->GetLayerName() != LayerName) return -5;
    if (Land->HasTargetLayer(LayerName)) return Land->HasTargetLayer(Info) ? 0 : -6;
    Land->Modify();
    Land->AddTargetLayer(LayerName, FLandscapeTargetLayerSettings(Info));
    return Land->HasTargetLayer(Info) ? 1 : -7;
}
#include "LandscapeEdit.h"
#include "LandscapeInfo.h"
#include "LandscapeEditLayer.h"

// UEの標準インポートと同じアクセサを使い、指定矩形だけを読み書きする。
extern "C" __declspec(dllexport) int GroundRegion(const TCHAR* ActorPath, const TCHAR* Name,
    int EditIndex, int X, int Y, int Width, int Height, uint8* Data, int Count, int Write)
{
    if (!IsInGameThread() || !FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()).Contains(TEXT("/Work/Scratch/PaintLab/"))) return -1;
    if (!Data || Width <= 0 || Height <= 0 || int64(Width)*Height != Count) return -2;
    ALandscape* Land = FindObject<ALandscape>(nullptr, ActorPath);
    if (!Land || !Land->GetLandscapeInfo()) return -3;
    auto* Layer = Land->GetEditLayer(EditIndex);
    if (!Layer) return -4;
    ULandscapeInfo* Info = Land->GetLandscapeInfo();
    const FString Key(Name);
    if (Key != TEXT("Riverbed") && Key != TEXT("ForestFloor") && Key != TEXT("RiverMoisture") && Key != TEXT("Meadow") && Key != TEXT("Trail") && Key != TEXT("BankGrowth")) return -5;
    const auto* Entry = Land->GetTargetLayers().Find(FName(Name));
    if (!Entry || !Entry->LayerInfoObj || Entry->LayerInfoObj->GetLayerName() != FName(Name)) return -6;
    int32 X1, Y1, X2, Y2;
    if (!Info->GetLandscapeExtent(X1, Y1, X2, Y2) || X<X1 || Y<Y1 ||
        int64(X)+Width-1>X2 || int64(Y)+Height-1>Y2) return -7;
    TAlphamapAccessor<false> Access(Info, Entry->LayerInfoObj.Get());
    Access.SetEditLayer(Layer->GetGuid());
    if (Write)
    {
        Access.SetData(X, Y, X+Width-1, Y+Height-1, Data, ELandscapeLayerPaintingRestriction::None);
        Access.Flush();
    }
    else
    {
        FMemory::Memzero(Data, Count);
        Access.GetDataFast(X, Y, X+Width-1, Y+Height-1, Data);
    }
    return 0;
}

namespace
{
TMap<int32, TWeakObjectPtr<AActor>> BrushPreviews;

bool CanPreviewBrush()
{
    return IsInGameThread() && FParse::Param(FCommandLine::Get(), TEXT("EvsBrushPreview")) &&
        FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()).Contains(TEXT("/Work/Scratch/PaintLab/"));
}
}

// 通常の配置コマンドを通さず、一時表示だけを追加して塗装のUndo履歴を保つ。
extern "C" __declspec(dllexport) int AddGroundPreview(
    const TCHAR* ActorPath, const TCHAR* MeshPath, const double* Values, int32 Count)
{
    if (!CanPreviewBrush() || !Values || Count < 1 || Count > 65536) return -1;
    ALandscape* Land = FindObject<ALandscape>(nullptr, ActorPath);
    UStaticMesh* Mesh = FindObject<UStaticMesh>(nullptr, MeshPath);
    UWorld* World = Land ? Land->GetWorld() : nullptr;
    if (!World || World->WorldType != EWorldType::Editor || !Mesh) return -2;

    FActorSpawnParameters Params;
    Params.ObjectFlags = RF_Transient;
    Params.bTemporaryEditorActor = true;
    Params.bHideFromSceneOutliner = true;
    AActor* Actor = World->SpawnActor<AActor>(FVector::ZeroVector, FRotator::ZeroRotator, Params);
    if (!Actor) return -3;
    auto* Instances = NewObject<UHierarchicalInstancedStaticMeshComponent>(Actor, NAME_None, RF_Transient);
    Actor->AddInstanceComponent(Instances);
    Actor->SetRootComponent(Instances);
    Actor->SetActorEnableCollision(false);
    Instances->SetStaticMesh(Mesh);
    Instances->SetCollisionProfileName(TEXT("NoCollision"));
    Instances->SetCanEverAffectNavigation(false);
    Instances->RegisterComponent();

    TArray<FTransform> Transforms;
    Transforms.Reserve(Count);
    for (int32 Index = 0; Index < Count; ++Index)
    {
        const double* T = Values + Index * 10;
        Transforms.Emplace(FQuat(T[3], T[4], T[5], T[6]), FVector(T[0], T[1], T[2]), FVector(T[7], T[8], T[9]));
    }
    Instances->AddInstances(Transforms, false, true, false);
    const int32 Id = Actor->GetUniqueID();
    BrushPreviews.Add(Id, Actor);
    return Id;
}

extern "C" __declspec(dllexport) int RemoveGroundPreview(int32 Id)
{
    if (!CanPreviewBrush()) return -1;
    TWeakObjectPtr<AActor> Preview;
    if (!BrushPreviews.RemoveAndCopyValue(Id, Preview)) return -2;
    AActor* Actor = Preview.Get();
    if (!Actor || Actor->GetWorld()->DestroyActor(Actor, false, false)) return 0;
    BrushPreviews.Add(Id, Preview);
    return -3;
}
