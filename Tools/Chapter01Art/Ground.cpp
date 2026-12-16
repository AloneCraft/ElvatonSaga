#include "CoreMinimal.h"
#include "Landscape.h"
#include "LandscapeUtils.h"
#include "LandscapeLayerInfoObject.h"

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
