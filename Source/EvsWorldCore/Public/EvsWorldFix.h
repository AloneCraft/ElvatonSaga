#pragma once

#include "CoreMinimal.h"
#include "EvsWorldDoc.h"
#include "EvsWorldCheck.h"

// 検査（EvsWorldCheck）に落ちたときの修正候補（実装仕様 M1_レベルエディター/04_自動整合と検査.md「不合格のときの動き」の 4）。
//
// 候補を探す規則（仕様の表のとおり）：
//   CHK-03（町の立地）          ：試した位置から 16m 刻みで外へ渦巻き状に最大 400m まで探し、CHK-03 に合格する最も近い位置（MoveTown）。
//                                 そこに合格する位置が無い（急な土地に囲まれている）ときは、広い範囲（32m 刻みで最大 2000m）から、
//                                 ほかの町から 330m 以上・水から 64m 以上・山から 120m 以上（分類つきの世界）の平らな位置を探す。
//                                 町ごとに好み（EEvsTownSitePref）を渡せば、海ぞい・標高の高い所を優先する（既定は近い順）。
//   CHK-04（区画不足）          ：置けるようになる半径（SetRadius）。
//   CHK-04（固定建物が範囲外）  ：該当する建物の一覧（MakeManual。町に追従させる）。
//   CHK-05・CHK-06（建物）      ：試した位置から 1m 刻みで最大 20m まで探し、合格する最も近い位置（MoveBuilding）。
//   CHK-08（橋）                ：同じ川で、長さと角度の条件を満たし、固定すると CHK-08 に合格する最も近い渡河点（FixBridgeAt）。
//   保護範囲との競合            ：競合する保護範囲の、競合した決まりだけを外す（ClearProtect。DEC-154）。範囲そのものは消さない。
//   CHK-07 ほか                 ：候補を出さない。
//
// 見つからなければ候補を出さない（成功を装わない）。候補を使っても検査は省略しない（呼び出し側が編集として当て、検査し直す）。
//
// 探索の費用を抑えるため（04「探索の上限」。DEC-170）、全検査（BuildPlan + Run。基準機の T1 で数百ミリ秒）を回す数に上限を置く。
//   町：安い判定（世界の端・ほかの町・川・保護範囲・基準面の勾配と切盛）を通った候補のうち、近い順に 6 つまで。
//   建物：安い判定（町の半径・手置きの建物との重なり）を通った候補のうち、近い順に 24 つまで。
//   橋：長さと角度の条件を満たす点（互いに 8m 以上離れたもの）のうち、近い順に 4 つまで。
//   上限までに合格しなければ、候補は出さない（遠くに合格する位置があっても見落とすことがある）。

// 広い範囲から町の位置を探すときの好み（【仮】）。
enum class EEvsTownSitePref : uint8
{
	None,		// いまの位置に近い順
	Coast,		// 海ぞい（海まで 150m 前後）を優先
	High,		// 標高の高い所を優先
};

struct EVSWORLDCORE_API FEvsFixSuggestion
{
	FString CheckId;			// "CHK-03" など
	FString TargetId;			// 町・建物・接続の ID（MakeManual は町の ID）
	FString Kind;				// "MoveTown" / "MoveBuilding" / "SetRadius" / "MakeManual" / "FixBridgeAt" / "ClearProtect"
	FString ProtectFlag;		// ClearProtect のとき：外す決まり（"KeepTerrain" / "NoBuilding" / "NoRoad"）。TargetId は保護範囲の ID
	FVector2D Position = FVector2D::ZeroVector;	// 候補の位置（町：世界座標の中心、建物：町座標、橋：世界座標の渡河点）
	double YawDeg = 0.0;		// 建物の向き（町座標）
	double RadiusM = 0.0;		// SetRadius のとき
	TArray<FString> BuildingIds;	// MakeManual のとき（範囲外の固定建物）
	FString Label;				// 利用者に見せるボタンの文（日本語）
	FString Description;		// 説明（日本語）
};

namespace EvsWorldFix
{
	// Issues（EvsWorldCheck::Run の結果）の誤り（Error）ごとに、仕様の修正候補を探す。結果の並びは Issues の順で、同じ入力からはいつも同じ。
	// 同じ対象・同じ種類の候補は 1 つにまとめる。Doc は Issues を出したときの文書（補完の前後は問わない）。
	EVSWORLDCORE_API TArray<FEvsFixSuggestion> Suggest(const FEvsWorldDoc& Doc, const TArray<FEvsCheckIssue>& Issues);
	// 町 ID → 好み。広い範囲の探索（上の CHK-03 の説明）の順位づけにだけ使う。
	EVSWORLDCORE_API TArray<FEvsFixSuggestion> Suggest(const FEvsWorldDoc& Doc, const TArray<FEvsCheckIssue>& Issues, const TMap<FString, EEvsTownSitePref>& Prefs);

	// 候補を文書へ当てる。MoveTown / MoveBuilding は EvsWorldEdit を使う（成り立たなければ文書を変えず false）。
	// SetRadius は町の半径を変える。MakeManual は worldFixed を manual にし、町座標を今の世界位置から求める（位置は動かない）。
	// FixBridgeAt は接続の bridgeAt を設定する。失敗したときは文書を変えず、理由を OutError へ入れる。
	EVSWORLDCORE_API bool Apply(FEvsWorldDoc& Doc, const FEvsFixSuggestion& Fix, FString& OutError);
}
