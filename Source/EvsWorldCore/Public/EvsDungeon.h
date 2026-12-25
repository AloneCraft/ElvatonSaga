#pragma once

#include "CoreMinimal.h"
#include "EvsDungeon.generated.h"

// ダンジョンの並び（仕様書 04.09・22.08、利用者の決定 2026-12-08）：レベルエディターで WFC（決まりに沿って部品を並べる作り方）を使って作り、
// 結果をこのデータとして保存する。ゲームはこのデータを読んで、仮の箱で壁と床を組み立てる。1 階だけで、1 マスは 8m 四方。
// 世界の向きは +X が北・+Y が東（M1-01）。行 0 が北の端、列 0 が西の端で、マス（列 c・行 r）の中心は OriginM ＋（−(r＋0.5)×CellM, (c＋0.5)×CellM）。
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
	// 両口のダンジョンで、外の口から入ったときに立つマス（DEC-437）：最初の出口のマスの隣の、歩けるマス。南・北・東・西の順に見る。
	// 出口・入口のマスには立たない（入った直後に、また外へ出ないため）。無ければ false。
	EVSWORLDCORE_API bool FindMouthCell(const FEvsDungeonLayout& Layout, FIntPoint& OutCell);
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

	// 部屋：部屋の床（'.'）と出口（'X'）が上下左右でつながったまとまり。宝箱・敵・ボスを置く場所の候補。
	// 何をどの部屋に置くかは、このデータでは持たない（GameData の別のファイルが、部屋の番号で指す）。
	struct FSpot
	{
		int32 Number = 0;	// 部屋の番号。1 から、入口から近い順（= 入口から何番目の部屋）
		FIntPoint Center = FIntPoint::ZeroValue;	// 中心のマス：まとまりの重心にいちばん近いマス（同じなら行、列の小さい方）
		int32 Size = 0;	// 広さ（マスの数）
		int32 Distance = 0;	// 入口から歩く距離（マスの数）。部屋のマスのうち、いちばん近いもの
		bool bDeadEnd = false;	// 行き止まり：部屋の外へつながる口（隣の通路・入口のマス）が 1 つ以下
		bool bBossCandidate = false;	// ボスの部屋の候補：大きい部屋（BossMinSize マス以上）のうち、出口から歩いていちばん近いもの。1 つだけ
	};
	inline constexpr int32 BossMinSize = 4;
	// 置ける場所の一覧。入口から届く部屋だけを、入口から近い順（同じなら中心の行、列の順）に並べる。同じ並びからは必ず同じ結果。
	// 番号の付け方を変えると、中身の指し先が壊れる。変えるときは GeneratorVersion を上げ、中身を書く側へ知らせる。
	EVSWORLDCORE_API TArray<FSpot> Spots(const FEvsDungeonLayout& Layout);

	// 世界の位置（m。+X が北・+Y が東）とマスの換算。
	EVSWORLDCORE_API FVector2D CellCenterM(const FEvsDungeonLayout& Layout, const FIntPoint& Cell);
	// 世界の位置を含むマス。範囲の外でも、そのまま続けたマスの番号を返す（CellAt で壁になる）。
	EVSWORLDCORE_API FIntPoint CellAtM(const FEvsDungeonLayout& Layout, const FVector2D& PosM);
	// 入口のマスの中心が EntranceM に来るように OriginM を決める。入口が無ければ何もしない（false）。
	EVSWORLDCORE_API bool PlaceEntranceAt(FEvsDungeonLayout& Layout, const FVector2D& EntranceM);
	// 並び全体の範囲（長方形）の中心と、半分の大きさ（m。X は南北、Y は東西）。
	EVSWORLDCORE_API FVector2D BoundsCenterM(const FEvsDungeonLayout& Layout);
	EVSWORLDCORE_API FVector2D BoundsHalfSizeM(const FEvsDungeonLayout& Layout);

	// 洞窟の中の道（利用者の決定 2026-12-08「洞窟だけ道をたどる」）：仲間と敵が壁を通り抜けないよう、8m のマス目で道を探す。
	// 範囲（並び全体の長方形）の内か外かは、マスが並びの中かで決める。
	EVSWORLDCORE_API bool ContainsM(const FEvsDungeonLayout& Layout, const FVector2D& PosM);
	// FromM から GoalM へ向かうとき、いま目指す点（m）。洞窟と関係ない動き（両方とも外）は GoalM のまま。
	// 中どうし：歩けるマスを上下左右にたどる最短の道の、次のマスのまん中（同じマスなら GoalM）。
	// 中から外：入口のマスへ向かい、入口に着いたら入口の 1 マス外へ。外から中：入口の 1 マス外へ向かい、そこからは入口のマス。
	// 目指すマスが壁なら、そこにいちばん近い歩けるマス（同じ近さなら行・列の小さい方）。道が無ければ GoalM のまま（壁で止まる）。
	EVSWORLDCORE_API FVector2D NextWaypointM(const FEvsDungeonLayout& Layout, const FVector2D& FromM, const FVector2D& GoalM);
	// FromM から ToM へ動くとき、壁のマスへ入るなら、入らない向きの分だけ動く（X だけ・Y だけの順に試し、どちらも入るなら動かない）。
	EVSWORLDCORE_API FVector2D ClampMoveM(const FEvsDungeonLayout& Layout, const FVector2D& FromM, const FVector2D& ToM);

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
