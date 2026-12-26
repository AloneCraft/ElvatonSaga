#include "EvsHudWidget.h"
#include "EvsColumns.h"
#include "EvsGridSubsystem.h"
#include "EvsGridWidget.h"
#include "EvsMenuGrid.h"
#include "EvsTalkWindowWidget.h"
#include "EvsUiFont.h"
#include "EvsGameFramework.h"
#include "EvsGameSubsystems.h"
#include "EvsGameRules.h"
#include "EvsBattleSubsystem.h"
#include "EvsUnitSubsystem.h"
#include "EvsScreenFlowSubsystem.h"
#include "EvsPaperMapSubsystem.h"
#include "EvsPaperSheetWidget.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "EvsPaperCameraRig.h"
#include "EvsWorldTimeSubsystem.h"
#include "EvsWorldActors.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Styling/StyleDefaults.h"
#include "Widgets/Images/SImage.h"
#include "Algo/Reverse.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Engine/UserInterfaceSettings.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Layout/SDPIScaler.h"
#include "Widgets/Input/SButton.h"
#include "EngineUtils.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "EvsReviewChecks.h"

namespace
{
	struct FGuideDestination
	{
		const TCHAR* Name;
		FVector2D PositionCm;
		FLinearColor Color;
	};

	const FGuideDestination GuideDestinations[] = {
		{ TEXT("ミレト"), FVector2D(-256100.0, 207800.0), FLinearColor(1.f, .68f, .20f) },
		{ TEXT("ラゴンの坑道の入口"), FVector2D(-269200.0, 199200.0), FLinearColor(.30f, .84f, 1.f) },
		{ TEXT("確認"), FVector2D::ZeroVector, FLinearColor(.95f, .35f, .85f) }	// 3 本目は窓での確認の項目（UpdateGuideArrows で入れ替える）
	};

	UStaticMeshComponent* MakeGuidePart(AActor* Owner, UStaticMesh* Mesh, UMaterialInstanceDynamic* Material)
	{
		UStaticMeshComponent* Part = NewObject<UStaticMeshComponent>(Owner, NAME_None, RF_Transient);
		Part->ComponentTags.Add(TEXT("EvsGuideArrow"));
		Part->SetStaticMesh(Mesh);
		Part->SetMaterial(0, Material);
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetCanEverAffectNavigation(false);
		Part->SetCastShadow(false);
		Part->SetMobility(EComponentMobility::Movable);
		Owner->AddInstanceComponent(Part);
		Part->RegisterComponent();
		return Part;
	}

	FSlateFontInfo HudFont(int32 Size)
	{
		return EvsUi::Font(Size);
	}

	const TCHAR* OrderName(EEvsPartyOrder Order)
	{
		switch (Order)
		{
		case EEvsPartyOrder::Attack: return TEXT("攻撃");
		case EEvsPartyOrder::Hold: return TEXT("待機");
		case EEvsPartyOrder::Guard: return TEXT("守れ");
		case EEvsPartyOrder::Follow:
		default: return TEXT("追従");
		}
	}
}

void SEvsHudWidget::Construct(const FArguments& InArgs)
{
	OwnerHud = InArgs._OwnerHud;
	// 画面の隅の常設表示も、開閉する窓と同じ二重枠を使う。
	auto MakePanel = [](TSharedRef<SWidget> Content)
	{
		return SNew(SEvsRetroWindow)
			[
				Content
			];
	};

	// 封印の祈り（手引き 01 の手順 5）：祈っている間だけ、画面の上に題と進みの帯を出す。
	auto SealMode = [this]() -> const AEvsGameMode*
	{
		const AEvsHUD* Hud = OwnerHud.Get();
		UWorld* World = Hud ? Hud->GetWorld() : nullptr;
		return World ? World->GetAuthGameMode<AEvsGameMode>() : nullptr;
	};

	ChildSlot
	[
		// 文字の大きさ（設定。DEC-188）：画面の表示をまとめて大きくする。
		SNew(SDPIScaler).DPIScale(this, &SEvsHudWidget::GetTextScale)
		[
		SNew(SOverlay)
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(16.f)
		[
			SAssignNew(AlwaysOnBoxes[0], SBox).Visibility(this, &SEvsHudWidget::GetPlayingHudVisibility)
			[
			MakePanel(
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SEvsColumnText).Font(HudFont(16)).ColorAndOpacity(FLinearColor::White)
					.Text(this, &SEvsHudWidget::GetStatusText)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 8.f, 0.f, 0.f)
				[
					SNew(SEvsColumnText).Font(HudFont(14)).ColorAndOpacity(FLinearColor(1.f, 0.9f, 0.5f))
					.Text(this, &SEvsHudWidget::GetQuestText)
					.Visibility_Lambda([this]() { return GetHudShow().bQuests ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
				])
			]
		]
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(16.f)
		[
			// 物語の章といまの目的（右上に 1 行。DEC-318）。章が無い世界・遊びの画面でないときは出さない。
			SAssignNew(AlwaysOnBoxes[1], SBox).Visibility_Lambda([this]()
			{
				const EVisibility Playing = GetPlayingHudVisibility();
				return Playing == EVisibility::Collapsed || GetChapterText().IsEmpty() ? EVisibility::Collapsed : Playing;
			})
			[
				MakePanel(
					SNew(STextBlock).Font(HudFont(14)).ColorAndOpacity(FLinearColor(1.f, 0.9f, 0.5f))
					.Text(this, &SEvsHudWidget::GetChapterText))
			]
		]
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Top).Padding(16.f)
		[
			SNew(SBox).Visibility_Lambda([this, SealMode]()
			{
				const AEvsGameMode* GameMode = SealMode();
				return GameMode && GameMode->IsSealPraying() ? GetPlayingHudVisibility() : EVisibility::Collapsed;
			})
			[
				MakePanel(
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
					[
						SNew(STextBlock).Font(HudFont(16)).ColorAndOpacity(FLinearColor::White)
						.Text(FText::FromString(TEXT("ふういんの　いのり")))
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 6.f, 0.f, 0.f)
					[
						// 帯：暗い土台の上に、進みの分だけ色を塗る。攻撃を受けて進みが止まっている間は灰色。
						SNew(SBox).WidthOverride(320.f).HeightOverride(14.f)
						[
							SNew(SOverlay)
							+ SOverlay::Slot()
							[
								SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(FLinearColor(0.f, 0.f, 0.f, 0.6f))
							]
							+ SOverlay::Slot().HAlign(HAlign_Left)
							[
								SNew(SBox).WidthOverride_Lambda([SealMode]()
								{
									const AEvsGameMode* GameMode = SealMode();
									return GameMode ? 320.f * GameMode->GetSealProgress01() : 0.f;
								})
								[
									SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
									.BorderBackgroundColor_Lambda([SealMode]()
									{
										const AEvsGameMode* GameMode = SealMode();
										return GameMode && GameMode->IsSealPaused() ? FLinearColor(0.55f, 0.55f, 0.55f) : FLinearColor(1.f, 0.9f, 0.5f);
									})
								]
							]
						]
					])
			]
		]
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Bottom).Padding(16.f)
		[
			// 出すお知らせが無いときは、空の枠を残さない。
			SAssignNew(AlwaysOnBoxes[2], SBox).Visibility_Lambda([this]()
			{
				const EVisibility Playing = GetPlayingHudVisibility();
				return Playing == EVisibility::Collapsed || GetNoticeLines().Num() == 0 ? EVisibility::Collapsed : Playing;
			})
			[
			MakePanel(
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					MakeNoticeRows()
				]
				)
			]
		]
#if !UE_BUILD_SHIPPING
		// 開発用（DEC-348）：選んだ 1 人の体力・行動・選んだブロック。Evs.Debug.ShowSelected が 1 の間だけ右下に出す。
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Bottom).Padding(16.f)
		[
			SNew(SBox).Visibility_Lambda([this]() { return GetDebugSelectedText().IsEmpty() ? EVisibility::Collapsed : GetPlayingHudVisibility(); })
			[
				MakePanel(
					SNew(STextBlock).Font(HudFont(14)).ColorAndOpacity(FLinearColor::White)
					.Text(this, &SEvsHudWidget::GetDebugSelectedText))
			]
		]
#endif
		// 会話の窓（DEC-291）：形は SEvsTalkWindow（イベントの編集画面のプレビューと同じ部品）。
		// 1 枚 3 行で、字を 1 文字ずつ出し、出し終えると右下の ▼ が点滅する。送るか離れるまで消えない。
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(16.f, 16.f, 16.f, 110.f)
		[
			SNew(SEvsTalkWindow)
			.WindowVisibility(this, &SEvsHudWidget::GetDialogueVisibility)
			.Animate(true)
			.Speaker(this, &SEvsHudWidget::GetDialogueSpeakerText)
			.Text(this, &SEvsHudWidget::GetDialogueText)
			.ArrowVisibility(this, &SEvsHudWidget::GetDialogueArrowVisibility)
		]
		// 戦闘のコマンド（DEC-175・176）：左下に、原作の並びで出す。開いている間も時間は進む。
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Bottom).Padding(16.f, 16.f, 16.f, 160.f)
		[
			SNew(SEvsRetroWindow)
			.Padding(FMargin(16.f))
			.WindowVisibility(this, &SEvsHudWidget::GetBattleCommandVisibility)
			.Animate(true)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SAssignNew(BattleRows, SVerticalBox)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 6.f, 0.f, 0.f)
				[
					SNew(STextBlock).Font(HudFont(13)).ColorAndOpacity(FLinearColor(0.8f, 0.8f, 0.8f))
					.Text_Lambda([this]() { return GetChoiceFooter(EChoiceBox::Battle); })
				]
			]
		]
		// 店の一覧（DEC-181）：原作の店と同じく、所持金と、品・値段の並びを出す。開いている間はゲームが止まる。
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Center).Padding(16.f, 16.f, 80.f, 16.f)
		[
			SNew(SEvsRetroWindow)
			.Padding(FMargin(22.f))
			.WindowVisibility(this, &SEvsHudWidget::GetShopVisibility)
			.Animate(true)
			[
				SNew(SBox).MinDesiredWidth(420.f)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(SEvsColumnText).Font(HudFont(18)).ColorAndOpacity(FLinearColor::White)
						.Text_Lambda([this]() { return GetChoiceHeader(EChoiceBox::Main); })
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 6.f, 0.f, 0.f)
					[
						SAssignNew(MainRows, SVerticalBox)
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 8.f, 0.f, 0.f)
					[
						SNew(STextBlock).Font(HudFont(14)).ColorAndOpacity(FLinearColor(0.8f, 0.8f, 0.8f))
						.Text_Lambda([this]() { return GetChoiceFooter(EChoiceBox::Main); })
					]
				]
			]
		]
		// 題名画面：画面全体を暗くして、中央に題名と操作を出す。
		+ SOverlay::Slot().HAlign(HAlign_Fill).VAlign(VAlign_Fill)
		[
			SNew(SBorder)
			.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
			.BorderBackgroundColor(FLinearColor(0.02f, 0.03f, 0.06f, 0.92f))
			.Visibility(this, &SEvsHudWidget::GetTitleVisibility)
			.HAlign(HAlign_Center).VAlign(VAlign_Center)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
				[
					SNew(STextBlock).Font(HudFont(48)).ColorAndOpacity(FLinearColor(1.f, 0.85f, 0.4f))
					.Text(FText::FromString(TEXT("ELVATON SAGA")))
				]
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 8.f, 0.f, 32.f)
				[
					SNew(STextBlock).Font(HudFont(20)).ColorAndOpacity(FLinearColor(0.85f, 0.85f, 0.9f))
					.Text(FText::FromString(TEXT("エルヴァトンサーガ")))
				]
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
				[
					SNew(STextBlock).Font(HudFont(20)).ColorAndOpacity(FLinearColor(1.f, 0.5f, 0.4f))
					.Text_Lambda([this]() { return GetChoiceHeader(EChoiceBox::Title); })
				]
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
				[
					SAssignNew(TitleRows, SVerticalBox)
				]
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 12.f, 0.f, 0.f)
				[
					SNew(STextBlock).Font(HudFont(14)).ColorAndOpacity(FLinearColor(0.8f, 0.8f, 0.85f))
					.Text_Lambda([this]() { return GetChoiceFooter(EChoiceBox::Title); })
				]
			]
		]
		// 題名画面の右下に、版を小さく出す（利用者の決定 2026-12-06。版は設定ファイルの ProjectVersion）。
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Bottom).Padding(0.f, 0.f, 24.f, 16.f)
		[
			SNew(STextBlock).Font(HudFont(14)).ColorAndOpacity(FLinearColor(0.7f, 0.7f, 0.75f))
			.Visibility(this, &SEvsHudWidget::GetTitleVisibility)
			.Text(FText::FromString(EvsScreenFlow::VersionText(EvsScreenFlow::ProjectVersion())))
		]
		// メニュー：中央に、項目の並びと、選んだ項目の中身を出す。
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
		[
			SNew(SEvsRetroWindow)
			.Padding(FMargin(24.f))
			.WindowVisibility(this, &SEvsHudWidget::GetMenuVisibility)
			.Animate(true)
			[
				SNew(SBox).MinDesiredWidth(720.f).MinDesiredHeight(420.f)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()
					[
						MakeTabs()
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 14.f, 0.f, 0.f)
					[
						SNew(SEvsColumnText).Font(HudFont(15)).ColorAndOpacity(FLinearColor::White)
						.Visibility(this, &SEvsHudWidget::GetMenuBodyTextVisibility)
						.Text(this, &SEvsHudWidget::GetMenuBodyText)
					]
					// 「会話」の項目：読み返し（DEC-291）。新しい台詞を上に出し、マウスのホイールで古い方へ巻ける。
					+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 14.f, 0.f, 0.f)
					[
						SNew(SBox).MaxDesiredHeight(380.f).WidthOverride(720.f)
						.Visibility_Lambda([this]()
						{
							const UEvsScreenFlowSubsystem* F = GetFlow();
							return F && F->GetState().Screen == EEvsScreen::Menu && F->GetState().Tab == EEvsMenuTab::TalkLog ? EVisibility::Visible : EVisibility::Collapsed;
						})
						[
							SNew(SScrollBox)
							+ SScrollBox::Slot()
							[
								SNew(STextBlock).Font(HudFont(15)).ColorAndOpacity(FLinearColor::White).AutoWrapText(true)
								.Text(this, &SEvsHudWidget::GetTalkLogText)
							]
						]
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 14.f, 0.f, 0.f)
					[
						SAssignNew(BehaviorBox, SVerticalBox)
						.Visibility(this, &SEvsHudWidget::GetBehaviorBoxVisibility)
					]
					// 仲間・持ち物・装備の一覧（DEC-191）：見出し・選べる行・案内・操作のボタン。
					+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 14.f, 0.f, 0.f)
					[
						SNew(SVerticalBox)
						.Visibility_Lambda([this]()
						{
							const UEvsScreenFlowSubsystem* F = GetFlow();
							const bool bList = F && F->GetState().Screen == EEvsScreen::Menu
								&& (F->GetState().Tab == EEvsMenuTab::Party || F->GetState().Tab == EEvsMenuTab::Items || F->GetState().Tab == EEvsMenuTab::Equipment || F->GetState().Tab == EEvsMenuTab::Map);
							return bList ? EVisibility::Visible : EVisibility::Collapsed;
						})
						+ SVerticalBox::Slot().AutoHeight()
						[
							SNew(SEvsColumnText).Font(HudFont(15)).ColorAndOpacity(FLinearColor::White)
							.Text_Lambda([this]() { return GetChoiceHeader(EChoiceBox::MenuList); })
						]
						+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 6.f, 0.f, 0.f)
						[
							// 仲間・装備・持ち物の表（DEC-428）。巻物の人選びの間は出さず、下の一覧を使う。
							SAssignNew(Grid, SEvsGrid)
							.Visibility_Lambda([this]() { return EvsMenuGrid::ScreenOf(GetGameInstanceOfHud()).IsNone() ? EVisibility::Collapsed : EVisibility::Visible; })
							.GameInstance(GetGameInstanceOfHud())
							// 仲間は、表の下に詳しい欄（4 行）が入る分だけ低くする。
							.MaxHeight_Lambda([this]() { return 1080.f / GetTextScale() - (EvsMenuGrid::ScreenOf(GetGameInstanceOfHud()) == EvsMenuGrid::Party ? 450.f : 410.f); })
							.OnRowHover_Lambda([this](int32 Id) { if (AEvsPlayerController* PC = GetEvsController()) { PC->HoverMenuRow(Id); } })
							.OnRowClick_Lambda([this](int32 Id) { if (AEvsPlayerController* PC = GetEvsController()) { PC->ClickMenuRow(Id); } })
						]
						+ SVerticalBox::Slot().AutoHeight()
						[
							// 字が大きくても、下のボタンと案内が画面に収まるように、行は巻ける。
							SNew(SBox).MaxDesiredHeight_Lambda([this]() { return FOptionalSize(1080.f / GetTextScale() - 410.f); })
							[
								SAssignNew(MenuListScroll, SScrollBox)
								+ SScrollBox::Slot()
								[
									SAssignNew(MenuListRows, SVerticalBox)
								]
							]
						]
						+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 6.f, 0.f, 0.f)
						[
							SNew(STextBlock).Font(HudFont(13)).ColorAndOpacity(FLinearColor(0.8f, 0.8f, 0.8f))
							.Text_Lambda([this]() { return GetChoiceFooter(EChoiceBox::MenuList); })
						]
						+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 8.f, 0.f, 0.f)
						[
							SAssignNew(MenuActions, SWrapBox).PreferredSize_Lambda([this]() { return 1920.f / GetTextScale() - 220.f; })
						]
					]
					// 設定の行（DEC-188・DEC-191）：クリックで選べる行にする。
					+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 14.f, 0.f, 0.f)
					[
						SNew(SVerticalBox)
						.Visibility_Lambda([this]()
						{
							const UEvsScreenFlowSubsystem* F = GetFlow();
							return F && F->GetState().Screen == EEvsScreen::Menu && F->GetState().Tab == EEvsMenuTab::Settings ? EVisibility::Visible : EVisibility::Collapsed;
						})
						+ SVerticalBox::Slot().AutoHeight()
						[
							// 字が大きくても画面に収まるように、行は巻けるようにする（画面の高さは 1080 単位を文字の倍率で割った分）。
							SNew(SBox).MaxDesiredHeight_Lambda([this]() { return FOptionalSize(1080.f / GetTextScale() - 360.f); })
							[
								SAssignNew(SettingsScroll, SScrollBox)
								+ SScrollBox::Slot()
								[
									SAssignNew(SettingsRows, SVerticalBox)
								]
							]
						]
						+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 8.f, 0.f, 0.f)
						[
							SNew(STextBlock).Font(HudFont(13)).ColorAndOpacity(FLinearColor(0.8f, 0.8f, 0.8f))
							.Text_Lambda([this]() { return GetChoiceFooter(EChoiceBox::Settings); })
							.WrapTextAt_Lambda([this]() { return 1920.f / GetTextScale() - 220.f; })
						]
					]
				]
			]
		]
		// 紙の地図（DEC-195・246）：メニューの板を消し、画面の手前に紙を持ち上げて傾けて見せる。
		// 焼いた版を開けたときだけ（開けないときは、メニューの板が説明を出す）。主人公の位置・目的地は重ねない（DEC-205）。
		+ SOverlay::Slot().HAlign(HAlign_Fill).VAlign(VAlign_Fill)
		[
			SNew(SEvsPaperSheet)
			.Visibility_Lambda([this]() { if (!EvsPaperUnfold::IsVisible(PaperCamera.GetScene().Unfold)) { return EVisibility::Collapsed; }
				// 開いている間は右クリックを受けて「戻る」へ渡す（絵の部品は何も処理せず、HUD へ流す）。閉じている間はゲームの入力を邪魔しない。
				return PaperCamera.GetScene().Unfold.Phase == EEvsPaperUnfoldPhase::Closing ? EVisibility::HitTestInvisible : EVisibility::Visible; })
			.Brush_Lambda([this]() { return GetPaperMapBrush(); })
			.Pose_Lambda([this]() { return EvsPaperUnfold::MakePose(PaperCamera.GetScene().Unfold, PaperCamera.GetSettings().Unfold); })
			.Settings(PaperCamera.GetSettings().Unfold)
			.Map_Lambda([this]() { return GetPaperMap(); })
			.Font(HudFont(16))
		]
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(0.f, 0.f, 0.f, 60.f)
		[
			SNew(SBox).WidthOverride(720.f)
			.Visibility_Lambda([this]() { const UEvsPaperMapSubsystem* Map = GetPaperMap(); return Map && Map->GetEditingMark() != INDEX_NONE ? EVisibility::Visible : EVisibility::Collapsed; })
			[
				SAssignNew(PaperNote, SEditableTextBox).Font(HudFont(18)).MaximumLength(EvsPaperMarks::MaxNote)
				.ForegroundColor(FLinearColor::FromSRGBColor(FColor(74, 40, 20))).FocusedForegroundColor(FLinearColor::FromSRGBColor(FColor(74, 40, 20)))
				.BackgroundColor(FLinearColor::FromSRGBColor(FColor(240, 228, 200)))
				.AllowContextMenu(false)
				.OnTextChanged_Lambda([this](const FText& Text) { if (UEvsPaperMapSubsystem* Map = GetPaperMap(); Map && Map->GetEditingMark() != INDEX_NONE) { Map->SetPendingNote(Text.ToString()); } })
				.OnTextCommitted_Lambda([this](const FText&, ETextCommit::Type Type) { if (UEvsPaperMapSubsystem* Map = GetPaperMap(); Map && Type == ETextCommit::OnEnter) { Map->EndNote(true); } })
				.OnKeyDownHandler_Lambda([this](const FGeometry&, const FKeyEvent& Event)
				{
					UEvsPaperMapSubsystem* Map = GetPaperMap();
					const FKey Key = Event.GetKey();
					if (Map && (Key == EKeys::Escape || Key == EKeys::Gamepad_FaceButton_Right || Key == EKeys::Gamepad_FaceButton_Bottom))
					{
						Map->EndNote(Key == EKeys::Gamepad_FaceButton_Bottom);
						return FReply::Handled();
					}
					return FReply::Unhandled();
				})
			]
		]
		// 暗転（EvsFade）：いちばん手前の黒い板。出ている間はクリックも受け止める。
		+ SOverlay::Slot().HAlign(HAlign_Fill).VAlign(VAlign_Fill)
		[
			SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
			.HAlign(HAlign_Right).VAlign(VAlign_Bottom).Padding(FMargin(0.f, 0.f, 24.f, 16.f))
			.BorderBackgroundColor_Lambda([this]() { const UEvsScreenFlowSubsystem* F = GetFlow(); return FLinearColor(0.f, 0.f, 0.f, F ? F->GetFadeAlpha() : 0.f); })
			.Visibility_Lambda([this]() { const UEvsScreenFlowSubsystem* F = GetFlow(); return F && F->IsFading() ? EVisibility::Visible : EVisibility::Collapsed; })
			[
				SNew(STextBlock).Font(HudFont(16)).ColorAndOpacity(FLinearColor::White).Text(FText::FromString(TEXT("読み込み中…")))
				.Visibility_Lambda([this]() { const UEvsScreenFlowSubsystem* F = GetFlow(); return F && F->IsLoadingTextShown() ? EVisibility::HitTestInvisible : EVisibility::Hidden; })
			]
		]
		]
	];
}

int32 SEvsHudWidget::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	if (IsInCinematic())
	{
		return SCompoundWidget::OnPaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);	// 名前や印は描かない
	}
	// 名前は、ほかの表示（パネル・題名・メニュー）より下の層に描く。
	const AEvsHUD* Hud = OwnerHud.Get();
	UWorld* World = Hud ? Hud->GetWorld() : nullptr;
	APlayerController* Controller = Hud ? Hud->GetOwningPlayerController() : nullptr;
	const UEvsScreenFlowSubsystem* Flow = GetFlow();
	const bool bPlaying = !Flow || Flow->GetState().Screen == EEvsScreen::Playing;
	if (World && Controller && bPlaying)
	{
		const APawn* Pawn = Controller->GetPawn();
		const FVector Center = Pawn ? Pawn->GetActorLocation() : FVector::ZeroVector;
		const FSlateFontInfo Font = HudFont(14);
		const FSlateFontInfo TargetFont = HudFont(17);
		const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
		const float Scale = AllottedGeometry.Scale > 0.f ? AllottedGeometry.Scale : 1.f;
		// E で調べる相手（仕様書 11.05、利用者の決定 2026-12-06）：その名前だけ大きく明るくして縁取り、上で「▼」を揺らす。ほかの名前は薄く出す。押すキーは書かない（DEC-458）。
		const AEvsPlayerCharacter* Player = Cast<AEvsPlayerCharacter>(Pawn);
		const AActor* Target = Player ? Player->FindInteractTarget() : nullptr;
		const double Now = World->GetRealTimeSeconds();
		const float Bob = static_cast<float>(FMath::Sin(Now * 5.0)) * 4.f;
		// 縁取りの明滅の振れ幅は、設定の「点滅・光の明滅」で弱める・止める（止めると 0.75 のまま動かない）。
		const UEvsSettingsSubsystem* FlashSettings = World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<UEvsSettingsSubsystem>() : nullptr;
		const float Pulse = EvsHud::PulseAlpha(Now, FlashSettings ? EvsSettings::FlashScale(FlashSettings->Get()) : 1.f);
		struct FInteractionLabel
		{
			FString Text;
			FVector2D Local;
			FVector2D Size;
			double DistanceSquared;
			bool bTarget;
		};

		TArray<FInteractionLabel> Labels;
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			const IEvsInteractable* Interactable = Cast<IEvsInteractable>(*It);
			const double DistanceSquared = FVector::DistSquared(It->GetActorLocation(), Center);
			if (!Interactable || (Pawn && DistanceSquared > FMath::Square(LabelRangeCm)))
			{
				continue;
			}
			if (Interactable->GetLabel().IsEmpty())
			{
				continue;	// 名前の無い相手（隠し扉を調べる点）には、札も矢印も出さない
			}
			const bool bTarget = *It == Target;
			FString Label = Interactable->GetLabel();
			FVector Origin;
			FVector Extent;
			It->GetActorBounds(true, Origin, Extent);
			FVector2D ScreenPos;
			if (Label.IsEmpty() || !Controller->ProjectWorldLocationToScreen(Origin + FVector(0.0, 0.0, Extent.Z + 40.0), ScreenPos, true))
			{
				continue;
			}
			const FVector2D Size = Measure->Measure(Label, bTarget ? TargetFont : Font);
			const FVector2D Local = ScreenPos / Scale - FVector2D(Size.X * 0.5f, Size.Y) - FVector2D(0.f, bTarget ? 6.f : 0.f);
			Labels.Add({ MoveTemp(Label), Local, Size, DistanceSquared, bTarget });
		}

		// 操作対象の札と矢印の場所を先に確保し、残りは主人公に近い順に重ならない札だけ描く。
		Labels.StableSort([](const FInteractionLabel& A, const FInteractionLabel& B)
		{
			if (A.bTarget != B.bTarget)
			{
				return A.bTarget;
			}
			return A.DistanceSquared < B.DistanceSquared;
		});
		TArray<FSlateRect> Occupied;
		const FVector2D Padding(6.f, 3.f);
		const FVector2D Border(2.f, 2.f);
		const FString Arrow = TEXT("▼");
		const FVector2D ArrowSize = Target ? FVector2D(Measure->Measure(Arrow, TargetFont)) : FVector2D::ZeroVector;
		for (const FInteractionLabel& Entry : Labels)
		{
			const bool bTarget = Entry.bTarget;
			const FString& Label = Entry.Text;
			const FVector2D& Local = Entry.Local;
			const FVector2D& Size = Entry.Size;
			const FSlateFontInfo& LabelFont = bTarget ? TargetFont : Font;
			const FVector2D Margin = bTarget ? Padding + Border : Padding;
			const FVector2D ArrowOffset((Size.X - ArrowSize.X) * 0.5f, -ArrowSize.Y - 8.f);
			FVector2D Min = Local - Margin;
			FVector2D Max = Local + Size + Margin;
			if (bTarget)
			{
				// 矢印の揺れる範囲を含め、揺れに合わせて周囲の札が現れたり消えたりするのを防ぐ。
				Min.X = FMath::Min(Min.X, Local.X + ArrowOffset.X);
				Min.Y = FMath::Min(Min.Y, Local.Y + ArrowOffset.Y - 4.f);
				Max.X = FMath::Max(Max.X, Local.X + ArrowOffset.X + ArrowSize.X);
			}
			const FSlateRect Bounds(Min.X, Min.Y, Max.X, Max.Y);
			if (Occupied.ContainsByPredicate([&Bounds](const FSlateRect& Other)
			{
				return FSlateRect::DoRectanglesIntersect(Bounds, Other);
			}))
			{
				continue;
			}
			Occupied.Add(Bounds);
			if (bTarget)
			{
				// 金色の縁取り（明滅）と、上で揺れる「▼」。
				FSlateDrawElement::MakeBox(OutDrawElements, LayerId,
					AllottedGeometry.ToPaintGeometry(Size + (Padding + Border) * 2.f, FSlateLayoutTransform(Local - Padding - Border)),
					FCoreStyle::Get().GetBrush("WhiteBrush"), ESlateDrawEffect::None, FLinearColor(1.f, 0.82f, 0.3f, Pulse));
				FSlateDrawElement::MakeText(OutDrawElements, LayerId + 1,
					AllottedGeometry.ToPaintGeometry(ArrowSize, FSlateLayoutTransform(Local + ArrowOffset + FVector2D(0.f, Bob))),
					Arrow, TargetFont, ESlateDrawEffect::None, FLinearColor(1.f, 0.85f, 0.35f, 1.f));
			}
			FSlateDrawElement::MakeBox(OutDrawElements, LayerId + (bTarget ? 1 : 0),
				AllottedGeometry.ToPaintGeometry(Size + Padding * 2.f, FSlateLayoutTransform(Local - Padding)),
				FCoreStyle::Get().GetBrush("WhiteBrush"), ESlateDrawEffect::None, FLinearColor(0.f, 0.f, 0.f, bTarget ? 0.8f : 0.35f));
			FSlateDrawElement::MakeText(OutDrawElements, LayerId + 2,
				AllottedGeometry.ToPaintGeometry(Size, FSlateLayoutTransform(Local)), Label, LabelFont, ESlateDrawEffect::None,
				bTarget ? FLinearColor(1.f, 0.95f, 0.7f, 1.f) : FLinearColor(1.f, 1.f, 1.f, 0.55f));
		}
	}
	// 号令の輪と、行き先・攻める敵の印（DEC-293）。ほかの表示より上に描く。
	const int32 Top = SCompoundWidget::OnPaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId + 3, InWidgetStyle, bParentEnabled);
	const AEvsPlayerController* EvsPc = Cast<AEvsPlayerController>(Controller);
	// 窓での確認の画面（UE5 の設定か -EvsReview のときだけ。上のボタンか、ゲームパッドの戻るボタンで開閉）。文字は行ごとに描く。
	if (EvsPc && bPlaying && EvsPc->GetReview().bOpen)
	{
		const FEvsReviewState& Review = EvsPc->GetReview();
		const FEvsReviewItem& Item = Review.Current();
		const EEvsReviewAnswer Given = Review.Answers.Contains(FString(Item.Id)) ? Review.Answers[FString(Item.Id)] : EEvsReviewAnswer::None;
		TArray<FString> Lines;
		Lines.Add(FString::Printf(TEXT("窓での確認 %s（%d / %d）  %s"), Item.Id, Review.Index + 1, EvsReviewChecks::Items().Num(), Item.Title));
		FString Rest = Item.Question;
		while (!Rest.IsEmpty())
		{
			Lines.Add(Rest.Left(30));
			Rest = Rest.Mid(30);
		}
		const TCHAR* GivenText = Given == EEvsReviewAnswer::Ok ? TEXT("○ これでよい") : Given == EEvsReviewAnswer::Ng ? TEXT("× 直してほしい") : Given == EEvsReviewAnswer::Unsure ? TEXT("わからない") : TEXT("まだ答えていません");
		Lines.Add(FString::Printf(TEXT("いまの答え：%s"), GivenText));
		Lines.Add(Item.bHasPosition ? TEXT("矢印：場所を指しています（ガイドの矢印）") : TEXT("矢印：この項目は場所の印がありません（地図で探す）"));
		Lines.Add(TEXT("下のボタンをクリック。ゲームパッドは 十字の左右で前後・A ○・X ×・Y わからない・B 閉じる"));
		const float LineH = 22.f;
		const float Width = 760.f;
		const FVector2D Origin(24.f, 24.f);
		const FVector2D Size(Width, LineH * Lines.Num() + 16.f);
		FSlateDrawElement::MakeBox(OutDrawElements, Top + 1,
			AllottedGeometry.ToPaintGeometry(Size, FSlateLayoutTransform(Origin)),
			FCoreStyle::Get().GetBrush("WhiteBrush"), ESlateDrawEffect::None, FLinearColor(0.05f, 0.05f, 0.08f, 0.88f));
		for (int32 Row = 0; Row < Lines.Num(); ++Row)
		{
			FSlateDrawElement::MakeText(OutDrawElements, Top + 2,
				AllottedGeometry.ToPaintGeometry(FVector2D(Width - 16.f, LineH), FSlateLayoutTransform(Origin + FVector2D(8.f, 8.f + Row * LineH))),
				Lines[Row], HudFont(16), ESlateDrawEffect::None, FLinearColor::White);
		}
	}
	// テスト用のミニマップ（UE5 の設定が入っているときだけ。M で開閉、点のクリックか F5・F6 で行き先、F7 で風の笛の演出で飛ぶ）。
	if (EvsPc && bPlaying && EvsPc->GetDevMap().bOpen && World)
	{
		const AEvsGameMode* MapMode = World->GetAuthGameMode<AEvsGameMode>();
		const TArray<EvsTravel::FTownSite>* Towns = MapMode ? &MapMode->GetTravelTowns() : nullptr;
		if (!Towns || Towns->Num() == 0)
		{
			// 町が 1 つも無いレベル（Entry など）では地図を描けない。理由を見せる。
			const FVector2D Origin = EvsDevMapLayout::PanelOrigin(AllottedGeometry.GetLocalSize().X);
			const FVector2D PanelSize(EvsDevMapLayout::PanelW, 3.f * EvsDevMapLayout::LineH + 16.f);
			FSlateDrawElement::MakeBox(OutDrawElements, Top + 1,
				AllottedGeometry.ToPaintGeometry(PanelSize, FSlateLayoutTransform(Origin)),
				FCoreStyle::Get().GetBrush("WhiteBrush"), ESlateDrawEffect::None, FLinearColor(0.05f, 0.05f, 0.08f, 0.88f));
			const TArray<FString> NoTownLines = {
				TEXT("テスト用ミニマップ"),
				TEXT("このレベルには町のデータがありません。"),
				TEXT("コンテンツ → Evs → Maps の L_EvsWorld_W1 を開いて再生してください。"),
			};
			for (int32 Row = 0; Row < NoTownLines.Num(); ++Row)
			{
				FSlateDrawElement::MakeText(OutDrawElements, Top + 2,
					AllottedGeometry.ToPaintGeometry(FVector2D(EvsDevMapLayout::PanelW - 16.f, EvsDevMapLayout::LineH), FSlateLayoutTransform(Origin + FVector2D(8.f, 8.f + Row * EvsDevMapLayout::LineH))),
					NoTownLines[Row], HudFont(16), ESlateDrawEffect::None, FLinearColor::White);
			}
		}
		else
		{
			namespace L = EvsDevMapLayout;
			const FEvsDevMapState& Map = EvsPc->GetDevMap();
			const L::FBounds Bounds = L::BoundsOf(*Towns);
			const float ViewW = AllottedGeometry.GetLocalSize().X;
			const FVector2D Origin = L::PanelOrigin(ViewW);
			const FVector2D MapOrigin = L::MapOrigin(ViewW);
			const FVector2D PanelSize(L::PanelW, 2.f * L::LineH + L::MapH + 2.f * L::LineH + 40.f + L::ProfileH + 2.f * L::LineH + 16.f);
			FSlateDrawElement::MakeBox(OutDrawElements, Top + 1,
				AllottedGeometry.ToPaintGeometry(PanelSize, FSlateLayoutTransform(Origin)),
				FCoreStyle::Get().GetBrush("WhiteBrush"), ESlateDrawEffect::None, FLinearColor(0.05f, 0.05f, 0.08f, 0.88f));
			FSlateDrawElement::MakeBox(OutDrawElements, Top + 1,
				AllottedGeometry.ToPaintGeometry(FVector2D(L::MapW + 2.f, L::MapH + 2.f), FSlateLayoutTransform(MapOrigin - FVector2D(1.f, 1.f))),
				FCoreStyle::Get().GetBrush("WhiteBrush"), ESlateDrawEffect::None, FLinearColor(0.2f, 0.22f, 0.26f, 1.f));
			for (int32 Index = 0; Index < Towns->Num(); ++Index)
			{
				const bool bSelected = Index == Map.Index;
				const float Size = bSelected ? 12.f : 6.f;
				const FVector2D P = L::ToMap((*Towns)[Index].Center, Bounds, MapOrigin);
				FSlateDrawElement::MakeBox(OutDrawElements, Top + 2,
					AllottedGeometry.ToPaintGeometry(FVector2D(Size, Size), FSlateLayoutTransform(P - FVector2D(Size * 0.5f))),
					FCoreStyle::Get().GetBrush("WhiteBrush"), ESlateDrawEffect::None, bSelected ? FLinearColor(1.f, 0.85f, 0.2f) : FLinearColor(0.85f, 0.85f, 0.85f));
			}
			if (const UEvsUnitSubsystem* Units = World->GetSubsystem<UEvsUnitSubsystem>())
			{
				const FVector Leader = Units->GetLeaderLocation();
				const FVector2D P = L::ToMap(FVector2D(Leader.X * 0.01, Leader.Y * 0.01), Bounds, MapOrigin);
				FSlateDrawElement::MakeBox(OutDrawElements, Top + 3,
					AllottedGeometry.ToPaintGeometry(FVector2D(8.f, 8.f), FSlateLayoutTransform(P - FVector2D(4.f))),
					FCoreStyle::Get().GetBrush("WhiteBrush"), ESlateDrawEffect::None, FLinearColor(0.3f, 0.9f, 1.f));
			}
			const FString Selected = Towns->IsValidIndex(Map.Index) ? (*Towns)[Map.Index].Name : FString();
			const TArray<FString> TopLines = {
				TEXT("テスト用ミニマップ（M 閉じる）"),
				FString::Printf(TEXT("行き先：%s（%d / %d）"), *Selected, Map.Index + 1, Towns->Num()),
			};
			const TArray<FString> BottomLines = {
				TEXT("点か下のボタンをクリックで選ぶ（同じ点をもう一度で飛ぶ）"),
				TEXT("ゲームパッド：十字左右で選ぶ・A で飛ぶ・B で閉じる　黄色：行き先　水色：いまの位置"),
			};
			auto DrawLine = [&](const FString& Text, const FVector2D& At)
			{
				FSlateDrawElement::MakeText(OutDrawElements, Top + 4,
					AllottedGeometry.ToPaintGeometry(FVector2D(L::PanelW - 16.f, L::LineH), FSlateLayoutTransform(At)),
					Text, HudFont(16), ESlateDrawEffect::None, FLinearColor::White);
			};
			for (int32 Row = 0; Row < TopLines.Num(); ++Row)
			{
				DrawLine(TopLines[Row], Origin + FVector2D(8.f, 8.f + Row * L::LineH));
			}
			for (int32 Row = 0; Row < BottomLines.Num(); ++Row)
			{
				DrawLine(BottomLines[Row], Origin + FVector2D(8.f, L::MapH + 2.f * L::LineH + 20.f + Row * L::LineH));
			}
			// 飛ぶ道のりを横から見た図：頂点の高さを、飛ぶ前に見る。
			const FEvsDevMapPreview& Preview = EvsPc->GetDevMapPreview();
			if (Preview.Index >= 0 && Preview.GroundZ.Num() > 1)
			{
				const EvsTravel::FFlightPlan& Plan = Preview.Plan;
				const FVector2D ProfileOrigin = Origin + FVector2D(14.f, L::MapH + 4.f * L::LineH + 28.f);
				double ZMin = FMath::Min(Plan.StartCm.Z, Plan.EndCm.Z);
				for (const double GroundCm : Preview.GroundZ)
				{
					ZMin = FMath::Min(ZMin, GroundCm);
				}
				ZMin -= 500.0;
				const double ZMax = Plan.CruiseZCm + 2000.0;
				auto ToProfile = [&](double Alpha01, double ZCm) -> FVector2D
				{
					return ProfileOrigin + FVector2D(Alpha01 * L::MapW, (1.0 - (ZCm - ZMin) / FMath::Max(ZMax - ZMin, 1.0)) * L::ProfileH);
				};
				auto Dot = [&](const FVector2D& Center, float Size, const FLinearColor& Color, int32 Layer)
				{
					FSlateDrawElement::MakeBox(OutDrawElements, Top + Layer,
						AllottedGeometry.ToPaintGeometry(FVector2D(Size, Size), FSlateLayoutTransform(Center - FVector2D(Size * 0.5f))),
						FCoreStyle::Get().GetBrush("WhiteBrush"), ESlateDrawEffect::None, Color);
				};
				FSlateDrawElement::MakeBox(OutDrawElements, Top + 2,
					AllottedGeometry.ToPaintGeometry(FVector2D(L::MapW, L::ProfileH), FSlateLayoutTransform(ProfileOrigin)),
					FCoreStyle::Get().GetBrush("WhiteBrush"), ESlateDrawEffect::None, FLinearColor(0.12f, 0.14f, 0.2f, 1.f));
				const int32 GroundCount = Preview.GroundZ.Num();
				for (int32 Index = 0; Index < GroundCount; ++Index)
				{
					const FVector2D Top2 = ToProfile(static_cast<double>(Index) / (GroundCount - 1), Preview.GroundZ[Index]);
					const float BarW = L::MapW / (GroundCount - 1) + 1.f;
					FSlateDrawElement::MakeBox(OutDrawElements, Top + 3,
						AllottedGeometry.ToPaintGeometry(FVector2D(BarW, ProfileOrigin.Y + L::ProfileH - Top2.Y), FSlateLayoutTransform(FVector2D(Top2.X - BarW * 0.5f, Top2.Y))),
						FCoreStyle::Get().GetBrush("WhiteBrush"), ESlateDrawEffect::None, FLinearColor(0.45f, 0.32f, 0.18f, 1.f));
				}
				const FVector2D HStart(Plan.StartCm.X, Plan.StartCm.Y);
				const double Horizontal = FVector2D::Distance(HStart, FVector2D(Plan.EndCm.X, Plan.EndCm.Y));
				for (int32 Step = 0; Step <= 100; ++Step)
				{
					const FVector P = EvsTravel::FlightPosition(Plan, Plan.TotalSec() * Step / 100.0);
					const double Alpha01 = Horizontal > 1.0 ? FVector2D::Distance(HStart, FVector2D(P.X, P.Y)) / Horizontal : 0.5;
					Dot(ToProfile(Alpha01, P.Z), 3.f, FLinearColor(1.f, 0.85f, 0.2f), 4);
				}
				const FVector Apex = EvsTravel::FlightPosition(Plan, Plan.TotalSec() * 0.5);
				const double ApexAlpha = Horizontal > 1.0 ? FVector2D::Distance(HStart, FVector2D(Apex.X, Apex.Y)) / Horizontal : 0.5;
				Dot(ToProfile(ApexAlpha, Apex.Z), 9.f, FLinearColor(1.f, 0.25f, 0.25f), 5);
				const float TextY = L::MapH + 4.f * L::LineH + 28.f + L::ProfileH + 4.f;
				DrawLine(FString::Printf(TEXT("頂点の高さ：出発地点から %.0f m 上（目的地の地面から %.0f m 上）"), (Plan.CruiseZCm - Plan.StartCm.Z) / 100.0, (Plan.CruiseZCm - Plan.EndCm.Z) / 100.0), Origin + FVector2D(8.f, TextY));
				DrawLine(FString::Printf(TEXT("距離 %.1f km　飛ぶ時間 %.0f 秒　赤い点：頂点　黄色：飛ぶ道　茶色：地面"), Horizontal / 100000.0, Plan.CruiseSec), Origin + FVector2D(8.f, TextY + L::LineH));
			}
		}
	}
	// テスト用メニューのボタン（クリックで押す。ゲームパッドは「戻る」ボタンで開く）。
	if (EvsPc && EvsReviewChecks::IsEnabled())
	{
		for (const FEvsDevUiButton& Button : EvsDevUiLayout::Buttons(EvsPc->GetReview().bOpen, EvsPc->GetDevMap().bOpen, AllottedGeometry.GetLocalSize()))
		{
			if (!bPlaying)
			{
				break;	// 遊んでいる画面のときだけボタンを出す（飛んでいる間・題名などでは出さない）
			}
			FSlateDrawElement::MakeBox(OutDrawElements, Top + 5,
				AllottedGeometry.ToPaintGeometry(Button.Size, FSlateLayoutTransform(Button.Origin)),
				FCoreStyle::Get().GetBrush("WhiteBrush"), ESlateDrawEffect::None, FLinearColor(0.12f, 0.2f, 0.38f, 0.95f));
			FSlateDrawElement::MakeText(OutDrawElements, Top + 6,
				AllottedGeometry.ToPaintGeometry(Button.Size - FVector2D(8.f, 6.f), FSlateLayoutTransform(Button.Origin + FVector2D(8.f, 6.f))),
				Button.Label, HudFont(16), ESlateDrawEffect::None, FLinearColor::White);
		}
		// 飛んでいる間の実際の高さとカメラの距離（空からの視点になっているかを、数字で確かめるため）。
		const AEvsGameMode* FlyMode = World ? World->GetAuthGameMode<AEvsGameMode>() : nullptr;
		const UEvsUnitSubsystem* FlyUnits = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
		if (FlyMode && FlyUnits && FlyMode->IsFlying())
		{
			const EvsTravel::FFlightPlan& Plan = FlyMode->GetFlightPlan();
			const AEvsPlayerCharacter* Hero = Cast<AEvsPlayerCharacter>(EvsPc->GetPawn());
			const FString Text = FString::Printf(TEXT("飛行中　いまの高さ：出発地点から %.0f m 上　頂点：%.0f m 上　カメラの距離：%.0f m"),
				(FlyUnits->GetLeaderLocation().Z - Plan.StartCm.Z) / 100.0, (Plan.CruiseZCm - Plan.StartCm.Z) / 100.0, Hero ? Hero->GetArmLength() / 100.0 : 0.0);
			const FVector2D At(AllottedGeometry.GetLocalSize().X * 0.5f - 300.f, 48.f);
			FSlateDrawElement::MakeBox(OutDrawElements, Top + 5,
				AllottedGeometry.ToPaintGeometry(FVector2D(600.f, 26.f), FSlateLayoutTransform(At)),
				FCoreStyle::Get().GetBrush("WhiteBrush"), ESlateDrawEffect::None, FLinearColor(0.05f, 0.05f, 0.08f, 0.88f));
			FSlateDrawElement::MakeText(OutDrawElements, Top + 6,
				AllottedGeometry.ToPaintGeometry(FVector2D(590.f, 22.f), FSlateLayoutTransform(At + FVector2D(6.f, 3.f))),
				Text, HudFont(16), ESlateDrawEffect::None, FLinearColor::White);
		}
	}
	if (!World || !EvsPc || !bPlaying)
	{
		return Top;
	}
	const float Scale = AllottedGeometry.Scale > 0.f ? AllottedGeometry.Scale : 1.f;
	const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	const FSlateBrush* White = FCoreStyle::Get().GetBrush("WhiteBrush");
	auto DrawLabel = [&](const FString& Text, const FVector2D& CenterPx, const FSlateFontInfo& Font, const FLinearColor& Back, const FLinearColor& Fore, int32 Layer)
	{
		const FVector2D Size = Measure->Measure(Text, Font);
		const FVector2D Local = CenterPx / Scale - Size * 0.5f;
		const FVector2D Padding(8.f, 4.f);
		FSlateDrawElement::MakeBox(OutDrawElements, Layer, AllottedGeometry.ToPaintGeometry(Size + Padding * 2.f, FSlateLayoutTransform(Local - Padding)), White, ESlateDrawEffect::None, Back);
		FSlateDrawElement::MakeText(OutDrawElements, Layer + 1, AllottedGeometry.ToPaintGeometry(Size, FSlateLayoutTransform(Local)), Text, Font, ESlateDrawEffect::None, Fore);
	};
	for (const FGuideArrow& Arrow : GuideArrows)
	{
		FVector2D ScreenPosition;
		if (!Arrow.Label.IsEmpty() && Controller->ProjectWorldLocationToScreen(Arrow.LabelPosition, ScreenPosition, true))
		{
			DrawLabel(Arrow.Label, ScreenPosition, HudFont(13), FLinearColor(0.f, 0.f, 0.f, .68f),
				FLinearColor::White, Top + 1);
		}
	}
	// 行き先（◇）の印。攻める敵の赤い ▼ は AEvsHUD::DrawHUD が描く（DEC-370）。
	if (const UEvsUnitSubsystem* MarkUnits = World->GetSubsystem<UEvsUnitSubsystem>())
	{
		const FSlateFontInfo MarkFont = HudFont(16);
		for (const TPair<int32, FVector>& Goal : MarkUnits->GetPersonGoals())
		{
			FVector2D At;
			if (Controller->ProjectWorldLocationToScreen(Goal.Value + FVector(0.0, 0.0, 20.0), At, true))
			{
				DrawLabel(TEXT("◇"), At, MarkFont, FLinearColor(0.f, 0.f, 0.f, 0.f), FLinearColor(0.55f, 0.85f, 1.f, 0.9f), Top + 1);
			}
		}
	}
	FVector2D Pointer;
	const bool bHavePointer = EvsPc->GetPointerForHud(Pointer);
	FVector Marker;
	int32 MarkerEnemy = 0;
	const bool bPadMarker = EvsPc->GetPadMarker(Marker, MarkerEnemy);
	FVector2D Center;
	if (EvsPc->GetRingCenter(Center))
	{
		using namespace EvsMouseInput;
		// コントローラーの輪（RT）なら右スティックの指す項目、マウスなら矢印の下の項目（DEC-295）。
		// キーボードの輪（R）なら矢印キーで指している項目（DEC-296）。
		const int32 Hover = EvsPc->IsPadRing() ? EvsPc->GetPadRingItem() : EvsPc->IsKeyRing() ? EvsPc->GetKeyRingItem() : bHavePointer ? RingItemAt(Center, Pointer) : INDEX_NONE;
		const FSlateFontInfo ItemFont = HudFont(15);
		// 真ん中の点と、項目の札。指している項目は明るく。
		DrawLabel(TEXT("号令"), Center, HudFont(13), FLinearColor(0.f, 0.f, 0.f, 0.55f), FLinearColor(1.f, 1.f, 1.f, 0.8f), Top + 1);
		for (int32 I = 0; I < RingItemCount; ++I)
		{
			const bool bHover = I == Hover;
			// 項目の前に数字キーを書く（近道を覚えられるように。DEC-296）。
			const FString KeyName = EvsPc->GetRingItemKeyName(I);
			const FString Label = KeyName.IsEmpty() ? FString(RingLabel(static_cast<ERingItem>(I))) : FString::Printf(TEXT("%s %s"), *KeyName, RingLabel(static_cast<ERingItem>(I)));
			DrawLabel(Label, RingItemCenter(Center, I), ItemFont,
				bHover ? FLinearColor(1.f, 0.82f, 0.3f, 0.95f) : FLinearColor(0.f, 0.f, 0.f, 0.8f),
				bHover ? FLinearColor(0.1f, 0.08f, 0.f, 1.f) : FLinearColor(1.f, 1.f, 1.f, 1.f), Top + 3);
		}
	}
	else if (bPadMarker)
	{
		// コントローラーで指している間：地面の印（＋）と、合わせた敵の印（赤い ◎）、何を指しているかの札（DEC-295・427）。
		const bool bGo = EvsPc->GetPointMode() == EvsMouseInput::EPointMode::GoHere;
		FVector2D At;
		if (Controller->ProjectWorldLocationToScreen(Marker + FVector(0.0, 0.0, 20.0), At, true))
		{
			DrawLabel(TEXT("＋"), At, HudFont(26), FLinearColor(0.f, 0.f, 0.f, 0.f), FLinearColor(1.f, 0.82f, 0.3f, 1.f), Top + 1);
			const FString Hint = bGo ? TEXT("行き先") : MarkerEnemy != 0 ? TEXT("この敵") : TEXT("攻める敵");
			DrawLabel(Hint, At + FVector2D(0.f, 44.f) * Scale, HudFont(13), FLinearColor(0.f, 0.f, 0.f, 0.7f), FLinearColor(1.f, 0.95f, 0.7f, 1.f), Top + 1);
		}
		FVector MarkAt;
		if (MarkerEnemy != 0 && World->GetSubsystem<UEvsUnitSubsystem>() && AEvsHUD::GetTargetMarkLocation(*World->GetSubsystem<UEvsUnitSubsystem>(), MarkerEnemy, MarkAt)
			&& Controller->ProjectWorldLocationToScreen(MarkAt, At, true))
		{
			DrawLabel(TEXT("◎"), At, HudFont(16), FLinearColor(0.f, 0.f, 0.f, 0.f), FLinearColor(1.f, 0.35f, 0.3f, 1.f), Top + 1);
		}
	}
	else if (EvsPc->GetPointMode() != EvsMouseInput::EPointMode::None && bHavePointer)
	{
		// 指している間は、矢印の右下に何を指すかを出す。
		const FString Hint = EvsPc->GetPointMode() == EvsMouseInput::EPointMode::GoHere ? TEXT("行き先をクリック") : TEXT("攻める敵をクリック");
		DrawLabel(Hint, Pointer + FVector2D(70.f, 28.f) * Scale, HudFont(13), FLinearColor(0.f, 0.f, 0.f, 0.7f), FLinearColor(1.f, 0.95f, 0.7f, 1.f), Top + 1);
	}
	return Top + 5;
}

FText SEvsHudWidget::GetStatusText() const
{
	const AEvsHUD* Hud = OwnerHud.Get();
	UWorld* World = Hud ? Hud->GetWorld() : nullptr;
	UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
	if (!GameInstance)
	{
		return FText::GetEmpty();
	}
	const UEvsUnitSubsystem* Units = World->GetSubsystem<UEvsUnitSubsystem>();
	const UEvsBattleSubsystem* Battle = World->GetSubsystem<UEvsBattleSubsystem>();
	const UEvsPartySubsystem* Party = GameInstance->GetSubsystem<UEvsPartySubsystem>();
	const UEvsInventorySubsystem* Inventory = GameInstance->GetSubsystem<UEvsInventorySubsystem>();
	if (!Units || !Battle || !Party || !Inventory)
	{
		return FText::GetEmpty();
	}

	float Hp = 0.f;
	float MaxHp = 0.f;
	Units->GetUnitHealth(Units->GetLeaderUnitId(), Hp, MaxHp);
	const FEvsPartyMember* Protagonist = EvsParty::FindProtagonist(Party->GetRoster());
	const FEvsPartyRoster& Roster = Party->GetRoster();
	const int32 Companions = FMath::Max(0, Roster.Members.Num() - 1);
	const int32 Down = EvsParty::CountByState(Roster, EEvsMemberState::Down);

	// 時刻と天候。天候は空と明るさと雨の見た目に効く（DEC-257。遊びには効かない）。
	FString TimeText;
	if (const UEvsWorldTimeSubsystem* Time = World->GetSubsystem<UEvsWorldTimeSubsystem>())
	{
		const double Hours = Time->GetHours();
		TimeText = FString::Printf(TEXT("%d 日目 %02d:%02d\t天候：%s"), Time->GetDay() + 1,
			FMath::FloorToInt32(Hours), FMath::FloorToInt32(FMath::Frac(Hours) * 60.0), EvsWorldTime::WeatherName(Time->GetEffectiveWeather()));
	}
	// 投げるたま（DEC-223）：選んでいる種類と数。選んでいなければ、持っているうちの最初の種類。持っていなければ「なし」。
	FString BallText = TEXT("なし");
	if (const UEvsMasterDataSubsystem* BallMaster = GameInstance->GetSubsystem<UEvsMasterDataSubsystem>())
	{
		const TArray<const FEvsItemDef*> Balls = EvsBall::Owned(Inventory->GetState(), BallMaster->Get().Items);
		const FName Chosen = Battle->GetSelectedBall().IsNone() ? EvsBall::ResolveSelected(FName(), Balls) : Battle->GetSelectedBall();
		if (const FEvsItemDef* Ball = Chosen.IsNone() ? nullptr : BallMaster->Get().FindItem(Chosen))
		{
			BallText = FString::Printf(TEXT("%s ×%d"), *Ball->Name, Inventory->GetCount(Ball->Id));
		}
	}
	const TCHAR* State = Battle->IsPaused() ? TEXT("一時停止") : (Battle->IsInBattle() ? TEXT("戦闘中") : TEXT("探索中"));
	// 状態にかかっていれば、体力の横に名前を出す（DEC-226）。
	// 色だけに頼らないよう、名前の前に記号を付ける（▼どく・■ストップ・▲こうげきアップ）。
	const FString LeaderStatus = EvsStatusMark::WithSymbols(Units->GetUnitStatusText(Units->GetLeaderUnitId()));
	const FString StatusSuffix = LeaderStatus.IsEmpty() ? FString() : FString::Printf(TEXT("（%s）"), *LeaderStatus);
	const EvsHud::FShow Show = GetHudShow();
	if (!Show.bFullStatus)
	{
		// 会話中は体力だけ（仕様書 14.02.02）。
		return FText::FromString(FString::Printf(TEXT("%s  Lv %d   体力 %d / %d%s"), Protagonist ? *Protagonist->Name : TEXT("主人公"),
			Protagonist ? Protagonist->Level : 1, FMath::CeilToInt32(Hp), FMath::CeilToInt32(MaxHp), *StatusSuffix));
	}
	// 戦闘中は、仲間の体力（合計と、いちばん低い人）を目立たせる。
	FString PartyHealth;
	if (Show.bPartyHealth)
	{
		const AEvsGameMode* GameMode = World->GetAuthGameMode<AEvsGameMode>();
		TArray<EvsHud::FMemberHealth> Members;
		for (const FEvsPartyMember& Member : Roster.Members)
		{
			const int32 UnitId = GameMode && Protagonist && Member.PersonId != Protagonist->PersonId ? GameMode->FindCompanionUnitId(Member.PersonId) : 0;
			EvsHud::FMemberHealth Health;
			if (UnitId != 0 && Units->GetUnitHealth(UnitId, Health.Hp, Health.MaxHp))
			{
				Health.Name = Member.Name;
				Members.Add(Health);
			}
		}
		PartyHealth = EvsHud::PartyHealthLine(Members);
		if (!PartyHealth.IsEmpty())
		{
			PartyHealth = TEXT("\n▶ ") + PartyHealth;
		}
	}
	const FString Text = FString::Printf(
		TEXT("%s  Lv %d\t体力 %d / %d%s\t%.0f fps\n仲間 %d 人（戦闘不能 %d）\t近くの敵 %d%s\n状態：%s\t号令：%s\t所持金 %d\tたま：%s\n%s"),
		Protagonist ? *Protagonist->Name : TEXT("主人公"),
		Protagonist ? Protagonist->Level : 1,
		FMath::CeilToInt32(Hp), FMath::CeilToInt32(MaxHp), *StatusSuffix, SmoothedFps,
		Companions, Down, Battle->GetNearbyEnemyCount(), *PartyHealth,
		State, OrderName(Units->GetPartyOrder()), Inventory->GetState().Gold, *BallText, *TimeText);
	return FText::FromString(Text + SelectedPartyLines(World, Roster, Units));
}

FString SEvsHudWidget::SelectedPartyLines(UWorld* World, const FEvsPartyRoster& Roster, const UEvsUnitSubsystem* Units) const
{
	// マウスで選んだ仲間の札（DEC-292）：1 人なら体力・MP・レベル・役割・号令、2 人より多ければ人数と名前（4 人まで）。
	const AEvsPlayerController* PC = GetEvsController();
	const AEvsGameMode* GameMode = World ? World->GetAuthGameMode<AEvsGameMode>() : nullptr;
	if (!PC || !GameMode || PC->GetSelectedPersons().Num() == 0)
	{
		return FString();
	}
	TArray<const FEvsPartyMember*> Picked;
	for (const int32 PersonId : PC->GetSelectedPersons())
	{
		if (const FEvsPartyMember* Member = Roster.Members.FindByPredicate([PersonId](const FEvsPartyMember& M) { return M.PersonId == PersonId; }))
		{
			Picked.Add(Member);
		}
	}
	if (Picked.Num() == 1)
	{
		const FEvsPartyMember& Member = *Picked[0];
		const int32 UnitId = GameMode->FindCompanionUnitId(Member.PersonId);
		EvsHud::FSelectedMember Card;
		Card.Name = Member.Name;
		Card.Level = Member.Level;
		Card.Role = Member.Role;
		Card.bHasHp = UnitId != 0 && Units->GetUnitHealth(UnitId, Card.Hp, Card.MaxHp);
		Card.bHasMp = UnitId != 0 && Units->GetUnitMp(UnitId, Card.Mp, Card.MaxMp);
		Card.StatusNames = UnitId != 0 ? EvsStatusMark::WithSymbols(Units->GetUnitStatusText(UnitId)) : FString();
		Card.OrderName = EvsParty::OrderName(EvsParty::EffectiveOrder(Member, Units->GetPartyOrder()));
		return TEXT("\n") + EvsHud::SelectedMemberLine(Card);
	}
	TArray<FString> Names;
	for (int32 Index = 0; Index < Picked.Num() && Index < 4; ++Index)
	{
		Names.Add(Picked[Index]->Name);
	}
	return FString::Printf(TEXT("\n選んだ仲間 %d 人：%s%s"), Picked.Num(), *FString::Join(Names, TEXT("・")), Picked.Num() > 4 ? TEXT("ほか") : TEXT(""));
}

FText SEvsHudWidget::GetDebugSelectedText() const
{
	const AEvsHUD* Hud = OwnerHud.Get();
	const AEvsPlayerController* PC = GetEvsController();
	return Hud && PC ? FText::FromString(AEvsHUD::DebugSelectedText(Hud->GetWorld(), PC->GetSelectedPersons())) : FText::GetEmpty();
}

FText SEvsHudWidget::GetChapterText() const
{
	const AEvsHUD* Hud = OwnerHud.Get();
	UWorld* World = Hud ? Hud->GetWorld() : nullptr;
	const AEvsGameMode* GameMode = World ? World->GetAuthGameMode<AEvsGameMode>() : nullptr;
	return GameMode ? FText::FromString(GameMode->GetChapterHudLine()) : FText::GetEmpty();
}

FText SEvsHudWidget::GetQuestText() const
{
	const AEvsHUD* Hud = OwnerHud.Get();
	UWorld* World = Hud ? Hud->GetWorld() : nullptr;
	UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
	const UEvsQuestSubsystem* Quest = GameInstance ? GameInstance->GetSubsystem<UEvsQuestSubsystem>() : nullptr;
	const UEvsMasterDataSubsystem* Master = GameInstance ? GameInstance->GetSubsystem<UEvsMasterDataSubsystem>() : nullptr;
	if (!Quest || !Master)
	{
		return FText::GetEmpty();
	}
	FString Text;
	for (const FEvsQuestProgress* Entry : EvsQuest::DisplayOrder(Quest->GetLog()))
	{
		const FEvsQuestProgress& Progress = *Entry;
		const FEvsQuestDef* Def = Master->Get().FindQuest(Progress.Id);
		if (!Def)
		{
			continue;
		}
		if (!Text.IsEmpty())
		{
			Text += TEXT("\n");
		}
		// 行の頭に状態、次に題名、あとに数か依頼人の名前（DEC-183・438。文は EvsQuest::ProgressLine）。
		const FEvsTalkerDef* Giver = Master->Get().Scenario.Talkers.FindByPredicate([Def](const FEvsTalkerDef& T) { return T.Id == Def->Giver; });
		Text += EvsQuest::ProgressLine(*Def, Progress, Giver ? Giver->Name : FString()).Replace(TEXT("  "), TEXT("\t"));
	}
	return FText::FromString(Text);
}

EvsHud::EScene SEvsHudWidget::GetHudScene() const
{
	const AEvsHUD* Hud = OwnerHud.Get();
	UWorld* World = Hud ? Hud->GetWorld() : nullptr;
	const UEvsBattleSubsystem* Battle = World ? World->GetSubsystem<UEvsBattleSubsystem>() : nullptr;
	const AEvsGameMode* GameMode = World ? World->GetAuthGameMode<AEvsGameMode>() : nullptr;
	FString Speaker;
	FString Line;
	return EvsHud::SceneFor(Battle && Battle->IsInBattle(), GameMode && GameMode->GetCurrentDialogue(Speaker, Line));
}

TArray<EvsHud::FNoticeLine> SEvsHudWidget::GetNoticeLines() const
{
	const AEvsHUD* Hud = OwnerHud.Get();
	UWorld* World = Hud ? Hud->GetWorld() : nullptr;
	UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
	const UEvsNoticeSubsystem* Notice = GameInstance ? GameInstance->GetSubsystem<UEvsNoticeSubsystem>() : nullptr;
	if (!Notice || !GetHudShow().bNotices)
	{
		return {};
	}
	TArray<EvsHud::FNoticeIn> Recent;
	Notice->GetRecentTimed(20, Recent);
	return EvsHud::VisibleNotices(Recent, FPlatformTime::Seconds());
}

TSharedRef<SWidget> SEvsHudWidget::MakeNoticeRows()
{
	// お知らせ（仕様書 14.02.03、利用者の決定 2026-12-06）：3 行まで、新しいものを下に。消える前の 1 秒で薄くなる。
	TSharedRef<SVerticalBox> Rows = SNew(SVerticalBox);
	for (int32 Row = 0; Row < EvsHud::NoticeLines; ++Row)
	{
		// 上の行ほど古い：下から数えて Row 番目に新しいもの。
		const int32 FromNewest = EvsHud::NoticeLines - 1 - Row;
		Rows->AddSlot().AutoHeight()
		[
			SNew(STextBlock).Font(HudFont(13))
			.Text_Lambda([this, FromNewest]()
			{
				const TArray<EvsHud::FNoticeLine> Lines = GetNoticeLines();
				return Lines.IsValidIndex(FromNewest) ? FText::FromString(Lines[FromNewest].Text) : FText::GetEmpty();
			})
			.ColorAndOpacity_Lambda([this, FromNewest]()
			{
				const TArray<EvsHud::FNoticeLine> Lines = GetNoticeLines();
				const float Alpha = Lines.IsValidIndex(FromNewest) ? Lines[FromNewest].Alpha : 0.f;
				return FSlateColor(FLinearColor(0.8f, 0.95f, 1.f, Alpha));
			})
			.Visibility_Lambda([this, FromNewest]() { return GetNoticeLines().IsValidIndex(FromNewest) ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
		];
	}
	return Rows;
}

FText SEvsHudWidget::GetNoticeText() const
{
	const AEvsHUD* Hud = OwnerHud.Get();
	UWorld* World = Hud ? Hud->GetWorld() : nullptr;
	UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
	const UEvsNoticeSubsystem* Notice = GameInstance ? GameInstance->GetSubsystem<UEvsNoticeSubsystem>() : nullptr;
	if (!Notice)
	{
		return FText::GetEmpty();
	}
	TArray<FString> Messages;
	Notice->GetRecent(5, Messages);
	Algo::Reverse(Messages);	// 新しいものを下に出す
	return FText::FromString(FString::Join(Messages, TEXT("\n")));
}

void SEvsHudWidget::BuildItemsModel(FString& OutHeader, TArray<FString>& OutRows, TArray<int32>& OutIds, int32& OutSelected, FString& OutFooter) const
{
	const AEvsHUD* Hud = OwnerHud.Get();
	UWorld* World = Hud ? Hud->GetWorld() : nullptr;
	UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
	const UEvsInventorySubsystem* Inventory = GameInstance ? GameInstance->GetSubsystem<UEvsInventorySubsystem>() : nullptr;
	const UEvsMasterDataSubsystem* Master = GameInstance ? GameInstance->GetSubsystem<UEvsMasterDataSubsystem>() : nullptr;
	const UEvsPartySubsystem* Party = GameInstance ? GameInstance->GetSubsystem<UEvsPartySubsystem>() : nullptr;
	if (!Inventory || !Master || !Party)
	{
		return;
	}
	// 巻物を使うとき、覚えさせる人を選ぶ（DEC-224）。行は人（行の ID は人物ID）。覚えられない人にも行は出し、決めたときに理由を出して断る。
	if (const FEvsItemDef* Scroll = Master->Get().FindItem(Party->GetScrollTarget()))
	{
		const FEvsPartyRoster& Roster = Party->GetRoster();
		const TArray<int32> PersonRows = Party->GetRows();
		const int32 SelectedPerson = Party->GetSelectedPersonId();
		const FEvsSpellDef* ScrollSpell = Master->Get().FindSpell(Scroll->LearnSpell);
		OutHeader = FString::Printf(TEXT("%s：だれに おぼえさせますか？（「%s」を覚える）"), *Scroll->Name, ScrollSpell ? *ScrollSpell->Name : *Scroll->LearnSpell.ToString());
		constexpr int32 Window = 12;
		const int32 At = FMath::Max(0, PersonRows.Find(SelectedPerson));
		const int32 First = FMath::Clamp(At - Window / 2, 0, FMath::Max(0, PersonRows.Num() - Window));
		for (int32 Index = First; Index < FMath::Min(PersonRows.Num(), First + Window); ++Index)
		{
			const FEvsPartyMember* Member = EvsParty::Find(Roster, PersonRows[Index]);
			if (!Member)
			{
				continue;
			}
			if (Member->PersonId == SelectedPerson)
			{
				OutSelected = OutRows.Num();
			}
			const FEvsUnitTypeDef* Type = Master->Get().FindUnitType(Member->UnitType);
			FString Names;
			for (const FName SpellId : EvsScroll::SpellsOf(*Member, Type))
			{
				const FEvsSpellDef* Def = Master->Get().FindSpell(SpellId);
				Names += (Names.IsEmpty() ? TEXT("") : TEXT("・")) + (Def ? Def->Name : SpellId.ToString());
			}
			FString Reason;
			const bool bCan = EvsScroll::CanLearn(*Member, Master->Get().UnitTypes, *Scroll, Reason);
			OutIds.Add(Member->PersonId);
			OutRows.Add(FString::Printf(TEXT("%s\t（%s）\t魔法：%s\t%s"), *Member->Name, EvsEquipment::JobName(Type ? Type->Job : EEvsJob::Commoner),
				Names.IsEmpty() ? TEXT("なし") : *Names, bCan ? TEXT("") : TEXT("覚えられない")));
		}
		return;
	}
	// 持ち物の画面（DEC-173）。共有・容量なし（DEC-172）。表示の順はマスターデータの並び順。
	const TArray<const FEvsItemDef*> Owned = EvsInventoryView::Owned(Inventory->GetState(), Master->Get().Items);
	OutHeader = FString::Printf(TEXT("持ち物（共有・同じ品は %d 個まで）　所持金 %d"), EvsInventory::MaxStack, Inventory->GetState().Gold);
	if (Owned.Num() == 0)
	{
		OutHeader += TEXT("\n（何も持っていない）");
	}
}

const UEvsScreenFlowSubsystem* SEvsHudWidget::GetFlow() const
{
	const AEvsHUD* Hud = OwnerHud.Get();
	const UWorld* World = Hud ? Hud->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UEvsScreenFlowSubsystem>() : nullptr;
}

UEvsPaperMapSubsystem* SEvsHudWidget::GetPaperMap() const
{
	const AEvsHUD* Hud = OwnerHud.Get();
	UGameInstance* GameInstance = Hud && Hud->GetWorld() ? Hud->GetWorld()->GetGameInstance() : nullptr;
	return GameInstance ? GameInstance->GetSubsystem<UEvsPaperMapSubsystem>() : nullptr;
}

bool SEvsHudWidget::IsPaperMapShown() const
{
	const UEvsScreenFlowSubsystem* Flow = GetFlow();
	if (!Flow || Flow->GetState().Screen != EEvsScreen::Menu || Flow->GetState().Tab != EEvsMenuTab::Map)
	{
		return false;
	}
	const UEvsPaperMapSubsystem* PaperMap = GetPaperMap();
	return PaperMap && PaperMap->IsReady();	// 開くのは UpdatePaperMap。選ぶ一覧を出している間は、まだ開いていない
}

const FSlateBrush* SEvsHudWidget::GetPaperMapBrush() const
{
	const UEvsPaperMapSubsystem* PaperMap = GetPaperMap();
	return PaperMap && PaperMap->IsReady() ? &PaperMap->GetBrush() : FStyleDefaults::GetNoBrush();
}

EVisibility SEvsHudWidget::GetTitleVisibility() const
{
	const UEvsScreenFlowSubsystem* Flow = GetFlow();
	return (Flow && (Flow->GetState().Screen == EEvsScreen::Title)) ? EVisibility::Visible : EVisibility::Collapsed;
}

EVisibility SEvsHudWidget::GetMenuVisibility() const
{
	const UEvsScreenFlowSubsystem* Flow = GetFlow();
	// 紙の地図を出せるときは、メニューの板を消して紙だけを見せる（閉じる操作はメニューと同じ）。
	return (Flow && Flow->GetState().Screen == EEvsScreen::Menu && !IsPaperMapShown()) ? EVisibility::Visible : EVisibility::Collapsed;
}

EVisibility SEvsHudWidget::GetPlayingHudVisibility() const
{
	const UEvsScreenFlowSubsystem* Flow = GetFlow();
	// 題名と、題名から開いた「つづきから」の枠の画面では、遊ぶ画面の表示を隠す。
	const bool bTitleLike = Flow && (Flow->GetState().Screen == EEvsScreen::Title
		|| (Flow->GetState().Screen == EEvsScreen::SaveSlots && Flow->GetState().bSlotsLoad));
	return bTitleLike || IsInCinematic() ? EVisibility::Collapsed : EVisibility::HitTestInvisible;
}

bool SEvsHudWidget::IsInCinematic() const
{
	const AEvsHUD* Hud = OwnerHud.Get();
	const AEvsGameMode* GameMode = Hud && Hud->GetWorld() ? Hud->GetWorld()->GetAuthGameMode<AEvsGameMode>() : nullptr;
	return GameMode && GameMode->IsCinematicPlaying();
}

float SEvsHudWidget::GetTextScale() const
{
#if !UE_BUILD_SHIPPING
	// 【検証用】-EvsTextScale=1.5：設定を変えずに、大きい字での収まりを撮影して確かめる。
	float Override = 0.f;
	if (FParse::Value(FCommandLine::Get(), TEXT("EvsTextScale="), Override) && Override > 0.f)
	{
		return Override;
	}
#endif
	const AEvsHUD* Hud = OwnerHud.Get();
	UGameInstance* GameInstance = Hud && Hud->GetWorld() ? Hud->GetWorld()->GetGameInstance() : nullptr;
	const UEvsSettingsSubsystem* Settings = GameInstance ? GameInstance->GetSubsystem<UEvsSettingsSubsystem>() : nullptr;
	return Settings ? EvsSettings::TextScale(Settings->Get()) : 1.f;
}

TSharedRef<SWidget> SEvsHudWidget::MakeTabs()
{
	TSharedRef<SHorizontalBox> Tabs = SNew(SHorizontalBox);
	for (int32 Index = 0; Index < static_cast<int32>(EEvsMenuTab::Count); ++Index)
	{
		Tabs->AddSlot().AutoWidth().Padding(0.f, 0.f, 6.f, 0.f)
		[
			SNew(SButton)
			.ButtonStyle(FCoreStyle::Get(), "NoBorder")
			.ContentPadding(FMargin(4.f, 2.f))
			.OnClicked_Lambda([this, Index]() { if (AEvsPlayerController* PC = GetEvsController()) { PC->SelectMenuTab(Index); } return FReply::Handled(); })
			[
				SNew(STextBlock).Font(HudFont(18))
				.ColorAndOpacity_Lambda([this, Index]()
				{
					const UEvsScreenFlowSubsystem* F = GetFlow();
					return FSlateColor(F && static_cast<int32>(F->GetState().Tab) == Index ? FLinearColor(1.f, 0.9f, 0.5f) : FLinearColor(0.75f, 0.75f, 0.75f));
				})
				.Text_Lambda([this, Index]()
				{
					const UEvsScreenFlowSubsystem* F = GetFlow();
					const TCHAR* Name = EvsScreenFlow::TabName(static_cast<EEvsMenuTab>(Index));
					return FText::FromString(F && static_cast<int32>(F->GetState().Tab) == Index ? FString::Printf(TEXT("【%s】"), Name) : FString(Name));
				})
			]
		];
	}
	return Tabs;
}

SEvsHudWidget::EChoiceBox SEvsHudWidget::BuildChoiceModel(FString& OutHeader, TArray<FString>& OutRows, int32& OutSelected, FString& OutFooter, TArray<int32>* OutIds) const
{
	OutHeader.Reset();
	OutRows.Reset();
	OutSelected = -1;
	OutFooter.Reset();
	TArray<int32> IgnoredIds;
	TArray<int32>& Ids = OutIds ? *OutIds : IgnoredIds;
	Ids.Reset();
	const AEvsHUD* Hud = OwnerHud.Get();
	const UWorld* World = Hud ? Hud->GetWorld() : nullptr;
	UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
	const AEvsGameMode* GameMode = World ? World->GetAuthGameMode<AEvsGameMode>() : nullptr;
	const UEvsScreenFlowSubsystem* Flow = GetFlow();
	const UEvsInventorySubsystem* Inventory = GameInstance ? GameInstance->GetSubsystem<UEvsInventorySubsystem>() : nullptr;
	const UEvsMasterDataSubsystem* Master = GameInstance ? GameInstance->GetSubsystem<UEvsMasterDataSubsystem>() : nullptr;
	if (!Flow)
	{
		return EChoiceBox::None;
	}
	const FEvsScreenFlowState& State = Flow->GetState();
	switch (State.Screen)
	{
	case EEvsScreen::Title:
	{
		const bool bCanContinue = Flow->CanContinue();
		OutHeader = Flow->IsGameOver() ? TEXT("ゲームオーバー") : TEXT("");
		OutRows = { TEXT("はじめから"), bCanContinue ? TEXT("つづきから（記録を選ぶ）") : TEXT("つづきから（記録がありません）") };
		OutSelected = State.TitleCursor;
		// データが読めないときは、見出しと理由を出す（DEC-348）。
		if (TArray<FString> DataError = Flow->GetDataErrorLines(); DataError.Num() > 0)
		{
			OutHeader = DataError[0];
			DataError.RemoveAt(0);
			OutFooter = FString::Join(DataError, TEXT("\n"));
		}
		return EChoiceBox::Title;
	}
	case EEvsScreen::QuestOffer:
	{
		// 依頼（DEC-183）：依頼の中身と報酬、うける・ことわる。
		const FEvsQuestDef* Def = Master ? Master->Get().FindQuest(State.OfferQuestId) : nullptr;
		if (!Def)
		{
			return EChoiceBox::None;
		}
		OutHeader = FString::Printf(TEXT("【依頼】%s\n%s"), *Def->Title, *Def->Description);
		if (EvsQuest::HasReward(*Def))
		{
			OutHeader += FString::Printf(TEXT("\n\n報酬：%d G"), Def->RewardGold);
		}
		if (const FEvsItemDef* RewardItem = Def->RewardItem.IsNone() ? nullptr : Master->Get().FindItem(Def->RewardItem))
		{
			OutHeader += FString::Printf(TEXT("・%s ×%d"), *RewardItem->Name, Def->RewardItemCount);
		}
		if (Def->RewardExp > 0)
		{
			OutHeader += FString::Printf(TEXT("・経験値 %d"), Def->RewardExp);
		}
		OutHeader += TEXT("\n\nうけますか？");
		OutRows = { TEXT("うける"), TEXT("ことわる") };
		return EChoiceBox::Main;
	}
	case EEvsScreen::GuildMenu:
	{
		// マジックギルド（DEC-190）：いきかえらせる（値段と戦闘不能の人数）・きろくする。
		const UEvsPartySubsystem* Party = GameInstance ? GameInstance->GetSubsystem<UEvsPartySubsystem>() : nullptr;
		const FName GuildId = State.GuildId;
		if (State.GuildPane == EEvsGuildPane::ShipPort)
		{
			OutHeader = EvsShip::ChoiceHeader(!GameMode || GameMode->IsSeaFogged());
			OutRows = GameMode ? GameMode->DescribeShipDestinations() : TArray<FString>();
			OutSelected = State.GuildCursor;
			return EChoiceBox::Main;
		}
		if (State.GuildPane == EEvsGuildPane::TavernHire)
		{
			if (GameMode)
			{
				GameMode->DescribeTavernHire(OutHeader, OutRows);
			}
			OutSelected = State.GuildCursor;
			return EChoiceBox::Main;
		}
		if (State.GuildPane == EEvsGuildPane::MountainAsk)
		{
			OutHeader = GameMode ? GameMode->GetMountainAskText() : FString();
			OutRows = { TEXT("はい"), TEXT("いいえ") };
			OutSelected = State.GuildCursor;
			return EChoiceBox::Main;
		}
		if (State.GuildPane != EEvsGuildPane::Root)
		{
			// フライの行き先（唱えたあと）／登録が 3 か所で埋まっているときの、消す町の選び。登録した町の並びを出す。
			OutHeader = State.GuildPane == EEvsGuildPane::FlyTownCast ? FString(TEXT("フライ\nどの町へ とびますか？")) : FString(TEXT("フライの登録が いっぱいです\nどの町を 消しますか？"));
			OutRows = GameMode ? GameMode->DescribeFlyTowns() : TArray<FString>();
			OutSelected = State.GuildCursor;
			return EChoiceBox::Main;
		}
		if (State.bGuildVault)
		{
			// 魂の保管所：きろくする・ふえに きろくする（いまの記録）・フライを とうろくする（登録した数）。
			const FEvsServiceDef* Vault = Master ? Master->Get().Scenario.Services.FindByPredicate([GuildId](const FEvsServiceDef& S) { return S.Id == GuildId; }) : nullptr;
			const FString Flute = GameMode ? GameMode->DescribeFluteTown() : FString();
			OutHeader = FString::Printf(TEXT("%s\nなにを しますか？"), Vault ? *Vault->Name : TEXT("たましいのほかんじょ"));
			OutRows = { TEXT("きろくする"), FString::Printf(TEXT("ふえに きろくする（いま：%s）"), Flute.IsEmpty() ? TEXT("なし") : *Flute),
				FString::Printf(TEXT("フライを とうろくする（%d / %d）"), GameMode ? GameMode->DescribeFlyTowns().Num() : 0, EvsTravel::MaxFlyTowns) };
			OutSelected = State.GuildCursor;
			return EChoiceBox::Main;
		}
		const FEvsServiceDef* Def = Master ? Master->Get().Scenario.Services.FindByPredicate([GuildId](const FEvsServiceDef& S) { return S.Id == GuildId; }) : nullptr;
		const int32 Down = Party ? EvsParty::CountByState(Party->GetRoster(), EEvsMemberState::Down) : 0;
		OutHeader = FString::Printf(TEXT("%s\nなにを しますか？\n　しょじきん　%d G"), Def ? *Def->Name : TEXT("マジックギルド"), Inventory ? Inventory->GetState().Gold : 0);
		const FString GuildFlute = GameMode ? GameMode->DescribeFluteTown() : FString();
		OutRows = { FString::Printf(TEXT("いきかえらせる（1 人 %d G・戦闘不能 %d 人）"), Def ? Def->Price : 0, Down), TEXT("きろくする"),
			FString::Printf(TEXT("ふえに きろくする（いま：%s）"), GuildFlute.IsEmpty() ? TEXT("なし") : *GuildFlute),
			FString::Printf(TEXT("フライを とうろくする（%d / %d）"), GameMode ? GameMode->DescribeFlyTowns().Num() : 0, EvsTravel::MaxFlyTowns) };
		OutSelected = State.GuildCursor;
		return EChoiceBox::Main;
	}
	case EEvsScreen::SaveSlots:
	{
		// 記録の枠（DEC-186）：枠ごとの日時・主人公・遊んだ時間。
		const UEvsSaveSubsystem* Save = GameInstance ? GameInstance->GetSubsystem<UEvsSaveSubsystem>() : nullptr;
		const bool bLoad = State.bSlotsLoad;
		OutHeader = bLoad ? TEXT("どこから はじめますか？") : TEXT("どこに きろくしますか？");
		const int32 Count = bLoad ? EvsSave::SlotCount : EvsSave::ManualSlotCount;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const FEvsSaveSummary Summary = Save ? Save->ReadSummary(UEvsSaveSubsystem::SlotName(Index)) : FEvsSaveSummary();
			const FString Label = Index == EvsSave::AutoSlotIndex ? FString(TEXT("自動")) : FString::Printf(TEXT("%d"), Index + 1);
			FString Body = TEXT("（なし）");
			if (Summary.bExists && !Summary.bReadable)
			{
				Body = TEXT("（読めない記録）");
			}
			else if (Summary.bReadable)
			{
				FDateTime At;
				const FString When = FDateTime::ParseIso8601(*Summary.SavedAt, At) ? At.ToString(TEXT("%Y/%m/%d %H:%M")) : Summary.SavedAt;
				const int32 Minutes = FMath::FloorToInt32(Summary.PlayTimeSec / 60.0);
				Body = FString::Printf(TEXT("%s\t%s\tLv %d\t%d:%02d"), *When, *Summary.HeroName, Summary.HeroLevel, Minutes / 60, Minutes % 60);
			}
			OutRows.Add(FString::Printf(TEXT("%s\t%s"), *Label, *Body));
		}
		OutSelected = State.SlotCursor;
		return EChoiceBox::Main;
	}
	case EEvsScreen::Shop:
	{
		// 店（DEC-181・DEC-184）：0 行目は「かう・うる」の切り替え、1 行目から品。
		if (!GameMode || !Inventory)
		{
			return EChoiceBox::None;
		}
		const bool bSelling = State.bShopSelling;
		const TArray<const FEvsItemDef*> Items = bSelling ? GameMode->GetSellableItems() : GameMode->GetShopItems(State.ShopId);
		OutHeader = FString::Printf(TEXT("%s\n　しょじきん　%d G"), bSelling ? TEXT("なにを うりますか？") : TEXT("なにを かいますか？"), Inventory->GetState().Gold);
		OutRows.Add(bSelling ? TEXT("［かう］") : TEXT("［うる］"));
		for (const FEvsItemDef* Item : Items)
		{
			const int32 Owned = Inventory->GetCount(Item->Id);
			const int32 Price = bSelling ? EvsServices::SellPrice(*Item) : Item->Price;
			OutRows.Add(FString::Printf(TEXT("%s\t%d\tG\t%s"), *Item->Name, Price, Owned > 0 ? *FString::Printf(TEXT("（もっている %d）"), Owned) : TEXT("")));
		}
		OutSelected = Items.Num() > 0 ? State.ShopCursor + 1 : -1;
		if (Items.Num() == 0)
		{
			OutFooter = bSelling ? TEXT("売れる物を持っていない") : TEXT("売っている物がない");
		}
		return EChoiceBox::Main;
	}
	case EEvsScreen::Menu:
	{
		if (State.Tab == EEvsMenuTab::Party)
		{
			BuildPartyModel(OutHeader, OutRows, Ids, OutSelected, OutFooter);
			return EChoiceBox::MenuList;
		}
		if (State.Tab == EEvsMenuTab::Items)
		{
			BuildItemsModel(OutHeader, OutRows, Ids, OutSelected, OutFooter);
			return EChoiceBox::MenuList;
		}
		if (State.Tab == EEvsMenuTab::Equipment)
		{
			BuildEquipmentModel(OutHeader, OutRows, Ids, OutSelected, OutFooter);
			return EChoiceBox::MenuList;
		}
		if (State.Tab == EEvsMenuTab::Map)
		{
			// 開ける地図が 2 枚以上あるときの、選ぶ一覧（DEC-451）。
			const UEvsPaperMapSubsystem* PaperMap = GetPaperMap();
			if (!PaperMap || !PaperMap->IsChoosing())
			{
				return EChoiceBox::None;
			}
			OutHeader = TEXT("地図");
			for (const int32 Entry : PaperMap->GetOwnedEntries())
			{
				Ids.Add(OutRows.Num());
				OutRows.Add(PaperMap->GetEntries()[Entry].Title);
			}
			OutSelected = PaperMap->GetListCursor();
			return EChoiceBox::MenuList;
		}
		if (State.Tab != EEvsMenuTab::Settings)
		{
			return EChoiceBox::None;
		}
		// 設定（DEC-188）：行をクリックで選んで使う。値の行はクリックのたびに 1 段上がる。
		const UEvsSettingsSubsystem* Settings = GameInstance ? GameInstance->GetSubsystem<UEvsSettingsSubsystem>() : nullptr;
		if (!Settings)
		{
			return EChoiceBox::None;
		}
		for (int32 Row = 0; Row < EvsSettings::RowCount(); ++Row)
		{
			// 項目と値の間の全角の空きを、列の区切りにする。
			FString Line = EvsSettings::ValueText(Settings->Get(), Row);
			const int32 At = Line.Find(TEXT("　"));
			if (At != INDEX_NONE)
			{
				Line[At] = TEXT('\t');
			}
			OutRows.Add(Line);
		}
		OutSelected = State.SettingsCursor;
		const AEvsPlayerController* Controller = GetEvsController();
		OutFooter = Controller && Controller->IsCapturingKey() ? TEXT("割り当てるキーを押してください\n") : TEXT("");
		OutFooter += TEXT("記録は「たましいのほかんじょ」とマジックギルドで");
		return EChoiceBox::Settings;
	}
	case EEvsScreen::Playing:
	{
		// 戦闘のコマンド（DEC-175・176）：開いている間も時間は進む。
		const UEvsBattleSubsystem* Battle = World ? World->GetSubsystem<UEvsBattleSubsystem>() : nullptr;
		if (!Battle || !Battle->IsCommandOpen())
		{
			return EChoiceBox::None;
		}
		if (Battle->IsBallListOpen())
		{
			// たまの一覧（DEC-223）：持っている種類だけ。決めると、A・左クリックで投げる種類になる。
			const AEvsGameMode* BallMode = World ? World->GetAuthGameMode<AEvsGameMode>() : nullptr;
			const UEvsInventorySubsystem* BallInventory = GameInstance ? GameInstance->GetSubsystem<UEvsInventorySubsystem>() : nullptr;
			const TArray<const FEvsItemDef*> Balls = BallMode ? BallMode->GetOwnedBalls() : TArray<const FEvsItemDef*>();
			for (const FEvsItemDef* Ball : Balls)
			{
				OutRows.Add(FString::Printf(TEXT("%s\t×\t%d"), *Ball->Name, BallInventory ? BallInventory->GetCount(Ball->Id) : 0));
			}
			OutSelected = Battle->GetBallCursor();
			OutFooter = TEXT("たま：投げる種類を えらぶ");
			return EChoiceBox::Battle;
		}
		for (int32 Index = 0; Index < static_cast<int32>(EEvsBattleCommand::Count); ++Index)
		{
			OutRows.Add(EvsBattleCommand::Name(static_cast<EEvsBattleCommand>(Index)));
		}
		OutSelected = Battle->GetCommandCursor();
		return EChoiceBox::Battle;
	}
	default:
		return EChoiceBox::None;
	}
}

FText SEvsHudWidget::GetChoiceHeader(EChoiceBox Box) const
{
	FString Header, Footer;
	TArray<FString> Rows;
	int32 Selected = -1;
	return BuildChoiceModel(Header, Rows, Selected, Footer) == Box ? FText::FromString(Header) : FText::GetEmpty();
}

FText SEvsHudWidget::GetChoiceFooter(EChoiceBox Box) const
{
	FString Header, Footer;
	TArray<FString> Rows;
	int32 Selected = -1;
	return BuildChoiceModel(Header, Rows, Selected, Footer) == Box ? FText::FromString(Footer) : FText::GetEmpty();
}

TSharedRef<SWidget> SEvsHudWidget::MakeChoiceRow(int32 Index, const FString& Text, const EvsColumns::FLayout& Layout, EChoiceBox Box, int32 Id)
{
	// 行（DEC-191）：矢印を乗せると選び、左クリックで決める。右クリックは OnMouseButtonDown で「戻る」。
	// 選んでいる行（◆と色）はその場で読む。選びが動くたびに行を作り直すと、矢印の下に新しい行ができたとみなされ、
	// 「乗った」の知らせで選びが矢印の位置へ引き戻されるため（キーボードで選べなくなる）。
	auto Color = [this, Index]() { return FSlateColor(Index == ChoiceSelected ? FLinearColor(1.f, 0.9f, 0.5f) : FLinearColor::White); };
	return SNew(SButton)
		.ButtonStyle(FCoreStyle::Get(), "NoBorder")
		.ContentPadding(FMargin(4.f, 2.f))
		.OnHovered_Lambda([this, Index, Box, Id]()
		{
			if (AEvsPlayerController* PC = GetEvsController())
			{
				Box == EChoiceBox::MenuList ? PC->HoverMenuRow(Id) : PC->HoverChoice(Index);
			}
		})
		.OnClicked_Lambda([this, Index, Box, Id]()
		{
			if (AEvsPlayerController* PC = GetEvsController())
			{
				Box == EChoiceBox::MenuList ? PC->ClickMenuRow(Id) : PC->ClickChoice(Index);
			}
			return FReply::Handled();
		})
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()
			[
				// ◆の欄は幅を固定する（選びが動いても列がずれないように）。
				SNew(SBox).WidthOverride(EvsColumns::Measure(TArray<FString>{ TEXT("◆\t"), TEXT("　\t") }, HudFont(18)).Widths[0] + 2.f)
				[
					SNew(STextBlock).Font(HudFont(18)).ColorAndOpacity_Lambda(Color)
					.Text_Lambda([this, Index]() { return FText::FromString(Index == ChoiceSelected ? TEXT("◆") : TEXT("　")); })
				]
			]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				EvsColumns::MakeLine(Text, Layout, HudFont(18), TAttribute<FSlateColor>::CreateLambda(Color))
			]
		];
}

void SEvsHudWidget::RefreshChoiceRows()
{
	FString Header, Footer;
	TArray<FString> Rows;
	TArray<int32> Ids;
	int32 Selected = -1;
	const EChoiceBox Box = BuildChoiceModel(Header, Rows, Selected, Footer, &Ids);
	ChoiceSelected = Selected;
	// 選んでいる行は含めない（選びが動くだけでは作り直さない）。項目が変われば作り直す（ボタンの並びが変わる）。
	const UEvsScreenFlowSubsystem* KeyFlow = GetFlow();
	FString Key = FString::Printf(TEXT("%d|%d|"), static_cast<int32>(Box), KeyFlow ? static_cast<int32>(KeyFlow->GetState().Tab) : -1) + FString::Join(Rows, TEXT("|"));
	for (const int32 Id : Ids)
	{
		Key += FString::Printf(TEXT("#%d"), Id);
	}
	if (Key == ChoiceKey)
	{
		// キーで選びが動いたら、その行が見える所まで巻く。
		const TSharedPtr<SScrollBox> Scroll = Box == EChoiceBox::Settings ? SettingsScroll : Box == EChoiceBox::MenuList ? MenuListScroll : nullptr;
		const TSharedPtr<SVerticalBox> ScrollRows = Box == EChoiceBox::Settings ? SettingsRows : MenuListRows;
		if (Selected != ScrolledRow && Scroll.IsValid() && ScrollRows.IsValid() && Selected >= 0 && Selected < ScrollRows->NumSlots())
		{
			ScrolledRow = Selected;
			Scroll->ScrollDescendantIntoView(ScrollRows->GetSlot(Selected).GetWidget(), false);
		}
		return;
	}
	ScrolledRow = -1;
	ChoiceKey = Key;
	bRowsRebuilt = true;
	for (const TSharedPtr<SVerticalBox>& Target : { MainRows, TitleRows, BattleRows, SettingsRows, MenuListRows })
	{
		if (Target.IsValid())
		{
			Target->ClearChildren();
		}
	}
	if (MenuActions.IsValid())
	{
		MenuActions->ClearChildren();
	}
	// 一覧の下の操作のボタン（DEC-191）。キーの操作と同じ。
	if (Box == EChoiceBox::MenuList && MenuActions.IsValid() && KeyFlow)
	{
		TArray<TPair<const TCHAR*, const TCHAR*>> Actions;
		switch (KeyFlow->GetState().Tab)
		{
		case EEvsMenuTab::Party:
			break;	// 仲間の操作は、表の見出しとマスから（DEC-428）
		case EEvsMenuTab::Items:
			Actions = { { TEXT("使う"), TEXT("use") } };
			break;
		case EEvsMenuTab::Equipment:
			Actions = { { TEXT("いちばん強い物を付ける"), TEXT("equip_best") } };	// 付け替えは、表のマスから
			break;
		default:
			break;
		}
		for (const TPair<const TCHAR*, const TCHAR*>& Action : Actions)
		{
			const FName ActionId(Action.Value);
			MenuActions->AddSlot().Padding(0.f, 0.f, 6.f, 4.f)
			[
				SNew(SButton)
				.ContentPadding(FMargin(6.f, 2.f))
				.OnClicked_Lambda([this, ActionId]() { if (AEvsPlayerController* PC = GetEvsController()) { PC->RunMenuAction(ActionId); } return FReply::Handled(); })
				[
					SNew(STextBlock).Font(HudFont(14)).Text(FText::FromString(Action.Key))
				]
			];
		}
	}
	const TSharedPtr<SVerticalBox> Target = Box == EChoiceBox::Main ? MainRows : Box == EChoiceBox::Title ? TitleRows
		: Box == EChoiceBox::Battle ? BattleRows : Box == EChoiceBox::Settings ? SettingsRows : Box == EChoiceBox::MenuList ? MenuListRows : nullptr;
	UE_LOG(LogEvsGame, Verbose, TEXT("選べる行を作り直す：枠 %d・%d 行・枠がある %d"), static_cast<int32>(Box), Rows.Num(), Target.IsValid());
	if (!Target.IsValid())
	{
		return;
	}
	const EvsColumns::FLayout Layout = EvsColumns::Measure(Rows, HudFont(18));
	for (int32 Index = 0; Index < Rows.Num(); ++Index)
	{
		// 設定は、キーの行と最後の 2 行の前に間を空ける。
		const bool bGap = Box == EChoiceBox::Settings && (Index == EvsSettings::FirstKeyRow() || Index == EvsSettings::ResetRow());
		Target->AddSlot().AutoHeight().Padding(0.f, bGap ? 8.f : 0.f, 0.f, 0.f)
		[
			MakeChoiceRow(Index, Rows[Index], Layout, Box, Ids.IsValidIndex(Index) ? Ids[Index] : Index)
		];
	}
}

FReply SEvsHudWidget::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	// 右クリックは「戻る」（Esc と同じ。DEC-191）。矢印を出している間だけ。
	AEvsPlayerController* PC = GetEvsController();
	if (const UEvsScreenFlowSubsystem* Flow = GetFlow(); Flow && Flow->IsFading())
	{
		return FReply::Handled();	// 暗転の間は、何も受けない
	}
	if (MouseEvent.GetEffectingButton() == EKeys::RightMouseButton && PC && PC->IsMouseUiActive())
	{
		PC->BackFromScreen();
		return FReply::Handled();
	}
	return FReply::Unhandled();
}

UGameInstance* SEvsHudWidget::GetGameInstanceOfHud() const
{
	const AEvsHUD* Hud = OwnerHud.Get();
	const UWorld* World = Hud ? Hud->GetWorld() : nullptr;
	return World ? World->GetGameInstance() : nullptr;
}

AEvsPlayerController* SEvsHudWidget::GetEvsController() const
{
	const AEvsHUD* Hud = OwnerHud.Get();
	return Hud ? Cast<AEvsPlayerController>(Hud->GetOwningPlayerController()) : nullptr;
}

void SEvsHudWidget::BuildPartyModel(FString& OutHeader, TArray<FString>& OutRows, TArray<int32>& OutIds, int32& OutSelected, FString& OutFooter) const
{
	const AEvsHUD* Hud = OwnerHud.Get();
	UWorld* World = Hud ? Hud->GetWorld() : nullptr;
	UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
	const UEvsPartySubsystem* Party = GameInstance ? GameInstance->GetSubsystem<UEvsPartySubsystem>() : nullptr;
	if (!Party)
	{
		return;
	}
	// 管理画面（仕様書 14.04、DEC-161・171）。【暫定】見た目は文字だけの仮のもの。
	const UEvsUnitSubsystem* Units = World->GetSubsystem<UEvsUnitSubsystem>();
	const EEvsPartyOrder Global = Units ? Units->GetPartyOrder() : EEvsPartyOrder::Follow;
	const FEvsPartyRoster& Roster = Party->GetRoster();
	OutHeader = FString::Printf(TEXT("仲間の管理　表示 %d 人／名簿 %d 人（同行 %d・戦闘不能 %d）　全体の号令：%s"), Party->GetRows().Num(), Roster.Members.Num(),
		EvsParty::CountByState(Roster, EEvsMemberState::Active), EvsParty::CountByState(Roster, EEvsMemberState::Down), EvsParty::OrderName(Global));
	// 見出しの外の並べ替えと絞り込み（Z・X キー）を使っているときだけ、知らせる。
	if (Party->GetSort() != EEvsPartySort::Roster || Party->GetFilter() != 0)
	{
		OutHeader += FString::Printf(TEXT("\n並べ替え：%s　絞り込み：%s"), EvsPartyView::SortName(Party->GetSort()), *EvsPartyView::FilterName(Party->GetFilter()));
	}
	OutFooter = EvsMenuGrid::PersonDetail(GameInstance);
}

void SEvsHudWidget::BuildEquipmentModel(FString& OutHeader, TArray<FString>& OutRows, TArray<int32>& OutIds, int32& OutSelected, FString& OutFooter) const
{
	const AEvsHUD* Hud = OwnerHud.Get();
	UWorld* World = Hud ? Hud->GetWorld() : nullptr;
	UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
	const UEvsPartySubsystem* Party = GameInstance ? GameInstance->GetSubsystem<UEvsPartySubsystem>() : nullptr;
	const UEvsMasterDataSubsystem* Master = GameInstance ? GameInstance->GetSubsystem<UEvsMasterDataSubsystem>() : nullptr;
	const UEvsInventorySubsystem* Inventory = GameInstance ? GameInstance->GetSubsystem<UEvsInventorySubsystem>() : nullptr;
	if (!Party || !Master || !Inventory)
	{
		return;
	}
	// 装備の画面（DEC-173）。中身は表（DEC-428）。
	OutHeader = TEXT("装備");
	// 付け替えの候補の能力の変わり方：矢印を乗せている候補。選択肢を開いていなければ、キーで選んでいる欄の次の候補。
	OutFooter = Grid.IsValid() ? Grid->GetHoverPreview() : FString();
	if (OutFooter.IsEmpty())
	{
		OutFooter = EvsMenuGrid::EquipPreview(GameInstance);
	}
}

void SEvsHudWidget::UpdatePaperMap(float DeltaSec)
{
	const UEvsScreenFlowSubsystem* Flow = GetFlow();
	UEvsPaperMapSubsystem* PaperMap = GetPaperMap();
	const bool bOnTab = Flow && Flow->GetState().Screen == EEvsScreen::Menu && Flow->GetState().Tab == EEvsMenuTab::Map;
	// 地図の項目を開いたときに初めて、設定と絵を読む。地図が 2 枚あれば、選ぶまで紙を出さない（DEC-451）。
	const bool bShow = PaperMap && PaperMap->ShowInMenu(bOnTab, PaperCamera.GetScene().Unfold.Phase == EEvsPaperUnfoldPhase::Closed);
	PaperCamera.Update(GetEvsController(), bShow, DeltaSec, PaperMap ? PaperMap->GetOpenLimit() : 1.f);
}

void SEvsHudWidget::UpdatePaperNote()
{
	UEvsPaperMapSubsystem* Map = GetPaperMap();
	if (!Map)
	{
		return;
	}
	Map->SetSheetOpen(PaperCamera.GetScene().Unfold.Phase == EEvsPaperUnfoldPhase::Open);
	const int32 Mark = Map->GetEditingMark();
	if (Mark == PaperNoteMark || !PaperNote.IsValid())
	{
		return;
	}
	PaperNoteMark = Mark;
	if (Mark != INDEX_NONE)
	{
		PaperNote->SetText(FText::FromString(Map->GetMarks()[Mark].Note));
		FSlateApplication::Get().SetKeyboardFocus(PaperNote, EFocusCause::SetDirectly);
	}
	else
	{
		FSlateApplication::Get().SetAllUserFocusToGameViewport();	// 字を書き終えたら、キーとボタンをゲームへ戻す
	}
}

TArray<FVector2D> SEvsHudWidget::MeasureAlwaysOnWindows(FIntPoint ScreenPx) const
{
	const float Dpi = GetDefault<UUserInterfaceSettings>()->GetDPIScaleBasedOnSize(ScreenPx);
	TArray<FVector2D> Out;
	for (const TSharedPtr<SBox>& Box : AlwaysOnBoxes)
	{
		if (Box.IsValid() && Box->GetVisibility() != EVisibility::Collapsed)
		{
			Box->SlatePrepass(Dpi);
			Out.Add(FVector2D(Box->GetDesiredSize()) * Dpi);
		}
	}
	return Out;
}

void SEvsHudWidget::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
	// 紙の地図の流れ（カメラが目の位置へ寄る→紙が開く→たたむ→カメラが戻る）。ゲームが止まっていても進む（画面の刻みで進める）。
	UpdatePaperMap(InDeltaTime);
	if (AEvsPlayerController* PC = GetEvsController())
	{
		PC->SetPaperCameraBusy(PaperCamera.GetScene().Phase != EEvsPaperScenePhase::Idle);
	}
	UpdatePaperNote();
	UpdateGuideArrows();
	RefreshBehaviorBox();
	RefreshChoiceRows();
	if (bRowsRebuilt)
	{
		bRowsRebuilt = false;
		SlatePrepass(AllottedGeometry.Scale);	// 測り直さないと、作り直したコマだけ字が重なる
	}
	const bool bGrid = !EvsMenuGrid::ScreenOf(GetGameInstanceOfHud()).IsNone();
	if (!bGrid && bGridWasShown && Grid.IsValid())
	{
		Grid->Leave();
	}
	bGridWasShown = bGrid;
	// fps（状態の欄に出す。0.5 秒ほどでなじむようにする）。
	if (InDeltaTime > KINDA_SMALL_NUMBER)
	{
		const float Now = 1.f / InDeltaTime;
		SmoothedFps = SmoothedFps <= 0.f ? Now : FMath::Lerp(SmoothedFps, Now, FMath::Clamp(InDeltaTime * 2.f, 0.f, 1.f));
	}
}

void SEvsHudWidget::UpdateGuideArrows()
{
	static_assert(UE_ARRAY_COUNT(GuideArrows) == UE_ARRAY_COUNT(GuideDestinations));
	AEvsHUD* Hud = OwnerHud.Get();
	APlayerController* Controller = Hud ? Hud->GetOwningPlayerController() : nullptr;
	const APawn* Pawn = Controller ? Controller->GetPawn() : nullptr;
	const UEvsScreenFlowSubsystem* Flow = GetFlow();
	const bool bShow = Pawn && Controller->GetViewTarget() == Pawn
		&& (!Flow || Flow->GetState().Screen == EEvsScreen::Playing) && GetHudScene() != EvsHud::EScene::Talk;
	const AEvsPlayerController* EvsPc = Cast<AEvsPlayerController>(Controller);
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(GuideArrows); ++Index)
	{
		FGuideArrow& Arrow = GuideArrows[Index];
		bool bShowThis = bShow;
		FGuideDestination ReviewDestination;
		const FGuideDestination* DestinationPtr = &GuideDestinations[Index];
		if (Index == 2)
		{
			// 窓での確認の項目の場所（開いていて、場所がある項目のときだけ）。
			const FEvsReviewState* Review = EvsPc ? &EvsPc->GetReview() : nullptr;
			if (Review && Review->bOpen && Review->Current().bHasPosition)
			{
				ReviewDestination = { Review->Current().Title, Review->Current().PositionCm, FLinearColor(.95f, .35f, .85f) };
				DestinationPtr = &ReviewDestination;
			}
			else
			{
				bShowThis = false;
			}
		}
		const FGuideDestination& Destination = *DestinationPtr;
		const FVector From = Pawn ? Pawn->GetActorLocation() : FVector::ZeroVector;
		const FVector2D Delta = Destination.PositionCm - FVector2D(From);
		if (!bShowThis || Delta.IsNearlyZero(1.0))
		{
			if (UStaticMeshComponent* Shaft = Arrow.Shaft.Get()) { Shaft->SetVisibility(false); }
			if (UStaticMeshComponent* Head = Arrow.Head.Get()) { Head->SetVisibility(false); }
			Arrow.Label.Reset();
			continue;
		}
		if (!Arrow.Shaft.IsValid() || !Arrow.Head.IsValid())
		{
			UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
			UStaticMesh* Cone = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cone.Cone"));
			if (!Cube || !Cone)
			{
				continue;
			}
			if (!GuideOwner.IsValid())
			{
				// AHUD 自体は非表示なので、3Dの矢印はワールドの表示用アクターに置く。
				FActorSpawnParameters Params;
				Params.Owner = Hud;
				Params.ObjectFlags |= RF_Transient;
				GuideOwner = Hud->GetWorld()->SpawnActor<AActor>(Params);
				if (!GuideOwner.IsValid())
				{
					continue;
				}
				GuideOwner->Tags.Add(TEXT("EvsGuideArrowOwner"));
			}
			UMaterialInstanceDynamic* Material = EvsVisual::MakeColorMaterial(GuideOwner.Get(), Destination.Color);
			Arrow.Shaft = MakeGuidePart(GuideOwner.Get(), Cube, Material);
			Arrow.Head = MakeGuidePart(GuideOwner.Get(), Cone, Material);
		}
		const FVector2D Unit = Delta.GetSafeNormal();
		const FVector Direction(Unit.X, Unit.Y, 0.0);
		const FVector Right = FRotationMatrix(FRotator(0.0, Controller->GetControlRotation().Yaw, 0.0)).GetUnitAxis(EAxis::Y);
		// 目的地がほぼ同じ向きでも、色の異なる矢印を見分けられるように横に空間を取る。
		const FVector Center = From + Direction * 180.0 + Right * (Index == 0 ? -84.0 : 84.0) + FVector(0, 0, 24);
		Arrow.Shaft->SetWorldTransform(FTransform(Direction.Rotation(), Center - Direction * 18.0, FVector(.48, .11, .11)));
		Arrow.Head->SetWorldTransform(FTransform(FRotationMatrix::MakeFromZ(Direction).Rotator(),
			Center + Direction * 23.0, FVector(.29, .29, .43)));
		Arrow.Shaft->SetVisibility(true);
		Arrow.Head->SetVisibility(true);
		Arrow.LabelPosition = Center + FVector(0, 0, 36);
		Arrow.Label = FString::Printf(TEXT("%s  %.0f m"), Destination.Name, Delta.Size() / 100.0);
	}
}

void SEvsHudWidget::ReleaseGuideArrows()
{
	if (AActor* Actor = GuideOwner.Get())
	{
		Actor->Destroy();
	}
	GuideOwner.Reset();
}

EVisibility SEvsHudWidget::GetMenuBodyTextVisibility() const
{
	const UEvsScreenFlowSubsystem* Flow = GetFlow();
	return (Flow && Flow->GetState().Tab == EEvsMenuTab::Behavior) ? EVisibility::Collapsed : EVisibility::HitTestInvisible;
}

EVisibility SEvsHudWidget::GetBehaviorBoxVisibility() const
{
	const UEvsScreenFlowSubsystem* Flow = GetFlow();
	return (Flow && Flow->GetState().Tab == EEvsMenuTab::Behavior) ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
}

void SEvsHudWidget::RefreshBehaviorBox()
{
	const UEvsScreenFlowSubsystem* Flow = GetFlow();
	if (!BehaviorBox.IsValid() || !Flow || Flow->GetState().Screen != EEvsScreen::Menu || Flow->GetState().Tab != EEvsMenuTab::Behavior)
	{
		return;
	}
	const AEvsHUD* Hud = OwnerHud.Get();
	UGameInstance* GameInstance = Hud && Hud->GetWorld() ? Hud->GetWorld()->GetGameInstance() : nullptr;
	const UEvsBehaviorEditSubsystem* Edit = GameInstance ? GameInstance->GetSubsystem<UEvsBehaviorEditSubsystem>() : nullptr;
	const bool bValid = Edit && Edit->GetPrograms().IsValidIndex(Edit->GetSelectedProgram());
	const FEvsBehaviorProgram* Program = bValid ? &Edit->GetPrograms()[Edit->GetSelectedProgram()] : nullptr;
	const FEvsBehaviorEditTypes Types = Edit ? Edit->GetEditTypes() : FEvsBehaviorEditTypes();
	const TArray<FEvsBlockLine> Lines = Program ? EvsBehaviorEdit::Flatten(*Program, &Types) : TArray<FEvsBlockLine>();

	// 「仲間」の欄で選んだ人（引き継いだ人）と、その人が使っているプログラム。この人だけのものか、役割のものかも出す。
	const UEvsPartySubsystem* Party = GameInstance ? GameInstance->GetSubsystem<UEvsPartySubsystem>() : nullptr;
	const FEvsPartyMember* Target = (Edit && Party && Edit->GetFollowedPerson() >= 0) ? EvsParty::Find(Party->GetRoster(), Edit->GetFollowedPerson()) : nullptr;
	FString TargetText;
	if (Target)
	{
		const FString Used = Edit->ProgramNameOfPerson(Target->PersonId);
		TargetText = Used.IsEmpty()
			? FString::Printf(TEXT("対象：%s（行動プログラムでは動きません。「仲間」の欄で仲間を選んでください）"), *Target->Name)
			: FString::Printf(TEXT("対象：%s（使っているもの：%s・%s）"), *Target->Name, *Used, Target->BehaviorOverride == EvsParty::PersonalProgramName(Target->PersonId) ? TEXT("この人だけ") : TEXT("役割のもの"));
	}
	const TArray<FString> Issues = Edit ? Edit->DescribeViewedIssues() : TArray<FString>();

	// 作り直すかどうかは、見た目に出る値だけから決める（毎フレーム全部は作り直さない）。
	FString Key = bValid ? FString::Printf(TEXT("%d/%d|%d|%s|%s"), Edit->GetSelectedProgram(), Edit->GetPrograms().Num(), Edit->GetSelectedLine(), *Program->Name, *TargetText) : FString(TEXT("-"));
	for (const FString& Issue : Issues)
	{
		Key += TEXT("|!") + Issue;
	}
	for (const FEvsBlockLine& Line : Lines)
	{
		Key += FString::Printf(TEXT("|%d:%d:%s"), Line.BlockId, Line.Depth, *Line.Text);
	}
	if (Key == BehaviorKey)
	{
		return;
	}
	BehaviorKey = Key;
	bRowsRebuilt = true;

	BehaviorBox->ClearChildren();
	if (!bValid)
	{
		BehaviorBox->AddSlot().AutoHeight()
		[
			SNew(STextBlock).Font(HudFont(15)).ColorAndOpacity(FLinearColor::White)
			.Text(FText::FromString(TEXT("行動プログラムがない")))
		];
		return;
	}
	BehaviorBox->AddSlot().AutoHeight()
	[
		SNew(STextBlock).Font(HudFont(15)).ColorAndOpacity(FLinearColor::White)
		.Text(FText::FromString(FString::Printf(TEXT("行動プログラム：%s（%d / %d）"), *Program->Name, Edit->GetSelectedProgram() + 1, Edit->GetPrograms().Num())))
	];
	if (!TargetText.IsEmpty())
	{
		BehaviorBox->AddSlot().AutoHeight().Padding(0.f, 2.f, 0.f, 0.f)
		[
			SNew(STextBlock).Font(HudFont(13)).ColorAndOpacity(FLinearColor(0.85f, 0.95f, 0.85f)).WrapTextAt(700.f)
			.Text(FText::FromString(TargetText))
		];
	}
	// 種類の区別は色だけに頼らない：文頭の「もし」「そうでなければ」と、選んだ行の「▶」でも分かる。
	for (int32 Index = 0; Index < Lines.Num(); ++Index)
	{
		const FEvsBlockLine& Line = Lines[Index];
		const FEvsBehaviorBlock* Block = Line.BlockId >= 0 ? Program->Blocks.FindByPredicate([&Line](const FEvsBehaviorBlock& B) { return B.Id == Line.BlockId; }) : nullptr;
		const bool bSelected = Index == Edit->GetSelectedLine();
		FLinearColor Fill;
		FLinearColor SelectedFill;
		if (!Block)	// 「そうでなければ」の見出し
		{
			Fill = FLinearColor(0.2f, 0.2f, 0.2f);
			SelectedFill = FLinearColor(0.7f, 0.7f, 0.7f);
		}
		else if (Block->Kind == EEvsBlockKind::If)	// 条件：橙系
		{
			Fill = FLinearColor(0.45f, 0.2f, 0.02f);
			SelectedFill = FLinearColor(1.f, 0.6f, 0.15f);
		}
		else	// 行動：青系
		{
			Fill = FLinearColor(0.05f, 0.15f, 0.4f);
			SelectedFill = FLinearColor(0.4f, 0.65f, 1.f);
		}
		const FString Text = FString::Printf(TEXT("%s%s"), bSelected ? TEXT("▶ ") : TEXT("　 "), *Line.Text);
		BehaviorBox->AddSlot().AutoHeight().Padding(FMargin(Line.Depth * 28.f, 2.f, 0.f, 2.f))
		[
			SNew(SBorder)
			.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
			.BorderBackgroundColor(bSelected ? FLinearColor::White : FLinearColor(0.f, 0.f, 0.f, 0.f))
			.Padding(2.f)
			[
				SNew(SBorder)
				.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
				.BorderBackgroundColor(bSelected ? SelectedFill : Fill)
				.Padding(FMargin(8.f, 4.f))
				[
					SNew(STextBlock).Font(HudFont(15)).ColorAndOpacity(bSelected ? FLinearColor::Black : FLinearColor::White)
					.Text(FText::FromString(Text))
				]
			]
		];
	}
	// いちばん下の「初めに戻す」（DEC-370）。
	if (Edit->HasResetRow())
	{
		const bool bSelected = Edit->IsResetRowSelected();
		BehaviorBox->AddSlot().AutoHeight().Padding(0.f, 10.f, 0.f, 2.f)
		[
			SNew(STextBlock).Font(HudFont(15)).ColorAndOpacity(bSelected ? FLinearColor(1.f, 0.9f, 0.5f) : FLinearColor::White)
			.Text(FText::FromString(FString(bSelected ? TEXT("▶ ") : TEXT("　 ")) + TEXT("初めに戻す")))
		];
	}
	// この人が使えない行動のブロック（番号・つながっている場所つき）。色だけに頼らず、文でも出す。
	for (const FString& Issue : Issues)
	{
		BehaviorBox->AddSlot().AutoHeight().Padding(0.f, 6.f, 0.f, 0.f)
		[
			SNew(STextBlock).Font(HudFont(12)).ColorAndOpacity(FLinearColor(1.f, 0.55f, 0.5f)).WrapTextAt(700.f)
			.Text(FText::FromString(TEXT("使えない行動：") + Issue))
		];
	}
}



EVisibility SEvsHudWidget::GetShopVisibility() const
{
	const UEvsScreenFlowSubsystem* Flow = GetFlow();
	return (Flow && (Flow->GetState().Screen == EEvsScreen::Shop || Flow->GetState().Screen == EEvsScreen::QuestOffer || Flow->GetState().Screen == EEvsScreen::SaveSlots
		|| Flow->GetState().Screen == EEvsScreen::GuildMenu)) ? EVisibility::Visible : EVisibility::Collapsed;
}

EVisibility SEvsHudWidget::GetBattleCommandVisibility() const
{
	const AEvsHUD* Hud = OwnerHud.Get();
	const UEvsBattleSubsystem* Battle = Hud && Hud->GetWorld() ? Hud->GetWorld()->GetSubsystem<UEvsBattleSubsystem>() : nullptr;
	const UEvsScreenFlowSubsystem* Flow = GetFlow();
	return (Battle && Battle->IsCommandOpen() && (!Flow || Flow->GetState().Screen == EEvsScreen::Playing)) ? EVisibility::Visible : EVisibility::Collapsed;
}

FText SEvsHudWidget::GetDialogueText() const
{
	const AEvsHUD* Hud = OwnerHud.Get();
	const AEvsGameMode* GameMode = Hud && Hud->GetWorld() ? Hud->GetWorld()->GetAuthGameMode<AEvsGameMode>() : nullptr;
	FString Speaker;
	FString Visible;
	bool bPageDone = false;
	return GameMode && GameMode->GetDialogueView(Speaker, Visible, bPageDone) ? FText::FromString(Visible) : FText::GetEmpty();
}

FText SEvsHudWidget::GetDialogueSpeakerText() const
{
	const AEvsHUD* Hud = OwnerHud.Get();
	const AEvsGameMode* GameMode = Hud && Hud->GetWorld() ? Hud->GetWorld()->GetAuthGameMode<AEvsGameMode>() : nullptr;
	FString Speaker;
	FString Visible;
	bool bPageDone = false;
	return GameMode && GameMode->GetDialogueView(Speaker, Visible, bPageDone) ? FText::FromString(Speaker) : FText::GetEmpty();
}

EVisibility SEvsHudWidget::GetDialogueArrowVisibility() const
{
	const AEvsHUD* Hud = OwnerHud.Get();
	const AEvsGameMode* GameMode = Hud && Hud->GetWorld() ? Hud->GetWorld()->GetAuthGameMode<AEvsGameMode>() : nullptr;
	FString Speaker;
	FString Visible;
	bool bPageDone = false;
	if (!GameMode || !GameMode->GetDialogueView(Speaker, Visible, bPageDone) || !bPageDone)
	{
		return EVisibility::Hidden;
	}
	// 点滅（0.8 秒ごと）。設定の「点滅・光の明滅」が「止める」なら点けたまま。
	UGameInstance* GameInstance = Hud->GetWorld()->GetGameInstance();
	const UEvsSettingsSubsystem* Settings = GameInstance ? GameInstance->GetSubsystem<UEvsSettingsSubsystem>() : nullptr;
	const bool bSteady = Settings && EvsSettings::FlashScale(Settings->Get()) <= 0.f;
	return bSteady || FMath::Fmod(FPlatformTime::Seconds(), 0.8) < 0.5 ? EVisibility::HitTestInvisible : EVisibility::Hidden;
}

FText SEvsHudWidget::GetTalkLogText() const
{
	const AEvsHUD* Hud = OwnerHud.Get();
	const AEvsGameMode* GameMode = Hud && Hud->GetWorld() ? Hud->GetWorld()->GetAuthGameMode<AEvsGameMode>() : nullptr;
	if (!GameMode || GameMode->GetDialogueHistory().Num() == 0)
	{
		return FText::FromString(TEXT("まだ誰とも話していない"));
	}
	const TArray<EvsTalkWindow::FLine>& History = GameMode->GetDialogueHistory();
	FString Text = FString::Printf(TEXT("会話の読み返し（%d 件）"), History.Num());
	for (int32 Index = History.Num() - 1; Index >= 0; --Index)
	{
		Text += FString::Printf(TEXT("\n\n%s\n　%s"), *History[Index].Speaker, *History[Index].Text.Replace(TEXT("\n"), TEXT("\n　")));
	}
	return FText::FromString(Text);
}

EVisibility SEvsHudWidget::GetDialogueVisibility() const
{
	const AEvsHUD* Hud = OwnerHud.Get();
	const AEvsGameMode* GameMode = Hud && Hud->GetWorld() ? Hud->GetWorld()->GetAuthGameMode<AEvsGameMode>() : nullptr;
	FString Speaker;
	FString Line;
	// 窓は遊ぶ画面と依頼の画面でだけ出す（メニュー・店などの裏に透けないように）。
	const UEvsScreenFlowSubsystem* Flow = GetFlow();
	const bool bScreen = !Flow || Flow->GetState().Screen == EEvsScreen::Playing || Flow->GetState().Screen == EEvsScreen::QuestOffer;
	return (bScreen && GameMode && GameMode->GetCurrentDialogue(Speaker, Line)) ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
}

FText SEvsHudWidget::GetMenuBodyText() const
{
	const UEvsScreenFlowSubsystem* Flow = GetFlow();
	if (!Flow)
	{
		return FText::GetEmpty();
	}
	switch (Flow->GetState().Tab)
	{
	case EEvsMenuTab::Party: return FText::GetEmpty();	// 仲間・持ち物・装備は、選べる行で出す（DEC-191）
	case EEvsMenuTab::Items: return FText::GetEmpty();
	case EEvsMenuTab::Quests:
	{
		const FText Quests = GetQuestText();
		FString Text = Quests.IsEmpty() ? FString(TEXT("受けているクエストはない")) : Quests.ToString();
		const AEvsHUD* Hud = OwnerHud.Get();
		UGameInstance* GameInstance = Hud && Hud->GetWorld() ? Hud->GetWorld()->GetGameInstance() : nullptr;
		if (const UEvsProgressSubsystem* Progress = GameInstance ? GameInstance->GetSubsystem<UEvsProgressSubsystem>() : nullptr)
		{
			TArray<FName> Flags;
			Progress->GetFlags(Flags);
			Text += FString::Printf(TEXT("\n\n物語の進み具合：%d（【仮】物語の中身は未作成）"), EvsDialogue::CountStoryFlags(Flags));
		}
		return FText::FromString(Text);
	}
	// 【未実装】中身はそれぞれの機能を作るときに足す。作ったように見せない。
	case EEvsMenuTab::Equipment: return FText::GetEmpty();
	// 「行動」の項目は、本文の文字ではなく、ブロックの並び（BehaviorBox）で出す。
	case EEvsMenuTab::Behavior: return FText::GetEmpty();
	case EEvsMenuTab::Map:
	{
		// 紙の地図（DEC-195）：絵は別の部品で、選ぶ一覧は下の行で出す。ここは、開けない理由（焼かれていない・焼き直しが要る・読めない）。
		const UEvsPaperMapSubsystem* PaperMap = GetPaperMap();
		return PaperMap ? FText::FromString(PaperMap->GetMessage()) : FText::GetEmpty();
	}
	case EEvsMenuTab::Settings: return FText::GetEmpty();	// 設定は、クリックできる行で出す（DEC-191）
	default: return FText::GetEmpty();
	}
}
