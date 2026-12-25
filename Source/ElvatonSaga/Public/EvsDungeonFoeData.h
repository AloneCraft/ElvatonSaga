#pragma once

#include "CoreMinimal.h"
#include "EvsWorldDoc.h"
#include "EvsDungeonFoeData.generated.h"

struct FEvsUnitTypeDef;

// ダンジョンに 1 体だけ置く強敵の表（GameData/dungeon_foes.json。DEC-397(6)）。
// 近づくまで気づかれない。倒した印（foe.down.<id>）は記録に残り、returnAtInn なら宿に泊まると消えて、また出る。

USTRUCT()
struct ELVATONSAGA_API FEvsDungeonFoeDef
{
	GENERATED_BODY()

	UPROPERTY() FName Id;
	UPROPERTY() FString Dungeon;		// ダンジョンの札（world_dungeon_plan.json の key）
	UPROPERTY() FName Unit;				// 敵の種類（unit_types.json）
	UPROPERTY() FString Spot;			// mid（中ほどの部屋）か far（いちばん奥の部屋）
	UPROPERTY() FVector2D Offset = FVector2D::ZeroVector;	// 部屋の点からのずれ（m）
	UPROPERTY() float NoticeM = 0.f;	// 気づいていない間の、気づく距離（m）。種類の aggroM 以下
	UPROPERTY() bool ReturnAtInn = false;
};

USTRUCT()
struct ELVATONSAGA_API FEvsDungeonFoeFile
{
	GENERATED_BODY()

	UPROPERTY() TArray<FEvsDungeonFoeDef> Foes;
};

namespace EvsDungeonFoe
{
	// 倒した印。story. で始めない（章やイベントの印と混ぜない）。
	ELVATONSAGA_API FName DownFlag(FName Id);
	ELVATONSAGA_API bool Validate(const FEvsDungeonFoeFile& File, const TArray<FEvsUnitTypeDef>& UnitTypes, const TSet<FString>& PlanKeys, TArray<FString>& OutErrors);

	// 世界のダンジョンに当てはめた 1 体。
	struct FFoeSpot
	{
		FEvsDungeonFoeDef Def;
		FString DungeonId;							// 世界のダンジョンの ID（DGN-nnnnnn）
		FVector2D PosM = FVector2D::ZeroVector;		// 立つ所（世界の m）
	};
	// この世界にあるダンジョンの分だけ場所を求める。床でない所には出さない。出さない理由は OutSkipped に入れる。
	ELVATONSAGA_API void Resolve(const FEvsDungeonFoeFile& File, const TArray<FEvsWorldDungeon>& Dungeons, TArray<FFoeSpot>& OutSpots, TArray<FString>& OutSkipped);
}
