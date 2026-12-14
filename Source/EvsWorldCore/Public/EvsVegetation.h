#pragma once

#include "CoreMinimal.h"
#include "EvsWorldDoc.h"
#include "EvsWorldGen.h"

// 植生（G9。実装仕様 M1_レベルエディター/03_生成規則.md「G9 植生」）の世界の決まりと、植生の干渉の検査（CHK-11）の規則。
// 純粋な計算だけで、ワールドには触れない。置き場所（どの点に立てるか）は、エディターで PCG が決める（EvsPcgVegetation。利用者の決定 2026-12-08「全部 PCG に任せる」）。
// ここは、PCG が点ごとに呼ぶ「立ててよいか・残す割合」と、置いた結果を確かめる検査を持つ。
// 【暫定】地図画像から作った世界（森の楕円を持たない）の森：分類が Forest の点を「密度 0.8」の森として扱う
//   （仕様に決まりが無いため）。縁のなじませは、周り 8 方向の分類が Forest である割合で近似する。

// 植生 1 本。
struct FEvsVegInstance
{
	FVector2D PosM = FVector2D::ZeroVector;	// 世界座標［m］
	double YawDeg = 0.0;
	double Scale = 1.0;						// 木 0.8〜1.3、低木 0.7〜1.2
	uint8 Kind = 0;							// 種類（EvsVegetation::Kind*）。0 木、1 低木、2 岩、3 倒木、4 下草
};

// 世界全体の結果。タイルの番号（256m）→ そのタイルの植生。空のタイルは持たない。
struct FEvsVegetation
{
	TMap<FIntPoint, TArray<FEvsVegInstance>> Tiles;
	int32 TreeCount = 0;
	int32 ShrubCount = 0;
	int32 PropCount = 0;	// 小物（岩・倒木・下草）

	int32 TotalCount() const { return TreeCount + ShrubCount + PropCount; }
};

namespace EvsVegetation
{
	// 種類。小物（岩・倒木・下草）は利用者の決定（2026-12-08「植生と小物は PCG」）で足した。小物の割合と大きさは【仮】。
	inline constexpr uint8 KindTree = 0;
	inline constexpr uint8 KindShrub = 1;
	inline constexpr uint8 KindRock = 2;
	inline constexpr uint8 KindLog = 3;
	inline constexpr uint8 KindGroundPlant = 4;
	inline constexpr int32 KindCount = 5;

	// 山崩れの上の大岩（DEC-316）：小物の岩と同じ見た目を、この倍率で大きくして置く【仮】。
	inline constexpr double BoulderScaleMin = 3.0;
	inline constexpr double BoulderScaleMax = 5.0;
	EVSWORLDCORE_API TArray<FEvsVegInstance> LandslideBoulders(const FEvsLandslideDef& Landslide, int64 WorldSeed);

	// 倒木・大岩の列（DEC-317）：線に沿って並べる 1 つずつ。間隔と大きさ（小物の倍率）は【仮】。
	inline constexpr double BarrierSpacingM = 2.0;
	inline constexpr double BarrierScaleMin = 1.6;
	inline constexpr double BarrierScaleMax = 2.4;
	EVSWORLDCORE_API TArray<FEvsVegInstance> BarrierPieces(const FEvsBarrierDef& Barrier, int64 WorldSeed);

	// 種類ごとの並べ方：点の間隔（PCG が並べる格子の一辺）、森の中と外で残す割合、大きさの幅。
	// 木の森の中の割合は、森の濃さ（density × S(1 − d)。森の外の割合より薄くしない。DEC-126）。
	struct FKindRule
	{
		double CellM = 6.0;
		double InsideProbability = 0.0;
		double OutsideProbability = 0.0;
		double ScaleMin = 1.0;
		double ScaleMax = 1.0;
	};
	EVSWORLDCORE_API const FKindRule& KindRule(uint8 Kind);
	EVSWORLDCORE_API const TCHAR* KindName(uint8 Kind);

	// 立ててよいかと、残す割合を答える決まり（町・保護範囲・建物・街道・川・海・高さ・勾配と森）。PCG の自作の部品が点ごとに呼ぶ。
	// Doc・Plan・Terrain は、この決まりを使う間、生きていること。
	class EVSWORLDCORE_API FRules
	{
	public:
		FRules(const FEvsWorldDoc& Doc, const FEvsGenPlan& Plan, const FEvsGenTerrain& Terrain);
		~FRules();
		// 立てられない理由（日本語）。立ててよければ空。
		FString BlockReason(const FVector2D& PosM) const;
		// その種類を、この点に残す割合（0〜1）。
		double KeepProbability(const FVector2D& PosM, uint8 Kind) const;
		double HeightM(const FVector2D& PosM) const;
		double WorldHalfM() const;
	private:
		struct FImpl;
		TUniquePtr<FImpl> Impl;
	};

	inline constexpr double TileM = 256.0;	// 植生のタイル（PCG を動かす単位・生成物の単位）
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

	// CHK-11 の規則：立たない条件の範囲に入っている植生を、結果の側から数え直して返す（日本語の文）。
	// 生成と同じ幾何の判定を使うが、結果の各 1 本について呼び直すので、生成の途中の取りこぼしも見つかる。
	// MaxReports を超える分は「ほか N 件」の 1 行にまとめる。違反が無ければ空。
	// Terrain を渡さない版は、高さ（海・500m・勾配）のために FEvsGenTerrain(Doc.MakeTerrainSampler(), Plan) を作る
	// （地図画像の世界では高さの表を作るぶん時間がかかる）。
	EVSWORLDCORE_API TArray<FString> FindViolations(const FEvsWorldDoc& Doc, const FEvsGenPlan& Plan, const FEvsGenTerrain& Terrain, const FEvsVegetation& Veg, int32 MaxReports = 20);
	EVSWORLDCORE_API TArray<FString> FindViolations(const FEvsWorldDoc& Doc, const FEvsGenPlan& Plan, const FEvsVegetation& Veg, int32 MaxReports = 20);
}
