#pragma once

#include "CoreMinimal.h"
#include "EvsDungeon.generated.h"

// ダンジョンの並び（仕様書 04.09・22.08、利用者の決定 2026-12-08）：レベルエディターで WFC（決まりに沿って部品を並べる作り方）を使って作り、
// 結果をこのデータとして保存する。ゲームはこのデータを読んで、仮の箱で壁と床を組み立てる。1 階だけで、1 マスは 8m 四方。
// マスは 1 文字で、行（北から南）ごとに並べる：'#' 壁、'.' 部屋の床、'+' 通路、'E' 入口、'X' 出口（いのりの輪の円など）。
USTRUCT()
struct EVSWORLDCORE_API FEvsDungeonLayout
{
	GENERATED_BODY()

	UPROPERTY() FString Id;
	UPROPERTY() int32 Width = 0;
	UPROPERTY() int32 Height = 0;
	UPROPERTY() double CellM = 8.0;
	UPROPERTY() FVector2D OriginM = FVector2D::ZeroVector;	// 北西の角の世界の位置（m）
	UPROPERTY() int32 Seed = 0;	// WFC に渡した種
	UPROPERTY() int32 GeneratorVersion = 1;	// 作り方の版（変えたら、同じ種でも別の結果として扱う）
	UPROPERTY() TArray<FString> Rows;
};

namespace EvsDungeon
{
	inline constexpr TCHAR Wall = TEXT('#');
	inline constexpr TCHAR Room = TEXT('.');
	inline constexpr TCHAR Corridor = TEXT('+');
	inline constexpr TCHAR Entrance = TEXT('E');
	inline constexpr TCHAR Exit = TEXT('X');

	// マス（列 X・行 Y）の文字。範囲の外は壁。
	EVSWORLDCORE_API TCHAR CellAt(const FEvsDungeonLayout& Layout, int32 X, int32 Y);
	// 歩けるマスか（壁以外）。
	EVSWORLDCORE_API bool IsWalkable(TCHAR Cell);
	// その文字のマスの位置をすべて（行の順、左から）。
	EVSWORLDCORE_API TArray<FIntPoint> FindCells(const FEvsDungeonLayout& Layout, TCHAR Cell);
	// From から歩けるマスをたどって届くマス（上下左右の 4 方向）。From が歩けなければ空。
	EVSWORLDCORE_API TSet<FIntPoint> Reachable(const FEvsDungeonLayout& Layout, const FIntPoint& From);

	struct FCheck
	{
		bool bOk = false;
		int32 UnreachableWalkable = 0;	// 入口から届かない歩けるマスの数（行き止まりの小部屋。0 が望ましいが、成り立たなくはない）
		TArray<FString> Errors;	// 成り立たない理由（形・入口・出口・届かない出口）
	};
	// 成り立つか：行の数と長さが大きさと合う、使える文字だけ、入口がちょうど 1 つで外の縁にある、出口が 1 つ以上、入口からすべての出口へ届く。
	EVSWORLDCORE_API FCheck Check(const FEvsDungeonLayout& Layout);

	// 中身（大きさ・マスの大きさ・位置・種・版・行）から作る指紋。同じ入力から同じ並びができたかを比べる。
	EVSWORLDCORE_API FString Hash(const FEvsDungeonLayout& Layout);

	// 作り直しの上限つきで並びを作る：Generate(種, 出来た並び) を種 StartSeed, StartSeed+1, … で呼び、Check が通った最初の並びを返す。
	// MaxTries 回で通らなければ false（最後の理由を OutErrors に入れる）。WFC が矛盾で止まったときは Generate が false を返す。
	EVSWORLDCORE_API bool GenerateChecked(TFunctionRef<bool(int32 Seed, FEvsDungeonLayout& Out)> Generate, int32 StartSeed, int32 MaxTries,
		FEvsDungeonLayout& OutLayout, int32& OutTries, TArray<FString>& OutErrors);

	// JSON の読み書き。読めなければ false と理由。
	EVSWORLDCORE_API bool ToJson(const FEvsDungeonLayout& Layout, FString& OutJson);
	EVSWORLDCORE_API bool FromJson(const FString& Json, FEvsDungeonLayout& OutLayout, FString& OutError);
}
