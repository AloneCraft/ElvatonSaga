// 操作役：入力の登録と、画面の行の選び。
#include "EvsGameFrameworkInternal.h"
#include "EvsPaperMapSubsystem.h"

using namespace EvsGameInternal;

// ================= AEvsPlayerController =================

namespace
{
	// 右スティックでカメラを回す速さ（スティックを端まで倒したときの 1 秒あたりの量。設定の「カメラの速さ」がさらに掛かる）。【仮】
	constexpr double PadLookDegreesPerSecond = 40.0;
	// LB・RB で寄り引きする速さ（押している間の 1 秒あたり。ホイール 1 目盛りが 1。ZoomInput が 1 あたり 150cm 動かす）。【仮】
	constexpr double PadZoomNotchesPerSecond = 5.0;
}

namespace
{
	// スティックの遊び（仕様書 15.03.02、利用者の決定 2026-12-06「固定にする」）：倒した量が 2 割までは動かない、丸い遊び。
	UInputModifierDeadZone* MakeStickDeadZone(UObject* Outer)
	{
		UInputModifierDeadZone* DeadZone = NewObject<UInputModifierDeadZone>(Outer);
		DeadZone->LowerThreshold = EvsInput::StickDeadZone;
		DeadZone->Type = EDeadZoneType::Radial;
		return DeadZone;
	}
}

AEvsPlayerController::AEvsPlayerController()
{
	bShowMouseCursor = false;
}

void AEvsPlayerController::EnsureInputObjects()
{
	if (MappingContext)
	{
		return;
	}
	auto MakeAction = [this](const TCHAR* Name, EInputActionValueType Type, bool bWhenPaused)
	{
		UInputAction* Action = NewObject<UInputAction>(this, Name);
		Action->ValueType = Type;
		Action->bTriggerWhenPaused = bWhenPaused;
		return Action;
	};
	MoveAction = MakeAction(TEXT("IA_Move"), EInputActionValueType::Axis2D, false);
	// 歩く：割り当てた複数のキーの値を足し合わせる（仕様書 15.01.03、DEC：反対向きは打ち消し合い、W と D で斜め）。
	// エンジンの既定（いちばん大きい値だけを使う）のままだと、W と S を一緒に押しても片方だけが効き、斜めにも歩けない。
	MoveAction->AccumulationBehavior = EInputActionAccumulationBehavior::Cumulative;
	LookAction = MakeAction(TEXT("IA_Look"), EInputActionValueType::Axis2D, true);
	ZoomAction = MakeAction(TEXT("IA_Zoom"), EInputActionValueType::Axis1D, true);
	CameraResetAction = MakeAction(TEXT("IA_CameraReset"), EInputActionValueType::Boolean, false);
	InteractAction = MakeAction(TEXT("IA_Interact"), EInputActionValueType::Boolean, true);
	PauseAction = MakeAction(TEXT("IA_Pause"), EInputActionValueType::Boolean, true);
	// 号令・持ち物の表示は、一時停止の間も出せる（決定記録 DEC-037）。
	OrderFollowAction = MakeAction(TEXT("IA_OrderFollow"), EInputActionValueType::Boolean, true);
	OrderAttackAction = MakeAction(TEXT("IA_OrderAttack"), EInputActionValueType::Boolean, true);
	OrderHoldAction = MakeAction(TEXT("IA_OrderHold"), EInputActionValueType::Boolean, true);
	OrderGoHereAction = MakeAction(TEXT("IA_OrderGoHere"), EInputActionValueType::Boolean, true);
	OrderAttackThisAction = MakeAction(TEXT("IA_OrderAttackThis"), EInputActionValueType::Boolean, true);
	InventoryAction = MakeAction(TEXT("IA_Inventory"), EInputActionValueType::Boolean, true);
	// 題名とメニューの操作。ゲームを止めている間に使うので、止まっていても受ける。
	ConfirmAction = MakeAction(TEXT("IA_Confirm"), EInputActionValueType::Boolean, true);
	ContinueAction = MakeAction(TEXT("IA_Continue"), EInputActionValueType::Boolean, true);
	MenuAction = MakeAction(TEXT("IA_Menu"), EInputActionValueType::Boolean, true);
	TabNextAction = MakeAction(TEXT("IA_TabNext"), EInputActionValueType::Boolean, true);
	TabPrevAction = MakeAction(TEXT("IA_TabPrev"), EInputActionValueType::Boolean, true);
	CursorUpAction = MakeAction(TEXT("IA_CursorUp"), EInputActionValueType::Boolean, true);
	CursorDownAction = MakeAction(TEXT("IA_CursorDown"), EInputActionValueType::Boolean, true);
	ProgramPrevAction = MakeAction(TEXT("IA_ProgramPrev"), EInputActionValueType::Boolean, true);
	ProgramNextAction = MakeAction(TEXT("IA_ProgramNext"), EInputActionValueType::Boolean, true);
	ReviewToggleAction = MakeAction(TEXT("IA_ReviewToggle"), EInputActionValueType::Boolean, true);
	DevMapToggleAction = MakeAction(TEXT("IA_DevMapToggle"), EInputActionValueType::Boolean, true);
	ReviewPrevAction = MakeAction(TEXT("IA_ReviewPrev"), EInputActionValueType::Boolean, true);
	ReviewNextAction = MakeAction(TEXT("IA_ReviewNext"), EInputActionValueType::Boolean, true);
	ReviewOkAction = MakeAction(TEXT("IA_ReviewOk"), EInputActionValueType::Boolean, true);
	ReviewNgAction = MakeAction(TEXT("IA_ReviewNg"), EInputActionValueType::Boolean, true);
	ReviewUnsureAction = MakeAction(TEXT("IA_ReviewUnsure"), EInputActionValueType::Boolean, true);
	// 行動ブロックの編集。ゲームを止めている間に使うので、止まっていても受ける。
	BehaviorAddActionAction = MakeAction(TEXT("IA_BehaviorAddAction"), EInputActionValueType::Boolean, true);
	BehaviorAddIfAction = MakeAction(TEXT("IA_BehaviorAddIf"), EInputActionValueType::Boolean, true);
	BehaviorRemoveAction = MakeAction(TEXT("IA_BehaviorRemove"), EInputActionValueType::Boolean, true);
	BehaviorUndoAction = MakeAction(TEXT("IA_BehaviorUndo"), EInputActionValueType::Boolean, true);
	BehaviorMoveUpAction = MakeAction(TEXT("IA_BehaviorMoveUp"), EInputActionValueType::Boolean, true);
	BehaviorMoveDownAction = MakeAction(TEXT("IA_BehaviorMoveDown"), EInputActionValueType::Boolean, true);
	BehaviorCycleConditionAction = MakeAction(TEXT("IA_BehaviorCycleCondition"), EInputActionValueType::Boolean, true);
	BehaviorIndentAction = MakeAction(TEXT("IA_BehaviorIndent"), EInputActionValueType::Boolean, true);
	BehaviorOutdentAction = MakeAction(TEXT("IA_BehaviorOutdent"), EInputActionValueType::Boolean, true);
	BehaviorMakePersonalAction = MakeAction(TEXT("IA_BehaviorMakePersonal"), EInputActionValueType::Boolean, true);
	BehaviorClearPersonalAction = MakeAction(TEXT("IA_BehaviorClearPersonal"), EInputActionValueType::Boolean, true);
	// 管理画面（DEC-171）。メニューを開いている（止まっている）間に使う。
	PartySortAction = MakeAction(TEXT("IA_PartySort"), EInputActionValueType::Boolean, true);
	PartyFilterAction = MakeAction(TEXT("IA_PartyFilter"), EInputActionValueType::Boolean, true);
	PartySquadAction = MakeAction(TEXT("IA_PartySquad"), EInputActionValueType::Boolean, true);
	PartyRoleAction = MakeAction(TEXT("IA_PartyRole"), EInputActionValueType::Boolean, true);
	PartyOrderTargetAction = MakeAction(TEXT("IA_PartyOrderTarget"), EInputActionValueType::Boolean, true);
	PartyClearOrderAction = MakeAction(TEXT("IA_PartyClearOrder"), EInputActionValueType::Boolean, true);
	EquipBestAction = MakeAction(TEXT("IA_EquipBest"), EInputActionValueType::Boolean, true);
	// コントローラー（DEC-222）。止まっている間のメニューでも使うので、止まっていても受ける。
	// 左クリックのたま：止まっている間は働かない（遊んでいる間だけ。画面の中のクリックは画面の側が受ける）。
	PointerPrimaryAction = MakeAction(TEXT("IA_PointerPrimary"), EInputActionValueType::Boolean, true);
	PointerSecondaryAction = MakeAction(TEXT("IA_PointerSecondary"), EInputActionValueType::Boolean, true);
	PadAAction = MakeAction(TEXT("IA_PadA"), EInputActionValueType::Boolean, true);
	PadLTAction = MakeAction(TEXT("IA_PadLT"), EInputActionValueType::Boolean, true);
	PadRTAction = MakeAction(TEXT("IA_PadRT"), EInputActionValueType::Boolean, true);
	PadRightStickAction = MakeAction(TEXT("IA_PadRightStick"), EInputActionValueType::Axis2D, true);
	PadBAction = MakeAction(TEXT("IA_PadB"), EInputActionValueType::Boolean, true);
	PadUpAction = MakeAction(TEXT("IA_PadUp"), EInputActionValueType::Boolean, true);
	PadDownAction = MakeAction(TEXT("IA_PadDown"), EInputActionValueType::Boolean, true);
	PadLeftAction = MakeAction(TEXT("IA_PadLeft"), EInputActionValueType::Boolean, true);
	PadRightAction = MakeAction(TEXT("IA_PadRight"), EInputActionValueType::Boolean, true);
	PadStickUpAction = MakeAction(TEXT("IA_PadStickUp"), EInputActionValueType::Boolean, true);
	PadStickDownAction = MakeAction(TEXT("IA_PadStickDown"), EInputActionValueType::Boolean, true);
	PadStickLeftAction = MakeAction(TEXT("IA_PadStickLeft"), EInputActionValueType::Boolean, true);
	PadStickRightAction = MakeAction(TEXT("IA_PadStickRight"), EInputActionValueType::Boolean, true);

	MappingContext = NewObject<UInputMappingContext>(this, TEXT("IMC_Evs"));
	auto MapAxis = [this](const UInputAction* Action, FKey Key, bool bSwizzle, bool bNegate)
	{
		FEnhancedActionKeyMapping& Mapping = MappingContext->MapKey(Action, Key);
		if (bSwizzle)
		{
			UInputModifierSwizzleAxis* Swizzle = NewObject<UInputModifierSwizzleAxis>(MappingContext);
			Swizzle->Order = EInputAxisSwizzle::YXZ;
			Mapping.Modifiers.Add(Swizzle);
		}
		if (bNegate)
		{
			Mapping.Modifiers.Add(NewObject<UInputModifierNegate>(MappingContext));
		}
	};
	// 移動：X が右、Y が前。
	MapAxis(MoveAction, EKeys::W, true, false);
	MapAxis(MoveAction, EKeys::S, true, true);
	MapAxis(MoveAction, EKeys::D, false, false);
	MapAxis(MoveAction, EKeys::A, false, true);
	// マウスでカメラを回すのは右ドラッグの間だけ（DEC-292）。動いた量は矢印の位置から取る（TickMouse）。
	MappingContext->MapKey(ZoomAction, EKeys::MouseWheelAxis);
	MappingContext->MapKey(CameraResetAction, EKeys::MiddleMouseButton);
	MappingContext->MapKey(CameraResetAction, EKeys::Gamepad_RightThumbstick);
	// 攻撃・防御・回避のボタンは無い。主人公は体当たりで戦う（DEC-201）。
	MappingContext->MapKey(PointerPrimaryAction, EKeys::LeftMouseButton);
	MappingContext->MapKey(PointerSecondaryAction, EKeys::RightMouseButton);
	MappingContext->MapKey(InteractAction, EKeys::E);
	MappingContext->MapKey(PauseAction, EKeys::P);
	MappingContext->MapKey(OrderFollowAction, EKeys::One);
	MappingContext->MapKey(OrderAttackAction, EKeys::Two);
	MappingContext->MapKey(OrderHoldAction, EKeys::Three);
	MappingContext->MapKey(OrderGoHereAction, EKeys::Four);		// 「ここへ行く」（DEC-296。号令の輪の 4 番目）
	MappingContext->MapKey(OrderAttackThisAction, EKeys::Five);	// 「この敵を攻める」（輪の 5 番目）
	// F5・F9 の保存と読み込みはやめた。記録は保管所とギルドで、読み込みは題名の「つづきから」で行う（DEC-186）。
	MappingContext->MapKey(InventoryAction, EKeys::I);
	MappingContext->MapKey(ConfirmAction, EKeys::Enter);
	MappingContext->MapKey(ContinueAction, EKeys::C);
	MappingContext->MapKey(MenuAction, EKeys::Tab);
	MappingContext->MapKey(MenuAction, EKeys::Escape);
	MappingContext->MapKey(TabNextAction, EKeys::Right);
	MappingContext->MapKey(TabPrevAction, EKeys::Left);
	MappingContext->MapKey(CursorUpAction, EKeys::Up);
	MappingContext->MapKey(CursorDownAction, EKeys::Down);
	MappingContext->MapKey(ProgramPrevAction, EKeys::LeftBracket);
	MappingContext->MapKey(ProgramNextAction, EKeys::RightBracket);
	MappingContext->MapKey(ReviewToggleAction, EKeys::F9);
	MappingContext->MapKey(DevMapToggleAction, EKeys::M);	// テスト用のミニマップ（F11・F4 はエディターのキーとぶつかるので、M にした）
	MappingContext->MapKey(ReviewPrevAction, EKeys::F5);
	MappingContext->MapKey(ReviewNextAction, EKeys::F6);
	MappingContext->MapKey(ReviewOkAction, EKeys::F7);
	MappingContext->MapKey(ReviewNgAction, EKeys::F8);
	MappingContext->MapKey(ReviewUnsureAction, EKeys::F10);
	MappingContext->MapKey(BehaviorAddActionAction, EKeys::N);
	MappingContext->MapKey(BehaviorAddIfAction, EKeys::F);
	MappingContext->MapKey(BehaviorRemoveAction, EKeys::Delete);
	MappingContext->MapKey(BehaviorUndoAction, EKeys::Z);	// Ctrl を押しているときだけ効く
	MappingContext->MapKey(BehaviorMoveUpAction, EKeys::PageUp);
	MappingContext->MapKey(BehaviorMoveDownAction, EKeys::PageDown);
	MappingContext->MapKey(BehaviorCycleConditionAction, EKeys::V);
	// 入れ子の移動とこの人だけのプログラム（【仮】。メニューの「行動」でだけ効く。ほかの割り当てとぶつからないキーを選んだ）。
	MappingContext->MapKey(BehaviorIndentAction, EKeys::Home);
	MappingContext->MapKey(BehaviorOutdentAction, EKeys::End);
	MappingContext->MapKey(BehaviorMakePersonalAction, EKeys::Insert);
	MappingContext->MapKey(BehaviorClearPersonalAction, EKeys::BackSpace);
	MappingContext->MapKey(PartySortAction, EKeys::Z);
	MappingContext->MapKey(PartyFilterAction, EKeys::X);
	MappingContext->MapKey(PartySquadAction, EKeys::G);
	MappingContext->MapKey(PartyRoleAction, EKeys::R);
	MappingContext->MapKey(PartyOrderTargetAction, EKeys::T);
	MappingContext->MapKey(PartyClearOrderAction, EKeys::U);	// 【仮】個別の号令の取り消し
	MappingContext->MapKey(EquipBestAction, EKeys::B);

	// コントローラー（DEC-222）。割り当ては設定の画面では変えられない（キーボードの分だけ変えられる）ので、ここで固定で入れる。
	// 歩く：左スティック（WASD と同じ X が右・Y が前。中心の遊びを除く）。
	{
		FEnhancedActionKeyMapping& Stick = MappingContext->MapKey(MoveAction, EKeys::Gamepad_Left2D);
		Stick.Modifiers.Add(MakeStickDeadZone(MappingContext));
	}
	// カメラ：右スティック。マウスは「動いた量」、スティックは「倒した量」なので、1 秒あたりの回る量にそろえる（フレームの数に左右されない）。
	{
		FEnhancedActionKeyMapping& Stick = MappingContext->MapKey(LookAction, EKeys::Gamepad_Right2D);
		Stick.Modifiers.Add(MakeStickDeadZone(MappingContext));
		Stick.Modifiers.Add(NewObject<UInputModifierScaleByDeltaTime>(MappingContext));
		UInputModifierScalar* Speed = NewObject<UInputModifierScalar>(MappingContext);
		Speed->Scalar = FVector(PadLookDegreesPerSecond, PadLookDegreesPerSecond, 1.0);
		Stick.Modifiers.Add(Speed);
	}
	// カメラの寄り引き：RB で寄る、LB で引く（マウスホイールの前・後ろと同じ向き）。押している間、1 秒あたりの量で動く。
	for (const TPair<FKey, bool>& Shoulder : { TPair<FKey, bool>(EKeys::Gamepad_RightShoulder, false), TPair<FKey, bool>(EKeys::Gamepad_LeftShoulder, true) })
	{
		FEnhancedActionKeyMapping& Mapping = MappingContext->MapKey(ZoomAction, Shoulder.Key);
		Mapping.Modifiers.Add(NewObject<UInputModifierScaleByDeltaTime>(MappingContext));
		UInputModifierScalar* Speed = NewObject<UInputModifierScalar>(MappingContext);
		Speed->Scalar = FVector(PadZoomNotchesPerSecond, 1.0, 1.0);
		Mapping.Modifiers.Add(Speed);
		if (Shoulder.Value)
		{
			Mapping.Modifiers.Add(NewObject<UInputModifierNegate>(MappingContext));
		}
	}
	MappingContext->MapKey(InteractAction, EKeys::Gamepad_FaceButton_Left);	// X：調べる・話す（E）
	MappingContext->MapKey(ContinueAction, EKeys::Gamepad_FaceButton_Top);	// Y：戦闘のコマンド（C）
	MappingContext->MapKey(PauseAction, EKeys::Gamepad_Special_Right);	// スタート：一時停止（P）
	MappingContext->MapKey(PadAAction, EKeys::Gamepad_FaceButton_Bottom);
	// 仲間を選ぶ（LT を押している間）・号令の輪（RT を押している間、右スティックで項目）。DEC-295。
	MappingContext->MapKey(PadLTAction, EKeys::Gamepad_LeftTrigger);
	MappingContext->MapKey(PadRTAction, EKeys::Gamepad_RightTrigger);
	{
		FEnhancedActionKeyMapping& Stick = MappingContext->MapKey(PadRightStickAction, EKeys::Gamepad_Right2D);
		Stick.Modifiers.Add(MakeStickDeadZone(MappingContext));
	}
	MappingContext->MapKey(PadBAction, EKeys::Gamepad_FaceButton_Right);
	MappingContext->MapKey(PadUpAction, EKeys::Gamepad_DPad_Up);
	MappingContext->MapKey(PadDownAction, EKeys::Gamepad_DPad_Down);
	MappingContext->MapKey(PadLeftAction, EKeys::Gamepad_DPad_Left);
	MappingContext->MapKey(PadRightAction, EKeys::Gamepad_DPad_Right);
	MappingContext->MapKey(PadStickUpAction, EKeys::Gamepad_LeftStick_Up);
	MappingContext->MapKey(PadStickDownAction, EKeys::Gamepad_LeftStick_Down);
	MappingContext->MapKey(PadStickLeftAction, EKeys::Gamepad_LeftStick_Left);
	MappingContext->MapKey(PadStickRightAction, EKeys::Gamepad_LeftStick_Right);

	// 設定で変えられる操作（DEC-188）。上で既定のキーを割り当てたので、それを「いまのキー」として覚える。
	const TPair<const TCHAR*, UInputAction*> Rebindable[] = {
		{ TEXT("interact"), InteractAction },
		{ TEXT("pause"), PauseAction }, { TEXT("order_follow"), OrderFollowAction },
		{ TEXT("order_attack"), OrderAttackAction }, { TEXT("order_hold"), OrderHoldAction }, { TEXT("command"), ContinueAction },
		{ TEXT("inventory"), InventoryAction },
	};
	for (const auto& Row : Rebindable)
	{
		RebindableActions.Add(FName(Row.Key), Row.Value);
	}
	for (int32 Index = 0; Index < EvsSettings::KeyCount(); ++Index)
	{
		AppliedKeys.Add(EvsSettings::KeyId(Index), FKey(EvsSettings::KeyDefault(Index)));
	}
}

void AEvsPlayerController::ApplyKeySettings()
{
	const UEvsSettingsSubsystem* Settings = GetGameSubsystem<UEvsSettingsSubsystem>(this);
	if (!Settings || !MappingContext)
	{
		return;
	}
	bool bChanged = false;
	for (int32 Index = 0; Index < EvsSettings::KeyCount(); ++Index)
	{
		const FName Id = EvsSettings::KeyId(Index);
		const FKey NewKey(EvsSettings::KeyFor(Settings->Get(), Index));
		FKey* Applied = AppliedKeys.Find(Id);
		const TObjectPtr<UInputAction>* Action = RebindableActions.Find(Id);
		if (!Applied || !Action || !NewKey.IsValid() || *Applied == NewKey)
		{
			continue;
		}
		MappingContext->UnmapKey(*Action, *Applied);
		MappingContext->MapKey(*Action, NewKey);
		*Applied = NewKey;
		bChanged = true;
	}
	if (bChanged)
	{
		if (const ULocalPlayer* LocalPlayer = GetLocalPlayer())
		{
			if (UEnhancedInputLocalPlayerSubsystem* InputSubsystem = LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
			{
				InputSubsystem->RequestRebuildControlMappings();
			}
		}
	}
}

bool AEvsPlayerController::InputKey(const FInputKeyEventArgs& Params)
{
	// 暗転の間は、新しく押したキーとボタンを受けない（離したことは伝える。押したままと見なさないため）。
	if (const UEvsScreenFlowSubsystem* FadeFlow = GetWorld() ? GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>() : nullptr;
		FadeFlow && FadeFlow->IsFading() && (Params.Event == IE_Pressed || Params.Event == IE_Repeat || Params.Event == IE_DoubleClick))
	{
		return true;
	}
	// 台本の映像の間は、飛ばす操作（Esc・右クリック・B）だけを受ける（DEC-374(8)）。台詞の目印で止まっている間は、ふつうの会話と同じに受ける。
	if (AEvsGameMode* CinemaMode = GetWorld() ? GetWorld()->GetAuthGameMode<AEvsGameMode>() : nullptr;
		CinemaMode && CinemaMode->IsCinematicPlaying() && !CinemaMode->IsDialogueOpen() && (Params.Event == IE_Pressed || Params.Event == IE_Repeat || Params.Event == IE_DoubleClick))
	{
		if (Params.Event == IE_Pressed && (Params.Key == EKeys::Escape || Params.Key == EKeys::RightMouseButton || Params.Key == EKeys::Gamepad_FaceButton_Right))
		{
			CinemaMode->SkipScript();
		}
		return true;
	}
	if (HandleDevUiPadKey(Params))
	{
		return true;	// テスト用メニューのゲームパッド操作
	}
	if (!bCapturingKey && HandleBehaviorPadKey(Params))
	{
		return true;
	}
	// キーの割り当ての待ち（DEC-188）：次に押されたキーを、選んだ操作へ割り当てる。Esc でやめる。
	if (bCapturingKey && Params.Event == IE_Pressed && !Params.Key.IsAnalog())
	{
		bCapturingKey = false;
		if (Params.Key == EKeys::Escape || Params.Key == EKeys::Gamepad_FaceButton_Right)	// コントローラーの B でもやめる
		{
			Notify(TEXT("キーの割り当てをやめました"));
			return true;
		}
		UEvsSettingsSubsystem* Settings = GetGameSubsystem<UEvsSettingsSubsystem>(this);
		if (Settings)
		{
			FEvsSettings Changed = Settings->Get();
			FString Error;
			if (EvsSettings::Bind(Changed, CaptureKeyIndex, Params.Key.GetFName(), Error))
			{
				Settings->Set(Changed);
				Notify(FString::Printf(TEXT("%s を %s にしました"), EvsSettings::KeyLabel(CaptureKeyIndex), *EvsSettings::KeyDisplayName(Params.Key.GetFName())));
			}
			else
			{
				Notify(Error);
			}
		}
		return true;
	}
	return Super::InputKey(Params);
}

void AEvsPlayerController::PlayerTick(float DeltaTime)
{
	// マウスの層は、エンジンの入力の処理（Super::PlayerTick の中）より前に回す。カメラを回す量は、その入力の処理のあと
	// 同じコマの中で向きへ足され、コマの終わりで捨てられるため、後から足すと効かない（DEC-292。遊びの試験で見つけた）。
	TickMouse();
	TickPad(DeltaTime);
	TickKeys();
	Super::PlayerTick(DeltaTime);
	if (AEvsGameMode* StageGameMode = GetWorld()->GetAuthGameMode<AEvsGameMode>())
	{
		StageGameMode->UpdateStageHold();
	}
	// 音の聞き手は、いつも主人公の位置（向きはカメラ）。演出でカメラが離れても変えない（DEC-345）。
	if (const APawn* Listener = GetPawn())
	{
		SetAudioListenerOverride(nullptr, Listener->GetActorLocation(), PlayerCameraManager ? PlayerCameraManager->GetCameraRotation() : GetControlRotation());
	}
	SyncBehaviorTarget();
	// 設定の項目を開いている間だけ、開いたときの値を控える（「取り消して閉じる」用）。閉じる・ほかの項目へ移ると控えを捨てる（決めたことになる）。
	if (UEvsSettingsSubsystem* EditSettings = GetGameSubsystem<UEvsSettingsSubsystem>(this))
	{
		const UEvsScreenFlowSubsystem* EditFlow = GetWorld() ? GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>() : nullptr;
		if (EditFlow && EditFlow->GetState().Screen == EEvsScreen::Menu && EditFlow->GetState().Tab == EEvsMenuTab::Settings)
		{
			EditSettings->BeginEditSession();
		}
		else
		{
			EditSettings->CommitEditSession();
		}
	}
	// デスゲイズの目が光ったら知らせる（前ぶれの 2 秒の間に、正面から外れれば避けられる。説明書の伝承 0 章の (2)）。
	if (const UEvsUnitSubsystem* GazeUnits = GetWorld() ? GetWorld()->GetSubsystem<UEvsUnitSubsystem>() : nullptr)
	{
		if (GazeUnits->GazeStartCount > SeenGazeCount)
		{
			Notify(TEXT("デスゲイズの目が光った！　正面から離れろ"));
		}
		SeenGazeCount = GazeUnits->GazeStartCount;
		// エレメンタルの荷電粒子砲（DEC-421）。溜めの 2 秒の間に、光線の通る線から離れれば当たらない。
		if (GazeUnits->BeamStartCount > SeenBeamCount)
		{
			Notify(TEXT("エレメンタルが荷電粒子砲を溜めている！　横へ離れろ"));
		}
		SeenBeamCount = GazeUnits->BeamStartCount;
	}
	// 遊び以外の画面と戦闘のコマンドの間は、画面の行をマウスで選ぶ（DEC-191）。
	const UEvsScreenFlowSubsystem* Flow = GetWorld() ? GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>() : nullptr;
	const UEvsBattleSubsystem* Battle = GetWorld() ? GetWorld()->GetSubsystem<UEvsBattleSubsystem>() : nullptr;
	if (!Flow)
	{
		return;
	}
	const bool bWant = Flow->GetState().Screen != EEvsScreen::Playing || (Battle && Battle->IsCommandOpen());
	if (bWant != bMouseUi)
	{
		bMouseUi = bWant;
		// 画面を開いた時点の位置を覚える（動くまで「乗った」で選びを変えない）。
		float MouseX = 0.f, MouseY = 0.f;
		LastHoverMouse = GetMousePosition(MouseX, MouseY) ? FVector2D(MouseX, MouseY) : FVector2D::ZeroVector;
		if (bWant)
		{
			// 画面を開いたら、マウスの歩き・囲み・カメラ回し・号令の輪はやめる。
			StopMouseWalk();
			CloseRingAndPoint();
			PendingNarrowPerson = 0;
			PrimaryButton.Cancel();
			if (SecondaryButton.Cancel() == EvsMouseInput::EGesture::DragEnd)
			{
				SetMouseLocation(FMath::RoundToInt32(SecondaryButton.GetDownAt().X), FMath::RoundToInt32(SecondaryButton.GetDownAt().Y));
			}
		}
	}
	// 矢印はいつも出す。遊んでいる間に右ドラッグでカメラを回している間だけ隠す（DEC-292。前は遊んでいる間はいつも隠していた）。
	const bool bShow = !IsRotatingCamera();
	if (bShow != bCursorShown)
	{
		bCursorShown = bShow;
		SetShowMouseCursor(bShow);
	}
}

bool AEvsPlayerController::MouseMovedSinceLastHover()
{
	// マウスが実際に動いたときだけ選びを変える（画面を開いたとき矢印がたまたま行の上にあっても、選びは変わらない。DEC-191）。
	float MouseX = 0.f, MouseY = 0.f;
	if (!GetMousePosition(MouseX, MouseY))
	{
		return true;	// 位置が取れない（作り物の入力の試験）ときは、動いたとみなす
	}
	const FVector2D Now(MouseX, MouseY);
	const bool bMoved = !Now.Equals(LastHoverMouse, 1.0);
	LastHoverMouse = Now;
	return bMoved;
}

void AEvsPlayerController::HoverMenuRow(int32 Id)
{
	if (!MouseMovedSinceLastHover())
	{
		return;
	}
	if (UEvsPaperMapSubsystem* Maps = GetPaperMapList())
	{
		Maps->SetListCursor(Id);
		return;
	}
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	const UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	if (!Party)
	{
		return;
	}
	if (IsPartyTabOpen() || IsMenuTabOpen(EEvsMenuTab::Equipment))
	{
		Party->SelectPerson(Id);
	}
	else if (IsScrollTargeting())
	{
		Party->SelectPerson(Id);	// 巻物を覚えさせる人を選ぶ（行の ID は人物ID。DEC-224）
	}
	else if (IsMenuTabOpen(EEvsMenuTab::Items) && Inventory && Master)
	{
		Party->SetItemCursor(Id, EvsInventoryView::Owned(Inventory->GetState(), Master->Get().Items).Num());
	}
}

void AEvsPlayerController::ClickMenuRow(int32 Id)
{
	if (UEvsPaperMapSubsystem* Maps = GetPaperMapList())
	{
		Maps->SetListCursor(Id);	// 地図はクリックで開く
		Maps->OpenAtCursor();
		return;
	}
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	const UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	AEvsGameMode* GameMode = GetWorld()->GetAuthGameMode<AEvsGameMode>();
	if (!Party)
	{
		return;
	}
	if (IsPartyTabOpen() || IsMenuTabOpen(EEvsMenuTab::Equipment))
	{
		Party->SelectPerson(Id);	// 仲間・装備は選ぶだけ（操作は下のボタンかキー）
	}
	else if (IsMenuTabOpen(EEvsMenuTab::Items) && Inventory && Master && GameMode)
	{
		// 持ち物はクリックで使う（Enter と同じ）。巻物の人選びの間は、行は人なので人を選ぶ（DEC-224）。
		if (IsScrollTargeting())
		{
			Party->SelectPerson(Id);
		}
		else
		{
			Party->SetItemCursor(Id, EvsInventoryView::Owned(Inventory->GetState(), Master->Get().Items).Num());
		}
		FString Message;
		GameMode->UseSelectedItem(Message);
		Notify(Message);
	}
}

void AEvsPlayerController::RunMenuAction(FName Action)
{
	AEvsGameMode* GameMode = GetWorld()->GetAuthGameMode<AEvsGameMode>();
	FString Message;
	if (Action == TEXT("order_follow")) { OnOrderFollow(); }
	else if (Action == TEXT("order_attack")) { OnOrderAttack(); }
	else if (Action == TEXT("order_hold")) { OnOrderHold(); }
	else if (Action == TEXT("squad")) { OnPartySquad(); }
	else if (Action == TEXT("role")) { OnPartyRole(); }
	else if (Action == TEXT("sort")) { OnPartySort(); }
	else if (Action == TEXT("filter")) { OnPartyFilter(); }
	else if (Action == TEXT("target")) { OnPartyOrderTarget(); }
	else if (Action == TEXT("clear_order")) { OnPartyClearOrder(); }
	else if (Action == TEXT("slot_prev")) { OnProgramPrev(); }
	else if (Action == TEXT("slot_next")) { OnProgramNext(); }
	else if (Action == TEXT("equip_best")) { OnEquipBest(); }
	else if (Action == TEXT("use") && GameMode && IsMenuTabOpen(EEvsMenuTab::Items))
	{
		GameMode->UseSelectedItem(Message);
		Notify(Message);
	}
	else if (Action == TEXT("equip_next") && GameMode && IsMenuTabOpen(EEvsMenuTab::Equipment))
	{
		GameMode->CycleEquipForSelected(Message);
		Notify(Message);
	}
}

void AEvsPlayerController::HoverChoice(int32 Row)
{
	if (!MouseMovedSinceLastHover())
	{
		return;
	}
	UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
	UEvsBattleSubsystem* Battle = GetWorld()->GetSubsystem<UEvsBattleSubsystem>();
	const AEvsGameMode* Mode = GetWorld()->GetAuthGameMode<AEvsGameMode>();
	if (!Flow)
	{
		return;
	}
	switch (Flow->GetState().Screen)
	{
	case EEvsScreen::Shop:
		if (Row >= 1 && Mode)
		{
			Flow->SetShopCursor(Row - 1, Mode->GetShopListCount());
		}
		break;
	case EEvsScreen::SaveSlots: Flow->SetSlotCursor(Row); break;
	case EEvsScreen::GuildMenu: Flow->SetGuildCursor(Row); break;
	case EEvsScreen::Menu: Flow->SetSettingsCursor(Row); break;
	case EEvsScreen::Playing:
		if (Battle && Battle->IsBallListOpen())
		{
			Battle->SetBallCursor(Row, Mode ? Mode->GetOwnedBalls().Num() : 0);
		}
		else if (Battle && Battle->IsCommandOpen())
		{
			Battle->SetCommandCursor(Row);
		}
		break;
	default: break;
	}
}

void AEvsPlayerController::ClickChoice(int32 Row)
{
	UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
	AEvsGameMode* Mode = GetWorld()->GetAuthGameMode<AEvsGameMode>();
	UEvsBattleSubsystem* Battle = GetWorld()->GetSubsystem<UEvsBattleSubsystem>();
	if (!Flow)
	{
		return;
	}
	FString Message;
	switch (Flow->GetState().Screen)
	{
	case EEvsScreen::Title:
		if (Row == 0)
		{
			StartNewFromTitle();
		}
		else if (Row == 1)
		{
			Flow->ContinueGame(Message);
			Notify(Message);
		}
		return;
	case EEvsScreen::QuestOffer:
		if (Mode && (Row == 0 ? Mode->AcceptQuestOffer(Message) : Mode->DeclineQuestOffer(Message)))
		{
			Notify(Message);
		}
		return;
	case EEvsScreen::GuildMenu:
		Flow->SetGuildCursor(Row);
		if (Mode)
		{
			Mode->ConfirmGuildMenu(Message);
			Notify(Message);
		}
		return;
	case EEvsScreen::SaveSlots:
		Flow->SetSlotCursor(Row);
		if (Mode)
		{
			Mode->ConfirmSaveSlot(Message);
			Notify(Message);
		}
		return;
	case EEvsScreen::Shop:
		if (Row == 0)
		{
			Flow->ToggleShopSelling();
		}
		else if (Mode)
		{
			Flow->SetShopCursor(Row - 1, Mode->GetShopListCount());
			Mode->ConfirmAtShopCursor(Message);
			Notify(Message);
		}
		return;
	case EEvsScreen::Menu:
		if (Flow->GetState().Tab == EEvsMenuTab::Settings && Row >= 0)
		{
			Flow->SetSettingsCursor(Row);
			// 値の行は、クリックのたびに 1 段上げ、いちばん上の次は最小へ戻る。ほかの行は Enter と同じ。
			UEvsSettingsSubsystem* Settings = GetGameSubsystem<UEvsSettingsSubsystem>(this);
			if (Settings && Row < EvsSettings::ValueRowCount)
			{
				FEvsSettings Changed = Settings->Get();
				if (EvsSettings::Cycle(Changed, Row))
				{
					Settings->Set(Changed);
				}
			}
			else
			{
				ConfirmSettingsRow();
			}
		}
		return;
	case EEvsScreen::Playing:
		if (Battle && Battle->IsCommandOpen())
		{
			if (Battle->IsBallListOpen())
			{
				Battle->SetBallCursor(Row, Mode ? Mode->GetOwnedBalls().Num() : 0);
			}
			else
			{
				Battle->SetCommandCursor(Row);
			}
			if (Mode)
			{
				Mode->ConfirmBattleCommand(Message);
			}
			else
			{
				Battle->CloseCommand();
			}
			Notify(Message);
		}
		return;
	default:
		return;
	}
}

void AEvsPlayerController::BackFromScreen()
{
	// 右クリック（DEC-191）：Esc と同じく、開いている画面を閉じる・戻る。戦闘のコマンドは閉じる。題名では何もしない。
	UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
	UEvsBattleSubsystem* Battle = GetWorld()->GetSubsystem<UEvsBattleSubsystem>();
	if (!Flow)
	{
		return;
	}
	LastCancelFrame = GFrameCounter;
	if (TrySkipScript())
	{
		return;
	}
	if (bCapturingKey)
	{
		bCapturingKey = false;
		Notify(TEXT("キーの割り当てをやめました"));
		return;
	}
	if (Flow->GetState().Screen == EEvsScreen::Playing)
	{
		if (Battle && Battle->IsBallListOpen())
		{
			Battle->CloseBallList();	// たまの一覧からコマンドの一覧へ戻る
		}
		else if (Battle && Battle->IsCommandOpen())
		{
			Battle->CloseCommand();
		}
		return;
	}
	if (Flow->GetState().Screen != EEvsScreen::Title)
	{
		OnMenu();
	}
}

void AEvsPlayerController::SelectMenuTab(int32 Index)
{
	if (UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>())
	{
		Flow->SelectTab(static_cast<EEvsMenuTab>(FMath::Clamp(Index, 0, static_cast<int32>(EEvsMenuTab::Count) - 1)));
		EndScrollTarget();
	}
}

void AEvsPlayerController::ConfirmSettingsRow()
{
	UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
	UEvsSettingsSubsystem* Settings = GetGameSubsystem<UEvsSettingsSubsystem>(this);
	if (!Flow || !Settings)
	{
		return;
	}
	const int32 Row = Flow->GetState().SettingsCursor;
	if (Row == EvsSettings::TitleRow())
	{
		if (Flow->ReturnToTitle())
		{
			Notify(TEXT("題名へ戻りました"));
		}
	}
	else if (Row == EvsSettings::ResetRow())
	{
		Settings->ResetToDefaults();
		Notify(TEXT("設定をすべて既定に戻しました（「取り消して閉じる」で開いたときの値へ戻せます）"));
	}
	else if (Row == EvsSettings::CancelRow())
	{
		// 開いたときの値へ戻して、設定を閉じる。
		Settings->BeginEditSession();	// まだ控えていなくても、いまの値を控えにして「変えていない」と扱う
		const bool bRestored = Settings->CancelEditSession();
		Notify(bRestored ? TEXT("設定を、開いたときの値へ戻しました") : TEXT("設定は変えていません"));
		if (UEvsAudioSubsystem* Audio = GetGameSubsystem<UEvsAudioSubsystem>(this))
		{
			Audio->RequestCue(TEXT("MenuCancel"));
		}
		EndScrollTarget();
		Flow->CloseMenu();
	}
	else if (Row >= EvsSettings::FirstKeyRow() && Row < EvsSettings::ResetRow())
	{
		bCapturingKey = true;
		CaptureKeyIndex = Row - EvsSettings::FirstKeyRow();
		Notify(FString::Printf(TEXT("%s に割り当てるキーを押してください（Esc でやめる）"), EvsSettings::KeyLabel(CaptureKeyIndex)));
	}
	else if (Row >= 0)
	{
		FEvsSettings Changed = Settings->Get();
		if (EvsSettings::Step(Changed, Row, 1))
		{
			Settings->Set(Changed);
		}
	}
}

void AEvsPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	EnsureInputObjects();
	UEnhancedInputComponent* Input = Cast<UEnhancedInputComponent>(InputComponent);
	if (!Input)
	{
		UE_LOG(LogEvsGame, Error, TEXT("Enhanced Input が使えません。Config/DefaultInput.ini を確かめてください"));
		return;
	}
	Input->BindAction(MoveAction, ETriggerEvent::Triggered, this, &AEvsPlayerController::OnMove);
	Input->BindAction(LookAction, ETriggerEvent::Triggered, this, &AEvsPlayerController::OnLook);
	Input->BindAction(ZoomAction, ETriggerEvent::Triggered, this, &AEvsPlayerController::OnZoom);
	Input->BindAction(CameraResetAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnCameraReset);
	Input->BindAction(InteractAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnInteract);
	Input->BindAction(PauseAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnPause);
	Input->BindAction(OrderFollowAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnOrderFollow);
	Input->BindAction(OrderAttackAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnOrderAttack);
	Input->BindAction(OrderHoldAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnOrderHold);
	Input->BindAction(OrderGoHereAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnOrderGoHere);
	Input->BindAction(OrderAttackThisAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnOrderAttackThis);
	Input->BindAction(InventoryAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnToggleInventory);
	Input->BindAction(ConfirmAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnConfirm);
	Input->BindAction(ContinueAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnContinue);
	Input->BindAction(MenuAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnMenu);
	Input->BindAction(TabNextAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnTabNext);
	Input->BindAction(TabPrevAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnTabPrev);
	Input->BindAction(CursorUpAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnCursorUp);
	Input->BindAction(CursorDownAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnCursorDown);
	Input->BindAction(ProgramPrevAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnProgramPrev);
	Input->BindAction(ProgramNextAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnProgramNext);
	Input->BindAction(ReviewToggleAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnReviewToggle);
	Input->BindAction(DevMapToggleAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnDevMapToggle);
	Input->BindAction(ReviewPrevAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnReviewMove, -1);
	Input->BindAction(ReviewNextAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnReviewMove, 1);
	Input->BindAction(ReviewOkAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnReviewAnswer, EEvsReviewAnswer::Ok);
	Input->BindAction(ReviewNgAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnReviewAnswer, EEvsReviewAnswer::Ng);
	Input->BindAction(ReviewUnsureAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnReviewAnswer, EEvsReviewAnswer::Unsure);
	Input->BindAction(BehaviorAddActionAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnBehaviorAddAction);
	Input->BindAction(BehaviorAddIfAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnBehaviorAddIf);
	Input->BindAction(BehaviorRemoveAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnBehaviorRemove);
	Input->BindAction(BehaviorUndoAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnBehaviorUndo);
	Input->BindAction(BehaviorMoveUpAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnBehaviorMoveUp);
	Input->BindAction(BehaviorMoveDownAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnBehaviorMoveDown);
	Input->BindAction(BehaviorCycleConditionAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnBehaviorCycleCondition);
	Input->BindAction(BehaviorIndentAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnBehaviorIndent);
	Input->BindAction(BehaviorOutdentAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnBehaviorOutdent);
	Input->BindAction(BehaviorMakePersonalAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnBehaviorMakePersonal);
	Input->BindAction(BehaviorClearPersonalAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnBehaviorClearPersonal);
	Input->BindAction(PartySortAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnPartySort);
	Input->BindAction(PartyFilterAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnPartyFilter);
	Input->BindAction(PartySquadAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnPartySquad);
	Input->BindAction(PartyRoleAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnPartyRole);
	Input->BindAction(PartyOrderTargetAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnPartyOrderTarget);
	Input->BindAction(PartyClearOrderAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnPartyClearOrder);
	Input->BindAction(EquipBestAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnEquipBest);
	Input->BindAction(PointerPrimaryAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnPrimaryDown);
	Input->BindAction(PointerPrimaryAction, ETriggerEvent::Completed, this, &AEvsPlayerController::OnPrimaryUp);
	Input->BindAction(PointerSecondaryAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnSecondaryDown);
	Input->BindAction(PointerSecondaryAction, ETriggerEvent::Completed, this, &AEvsPlayerController::OnSecondaryUp);
	Input->BindAction(PadAAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnPadA);
	Input->BindAction(PadBAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnPadB);
	Input->BindAction(PadLTAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnPadSelectBegin);
	Input->BindAction(PadLTAction, ETriggerEvent::Completed, this, &AEvsPlayerController::OnPadSelectEnd);
	Input->BindAction(PadRTAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnPadRingBegin);
	Input->BindAction(PadRTAction, ETriggerEvent::Completed, this, &AEvsPlayerController::OnPadRingEnd);
	Input->BindAction(PadRightStickAction, ETriggerEvent::Triggered, this, &AEvsPlayerController::OnPadRingStick);
	Input->BindAction(PadRightStickAction, ETriggerEvent::Completed, this, &AEvsPlayerController::OnPadRingStick);
	using EDir = EvsPadInput::EPadDir;
	Input->BindAction(PadUpAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnPadDir, static_cast<uint8>(EDir::Up), false);
	Input->BindAction(PadDownAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnPadDir, static_cast<uint8>(EDir::Down), false);
	Input->BindAction(PadLeftAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnPadDir, static_cast<uint8>(EDir::Left), false);
	Input->BindAction(PadRightAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnPadDir, static_cast<uint8>(EDir::Right), false);
	Input->BindAction(PadStickUpAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnPadDir, static_cast<uint8>(EDir::Up), true);
	Input->BindAction(PadStickDownAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnPadDir, static_cast<uint8>(EDir::Down), true);
	Input->BindAction(PadStickLeftAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnPadDir, static_cast<uint8>(EDir::Left), true);
	Input->BindAction(PadStickRightAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnPadDir, static_cast<uint8>(EDir::Right), true);
}

void AEvsPlayerController::BeginPlay()
{
	Super::BeginPlay();
	// カメラの上下の範囲（仕様書 15.05.01、利用者の決定 2026-12-06）：下向き 80 度〜上向き 30 度。
	if (PlayerCameraManager)
	{
		PlayerCameraManager->ViewPitchMin = EvsCamera::PitchMin;
		PlayerCameraManager->ViewPitchMax = EvsCamera::PitchMax;
	}
	EnsureInputObjects();
	if (const ULocalPlayer* LocalPlayer = GetLocalPlayer())
	{
		if (UEnhancedInputLocalPlayerSubsystem* InputSubsystem = LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
		{
			InputSubsystem->AddMappingContext(MappingContext, 0);
		}
	}
	// 設定のキーを反映し、設定が変わるたびに反映し直す（DEC-188）。
	if (UEvsSettingsSubsystem* Settings = GetGameSubsystem<UEvsSettingsSubsystem>(this))
	{
		Settings->OnChanged.AddUObject(this, &AEvsPlayerController::ApplyKeySettings);
	}
	ApplyKeySettings();
	ApplyPlayInputMode();
	InputRepeatTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float DeltaSec)
	{
		TickInputRepeat(DeltaSec);
		TickPaperMapPad(DeltaSec);
		return true;
	}));
	// コントローラーの抜き差し（仕様書 15.03.03）。
	DeviceConnectionHandle = IPlatformInputDeviceMapper::Get().GetOnInputDeviceConnectionChange().AddUObject(this, &AEvsPlayerController::OnInputDeviceConnectionChange);
}

void AEvsPlayerController::ApplyPlayInputMode()
{
	// 遊んでいる間も画面と同じく矢印を出す（DEC-292）。ボタンを押している間だけマウスを窓に閉じ込め、押している間の動きを受ける。
	// 「ゲームだけ」の型にすると、窓をクリックした時点でマウスが閉じ込められて矢印が消えるので使わない。
	FInputModeGameAndUI Mode;
	Mode.SetLockMouseToViewportBehavior(EMouseLockMode::LockOnCapture);
	Mode.SetHideCursorDuringCapture(false);
	SetInputMode(Mode);
	bCursorShown = true;
	SetShowMouseCursor(true);
}

void AEvsPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	IPlatformInputDeviceMapper::Get().GetOnInputDeviceConnectionChange().Remove(DeviceConnectionHandle);
	FTSTicker::RemoveTicker(InputRepeatTicker);
	CloseRingAndPoint();	// 輪のために止めたまま残さない
	ClearAudioListenerOverride();
	Super::EndPlay(EndPlayReason);
}

void AEvsPlayerController::OnInputDeviceConnectionChange(EInputDeviceConnectionState NewState, FPlatformUserId UserId, FInputDeviceId DeviceId)
{
	// キーボードとマウスは既定の機器。それ以外（コントローラー）が外れたときだけ扱う。
	if (NewState == EInputDeviceConnectionState::Disconnected && DeviceId != IPlatformInputDeviceMapper::Get().GetDefaultInputDevice())
	{
		HandleGamepadLost();
	}
}

void AEvsPlayerController::HandleGamepadLost()
{
	// 押していたボタン・スティックは離した扱いにする（押されたまま残らない）。
	FlushPressedKeys();
	CloseRingAndPoint();
	UEvsScreenFlowSubsystem* Flow = GetWorld() ? GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>() : nullptr;
	if (Flow && EvsInput::ShouldPauseOnPadLost(Flow->GetState().Screen == EEvsScreen::Playing, IsCommandWindowOpen()))
	{
		Flow->OpenMenu(EEvsMenuTab::Party);	// メニューを開くとゲームが止まる（DEC-176）
	}
	Notify(EvsInput::PadLostNotice());
}

AEvsPlayerCharacter* AEvsPlayerController::GetEvsCharacter() const
{
	return Cast<AEvsPlayerCharacter>(GetPawn());
}

void AEvsPlayerController::Notify(const FString& Message) const
{
	if (UEvsNoticeSubsystem* Notice = GetGameSubsystem<UEvsNoticeSubsystem>(this); Notice && !Message.IsEmpty())
	{
		Notice->Post(Message);
	}
}

bool AEvsPlayerController::IsRunHeld() const
{
	return CanUseGameplayInput() && !HasMouseWalk() &&
		(IsShiftDown() || IsInputKeyDown(EKeys::Gamepad_LeftThumbstick));
}

void AEvsPlayerController::OnMove(const FInputActionValue& Value)
{
	if (!CanUseGameplayInput())
	{
		return;
	}
	if (bPointByPad && PointMode != EvsMouseInput::EPointMode::None)
	{
		PadMarkerStick = Value.Get<FVector2D>();	// コントローラーで指している間は、主人公でなく地面の印を動かす（DEC-295）
		return;
	}
	if (AEvsPlayerCharacter* Hero = GetEvsCharacter())
	{
		if (!Value.Get<FVector2D>().IsNearlyZero())
		{
			StopMouseWalk();	// キー・スティックで歩いたら、マウスで決めた歩きはやめる（DEC-292）
		}
		Hero->MoveInput(Value.Get<FVector2D>());
	}
}

void AEvsPlayerController::OnLook(const FInputActionValue& Value)
{
	if (!CanUseGameplayInput())
	{
		return;
	}
	if (AEvsPlayerCharacter* Hero = GetEvsCharacter())
	{
		if (bMouseUi || bPadRing)
		{
			return;	// マウスで画面を選んでいる間と、RT で号令の輪を出している間（右スティックで項目を選ぶ）はカメラを回さない
		}
		// カメラの速さと上下の向き（設定。DEC-188）。
		FVector2D Look = Value.Get<FVector2D>();
		if (const UEvsSettingsSubsystem* Settings = GetGameSubsystem<UEvsSettingsSubsystem>(this))
		{
			const double Speed = Settings->Get().CameraSpeed / 100.0;
			Look.X *= Speed;
			Look.Y *= Speed * (Settings->Get().bInvertY ? -1.0 : 1.0);
		}
		Hero->LookInput(Look);
	}
}

void AEvsPlayerController::OnCameraReset(const FInputActionValue& Value)
{
	if (!CanUseGameplayInput() || bMouseUi)
	{
		return;	// 遊びの入力を受けない画面と、マウスで画面を選んでいる間は戻さない（カメラを回さないのと同じ）
	}
	if (AEvsPlayerCharacter* Hero = GetEvsCharacter())
	{
		Hero->BeginCameraReset();
	}
}

void AEvsPlayerController::OnZoom(const FInputActionValue& Value)
{
	if (!CanUseGameplayInput())
	{
		return;
	}
	if (AEvsPlayerCharacter* Hero = GetEvsCharacter())
	{
		Hero->ZoomInput(Value.Get<float>());
	}
}

bool AEvsPlayerController::IsFreePlay() const
{
	const UEvsScreenFlowSubsystem* Flow = GetWorld() ? GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>() : nullptr;
	return Flow && Flow->GetState().Screen == EEvsScreen::Playing && !IsCommandWindowOpen();
}

bool AEvsPlayerController::IsCommandWindowOpen() const
{
	const UEvsScreenFlowSubsystem* Flow = GetWorld() ? GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>() : nullptr;
	const UEvsBattleSubsystem* Battle = GetWorld() ? GetWorld()->GetSubsystem<UEvsBattleSubsystem>() : nullptr;
	return Flow && Flow->GetState().Screen == EEvsScreen::Playing && Battle && Battle->IsCommandOpen();
}

void AEvsPlayerController::RunPadAct(uint8 Act)
{
	using EAct = EvsPadInput::EPadAct;
	switch (static_cast<EAct>(Act))
	{
	case EAct::Confirm: OnConfirm(); break;
	case EAct::ThrowBall: OnThrowBall(); break;
	case EAct::OpenMenu: OnMenu(); break;
	case EAct::Back: BackFromScreen(); break;
	case EAct::CursorUp: OnCursorUp(); break;
	case EAct::CursorDown: OnCursorDown(); break;
	case EAct::TabPrev: OnTabPrev(); break;
	case EAct::TabNext: OnTabNext(); break;
	case EAct::OrderFollow: OnOrderFollow(); break;
	case EAct::OrderAttack: OnOrderAttack(); break;
	case EAct::OrderHold: OnOrderHold(); break;
	case EAct::OrderClear: OnOrderClear(); break;
	default: break;
	}
}

UEvsPaperMapSubsystem* AEvsPlayerController::GetOpenPaperMap() const
{
	UEvsPaperMapSubsystem* Map = GetGameSubsystem<UEvsPaperMapSubsystem>(this);
	return Map && Map->IsSheetOpen() ? Map : nullptr;
}

UEvsPaperMapSubsystem* AEvsPlayerController::GetPaperMapList() const
{
	UEvsPaperMapSubsystem* Map = GetGameSubsystem<UEvsPaperMapSubsystem>(this);
	return Map && IsMenuTabOpen(EEvsMenuTab::Map) && Map->IsChoosing() ? Map : nullptr;
}

void AEvsPlayerController::TickPaperMapPad(float DeltaSec)
{
	UEvsPaperMapSubsystem* Map = GetOpenPaperMap();
	if (!Map)
	{
		return;
	}
	constexpr double CursorPerSec = 700.0;	// 【仮】
	constexpr double NotchesPerSec = 6.0;	// 【仮】
	float X = 0.f;
	float Y = 0.f;
	GetInputAnalogStickState(EControllerAnalogStick::CAS_LeftStick, X, Y);
	if (const FVector2D Stick(X, -Y); Stick.Size() > EvsPadCommand::StickDeadZone)
	{
		Map->MovePadCursor(Stick * (CursorPerSec * DeltaSec));
	}
	const double Zoom = (IsInputKeyDown(EKeys::Gamepad_RightShoulder) ? 1.0 : 0.0) - (IsInputKeyDown(EKeys::Gamepad_LeftShoulder) ? 1.0 : 0.0);
	if (Zoom != 0.0)
	{
		Map->PadZoom(Zoom * NotchesPerSec * DeltaSec);
	}
	if (WasInputKeyJustPressed(EKeys::Gamepad_FaceButton_Left))
	{
		Map->PadRemove();	// X。地図の間はゲームが止まり、「調べる」の操作は届かないので、ここで見る
	}
}

void AEvsPlayerController::TickInputRepeat(float DeltaSec)
{
	const bool bPaperMap = GetOpenPaperMap() != nullptr;	// 紙の地図の間、左スティックは矢印を動かす
	const FKey Keys[][3] = {
		{ EKeys::Up, EKeys::Gamepad_DPad_Up, EKeys::Gamepad_LeftStick_Up },
		{ EKeys::Down, EKeys::Gamepad_DPad_Down, EKeys::Gamepad_LeftStick_Down },
		{ EKeys::Left, EKeys::Gamepad_DPad_Left, EKeys::Gamepad_LeftStick_Left },
		{ EKeys::Right, EKeys::Gamepad_DPad_Right, EKeys::Gamepad_LeftStick_Right },
	};
	// 遊んでいる間の号令・カメラと、キーの割り当てを待っている間には効かせない。戦闘のコマンドの窓は上下だけで選ぶ。
	const bool bInScreen = !IsFreePlay() && !bCapturingKey;
	const bool bCommand = IsCommandWindowOpen();
	for (int32 Dir = 0; Dir < UE_ARRAY_COUNT(InputRepeats); ++Dir)
	{
		const bool bUsable = bInScreen && !(bCommand && Dir >= 2);
		const bool bDown = bUsable && (IsInputKeyDown(Keys[Dir][0]) || IsInputKeyDown(Keys[Dir][1]) || (!bPaperMap && IsInputKeyDown(Keys[Dir][2])));
		for (int32 Count = EvsInputRepeat::Step(InputRepeats[Dir], bDown, DeltaSec); Count > 0; --Count)
		{
			switch (Dir)
			{
			case 0: OnCursorUp(); break;
			case 1: OnCursorDown(); break;
			case 2: OnTabPrev(); break;
			default: OnTabNext(); break;
			}
		}
	}
}

void AEvsPlayerController::OnPadA()
{
	if (UEvsPaperMapSubsystem* Map = GetOpenPaperMap())
	{
		Map->PadClick();
		return;
	}
	if (bPointByPad && PointMode != EvsMouseInput::EPointMode::None && IsFreePlay())
	{
		RunPadPoint();	// 地面の印で行き先・攻める敵を決める（DEC-295）
		return;
	}
	RunPadAct(static_cast<uint8>(EvsPadInput::ResolveA(IsFreePlay())));
}

void AEvsPlayerController::OnPadB()
{
	// 演出の途中なら、輪・選び・号令の取り消しより先に、演出を飛ばす。
	if (TrySkipScript())
	{
		LastCancelFrame = GFrameCounter;
		return;
	}
	if (IsFreePlay())
	{
		// コントローラーの号令（DEC-295）：指すのをやめる・輪をやめる・選びを消す。メニューは開かない。
		if (bPointByPad && PointMode != EvsMouseInput::EPointMode::None)
		{
			CloseRingAndPoint();
			Notify(TEXT("指すのをやめた"));
			return;
		}
		if (bPadRing)
		{
			CloseRingAndPoint();
			Notify(TEXT("号令の輪を閉じた"));
			return;
		}
		if (bPadSelecting)
		{
			PadKept.Reset();
			PadCandidate = 0;
			SelectedPersons.Reset();
			Notify(TEXT("選びを消した"));
			return;
		}
	}
	RunPadAct(static_cast<uint8>(EvsPadInput::ResolveB(IsFreePlay(), HasActiveOrder())));
}

void AEvsPlayerController::OnPadDir(uint8 Dir, bool bFromStick)
{
	if (bFromStick && GetOpenPaperMap())
	{
		return;
	}
	if (IsFreePlay() && (bPadSelecting || bPadRing || (bPointByPad && PointMode != EvsMouseInput::EPointMode::None)))
	{
		// LT を押している間の十字キーは仲間を選ぶ。輪・指している間は、十字キー・左スティックの号令を出さない。
		if (bPadSelecting && !bFromStick)
		{
			PadSelectDir(Dir);
		}
		return;
	}
	RunPadAct(static_cast<uint8>(EvsPadInput::ResolveDir(static_cast<EvsPadInput::EPadDir>(Dir), bFromStick, IsFreePlay(), IsCommandWindowOpen())));
}

void AEvsPlayerController::OnThrowBall()
{
	// 遊んでいる間だけ（画面や戦闘のコマンドの窓の中のクリックは、画面の側の働き）。一時停止の間は投げない。
	if (!IsFreePlay())
	{
		return;
	}
	if (const UEvsBattleSubsystem* Battle = GetWorld()->GetSubsystem<UEvsBattleSubsystem>(); Battle && Battle->IsPaused())
	{
		return;
	}
	if (AEvsGameMode* GameMode = GetWorld()->GetAuthGameMode<AEvsGameMode>())
	{
		FString Message;
		GameMode->ThrowBall(Message);
		Notify(Message);
	}
}
