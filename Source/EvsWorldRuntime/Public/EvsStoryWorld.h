#pragma once

#include "CoreMinimal.h"
#include "EvsWorldActors.h"

class UWorld;
struct FEvsGenPlan;

// 物語の途中で世界が変わる仕組み（DEC-321。第 4 章「真ん中が抜けた橋と渡し舟」）。
// ゲームは、章の印が立ったとき（読み込みのときも）下の関数を呼んで、世界をその状態にする。
// どちらの関数も、何度呼んでも同じ状態になる。false を渡すと元に戻る（「はじめから」で使う）。
// 呼ぶ前に、レベルに世界情報（AEvsWorldInfo）と生成物があること（反映の済んだレベルを開いたあと）。
namespace EvsStoryWorld
{
	// 計画から、世界情報へ書く値を作る（反映が使う。試験も同じ関数で作る）。
	// 川：水が戻る川（bRefillable）の中心線と半幅。橋：真ん中を外せる橋と、水が戻る川にかかる橋。
	EVSWORLDRUNTIME_API void CollectFromPlan(const FEvsGenPlan& Plan, TArray<FEvsStoryRiver>& OutRivers, TArray<FEvsStoryBridge>& OutBridges);

	// 橋の真ん中（SemanticId「<橋ID>/span」の生成物）を外す／戻す。
	// 外すと、生成物を隠して当たりを切り、地面の問い合わせ（UEvsGroundSubsystem）でも真ん中の範囲を入れない所にする。
	// その世界に該当の橋が無い、または橋に外せる真ん中が無いときは何もせず false。見つかって切り替えたら true。
	EVSWORLDRUNTIME_API bool SetBridgeSpanRemoved(UWorld* World, const FString& BridgeId, bool bRemoved);

	// 川に水を戻す／戻さない（SemanticId「<川ID>/refill」の水面の生成物を見せる／隠す）。
	// 戻すと、川の中心線から半幅以内が入れない水になる（IsDeepWaterAt・IsBlockedAt・ClampMoveOutOfWater が止める）。
	// 外していない橋の上は、今までどおり通れる。外した真ん中は通れない。
	// その世界に該当の川が無い、または川に水が戻る印（refillable）が無いときは何もせず false。見つかって切り替えたら true。
	EVSWORLDRUNTIME_API bool SetRiverRefilled(UWorld* World, const FString& RiverId, bool bRefilled);

	// 塞ぐ山を崩す／戻す（DEC-442）。崩すと、山の範囲へ入れるようになり、SemanticId「<山ID>/mountain_before」の生成物を全部隠して当たりを切り、
	// 「<山ID>/mountain_after」を全部見せて当たりを戻す。生成物が無くても、入れるかどうかは切り替わる。
	// 山が UEvsGroundSubsystem::SetMountainRegions で登録されていなければ、何もせず false。
	EVSWORLDRUNTIME_API bool SetMountainBroken(UWorld* World, const FString& MountainId, bool bBroken);

	// 仮の岩山（DEC-444）。「<山ID>/mountain_before」の部品がレベルに無い間だけ、ゲームの中で同じ SemanticId の物を出す（レベルには保存しない）。
	// 入れ替えは SetMountainBroken がそのまま行う。
	inline const FName MountainStandInKind(TEXT("MountainStandIn"));
	// 出してある仮の岩山を全部消す。
	EVSWORLDRUNTIME_API void ClearMountainStandIns(UWorld* World);
	// 崩れる前の部品（仮の岩山も含む）があるか。
	EVSWORLDRUNTIME_API bool HasMountainPart(UWorld* World, const FString& MountainId);
	// 三角形の並び（世界の cm。3 点で 1 枚）で仮の岩山を出す。もう部品があるか、形が空なら、何もせず false。
	EVSWORLDRUNTIME_API bool AddMountainStandIn(UWorld* World, const FString& MountainId, const TArray<FVector>& CornersCm);
}
