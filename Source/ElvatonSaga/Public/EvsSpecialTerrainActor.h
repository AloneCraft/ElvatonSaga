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

	// 霧の奥の光（説明書「霧の奥に別の世界の光が見える」。利用者の答え 2026-12-16「いま光の点を置く」）：
	// 霧の壁の外の空に浮かぶ、ぼんやりした光の玉（中心は m、海面の高さは cm）を足す。
	void AddFogLight(const FVector2D& CenterM, double SeaCm);
	int32 GetFogLightCount() const;

	int32 GetQuicksandCount() const;
	int32 GetFogSegmentCount() const;
	// 霧の壁と奥の光を見せる・隠す（物語で霧が晴れたとき。DEC-469）。
	void SetFogVisible(bool bVisible);
	bool IsFogVisible() const;

	// ユリア島を囲む霧（DEC-488）。霧の海とは別に、見せる・隠す。
	void AddIslandFogSegment(const FVector2D& CenterM, bool bAlongX, double LengthM, double BottomCm);
	void ClearIslandFog();
	int32 GetIslandFogCount() const;
	void SetIslandFogVisible(bool bVisible);
	bool IsIslandFogVisible() const;

	static constexpr double FogHeightCm = 6000.0;	// 霧の壁の高さ【仮】
	static constexpr double FogSegmentM = 64.0;		// 霧の壁の区切りの長さ
	static constexpr int32 FogLightEverySegments = 6;	// 霧の壁の何区切りごとに光を 1 つ置くか【仮】
	static constexpr double FogLightOutsideM = 120.0;	// 光を霧の線の外へどれだけ離すか【仮】
	static constexpr double FogLightHeightCm = 4000.0;	// 光の海面からの高さ【仮】
	static constexpr double FogLightSizeM = 6.0;		// 光の玉の直径【仮】

private:
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Sands;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Fogs;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Lights;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> IslandFogs;

	void AddFogTo(UInstancedStaticMeshComponent* Part, const FVector2D& CenterM, bool bAlongX, double LengthM, double BottomCm);
};
