#pragma once

#include "CoreMinimal.h"

struct FEvsMasterData;

// テキストエディタ（VS Code）向けの、イベントの書き方の決まり GameData/events/event.schema.json（DEC-291(6)。イベントと会話の作り 6 節）。
// 命令の種類と項目は、読み込みの検査と同じ表（EvsEvent::CommandFields）から作るので、食い違わない。人・品・クエスト・人物・印の名前の一覧も入る。
// ゲームは読まない（読むのは *.event.json だけ）。手では直さず、エディター（EvsEventWatch）と Tools/event_check.bat が作り直す。
namespace EvsEventSchema
{
	EVSWORLDEDITOR_API FString Make(const FEvsMasterData& Data);
	EVSWORLDEDITOR_API FString FilePath(const FString& GameDataDir);
	// 中身が変わったときだけ書く。書いたら true。イベントに誤りがある間は、名前が抜けるので書かない。
	EVSWORLDEDITOR_API bool Write(const FEvsMasterData& Data, const FString& GameDataDir);
}
