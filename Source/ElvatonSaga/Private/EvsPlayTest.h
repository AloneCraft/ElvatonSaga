#pragma once

#include "CoreMinimal.h"

class AEvsGameMode;

// 【検証用】-EvsPlayTest：人が遊ぶ順番をまねて、本物のキーの割り当てを通して操作し、各段階を確かめる。
// 本物のゲーム（窓を出さない起動）の中で動き、キーは操作役の InputKey へ作り物の入力として渡す（OS の入力は使わない）。
// 各段階を「遊びの試験 NN「名前」→ 合格／不合格：詳細」としてログへ書き、最後に結果のファイルを書いて終了する。
// 結果のファイル：-EvsPlayTestOut=<パス>、なければ Saved/PlayTest/result.txt。1 行目が PASS か FAIL。
// -EvsPlayTestMinutes=分 を足すと、その長さになるまで（少なくとも 2 周）繰り返し、周の間に記録の失敗・壊れた記録・コントローラーの抜けを入れる
//（仕様書 20.08.03）。結果のファイルの隣へ、1 分ごとの soak_minutes.jsonl と、まとめの soak.json も書く。
namespace EvsPlayTest
{
	bool IsRequested();
	// 題名画面を出した後に呼ぶ。
	void Start(AEvsGameMode* GameMode);
	// 保存の枠の名前。遊びの試験の間は、利用者の保存を上書きしないよう別の枠を使う。
	// 遊びの試験の記録の枠は「playtest_」の付いた名前（UEvsSaveSubsystem::SlotName。DEC-186）。
}
