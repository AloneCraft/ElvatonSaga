// 操作役：確認用の画面・開発用の地図・行動の編集。
#include "EvsGameFrameworkInternal.h"

using namespace EvsGameInternal;

void AEvsPlayerController::OnReviewToggle()
{
	if (!EvsReviewChecks::IsEnabled())
	{
		return;
	}
	DevMap.bOpen = false;	// 同時には開かない
	Review.Toggle();
}

void AEvsPlayerController::OnDevMapToggle()
{
	if (!EvsReviewChecks::IsEnabled())
	{
		return;
	}
	if (!DevMap.bOpen)
	{
		Review.bOpen = false;	// 同時には開かない
		DevMap.Index = 0;
		DevPreview.Index = -1;
	}
	DevMap.Toggle();
}

void AEvsPlayerController::HandleDevMapClick(const FVector2D& At, float ViewW)
{
	AEvsGameMode* GameMode = GetWorld() ? GetWorld()->GetAuthGameMode<AEvsGameMode>() : nullptr;
	if (!GameMode)
	{
		return;
	}
	const TArray<EvsTravel::FTownSite>& Towns = GameMode->GetTravelTowns();
	if (Towns.Num() == 0)
	{
		return;
	}
	const FVector2D MapOrigin = EvsDevMapLayout::MapOrigin(ViewW);
	const EvsDevMapLayout::FBounds Bounds = EvsDevMapLayout::BoundsOf(Towns);
	// 近い点（18 ピクセル以内）を選ぶ。
	int32 Best = INDEX_NONE;
	double BestDist2 = 18.0 * 18.0;
	for (int32 Index = 0; Index < Towns.Num(); ++Index)
	{
		const double Dist2 = FVector2D::DistSquared(EvsDevMapLayout::ToMap(Towns[Index].Center, Bounds, MapOrigin), At);
		if (Dist2 < BestDist2)
		{
			BestDist2 = Dist2;
			Best = Index;
		}
	}
	if (Best == INDEX_NONE)
	{
		return;
	}
	if (Best == DevMap.Index)
	{
		FlyToDevMapTown();	// 選んでいる点をもう一度押すと飛ぶ
	}
	else
	{
		DevMap.Index = Best;
	}
}

bool AEvsPlayerController::HandleDevUiClick()
{
	if (!EvsReviewChecks::IsEnabled())
	{
		return false;
	}
	const UGameViewportClient* Viewport = GetWorld() ? GetWorld()->GetGameViewport() : nullptr;
	const FIntPoint Size = Viewport && Viewport->Viewport ? Viewport->Viewport->GetSizeXY() : FIntPoint(1920, 1080);
	const float Scale = FMath::Max(GetDefault<UUserInterfaceSettings>()->GetDPIScaleBasedOnSize(Size), 0.01f);
	const FVector2D View(Size.X / Scale, Size.Y / Scale);
	FVector2D At = FVector2D::ZeroVector;
	GetPointer(At);
	At /= Scale;
	const EEvsDevUiCommand Command = EvsDevUiLayout::HitTest(Review.bOpen, DevMap.bOpen, View, At);
	if (Command != EEvsDevUiCommand::None)
	{
		RunDevUiCommand(Command);
		return true;
	}
	if (DevMap.bOpen)
	{
		HandleDevMapClick(At, View.X);
		return true;	// 地図が開いている間は、左クリックで歩かない
	}
	return false;
}

void AEvsPlayerController::RunDevUiCommand(EEvsDevUiCommand Command)
{
	if (!EvsReviewChecks::IsEnabled())
	{
		return;
	}
	switch (Command)
	{
	case EEvsDevUiCommand::OpenReview:
		DevMap.bOpen = false;
		Review.bOpen = true;
		break;
	case EEvsDevUiCommand::OpenMap:
		Review.bOpen = false;
		DevMap.bOpen = true;
		DevMap.Index = 0;
		DevPreview.Index = -1;	// 開くたびに、いまの位置から下見を作り直す
		break;
	case EEvsDevUiCommand::Prev:
		OnReviewMove(-1);
		break;
	case EEvsDevUiCommand::Next:
		OnReviewMove(1);
		break;
	case EEvsDevUiCommand::Ok:
		OnReviewAnswer(EEvsReviewAnswer::Ok);	// 地図が開いているときは、飛ぶ
		break;
	case EEvsDevUiCommand::Ng:
		OnReviewAnswer(EEvsReviewAnswer::Ng);
		break;
	case EEvsDevUiCommand::Unsure:
		OnReviewAnswer(EEvsReviewAnswer::Unsure);
		break;
	case EEvsDevUiCommand::Close:
		Review.bOpen = false;
		DevMap.bOpen = false;
		break;
	default:
		break;
	}
}

bool AEvsPlayerController::HandleDevUiPadKey(const FInputKeyEventArgs& Params)
{
	if (!EvsReviewChecks::IsEnabled())
	{
		return false;
	}
	const bool bPressed = Params.Event == IE_Pressed;
	if (Params.Key == EKeys::Gamepad_Special_Left)
	{
		// 戻るボタン：閉じている → ミニマップ → 窓での確認 → 閉じる、と順に切り替える。
		if (bPressed)
		{
			RunDevUiCommand(DevMap.bOpen ? EEvsDevUiCommand::OpenReview : (Review.bOpen ? EEvsDevUiCommand::Close : EEvsDevUiCommand::OpenMap));
		}
		return true;
	}
	if (!Review.bOpen && !DevMap.bOpen)
	{
		return false;
	}
	// 開いている間は、十字キーの左右・A・X・Y・B をこのメニューが使う。
	EEvsDevUiCommand Command = EEvsDevUiCommand::None;
	if (Params.Key == EKeys::Gamepad_DPad_Left)
	{
		Command = EEvsDevUiCommand::Prev;
	}
	else if (Params.Key == EKeys::Gamepad_DPad_Right)
	{
		Command = EEvsDevUiCommand::Next;
	}
	else if (Params.Key == EKeys::Gamepad_FaceButton_Bottom)
	{
		Command = EEvsDevUiCommand::Ok;
	}
	else if (Params.Key == EKeys::Gamepad_FaceButton_Left)
	{
		Command = EEvsDevUiCommand::Ng;
	}
	else if (Params.Key == EKeys::Gamepad_FaceButton_Top)
	{
		Command = EEvsDevUiCommand::Unsure;
	}
	else if (Params.Key == EKeys::Gamepad_FaceButton_Right)
	{
		Command = EEvsDevUiCommand::Close;
	}
	if (Command == EEvsDevUiCommand::None)
	{
		return false;
	}
	if (bPressed)
	{
		RunDevUiCommand(Command);
	}
	return true;
}

const FEvsDevMapPreview& AEvsPlayerController::GetDevMapPreview() const
{
	const AEvsGameMode* GameMode = GetWorld() ? GetWorld()->GetAuthGameMode<AEvsGameMode>() : nullptr;
	if (!GameMode || !GameMode->GetTravelTowns().IsValidIndex(DevMap.Index))
	{
		DevPreview.Index = -1;
		return DevPreview;
	}
	if (DevPreview.Index != DevMap.Index)
	{
		DevPreview.Index = DevMap.Index;
		GameMode->PlanFlightAt(GameMode->GetLandingM(GameMode->GetTravelTowns()[DevMap.Index]), DevPreview.Plan, DevPreview.GroundZ);
	}
	return DevPreview;
}

void AEvsPlayerController::FlyToDevMapTown()
{
	AEvsGameMode* GameMode = GetWorld() ? GetWorld()->GetAuthGameMode<AEvsGameMode>() : nullptr;
	if (!GameMode || !GameMode->GetTravelTowns().IsValidIndex(DevMap.Index))
	{
		Notify(TEXT("行き先の町が無い"));
		return;
	}
	const EvsTravel::FTownSite& Town = GameMode->GetTravelTowns()[DevMap.Index];
	const FVector PlayerCm = GetPawn() ? GetPawn()->GetActorLocation() : FVector::ZeroVector;
	const double DistanceM = FVector2D::Distance(FVector2D(PlayerCm.X, PlayerCm.Y) * 0.01, Town.Center);
	if (!GameMode->FlyToPlace(GameMode->GetLandingM(Town)))
	{
		Notify(FString::Printf(TEXT("風の笛（テスト）：「%s」へは いま飛べない"), *Town.Name));
		return;
	}
	DevMap.bOpen = false;
	// 進む速さに、上がる・降りるの分を足した、およその秒数。
	const double Seconds = EvsTravel::FlightSec;
	Notify(FString::Printf(TEXT("風の笛（テスト）：「%s」へ 飛んでいく（約 %.1f km、%d 秒）"), *Town.Name, DistanceM / 1000.0, FMath::RoundToInt(Seconds)));
}

void AEvsPlayerController::OnReviewMove(int32 Delta)
{
	if (DevMap.bOpen && EvsReviewChecks::IsEnabled())
	{
		if (AEvsGameMode* GameMode = GetWorld() ? GetWorld()->GetAuthGameMode<AEvsGameMode>() : nullptr)
		{
			DevMap.Move(Delta, GameMode->GetTravelTowns().Num());
		}
		return;
	}
	if (Review.bOpen && EvsReviewChecks::IsEnabled())
	{
		Review.Move(Delta);
	}
}

void AEvsPlayerController::OnReviewAnswer(EEvsReviewAnswer Answer)
{
	if (DevMap.bOpen && EvsReviewChecks::IsEnabled())
	{
		// ミニマップが開いているときは、F7 で行き先へ飛ぶ（ほかの答えは使わない）。
		if (Answer == EEvsReviewAnswer::Ok)
		{
			FlyToDevMapTown();
		}
		return;
	}
	if (!Review.bOpen || !EvsReviewChecks::IsEnabled())
	{
		return;
	}
	Review.SetAnswer(Answer);
	const bool bSaved = EvsReviewChecks::SaveAnswers(EvsReviewChecks::DefaultAnswersPath(), Review.Answers);
	Notify(bSaved ? FString::Printf(TEXT("%s の答えを保存しました"), Review.Current().Id) : TEXT("答えを書けませんでした（Work/Review を確かめてください）"));
}

void AEvsPlayerController::OnProgramPrev()
{
	UEvsBehaviorEditSubsystem* Edit = GetGameSubsystem<UEvsBehaviorEditSubsystem>(this);
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	if (Edit && IsBehaviorTabOpen())
	{
		Edit->CycleProgram(-1);
	}
	else if (Party && IsMenuTabOpen(EEvsMenuTab::Equipment))
	{
		Party->CycleEquipSlot(-1);
	}
}

void AEvsPlayerController::OnProgramNext()
{
	UEvsBehaviorEditSubsystem* Edit = GetGameSubsystem<UEvsBehaviorEditSubsystem>(this);
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	if (Edit && IsBehaviorTabOpen())
	{
		Edit->CycleProgram(1);
	}
	else if (Party && IsMenuTabOpen(EEvsMenuTab::Equipment))
	{
		Party->CycleEquipSlot(1);
	}
}

void AEvsPlayerController::ReportBehaviorEdit(bool bChanged, const FEvsBehaviorProgram& Changed, const FString& Message)
{
	FString Text = Message;
	if (bChanged)
	{
		AEvsGameMode* GameMode = GetWorld()->GetAuthGameMode<AEvsGameMode>();
		FString Error;
		if (GameMode && !GameMode->ApplyBehaviorProgram(Changed, Error))
		{
			// 動いている人物は元のプログラムのまま。編集中の中身も元へ戻す（見えている一覧と、動いているものを食い違わせない）。
			if (UEvsBehaviorEditSubsystem* Edit = GetGameSubsystem<UEvsBehaviorEditSubsystem>(this))
			{
				Edit->RevertLastEdit();
			}
			Text = TEXT("反映できなかったので、元に戻しました：") + Error;
		}
	}
	else if (Text.IsEmpty())
	{
		Text = TEXT("変えられませんでした");
	}
	Notify(Text);
}

bool AEvsPlayerController::HandleBehaviorPadKey(const FInputKeyEventArgs& Params)
{
	using EAct = EvsPadInput::EBehaviorPadAct;
	const EAct Act = EvsPadInput::ResolveBehaviorKey(Params.Key);
	if (Act == EAct::None || !IsBehaviorTabOpen())
	{
		return false;
	}
	if (Params.Event == IE_Pressed)
	{
		switch (Act)
		{
		case EAct::Add: OnBehaviorAddAction(); break;
		case EAct::AddIf: OnBehaviorAddIf(); break;
		case EAct::Remove: OnBehaviorRemove(); break;
		case EAct::Indent: OnBehaviorIndent(); break;
		case EAct::Outdent: OnBehaviorOutdent(); break;
		default: OnBehaviorCycleCondition(); break;
		}
	}
	return true;	// 押す・放すとも渡さない（調べる・カメラ・仲間を選ぶが一緒に動かないように）
}

void AEvsPlayerController::OnBehaviorAddAction()
{
	UEvsBehaviorEditSubsystem* Edit = GetGameSubsystem<UEvsBehaviorEditSubsystem>(this);
	if (Edit && IsBehaviorTabOpen())
	{
		FEvsBehaviorProgram Changed;
		FString Message;
		const bool bChanged = Edit->AddAfterSelected(EEvsBlockKind::Action, Changed, Message);
		ReportBehaviorEdit(bChanged, Changed, Message);
	}
}

void AEvsPlayerController::OnBehaviorAddIf()
{
	UEvsBehaviorEditSubsystem* Edit = GetGameSubsystem<UEvsBehaviorEditSubsystem>(this);
	if (Edit && IsBehaviorTabOpen())
	{
		FEvsBehaviorProgram Changed;
		FString Message;
		const bool bChanged = Edit->AddAfterSelected(EEvsBlockKind::If, Changed, Message);
		ReportBehaviorEdit(bChanged, Changed, Message);
	}
}

void AEvsPlayerController::OnBehaviorUndo()
{
	AEvsGameMode* GameMode = GetWorld()->GetAuthGameMode<AEvsGameMode>();
	if (GameMode && IsCtrlDown() && IsBehaviorTabOpen())
	{
		GameMode->UndoBehaviorEdit();	// お知らせは出さない（DEC-375）
	}
}

void AEvsPlayerController::OnBehaviorRemove()
{
	// 設定の項目で値かキーの行を選んでいれば、その行だけを既定へ戻す（Delete）。
	if (UEvsScreenFlowSubsystem* SettingsFlow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
		SettingsFlow && SettingsFlow->GetState().Screen == EEvsScreen::Menu && SettingsFlow->GetState().Tab == EEvsMenuTab::Settings)
	{
		const int32 Row = SettingsFlow->GetState().SettingsCursor;
		if (UEvsSettingsSubsystem* Settings = GetGameSubsystem<UEvsSettingsSubsystem>(this); Settings && Row >= 0 && Row < EvsSettings::ResetRow())
		{
			FEvsSettings Changed = Settings->Get();
			if (EvsSettings::ResetItem(Changed, Row))
			{
				Settings->Set(Changed);
				Notify(FString::Printf(TEXT("「%s」を既定に戻しました"), *EvsSettings::RowLabel(Row)));
			}
			else
			{
				Notify(FString::Printf(TEXT("「%s」は、もう既定です"), *EvsSettings::RowLabel(Row)));
			}
		}
		return;
	}
	UEvsBehaviorEditSubsystem* Edit = GetGameSubsystem<UEvsBehaviorEditSubsystem>(this);
	if (Edit && IsBehaviorTabOpen())
	{
		FEvsBehaviorProgram Changed;
		FString Message;
		const bool bChanged = Edit->RemoveSelected(Changed, Message);
		ReportBehaviorEdit(bChanged, Changed, Message);
	}
}

void AEvsPlayerController::OnBehaviorMoveUp()
{
	UEvsBehaviorEditSubsystem* Edit = GetGameSubsystem<UEvsBehaviorEditSubsystem>(this);
	if (Edit && IsBehaviorTabOpen())
	{
		FEvsBehaviorProgram Changed;
		FString Message;
		const bool bChanged = Edit->MoveSelected(-1, Changed, Message);
		ReportBehaviorEdit(bChanged, Changed, Message);
	}
}

void AEvsPlayerController::OnBehaviorMoveDown()
{
	UEvsBehaviorEditSubsystem* Edit = GetGameSubsystem<UEvsBehaviorEditSubsystem>(this);
	if (Edit && IsBehaviorTabOpen())
	{
		FEvsBehaviorProgram Changed;
		FString Message;
		const bool bChanged = Edit->MoveSelected(1, Changed, Message);
		ReportBehaviorEdit(bChanged, Changed, Message);
	}
}

void AEvsPlayerController::OnBehaviorCycleCondition()
{
	UEvsBehaviorEditSubsystem* Edit = GetGameSubsystem<UEvsBehaviorEditSubsystem>(this);
	if (Edit && IsBehaviorTabOpen())
	{
		FEvsBehaviorProgram Changed;
		FString Message;
		const bool bChanged = Edit->CycleSelectedCondition(Changed, Message);
		ReportBehaviorEdit(bChanged, Changed, Message);
	}
}

void AEvsPlayerController::OnBehaviorIndent()
{
	UEvsBehaviorEditSubsystem* Edit = GetGameSubsystem<UEvsBehaviorEditSubsystem>(this);
	if (Edit && IsBehaviorTabOpen())
	{
		FEvsBehaviorProgram Changed;
		FString Message;
		const bool bChanged = Edit->IndentSelected(Changed, Message);
		ReportBehaviorEdit(bChanged, Changed, Message);
	}
}

void AEvsPlayerController::OnBehaviorOutdent()
{
	UEvsBehaviorEditSubsystem* Edit = GetGameSubsystem<UEvsBehaviorEditSubsystem>(this);
	if (Edit && IsBehaviorTabOpen())
	{
		FEvsBehaviorProgram Changed;
		FString Message;
		const bool bChanged = Edit->OutdentSelected(Changed, Message);
		ReportBehaviorEdit(bChanged, Changed, Message);
	}
}

void AEvsPlayerController::OnBehaviorMakePersonal()
{
	AEvsGameMode* GameMode = GetWorld()->GetAuthGameMode<AEvsGameMode>();
	if (GameMode && IsBehaviorTabOpen())
	{
		FString Message;
		GameMode->MakePersonalBehaviorForSelected(Message);
		Notify(Message);
	}
}

void AEvsPlayerController::OnBehaviorClearPersonal()
{
	AEvsGameMode* GameMode = GetWorld()->GetAuthGameMode<AEvsGameMode>();
	if (GameMode && IsBehaviorTabOpen())
	{
		FString Message;
		GameMode->ClearPersonalBehaviorForSelected(Message);
		Notify(Message);
	}
}

void AEvsPlayerController::SyncBehaviorTarget()
{
	UEvsBehaviorEditSubsystem* Edit = GetGameSubsystem<UEvsBehaviorEditSubsystem>(this);
	const UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	if (!Edit || !Party)
	{
		return;
	}
	if (!IsBehaviorTabOpen())
	{
		Edit->ForgetFollowed();	// 次に開いたとき、そのときの選びを引き継ぎ直す
		return;
	}
	// 人か、その人が使うプログラムが変わったときだけ選び直す（[ ] で手で切り替えた選びは、そのまま残る）。
	const int32 PersonId = Party->GetSelectedPersonId();
	if (PersonId != Edit->GetFollowedPerson() || Edit->ProgramNameOfPerson(PersonId) != Edit->GetFollowedProgram())
	{
		Edit->FollowPerson(PersonId);
	}
}
