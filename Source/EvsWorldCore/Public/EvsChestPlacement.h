#pragma once

#include "CoreMinimal.h"
#include "EvsWorldDoc.h"
#include "EvsWorldGen.h"
#include "EvsWalkGrid.h"
#include "EvsEnemyPlacement.h"

// 野の宝箱を、世界の街道ぞいと町の外へ自動で置く（段階4 の 2 番目。DEC-289）。
// 中身は利用者が決めた案（宝の値打ちを、敵と同じ段で旅の道すじの順に上げる）を GameData/world_chest_plan.json に書き、
// 町の段は敵の表（world_enemy_plan.json の townTiers）を使う。結果は入力だけで決まる（くじを使わない）。

// 中身の候補 1 つ（品と、個数の範囲）。
struct EVSWORLDCORE_API FEvsChestCandidate
{
	FString Item;
	int32 MinCount = 1;
	int32 MaxCount = 1;
};

// 段 1 つの中身の候補。
struct EVSWORLDCORE_API FEvsChestTier
{
	int32 Tier = 0;
	TArray<FEvsChestCandidate> Items;
};

// 置き方の表（world_chest_plan.json）。
struct EVSWORLDCORE_API FEvsChestPlacementRules
{
	TArray<FEvsChestTier> Tiers;
	TArray<double> RoadFractions = { 0.5 };	// 街道の長さのどこに置くか（0 = 出発の町、1 = 着く町）
	bool bTownChests = true;				// 町ごとに、町の円の外へ 1 つ置くか
	double TownDistanceM = 25.0;			// 町の宝箱は、町の円の縁からこの距離の所（世界の中心と反対の向き）
	double TownClearanceM = 15.0;			// 町の円の外へ、少なくともこれだけ離す
	int32 SnapRadiusCells = 20;				// 歩ける升目へ寄せる範囲（升目）

	const FEvsChestTier* FindTier(int32 Tier) const;
};

struct EVSWORLDCORE_API FEvsChestPlacementResult
{
	TArray<FEvsWorldChest> Chests;				// Id は空（足すときに世界の通し番号を振る）
	TArray<FEvsEnemyPlacementSkip> Skipped;		// 置けなかった所（理由つき）
};

namespace EvsChestPlacement
{
	// GameData/world_chest_plan.json の置き場。
	EVSWORLDCORE_API FString DefaultRulesPath();
	// 表を読む。読めない・形が違うときは false と理由。
	EVSWORLDCORE_API bool ReadRules(const FString& Path, FEvsChestPlacementRules& OutRules, FString& OutError);
	EVSWORLDCORE_API bool ParseRules(const FString& JsonText, FEvsChestPlacementRules& OutRules, FString& OutError);

	// 宝箱の一覧を作る。
	// - 街道（計画の Highways。接続の ID の順）ごとに RoadFractions の点へ 1 つずつ。段は近い方の町の段。
	// - bTownChests なら、町（ID の順）ごとに、町の円の縁から TownDistanceM の所（世界の中心と反対の向き）へ 1 つ。
	// - 点は歩ける升目へ寄せ、どの町の円からも TownClearanceM 以上離れ、その町の広場から歩いて行ける所だけに置く。
	// - 段の無い町・候補の無い段・置けない点は飛ばして Skipped に理由を残す。
	// - 中身は 1 行。品と個数は、場所の鍵（接続の ID と点の番号、または町の ID）から決める。
	EVSWORLDCORE_API FEvsChestPlacementResult Place(const FEvsWorldDoc& Doc, const FEvsGenPlan& Plan, const FEvsWalkGrid& Grid, const FEvsChestPlacementRules& Rules, const TMap<FString, int32>& TownTiers);
}
