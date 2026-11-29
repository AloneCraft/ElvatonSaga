#pragma once

#include "CoreMinimal.h"
#include "EvsPassageCheck.h"

// 通行検査を PIE（エディターの中でゲームを動かす機能）で見せる（実装仕様 M1_レベルエディター/07「実行のしかた」の手動。DEC-148）。
// 新しい窓（1920×1080）で PIE を始め、PIE の世界のナビメッシュの組み立てが終わるのを待ってから、毎フレーム人を進める。
// 人は円柱（直径 0.8m・高さ 1.8m）のインスタンス描画で見せる。視点は自由に飛べるカメラ（ADefaultPawn）で、出発地点の上空 60m から見下ろす。
// フレーム時間を測って PAS-4 を出す（合否は基準機・1920×1080 で測ったときだけ使う）。全員が着くか制限時間を超えたら、PIE を自動で止める。
// PIE の間だけ、ゲームモードを AGameModeBase に差し替える（ゲームの主人公や場面を出さないため）。
namespace EvsPassagePie
{
	using FOnDone = TFunction<void(const FEvsPassageReport&)>;

	// Doc は反映済みで、エディターの世界のナビメッシュを組み立て終えていること。始められなければ false と理由。
	// OnDone は、検査が終わったとき・途中で PIE が止められたときに 1 回だけ呼ぶ。
	EVSWORLDEDITOR_API bool Start(const FEvsWorldDoc& Doc, const FEvsPassageSettings& Settings, FOnDone OnDone, FString& OutError);
	EVSWORLDEDITOR_API bool IsRunning();
	// 途中でやめる（PIE も止める）。
	EVSWORLDEDITOR_API void Stop();

	// 試験のための観測：最後の実行で、同時に描いた人の数の最大と、視点を出発地点の上へ置けたか。
	EVSWORLDEDITOR_API int32 GetMaxShownWalkers();
	EVSWORLDEDITOR_API bool WasViewPlaced();
}
