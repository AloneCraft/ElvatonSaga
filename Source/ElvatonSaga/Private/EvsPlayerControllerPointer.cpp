// 操作役：コントローラーとマウスで、仲間・行き先・敵を指す。
#include "EvsGameFrameworkInternal.h"

using namespace EvsGameInternal;

// ---------------- コントローラーで仲間を選び、号令の輪と行き先・攻める敵を指す（DEC-295） ----------------

TArray<int32> AEvsPlayerController::PadCandidates() const
{
	TArray<TPair<double, int32>> Found;
	const UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	if (!Units)
	{
		return {};
	}
	int32 SizeX = 0, SizeY = 0;
	GetViewportSize(SizeX, SizeY);
	const int32 Leader = Units->GetLeaderUnitId();
	// 囲みで選ぶのと同じ範囲（画面に写る、主人公から 100m 以内の仲間）。
	Units->SpatialHash.ForEachInRadius(Units->GetLeaderLocation(), 10000.0, [&](const FEvsSpatialEntry& Entry, double)
	{
		FVector2D At;
		if (Entry.Team != EEvsTeam::Ally || Entry.UnitId == Leader
			|| !ProjectWorldLocationToScreen(Entry.Location + FVector(0.0, 0.0, EvsMouseInput::PickBodyCm), At, false)
			|| At.X < 0.0 || At.Y < 0.0 || At.X > SizeX || At.Y > SizeY)
		{
			return;
		}
		const int32 PersonId = Units->GetUnitPersonId(Entry.UnitId);
		if (PersonId > 0)
		{
			Found.Add({ At.X, PersonId });
		}
	});
	Found.Sort([](const TPair<double, int32>& A, const TPair<double, int32>& B) { return A.Key != B.Key ? A.Key < B.Key : A.Value < B.Value; });
	TArray<int32> Out;
	for (const TPair<double, int32>& Item : Found)
	{
		Out.Add(Item.Value);
	}
	return Out;
}

void AEvsPlayerController::ApplyPadSelection()
{
	SelectedPersons = EvsPadCommand::ComposeSelection(PadKept, PadCandidate);
}

void AEvsPlayerController::OnPadSelectBegin()
{
	if (!IsFreePlay() || bPadRing || (bPointByPad && PointMode != EvsMouseInput::EPointMode::None))
	{
		return;
	}
	bPadSelecting = true;
	PadKept = SelectedPersons;
	PadCandidate = 0;
	if (PadKept.Num() == 0)
	{
		// まだ誰も選んでいなければ、画面の真ん中にいちばん近い仲間から始める。
		PadCandidate = CenterCandidate();
		ApplyPadSelection();
	}
	UE_LOG(LogEvsGame, Log, TEXT("コントローラー：LT で選び始めた・選んだ %d 人"), SelectedPersons.Num());
	Notify(TEXT("仲間を選ぶ"));
}

int32 AEvsPlayerController::CenterCandidate() const
{
	const UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	const AEvsGameMode* GameMode = GetWorld()->GetAuthGameMode<AEvsGameMode>();
	int32 SizeX = 0, SizeY = 0;
	GetViewportSize(SizeX, SizeY);
	double Best = TNumericLimits<double>::Max();
	int32 Found = 0;
	for (const int32 PersonId : PadCandidates())
	{
		FVector Feet;
		FVector2D At;
		if (Units && GameMode && Units->GetUnitLocation(GameMode->FindCompanionUnitId(PersonId), Feet)
			&& ProjectWorldLocationToScreen(Feet + FVector(0.0, 0.0, EvsMouseInput::PickBodyCm), At, false))
		{
			const double Dist = FVector2D::Distance(At, FVector2D(SizeX, SizeY) * 0.5);
			if (Dist < Best)
			{
				Best = Dist;
				Found = PersonId;
			}
		}
	}
	return Found;
}

TArray<int32> AEvsPlayerController::OrderTargets() const
{
	TArray<int32> Persons = SelectedPersons;
	if (Persons.Num() == 0)
	{
		const UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
		const AEvsGameMode* GameMode = GetWorld()->GetAuthGameMode<AEvsGameMode>();
		if (Party && GameMode)
		{
			for (const FEvsPartyMember& Member : Party->GetRoster().Members)
			{
				if (!Member.Protagonist && GameMode->FindCompanionUnitId(Member.PersonId) != 0)
				{
					Persons.Add(Member.PersonId);
				}
			}
		}
	}
	return Persons;
}

void AEvsPlayerController::OnPadSelectEnd()
{
	if (!bPadSelecting)
	{
		return;
	}
	bPadSelecting = false;
	PadKept.Reset();
	PadCandidate = 0;
	UE_LOG(LogEvsGame, Log, TEXT("コントローラー：LT を離した・選んだ %d 人"), SelectedPersons.Num());
	if (SelectedPersons.Num() > 0)
	{
		Notify(FString::Printf(TEXT("仲間を %d 人 選んだ"), SelectedPersons.Num()));
	}
}

void AEvsPlayerController::PadSelectDir(uint8 Dir)
{
	using EDir = EvsPadInput::EPadDir;
	switch (static_cast<EDir>(Dir))
	{
	case EDir::Left:
	case EDir::Right:
		PadCandidate = EvsPadCommand::StepCandidate(PadCandidates(), PadCandidate, static_cast<EDir>(Dir) == EDir::Right ? 1 : -1);
		break;
	case EDir::Up:
		EvsPadCommand::ToggleKeep(PadKept, PadCandidate);
		break;
	case EDir::Down:
		PadKept = PadCandidates();
		PadCandidate = 0;
		Notify(FString::Printf(TEXT("写っている仲間を %d 人 選んだ"), PadKept.Num()));
		break;
	default:
		break;
	}
	ApplyPadSelection();
	UE_LOG(LogEvsGame, Log, TEXT("コントローラー：十字キー %d で選ぶ・候補 %d・選んだ %d 人"), (int32)Dir, PadCandidate, SelectedPersons.Num());
}

void AEvsPlayerController::OnPadRingBegin()
{
	if (!IsFreePlay() || bRingOpen || PointMode != EvsMouseInput::EPointMode::None)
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
	PointMode = EvsMouseInput::EPointMode::None;
	PadRingStick = FVector2D::ZeroVector;
	bRingOpen = true;
	bPadRing = true;
	StopMouseWalk();
	UpdateRingPause();
	UE_LOG(LogEvsGame, Log, TEXT("コントローラー：RT で号令の輪を開いた・相手 %d 人（選び %d 人）"), RingPersons.Num(), SelectedPersons.Num());
}

void AEvsPlayerController::OnPadRingStick(const FInputActionValue& Value)
{
	PadRingStick = Value.Get<FVector2D>();
}

int32 AEvsPlayerController::GetPadRingItem() const
{
	return bPadRing ? EvsPadCommand::RingItemFromStick(PadRingStick) : INDEX_NONE;
}

void AEvsPlayerController::OnPadRingEnd()
{
	if (!bPadRing)
	{
		return;
	}
	const int32 Item = GetPadRingItem();
	UE_LOG(LogEvsGame, Log, TEXT("コントローラー：RT を離した・右スティック (%.2f, %.2f)・項目 %d"), PadRingStick.X, PadRingStick.Y, Item);
	if (Item == INDEX_NONE || !IsFreePlay())
	{
		CloseRingAndPoint();
		Notify(TEXT("号令の輪を閉じた"));
		return;
	}
	bPadRing = false;
	bRingOpen = false;
	UpdateRingPause();
	bPointByPad = true;	// 行き先・攻める敵を選んだら、地面の印で指す
	ChooseRingItem(static_cast<EvsMouseInput::ERingItem>(Item));
	bPointByPad = PointMode != EvsMouseInput::EPointMode::None;
	if (bPointByPad)
	{
		// 行き先・攻める敵は、主人公の前に出した地面の印を左スティックで動かして指す。
		PadMarkerStick = FVector2D::ZeroVector;
		PadMarkerEnemy = 0;
		const APawn* Hero = GetPawn();
		const FVector From = Hero ? Hero->GetActorLocation() : FVector::ZeroVector;
		const double Yaw = FMath::DegreesToRadians(GetControlRotation().Yaw);
		PadMarker = From + FVector(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.0) * EvsPadCommand::MarkerStartCm;
	}
}

void AEvsPlayerController::TickPad(float DeltaTime)
{
	using namespace EvsPadCommand;
	if (!bPointByPad || PointMode == EvsMouseInput::EPointMode::None)
	{
		return;
	}
	const APawn* Hero = GetPawn();
	if (!Hero)
	{
		return;
	}
	PadMarker = MoveMarker(PadMarker, Hero->GetActorLocation(), PadMarkerStick, GetControlRotation().Yaw, DeltaTime);
	PadMarkerStick = FVector2D::ZeroVector;	// スティックは倒している間、毎コマ届く
	// 印を地面へ載せる（前の高さの少し上から下へ。洞窟の天井に当てない）。
	FCollisionQueryParams Params(SCENE_QUERY_STAT(EvsPadMarker), false, Hero);
	FHitResult Hit;
	if (GetWorld()->LineTraceSingleByChannel(Hit, PadMarker + FVector(0.0, 0.0, 300.0), PadMarker - FVector(0.0, 0.0, 3000.0), ECC_WorldStatic, Params))
	{
		PadMarker.Z = Hit.ImpactPoint.Z;
	}
	// 「この敵を攻める」：印のいちばん近くの生きている敵に合わせる。
	PadMarkerEnemy = 0;
	if (PointMode == EvsMouseInput::EPointMode::AttackThis)
	{
		if (const UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>())
		{
			double Best = TNumericLimits<double>::Max();
			// 大きい体の敵は、体の触れる点までの距離で比べる（DEC-423）。
			Units->SpatialHash.ForEachInRadius(PadMarker, EnemySnapCm + EvsCombat::BigBodyExtraCm(Units->SpatialHash.GetMaxRadiusCm()), [&](const FEvsSpatialEntry& Entry, double)
			{
				const double DistSq = FVector::DistSquared2D(PadMarker, EvsCombat::TouchPoint(PadMarker, Entry.Location, Entry.RadiusCm));
				if (DistSq > FMath::Square(EnemySnapCm))
				{
					return;
				}
				float Hp = 0.f, MaxHp = 0.f;
				if (Entry.Team == EEvsTeam::Enemy && DistSq < Best && Units->GetUnitHealth(Entry.UnitId, Hp, MaxHp) && Hp > 0.f)
				{
					Best = DistSq;
					PadMarkerEnemy = Entry.UnitId;
				}
			});
		}
	}
}

void AEvsPlayerController::RunPadPoint()
{
	using namespace EvsMouseInput;
	AEvsGameMode* GameMode = GetWorld()->GetAuthGameMode<AEvsGameMode>();
	UE_LOG(LogEvsGame, Log, TEXT("コントローラー：印で決めた（%.0f, %.0f, %.0f）・敵 %d・指し方 %d"), PadMarker.X, PadMarker.Y, PadMarker.Z, PadMarkerEnemy, (int32)PointMode);
	if (!GameMode)
	{
		CloseRingAndPoint();
		return;
	}
	FString Message;
	if (PointMode == EPointMode::GoHere)
	{
		GameMode->SendPersonsTo(RingPersons, PadMarker, Message);
	}
	else if (PadMarkerEnemy != 0)
	{
		GameMode->SendPersonsAgainst(RingPersons, PadMarkerEnemy, Message);
	}
	else
	{
		// 敵に合っていない：指し方はそのまま（もう一度合わせられる）。
		Notify(TEXT("敵に合っていない"));
		return;
	}
	Notify(Message);
	CloseRingAndPoint();
}

// ---------------- マウスの層（DEC-292） ----------------

bool AEvsPlayerController::GetPointer(FVector2D& Out) const
{
	if (PointerOverride.IsSet())
	{
		Out = PointerOverride.GetValue();
		return true;
	}
	float X = 0.f, Y = 0.f;
	if (!GetMousePosition(X, Y))
	{
		return false;
	}
	Out = FVector2D(X, Y);
	return true;
}

bool AEvsPlayerController::IsShiftDown() const
{
	return IsInputKeyDown(EKeys::LeftShift) || IsInputKeyDown(EKeys::RightShift);
}

bool AEvsPlayerController::GetSelectBox(FBox2D& OutBox) const
{
	FVector2D Now;
	if (!PrimaryButton.IsDragging() || !GetPointer(Now))
	{
		return false;
	}
	OutBox = EvsMouseInput::MakeBox(PrimaryButton.GetDownAt(), Now);
	return true;
}

EvsMouseInput::EPick AEvsPlayerController::PickAt(const FVector2D& Screen, int32& OutUnitId, AActor*& OutActor, FVector& OutGround, EvsMouseInput::EPointMode Mode) const
{
	using EvsMouseInput::EPick;
	OutUnitId = 0;
	OutActor = nullptr;
	OutGround = FVector::ZeroVector;
	FVector Origin, Direction;
	if (!GetWorld() || !DeprojectScreenPositionToWorld(Screen.X, Screen.Y, Origin, Direction))
	{
		return EPick::Nothing;
	}
	FCollisionQueryParams Params(SCENE_QUERY_STAT(EvsMousePick), false, GetPawn());
	FHitResult Hit;
	// 大きい体の敵（中ボス。DEC-423）：矢印の指す線が体（足元から頭までの柱）を通れば拾う。End は、線が止まる所（地面や壁）。
	auto PickBigEnemy = [&](const FVector& End)
	{
		const UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
		double Best = TNumericLimits<double>::Max();
		if (!Units || EvsCombat::BigBodyExtraCm(Units->SpatialHash.GetMaxRadiusCm()) <= 0.f)
		{
			return false;
		}
		Units->SpatialHash.ForEachInRadius(Units->GetLeaderLocation(), 10000.0, [&](const FEvsSpatialEntry& Entry, double)
		{
			const FEvsTypeVisual* Visual = Units->GetTypeVisuals().Find(Entry.TypeIndex);
			if (Entry.Team != EEvsTeam::Enemy || !Visual || EvsCombat::BigBodyExtraCm(Entry.RadiusCm) <= 0.f)
			{
				return;
			}
			FVector OnRay, OnBody;
			FMath::SegmentDistToSegmentSafe(Origin, End, Entry.Location, Entry.Location + FVector(0.0, 0.0, Visual->HeightCm()), OnRay, OnBody);
			const double Along = FVector::DistSquared(Origin, OnRay);
			if (FVector::DistSquared(OnRay, OnBody) <= FMath::Square<double>(Entry.RadiusCm) && Along < Best)
			{
				Best = Along;
				OutUnitId = Entry.UnitId;
			}
		});
		return OutUnitId != 0;
	};
	const FVector Far = Origin + Direction * EvsMouseInput::PickRangeCm;
	if (!GetWorld()->LineTraceSingleByChannel(Hit, Origin, Far, ECC_Visibility, Params))
	{
		return PickBigEnemy(Far) ? EPick::Enemy : EPick::Nothing;
	}
	OutGround = Hit.ImpactPoint;
	// 話す・調べる相手（アクター）に当たった。
	if (AActor* HitActor = Hit.GetActor(); HitActor && Mode != EvsMouseInput::EPointMode::AttackThis && HitActor->Implements<UEvsInteractable>())
	{
		OutActor = HitActor;
		return EPick::Talkable;
	}
	// 人物（大勢の人物は当たりを持たない。当たった点の近くか、線の手前にいる人物を画面に写し、矢印にいちばん近い人を拾う）。主人公は拾わない。
	if (const UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>())
	{
		int32 ViewX = 0, ViewY = 0;
		GetViewportSize(ViewX, ViewY);
		double Best = EvsMouseInput::PickScreenPxFor(ViewX);
		EEvsTeam BestTeam = EEvsTeam::Ally;
		const int32 Leader = Units->GetLeaderUnitId();
		auto TryPick = [&](const FEvsSpatialEntry& Entry)
		{
			if (Entry.UnitId == Leader || !EvsMouseInput::PointCanPick(Mode, Entry.Team))
			{
				return;
			}
			FVector2D At;
			if (!ProjectWorldLocationToScreen(Entry.Location + FVector(0.0, 0.0, EvsMouseInput::PickBodyCm), At, false))
			{
				return;
			}
			const double Distance = FVector2D::Distance(At, Screen);
			if (Distance < Best)
			{
				Best = Distance;
				OutUnitId = Entry.UnitId;
				BestTeam = Entry.Team;
			}
		};
		Units->SpatialHash.ForEachInRadius(Hit.ImpactPoint, EvsMouseInput::PickSearchCm, [&](const FEvsSpatialEntry& Entry, double) { TryPick(Entry); });
		// 少し先の人の体を指すと、線は体を通り過ぎて、ずっと後ろの地面に当たる。囲みで選ぶのと同じ範囲（主人公から 100m）で、線の手前の人も見る。
		Units->SpatialHash.ForEachInRadius(Units->GetLeaderLocation(), 10000.0, [&](const FEvsSpatialEntry& Entry, double)
		{
			if (EvsMouseInput::IsBeforeHit(Origin, Direction, Hit.ImpactPoint, Entry.Location + FVector(0.0, 0.0, EvsMouseInput::PickBodyCm)))
			{
				TryPick(Entry);
			}
		});
		if (OutUnitId != 0)
		{
			return BestTeam == EEvsTeam::Enemy ? EPick::Enemy : EPick::Ally;
		}
	}
	if (PickBigEnemy(Hit.ImpactPoint))
	{
		return EPick::Enemy;
	}
	return EPick::Ground;
}

void AEvsPlayerController::OnPrimaryDown()
{
	if (HandleDevUiClick())
	{
		return;	// テスト用メニューのボタンか、開いている地図の点を押した（歩く・攻撃はしない）
	}
	if (!IsFreePlay())
	{
		return;	// 画面と戦闘のコマンドの窓のクリックは、画面の側が受ける（DEC-191）
	}
	FVector2D At = FVector2D::ZeroVector;
	GetPointer(At);
	PrimaryButton.Press(At, GetWorld()->GetRealTimeSeconds());
	UE_LOG(LogEvsGame, Log, TEXT("マウス：左ボタンを押した（%.0f, %.0f）"), At.X, At.Y);
	int32 UnitId = 0;
	AActor* Actor = nullptr;
	FVector Ground;
	// 号令の輪が開いている・指している間は、押したままの歩きをしない（クリックは輪と指すことに使う）。
	bPrimaryOnGround = !bRingOpen && PointMode == EvsMouseInput::EPointMode::None && PickAt(At, UnitId, Actor, Ground) == EvsMouseInput::EPick::Ground;
}

void AEvsPlayerController::OnPrimaryUp()
{
	using namespace EvsMouseInput;
	if (!PrimaryButton.IsDown())
	{
		return;
	}
	FVector2D At = PrimaryButton.GetDownAt();
	GetPointer(At);
	const FVector2D DownAt = PrimaryButton.GetDownAt();
	const bool bHeld = PrimaryButton.IsHeldLong(GetWorld()->GetRealTimeSeconds()) && bPrimaryOnGround;
	const EGesture Gesture = PrimaryButton.Release(At);
	UE_LOG(LogEvsGame, Log, TEXT("マウス：左ボタンを離した（%.0f, %.0f）押し方 %d・押したまま歩いた %d"), At.X, At.Y, (int32)Gesture, bHeld);
	if (!IsFreePlay())
	{
		return;
	}
	if (Gesture == EGesture::DragEnd && (bRingOpen || PointMode != EPointMode::None))
	{
		return;	// 輪・指す間のドラッグは何もしない
	}
	if (Gesture == EGesture::DragEnd)
	{
		FinishBoxSelect(DownAt, At);
	}
	else if (Gesture == EGesture::Click && !bHeld)
	{
		RunPrimaryClick(At);
	}
	// 押したままで歩いたあとは、最後に矢印のあった所まで歩いて止まる（離しても何もしない）。
}

void AEvsPlayerController::OnSecondaryDown()
{
	FVector2D At = FVector2D::ZeroVector;
	GetPointer(At);
	SecondaryButton.Press(At, GetWorld()->GetRealTimeSeconds());
	UE_LOG(LogEvsGame, Log, TEXT("マウス：右ボタンを押した（%.0f, %.0f）"), At.X, At.Y);
}

void AEvsPlayerController::OnSecondaryUp()
{
	using namespace EvsMouseInput;
	if (!SecondaryButton.IsDown())
	{
		return;
	}
	FVector2D At = SecondaryButton.GetDownAt();
	GetPointer(At);
	const EGesture Gesture = SecondaryButton.Release(At);
	UE_LOG(LogEvsGame, Log, TEXT("マウス：右ボタンを離した（%.0f, %.0f）押し方 %d・遊び %d"), At.X, At.Y, (int32)Gesture, IsFreePlay());
	// 号令の輪が開いている・指している間の右クリックは、それをやめる（メニューは開かない）。
	if (Gesture == EGesture::Click && IsFreePlay() && (bRingOpen || PointMode != EPointMode::None))
	{
		Notify(bRingOpen ? TEXT("号令の輪を閉じた") : TEXT("指すのをやめた"));
		CloseRingAndPoint();
		return;
	}
	switch (ResolveRightRelease(Gesture, IsFreePlay()))
	{
	case EMouseAct::OpenMenu: OnMenu(); break;
	case EMouseAct::Back: BackFromScreen(); break;
	default: break;	// 右ドラッグでカメラを回した（矢印は押した所に戻してある）
	}
}

void AEvsPlayerController::RunPrimaryClick(const FVector2D& Screen)
{
	using namespace EvsMouseInput;
	AEvsGameMode* GameMode = GetWorld()->GetAuthGameMode<AEvsGameMode>();
	// 会話の窓が開いている間は、クリックで窓を送る（E・Enter と同じ。DEC-291）。
	if (GameMode && GameMode->IsDialogueOpen())
	{
		GameMode->AdvanceDialogue();
		return;
	}
	// 号令の輪が開いていれば、項目を選ぶ。項目の外を押したら閉じる（DEC-293）。
	if (bRingOpen)
	{
		const int32 Index = RingItemAt(RingCenter, Screen);
		bRingOpen = false;
		bKeyRing = false;
		UpdateRingPause();
		if (Index == INDEX_NONE)
		{
			RingPersons.Reset();
			Notify(TEXT("号令の輪を閉じた"));
			return;
		}
		ChooseRingItem(static_cast<ERingItem>(Index));
		return;
	}
	if (PointMode != EPointMode::None)
	{
		RunPointClick(Screen);
		return;
	}
	int32 UnitId = 0;
	AActor* Actor = nullptr;
	FVector Ground = FVector::ZeroVector;
	// ダブルクリックの 2 回目は、下に来た相手が替わっていても、1 回目の仲間への物とする。
	const double NowSec = GetWorld()->GetRealTimeSeconds();
	const bool bSecond = IsSecondAllyClick(AllyClickMemo, SelectedPersons, Screen, NowSec);
	const EPick Pick = bSecond ? EPick::Ally : PickAt(Screen, UnitId, Actor, Ground);
	const bool bHasBall = GameMode && GameMode->GetOwnedBalls().Num() > 0;
	const EMouseAct Act = ResolveLeftClick(Pick, bHasBall, true);
	UE_LOG(LogEvsGame, Log, TEXT("マウス：左クリックの先 %d（0 空・1 地面・2 敵・3 仲間・4 話す相手）・人物 %d・操作 %d・地面 (%.0f, %.0f, %.0f)"),
		(int32)Pick, UnitId, (int32)Act, Ground.X, Ground.Y, Ground.Z);
	switch (Act)
	{
	case EMouseAct::WalkTo:
		StopMouseWalk();
		MouseWalk = EMouseWalk::Ground;
		MouseWalkGround = Ground;
		// 地面のクリックは、仲間の選びをやめる（Shift を押していれば残す）。【仮】
		if (!IsShiftDown())
		{
			SelectedPersons.Reset();
		}
		break;
	case EMouseAct::ApproachEnemy:
		StopMouseWalk();
		MouseWalk = EMouseWalk::Enemy;
		MouseWalkUnitId = UnitId;
		break;
	case EMouseAct::ThrowAtEnemy:
	{
		StopMouseWalk();
		if (const UEvsBattleSubsystem* Battle = GetWorld()->GetSubsystem<UEvsBattleSubsystem>(); Battle && Battle->IsPaused())
		{
			break;	// 一時停止の間は投げない（A と同じ）
		}
		FString Message;
		bool bTooFar = false;
		if (!GameMode->ThrowBallAt(UnitId, Message, bTooFar) && bTooFar)
		{
			// 届かない：届く所まで歩いてから投げる。
			MouseWalk = EMouseWalk::EnemyThrow;
			MouseWalkUnitId = UnitId;
			break;
		}
		Notify(Message);
		break;
	}
	case EMouseAct::SelectAlly:
		if (const UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>())
		{
			const int32 PersonId = bSecond ? AllyClickMemo.PersonId : Units->GetUnitPersonId(UnitId);
			if (PersonId > 0)
			{
				// 選んだ仲間のダブルクリックで号令の輪（DEC-293）。何人も選んでいる中の 1 人は、ダブルクリックでないと分かってから選び直す。
				switch (ResolveAllyClick(AllyClickMemo, SelectedPersons, PersonId, Screen, NowSec, IsShiftDown()))
				{
				case EAllyClick::OpenRing:
					PendingNarrowPerson = 0;
					OpenRing(Screen);
					break;
				case EAllyClick::NarrowLater:
					PendingNarrowPerson = PersonId;
					break;
				default:
					PendingNarrowPerson = 0;
					ApplyClickSelect(SelectedPersons, PersonId, IsShiftDown());
					break;
				}
			}
		}
		break;
	case EMouseAct::ApproachTalk:
		StopMouseWalk();
		MouseWalk = EMouseWalk::Talk;
		MouseWalkActor = Actor;
		break;
	default:
		break;
	}
}

void AEvsPlayerController::OpenRing(const FVector2D& At)
{
	if (SelectedPersons.Num() == 0)
	{
		return;
	}
	int32 SizeX = 0, SizeY = 0;
	GetViewportSize(SizeX, SizeY);
	RingCenter = EvsMouseInput::ClampRingCenter(At, FVector2D(SizeX, SizeY));
	RingPersons = SelectedPersons;
	PointMode = EvsMouseInput::EPointMode::None;
	bRingOpen = true;
	bKeyRing = false;
	StopMouseWalk();
	UE_LOG(LogEvsGame, Log, TEXT("マウス：号令の輪を開いた（%.0f, %.0f）・相手 %d 人"), RingCenter.X, RingCenter.Y, RingPersons.Num());
}

void AEvsPlayerController::CloseRingAndPoint()
{
	bRingOpen = false;
	PointMode = EvsMouseInput::EPointMode::None;
	RingPersons.Reset();
	bPadRing = false;
	bPointByPad = false;
	PadMarkerEnemy = 0;
	bKeyRing = false;
	UpdateRingPause();
}

void AEvsPlayerController::UpdateRingPause()
{
	UEvsScreenFlowSubsystem* Flow = GetWorld() ? GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>() : nullptr;
	if (!Flow)
	{
		return;
	}
	if (bRingOpen && (bPadRing || bKeyRing))
	{
		Flow->HoldGameForRing();
	}
	else
	{
		Flow->ReleaseGameForRing();
	}
}

void AEvsPlayerController::ChooseRingItem(EvsMouseInput::ERingItem Item)
{
	using namespace EvsMouseInput;
	AEvsGameMode* GameMode = GetWorld()->GetAuthGameMode<AEvsGameMode>();
	if (!GameMode)
	{
		CloseRingAndPoint();
		return;
	}
	UE_LOG(LogEvsGame, Log, TEXT("マウス：号令の輪で「%s」を選んだ"), RingLabel(Item));
	FString Message;
	const TOptional<EEvsPartyOrder> Order = OrderForItem(Item);
	if (!Order)
	{
		// 行き先・攻める敵は、次の左クリックで指す。
		PointMode = PointModeFor(Item);
		if (bPointByPad)
		{
			return;	// コントローラーの輪から：知らせは呼んだ側（地面の印の使い方）が出す
		}
		Notify(PointMode == EPointMode::GoHere ? TEXT("行き先の地面をクリック") : TEXT("攻める敵をクリック"));
		return;
	}
	GameMode->OrderPersons(RingPersons, *Order, Message);
	Notify(Message);
	RingPersons.Reset();
}

void AEvsPlayerController::RunPointClick(const FVector2D& Screen)
{
	using namespace EvsMouseInput;
	AEvsGameMode* GameMode = GetWorld()->GetAuthGameMode<AEvsGameMode>();
	int32 UnitId = 0;
	AActor* Actor = nullptr;
	FVector Ground;
	const EPick Pick = PickAt(Screen, UnitId, Actor, Ground, PointMode);
	UE_LOG(LogEvsGame, Log, TEXT("マウス：指した先 %d・人物 %d・指し方 %d"), (int32)Pick, UnitId, (int32)PointMode);
	if (!GameMode || !PointAccepts(PointMode, Pick))
	{
		// 合わないものを指した：指し方はそのまま（もう一度指せる）。
		Notify(PointMode == EPointMode::GoHere ? TEXT("地面をクリックしてください") : TEXT("敵をクリックしてください"));
		return;
	}
	FString Message;
	if (PointMode == EPointMode::GoHere)
	{
		GameMode->SendPersonsTo(RingPersons, Ground, Message);
	}
	else
	{
		GameMode->SendPersonsAgainst(RingPersons, UnitId, Message);
	}
	Notify(Message);
	CloseRingAndPoint();
}

void AEvsPlayerController::FinishBoxSelect(const FVector2D& From, const FVector2D& To)
{
	const UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	if (!Units)
	{
		return;
	}
	const FBox2D Box = EvsMouseInput::MakeBox(From, To);
	const int32 Leader = Units->GetLeaderUnitId();
	TArray<int32> Inside;
	// 画面に写る範囲の仲間（主人公から 100m 以内）を、画面の点で囲みと比べる。
	Units->SpatialHash.ForEachInRadius(Units->GetLeaderLocation(), 10000.0, [&](const FEvsSpatialEntry& Entry, double)
	{
		FVector2D At;
		if (Entry.Team != EEvsTeam::Ally || Entry.UnitId == Leader
			|| !ProjectWorldLocationToScreen(Entry.Location + FVector(0.0, 0.0, EvsMouseInput::PickBodyCm), At, false)
			|| !EvsMouseInput::InBox(Box, At))
		{
			return;
		}
		const int32 PersonId = Units->GetUnitPersonId(Entry.UnitId);
		if (PersonId > 0)
		{
			Inside.Add(PersonId);
		}
	});
	Inside.Sort();	// 並びを決まった順に（人物の番号の順）
	EvsMouseInput::ApplyBoxSelect(SelectedPersons, Inside, IsShiftDown());
	Notify(Inside.Num() > 0 ? FString::Printf(TEXT("仲間を %d 人 選んだ"), SelectedPersons.Num()) : FString(TEXT("囲んだ中に仲間がいない")));
}

void AEvsPlayerController::DropUnavailablePersons()
{
	const UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	if (!Party)
	{
		return;
	}
	for (TArray<int32>* Persons : { &SelectedPersons, &PadKept, &RingPersons })
	{
		EvsMouseInput::DropUnavailable(*Persons, Party->GetRoster());
	}
	TArray<int32> Candidate = { PadCandidate };
	EvsMouseInput::DropUnavailable(Candidate, Party->GetRoster());
	PadCandidate = Candidate.Num() > 0 ? PadCandidate : 0;
}

void AEvsPlayerController::TickMouse()
{
	using namespace EvsMouseInput;
	DropUnavailablePersons();
	// 何人も選んでいる中の 1 人を 1 回だけクリックした：ダブルクリックでなかったので、その人だけに選び直す。
	if (PendingNarrowPerson != 0 && ShouldNarrowNow(AllyClickMemo, GetWorld()->GetRealTimeSeconds()))
	{
		if (!bRingOpen && SelectedPersons.Contains(PendingNarrowPerson))
		{
			ApplyClickSelect(SelectedPersons, PendingNarrowPerson, false);
		}
		PendingNarrowPerson = 0;
	}
	// 選んでいる仲間がいなくなった（倒れた・去った）ら、輪と指すことをやめる。
	if ((bRingOpen || PointMode != EPointMode::None) && RingPersons.Num() == 0)
	{
		CloseRingAndPoint();
	}
	FVector2D At;
	const bool bHave = GetPointer(At);
	const bool bFree = IsFreePlay();
	AEvsPlayerCharacter* Hero = GetEvsCharacter();
	// 右ドラッグでカメラを回す。回した分だけ矢印を押した所へ戻すので、窓の端で止まらずに回し続けられる。
	if (SecondaryButton.IsDown() && bHave)
	{
		SecondaryButton.Move(At);
		if (ShouldRotateCamera(SecondaryButton, bFree) && Hero && CanUseGameplayInput())
		{
			const FVector2D Anchor = SecondaryButton.GetDownAt();
			FVector2D Look((At.X - Anchor.X) * LookPerPx, -(At.Y - Anchor.Y) * LookPerPx);
			if (const UEvsSettingsSubsystem* Settings = GetGameSubsystem<UEvsSettingsSubsystem>(this))
			{
				const double Speed = Settings->Get().CameraSpeed / 100.0;
				Look.X *= Speed;
				Look.Y *= Speed * (Settings->Get().bInvertY ? -1.0 : 1.0);
			}
			Hero->LookInput(Look);
			if (PointerOverride.IsSet())
			{
				PointerOverride = Anchor;
			}
			else
			{
				SetMouseLocation(FMath::RoundToInt32(Anchor.X), FMath::RoundToInt32(Anchor.Y));
			}
		}
	}
	// 左ボタン：囲みの見分けと、地面を押したままの歩き。
	if (PrimaryButton.IsDown() && bHave)
	{
		PrimaryButton.Move(At);
		if (bFree && bPrimaryOnGround && PrimaryButton.IsHeldLong(GetWorld()->GetRealTimeSeconds()))
		{
			int32 UnitId = 0;
			AActor* Actor = nullptr;
			FVector Ground;
			if (PickAt(At, UnitId, Actor, Ground) != EPick::Nothing)
			{
				MouseWalk = EMouseWalk::Ground;
				MouseWalkGround = Ground;
			}
		}
	}
	// マウスで決めた歩き。
	if (MouseWalk == EMouseWalk::None)
	{
		return;
	}
	if (!bFree || !Hero || Hero->IsDown() || !CanUseGameplayInput())
	{
		StopMouseWalk();
		return;
	}
	const UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	FVector Target = MouseWalkGround;
	if (MouseWalk == EMouseWalk::Enemy || MouseWalk == EMouseWalk::EnemyThrow)
	{
		float Hp = 0.f, MaxHp = 0.f;
		if (!Units || !Units->GetUnitLocation(MouseWalkUnitId, Target) || !Units->GetUnitHealth(MouseWalkUnitId, Hp, MaxHp) || Hp <= 0.f)
		{
			StopMouseWalk();	// 敵が倒れた・いなくなった
			return;
		}
	}
	else if (MouseWalk == EMouseWalk::Talk)
	{
		AActor* Actor = MouseWalkActor.Get();
		if (!Actor)
		{
			StopMouseWalk();
			return;
		}
		Target = Actor->GetActorLocation();
	}
	const double Distance = FVector2D::Distance(FVector2D(Hero->GetActorLocation()), FVector2D(Target));
	if (MouseWalk == EMouseWalk::Talk && Distance <= TalkReachCm)
	{
		AActor* Actor = MouseWalkActor.Get();
		StopMouseWalk();
		if (Hero->IsInteractSightBlockedTo(Actor))
		{
			return;	// 壁の向こうの相手とは話さない（キーで話すときと同じ。DEC-374(2)）
		}
		if (IEvsInteractable* Interactable = Cast<IEvsInteractable>(Actor))
		{
			FString Message;
			Interactable->Interact(Hero, Message);
			if (!Message.IsEmpty())
			{
				Notify(Message);
			}
		}
		return;
	}
	if (MouseWalk == EMouseWalk::EnemyThrow && Distance <= EvsBall::RangeCm - 100.0)
	{
		const int32 TargetId = MouseWalkUnitId;
		StopMouseWalk();
		if (AEvsGameMode* GameMode = GetWorld()->GetAuthGameMode<AEvsGameMode>())
		{
			FString Message;
			bool bTooFar = false;
			GameMode->ThrowBallAt(TargetId, Message, bTooFar);
			Notify(Message);
		}
		return;
	}
	FVector2D Direction;
	if (!WalkDirection(FVector2D(Hero->GetActorLocation()), FVector2D(Target), Direction))
	{
		if (MouseWalk == EMouseWalk::Ground)
		{
			StopMouseWalk();	// 着いた
			return;
		}
		// 敵の真ん中まで来た（体当たりで当たっている）。そのまま押し続ける。
		Direction = FVector2D(Target - Hero->GetActorLocation()).GetSafeNormal();
	}
	Hero->MoveWorld(Direction);
}
