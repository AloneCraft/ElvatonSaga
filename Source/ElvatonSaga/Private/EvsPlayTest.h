#pragma once

#include "CoreMinimal.h"

class AEvsGameMode;

// 【検証用】-EvsPlayTest：人が遊ぶ順番をまねて、本物のキーの割り当てを通して操作し、各段階を確かめる。
// 本物のゲーム（窓を出さない起動）の中で動き、キーは操作役の InputKey へ作り物の入力として渡す（OS の入力は使わない）。
// 各段階を「遊びの試験 NN「名前」→ 合格／不合格：詳細」としてログへ書き、最後に結果のファイルを書いて終了する。
// 結果のファイル：-EvsPlayTestOut=<パス>、なければ Saved/PlayTest/result.txt。1 行目が PASS か FAIL。
namespace EvsPlayTest
{
	bool IsRequested();
	// 題名画面を出した後に呼ぶ。
	void Start(AEvsGameMode* GameMode);
	// 保存の枠の名前。遊びの試験の間は、利用者の保存を上書きしないよう別の枠を使う。
	// 遊びの試験の記録の枠は「playtest_」の付いた名前（UEvsSaveSubsystem::SlotName。DEC-186）。
}
