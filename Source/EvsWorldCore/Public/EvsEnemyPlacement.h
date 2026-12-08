#pragma once

#include "CoreMinimal.h"
#include "EvsWorldDoc.h"
#include "EvsWorldGen.h"
#include "EvsWalkGrid.h"

// 図鑑の敵の群れを、世界の街道ぞいへ自動で置く（段階4 の 2 番目。DEC-286）。
// 置く中身は利用者が決めた案（敵を強さで 6 段に分け、旅の道すじの順に町へ割り当てる）を
// GameData/world_enemy_plan.json に書き、ここではその表から群れの一覧を作るだけにする。結果は入力だけで決まる。

// 強さの段 1 つ。
struct EVSWORLDCORE_API FEvsEnemyTier
{
	int32 Tier = 0;
	TArray<FString> Types;		// 野に置く敵（unit_types.json の id）
	TArray<FString> CoastTypes;	// 海辺の町につながる街道でだけ足す敵
	int32 MinCount = 3;			// 1 群れの数
	int32 MaxCount = 6;
	double SpreadM = 15.0;		// 散らばりの半径［m］
};

// 置き方の表（world_enemy_plan.json）。
struct EVSWORLDCORE_API FEvsEnemyPlacementRules
{
	TArray<FEvsEnemyTier> Tiers;
	TMap<FString, int32> TownTiers;		// 町の名前 → 段
	TSet<FString> CoastTowns;			// 海辺の町の名前
	TArray<double> RoadFractions = { 1.0 / 3.0, 2.0 / 3.0 };	// 街道の長さのどこに置くか（0 = 出発の町、1 = 着く町）
	double TownClearanceM = 40.0;		// 町の円の外へ、少なくともこれだけ離す
	double LoneTownDistanceM = 50.0;	// 街道の無い町は、町の円の縁からこの距離の所に 1 群れ置く（歩行格子の範囲は縁から 60m まで）
	int32 SnapRadiusCells = 20;			// 歩ける升目へ寄せる範囲（升目）

	const FEvsEnemyTier* FindTier(int32 Tier) const;
};

// 置けなかった所（理由つき）。
struct EVSWORLDCORE_API FEvsEnemyPlacementSkip
{
	FString Where;		// 接続の ID か町の ID
	FString Reason;
};

struct EVSWORLDCORE_API FEvsEnemyPlacementResult
{
	TArray<FEvsWorldEnemyGroup> Groups;		// Id は空（足すときに世界の通し番号を振る）
	TArray<FEvsEnemyPlacementSkip> Skipped;
};

namespace EvsEnemyPlacement
{
	// GameData/world_enemy_plan.json の置き場。
	EVSWORLDCORE_API FString DefaultRulesPath();
	// 表を読む。読めない・形が違うときは false と理由。
	EVSWORLDCORE_API bool ReadRules(const FString& Path, FEvsEnemyPlacementRules& OutRules, FString& OutError);
	EVSWORLDCORE_API bool ParseRules(const FString& JsonText, FEvsEnemyPlacementRules& OutRules, FString& OutError);

	// 群れの一覧を作る。
	// - 街道（計画の Highways。接続の ID の順）ごとに RoadFractions の点へ 1 群れずつ。段は近い方の町の段。
	// - 街道が 1 本も無い町には、町の円の外の LoneTownDistanceM の所（世界の中心の向き）へ 1 群れ。
	// - 点は歩ける升目へ寄せ、どの町の円からも TownClearanceM 以上離れ、近い方の町の広場から歩いて行ける所だけに置く。
	// - 段の無い町・敵の無い段・置けない点は飛ばして Skipped に理由を残す。
	// - 敵の種類と数は、接続の ID と点の番号から決める（くじを使わず、同じ入力ならいつも同じ）。
	// 宝箱を置く道具（EvsChestPlacement）と分け合う小道具。
	// 折れ線の長さの割合 T（0〜1）の点。
	EVSWORLDCORE_API FVector2D PointAlong(const TArray<FVector2D>& Points, double T);
	// どの町の円からも ClearanceM 以上離れているか。
	EVSWORLDCORE_API bool ClearOfTowns(const FEvsWorldDoc& Doc, const FVector2D& P, double ClearanceM);
	// 町から歩いて行けるかを確かめる点（計画の広場の中心。無ければ町の中心）。
	EVSWORLDCORE_API FVector2D TownAnchor(const FEvsWalkGrid& Grid, const FEvsTownDef& Town);

	EVSWORLDCORE_API FEvsEnemyPlacementResult Place(const FEvsWorldDoc& Doc, const FEvsGenPlan& Plan, const FEvsWalkGrid& Grid, const FEvsEnemyPlacementRules& Rules);
}
