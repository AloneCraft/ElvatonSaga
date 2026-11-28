#pragma once

#include "CoreMinimal.h"
#include "EvsWorldDoc.h"

// 意味データへの編集操作。画面の操作も、画面なしの実行入口も、ここを通す
// （仕様書/実装仕様/M1_レベルエディター/04_自動整合と検査.md「編集操作の一覧」）。
//
// 【暫定】いま有るのは、建物を足す・動かす・消す、町を動かす、だけである（町の設定・川の点の操作はまだ）。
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

	// 町の中で、指定の種類の建物を置ける空き位置を、中心から外へ探す。見つかれば true。
	EVSWORLDCORE_API bool FindFreeSpot(const FEvsWorldDoc& Doc, const FString& TownId, EEvsBuildingType Type, FVector2D& OutLocalPos);

	// 町の建物どうしの重なりと、半径からのはみ出しを調べる。問題があれば理由を足して false。
	EVSWORLDCORE_API bool CheckTownBuildings(const FEvsTownDef& Town, TArray<FString>& OutErrors);
}
