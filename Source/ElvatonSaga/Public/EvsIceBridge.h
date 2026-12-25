#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "EvsDungeonGimmick.h"
#include "EvsIceBridge.generated.h"

class UInstancedStaticMeshComponent;
class UStaticMeshComponent;

// 氷の橋（手引き 40 の 4 節。DEC-456）の見た目と当たり。橋のマス 1 つにつき 1 つ置く。
// 谷：暗い板と、両端の折れた石の橋。通れない間は、見えない当たりの箱でふさぐ。橋：氷の板を、組み始めた側から順に並べる。
// いつ組んで、いつ崩すかは AEvsGameMode が決める（計算は EvsIceBridge）。
// 【暫定】形はエンジンの基本の箱と球。地形は掘れないので、谷は地面のすぐ上に置いた暗い板で見せる。
UCLASS()
class ELVATONSAGA_API AEvsIceBridge : public AActor
{
	GENERATED_BODY()
public:
	AEvsIceBridge();

	// マスの中心（cm）・渡る道の向き（世界の XY）・マスの幅（cm）と、位置（cm）から地面の高さ（cm）。
	void Setup(const FVector2D& CenterCm, const FVector2D& InAlong, double InCellCm, TFunctionRef<double(double XCm, double YCm)> GroundZ);
	// 組み始める。From は、組み始めた側から向こうへの向き（世界の XY）。まだ通れない。
	void BeginBuild(const FVector2D& From);
	// 組み終わった：通れる。
	void FinishBuild();
	// 谷に戻す：すぐ通れなくなる。bFalling なら、氷の板が落ちて消えるところを見せる。
	void Break(bool bFalling);

	bool IsPassable() const { return bPassable; }
	// いま見えている氷の板の数。
	int32 GetShownRows() const { return ShownRows; }

	virtual void Tick(float DeltaSeconds) override;

private:
	enum class EMotion : uint8 { None, Building, Falling };
	void SetPassable(bool bPass);
	void StartMotion(EMotion InMotion);
	// 氷の板と小人を、いまの時間の形に置き直す。
	void Refresh();

	UPROPERTY() TObjectPtr<UStaticMeshComponent> Chasm;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Block;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Stumps;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Ice;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Dolls;
	FVector2D Along = FVector2D(1.0, 0.0);
	double CellCm = 800.0;
	double Sign = 1.0;		// 組み始めた側が、道の向きの手前なら 1、奥なら -1
	EMotion Motion = EMotion::None;
	double MotionSec = 0.0;
	bool bPassable = false;
	int32 ShownRows = 0;
};
