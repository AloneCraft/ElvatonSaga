#pragma once

#include "CoreMinimal.h"
#include "EvsEventEditor.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SListView.h"

class SBox;
class SWidgetSwitcher;
class SMultiLineEditableTextBox;

// イベントの編集画面（DEC-291 の 4 節。作る順の 3 段目）。エディターのメニュー「ウィンドウ」の「EVS イベント」で開く。
// 左：イベントの一覧／真ん中：命令の並び（字下げした木）／右：詳しい欄／下：窓のプレビュー・JSON・誤りの一覧。
// 中身の決まりは FEvsEventEditModel にあり、ここは見せ方とボタンだけ。試験は名前の付いた関数（Select*・Click*）を直に呼ぶ。
class SEvsEventPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SEvsEventPanel) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	FEvsEventEditModel& GetModel() { return Model; }
	const FString& GetStatus() const { return Status; }
	bool SelectEvent(FName EventId);
	bool SelectRow(int32 Index);
	int32 GetSelectedRow() const { return SelectedRow; }
	const TArray<TSharedPtr<FEvsEvRow>>& GetRows() const { return RowItems; }
	// 下の区画：0 窓のプレビュー、1 JSON、2 誤りの一覧。
	void ShowBottom(int32 Tab);
	void NextPreviewPage();
	FString GetPreviewText() const;
	FString GetJsonView() const;

	FReply ClickSave();
	FReply ClickReload();
	FReply ClickInsert();
	FReply ClickAddCase();
	FReply ClickRemove();
	FReply ClickMove(int32 Delta);
	FReply ClickCopy();
	FReply ClickPaste();
	FReply ClickNewEvent();
	FReply ClickPushIn();
	FReply ClickPullOut();
	// 流す：試しの場（PIE）で、いま開いているイベントを流す。bFromHere なら選んだ命令から。保存していない直しがあれば、先に聞く。
	FReply ClickPlay(bool bFromHere);
	// シーケンサーで開く：選んだ映像の命令のシーケンスを開く。開けなければ、理由を状態の文に出す。
	FReply ClickOpenSequencer();
	// 選んだ「映像の中の台詞」の目印を、シーケンサーの今の時間に置く。置けなければ、理由を状態の文に出す。
	FReply ClickPlaceMark();
	// 試しの場へ渡すものを作る（聞く画面と試しの場の始まりを除いた中身。試験から呼ぶ）。
	bool MakeTrial(bool bFromHere, FEvsEventTrial& Out);
	void SetTrial(const FString& Cond, bool bOn);
	const FEvsEvRow* GetSelectedRowData() const { return GetRow(); }
	// ファイルの側の変化を取り込む（見張り EvsEventWatch から）。保存していない直しとぶつかれば、どちらを残すか聞く。
	void TakeDiskChanges();
	// 映像の資産の名前が変わった（見張りから）。書き直したファイルの数を返す。
	int32 RenameCinematic(const FString& OldObjectPath, const FString& NewObjectPath, FString& OutMessage);
	void SetInsertKind(EEvsEventCommand Kind) { InsertKind = Kind; }

private:
	void RefreshDocs();
	void RefreshRows(const FEvsEvPath* KeepPath = nullptr, EEvsEvRow KeepKind = EEvsEvRow::Command);
	void RefreshDetails();
	void RefreshPreview();
	void RefreshTrial();
	void AfterEdit(bool bOk, const FEvsEvPath& Select, const FString& Message);
	const FEvsEvRow* GetRow() const;
	// 打ちかけの文を確定させる（ここの欄が入力を受けているときだけ）。
	void CommitTyping();
	// 開いているイベントが変わったときだけ、行と詳しい欄を作り直す。
	void RefreshRowsIfChanged(const FString& OpenFile, const FString& OpenText, const FEvsEvPath& Path, EEvsEvRow Kind);
	// 詳しい欄の欄から直すとき：欄の処理が終わってから直す（直すと詳しい欄を作り直し、その欄も消えるため）。
	void Defer(TFunction<void()> Work);
	TSharedRef<SWidget> MakePicker(const TArray<FString>& Options, const FString& Current, TFunction<void(const FString&)> OnPick);

	FEvsEventEditModel Model;
	FString Status;
	FString Filter;
	int32 SelectedRow = INDEX_NONE;
	EEvsEventCommand InsertKind = EEvsEventCommand::Say;
	FString NewEventId;
	FName NewEventWho;

	TArray<TSharedPtr<int32>> DocItems;
	TSharedPtr<SListView<TSharedPtr<int32>>> DocList;
	TArray<TSharedPtr<FEvsEvRow>> RowItems;
	TSharedPtr<SListView<TSharedPtr<FEvsEvRow>>> RowList;
	TArray<TSharedPtr<FEvsEventError>> ErrorItems;
	TSharedPtr<SListView<TSharedPtr<FEvsEventError>>> ErrorList;
	TSharedPtr<SBox> DetailsBox;
	TSharedPtr<SBox> TrialBox;
	TSharedPtr<SWidgetSwitcher> BottomSwitcher;
	TArray<TSharedPtr<TArray<TSharedPtr<FString>>>> PickerOptions;	// 選ぶ欄の中身（欄が生きている間、持っておく。欄が中身の場所を指すので、一つずつ別に持つ）
	TArray<TSharedPtr<FString>> KindOptions;
	TArray<TSharedPtr<FString>> TalkerOptions;

	FString PreviewSpeaker;
	TArray<FString> PreviewPages;
	int32 PreviewPage = 0;
};
