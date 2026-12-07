#pragma once

#include "CoreMinimal.h"
#include "EvsDungeon.h"

// ダンジョンの並びを、エンジンの WFC（決まりに沿って部品を並べる作り方。Wave Function Collapse プラグイン）で作る（利用者の決定 2026-12-08）。
// 部品は 8m のマス 1 つで、上下左右の 4 辺それぞれが「開いている（隣へ歩ける）」か「閉じている」かを持つ 16 種類。
// 隣り合う辺は開き方が同じでなければならず、歩けるマスどうしが閉じた辺で接することは許さない（壁のマスとだけ閉じた辺で接する）。
// こうすると、並びをマス目の文字（EvsDungeon）に写しても、つながり方が変わらない。外周は壁に固定し、入口と出口のマスも先に固定する。
// WFC だけでは入口から出口へ届く保証が無いので、EvsDungeon::Check で確かめ、通らなければ種を変えて作り直す（回数に上限）。
namespace EvsDungeonWfc
{
	// 作り方の版。部品・重み・固定の決まりを変えたら上げる（同じ種でも別の並びになるため）。
	inline constexpr int32 GeneratorVersion = 1;

	struct FParams
	{
		FString Id;
		int32 Width = 13;
		int32 Height = 13;
		FIntPoint Entrance = FIntPoint(6, 12);	// 外の縁のマス
		FIntPoint Exit = FIntPoint(6, 1);	// 内側のマス（いのりの輪の円などを置く）
		FVector2D OriginM = FVector2D::ZeroVector;
		double CellM = 8.0;
	};

	// 1 つの種で WFC を 1 回解く。矛盾で止まったら false。出来た並びは Check をまだ通していない。
	bool SolveOnce(const FParams& Params, int32 Seed, FEvsDungeonLayout& OutLayout, FString& OutError);

	// 種 StartSeed から順に解き、Check が通った最初の並びを返す。MaxTries 回で通らなければ false と最後の理由。
	bool Generate(const FParams& Params, int32 StartSeed, int32 MaxTries, FEvsDungeonLayout& OutLayout, int32& OutTries, TArray<FString>& OutErrors);
}
