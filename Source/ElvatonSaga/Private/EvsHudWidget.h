#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "EvsPaperCameraRig.h"
#include "EvsGameRules.h"

class AEvsHUD;
namespace EvsColumns { struct FLayout; }
class SVerticalBox;
class UStaticMeshComponent;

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
	void ReleaseGuideArrows();
	// いつも出す窓（左上・右上・左下）のうち、いま見えているものの大きさ（ピクセル）。画面がこの大きさのとき（DEC-378）。
	TArray<FVector2D> MeasureAlwaysOnWindows(FIntPoint ScreenPx) const;
	// 調べられる物の頭上に名前を描く（利用者が、箱が何かを見分けられるように）。
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	static constexpr float LabelRangeCm = 4000.f;	// 主人公からこの距離までの物だけ名前を出す
	// 「行動」の項目のブロックの並びは、中身が変わったときだけ作り直す。
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

private:
	struct FGuideArrow
	{
		TWeakObjectPtr<UStaticMeshComponent> Shaft;
		TWeakObjectPtr<UStaticMeshComponent> Head;
		FVector LabelPosition = FVector::ZeroVector;
		FString Label;
	};
	FGuideArrow GuideArrows[3];	// 3 本目は窓での確認の項目の場所（-EvsReview のときだけ）
	TWeakObjectPtr<AActor> GuideOwner;
	void UpdateGuideArrows();

	FText GetStatusText() const;
	FText GetQuestText() const;
	FText GetDebugSelectedText() const;	// 開発用：選んだ 1 人の体力・行動・選んだブロック（AEvsHUD::DebugSelectedText）
	FText GetChapterText() const;	// 物語の章といまの目的（DEC-318）
	FText GetNoticeText() const;
	// 画面表示の場面と、場面ごとに出すもの（仕様書 14.02、EvsHud）。
	EvsHud::EScene GetHudScene() const;
	EvsHud::FShow GetHudShow() const { return EvsHud::ShowFor(GetHudScene()); }
	// いま出すお知らせ（新しい順、3 行まで）。
	TArray<EvsHud::FNoticeLine> GetNoticeLines() const;
	TSharedRef<SWidget> MakeNoticeRows();

	// 題名画面とメニュー（仕様書 14.01・14.03）。【暫定】文字だけの形。
	// マウスで選べる行（DEC-191）。どの枠に出すか、見出し・行・選んでいる行・下の案内を作る。
	enum class EChoiceBox : uint8 { None, Main, Title, Battle, Settings, MenuList };
	// OutIds：MenuList のときの行ごとの番号（人物の ID か品物の番号）。
	EChoiceBox BuildChoiceModel(FString& OutHeader, TArray<FString>& OutRows, int32& OutSelected, FString& OutFooter, TArray<int32>* OutIds = nullptr) const;
	// メニューの仲間・持ち物・装備の一覧（DEC-191）。
	void BuildPartyModel(FString& OutHeader, TArray<FString>& OutRows, TArray<int32>& OutIds, int32& OutSelected, FString& OutFooter) const;
	void BuildItemsModel(FString& OutHeader, TArray<FString>& OutRows, TArray<int32>& OutIds, int32& OutSelected, FString& OutFooter) const;
	void BuildEquipmentModel(FString& OutHeader, TArray<FString>& OutRows, TArray<int32>& OutIds, int32& OutSelected, FString& OutFooter) const;
	FText GetChoiceHeader(EChoiceBox Box) const;
	FText GetChoiceFooter(EChoiceBox Box) const;
	void RefreshChoiceRows();
	TSharedRef<class SWidget> MakeChoiceRow(int32 Index, const FString& Text, const EvsColumns::FLayout& Layout, EChoiceBox Box, int32 Id);
	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	FText GetMenuBodyText() const;

	// 会話の窓（DEC-291）：見えている台詞・話す人・▼。
	FText GetDialogueText() const;
	FText GetDialogueSpeakerText() const;
	EVisibility GetDialogueArrowVisibility() const;
	// メニューの「会話」：読み返し（新しい順）。
	FText GetTalkLogText() const;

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
	bool IsInCinematic() const;	// 台本の映像の途中（台詞の目印で止まっている間は、会話の窓だけを出す）
	float GetTextScale() const;
	// メニューの項目の並び（クリックで移る。DEC-191）。
	TSharedRef<class SWidget> MakeTabs();
	class AEvsPlayerController* GetEvsController() const;
	// マウスで選んだ仲間の札の行（無ければ空）。状態の欄の最後に足す（DEC-292）。
	FString SelectedPartyLines(UWorld* World, const struct FEvsPartyRoster& Roster, const class UEvsUnitSubsystem* Units) const;
	const class UEvsScreenFlowSubsystem* GetFlow() const;
	// 紙の地図（DEC-195）。焼いた版を読めているときだけ絵を出す。主人公の位置や目的地は重ねない（DEC-205）。
	class UEvsPaperMapSubsystem* GetPaperMap() const;
	// 紙の地図の丸に書く、ひとことの入力（DEC-374(5)）。
	TSharedPtr<class SEditableTextBox> PaperNote;
	int32 PaperNoteMark = INDEX_NONE;	// 入力を出している丸（変わったときだけ、字と入力先を入れ替える）
	void UpdatePaperMap(float DeltaSec);	// どの地図を開くかを決め、カメラと紙を 1 刻み進める
	void UpdatePaperNote();
	bool IsPaperMapShown() const;
	const struct FSlateBrush* GetPaperMapBrush() const;

	TWeakObjectPtr<AEvsHUD> OwnerHud;
	TSharedPtr<class SBox> AlwaysOnBoxes[3];
	// 紙の地図の流れ（カメラの一人称への移動と、紙を広げる動き。EvsPaperCameraRig）。閉じる間も続けるため、メニューの状態とは別に持つ。
	FEvsPaperCameraRig PaperCamera;
	TSharedPtr<class SEvsGrid> Grid;	// 仲間・装備・持ち物の表（DEC-428）
	bool bGridWasShown = false;
	class UGameInstance* GetGameInstanceOfHud() const;
	TSharedPtr<SVerticalBox> BehaviorBox;
	TSharedPtr<SVerticalBox> MainRows;
	TSharedPtr<SVerticalBox> TitleRows;
	TSharedPtr<SVerticalBox> BattleRows;
	TSharedPtr<SVerticalBox> SettingsRows;
	TSharedPtr<class SScrollBox> SettingsScroll;
	int32 ScrolledRow = -1;	// 最後に見える所へ巻いた行
	TSharedPtr<SVerticalBox> MenuListRows;
	TSharedPtr<class SScrollBox> MenuListScroll;
	TSharedPtr<class SWrapBox> MenuActions;
	FString ChoiceKey;		// 最後に作った行の内容（違えば作り直す）
	int32 ChoiceSelected = -1;	// いま選んでいる行（行の◆と色が毎回読む）
	float SmoothedFps = 0.f;	// 状態の欄に出す fps（なめらかにした値）
	// 最後に作った並びの内容（プログラムの番号・名前・選んだ行・各行の ID と深さと文）。違えば作り直す。
	FString BehaviorKey;
	bool bRowsRebuilt = false;	// この刻みで、選べる行か行動の行を作り直した
};
