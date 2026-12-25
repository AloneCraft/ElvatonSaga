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
	// 説明書の地形（DEC-327）。Build の前に渡す。溶岩は床の上の赤い流れ（当たり無し）。
	// 地底湖は、並びでは壁のマス（歩けない）だが、壁の代わりに床より低い水面と、見えない当たりの箱を出す。
	void SetSpecialCells(const TArray<FIntPoint>& InLava, const TArray<FIntPoint>& InLake) { LavaCells = InLava; LakeCells = InLake; }
	// 氷の橋の谷のマス（DEC-456）。Build の前に渡す。谷が閉じている間、並びでは壁のマスだが、壁は出さない（谷と橋は AEvsIceBridge が出す）。
	void SetChasmCells(const TArray<FIntPoint>& InChasm) { ChasmCells = InChasm; }
	int32 GetLavaCount() const;
	int32 GetLakeCount() const;
	int32 GetRockCount() const;
	const FEvsDungeonLayout& GetLayout() const { return Layout; }
	int32 GetWallCount() const;

	static constexpr double WallAboveCm = 600.0;
	static constexpr double WallBelowCm = 300.0;

private:
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Walls;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Rocks;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> ExitMark;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Lava;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Lake;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> LakeBlock;
	TArray<FIntPoint> RockCells;
	TArray<FIntPoint> LavaCells;
	TArray<FIntPoint> LakeCells;
	TArray<FIntPoint> ChasmCells;
	FEvsDungeonLayout Layout;
};
