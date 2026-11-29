#pragma once

#include "CoreMinimal.h"
#include "EvsWorldDoc.h"

// 町どうしを街道の接続で自動でつなぐ（地図画像から作った世界など、接続が 1 本もない世界のため）。
// 仕様書/実装仕様/M1_レベルエディター/02_意味データ.md「街道の接続」と 09_地図画像の取り込み.md を参照。
//
// 決まり：
//  1. 同じ陸の上で、近い町どうしを、最小全域木（すべての町が行き来できる最短の組み合わせ）でつなぐ。
//  2. 近い所に少しだけ回り道を足す（その町の木の辺の最長 × ExtraRatio 以内の近い町を、2 番目までつなぐ）。
//  3. 同じ入力からはいつも同じ結果になる（辺は 長さ、小さい町 ID、大きい町 ID の順に並べてから選ぶ）。
// 海を渡る道は作らない。島が分かれていれば、島ごとの木になる。
namespace EvsWorldAutoRoads
{
	struct FSettings
	{
		double MaxLengthM = 1600.0;	// これより長い組はつながない
		double ExtraRatio = 1.3;	// 回り道：その町の木の辺の最長 × この比 以内の近い町（2 番目まで）をつなぐ
		double SampleStepM = 20.0;	// 陸の上かを調べる間隔
	};

	// 線分 A-B が陸の上か。A から B までを StepM ごと（両端を含む）に調べ、基本地形の高さが
	// 海面（SeaLevelM）+ 0.5m より上の点だけなら陸。1 点でも以下なら陸ではない。
	EVSWORLDCORE_API bool IsLandSegment(const FEvsTerrainSampler& Terrain, double SeaLevelM, const FVector2D& A, const FVector2D& B, double StepM);

	// 町どうしをつなぐ。すでにある接続は残し、同じ組（向きを問わない）は足さない。
	// 足した接続の ID を OutAdded へ、要約（日本語）を OutReport へ。足した本数を返す。
	// 陸の判定は IsLandSegment（中心どうしを結ぶ線分）。地形の分類（Doc.TerrainMaskData）の無い世界は、全部陸とみなす。
	// 線分は、すでにある接続・足した接続と交わらない（端の町を共有する場合は除く）。
	// どの町ともつながらない町があれば、OutReport にその町の ID を書く。
	// 接続は EvsWorldEdit::AddConnection で足すので、足すたびに文書は補完（門・街路・自動の建物）される。
	EVSWORLDCORE_API int32 Connect(FEvsWorldDoc& Doc, const FSettings& Settings, TArray<FString>& OutAdded, FString& OutReport);
}
