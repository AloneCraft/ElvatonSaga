#pragma once

#include "CoreMinimal.h"
#include "EvsDungeon.h"
#include "EvsWorldDoc.h"

// ダンジョンの仕掛け（DEC-309・310）：扉・スイッチ・鍵穴。並びの文字の行は変えず、遊ぶときの並び（RuntimeLayout）で
// 閉じた扉と鍵穴のマスを壁（'#'）にする。開いた扉は通路（'+'）に戻る。移動と道探しは、この並びを渡すだけで扉を壁として扱う。
namespace EvsDungeonGimmick
{
	inline constexpr const TCHAR* Door = TEXT("door");
	inline constexpr const TCHAR* Switch = TEXT("switch");
	inline constexpr const TCHAR* Lock = TEXT("lock");
	inline constexpr const TCHAR* Rock = TEXT("rock");		// 押す岩：部屋のマスに置く。押すと 1 マス動く。動かすまでは壁と同じ（DEC-312）
	inline constexpr const TCHAR* Plate = TEXT("plate");	// 板：部屋のマス。岩がのると Target の扉が開く
	inline constexpr const TCHAR* Secret = TEXT("secret");	// 隠し扉：通路のマス。ふつうの壁に見える。Item を持って調べると開く（減らない）。スルーの間は通り抜けられる（DEC-346(14)・347(11)）

	// 岩の置き場所（RockAt。無ければ始めの場所）のマスも壁にする。
	// 閉じている扉・鍵穴のマスを '#' にした並びを返す。OpenIds に入っている Id の扉・鍵穴は、そのまま通路。
	EVSWORLDCORE_API FEvsDungeonLayout RuntimeLayout(const FEvsDungeonLayout& Layout, const TArray<FEvsWorldGimmick>& Gimmicks, const TSet<FString>& OpenIds, const TMap<FString, FIntPoint>* RockAt = nullptr);
	// 岩の置き場所の始め：岩の Id → マス。
	EVSWORLDCORE_API TMap<FString, FIntPoint> InitialRocks(const TArray<FEvsWorldGimmick>& Gimmicks);

	// 形の検査：種類が決まったどれか、Id が重ならない、扉・鍵穴・隠し扉は通路 '+'、スイッチは部屋 '.' か通路、
	// 同じマスに 2 つ置かない、スイッチの Target が扉、鍵穴と隠し扉には Item がある。
	EVSWORLDCORE_API bool Validate(const FEvsDungeonLayout& Layout, const TArray<FEvsWorldGimmick>& Gimmicks, TArray<FString>& OutErrors);

	// 解ける並びか：入口から始めて、届くスイッチを踏んで扉を開け、持ち物の鍵（HeldItems）で鍵穴を開けることを繰り返して、すべての出口へ届く。
	// 届かないスイッチが開ける扉は開かない（スイッチが自分の扉の向こうにあると、詰む）。
	// 隠し扉は開かないものとして数える（出口への道に置くと断る。寄り道の枝だけに置ける）。
	EVSWORLDCORE_API bool Solvable(const FEvsDungeonLayout& Layout, const TArray<FEvsWorldGimmick>& Gimmicks, const TSet<FString>& HeldItems);

	// 並びに仕掛けを 1 組置く（DEC-310）。Mode は "switch"（スイッチと扉）か "lock"（鍵穴と、扉の手前の宝箱に入れる鍵）。
	// 扉は「それを塞ぐと出口へ届かなくなる通路のマス」から選び、スイッチ・鍵は扉の手前（入口から届く側）の部屋のマスに置く。
	// Avoid は宝箱・敵の群れの中心のマス（そこには置かない）。Salt は選び方の種（同じ並びと種なら同じ結果）。
	// 置けなければ false（OutWhy に理由）。lock のとき OutKeyCell に鍵の宝箱のマスを返す。
	EVSWORLDCORE_API bool AutoPlace(const FEvsDungeonLayout& Layout, const FString& Mode, const FString& Salt, const TSet<FIntPoint>& Avoid,
		TArray<FEvsWorldGimmick>& OutGimmicks, FIntPoint& OutKeyCell, FString& OutWhy);

	// 入口の近くに「関門」の鍵穴を 1 つ足す（DEC-313）。Item の持ち物（王のゆるしの鍵など）を持って隣に立つと開く。
	// 塞ぐと出口へ届かなくなる通路のうち、入口にいちばん近いものを選ぶ（同じ近さなら種で選ぶ）。Existing の仕掛けのマスは避ける。
	EVSWORLDCORE_API bool PlaceGate(const FEvsDungeonLayout& Layout, const TArray<FEvsWorldGimmick>& Existing, const FString& Item, const FString& Salt,
		FEvsWorldGimmick& OutGate, FString& OutWhy);

	// そのマスの仕掛け（無ければ nullptr）。
	EVSWORLDCORE_API const FEvsWorldGimmick* FindAt(const TArray<FEvsWorldGimmick>& Gimmicks, int32 Col, int32 Row);
}
