#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Info.h"
#include "EvsTerrain.h"
#include "EvsMapImport.h"
#include "EvsWorldDoc.h"
class UStaticMesh;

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

	// 動的メッシュへ形を入れ、衝突を「形そのまま」で有効にする。マテリアルの番号 1 の三角形があれば、そこは SecondColor で塗る（建物の屋根など）。
	EVSWORLDRUNTIME_API void CommitMesh(UDynamicMeshComponent* Component, UE::Geometry::FDynamicMesh3&& Mesh, const FLinearColor& Color, const FLinearColor* SecondColor = nullptr);
	// 水面：半透明（/Game/Evs/Materials/M_EvsWater）で、当たりを持たない（06「形の作り方」の川の水面。DEC-163）。
	EVSWORLDRUNTIME_API void CommitWater(UDynamicMeshComponent* Component, UE::Geometry::FDynamicMesh3&& Mesh, const FLinearColor& Color, float Opacity = 0.55f);
	// 水面と同じ半透明のマテリアル（M_EvsWater）に色と濃さを付けたもの（地底湖・霧の壁。DEC-327）。無ければ不透明の単色を返し、記録に出す。
	EVSWORLDRUNTIME_API UMaterialInstanceDynamic* MakeWaterMaterial(UObject* Outer, const FLinearColor& Color, float Opacity);

	// 人物の仮のモデル（DEC-132）：エンジンの三人称の雛形のマネキン（Content/Characters/Mannequins。Tools/setup_mannequin.bat で写す）。
	// 【暫定】正式な人物のモデルが決まるまで使う（仕様書 16.02）。読めなければ null を返し、呼ぶ側は円柱に戻す（成功を装わない）。
	// 足元が原点で、正面はモデルの +Y。キャラクターの向き（+X）に合わせるには -90 度回す。
	EVSWORLDRUNTIME_API USkeletalMesh* LoadMannequin(bool bQuinn);
	// 1 本のアニメーション。Name は "Idle"・"Walk"・"Jog"、体当たりの攻撃の "Attack1"・"Attack2"・"Attack3"・"AttackCharged"（DEC-201）、よける "Dodge"（DEC-213）、倒れる "Death"（DEC-345）。
	EVSWORLDRUNTIME_API UAnimSequence* LoadMannequinAnim(const TCHAR* Name);
	// 水平の速さ（cm/秒）から、流す 1 本のアニメーションの名前を選ぶ（DEC-192）："Idle"・"Walk"・"Jog"。
	// 止まっている（IdleBelowCm 未満）→ Idle、構えの速さくらいまで（JogFromCm 未満）→ Walk、それより速い → Jog。
	inline constexpr float IdleBelowCm = 20.f;
	inline constexpr float JogFromCm = 450.f;
	EVSWORLDRUNTIME_API const TCHAR* PickLocomotionAnim(float SpeedCmPerSec);
}

// 城の寸法 EvsCastle は、試験からも使えるよう EvsWorldDoc.h にある。

// 町の目印（反映のときに世界情報へ書く。ゲームは WorldData を読まずに、町の位置を知る。DEC-143）。
USTRUCT()
struct EVSWORLDRUNTIME_API FEvsTownAnchor
{
	GENERATED_BODY()

	UPROPERTY() FString TownId;
	UPROPERTY() FString Name;
	UPROPERTY() FVector2D PlazaM = FVector2D::ZeroVector;	// 広場の中心（世界座標 m）
	UPROPERTY() double HeightM = 0.0;					// 広場の中心の最終の地面の高さ
	UPROPERTY() double RadiusM = 0.0;
	UPROPERTY() int32 Group = 0;						// 街道でつながった組の番号（同じ番号どうしは行き来できる）
	UPROPERTY() TArray<FVector2D> InnDoorsM;			// 宿の扉の外（扉の中心から外へ 1.5m）
	UPROPERTY() TArray<FVector2D> ShopDoorsM;			// 店の扉の外（町のファイルの建物の並び順。DEC-483）
	UPROPERTY() TArray<FVector2D> HallDoorsM;			// 館の扉の外（同じ。DEC-483）
	UPROPERTY() TArray<FVector2D> CastleStairFootsM;	// 城の階段の下（城の底面の正面の縁から外へ 1.5m。世界座標 m）。城門の門番が立つ所の目安。城が無い町は空
	UPROPERTY() TArray<FVector2D> CastleGatesM;		// 城門の中心（階段の上。地面より EvsCastle::StepRiseM × StairSteps 高い。世界座標 m）
	UPROPERTY() TArray<FVector2D> CastleRampFootsM;		// 城の脇の坂の下（底面の正面の縁の上。坂の中心線。地面の高さ。世界座標 m）。城が無い町は空
	UPROPERTY() TArray<FVector2D> CastleCargoGatesM;	// 荷入れ口の前（坂を上りきった踊り場の、荷入れ口の外。地面より EvsCastle::PodiumM 高い。世界座標 m）
};

// 物語の途中で水が戻る川（DEC-321）。反映のときに世界情報へ書く。ゲームは WorldData を読まずに、この中心線と半幅で「戻った水」の範囲を決める。
USTRUCT()
struct EVSWORLDRUNTIME_API FEvsStoryRiver
{
	GENERATED_BODY()

	UPROPERTY() FString RiverId;
	UPROPERTY() TArray<FVector2D> PointsM;	// 川の中心線（世界座標 m。上流から下流）
	UPROPERTY() double HalfWidthM = 0.0;	// 川幅の半分
};

// 物語の途中で真ん中を外せる橋と、水が戻る川にかかる橋（DEC-321）。橋の上は、水が戻っても通れる（外した真ん中を除く）。
USTRUCT()
struct EVSWORLDRUNTIME_API FEvsStoryBridge
{
	GENERATED_BODY()

	UPROPERTY() FString BridgeId;
	UPROPERTY() FString RiverId;
	UPROPERTY() FVector2D StartM = FVector2D::ZeroVector;	// 橋台を含む両端（世界座標 m）
	UPROPERTY() FVector2D EndM = FVector2D::ZeroVector;
	UPROPERTY() double WidthM = 0.0;
	UPROPERTY() FVector2D SpanStartM = FVector2D::ZeroVector;	// 外せる真ん中の両端の点（世界座標 m）。SpanM が 0 なら使わない
	UPROPERTY() FVector2D SpanEndM = FVector2D::ZeroVector;
	UPROPERTY() double SpanM = 0.0;	// 外せる真ん中の長さ。0 なら外せない
};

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
	// 反映したときの文書の revision（04「版と競合」。実行中だけの値で、エディターを開き直すと 0 から数え直す。DEC-166）。
	UPROPERTY(VisibleAnywhere, Category = "Evs") int32 AppliedRevision = 0;
	UPROPERTY() FEvsTerrainSettings TerrainSettings;
	UPROPERTY() TArray<FEvsMountainDef> Mountains;
	// 町の目印と、ゲームを始める町（街道でつながった組のうち町の数が最も多い組の、半径が最も大きい町。DEC-143）。
	UPROPERTY(VisibleAnywhere, Category = "Evs") TArray<FEvsTownAnchor> Towns;
	UPROPERTY(VisibleAnywhere, Category = "Evs") FString StartTownId;
	// 仮の場面（出発点・仮の店・宿・村人・宝箱・敵）を置く開けた所の中心。文書の保護範囲「仮の場面」の中心（DEC-143）。
	UPROPERTY(VisibleAnywhere, Category = "Evs") bool bHasScenarioField = false;
	UPROPERTY(VisibleAnywhere, Category = "Evs") FVector2D ScenarioFieldM = FVector2D::ZeroVector;
		// 文書の敵の群れ（enemies.json）。反映のたびに、文書のとおりに書き直す。ゲームは、これと仮の場面の群れを両方出す（DEC-287）。
	// 位置は世界座標（m）。ゲームは WorldData を読まないので、レベルに持たせる（町の目印と同じ流儀）。
	UPROPERTY(VisibleAnywhere, Category = "Evs") TArray<FEvsWorldEnemyGroup> EnemyGroups;
	// 文書の宝箱（chests.json）。反映のたびに、文書のとおりに書き直す。ゲームは、これと仮の場面の宝箱を両方出す（DEC-289）。
	UPROPERTY(VisibleAnywhere, Category = "Evs") TArray<FEvsWorldChest> Chests;
	UPROPERTY(VisibleAnywhere, Category = "Evs") TArray<FEvsWorldDungeon> Dungeons;	// ダンジョン（並び・中の宝箱と敵。DEC-290）
	// 歩く面の高さの表（4m 升目。最終の地面の高さと橋の上面。DEC-143）。レベルを作るとき・保存するときに書く。空なら基本地形を使う。
	UPROPERTY() FVector2D GroundOriginM = FVector2D::ZeroVector;
	UPROPERTY() double GroundCellM = 4.0;
	UPROPERTY() int32 GroundWidth = 0;
	UPROPERTY() int32 GroundHeight = 0;
	UPROPERTY() TArray<float> GroundHeightsM;
	// 物語の途中で水が戻る川と、真ん中を外せる橋（DEC-321）。反映のたびに計画から書き直す（無ければ空）。ゲームは EvsStoryWorld の関数で状態を切り替える。
	UPROPERTY(VisibleAnywhere, Category = "Evs") TArray<FEvsStoryRiver> StoryRivers;
	UPROPERTY(VisibleAnywhere, Category = "Evs") TArray<FEvsStoryBridge> StoryBridges;
	const FEvsTownAnchor* FindTown(const FString& TownId) const { return Towns.FindByPredicate([&TownId](const FEvsTownAnchor& T) { return T.TownId == TownId; }); }

	// 地形の分類（地図画像の取り込みの結果）。レベルに保存するので、配布物でも使える。
	// MaskClasses が空なら分類は使わず、今までどおり Mountains の楕円で地形を作る。
	// 画素は 1 つ 1 バイトの分類（EEvsTerrainClass）。行 0 が北。MaskWorldSizeM は世界の一辺［m］。
	// 倒木・大岩の列の線分（端点を 2 つずつ。m）。地面の問い合わせへ渡し、人を止める（DEC-317）。
	UPROPERTY() TArray<FVector2D> BarrierSegmentsM;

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
public:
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
	// 三角形の並び（角は cm。アクターの位置からのずれ。3 点で 1 枚）を、面ごとに平らに照らす形で作る（仮の岩山。DEC-472）。
	void BuildFacets(const TArray<FVector>& CornersCm, const FLinearColor& Color);
#if WITH_EDITOR
	// 生成物はビューポートで選べない（意味データから作る物で、直接さわらない。06「生成物アクター」。DEC-163）。
	virtual bool IsSelectable() const override { return false; }
#endif
	// 橋（06「形の作り方」。DEC-151）：部品の原点は橋面の上の中央、+X が長さの向き。橋面の板（厚さ 0.5m）、両側の欄干（高さ 1.0m・厚さ 0.3m）、
	// 両端の橋台（長さ 4m。地面まで）、橋脚（幅 1m。PiersCm の各点 (X, 下端の Z)）。StartGroundCm・EndGroundCm は両端の地面の高さ（橋面からの差、cm）。
	void BuildBridge(double LengthM, double WidthM, double StartGroundCm, double EndGroundCm, const TArray<FVector2D>& PiersCm, const FLinearColor& Color);
	// 外せる真ん中のある橋（DEC-321）：橋を、両端（橋台と、真ん中の外側の橋面・欄干）と、真ん中（中央から SpanM の橋面・欄干と、その範囲の橋脚）に分けて作る。
	// 同じ引数で EEvsBridgePart::Ends と Span を別の生成物に作ると、重ねれば BuildBridge と同じ形になる。
	enum class EEvsBridgePart : uint8 { Whole, Ends, Span };
	void BuildBridgePart(double LengthM, double WidthM, double StartGroundCm, double EndGroundCm, const TArray<FVector2D>& PiersCm, const FLinearColor& Color, double SpanM, EEvsBridgePart Part);

	// 建物の仮の箱（03_生成規則.md G5）：壁4面、床、平らな屋根、正面の中央に扉の開口。屋内は1部屋。
	// 底面の中心がアクターの位置。SizeM は (奥行, 幅, 高さ)。正面（扉の面）はローカルの +X 側。
	void BuildBuilding(const FVector& SizeM, const FEvsBuildingShape& Shape, const FLinearColor& Color);

	// 城の仮の箱：正面（+X 側）の手前 EvsCastle::StairLengthM を石の階段（段の高さ 0.3m × 8 段）にし、階段の上に城門（幅 5m・高さ 5m の開口）、
	// その奥に 1 部屋の本体と屋根の胸壁、正面の両隅に塔。本体の右の側面（局所の +Y 側）の外に、石段とは別のゆるい坂（EvsCastle::RampWidthM 幅）が
	// 正面の縁から上り、上りきった踊り場の先の側面の壁に荷入れ口。すべて底面（SizeM = 奥行, 幅, 高さ。幅は本体と坂を含む）の内側に収める。底面の中心がアクターの位置。
	void BuildCastle(const FVector& SizeM, const FLinearColor& Color);

	// 大階段の仮の箱（DEC-324）：正面（+X 側）の手前 EvsGrandStair::StairLengthM を石段（段の高さ 0.25m × 8 段、両脇に低い袖壁）、その奥を踊り場の台にし、
	// 右の脇（局所の +Y 側）に荷車坂（EvsGrandStair::RampWidthM 幅）を正面の縁から上らせる。壁・屋根は無い。底面（SizeM = 奥行, 幅, 高さ）の内側に収める。底面の中心がアクターの位置。
	void BuildGrandStair(const FVector& SizeM, const FLinearColor& Color);

	// 植生のタイル（06_UEへの反映.md「植生」）。層（同じ素材の植生の集まり）ごとに、階層つきのインスタンスの部品で並べる。位置は世界座標［cm］。
	// 素材と当たりは反映の側が決める（木・岩・倒木は当たりあり、低木・下草は当たりなし）。bTint は基本形に色を付けるとき。
	struct FVegLayer
	{
		FName Name;
		TObjectPtr<UStaticMesh> Mesh;
		TArray<FTransform> Instances;
		bool bCollision = false;
		bool bTint = false;
		FLinearColor Color = FLinearColor::White;
	};
	void BuildVegetation(const TArray<FVegLayer>& InLayers);

	UPROPERTY(VisibleAnywhere, Category = "Evs") TObjectPtr<UDynamicMeshComponent> MeshComponent;
};
