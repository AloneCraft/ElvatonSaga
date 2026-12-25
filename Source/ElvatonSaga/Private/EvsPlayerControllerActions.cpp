// 操作役：キーごとの行い（調べる・号令・メニュー）。
#include "EvsGameFrameworkInternal.h"
#include "EvsGridSubsystem.h"
#include "EvsMenuGrid.h"
#include "EvsPaperMapSubsystem.h"

using namespace EvsGameInternal;

void AEvsPlayerController::OnInteract()
{
	if (GetOpenPaperMap())
	{
		return;	// 紙の地図では調べない（コントローラーの X は TickPaperMapPad が見る）
	}
	// 一時停止の間は調べない。ただし、世界を止めて見せる場面の台詞は送れる。
	const UEvsScreenFlowSubsystem* StageFlow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
	if (GetWorld()->IsPaused() && !(StageFlow && StageFlow->IsHoldingForScene()))
	{
		return;
	}
	if (!CanUseGameplayInput())
	{
		return;
	}
	// 会話の窓が開いている間は、E で窓を送る（調べ直さない。DEC-291）。
	if (AEvsGameMode* GameMode = GetWorld()->GetAuthGameMode<AEvsGameMode>(); GameMode && GameMode->IsDialogueOpen())
	{
		GameMode->AdvanceDialogue();
		return;
	}
	if (AEvsPlayerCharacter* Hero = GetEvsCharacter())
	{
		FString Message;
		Hero->Interact(Message);
		if (!Message.IsEmpty())
		{
			Notify(Message);
		}
	}
}

void AEvsPlayerController::OnPause()
{
	const UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
	if (!CanUseGameplayInput() || (Flow && (Flow->IsHoldingForRing() || Flow->IsHoldingForScene())))	// 輪や場面が止めている間は、それが終わるまで動かさない
	{
		return;
	}
	if (UEvsBattleSubsystem* Battle = GetWorld()->GetSubsystem<UEvsBattleSubsystem>())
	{
		Battle->SetPaused(!Battle->IsPaused());
	}
}

void AEvsPlayerController::OnOrderFollow()
{
	IssueRingKey(1);
}

void AEvsPlayerController::OnOrderAttack()
{
	IssueRingKey(2);
}

void AEvsPlayerController::OnOrderHold()
{
	IssueRingKey(3);
}

bool AEvsPlayerController::HasActiveOrder() const
{
	const UEvsUnitSubsystem* Units = GetWorld() ? GetWorld()->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	return Units && (Units->GetPartyOrder() != EEvsPartyOrder::Follow || Units->GetPersonOrders().Num() > 0);
}

void AEvsPlayerController::OnOrderClear()
{
	AEvsGameMode* GameMode = GetWorld()->GetAuthGameMode<AEvsGameMode>();
	if (GameMode && CanUseGameplayInput())
	{
		FString Message;
		GameMode->IssueOrderAll(EEvsPartyOrder::Follow, Message);
		Notify(Message);
	}
}

void AEvsPlayerController::OnOrderGoHere()
{
	IssueRingKey(4);
}

void AEvsPlayerController::OnOrderAttackThis()
{
	IssueRingKey(5);
}

void AEvsPlayerController::IssueRingKey(int32 Number)
{
	using namespace EvsMouseInput;
	const int32 Item = EvsKeyCommand::RingItemForNumber(Number);
	if (Item == INDEX_NONE)
	{
		return;
	}
	const ERingItem RingItem = static_cast<ERingItem>(Item);
	const TOptional<EEvsPartyOrder> Order = OrderForItem(RingItem);
	if (IsPartyTabOpen())
	{
		if (Order)
		{
			IssueOrderKey(*Order);
		}
		return;
	}
	if (!CanUseGameplayInput() || bPadRing || (bPointByPad && PointMode != EPointMode::None))
	{
		return;
	}
	if (!bRingOpen && SelectedPersons.Num() == 0 && Order)
	{
		IssueOrderKey(*Order);
		return;
	}
	if (!bRingOpen)
	{
		RingPersons = OrderTargets();
		if (RingPersons.Num() == 0)
		{
			Notify(TEXT("号令を出す仲間がいない"));
			return;
		}
	}
	UE_LOG(LogEvsGame, Log, TEXT("キーボード：数字キー %d・相手 %d 人（輪 %d）"), Number, RingPersons.Num(), bRingOpen);
	bRingOpen = false;
	bKeyRing = false;
	UpdateRingPause();
	PointMode = EPointMode::None;
	StopMouseWalk();
	ChooseRingItem(RingItem);
}

void AEvsPlayerController::IssueOrderKey(EEvsPartyOrder Order)
{
	AEvsGameMode* GameMode = GetWorld()->GetAuthGameMode<AEvsGameMode>();
	if (!GameMode)
	{
		return;
	}
	FString Message;
	const UEvsGridSubsystem* Grid = GetGameSubsystem<UEvsGridSubsystem>(this);
	if (IsPartyTabOpen() && Grid && Grid->GetSelection(EvsMenuGrid::Party).Num() > 1)
	{
		GameMode->OrderPersons(Grid->GetSelection(EvsMenuGrid::Party).Array(), Order, Message);	// 矩形で選んだ人（DEC-428）
	}
	else if (IsPartyTabOpen())
	{
		GameMode->IssueOrderFromPartyScreen(Order, Message);
	}
	else if (CanUseGameplayInput())
	{
		GameMode->IssueOrderAll(Order, Message);
	}
	else
	{
		return;
	}
	Notify(Message);
}

bool AEvsPlayerController::IsMenuOpen() const
{
	const UEvsScreenFlowSubsystem* Flow = GetWorld() ? GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>() : nullptr;
	return Flow && Flow->GetState().Screen != EEvsScreen::Playing;
}

bool AEvsPlayerController::IsMenuTabOpen(EEvsMenuTab Tab) const
{
	const UEvsScreenFlowSubsystem* Flow = GetWorld() ? GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>() : nullptr;
	return Flow && Flow->GetState().Screen == EEvsScreen::Menu && Flow->GetState().Tab == Tab;
}

int32 AEvsPlayerController::OwnedItemCount() const
{
	const UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	return Inventory && Master ? EvsInventoryView::Owned(Inventory->GetState(), Master->Get().Items).Num() : 0;
}

void AEvsPlayerController::EndScrollTarget()
{
	if (UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this))
	{
		Party->EndScrollTarget();
	}
}

bool AEvsPlayerController::IsScrollTargeting() const
{
	const UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	return Party && !Party->GetScrollTarget().IsNone() && IsMenuTabOpen(EEvsMenuTab::Items);
}

void AEvsPlayerController::OnEquipBest()
{
	AEvsGameMode* GameMode = GetWorld()->GetAuthGameMode<AEvsGameMode>();
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	if (GameMode && Party && IsMenuTabOpen(EEvsMenuTab::Equipment))
	{
		// 矩形で何人か選んでいれば、その全員に（DEC-428）。
		const UEvsGridSubsystem* Grid = GetGameSubsystem<UEvsGridSubsystem>(this);
		TArray<int32> Persons = Grid ? Grid->GetSelection(EvsMenuGrid::Equip).Array() : TArray<int32>();
		if (Persons.Num() < 2)
		{
			Persons = { Party->GetSelectedPersonId() };
		}
		for (const int32 PersonId : Persons)
		{
			FString Message;
			GameMode->EquipBest(PersonId, Message);
			Notify(Message);
		}
	}
}

bool AEvsPlayerController::IsPartyTabOpen() const
{
	const UEvsScreenFlowSubsystem* Flow = GetWorld() ? GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>() : nullptr;
	return Flow && Flow->GetState().Screen == EEvsScreen::Menu && Flow->GetState().Tab == EEvsMenuTab::Party;
}

void AEvsPlayerController::OnPartySort()
{
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	if (Party && IsPartyTabOpen())
	{
		Party->CycleSort();
		Notify(FString::Printf(TEXT("並べ替え：%s"), EvsPartyView::SortName(Party->GetSort())));
	}
}

void AEvsPlayerController::OnPartyFilter()
{
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	if (Party && IsPartyTabOpen())
	{
		Party->CycleFilter();
		Notify(FString::Printf(TEXT("絞り込み：%s"), *EvsPartyView::FilterName(Party->GetFilter())));
	}
}

void AEvsPlayerController::OnPartySquad()
{
	AEvsGameMode* GameMode = GetWorld()->GetAuthGameMode<AEvsGameMode>();
	FString Message;
	if (GameMode && IsPartyTabOpen())
	{
		GameMode->CycleSelectedSquad(Message);
		Notify(Message);
	}
}

void AEvsPlayerController::OnPartyRole()
{
	AEvsGameMode* GameMode = GetWorld()->GetAuthGameMode<AEvsGameMode>();
	FString Message;
	if (GameMode && IsPartyTabOpen())
	{
		GameMode->CycleSelectedRole(Message);
		Notify(Message);
		return;
	}
	// 遊んでいる間の R：キーボードの号令の輪を開く・閉じる（DEC-296）。
	if (bKeyRing)
	{
		CloseRingAndPoint();
		Notify(TEXT("号令の輪を閉じた"));
		return;
	}
	OpenKeyRing();
}

void AEvsPlayerController::OpenKeyRing()
{
	if (!IsFreePlay() || bRingOpen || bPadRing || PointMode != EvsMouseInput::EPointMode::None)
	{
		return;
	}
	const TArray<int32> Persons = OrderTargets();
	if (Persons.Num() == 0)
	{
		Notify(TEXT("号令を出す仲間がいない"));
		return;
	}
	int32 SizeX = 0, SizeY = 0;
	GetViewportSize(SizeX, SizeY);
	RingCenter = FVector2D(SizeX, SizeY) * 0.5;
	RingPersons = Persons;
	bRingOpen = true;
	bKeyRing = true;
	KeyRingItem = 0;
	StopMouseWalk();
	UpdateRingPause();
	UE_LOG(LogEvsGame, Log, TEXT("キーボード：R で号令の輪を開いた・相手 %d 人（選び %d 人）"), RingPersons.Num(), SelectedPersons.Num());
	Notify(TEXT("号令を選ぶ"));
}

bool AEvsPlayerController::IsCtrlDown() const
{
	return IsInputKeyDown(EKeys::LeftControl) || IsInputKeyDown(EKeys::RightControl);
}

bool AEvsPlayerController::HandleKeyArrow(uint8 Dir)
{
	using EDir = EvsPadInput::EPadDir;
	const EDir D = static_cast<EDir>(Dir);
	if (bKeyRing)
	{
		KeyRingItem = EvsKeyCommand::StepRingItem(KeyRingItem, D == EDir::Right || D == EDir::Down ? 1 : -1);
		return true;
	}
	if (!IsFreePlay() || !IsCtrlDown() || bRingOpen || bPadSelecting || PointMode != EvsMouseInput::EPointMode::None)
	{
		return false;
	}
	if (!bKeySelecting)
	{
		bKeySelecting = true;
		PadKept = SelectedPersons;
		PadCandidate = 0;
		Notify(TEXT("仲間を選ぶ"));
		if (PadKept.Num() == 0)
		{
			// まだ誰も選んでいなければ、最初の左右は画面の真ん中にいちばん近い仲間を候補にするだけ。
			PadCandidate = CenterCandidate();
			ApplyPadSelection();
			if (D == EDir::Left || D == EDir::Right)
			{
				return true;
			}
		}
	}
	PadSelectDir(Dir);
	return true;
}

void AEvsPlayerController::TickKeys()
{
	if (bKeySelecting && (!IsCtrlDown() || !IsFreePlay()))
	{
		bKeySelecting = false;
		PadKept.Reset();
		PadCandidate = 0;
		UE_LOG(LogEvsGame, Log, TEXT("キーボード：Ctrl を離した・選んだ %d 人"), SelectedPersons.Num());
		if (SelectedPersons.Num() > 0)
		{
			Notify(FString::Printf(TEXT("仲間を %d 人 選んだ"), SelectedPersons.Num()));
		}
	}
	if (bKeyRing && !IsFreePlay())
	{
		CloseRingAndPoint();
	}
}

FString AEvsPlayerController::GetRingItemKeyName(int32 Item) const
{
	static const TCHAR* const Ids[] = { TEXT("order_follow"), TEXT("order_attack"), TEXT("order_hold") };
	if (Item >= 0 && Item < UE_ARRAY_COUNT(Ids))
	{
		const FKey* Key = AppliedKeys.Find(FName(Ids[Item]));
		return Key ? EvsSettings::KeyDisplayName(Key->GetFName()) : FString();
	}
	return Item == static_cast<int32>(EvsMouseInput::ERingItem::GoHere) ? TEXT("4") : Item == static_cast<int32>(EvsMouseInput::ERingItem::AttackThis) ? TEXT("5") : FString();
}

void AEvsPlayerController::OnPartyOrderTarget()
{
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	if (Party && IsPartyTabOpen())
	{
		Party->ToggleOrderTarget();
		Notify(Party->IsOrderToSquad() ? TEXT("号令の相手：選んだ人の組") : TEXT("号令の相手：選んだ 1 人"));
	}
}

void AEvsPlayerController::OnPartyClearOrder()
{
	AEvsGameMode* GameMode = GetWorld()->GetAuthGameMode<AEvsGameMode>();
	FString Message;
	if (GameMode && IsPartyTabOpen())
	{
		GameMode->ClearOrderFromPartyScreen(Message);
		Notify(Message);
	}
}

void AEvsPlayerController::StartNewFromTitle()
{
	UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
	if (Flow && Flow->GetState().Screen == EEvsScreen::Title)
	{
		// データが読めないときは、暗くする前に止める（DEC-348）。
		if (const TArray<FString> DataError = Flow->GetDataErrorLines(); DataError.Num() > 0)
		{
			Notify(DataError[0]);
			return;
		}
		Flow->FadeThen([WeakThis = TWeakObjectPtr<AEvsPlayerController>(this), Flow]()
		{
			AEvsPlayerController* This = WeakThis.Get();
			if (Flow->StartNewGame() && This)
			{
				// 名前の画面は無い。主人公の名は伏せたまま、すぐ遊び始める（DEC-216）。
				This->ApplyPlayInputMode();
				This->Notify(TEXT("はじめから始めます"));
				if (AEvsGameMode* GameMode = This->GetWorld()->GetAuthGameMode<AEvsGameMode>())
				{
					GameMode->PlayChapterOpening();	// 主人公を置き直したあと、明ける前に、始まりの映像を用意する
				}
			}
		}, true);
	}
}

void AEvsPlayerController::OnToggleInventory()
{
	// 持ち物は、メニューの「持ち物」の項目で見る。
	UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
	const bool bOpening = Flow && Flow->GetState().Screen != EEvsScreen::Menu;
	if (Flow && Flow->GetState().Screen != EEvsScreen::Title && !(bOpening && IsMenuOpeningBlocked()))
	{
		Flow->ToggleMenu(EEvsMenuTab::Items);
		EndScrollTarget();
	}
}

bool AEvsPlayerController::CanUseGameplayInput() const
{
	const UEvsScreenFlowSubsystem* Flow = GetWorld() ? GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>() : nullptr;
	// 戦闘のコマンドを開いている間は、主人公だけが止まる（世界は動き続ける。DEC-175）。
	const UEvsBattleSubsystem* Battle = GetWorld() ? GetWorld()->GetSubsystem<UEvsBattleSubsystem>() : nullptr;
	return (!Flow || Flow->AllowsGameplayInput()) && !(Battle && Battle->IsCommandOpen());
}

bool AEvsPlayerController::IsMenuOpeningBlocked() const
{
	const AEvsGameMode* GameMode = GetWorld() ? GetWorld()->GetAuthGameMode<AEvsGameMode>() : nullptr;
	const UEvsScreenFlowSubsystem* Flow = GetWorld() ? GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>() : nullptr;
	return bPaperCameraBusy || (GameMode && (GameMode->IsSceneCameraAway() || GameMode->IsCinematicPlaying())) || (Flow && Flow->GetState().Screen == EEvsScreen::Flying);
}

void AEvsPlayerController::OnConfirm()
{
	if (bConfirmQueued)
	{
		return;
	}
	// 1 コマの中で決定と取消のどちらが先に届くかは決まっていない。入力の処理が終わったあとに回る刻みまで待って見分ける。
	bConfirmQueued = true;
	ConfirmFrame = GFrameCounter;
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float)
	{
		ResolveQueuedConfirm();
		return false;
	}));
}

void AEvsPlayerController::ResolveQueuedConfirm()
{
	if (!bConfirmQueued)
	{
		return;
	}
	bConfirmQueued = false;
	if (LastCancelFrame != ConfirmFrame)
	{
		RunConfirm();
	}
}

void AEvsPlayerController::RunConfirm()
{
	UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
	if (!Flow)
	{
		return;
	}
	// 題名で Enter：選んでいる行を決める（DEC-370(3)）。「はじめから」は名前の画面を通らず、すぐ遊び始める（DEC-216）。
	if (Flow->GetState().Screen == EEvsScreen::Title)
	{
		ClickChoice(Flow->GetState().TitleCursor);
		return;
	}
	// 記録の儀式は、決めるボタンで終わる。
	if (AEvsGameMode* RitualMode = GetWorld()->GetAuthGameMode<AEvsGameMode>(); RitualMode && RitualMode->IsRitualActive())
	{
		RitualMode->EndRitual();
		return;
	}
	// キーボードの号令の輪が開いていれば、Enter で指している項目を選ぶ（DEC-296）。
	if (Flow->GetState().Screen == EEvsScreen::Playing && bKeyRing)
	{
		const int32 Item = KeyRingItem;
		bRingOpen = false;
		bKeyRing = false;
		UpdateRingPause();
		ChooseRingItem(static_cast<EvsMouseInput::ERingItem>(Item));
		return;
	}
	// 遊んでいる間に会話の窓が開いていれば、Enter で窓を送る（戦闘のコマンドの窓が開いていれば、そちらが先。DEC-291）。
	if (Flow->GetState().Screen == EEvsScreen::Playing)
	{
		const UEvsBattleSubsystem* TalkBattle = GetWorld()->GetSubsystem<UEvsBattleSubsystem>();
		AEvsGameMode* TalkMode = GetWorld()->GetAuthGameMode<AEvsGameMode>();
		if (TalkMode && TalkMode->IsDialogueOpen() && !(TalkBattle && TalkBattle->IsCommandOpen()))
		{
			TalkMode->AdvanceDialogue();
			return;
		}
	}
	// 画面の中（メニュー・店・ギルド・記録・依頼）での決定の音。遊んでいる間の決定（戦闘のコマンドなど）は鳴らさない。
	if (Flow->GetState().Screen != EEvsScreen::Playing)
	{
		if (UEvsAudioSubsystem* Audio = GetGameSubsystem<UEvsAudioSubsystem>(this))
		{
			Audio->RequestCue(TEXT("MenuConfirm"));
		}
	}
	// マジックギルドの選択：いきかえらせる・きろくする（DEC-190）。
	if (Flow->GetState().Screen == EEvsScreen::GuildMenu)
	{
		if (AEvsGameMode* GuildMode = GetWorld()->GetAuthGameMode<AEvsGameMode>())
		{
			FString Message;
			GuildMode->ConfirmGuildMenu(Message);
			Notify(Message);
		}
		return;
	}
	// 記録の枠の画面：選んだ枠へ記録する／選んだ枠から始める（DEC-186）。
	if (Flow->GetState().Screen == EEvsScreen::SaveSlots)
	{
		if (AEvsGameMode* SaveMode = GetWorld()->GetAuthGameMode<AEvsGameMode>())
		{
			FString Message;
			SaveMode->ConfirmSaveSlot(Message);
			Notify(Message);
		}
		return;
	}
	// メニューの「設定」で Enter：選んだ行を使う（値を変える・キーを割り当てる・既定に戻す・題名へ戻る。DEC-186・DEC-188）。
	if (Flow->GetState().Screen == EEvsScreen::Menu && Flow->GetState().Tab == EEvsMenuTab::Settings)
	{
		ConfirmSettingsRow();
		return;
	}
	// 依頼の画面：受ける（DEC-183）。
	if (Flow->GetState().Screen == EEvsScreen::QuestOffer)
	{
		if (AEvsGameMode* QuestMode = GetWorld()->GetAuthGameMode<AEvsGameMode>())
		{
			FString Message;
			QuestMode->AcceptQuestOffer(Message);
			Notify(Message);
		}
		return;
	}
	// 店の一覧：選んでいる品を 1 つ買う（DEC-181）。
	if (Flow->GetState().Screen == EEvsScreen::Shop)
	{
		if (AEvsGameMode* ShopMode = GetWorld()->GetAuthGameMode<AEvsGameMode>())
		{
			FString Message;
			ShopMode->ConfirmAtShopCursor(Message);
			Notify(Message);
		}
		return;
	}
	// 戦闘のコマンド：選んでいるものを実行して閉じる（DEC-176）。
	if (UEvsBattleSubsystem* Battle = GetWorld()->GetSubsystem<UEvsBattleSubsystem>(); Battle && Battle->IsCommandOpen() && Flow->GetState().Screen == EEvsScreen::Playing)
	{
		AEvsGameMode* CommandMode = GetWorld()->GetAuthGameMode<AEvsGameMode>();
		FString Message;
		if (CommandMode)
		{
			CommandMode->ConfirmBattleCommand(Message);
		}
		else
		{
			Battle->CloseCommand();
		}
		Notify(Message);
		return;
	}
	// 【暫定】形だけの操作：メニューの「行動」で Enter を押すと、選んだブロックを1段変え、すぐ反映する。
	AEvsGameMode* GameMode = GetWorld()->GetAuthGameMode<AEvsGameMode>();
	UEvsBehaviorEditSubsystem* Edit = GetGameSubsystem<UEvsBehaviorEditSubsystem>(this);
	if (GameMode && Edit && IsBehaviorTabOpen())
	{
		if (Edit->IsResetRowSelected())
		{
			GameMode->ResetSelectedBehavior();	// お知らせは出さない（DEC-375）
			return;
		}
		FEvsBehaviorProgram Changed;
		FString Message;
		FString Error;
		if (Edit->ChangeSelected(Changed, Message) && !GameMode->ApplyBehaviorProgram(Changed, Error))
		{
			Edit->RevertLastEdit();	// 動いている人物は元のプログラムのまま。編集中の中身も元へ戻す
			Message = TEXT("反映できなかったので、元に戻しました：") + Error;
		}
		Notify(Message);
		return;
	}
	// 装備：選んだ人の選んだ欄を、次の候補へ付け替える。持ち物：選んだ品物を選んだ人に使う（DEC-173）。
	if (GameMode && IsMenuTabOpen(EEvsMenuTab::Equipment))
	{
		FString Message;
		GameMode->CycleEquipForSelected(Message);
		Notify(Message);
	}
	else if (UEvsPaperMapSubsystem* Maps = GetPaperMapList())
	{
		Maps->OpenAtCursor();	// 選んだ地図を開く（DEC-451）
	}
	else if (GameMode && IsMenuTabOpen(EEvsMenuTab::Items))
	{
		FString Message;
		GameMode->UseSelectedItem(Message);
		Notify(Message);
	}
}

void AEvsPlayerController::OnContinue()
{
	UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
	if (Flow && Flow->GetState().Screen == EEvsScreen::Playing)
	{
		// 遊んでいる間の C は、戦闘のコマンドを開閉する（DEC-176）。
		if (UEvsBattleSubsystem* Battle = GetWorld()->GetSubsystem<UEvsBattleSubsystem>())
		{
			Battle->ToggleCommand();
		}
		return;
	}
	if (!Flow || Flow->GetState().Screen != EEvsScreen::Title)
	{
		return;
	}
	FString Message;
	Flow->ContinueGame(Message);
	Notify(Message);
}

bool AEvsPlayerController::TrySkipScript()
{
	const UEvsScreenFlowSubsystem* Flow = GetWorld() ? GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>() : nullptr;
	AEvsGameMode* GameMode = GetWorld() ? GetWorld()->GetAuthGameMode<AEvsGameMode>() : nullptr;
	return Flow && Flow->GetState().Screen == EEvsScreen::Playing && GameMode && GameMode->SkipScript();
}

void AEvsPlayerController::OnMenu()
{
	UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
	if (!Flow)
	{
		return;
	}
	LastCancelFrame = GFrameCounter;
	if (TrySkipScript())
	{
		return;
	}
	// 遊んでいる間の Esc・Tab：号令の輪や指している途中なら、メニューを開かずにやめる。
	// Ctrl を押したまま選んでいる途中なら、選びを消す（DEC-296）。
	if (Flow->GetState().Screen == EEvsScreen::Playing)
	{
		if (bRingOpen || PointMode != EvsMouseInput::EPointMode::None)
		{
			CloseRingAndPoint();
			Notify(TEXT("号令をやめた"));
			return;
		}
		if (bKeySelecting)
		{
			PadKept.Reset();
			PadCandidate = 0;
			SelectedPersons.Reset();
			Notify(TEXT("選びを消した"));
			return;
		}
	}
	// 開けない間は、音も知らせも出さずに何もしない。閉じる側は止めない。
	if ((Flow->GetState().Screen == EEvsScreen::Playing || Flow->GetState().Screen == EEvsScreen::Flying) && IsMenuOpeningBlocked())
	{
		return;
	}
	// メニューを開くときは決定、画面を閉じる・戻るときは取り消しの音。
	if (UEvsAudioSubsystem* Audio = GetGameSubsystem<UEvsAudioSubsystem>(this))
	{
		Audio->RequestCue(Flow->GetState().Screen == EEvsScreen::Playing ? TEXT("MenuConfirm") : TEXT("MenuCancel"));
	}
	if (Flow->GetState().Screen == EEvsScreen::Menu)
	{
		// 巻物で覚えさせる人を選んでいる間は、閉じずに選びをやめる（DEC-224）。
		const UEvsPartySubsystem* ScrollParty = GetGameSubsystem<UEvsPartySubsystem>(this);
		if (ScrollParty && !ScrollParty->GetScrollTarget().IsNone() && IsMenuTabOpen(EEvsMenuTab::Items))
		{
			EndScrollTarget();
			Notify(TEXT("まきものを使うのをやめました"));
			return;
		}
		EndScrollTarget();
		Flow->CloseMenu();
	}
	else if (Flow->GetState().Screen == EEvsScreen::Shop)
	{
		Flow->CloseShop();	// 店の一覧を出る（DEC-181）
	}
	else if (Flow->GetState().Screen == EEvsScreen::SaveSlots)
	{
		Flow->CloseSaveSlots();	// 記録の枠の画面を閉じる（DEC-186）
	}
	else if (Flow->GetState().Screen == EEvsScreen::GuildMenu)
	{
		Flow->CloseGuildMenu();	// ギルドを出る（DEC-190）
	}
	else if (Flow->GetState().Screen == EEvsScreen::QuestOffer)
	{
		// 依頼を断る（DEC-183）。
		if (AEvsGameMode* QuestMode = GetWorld()->GetAuthGameMode<AEvsGameMode>())
		{
			FString Message;
			QuestMode->DeclineQuestOffer(Message);
			Notify(Message);
		}
	}
	else
	{
		if (UEvsBattleSubsystem* Battle = GetWorld()->GetSubsystem<UEvsBattleSubsystem>())
		{
			Battle->CloseCommand();
		}
		Flow->OpenMenu(EEvsMenuTab::Party);
	}
}

bool AEvsPlayerController::IsBehaviorTabOpen() const
{
	const UEvsScreenFlowSubsystem* Flow = GetWorld() ? GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>() : nullptr;
	return Flow && Flow->GetState().Screen == EEvsScreen::Menu && Flow->GetState().Tab == EEvsMenuTab::Behavior;
}

void AEvsPlayerController::OnCursorUp()
{
	// 遊んでいる間：キーボードの号令の輪を回す・Ctrl を押したまま仲間を選ぶ（DEC-296）。
	if (HandleKeyArrow(static_cast<uint8>(EvsPadInput::EPadDir::Up)))
	{
		return;
	}
	// メニューの「設定」：行を選ぶ（DEC-188）。
	if (UEvsScreenFlowSubsystem* SettingsFlow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>(); SettingsFlow && SettingsFlow->MoveSettingsCursor(-1))
	{
		return;
	}
	UEvsBehaviorEditSubsystem* Edit = GetGameSubsystem<UEvsBehaviorEditSubsystem>(this);
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	UEvsBattleSubsystem* Battle = GetWorld()->GetSubsystem<UEvsBattleSubsystem>();
	UEvsScreenFlowSubsystem* ShopFlow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
	const AEvsGameMode* ShopMode = GetWorld()->GetAuthGameMode<AEvsGameMode>();
	if (ShopFlow && ShopMode && ShopFlow->GetState().Screen == EEvsScreen::Shop)
	{
		ShopFlow->MoveShopCursor(-1, ShopMode->GetShopListCount());
	}
	else if (ShopFlow && ShopFlow->GetState().Screen == EEvsScreen::Title)
	{
		ShopFlow->MoveTitleCursor(-1);
	}
	else if (ShopFlow && ShopFlow->GetState().Screen == EEvsScreen::SaveSlots)
	{
		ShopFlow->MoveSlotCursor(-1);
	}
	else if (ShopFlow && ShopFlow->GetState().Screen == EEvsScreen::GuildMenu)
	{
		ShopFlow->MoveGuildCursor(-1);
	}
	else if (Battle && Battle->IsBallListOpen() && !IsMenuOpen())
	{
		Battle->MoveBallCursor(-1, ShopMode ? ShopMode->GetOwnedBalls().Num() : 0);
	}
	else if (Battle && Battle->IsCommandOpen() && !IsMenuOpen())
	{
		Battle->MoveCommandCursor(-1);
	}
	else if (Edit && IsBehaviorTabOpen())
	{
		Edit->MoveCursor(-1);
	}
	else if (Party && (IsPartyTabOpen() || IsMenuTabOpen(EEvsMenuTab::Equipment)))
	{
		Party->MoveSelection(-1);
	}
	else if (Party && IsScrollTargeting())
	{
		Party->MoveSelection(-1);	// 巻物を覚えさせる人を選ぶ（DEC-224）
	}
	else if (Party && IsMenuTabOpen(EEvsMenuTab::Items))
	{
		EvsMenuGrid::MoveItemCursor(GetGameInstance(), -1);
	}
	else if (UEvsPaperMapSubsystem* Maps = GetPaperMapList())
	{
		Maps->MoveListCursor(-1);
	}
}

void AEvsPlayerController::OnCursorDown()
{
	// 遊んでいる間：キーボードの号令の輪を回す・Ctrl を押したまま仲間を選ぶ（DEC-296）。
	if (HandleKeyArrow(static_cast<uint8>(EvsPadInput::EPadDir::Down)))
	{
		return;
	}
	// メニューの「設定」：行を選ぶ（DEC-188）。
	if (UEvsScreenFlowSubsystem* SettingsFlow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>(); SettingsFlow && SettingsFlow->MoveSettingsCursor(1))
	{
		return;
	}
	UEvsBehaviorEditSubsystem* Edit = GetGameSubsystem<UEvsBehaviorEditSubsystem>(this);
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	UEvsBattleSubsystem* Battle = GetWorld()->GetSubsystem<UEvsBattleSubsystem>();
	UEvsScreenFlowSubsystem* ShopFlow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
	const AEvsGameMode* ShopMode = GetWorld()->GetAuthGameMode<AEvsGameMode>();
	if (ShopFlow && ShopMode && ShopFlow->GetState().Screen == EEvsScreen::Shop)
	{
		ShopFlow->MoveShopCursor(1, ShopMode->GetShopListCount());
	}
	else if (ShopFlow && ShopFlow->GetState().Screen == EEvsScreen::Title)
	{
		ShopFlow->MoveTitleCursor(1);
	}
	else if (ShopFlow && ShopFlow->GetState().Screen == EEvsScreen::SaveSlots)
	{
		ShopFlow->MoveSlotCursor(1);
	}
	else if (ShopFlow && ShopFlow->GetState().Screen == EEvsScreen::GuildMenu)
	{
		ShopFlow->MoveGuildCursor(1);
	}
	else if (Battle && Battle->IsBallListOpen() && !IsMenuOpen())
	{
		Battle->MoveBallCursor(1, ShopMode ? ShopMode->GetOwnedBalls().Num() : 0);
	}
	else if (Battle && Battle->IsCommandOpen() && !IsMenuOpen())
	{
		Battle->MoveCommandCursor(1);
	}
	else if (Edit && IsBehaviorTabOpen())
	{
		Edit->MoveCursor(1);
	}
	else if (Party && (IsPartyTabOpen() || IsMenuTabOpen(EEvsMenuTab::Equipment)))
	{
		Party->MoveSelection(1);
	}
	else if (Party && IsScrollTargeting())
	{
		Party->MoveSelection(1);
	}
	else if (Party && IsMenuTabOpen(EEvsMenuTab::Items))
	{
		EvsMenuGrid::MoveItemCursor(GetGameInstance(), 1);
	}
	else if (UEvsPaperMapSubsystem* Maps = GetPaperMapList())
	{
		Maps->MoveListCursor(1);
	}
}

void AEvsPlayerController::OnTabNext()
{
	// 遊んでいる間：キーボードの号令の輪を回す・Ctrl を押したまま仲間を選ぶ（DEC-296）。
	if (HandleKeyArrow(static_cast<uint8>(EvsPadInput::EPadDir::Right)))
	{
		return;
	}
	if (UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>())
	{
		// 設定の行を選んでいれば、→ で値を変える（DEC-188）。
		if (Flow->GetState().Screen == EEvsScreen::Menu && Flow->GetState().Tab == EEvsMenuTab::Settings && Flow->GetState().SettingsCursor >= 0)
		{
			if (UEvsSettingsSubsystem* Settings = GetGameSubsystem<UEvsSettingsSubsystem>(this))
			{
				FEvsSettings Changed = Settings->Get();
				if (EvsSettings::Step(Changed, Flow->GetState().SettingsCursor, 1))
				{
					Settings->Set(Changed);
				}
			}
			return;
		}
		// 遊んでいる間の ←→：雇い場で雇うときの値段の段を選ぶ（原作どおり。【仮】キー）。
		if (Flow->GetState().Screen == EEvsScreen::Playing && !IsCommandWindowOpen())
		{
			CycleRecruitTierByKey(1);
			return;
		}
		// 店の一覧では ←→ で「かう」と「うる」を切り替える（DEC-184）。
		if (!Flow->ToggleShopSelling())
		{
			Flow->CycleTab(1);
			EndScrollTarget();
		}
	}
}

void AEvsPlayerController::OnTabPrev()
{
	// 遊んでいる間：キーボードの号令の輪を回す・Ctrl を押したまま仲間を選ぶ（DEC-296）。
	if (HandleKeyArrow(static_cast<uint8>(EvsPadInput::EPadDir::Left)))
	{
		return;
	}
	if (UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>())
	{
		if (Flow->GetState().Screen == EEvsScreen::Menu && Flow->GetState().Tab == EEvsMenuTab::Settings && Flow->GetState().SettingsCursor >= 0)
		{
			if (UEvsSettingsSubsystem* Settings = GetGameSubsystem<UEvsSettingsSubsystem>(this))
			{
				FEvsSettings Changed = Settings->Get();
				if (EvsSettings::Step(Changed, Flow->GetState().SettingsCursor, -1))
				{
					Settings->Set(Changed);
				}
			}
			return;
		}
		if (Flow->GetState().Screen == EEvsScreen::Playing && !IsCommandWindowOpen())
		{
			CycleRecruitTierByKey(-1);
			return;
		}
		if (!Flow->ToggleShopSelling())
		{
			Flow->CycleTab(-1);
			EndScrollTarget();
		}
	}
}

void AEvsPlayerController::CycleRecruitTierByKey(int32 Direction)
{
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	if (!Party || !Master)
	{
		return;
	}
	Party->CycleRecruitTier(Direction, EvsGrowth::HireRanks(Master->Get().Growth));
	if (const FEvsMercRankDef* Tier = EvsGrowth::RankDef(Master->Get().Growth, Party->GetRecruitTier()))
	{
		Notify(FString::Printf(TEXT("雇うときの値段の段：%s（%d）"), *Tier->Name, Tier->HirePrice));
	}
}

