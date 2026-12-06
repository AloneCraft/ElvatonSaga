#pragma once

#include "CoreMinimal.h"
#include "EvsWorldDoc.h"

// マップを広げる（仕様書 M1-03「規模の変更 > マップを広げる」。DEC-129）。町の大きさと中身は保つ（DEC-030）。
// 【暫定】地図画像から作った世界（分類の画像を持つ世界）は広げない。分類の画像が世界全体へ引き伸ばされ、旧範囲の高さが保てないため。
namespace EvsWorldScale
{
	// 外周を足す：sizeM だけを大きくする（8064 か 16128）。既存の座標は変えない。旧範囲の基本地形は同じ値になる。
	// 川の端が新しい世界の内側に入るときは、端の向きのまま世界の外まで点を足す（川の両端は世界の外：CHK-12）。
	EVSWORLDCORE_API bool ExpandBorder(FEvsWorldDoc& Doc, int32 NewSizeM, FString& OutError);

	// 間隔を広げる（倍率 2 か 4）：sizeM を k 倍にし、町の中心・山地と森の中心と半径・川の制御点・保護範囲の重心・
	// 街道の経由点と bridgeAt・敵の群れの中心（散らばりの半径と数は変えない）を k 倍にする。町の半径・街路・建物の町座標・川の幅と深さ・保護範囲の形は変えない。
	// 世界固定の建物は、所属する町の中心との相対位置を保って移す。
	EVSWORLDCORE_API bool ExpandSpacing(FEvsWorldDoc& Doc, int32 Factor, FString& OutError);
}
