#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Info.h"
#include "EvsTerrain.h"
#include "EvsMapImport.h"
#include "EvsWorldActors.generated.h"

class UDynamicMeshComponent;
class UMaterialInstanceDynamic;
namespace UE::Geometry { class FDynamicMesh3; }

// 仮素材の色つきマテリアルと、箱などの形を作る共通の道具。
// 色つきの仮の見た目は、すべてここを通す（同じ処理をあちこちに書かない）。
class USkeletalMesh;
class UAnimSequence;

namespace EvsVisual
{
	// エンジンの基本マテリアルに色を付けたものを作る。画面なしの実行では null を返すことがある。
	EVSWORLDRUNTIME_API UMaterialInstanceDynamic* MakeColorMaterial(UObject* Outer, const FLinearColor& Color);

	// 軸に沿った箱を足す。単位は cm。
	EVSWORLDRUNTIME_API void AppendBox(UE::Geometry::FDynamicMesh3& Mesh, const FVector3d& Min, const FVector3d& Max);

	// 動的メッシュへ形を入れ、衝突を「形そのまま」で有効にする。
	EVSWORLDRUNTIME_API void CommitMesh(UDynamicMeshComponent* Component, UE::Geometry::FDynamicMesh3&& Mesh, const FLinearColor& Color);

	// 人物の仮のモデル（DEC-131）：エンジンの三人称の雛形のマネキン（Content/Characters/Mannequins。Tools/setup_mannequin.bat で写す）。
	// 【暫定】正式な人物のモデルが決まるまで使う（仕様書 16.02）。読めなければ null を返し、呼ぶ側は円柱に戻す（成功を装わない）。
	// 足元が原点で、正面はモデルの +Y。キャラクターの向き（+X）に合わせるには -90 度回す。
	EVSWORLDRUNTIME_API USkeletalMesh* LoadMannequin(bool bQuinn);
	// 歩く・走る・止まるをまとめた雛形のアニメーション（ACharacter 向け）。
	EVSWORLDRUNTIME_API UClass* LoadMannequinAnimClass();
	// 1 本のアニメーション。Name は "Idle"・"Walk"・"Jog"。
	EVSWORLDRUNTIME_API UAnimSequence* LoadMannequinAnim(const TCHAR* Name);
}

// レベルに1つ置く世界情報。どの世界か、地形の設定は何かを持つ。
UCLASS()
class EVSWORLDRUNTIME_API AEvsWorldInfo : public AInfo
{
	GENERATED_BODY()

public:
	AEvsWorldInfo();

	UPROPERTY(VisibleAnywhere, Category = "Evs") FString WorldId;
	// 反映済みの計画ハッシュ（06「反映の順序」6）。開いたときに文書の計画と比べ、違えば「生成物が古い」と出す。
	UPROPERTY(VisibleAnywhere, Category = "Evs") FString AppliedPlanHash;
	UPROPERTY() FEvsTerrainSettings TerrainSettings;
	UPROPERTY() TArray<FEvsMountainDef> Mountains;

	// 地形の分類（地図画像の取り込みの結果）。レベルに保存するので、配布物でも使える。
	// MaskClasses が空なら分類は使わず、今までどおり Mountains の楕円で地形を作る。
	// 画素は 1 つ 1 バイトの分類（EEvsTerrainClass）。行 0 が北。MaskWorldSizeM は世界の一辺［m］。
	UPROPERTY() TArray<uint8> MaskClasses;
	UPROPERTY() int32 MaskWidth = 0;
	UPROPERTY() int32 MaskHeight = 0;
	UPROPERTY() double MaskWorldSizeM = 0.0;
	UPROPERTY() FEvsMaskTerrainSettings MaskSettings;

	// 地形の設定を入れ、地面の高さのサブシステムへ登録する。
	void SetTerrain(const FEvsTerrainSettings& InSettings, const TArray<FEvsMountainDef>& InMountains);

	// 地形の分類を入れて登録し直す。分類が空（幅・高さが 0 か、画素の数が合わない）なら分類を消す。
	void SetTerrainMask(const FEvsTerrainMask& InMask, double InWorldSizeM, const FEvsMaskTerrainSettings& InSettings);

	// 分類の画素の数が幅 × 高さと合い、世界の広さが正のとき true。
	bool HasTerrainMask() const;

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

// 建物の仮の箱の寸法（03_生成規則.md の定数表「建物」）。単位は m。
struct FEvsBuildingShape
{
	double WallThicknessM = 0.3;
	double FloorHeightM = 0.15;
	double DoorWidthM = 1.6;
	double DoorHeightM = 2.4;

	// 入口の基準点（G5）：扉の中心から外へ・中へ 1.5m。ローカル座標（m）、高さは床。
	static constexpr double EntranceOffsetM = 1.5;
	static FVector2D DoorCenterLocalM(const FVector& SizeM) { return FVector2D(SizeM.X * 0.5, 0.0); }
	static FVector2D EntranceOutsideLocalM(const FVector& SizeM) { return FVector2D(SizeM.X * 0.5 + EntranceOffsetM, 0.0); }
	static FVector2D EntranceInsideLocalM(const FVector& SizeM) { return FVector2D(SizeM.X * 0.5 - EntranceOffsetM, 0.0); }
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

	// 中の詰まった箱を作る（地面の板など）。底面の中心がアクターの位置。SizeM は (X, Y, 高さ)。
	void BuildSolidBox(const FVector& SizeM, const FLinearColor& Color);

	// 建物の仮の箱（03_生成規則.md G5）：壁4面、床、平らな屋根、正面の中央に扉の開口。屋内は1部屋。
	// 底面の中心がアクターの位置。SizeM は (奥行, 幅, 高さ)。正面（扉の面）はローカルの +X 側。
	void BuildBuilding(const FVector& SizeM, const FEvsBuildingShape& Shape, const FLinearColor& Color);

	// 植生のタイル（06_UEへの反映.md「植生」）。木と低木を、それぞれ階層つきのインスタンスの部品で並べる。位置は世界座標［cm］。
	// 【暫定】見た目はエンジンの基本形（木＝円錐、低木＝球）を色付けしたもの。購入素材（Fab、DEC-120）が入ったら差し替える。
	// 木は衝突あり、低木は衝突なし。
	void BuildVegetation(const TArray<FTransform>& Trees, const TArray<FTransform>& Shrubs);

	UPROPERTY(VisibleAnywhere, Category = "Evs") TObjectPtr<UDynamicMeshComponent> MeshComponent;
};
