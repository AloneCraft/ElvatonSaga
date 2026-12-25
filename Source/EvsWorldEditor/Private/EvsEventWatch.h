#pragma once

#include "CoreMinimal.h"

class SEvsEventPanel;

// GameData/events の見張り（DEC-291(5)(6)。イベントと会話の作り 4・6・7・8 節）。エディターの画面があるときだけ動かす（コマンドレットと無人の実行では動かさない）。
// - *.event.json が変わったら（テキストエディタ・AI・この編集画面の保存）、全部を確かめ、誤りを Work/Logs/event_watch.log へ「ファイル(行,列): error: 中身」の形で書き足す。
//   書き方の決まり（event.schema.json）を作り直し、試しの場が動いていれば読み直させ、開いている編集画面へ取り込む。
// - シーケンスの名前か場所が変わったら、イベントの中の古い名前を書き直す。
namespace EvsEventWatch
{
	void Start();
	void Stop();
	// 開いている編集画面。閉じたら、次からは見つからないだけ。
	void SetPanel(const TWeakPtr<SEvsEventPanel>& Panel);
}
