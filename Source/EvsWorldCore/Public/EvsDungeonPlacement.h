#pragma once

#include "CoreMinimal.h"
#include "EvsDungeon.h"
#include "EvsWorldDoc.h"
#include "EvsWorldGen.h"
#include "EvsEnemyPlacement.h"
#include "EvsChestPlacement.h"

// 世界のダンジョンを置く（段階4 の 3 番目。DEC-290）。
// 置く所と中身の案は GameData/world_dungeon_plan.json に書き、ここではその表と、エディターが WFC で作った並びから、
// 置き場所（入口の位置）と中の宝箱・敵の群れを決めるだけにする。結果は入力だけで決まる（くじを使わない）。

// 場所を決めて足す関門の鍵穴 1 つ（DEC-358(8) のラゴン神殿の奥の扉など）。
struct EVSWORLDCORE_API FEvsDungeonGateSpot
{
	FString Item;	// 使う持ち物の ID
	FIntPoint Cell = FIntPoint(0, 0);	// 並びのマス（列・行。1 階の通路）
};

// ダンジョン 1 つの案。
struct EVSWORLDCORE_API FEvsDungeonPlanEntry
{
	FString Key;				// 並びの ID にも使う名前（英字）
	FString Name;				// 画面に出す名前
	FString Kind = TEXT("cave");	// "cave" か "tower"
	int32 Tier = 1;				// 敵と宝の段
	FVector2D AtM = FVector2D::ZeroVector;	// 入口を置きたい点（原作の地図の札から見積もった点）
	FString Where;				// 置き場所の説明（記録用）
	bool bHasExitTo = false;	// 出口の先を持つか（"exitTo": {"x": 北, "y": 東}。DEC-333。坑道）
	FVector2D ExitToM = FVector2D::ZeroVector;	// 出口のマスに立ったとき出る世界の点（m）
	bool bEnterFromExit = false;	// 出口の先の口からも入れるか（"enterFromExit": true。DEC-413(2)）。出口の先があるときだけ使える
	int32 Modules = 4;			// WFC の部品の数（東西・南北とも）
	int32 Floors = 1;			// 階の数（"floors"。DEC-377）。2 以上なら、階段でつながった多階建てを作る
	TArray<TArray<FEvsWorldChestItem>> Equipment;	// 決まった中身の宝箱（1 つが 1 つの宝箱）
	int32 ExtraChests = 1;		// 消耗品の宝箱の数（中身は宝箱の表の段から選ぶ）
	bool bPeaceful = false;		// 敵の群れを置かない（平和な城の 2 階など。"peaceful": true。DEC-306）
	FString Gate;				// 入口の近くの関門の鍵（持ち物の ID。"gate"）。空なら無し（DEC-313）
	TArray<FEvsDungeonGateSpot> ExtraGates;	// 2 つ目からの関門（"extraGates": [{"item": 品, "col": 列, "row": 行}]）。マスは並びを見て書く
	FString Gimmick;			// 仕掛け："switch"（スイッチと扉）・"lock"（鍵穴と鍵の宝箱）。空なら無し（DEC-310）
	bool bSpring = false;		// 中にいずみ（原作の命の泉）があるか（"spring": true。DEC-298）
	// 説明書の地形（DEC-327）。マスは並びの列（col）と行（row）。並びは置き直さないので、表に直に書く。
	TArray<FIntPoint> Lava;		// 溶岩の川（ラゴンの血）のマス。床のまま歩けるが、サラマンダのかわが無いと体力が減る（"lava"）
	TArray<FIntPoint> UnderLake;	// 地底湖のマス。入れない水面（景色）。床のマスを、歩くときは壁として扱う（"underLake"）
};

// 置き方の表。
struct EVSWORLDCORE_API FEvsDungeonPlacementRules
{
	TArray<FEvsDungeonPlanEntry> Dungeons;
	double SearchRadiusM = 500.0;	// AtM からこの距離の内で探す
	double SearchStepM = 16.0;		// 探す点の間隔
	double TownClearanceM = 40.0;	// 並び全体を、町の円の外へこれだけ離す
	double RoadClearanceM = 12.0;	// 街道の帯の縁から、並び全体をこれだけ離す
	double GapM = 32.0;				// ダンジョンどうしのすき間
	double MaxReliefM = 40.0;		// 並びの中の地面の高さの差の上限（急な山の斜面を避ける）
	double SeaMarginM = 2.0;		// 並びの中のどこも、海の高さよりこれだけ上
	TArray<FString> CaveTypes;		// 洞窟（Kind が cave）でだけ足す敵
	int32 MaxGroups = 3;			// 1 つのダンジョンの敵の群れの上限
	int32 GroupMaxCount = 4;		// 1 群れの数の上限（部屋が 24m 四方と狭いため）
	double GroupSpreadM = 6.0;

	const FEvsDungeonPlanEntry* Find(const FString& Key) const;
};

struct EVSWORLDCORE_API FEvsDungeonPlacementResult
{
	TArray<FEvsWorldDungeon> Dungeons;		// Id と中の宝箱・群れの Id は空（足すときに世界の通し番号を振る）
	TArray<FEvsEnemyPlacementSkip> Skipped;	// 置けなかったもの（Where は案の Key）
};

namespace EvsDungeonPlacement
{
	// GameData/world_dungeon_plan.json の置き場。
	EVSWORLDCORE_API FString DefaultRulesPath();
	// 表の gimmick（"switch"・"lock"）のとおり、ダンジョンに仕掛けを置く（宝箱と群れを置いたあとに呼ぶ。lock のときは、扉の手前に鍵の宝箱を 1 つ足す）。DEC-310。
	// 表の gate のとおり、入口の近くに関門の鍵穴を足す。すでにある仕掛けは残す。足せたら true。
	EVSWORLDCORE_API bool PlaceGate(FEvsWorldDungeon& Dungeon, const FEvsDungeonPlanEntry& Entry, TArray<FEvsEnemyPlacementSkip>& OutSkipped);
	// 表の extraGates のとおり、決まったマスに関門の鍵穴を足す。Id は表の順に gate2・gate3…。すでにある仕掛けは残す。足した数を返す。
	// 1 階の通路でない・ほかの物と重なる・塞いでも奥の部屋が切り離されない（守る物が無い）・出口まで解けなくなるマスには置かず、理由を残す。
	EVSWORLDCORE_API int32 PlaceExtraGates(FEvsWorldDungeon& Dungeon, const FEvsDungeonPlanEntry& Entry, TArray<FEvsEnemyPlacementSkip>& OutSkipped);
	EVSWORLDCORE_API void PlaceGimmick(FEvsWorldDungeon& Dungeon, const FEvsDungeonPlanEntry& Entry, TArray<FEvsEnemyPlacementSkip>& OutSkipped);
	EVSWORLDCORE_API bool ReadRules(const FString& Path, FEvsDungeonPlacementRules& OutRules, FString& OutError);
	// 命令の floors= の値を読む。1 以上の整数だけ（数字のほかの字があれば false）。
	EVSWORLDCORE_API bool ParseFloors(const FString& Text, int32& OutFloors);
	EVSWORLDCORE_API bool ParseRules(const FString& JsonText, FEvsDungeonPlacementRules& OutRules, FString& OutError);

	// 並びの位置（OriginM）を、入口が AtM の近くに来て、並び全体が陸にのる所へ決める。
	// AtM から近い順（同じ距離なら X、Y の小さい順）に探す点を試し、次をすべて満たす最初の点を入口にする：
	// 並びのマスの中心がどこも海より SeaMarginM 上・高さの差が MaxReliefM 以下、町の円から TownClearanceM、街道の帯から RoadClearanceM、
	// Taken（置いたダンジョンの長方形）から GapM 離れ、世界の内にある。見つからなければ false と理由。
	EVSWORLDCORE_API bool FindSite(const FEvsWorldDoc& Doc, const FEvsGenPlan& Plan, TFunctionRef<double(double, double)> HeightM, const FEvsDungeonPlacementRules& Rules,
		const FVector2D& AtM, const TArray<FBox2D>& Taken, FEvsDungeonLayout& InOutLayout, FString& OutWhy);

	// 中身を決める（並びは置いた後のもの）。
	// - 宝箱：決まった中身の宝箱を先に、消耗品の宝箱を後に、入口から遠い部屋から順に 1 部屋 1 つ（行き止まりの部屋を先に）。
	//   消耗品は宝箱の表の段の候補から、鍵「dungeon:<Key>:<番号>」で選ぶ。部屋が足りなければ置かず、Skipped に理由を残す。
	// - 敵の群れ：入口にいちばん近い部屋を除き、近い順に MaxGroups まで 1 部屋 1 群れ。種類は段の野の敵（洞窟なら CaveTypes も）から、
	//   数は段の範囲（GroupMaxCount まで）から、鍵「dungeon:<Key>:enemy:<番号>」で選ぶ。
	// 宝箱と群れの位置は部屋の中心のマス（出口のマスなら、隣の部屋の床）の中心。
	EVSWORLDCORE_API void Fill(FEvsWorldDungeon& Dungeon, const FEvsDungeonPlanEntry& Entry, const FEvsDungeonPlacementRules& Rules,
		const FEvsEnemyPlacementRules& EnemyRules, const FEvsChestPlacementRules& ChestRules, TArray<FEvsEnemyPlacementSkip>& OutSkipped);

	// いずみを置く点（世界の m）。宝箱と敵の群れのいない部屋のうち、入口からいちばん遠いもの（同じなら番号の小さい方）の中心のマス。
	// 空いた部屋が無ければ false（並びを置き直さずに、いまの宝箱と群れから決めるので、宝箱の ID は変わらない。DEC-298）。
	EVSWORLDCORE_API bool SpringSpot(const FEvsWorldDungeon& Dungeon, FVector2D& OutM);

	// 説明書の地形のマス（DEC-327）を確かめる。溶岩と地底湖は床のマス（入口・出口・仕掛けのマスでない）で、
	// 地底湖は宝箱と敵の群れの中心のマスに無く、地底湖を壁にしても入口から出口と宝箱へ歩いて着けること。
	EVSWORLDCORE_API bool CheckSpecialCells(const FEvsWorldDungeon& Dungeon, const FEvsDungeonPlanEntry& Entry, TArray<FString>& OutErrors);
	// 地底湖のマスを壁にした並び（歩くときに使う）。
	EVSWORLDCORE_API FEvsDungeonLayout WithLakeWalls(const FEvsDungeonLayout& Layout, const TArray<FIntPoint>& LakeCells);

	// 出口の先の口から入った人が立つマス（列, 行, 階。DEC-413(2)）：出口のマスの隣（北・東・南・西の順）の歩ける所。
	// 出口のマスそのものに立たせると、すぐ外へ出てしまうため。部屋の床を先に選び、宝箱・敵の群れ・溶岩はできるだけ避ける。
	// 仕掛けと地底湖のマスは選ばない。立てる所が無ければ false。
	EVSWORLDCORE_API bool BackEntranceCell(const FEvsWorldDungeon& Dungeon, const TArray<FIntPoint>& LavaCells, const TArray<FIntPoint>& LakeCells, FIntVector& OutCell);

	// 物語の人を立たせる点（世界の m。DEC-324）。"entrance" は入口のマスの中心、"far" は入口からいちばん遠い部屋の中心、
	// "mid" は入口からの距離がいちばん遠い部屋の半分にいちばん近い部屋の中心（同じなら番号の小さい方）、
	// "exit" は出口のマスの中心（DEC-485）。知らない名前・部屋が無ければ false。
	EVSWORLDCORE_API bool TalkerSpot(const FEvsDungeonLayout& Layout, const FString& Spot, FVector2D& OutM);

	// 表の順に、並び（Key → WFC で作った並び。OriginM はどこでもよい）を置き、中身を決める。並びの無い案は飛ばす。
	EVSWORLDCORE_API FEvsDungeonPlacementResult Place(const FEvsWorldDoc& Doc, const FEvsGenPlan& Plan, TFunctionRef<double(double, double)> HeightM,
		const FEvsDungeonPlacementRules& Rules, const FEvsEnemyPlacementRules& EnemyRules, const FEvsChestPlacementRules& ChestRules,
		const TMap<FString, FEvsDungeonLayout>& Layouts, const TArray<FBox2D>& InitialTaken = TArray<FBox2D>());
	// InitialTaken：すでに置いてあるダンジョンの長方形。足すだけのとき（placeDungeons の only）、これらからも GapM 離す（DEC-306）。
}
