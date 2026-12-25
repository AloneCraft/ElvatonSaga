#pragma once

#include "CoreMinimal.h"
#include "EvsDungeon.h"

// ダンジョンの並びを、エンジンの WFC（決まりに沿って部品を並べる作り方。Wave Function Collapse プラグイン）で作る（利用者の決定 2026-12-08）。
// WFC が並べる部品は 4×4 マス（1 マス 8m、部品 1 つで 32m 四方）のかたまりで、次の 3 つの仲間がある。
// - 部屋：3×3 マスの床（24m 四方）。東と南の 1 列は壁で、その辺を開くときは壁の中ほどに戸口（通路のマス）を開ける。
// - 通路：まん中のマスから、開いた辺へ向かって道が伸びる（行き止まり・まっすぐ・角・T 字・十字）。
// - 岩：すべて壁。
// 部品の辺は「開いている」か「閉じている」かを持ち、隣り合う辺は開き方が同じでなければならない。部屋どうしは必ず壁と戸口で分かれる。
// 外周の 1 周には岩の部品を固定し、入口の下だけは北へ開いた通路の部品を固定する（その上の部品が南へ開き、外の縁に入口ができる）。
// 出口は、入口から歩いていちばん遠い 1 階の部屋のまん中に置く（必ず届く）。入口から届かない床は壁で埋める。部屋が MinRooms 未満なら作り直す。
namespace EvsDungeonWfc
{
	// 作り方の版。部品・重み・固定・出口の選び方を変えたら上げる（同じ種でも別の並びになり、部屋の番号がずれるので、中身を書く側へ知らせる）。
	inline constexpr int32 GeneratorVersion = 1;
	inline constexpr int32 GeneratorVersion2 = 2;	// 2 階以上の作り方の版（1 階だけの並びは、版 1 のまま 1 文字も変わらない）
	inline constexpr int32 ModuleCells = 4;	// 部品 1 つの一辺のマスの数

	struct FParams
	{
		FString Id;	// 入口の ID
		int32 ModulesX = 4;	// 部品の数（東西）。並びの幅は 4×ModulesX＋1 マス
		int32 ModulesY = 4;	// 部品の数（南北）。並びの高さは 4×ModulesY＋1 マス
		int32 EntranceModuleX = 1;	// 入口のある、いちばん南の列の部品の位置（西から 0）
		int32 MinRooms = 3;	// 入口から届く部屋の数の下限（1 階で数える）
		int32 Floors = 1;	// 階の数（DEC-377）。2 以上なら、階段の部品（下の階と上の階で 1 組）も並べる
		FVector2D OriginM = FVector2D::ZeroVector;
		double CellM = 8.0;
		// 部品の重み：岩、部屋（辺の開き方 15 通りの合計）、通路（15 通りの合計）。
		// 5 通りを 20 回ずつ比べ、作り直しがいちばん少なく（平均 1.8 回）、部屋がいちばん多い（平均 4.2）組にした。
		float RockWeight = 0.20f;
		float RoomWeight = 0.40f;
		float CorridorWeight = 0.40f;
		float StairWeight = 0.10f;	// 階段（向き 4 通りの合計。Floors が 2 以上のときだけ使う）【仮】
	};

	// 1 つの種で WFC を 1 回解く。行き詰まったら、または部屋が足りなければ false と理由。
	bool SolveOnce(const FParams& Params, int32 Seed, FEvsDungeonLayout& OutLayout, FString& OutError);

	// 種 StartSeed から順に解き、成り立った（EvsDungeon::Check が通る）最初の並びを返す。MaxTries 回で通らなければ false と最後の理由。
	bool Generate(const FParams& Params, int32 StartSeed, int32 MaxTries, FEvsDungeonLayout& OutLayout, int32& OutTries, TArray<FString>& OutErrors);
}
