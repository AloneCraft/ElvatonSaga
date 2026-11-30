#pragma once

#include "CoreMinimal.h"
#include "EvsWorldDoc.h"
#include "EvsTerrain.h"

// 生成の計画（実装仕様 M1_レベルエディター/03_生成規則.md）。
// 【暫定】形だけ（実装計画「段階1 の残り」3 番）。次の簡単な形で作る。
//   - 町のならし（G3）：半径内の基本地形を 8m 間隔で標本にとり、最小二乗の平面（傾きは 4% まで、高さは標本の中央値）を基準面にする。
//     半径の内側は基準面、外側 40m でなめらかに元へ戻す。
//   - 街路と区画（G4、EvsTownLayout）：門・広場・主街路・放射路・環状路（広場中心型）、街区と十字の主街路（碁盤の目型）、
//     区画の置き方（神殿 → 館 → 宿 → 店 → 民家、広場に面する所から）、手置きの建物の支道。補完（文書への書き足し）はまだで、毎回計画の中で作る。
//   - 街道（G6）：8m の費用格子の A*（門 → 経由点 → 相手の門。接続どうしは独立）で経路を探し、間引き（許容 6m）・Catmull-Rom・4m 間隔の点列に仕上げる。
//     経路が無い接続は街道を作らず、Unrouted に記録する（CHK-07 の「経路が無い」）。門は町の縁の、最初の目標へ向かう点（G4 の門は未実装）。
//   - 川（G2）：中心化 Catmull-Rom で 5m 間隔にし、水面は上流から下流へ上がらない。川の中を掘り、岸をなめらかに戻す。
//   - 橋（G6）：街道が川の幅の範囲へ入る点と出る点の間に、橋台つきの直線の橋。経路探索は川の升目を、川と 60〜120 度で交わる移動でだけ通し、その区間を直線にする。
//   - 街道の縦断（G6）：中心線の高さを 40m の移動平均でならし、門は町の基準面、橋の区間は橋面に固定する。
//     固定した点の前後 30m は 12% 以下の勾配で取り付ける（橋は仕様どおり。門も同じ扱いにした。DEC-125）。
//     高さへの作用（G7 の街道の層）：中心線から 幅/2+1m は縦断の高さ、その外 8m で前段の高さへ戻す。町の半径の内側と橋の区間には作用させない。
// 未実装：植生（G9）、段（G5 の建物の段と、G7 の段の層）、増分の生成、計画ハッシュの正式な定義、門。
// 橋の ID の発番（補完）も未実装。意味データに同じ「接続×川」の橋があればその ID を使い、無ければ仮の名前にする。
// 自動で並べた建物は意味データへ書き戻さない（「補完」は未実装）。利用者が置いた建物との重なりも確かめない。

struct FEvsGenTownPad
{
	FString TownId;
	FVector2D CenterM = FVector2D::ZeroVector;
	double RadiusM = 0.0;
	double HeightM = 0.0;	// 基準面の、町の中心での高さ
	double SlopeX = 0.0;	// 基準面の傾き（世界の X 方向へ 1m あたり）
	double SlopeY = 0.0;	// 同じく Y 方向
	double MaxCutFillM = 0.0;	// 標本での基準面と基本地形の差の最大（CHK-03）
	double MeanSlope = 0.0;		// 標本での基本地形の勾配の平均（CHK-03）

	// 基準面の、地点 P での高さ。
	double PlaneHeightAt(const FVector2D& P) const { return HeightM + SlopeX * (P.X - CenterM.X) + SlopeY * (P.Y - CenterM.Y); }
};

// 帯（街路・街道）。点は世界座標［m］。
struct FEvsGenStrip
{
	FString OwnerId;	// 町の ID（街路）または接続の ID（街道）
	FString Kind;		// "Street" または "Highway"
	double WidthM = 5.0;
	TArray<FVector2D> PointsM;
	TArray<double> ProfileM;	// 街道だけ：各点の縦断の高さ［m］（PointsM と同じ数）。街路は空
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
	bool bHasPad = false;		// 段（G5）があるか（町の基準面がある建物だけ）
	double PadHeightM = 0.0;	// 段の高さ＝底面の中心での町の基準面の高さ。床は段 + 0.15m
};

// 川（G2）。中心線は 5m 間隔の点列。点は世界座標［m］。
struct FEvsGenRiver
{
	FString RiverId;
	FString Name;
	double WidthM = 20.0;
	double DepthM = 3.0;
	TArray<FVector2D> PointsM;
	TArray<double> DistM;		// 各点までの道のり s［m］（始点が 0）
	TArray<double> SurfaceM;	// 各点の水面の高さ W(s)。上流から下流へ決して上がらない
	double MaxCutM = 0.0;		// 掘る深さ（基本地形 − 川床）の最大。30m を超える川は CHK-12 で不合格にする（検査は未実装）
};

// 橋（G6）。街道が川の範囲を渡る所。橋台（両岸へ 4m）を含む直線。
struct FEvsGenBridge
{
	FString Id;				// 意味データに同じ「接続×川」の橋があればその ID。無ければ「接続ID/川ID」（補完が未実装のため仮の名前）
	FString ConnectionId;
	FString RiverId;
	FVector2D StartM = FVector2D::ZeroVector;
	FVector2D EndM = FVector2D::ZeroVector;
	double WidthM = 6.0;		// 街道と同じ
	double LengthM = 0.0;		// 川を渡る距離 + 橋台 8m
	double DeckHeightM = 0.0;	// 橋面の高さ
	double WaterMaxM = 0.0;		// 橋の下の水面の最大
};

// 町の広場（G4）。広場中心型は円、碁盤の目型は中心の街区（町の向きに沿った長方形）。
struct FEvsGenPlaza
{
	FString TownId;
	bool bCircle = true;
	FVector2D CenterM = FVector2D::ZeroVector;
	double RadiusM = 0.0;
	FVector2D HalfSizeM = FVector2D::ZeroVector;
	double YawDeg = 0.0;
};

// 経路が見つからず、街道を作れなかった接続（G6 の 7。CHK-07 が「経路が無い」誤りにする）。
struct FEvsGenUnrouted
{
	FString ConnectionId;
	FString Reason;
	FVector2D ClosestM = FVector2D::ZeroVector;	// 探索が目標へ最も近づいた点（途切れた場所）
};

struct FEvsGenPlan
{
	TArray<FEvsGenTownPad> Pads;
	TArray<FEvsGenRiver> Rivers;
	TArray<FEvsGenBridge> Bridges;
	TArray<FEvsGenStrip> Streets;
	TArray<FEvsGenStrip> Highways;
	TArray<FEvsGenUnrouted> Unrouted;	// 作れなかった接続（接続の ID の順）
	TArray<FEvsGenBuilding> Buildings;
	TArray<FEvsGenPlaza> Plazas;
	// 置ききれなかった自動の建物の数（町ID → 数）と、置けるようになる半径の概算（CHK-04 の修正候補）。
	TMap<FString, int32> Unplaced;
	TMap<FString, double> SuggestedRadiusM;
	TArray<FString> AccessFailures;		// 支道を作れなかった手置きの建物の ID（CHK-06）
	TArray<FString> RouteFallbacks;		// なめらかにすると通れない所へ入るので、8m 升目の折れ線を使った街道（接続の ID。CHK-07 の注意。DEC-158）
	// 高さと植生を決める入力（世界の設定・地形の分類・山地・森・保護範囲）を決まった順に書いた文。計画ハッシュに入れる（DEC-151）。
	// 町や道に届かない山地・森・保護範囲の変更でも、計画ハッシュが変わるようにするため。
	FString InputText;
	// 地形を残す保護範囲（keepTerrain）の多角形。最終の高さで、内側は基本地形のまま、外側 10m で戻す（03 の G7。DEC-162）。
	TArray<TArray<FVector2D>> KeepAreas;
};

// 生成後の地面の高さ（G7 の重ね合わせの順：基本地形 → 川 → 町のならし → 段 → 街道）。
// 川の一覧を渡さなければ川は無いものとして扱う（地図画像から作った世界は川を持たない）。
// 街道の層は、計画を渡す版でだけ掛かる（最終の高さ。反映と歩行格子が使う）。
class EVSWORLDCORE_API FEvsGenTerrain
{
public:
	FEvsGenTerrain(const FEvsTerrainSettings& Settings, const TArray<FEvsMountainDef>& Mountains, const TArray<FEvsGenTownPad>& InPads,
		const TArray<FEvsGenRiver>& InRivers = TArray<FEvsGenRiver>());
	// 基本地形の計算を渡す版。地形の分類つきの世界は、FEvsWorldDoc::MakeTerrainSampler() の結果を渡す。
	FEvsGenTerrain(const FEvsTerrainSampler& InBase, const TArray<FEvsGenTownPad>& InPads,
		const TArray<FEvsGenRiver>& InRivers = TArray<FEvsGenRiver>());
	// 最終の高さ（川・町のならし・段・街道の層をすべて掛ける）。
	FEvsGenTerrain(const FEvsTerrainSampler& InBase, const FEvsGenPlan& Plan);
	double HeightM(double X, double Y) const;
	const FEvsTerrainSampler& GetBase() const { return Base; }

private:
	// 川の中心線の線分を 64m の升目に登録した表（川の影響の及ぶ範囲だけ）。
	struct FRiverGrid
	{
		int32 CellX0 = 0;
		int32 CellY0 = 0;
		int32 CellsX = 0;
		int32 CellsY = 0;
		TArray<TArray<int32>> Cells;	// 升目ごとの、線分（点 i と i+1）の番号
	};
	void BuildRiverGrids();
	double ApplyRiver(int32 RiverIndex, double X, double Y, double Height) const;
	void BuildHighwayGrid();
	double ApplyHighways(double X, double Y, double Height) const;
	void BuildPadGrid();
	double ApplyBuildingPads(double X, double Y, double Height) const;
	// 段を当てる前の高さ（基本地形・川・町のならし）。
	double HeightBeforeBuildingPads(double X, double Y) const;

	// 地形を残す保護範囲：基本地形のままにする重み（内側 1、外側 10m で 0 へ）。
	double KeepWeight(double X, double Y) const;

	FEvsTerrainSampler Base;
	TArray<TArray<FVector2D>> KeepAreas;
	TArray<FBox2D> KeepBounds;
	TArray<FEvsGenTownPad> Pads;
	TArray<FEvsGenRiver> Rivers;
	TArray<FRiverGrid> RiverGrids;
	TArray<FEvsGenStrip> Highways;		// 縦断の高さを持つ街道（ID の順）
	TArray<FEvsGenBridge> Bridges;
	// 街道の線分を 64m の升目に登録した表（作用の及ぶ範囲だけ）。値は (街道の番号 << 20) | 線分の番号。
	FVector2D HighwayGridMin = FVector2D::ZeroVector;
	int32 HighwayCellsX = 0;
	int32 HighwayCellsY = 0;
	TArray<TArray<int32>> HighwayCells;
	TArray<FEvsGenBuilding> PadBuildings;		// 段のある建物
	TMap<int64, TArray<int32>> PadCells;		// 64m の升目 → 段の建物の番号
};

namespace EvsWorldGen
{
	inline constexpr double PadBlendM = 40.0;		// 基準面から元の高さへ戻す幅（半径の外）
	inline constexpr double PadSampleStepM = 8.0;	// 基準面の標本の間隔
	inline constexpr double PadPlaneSlopeMax = 0.04;	// 基準面の傾きの上限
	// 建物の段（G5）。
	inline constexpr double BuildingPadMarginM = 1.0;	// 底面の周りの水平な幅
	inline constexpr double BuildingPadBlendM = 3.0;	// 段の外で町のならしへ戻す幅
	inline constexpr double KeepTerrainBlendM = 10.0;	// 地形を残す保護範囲の外側で、通常の高さへ戻す幅（03 の G7）
	inline constexpr double RouteGateAttachM = 48.0;	// 門の前後で、地面の勾配では通れなくしない距離（町のならしを戻す幅 40m + 升目 1 つ。経路探索と CHK-07 で同じ。DEC-158）
	inline constexpr double EntranceOutsideM = 1.5;	// 扉の外側の基準点までの距離（段の高さを決める点。03 の G5）
	inline constexpr double BuildingFloorRiseM = 0.15;	// 床は段の高さ + 0.15m
	inline constexpr double MainStreetWidthM = 8.0;
	inline constexpr double SubStreetWidthM = 5.0;
	inline constexpr double BuildingSetbackM = 2.0;	// 街路の縁から建物までの下がり
	inline constexpr double BuildingGapM = 3.5;		// 隣の建物との間（両側の余白 1.5m ずつ ＋ 0.5m）
	// 川（G2）と橋（G6）。数値は 03_生成規則.md の定数表と同じ（EvsConstants.h へ集めるまでここに置く）。
	inline constexpr double RiverSpacingM = 5.0;		// 中心線の点の間隔
	inline constexpr double RiverBankBlendM = 15.0;		// 川床から元の高さへ戻す幅
	inline constexpr double RiverFreeboardM = 1.0;		// 水面は基本地形より 1.0m 以上低い
	inline constexpr double RiverBankRaiseM = 0.5;		// 岸は水面 + 0.5m まで盛る
	inline constexpr double RiverMaxCutM = 30.0;		// 掘る深さの上限
	inline constexpr double BridgeAbutmentM = 4.0;		// 橋台（両岸へ延ばす長さ）
	inline constexpr double BridgeClearanceM = 3.0;		// 橋面と水面の間隔の下限
	inline constexpr double BridgeMaxLengthM = 60.0;	// 橋の長さの上限
	// 街道の縦断と高さへの作用（G6）。
	inline constexpr double RoadProfileWindowM = 40.0;		// 縦断の移動平均の幅
	inline constexpr double RoadApproachM = 30.0;			// 固定した点（橋・門）の前後で取り付ける長さ
	inline constexpr double RoadApproachSlope = 0.12;		// 取り付けの勾配の上限
	inline constexpr double RoadProfileConeSlope = 0.14;	// 取り付けの外で、固定した点から離れるときの勾配の上限（上限 15% に余裕を残す）
	inline constexpr double RoadShoulderM = 1.0;			// 幅/2 の外で縦断の高さにする幅
	inline constexpr double RoadBlendM = 8.0;				// その外で前段の高さへ戻す幅

	// 点 P が橋の上か（橋の線へ下ろした足が両端の間にあり、線から 幅/2 + 1m 以内）。縦断・検査・高さの層で同じ判定を使う。
	EVSWORLDCORE_API bool IsOnBridge(const FEvsGenBridge& Bridge, const FVector2D& P);

	// 町の基準面（G3）。基本地形だけから決まる。
	EVSWORLDCORE_API FEvsGenTownPad FitTownPad(const FEvsTerrainSampler& Base, const FEvsTownDef& Town);

	// 同じ文書からは、いつも同じ計画を作る。
	EVSWORLDCORE_API FEvsGenPlan BuildPlan(const FEvsWorldDoc& Doc);
	// 計画を比べるための値。座標は mm に丸めて並べ、CityHash64 で 16 進の文字列にする。
	EVSWORLDCORE_API FString PlanHash(const FEvsGenPlan& Plan);
	// 部分ハッシュ（受入 P4・S2・S3・S12・S14 で「変わらない」を確かめるため）。キーは「town:町ID」「highway:接続ID」「river:川ID」。
	// 町はならし・街路（支道を含む）・建物、街道は帯と縦断と橋と作れなかった記録、川は中心線と水面を含む。
	EVSWORLDCORE_API TMap<FString, FString> PlanHashParts(const FEvsGenPlan& Plan);
	// 四角い範囲（世界座標 m）の部分ハッシュ（03「計画ハッシュ」の「矩形」。DEC-159）。範囲にかかる町のならし・街路・街道・橋・川・建物・広場と、
	// 範囲の中の最終の地面の高さ（16m おき、mm に丸める）を入れる。受入シナリオで「この範囲は変わっていない」を確かめるのに使う。
	EVSWORLDCORE_API FString PlanHashInRect(const FEvsWorldDoc& Doc, const FEvsGenPlan& Plan, const FBox2D& RectM);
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
