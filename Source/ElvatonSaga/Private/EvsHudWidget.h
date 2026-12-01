#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class AEvsHUD;
class SVerticalBox;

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
	// 名前の画面の文字の欄（DEC-187）。
	TSharedPtr<class SEditableTextBox> GetNameBox() const { return NameBox; }
	void ClearNameBox();
	// 調べられる物の頭上に名前を描く（利用者が、箱が何かを見分けられるように）。
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	static constexpr float LabelRangeCm = 4000.f;	// 主人公からこの距離までの物だけ名前を出す
	// 「行動」の項目のブロックの並びは、中身が変わったときだけ作り直す。
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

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
	FText GetBattleCommandText() const;
	FText GetShopText() const;
	EVisibility GetShopVisibility() const;
	EVisibility GetBattleCommandVisibility() const;
	// 「行動」の項目：行ごとに色付きの枠を縦に並べる（仕様書 14.07）。
	void RefreshBehaviorBox();
	EVisibility GetMenuBodyTextVisibility() const;
	EVisibility GetBehaviorBoxVisibility() const;
	EVisibility GetDialogueVisibility() const;
	EVisibility GetTitleVisibility() const;
	EVisibility GetMenuVisibility() const;
	EVisibility GetPlayingHudVisibility() const;
	EVisibility GetNameEntryVisibility() const;
	float GetTextScale() const;
	FText GetSettingsText() const;
	FText GetHelpText() const;
	void OnNameChanged(const FText& Text);
	void OnNameCommitted(const FText& Text, ETextCommit::Type CommitType);
	class AEvsPlayerController* GetEvsController() const;
	const class UEvsScreenFlowSubsystem* GetFlow() const;

	TWeakObjectPtr<AEvsHUD> OwnerHud;
	TSharedPtr<SVerticalBox> BehaviorBox;
	TSharedPtr<class SEditableTextBox> NameBox;
	// 最後に作った並びの内容（プログラムの番号・名前・選んだ行・各行の ID と深さと文）。違えば作り直す。
	FString BehaviorKey;
};
