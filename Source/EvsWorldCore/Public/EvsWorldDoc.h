#pragma once

#include "CoreMinimal.h"
#include "EvsDungeon.h"
#include "EvsTerrain.h"
#include "EvsMapImport.h"
#include "EvsWorldDoc.generated.h"

// マップの意味データ（正本）。形は 仕様書/実装仕様/M1_レベルエディター/02_意味データ.md と1対1。
// 単位は m と度。+X が北、+Y が東。

UENUM()
enum class EEvsTownLayout : uint8
{
	Organic,	// 広場中心型
	Grid,		// 碁盤の目型
};

UENUM()
enum class EEvsBuildingType : uint8
{
	House,		// 民家
	Shop,		// 店
	Inn,		// 宿
	Temple,		// 神殿
	Hall,		// 館
	Castle,		// 城（手置きだけ。割り当て buildingQuota に数えず、町の半径の外にまたがってよい。正面に石の階段、その上に城門）
	GrandStair,	// 大階段（手置きだけ。城と同じく割り当てに数えない目印。正面に石段、その上に踊り場、石段の脇に荷車の坂。壁は無く、人は上を歩ける。DEC-324）
};

UENUM()
enum class EEvsPlacement : uint8
{
	Auto,		// 生成が置いた
	Manual,		// 利用者が置いた（町座標で固定）
	WorldFixed,	// 世界座標で固定
};

USTRUCT()
struct EVSWORLDCORE_API FEvsWorldSettings
{
	GENERATED_BODY()

	UPROPERTY() int32 FormatVersion = 1;
	UPROPERTY() FString WorldId;
	UPROPERTY() FString Name;
	UPROPERTY() int64 Seed = 1;
	UPROPERTY() int32 SizeM = 4032;
	UPROPERTY() double GridSpacingM = 1.0;
	UPROPERTY() double PlainBaseHeightM = 20.0;
	UPROPERTY() int32 NextSerial = 1;
	UPROPERTY() int32 GeneratorVersion = 1;
};

USTRUCT()
struct EVSWORLDCORE_API FEvsForestDef
{
	GENERATED_BODY()

	UPROPERTY() FString Id;
	UPROPERTY() FString Name;
	UPROPERTY() FVector2D Center = FVector2D::ZeroVector;
	UPROPERTY() FVector2D RadiusM = FVector2D(300.0, 300.0);
	UPROPERTY() double YawDeg = 0.0;
	UPROPERTY() double Density = 0.6;
};

// 川の浅瀬（DEC-440）：橋が無くても歩いて渡れる所。川床を水面の少し下まで上げる。水面は変えない。
USTRUCT()
struct EVSWORLDCORE_API FEvsFordDef
{
	GENERATED_BODY()

	UPROPERTY() FString Name;
	UPROPERTY() FVector2D At = FVector2D::ZeroVector;	// 渡る所（m）。川の中心線のいちばん近い点へ寄せる
	UPROPERTY() double LengthM = 14.0;		// 川の流れに沿った長さ（6〜60）
	UPROPERTY() double WaterDepthM = 0.2;	// 水の深さ（0.05〜0.4）
};

USTRUCT()
struct EVSWORLDCORE_API FEvsRiverDef
{
	GENERATED_BODY()

	UPROPERTY() FString Id;
	UPROPERTY() FString Name;
	UPROPERTY() double WidthM = 20.0;
	UPROPERTY() double DepthM = 3.0;
	UPROPERTY() TArray<FVector2D> Points;	// 上流から下流
	// 干上がった川（水の無い川床）。川床の掘り下げは普通の川と同じで、水面を作らず、歩ける地面として扱う。JSON のキーは "dry"。false のときは書かない（既存の世界のファイルを変えないため）
	UPROPERTY() bool Dry = false;	// UPROPERTY の bool は他の項目（AngleFixed・KeepTerrain）と同じく b を付けない名前にして、JSON のキーを "dry" にする
	// 物語の途中で水が戻る川の印（DEC-321）。干上がった川（dry）にだけ書ける。生成は水面の生成物（見えない・当たらない）を作り、
	// ゲームは SetRiverRefilled で水を戻す。JSON のキーは "refillable"。false のときは書かない
	UPROPERTY() bool Refillable = false;
	// 歩いて渡れる浅瀬（DEC-440）。水のある川にだけ書ける。JSON のキーは "fords"。空なら書かない
	UPROPERTY() TArray<FEvsFordDef> Fords;
};

// 倒木・大岩の列（DEC-317）：通れない線。主人公・仲間・敵とも越えられない（回り道をさせる）。
// 意味データの sketch.json の "barriers"（空なら書かない）。
USTRUCT()
struct EVSWORLDCORE_API FEvsBarrierDef
{
	GENERATED_BODY()

	UPROPERTY() FString Id;
	UPROPERTY() FString Name;
	UPROPERTY() FString Kind = TEXT("boulder");	// "boulder"（大岩の列）か "log"（倒木）
	UPROPERTY() TArray<FVector2D> Points;		// 線の点（m）。2〜128 点
	UPROPERTY() bool Closed = false;			// 最後の点から最初の点へも結ぶ。false なら書かない
};

namespace EvsBarrier
{
	// 列の太さの半分［m］。歩行格子と草木はこの幅を避け、人はこれに体の半径を足した距離まで近づける。
	inline constexpr double HalfThicknessM = 0.8;
	// 人を止める距離［m］：線から HalfThicknessM + 体の半径（0.4m）以内へは入れない。
	inline constexpr double BlockDistanceM = HalfThicknessM + 0.4;
	// 線分の端点を 2 つずつ並べる（A0, B0, A1, B1, …）。Closed なら最後から最初への線分も。
	EVSWORLDCORE_API void AppendSegments(const FEvsBarrierDef& Barrier, TArray<FVector2D>& OutPairs);
}

USTRUCT()
struct EVSWORLDCORE_API FEvsSketch
{
	GENERATED_BODY()

	UPROPERTY() TArray<FEvsMountainDef> Mountains;
	UPROPERTY() TArray<FEvsForestDef> Forests;
	UPROPERTY() TArray<FEvsRiverDef> Rivers;
	UPROPERTY() TArray<FEvsLandslideDef> Landslides;
	UPROPERTY() TArray<FEvsBarrierDef> Barriers;	// 倒木・大岩の列（DEC-317）。JSON のキーは "barriers"。空なら書かない	// 山崩れ（DEC-316）。JSON のキーは "landslides"。空なら書かない
	UPROPERTY() TArray<FEvsPassDef> Passes;		// 峠（DEC-440）。JSON のキーは "passes"。空なら書かない
	// 地形の分類ファイルの名前（世界のフォルダの中。例 "terrain_mask.evsmask"）。空なら使わず、楕円の山地で地形を作る。空なら書かない
};

// 地図画像から作った世界だけが持つ設定（terrain.json）。T1 のような世界は、このファイルを持たない。
// world.json・sketch.json に項目を足さないのは、既存の世界のファイルを1文字も変えないため（決定記録 DEC-114）。
USTRUCT()
struct EVSWORLDCORE_API FEvsTerrainMaskInfo
{
	GENERATED_BODY()

	UPROPERTY() double SeaLevelM = 0.0;		// 海と湖の水面の高さ
	UPROPERTY() FString TerrainMask;		// 世界のフォルダの中の分類ファイルの名前（空なら分類を使わない）
	UPROPERTY() FVector2D NoiseOriginM = FVector2D::ZeroVector;	// 起伏のノイズの原点（DEC-439）。0 なら書かない
};

USTRUCT()
struct EVSWORLDCORE_API FEvsGateDef
{
	GENERATED_BODY()

	UPROPERTY() FString Id;
	UPROPERTY() FString ConnectionId;
	UPROPERTY() double AngleDeg = 0.0;
	UPROPERTY() bool AngleFixed = false;
};

USTRUCT()
struct EVSWORLDCORE_API FEvsStreetDef
{
	GENERATED_BODY()

	UPROPERTY() FString Id;
	UPROPERTY() FString Kind;				// main / sub / access
	UPROPERTY() double WidthM = 5.0;
	UPROPERTY() TArray<FVector2D> Points;	// 町座標の折れ線
	UPROPERTY() FString GateId;
};

USTRUCT()
struct EVSWORLDCORE_API FEvsBuildingDef
{
	GENERATED_BODY()

	UPROPERTY() FString Id;
	UPROPERTY() FString Name;
	UPROPERTY() EEvsBuildingType Type = EEvsBuildingType::House;
	UPROPERTY() EEvsPlacement Placement = EEvsPlacement::Auto;
	UPROPERTY() FVector2D LocalPos = FVector2D::ZeroVector;	// 町座標
	UPROPERTY() double LocalYawDeg = 0.0;
	UPROPERTY() FString StreetId;
	// Placement が WorldFixed のときだけ使う。
	UPROPERTY() FVector2D WorldPos = FVector2D::ZeroVector;
	UPROPERTY() double WorldYawDeg = 0.0;
};

USTRUCT()
struct EVSWORLDCORE_API FEvsTownDef
{
	GENERATED_BODY()

	UPROPERTY() FString Id;
	UPROPERTY() FString Name;
	UPROPERTY() FVector2D Center = FVector2D::ZeroVector;
	UPROPERTY() double YawDeg = 0.0;
	UPROPERTY() double RadiusM = 80.0;
	UPROPERTY() EEvsTownLayout Layout = EEvsTownLayout::Organic;
	UPROPERTY() int64 Seed = 1;
	UPROPERTY() TMap<FString, int32> BuildingQuota;	// 種類の名前 → 数
	UPROPERTY() TArray<FEvsGateDef> Gates;
	UPROPERTY() TArray<FEvsStreetDef> Streets;
	UPROPERTY() TArray<FEvsBuildingDef> Buildings;
	// 町を横切ってよい川の ID。ここにある川は、町と川の距離の検査（CHK-03）を出さず、自動の建物は川の中心線から（川幅の半分 + 4m）以内に置かない。
	// JSON のキーは "riverCrossings"。空なら書かない
	UPROPERTY() TArray<FString> RiverCrossings;
	// 段々の町（山の城など）の段の数。0 は普通の町。2 から 6。町の地面が、登る向きに並ぶ平らな段と、中央の階段の道になる。
	// JSON のキーは "terraces"。0 なら書かない
	UPROPERTY() int32 Terraces = 0;
};

USTRUCT()
struct EVSWORLDCORE_API FEvsConnectionDef
{
	GENERATED_BODY()

	UPROPERTY() FString Id;
	UPROPERTY() FString FromTown;
	UPROPERTY() FString ToTown;
	UPROPERTY() double WidthM = 6.0;
	UPROPERTY() TArray<FVector2D> Waypoints;
	UPROPERTY() bool HasBridgeAt = false;
	UPROPERTY() FVector2D BridgeAt = FVector2D::ZeroVector;
	// 山道（DEC-331）：真なら、通れない勾配の判定を「1 回の移動の向きの勾配」で行い、急な面を斜めに横切って折り返しながら登る。道の幅だけが平らな棚になる。JSON のキーは "trail"。偽のときは書かない。
	UPROPERTY() bool Trail = false;
	// 片方の端が町でなく点の道（洞窟の口・舟着き場へ向かう道。DEC-437）：真なら ToTown は空で、道は ToPoint（世界の m）で終わる。
	// 門は FromTown の側にだけできる。JSON のキーは "hasToPoint" と "toPoint"。偽のときは、どちらも書かない。
	UPROPERTY() bool HasToPoint = false;
	UPROPERTY() FVector2D ToPoint = FVector2D::ZeroVector;
};

USTRUCT()
struct EVSWORLDCORE_API FEvsBridgeDef
{
	GENERATED_BODY()

	UPROPERTY() FString Id;
	UPROPERTY() FString ConnectionId;
	UPROPERTY() FString RiverId;
	// 物語の途中で外せる、橋の真ん中の長さ［m］（DEC-321）。0 なら外せない。JSON のキーは "removableSpanM"。0 のときは書かない。
	// 町を横切る川の橋（ConnectionId が町の ID、Id が「町ID/川ID」）もここに書ける（街道の橋でなくても、外せる長さだけは意味データに持つ）。
	UPROPERTY() double RemovableSpanM = 0.0;
};

USTRUCT()
struct EVSWORLDCORE_API FEvsRoads
{
	GENERATED_BODY()

	UPROPERTY() TArray<FEvsConnectionDef> Connections;
	UPROPERTY() TArray<FEvsBridgeDef> Bridges;
};

USTRUCT()
struct EVSWORLDCORE_API FEvsProtectArea
{
	GENERATED_BODY()

	UPROPERTY() FString Id;
	UPROPERTY() FString Name;
	UPROPERTY() TArray<FVector2D> Polygon;
	UPROPERTY() bool KeepTerrain = true;
	UPROPERTY() bool NoRoad = true;
	UPROPERTY() bool NoVegetation = true;
	UPROPERTY() bool NoBuilding = true;
};

USTRUCT()
struct EVSWORLDCORE_API FEvsProtect
{
	GENERATED_BODY()

	UPROPERTY() TArray<FEvsProtectArea> Areas;
};

// 敵の群れ 1 つ（図鑑の敵を、世界のどこに何匹置くか）。意味は GameData/scenario_minimal.json の enemyGroups と同じ。
// ただし位置は、場面の中心からの差ではなく世界座標（m）。
USTRUCT()
struct EVSWORLDCORE_API FEvsWorldEnemyGroup
{
	GENERATED_BODY()

	UPROPERTY() FString Id;
	UPROPERTY() FString UnitType;				// GameData/unit_types.json の図鑑の敵の id
	UPROPERTY() int32 Count = 1;				// 1 以上
	UPROPERTY() FVector2D Center = FVector2D::ZeroVector;	// 世界座標［m］
	UPROPERTY() double SpreadM = 10.0;			// 散らばりの半径［m］。0 以上
};

// 敵の群れの一覧（enemies.json）。1 つも無い世界は、このファイルを持たない。
// 世界のレベルで遊ぶとき、ここの群れと仮の場面（scenario_minimal.json）の群れを両方出す（DEC-287）。
USTRUCT()
struct EVSWORLDCORE_API FEvsWorldEnemies
{
	GENERATED_BODY()

	UPROPERTY() TArray<FEvsWorldEnemyGroup> Groups;
};

// 世界の宝箱の中身の 1 行（品と個数）。意味は GameData/scenario_minimal.json の chests の items と同じ。
USTRUCT()
struct EVSWORLDCORE_API FEvsWorldChestItem
{
	GENERATED_BODY()

	UPROPERTY() FString Item;					// GameData/items.json の品の id
	UPROPERTY() int32 Count = 1;				// 1〜99
};

// 世界の宝箱 1 つ（DEC-289）。決まりは仮の場面の宝箱と同じ（鍵なし・中身は決まった品・くじなし。DEC-247）。
// 位置は世界座標（m）。Id は開けた記録（進行の印 chest.<Id>）の名前になるので、置いた後は変えない。
USTRUCT()
struct EVSWORLDCORE_API FEvsWorldChest
{
	GENERATED_BODY()

	UPROPERTY() FString Id;
	UPROPERTY() FVector2D Center = FVector2D::ZeroVector;	// 世界座標［m］
	UPROPERTY() TArray<FEvsWorldChestItem> Items;			// 1 行以上
	// 開く印（DEC-457）：この進行の印が立つまで開かない（例 "story.boss_hoshi_cave"）。印は敵の種類の defeatFlag が立てる。
	// 空なら初めから開く。空のときは JSON に書かない。
	UPROPERTY() FString OpenFlag;
};

// 宝箱の一覧（chests.json）。1 つも無い世界は、このファイルを持たない（敵の群れと同じ扱い）。
// 世界のレベルで遊ぶとき、ここの宝箱と仮の場面の宝箱を両方出す（DEC-289）。
USTRUCT()
struct EVSWORLDCORE_API FEvsWorldChests
{
	GENERATED_BODY()

	UPROPERTY() TArray<FEvsWorldChest> Chests;
};

// ダンジョンの仕掛け 1 つ（DEC-309・310）。並び（EvsDungeon の文字の行）は変えず、並びのマスを指して持つ。
// Kind：door（閉じている間は壁と同じ）・switch（踏むと Target の扉が開く）・lock（鍵を使って開ける扉。Item が鍵の持ち物）。
// 扉と鍵穴は通路のマス（'+'）に、スイッチは部屋か通路のマスに置く。
USTRUCT()
struct EVSWORLDCORE_API FEvsWorldGimmick
{
	GENERATED_BODY()

	UPROPERTY() FString Id;			// ダンジョンの中でいちばん小さい名前（例 "door1"・"switch1"）
	UPROPERTY() FString Kind;		// "door"・"switch"・"lock"
	UPROPERTY() int32 Col = 0;		// 並びのマス（列・行）
	UPROPERTY() int32 Row = 0;
	UPROPERTY() FString Target;		// switch：開ける扉の Id
	UPROPERTY() FString Item;		// lock：使う持ち物の ID（例 "tool_kagi"）
};

// 世界のダンジョン 1 つ（DEC-290）。並び（部屋と通路。WFC で作ったもの）を位置ごとここに持つので、レベルはこの文書だけで組み立てられる。
// 中の宝箱と敵の群れも、ここに持つ（野の宝箱 chests.json・野の群れ enemies.json と分け、置き直しが互いを消さないようにする）。
// 位置はどれも世界座標（m）。入口は並びの入口のマス（'E'）の中心。並び全体の長方形には植生を立てない。
USTRUCT()
struct EVSWORLDCORE_API FEvsWorldDungeon
{
	GENERATED_BODY()

	UPROPERTY() FString Id;					// DGN-nnnnnn
	UPROPERTY() FString Key;				// 置き方の表（GameData/world_dungeon_plan.json）の名前
	UPROPERTY() FString Name;				// 画面に出す名前
	UPROPERTY() FString Kind;				// "cave"（洞窟の敵も出る）か "tower"
	UPROPERTY() int32 Tier = 1;				// 敵と宝の段（world_enemy_plan.json と同じ段）
	UPROPERTY() FEvsDungeonLayout Layout;	// OriginM は世界の位置に合わせたもの
	UPROPERTY() TArray<FEvsWorldChest> Chests;
	UPROPERTY() TArray<FEvsWorldEnemyGroup> EnemyGroups;
	UPROPERTY() TArray<FEvsWorldGimmick> Gimmicks;	// 仕掛け（DEC-310）。無ければ空
	// 出口の先（DEC-333。坑道）。立てると、並びの出口のマス（'X'）に立ったとき、入口へ戻らず世界のこの点（m）へ出る。
	// 立てない（既定）ダンジョンは、これまでどおり。
	UPROPERTY() bool bHasExitTo = false;
	UPROPERTY() double ExitToX = 0.0;
	UPROPERTY() double ExitToY = 0.0;
	// 両口（DEC-437）：立てると、出口の先の点から中へも入れる（出口のマスの隣に出る）。bHasExitTo と一緒にだけ使う。
	// JSON のキーは "bExitTwoWay"。偽のときは書かない。
	UPROPERTY() bool bExitTwoWay = false;
};

// ダンジョンの一覧（dungeons.json）。1 つも無い世界は、このファイルを持たない（敵の群れ・宝箱と同じ扱い）。
USTRUCT()
struct EVSWORLDCORE_API FEvsWorldDungeons
{
	GENERATED_BODY()

	UPROPERTY() TArray<FEvsWorldDungeon> Dungeons;
};

// 始めの町の指定（start.json）。無い世界・TownId が空の世界は、これまでどおり生成側が決める
// （街道でつながった組のうち町の数が最も多い組の、半径が最も大きい町。同点なら ID が最小）。
// world.json に項目を足さないのは、指定を持たない世界のファイルを 1 文字も変えないため（DEC-114・敵の群れと同じ扱い）。
USTRUCT()
struct EVSWORLDCORE_API FEvsWorldStart
{
	GENERATED_BODY()

	UPROPERTY() FString TownId;
};

// 意味データの全体。world.json・sketch.json・towns/*.json・roads.json・protect.json に分けて保存する。
// 敵の群れがあるときだけ enemies.json、宝箱があるときだけ chests.json、ダンジョンがあるときだけ dungeons.json、始めの町を指定したときだけ start.json も書く。項目が無い古い世界は、そのまま読める（版は上げない）。
USTRUCT()
struct EVSWORLDCORE_API FEvsWorldDoc
{
	GENERATED_BODY()

	UPROPERTY() FEvsWorldSettings World;
	UPROPERTY() FEvsSketch Sketch;
	UPROPERTY() TArray<FEvsTownDef> Towns;
	UPROPERTY() FEvsRoads Roads;
	UPROPERTY() FEvsProtect Protect;
	UPROPERTY() FEvsWorldEnemies Enemies;
	UPROPERTY() FEvsWorldChests Chests;		// 宝箱（無ければ chests.json を持たない）
	UPROPERTY() FEvsWorldDungeons Dungeons;	// ダンジョン（無ければ dungeons.json を持たない。DEC-290）
	UPROPERTY() FEvsWorldStart Start;		// 始めの町の指定（空なら指定なし）

	// 地形の分類の画素（sketch.terrainMask を読んだもの）。JSON には入らない。作った後は変えないので共有する。
	// 地図画像から作った世界の設定（terrain.json）。TerrainMask が空なら、分類を使わない。
	UPROPERTY() FEvsTerrainMaskInfo Terrain;
	// Terrain.TerrainMask が空でなければ、Load が読む。Save はこれを書く。
	TSharedPtr<const FEvsTerrainMask> TerrainMaskData;

	FEvsTownDef* FindTown(const FString& TownId);
	const FEvsTownDef* FindTown(const FString& TownId) const;
	FEvsBuildingDef* FindBuilding(const FString& BuildingId, FEvsTownDef** OutTown = nullptr);
	const FEvsBuildingDef* FindBuilding(const FString& BuildingId) const { return const_cast<FEvsWorldDoc*>(this)->FindBuilding(BuildingId); }

	// 基本地形の計算に使う設定を取り出す。
	FEvsTerrainSettings MakeTerrainSettings() const;

	// 地形の分類から高さを作るときの設定（種・水面・平地の高さは world.json から。他は既定）。
	FEvsMaskTerrainSettings MakeMaskTerrainSettings() const;

	// 基本地形の計算を作る。分類（TerrainMaskData）があればその高さ、なければ MakeTerrainSettings と山地の楕円。
	// 分類があると、呼ぶたびに高さの表を作る（1024 x 1024 で数百ミリ秒の見込み）。繰り返し呼ぶなら使い回すこと。
	FEvsTerrainSampler MakeTerrainSampler() const;
};

// 城の石段・脇の坂・荷入れ口の寸法（BuildCastle・歩く面の高さの表・町の目印・城の試験が共有する）。単位は m。
// 城の局所の座標は、X が正面（奥行）の向き、Y が正面に向かって右。底面は X が ±奥行/2、Y が ±FootprintHalfWidthM。
namespace EvsCastle
{
	inline constexpr double StairLengthM = 8.0;	// 正面の手前の階段の長さ（底面の奥行の内側）
	inline constexpr int32 StairSteps = 8;
	inline constexpr double StepRiseM = 0.3;		// 1 段の高さ。階段の上（城門の床）は 2.4m
	inline constexpr double GateHalfWidthM = 2.5;
	inline constexpr double StairHalfWidthM = 5.0;	// 階段の幅の半分（幅 10m）
	inline constexpr double GateHeightM = 5.0;
	inline constexpr double PodiumM = StairSteps * StepRiseM;	// 本体の床の高さ（地面より）。階段の上と同じ

	// 脇の坂と荷入れ口（【仮】）。本体の右の側面（局所の +Y 側）の外に、石段とは別のゆるい坂を付ける。
	inline constexpr double KeepHalfWidthM = 15.0;		// 本体の壁の位置（中心から側面の外面まで。幅 30m）
	inline constexpr double RampWidthM = 4.0;			// 坂の幅（歩く面の高さの表が 4m 升目なので、どの升目の列にも 1 点が入る幅）
	inline constexpr double FootprintHalfWidthM = KeepHalfWidthM + RampWidthM;	// 底面の幅の半分（坂の分だけ右へ広い。底面の幅 38m）
	inline constexpr double RampSlopeLengthM = 17.0;	// 坂の長さ（正面の縁から奥へ）。勾配は PodiumM / これ = 約 14.1%
	inline constexpr double RampMaxGradient = 0.15;		// 坂の勾配の上限（15%）
	inline constexpr double CargoGateFromFrontM = 19.0;	// 荷入れ口の中心の、正面の縁からの距離（坂を上りきった先の平らな踊り場の中ほど）
	inline constexpr double CargoGateHalfWidthM = 2.0;	// 荷入れ口の幅 4m
	inline constexpr double CargoGateHeightM = 4.0;
	inline constexpr double RampLandingBackM = 3.0;		// 踊り場の、荷入れ口の中心から奥側の長さ
	inline constexpr double RampCenterY = KeepHalfWidthM + RampWidthM * 0.5;	// 坂の中心線の、城の中心からの横の距離

	// 正面の縁から奥へ Dist（m）の所の坂の高さ（地面より）。縁より手前は 0、坂を上りきった先は PodiumM。
	inline double RampHeightM(double DistFromFrontM)
	{
		return PodiumM * FMath::Clamp(DistFromFrontM / RampSlopeLengthM, 0.0, 1.0);
	}

	// 脇の坂の下（底面の正面の縁の上。坂の中心線。世界座標 m）。奥行 DepthM は計画の建物の SizeM.X。正面に向かって右が +Y。
	inline FVector2D RampFootM(const FVector2D& WorldPosM, double WorldYawDeg, double DepthM)
	{
		const double Yaw = FMath::DegreesToRadians(WorldYawDeg);
		const FVector2D Front(FMath::Cos(Yaw), FMath::Sin(Yaw));
		const FVector2D Right(-Front.Y, Front.X);
		return WorldPosM + Front * (DepthM * 0.5) + Right * RampCenterY;
	}

	// 荷入れ口の前（踊り場の、荷入れ口の中心の外。坂の中心線の上。世界座標 m）。地面より PodiumM 高い。
	inline FVector2D CargoGateM(const FVector2D& WorldPosM, double WorldYawDeg, double DepthM)
	{
		const double Yaw = FMath::DegreesToRadians(WorldYawDeg);
		const FVector2D Front(FMath::Cos(Yaw), FMath::Sin(Yaw));
		const FVector2D Right(-Front.Y, Front.X);
		return WorldPosM + Front * (DepthM * 0.5 - CargoGateFromFrontM) + Right * RampCenterY;
	}
}

// 大階段（EEvsBuildingType::GrandStair。DEC-324）の寸法と歩く面の高さ。単位は m。城（EvsCastle）の定数・形とは独立で、城の結果は変わらない。
// 局所の座標は城と同じ：X が正面（奥行）の向き、Y が正面に向かって右。底面は X が ±DepthM/2、Y が ±FootprintHalfWidthM。
// 正面（石段の下）が下層街の側で、奥の踊り場から上の街道へ出る。値はすべて【仮】。
namespace EvsGrandStair
{
	inline constexpr double StairLengthM = 8.0;		// 正面の手前の石段の長さ
	inline constexpr int32 StairSteps = 8;
	inline constexpr double StepRiseM = 0.25;		// 1 段の高さ（城は 0.3m）。踊り場は 2.0m
	inline constexpr double PodiumM = StairSteps * StepRiseM;	// 踊り場の高さ（地面より）
	inline constexpr double StairHalfWidthM = 4.0;	// 石段の幅の半分（幅 8m）
	inline constexpr double LandingDepthM = 8.0;	// 踊り場の奥行（石段の奥）
	inline constexpr double LandingHalfWidthM = 5.0;	// 踊り場の幅の半分（幅 10m）
	inline constexpr double RampWidthM = 4.0;		// 荷車坂の幅（歩く面の高さの表が 4m 升目なので、どの升目の列にも 1 点が入る幅）
	inline constexpr double RampSlopeLengthM = 14.0;	// 荷車坂の長さ（正面の縁から奥へ）。勾配は PodiumM / これ = 約 14.3%
	inline constexpr double RampMaxGradient = 0.15;	// 荷車坂の勾配の上限（15%）
	inline constexpr double DepthM = StairLengthM + LandingDepthM;	// 底面の奥行
	inline constexpr double FootprintHalfWidthM = LandingHalfWidthM + RampWidthM;	// 底面の幅の半分（幅 18m。左は 4m の余白）

	// 正面の縁から奥へ Dist（m）の所の荷車坂の高さ（地面より）。縁より手前は 0、上りきった先は PodiumM。
	inline double RampHeightM(double DistFromFrontM)
	{
		return PodiumM * FMath::Clamp(DistFromFrontM / RampSlopeLengthM, 0.0, 1.0);
	}

	// 局所の点 (T, SignedS)（T は正面の向き、SignedS は右が正）の、歩く面の高さ（地面より）。
	// 踊り場・石段・荷車坂の上なら true と高さを返す。底面の外や、地面のままの所（石段の脇・左の余白）は false。
	inline bool SurfaceHeightM(double T, double SignedS, double& OutHeightM)
	{
		const double HX = DepthM * 0.5;
		const double S = FMath::Abs(SignedS);
		if (T < -HX || T > HX || S > FootprintHalfWidthM)
		{
			return false;
		}
		const double LandingFront = HX - StairLengthM;
		if (S <= LandingHalfWidthM && T <= LandingFront)
		{
			OutHeightM = PodiumM;
			return true;
		}
		if (S <= StairHalfWidthM && T > LandingFront)
		{
			const int32 Step = FMath::Clamp(FMath::CeilToInt32(HX - T), 1, StairSteps);
			OutHeightM = Step * StepRiseM;
			return true;
		}
		if (SignedS > LandingHalfWidthM)
		{
			OutHeightM = RampHeightM(HX - T);
			return true;
		}
		return false;
	}

	// 以下は世界座標 m の点。WorldPosM・WorldYawDeg は計画の建物の位置と向き。正面に向かって右が +Y。
	// 石段の下（正面の縁の外 1.5m。下層街の側）。
	inline FVector2D StairFootM(const FVector2D& WorldPosM, double WorldYawDeg)
	{
		const double Yaw = FMath::DegreesToRadians(WorldYawDeg);
		return WorldPosM + FVector2D(FMath::Cos(Yaw), FMath::Sin(Yaw)) * (DepthM * 0.5 + 1.5);
	}
	// 荷車坂の下（正面の縁の上。坂の中心線。地面の高さ）。
	inline FVector2D RampFootM(const FVector2D& WorldPosM, double WorldYawDeg)
	{
		const double Yaw = FMath::DegreesToRadians(WorldYawDeg);
		const FVector2D Front(FMath::Cos(Yaw), FMath::Sin(Yaw));
		const FVector2D Right(-Front.Y, Front.X);
		return WorldPosM + Front * (DepthM * 0.5) + Right * (LandingHalfWidthM + RampWidthM * 0.5);
	}
	// 踊り場の中心（地面より PodiumM 高い）。
	inline FVector2D LandingCenterM(const FVector2D& WorldPosM, double WorldYawDeg)
	{
		const double Yaw = FMath::DegreesToRadians(WorldYawDeg);
		return WorldPosM + FVector2D(FMath::Cos(Yaw), FMath::Sin(Yaw)) * (-DepthM * 0.5 + LandingDepthM * 0.5);
	}
}

namespace EvsWorldDocOps
{
	// 長さは mm、角度は 0.01 度に丸める。文書へ値を入れるときに必ず通す（決定記録 DEC-059）。
	EVSWORLDCORE_API double QuantizeLength(double ValueM);
	EVSWORLDCORE_API double QuantizeAngle(double ValueDeg);
	EVSWORLDCORE_API FVector2D QuantizePoint(const FVector2D& PointM);

	// 新しい ID を発番する。番号は全種類共通で、二度と使わない。
	EVSWORLDCORE_API FString IssueId(FEvsWorldDoc& Doc, const TCHAR* Prefix);

	// 文書全体の制約を確かめる（02_意味データ.md「文書全体の制約」の 1〜7）。
	// 違反を OutErrors へ足し、違反がなければ true を返す。
	// 制約 3（門と接続の 1 対 1）は重複と端でない町の門を、制約 7（建物の数）は種類ごとの上限超えを違反にする。
	// 足りない門や建物は補完が足すので違反にしない（DEC-164）。
	EVSWORLDCORE_API bool Validate(const FEvsWorldDoc& Doc, TArray<FString>& OutErrors);

	// 町座標 → 世界座標。
	EVSWORLDCORE_API FVector2D TownToWorld(const FEvsTownDef& Town, const FVector2D& LocalPos);
	EVSWORLDCORE_API FVector2D WorldToTown(const FEvsTownDef& Town, const FVector2D& WorldPos);
	// 接続の終わりの点（世界の m）：町で終わる道は町の中心、点で終わる道は ToPoint。どちらも無ければ false。
	EVSWORLDCORE_API bool ConnectionEndM(const FEvsWorldDoc& Doc, const FEvsConnectionDef& Connection, FVector2D& OutEndM);

	// 建物の種類ごとの底面の寸法［m］（幅＝正面の長さ、奥行、高さ）。03_生成規則.md の定数表。
	EVSWORLDCORE_API FVector BuildingSizeM(EEvsBuildingType Type);

	// 町の半径・割り当て（buildingQuota）に縛られない目印の建物（城・大階段）か。手置きだけで、町の外にまたがってよく、数も割り当てに数えない。
	EVSWORLDCORE_API bool IsLandmarkBuilding(EEvsBuildingType Type);

	// 人が底面の上を歩ける建物（大階段）か。歩ける升目の計算で、底面を通れない升目にしない。
	EVSWORLDCORE_API bool IsWalkableStructure(EEvsBuildingType Type);
}

namespace EvsWorldDocIO
{
	// フォルダー（WorldData/<世界ID>/）から読む。失敗したら理由を OutErrors へ入れて false を返す。
	// 読んだ後に Validate を通し、違反があれば読み込みを拒否する（自動で直さない）。
	EVSWORLDCORE_API bool Load(const FString& Directory, FEvsWorldDoc& OutDoc, TArray<FString>& OutErrors);

	// フォルダーへ書く。一時ファイルへ書き、読み直して確かめてから置き換える。
	EVSWORLDCORE_API bool Save(const FString& Directory, const FEvsWorldDoc& Doc, TArray<FString>& OutErrors);
}
