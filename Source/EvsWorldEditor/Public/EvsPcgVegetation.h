#pragma once

#include "CoreMinimal.h"
#include "PCGSettings.h"
#include "PCGElement.h"
#include "EvsVegetation.h"
#include "EvsWorldActors.h"
#include "EvsPcgVegetation.generated.h"

// 植生と小物を、エンジンの PCG（手続き生成の機能）で置く（利用者の決定 2026-12-08「全部 PCG に任せる」）。
// 1 タイル（256m）ごとに PCG の組み立て（グラフ）を動かす。種類ごとに次の流れ：
//   点を格子に並べる（Create Points Grid。間隔は種類ごと）→ ずらす・回す・大きさを変える（Transform Points。PCG の乱数）
//   → 世界の決まりで外す（この自作の部品。町・保護範囲・建物・街道・川・海・高さ・勾配で外し、森の濃さの割合で残し、地面の高さに置く）。
// 結果は FEvsVegInstance の並びとして読み取り、レベルエディターの植生のタイル（生成物）へ写す。ゲームの側には PCG を持ち込まない。
// タイルの種は「世界の種とタイルの番号」から決めるので、同じ入力からは同じ結果になり、タイルだけを作り直しても周りと食い違わない。

// 世界の決まりで外す部品の設定。決まり（Rules）は C++ から渡す（保存しない。結果を使い回さないよう、この部品は覚えておかない）。
UCLASS(MinimalAPI, BlueprintType, ClassGroup = (Procedural))
class UEvsPcgVegFilterSettings : public UPCGSettings
{
	GENERATED_BODY()
public:
#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return TEXT("EvsVegetationFilter"); }
	virtual FText GetDefaultNodeTitle() const override { return INVTEXT("Evs Vegetation Filter"); }
	virtual EPCGSettingsType GetType() const override { return EPCGSettingsType::Filter; }
#endif
	virtual bool UseSeed() const override { return true; }

	UPROPERTY() uint8 Kind = 0;
	UPROPERTY() FVector2D TileMinM = FVector2D::ZeroVector;	// この範囲（[Min, Max)）の点だけを残す（隣のタイルと重ならない）
	UPROPERTY() FVector2D TileMaxM = FVector2D::ZeroVector;
	TSharedPtr<const EvsVegetation::FRules> Rules;

protected:
	virtual TArray<FPCGPinProperties> InputPinProperties() const override { return Super::DefaultPointInputPinProperties(); }
	virtual TArray<FPCGPinProperties> OutputPinProperties() const override { return Super::DefaultPointOutputPinProperties(); }
	virtual FPCGElementPtr CreateElement() const override;
};

class FEvsPcgVegFilterElement : public IPCGElement
{
public:
	virtual bool IsCacheable(const UPCGSettings* InSettings) const override { return false; }
protected:
	virtual bool ExecuteInternal(FPCGContext* Context) const override;
	virtual EPCGElementExecutionLoopMode ExecutionLoopMode(const UPCGSettings* Settings) const override { return EPCGElementExecutionLoopMode::SinglePrimaryPin; }
	virtual bool SupportsBasePointDataInputs(FPCGContext* InContext) const override { return true; }
};

namespace EvsPcgVegetation
{
	// 1 タイルの植生と小物を PCG で作る。World はエディターのワールド（PCG の仕組みが動く所）。Rules は世界の決まり。
	// 並びは種類、位置（X、Y）の順にそろえて返す。PCG が動かない・終わらないときは false と理由。
	bool GenerateTile(UWorld* World, const TSharedRef<const EvsVegetation::FRules>& Rules, int64 WorldSeed, FIntPoint Tile,
		TArray<FEvsVegInstance>& Out, FString& OutError);

	// 世界全体（すべてのタイル）。空のタイルは持たない。
	bool GenerateWorld(UWorld* World, const TSharedRef<const EvsVegetation::FRules>& Rules, int64 WorldSeed, FEvsVegetation& Out, FString& OutError);

	// タイルの種（世界の種とタイルの番号から）。
	int32 TileSeed(int64 WorldSeed, FIntPoint Tile);

	// 見た目の層：種類ごとに MAE Beech Forest の素材（利用者の決定 2026-12-08「使う」）を、位置から決まる数で選んで並べる。
	// 素材が無い（入れていない環境）ときは、エンジンの基本形（木＝円錐、それ以外＝球）に色を付けて代える。
	// HeightM は地面の高さ（m）。木・岩・倒木は当たりあり、低木・下草は当たりなし。
	TArray<AEvsGeneratedActor::FVegLayer> MakeLayers(const TArray<FEvsVegInstance>& Instances, TFunctionRef<double(const FVector2D&)> HeightM);
	// 素材の組が入っているか（試験と記録のため）。
	bool HasAssetPack();
	// レベルから PCG の部品（APCGWorldActor）を消し、消した数を返す。GenerateTile が最後に呼ぶ（DEC-288：PCG はエディターでだけ使う）。
	int32 RemovePcgWorldActors(UWorld* World);
}
