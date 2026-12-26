#pragma once

#include "CoreMinimal.h"
#include "EvsGameFramework.h"
#include "EvsGroundSubsystem.h"
#include "EvsYuriaIsland.h"
#include "EvsYuriaIslandActors.generated.h"

class UInstancedStaticMeshComponent;

// 虹の橋（手引き 54。DEC-488）。架かる前は、岸の道の切れ目に折れた石の柱が 2 本立つだけ。架かると、七色の床と当たりが出る。
// いつ架けるかは AEvsGameMode が決める。人物の歩く高さは、同じ床を UEvsGroundSubsystem へ渡して合わせる。
// 【暫定】形はエンジンの基本の箱。
UCLASS()
class ELVATONSAGA_API AEvsRainbowBridge : public AActor, public IEvsInteractable
{
	GENERATED_BODY()
public:
	AEvsRainbowBridge();

	// GroundZ は、位置（cm）から地面の高さ（cm）。
	void Setup(const FEvsYuriaIslandDef& Def, TFunctionRef<double(double XCm, double YCm)> GroundZ);
	// 床を架ける。bGrow なら、手前から向こう岸へ伸びていくところを見せる（当たりは、すぐに全部出る）。
	void Build(const FEvsRaisedDeck& Deck, bool bGrow);
	void Clear();
	bool IsBuilt() const { return bBuilt; }
	// いま見えている床の数と、全部の数（床 1 つは、長さ 5m ほど）。
	int32 GetShownPlanks() const { return ShownPlanks; }
	int32 GetPlankCount() const { return Planks.Num(); }

	virtual bool Interact(AEvsPlayerCharacter* By, FString& OutMessage) override;
	virtual FString GetLabel() const override;
	virtual void Tick(float DeltaSeconds) override;

	static constexpr double GrowSec = 3.0;	// 伸びきるまでの秒【仮】

private:
	void ShowPlanks(int32 Count);

	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Posts;	// 道の切れ目の、折れた石の柱
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Floor;	// 見えない当たりの床
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Rails;	// 見えない当たりの、両脇の壁（落ちない）
	UPROPERTY() TArray<TObjectPtr<UInstancedStaticMeshComponent>> Lanes;	// 七色の帯。当たりは無い
	TArray<FTransform> Planks;	// 床 1 つずつの、上の面の真ん中（世界の cm）と向き。大きさは（長さ, 幅, 厚さ）m
	bool bBuilt = false;
	int32 ShownPlanks = 0;
	double GrowElapsed = 0.0;
};

// ユリア神殿の仮の石造り（手引き 54。DEC-488）：壁・床・柱・祭壇。屋根は付けない（カメラが中へ入れなくなるため）。
// 【暫定】形はエンジンの基本の箱。
UCLASS()
class ELVATONSAGA_API AEvsYuriaTemple : public AActor
{
	GENERATED_BODY()
public:
	AEvsYuriaTemple();
	void Setup(const FVector2D& CenterM, TFunctionRef<double(double XCm, double YCm)> GroundZ);

private:
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Stone;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Tiles;
};
