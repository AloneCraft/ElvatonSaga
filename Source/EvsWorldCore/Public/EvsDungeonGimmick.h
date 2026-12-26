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

// 氷の橋（手引き 53 の 4 節。DEC-229・473・484）：データは鍵穴（lock）のままで、使う品がアイスドールのもの。
// ふだんは深い谷で通れない。隣のマスでアイスドールを 1 つ使うと、小人が橋を組む。渡り終えると、後ろで崩れて元の谷に戻る。
// 開いた印は残さない。ダンジョンを出ても谷に戻る。
namespace EvsIceBridge
{
	inline constexpr const TCHAR* ItemId = TEXT("key_ice_doll");
	inline constexpr double BuildSec = 3.0;		// 組み終わるまで（秒）【仮】
	inline constexpr int32 PastCells = 2;		// 橋のマスからこれだけ先へ進むと「渡り終えた」

	enum class EPhase : uint8 { Broken, Building, Whole };
	enum class EEvent : uint8
	{
		None,
		NeedItem,	// 谷の手前に来たが、アイスドールが無い（離れるまで 1 度だけ）
		UseItem,	// アイスドールを 1 つ減らし、組み始める
		Opened,		// 組み終わった：通れる
		Collapsed,	// 渡り終えた：また通れない
	};
	struct FState
	{
		EPhase Phase = EPhase::Broken;
		FIntPoint Dir = FIntPoint(0, 0);	// 組み始めた側から橋のマスへの向き
		double BuildStartSec = 0.0;
		bool bStepped = false;	// 組み終わったあと、橋のマスにのった
		bool bToldNeed = false;
	};

	EVSWORLDCORE_API bool IsBridge(const FEvsWorldGimmick& Gimmick);
	// 主人公がダンジョンの中にいる間、続けて呼ぶ。HeldCount は持っているアイスドールの数。UseItem を返したら、呼んだ側が 1 つ減らす。
	EVSWORLDCORE_API EEvent Step(FState& State, const FEvsWorldGimmick& Bridge, const FIntPoint& HeroCell, int32 HeldCount, double NowSec);
	// 使った人形を、手前の箱へ戻すか。人形を持たず、橋が無いと先へ行けないとき（横の扉がまだ開いていない）に真。主人公が外にいる間だけ使う。
	EVSWORLDCORE_API bool ItemGoesBack(const FEvsDungeonLayout& Layout, const TArray<FEvsWorldGimmick>& Gimmicks, const TSet<FString>& OpenIds, int32 HeldCount);

	// 見せ方。橋は、組み始めた側から順に Rows 列で組む。
	inline constexpr int32 Rows = 8;
	inline constexpr double FallSec = 1.8;		// 全部の列が見えなくなるまで（秒）
	// 組んでいる途中の Row 列目の出来具合（0 まだ無い〜1 はまった）。Progress は 0〜1。
	EVSWORLDCORE_API double RowPlaced(double Progress, int32 Row);
	// 崩れ始めてから Sec 秒後に、Row 列目が落ちた深さ（cm）。始めの列から順に落ちる。
	EVSWORLDCORE_API double RowDropCm(double Sec, int32 Row);

	// 橋のマスに置く板の向き。渡る道の向き（世界の XY で長さ 1）を前にして、両端の地面の高さに合わせて傾け、途中の地面が板の上に出ないだけ持ち上げる。
	struct FPose
	{
		FVector CenterCm = FVector::ZeroVector;
		double PitchDeg = 0.0;
		double YawDeg = 0.0;
	};
	EVSWORLDCORE_API FPose MakePose(const FVector2D& CenterCm, const FVector2D& Along, double CellCm, TFunctionRef<double(double XCm, double YCm)> GroundZ);
	// 並びのマスの差（列, 行）を、世界の XY の向きにする（行が増えるのは南 -X、列が増えるのは東 +Y）。
	EVSWORLDCORE_API FVector2D WorldDir(const FIntPoint& CellDir);
}
