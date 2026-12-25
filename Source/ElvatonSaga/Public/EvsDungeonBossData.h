#pragma once

#include "CoreMinimal.h"
#include "EvsDungeonBossData.generated.h"

struct FEvsChapterFile;
struct FEvsItemDef;
struct FEvsUnitTypeDef;
struct FEvsWorldDungeon;

// ダンジョンの奥のボス（手引き 12。DEC-355・372・462）。GameData/dungeon_bosses.json。
// ダンジョンの、入口からいちばん遠い部屋に 1 体。倒すと印が立ち、二度と出ない。次の姿があるボス（デルラン）は、同じ部屋に次の姿が出る。

USTRUCT()
struct ELVATONSAGA_API FEvsDungeonBossDef
{
	GENERATED_BODY()

	UPROPERTY() FName Id;
	UPROPERTY() FString Dungeon;			// ダンジョンの名前（world_dungeon_plan.json の key）
	UPROPERTY() FName Unit;					// 敵の種類（unit_types.json の id）。1 つ目の姿
	UPROPERTY() TArray<FName> NextUnits;	// 次の姿の敵の種類（出る順）。空なら姿は 1 つだけ
	UPROPERTY() FString From;				// 出始める条件（chapter:<章>.<手順の番号>）。空なら初めから
	UPROPERTY() FName Flag;					// 最後の姿を倒すと立つ印。立ったら二度と出ない
	UPROPERTY() FName RewardItem;			// 倒すと必ず 1 つ手に入る品。空なら無し
	UPROPERTY() int32 RewardForm = 0;		// 品を渡す姿（1 から数える）。0 なら最後の姿

	int32 FormCount() const { return 1 + NextUnits.Num(); }
	// Form 番目（0 から）の姿の敵の種類。
	FName UnitOf(int32 Form) const { return Form == 0 ? Unit : NextUnits.IsValidIndex(Form - 1) ? NextUnits[Form - 1] : FName(); }
	// Form 番目（0 から）の姿を倒したとき、品を渡すか。
	bool RewardsAt(int32 Form) const { return !RewardItem.IsNone() && Form + 1 == (RewardForm > 0 ? RewardForm : FormCount()); }
};

USTRUCT()
struct ELVATONSAGA_API FEvsDungeonBossFile
{
	GENERATED_BODY()

	UPROPERTY() TArray<FEvsDungeonBossDef> Bosses;
};

namespace EvsDungeonBoss
{
	inline constexpr double NextFormDelaySec = 1.0;	// 姿を倒してから、次の姿が出るまで（DEC-376(1)）

	// Form 番目（1 から）の姿を倒した印：<印>_f<Form>。最後の姿には使わない（そのときは Flag が立つ）。
	ELVATONSAGA_API FName FormFlag(FName Flag, int32 Form);

	// いま出る姿の番号（0 から）。最後の姿まで倒していれば -1。途中の印が飛んでいても、前から数える。
	ELVATONSAGA_API int32 CurrentForm(FName Flag, int32 FormCount, TFunctionRef<bool(FName)> HasFlag);

	// 表のボスを倒すと立つ印（途中の姿の印も）を集める。
	ELVATONSAGA_API void CollectFlags(const FEvsDungeonBossFile& File, TSet<FName>& OutFlags);

	// 検査。PlanKeys は world_dungeon_plan.json の key のすべて。
	ELVATONSAGA_API bool Validate(const FEvsDungeonBossFile& File, const TArray<FEvsUnitTypeDef>& UnitTypes, const TArray<FEvsItemDef>& Items, const TSet<FString>& PlanKeys, const FEvsChapterFile& Chapters, TArray<FString>& OutErrors);

	// この世界に出すボス 1 体と、立つ所。
	struct FBossSpot
	{
		FEvsDungeonBossDef Def;
		FString DungeonId;							// 世界のダンジョンの Id（DGN-…）
		FVector2D CenterM = FVector2D::ZeroVector;	// 立つ所（世界の m）
	};

	// 表のボスの、この世界での立つ所を求める。ダンジョンの無い世界の分は、理由を OutSkipped に足して飛ばす。
	// 立つ所は、入口からいちばん遠い部屋の真ん中（宝箱の 1 マス手前）。真ん中が外へ抜ける出口なら、その斜め隣の角（戦っている間に外へ出ないように）。
	ELVATONSAGA_API void Resolve(const FEvsDungeonBossFile& File, const TArray<FEvsWorldDungeon>& Dungeons, TArray<FBossSpot>& OutSpots, TArray<FString>& OutSkipped);
}
