#pragma once

#include "CoreMinimal.h"
#include "EvsWorldDirty.h"
#include "EvsWorldCheck.h"
#include "EvsWorldDoc.h"
#include "EvsWorldGen.h"

class UWorld;
class ALandscape;

// 生成の計画を、開いているレベルへ書き込む（実装仕様 M1_レベルエディター/06_UEへの反映.md）。
// 地形の高さ・塗り分け・生成物（街路・街道・橋と欄干・川の水面・建物・植生）・ナビの範囲を書く。増分のときは、変わった範囲だけを作り直す（EvsWorldDirty）。
// 生成物の InputHash は、その生成物の形を決める計画の値と地面の高さのハッシュ（EvsWorldGen::ActorInputHashes）。増分では、汚れ範囲の生成物のうちハッシュが変わったものだけを作り直す。
// 【暫定】残りの足りない所（進捗管理のスタブ一覧）：正式な地表の材質（M_EvsTerrain。いまは塗り分けの仮の材質）。植生のタイルはハッシュを持たず、汚れ範囲に入れば作り直す。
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
	int32 Plazas = 0;
	int32 Buildings = 0;
	int32 Unplaced = 0;
	int32 VegetationTiles = 0;
	bool bIncremental = false;			// 増分で反映したか
	double DirtyFraction = 1.0;			// 汚れ範囲の面積の割合（全部なら 1）
	TArray<FEvsCheckIssue> PostIssues;	// 反映の後の検査（CHK-U2・U3）の誤り
	int32 VegetationInstances = 0;
	double PlanSeconds = 0.0;		// 計画と地形の表を作る
	double HeightSeconds = 0.0;
	double MergeSeconds = 0.0;
	double ActorSeconds = 0.0;
	double TotalSeconds = 0.0;		// 反映の始めから終わりまで（上の 4 つに入らない分も含む）
};

namespace EvsWorldApplier
{
	// 生成物と Landscape に付ける印。これが付いたものだけを作り直しの対象にする。
	EVSWORLDEDITOR_API FName GeneratedTag();

	// 計画を作ってレベルへ書く。bWriteLandscape が false なら、建物・街路・街道だけを置き直す（自動試験の短縮用）。
	EVSWORLDEDITOR_API FEvsApplyResult Apply(UWorld* World, const FEvsWorldDoc& Doc, bool bWriteLandscape = true);

	// 増分の反映（04「影響範囲の計算」、06「反映の順序」。DEC-130）。汚れ範囲の高さだけを書き、汚れ範囲の生成物だけを作り直す。
	// Dirty.bFull か、Landscape がまだ無ければ、全部を作り直す（Apply と同じ）。結果の数は、この回に作った生成物の数。
	EVSWORLDEDITOR_API FEvsApplyResult ApplyIncremental(UWorld* World, const FEvsWorldDoc& Doc, const FEvsDirtyArea& Dirty);

	// 反映の後の検査（04「UE へ反映した後の検査」）。CHK-U2（生成物と計画が 1 対 1）と CHK-U3（Landscape の高さと生成コアの高さ）。
	// CHK-U3 は Dirty の範囲（全部なら世界全体）の 32m 格子から最大 400 点。
	// 増分（Dirty が全部でない）なら CHK-10（書き直した範囲の縁と、すぐ外の残した頂点の高さの継ぎ目が 0.02m 以内。最大 400 組）も行う（DEC-138）。
	// CHK-U1（ナビメッシュ）は組み立てに時間がかかるので、ここでは行わない（CheckNavPaths）。
	EVSWORLDEDITOR_API TArray<FEvsCheckIssue> CheckApplied(UWorld* World, const FEvsWorldDoc& Doc, const FEvsDirtyArea* Dirty = nullptr);

	// ナビの範囲（06「ナビメッシュ」）：生成物の印を付けた ANavMeshBoundsVolume を置き直す。町ごとに 1 つ（中心から radiusM + 60、高さは基準面 ±60m）、
	// 街道は 200m ごとに 1 つ（幅 60m、高さ ±40m）。反映のたびに全部を置き直す（数が少なく軽い）。置いた数を返す。
	EVSWORLDEDITOR_API int32 UpdateNavBounds(UWorld* World, const FEvsWorldDoc& Doc);

	// CHK-U1：CHK-09 と同じ組（接続のある町の広場どうし、各建物の扉の内側の点から町の広場）について、ナビメッシュで経路が見つかる（部分経路は不合格）。
	// ナビメッシュが組み立て済みであること（呼ぶ側が UNavigationSystemV1::Build を済ませる）。OutPairs に調べた組の数を入れる。
	EVSWORLDEDITOR_API TArray<FEvsCheckIssue> CheckNavPaths(UWorld* World, const FEvsWorldDoc& Doc, int32& OutPairs);

	// レベルに記録した「反映済みの計画ハッシュ」（無ければ空）。
	EVSWORLDEDITOR_API FString AppliedPlanHash(UWorld* World);
	// 反映したときの文書の revision を、レベルの世界情報に書く・読む（DEC-166）。
	EVSWORLDEDITOR_API void SetAppliedRevision(UWorld* World, int32 Revision);
	EVSWORLDEDITOR_API int32 AppliedRevision(UWorld* World);
	// 仮の場面を置く保護範囲の名前（DEC-143）。
	inline const TCHAR* ScenarioFieldName() { return TEXT("仮の場面"); }
	// 世界情報へ、歩く面の高さの表（4m 升目。最終の地面の高さと橋の上面）を書き、地面の高さのサブシステムへ登録し直す（DEC-143）。
	// レベルを作るとき・保存するときに呼ぶ（増分の反映のたびには作らない）。書いた点の数を返す。
	EVSWORLDEDITOR_API int32 WriteGroundGrid(UWorld* World, const FEvsWorldDoc& Doc);

	// 生成物（建物・街路・街道）を消す。Landscape は残す。消した数を返す。
	EVSWORLDEDITOR_API int32 ClearGeneratedActors(UWorld* World);

	// 印の付いた Landscape を探す。無ければ null。
	EVSWORLDEDITOR_API ALandscape* FindLandscape(UWorld* World);

	// 世界の大きさから Landscape の位置と縮尺を決める（06 の決まり：中心が原点、縮尺 (100, 100, 200)、高さの位置 400m）。
	EVSWORLDEDITOR_API FVector LandscapeLocationCm(const FEvsWorldDoc& Doc);
	// 縮尺の XY は頂点の間隔［cm］（gridSpacingM 1.0 → 100、2.0 → 200）。Z は 200 固定。
	EVSWORLDEDITOR_API FVector LandscapeScale(double GridSpacingM = 1.0);
}
