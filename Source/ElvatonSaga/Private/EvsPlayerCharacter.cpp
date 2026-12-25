// 主人公の体（歩く・カメラ・体当たり・調べる相手）。
#include "EvsGameFrameworkInternal.h"

using namespace EvsGameInternal;

namespace
{
	void PlayPlayerActionAnim(USkeletalMeshComponent* Avatar, UAnimSequence* Anim)
	{
		if (Avatar->GetAnimationMode() == EAnimationMode::AnimationBlueprint)
		{
			if (UAnimInstance* Instance = Avatar->GetAnimInstance())
			{
				// 攻撃と回避を雛形のスロットで再生し、移動と足IKのグラフを維持する。
				static const FName ActionSlot(TEXT("DefaultSlot"));
				Instance->PlaySlotAnimationAsDynamicMontage(Anim, ActionSlot, 0.08f, 0.12f);
				return;
			}
		}
		Avatar->PlayAnimation(Anim, false);
	}

	// 台本の場面の間か。手でカメラを動かす操作は全部これを見て止める。場面のあとは、前の距離と向きのまま映る（DEC-345(14)）。
	bool EvsPlcCameraLocked(const UWorld* InWorld)
	{
		const AEvsGameMode* Mode = InWorld ? InWorld->GetAuthGameMode<AEvsGameMode>() : nullptr;
		return Mode && Mode->IsCameraLockedByScript();
	}

	// カプセルの中心から胸まで（地面から約 130cm）。
	const FVector InteractChestOffset(0.0, 0.0, 40.0);

	// 主人公の胸から相手の中心まで線を引き、壁・建物・地形などに当たれば true（遮られている。DEC-346(12)）。
	bool IsInteractSightBlocked(const UWorld* World, const FVector& From, const AActor* Target, const TArray<const AActor*>& IgnoredActors)
	{
		FVector Center, Extent;
		Target->GetActorBounds(true, Center, Extent);
		if (Extent.IsZero())
		{
			Center = Target->GetActorLocation();	// 当たりの無い相手（隠し扉を調べる点）は、大きさが取れず中心が原点になる
		}
		FCollisionQueryParams Params(SCENE_QUERY_STAT(EvsInteractSight), false);
		Params.AddIgnoredActors(IgnoredActors);
		FHitResult Hit;
		return World->LineTraceSingleByChannel(Hit, From, Center, ECC_Visibility, Params);
	}

	// 調べられる物をすべて集める。互いの視線は遮らないので、線を引くときはどれも無視する。
	TArray<AActor*> CollectInteractables(const UWorld* World)
	{
		TArray<AActor*> Found;
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			if (IsValid(*It) && It->Implements<UEvsInteractable>())
			{
				Found.Add(*It);
			}
		}
		return Found;
	}
}

AEvsPlayerCharacter::AEvsPlayerCharacter()
{
	// 体当たりと体の動きの更新に使う。
	PrimaryActorTick.bCanEverTick = true;
	GetCapsuleComponent()->InitCapsuleSize(40.f, 90.f);

	bUseControllerRotationYaw = false;
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	Movement->bOrientRotationToMovement = true;
	Movement->RotationRate = FRotator(0.0, 720.0, 0.0);
	Movement->MaxWalkSpeed = BaseWalkSpeedCm;
	Movement->SetWalkableFloorAngle(50.f);

	CameraArm = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraArm"));
	CameraArm->SetupAttachment(GetCapsuleComponent());
	CameraArm->TargetArmLength = EvsCamera::ArmDefaultCm;
	CameraArm->bUsePawnControlRotation = true;
	// 壁や山で寄るのは UpdateCamera が自分で調べる（なめらかに戻すため。腕の当たり判定は使わない）。
	CameraArm->bDoCollisionTest = false;
	CameraArm->SetRelativeLocation(FVector(0.0, 0.0, 60.0));

	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(CameraArm);

	// 【暫定】主人公の体は金色の円柱。正式には人物のモデル（仕様書 16.02）。
	Body = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Body"));
	Body->SetupAttachment(GetCapsuleComponent());
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Body->SetRelativeScale3D(FVector(0.8, 0.8, 1.8));
}

void AEvsPlayerCharacter::BeginPlay()
{
	Super::BeginPlay();
	if (UStaticMesh* Cylinder = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder")))
	{
		Body->SetStaticMesh(Cylinder);
	}
	if (UMaterialInstanceDynamic* Gold = EvsVisual::MakeColorMaterial(this, FLinearColor(1.0f, 0.78f, 0.10f)))
	{
		Body->SetMaterial(0, Gold);
	}
	// 【暫定】主人公の体はマネキン（Manny）と、待機・歩き・走りの 3 本のアニメーション。読めなければ金色の円柱のまま（DEC-132・192）。
	if (USkeletalMesh* Manny = EvsVisual::LoadMannequin(false))
	{
		USkeletalMeshComponent* Avatar = GetMesh();
		Avatar->SetSkeletalMesh(Manny);
		Avatar->SetRelativeLocationAndRotation(FVector(0.0, 0.0, -GetCapsuleComponent()->GetScaledCapsuleHalfHeight()), FRotator(0.0, -90.0, 0.0));
		Avatar->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		if (UClass* Locomotion = LoadClass<UAnimInstance>(nullptr,
			TEXT("/Game/Characters/Mannequins/Anims/Unarmed/ABP_Unarmed.ABP_Unarmed_C")))
		{
			Avatar->SetAnimInstanceClass(Locomotion);
			if (UAnimInstance* Instance = Avatar->GetAnimInstance())
			{
				// 体の移動は既存の移動処理に任せ、DEC-192 で問題が出たルートモーション抽出を使わない。
				Instance->SetRootMotionMode(ERootMotionMode::NoRootMotionExtraction);
			}
		}
		if (!Avatar->GetAnimInstance())
		{
			UE_LOG(LogEvsGame, Warning, TEXT("主人公の移動アニメーションBlueprintを初期化できないため、個別の動きを使います"));
			for (const TCHAR* Name : { TEXT("Idle"), TEXT("Walk"), TEXT("Jog") })
			{
				if (UAnimSequence* Anim = EvsVisual::LoadMannequinAnim(Name))
				{
					LocomotionAnims.Add(FName(Name), Anim);
				}
			}
		}
		for (const TCHAR* Name : { TEXT("Attack1"), TEXT("Attack2"), TEXT("Attack3"), TEXT("AttackCharged") })
		{
			if (UAnimSequence* Anim = EvsVisual::LoadMannequinAnim(Name))
			{
				AttackAnims.Add(Anim);
			}
		}
		DodgeAnim = EvsVisual::LoadMannequinAnim(TEXT("Dodge"));
		UpdateLocomotionAnim();
		Body->SetVisibility(false);
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("マネキンの素材（/Game/Characters/Mannequins）を読めません。主人公は金色の円柱のままです（Tools/setup_mannequin.bat で写せます）"));
	}
	if (AController* OwnerController = GetController())
	{
		OwnerController->SetControlRotation(FRotator(EvsCamera::DefaultPitch, 0.0, 0.0));
	}
	RegisterUnit();
}

void AEvsPlayerCharacter::RegisterUnit()
{
	UWorld* World = GetWorld();
	UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	if (!Units || !Master || !Party)
	{
		return;
	}
	const FEvsPartyMember* Protagonist = EvsParty::FindProtagonist(Party->GetRoster());
	int32 TypeIndex = INDEX_NONE;
	const FEvsUnitTypeDef* Type = Protagonist ? Master->Get().FindUnitType(Protagonist->UnitType, &TypeIndex) : nullptr;
	if (!Type)
	{
		UE_LOG(LogEvsGame, Error, TEXT("主人公の単位の種類がマスターデータにありません。主人公を人物として登録できません"));
		return;
	}
	FEvsUnitSpawnParams Params = EvsGameplay::MakeMemberSpawnParams(*Type, TypeIndex, *Protagonist, INDEX_NONE, Master->Get().Items, Master->Get().Spells, Master->Get().Growth);
	Params.PersonId = Protagonist->PersonId;
	Params.Team = EEvsTeam::Ally;
	Params.Location = GetFeetLocation();
	Params.bActorDriven = true;
	UnitId = Units->SpawnUnit(Params);
	AttackPower = Params.Attack;
	Units->SetLeaderActor(this, UnitId, GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
}

FVector AEvsPlayerCharacter::GetFeetLocation() const
{
	return GetActorLocation() - FVector(0.0, 0.0, GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
}

bool AEvsPlayerCharacter::IsDown() const
{
	const UWorld* World = GetWorld();
	const UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	float Hp = 0.f;
	float MaxHp = 0.f;
	return Units && Units->GetUnitHealth(UnitId, Hp, MaxHp) && Hp <= 0.f;
}

void AEvsPlayerCharacter::MoveInput(const FVector2D& Value)
{
	if (!Controller || IsDown())
	{
		return;
	}
	if (!Value.IsNearlyZero())
	{
		LastMoveInput = Value;
		LastMoveInputTime = GetWorld()->GetTimeSeconds();
	}
	// カメラの向きの地面の向きへ直す。斜めでも長さは 1 まで（仕様書 15.04.01）。
	MoveWorld(EvsInput::MoveDirection(Value, Controller->GetControlRotation().Yaw));
}

void AEvsPlayerCharacter::MoveWorld(const FVector2D& InDirection)
{
	if (!Controller || IsDown())
	{
		return;
	}
	FVector2D Direction = InDirection;
	// 敵の体に当たって止まる（すり抜けない。利用者の決定 2026-12-06）。敵の方へ進む分を差し引き、横へずれる分は残す。
	if (const UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>())
	{
		const FVector Feet = GetFeetLocation();
		TArray<FVector> Near;
		Units->FindUnitsInRadius(Feet, EvsBump::BlockCm, EEvsTeam::Enemy, Near);
		if (Near.Num() > 0)
		{
			TArray<FVector2D> Enemies;
			for (const FVector& At : Near)
			{
				Enemies.Add(FVector2D(At));
			}
			Direction = EvsBump::BlockMove(FVector2D(Feet), Direction, Enemies);
		}
	}
	AddMovementInput(FVector(Direction.X, Direction.Y, 0.0), 1.f);
}

void AEvsPlayerCharacter::LookInput(const FVector2D& Value)
{
	// 右スティックもマウスもここを通るので、台本の場面の間はここで止める。
	if (EvsPlcCameraLocked(GetWorld()))
	{
		return;
	}
	if (!Value.IsNearlyZero())
	{
		bCameraResetting = false;	// 戻る途中でも、手で動かせばそちらに従う
	}
	AddControllerYawInput(Value.X);
	AddControllerPitchInput(-Value.Y);
}

void AEvsPlayerCharacter::ZoomInput(float Value)
{
	// ホイールも LB・RB もここを通る。
	if (EvsPlcCameraLocked(GetWorld()))
	{
		return;
	}
	DesiredArmCm = EvsCamera::ZoomStep(DesiredArmCm, Value);
}

void AEvsPlayerCharacter::BeginCameraReset()
{
	if (!Controller || bCameraHeld || EvsPlcCameraLocked(GetWorld()))
	{
		return;
	}
	bCameraResetting = true;
	CameraResetElapsed = 0.f;
	CameraResetStart = Controller->GetControlRotation();
	CameraResetGoal = EvsCamera::ResetTarget(GetActorRotation().Yaw);	// 戻り始めたときの主人公の向きで決める
}

float AEvsPlayerCharacter::GetArmLength() const
{
	return CameraArm ? CameraArm->TargetArmLength : 0.f;
}

void AEvsPlayerCharacter::SetCameraHeld(bool bHeld)
{
	bCameraHeld = bHeld;
	bCameraResetting = false;
}

void AEvsPlayerCharacter::SetFlightView(bool bOn, float YawDeg)
{
	if (!CameraArm)
	{
		return;
	}
	bFlightView = bOn;
	CameraArm->PrimaryComponentTick.bTickEvenWhenPaused = bOn;
	if (bOn)
	{
		CameraArm->TargetArmLength = EvsCamera::FlightArmCm;
		if (Controller)
		{
			Controller->SetControlRotation(FRotator(EvsCamera::FlightPitch, YawDeg, 0.f));
		}
	}
}

void AEvsPlayerCharacter::UpdateCamera(float DeltaSeconds)
{
	if (bCameraHeld)
	{
		return;	// ほかの処理がカメラを預かっている間は触らない
	}
	if (bCameraResetting && Controller)
	{
		CameraResetElapsed += DeltaSeconds;
		const float Alpha = CameraResetElapsed / EvsCamera::ResetSec;
		Controller->SetControlRotation(EvsCamera::ResetStep(CameraResetStart, CameraResetGoal, Alpha));
		bCameraResetting = Alpha < 1.f;
	}
	else if (Controller)
	{
		// 上下は範囲の中へ（カメラの管理役の制限に加え、試験のように管理役がいないときも守る）。
		const FRotator Rotation = Controller->GetControlRotation();
		const float Pitch = EvsCamera::ClampPitch(Rotation.Pitch);
		if (!FMath::IsNearlyEqual(FRotator::NormalizeAxis(Rotation.Pitch), Pitch))
		{
			Controller->SetControlRotation(FRotator(Pitch, Rotation.Yaw, Rotation.Roll));
		}
	}
	// 壁や山：腕の付け根から希望の距離まで球を通し、当たればその手前まで寄る。
	UWorld* World = GetWorld();
	if (!World || !CameraArm)
	{
		return;
	}
	const FVector Pivot = CameraArm->GetComponentLocation();
	const FRotator View = Controller ? Controller->GetControlRotation() : GetActorRotation();
	const float WantArmCm = bFlightView ? EvsCamera::FlightArmCm : DesiredArmCm;
	const FVector End = Pivot - View.Vector() * WantArmCm;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(EvsCameraArm), false, this);
	FHitResult Hit;
	float Blocked = -1.f;
	if (World->SweepSingleByChannel(Hit, Pivot, End, FQuat::Identity, ECC_Camera, FCollisionShape::MakeSphere(EvsCamera::ArmProbeCm), Params) && Hit.bBlockingHit)
	{
		Blocked = FMath::Max(0.f, Hit.Distance);
	}
	CameraArm->TargetArmLength = EvsCamera::NextArmLength(CameraArm->TargetArmLength, WantArmCm, Blocked, DeltaSeconds);
}

FVector2D AEvsPlayerCharacter::GetRecentMoveDirection() const
{
	// 移動の入力は毎フレーム届くので、直近 0.1 秒の入力を「いま歩いている」とみなす。カメラの向きで地面の向きへ直す。
	const UWorld* World = GetWorld();
	if (!World || !Controller || (World->GetTimeSeconds() - LastMoveInputTime) > 0.1 || LastMoveInput.IsNearlyZero())
	{
		return FVector2D::ZeroVector;
	}
	const FRotator YawRotation(0.0, Controller->GetControlRotation().Yaw, 0.0);
	const FVector Move = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::X) * LastMoveInput.Y + FRotationMatrix(YawRotation).GetUnitAxis(EAxis::Y) * LastMoveInput.X;
	return FVector2D(Move);
}

bool AEvsPlayerCharacter::TryBumpAttack()
{
	UWorld* World = GetWorld();
	UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	if (!Units || UnitId == 0 || !Controller || World->IsPaused() || IsDown())
	{
		return false;
	}
	// ようへいモードの間、主人公は下がって戦わない（戦闘のコマンド「ようへい」）。
	if (const UEvsBattleSubsystem* Battle = World->GetSubsystem<UEvsBattleSubsystem>(); Battle && Battle->IsMercenaryMode())
	{
		return false;
	}
	const double Now = World->GetTimeSeconds();
	const FVector2D Move = GetRecentMoveDirection();
	if (Now < NextAttackTime || Move.IsNearlyZero())
	{
		return false;
	}
	const FVector Feet = GetFeetLocation();
	int32 EnemyId = 0;
	FVector EnemyAt = FVector::ZeroVector;
	if (!Units->FindNearestUnit(Feet, EvsBump::ReachCm, EEvsTeam::Enemy, EnemyId, EnemyAt)
		|| !EvsBump::IsBumping(FVector2D(Feet), FVector2D(Move), FVector2D(EnemyAt)))
	{
		return false;
	}
	NextAttackTime = Now + AttackIntervalSec;
	// 支援役の強化（DEC-202）がかかっていれば、攻撃が上がる。
	Units->QueueAreaAttack(EnemyAt, EvsBump::HitRadiusCm, EEvsTeam::Ally, AttackPower * Units->GetUnitAttackScale(UnitId), UnitId);
	++BumpAttackCount;
	// 攻撃の動き：前と違う 1 本を流す（必殺技は無く、いろいろな攻撃が出る。DEC-201）。
	if (AttackAnims.Num() > 0)
	{
		LastAttackAnim = EvsBump::PickVariant(LastAttackAnim, FMath::Rand(), AttackAnims.Num());
		if (UAnimSequence* Anim = AttackAnims[LastAttackAnim])
		{
			PlayPlayerActionAnim(GetMesh(), Anim);
			AttackAnimUntil = Now + Anim->GetPlayLength();
			PlayingLocomotion = NAME_None;
		}
	}
	if (UEvsAudioSubsystem* Audio = GetGameSubsystem<UEvsAudioSubsystem>(this))
	{
		Audio->RequestCueAt(TEXT("PlayerAttack"), GetActorLocation());
	}
	return true;
}

// 海・湖の深い所へは歩いて入らない（DEC-316）。前のコマの位置から今の位置への動きを、岸に沿うように戻す。
void AEvsPlayerCharacter::KeepOutOfWater()
{
	const UEvsGroundSubsystem* Ground = GetWorld()->GetSubsystem<UEvsGroundSubsystem>();
	if (!Ground || !Ground->HasWaterRule())
	{
		return;
	}
	const FVector Here = GetActorLocation();
	if (bHasLastDryCm)
	{
		const FVector2D Kept = Ground->ClampMoveOutOfWater(LastDryCm, FVector2D(Here));
		if (Kept.X != Here.X || Kept.Y != Here.Y)
		{
			SetActorLocation(FVector(Kept.X, Kept.Y, Here.Z));
			FVector& Velocity = GetCharacterMovement()->Velocity;
			if (Kept.X != Here.X) { Velocity.X = 0.0; }
			if (Kept.Y != Here.Y) { Velocity.Y = 0.0; }
			++WaterStops;
		}
	}
	LastDryCm = FVector2D(GetActorLocation());
	bHasLastDryCm = true;
}

void AEvsPlayerCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	// ぬかるみや岩場の足場倍率は、歩きと走りの両方に掛ける。
	const AEvsPlayerController* Player = Cast<AEvsPlayerController>(GetController());
	const float BaseSpeed = (Player && Player->IsRunHeld() ? BaseRunSpeedCm : BaseWalkSpeedCm) * EvsReviewChecks::MoveSpeedScale();
	const UEvsUnitSubsystem* FootingUnits = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	// 封印の祈りの間は、動かず、体当たりもしない（品と号令は使える。手引き 01 の手順 5）。
	AEvsGameMode* PrayerGameMode = GetWorld()->GetAuthGameMode<AEvsGameMode>();
	const bool bPraying = PrayerGameMode && PrayerGameMode->IsSealPraying();
	GetCharacterMovement()->MaxWalkSpeed = bPraying ? 0.f : BaseSpeed * (FootingUnits ? FootingUnits->GetFootingScaleAt(GetActorLocation()) : 1.f);
	KeepOutOfWater();
	UpdateCamera(DeltaSeconds);
	if (!bPraying)
	{
		TryBumpAttack();
	}
	// 会話の窓（DEC-291）：相手から離れたら閉じる。話せる人へ歩いてぶつかると話し始める。
	if (AEvsGameMode* GameMode = GetWorld()->GetAuthGameMode<AEvsGameMode>(); GameMode && !GetWorld()->IsPaused())
	{
		GameMode->UpdateDialogue(GetFeetLocation(), IsDown() ? FVector2D::ZeroVector : GetRecentMoveDirection());
		GameMode->UpdateChapter(GetFeetLocation());
		GameMode->UpdateTalkerPresence();
		GameMode->UpdateSealPrayer(DeltaSeconds);
		GameMode->UpdateSpecialTerrain(DeltaSeconds);
	}
	UpdateDodgeAnim();
	UpdateLocomotionAnim();
}

void AEvsPlayerCharacter::UpdateDodgeAnim()
{
	// 敵の攻撃が速さで外れた（DEC-213）：よける動きを少しの間流す。流している間は、歩きの動きに戻さない。
	UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	const double Now = GetWorld()->GetTimeSeconds();
	if (!DodgeAnim || UnitId == 0 || !Units || Now < DodgeAnimUntil || !Units->IsUnitDodging(UnitId))
	{
		return;
	}
	PlayPlayerActionAnim(GetMesh(), DodgeAnim);
	DodgeAnimUntil = Now + EvsCombat::DodgeShowSec;
	AttackAnimUntil = FMath::Max(AttackAnimUntil, DodgeAnimUntil);
	PlayingLocomotion = NAME_None;
}

void AEvsPlayerCharacter::UpdateLocomotionAnim()
{
	// 雛形を読み込めない環境では、従来どおり攻撃の再生が終わってから移動の動きに戻す。
	if (LocomotionAnims.IsEmpty() || GetWorld()->GetTimeSeconds() < AttackAnimUntil)
	{
		return;
	}
	const FName Wanted(EvsVisual::PickLocomotionAnim(GetVelocity().Size2D()));
	if (Wanted == PlayingLocomotion)
	{
		return;
	}
	const TObjectPtr<UAnimSequence>* Anim = LocomotionAnims.Find(Wanted);
	if (Anim && *Anim)
	{
		GetMesh()->PlayAnimation(*Anim, true);
		PlayingLocomotion = Wanted;
	}
}

AActor* AEvsPlayerCharacter::FindInteractTarget() const
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return nullptr;
	}
	TArray<AActor*> Actors;
	TArray<EvsInteract::FCandidate> Candidates;
	const TArray<AActor*> Interactables = CollectInteractables(World);
	TArray<const AActor*> Ignored(Interactables);
	Ignored.Add(this);
	for (AActor* Actor : Interactables)
	{
		// いまいない人（章の間だけの人・雇ったあとの傭兵）は、見えないので選ばない（DEC-447）。
		if (const AEvsTalker* Talker = Cast<AEvsTalker>(Actor); Talker && !Talker->IsPresent())
		{
			continue;
		}
		// 半径の外は PickTarget が選ばないので、線を引かない（画面の印のために毎フレーム呼ばれる）。
		if (FVector2D::Distance(FVector2D(GetActorLocation()), FVector2D(Actor->GetActorLocation())) > InteractRadiusCm
			|| IsInteractSightBlocked(World, GetActorLocation() + InteractChestOffset, Actor, Ignored))
		{
			continue;
		}
		EvsInteract::FCandidate Candidate;
		Candidate.Location = FVector2D(Actor->GetActorLocation());
		Candidate.Name = Actor->GetName();
		Candidates.Add(Candidate);
		Actors.Add(Actor);
	}
	const int32 Index = EvsInteract::PickTarget(FVector2D(GetActorLocation()), FVector2D(GetActorForwardVector()), Candidates, InteractRadiusCm);
	return Actors.IsValidIndex(Index) ? Actors[Index] : nullptr;
}

bool AEvsPlayerCharacter::IsInteractSightBlockedTo(const AActor* Target) const
{
	const UWorld* World = GetWorld();
	if (!World || !IsValid(Target))
	{
		return true;
	}
	TArray<const AActor*> Ignored(CollectInteractables(World));
	Ignored.Add(this);
	return IsInteractSightBlocked(World, GetActorLocation() + InteractChestOffset, Target, Ignored);
}

bool AEvsPlayerCharacter::Interact(FString& OutMessage)
{
	if (IsDown())
	{
		return false;
	}
	if (IEvsInteractable* Interactable = Cast<IEvsInteractable>(FindInteractTarget()))
	{
		return Interactable->Interact(this, OutMessage);
	}
	OutMessage = TEXT("近くに調べられるものはない");
	return false;
}
