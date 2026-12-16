#pragma once

#include "CoreMinimal.h"
#include "EvsWorldDoc.h"

// 意味データへの編集操作。画面の操作も、画面なしの実行入口も、ここを通す
// （仕様書/実装仕様/M1_レベルエディター/04_自動整合と検査.md「編集操作の一覧」）。
//
// 【暫定】いま有るのは、建物・町・街道の接続の足す／動かす／消す、町の設定、川の制御点を動かす、である。
// どの操作も、補完（EvsWorldComplete、DEC-128）した写しへ当て、成り立てば文書を置き換える。
// ここで見るのは「町の半径の内側か」「手置きの建物どうしの底面が重ならないか」「世界の範囲か」だけで、
// 地形・街路・入口・街道・川との整合は、呼び出し側（専用タブ）が検査（EvsWorldCheck）で確かめる。
//
// どの操作も、成立しなければ文書を変えずに false を返し、理由を OutError へ入れる。
namespace EvsWorldEdit
{
	// 建物を足す。配置は Manual。新しい建物の ID を OutBuildingId へ入れる。
	// 足すと、その種類の数（BuildingQuota）も1つ増える。消すと1つ減る。
	EVSWORLDCORE_API bool AddBuilding(FEvsWorldDoc& Doc, const FString& TownId, EEvsBuildingType Type,
		const FVector2D& LocalPos, double LocalYawDeg, FString& OutBuildingId, FString& OutError);

	// 建物を動かす。動かした建物は Manual になる。
	EVSWORLDCORE_API bool MoveBuilding(FEvsWorldDoc& Doc, const FString& BuildingId,
		const FVector2D& NewLocalPos, double NewLocalYawDeg, FString& OutError);

	// 建物を消す。ID は欠番にし、再利用しない。
	EVSWORLDCORE_API bool RemoveBuilding(FEvsWorldDoc& Doc, const FString& BuildingId, FString& OutError);

	// 町を動かす。建物は町座標を保って一緒に動く。
	EVSWORLDCORE_API bool MoveTown(FEvsWorldDoc& Doc, const FString& TownId, const FVector2D& NewCenter, FString& OutError);

	// 町を足す。半径は 60〜400m。置き場所の判定は MoveTown と同じ（世界の範囲の内側、ほかの町と半径の和 + 100m 以上）。
	// 名前は ID と同じ、形式は Organic、建物の数は House 20・Shop 6・Inn 2・Temple 1・Hall 1。新しい町の ID を OutTownId へ入れる。
	EVSWORLDCORE_API bool AddTown(FEvsWorldDoc& Doc, const FVector2D& Center, double RadiusM, FString& OutTownId, FString& OutError);

	// 町を消す。所属する建物、その町につながる接続（とその橋）、相手の町の門のうち消える接続に属するものも一緒に消える。
	// 消えた ID（町・建物・接続・橋・門）を OutRemovedIds へ入れる。ID は欠番にし、再利用しない。
	EVSWORLDCORE_API bool RemoveTown(FEvsWorldDoc& Doc, const FString& TownId, TArray<FString>& OutRemovedIds, FString& OutError);

	// 街道の接続を足す。同じ町どうし・町が無い・同じ組（向きを問わない）がすでにある、は断る。
	// 両端の門は、次の補完（EvsTownLayout::CompleteGates）が接続から作るので、ここでは書かない。
	EVSWORLDCORE_API bool AddConnection(FEvsWorldDoc& Doc, const FString& FromTown, const FString& ToTown, FString& OutConnectionId, FString& OutError);

	// 街道の接続を消す。その接続に属する門と橋も消える。
	EVSWORLDCORE_API bool RemoveConnection(FEvsWorldDoc& Doc, const FString& ConnectionId, FString& OutError);

	// 町の設定を変える（町だけ広げる・形式を変える。03「規模の変更」）。変えない項目は空のまま渡す。
	// 半径は 60〜400、建物の数の合計は 1〜120。形式か町の種を変えたら、その町の街路と自動の建物を作り直す（02「街路と区画の安定性」）。
	struct FTownSettings
	{
		TOptional<double> RadiusM;
		TMap<FString, int32> BuildingQuota;		// 種類の名前 → 数。入っている種類だけ変える
		TOptional<EEvsTownLayout> Layout;
		TOptional<int64> Seed;
		TOptional<FString> Name;		// 町の名前（空でない・64 文字まで）
	};
	EVSWORLDCORE_API bool SetTown(FEvsWorldDoc& Doc, const FString& TownId, const FTownSettings& Settings, FString& OutError);

	// 始めの町を指定する。町が無ければ断る。空の ID は指定を外す（生成側の決まりに戻る）。町を消すと、その町の指定は外れる。
	EVSWORLDCORE_API bool SetStartTown(FEvsWorldDoc& Doc, const FString& TownId, FString& OutError);

	// 川の制御点を動かす。点は世界座標。端の点も動かせる（世界の外へ出す決まりは検査 CHK-12 が見る）。
	EVSWORLDCORE_API bool MoveRiverPoint(FEvsWorldDoc& Doc, const FString& RiverId, int32 Index, const FVector2D& NewPos, FString& OutError);

	// 町の向き（YawDeg）を変える。建物の町座標は変えない（町と一緒に回る）。角度は -180〜180 に正規化する。
	EVSWORLDCORE_API bool RotateTown(FEvsWorldDoc& Doc, const FString& TownId, double NewYawDeg, FString& OutError);

	// 山地・森の中心と向きを変える。中心は世界の範囲の内側に限る。
	EVSWORLDCORE_API bool MoveMountain(FEvsWorldDoc& Doc, const FString& MountainId, const FVector2D& NewCenter, double NewYawDeg, FString& OutError);
	EVSWORLDCORE_API bool MoveForest(FEvsWorldDoc& Doc, const FString& ForestId, const FVector2D& NewCenter, double NewYawDeg, FString& OutError);

	// 街道の中継点（Waypoints[Index]）を動かす。点は世界座標で、世界の範囲の内側に限る。
	// Index が -2 のときは橋の固定点（BridgeAt）。HasBridgeAt が真のときだけ動かせる。ほかの範囲外の添字は断る。
	EVSWORLDCORE_API bool MoveWaypoint(FEvsWorldDoc& Doc, const FString& ConnectionId, int32 Index, const FVector2D& NewPos, FString& OutError);
	// 街道の中継点を Index の位置へ足す・消す（04「街道の中継点・橋の位置を固定する」。DEC-165）。中継点は 8 点まで。点は世界の範囲の内側。
	EVSWORLDCORE_API bool AddWaypoint(FEvsWorldDoc& Doc, const FString& ConnectionId, int32 Index, const FVector2D& Pos, FString& OutError);
	EVSWORLDCORE_API bool RemoveWaypoint(FEvsWorldDoc& Doc, const FString& ConnectionId, int32 Index, FString& OutError);
	// 橋の位置を固定する（Pos を渡す）・固定を外す（渡さない）。
	EVSWORLDCORE_API bool SetBridgeAt(FEvsWorldDoc& Doc, const FString& ConnectionId, TOptional<FVector2D> Pos, FString& OutError);

	// 保護範囲の頂点（Polygon[Index]、世界座標）を動かす。世界の範囲の外へ出る・多角形が自分と交わる（辺どうしが交差する）なら断る。
	EVSWORLDCORE_API bool MoveProtectVertex(FEvsWorldDoc& Doc, const FString& AreaId, int32 Index, const FVector2D& NewPos, FString& OutError);

	// ID を指定して消す。無ければ断る。ID は欠番にし、再利用しない。
	EVSWORLDCORE_API bool RemoveMountain(FEvsWorldDoc& Doc, const FString& MountainId, FString& OutError);
	EVSWORLDCORE_API bool RemoveForest(FEvsWorldDoc& Doc, const FString& ForestId, FString& OutError);
	EVSWORLDCORE_API bool RemoveProtectArea(FEvsWorldDoc& Doc, const FString& AreaId, FString& OutError);

	// 建物を複製する。同じ種類・同じ向きの建物を新しい ID で Manual として、町座標で OffsetLocal だけずらした位置へ足す
	// （判定と建物の数の増やし方は AddBuilding と同じ）。新しい ID を OutNewId へ入れる。
	EVSWORLDCORE_API bool DuplicateBuilding(FEvsWorldDoc& Doc, const FString& BuildingId, const FVector2D& OffsetLocal, FString& OutNewId, FString& OutError);

	// 建物を世界固定にする・解除する（04「編集操作の一覧」）。位置と向きは変えない：固定するときは今の町座標から世界座標を、
	// 解除するときは世界座標から町座標を求めて Manual にする。自動で並べた建物を固定すると、手置きの扱いになる（数は変えない）。
	EVSWORLDCORE_API bool SetBuildingWorldFixed(FEvsWorldDoc& Doc, const FString& BuildingId, bool bWorldFixed, FString& OutError);

	// 町を再レイアウトする（02「街路と区画の安定性」）。形式と種はそのままで、保存された街路と自動の建物を捨て、補完に作り直させる。
	// 手置き・世界固定の建物は残す。
	EVSWORLDCORE_API bool RelayoutTown(FEvsWorldDoc& Doc, const FString& TownId, FString& OutError);

	// 町の門を付け直す（03 の G4「門」。DEC-152）：門（固定の門も）と、保存された街路・自動の建物を捨て、補完に作り直させる。
	// 新しい門は相手の町への方位に向く。手置き・世界固定の建物は残す。
	EVSWORLDCORE_API bool ResetGates(FEvsWorldDoc& Doc, const FString& TownId, FString& OutError);
	// 町の段の数（terraces）を変える。0 は普通の町、2〜6 は段々の町。今と同じ値は断る。
	// 地面と街路の並びが変わるので、門・街路・自動の建物を ResetGates と同じように捨て、補完に作り直させる。手置き・世界固定の建物は残す。
	EVSWORLDCORE_API bool SetTerraces(FEvsWorldDoc& Doc, const FString& TownId, int32 Count, FString& OutError);
	// 山道（DEC-331）を足す。折れ点どおりに結ぶ街道（trail）で、折れ点は 8 点を超えてよい（上限 256）。探索はしない。
	EVSWORLDCORE_API bool AddTrail(FEvsWorldDoc& Doc, const FString& FromTown, const FString& ToTown, const TArray<FVector2D>& Waypoints, FString& OutConnectionId, FString& OutError);
	// 世界の種を変える（04「編集操作の一覧」。全再生成）。今と同じ値や 0 以下は断る。
	EVSWORLDCORE_API bool SetWorldSeed(FEvsWorldDoc& Doc, int64 NewSeed, FString& OutError);

	// 保護範囲を足す（02「protect.json」）。多角形は世界座標の単純多角形（3〜32 点）。4 つの決まり（地形を守る・道／植生／建物を置かない）はすべて真で始める。
	EVSWORLDCORE_API bool AddProtectArea(FEvsWorldDoc& Doc, const TArray<FVector2D>& Polygon, FString& OutAreaId, FString& OutError);
	// 保護範囲の決まりを変える。入っている物だけ変える。
	struct FProtectSettings
	{
		TOptional<bool> KeepTerrain;
		TOptional<bool> NoRoad;
		TOptional<bool> NoVegetation;
		TOptional<bool> NoBuilding;
	};
	EVSWORLDCORE_API bool SetProtectArea(FEvsWorldDoc& Doc, const FString& AreaId, const FProtectSettings& Settings, FString& OutError);
	// 川の幅（6〜60m）と深さ（1〜6m）を変える（02「sketch.json」）。入っている物だけ変える。
	EVSWORLDCORE_API bool SetRiver(FEvsWorldDoc& Doc, const FString& RiverId, TOptional<double> WidthM, TOptional<double> DepthM, FString& OutError);

	// ---- 敵の群れ（enemies.json。図鑑の敵を世界のどこに何匹置くか）----
	// 群れを足す。ID は ENM-nnnnnn。位置は世界座標［m］で、世界の範囲の内側に限る（mm に丸める）。数は 1 以上、散らばりは 0 以上。
	// 種類の ID が unit_types.json にあるか、町の円の中か、は編集では見ない（検査 EvsWorldEnemies::Check が、誤り・注意として示す）。
	EVSWORLDCORE_API bool AddEnemyGroup(FEvsWorldDoc& Doc, const FString& UnitType, int32 Count, const FVector2D& Center, double SpreadM, FString& OutGroupId, FString& OutError);
	// 群れを動かす（位置は世界の範囲の内側に限る）。
	EVSWORLDCORE_API bool MoveEnemyGroup(FEvsWorldDoc& Doc, const FString& GroupId, const FVector2D& NewCenter, FString& OutError);
	// 群れの種類・数・散らばりを変える。入っている物だけ変える。
	struct FEnemyGroupSettings
	{
		TOptional<FString> UnitType;
		TOptional<int32> Count;
		TOptional<double> SpreadM;
	};
	EVSWORLDCORE_API bool SetEnemyGroup(FEvsWorldDoc& Doc, const FString& GroupId, const FEnemyGroupSettings& Settings, FString& OutError);
	// 群れを消す。ID は欠番にし、再利用しない。
	EVSWORLDCORE_API bool RemoveEnemyGroup(FEvsWorldDoc& Doc, const FString& GroupId, FString& OutError);

	// ---- 宝箱（chests.json。DEC-289）----
	// 宝箱を足す。ID は CHS-nnnnnn。位置は世界座標［m］で、世界の範囲の内側に限る（mm に丸める）。中身は 1 行以上、品は空でなく、個数は 1〜99。
	// 品が items.json にあるかは編集では見ない（検査 EvsWorldChestCheck::Check が誤りとして示す）。
	EVSWORLDCORE_API bool AddChest(FEvsWorldDoc& Doc, const TArray<FEvsWorldChestItem>& Items, const FVector2D& Center, FString& OutChestId, FString& OutError);

	// ---- ダンジョン（dungeons.json。DEC-290）----
	// ダンジョンを足す。ID は DGN-nnnnnn で、中の宝箱には CHS-、敵の群れには ENM- の番号を振る（渡したものの Id は使わない）。
	// 並びが成り立たない（EvsDungeon::Check）か、並び全体が世界の外へ出るなら断る。
	EVSWORLDCORE_API bool AddDungeon(FEvsWorldDoc& Doc, const FEvsWorldDungeon& Dungeon, FString& OutDungeonId, FString& OutError);
	// いまあるダンジョンに仕掛けを付ける（並びは変えない。DEC-310）。KeyChest があれば（lock の鍵）、宝箱 CHS-nnnnnn として足す。ダンジョンが無い・仕掛けが成り立たない（EvsDungeonGimmick）なら断る。
	EVSWORLDCORE_API bool SetDungeonGimmicks(FEvsWorldDoc& Doc, const FString& DungeonId, const TArray<FEvsWorldGimmick>& Gimmicks, const FEvsWorldChest* KeyChest, FString& OutError);
	// ダンジョンをすべて消す（置き直しの前に使う）。
	EVSWORLDCORE_API void ClearDungeons(FEvsWorldDoc& Doc);

	// 町の中で、指定の種類の建物を置ける空き位置を、中心から外へ探す。見つかれば true。
	EVSWORLDCORE_API bool FindFreeSpot(const FEvsWorldDoc& Doc, const FString& TownId, EEvsBuildingType Type, FVector2D& OutLocalPos);

	// 町の建物どうしの重なりと、半径からのはみ出しを調べる。問題があれば理由を足して false。
	EVSWORLDCORE_API bool CheckTownBuildings(const FEvsTownDef& Town, TArray<FString>& OutErrors);
}
