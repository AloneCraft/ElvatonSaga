#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Components/PrimitiveComponent.h"
#include "EvsWorldDoc.h"
#include "EvsHandleActor.generated.h"

// 取っ手の種類（実装仕様 M1_レベルエディター/05「取っ手」）。
UENUM()
enum class EEvsHandleKind : uint8
{
	Town,			// 町：半径の円と中心の印
	Building,		// 建物（手置き・世界固定）：底面の枠と正面の線
	RiverPoint,		// 川の制御点
	Mountain,		// 山地：楕円
	Forest,			// 森：楕円
	Waypoint,		// 街道の中継点・橋の固定点
	ProtectVertex,	// 保護範囲の頂点
};

// 取っ手の輪郭を線で描く部品（選ぶための当たりは、取っ手の球が受け持つ）。
UCLASS()
class EVSWORLDEDITOR_API UEvsHandleShapeComponent : public UPrimitiveComponent
{
	GENERATED_BODY()

public:
	UEvsHandleShapeComponent();

	EEvsHandleKind Kind = EEvsHandleKind::Town;
	FVector2D ExtentCm = FVector2D(100.0, 100.0);	// 町：半径（X）、建物：底面の半分（奥行, 幅）、山地・森：長径と短径
	FColor Color = FColor::White;
	TArray<double> GateAnglesDeg;	// 町：門の方向（町座標の度。+X から +Y へ）。円の外へ門の印を描く（05「取っ手」）

	virtual FPrimitiveSceneProxy* CreateSceneProxy() override;
	virtual FBoxSphereBounds CalcBounds(const FTransform& LocalToWorld) const override;
};

// 意味データの要素ごとの取っ手。エディターだけの一時の部品で、レベルには保存しない（RF_Transient）。
// アウトライナーでは「EVS/取っ手」フォルダーにまとめる。高さ（Z）と大きさは文書から決め、利用者が変えても無視する。
// 動かして離すと、レベルエディターのサブシステムが編集操作を 1 つ発行し、検査に通れば反映する（DEC-135）。
UCLASS(Transient, NotPlaceable)
class EVSWORLDEDITOR_API AEvsHandleActor : public AActor
{
	GENERATED_BODY()

public:
	AEvsHandleActor();

	UPROPERTY(VisibleAnywhere, Category = "Evs") EEvsHandleKind Kind = EEvsHandleKind::Town;
	UPROPERTY(VisibleAnywhere, Category = "Evs") FString SemanticId;
	UPROPERTY(VisibleAnywhere, Category = "Evs") int32 PointIndex = INDEX_NONE;

	// 文書の上の位置（世界座標 m）と向き。動かされたかどうかは、これと比べて決める。
	FVector2D DocPosM = FVector2D::ZeroVector;
	double DocYawDeg = 0.0;

	// 文書の値に合わせて、位置・向き・見た目を決める。GroundZCm は地面の高さ。
	void Setup(EEvsHandleKind InKind, const FString& InId, int32 InIndex, const FVector2D& PosM, double YawDeg, double GroundZCm, const FVector2D& ExtentM);
	// 町の取っ手に門の印を付ける（DEC-168）。
	void SetGateAngles(const TArray<double>& AnglesDeg);
	const TArray<double>& GetGateAngles() const;

	// 詳細パネルで変えられる値（実装仕様 05「取っ手」の表。DEC-145）。文書から合わせ直し、変えると編集を 1 つ出す（スライダーを動かしている途中は出さない）。
	UPROPERTY(EditAnywhere, Category = "Evs|町", meta = (EditCondition = "Kind == EEvsHandleKind::Town", EditConditionHides, ClampMin = "60", ClampMax = "400")) double TownRadiusM = 80.0;
	UPROPERTY(EditAnywhere, Category = "Evs|町", meta = (EditCondition = "Kind == EEvsHandleKind::Town", EditConditionHides)) EEvsTownLayout TownLayout = EEvsTownLayout::Organic;
	UPROPERTY(EditAnywhere, Category = "Evs|町", meta = (EditCondition = "Kind == EEvsHandleKind::Town", EditConditionHides)) int64 TownSeed = 1;
	UPROPERTY(EditAnywhere, Category = "Evs|町", meta = (EditCondition = "Kind == EEvsHandleKind::Town", EditConditionHides)) TMap<FString, int32> TownBuildingQuota;	// 種類の名前 → 数。消した種類は 0 とみなす
	UPROPERTY(EditAnywhere, Category = "Evs|山地", meta = (EditCondition = "Kind == EEvsHandleKind::Mountain", EditConditionHides)) FVector2D MountainRadiusM = FVector2D(500.0, 500.0);
	UPROPERTY(EditAnywhere, Category = "Evs|山地", meta = (EditCondition = "Kind == EEvsHandleKind::Mountain", EditConditionHides, ClampMin = "1")) double MountainPeakM = 300.0;
	UPROPERTY(EditAnywhere, Category = "Evs|森", meta = (EditCondition = "Kind == EEvsHandleKind::Forest", EditConditionHides)) FVector2D ForestRadiusM = FVector2D(300.0, 300.0);
	UPROPERTY(EditAnywhere, Category = "Evs|森", meta = (EditCondition = "Kind == EEvsHandleKind::Forest", EditConditionHides, ClampMin = "0", ClampMax = "1")) double ForestDensity = 0.6;
	UPROPERTY(EditAnywhere, Category = "Evs|川", meta = (EditCondition = "Kind == EEvsHandleKind::RiverPoint", EditConditionHides, ClampMin = "6", ClampMax = "60")) double RiverWidthM = 20.0;
	UPROPERTY(EditAnywhere, Category = "Evs|川", meta = (EditCondition = "Kind == EEvsHandleKind::RiverPoint", EditConditionHides, ClampMin = "1", ClampMax = "6")) double RiverDepthM = 3.0;
	UPROPERTY(EditAnywhere, Category = "Evs|保護範囲", meta = (EditCondition = "Kind == EEvsHandleKind::ProtectVertex", EditConditionHides)) bool ProtectKeepTerrain = true;
	UPROPERTY(EditAnywhere, Category = "Evs|保護範囲", meta = (EditCondition = "Kind == EEvsHandleKind::ProtectVertex", EditConditionHides)) bool ProtectNoRoad = true;
	UPROPERTY(EditAnywhere, Category = "Evs|保護範囲", meta = (EditCondition = "Kind == EEvsHandleKind::ProtectVertex", EditConditionHides)) bool ProtectNoVegetation = true;
	UPROPERTY(EditAnywhere, Category = "Evs|保護範囲", meta = (EditCondition = "Kind == EEvsHandleKind::ProtectVertex", EditConditionHides)) bool ProtectNoBuilding = true;

#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& Event) override;
#endif

	virtual bool IsEditorOnly() const override { return true; }

	UPROPERTY() TObjectPtr<class USphereComponent> Grip;
	UPROPERTY() TObjectPtr<UEvsHandleShapeComponent> Shape;
};
