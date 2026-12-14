#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "EvsDungeon.h"
#include "EvsDungeonActor.generated.h"

class UInstancedStaticMeshComponent;
class UStaticMeshComponent;

// ダンジョンの並び（EvsDungeon）を、仮の箱で組み立てる（利用者の決定 2026-12-08：仮の箱で作る）。
// 床は地面のまま（仲間と敵は地形の高さに沿って歩くので、床を上げると床の下へ潜る）。壁のマスのうち、歩けるマスに接する（斜めも含む）ものだけを、
// 8m 四方の箱で地面の下 3m から地面の上 6m まで立てる。出口のマスには、いのりの輪の円の印（平たい円柱。当たりなし）を置く。
UCLASS()
class ELVATONSAGA_API AEvsDungeonActor : public AActor
{
	GENERATED_BODY()
public:
	AEvsDungeonActor();

	// GroundZ：位置（cm）から地面の高さ（cm）。
	void Build(const FEvsDungeonLayout& InLayout, TFunctionRef<double(double XCm, double YCm)> GroundZ);

	// 押す岩のマス（DEC-312）。Build の前に渡す。並びではそのマスは壁のままで、壁の代わりに別の色の岩を出す。
	void SetRockCells(const TArray<FIntPoint>& InRockCells) { RockCells = InRockCells; }
	int32 GetRockCount() const;
	const FEvsDungeonLayout& GetLayout() const { return Layout; }
	int32 GetWallCount() const;

	static constexpr double WallAboveCm = 600.0;
	static constexpr double WallBelowCm = 300.0;

private:
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Walls;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Rocks;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> ExitMark;
	TArray<FIntPoint> RockCells;
	FEvsDungeonLayout Layout;
};
