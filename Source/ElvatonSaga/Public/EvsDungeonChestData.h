#pragma once

#include "CoreMinimal.h"
#include "EvsGameTypes.h"
#include "EvsDungeonChestData.generated.h"

struct FEvsDungeonBossFile;
struct FEvsWorldDungeon;

// ダンジョンに足す宝箱の表（GameData/dungeon_chests.json。DEC-398・399）。
// 世界の文書の箱（CHS-…）の中身を書き換えると、もう開けた記録では取れなくなるので、別の名前の箱を足す。
// ダンジョンの札で引くので、世界を作り直しても同じに効く。

USTRUCT()
struct ELVATONSAGA_API FEvsDungeonChestDef
{
	GENERATED_BODY()

	UPROPERTY() FName Id;
	UPROPERTY() FString Dungeon;			// ダンジョンの札（world_dungeon_plan.json の key）
	UPROPERTY() FString Spot;				// entrance・mid・far（EvsDungeonPlacement::TalkerSpot）
	UPROPERTY() FVector2D Offset = FVector2D::ZeroVector;	// その点からのずれ（m）
	UPROPERTY() TArray<FEvsChestEntry> Items;
	UPROPERTY() FName OpenFlag;				// この印（そのダンジョンのボスを倒した印）が立つまで開かない。空なら初めから開く
};

// そのダンジョンで出さない、世界の文書の箱。
USTRUCT()
struct ELVATONSAGA_API FEvsDungeonChestHideDef
{
	GENERATED_BODY()

	UPROPERTY() FString Dungeon;
	UPROPERTY() TArray<FString> Chests;
};

USTRUCT()
struct ELVATONSAGA_API FEvsDungeonChestFile
{
	GENERATED_BODY()

	UPROPERTY() TArray<FEvsDungeonChestDef> Chests;
	UPROPERTY() TArray<FEvsDungeonChestHideDef> Hide;
};

namespace EvsDungeonChest
{
	ELVATONSAGA_API bool Validate(const FEvsDungeonChestFile& File, const TArray<FEvsItemDef>& Items, const TSet<FString>& PlanKeys, const FEvsDungeonBossFile& Bosses, TArray<FString>& OutErrors);

	// 表のうち、この世界にあるダンジョンの分だけ箱（位置は ScenarioOrigin からのずれ m）と、出さない箱の ID を求める。
	// 置く先が床でなければ部屋の点に出し、OutWarnings に知らせる（作り直しで部屋の形が変わっても、箱が消えないように）。
	ELVATONSAGA_API void Resolve(const FEvsDungeonChestFile& File, const TArray<FEvsWorldDungeon>& Dungeons, const FVector2D& ScenarioOrigin,
		TArray<FEvsChestDef>& OutChests, TArray<FString>& OutHidden, TArray<FString>& OutWarnings);
}
