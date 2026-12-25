#pragma once

#include "CoreMinimal.h"
#include "EvsWorldDoc.h"
#include "EvsDungeonBossData.generated.h"

struct FEvsUnitTypeDef;
struct FEvsItemDef;
struct FEvsChapterFile;

// ダンジョンの奥のボスの表（GameData/dungeon_bosses.json。仕様書 07.16.01、DEC-355(3)・372(1)・376(1)・398）。
// 置く所は、そのダンジョンの入口からいちばん遠い部屋の中心。最後の姿を倒すと印（flag）が立ち、二度と出ない。

USTRUCT()
struct ELVATONSAGA_API FEvsDungeonBossDef
{
	GENERATED_BODY()

	UPROPERTY() FName Id;
	UPROPERTY() FString Dungeon;			// ダンジョンの札（world_dungeon_plan.json の key）
	UPROPERTY() FName Unit;					// 敵の種類（unit_types.json）
	UPROPERTY() TArray<FName> NextUnits;	// 倒すと同じ場所に出る次の姿（出る順）。空なら姿は 1 つ
	UPROPERTY() FString From;				// 出始める条件（chapter:ch05.1 の形）
	UPROPERTY() FName Flag;					// 最後の姿を倒した印（story. で始める）
	UPROPERTY() FName RewardItem;			// 倒すと必ず手に入る品。空なら無し
	UPROPERTY() int32 RewardForm = 0;		// 品を渡す姿（1 から）。0 なら最後の姿
};

USTRUCT()
struct ELVATONSAGA_API FEvsDungeonBossFile
{
	GENERATED_BODY()

	UPROPERTY() TArray<FEvsDungeonBossDef> Bosses;
};

namespace EvsDungeonBoss
{
	inline constexpr double NextFormDelaySec = 1.0;	// 倒してから次の姿が出るまで（DEC-376(1)）

	// 姿を倒した印（Form は 1 から）。最後の姿には使わない。
	ELVATONSAGA_API FName FormFlag(FName Flag, int32 Form);
	// いま出る姿の番号（0 から）。最後の姿まで倒していれば -1。
	ELVATONSAGA_API int32 CurrentForm(FName Flag, int32 FormCount, TFunctionRef<bool(FName)> HasFlag);
	ELVATONSAGA_API bool Validate(const FEvsDungeonBossFile& File, const TArray<FEvsUnitTypeDef>& UnitTypes, const TArray<FEvsItemDef>& Items,
		const TSet<FString>& PlanKeys, const FEvsChapterFile& Chapters, TArray<FString>& OutErrors);

	// 世界のダンジョンに当てはめた 1 体。
	struct FBossSpot
	{
		FEvsDungeonBossDef Def;
		FString DungeonId;							// 世界のダンジョンの ID（DGN-nnnnnn）
		FVector2D CenterM = FVector2D::ZeroVector;	// 部屋の中心（世界の m）
	};
	// 表のうち、この世界にあるダンジョンの分だけ場所を求める。無い分の理由は OutSkipped に入れる。
	ELVATONSAGA_API void Resolve(const FEvsDungeonBossFile& File, const TArray<FEvsWorldDungeon>& Dungeons, TArray<FBossSpot>& OutSpots, TArray<FString>& OutSkipped);
}
