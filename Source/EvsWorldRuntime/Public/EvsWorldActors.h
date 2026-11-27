#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Info.h"
#include "EvsTerrain.h"
#include "EvsWorldActors.generated.h"

class UDynamicMeshComponent;
class UMaterialInstanceDynamic;
namespace UE::Geometry { class FDynamicMesh3; }

// 仮素材の色つきマテリアルと、箱などの形を作る共通の道具。
// 色つきの仮の見た目は、すべてここを通す（同じ処理をあちこちに書かない）。
namespace EvsVisual
{
	// エンジンの基本マテリアルに色を付けたものを作る。画面なしの実行では null を返すことがある。
	EVSWORLDRUNTIME_API UMaterialInstanceDynamic* MakeColorMaterial(UObject* Outer, const FLinearColor& Color);

	// 軸に沿った箱を足す。単位は cm。
	EVSWORLDRUNTIME_API void AppendBox(UE::Geometry::FDynamicMesh3& Mesh, const FVector3d& Min, const FVector3d& Max);

	// 動的メッシュへ形を入れ、衝突を「形そのまま」で有効にする。
	EVSWORLDRUNTIME_API void CommitMesh(UDynamicMeshComponent* Component, UE::Geometry::FDynamicMesh3&& Mesh, const FLinearColor& Color);
}

// レベルに1つ置く世界情報。どの世界か、地形の設定は何かを持つ。
UCLASS()
class EVSWORLDRUNTIME_API AEvsWorldInfo : public AInfo
{
	GENERATED_BODY()

public:
	AEvsWorldInfo();

	UPROPERTY(VisibleAnywhere, Category = "Evs") FString WorldId;
	UPROPERTY() FEvsTerrainSettings TerrainSettings;
	UPROPERTY() TArray<FEvsMountainDef> Mountains;

	// 地形の設定を入れ、地面の高さのサブシステムへ登録する。
	void SetTerrain(const FEvsTerrainSettings& InSettings, const TArray<FEvsMountainDef>& InMountains);

	virtual void PostRegisterAllComponents() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void RegisterWithGroundSubsystem();
};

// 【暫定】計算した地形を動的メッシュで表示する。
// 正式には Landscape の編集レイヤーへ書く（仕様書/実装仕様/M1_レベルエディター/06_UEへの反映.md）。
// 置き換える条件：先行検証 V2（Landscape への書き込み）が成立し、レベルエディターの反映処理を作るとき。
UCLASS()
class EVSWORLDRUNTIME_API AEvsTerrainActor : public AActor
{
	GENERATED_BODY()

public:
	AEvsTerrainActor();

	// 中心 (CenterXM, CenterYM)、一辺 SizeM の正方形を、CellM 間隔の格子で作る。
	void Build(const FEvsTerrainSampler& Sampler, double CenterXM, double CenterYM, double SizeM, double CellM);

	UPROPERTY(VisibleAnywhere, Category = "Evs") TObjectPtr<UDynamicMeshComponent> MeshComponent;
};

// 意味データから作られる生成物の共通アクター。元になった ID を必ず持つ。
// 名前を参照の根拠にしない（検索は SemanticId で行う）。
UCLASS()
class EVSWORLDRUNTIME_API AEvsGeneratedActor : public AActor
{
	GENERATED_BODY()

public:
	AEvsGeneratedActor();

	UPROPERTY(VisibleAnywhere, Category = "Evs") FString SemanticId;
	UPROPERTY(VisibleAnywhere, Category = "Evs") FName Kind;
	UPROPERTY(VisibleAnywhere, Category = "Evs") FString InputHash;

	// 【暫定】扉も屋内もない、中の詰まった箱を作る。底面の中心がアクターの位置。
	// 正式には、扉の開口と1部屋の屋内を持つ箱（03_生成規則.md G5）。
	void BuildSolidBox(const FVector& SizeM, const FLinearColor& Color);

	UPROPERTY(VisibleAnywhere, Category = "Evs") TObjectPtr<UDynamicMeshComponent> MeshComponent;
};
