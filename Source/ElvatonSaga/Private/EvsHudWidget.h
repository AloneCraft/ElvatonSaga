#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class AEvsHUD;

// 【暫定】最小の画面表示（仕様書 14.02）。文字だけで、体力・仲間の人数・戦闘の状態・
// クエスト・所持金・号令・お知らせを出す。持ち物・仲間・クエストの一覧は、メニューの中で見る。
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
	// 題名画面とメニュー（仕様書 14.01・14.03）。【暫定】文字だけの形。
	FText GetTitleText() const;
	FText GetMenuTabsText() const;
	FText GetMenuBodyText() const;
	FText GetPartyText() const;
	FText GetEquipmentText() const;
	FText GetDialogueText() const;
	FText GetBehaviorText() const;
	EVisibility GetDialogueVisibility() const;
	EVisibility GetTitleVisibility() const;
	EVisibility GetMenuVisibility() const;
	EVisibility GetPlayingHudVisibility() const;
	const class UEvsScreenFlowSubsystem* GetFlow() const;

	TWeakObjectPtr<AEvsHUD> OwnerHud;
};
