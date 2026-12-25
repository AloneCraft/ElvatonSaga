#pragma once

#include "CoreMinimal.h"
#include "EvsChapters.h"
#include "EvsSpecialTerrain.h"
#include "EvsYuriaIsland.generated.h"

// ユリア島（手引き 41。DEC-446・460）。GameData/yuria_island.json。世界ごとに 1 行。
// めがみぞうを見せるまで、女神の神殿のある小さな島を濃い霧が囲む（地形は動かさない）。岬の岸で「にじのたね」を使うと虹の橋が架かり、
// 神殿へ歩いて渡れる。印だけを保存し、読み込むたびに世界へ当て直す。座標は世界の座標（m。X が北・Y が東）。

USTRUCT()
struct ELVATONSAGA_API FEvsYuriaIslandDef
{
	GENERATED_BODY()

	UPROPERTY() FString World;							// 世界の ID（W1 など）
	UPROPERTY() FName RisenFlag;						// 島が現れた印。立つまで霧が囲む
	UPROPERTY() FEvsFogBox Fog;							// 島を囲む霧の四角
	UPROPERTY() FVector2D UseAt = FVector2D::ZeroVector;	// 種を使う所（道の切れ目）
	UPROPERTY() double UseRadiusM = 4.0;				// 使えるとみなす距離【仮】
	UPROPERTY() FName Item;								// 使う品（1 つ減る）
	UPROPERTY() FName BridgeFlag;						// 橋が架かった印（消えない）
	UPROPERTY() FVector2D BridgeFrom = FVector2D::ZeroVector;	// 橋の床の両端。どちらも陸の上
	UPROPERTY() FVector2D BridgeTo = FVector2D::ZeroVector;
	UPROPERTY() double BridgeWidthM = 6.0;				// 床の幅【仮】
	UPROPERTY() double BridgeArchM = 12.0;				// 真ん中の盛り上がり【仮】
	UPROPERTY() TArray<FEvsChapterLineDef> BridgeScene;	// 架かったあとの台詞（camera と mark は使えない）
	UPROPERTY() FVector2D Temple = FVector2D::ZeroVector;	// ユリア神殿の中心。話せる人の place「yuria_temple」の基準
};

USTRUCT()
struct ELVATONSAGA_API FEvsYuriaIslandFile
{
	GENERATED_BODY()

	UPROPERTY() TArray<FEvsYuriaIslandDef> Islands;
};

namespace EvsYuriaIsland
{
	// 話せる人の place に書く、ユリア神殿の名前。
	ELVATONSAGA_API FName TemplePlace();

	ELVATONSAGA_API bool Validate(const FEvsYuriaIslandFile& File, const TSet<FName>& ItemIds, TArray<FString>& OutErrors);
	ELVATONSAGA_API const FEvsYuriaIslandDef* Find(const FEvsYuriaIslandFile& File, const FString& WorldId);
	// この品を使う行があるか（世界は問わない）。
	ELVATONSAGA_API bool UsesItem(const FEvsYuriaIslandFile& File, FName ItemId);
	// 種を使えるか：まだ架かっていなくて、道の切れ目のそばにいる。
	ELVATONSAGA_API bool CanPlant(const FEvsYuriaIslandDef& Def, const FVector2D& HeroM, TFunctionRef<bool(FName)> HasFlag);

	// ---- 虹の橋 ----
	inline constexpr double DeckStepM = 5.0;	// 床の高さを持つ間隔（これ以下で、両端がちょうど合うように割る）
	// 床の高さ（m。BridgeFrom から BridgeTo へ等しい間隔）。両端は地面の高さに合い、真ん中が弓なりに BridgeArchM だけ高い。
	ELVATONSAGA_API TArray<double> DeckHeights(const FEvsYuriaIslandDef& Def, TFunctionRef<double(double XM, double YM)> GroundM);

	// ---- 島を囲む霧 ----
	// 霧の壁の区切り（二重。深い海の所だけに立てるかは、呼ぶ側が決める）。
	inline constexpr double FogSegmentM = 32.0;
	ELVATONSAGA_API TArray<EvsSpecialTerrain::FFogWall> FogRing(const FEvsYuriaIslandDef& Def);

	// ---- ユリア神殿（仮の石造り）----
	inline constexpr double TempleHalfNorthM = 24.0;	// 南北 48m
	inline constexpr double TempleHalfEastM = 18.0;		// 東西 36m
	inline constexpr double TempleWallM = 1.0;			// 壁の厚さ【仮】
	inline constexpr double TempleHeightM = 6.0;		// 壁の高さ【仮】
	// 壁の四角（神殿の中心からのずれ m。X が北）。南に前室、中央に祭壇の間、北西と北東に小部屋。入口は南の真ん中。
	ELVATONSAGA_API TArray<FBox2D> TempleWalls();
}
