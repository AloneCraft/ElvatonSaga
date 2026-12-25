#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "EvsEventCheck.generated.h"

struct FEvsMasterData;

namespace EvsEventCheck
{
	// GameData を読んで全部のイベントを確かめ、誤りを 1 行に 1 つ「ファイル(行,列): error: 中身」の形で返す。最後の行はまとめの文。
	// 画面なしの確かめ（下のコマンドレット）と、エディターの見張り（EvsEventWatch）が同じものを呼ぶ。
	EVSWORLDEDITOR_API TArray<FString> Run(const FString& GameDataDir, FEvsMasterData& OutData);
}

// イベントの確かめ（DEC-291 の 6 節。Tools/event_check.bat）：GameData を読み、GameData/events のイベントを全部コンパイルして、
// 誤りを「ファイル(行,列): error: 中身」の形で Work/Logs/event_check.txt と記録へ書く。誤りがあれば 1 を返す。
// 誤りが無ければ、書き方の決まり（EvsEventSchema）も作り直す。
// ゲームの読み込み・自動試験と同じ関数（FEvsMasterData::LoadFrom → EvsEvent::LoadDirectory）を呼ぶ。
UCLASS()
class EVSWORLDEDITOR_API UEvsEventCheckCommandlet : public UCommandlet
{
	GENERATED_BODY()
public:
	virtual int32 Main(const FString& Params) override;
};
