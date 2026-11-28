#pragma once

#include "CoreMinimal.h"
#include "EvsWorldDoc.h"
#include "EvsWorldGen.h"

class UWorld;
class ALandscape;

// 生成の計画を、開いているレベルへ書き込む（実装仕様 M1_レベルエディター/06_UEへの反映.md）。
// 【暫定】形だけ（実装計画「段階1 の残り」3 番）。
//   - 毎回すべて作り直す（増分の反映、InputHash による差分は未実装）
//   - Landscape は世界の全面へ高さを書く（4032m の世界で数秒〜十数秒かかる）
//   - 川の水面は青い単色の帯、橋は板（欄干と前後 30m の取り付けは未実装）。ナビの範囲・植生は作らない。地表の材質は付けない（エンジンの初期の見た目）
// 書き込みの方法は先行検証 V2 で確かめたもの（決定記録 DEC-080）。
struct FEvsApplyResult
{
	bool bOk = false;
	FString Error;
	FString PlanHash;
	int32 Streets = 0;
	int32 Highways = 0;
	int32 Rivers = 0;
	int32 Bridges = 0;
	int32 Buildings = 0;
	int32 Unplaced = 0;
	int32 VegetationTiles = 0;
	int32 VegetationInstances = 0;
	double HeightSeconds = 0.0;
	double MergeSeconds = 0.0;
	double ActorSeconds = 0.0;
};

namespace EvsWorldApplier
{
	// 生成物と Landscape に付ける印。これが付いたものだけを作り直しの対象にする。
	EVSWORLDEDITOR_API FName GeneratedTag();

	// 計画を作ってレベルへ書く。bWriteLandscape が false なら、建物・街路・街道だけを置き直す（自動試験の短縮用）。
	EVSWORLDEDITOR_API FEvsApplyResult Apply(UWorld* World, const FEvsWorldDoc& Doc, bool bWriteLandscape = true);

	// 生成物（建物・街路・街道）を消す。Landscape は残す。消した数を返す。
	EVSWORLDEDITOR_API int32 ClearGeneratedActors(UWorld* World);

	// 印の付いた Landscape を探す。無ければ null。
	EVSWORLDEDITOR_API ALandscape* FindLandscape(UWorld* World);

	// 世界の大きさから Landscape の位置と縮尺を決める（06 の決まり：中心が原点、縮尺 (100, 100, 200)、高さの位置 400m）。
	EVSWORLDEDITOR_API FVector LandscapeLocationCm(const FEvsWorldDoc& Doc);
	// 縮尺の XY は頂点の間隔［cm］（gridSpacingM 1.0 → 100、2.0 → 200）。Z は 200 固定。
	EVSWORLDEDITOR_API FVector LandscapeScale(double GridSpacingM = 1.0);
}
