#pragma once

#include "CoreMinimal.h"
#include "EvsWorldDoc.h"
#include "EvsWorldGen.h"

// 植生（G9。実装仕様 M1_レベルエディター/03_生成規則.md「G9 植生」）と、植生の干渉の検査（CHK-11）の規則。
// 純粋な計算だけで、ワールドには触れない。
//   - 木は 6m 升目、低木は 3m 升目。升目 (i, j) ごとに Hash(世界の種, "tree" か "shrub", i, j) だけで決まる。
//     だから、汚れたタイルだけを作り直しても周りと矛盾しない。
//   - 結果は 256m のタイルごとに持つ。タイルは、実際の位置（升目の中の位置）で決める。
// 【暫定】地図画像から作った世界（森の楕円を持たない）の森：分類が Forest の点を「密度 0.8」の森として扱う
//   （仕様に決まりが無いため）。縁のなじませは、周り 8 方向の分類が Forest である割合で近似する。

// 植生 1 本。
struct FEvsVegInstance
{
	FVector2D PosM = FVector2D::ZeroVector;	// 世界座標［m］
	double YawDeg = 0.0;
	double Scale = 1.0;						// 木 0.8〜1.3、低木 0.7〜1.2
	uint8 Kind = 0;							// 0 木、1 低木
};

// 世界全体の結果。タイルの番号（256m）→ そのタイルの植生。空のタイルは持たない。
struct FEvsVegetation
{
	TMap<FIntPoint, TArray<FEvsVegInstance>> Tiles;
	int32 TreeCount = 0;
	int32 ShrubCount = 0;

	int32 TotalCount() const { return TreeCount + ShrubCount; }
};

namespace EvsVegetation
{
	inline constexpr double TileM = 256.0;
	inline constexpr double TreeCellM = 6.0;
	inline constexpr double ShrubCellM = 3.0;
	inline constexpr double OutsideTreeProbability = 0.03;
	inline constexpr double InsideShrubProbability = 0.15;
	inline constexpr double OutsideShrubProbability = 0.05;
	inline constexpr double MaskForestDensity = 0.8;	// 【暫定】地図画像の世界の森の密度
	inline constexpr double MaxHeightM = 500.0;			// この高さ以上には立たない
	inline constexpr double MaxSlope = 0.35;			// この勾配（35%）を超える所には立たない
	inline constexpr double TownMarginM = 10.0;			// 町の半径の外へ
	inline constexpr double HighwayMarginM = 4.0;		// 街道の幅/2 の外へ
	inline constexpr double RiverMarginM = 2.0;			// 川の幅/2 の外へ
	inline constexpr double BuildingMarginM = 3.0;		// 建物の底面から

	// 世界全体。結果は BuildTile を全タイルで呼んだものと同じ（同じ入力からは、いつも同じ結果）。
	// Terrain は最終の高さ（FEvsGenTerrain(Doc.MakeTerrainSampler(), Plan)）を渡す。
	EVSWORLDCORE_API FEvsVegetation Build(const FEvsWorldDoc& Doc, const FEvsGenPlan& Plan, const FEvsGenTerrain& Terrain);

	// 1 タイル（Tile は floor(座標 / 256m)）だけ。Out へ足す（呼ぶ前に空にはしない）。世界の外には立てない。
	// 並びは「木の升目の順、続いて低木の升目の順」。Build の中のそのタイルの並びと同じ。
	EVSWORLDCORE_API void BuildTile(const FEvsWorldDoc& Doc, const FEvsGenPlan& Plan, const FEvsGenTerrain& Terrain, FIntPoint Tile, TArray<FEvsVegInstance>& Out);

	// CHK-11 の規則：立たない条件の範囲に入っている植生を、結果の側から数え直して返す（日本語の文）。
	// 生成と同じ幾何の判定を使うが、結果の各 1 本について呼び直すので、生成の途中の取りこぼしも見つかる。
	// MaxReports を超える分は「ほか N 件」の 1 行にまとめる。違反が無ければ空。
	// Terrain を渡さない版は、高さ（海・500m・勾配）のために FEvsGenTerrain(Doc.MakeTerrainSampler(), Plan) を作る
	// （地図画像の世界では高さの表を作るぶん時間がかかる）。
	EVSWORLDCORE_API TArray<FString> FindViolations(const FEvsWorldDoc& Doc, const FEvsGenPlan& Plan, const FEvsGenTerrain& Terrain, const FEvsVegetation& Veg, int32 MaxReports = 20);
	EVSWORLDCORE_API TArray<FString> FindViolations(const FEvsWorldDoc& Doc, const FEvsGenPlan& Plan, const FEvsVegetation& Veg, int32 MaxReports = 20);
}
