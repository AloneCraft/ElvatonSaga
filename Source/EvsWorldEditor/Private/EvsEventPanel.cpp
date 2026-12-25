#include "EvsEventPanel.h"
#include "EvsEventPie.h"
#include "EvsEventSequencer.h"
#include "EvsGameRules.h"
#include "EvsTalkWindowWidget.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/MessageDialog.h"
#include "Misc/Paths.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/STableRow.h"

#define LOCTEXT_NAMESPACE "EvsEventPanel"

namespace
{
	struct FEvsEpKind
	{
		EEvsEventCommand Kind;
		const TCHAR* Label;
	};
	const FEvsEpKind EvsEpKinds[] = {
		{ EEvsEventCommand::Say, TEXT("台詞") },
		{ EEvsEventCommand::Choose, TEXT("場合を選ぶ") },
		{ EEvsEventCommand::If, TEXT("もし（二つに分ける）") },
		{ EEvsEventCommand::Flag, TEXT("印を立てる") },
		{ EEvsEventCommand::Unflag, TEXT("印を消す") },
		{ EEvsEventCommand::Offer, TEXT("依頼") },
		{ EEvsEventCommand::Report, TEXT("報告") },
		{ EEvsEventCommand::Warp, TEXT("場所を移す（渡し舟）") },
		{ EEvsEventCommand::Camera, TEXT("カメラを動かす") },
		{ EEvsEventCommand::AddItem, TEXT("品を渡す") },
		{ EEvsEventCommand::RemoveItem, TEXT("品を減らす") },
		{ EEvsEventCommand::AddGold, TEXT("お金を渡す") },
		{ EEvsEventCommand::Join, TEXT("仲間に加える") },
		{ EEvsEventCommand::Away, TEXT("仲間を一時離脱させる") },
		{ EEvsEventCommand::Return, TEXT("離脱中の仲間を戻す") },
		{ EEvsEventCommand::PlayCinematic, TEXT("映像を流す") },
	};
	const FLinearColor EvsEpErrorColor(1.f, 0.35f, 0.3f);

	FText EvsEpText(const FString& S) { return FText::FromString(S); }
}

void SEvsEventPanel::Construct(const FArguments& InArgs)
{
	Model.Load(UEvsMasterDataSubsystem::GetGameDataDirectory(), Status);
	for (const FEvsEpKind& Kind : EvsEpKinds)
	{
		KindOptions.Add(MakeShared<FString>(Kind.Label));
	}
	for (const FName Talker : Model.GetTalkers())
	{
		TalkerOptions.Add(MakeShared<FString>(Talker.ToString()));
	}
	NewEventWho = Model.GetTalkers().Num() > 0 ? Model.GetTalkers()[0] : NAME_None;

	auto Button = [](const TCHAR* Label, const TCHAR* Tip, FOnClicked OnClicked)
	{
		return SNew(SButton).Text(EvsEpText(Label)).ToolTipText(EvsEpText(Tip)).OnClicked(OnClicked);
	};

	ChildSlot
	[
		SNew(SVerticalBox)
		// 上の帯：保存・読み直す・新しいイベント・状態の文。
		+ SVerticalBox::Slot().AutoHeight().Padding(4.f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 4.f, 0.f)
			[ Button(TEXT("保存"), TEXT("直したイベントを全部 JSON に書きます。誤りがあっても書きます（誤りのある間、ゲームはそのイベントを動かしません）"), FOnClicked::CreateSP(this, &SEvsEventPanel::ClickSave)) ]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 12.f, 0.f)
			[ Button(TEXT("読み直す"), TEXT("GameData を読み直し、全部のイベントを確かめ直します（テキストエディタで直したとき）"), FOnClicked::CreateSP(this, &SEvsEventPanel::ClickReload)) ]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 4.f, 0.f)
			[ SNew(STextBlock).Text(LOCTEXT("NewId", "新しいイベント ID")) ]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 4.f, 0.f)
			[
				SNew(SBox).WidthOverride(140.f)
				[
					SNew(SEditableTextBox).HintText(LOCTEXT("NewIdHint", "ev_..."))
					.OnTextChanged_Lambda([this](const FText& T) { NewEventId = T.ToString(); })
				]
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 4.f, 0.f)
			[ SNew(STextBlock).Text(LOCTEXT("NewWho", "相手")) ]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 4.f, 0.f)
			[
				SNew(SComboBox<TSharedPtr<FString>>)
				.OptionsSource(&TalkerOptions)
				.OnGenerateWidget_Lambda([](TSharedPtr<FString> O) { return SNew(STextBlock).Text(EvsEpText(O.IsValid() ? *O : FString())); })
				.OnSelectionChanged_Lambda([this](TSharedPtr<FString> O, ESelectInfo::Type) { if (O.IsValid()) { NewEventWho = FName(**O); } })
				[ SNew(STextBlock).Text_Lambda([this]() { return EvsEpText(Model.TalkerName(NewEventWho)); }) ]
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 12.f, 0.f)
			[ Button(TEXT("作る"), TEXT("新しいイベントを作ります（保存するとファイルができます）"), FOnClicked::CreateSP(this, &SEvsEventPanel::ClickNewEvent)) ]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 4.f, 0.f)
			[ Button(TEXT("流す"), TEXT("試しの場を始め、このイベントを始めから流します"), FOnClicked::CreateLambda([this]() { return ClickPlay(false); })) ]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 4.f, 0.f)
			[ Button(TEXT("ここから流す"), TEXT("試しの場を始め、選んだ命令から流します（手前の命令は行いません）"), FOnClicked::CreateLambda([this]() { return ClickPlay(true); })) ]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 12.f, 0.f)
			[ Button(TEXT("シーケンサーで開く"), TEXT("選んだ「映像を流す」のシーケンスを、シーケンサーで開きます"), FOnClicked::CreateSP(this, &SEvsEventPanel::ClickOpenSequencer)) ]
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
			[ SNew(STextBlock).Text_Lambda([this]() { return EvsEpText(Status); }) ]
		]
		// 試しの印：選んだイベントの条件ごとに、当てはまることにするか。
		+ SVerticalBox::Slot().AutoHeight().Padding(4.f, 0.f, 4.f, 4.f)
		[ SAssignNew(TrialBox, SBox) ]
		+ SVerticalBox::Slot().FillHeight(1.f)
		[
			SNew(SSplitter).Orientation(Orient_Vertical)
			+ SSplitter::Slot().Value(0.62f)
			[
				SNew(SSplitter)
				// 左：イベントの一覧。
				+ SSplitter::Slot().Value(0.18f)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight().Padding(2.f)
					[
						SNew(SSearchBox).HintText(LOCTEXT("Filter", "名前で絞る"))
						.OnTextChanged_Lambda([this](const FText& T) { Filter = T.ToString(); RefreshDocs(); })
					]
					+ SVerticalBox::Slot().FillHeight(1.f)
					[
						SAssignNew(DocList, SListView<TSharedPtr<int32>>)
						.ListItemsSource(&DocItems)
						.SelectionMode(ESelectionMode::Single)
						.OnGenerateRow_Lambda([this](TSharedPtr<int32> Item, const TSharedRef<STableViewBase>& Owner)
						{
							const FEvsEventDoc& Doc = Model.GetDocs()[*Item];
							const bool bBad = !Doc.bSyntaxOk || Doc.Errors.Num() > 0;
							const FString Label = FString::Printf(TEXT("%s%s%s"), bBad ? TEXT("× ") : TEXT("　 "), *FPaths::GetCleanFilename(Doc.File).Replace(TEXT(".event.json"), TEXT("")), Doc.IsDirty() ? TEXT(" *") : TEXT(""));
							return SNew(STableRow<TSharedPtr<int32>>, Owner)
							[
								SNew(STextBlock).Text(EvsEpText(Label)).ColorAndOpacity(bBad ? FSlateColor(EvsEpErrorColor) : FSlateColor::UseForeground())
								.ToolTipText(EvsEpText(FString::Printf(TEXT("%s（相手 %s）"), *Doc.File, *Model.TalkerName(Doc.Def.Who))))
							];
						})
						.OnSelectionChanged_Lambda([this](TSharedPtr<int32> Item, ESelectInfo::Type Info)
						{
							if (Item.IsValid() && Info != ESelectInfo::Direct && Model.SelectDoc(*Item))
							{
								SelectedRow = INDEX_NONE;
								RefreshRows();
							}
						})
					]
				]
				// 真ん中：命令の並びと、足す・消す・動かすボタン。
				+ SSplitter::Slot().Value(0.5f)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight().Padding(2.f)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 2.f, 0.f)
						[
							SNew(SComboBox<TSharedPtr<FString>>)
							.OptionsSource(&KindOptions)
							.OnGenerateWidget_Lambda([](TSharedPtr<FString> O) { return SNew(STextBlock).Text(EvsEpText(O.IsValid() ? *O : FString())); })
							.OnSelectionChanged_Lambda([this](TSharedPtr<FString> O, ESelectInfo::Type)
							{
								const int32 Index = KindOptions.IndexOfByKey(O);
								if (Index != INDEX_NONE) { InsertKind = EvsEpKinds[Index].Kind; }
							})
							[
								SNew(STextBlock).Text_Lambda([this]()
								{
									for (const FEvsEpKind& K : EvsEpKinds) { if (K.Kind == InsertKind) { return EvsEpText(K.Label); } }
									return FText::GetEmpty();
								})
							]
						]
						+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 8.f, 0.f)
						[ Button(TEXT("足す"), TEXT("選んだ命令の後ろに足します。見出しを選べばその塊の頭、◇ を選べばその塊の終わり、場合を選べばその場合の中の頭"), FOnClicked::CreateSP(this, &SEvsEventPanel::ClickInsert)) ]
						+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 8.f, 0.f)
						[ Button(TEXT("場合を足す"), TEXT("「場合を選ぶ」の場合を足します（場合を選ぶ・場合を選んで押す）"), FOnClicked::CreateSP(this, &SEvsEventPanel::ClickAddCase)) ]
						+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 2.f, 0.f)
						[ Button(TEXT("消す"), TEXT("選んだ命令を、中の塊ごと消します"), FOnClicked::CreateSP(this, &SEvsEventPanel::ClickRemove)) ]
						+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 2.f, 0.f)
						[ Button(TEXT("↑"), TEXT("同じ塊の中で 1 つ上へ"), FOnClicked::CreateLambda([this]() { return ClickMove(-1); })) ]
						+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 8.f, 0.f)
						[ Button(TEXT("↓"), TEXT("同じ塊の中で 1 つ下へ"), FOnClicked::CreateLambda([this]() { return ClickMove(1); })) ]
						+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 2.f, 0.f)
						[ Button(TEXT("入れる"), TEXT("すぐ上の「もし」「場合を選ぶ」「依頼」の、中身のある最後の塊の終わりへ入れます。台詞は、すぐ上の「映像を流す」の中へも入れられます"), FOnClicked::CreateSP(this, &SEvsEventPanel::ClickPushIn)) ]
						+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 8.f, 0.f)
						[ Button(TEXT("出す"), TEXT("いまの塊から、塊を持つ命令のすぐ後ろへ出します"), FOnClicked::CreateSP(this, &SEvsEventPanel::ClickPullOut)) ]
						+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 2.f, 0.f)
						[ Button(TEXT("写す"), TEXT("選んだ命令を、中の塊ごと写します"), FOnClicked::CreateSP(this, &SEvsEventPanel::ClickCopy)) ]
						+ SHorizontalBox::Slot().AutoWidth()
						[ Button(TEXT("貼る"), TEXT("写した命令を、足すのと同じ場所に貼ります"), FOnClicked::CreateSP(this, &SEvsEventPanel::ClickPaste)) ]
					]
					+ SVerticalBox::Slot().FillHeight(1.f)
					[
						SAssignNew(RowList, SListView<TSharedPtr<FEvsEvRow>>)
						.ListItemsSource(&RowItems)
						.SelectionMode(ESelectionMode::Single)
						.OnGenerateRow_Lambda([](TSharedPtr<FEvsEvRow> Item, const TSharedRef<STableViewBase>& Owner)
						{
							const bool bBad = !Item->Error.IsEmpty();
							const bool bQuiet = Item->Kind == EEvsEvRow::End;
							const FSlateColor Color = bBad ? FSlateColor(EvsEpErrorColor) : bQuiet ? FSlateColor::UseSubduedForeground() : FSlateColor::UseForeground();
							return SNew(STableRow<TSharedPtr<FEvsEvRow>>, Owner)
							[
								SNew(SHorizontalBox)
								+ SHorizontalBox::Slot().AutoWidth().Padding(4.f + 18.f * Item->Depth, 1.f, 4.f, 1.f)
								[
									SNew(STextBlock).Text(EvsEpText((Item->Kind == EEvsEvRow::Command || Item->Kind == EEvsEvRow::Start ? TEXT("◆ ") : TEXT(":")) + Item->Label))
									.ColorAndOpacity(Color)
								]
								+ SHorizontalBox::Slot().FillWidth(1.f).Padding(12.f, 1.f, 4.f, 1.f)
								[
									SNew(STextBlock).Text(EvsEpText(Item->Error)).ColorAndOpacity(FSlateColor(EvsEpErrorColor))
								]
							];
						})
						.OnSelectionChanged_Lambda([this](TSharedPtr<FEvsEvRow> Item, ESelectInfo::Type Info)
						{
							if (Info == ESelectInfo::Direct)
							{
								return;	// SelectRow から選んだときは、そちらで詳しい欄を作る
							}
							SelectedRow = RowItems.IndexOfByKey(Item);
							RefreshDetails();
							RefreshPreview();
						})
					]
				]
				// 右：詳しい欄。
				+ SSplitter::Slot().Value(0.32f)
				[
					SNew(SScrollBox)
					+ SScrollBox::Slot().Padding(6.f)
					[
						SAssignNew(DetailsBox, SBox)
					]
				]
			]
			// 下：窓のプレビュー・JSON・誤りの一覧。
			+ SSplitter::Slot().Value(0.38f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(2.f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 2.f, 0.f)
					[ Button(TEXT("窓のプレビュー"), TEXT("選んだ台詞・依頼・報告を、ゲームと同じ会話の窓で出します"), FOnClicked::CreateLambda([this]() { ShowBottom(0); return FReply::Handled(); })) ]
					+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 2.f, 0.f)
					[ Button(TEXT("JSON"), TEXT("このイベントの JSON（保存する文）。▶ は選んだ命令の行、× は誤りの行"), FOnClicked::CreateLambda([this]() { ShowBottom(1); return FReply::Handled(); })) ]
					+ SHorizontalBox::Slot().AutoWidth()
					[ Button(TEXT("誤りの一覧"), TEXT("全部のイベントの誤り。クリックでその命令へ"), FOnClicked::CreateLambda([this]() { ShowBottom(2); return FReply::Handled(); })) ]
				]
				+ SVerticalBox::Slot().FillHeight(1.f)
				[
					SAssignNew(BottomSwitcher, SWidgetSwitcher)
					+ SWidgetSwitcher::Slot()
					[
						SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(FLinearColor(0.18f, 0.32f, 0.2f)).Padding(16.f)
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
							[
								SNew(SEvsTalkWindow)
								.Speaker_Lambda([this]() { return EvsEpText(PreviewSpeaker); })
								.Text_Lambda([this]() { return EvsEpText(GetPreviewText()); })
								.ArrowVisibility_Lambda([this]() { return PreviewPages.Num() > 0 ? EVisibility::Visible : EVisibility::Hidden; })
							]
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(16.f, 0.f)
							[
								SNew(SVerticalBox)
								+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 6.f)
								[
									SNew(STextBlock).ColorAndOpacity(FLinearColor::White).Text_Lambda([this]()
									{
										return PreviewPages.Num() == 0 ? LOCTEXT("NoPreview", "台詞・依頼・報告を選ぶと、ここに窓が出ます")
											: EvsEpText(FString::Printf(TEXT("%d 枚のうち %d 枚目（1 行 %d 字・%d 行）"), PreviewPages.Num(), PreviewPage + 1, EvsTalkWindow::CharsPerLine, EvsTalkWindow::LinesPerPage));
									})
								]
								+ SVerticalBox::Slot().AutoHeight()
								[ Button(TEXT("▼ 送る"), TEXT("次の枚へ。最後の枚なら、試しの印の分かれ道で次に出る台詞へ（もう無ければ最初の枚へ）"), FOnClicked::CreateLambda([this]() { NextPreviewPage(); return FReply::Handled(); })) ]
							]
						]
					]
					+ SWidgetSwitcher::Slot()
					[
						SNew(SMultiLineEditableTextBox).IsReadOnly(true).Font(FCoreStyle::GetDefaultFontStyle("Mono", 9))
						.Text_Lambda([this]() { return EvsEpText(GetJsonView()); })
					]
					+ SWidgetSwitcher::Slot()
					[
						SAssignNew(ErrorList, SListView<TSharedPtr<FEvsEventError>>)
						.ListItemsSource(&ErrorItems)
						.OnGenerateRow_Lambda([](TSharedPtr<FEvsEventError> Item, const TSharedRef<STableViewBase>& Owner)
						{
							return SNew(STableRow<TSharedPtr<FEvsEventError>>, Owner)
							[ SNew(STextBlock).Text(EvsEpText(Item->ToString())).ColorAndOpacity(FSlateColor(EvsEpErrorColor)) ];
						})
						.OnSelectionChanged_Lambda([this](TSharedPtr<FEvsEventError> Item, ESelectInfo::Type Info)
						{
							if (!Item.IsValid() || Info == ESelectInfo::Direct)
							{
								return;
							}
							// その誤りのイベントを開き、同じ行の命令を選ぶ。
							const int32 Doc = Model.GetDocs().IndexOfByPredicate([&Item](const FEvsEventDoc& D) { return D.File == Item->File; });
							if (Doc != INDEX_NONE && Model.SelectDoc(Doc))
							{
								RefreshRows();
								const int32 Row = RowItems.IndexOfByPredicate([&Item](const TSharedPtr<FEvsEvRow>& R) { return R->Line == Item->Line && R->Kind == EEvsEvRow::Command; });
								SelectRow(Row != INDEX_NONE ? Row : 0);
							}
						})
					]
				]
			]
		]
	];
	RefreshDocs();
	RefreshRows();
}

void SEvsEventPanel::Defer(TFunction<void()> Work)
{
	RegisterActiveTimer(0.f, FWidgetActiveTimerDelegate::CreateLambda([Work](double, float)
	{
		Work();
		return EActiveTimerReturnType::Stop;
	}));
}

const FEvsEvRow* SEvsEventPanel::GetRow() const
{
	return RowItems.IsValidIndex(SelectedRow) ? RowItems[SelectedRow].Get() : nullptr;
}

void SEvsEventPanel::RefreshDocs()
{
	DocItems.Reset();
	const TArray<FEvsEventDoc>& Docs = Model.GetDocs();
	for (int32 I = 0; I < Docs.Num(); ++I)
	{
		if (Filter.IsEmpty() || Docs[I].File.Contains(Filter) || Model.TalkerName(Docs[I].Def.Who).Contains(Filter))
		{
			DocItems.Add(MakeShared<int32>(I));
		}
	}
	if (DocList.IsValid())
	{
		DocList->RequestListRefresh();
		for (const TSharedPtr<int32>& Item : DocItems)
		{
			if (*Item == Model.GetSelectedDoc())
			{
				DocList->SetSelection(Item, ESelectInfo::Direct);
			}
		}
	}
	ErrorItems.Reset();
	for (const FEvsEventError& E : Model.GetAllErrors())
	{
		ErrorItems.Add(MakeShared<FEvsEventError>(E));
	}
	if (ErrorList.IsValid())
	{
		ErrorList->RequestListRefresh();
	}
}

void SEvsEventPanel::RefreshRows(const FEvsEvPath* KeepPath, EEvsEvRow KeepKind)
{
	RowItems.Reset();
	for (const FEvsEvRow& Row : Model.BuildRows())
	{
		RowItems.Add(MakeShared<FEvsEvRow>(Row));
	}
	int32 Select = INDEX_NONE;
	if (KeepPath)
	{
		Select = RowItems.IndexOfByPredicate([&](const TSharedPtr<FEvsEvRow>& R) { return R->Kind == KeepKind && R->Path == *KeepPath; });
		if (Select == INDEX_NONE)
		{
			// 塊が空になって命令が無くなったら、その塊の終わりの印（◇）を選ぶ。
			Select = RowItems.IndexOfByPredicate([&](const TSharedPtr<FEvsEvRow>& R) { return R->Kind == EEvsEvRow::End && R->Path == *KeepPath; });
		}
	}
	if (RowList.IsValid())
	{
		RowList->RequestListRefresh();
	}
	SelectedRow = INDEX_NONE;
	SelectRow(Select != INDEX_NONE ? Select : 0);
	RefreshTrial();
}

void SEvsEventPanel::RefreshTrial()
{
	if (!TrialBox.IsValid())
	{
		return;
	}
	const TArray<FString> Conds = Model.GetTrialConditions();
	const TSharedRef<SWrapBox> Box = SNew(SWrapBox).UseAllottedSize(true);
	Box->AddSlot().Padding(0.f, 0.f, 12.f, 0.f).VAlign(VAlign_Center)
	[ SNew(STextBlock).Text(Conds.Num() > 0 ? LOCTEXT("Trial", "試しの印") : LOCTEXT("NoTrial", "試しの印：このイベントに分かれ道はありません")) ];
	for (const FString& Cond : Conds)
	{
		Box->AddSlot().Padding(0.f, 0.f, 12.f, 0.f)
		[
			SNew(SCheckBox)
			.IsChecked_Lambda([this, Cond]() { return Model.IsTrialOn(Cond) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
			.OnCheckStateChanged_Lambda([this, Cond](ECheckBoxState S) { SetTrial(Cond, S == ECheckBoxState::Checked); })
			[ SNew(STextBlock).Text(EvsEpText(Cond)) ]
		];
	}
	TrialBox->SetContent(Box);
}

void SEvsEventPanel::SetTrial(const FString& Cond, bool bOn)
{
	Model.SetTrial(Cond, bOn);
}

bool SEvsEventPanel::SelectEvent(FName EventId)
{
	const int32 Doc = Model.FindDoc(EventId);
	if (!Model.SelectDoc(Doc))
	{
		return false;
	}
	RefreshDocs();
	RefreshRows();
	return true;
}

bool SEvsEventPanel::SelectRow(int32 Index)
{
	if (!RowItems.IsValidIndex(Index))
	{
		SelectedRow = INDEX_NONE;
		RefreshDetails();
		RefreshPreview();
		return false;
	}
	SelectedRow = Index;
	if (RowList.IsValid())
	{
		RowList->SetSelection(RowItems[Index], ESelectInfo::Direct);
		RowList->RequestScrollIntoView(RowItems[Index]);
	}
	RefreshDetails();
	RefreshPreview();
	return true;
}

void SEvsEventPanel::ShowBottom(int32 Tab)
{
	if (BottomSwitcher.IsValid())
	{
		BottomSwitcher->SetActiveWidgetIndex(FMath::Clamp(Tab, 0, 2));
	}
}

void SEvsEventPanel::RefreshPreview()
{
	PreviewPages.Reset();
	PreviewPage = 0;
	PreviewSpeaker.Reset();
	FString Text;
	const FEvsEvRow* Row = GetRow();
	if (Row && Row->Kind == EEvsEvRow::Command && Model.GetPreview(Row->Path, PreviewSpeaker, Text))
	{
		PreviewPages = EvsTalkWindow::SplitPages(Text);
	}
}

void SEvsEventPanel::NextPreviewPage()
{
	if (PreviewPages.IsValidIndex(PreviewPage + 1))
	{
		++PreviewPage;
		return;
	}
	const FEvsEvRow* Row = GetRow();
	FEvsEvPath Next;
	if (Row && (Row->Kind == EEvsEvRow::Command || Row->Kind == EEvsEvRow::Start) && Model.FindNextShown(Row->Kind == EEvsEvRow::Command ? Row->Path : FEvsEvPath(), Next))
	{
		const int32 Index = RowItems.IndexOfByPredicate([&Next](const TSharedPtr<FEvsEvRow>& R) { return R->Kind == EEvsEvRow::Command && R->Path == Next; });
		if (Index != INDEX_NONE)
		{
			SelectRow(Index);
			return;
		}
	}
	PreviewPage = 0;
}

FString SEvsEventPanel::GetPreviewText() const
{
	return PreviewPages.IsValidIndex(PreviewPage) ? PreviewPages[PreviewPage] : FString();
}

FString SEvsEventPanel::GetJsonView() const
{
	const FEvsEventDoc* Doc = Model.GetDoc();
	if (!Doc)
	{
		return FString();
	}
	TSet<int32> ErrorLines;
	for (const FEvsEventError& E : Doc->Errors)
	{
		ErrorLines.Add(E.Line);
	}
	const FEvsEvRow* Row = GetRow();
	const int32 Selected = Row ? Row->Line : 0;
	TArray<FString> Lines;
	Doc->Text.Replace(TEXT("\r\n"), TEXT("\n")).ParseIntoArray(Lines, TEXT("\n"), false);
	FString Out;
	for (int32 I = 0; I < Lines.Num(); ++I)
	{
		const int32 Line = I + 1;
		const TCHAR* Mark = Line == Selected ? TEXT("▶") : ErrorLines.Contains(Line) ? TEXT("×") : TEXT("  ");
		Out += FString::Printf(TEXT("%s%4d  %s\n"), Mark, Line, *Lines[I]);
	}
	return Out;
}

TSharedRef<SWidget> SEvsEventPanel::MakePicker(const TArray<FString>& Options, const FString& Current, TFunction<void(const FString&)> OnPick)
{
	TSharedPtr<TArray<TSharedPtr<FString>>> Items = MakeShared<TArray<TSharedPtr<FString>>>();
	for (const FString& O : Options)
	{
		Items->Add(MakeShared<FString>(O));
	}
	PickerOptions.Add(Items);
	return SNew(SComboBox<TSharedPtr<FString>>)
		.OptionsSource(Items.Get())
		.OnGenerateWidget_Lambda([](TSharedPtr<FString> O) { return SNew(STextBlock).Text(EvsEpText(O.IsValid() ? *O : FString())); })
		.OnSelectionChanged_Lambda([this, OnPick](TSharedPtr<FString> O, ESelectInfo::Type Info)
		{
			if (O.IsValid() && Info != ESelectInfo::Direct)
			{
				const FString Value = *O;
				Defer([OnPick, Value]() { OnPick(Value); });
			}
		})
		[ SNew(STextBlock).Text(EvsEpText(Current.IsEmpty() ? FString(TEXT("（選ぶ）")) : Current)) ];
}

void SEvsEventPanel::RefreshDetails()
{
	if (!DetailsBox.IsValid())
	{
		return;
	}
	PickerOptions.Reset();
	const FEvsEvRow* Row = GetRow();
	const FEvsEventDoc* Doc = Model.GetDoc();
	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
	auto Note = [&Box](const FString& Text, bool bError = false)
	{
		Box->AddSlot().AutoHeight().Padding(0.f, 2.f)
		[ SNew(STextBlock).AutoWrapText(true).Text(EvsEpText(Text)).ColorAndOpacity(bError ? FSlateColor(EvsEpErrorColor) : FSlateColor::UseForeground()) ];
	};
	auto Field = [&Box](const TCHAR* Label, TSharedRef<SWidget> Widget)
	{
		Box->AddSlot().AutoHeight().Padding(0.f, 6.f, 0.f, 0.f)[ SNew(STextBlock).Text(EvsEpText(Label)) ];
		Box->AddSlot().AutoHeight().Padding(0.f, 2.f)[ Widget ];
	};
	if (!Doc || !Row)
	{
		Note(TEXT("イベントと命令を選んでください"));
		DetailsBox->SetContent(Box);
		return;
	}
	if (!Doc->bSyntaxOk)
	{
		Note(TEXT("このファイルは JSON として読めないので、ここでは直せません。テキストエディタで直して「読み直す」を押してください。"), true);
	}
	if (!Row->Error.IsEmpty())
	{
		Note(TEXT("誤り：") + Row->Error, true);
	}
	const FEvsEvPath Path = Row->Path;
	auto Commit = [this, Path](EEvsEvField F, const FString& Value)
	{
		Defer([this, Path, F, Value]()
		{
			FString Message;
			const bool bOk = Model.SetField(Path, F, Value, Message);
			AfterEdit(bOk, Path, Message);
		});
	};
	auto TextField = [&](const TCHAR* Label, EEvsEvField F, const FString& Value, bool bMulti)
	{
		if (bMulti)
		{
			Field(Label, SNew(SBox).MinDesiredHeight(70.f)
			[
				SNew(SMultiLineEditableTextBox).Text(EvsEpText(Value)).AutoWrapText(true)
				.OnTextCommitted_Lambda([Commit, F, Value](const FText& T, ETextCommit::Type) { if (T.ToString() != Value) { Commit(F, T.ToString()); } })
			]);
		}
		else
		{
			Field(Label, SNew(SEditableTextBox).Text(EvsEpText(Value))
				.OnTextCommitted_Lambda([Commit, F, Value](const FText& T, ETextCommit::Type) { if (T.ToString() != Value) { Commit(F, T.ToString()); } }));
		}
	};
	auto Names = [](const TArray<FName>& In) { TArray<FString> Out; for (const FName N : In) { Out.Add(N.ToString()); } return Out; };

	if (Row->Kind == EEvsEvRow::Start)
	{
		const FEvsEventDef& Def = Doc->Def;
		Note(FString::Printf(TEXT("イベント %s（%s）"), *Def.Id.ToString(), *Doc->File));
		const bool bTalk = Def.By.Contains(FName(TEXT("talk")));
		const bool bBump = Def.By.Contains(FName(TEXT("bump")));
		const bool bUse = Def.By.Contains(FName(TEXT("use")));
		const FName Who = Def.Who;
		const bool bOnce = Def.bOnce;
		auto SetStart = [this](FName W, bool T, bool B, bool U, bool O)
		{
			Defer([this, W, T, B, U, O]()
			{
				Model.SetStart(W, T, B, O, Status, U);
				RefreshDocs();
				RefreshRows();	// 始まりの行（いつも 1 行目）を選び直す
			});
		};
		Field(TEXT("相手（話せる人）"), MakePicker(Names(Model.GetTalkers()), FString::Printf(TEXT("%s（%s）"), *Model.TalkerName(Who), *Who.ToString()),
			[SetStart, bTalk, bBump, bUse, bOnce](const FString& V) { SetStart(FName(*V), bTalk, bBump, bUse, bOnce); }));
		auto Check = [&](const TCHAR* Label, bool bValue, TFunction<void(bool)> OnSet)
		{
			Box->AddSlot().AutoHeight().Padding(0.f, 4.f, 0.f, 0.f)
			[
				SNew(SCheckBox).IsChecked(bValue ? ECheckBoxState::Checked : ECheckBoxState::Unchecked)
				.OnCheckStateChanged_Lambda([OnSet](ECheckBoxState S) { OnSet(S == ECheckBoxState::Checked); })
				[ SNew(STextBlock).Text(EvsEpText(Label)) ]
			];
		};
		Check(TEXT("話しかけて始まる（E・クリック）"), bTalk, [SetStart, Who, bBump, bUse, bOnce](bool V) { SetStart(Who, V, bBump, bUse, bOnce); });
		Check(TEXT("ぶつかって始まる"), bBump, [SetStart, Who, bTalk, bUse, bOnce](bool V) { SetStart(Who, bTalk, V, bUse, bOnce); });
		Check(TEXT("品を使って始まる"), bUse, [SetStart, Who, bTalk, bBump, bOnce](bool V) { SetStart(Who, bTalk, bBump, V, bOnce); });
		Check(TEXT("一度だけ（済むと印 event.<ID> が立つ）"), bOnce, [SetStart, Who, bTalk, bBump, bUse](bool V) { SetStart(Who, bTalk, bBump, bUse, V); });
		DetailsBox->SetContent(Box);
		return;
	}
	if (Row->Kind != EEvsEvRow::Command)
	{
		Note(Row->Kind == EEvsEvRow::End ? TEXT("塊の終わりです。「足す」で、この塊の終わりに命令を足します。") : TEXT("塊の見出しです。「足す」で、この塊の頭に命令を足します。"));
		DetailsBox->SetContent(Box);
		return;
	}
	const FEvsEventCommand* C = Model.FindCommand(Path);
	if (!C)
	{
		DetailsBox->SetContent(Box);
		return;
	}
	switch (C->Kind)
	{
	case EEvsEventCommand::Say:
	{
		Note(TEXT("台詞：会話の窓に出します（1 行 20 字・3 行で 1 枚。長ければ次の枚へ）。"));
		TextField(TEXT("ID（イベントの中で重ならない名前）"), EEvsEvField::Id, C->Id.ToString(), false);
		TArray<FString> Who = { TEXT("（イベントの相手）"), EvsEvent::HeroSpeaker.ToString() };
		Who.Append(Names(Model.GetTalkers()));
		Field(TEXT("話す人"), MakePicker(Who, C->Who.IsNone() ? FString(TEXT("（イベントの相手）")) : C->Who.ToString(),
			[Commit](const FString& V) { Commit(EEvsEvField::Who, V.StartsWith(TEXT("（")) ? FString() : V); }));
		TextField(TEXT("本文（入力欄から離れると決まります）"), EEvsEvField::Text, C->Text, true);
		if (Model.FindCinematicOf(Path))
		{
			Note(TEXT("映像の途中で出す台詞：シーケンスの目印の所で映像を止めて、窓を出します。シーケンサーで時間を合わせてから、目印を置きます。"));
			Box->AddSlot().AutoHeight().HAlign(HAlign_Left).Padding(0.f, 4.f)
			[
				SNew(SButton).Text(LOCTEXT("PlaceMark", "この台詞の目印をシーケンスに置く"))
				.OnClicked_Lambda([this]() { Defer([this]() { ClickPlaceMark(); }); return FReply::Handled(); })
			];
		}
		break;
	}
	case EEvsEventCommand::If:
	{
		Note(C->bCase ? TEXT("場合：上から見て、最初に条件が当てはまった場合の中身だけを行います。") : TEXT("もし：条件が当てはまれば上の塊、そうでなければ「そうでなければ」の塊を行います。"));
		TextField(TEXT("条件"), EEvsEvField::Cond, C->Cond, false);
		Field(TEXT("条件を選ぶ"), MakePicker(Model.GetConditions(), C->Cond, [Commit](const FString& V) { Commit(EEvsEvField::Cond, V); }));
		Note(TEXT("quest.<クエスト>＝終えた／can_report:<クエスト>＝報告できる／can_offer:<クエスト>＝依頼できる／story.<印>／event.<イベント>＝一度だけのイベントが済んだ"));
		break;
	}
	case EEvsEventCommand::Choose:
		Note(TEXT("場合を選ぶ：中の場合を上から見て、最初に当てはまった場合だけを行います。どれも当てはまらなければ「どれでもなければ」を行います（DEC-294）。場合は「場合を足す」で足します。"));
		break;
	case EEvsEventCommand::Flag:
	case EEvsEventCommand::Unflag:
	{
		Note(C->Kind == EEvsEventCommand::Flag ? TEXT("物語の印を立てます。印は story. で始めます。") : TEXT("物語の印を消します。"));
		TextField(TEXT("印"), EEvsEvField::Name, C->Name.ToString(), false);
		TArray<FString> Story = Model.GetConditions().FilterByPredicate([](const FString& S) { return S.StartsWith(TEXT("story.")); });
		Field(TEXT("今ある印から選ぶ"), MakePicker(Story, C->Name.ToString(), [Commit](const FString& V) { Commit(EEvsEvField::Name, V); }));
		break;
	}
	case EEvsEventCommand::Offer:
	case EEvsEventCommand::Report:
	{
		Note(C->Kind == EEvsEventCommand::Offer ? TEXT("依頼：依頼の画面を開き、受けたか断ったかで塊を分けます。もう受けていれば飛ばします。") : TEXT("報告：報酬を渡して、お礼を窓に出します。"));
		Field(TEXT("クエスト（このイベントの相手が依頼人のもの）"), MakePicker(Names(Model.GetQuestsOf(Doc->Def.Who)), C->Name.ToString(), [Commit](const FString& V) { Commit(EEvsEvField::Name, V); }));
		TextField(TEXT("窓の文（空なら決まった文）"), EEvsEvField::Text, C->Text, true);
		break;
	}
	case EEvsEventCommand::Warp:
		Note(TEXT("場所を移す：イベントが終わったら、主人公を選んだ人のそばの、水でない所へ移します（渡し舟。DEC-321）。"));
		Field(TEXT("移す先の人"), MakePicker(Names(Model.GetTalkers()), C->Name.ToString(), [Commit](const FString& V) { Commit(EEvsEvField::Name, V); }));
		break;
	case EEvsEventCommand::AddItem:
		Note(TEXT("品を渡す：品の ID（items.json）を書きます。持てないときのために、条件 room:<品> で先に分けておきます。"));
		TextField(TEXT("品の ID"), EEvsEvField::Name, C->Name.ToString(), false);
		break;
	case EEvsEventCommand::RemoveItem:
		Note(TEXT("品を減らす：品の ID（items.json）を書きます。持っているかは、条件 item:<品> で先に分けておきます。"));
		TextField(TEXT("品の ID"), EEvsEvField::Name, C->Name.ToString(), false);
		break;
	case EEvsEventCommand::AddGold:
		Note(TEXT("お金を渡す：1 以上の数字を書きます。二度渡さないように、印（story.〜）で先に分けておきます。"));
		TextField(TEXT("額（G）"), EEvsEvField::Name, C->Name.ToString(), false);
		break;
	case EEvsEventCommand::Join:
	case EEvsEventCommand::Away:
	case EEvsEventCommand::Return:
		Note(TEXT("仲間の命令：人物 ID（people.json の personId の数字）を書きます。"));
		TextField(TEXT("人物 ID"), EEvsEvField::Name, C->Name.ToString(), false);
		break;
	case EEvsEventCommand::PlayCinematic:
		Note(TEXT("映像を流す：シーケンスの資産の名前を書きます（/Game/Evs/Art/Ground/Sequences の中。下のフォルダーなら「フォルダー/名前」）。終わるまで次へ進みません。資産がまだ無ければ、遊びでは飛ばして進みます。"));
		TextField(TEXT("映像の名前"), EEvsEvField::Name, C->Name.ToString(), false);
		if (const TArray<FEvsEvCastRow> CastRows = Model.GetCast(Path); CastRows.Num() > 0)
		{
			Note(TEXT("役の当てはめ：シーケンスの人物に付けた役の名前ごとに、その場の誰にするかを選びます。当てはめなければ、シーケンスの中の人物のまま流れます。"));
			TArray<FString> People = { TEXT("（当てはめない）"), EvsEvent::HeroSpeaker.ToString() };
			People.Append(Names(Model.GetTalkers()));
			for (const FEvsEvCastRow& CastRow : CastRows)
			{
				const FName Role = CastRow.Role;
				const FString Label = FString::Printf(TEXT("役「%s」%s"), *Role.ToString(), CastRow.bInSequence ? TEXT("") : TEXT("（今のシーケンスには無い）"));
				Field(*Label, MakePicker(People, CastRow.Who.IsNone() ? People[0] : CastRow.Who.ToString(), [this, Path, Role](const FString& V)
				{
					const FName Chosen = V.StartsWith(TEXT("（")) ? FName() : FName(*V);
					Defer([this, Path, Role, Chosen]()
					{
						FString Message;
						const bool bOk = Model.SetCast(Path, Role, Chosen, Message);
						AfterEdit(bOk, Path, Message);
					});
				}));
			}
		}
		Note(TEXT("映像の途中で出す台詞は、この命令の中（◇）に足します。"));
		break;
	case EEvsEventCommand::Camera:
		Note(TEXT("カメラを動かす：次の台詞から、カメラを地点へなめらかに移して見下ろします。地点は相手の町の中心からのずれ「x,y」（m。x が北・y が東）か、主人公へ戻す「hero」。イベントが終わると主人公へ戻ります（DEC-323）。"));
		TextField(TEXT("地点"), EEvsEvField::Text, C->Text, false);
		break;
	}
	Note(FString::Printf(TEXT("JSON の %d 行"), Row->Line));
	DetailsBox->SetContent(Box);
}

void SEvsEventPanel::AfterEdit(bool bOk, const FEvsEvPath& Select, const FString& Message)
{
	Status = Message;
	if (!bOk)
	{
		return;
	}
	RefreshDocs();
	RefreshRows(&Select, EEvsEvRow::Command);
}

FReply SEvsEventPanel::ClickSave()
{
	Model.SaveAll(Status);
	RefreshDocs();
	return FReply::Handled();
}

FReply SEvsEventPanel::ClickReload()
{
	if (Model.HasDirty() && FMessageDialog::Open(EAppMsgType::YesNo, LOCTEXT("ReloadAsk", "保存していない直しがあります。捨てて読み直しますか？")) != EAppReturnType::Yes)
	{
		return FReply::Handled();
	}
	const FName Keep = Model.GetDoc() ? Model.GetDoc()->Def.Id : NAME_None;
	Model.Load(UEvsMasterDataSubsystem::GetGameDataDirectory(), Status);
	Model.SelectDoc(FMath::Max(0, Model.FindDoc(Keep)));
	RefreshDocs();
	RefreshRows();
	return FReply::Handled();
}

FReply SEvsEventPanel::ClickInsert()
{
	const FEvsEvRow* Row = GetRow();
	FEvsEvPath Select;
	const bool bOk = Row && Model.Insert(*Row, InsertKind, Select, Status);
	AfterEdit(bOk, Select, Row ? Status : FString(TEXT("足す場所を選んでください")));
	return FReply::Handled();
}

FReply SEvsEventPanel::ClickAddCase()
{
	const FEvsEvRow* Row = GetRow();
	FEvsEvPath Select;
	const bool bOk = Row && Model.AddCase(*Row, Select, Status);
	AfterEdit(bOk, Select, Row ? Status : FString(TEXT("「場合を選ぶ」を選んでください")));
	return FReply::Handled();
}

FReply SEvsEventPanel::ClickRemove()
{
	const FEvsEvRow* Row = GetRow();
	FEvsEvPath Select;
	const bool bOk = Row && Model.Remove(*Row, Select, Status);
	AfterEdit(bOk, Select, Status);
	return FReply::Handled();
}

FReply SEvsEventPanel::ClickMove(int32 Delta)
{
	const FEvsEvRow* Row = GetRow();
	FEvsEvPath Select;
	const bool bOk = Row && Model.Move(*Row, Delta, Select, Status);
	AfterEdit(bOk, Select, Status);
	return FReply::Handled();
}

FReply SEvsEventPanel::ClickPushIn()
{
	const FEvsEvRow* Row = GetRow();
	FEvsEvPath Select;
	const bool bOk = Row && Model.PushIn(*Row, Select, Status);
	AfterEdit(bOk, Select, Row ? Status : FString(TEXT("塊に入れる命令を選んでください")));
	return FReply::Handled();
}

FReply SEvsEventPanel::ClickPullOut()
{
	const FEvsEvRow* Row = GetRow();
	FEvsEvPath Select;
	const bool bOk = Row && Model.PullOut(*Row, Select, Status);
	AfterEdit(bOk, Select, Row ? Status : FString(TEXT("塊から出す命令を選んでください")));
	return FReply::Handled();
}

bool SEvsEventPanel::MakeTrial(bool bFromHere, FEvsEventTrial& Out)
{
	const FEvsEvRow* Row = GetRow();
	if (bFromHere && (!Row || (Row->Kind != EEvsEvRow::Command && Row->Kind != EEvsEvRow::Start)))
	{
		Status = TEXT("流し始める命令を選んでください");
		return false;
	}
	const FEvsEvPath Path = Row ? Row->Path : FEvsEvPath();
	const EEvsEvRow Kind = Row ? Row->Kind : EEvsEvRow::Start;
	Model.RecheckAll();	// 確かめたあとに、シーケンサーで役や目印が変わっているかもしれない
	if (!Model.MakeTrial(bFromHere && Kind == EEvsEvRow::Command ? Path : FEvsEvPath(), Out, Status))
	{
		RefreshDocs();	// いま見つかった誤りを、一覧と行にも出す
		RefreshRows(&Path, Kind);
		return false;
	}
	return true;
}

FReply SEvsEventPanel::ClickOpenSequencer()
{
	const FEvsEvRow* Row = GetRow();
	FString Name;
	if (Model.GetCinematicToOpen(Row ? *Row : FEvsEvRow(), Name, Status))
	{
		EvsEventSequencer::Open(Name, Status);
	}
	return FReply::Handled();
}

FReply SEvsEventPanel::ClickPlaceMark()
{
	const FEvsEvRow* Row = GetRow();
	const FEvsEvPath Path = Row && Row->Kind == EEvsEvRow::Command ? Row->Path : FEvsEvPath();
	const FEvsEventCommand* Line = Model.FindCommand(Path);
	const FEvsEventCommand* Movie = Line && Line->Kind == EEvsEventCommand::Say ? Model.FindCinematicOf(Path) : nullptr;
	if (!Movie)
	{
		Status = TEXT("映像の中の台詞を選んでください");
		return FReply::Handled();
	}
	if (EvsEventSequencer::PlaceMarkNow(Movie->Name.ToString(), Line->Id, Status))
	{
		Model.RecheckAll();	// 「目印がありません」の誤りを消す
		RefreshDocs();
		RefreshRows(&Path, EEvsEvRow::Command);
	}
	return FReply::Handled();
}

FReply SEvsEventPanel::ClickPlay(bool bFromHere)
{
	FEvsEventTrial Trial;
	if (!MakeTrial(bFromHere, Trial))
	{
		return FReply::Handled();	// 誤りがあれば、聞く前に止める
	}
	if (Model.HasDirty())
	{
		// 無人の実行では「やめる」になる（保存も試しの場も始めない）。
		const EAppReturnType::Type Answer = FMessageDialog::Open(EAppMsgType::YesNoCancel, EAppReturnType::Cancel,
			LOCTEXT("PlayAsk", "保存していない直しがあります。\n\nはい：先に全部保存してから流す\nいいえ：保存せず、いまの画面の文で流す\nキャンセル：流さない"), LOCTEXT("PlayAskTitle", "EVS イベント"));
		if (Answer != EAppReturnType::Yes && Answer != EAppReturnType::No)
		{
			Status = TEXT("流すのをやめました");
			return FReply::Handled();
		}
		if (Answer == EAppReturnType::Yes)
		{
			ClickSave();
			if (Model.HasDirty())
			{
				return FReply::Handled();	// 書けなかったものがある（理由は状態の文に出ている）
			}
		}
	}
	const TWeakPtr<SEvsEventPanel> Weak = SharedThis(this);
	FString Message;
	EvsEventPie::Start(Trial, [Weak](const FString& Text)
	{
		if (const TSharedPtr<SEvsEventPanel> Panel = Weak.Pin())
		{
			Panel->Status = Text;
		}
	}, Message);
	Status = Message;
	return FReply::Handled();
}

void SEvsEventPanel::TakeDiskChanges()
{
	FEvsEventDiskChanges Changes = Model.FindDiskChanges();
	if (Changes.IsEmpty())
	{
		return;
	}
	if (Model.GetDoc() && Changes.Changed.Contains(Model.GetDoc()->File))
	{
		// 開いているイベントが変わった。打ちかけの文を「保存していない直し」に数えてから、もう一度比べる。
		CommitTyping();
		Changes = Model.FindDiskChanges();
	}
	bool bKeepMine = true;	// 聞けないとき・閉じたときは、保存していない直しを捨てない
	if (Changes.Conflicts.Num() > 0)
	{
		bKeepMine = FMessageDialog::Open(EAppMsgType::YesNo, EAppReturnType::Yes,
			FText::Format(LOCTEXT("DiskAsk", "保存していない直しがあるイベントが、ほかで書き換えられました。\n\n{0}\n\nはい：この画面の直しを残す（保存すると、ファイルを上書きする）\nいいえ：この画面の直しを捨て、ファイルの中身にする"),
				EvsEpText(FString::Join(Changes.Conflicts, TEXT("\n")))), LOCTEXT("DiskAskTitle", "EVS イベント")) != EAppReturnType::No;
	}
	const FEvsEvRow* Row = GetRow();
	const FEvsEvPath Path = Row ? Row->Path : FEvsEvPath();
	const EEvsEvRow Kind = Row ? Row->Kind : EEvsEvRow::Start;
	const FString OpenFile = Model.GetDoc() ? Model.GetDoc()->File : FString();
	const FString OpenText = Model.GetDoc() ? Model.GetDoc()->Text : FString();
	Model.ApplyDiskChanges(bKeepMine, Status);
	RefreshDocs();
	RefreshRowsIfChanged(OpenFile, OpenText, Path, Kind);
}

void SEvsEventPanel::CommitTyping()
{
	if (FSlateApplication::IsInitialized() && HasFocusedDescendants())
	{
		FSlateApplication::Get().ClearKeyboardFocus(EFocusCause::Cleared);
	}
}

void SEvsEventPanel::RefreshRowsIfChanged(const FString& OpenFile, const FString& OpenText, const FEvsEvPath& Path, EEvsEvRow Kind)
{
	// 開いているイベントが前と同じなら、詳しい欄を作り直さない（作り直すと、打ちかけの文が消える）。
	const FEvsEventDoc* Doc = Model.GetDoc();
	if (!Doc || Doc->File != OpenFile || !Doc->Text.Equals(OpenText, ESearchCase::CaseSensitive))
	{
		RefreshRows(&Path, Kind);
	}
}

int32 SEvsEventPanel::RenameCinematic(const FString& OldObjectPath, const FString& NewObjectPath, FString& OutMessage)
{
	if (Model.GetDoc() && Model.GetDoc()->Text.Contains(TEXT("playCinematic")))
	{
		CommitTyping();	// 開いているイベントも書き直されるかもしれない
	}
	const FString OpenFile = Model.GetDoc() ? Model.GetDoc()->File : FString();
	const FString OpenText = Model.GetDoc() ? Model.GetDoc()->Text : FString();
	const int32 Count = Model.RenameCinematic(OldObjectPath, NewObjectPath, OutMessage);
	if (Count > 0)
	{
		const FEvsEvRow* Row = GetRow();
		const FEvsEvPath Path = Row ? Row->Path : FEvsEvPath();
		const EEvsEvRow Kind = Row ? Row->Kind : EEvsEvRow::Start;
		Status = OutMessage;
		RefreshDocs();
		RefreshRowsIfChanged(OpenFile, OpenText, Path, Kind);
	}
	return Count;
}

FReply SEvsEventPanel::ClickCopy()
{
	const FEvsEvRow* Row = GetRow();
	if (Row)
	{
		Model.Copy(*Row, Status);
	}
	return FReply::Handled();
}

FReply SEvsEventPanel::ClickPaste()
{
	const FEvsEvRow* Row = GetRow();
	FEvsEvPath Select;
	const bool bOk = Row && Model.Paste(*Row, Select, Status);
	AfterEdit(bOk, Select, Status);
	return FReply::Handled();
}

FReply SEvsEventPanel::ClickNewEvent()
{
	if (Model.NewEvent(NewEventId, NewEventWho, Status))
	{
		RefreshDocs();
		RefreshRows();
	}
	return FReply::Handled();
}

#undef LOCTEXT_NAMESPACE
