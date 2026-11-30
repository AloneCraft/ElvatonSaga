#pragma once

#include "CoreMinimal.h"
#include "EvsWorldDoc.h"
#include "EvsWorldGen.h"

// 歩行格子（実装仕様 M1_レベルエディター/03_生成規則.md「G8 歩行格子」）。
// 検査 CHK-09（町の広場どうし・建物の扉から広場への到達）と修正候補の探索に使う。UE のナビメッシュとは別に、生成コアだけで判定する。
//
// 作り方（仕様どおり）：
//   - 升目は 1m。作る範囲は、各町の「半径 + 60m」の円と、街道の中心線から 30m 以内。
//   - 歩ける升目：隣との高低差から求めた勾配が 58% 以下、川の水面下でない、建物の底面に重ならない。
//   - 幅の確保：歩ける升目を 1 升目縮める（4 近傍。上下左右のどれかが歩けない升目は歩けないとみなす）。
//   - 建物の屋内は建物ごとに「部屋の点」とし、扉の外側の基準点に近い升目と 1 本の辺で結ぶ。橋は両端の升目を 1 本の辺で結ぶ。
//   - 升目の移動は 4 近傍。到達の判定は、升目の連結成分に辺を合わせた連結成分の一致で行う（作った時に 1 度だけ求める）。
// 【暫定】扉の外側の基準点・橋の両端・町の広場の点は、縮めた後の升目に載らないことがある（壁や岸の隣の升目は縮めると消える）。
//   その場合は近くの歩ける升目へ寄せてから結ぶ（部屋 3 升目・橋 4 升目・広場 8 升目まで）。寄せ先が無ければ結ばない。
// 升目は 64x64 の板に分けて、範囲に入る板だけを持つ（8km の世界でも密な表は作らない）。結果は入力だけで決まる。
struct EVSWORLDCORE_API FEvsWalkGrid
{
	// 板（64x64 升目）。直接触らない。
	struct FTile
	{
		int32 TX = 0;
		int32 TY = 0;
		TArray<uint8> Flags;	// 升目ごとの印（Private/EvsWalkGrid.cpp）
		TArray<int32> Label;	// 歩ける升目の連結成分の番号（0 は歩けない）
	};

	// 建物の部屋の点。
	struct FRoom
	{
		FString BuildingId;
		FString TownId;
		FVector2D DoorOutsideM = FVector2D::ZeroVector;	// 扉の外側の基準点
		bool bLinked = false;	// 扉の外の升目と結べたか
		int32 Label = 0;
	};

	TArray<FTile> Tiles;
	TMap<int64, int32> TileIndex;	// 板の座標 → Tiles の番号
	TArray<int32> ComponentRoot;	// 成分の番号 → 辺を合わせた後の代表の番号
	TArray<FRoom> Rooms;
	TMap<FString, int32> RoomIndex;	// 建物の ID → Rooms の番号
	TArray<FString> UnlinkedBridgeIds;	// 両端のどちらかが歩ける升目へ寄せられず、辺を作れなかった橋
	TMap<FString, FVector2D> PlazaCenters;	// 町の ID → 計画の広場（G4）の中心。CHK-09 の「広場」の点に使う
	int32 CoveredCellCount = 0;
	int32 WalkableCellCount = 0;

	// その点の升目が歩けるか（範囲外は false）。
	bool IsWalkable(FVector2D PointM) const;
	// その点の升目の連結成分（辺を合わせた後）。歩けなければ -1。
	int32 ComponentAt(FVector2D PointM) const;
	// 2 点の升目がどちらも歩けて、同じ連結成分にあるか。
	bool Reachable(FVector2D FromM, FVector2D ToM) const;
	// 建物の部屋から、その点の升目へ行けるか。部屋が扉の外の升目と結べていなければ false。
	bool RoomReachable(const FString& BuildingId, FVector2D FromM) const;
	// 点に最も近い歩ける升目の中心を探す（RadiusCells 升目まで。同じ距離なら y、x の小さい方）。
	bool FindNearestWalkable(FVector2D PointM, int32 RadiusCells, FVector2D& OutCenterM) const;

	// ---- 内部用 ----
	int32 FindTileIndex(int32 TX, int32 TY) const;
	uint8 FlagsAtCell(int32 IX, int32 IY) const;
	int32 ComponentAtCell(int32 IX, int32 IY) const;
};

namespace EvsWalkGrid
{
	inline constexpr double CellSizeM = 1.0;
	inline constexpr double MaxSlope = 0.58;			// 勾配の上限（約 30 度）
	inline constexpr double TownMarginM = 60.0;			// 町の円の外へ広げる幅
	inline constexpr double HighwayCorridorM = 30.0;	// 街道の中心線から片側
	inline constexpr double DoorOutsideM = 1.0;			// 扉の外側の基準点（扉の面から外へ）
	inline constexpr int32 RoomSnapCells = 3;
	inline constexpr int32 BridgeSnapCells = 4;
	inline constexpr int32 PlazaSnapCells = 8;

	// 歩行格子を作る。高さは基本地形 + 川 + 町のならし（FEvsGenTerrain）。
	EVSWORLDCORE_API FEvsWalkGrid BuildWalkGrid(const FEvsWorldDoc& Doc, const FEvsGenPlan& Plan, const FEvsGenTerrain& Terrain);
	// 高さの計算を直接渡す版（地形を作らずに試すため）。BuildWalkGrid はこれを呼ぶ。
	EVSWORLDCORE_API FEvsWalkGrid BuildWalkGridWithHeight(const FEvsWorldDoc& Doc, const FEvsGenPlan& Plan, TFunctionRef<double(double, double)> HeightM);

	// ---- CHK-09 向けの確認 ----
	// ① 接続のある町の広場どうしが行き来できない接続の ID（接続の順）。町が見つからない・広場が歩けない場合も含む。
	EVSWORLDCORE_API TArray<FString> FindUnreachableConnections(const FEvsWorldDoc& Doc, const FEvsWalkGrid& Grid);
	// ② 扉の外側の基準点から、その町の広場へ行けない建物の ID（計画の建物の順）。
	EVSWORLDCORE_API TArray<FString> FindUnreachableRooms(const FEvsWorldDoc& Doc, const FEvsWalkGrid& Grid);
	// 町の広場が行き来できる町のまとまり（町の順。広場が歩けない町は 1 つだけの組になる）。1 組なら、すべての町が互いに行ける。
	EVSWORLDCORE_API TArray<TArray<FString>> GroupTownsByReachability(const FEvsWorldDoc& Doc, const FEvsWalkGrid& Grid);
}
