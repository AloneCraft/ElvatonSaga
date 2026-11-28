#pragma once

#include "CoreMinimal.h"
#include "EvsWorldDoc.h"
#include "EvsTerrain.h"

// 生成の計画（実装仕様 M1_レベルエディター/03_生成規則.md）。
// 【暫定】形だけ（実装計画「段階1 の残り」3 番）。次の簡単な形で作る。
//   - 町のならし：町の中心の基本地形の高さで、半径 + PadFlatExtraM まで平らにし、外側 PadBlendM でなめらかに元へ戻す（G3 の代わり）
//   - 街路：町の向きに沿ったまっすぐな主街路と横の街路。碁盤型は平行な街路を2本足す（G4 の代わり）
//   - 建物：種類ごとの数（BuildingQuota）から、利用者が置いた分を引いた数を、街路沿いに並べる。正面は街路へ向ける（G4・G5 の代わり）
//   - 街道：町の縁から縁まで、経由点を通るまっすぐな線（G6 の代わり）
// 未実装：川・橋・植生（G2・G8・G9）、検査（CHK-03〜12）、増分の生成、計画ハッシュの正式な定義、門。
// 自動で並べた建物は意味データへ書き戻さない（「補完」は未実装）。利用者が置いた建物との重なりも確かめない。

struct FEvsGenTownPad
{
	FString TownId;
	FVector2D CenterM = FVector2D::ZeroVector;
	double RadiusM = 0.0;
	double HeightM = 0.0;	// ならした高さ
};

// 帯（街路・街道）。点は世界座標［m］。
struct FEvsGenStrip
{
	FString OwnerId;	// 町の ID（街路）または接続の ID（街道）
	FString Kind;		// "Street" または "Highway"
	double WidthM = 5.0;
	TArray<FVector2D> PointsM;
};

struct FEvsGenBuilding
{
	FString Id;			// 利用者が置いた建物は意味データの ID。自動の建物は「町ID/AUTO-番号」
	FString TownId;
	EEvsBuildingType Type = EEvsBuildingType::House;
	bool bAuto = true;
	FVector2D WorldPosM = FVector2D::ZeroVector;
	double WorldYawDeg = 0.0;	// 正面（扉の面）の向き
	FVector SizeM = FVector::ZeroVector;	// （奥行, 幅, 高さ）。AEvsGeneratedActor::BuildBuilding と同じ順
};

struct FEvsGenPlan
{
	TArray<FEvsGenTownPad> Pads;
	TArray<FEvsGenStrip> Streets;
	TArray<FEvsGenStrip> Highways;
	TArray<FEvsGenBuilding> Buildings;
	// 置ききれなかった自動の建物の数（町ID → 数）。検査は未実装なので、記録して表示するだけ。
	TMap<FString, int32> Unplaced;
};

// 生成後の地面の高さ（基本地形 ＋ 町のならし）。
class EVSWORLDCORE_API FEvsGenTerrain
{
public:
	FEvsGenTerrain(const FEvsTerrainSettings& Settings, const TArray<FEvsMountainDef>& Mountains, const TArray<FEvsGenTownPad>& InPads);
	// 基本地形の計算を渡す版。地形の分類つきの世界は、FEvsWorldDoc::MakeTerrainSampler() の結果を渡す。
	FEvsGenTerrain(const FEvsTerrainSampler& InBase, const TArray<FEvsGenTownPad>& InPads);
	double HeightM(double X, double Y) const;
	const FEvsTerrainSampler& GetBase() const { return Base; }

private:
	FEvsTerrainSampler Base;
	TArray<FEvsGenTownPad> Pads;
};

namespace EvsWorldGen
{
	inline constexpr double PadFlatExtraM = 10.0;	// 半径の外へ平らにする幅
	inline constexpr double PadBlendM = 30.0;		// 平らな所から元の高さへ戻す幅
	inline constexpr double MainStreetWidthM = 8.0;
	inline constexpr double SubStreetWidthM = 5.0;
	inline constexpr double BuildingSetbackM = 2.0;	// 街路の縁から建物までの下がり
	inline constexpr double BuildingGapM = 3.5;		// 隣の建物との間（両側の余白 1.5m ずつ ＋ 0.5m）

	// 同じ文書からは、いつも同じ計画を作る。
	EVSWORLDCORE_API FEvsGenPlan BuildPlan(const FEvsWorldDoc& Doc);
	// 計画を比べるための値。座標は mm に丸めて並べ、CityHash64 で 16 進の文字列にする。
	EVSWORLDCORE_API FString PlanHash(const FEvsGenPlan& Plan);
	// 種類の名前（"House" など）から種類へ。知らない名前なら false。
	EVSWORLDCORE_API bool ParseBuildingType(const FString& Name, EEvsBuildingType& OutType);
	EVSWORLDCORE_API const TCHAR* BuildingTypeKey(EEvsBuildingType Type);
	// 種類ごとの数（BuildingQuota）を Delta だけ変える。0 より小さくはしない。
	EVSWORLDCORE_API void AdjustQuota(FEvsTownDef& Town, EEvsBuildingType Type, int32 Delta);
	// 町の中で、街路・計画の建物（自動で並べたものを含む）・町の外に重ならない空き地を探す（町座標［m］）。
	// 中心から外へ、らせん状に 4m 刻みで探す。結果は毎回同じ。見つからなければ false。
	EVSWORLDCORE_API bool FindFreeSpot(const FEvsWorldDoc& Doc, const FString& TownId, EEvsBuildingType Type, FVector2D& OutLocalPos);
	// 手で置いた建物が、町の範囲・街路・計画のほかの建物（自動で並べたものを含む）にかからないか。FindFreeSpot と同じ決まり。
	// かかるなら理由を返して false。底面を囲む円で判定するので、箱どうしの判定より少し控えめ（離れていても断ることがある）。
	EVSWORLDCORE_API bool CheckManualBuilding(const FEvsWorldDoc& Doc, const FString& BuildingId, FString& OutError);
}
