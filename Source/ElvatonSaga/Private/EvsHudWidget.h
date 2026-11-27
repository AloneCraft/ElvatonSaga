#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class AEvsHUD;

// 【暫定】最小の画面表示（仕様書 14.02）。文字だけで、体力・仲間の人数・戦闘の状態・
// クエスト・所持金・号令・お知らせ・持ち物の一覧を出す。
// 正式には、体力の棒、仲間の一覧、戦闘の情報表示などを作る（仕様書 14.02〜14.09）。
class SEvsHudWidget : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SEvsHudWidget) {}
		SLATE_ARGUMENT(TWeakObjectPtr<AEvsHUD>, OwnerHud)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:
	FText GetStatusText() const;
	FText GetQuestText() const;
	FText GetNoticeText() const;
	FText GetInventoryText() const;
	EVisibility GetInventoryVisibility() const;

	TWeakObjectPtr<AEvsHUD> OwnerHud;
};
