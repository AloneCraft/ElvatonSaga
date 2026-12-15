#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "EvsSpecialTerrainActor.generated.h"

class UInstancedStaticMeshComponent;

// 説明書の地形の見た目（DEC-327）：流砂の渦の円と、霧の海の霧の壁。当たりは持たない（決まりは AEvsGameMode::UpdateSpecialTerrain）。
UCLASS()
class ELVATONSAGA_API AEvsSpecialTerrainActor : public AActor
{
	GENERATED_BODY()
public:
	AEvsSpecialTerrainActor();

	// 流砂の円（中心と半径は m、地面の高さは cm）を足す。
	void AddQuicksand(const FVector2D& CenterM, double RadiusM, double GroundCm);
	// 霧の壁のひと区切り（中心は m、向きは南北なら true、長さは m、下の高さは cm）を足す。
	void AddFogSegment(const FVector2D& CenterM, bool bAlongX, double LengthM, double BottomCm);

	int32 GetQuicksandCount() const;
	int32 GetFogSegmentCount() const;

	static constexpr double FogHeightCm = 6000.0;	// 霧の壁の高さ【仮】
	static constexpr double FogSegmentM = 64.0;		// 霧の壁の区切りの長さ

private:
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Sands;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Fogs;
};
