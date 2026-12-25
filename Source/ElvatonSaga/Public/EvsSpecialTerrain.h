#pragma once

#include "CoreMinimal.h"
#include "EvsFootingData.h"
#include "EvsSpecialTerrain.generated.h"

// 説明書の地形（仕様書 04.02.04、決定記録 DEC-327）。GameData/special_terrain.json。
// 溶岩の川と地底湖はダンジョンのマス（GameData/world_dungeon_plan.json の lava・underLake）、湿原は足場の表（footing_areas.json の marsh）。
// ここは、野に置く流砂と霧の海の表と、溶岩・流砂・霧の海の決まり（純粋な計算）を持つ。座標は世界の座標（m。X が北・Y が東）。

USTRUCT()
struct ELVATONSAGA_API FEvsQuicksandDef
{
	GENERATED_BODY()

	UPROPERTY() FName Id;
	UPROPERTY() FString World;						// 世界の ID（W1 など）
	UPROPERTY() FString Town;						// 運ばれる先の町の ID（その町の外れで目覚める）
	UPROPERTY() TArray<FEvsFootingPoint> Polygon;	// 流砂の形（点が 3 つ以上）
};

// 霧の海の内側の四角（m。X が北・Y が東）。
USTRUCT()
struct ELVATONSAGA_API FEvsFogBox
{
	GENERATED_BODY()

	UPROPERTY() double MinX = 0.0;
	UPROPERTY() double MinY = 0.0;
	UPROPERTY() double MaxX = 0.0;
	UPROPERTY() double MaxY = 0.0;
};

USTRUCT()
struct ELVATONSAGA_API FEvsFogSeaDef
{
	GENERATED_BODY()

	UPROPERTY() FString World;
	// 霧の海の内側の四角の半分の大きさ（m。世界の中心から）。これより外の深い海が霧の海。
	UPROPERTY() double InsideHalfM = 0.0;
	// 霧の内側を、世界の端でなく陸のまわりに狭める四角（どれかの中なら内側。DEC-441）。空なら上の四角だけ。
	UPROPERTY() TArray<FEvsFogBox> Boxes;
	// 立つと霧が晴れる進行の印（DEC-441）。晴れると壁が消え、Boxes の外へも出られる。世界の端（InsideHalfM）は越えられないまま。空なら晴れない。
	UPROPERTY() FName Until;
};

USTRUCT()
struct ELVATONSAGA_API FEvsSpecialTerrainFile
{
	GENERATED_BODY()

	UPROPERTY() TArray<FEvsQuicksandDef> Quicksands;
	UPROPERTY() TArray<FEvsFogSeaDef> FogSeas;
};

namespace EvsSpecialTerrain
{
	// 溶岩の川（ラゴンの血）：サラマンダのかわを持っていなければ、1 秒にこれだけ体力が減る【仮】（説明書の伝承の案）。
	inline constexpr double LavaDamagePerSec = 50.0;
	// 溶岩を平気で歩ける品（利用者の答え。原作どおり敵のサラマンダが落とす。DEC-269）。
	ELVATONSAGA_API FName LavaWardItem();
	// 流砂に飲まれなくなる品（まほうのくつ。デルランの 1 つ目の姿を倒すと手に入る。DEC-355(5)・376(1)）。ぬかるみ・岩場・湿原の遅さは変えない。
	ELVATONSAGA_API FName QuicksandWardItem();
	// 流砂に運ばれた先：町の円の外へ、これだけ出た所【仮】。
	inline constexpr double OutskirtsOutsideM = 12.0;
	// 流砂に運ばれたことを覚える進行の印（ハダルの町の人が話を変える。イベントの条件では terrain.quicksand）。
	ELVATONSAGA_API FName QuicksandCarriedFlag();

	// 検査。ID が空か重複・世界か町が空・点が 3 つ未満・霧の海の大きさが 0 以下、を断る。
	ELVATONSAGA_API bool Validate(const FEvsSpecialTerrainFile& File, TArray<FString>& OutErrors);

	// 溶岩の被害。たまった端数（Carry）に Seconds 分を足し、整数になった分を返す（品があれば 0 で、端数も捨てる）。
	ELVATONSAGA_API int32 LavaDamage(double Seconds, bool bWarded, double& Carry);

	// 溶岩のそばの熱（説明書「近くは熱で体力が減る」。利用者の答え 2026-12-16「隣の 8 マスで 10」）：
	// 溶岩のマスの隣（斜めを含む 8 マス）では、1 秒にこれだけ減る【仮】。サラマンダのかわがあれば減らない。
	inline constexpr double HeatDamagePerSec = 10.0;
	ELVATONSAGA_API int32 HeatDamage(double Seconds, bool bWarded, double& Carry);
	// 溶岩のマスの範囲を、四方へ 1 マス広げた範囲（隣の 8 マスを含む 3×3 マス）。
	ELVATONSAGA_API FBox2D HeatBoxFor(const FBox2D& LavaBox, double CellM);
	enum class ELavaZone : uint8 { None, Heat, Lava };
	// 位置が溶岩の上か、熱の範囲（溶岩の上でない）か、どちらでもないか。溶岩が先。
	ELVATONSAGA_API ELavaZone LavaZoneAt(const TArray<FBox2D>& LavaBoxes, const TArray<FBox2D>& HeatBoxes, const FVector2D& PosM);

	// 位置（m）が入っている流砂（世界の ID が合うもの）。無ければ nullptr。
	ELVATONSAGA_API const FEvsQuicksandDef* QuicksandAt(const FEvsSpecialTerrainFile& File, const FString& WorldId, const FVector2D& PosM);
	// その位置で飲み込む流砂。まほうのくつを持っていれば（bWarded）いつも nullptr。
	ELVATONSAGA_API const FEvsQuicksandDef* QuicksandSwallowing(const FEvsSpecialTerrainFile& File, const FString& WorldId, const FVector2D& PosM, bool bWarded);

	// 町の外れ：町の中心から FromM の向きへ、町の半径 + OutskirtsOutsideM の所（FromM が中心と同じなら南）。
	ELVATONSAGA_API FVector2D OutskirtsM(const FVector2D& TownCenterM, double TownRadiusM, const FVector2D& FromM);

	// 霧の海の表（世界の ID が合うもの）。無ければ nullptr。
	ELVATONSAGA_API const FEvsFogSeaDef* FogSeaFor(const FEvsSpecialTerrainFile& File, const FString& WorldId);
	// 霧が晴れたか（Until の印が立っているか）。
	ELVATONSAGA_API bool IsFogLifted(const FEvsFogSeaDef& Fog, TFunctionRef<bool(FName)> HasFlag);
	// 進めない海か（深い海かどうかは呼ぶ側が確かめる）。晴れたあとは、世界の端の外だけ。
	ELVATONSAGA_API bool OutsideFogLine(const FEvsFogSeaDef& Fog, const FVector2D& PosM, bool bLifted = false);
	// 押し戻した位置：いちばん近い内側の四角の縁から、さらに PushInM 内へ。
	ELVATONSAGA_API FVector2D PushBackFromFog(const FEvsFogSeaDef& Fog, const FVector2D& PosM, bool bLifted = false, double PushInM = 4.0);

	// 霧の壁のひと区切り（深い海の所にだけ立てるかは、呼ぶ側が決める）。
	struct FFogWall
	{
		FVector2D AtM = FVector2D::ZeroVector;
		FVector2D OutDir = FVector2D::ZeroVector;	// 霧の外の向き
		bool bLight = false;						// 外の空に、霧の奥の光を置く区切りか
	};
	// 霧の内側の外まわりの壁。四角どうしが重なる所や、隣り合う境には立てない。
	ELVATONSAGA_API TArray<FFogWall> FogWalls(const FEvsFogSeaDef& Fog, double SegmentM, int32 LightEverySegments);
}
