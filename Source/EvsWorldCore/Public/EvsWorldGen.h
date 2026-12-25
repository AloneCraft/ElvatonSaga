#pragma once

#include "CoreMinimal.h"
#include "EvsWorldDoc.h"
#include "EvsTerrain.h"

// 生成の計画（実装仕様 M1_レベルエディター/03_生成規則.md）。
// 作る物：町のならし（G3）・街路と区画と門（G4、EvsTownLayout）・建物の段（G5）・川（G2）・街道と橋と縦断（G6）・高さの層（G7）・植生（G9）。
// 主な決め事（詳細は 03 と決定記録）：
//   - 街道は 8m の費用格子の A*（門 → 中継点 → 相手の門）。経路が無い接続は作らず Unrouted に記録する（CHK-07）。両端の町へは門からだけ入る（DEC-158）。
//   - 街道の縦断は 40m の移動平均。門と橋の前後 30m は 12% 以下で取り付ける（DEC-125）。
//   - 計画ハッシュは、文書と地形の入力（DescribeTerrainInputs）から求める（PlanHashInRect で範囲ごとにも）。
//   - 文書への書き足し（自動の建物・橋の ID の発番）は EvsWorldComplete が行う。ここでは文書を変えない。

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
	TArray<FString> RiverCrossings;	// 町を横切る川の ID（町の riverCrossings）。町のならしのあとで、もう一度掘る（DEC-322）

	// 段々の町（町の terraces が 2 以上）。0 なら普通の町で、以下は使わない。
	int32 TerraceCount = 0;
	FVector2D TerraceDir = FVector2D(1.0, 0.0);	// 登る向き（世界座標の単位ベクトル）
	TArray<double> TerraceHeightsM;				// 段ごとの高さ（低い方から。TerraceCount 個）
	double MaxTerraceWallM = 0.0;				// 隣り合う段の高さの差の最大

	// 基準面の、地点 P での高さ。
	double PlaneHeightAt(const FVector2D& P) const { return HeightM + SlopeX * (P.X - CenterM.X) + SlopeY * (P.Y - CenterM.Y); }

	// 実際に町がならす地面の高さ。普通の町は基準面と同じ。段々の町は、階段の道（ゆるい坂）と、平らな段と、段の間の急な壁。
	double GroundHeightAt(const FVector2D& P) const;
};

// 帯（街路・街道）。点は世界座標［m］。
struct FEvsGenStrip
{
	FString OwnerId;	// 町の ID（街路）または接続の ID（街道）
	FString Kind;		// "Street" または "Highway"
	double WidthM = 5.0;
	TArray<FVector2D> PointsM;
	TArray<double> ProfileM;	// 街道だけ：各点の縦断の高さ［m］（PointsM と同じ数）。街路は空
	bool bTrail = false;		// 山道（接続の trail）。急な曲がりの内側で段ができないよう、地面の高さを近い線分の縦断をなだらかに混ぜてならす（DEC-331）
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

// 川の浅瀬（DEC-440）。川の道のりで表す。
struct FEvsGenFord
{
	double AtS = 0.0;			// 真ん中の道のり［m］
	FVector2D AtM = FVector2D::ZeroVector;	// 真ん中の点（川の中心線の上）
	double HalfLengthM = 7.0;
	double WaterDepthM = 0.2;
	double OffsetM = 0.0;		// 指定した点から川の中心線までの距離（離れすぎは CHK-12 の誤り）
};

// 川の、水で通れない区間の 1 つ（ナビメッシュから外す箱の元。浅瀬は含まない）。A から B への線を、前後へ ExtraA・ExtraB だけ延ばして使う。
struct FEvsGenWaterSpan
{
	FVector2D A = FVector2D::ZeroVector;
	FVector2D B = FVector2D::ZeroVector;
	double ExtraA = 0.0;
	double ExtraB = 0.0;
	int32 First = 0;	// 区間を含む、中心線の点の番号（First から Last まで）
	int32 Last = 0;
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
	double MaxCutM = 0.0;		// 掘る深さ（基本地形 − 川床）の最大。30m を超える川は CHK-12 で不合格にする
	TArray<FEvsGenFord> Fords;	// 浅瀬（DEC-440）
	bool bDry = false;			// 干上がった川。川床の掘り下げは同じで、水面は作らず、歩ける地面として扱う
	bool bRefillable = false;	// 物語の途中で水が戻る川（DEC-321）。水面の生成物（SemanticId「川ID/refill」）を、見えない・当たらない状態で作る
};

// 橋（G6）。街道が川の範囲を渡る所。橋台（両岸へ 4m）を含む直線。
struct FEvsGenBridge
{
	FString Id;				// 意味データに同じ「接続×川」の橋があればその ID。無ければ「接続ID/川ID」（補完の前の計画だけで使う仮の名前。補完が発番して文書に書く）
	FString ConnectionId;
	FString RiverId;
	FVector2D StartM = FVector2D::ZeroVector;
	FVector2D EndM = FVector2D::ZeroVector;
	double WidthM = 6.0;		// 街道と同じ
	double LengthM = 0.0;		// 川を渡る距離 + 橋台 8m
	double DeckHeightM = 0.0;	// 橋面の高さ
	double WaterMaxM = 0.0;		// 橋の下の水面の最大
	double RemovableSpanM = 0.0;	// 物語の途中で外せる真ん中の長さ［m］（DEC-321）。0 なら外せない。真ん中は橋の中ほど（両端の橋台の間の中央）
	bool bTownStreet = false;	// 町を横切る川（riverCrossings）に町の街路用に架けた橋。ConnectionId は町 ID、Id は「町ID/川ID」。文書の橋の一覧（roads.json）には、外せる真ん中の長さ（RemovableSpanM）を持つときだけ書く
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

// 段の境の石垣の、1 つの標本。境の線の上の点と、その手前（下の段）・向こう（上の段）の地面の高さ。
struct FEvsGenTerraceWallPoint
{
	FVector2D BoundaryM = FVector2D::ZeroVector;	// 境の線の上の点（世界座標 m）
	double LowM = 0.0;	// 境の手前 2m の地面の高さ
	double HighM = 0.0;	// 境の向こう 2m の地面の高さ
};

struct FEvsGenPlan
{
	TArray<FEvsGenTownPad> Pads;
	TArray<FEvsGenRiver> Rivers;
	TArray<FEvsPassShape> Passes;		// 峠（DEC-440）。高さは基本地形に入っているので、ここは検査・植生・差分のための写し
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

// 生成後の地面の高さ（G7 の重ね合わせの順：基本地形 → 川 → 町のならし → 町を横切る川 → 段 → 街道）。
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
	// BankBlendM が負なら、ふつうの岸の幅（RiverBankBlendM）を使う。
	double ApplyRiver(int32 RiverIndex, double X, double Y, double Height, double BankBlendM = -1.0) const;
	void BuildHighwayGrid();
	double ApplyHighways(double X, double Y, double Height) const;
	void BuildPadGrid();
	double ApplyBuildingPads(double X, double Y, double Height) const;
	// 段を当てる前の高さ（基本地形・川・町のならし・町を横切る川）。
	double HeightBeforeBuildingPads(double X, double Y) const;
	// 町を横切る川の組（町の台の番号, 川の番号）を作る。
	void BuildCrossingCarves();

	// 地形を残す保護範囲：基本地形のままにする重み（内側 1、外側 10m で 0 へ）。
	double KeepWeight(double X, double Y) const;

	FEvsTerrainSampler Base;
	TArray<TArray<FVector2D>> KeepAreas;
	TArray<FBox2D> KeepBounds;
	TArray<FEvsGenTownPad> Pads;
	TArray<FEvsGenRiver> Rivers;
	TArray<FRiverGrid> RiverGrids;
	TArray<TPair<int32, int32>> CrossingCarves;	// （町の台の番号, 川の番号）。町のならしのあとで掘り直す（DEC-322）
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
	// 段々の町（terraces）。
	inline constexpr double StairLaneHalfWidthM = 4.0;	// 階段の道（登る向きの中央の帯）の半幅。この中は段をつなぐ坂になる。【仮】
	inline constexpr double TerraceWallBlendM = 1.5;	// 段の境目で、隣の段の高さへ移る幅（急な壁になる）。【仮】
	inline constexpr double TerraceWallMaxM = 14.0;		// 隣り合う段の高さの差の上限（CHK-03）。【仮】
	// 町をならすときの切土・盛土の上限（CHK-03 と、町の場所の直しの候補）。段々の町は、段の幅の中の山の傾きをならすので、上限を別に持つ（DEC-452・455）。
	inline constexpr double SiteCutFillMaxM = 12.0;
	inline constexpr double SiteCutFillTerracedMaxM = 22.0;	// 【仮】
	inline constexpr double SiteCutFillLimitM(int32 TerraceCount) { return TerraceCount >= 2 ? SiteCutFillTerracedMaxM : SiteCutFillMaxM; }
	inline constexpr double TerraceKeepoutM = 3.0;		// 建物を、段の境目と階段の道から離す距離。【仮】
	// 段の境の石垣（DEC-331）。断面は、下の段の側へ傾いた正面・上の段より高い天端・背面の四角。
	inline constexpr double TerraceWallSampleStepM = 2.0;	// 境に沿った標本の間隔
	inline constexpr double TerraceWallProbeM = 2.0;		// 高さを測る、境からの距離（手前と向こう）
	inline constexpr double TerraceWallFootM = 1.25;		// 正面の下端の、境からの手前の距離
	inline constexpr double TerraceWallTopFrontM = 0.35;	// 正面の上端の、境からの手前の距離
	inline constexpr double TerraceWallBackM = 0.75;		// 背面の、境からの向こうの距離
	inline constexpr double TerraceWallCapM = 0.25;			// 天端が上の段の地面より高い量
	inline constexpr double TerraceWallBuryM = 0.3;			// 下端が下の段の地面より下へ埋まる量
	inline constexpr double TerraceWallMinRiseM = 0.5;		// 段の差がこれ未満の所には壁を立てない（町の外で自然に終わる）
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
	inline constexpr double FordBlendM = 8.0;			// 浅瀬の前後で、川床をふつうの深さへ戻す長さ（DEC-440）
	// 川の道のり S の所の水の深さ（浅瀬の中は浅い）。
	EVSWORLDCORE_API double RiverDepthAt(const FEvsGenRiver& River, double S);
	// 点から川の中心線の、いちばん近い点の道のり。OutDistanceM はそこまでの距離。
	EVSWORLDCORE_API double RiverNearestS(const FEvsGenRiver& River, const FVector2D& P, double& OutDistanceM);
	// 点が浅瀬の区間の中か（川の幅は見ない）。
	EVSWORLDCORE_API bool IsOnFord(const FEvsGenRiver& River, const FVector2D& P);
	// 川を、道のり約 MaxLengthM ごとの、水で通れない区間に分ける。浅瀬の所は除く。
	EVSWORLDCORE_API TArray<FEvsGenWaterSpan> RiverWaterSpans(const FEvsGenRiver& River, double MaxLengthM);
	inline constexpr double BridgeAbutmentM = 4.0;		// 橋台（両岸へ延ばす長さ）
	inline constexpr double BridgeClearanceM = 3.0;		// 橋面と水面の間隔の下限
	inline constexpr double BridgeMaxLengthM = 60.0;	// 橋の長さの上限
	// 水が戻る川（DEC-321）の水面の高さ：川床から、川の深さのこの割合の高さ（川の計画の水面 SurfaceM より、深さの (1 - この値) だけ低い）。【仮】
	inline constexpr double RefillWaterDepthRatio = 0.75;
	// 街道の縦断と高さへの作用（G6）。
	inline constexpr double RoadProfileWindowM = 40.0;		// 縦断の移動平均の幅
	inline constexpr double RoadApproachM = 30.0;			// 固定した点（橋・門）の前後で取り付ける長さ
	inline constexpr double RoadApproachSlope = 0.12;		// 取り付けの勾配の上限
	inline constexpr int32 TrailBlendSegments = 10;			// 山道：混ぜる線分の範囲（いちばん近い線分から前後に何本まで。道の点は約 4m おき）
	inline constexpr double TrailBlendM = 8.0;				// 山道：近い線分の縦断を混ぜる幅（最も近い線分より何 m 遠い線分まで混ぜるか）
	inline constexpr double RoadProfileConeSlope = 0.14;	// 取り付けの外で、固定した点から離れるときの勾配の上限（上限 15% に余裕を残す）
	inline constexpr double RoadShoulderM = 1.0;			// 幅/2 の外で縦断の高さにする幅
	inline constexpr double RoadBlendM = 8.0;				// その外で前段の高さへ戻す幅

	// 段々の町の、段 K（低い方から 0）の横道の中心線の位置 u（登る向きの座標。町の中心が 0）。
	// 段の下端の壁（u = -R + K × 段の幅）から TerraceKeepoutM 離し、街路の幅の半分だけ内側に入れる。建物は坂の上側に並ぶ。
	inline double TerraceCrossStreetU(double RadiusM, int32 Count, int32 K)
	{
		return -RadiusM + K * (2.0 * RadiusM / Count) + TerraceKeepoutM + SubStreetWidthM * 0.5;
	}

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
	// 段々の町の、段の境ごとの石垣の標本（DEC-331）。境の線に沿って 2m おき、階段の道（半幅 + 移り）の外側の両側。
	// 戻りは、石垣の連なり（境ごと・左右ごと）。連なりの中の順は、登る向きに直角な座標 v が増える向き。段の差が TerraceWallMinRiseM 未満になる所で連なりは終わる。
	EVSWORLDCORE_API TArray<TArray<FEvsGenTerraceWallPoint>> TerraceWallRuns(const FEvsGenTownPad& Pad, const FEvsGenTerrain& Terrain);
	// 生成物ごとの入力ハッシュ（06「生成物アクター」の InputHash。増分の反映で「変わった生成物だけ作り直す」ために使う）。
	// キーは生成物アクターの SemanticId（街路・街道は OwnerId、川は川 ID、橋は橋 ID、広場は「町ID/plaza」、段々の町の石垣は「町ID/terrace」、建物は建物 ID。植生のタイルは含まない）。
	// 値は、その生成物の形を決める計画の値（座標は mm に丸める）と、形が地面に沿う所の最終の地面の高さ（Terrain）から求める。
	// 地面の高さは、反映が頂点を置く点と同じ点（街路・街道は 4m おきの中心線の左右、広場は 2m おきの輪か格子、橋は両端と橋脚の位置）で測る。
	// 地面が変われば、計画の値が同じでもハッシュが変わるので、同じハッシュなら作り直さなくても見た目は同じ。
	EVSWORLDCORE_API TMap<FString, FString> ActorInputHashes(const FEvsGenPlan& Plan, const FEvsGenTerrain& Terrain);
	// 四角い範囲（世界座標 m）の部分ハッシュ（03「計画ハッシュ」の「矩形」。DEC-159）。範囲にかかる町のならし・街路・街道・橋・川・建物・広場と、
	// 範囲の中の最終の地面の高さ（16m おき、mm に丸める）を入れる。受入シナリオで「この範囲は変わっていない」を確かめるのに使う。
	EVSWORLDCORE_API FString PlanHashInRect(const FEvsWorldDoc& Doc, const FEvsGenPlan& Plan, const FBox2D& RectM);
	// 川の中心線（世界座標［m］。計画の川と同じ点列。5m 間隔）。点が足りなければ false。
	EVSWORLDCORE_API bool RiverCenterline(const FEvsRiverDef& River, TArray<FVector2D>& OutPointsM);
	// 町を横切ってよい川（FEvsTownDef::RiverCrossings）で、自動の建物を置かない幅。川幅の半分に足す（DEC-314。【仮】）
	inline constexpr double RiverCrossingKeepoutM = 4.0;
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
