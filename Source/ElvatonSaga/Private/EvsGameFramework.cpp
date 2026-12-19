#include "EvsGameFramework.h"
#include "Engine/UserInterfaceSettings.h"
#include "EvsDungeonPlacement.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimSequence.h"
#include "Engine/SkeletalMesh.h"
#include "Components/SkeletalMeshComponent.h"
#include "EvsPlayTest.h"
#include "EvsGameSubsystems.h"
#include "EvsGameRules.h"
#include "EvsBattleSubsystem.h"
#include "EvsHudWidget.h"
#include "EvsScreenFlowSubsystem.h"
#include "EvsWorldTimeSubsystem.h"
#include "EvsUnitSubsystem.h"
#include "EvsMonsterTraits.h"
#include "EvsWorldActors.h"
#include "EvsGroundSubsystem.h"
#include "EvsStoryWorld.h"

#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/CapsuleComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/SkyLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Engine/OverlapResult.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerStart.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "HAL/IConsoleManager.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "GenericPlatform/GenericPlatformInputDeviceMapper.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "TimerManager.h"
#include "Containers/Ticker.h"
#include "UnrealClient.h"
#include "Misc/App.h"
#include "EvsDungeonGimmick.h"
#include "EvsDungeonActor.h"
#include "EvsSpecialTerrainActor.h"

namespace
{
	// 自動試験が、場面を組み立てない素のワールドを使うための切り替え。
	TAutoConsoleVariable<int32> CVarAutoBuildScenario(
		TEXT("evs.Scenario.AutoBuild"), 1,
		TEXT("1: ゲームの開始時に GameData/scenario_minimal.json の場面を組み立てる。0: 組み立てない（自動試験用）。"));

	// はじめからの出発点（DEC-318）：1 なら第 1 章の町の出発点（世界にその町があるとき）。0 なら仮の場面（遊びの試験が使う）。
	TAutoConsoleVariable<int32> CVarChapterStart(
		TEXT("evs.Chapter.Start"), 1,
		TEXT("1: はじめからを第 1 章の町（サイナス城下の市場口）で始める（遊びの試験の起動では使わない）。0: 仮の場面で始める。"));

	const FName PotionItemId(TEXT("potion"));

	template <typename SubsystemType>
	SubsystemType* GetGameSubsystem(const UObject* WorldContext)
	{
		const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
		UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
		return GameInstance ? GameInstance->GetSubsystem<SubsystemType>() : nullptr;
	}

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

	// 升目からはみ出さない、種から決まる散らし方。
	FVector2D ScatterOffset(int32 Index, float SpreadCm)
	{
		const double Angle = Index * 2.39996322972865332;
		const double Radius = SpreadCm * FMath::Sqrt((Index + 0.5) / 16.0);
		return FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * FMath::Min<double>(Radius, SpreadCm * 3.0);
	}
}

// ================= AEvsTalker =================

AEvsTalker::AEvsTalker()
{
	// 護衛で連れている間だけ動く（ふだんは止めておく）。
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	SetRootComponent(Mesh);
	Mesh->SetMobility(EComponentMobility::Movable);
	Avatar = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Avatar"));
	Avatar->SetupAttachment(Mesh);
	Avatar->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

void AEvsTalker::BeginPlay()
{
	Super::BeginPlay();
	HomeLocation = GetActorLocation();
	if (UStaticMesh* Cylinder = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder")))
	{
		Mesh->SetStaticMesh(Cylinder);
		Mesh->SetWorldScale3D(FVector(0.6, 0.6, 1.8));
	}
	if (UMaterialInstanceDynamic* Material = EvsVisual::MakeColorMaterial(this, FLinearColor(0.20f, 0.80f, 0.85f)))
	{
		Mesh->SetMaterial(0, Material);
	}
	// 【暫定】町の人はマネキン（Quinn）が立ち止まっている姿。読めなければ水色の円柱のまま（DEC-131）。
	if (USkeletalMesh* Quinn = EvsVisual::LoadMannequin(true))
	{
		Avatar->SetSkeletalMesh(Quinn);
		// 円柱は中心が原点で、高さ 180cm に伸ばしてある。足元へ下げ、正面を +X へ向ける。拡大は打ち消す。
		Avatar->SetAbsolute(false, false, true);
		Avatar->SetWorldScale3D(FVector::OneVector);
		Avatar->SetRelativeLocationAndRotation(FVector(0.0, 0.0, -50.0), FRotator(0.0, -90.0, 0.0));
		if (UAnimSequence* Idle = EvsVisual::LoadMannequinAnim(TEXT("Idle")))
		{
			Avatar->PlayAnimation(Idle, true);
		}
		Mesh->SetVisibility(false);
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("マネキンの素材（/Game/Characters/Mannequins）を読めません。町の人は円柱のままです（Tools/setup_mannequin.bat で写せます）"));
	}
}

void AEvsTalker::Setup(const FEvsTalkerDef& InDef)
{
	Def = InDef;
	if (Def.Look == TEXT("pin"))
	{
		// 木組みの留め具（DEC-321）：人の姿を出さず、茶色の細い杭にする。
		if (UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")))
		{
			Mesh->SetStaticMesh(Cube);
			Mesh->SetWorldScale3D(FVector(0.3, 0.3, 1.8));
		}
		if (UMaterialInstanceDynamic* Material = EvsVisual::MakeColorMaterial(this, FLinearColor(0.35f, 0.22f, 0.10f)))
		{
			Mesh->SetMaterial(0, Material);
		}
		Avatar->SetVisibility(false);
		Mesh->SetVisibility(true);
	}
	else if (Def.Look == TEXT("gate") || Def.Look == TEXT("light") || Def.Look == TEXT("stairs"))
	{
		// 古い水路の石の水門・光る人（神ハーン）・地下への階段の口（DEC-324。大きさと色は【仮】）。
		const bool bGate = Def.Look == TEXT("gate");
		const bool bLight = Def.Look == TEXT("light");
		if (UStaticMesh* Shape = LoadObject<UStaticMesh>(nullptr, bLight ? TEXT("/Engine/BasicShapes/Cylinder.Cylinder") : TEXT("/Engine/BasicShapes/Cube.Cube")))
		{
			Mesh->SetStaticMesh(Shape);
			Mesh->SetWorldScale3D(bGate ? FVector(0.6, 4.0, 3.2) : bLight ? FVector(0.6, 0.6, 1.9) : FVector(2.4, 2.4, 0.15));
		}
		if (bGate)
		{
			AddActorWorldOffset(FVector(0.0, 0.0, 70.0));	// 高さ 3.2m の門を地面から立てる
		}
		else if (!bLight)
		{
			AddActorWorldOffset(FVector(0.0, 0.0, -82.0));	// 階段の口は地面に伏せる
		}
		HomeLocation = GetActorLocation();
		const FLinearColor Color = bGate ? FLinearColor(0.30f, 0.29f, 0.27f) : bLight ? FLinearColor(1.0f, 0.98f, 0.85f) : FLinearColor(0.05f, 0.05f, 0.06f);
		if (UMaterialInstanceDynamic* Material = EvsVisual::MakeColorMaterial(this, Color))
		{
			Mesh->SetMaterial(0, Material);
		}
		Avatar->SetVisibility(false);
		Mesh->SetVisibility(true);
		if (bGate)
		{
			// 継ぎ目の向こうの星：門の手前の面に、細い縦の隙間と光る点【仮】。
			UStaticMeshComponent* Seam = NewObject<UStaticMeshComponent>(this);
			Seam->SetupAttachment(Mesh);
			Seam->SetUsingAbsoluteScale(true);
			Seam->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Seam->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
			Seam->RegisterComponent();
			Seam->SetWorldLocation(GetActorLocation() + FVector(0.0, 0.0, 0.0));
			Seam->SetWorldScale3D(FVector(0.62, 0.08, 2.8));
			if (UMaterialInstanceDynamic* Dark = EvsVisual::MakeColorMaterial(this, FLinearColor(0.01f, 0.01f, 0.03f)))
			{
				Seam->SetMaterial(0, Dark);
			}
		}
	}
	else if (Def.Look == TEXT("well") || Def.Look == TEXT("wellclear"))
	{
		// 共同井戸（DEC-323）：石の井戸の縁と暗い水面。水面には、昼でも消えない星の点がある（脚本 5-2）。
		AddActorWorldOffset(FVector(0.0, 0.0, -45.0));	// 縁の高さ 0.9m を地面から立てる（話せる人は地面 + 0.9m に置かれる）
		HomeLocation = GetActorLocation();
		if (UStaticMesh* Cylinder = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder")))
		{
			Mesh->SetStaticMesh(Cylinder);
			Mesh->SetWorldScale3D(FVector(1.6, 1.6, 0.9));
		}
		if (UMaterialInstanceDynamic* Stone = EvsVisual::MakeColorMaterial(this, FLinearColor(0.45f, 0.43f, 0.40f)))
		{
			Mesh->SetMaterial(0, Stone);
		}
		Avatar->SetVisibility(false);
		Mesh->SetVisibility(true);
		auto AddPart = [this](const TCHAR* Shape, const FVector& OffsetCm, const FVector& Scale, const FLinearColor& Color)
		{
			UStaticMeshComponent* Part = NewObject<UStaticMeshComponent>(this);
			Part->SetupAttachment(Mesh);
			Part->SetUsingAbsoluteScale(true);
			Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Part->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, Shape));
			Part->RegisterComponent();
			Part->SetWorldLocation(GetActorLocation() + OffsetCm);
			Part->SetWorldScale3D(Scale);
			if (UMaterialInstanceDynamic* Material = EvsVisual::MakeColorMaterial(this, Color))
			{
				Part->SetMaterial(0, Material);
			}
		};
		// 水面は縁の上端より 10cm 下。星の点は水面のすぐ上に 5 つ【仮】。
		AddPart(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"), FVector(0.0, 0.0, 35.0), FVector(1.35, 1.35, 0.02), FLinearColor(0.02f, 0.04f, 0.10f));
		// 星の無い井戸（wellclear。第 8 章の後、地下の境目が閉じた。DEC-326）は、水面だけ。
		const FVector2D Stars[] = { { 20.0, 10.0 }, { -25.0, 18.0 }, { 5.0, -30.0 }, { -12.0, -8.0 }, { 32.0, -18.0 } };
		for (const FVector2D& Star : Stars)
		{
			if (Def.Look == TEXT("wellclear"))
			{
				break;
			}
			AddPart(TEXT("/Engine/BasicShapes/Sphere.Sphere"), FVector(Star.X, Star.Y, 37.0), FVector(0.06), FLinearColor(1.0f, 0.95f, 0.65f));
		}
	}
	else if (Def.Look == TEXT("stars"))
	{
		// 神殿の前の敷石に映った星（DEC-325。脚本 7-4「井戸で見た星が数点映る」）：薄い敷石の円と、井戸と同じ色の星の点 6 つ【仮】。
		AddActorWorldOffset(FVector(0.0, 0.0, -88.0));	// 地面 + 0.9m に置かれるので、地面のすぐ上へ下ろす
		HomeLocation = GetActorLocation();
		if (UStaticMesh* Cylinder = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder")))
		{
			Mesh->SetStaticMesh(Cylinder);
			Mesh->SetWorldScale3D(FVector(3.0, 3.0, 0.02));
		}
		if (UMaterialInstanceDynamic* Stone = EvsVisual::MakeColorMaterial(this, FLinearColor(0.40f, 0.39f, 0.37f)))
		{
			Mesh->SetMaterial(0, Stone);
		}
		Avatar->SetVisibility(false);
		Mesh->SetVisibility(true);
		const FVector2D Stars[] = { { 60.0, 20.0 }, { -70.0, 45.0 }, { 15.0, -80.0 }, { -30.0, -25.0 }, { 90.0, -50.0 }, { -10.0, 95.0 } };
		for (const FVector2D& Star : Stars)
		{
			UStaticMeshComponent* Part = NewObject<UStaticMeshComponent>(this);
			Part->SetupAttachment(Mesh);
			Part->SetUsingAbsoluteScale(true);
			Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Part->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere")));
			Part->RegisterComponent();
			Part->SetWorldLocation(GetActorLocation() + FVector(Star.X, Star.Y, 3.0));
			Part->SetWorldScale3D(FVector(0.08));
			if (UMaterialInstanceDynamic* Material = EvsVisual::MakeColorMaterial(this, FLinearColor(1.0f, 0.95f, 0.65f)))
			{
				Part->SetMaterial(0, Material);
			}
		}
	}
}

void AEvsTalker::SetFollowing(bool bInFollowing)
{
	if (bFollowing == bInFollowing)
	{
		return;
	}
	bFollowing = bInFollowing;
	SetActorTickEnabled(bFollowing);
}

void AEvsTalker::ResetToHome()
{
	SetFollowing(false);
	if (!HomeLocation.IsZero())
	{
		SetActorLocation(HomeLocation);
	}
}

void AEvsTalker::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const UEvsUnitSubsystem* Units = GetWorld() ? GetWorld()->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	if (!bFollowing || !Units)
	{
		return;
	}
	// 主人公の 2.5m 後ろまで、秒速 7m で歩く。40m より離れたら（読み込みの後など）すぐ後ろへ移す。
	const FVector Leader = Units->GetLeaderLocation();
	FVector Here = GetActorLocation();
	FVector2D ToLeader(Leader.X - Here.X, Leader.Y - Here.Y);
	const double Distance = ToLeader.Size();
	const double KeepCm = 250.0;
	if (Distance <= KeepCm + 1.0)
	{
		return;
	}
	const FVector2D Dir = ToLeader / Distance;
	const double Step = Distance > 4000.0 ? Distance - KeepCm : FMath::Min(700.0 * DeltaSeconds, Distance - KeepCm);
	Here.X += Dir.X * Step;
	Here.Y += Dir.Y * Step;
	const UEvsGroundSubsystem* Ground = GetWorld()->GetSubsystem<UEvsGroundSubsystem>();
	Here.Z = (Ground && Ground->HasTerrain() ? Ground->GetGroundZ(Here.X, Here.Y) : 0.0) + 90.0;
	SetActorLocationAndRotation(Here, FRotator(0.0, FMath::RadiansToDegrees(FMath::Atan2(Dir.Y, Dir.X)), 0.0));
}

FString AEvsTalker::GetLabel() const
{
	return FString::Printf(TEXT("%s（E で話す）"), *Def.Name);
}

bool AEvsTalker::Interact(AEvsPlayerCharacter* By, FString& OutMessage)
{
	AEvsGameMode* GameMode = GetWorld() ? GetWorld()->GetAuthGameMode<AEvsGameMode>() : nullptr;
	FString Speaker;
	FString Line;
	if (!bPresent || !GameMode || !GameMode->Talk(Def.Id, Speaker, Line))
	{
		OutMessage = TEXT("いまは話せません");
		return false;
	}
	OutMessage.Reset();	// 台詞は会話の窓に出す（お知らせの行には出さない。DEC-291）
	return true;
}

// ================= AEvsServicePoint =================

AEvsServicePoint::AEvsServicePoint()
{
	PrimaryActorTick.bCanEverTick = false;
	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	SetRootComponent(Mesh);
	Mesh->SetMobility(EComponentMobility::Movable);
}

void AEvsServicePoint::Setup(const FEvsServiceDef& InDef)
{
	Def = InDef;
}

void AEvsServicePoint::BeginPlay()
{
	Super::BeginPlay();
	// 店は、対面の露店の仮の模型（灰色のグレイボックス。Tools/make_stall.py で作る。DEC-181）。
	// 原点は地面の中央、+X が客の側。模型が無ければ、ほかの施設と同じ箱に戻す。
	if (Def.Kind == EEvsServiceKind::Shop)
	{
		if (UStaticMesh* Stall = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Evs/Meshes/SM_EvsStall.SM_EvsStall"), nullptr, LOAD_NoWarn | LOAD_Quiet))
		{
			Mesh->SetStaticMesh(Stall);
			Mesh->SetWorldScale3D(FVector(1.0));
			// 地面の高さへ下ろす（箱は中心が原点なので浮かせて置いていたが、露店は底が原点）。
			SetActorLocation(GetActorLocation() - FVector(0.0, 0.0, 110.0));
			if (UMaterialInstanceDynamic* Gray = EvsVisual::MakeColorMaterial(this, FLinearColor(0.55f, 0.55f, 0.55f)))
			{
				Mesh->SetMaterial(0, Gray);
			}
			return;
		}
	}
	if (UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")))
	{
		Mesh->SetStaticMesh(Cube);
		Mesh->SetWorldScale3D(FVector(1.6, 1.6, 2.2));
	}
	FLinearColor Color(0.85f, 0.75f, 0.15f);
	if (Def.Kind == EEvsServiceKind::Inn)
	{
		Color = FLinearColor(0.90f, 0.45f, 0.10f);
	}
	else if (Def.Kind == EEvsServiceKind::Recruiter)
	{
		Color = FLinearColor(0.50f, 0.25f, 0.70f);
	}
	else if (Def.Kind == EEvsServiceKind::Guild)
	{
		Color = FLinearColor(0.20f, 0.55f, 0.85f);
	}
	else if (Def.Kind == EEvsServiceKind::SoulVault)
	{
		Color = FLinearColor(0.85f, 0.85f, 0.95f);
	}
	else if (Def.Kind == EEvsServiceKind::Spring)
	{
		Color = FLinearColor(0.25f, 0.65f, 0.95f);
	}
	else if (Def.Kind == EEvsServiceKind::CharmPriest)
	{
		Color = FLinearColor(0.95f, 0.9f, 0.6f);
	}
	if (UMaterialInstanceDynamic* Material = EvsVisual::MakeColorMaterial(this, Color))
	{
		Mesh->SetMaterial(0, Material);
	}
}

FString AEvsServicePoint::GetLabel() const
{
	const TCHAR* Kind = Def.Kind == EEvsServiceKind::Inn ? TEXT("宿") : Def.Kind == EEvsServiceKind::Recruiter ? TEXT("雇い場")
		: Def.Kind == EEvsServiceKind::Guild ? TEXT("生き返らせる・記録する") : Def.Kind == EEvsServiceKind::SoulVault ? TEXT("記録する")
		: Def.Kind == EEvsServiceKind::Spring ? TEXT("体力が全快する") : Def.Kind == EEvsServiceKind::CharmPriest ? TEXT("まもりふだをもらう") : TEXT("店");
	if (Def.Kind == EEvsServiceKind::Recruiter)
	{
		// 雇う前に、選んでいる値段の段と維持費が分かるように出す（DEC-177：ゲームの中の 1 日ごとに、傭兵の全員分を払う。階級が上がると高くなる）。
		const UEvsPartySubsystem* TierParty = GetGameSubsystem<UEvsPartySubsystem>(this);
		const UEvsMasterDataSubsystem* TierMaster = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
		const FEvsMercRankDef* Tier = (TierParty && TierMaster) ? EvsGrowth::RankDef(TierMaster->Get().Growth, TierParty->GetRecruitTier()) : nullptr;
		if (Tier)
		{
			return FString::Printf(TEXT("%s（%s・E で雇う・←→ で段を選ぶ：%s %d・いじひ 1 日 %d から）"), *Def.Name, Kind, *Tier->Name, Tier->HirePrice, EvsServices::UpkeepFor(Tier->Rank));
		}
		return FString::Printf(TEXT("%s（%s・E で使う・いじひ 1 日 %d から）"), *Def.Name, Kind, EvsServices::UpkeepFor(1));
	}
	return FString::Printf(TEXT("%s（%s・E で使う）"), *Def.Name, Kind);
}

bool AEvsServicePoint::Interact(AEvsPlayerCharacter* By, FString& OutMessage)
{
	AEvsGameMode* GameMode = GetWorld() ? GetWorld()->GetAuthGameMode<AEvsGameMode>() : nullptr;
	if (!GameMode)
	{
		OutMessage = TEXT("いまは使えません");
		return false;
	}
	return GameMode->UseService(Def.Id, OutMessage);
}

// ================= AEvsChest =================

AEvsChest::AEvsChest()
{
	PrimaryActorTick.bCanEverTick = false;
	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	SetRootComponent(Mesh);
	Mesh->SetMobility(EComponentMobility::Movable);
}

void AEvsChest::Setup(const FEvsChestDef& InDef)
{
	Def = InDef;
	RefreshVisual();
}

void AEvsChest::BeginPlay()
{
	Super::BeginPlay();
	if (UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")))
	{
		Mesh->SetStaticMesh(Cube);
		Mesh->SetWorldScale3D(FVector(0.9, 0.6, 0.6));
	}
	RefreshVisual();
}

FName AEvsChest::GetFlagName() const
{
	return EvsChest::EmptyFlag(Def.Id);
}

TArray<int32> AEvsChest::GetTaken() const
{
	const TArray<FEvsChestEntry> Contents = EvsChest::Contents(Def);
	TArray<int32> Taken;
	Taken.Init(0, Contents.Num());
	const UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	if (!Progress)
	{
		return Taken;
	}
	for (int32 Row = 0; Row < Contents.Num(); ++Row)
	{
		// 全部受け取った印があれば、どの行も受け取り済み（前からの保存もこの印だけを持つ）。
		if (Progress->HasFlag(GetFlagName()))
		{
			Taken[Row] = Contents[Row].Count;
			continue;
		}
		for (int32 Count = Contents[Row].Count; Count >= 1; --Count)
		{
			if (Progress->HasFlag(EvsChest::TakenFlag(Def.Id, Row, Count)))
			{
				Taken[Row] = Count;
				break;
			}
		}
	}
	return Taken;
}

bool AEvsChest::IsEmpty() const
{
	return EvsChest::IsEmpty(EvsChest::Contents(Def), GetTaken());
}

void AEvsChest::RefreshVisual()
{
	const TArray<int32> Taken = GetTaken();
	const bool bEmpty = EvsChest::IsEmpty(EvsChest::Contents(Def), Taken);
	const bool bTouched = bEmpty || Taken.ContainsByPredicate([](int32 N) { return N > 0; });
	// 【暫定】見た目は色だけ：閉じた箱は赤茶、一部だけ受け取った箱は少し暗く、空の箱はもっと暗い。
	const FLinearColor Color = bEmpty ? FLinearColor(0.12f, 0.08f, 0.05f) : (bTouched ? FLinearColor(0.30f, 0.12f, 0.05f) : FLinearColor(0.50f, 0.18f, 0.06f));	// 赤茶色（黄色の店と見分ける）
	if (UMaterialInstanceDynamic* Material = EvsVisual::MakeColorMaterial(this, Color))
	{
		Mesh->SetMaterial(0, Material);
	}
}

FString AEvsChest::GetLabel() const
{
	const TArray<int32> Taken = GetTaken();
	if (EvsChest::IsEmpty(EvsChest::Contents(Def), Taken))
	{
		return TEXT("宝箱（空）");
	}
	return Taken.ContainsByPredicate([](int32 N) { return N > 0; }) ? FString(TEXT("宝箱（まだ中身がある・E で受け取る）")) : FString(TEXT("宝箱（E で開ける）"));
}

bool AEvsChest::Interact(AEvsPlayerCharacter* By, FString& OutMessage)
{
	UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	if (!Progress || !Inventory || !Master)
	{
		OutMessage = TEXT("いまは調べられません");
		return false;
	}
	const TArray<FEvsChestEntry> Contents = EvsChest::Contents(Def);
	TArray<int32> Taken = GetTaken();
	if (EvsChest::IsEmpty(Contents, Taken))
	{
		OutMessage = TEXT("宝箱は空っぽだ");
		return false;
	}
	// 入る分だけ渡し、渡した数を行ごとに記録する。渡せなかった分は箱に残る（DEC-246）。
	const TArray<int32> Give = EvsChest::Receivable(Contents, Taken, Inventory->GetState());
	TArray<FString> Got;
	bool bRefused = false;
	for (int32 Row = 0; Row < Contents.Num(); ++Row)
	{
		if (Give[Row] <= 0)
		{
			continue;
		}
		if (!Inventory->AddItem(Contents[Row].Item, Give[Row]))
		{
			bRefused = true;	// 品のデータが無いなど。印は付けず、中身は箱に残す。
			continue;
		}
		if (Taken[Row] > 0)
		{
			Progress->ClearFlag(EvsChest::TakenFlag(Def.Id, Row, Taken[Row]));
		}
		Taken[Row] += Give[Row];
		// 受け取った数は、行を全部受け取ったときも記録する（ほかの行が残っている間、この行をもう一度渡さないため）。
		Progress->SetFlag(EvsChest::TakenFlag(Def.Id, Row, Taken[Row]));
		const FEvsItemDef* Item = Master->Get().FindItem(Contents[Row].Item);
		Got.Add(FString::Printf(TEXT("%s を %d 個"), Item ? *Item->Name : *Contents[Row].Item.ToString(), Give[Row]));
	}
	const bool bEmpty = EvsChest::IsEmpty(Contents, Taken);
	if (bEmpty)
	{
		// 全部受け取った：行ごとの印を消し、空の印だけを持つ（前からの保存と同じ形）。
		for (int32 Row = 0; Row < Contents.Num(); ++Row)
		{
			for (int32 Count = 1; Count <= Contents[Row].Count; ++Count)
			{
				Progress->ClearFlag(EvsChest::TakenFlag(Def.Id, Row, Count));
			}
		}
		Progress->SetFlag(GetFlagName());
	}
	RefreshVisual();
	if (Got.Num() == 0)
	{
		OutMessage = bRefused ? FString(TEXT("宝箱の中身を受け取れなかった")) : FString(TEXT("持ち物がいっぱいで、宝箱の中身を受け取れなかった（同じ品は 99 個まで）"));
		return false;
	}
	if (UEvsAudioSubsystem* Audio = GetGameSubsystem<UEvsAudioSubsystem>(this))
	{
		Audio->RequestCue(TEXT("ChestOpen"));
	}
	// 移動の魔法（フライ）の品を受け取ったら、パーティー全体の印を立てる（原作の ROM どおり。誰でも唱えられる）。
	// ステップの巻物も同じ（印は magic.step）。
	bool bLearnedFly = false;
	bool bLearnedStep = false;
	for (int32 Row = 0; Row < Contents.Num(); ++Row)
	{
		const FEvsItemDef* RowItem = Give[Row] > 0 ? Master->Get().FindItem(Contents[Row].Item) : nullptr;
		if (RowItem && !RowItem->GrantsTravel.IsNone() && Inventory->GetCount(Contents[Row].Item) > 0)
		{
			if (RowItem->GrantsTravel == FName(TEXT("Step")))
			{
				Progress->SetFlag(FName(TEXT("magic.step")));
				bLearnedStep = true;
			}
			else
			{
				Progress->SetFlag(FName(TEXT("magic.fly")));
				bLearnedFly = true;
			}
		}
	}
	OutMessage = FString::Join(Got, TEXT("、")) + TEXT("手に入れた");
	if (bLearnedFly)
	{
		OutMessage += TEXT("（フライを 全員が唱えられる。持ち物の画面で選ぶ）");
	}
	if (bLearnedStep)
	{
		OutMessage += TEXT("（ステップを 全員が唱えられる。持ち物の画面で選ぶ）");
	}
	if (!bEmpty)
	{
		OutMessage += TEXT("。持ち物がいっぱいで、残りは宝箱に入ったまま（同じ品は 99 個まで）");
	}
	return true;
}

// ================= AEvsPlayerCharacter =================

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
	if (!Value.IsNearlyZero())
	{
		bCameraResetting = false;	// 戻る途中でも、手で動かせばそちらに従う
	}
	AddControllerYawInput(Value.X);
	AddControllerPitchInput(-Value.Y);
}

void AEvsPlayerCharacter::ZoomInput(float Value)
{
	DesiredArmCm = EvsCamera::ZoomStep(DesiredArmCm, Value);
}

void AEvsPlayerCharacter::BeginCameraReset()
{
	if (!Controller || bCameraHeld)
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
		Audio->RequestCue(TEXT("PlayerAttack"));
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
	GetCharacterMovement()->MaxWalkSpeed = BaseSpeed * (FootingUnits ? FootingUnits->GetFootingScaleAt(GetActorLocation()) : 1.f);
	KeepOutOfWater();
	UpdateCamera(DeltaSeconds);
	TryBumpAttack();
	// 会話の窓（DEC-291）：相手から離れたら閉じる。話せる人へ歩いてぶつかると話し始める。
	if (AEvsGameMode* GameMode = GetWorld()->GetAuthGameMode<AEvsGameMode>(); GameMode && !GetWorld()->IsPaused())
	{
		GameMode->UpdateDialogue(GetFeetLocation(), IsDown() ? FVector2D::ZeroVector : GetRecentMoveDirection());
		GameMode->UpdateChapter(GetFeetLocation());
		GameMode->UpdateTalkerPresence();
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
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (!It->Implements<UEvsInteractable>() || !IsValid(*It))
		{
			continue;
		}
		EvsInteract::FCandidate Candidate;
		Candidate.Location = FVector2D(It->GetActorLocation());
		Candidate.Name = It->GetName();
		Candidates.Add(Candidate);
		Actors.Add(*It);
	}
	const int32 Index = EvsInteract::PickTarget(FVector2D(GetActorLocation()), FVector2D(GetActorForwardVector()), Candidates, InteractRadiusCm);
	return Actors.IsValidIndex(Index) ? Actors[Index] : nullptr;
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

// ================= AEvsPlayerController =================

namespace
{
	// 右スティックでカメラを回す速さ（スティックを端まで倒したときの 1 秒あたりの量。設定の「カメラの速さ」がさらに掛かる）。【仮】
	constexpr double PadLookDegreesPerSecond = 40.0;
	// LB・RB で寄り引きする速さ（押している間の 1 秒あたり。ホイール 1 目盛りが 1。ZoomInput が 1 あたり 150cm 動かす）。【仮】
	constexpr double PadZoomNotchesPerSecond = 5.0;
}

AEvsPlayerController::AEvsPlayerController()
{
	bShowMouseCursor = false;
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
	InteractAction = MakeAction(TEXT("IA_Interact"), EInputActionValueType::Boolean, false);
	PauseAction = MakeAction(TEXT("IA_Pause"), EInputActionValueType::Boolean, true);
	// 号令・持ち物の表示は、一時停止の間も出せる（決定記録 DEC-037）。
	OrderFollowAction = MakeAction(TEXT("IA_OrderFollow"), EInputActionValueType::Boolean, true);
	OrderAttackAction = MakeAction(TEXT("IA_OrderAttack"), EInputActionValueType::Boolean, true);
	OrderHoldAction = MakeAction(TEXT("IA_OrderHold"), EInputActionValueType::Boolean, true);
	OrderGoHereAction = MakeAction(TEXT("IA_OrderGoHere"), EInputActionValueType::Boolean, true);
	OrderAttackThisAction = MakeAction(TEXT("IA_OrderAttackThis"), EInputActionValueType::Boolean, true);
	InventoryAction = MakeAction(TEXT("IA_Inventory"), EInputActionValueType::Boolean, true);
	PotionAction = MakeAction(TEXT("IA_Potion"), EInputActionValueType::Boolean, false);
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
	MappingContext->MapKey(PotionAction, EKeys::Q);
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
		{ TEXT("potion"), PotionAction }, { TEXT("pause"), PauseAction }, { TEXT("order_follow"), OrderFollowAction },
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
	if (HandleDevUiPadKey(Params))
	{
		return true;	// テスト用メニューのゲームパッド操作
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
	// デスアイの目が光ったら知らせる（前ぶれの 2 秒の間に、正面から外れれば避けられる。説明書の伝承 0 章の (2)）。
	if (const UEvsUnitSubsystem* GazeUnits = GetWorld() ? GetWorld()->GetSubsystem<UEvsUnitSubsystem>() : nullptr)
	{
		if (GazeUnits->GazeStartCount > SeenGazeCount)
		{
			Notify(TEXT("デスアイの目が光った！　正面から離れろ"));
		}
		SeenGazeCount = GazeUnits->GazeStartCount;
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
	else if (Action == TEXT("potion")) { OnUsePotion(); }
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
	Input->BindAction(PotionAction, ETriggerEvent::Started, this, &AEvsPlayerController::OnUsePotion);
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
	if (UEvsNoticeSubsystem* Notice = GetGameSubsystem<UEvsNoticeSubsystem>(this))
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
	default: break;
	}
}

void AEvsPlayerController::OnPadA()
{
	if (bPointByPad && PointMode != EvsMouseInput::EPointMode::None && IsFreePlay())
	{
		RunPadPoint();	// 地面の印で行き先・攻める敵を決める（DEC-295）
		return;
	}
	RunPadAct(static_cast<uint8>(EvsPadInput::ResolveA(IsFreePlay())));
}

void AEvsPlayerController::OnPadB()
{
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
	RunPadAct(static_cast<uint8>(EvsPadInput::ResolveB(IsFreePlay())));
}

void AEvsPlayerController::OnPadDir(uint8 Dir, bool bFromStick)
{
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
	Notify(TEXT("十字キーの左右で仲間を選ぶ・上で足す・下で写っている全員・B で選びを消す"));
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
		Notify(FString::Printf(TEXT("仲間を %d 人 選んだ（RT で号令の輪）"), SelectedPersons.Num()));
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
		Notify(PointMode == EvsMouseInput::EPointMode::GoHere ? TEXT("左スティックで印を行き先へ動かし、A で決める（B でやめる）") : TEXT("左スティックで印を敵へ合わせ、A で決める（B でやめる）"));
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
			Units->SpatialHash.ForEachInRadius(PadMarker, EnemySnapCm, [&](const FEvsSpatialEntry& Entry, double DistSq)
			{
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
		Notify(TEXT("印を敵へ近づけてください（B でやめる）"));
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

EvsMouseInput::EPick AEvsPlayerController::PickAt(const FVector2D& Screen, int32& OutUnitId, AActor*& OutActor, FVector& OutGround) const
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
	if (!GetWorld()->LineTraceSingleByChannel(Hit, Origin, Origin + Direction * EvsMouseInput::PickRangeCm, ECC_Visibility, Params))
	{
		return EPick::Nothing;
	}
	OutGround = Hit.ImpactPoint;
	// 話す・調べる相手（アクター）に当たった。
	if (AActor* HitActor = Hit.GetActor(); HitActor && HitActor->Implements<UEvsInteractable>())
	{
		OutActor = HitActor;
		return EPick::Talkable;
	}
	// 人物（大勢の人物は当たりを持たない。当たった点の近くの人物を画面に写し、矢印にいちばん近い人を拾う）。主人公は拾わない。
	if (const UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>())
	{
		int32 ViewX = 0, ViewY = 0;
		GetViewportSize(ViewX, ViewY);
		double Best = EvsMouseInput::PickScreenPxFor(ViewX);
		EEvsTeam BestTeam = EEvsTeam::Ally;
		const int32 Leader = Units->GetLeaderUnitId();
		Units->SpatialHash.ForEachInRadius(Hit.ImpactPoint, EvsMouseInput::PickSearchCm, [&](const FEvsSpatialEntry& Entry, double)
		{
			if (Entry.UnitId == Leader)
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
		});
		if (OutUnitId != 0)
		{
			return BestTeam == EEvsTeam::Enemy ? EPick::Enemy : EPick::Ally;
		}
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
	FVector Ground;
	const EPick Pick = PickAt(Screen, UnitId, Actor, Ground);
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
			const int32 PersonId = Units->GetUnitPersonId(UnitId);
			if (PersonId > 0)
			{
				// 選んだ仲間のダブルクリックで号令の輪（DEC-293）。何人も選んでいる中の 1 人は、ダブルクリックでないと分かってから選び直す。
				switch (ResolveAllyClick(AllyClickMemo, SelectedPersons, PersonId, Screen, GetWorld()->GetRealTimeSeconds(), IsShiftDown()))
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
	switch (Item)
	{
	case ERingItem::Follow: GameMode->OrderPersons(RingPersons, EEvsPartyOrder::Follow, Message); break;
	case ERingItem::Attack: GameMode->OrderPersons(RingPersons, EEvsPartyOrder::Attack, Message); break;
	case ERingItem::Hold: GameMode->OrderPersons(RingPersons, EEvsPartyOrder::Hold, Message); break;
	default:
		// 行き先・攻める敵は、次の左クリックで指す。
		PointMode = PointModeFor(Item);
		if (bPointByPad)
		{
			return;	// コントローラーの輪から：知らせは呼んだ側（地面の印の使い方）が出す
		}
		Notify(PointMode == EPointMode::GoHere ? TEXT("行き先の地面をクリック（右クリックでやめる）") : TEXT("攻める敵をクリック（右クリックでやめる）"));
		return;
	}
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
	const EPick Pick = PickAt(Screen, UnitId, Actor, Ground);
	UE_LOG(LogEvsGame, Log, TEXT("マウス：指した先 %d・人物 %d・指し方 %d"), (int32)Pick, UnitId, (int32)PointMode);
	if (!GameMode || !PointAccepts(PointMode, Pick))
	{
		// 合わないものを指した：指し方はそのまま（もう一度指せる）。
		Notify(PointMode == EPointMode::GoHere ? TEXT("地面をクリックしてください（右クリックでやめる）") : TEXT("敵をクリックしてください（右クリックでやめる）"));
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

void AEvsPlayerController::TickMouse()
{
	using namespace EvsMouseInput;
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

void AEvsPlayerController::OnInteract()
{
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
	if (!CanUseGameplayInput())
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
	const bool bOrder = RingItem == ERingItem::Follow || RingItem == ERingItem::Attack || RingItem == ERingItem::Hold;
	const EEvsPartyOrder Orders[] = { EEvsPartyOrder::Follow, EEvsPartyOrder::Attack, EEvsPartyOrder::Hold };
	if (IsPartyTabOpen())
	{
		if (bOrder)
		{
			IssueOrderKey(Orders[Item]);
		}
		return;
	}
	if (!CanUseGameplayInput() || bPadRing || (bPointByPad && PointMode != EPointMode::None))
	{
		return;
	}
	if (!bRingOpen && SelectedPersons.Num() == 0 && bOrder)
	{
		IssueOrderKey(Orders[Item]);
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
	if (IsPartyTabOpen())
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
		FString Message;
		GameMode->EquipBest(Party->GetSelectedPersonId(), Message);
		Notify(Message);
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
	UE_LOG(LogEvsGame, Log, TEXT("キーボード：R で号令の輪を開いた・相手 %d 人（選び %d 人）"), RingPersons.Num(), SelectedPersons.Num());
	Notify(TEXT("← → で号令を選び Enter で決める（数字キーでもよい・Esc でやめる）"));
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
		Notify(TEXT("Ctrl を押したまま ← → で仲間を選ぶ・↑ で足す・↓ で写っている全員・Esc で選びを消す"));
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
			Notify(FString::Printf(TEXT("仲間を %d 人 選んだ（R で号令の輪・数字キーで号令）"), SelectedPersons.Num()));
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
	if (Flow && Flow->StartNewGame())
	{
		// 名前の画面は無い。主人公の名は伏せたまま、すぐ遊び始める（DEC-216）。
		ApplyPlayInputMode();
		Notify(TEXT("はじめから始めます"));
	}
}

void AEvsPlayerController::OnToggleInventory()
{
	// 持ち物は、メニューの「持ち物」の項目で見る。
	UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
	if (Flow && Flow->GetState().Screen != EEvsScreen::Title)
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

void AEvsPlayerController::OnConfirm()
{
	UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
	if (!Flow)
	{
		return;
	}
	// 題名で Enter：名前の画面を通らず、すぐ「はじめから」で遊び始める（DEC-216）。
	if (Flow->GetState().Screen == EEvsScreen::Title)
	{
		StartNewFromTitle();
		return;
	}
	// キーボードの号令の輪が開いていれば、Enter で指している項目を選ぶ（DEC-296）。
	if (Flow->GetState().Screen == EEvsScreen::Playing && bKeyRing)
	{
		const int32 Item = KeyRingItem;
		bRingOpen = false;
		bKeyRing = false;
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

void AEvsPlayerController::OnMenu()
{
	UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
	if (!Flow)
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
		Party->MoveItemCursor(-1, OwnedItemCount());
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
		Party->MoveItemCursor(1, OwnedItemCount());
	}
}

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

void AEvsPlayerController::OnUsePotion()
{
	if (!CanUseGameplayInput())
	{
		return;
	}
	if (AEvsGameMode* GameMode = GetWorld()->GetAuthGameMode<AEvsGameMode>())
	{
		// がんやくは同行中の全員に効く（DEC-174）。
		FString Message;
		GameMode->UseHealItemOnParty(PotionItemId, Message);
		Notify(Message);
	}
}

// ================= AEvsHUD =================

void AEvsHUD::DrawHUD()
{
	Super::DrawHUD();
	const AEvsPlayerController* PC = Cast<AEvsPlayerController>(PlayerOwner);
	if (!PC || !Canvas)
	{
		return;
	}
	const FLinearColor Edge(0.55f, 0.85f, 1.f, 1.f);
	// 左ドラッグの囲み（薄い塗りと縁）。
	FBox2D Box;
	if (PC->GetSelectBox(Box))
	{
		const FVector2D Size = Box.GetSize();
		DrawRect(FLinearColor(0.55f, 0.85f, 1.f, 0.12f), Box.Min.X, Box.Min.Y, Size.X, Size.Y);
		DrawLine(Box.Min.X, Box.Min.Y, Box.Max.X, Box.Min.Y, Edge, 1.5f);
		DrawLine(Box.Max.X, Box.Min.Y, Box.Max.X, Box.Max.Y, Edge, 1.5f);
		DrawLine(Box.Max.X, Box.Max.Y, Box.Min.X, Box.Max.Y, Edge, 1.5f);
		DrawLine(Box.Min.X, Box.Max.Y, Box.Min.X, Box.Min.Y, Edge, 1.5f);
	}
	// 選んだ仲間の頭の上に、下向きの三角の印。
	const AEvsGameMode* GameMode = GetWorld() ? GetWorld()->GetAuthGameMode<AEvsGameMode>() : nullptr;
	const UEvsUnitSubsystem* Units = GetWorld() ? GetWorld()->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	if (!GameMode || !Units)
	{
		return;
	}
	for (const int32 PersonId : PC->GetSelectedPersons())
	{
		FVector Feet;
		if (!Units->GetUnitLocation(GameMode->FindCompanionUnitId(PersonId), Feet))
		{
			continue;
		}
		const FVector At = Project(Feet + FVector(0.0, 0.0, 230.0));
		if (At.Z <= 0.0)
		{
			continue;	// カメラの後ろ
		}
		const float X = At.X, Y = At.Y;
		// コントローラーで選んでいる途中の候補（十字キーの左右で動く人）は、金色の大きな印（DEC-295）。
		const bool bCandidate = PC->IsPadSelecting() && PersonId == PC->GetPadCandidate();
		const FLinearColor Color = bCandidate ? FLinearColor(1.f, 0.82f, 0.3f, 1.f) : Edge;
		const float W = bCandidate ? 13.f : 9.f, H = bCandidate ? 17.f : 12.f;
		DrawLine(X - W, Y - H, X + W, Y - H, Color, 3.f);
		DrawLine(X + W, Y - H, X, Y, Color, 3.f);
		DrawLine(X, Y, X - W, Y - H, Color, 3.f);
	}
}

void AEvsHUD::BeginPlay()
{
	Super::BeginPlay();
	UGameViewportClient* Viewport = GetWorld() ? GetWorld()->GetGameViewport() : nullptr;
	if (!Viewport)
	{
		return;	// 画面なしの実行では表示を作らない
	}
	SAssignNew(Widget, SEvsHudWidget).OwnerHud(this);
	Viewport->AddViewportWidgetContent(Widget.ToSharedRef(), 10);
}

void AEvsHUD::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (Widget.IsValid())
	{
		Widget->ReleaseGuideArrows();
	}
	if (Widget.IsValid())
	{
		if (UGameViewportClient* Viewport = GetWorld() ? GetWorld()->GetGameViewport() : nullptr)
		{
			Viewport->RemoveViewportWidgetContent(Widget.ToSharedRef());
		}
		Widget.Reset();
	}
	Super::EndPlay(EndPlayReason);
}

// ================= AEvsGameMode =================

AEvsGameMode::AEvsGameMode()
{
	DefaultPawnClass = AEvsPlayerCharacter::StaticClass();
	PlayerControllerClass = AEvsPlayerController::StaticClass();
	HUDClass = AEvsHUD::StaticClass();
}

void AEvsGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	Super::InitGame(MapName, Options, ErrorMessage);
	if (CVarAutoBuildScenario.GetValueOnGameThread() != 0)
	{
		BuildScene();
	}
}

void AEvsGameMode::BuildScene()
{
	UWorld* World = GetWorld();
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	if (!World || !Master || !Master->IsLoaded())
	{
		UE_LOG(LogEvsGame, Error, TEXT("マスターデータを読めていないため、場面を組み立てられません"));
		return;
	}
	const FEvsScenarioDef& Scenario = Master->Get().Scenario;

	// 世界のレベル（W1 など）なら、地形と光はレベルのものを使う（DEC-143）。
	AEvsWorldInfo* LevelInfo = nullptr;
	for (TActorIterator<AEvsWorldInfo> It(World); It; ++It)
	{
		if (It->Towns.Num() > 0 && (Scenario.WorldId.IsEmpty() || It->WorldId == Scenario.WorldId))
		{
			LevelInfo = *It;
			break;
		}
	}
	LevelEnemyGroups = LevelInfo ? LevelInfo->EnemyGroups : TArray<FEvsWorldEnemyGroup>();	// 世界の文書の敵の群れ（SpawnEnemies が仮の場面の群れと両方出す。DEC-287）
	LevelChests = LevelInfo ? LevelInfo->Chests : TArray<FEvsWorldChest>();	// 世界の文書の宝箱（SpawnChests が仮の場面の宝箱と両方出す。DEC-289）
	// 世界のダンジョン（DEC-290）：並びは SpawnDungeons が組み立て、中の宝箱と敵の群れは野のものと同じく出す（位置は世界座標）。
	LevelDungeons = LevelInfo ? LevelInfo->Dungeons : TArray<FEvsWorldDungeon>();
	for (const FEvsWorldDungeon& Dungeon : LevelDungeons)
	{
		LevelChests.Append(Dungeon.Chests);
		LevelEnemyGroups.Append(Dungeon.EnemyGroups);
	}
	if (!Scenario.WorldId.IsEmpty() && !LevelInfo)
	{
		// 自動の試験は空の試験の世界で場面を組み立てるので、代わりの地形は想定どおり（知らせだけ）。実際のゲームでは警告にする。
		if (GIsAutomationTesting)
		{
			UE_LOG(LogEvsGame, Display, TEXT("場面の世界 %s のレベルが開いていません（自動の試験の世界）。コードで作る小さな地形で代えます"), *Scenario.WorldId);
		}
		else
		{
			UE_LOG(LogEvsGame, Warning, TEXT("場面の世界 %s のレベルが開いていません。コードで作る小さな地形で代えます"), *Scenario.WorldId);
		}
	}
	ADirectionalLight* LevelSun = nullptr;
	if (LevelInfo)
	{
		for (TActorIterator<ADirectionalLight> It(World); It; ++It)
		{
			if (It->ActorHasTag(TEXT("EVS_Moon")))
			{
				continue;	// 昼夜の見た目が足した月の光は、太陽ではない
			}
			LevelSun = *It;
			break;
		}
	}
	// 光と空。
	if (ADirectionalLight* Sun = LevelSun ? LevelSun : World->SpawnActor<ADirectionalLight>(FVector::ZeroVector, FRotator(-50.0, 35.0, 0.0)))
	{
		Sun->GetLightComponent()->SetMobility(EComponentMobility::Movable);
		if (UDirectionalLightComponent* SunLight = Cast<UDirectionalLightComponent>(Sun->GetLightComponent()))
		{
			SunLight->SetAtmosphereSunLight(true);
		}
		// 太陽の向きは、時刻に合わせて動かす（昼夜）。
		if (UEvsWorldTimeSubsystem* Time = World->GetSubsystem<UEvsWorldTimeSubsystem>())
		{
			Time->WeatherSeed = Scenario.TerrainSeed;
			Time->SetSun(Sun);
		}
	}
	if (!LevelInfo)
	{
		World->SpawnActor<ASkyAtmosphere>();
	}
	if (ASkyLight* Sky = LevelInfo ? nullptr : World->SpawnActor<ASkyLight>())
	{
		Sky->GetLightComponent()->SetMobility(EComponentMobility::Movable);
		Sky->GetLightComponent()->SetRealTimeCapture(true);
	}
	if (!LevelInfo)
	{
		World->SpawnActor<AExponentialHeightFog>();
	}
	// 空の光・霧・月を、昼夜と天候の見た目の役へ渡す（空と明るさと雨。遊びの数値には効かせない）。
	if (UEvsWorldTimeSubsystem* Time = World->GetSubsystem<UEvsWorldTimeSubsystem>())
	{
		Time->CollectSky();
	}

	// 地形。【暫定】計算で作るなだらかな地形を、動的メッシュで表示する（世界のレベルでは作らない）。
	FEvsTerrainSettings Settings;
	Settings.Seed = Scenario.TerrainSeed;
	const TArray<FEvsMountainDef> NoMountains;
	const FEvsTerrainSampler Sampler(Settings, NoMountains);
	if (!LevelInfo)
	{
		if (AEvsWorldInfo* Info = World->SpawnActor<AEvsWorldInfo>())
		{
			Info->WorldId = TEXT("minimal");
			Info->SetTerrain(Settings, NoMountains);
		}
		if (AEvsTerrainActor* Terrain = World->SpawnActor<AEvsTerrainActor>())
		{
			Terrain->Build(Sampler, 0.0, 0.0, Scenario.TerrainSizeM, Scenario.TerrainCellM);
		}
	}

	// 場面の位置の基準：世界のレベルなら基準の町の広場、そうでなければ原点。
	ScenarioOrigin = FVector2D::ZeroVector;
	// 施設：先に仮の場面のものへ戻し（再び場面を組み立てても、前の世界の施設を引きずらない）、町のデータがある世界のレベルでだけ差し替える（下の ApplyTownFacilities）。
	if (UEvsMasterDataSubsystem* MasterRw = GetGameSubsystem<UEvsMasterDataSubsystem>(this))
	{
		MasterRw->RestoreLoadedServices();
	}
	// 笛・フライの行き先と、町に入った記録に使う町の円（世界のレベルの町の目印。コードで作る小さな地形には町が無い）。
	TravelTowns.Reset();
	bHasStartTown = false;
	if (LevelInfo)
	{
		if (const FEvsTownAnchor* StartAnchor = LevelInfo->FindTown(LevelInfo->StartTownId))
		{
			bHasStartTown = true;
			StartTownId = FName(*StartAnchor->TownId);
			StartTownPlazaM = StartAnchor->PlazaM;
		}
		for (const FEvsTownAnchor& Anchor : LevelInfo->Towns)
		{
			EvsTravel::FTownSite Site;
			Site.Id = FName(*Anchor.TownId);
			Site.Name = Anchor.Name;
			Site.Center = Anchor.PlazaM;
			Site.RadiusM = Anchor.RadiusM;
			TravelTowns.Add(Site);
		}
	}
	ApplyTownFacilities(LevelInfo);	// 世界のレベルでなければ、仮の場面の施設のままと記録するだけ
	// 足場の悪い所（ぬかるみ・岩場）：いまの世界の ID と合う領域だけを、人物の仕組みへ渡す（作り直すたびに入れ替える。合うものが無ければ空）。
	if (UEvsUnitSubsystem* FootingUnits = World->GetSubsystem<UEvsUnitSubsystem>())
	{
		FootingUnits->SetFootingAreas(EvsFootingData::Select(Master->Get().Footing, LevelInfo ? LevelInfo->WorldId : FString(TEXT("minimal"))));
	}
	TerrainWorldId = LevelInfo ? LevelInfo->WorldId : FString(TEXT("minimal"));
	if (LevelInfo)
	{
		const FString AnchorId = Scenario.AnchorTown.IsEmpty() ? LevelInfo->StartTownId : Scenario.AnchorTown;
		if (Scenario.AnchorTown.IsEmpty() && LevelInfo->bHasScenarioField)
		{
			// 仮の場面は、始めの町の外の開けた所にまとめて置く（利用者の決定。DEC-143）。
			ScenarioOrigin = LevelInfo->ScenarioFieldM;
			UE_LOG(LogEvsGame, Display, TEXT("世界 %s のレベルで始めます：仮の場面の中心 (%.0f, %.0f)"), *LevelInfo->WorldId, ScenarioOrigin.X, ScenarioOrigin.Y);
		}
		else if (const FEvsTownAnchor* Anchor = LevelInfo->FindTown(AnchorId))
		{
			ScenarioOrigin = Anchor->PlazaM;
			UE_LOG(LogEvsGame, Display, TEXT("世界 %s のレベルで始めます：基準の町 %s（%s）の広場 (%.0f, %.0f)"), *LevelInfo->WorldId, *Anchor->TownId, *Anchor->Name, Anchor->PlazaM.X, Anchor->PlazaM.Y);
		}
		else
		{
			UE_LOG(LogEvsGame, Warning, TEXT("基準の町 %s が世界情報にありません。原点を基準にします"), *AnchorId);
		}
	}

	// 主人公の出発点。高さは地面の高さのサブシステム（世界のレベルでは歩く面の高さの表）から。
	const UEvsGroundSubsystem* StartGround = World->GetSubsystem<UEvsGroundSubsystem>();
	FVector2D StartM = ScenarioOrigin + Scenario.PlayerStart;
	// 遊びの試験（-EvsPlayTest）は、仮の場面の手順を確かめるので、仮の場面で始める。
	if (CVarChapterStart.GetValueOnGameThread() != 0 && !EvsPlayTest::IsRequested())
	{
		// 「はじめから」は第 1 章の町で始める（DEC-318）。その町が無い世界では仮の場面のまま。
		const FEvsChapterDef* First = EvsChapter::Find(Master->Get().Chapters, EvsChapter::FirstChapter);
		FVector2D TownM;
		if (First && GetChapterTownCenterM(*First, TownM))
		{
			StartM = TownM + First->Start;
			UE_LOG(LogEvsGame, Display, TEXT("はじめからは第 %d 章「%s」の町 %s で始めます (%.0f, %.0f)"), First->Number, *First->Title, *First->Town, StartM.X, StartM.Y);
		}
	}
	StartLocation = FVector(StartM.X * 100.0, StartM.Y * 100.0,
		LevelInfo && StartGround && StartGround->HasTerrain() ? StartGround->GetGroundZ(StartM.X * 100.0, StartM.Y * 100.0) : Sampler.BaseHeight(StartM.X, StartM.Y) * 100.0);
	PlayerStart = World->SpawnActor<APlayerStart>(StartLocation + FVector(0.0, 0.0, 120.0), FRotator::ZeroRotator);
	bSceneBuilt = true;
}

AActor* AEvsGameMode::ChoosePlayerStart_Implementation(AController* Player)
{
	if (PlayerStart)
	{
		return PlayerStart;
	}
	return Super::ChoosePlayerStart_Implementation(Player);
}

void AEvsGameMode::RegisterBehaviors()
{
	UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	if (!Units || !Master)
	{
		return;
	}
	// 種類ごとの仮の見た目（DEC-178）。
	const TArray<FEvsUnitTypeDef>& Types = Master->Get().UnitTypes;
	for (int32 Index = 0; Index < Types.Num(); ++Index)
	{
		static const TCHAR* Names[] = { TEXT("Cube"), TEXT("Sphere"), TEXT("Cylinder"), TEXT("Cone") };
		for (int32 Shape = 0; Shape < UE_ARRAY_COUNT(Names); ++Shape)
		{
			if (Types[Index].VisualShape == Names[Shape])
			{
				FEvsTypeVisual Visual;
				Visual.Shape = static_cast<EEvsShape>(Shape);
				Visual.Color = Types[Index].VisualColor;
				Visual.Scale = FMath::Max(0.2f, Types[Index].VisualScale);
				Units->SetTypeVisual(Index, Visual);
			}
		}
	}
	// 行動ブロックの「いちばん近い敵の種類が」のため、種類の番号 → ID を渡す（DEC-196）。
	TArray<FName> TypeIds;
	for (const FEvsUnitTypeDef& Type : Types)
	{
		TypeIds.Add(Type.Id);
	}
	Units->SetTypeIds(TypeIds);
	// 編集中のプログラム（始めは GameData/behaviors.json の写し、読み込んだ後は保存した内容）を登録する。
	const UEvsBehaviorEditSubsystem* Edit = GetGameSubsystem<UEvsBehaviorEditSubsystem>(this);
	for (const FEvsBehaviorProgram& Program : Edit ? Edit->GetPrograms() : Master->Get().Behaviors)
	{
		TArray<FString> Errors;
		if (Units->RegisterBehaviorProgram(Program, Errors) == INDEX_NONE)
		{
			for (const FString& Error : Errors)
			{
				UE_LOG(LogEvsGame, Error, TEXT("行動プログラムを登録できません: %s"), *Error);
			}
		}
	}
}

int32 AEvsGameMode::FindBehaviorIndex(const FString& Name) const
{
	const UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	return Units ? Units->FindBehaviorProgram(Name) : INDEX_NONE;
}

void AEvsGameMode::ApplyTownFacilities(const AEvsWorldInfo* LevelInfo)
{
	UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	if (!Master || !LevelInfo || Master->Get().Towns.Towns.Num() == 0)
	{
		// 世界のレベルでない（試験の小さな世界など）か、町のデータが無い：仮の場面の施設のまま。
		UE_LOG(LogEvsGame, Display, TEXT("施設は仮の場面のもの（scenario_minimal.json）を使います（%s）"), LevelInfo ? TEXT("towns.json が空か、ありません") : TEXT("世界のレベルではありません"));
		return;
	}
	TArray<EvsTownData::FTownRef> WorldTowns;
	for (const FEvsTownAnchor& Anchor : LevelInfo->Towns)
	{
		EvsTownData::FTownRef Ref;
		Ref.Id = FName(*Anchor.TownId);
		Ref.Name = Anchor.Name;
		Ref.PlazaM = Anchor.PlazaM;
		Ref.InnDoorsM = Anchor.InnDoorsM;
		WorldTowns.Add(Ref);
	}
	const EvsTownData::FBuildResult Result = EvsTownData::Build(Master->Get().Towns, WorldTowns, StartTownId, Master->GetLoadedServices());
	for (const FString& Warning : Result.Warnings)
	{
		UE_LOG(LogEvsGame, Warning, TEXT("町のデータ: %s"), *Warning);
	}
	UE_LOG(LogEvsGame, Display, TEXT("%s"), *Result.Summary);
	if (Result.bUseTownData)
	{
		Master->SetActiveServices(Result.Services);
	}
}

void AEvsGameMode::SpawnServices()
{
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const UEvsGroundSubsystem* Ground = GetWorld()->GetSubsystem<UEvsGroundSubsystem>();
	if (!Master)
	{
		return;
	}
	for (AEvsServicePoint* Old : Services)
	{
		if (Old)
		{
			Old->Destroy();
		}
	}
	Services.Reset();
	for (const FEvsServiceDef& Def : Master->Get().Scenario.Services)
	{
		const FVector2D PlaceM = GetServicePositionM(Def);
		FVector Location(PlaceM.X * 100.0, PlaceM.Y * 100.0, 0.0);
		Location.Z = (Ground && Ground->HasTerrain() ? Ground->GetGroundZ(Location.X, Location.Y) : 0.0) + 110.0;
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (AEvsServicePoint* Point = GetWorld()->SpawnActor<AEvsServicePoint>(Location, FRotator::ZeroRotator, Params))
		{
			Point->Setup(Def);
			Services.Add(Point);
		}
	}
}

void AEvsGameMode::SpawnTalkers()
{
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const UEvsGroundSubsystem* Ground = GetWorld()->GetSubsystem<UEvsGroundSubsystem>();
	if (!Master)
	{
		return;
	}
	for (const FEvsTalkerDef& Def : Master->Get().Scenario.Talkers)
	{
		FVector2D BaseM = ScenarioOrigin;
		if (!Def.Town.IsEmpty())
		{
			// 物語の章の人：世界のその町の中心からのずれ。町が無い世界（仮の世界・試験の世界）では出さない。
			const EvsTravel::FTownSite* Town = TravelTowns.FindByPredicate([&Def](const EvsTravel::FTownSite& T) { return T.Id == FName(*Def.Town); });
			if (!Town)
			{
				continue;
			}
			BaseM = Town->Center;
		}
		else if (!Def.Dungeon.IsEmpty())
		{
			// 世界のダンジョンの中に立つ人（第 6 章の古い水路。DEC-324）：そのダンジョンが無い世界では出さない。
			const FEvsWorldDungeon* In = LevelDungeons.FindByPredicate([&Def](const FEvsWorldDungeon& D) { return D.Key == Def.Dungeon; });
			if (!In || !EvsDungeonPlacement::TalkerSpot(In->Layout, Def.Spot, BaseM))
			{
				continue;
			}
		}
		else if (!Def.NearService.IsNone())
		{
			// 施設のそばに立つ人（いずみの詩人）：その施設が無い世界（町のデータを使わない試験の世界など）では出さない。
			const FEvsServiceDef* Near = Master->Get().Scenario.Services.FindByPredicate([&Def](const FEvsServiceDef& S) { return S.Id == Def.NearService; });
			if (!Near)
			{
				continue;
			}
			BaseM = GetServicePositionM(*Near);
		}
		FVector Location((BaseM.X + Def.Location.X) * 100.0, (BaseM.Y + Def.Location.Y) * 100.0, 0.0);
		Location.Z = (Ground && Ground->HasTerrain() ? Ground->GetGroundZ(Location.X, Location.Y) : 0.0) + 90.0;
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (AEvsTalker* Talker = GetWorld()->SpawnActor<AEvsTalker>(Location, FRotator::ZeroRotator, Params))
		{
			Talker->Setup(Def);
			Talkers.Add(Talker);
		}
	}
}

namespace
{
	double EvsDialogueNow(double Now)
	{
		return Now >= 0.0 ? Now : FPlatformTime::Seconds();
	}
}

bool AEvsGameMode::Talk(FName TalkerId, FString& OutSpeaker, FString& OutLine)
{
	return StartTalkEvent(TalkerId, TEXT("talk"), OutSpeaker, OutLine);
}

EvsEvent::FContext AEvsGameMode::MakeEventContext()
{
	EvsEvent::FContext Context;
	TWeakObjectPtr<AEvsGameMode> Self = this;
	Context.HasFlag = [Self](FName Flag)
	{
		const UEvsProgressSubsystem* Progress = Self.IsValid() ? GetGameSubsystem<UEvsProgressSubsystem>(Self.Get()) : nullptr;
		return Progress && Progress->HasFlag(Flag);
	};
	Context.SetFlag = [Self](FName Flag)
	{
		UEvsProgressSubsystem* Progress = Self.IsValid() ? GetGameSubsystem<UEvsProgressSubsystem>(Self.Get()) : nullptr;
		if (!Progress || Progress->HasFlag(Flag))
		{
			return;
		}
		Progress->SetFlag(Flag);
		UEvsNoticeSubsystem* Notice = GetGameSubsystem<UEvsNoticeSubsystem>(Self.Get());
		// 章の手順の印は、章の仕組みが新しい目的を知らせるので、ここでは知らせない（DEC-318）。
		const UEvsMasterDataSubsystem* FlagMaster = GetGameSubsystem<UEvsMasterDataSubsystem>(Self.Get());
		const bool bChapterFlag = FlagMaster && FlagMaster->Get().Chapters.Chapters.ContainsByPredicate([Flag](const FEvsChapterDef& Chapter)
		{
			auto InSteps = [Flag](const TArray<FEvsChapterStepDef>& Steps) { return Steps.ContainsByPredicate([Flag](const FEvsChapterStepDef& Step) { return Step.Flags.Contains(Flag); }); };
			return InSteps(Chapter.Steps) || Chapter.Strands.ContainsByPredicate([&InSteps](const FEvsChapterStrandDef& Strand) { return InSteps(Strand.Steps); });
		});
		if (Notice && !bChapterFlag && Flag.ToString().StartsWith(TEXT("story.")))
		{
			Notice->Post(TEXT("物語が進んだ（【仮】中身は未作成）"));
		}
	};
	Context.Warp = [Self](FName TalkerId)
	{
		if (Self.IsValid())
		{
			Self->PendingWarpTalker = TalkerId;	// 窓が閉じてから移す（窓が開いたまま離れると閉じてしまう）
		}
	};
	Context.Camera = [Self](const FString& Spec)
	{
		if (Self.IsValid())
		{
			Self->EventCameraSpec = Spec;	// 次に窓へ出る台詞から、カメラを移す（DEC-323）
		}
	};
	Context.AtChapter = [Self](FName Chapter, int32 StepNumber)
	{
		const UEvsProgressSubsystem* Progress = Self.IsValid() ? GetGameSubsystem<UEvsProgressSubsystem>(Self.Get()) : nullptr;
		const UEvsMasterDataSubsystem* Master = Self.IsValid() ? GetGameSubsystem<UEvsMasterDataSubsystem>(Self.Get()) : nullptr;
		return Progress && Master && EvsChapter::AtLeast(Master->Get().Chapters, Progress->ChapterId, Progress->ChapterStep, Chapter, StepNumber);
	};
	Context.ClearFlag = [Self](FName Flag)
	{
		if (UEvsProgressSubsystem* Progress = Self.IsValid() ? GetGameSubsystem<UEvsProgressSubsystem>(Self.Get()) : nullptr)
		{
			Progress->ClearFlag(Flag);
		}
	};
	Context.CanReport = [Self](FName QuestId)
	{
		const UEvsQuestSubsystem* Quests = Self.IsValid() ? GetGameSubsystem<UEvsQuestSubsystem>(Self.Get()) : nullptr;
		const FEvsQuestProgress* P = Quests ? EvsQuest::Find(Quests->GetLog(), QuestId) : nullptr;
		return P && P->State == EEvsQuestState::Completed;
	};
	Context.CanOffer = [Self](FName QuestId)
	{
		const UEvsQuestSubsystem* Quests = Self.IsValid() ? GetGameSubsystem<UEvsQuestSubsystem>(Self.Get()) : nullptr;
		const UEvsMasterDataSubsystem* Master = Self.IsValid() ? GetGameSubsystem<UEvsMasterDataSubsystem>(Self.Get()) : nullptr;
		const FEvsQuestDef* Def = Master ? Master->Get().FindQuest(QuestId) : nullptr;
		return Quests && Def && EvsQuest::IsOffered(Quests->GetLog(), *Def);
	};
	Context.Report = [Self](FName QuestId, FString& OutMessage)
	{
		UEvsQuestSubsystem* Quests = Self.IsValid() ? GetGameSubsystem<UEvsQuestSubsystem>(Self.Get()) : nullptr;
		const bool bReported = Quests && Quests->Report(QuestId, OutMessage);
		if (bReported)
		{
			Self->AutoSave(TEXT("クエストを報告した"));
		}
		return bReported;
	};
	Context.Offer = [Self](FName QuestId, FString& OutText)
	{
		const UEvsMasterDataSubsystem* Master = Self.IsValid() ? GetGameSubsystem<UEvsMasterDataSubsystem>(Self.Get()) : nullptr;
		UEvsScreenFlowSubsystem* Flow = Self.IsValid() ? Self->GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>() : nullptr;
		const FEvsQuestDef* Def = Master ? Master->Get().FindQuest(QuestId) : nullptr;
		if (!Def || !Flow || !Flow->OpenQuestOffer(QuestId))
		{
			return false;
		}
		OutText = FString::Printf(TEXT("【依頼】%s：%s"), *Def->Title, *Def->Description);
		return true;
	};
	return Context;
}

void AEvsGameMode::ShowEventLine(FName Who, const FString& Text)
{
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const FEvsTalkerDef* Def = Master ? Master->Get().Scenario.Talkers.FindByPredicate([Who](const FEvsTalkerDef& Talker) { return Talker.Id == Who; }) : nullptr;
	const EvsTalkWindow::FLine Line{ Who == EvsEvent::HeroSpeaker ? GetHeroDisplayName() : Def ? Def->Name : Who.ToString(), Text };
	const UEvsSettingsSubsystem* Settings = GetGameSubsystem<UEvsSettingsSubsystem>(this);
	const double CharsPerSec = EvsTalkWindow::CharsPerSecond(Settings ? Settings->Get().TalkSpeed : FEvsSettings().TalkSpeed);
	EvsTalkWindow::Open(Dialogue, { Line }, EvsDialogueNow(-1.0), CharsPerSec);
	EvsTalkWindow::AddHistory(DialogueHistory, Line);
}

bool AEvsGameMode::StartTalkEvent(FName TalkerId, FName By, FString& OutSpeaker, FString& OutLine)
{
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	const FEvsEventDef* Event = Master ? Master->Get().FindEvent(TalkerId, By) : nullptr;
	if (!Event || !Progress || (Event->bOnce && Progress->HasFlag(EvsEvent::OnceFlag(Event->Id))))
	{
		return false;
	}
	if (const AEvsTalker* Present = FindTalker(TalkerId); Present && !Present->IsPresent())
	{
		return false;	// 章の間だけいる人が、いまはいない（DEC-320）
	}
	// 話す目標のクエスト（DEC-183）は、イベントの中身によらず、話しかけたことで進める。
	if (UEvsQuestSubsystem* Quests = GetGameSubsystem<UEvsQuestSubsystem>(this))
	{
		Quests->NotifyTalk(TalkerId);
	}
	EvsTalkWindow::Close(Dialogue);
	FName Who;
	FString Text;
	const EvsEvent::FRunner::EStop Stop = EventRunner.Start(*Event, MakeEventContext(), Who, Text);
	if (Stop == EvsEvent::FRunner::EStop::Finished)
	{
		return false;	// 窓に出すものが無かった（印だけのイベントなど）
	}
	ShowEventLine(Who, Text);
	DialogueTalker = TalkerId;
	BumpBlockedTalker = TalkerId;	// 話した相手とは、一度離れるまでぶつかっても話し始めない
	OutSpeaker = Dialogue.Lines[0].Speaker;
	OutLine = Dialogue.Lines[0].Text;
	return true;
}

EvsTalkWindow::EStep AEvsGameMode::AdvanceDialogue(double Now)
{
	const EvsTalkWindow::EStep Step = EvsTalkWindow::Advance(Dialogue, EvsDialogueNow(Now));
	if (Step != EvsTalkWindow::EStep::Closed || !EventRunner.IsRunning())
	{
		return Step;
	}
	// 台詞を送り終えたら、イベントの続きを進める。次の台詞があれば窓に出す。
	FName Who;
	FString Text;
	const EvsEvent::FRunner::EStop Stop = EventRunner.Continue(MakeEventContext(), Who, Text);
	if (Stop == EvsEvent::FRunner::EStop::Finished || Text.IsEmpty())
	{
		return EvsTalkWindow::EStep::Closed;
	}
	ShowEventLine(Who, Text);
	if (Now >= 0.0)
	{
		Dialogue.PageShownAt = Now;	// 試験が渡した時刻に合わせる
	}
	return EvsTalkWindow::EStep::NextLine;
}

void AEvsGameMode::CloseDialogue()
{
	EvsTalkWindow::Close(Dialogue);
	EventRunner.Stop();	// 途中で閉じたイベントの残りは行わない
}

void AEvsGameMode::ResetDialogue()
{
	EvsTalkWindow::Close(Dialogue);
	EventRunner.Stop();
	DialogueTalker = NAME_None;
	BumpBlockedTalker = NAME_None;
	DialogueHistory.Reset();
}

bool AEvsGameMode::GetDialogueView(FString& OutSpeaker, FString& OutVisibleText, bool& bOutPageDone, double Now) const
{
	if (!Dialogue.IsOpen())
	{
		return false;
	}
	const double At = EvsDialogueNow(Now);
	OutSpeaker = Dialogue.Lines[Dialogue.Line].Speaker;
	OutVisibleText = EvsTalkWindow::VisibleText(Dialogue, At);
	bOutPageDone = EvsTalkWindow::IsPageDone(Dialogue, At);
	return true;
}

bool AEvsGameMode::UpdateDialogue(const FVector& HeroFeet, const FVector2D& MoveDir)
{
	const UEvsBattleSubsystem* Battle = GetWorld()->GetSubsystem<UEvsBattleSubsystem>();
	const bool bInBattle = Battle && Battle->IsInBattle();
	const FVector2D Hero(HeroFeet);
	// 窓を閉じる：相手から離れたとき・戦闘が始まったとき（時間がたっても閉じない。DEC-291）。
	if (Dialogue.IsOpen())
	{
		// 場面の窓（相手のいない窓。DEC-318）は、離れても閉じない。
		const AEvsTalker* With = FindTalker(DialogueTalker);
		if (bInBattle || (!DialogueTalker.IsNone() && (!With || FVector2D::Distance(Hero, FVector2D(With->GetActorLocation())) > EvsTalkWindow::CloseDistanceCm)))
		{
			CloseDialogue();
		}
	}
	// 話した相手から一度離れたら、またぶつかって話せる。
	if (!BumpBlockedTalker.IsNone())
	{
		const AEvsTalker* Blocked = FindTalker(BumpBlockedTalker);
		if (!Blocked || FVector2D::Distance(Hero, FVector2D(Blocked->GetActorLocation())) > EvsTalkWindow::BumpRearmCm)
		{
			BumpBlockedTalker = NAME_None;
		}
	}
	// ぶつかって話す：窓が閉じていて、戦闘中でなく、遊ぶ画面のとき。
	const UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
	if (Dialogue.IsOpen() || bInBattle || (Flow && !Flow->AllowsGameplayInput()) || (Battle && Battle->IsCommandOpen()) || MoveDir.IsNearlyZero())
	{
		return false;
	}
	for (const AEvsTalker* Talker : Talkers)
	{
		if (Talker && Talker->IsPresent() && EvsTalkWindow::ShouldBumpTalk(Hero, MoveDir, FVector2D(Talker->GetActorLocation()), Talker->GetTalkerId() != BumpBlockedTalker))
		{
			FString Speaker;
			FString Line;
			return StartTalkEvent(Talker->GetTalkerId(), TEXT("bump"), Speaker, Line);
		}
	}
	return false;
}

bool AEvsGameMode::GetChapterTownCenterM(const FEvsChapterDef& Chapter, FVector2D& OutM) const
{
	const EvsTravel::FTownSite* Town = TravelTowns.FindByPredicate([&Chapter](const EvsTravel::FTownSite& T) { return T.Id == FName(*Chapter.Town); });
	if (!Town)
	{
		return false;
	}
	OutM = Town->Center;
	return true;
}

FString AEvsGameMode::GetChapterHudLine() const
{
	const UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const FEvsChapterDef* Chapter = Progress && Master ? EvsChapter::Find(Master->Get().Chapters, Progress->ChapterId) : nullptr;
	return Chapter ? EvsChapter::HudLine(*Chapter, Progress->ChapterStep, [Progress](FName Flag) { return Progress->HasFlag(Flag); }) : FString();
}

void AEvsGameMode::UpdateTalkerPresence()
{
	const UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	if (!Progress || !Master)
	{
		return;
	}
	for (AEvsTalker* Talker : Talkers)
	{
		if (Talker)
		{
			const FEvsTalkerDef& Def = Talker->GetDef();
			Talker->SetPresent(EvsChapter::IsPresent(Master->Get().Chapters, Progress->ChapterId, Progress->ChapterStep, Def.From, Def.Until,
				[Progress](FName Flag) { return Progress->HasFlag(Flag); }));
		}
	}
	ApplyChapterWorldChanges();
	UpdateChapterFoes();
	UpdateSceneCamera();
	UpdateSceneMark();
	ApplyPendingWarp();
}

int32 AEvsGameMode::GetChapterFoeRefugeMode(FName FoeId) const
{
	const FChapterFoeRun* Run = ChapterFoeRuns.Find(FoeId);
	return Run ? Run->Mode : 0;
}

void AEvsGameMode::UpdateFoeRefuge(const FEvsChapterFoeDef& Foe, int32 Unit, const FVector2D& TownM)
{
	UWorld* World = GetWorld();
	UEvsUnitSubsystem* Units = World->GetSubsystem<UEvsUnitSubsystem>();
	UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	FVector At;
	float Hp = 0.f, MaxHp = 0.f;
	if (!Units || !Progress || !Master || !Units->GetUnitLocation(Unit, At) || !Units->GetUnitHealth(Unit, Hp, MaxHp))
	{
		return;
	}
	FChapterFoeRun& Run = ChapterFoeRuns.FindOrAdd(Foe.Id);
	const double Now = World->GetTimeSeconds();
	const double Dt = Run.LastTime < 0.0 ? 0.0 : FMath::Clamp(Now - Run.LastTime, 0.0, 0.2);
	Run.LastTime = Now;
	const FVector2D RefugeCm = (TownM + Foe.Refuge) * 100.0;
	// 逃げ場のそばに味方（主人公か仲間）がいるか。
	bool bGuarded = false;
	TArray<int32> Allies;
	CompanionUnitByPerson.GenerateValueArray(Allies);
	for (TActorIterator<AEvsPlayerCharacter> It(World); It; ++It)
	{
		Allies.Add(It->GetUnitId());
	}
	for (const int32 Ally : Allies)
	{
		FVector AllyAt;
		float AllyHp = 0.f, AllyMax = 0.f;
		if (Ally != 0 && Units->GetUnitLocation(Ally, AllyAt) && Units->GetUnitHealth(Ally, AllyHp, AllyMax) && AllyHp > 0.f
			&& FVector2D::Distance(FVector2D(AllyAt), RefugeCm) <= Foe.RefugeBlockM * 100.0)
		{
			bGuarded = true;
			break;
		}
	}
	constexpr double CoolSec = 8.0;			// 塞がれた・取り戻した後、次に逃げ場へ走るまで【仮】
	constexpr double HealPerSec = 0.15;		// 逃げ場で 1 秒に取り戻す体力（最大の割合）【仮】
	if (Run.Mode == 0)
	{
		if (Hp < MaxHp * Foe.RefugeBelow && Now >= Run.CoolUntil)
		{
			Run.Mode = 1;
			UE_LOG(LogEvsGame, Display, TEXT("章の敵 %s が逃げ場へ走ります（体力 %.0f / %.0f）"), *Foe.Id.ToString(), Hp, MaxHp);
		}
		return;
	}
	if (bGuarded)
	{
		// 塞がれた：逃げ場をあきらめ、広場で戦う（脚本 8-3「広場に足を据えてこちらを向く」）。
		Run.Mode = 0;
		Run.CoolUntil = Now + CoolSec;
		Progress->SetFlag(EvsChapter::FoeBlockedFlag(Foe));
		UE_LOG(LogEvsGame, Display, TEXT("章の敵 %s は逃げ場を塞がれました"), *Foe.Id.ToString());
		return;
	}
	// 走る間と取り戻す間は、敵のふだんの動き（追う・攻める）を止める。
	Units->AddUnitStatus(Unit, EEvsStatusKind::Stop, 0.3f, 0.f);
	if (Run.Mode == 1)
	{
		const FVector2D Here(At);
		const double Dist = FVector2D::Distance(Here, RefugeCm);
		const FEvsUnitTypeDef* Type = Master->Get().FindUnitType(Foe.Unit);
		const double Step = (Type ? Type->SpeedM : 4.0) * 150.0 * Dt;	// ふだんの 1.5 倍の速さで
		if (Dist <= 100.0)
		{
			Run.Mode = 2;
			UE_LOG(LogEvsGame, Display, TEXT("章の敵 %s が逃げ場に着き、力を取り戻し始めます"), *Foe.Id.ToString());
			return;
		}
		const FVector2D Next = Here + (RefugeCm - Here) / Dist * FMath::Min(Step, Dist);
		const UEvsGroundSubsystem* Ground = World->GetSubsystem<UEvsGroundSubsystem>();
		const double Z = Ground && Ground->HasTerrain() ? Ground->GetGroundZ(Next.X, Next.Y) : At.Z;
		Units->SetUnitLocation(Unit, FVector(Next.X, Next.Y, Z));
		return;
	}
	Hp = FMath::Min(MaxHp, Hp + static_cast<float>(MaxHp * HealPerSec * Dt));
	Units->SetUnitHealth(Unit, Hp);
	if (Hp >= MaxHp)
	{
		Run.Mode = 0;
		Run.CoolUntil = Now + CoolSec;
		UE_LOG(LogEvsGame, Display, TEXT("章の敵 %s が力を取り戻しました"), *Foe.Id.ToString());
	}
}

int32 AEvsGameMode::GetChapterFoeUnit(FName FoeId) const
{
	const int32* Unit = ChapterFoeUnits.Find(FoeId);
	return Unit ? *Unit : 0;
}

void AEvsGameMode::UpdateChapterFoes()
{
	UWorld* World = GetWorld();
	UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	if (!Progress || !Master || !Units)
	{
		return;
	}
	const UEvsGroundSubsystem* Ground = World->GetSubsystem<UEvsGroundSubsystem>();
	auto HasFlag = [Progress](FName Flag) { return Progress->HasFlag(Flag); };
	for (const FEvsChapterDef& Chapter : Master->Get().Chapters.Chapters)
	{
		for (const FEvsChapterFoeDef& Foe : Chapter.Foes)
		{
			int32& Unit = ChapterFoeUnits.FindOrAdd(Foe.Id);
			float Hp = 0.f, MaxHp = 0.f;
			const bool bAlive = Unit != 0 && Units->GetUnitHealth(Unit, Hp, MaxHp);
			const bool bWanted = EvsChapter::IsFoePresent(Master->Get().Chapters, Progress->ChapterId, Progress->ChapterStep, Foe, HasFlag);
			if (!bWanted)
			{
				if (bAlive)
				{
					Units->DespawnUnit(Unit);	// 出る間が終わった（倒さずに先へ進んだ・はじめから）
				}
				Unit = 0;
				ChapterFoeRuns.Remove(Foe.Id);
				continue;
			}
			if (!bAlive)
			{
				// 出ていない（初め・読み直し・単位を全部消したあと）：町の決まった場所に出す。町の無い世界では出さない。
				// 出していた敵が消えたばかりなら、倒れた知らせ（HandleUnitDied）を 1 秒待つ。知らせより先に出し直すと、印が立たない。
				const double Now = World->GetTimeSeconds();
				if (Unit != 0)
				{
					ChapterFoeLost.Add(Unit, TPair<FName, double>(Foe.Id, Now));
					Unit = 0;
				}
				bool bJustLost = false;
				for (TMap<int32, TPair<FName, double>>::TIterator It(ChapterFoeLost); It; ++It)
				{
					if (Now - It.Value().Value > 1.0)
					{
						It.RemoveCurrent();
					}
					else
					{
						bJustLost |= It.Value().Key == Foe.Id;
					}
				}
				if (bJustLost)
				{
					continue;
				}
				int32 TypeIndex = INDEX_NONE;
				const FEvsUnitTypeDef* Type = Master->Get().FindUnitType(Foe.Unit, &TypeIndex);
				FVector2D TownM;
				if (!Type || !GetChapterTownCenterM(Chapter, TownM))
				{
					continue;
				}
				FEvsUnitSpawnParams Params = EvsGameplay::MakeSpawnParams(*Type, TypeIndex, 1, FindBehaviorIndex(Type->Behavior));
				Params.Team = EEvsTeam::Enemy;
				EvsGameplay::AddSpells(Params, *Type, Master->Get().Spells);
				const FVector2D AtM = TownM + Foe.Place;
				Params.Location = FVector(AtM.X * 100.0, AtM.Y * 100.0, 0.0);
				if (Ground && Ground->HasTerrain())
				{
					Params.Location.Z = Ground->GetGroundZ(Params.Location.X, Params.Location.Y);
				}
				Unit = Units->SpawnUnit(Params);
				if (Unit == 0)
				{
					continue;
				}
				UE_LOG(LogEvsGame, Display, TEXT("章の敵 %s（%s）を出しました（%.1f, %.1f）"), *Foe.Id.ToString(), *Type->Name, AtM.X, AtM.Y);
				ChapterFoeRuns.Remove(Foe.Id);	// 出し直した敵は、逃げ場の動きを初めから
			}
			float Remaining = 0.f;
			if (Foe.Stopped && (!Units->GetUnitStatus(Unit, EEvsStatusKind::Stop, Remaining) || Remaining < 30.f))
			{
				Units->AddUnitStatus(Unit, EEvsStatusKind::Stop, 600.f, 0.f);	// ノバンのストップ（出ている間ずっと）
			}
			FVector2D FoeTownM;
			if (Foe.RefugeBelow > 0.0 && GetChapterTownCenterM(Chapter, FoeTownM))
			{
				UpdateFoeRefuge(Foe, Unit, FoeTownM);
			}
		}
	}
}

void AEvsGameMode::ApplyChapterWorldChanges()
{
	const UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	if (!Progress || !Master)
	{
		return;
	}
	TArray<FString> All;
	TSet<FString> Done;
	EvsChapter::CollectWorldChanges(Master->Get().Chapters, Progress->ChapterId, Progress->ChapterStep, All, Done);
	// 当てた形と違う分だけ当て直す（初めは全部。はじめからで元へ戻す分も）。世界情報がまだ地面の仕組みに登録されていない・その世界に無い
	// 変化は、当てたことにせず、1 秒おきに当て直す。
	const double Now = GetWorld()->GetRealTimeSeconds();
	for (const FString& Change : All)
	{
		const bool bOn = Done.Contains(Change);
		const bool* Applied = AppliedWorldChanges.Find(Change);
		if ((Applied && *Applied == bOn) || (!Applied && Now < WorldChangeRetryAt))
		{
			continue;
		}
		EvsChapter::EWorldChange Kind;
		FString Id;
		if (!EvsChapter::ParseWorldChange(Change, Kind, Id))
		{
			continue;
		}
		const bool bFound = Kind == EvsChapter::EWorldChange::BridgeSpan
			? EvsStoryWorld::SetBridgeSpanRemoved(GetWorld(), Id, bOn)
			: EvsStoryWorld::SetRiverRefilled(GetWorld(), Id, bOn);
		if (bFound)
		{
			AppliedWorldChanges.Add(Change, bOn);
			UE_LOG(LogEvsGame, Display, TEXT("世界の変化 %s を%s"), *Change, bOn ? TEXT("当てました") : TEXT("元に戻しました"));
		}
		else
		{
			AppliedWorldChanges.Remove(Change);
			WorldChangeRetryAt = Now + 1.0;
		}
	}
}

void AEvsGameMode::UpdateSceneCamera()
{
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	APawn* HeroPawn = PC ? PC->GetPawn() : nullptr;
	if (!PC || !HeroPawn)
	{
		return;
	}
	auto ReturnToHero = [this, PC, HeroPawn]()
	{
		if (bSceneCameraAway)
		{
			PC->SetViewTargetWithBlend(HeroPawn, EvsSceneCamera::BlendSec, VTBlend_Cubic);
			bSceneCameraAway = false;
		}
	};
	// 場面の窓（相手のいない窓）：行ごとのカメラ（DEC-321）。
	const bool bSceneOpen = Dialogue.IsOpen() && DialogueTalker.IsNone() && SceneCameraLines.Num() > 0;
	// 会話の台本の窓：camera 命令で決めた地点（DEC-323）。台本が終わって窓が閉じたら消す。
	const bool bEventCamera = Dialogue.IsOpen() && !DialogueTalker.IsNone() && !EventCameraSpec.IsEmpty();
	if (!Dialogue.IsOpen() && !EventRunner.IsRunning())
	{
		EventCameraSpec.Reset();
		AppliedEventCameraSpec.Reset();
	}
	if (!bSceneOpen && !bEventCamera)
	{
		ReturnToHero();
		if (!Dialogue.IsOpen())
		{
			SceneCameraLines.Reset();
			SceneCameraLine = INDEX_NONE;
		}
		return;
	}
	bool bHero = false;
	FVector2D TargetM;
	if (bSceneOpen)
	{
		if (Dialogue.Line == SceneCameraLine)
		{
			return;
		}
		SceneCameraLine = Dialogue.Line;
		FVector2D LocalM;
		if (!EvsChapter::SceneCameraAt(SceneCameraLines, Dialogue.Line, bHero, LocalM))
		{
			return;	// この行まで、カメラの指定が無い（主人公のまま）
		}
		TargetM = SceneCameraTownM + LocalM;
	}
	else
	{
		if (EventCameraSpec == AppliedEventCameraSpec)
		{
			return;
		}
		AppliedEventCameraSpec = EventCameraSpec;
		FVector2D LocalM;
		FVector2D TownM;
		if (!EvsChapter::ParseCamera(EventCameraSpec, bHero, LocalM))
		{
			return;	// 読み込みの確かめで落としている
		}
		if (!bHero && !GetTalkerTownCenterM(DialogueTalker, TownM))
		{
			UE_LOG(LogEvsGame, Warning, TEXT("カメラの地点の基準になる町が、話している相手 %s にありません"), *DialogueTalker.ToString());
			return;
		}
		TargetM = TownM + LocalM;
	}
	if (bHero)
	{
		ReturnToHero();
		return;
	}
	if (!SceneCamera)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		SceneCamera = GetWorld()->SpawnActor<ACameraActor>(FVector::ZeroVector, FRotator::ZeroRotator, Params);
		if (SceneCamera)
		{
			SceneCamera->GetCameraComponent()->bConstrainAspectRatio = false;
			SceneCamera->GetCameraComponent()->SetFieldOfView(70.f);
		}
	}
	if (!SceneCamera)
	{
		return;
	}
	// 地点を、南東の斜め上から見下ろす【仮】。地面の高さは歩く面の表から。
	const UEvsGroundSubsystem* Ground = GetWorld()->GetSubsystem<UEvsGroundSubsystem>();
	const double GroundCm = Ground && Ground->HasTerrain() ? Ground->GetGroundZ(TargetM.X * 100.0, TargetM.Y * 100.0) : HeroPawn->GetActorLocation().Z;
	const FVector Target(TargetM.X * 100.0, TargetM.Y * 100.0, GroundCm + 150.0);
	const FVector Eye = Target + EvsSceneCamera::OffsetCm;
	SceneCamera->SetActorLocationAndRotation(Eye, (Target - Eye).Rotation());
	PC->SetViewTargetWithBlend(SceneCamera, EvsSceneCamera::BlendSec, VTBlend_Cubic);
	bSceneCameraAway = true;
}

void AEvsGameMode::UpdateSceneMark()
{
	// 場面の窓（相手のいない窓）が開いていて、いまの行までの mark が "on" の間だけ、地面に閉じた光る線を描く（DEC-324）。
	const bool bOpen = Dialogue.IsOpen() && DialogueTalker.IsNone() && SceneMarkLines.Num() > 0;
	const bool bWant = bOpen && EvsChapter::SceneMarkAt(SceneMarkLines, Dialogue.Line);
	if (!Dialogue.IsOpen())
	{
		SceneMarkLines.Reset();
	}
	if (bWant && !SceneMark)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		SceneMark = GetWorld()->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Params);
		if (SceneMark)
		{
			USceneComponent* Root = NewObject<USceneComponent>(SceneMark);
			SceneMark->SetRootComponent(Root);
			Root->RegisterComponent();
			const UEvsGroundSubsystem* Ground = GetWorld()->GetSubsystem<UEvsGroundSubsystem>();
			UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
			UMaterialInstanceDynamic* Glow = EvsVisual::MakeColorMaterial(SceneMark, FLinearColor(1.0f, 0.95f, 0.55f));
			// 角と角のあいだを 2m ごとの細い板でつなぐ（地面の起伏に沿わせる）。幅 0.5m・厚さ 0.1m【仮】。
			for (int32 I = 0; I < SceneMarkPointsM.Num(); ++I)
			{
				const FVector2D A = SceneMarkPointsM[I];
				const FVector2D B = SceneMarkPointsM[(I + 1) % SceneMarkPointsM.Num()];
				const double Len = FVector2D::Distance(A, B);
				const int32 Pieces = FMath::Max(1, FMath::CeilToInt32(Len / 2.0));
				const FRotator Rot(0.0, FMath::RadiansToDegrees(FMath::Atan2(B.Y - A.Y, B.X - A.X)), 0.0);
				for (int32 K = 0; K < Pieces; ++K)
				{
					const FVector2D M = FMath::Lerp(A, B, (K + 0.5) / Pieces) * 100.0;
					const double Z = Ground && Ground->HasTerrain() ? Ground->GetGroundZ(M.X, M.Y) : 0.0;
					UStaticMeshComponent* Piece = NewObject<UStaticMeshComponent>(SceneMark);
					Piece->SetupAttachment(Root);
					Piece->SetCollisionEnabled(ECollisionEnabled::NoCollision);
					Piece->SetCastShadow(false);
					Piece->SetStaticMesh(Cube);
					Piece->RegisterComponent();
					Piece->SetWorldLocationAndRotation(FVector(M.X, M.Y, Z + 15.0), Rot);
					Piece->SetWorldScale3D(FVector(Len / Pieces + 0.05, 0.5, 0.1));
					if (Glow)
					{
						Piece->SetMaterial(0, Glow);
					}
				}
			}
		}
	}
	else if (!bWant && SceneMark)
	{
		SceneMark->Destroy();
		SceneMark = nullptr;
	}
}

bool AEvsGameMode::GetTalkerTownCenterM(FName TalkerId, FVector2D& OutM) const
{
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const FEvsTalkerDef* Def = Master ? Master->Get().Scenario.Talkers.FindByPredicate([TalkerId](const FEvsTalkerDef& T) { return T.Id == TalkerId; }) : nullptr;
	const EvsTravel::FTownSite* Town = Def && !Def->Town.IsEmpty() ? TravelTowns.FindByPredicate([Def](const EvsTravel::FTownSite& T) { return T.Id == FName(*Def->Town); }) : nullptr;
	if (!Town)
	{
		return false;
	}
	OutM = Town->Center;
	return true;
}

void AEvsGameMode::ApplyPendingWarp()
{
	if (PendingWarpTalker.IsNone() || Dialogue.IsOpen() || EventRunner.IsRunning())
	{
		return;
	}
	const FName TalkerId = PendingWarpTalker;
	PendingWarpTalker = NAME_None;
	const AEvsTalker* To = FindTalker(TalkerId);
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	APawn* HeroPawn = PC ? PC->GetPawn() : nullptr;
	if (!To || !HeroPawn)
	{
		UE_LOG(LogEvsGame, Warning, TEXT("移す先の人 %s か主人公がいないので、移しませんでした"), *TalkerId.ToString());
		return;
	}
	WarpPartyNear(FVector2D(To->GetActorLocation()), To->GetActorLocation().Z - 90.0, FString::Printf(TEXT("%s のそば"), *TalkerId.ToString()));
}

void AEvsGameMode::WarpPartyNear(const FVector2D& BaseCm, double FallbackGroundCm, const FString& Where)
{
	// 移す先のそばで、入れない水でなく、倒木・大岩の列のそばでもない所（8 方向を順に見る）。
	const UEvsGroundSubsystem* Ground = GetWorld()->GetSubsystem<UEvsGroundSubsystem>();
	const FVector2D Base = BaseCm;
	// ダンジョンの並びの範囲なら、壁のマスにも移さない（DEC-324。壁の箱の中に入ってしまう）。
	auto FreeAt = [this, Ground](const FVector2D& P)
	{
		const FVector2D PM = P / 100.0;
		for (const FEvsWorldDungeon& D : LevelDungeons)
		{
			const FVector2D Off = PM - EvsDungeon::BoundsCenterM(D.Layout);
			const FVector2D Half = EvsDungeon::BoundsHalfSizeM(D.Layout);
			if (FMath::Abs(Off.X) <= Half.X && FMath::Abs(Off.Y) <= Half.Y)
			{
				const FIntPoint Cell = EvsDungeon::CellAtM(D.Layout, PM);
				if (!EvsDungeon::IsWalkable(EvsDungeon::CellAt(D.Layout, Cell.X, Cell.Y)))
				{
					return false;
				}
			}
		}
		return !Ground || !Ground->HasWaterRule() || !Ground->IsBlockedAt(P.X, P.Y);
	};
	FVector2D Spot = Base;
	for (int32 Dir = 0; Dir < 8; ++Dir)
	{
		const double Angle = UE_DOUBLE_PI * 0.25 * Dir;
		const FVector2D P = Base + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * EvsSceneCamera::WarpBesideCm;
		if (FreeAt(P))
		{
			Spot = P;
			break;
		}
	}
	const double GroundCm = Ground && Ground->HasTerrain() ? Ground->GetGroundZ(Spot.X, Spot.Y) : FallbackGroundCm;
	const FVector FeetCm(Spot.X, Spot.Y, GroundCm);
	for (TActorIterator<AEvsPlayerCharacter> It(GetWorld()); It; ++It)
	{
		It->SetActorLocation(FeetCm + FVector(0.0, 0.0, It->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 20.0), false, nullptr, ETeleportType::TeleportPhysics);
	}
	if (UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>())
	{
		Units->SetLeaderLocation(FeetCm);
		// 同行中の仲間も、主人公のそばの水でない所へ（無ければ主人公の足元）。
		int32 Index = 0;
		for (const TPair<int32, int32>& Pair : CompanionUnitByPerson)
		{
			const double Angle = 2.0 * UE_DOUBLE_PI * (Index++) / FMath::Max(CompanionUnitByPerson.Num(), 1);
			FVector2D P = Spot + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * EvsSceneCamera::WarpBesideCm;
			P = FreeAt(P) && (!Ground || !Ground->IsBarrierObstructing(Spot, P)) ? P : Spot;
			Units->SetUnitLocation(Pair.Value, FVector(P.X, P.Y, Ground && Ground->HasTerrain() ? Ground->GetGroundZ(P.X, P.Y) : GroundCm));
		}
	}
	UE_LOG(LogEvsGame, Display, TEXT("主人公を %s へ移しました"), *Where);
}

bool AEvsGameMode::MovePartyForChapterPreview(const FVector& GroundLocation)
{
#if !UE_BUILD_SHIPPING
	FString Spot;
	if (FParse::Value(FCommandLine::Get(), TEXT("EvsChapter01Preview="), Spot)
		&& !GroundLocation.ContainsNaN()
		&& GetWorld() && GetWorld()->GetMapName() == TEXT("L_EvsWorld_W1"))
	{
		WarpPartyNear(FVector2D(GroundLocation), GroundLocation.Z, TEXT("第1章の美術確認地点"));
		return true;
	}
#endif
	return false;
}

FString AEvsGameMode::GetHeroDisplayName() const
{
	const UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	const FEvsPartyMember* Hero = Party ? EvsParty::FindProtagonist(Party->GetRoster()) : nullptr;
	return Hero && !Hero->Name.IsEmpty() ? Hero->Name : FString(TEXT("主人公"));
}

void AEvsGameMode::ShowScene(const TArray<FEvsChapterLineDef>& Lines, const FEvsChapterDef* Chapter)
{
	// 名を明かす前は「主人公」、明かしたあとは仲間の一覧の名（DEC-216・321）。
	const FString HeroName = GetHeroDisplayName();
	SceneCameraLines.Reset();
	SceneCameraLine = INDEX_NONE;
	SceneMarkLines.Reset();
	SceneMarkPointsM.Reset();
	if (Chapter && Chapter->MarkLine.Num() >= 3 && Lines.ContainsByPredicate([](const FEvsChapterLineDef& L) { return !L.Mark.IsEmpty(); }))
	{
		FVector2D TownM;
		if (GetChapterTownCenterM(*Chapter, TownM))
		{
			SceneMarkLines = Lines;
			for (const FVector2D& P : Chapter->MarkLine)
			{
				SceneMarkPointsM.Add(TownM + P);
			}
		}
	}
	if (Chapter && Lines.ContainsByPredicate([](const FEvsChapterLineDef& L) { return !L.Camera.IsEmpty(); }))
	{
		FVector2D TownM;
		if (GetChapterTownCenterM(*Chapter, TownM))
		{
			SceneCameraLines = Lines;
			SceneCameraTownM = TownM;
		}
	}
	TArray<EvsTalkWindow::FLine> Window;
	for (const FEvsChapterLineDef& Line : Lines)
	{
		Window.Add({ Line.Who == TEXT("hero") ? HeroName : Line.Who, Line.Text });
	}
	if (Window.Num() == 0)
	{
		return;
	}
	EventRunner.Stop();
	const UEvsSettingsSubsystem* Settings = GetGameSubsystem<UEvsSettingsSubsystem>(this);
	EvsTalkWindow::Open(Dialogue, Window, EvsDialogueNow(-1.0), EvsTalkWindow::CharsPerSecond(Settings ? Settings->Get().TalkSpeed : FEvsSettings().TalkSpeed));
	for (const EvsTalkWindow::FLine& Line : Window)
	{
		EvsTalkWindow::AddHistory(DialogueHistory, Line);
	}
	DialogueTalker = NAME_None;	// 相手のいない窓（離れても閉じない）
}

bool AEvsGameMode::UpdateChapter(const FVector& HeroFeet)
{
	UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const UEvsBattleSubsystem* Battle = GetWorld()->GetSubsystem<UEvsBattleSubsystem>();
	const UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
	if (!Progress || !Master || Dialogue.IsOpen() || (Battle && Battle->IsInBattle()) || (Flow && !Flow->AllowsGameplayInput()))
	{
		return false;
	}
	const FEvsChapterDef* Chapter = EvsChapter::Find(Master->Get().Chapters, Progress->ChapterId);
	// 終えた章のまま保存した物（その時は次の章が無かった）：あとで次の章を足したら、その最初の手順へ進める（DEC-323）。
	if (Chapter && Progress->ChapterStep >= Chapter->Steps.Num())
	{
		if (const FEvsChapterDef* Later = EvsChapter::Next(Master->Get().Chapters, Chapter->Id))
		{
			Progress->ChapterId = Later->Id;
			Progress->ChapterStep = 0;
			if (UEvsNoticeSubsystem* LaterNotice = GetGameSubsystem<UEvsNoticeSubsystem>(this); LaterNotice && Later->Steps.Num() > 0)
			{
				LaterNotice->Post(FString::Printf(TEXT("第 %d 章「%s」　目的：%s"), Later->Number, *Later->Title, *Later->Steps[0].Goal));
			}
			return true;
		}
	}
	if (!Chapter || !Chapter->Steps.IsValidIndex(Progress->ChapterStep))
	{
		return false;
	}
	FVector2D TownM;
	const bool bHasTown = GetChapterTownCenterM(*Chapter, TownM);
	const EvsChapter::FAdvance Done = EvsChapter::Advance(*Chapter, Progress->ChapterStep,
		[Progress](FName Flag) { return Progress->HasFlag(Flag); }, [Progress](FName Flag) { Progress->SetFlag(Flag); },
		FVector2D(HeroFeet) * 0.01, TownM, bHasTown);
	if (!Done.Step)
	{
		return false;
	}
	const FEvsChapterStepDef& Step = *Done.Step;
	ShowScene(Step.Scene, Chapter);
	// 名を明かす（鎧の預かり札。DEC-216・321）。場面の窓の名は、出したときの名のまま。
	if (!Step.HeroName.IsEmpty())
	{
		if (UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this))
		{
			Party->SetProtagonistName(Step.HeroName);
		}
	}
	// 時刻を送る（「その日の夜」「翌朝」）。空と明るさは時刻の仕組みが合わせる。
	if (Step.NextDay)
	{
		++Progress->DayIndex;
	}
	if (Step.SetHours >= 0.0)
	{
		if (UEvsWorldTimeSubsystem* Time = GetWorld()->GetSubsystem<UEvsWorldTimeSubsystem>())
		{
			Time->SetHours(Step.SetHours);
		}
		else
		{
			Progress->TimeOfDayHours = Step.SetHours;
		}
	}
	UEvsNoticeSubsystem* Notice = GetGameSubsystem<UEvsNoticeSubsystem>(this);
	if (Done.Strand)
	{
		// 筋の手順（DEC-320）：その筋の次の目的か、筋を終えたことを知らせる。章の手順は進まない。
		const int32 Next = EvsChapter::StrandStep(*Chapter, *Done.Strand, [Progress](FName Flag) { return Progress->HasFlag(Flag); });
		UE_LOG(LogEvsGame, Display, TEXT("章 %s の筋 %s の手順 %d を済ませました"), *Chapter->Id.ToString(), *Done.Strand->Id.ToString(), Next);
		if (Notice)
		{
			Notice->Post(Done.Strand->Steps.IsValidIndex(Next)
				? FString::Printf(TEXT("%s：%s"), *Done.Strand->Name, *Done.Strand->Steps[Next].Goal)
				: FString::Printf(TEXT("%s の仕事を終えた"), *Done.Strand->Name));
		}
		return true;
	}
	UE_LOG(LogEvsGame, Display, TEXT("章 %s の手順 %d を済ませました"), *Chapter->Id.ToString(), Progress->ChapterStep);
	if (Chapter->Steps.IsValidIndex(Progress->ChapterStep))
	{
		if (Notice) { Notice->Post(FString::Printf(TEXT("目的：%s"), *Chapter->Steps[Progress->ChapterStep].Goal)); }
		return true;
	}
	if (Notice) { Notice->Post(FString::Printf(TEXT("第 %d 章「%s」おわり"), Chapter->Number, *Chapter->Title)); }
	// 次の章があれば、その最初の手順へ進む（無ければ、終えた章の終わりの文を出したまま）。
	if (const FEvsChapterDef* NextChapter = EvsChapter::Next(Master->Get().Chapters, Chapter->Id))
	{
		Progress->ChapterId = NextChapter->Id;
		Progress->ChapterStep = 0;
		if (Notice && NextChapter->Steps.Num() > 0)
		{
			Notice->Post(FString::Printf(TEXT("第 %d 章「%s」　目的：%s"), NextChapter->Number, *NextChapter->Title, *NextChapter->Steps[0].Goal));
		}
	}
	return true;
}

bool AEvsGameMode::AcceptQuestOffer(FString& OutMessage)
{
	UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
	UEvsQuestSubsystem* Quests = GetGameSubsystem<UEvsQuestSubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	if (!Flow || Flow->GetState().Screen != EEvsScreen::QuestOffer)
	{
		return false;
	}
	const FName QuestId = Flow->GetState().OfferQuestId;
	Flow->CloseQuestOffer();
	const FEvsQuestDef* Def = Master ? Master->Get().FindQuest(QuestId) : nullptr;
	const bool bAccepted = Def && Quests && Quests->Accept(QuestId);
	// イベントが依頼の返事を待っていれば、受けた（accepted）・受けられなかった（declined）の塊へ進める。
	if (EventRunner.IsRunning() && EventRunner.GetWaitingOffer() == QuestId)
	{
		FName Who;
		FString Text;
		if (EventRunner.Decide(bAccepted, MakeEventContext(), Who, Text) != EvsEvent::FRunner::EStop::Finished && !Text.IsEmpty())
		{
			ShowEventLine(Who, Text);
		}
	}
	if (!bAccepted)
	{
		OutMessage = TEXT("依頼を受けられませんでした");
		return false;
	}
	OutMessage = FString::Printf(TEXT("クエストを受けた：%s"), *Def->Title);
	UpdateQuestGoals();	// 集める品物を、もう持っているかもしれない
	return true;
}

bool AEvsGameMode::DeclineQuestOffer(FString& OutMessage)
{
	UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
	const FName QuestId = Flow ? Flow->GetState().OfferQuestId : NAME_None;
	if (!Flow || !Flow->CloseQuestOffer())
	{
		return false;
	}
	if (EventRunner.IsRunning() && EventRunner.GetWaitingOffer() == QuestId)
	{
		FName Who;
		FString Text;
		if (EventRunner.Decide(false, MakeEventContext(), Who, Text) != EvsEvent::FRunner::EStop::Finished && !Text.IsEmpty())
		{
			ShowEventLine(Who, Text);
		}
	}
	OutMessage = TEXT("依頼を断った（また話せば受けられる）");
	return true;
}

AEvsTalker* AEvsGameMode::FindTalker(FName TalkerId) const
{
	for (AEvsTalker* Talker : Talkers)
	{
		if (Talker && Talker->GetTalkerId() == TalkerId)
		{
			return Talker;
		}
	}
	return nullptr;
}

bool AEvsGameMode::GetTalkerLocationM(FName TalkerId, FVector2D& OutLocationM) const
{
	const AEvsTalker* Talker = FindTalker(TalkerId);
	if (!Talker)
	{
		return false;
	}
	const FVector L = Talker->GetActorLocation();
	OutLocationM = FVector2D(L.X * 0.01 - ScenarioOrigin.X, L.Y * 0.01 - ScenarioOrigin.Y);
	return true;
}

void AEvsGameMode::UpdateQuestGoals()
{
	UEvsQuestSubsystem* Quests = GetGameSubsystem<UEvsQuestSubsystem>(this);
	const UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	UpdateDungeonEntrance();	// ダンジョンの円がある所だけ働く
	UpdateDungeonExitTo();	// 出口の先を持つダンジョン（坑道）だけ働く（DEC-333）
	UpdateDungeonGimmicks();	// 仕掛けのあるダンジョンだけ働く（DEC-310）
	if (!Quests || !Units)
	{
		return;
	}
	for (AEvsTalker* Talker : Talkers)
	{
		if (Talker)
		{
			Talker->SetFollowing(Quests->IsEscorting(Talker->GetTalkerId()));
		}
	}
	const FVector Leader = Units->GetLeaderLocation();
	const FVector2D HeroM(Leader.X * 0.01 - ScenarioOrigin.X, Leader.Y * 0.01 - ScenarioOrigin.Y);
	Quests->UpdateGoals(HeroM, [this](FName TalkerId, FVector2D& OutM) { return GetTalkerLocationM(TalkerId, OutM); });
	// 果たした護衛の人は、ついて歩くのをやめる。
	for (AEvsTalker* Talker : Talkers)
	{
		if (Talker && Talker->IsFollowing() && !Quests->IsEscorting(Talker->GetTalkerId()))
		{
			Talker->SetFollowing(false);
		}
	}
}

bool AEvsGameMode::GetCurrentDialogue(FString& OutSpeaker, FString& OutLine) const
{
	if (!Dialogue.IsOpen())
	{
		return false;
	}
	OutSpeaker = Dialogue.Lines[Dialogue.Line].Speaker;
	OutLine = Dialogue.Lines[Dialogue.Line].Text;
	return true;
}

void AEvsGameMode::HealAllAllies()
{
	UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	if (!Units)
	{
		return;
	}
	TArray<int32> UnitIds;
	CompanionUnitByPerson.GenerateValueArray(UnitIds);
	for (TActorIterator<AEvsPlayerCharacter> It(GetWorld()); It; ++It)
	{
		UnitIds.Add(It->GetUnitId());
	}
	for (const int32 UnitId : UnitIds)
	{
		float Hp = 0.f;
		float MaxHp = 0.f;
		if (UnitId != 0 && Units->GetUnitHealth(UnitId, Hp, MaxHp))
		{
			Units->SetUnitHealth(UnitId, MaxHp);
		}
		float Mp = 0.f;
		float MaxMp = 0.f;
		if (UnitId != 0 && Units->GetUnitMp(UnitId, Mp, MaxMp))
		{
			Units->SetUnitMp(UnitId, MaxMp);	// 宿では MP も回復する（原作どおり。DEC-177）
		}
		if (UnitId != 0)
		{
			Units->CureUnitPoison(UnitId, TNumericLimits<int32>::Max());	// 宿では毒もすべて治る（DEC-209）
		}
	}
}

int32 AEvsGameMode::HealAlliesAtSpring()
{
	UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	if (!Units)
	{
		return 0;
	}
	TArray<int32> UnitIds;
	CompanionUnitByPerson.GenerateValueArray(UnitIds);
	for (TActorIterator<AEvsPlayerCharacter> It(GetWorld()); It; ++It)
	{
		UnitIds.Add(It->GetUnitId());
	}
	// 体力だけを写して、純粋な決まりで全快させ、体力だけを書き戻す（MP と毒は触らない）。
	TArray<int32> Ids;
	TArray<EvsSpring::FVitals> Party;
	for (const int32 UnitId : UnitIds)
	{
		EvsSpring::FVitals Vitals;
		if (UnitId != 0 && Units->GetUnitHealth(UnitId, Vitals.Hp, Vitals.MaxHp))
		{
			Ids.Add(UnitId);
			Party.Add(Vitals);
		}
	}
	const int32 Healed = EvsSpring::Apply(Party);
	for (int32 Index = 0; Index < Ids.Num(); ++Index)
	{
		Units->SetUnitHealth(Ids[Index], Party[Index].Hp);
	}
	return Healed;
}

bool AEvsGameMode::UseService(FName ServiceId, FString& OutMessage)
{
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	const FEvsServiceDef* Def = Master ? Master->Get().Scenario.Services.FindByPredicate([ServiceId](const FEvsServiceDef& Service) { return Service.Id == ServiceId; }) : nullptr;
	if (!Def || !Inventory || !Party)
	{
		OutMessage = TEXT("いまは使えません");
		return false;
	}
	// 写しの上で決まりを通し、成り立ったときだけ書き戻す。
	FEvsInventoryState Items = Inventory->GetState();
	FString Error;
	switch (Def->Kind)
	{
	case EEvsServiceKind::Shop:
	{
		// 原作の店と同じく、品と値段の一覧を開く（DEC-181）。買うのは一覧で選んで Enter。
		UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
		if (GetShopItems(Def->Id).Num() == 0 || !Flow || !Flow->OpenShop(Def->Id))
		{
			OutMessage = Def->Name + TEXT("：いまは売る物がありません");
			return false;
		}
		OutMessage = Def->Name + TEXT("：なにを かいますか？");
		return true;
	}
	case EEvsServiceKind::Inn:
	{
		if (!EvsServices::PayInn(Items, Def->Price, Error))
		{
			OutMessage = Def->Name + TEXT("：") + Error;
			return false;
		}
		Inventory->SetState(Items);
		HealAllAllies();
		// 泊まると次の朝になる（利用者の決定 2026-12-06）。日が変われば傭兵の維持費も払う（DEC-177）。
		if (UEvsWorldTimeSubsystem* Time = GetWorld()->GetSubsystem<UEvsWorldTimeSubsystem>())
		{
			Time->SleepUntilMorning();
		}
		// 原作どおり、宿では戦闘不能の仲間は戻らない（マジックギルドで生き返らせる。DEC-174）。
		const int32 Down = EvsParty::CountByState(Party->GetRoster(), EEvsMemberState::Down);
		OutMessage = FString::Printf(TEXT("%s：%d 払って泊まった。朝になり、全員が回復した%s"), *Def->Name, Def->Price,
			Down > 0 ? *FString::Printf(TEXT("（戦闘不能の仲間 %d 人はマジックギルドで生き返らせる）"), Down) : TEXT(""));
		if (UEvsAudioSubsystem* Audio = GetGameSubsystem<UEvsAudioSubsystem>(this))
		{
			Audio->RequestCue(TEXT("Inn"));
		}
		AutoSave(TEXT("宿に泊まった"));
		return true;
	}
	case EEvsServiceKind::Spring:
	{
		// いずみ（DEC-229 の (11)）：お金は要らない。体力だけが全快し、毒と MP は戻らない。
		const int32 Healed = HealAlliesAtSpring();
		OutMessage = Healed > 0 ? FString::Printf(TEXT("%s：同行している %d 人の体力が全快した（毒と MP は戻らない）"), *Def->Name, Healed)
			: FString::Printf(TEXT("%s：体力を戻す人はいない"), *Def->Name);
		return Healed > 0;
	}
	case EEvsServiceKind::CharmPriest:
	{
		// 札の神官（DEC-298）：札が無いときだけ 1 枚くれる。お金は要らない。
		FName Given;
		if (!EvsCharm::Grant(Items, Master->Get().Items, Given, Error))
		{
			OutMessage = Def->Name + TEXT("：") + Error;
			return false;
		}
		Inventory->SetState(Items);
		const FEvsItemDef* Charm = Master->Get().FindItem(Given);
		OutMessage = FString::Printf(TEXT("%s：%s を 1 まい もらった"), *Def->Name, Charm ? *Charm->Name : *Given.ToString());
		return true;
	}
	case EEvsServiceKind::SoulVault:
	{
		UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
		// 魂の保管所：まず「なにを しますか？」（きろくする・ふえにきろくする・フライをとうろくする）を出す。
		if (!Flow || !Flow->OpenGuildMenu(Def->Id, true))
		{
			OutMessage = Def->Name + TEXT("：いまは使えません");
			return false;
		}
		OutMessage = Def->Name + TEXT("：なにを しますか？");
		return true;
	}
	case EEvsServiceKind::Guild:
	{
		// マジックギルド（DEC-190）：まず「なにを しますか？」（いきかえらせる・きろくする）を出す。勝手に生き返らせない。
		UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
		if (!Flow || !Flow->OpenGuildMenu(Def->Id))
		{
			OutMessage = Def->Name + TEXT("：いまは使えません");
			return false;
		}
		OutMessage = Def->Name + TEXT("：なにを しますか？");
		return true;
	}
	case EEvsServiceKind::Recruiter:
	{
		FEvsPartyRoster Roster = Party->GetRoster();
		for (const int32 PersonId : Def->People)
		{
			const FEvsPersonDef* Person = Master->Get().People.FindByPredicate([PersonId](const FEvsPersonDef& P) { return P.PersonId == PersonId; });
			if (!Person || EvsParty::Find(Roster, PersonId))
			{
				continue;
			}
			// 値段の段は、遊んでいる間に ←→ で選んでおく（原作どおり、雇うときに段を選ぶ）。
			const int32 Tier = Party->GetRecruitTier();
			const FEvsMercRankDef* TierDef = EvsGrowth::RankDef(Master->Get().Growth, Tier);
			if (!EvsServices::Hire(Roster, Items, *Person, Master->Get().Growth, Tier, Error))
			{
				OutMessage = Def->Name + TEXT("：") + Error;
				return false;
			}
			Party->SetRoster(Roster);
			Inventory->SetState(Items);
			SpawnMissingCompanions();
			OutMessage = FString::Printf(TEXT("%s：%s を %s の段（%d）で雇った"), *Def->Name, *Person->Name, TierDef ? *TierDef->Name : TEXT(""), TierDef ? TierDef->HirePrice : 0);
			return true;
		}
		OutMessage = FString::Printf(TEXT("%s：いま雇える人はいません"), *Def->Name);
		return false;
	}
	default:
		OutMessage = TEXT("いまは使えません");
		return false;
	}
}

bool AEvsGameMode::IssueOrderAll(EEvsPartyOrder Order, FString& OutMessage)
{
	UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	if (!Units || !Party)
	{
		OutMessage = TEXT("号令を出せません：仕組みがそろっていません");
		return false;
	}
	FEvsPartyRoster Roster = Party->GetRoster();
	EEvsPartyOrder Global = Units->GetPartyOrder();
	EvsParty::OrderAll(Roster, Global, Order);
	Party->SetRoster(Roster);
	Units->SetPartyOrder(Global);
	SyncPartyOrders();
	OutMessage = FString::Printf(TEXT("号令（全体）：%s"), EvsParty::OrderName(Order));
	return true;
}

bool AEvsGameMode::IssueOrderFromPartyScreen(EEvsPartyOrder Order, FString& OutMessage)
{
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	if (!Party)
	{
		OutMessage = TEXT("号令を出せません：仕組みがそろっていません");
		return false;
	}
	FEvsPartyRoster Roster = Party->GetRoster();
	const FEvsPartyMember* Member = EvsParty::Find(Roster, Party->GetSelectedPersonId());
	if (!Member || Member->Protagonist)
	{
		OutMessage = TEXT("号令を出せません：仲間を選んでください（主人公には出せません）");
		return false;
	}
	FString Error;
	if (Party->IsOrderToSquad())
	{
		const int32 Squad = Member->Squad;
		const int32 Count = EvsParty::OrderSquad(Roster, Squad, Order);
		OutMessage = FString::Printf(TEXT("号令（%d 組・%d 人）：%s"), Squad, Count, EvsParty::OrderName(Order));
	}
	else
	{
		const FString Name = Member->Name;
		if (!EvsParty::OrderPerson(Roster, Member->PersonId, Order, Error))
		{
			OutMessage = TEXT("号令を出せません：") + Error;
			return false;
		}
		OutMessage = FString::Printf(TEXT("号令（%s）：%s"), *Name, EvsParty::OrderName(Order));
	}
	Party->SetRoster(Roster);
	SyncPartyOrders();
	return true;
}

int32 AEvsGameMode::OrderPersons(const TArray<int32>& Persons, EEvsPartyOrder Order, FString& OutMessage)
{
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	if (!Party || !Units)
	{
		OutMessage = TEXT("号令を出せません：仕組みがそろっていません");
		return 0;
	}
	FEvsPartyRoster Roster = Party->GetRoster();
	TArray<FString> Names;
	for (const int32 PersonId : Persons)
	{
		const FEvsPartyMember* Member = EvsParty::Find(Roster, PersonId);
		FString Error;
		if (Member && !Member->Protagonist)
		{
			const FString Name = Member->Name;
			if (EvsParty::OrderPerson(Roster, PersonId, Order, Error))
			{
				Names.Add(Name);
				Units->ClearPersonCommand(PersonId);
			}
		}
	}
	if (Names.Num() == 0)
	{
		OutMessage = TEXT("号令を出せません：仲間を選んでください（主人公には出せません）");
		return 0;
	}
	Party->SetRoster(Roster);
	SyncPartyOrders();
	OutMessage = Names.Num() == 1
		? FString::Printf(TEXT("号令（%s）：%s"), *Names[0], EvsParty::OrderName(Order))
		: FString::Printf(TEXT("号令（選んだ %d 人）：%s"), Names.Num(), EvsParty::OrderName(Order));
	return Names.Num();
}

int32 AEvsGameMode::SendPersonsTo(const TArray<int32>& Persons, const FVector& Point, FString& OutMessage)
{
	const int32 Count = OrderPersons(Persons, EEvsPartyOrder::Hold, OutMessage);
	UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	const UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	if (Count == 0 || !Units || !Party)
	{
		return 0;
	}
	int32 Index = 0;
	for (const int32 PersonId : Persons)
	{
		const FEvsPartyMember* Member = EvsParty::Find(Party->GetRoster(), PersonId);
		if (Member && !Member->Protagonist)
		{
			const FVector2D At = EvsMouseInput::GoalSpread(FVector2D(Point), Index++);
			Units->SetPersonGoal(PersonId, FVector(At.X, At.Y, Point.Z));
		}
	}
	OutMessage = Count == 1 ? TEXT("指した所へ行って待つ") : FString::Printf(TEXT("選んだ %d 人が、指した所へ行って待つ"), Count);
	return Count;
}

int32 AEvsGameMode::SendPersonsAgainst(const TArray<int32>& Persons, int32 EnemyUnitId, FString& OutMessage)
{
	UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	float Hp = 0.f, MaxHp = 0.f;
	if (!Units || !Units->GetUnitHealth(EnemyUnitId, Hp, MaxHp) || Hp <= 0.f)
	{
		OutMessage = TEXT("その敵はもういない");
		return 0;
	}
	const int32 Count = OrderPersons(Persons, EEvsPartyOrder::Attack, OutMessage);
	if (Count == 0)
	{
		return 0;
	}
	int32 Focused = 0;
	const UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	for (const int32 PersonId : Persons)
	{
		const FEvsPartyMember* Member = Party ? EvsParty::Find(Party->GetRoster(), PersonId) : nullptr;
		if (Member && !Member->Protagonist)
		{
			Focused += Units->SetPersonFocus(PersonId, EnemyUnitId) ? 1 : 0;
		}
	}
	OutMessage = Count == 1 ? TEXT("指した敵を攻める") : FString::Printf(TEXT("選んだ %d 人が、指した敵を攻める"), Count);
	return Focused > 0 ? Count : 0;
}

bool AEvsGameMode::ClearOrderFromPartyScreen(FString& OutMessage)
{
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	if (!Party)
	{
		OutMessage = TEXT("号令を取り消せません：仕組みがそろっていません");
		return false;
	}
	FEvsPartyRoster Roster = Party->GetRoster();
	const FEvsPartyMember* Member = EvsParty::Find(Roster, Party->GetSelectedPersonId());
	if (!Member)
	{
		OutMessage = TEXT("号令を取り消せません：仲間を選んでください");
		return false;
	}
	const FString Name = Member->Name;
	FString Error;
	if (!EvsParty::ClearOrder(Roster, Member->PersonId, Error))
	{
		OutMessage = TEXT("号令を取り消せません：") + Error;
		return false;
	}
	Party->SetRoster(Roster);
	SyncPartyOrders();
	const UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	OutMessage = FString::Printf(TEXT("%s の個別の号令を取り消しました（全体の号令：%s に従います）"), *Name, EvsParty::OrderName(Units ? Units->GetPartyOrder() : EEvsPartyOrder::Follow));
	return true;
}

bool AEvsGameMode::CycleSelectedSquad(FString& OutMessage)
{
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	if (!Party)
	{
		return false;
	}
	FEvsPartyRoster Roster = Party->GetRoster();
	const int32 PersonId = Party->GetSelectedPersonId();
	const FEvsPartyMember* Member = EvsParty::Find(Roster, PersonId);
	FString Error;
	const int32 Next = Member ? Member->Squad % EvsParty::SquadCount + 1 : 1;
	if (!Member || !EvsParty::SetSquad(Roster, PersonId, Next, Error))
	{
		OutMessage = TEXT("組を変えられません：") + (Member ? Error : FString(TEXT("仲間を選んでください")));
		return false;
	}
	const FString Name = Member->Name;
	Party->SetRoster(Roster);
	Party->SelectPerson(PersonId);	// 組で絞り込んでいると一覧から外れることがある。そのときは一覧の先頭を選ぶ
	OutMessage = FString::Printf(TEXT("%s を %d 組へ移しました"), *Name, Next);
	return true;
}

bool AEvsGameMode::CycleSelectedRole(FString& OutMessage)
{
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	if (!Party || !Master)
	{
		return false;
	}
	const TArray<FEvsUnitTypeDef>& Types = Master->Get().UnitTypes;
	FEvsPartyRoster Roster = Party->GetRoster();
	const int32 PersonId = Party->GetSelectedPersonId();
	const FEvsPartyMember* Member = EvsParty::Find(Roster, PersonId);
	const TArray<const FEvsUnitTypeDef*> Roles = EvsParty::RoleTypes(Types);
	if (!Member || Roles.Num() == 0)
	{
		OutMessage = TEXT("役割を変えられません：仲間を選んでください");
		return false;
	}
	const FName Current = EvsParty::RoleOf(*Member, Types);
	const int32 At = Roles.IndexOfByPredicate([Current](const FEvsUnitTypeDef* T) { return T->Id == Current; });
	const FEvsUnitTypeDef* Next = Roles[(At == INDEX_NONE ? 0 : At + 1) % Roles.Num()];
	FString Error;
	if (!EvsParty::SetRole(Roster, PersonId, Next->Id, Types, Error))
	{
		OutMessage = TEXT("役割を変えられません：") + Error;
		return false;
	}
	Party->SetRoster(Roster);
	// 動いていれば、行動プログラムをすぐ付け替える。
	const FEvsPartyMember* Changed = EvsParty::Find(Party->GetRoster(), PersonId);
	const FEvsUnitTypeDef* OwnType = Changed ? Master->Get().FindUnitType(Changed->UnitType) : nullptr;
	const int32 UnitId = FindCompanionUnitId(PersonId);
	if (Units && UnitId != 0 && OwnType && !Units->SetUnitProgram(UnitId, FindBehaviorIndex(EvsParty::BehaviorNameFor(*Changed, *OwnType))))
	{
		OutMessage = FString::Printf(TEXT("%s の役割を %s にしましたが、動いている人物へ反映できませんでした"), *Changed->Name, *Next->Name);
		return false;
	}
	OutMessage = FString::Printf(TEXT("%s の役割を %s にしました（行動の型が変わります）"), Changed ? *Changed->Name : TEXT(""), *Next->Name);
	return true;
}

bool AEvsGameMode::CycleEquipForSelected(FString& OutMessage)
{
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	if (!Party || !Inventory || !Master)
	{
		OutMessage = TEXT("装備できません：仕組みがそろっていません");
		return false;
	}
	const TArray<FEvsItemDef>& Defs = Master->Get().Items;
	const EEvsEquipSlot Slot = static_cast<EEvsEquipSlot>(Party->GetEquipSlot());
	const int32 PersonId = Party->GetSelectedPersonId();
	// 写しの上で付け替え、成り立ってから書き戻す（DEC-088）。
	FEvsPartyRoster Roster = Party->GetRoster();
	FEvsInventoryState Items = Inventory->GetState();
	FEvsPartyMember* Member = EvsParty::Find(Roster, PersonId);
	if (!Member)
	{
		OutMessage = TEXT("装備できません：人を選んでください");
		return false;
	}
	if (const UEvsBattleSubsystem* Battle = GetWorld()->GetSubsystem<UEvsBattleSubsystem>(); Battle && Battle->IsInBattle())
	{
		OutMessage = TEXT("戦闘中は装備を付け替えられません");	// 原作どおり（DEC-174）
		return false;
	}
	const EEvsJob Job = EvsEquipment::JobOf(*Member, Master->Get().UnitTypes);
	if (!EvsEquipment::SlotUsable(Job, Slot))
	{
		OutMessage = FString::Printf(TEXT("%s（%s）は%sを持てません"), *Member->Name, EvsEquipment::JobName(Job), EvsEquipment::SlotName(Slot));
		return false;
	}
	const FName Next = EvsEquipment::NextChoice(*Member, Items, Defs, Slot, Job);
	FString Error;
	if (Next.IsNone())
	{
		if (!EvsEquipment::Unequip(*Member, Items, Slot))
		{
			OutMessage = FString::Printf(TEXT("%s の%sに付けられる物を持っていません"), *Member->Name, EvsEquipment::SlotName(Slot));
			return false;
		}
		OutMessage = FString::Printf(TEXT("%s の%sを外しました"), *Member->Name, EvsEquipment::SlotName(Slot));
	}
	else
	{
		const FEvsItemDef* Def = Defs.FindByPredicate([Next](const FEvsItemDef& Item) { return Item.Id == Next; });
		if (!Def || !EvsEquipment::Equip(*Member, Items, *Def, Error))
		{
			OutMessage = TEXT("装備できません：") + Error;
			return false;
		}
		OutMessage = FString::Printf(TEXT("%s の%sに %s を付けました"), *Member->Name, EvsEquipment::SlotName(Slot), *Def->Name);
	}
	Party->SetRoster(Roster);
	Inventory->SetState(Items);
	RefreshMemberStats(PersonId);
	return true;
}

bool AEvsGameMode::ExecuteBattleCommand(EEvsBattleCommand Command, FString& OutMessage)
{
	UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	if (!Units || !Master || !Inventory)
	{
		OutMessage = TEXT("いまは使えません");
		return false;
	}
	switch (Command)
	{
	case EEvsBattleCommand::Medicine:
	{
		// 持っている回復の品のうち、マスターデータの順で最初の物を全員に使う（DEC-174）。
		for (const FEvsItemDef* Item : EvsInventoryView::Owned(Inventory->GetState(), Master->Get().Items))
		{
			if (Item->Kind == EEvsItemKind::Consumable && Item->HealAmount > 0.f)
			{
				return UseHealItemOnParty(Item->Id, OutMessage);	// 体力の品を先に（MP の品は持ち物の画面から）
			}
		}
		OutMessage = TEXT("くすり：回復の品を持っていない");
		return false;
	}
	case EEvsBattleCommand::Talk:
	{
		// 10m 以内のいちばん近い敵に話しかける（DEC-176）。
		const FVector Center = Units->GetLeaderLocation();
		int32 Nearest = 0;
		double Best = TNumericLimits<double>::Max();
		Units->SpatialHash.ForEachInRadius(Center, 1000.f, [&](const FEvsSpatialEntry& Entry, double)
		{
			const double D = FVector::DistSquared(Entry.Location, Center);
			if (Entry.Team == EEvsTeam::Enemy && D < Best)
			{
				Best = D;
				Nearest = Entry.UnitId;
			}
		});
		if (Nearest == 0)
		{
			OutMessage = TEXT("はなす：話せる相手が近くにいない");
			return false;
		}
		const int32 TypeIndex = Units->GetUnitTypeIndex(Nearest);
		const FString Speaker = Master->Get().UnitTypes.IsValidIndex(TypeIndex) ? Master->Get().UnitTypes[TypeIndex].Name : FString(TEXT("敵"));
		const FString Line = EvsBattleCommand::PickTalkLine(Master->Get().BattleTalk, FMath::FRand(), Speaker);
		OutMessage = FString::Printf(TEXT("%s「%s」"), *Speaker, *Line);
		return !Line.IsEmpty();
	}
	case EEvsBattleCommand::Ball:
	{
		// 持っているたまの一覧へ切り替える（↑↓ で選んで決める。DEC-223）。
		UEvsBattleSubsystem* Battle = GetWorld()->GetSubsystem<UEvsBattleSubsystem>();
		const TArray<const FEvsItemDef*> Balls = GetOwnedBalls();
		if (!Battle || Balls.Num() == 0)
		{
			OutMessage = TEXT("たま：たまを持っていない");
			return false;
		}
		const FName Current = EvsBall::ResolveSelected(Battle->GetSelectedBall(), Balls);
		Battle->OpenBallList(Balls.Num(), Balls.IndexOfByPredicate([Current](const FEvsItemDef* Item) { return Item->Id == Current; }));
		OutMessage = TEXT("たま：投げるたまを えらんでください");
		return true;
	}
	// 【暫定】まだ品物・仲間・仕組みが無いので、その理由をそのまま出す（成功を装わない。進捗管理のスタブ一覧）。
	case EEvsBattleCommand::Magic:
		// 原作の「魔法を使え／なにもつかわない」の切り替え（DEC-177）。
		Units->SetAllySpellsAllowed(!Units->AreAllySpellsAllowed());
		OutMessage = Units->AreAllySpellsAllowed() ? TEXT("まほう：魔法を使え（魔導師が MP を使って唱える）") : TEXT("まほう：なにもつかわない（魔法を唱えさせない）");
		return true;
	case EEvsBattleCommand::Treasure:
		// 戦いで使えるたからはまもりふだだけ（原作どおり。DEC-229 の (14)）。
		return UseMamorifuda(OutMessage);
	case EEvsBattleCommand::Mercenary:
	{
		// ようへいモード（利用者の決定 2026-12-06。原作の「ようへいモード」）：主人公と傭兵でない仲間は下がり、傭兵だけが戦う。
		// もう一度選ぶか、戦闘が終わると抜ける。経験値は倒した傭兵に入る（DEC-172・174）。
		UEvsBattleSubsystem* Battle = GetWorld()->GetSubsystem<UEvsBattleSubsystem>();
		const UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
		if (!Battle || !Party)
		{
			OutMessage = TEXT("いまは使えません");
			return false;
		}
		if (Battle->IsMercenaryMode())
		{
			Battle->ExitMercenaryMode();
			OutMessage = TEXT("ようへい：みんなで たたかう");
			return true;
		}
		int32 Mercenaries = 0;
		const TSet<int32> StandDown = EvsBattleCommand::MercenaryStandDown(Party->GetRoster(), Mercenaries);
		if (Mercenaries == 0)
		{
			OutMessage = TEXT("ようへい：たたかえる ようへいが いない");
			return false;
		}
		Battle->EnterMercenaryMode(StandDown);
		OutMessage = FString::Printf(TEXT("ようへい：ようへい %d 人に まかせる（もう一度えらぶと もどる）"), Mercenaries);
		return true;
	}
	default:
		OutMessage = TEXT("いまは使えません");
		return false;
	}
}

void AEvsGameMode::ConfirmBattleCommand(FString& OutMessage)
{
	UEvsBattleSubsystem* Battle = GetWorld()->GetSubsystem<UEvsBattleSubsystem>();
	if (!Battle)
	{
		OutMessage = TEXT("いまは使えません");
		return;
	}
	if (Battle->IsBallListOpen())
	{
		// たまの一覧：選んだ種類を、投げる種類にして閉じる。
		const TArray<const FEvsItemDef*> Balls = GetOwnedBalls();
		if (Balls.IsValidIndex(Battle->GetBallCursor()))
		{
			Battle->SetSelectedBall(Balls[Battle->GetBallCursor()]->Id);
			OutMessage = FString::Printf(TEXT("投げるたま：%s"), *Balls[Battle->GetBallCursor()]->Name);
		}
		else
		{
			OutMessage = TEXT("たま：たまを持っていない");
		}
		Battle->CloseCommand();
		return;
	}
	ExecuteBattleCommand(static_cast<EEvsBattleCommand>(Battle->GetCommandCursor()), OutMessage);
	if (!Battle->IsBallListOpen())
	{
		Battle->CloseCommand();
	}
}

TArray<const FEvsItemDef*> AEvsGameMode::GetOwnedBalls() const
{
	const UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	return Inventory && Master ? EvsBall::Owned(Inventory->GetState(), Master->Get().Items) : TArray<const FEvsItemDef*>();
}

bool AEvsGameMode::ThrowBall(FString& OutMessage)
{
	bool bTooFar = false;
	return ThrowBallAt(0, OutMessage, bTooFar);
}

bool AEvsGameMode::ThrowBallAt(int32 ForcedTargetId, FString& OutMessage, bool& OutTooFar)
{
	OutTooFar = false;
	UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	UEvsBattleSubsystem* Battle = GetWorld()->GetSubsystem<UEvsBattleSubsystem>();
	UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	if (!Units || !Battle || !Inventory || !Master)
	{
		OutMessage = TEXT("いまは使えません");
		return false;
	}
	if (Battle->IsMercenaryMode())
	{
		OutMessage = TEXT("たま：ようへいに まかせている（もう一度「ようへい」をえらぶと もどる）");
		return false;
	}
	const TArray<const FEvsItemDef*> Balls = GetOwnedBalls();
	const FName Chosen = Battle->GetSelectedBall();
	// 選んでいる種類が手元に無いとき（売ったなど）は投げない。使い切ったときは、下で選びを空に戻す（次は最初の種類）。
	if (!Chosen.IsNone() && !Balls.ContainsByPredicate([Chosen](const FEvsItemDef* Item) { return Item->Id == Chosen; }))
	{
		const FEvsItemDef* Missing = Master->Get().FindItem(Chosen);
		OutMessage = FString::Printf(TEXT("%s を もっていない"), Missing ? *Missing->Name : *Chosen.ToString());
		return false;
	}
	const FName Id = EvsBall::ResolveSelected(Chosen, Balls);
	const FEvsItemDef* Ball = Id.IsNone() ? nullptr : Master->Get().FindItem(Id);
	if (!Ball)
	{
		OutMessage = TEXT("たまを もっていない");
		return false;
	}
	float LeaderHp = 0.f;
	float LeaderMaxHp = 0.f;
	if (Units->GetLeaderUnitId() == 0 || !Units->GetUnitHealth(Units->GetLeaderUnitId(), LeaderHp, LeaderMaxHp) || LeaderHp <= 0.f)
	{
		OutMessage = TEXT("いまは投げられない");
		return false;
	}
	// 前（向きから左右 60 度以内）の 20m 以内で、いちばん近い敵（DEC-223）。
	const FVector Origin = Units->GetLeaderLocation();
	TArray<EvsBall::FCandidate> Candidates;
	TMap<int32, float> DefenseById;
	TSet<int32> EvilIds;	// 邪悪の印のある敵（種類の番号はマスターデータの並び順。DEC-229）
	TMap<int32, float> ElementById;	// たまの属性に対する敵の耐性の倍率（DEC-305）
	Units->SpatialHash.ForEachInRadius(Origin, EvsBall::RangeCm, [&](const FEvsSpatialEntry& Entry, double)
	{
		if (Entry.Team == EEvsTeam::Enemy)
		{
			Candidates.Add({ Entry.UnitId, Entry.Location });
			DefenseById.Add(Entry.UnitId, Entry.Defense);
			if (Master->Get().UnitTypes.IsValidIndex(Entry.TypeIndex))
			{
				const FEvsUnitTypeDef& EnemyType = Master->Get().UnitTypes[Entry.TypeIndex];
				ElementById.Add(Entry.UnitId, EvsBall::ElementMultiplierFor(*Ball, EnemyType.ResistFire, EnemyType.ResistIce));
				if (EnemyType.Evil)
				{
					EvilIds.Add(Entry.UnitId);
				}
			}
		}
	});
	// 向きは主人公のアクターの向き（人物の表は毎フレーム写すので、向けた直後は古いことがある）。アクターのいない自動試験は人物の表の向き。
	const AActor* LeaderActor = Units->GetLeaderActor();
	const FVector2D Facing = LeaderActor ? FVector2D(LeaderActor->GetActorForwardVector()) : Units->GetLeaderForward();
	// マウスで敵を選んだときはその敵（向きは問わない。届く 20m 以内のとき。DEC-292）。選んでいなければ前のいちばん近い敵。
	int32 TargetId = 0;
	if (ForcedTargetId != 0)
	{
		if (!Candidates.ContainsByPredicate([ForcedTargetId](const EvsBall::FCandidate& C) { return C.UnitId == ForcedTargetId; }))
		{
			OutTooFar = true;
			OutMessage = TEXT("たまが とどかない");
			return false;
		}
		TargetId = ForcedTargetId;
	}
	else
	{
		TargetId = EvsBall::PickTarget(Origin, Facing, Candidates);
	}
	if (TargetId == 0)
	{
		OutMessage = TEXT("たまを投げる相手がいない");
		return false;
	}
	const float Damage = EvsBall::Damage(*Ball, DefenseById.FindRef(TargetId), EvilIds.Contains(TargetId), ElementById.Contains(TargetId) ? ElementById.FindRef(TargetId) : 1.f);
	if (!Units->QueueThrownBall(Origin, TargetId, Damage, EvsBall::SpeedCm, Units->GetLeaderUnitId(), Ball->BallIgnoresDefense) || !Inventory->RemoveItem(Ball->Id, 1))
	{
		OutMessage = TEXT("たまを投げる相手がいない");
		return false;
	}
	if (UEvsAudioSubsystem* Audio = GetGameSubsystem<UEvsAudioSubsystem>(this))
	{
		Audio->RequestCue(TEXT("BallThrow"));
	}
	const int32 Left = Inventory->GetCount(Ball->Id);
	if (Left <= 0)
	{
		Battle->SetSelectedBall(FName());	// 使い切った。次は持っているうちの最初の種類
	}
	OutMessage = FString::Printf(TEXT("%s を投げた（残り %d）"), *Ball->Name, Left);
	return true;
}

bool AEvsGameMode::UseMamorifuda(FString& OutMessage)
{
	UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	if (!Units || !Inventory || !Master)
	{
		OutMessage = TEXT("いまは使えません");
		return false;
	}
	// 持っている札のうち、マスターデータの順で最初の物。1 枚も無ければ、大技を持つ品の最初の物で理由を出す。
	const TArray<const FEvsItemDef*> Owned = EvsCharm::Owned(Inventory->GetState(), Master->Get().Items);
	const FEvsItemDef* Charm = Owned.Num() > 0 ? Owned[0] : nullptr;
	if (!Charm)
	{
		for (const FEvsItemDef& Item : Master->Get().Items)
		{
			if (EvsCharm::IsCharm(Item))
			{
				Charm = &Item;
				break;
			}
		}
	}
	if (!Charm)
	{
		OutMessage = TEXT("たから：戦いで使えるたからが無い");
		return false;
	}
	float LeaderHp = 0.f;
	float LeaderMaxHp = 0.f;
	const bool bHeroAlive = Units->GetLeaderUnitId() != 0 && Units->GetUnitHealth(Units->GetLeaderUnitId(), LeaderHp, LeaderMaxHp) && LeaderHp > 0.f;
	FString Error;
	if (!EvsCharm::CanUse(*Charm, Inventory->GetCount(Charm->Id), bHeroAlive, Error))
	{
		OutMessage = FString::Printf(TEXT("たから：%s"), *Error);
		return false;
	}
	// 周り（水平）の敵すべて。
	const FVector Origin = Units->GetLeaderLocation();
	TArray<EvsBall::FCandidate> Candidates;
	Units->SpatialHash.ForEachInRadius(Origin, static_cast<double>(Charm->CharmRadiusM) * 100.0, [&](const FEvsSpatialEntry& Entry, double)
	{
		if (Entry.Team == EEvsTeam::Enemy)
		{
			Candidates.Add({ Entry.UnitId, Entry.Location });
		}
	});
	const float Damage = EvsCharm::Damage(*Charm);
	int32 Hit = 0;
	for (const int32 TargetId : EvsCharm::PickTargets(Origin, Charm->CharmRadiusM, Candidates))
	{
		// たまと同じ弾の仕組みで、固定の被害（守りを引かない）を必ず当てる。ほぼ即座に着く。
		if (Units->QueueThrownBall(Origin, TargetId, Damage, EvsCharm::SpeedCm, Units->GetLeaderUnitId()))
		{
			++Hit;
		}
	}
	if (Hit == 0 || !Inventory->RemoveItem(Charm->Id, 1))
	{
		OutMessage = FString::Printf(TEXT("たから：%s の大技が届く所（%.0fm）に敵がいない"), *Charm->Name, Charm->CharmRadiusM);
		return false;
	}
	if (UEvsAudioSubsystem* Audio = GetGameSubsystem<UEvsAudioSubsystem>(this))
	{
		Audio->RequestCue(TEXT("Spell"));
	}
	OutMessage = FString::Printf(TEXT("%s の大技！ 周りの敵 %d 体に %.0f の被害（残り %d 枚）"), *Charm->Name, Hit, Damage, Inventory->GetCount(Charm->Id));
	return true;
}

bool AEvsGameMode::UseHealItemOnParty(FName ItemId, FString& OutMessage)
{
	UEvsBattleSubsystem* Battle = GetWorld()->GetSubsystem<UEvsBattleSubsystem>();
	const UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	if (!Battle || !Units)
	{
		OutMessage = TEXT("いまは使えません");
		return false;
	}
	TArray<int32> UnitIds;
	if (Units->GetLeaderUnitId() != 0)
	{
		UnitIds.Add(Units->GetLeaderUnitId());
	}
	for (const TPair<int32, int32>& Pair : CompanionUnitByPerson)
	{
		UnitIds.Add(Pair.Value);
	}
	return Battle->UseHealItemOnUnits(ItemId, UnitIds, OutMessage);
}

bool AEvsGameMode::UseSelectedItem(FString& OutMessage)
{
	const UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	const UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	if (!Party || !Inventory || !Master)
	{
		OutMessage = TEXT("使えません：仕組みがそろっていません");
		return false;
	}
	const TArray<const FEvsItemDef*> Owned = EvsInventoryView::Owned(Inventory->GetState(), Master->Get().Items);
	if (!Owned.IsValidIndex(Party->GetItemCursor()))
	{
		OutMessage = TEXT("使えません：品物を持っていません");
		return false;
	}
	// 巻物：覚えさせる人を選ぶ画面へ移る。人を選んだあとの Enter・クリックで、その人に覚えさせる（DEC-224）。
	UEvsPartySubsystem* MutableParty = GetGameSubsystem<UEvsPartySubsystem>(this);
	if (const FEvsItemDef* Scroll = Master->Get().FindItem(MutableParty ? MutableParty->GetScrollTarget() : NAME_None))
	{
		const bool bLearned = LearnScroll(Scroll->Id, MutableParty->GetSelectedPersonId(), OutMessage);
		if (bLearned)
		{
			MutableParty->EndScrollTarget();
		}
		return bLearned;
	}
	const FEvsItemDef* Selected = Owned[Party->GetItemCursor()];
	if (EvsScroll::IsScroll(*Selected) && MutableParty)
	{
		MutableParty->BeginScrollTarget(Selected->Id);
		OutMessage = FString::Printf(TEXT("%s：だれに おぼえさせますか？"), *Selected->Name);
		return true;
	}
	// フライのまきもの：持ち物の画面で選ぶと、フライを唱える（行き先の選びが出る。原作のフィールドの魔法の一覧に当たる）。
	if (Selected->GrantsTravel == FName(TEXT("Step")))
	{
		return CastStep(OutMessage);
	}
	if (!Selected->GrantsTravel.IsNone())
	{
		return CastFly(OutMessage);
	}
	// 笛・輪：場所の種類で使えるかを確かめ、使えれば飛ぶ（DEC-229 の (4)）。
	if (EvsTravel::ToolOfItem(Selected->Id) != EEvsTravelTool::None)
	{
		return UseTravelItem(Selected->Id, OutMessage);
	}
	return UseHealItemOnParty(Selected->Id, OutMessage);
}

FName AEvsGameMode::GetCurrentTownId() const
{
	const UEvsUnitSubsystem* Units = GetWorld() ? GetWorld()->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	if (!Units)
	{
		return NAME_None;
	}
	const FVector Leader = Units->GetLeaderLocation();
	const int32 Index = EvsTravel::FindTownAt(FVector2D(Leader.X * 0.01, Leader.Y * 0.01), TravelTowns);
	return TravelTowns.IsValidIndex(Index) ? TravelTowns[Index].Id : NAME_None;
}

EEvsPlaceKind AEvsGameMode::GetCurrentPlaceKind() const
{
	EvsTravel::FPlaceFacts Facts;
	Facts.bInsideTown = !GetCurrentTownId().IsNone();
	const UEvsUnitSubsystem* Units = GetWorld() ? GetWorld()->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	if (Units)
	{
		const FVector Leader = Units->GetLeaderLocation();
		Facts.bInDungeon = EvsTravel::FindDungeonAt(FVector2D(Leader.X * 0.01, Leader.Y * 0.01), TravelDungeons) != INDEX_NONE;
	}
	// 海は、まだ世界に無いので偽のまま（場所の範囲ができたら、ここへつなぐ）。ダンジョンの円も、いまの世界には無い（試験の場だけ）。
	return EvsTravel::KindAt(Facts);
}

void AEvsGameMode::UpdateDungeonEntrance()
{
	UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	const UEvsUnitSubsystem* Units = GetWorld() ? GetWorld()->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	if (TravelDungeons.Num() == 0 || !Progress || !Units)
	{
		return;
	}
	const FVector Leader = Units->GetLeaderLocation();
	const bool bInDungeon = EvsTravel::FindDungeonAt(FVector2D(Leader.X * 0.01, Leader.Y * 0.01), TravelDungeons) != INDEX_NONE;
	TArray<FName> Flags;
	Progress->GetFlags(Flags);
	if (EntranceWatch.Observe(bInDungeon, FVector2D(Leader.X, Leader.Y), Flags))
	{
		Progress->SetFlags(Flags);
	}
}

bool AEvsGameMode::UpdateDungeonExitTo()
{
	const UEvsUnitSubsystem* Units = GetWorld() ? GetWorld()->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	if (!Units)
	{
		return false;
	}
	const FVector Leader = Units->GetLeaderLocation();
	const FVector2D LeaderM(Leader.X * 0.01, Leader.Y * 0.01);
	for (const EvsTravel::FDungeonSite& Site : TravelDungeons)
	{
		if (!Site.bHasExitTo
			|| FMath::Abs(LeaderM.X - Site.ExitCellM.X) > Site.ExitCellHalfM || FMath::Abs(LeaderM.Y - Site.ExitCellM.Y) > Site.ExitCellHalfM)
		{
			continue;
		}
		// 出る先は、ダンジョンの外（並びの長方形の外）。外なら、出たあと同じ出口を踏み直さない。
		if (!ReturnToEntrance(Site.ExitToM * 100.0))
		{
			return false;
		}
		if (UEvsNoticeSubsystem* Notice = GetGameSubsystem<UEvsNoticeSubsystem>(this))
		{
			Notice->Post(TEXT("出口を抜けて、外へ出た"));
		}
		return true;
	}
	return false;
}

void AEvsGameMode::CaptureCompanionZOffsets(const FVector& Start)
{
	FlightCompanionZOffsetCm.Reset();
	const UEvsUnitSubsystem* Units = GetWorld() ? GetWorld()->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	if (!Units)
	{
		return;
	}
	for (const TPair<int32, int32>& Pair : CompanionUnitByPerson)
	{
		FVector Old;
		if (Units->GetUnitLocation(Pair.Value, Old))
		{
			FlightCompanionZOffsetCm.Add(Pair.Value, Old.Z - Start.Z);
		}
	}
}

bool AEvsGameMode::ReturnToEntrance(const FVector2D& EntranceCm)
{
	UWorld* World = GetWorld();
	const UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	if (!Units || !Progress)
	{
		return false;
	}
	const UEvsGroundSubsystem* Ground = World->GetSubsystem<UEvsGroundSubsystem>();
	const FVector Start = Units->GetLeaderLocation();
	const double GroundZ = Ground && Ground->HasTerrain() ? Ground->GetGroundZ(EntranceCm.X, EntranceCm.Y) : Start.Z;
	CaptureCompanionZOffsets(Start);
	ApplyFlightPosition(FVector(EntranceCm.X, EntranceCm.Y, GroundZ));
	TArray<FName> Flags;
	Progress->GetFlags(Flags);
	if (EvsTravel::ForgetEntrance(Flags))
	{
		Progress->SetFlags(Flags);
	}
	UpdateDungeonEntrance();	// 外へ出たので、見張りも外にいる状態へ
	return true;
}

FString AEvsGameMode::GetTownName(FName TownId) const
{
	const EvsTravel::FTownSite* Town = TravelTowns.FindByPredicate([TownId](const EvsTravel::FTownSite& T) { return T.Id == TownId; });
	return Town && !Town->Name.IsEmpty() ? Town->Name : TownId.ToString();
}

TArray<FString> AEvsGameMode::DescribeFlyTowns() const
{
	TArray<FString> Names;
	const UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	if (Progress)
	{
		TArray<FName> Flags;
		Progress->GetFlags(Flags);
		for (const FName Id : EvsTravel::FlyTowns(Flags))
		{
			Names.Add(GetTownName(Id));
		}
	}
	return Names;
}

FString AEvsGameMode::DescribeFluteTown() const
{
	const UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	TArray<FName> Flags;
	if (Progress)
	{
		Progress->GetFlags(Flags);
	}
	const FName Town = EvsTravel::FluteTown(Flags);
	return Town.IsNone() ? FString() : GetTownName(Town);
}

namespace
{
	// 笛の記録・フライの登録ができる施設の定義：魂の保管所とマジックギルド（種類が違う・無ければ nullptr）。
	const FEvsServiceDef* EvsFindVault(const UEvsMasterDataSubsystem* Master, FName VaultId)
	{
		const FEvsServiceDef* Def = Master ? Master->Get().Scenario.Services.FindByPredicate([VaultId](const FEvsServiceDef& S) { return S.Id == VaultId; }) : nullptr;
		return Def && (Def->Kind == EEvsServiceKind::SoulVault || Def->Kind == EEvsServiceKind::Guild) ? Def : nullptr;
	}
}

FVector2D AEvsGameMode::GetServicePositionM(const FEvsServiceDef& Def) const
{
	if (Def.AtTown)
	{
		// 町のデータ（towns.json）から作った施設：Town の町の広場の中心からのずれ。
		if (const EvsTravel::FTownSite* Town = TravelTowns.FindByPredicate([&Def](const EvsTravel::FTownSite& T) { return T.Id == Def.Town; }))
		{
			return Town->Center + Def.Location;
		}
	}
	return (Def.AtStartTown && bHasStartTown ? StartTownPlazaM : ScenarioOrigin) + Def.Location;
}

FName AEvsGameMode::GetServiceTownId(const FEvsServiceDef& Def) const
{
	const FName Explicit = !Def.Town.IsNone() ? Def.Town : (Def.AtStartTown && bHasStartTown ? StartTownId : NAME_None);
	return EvsTravel::TownOfVault(Explicit, GetServicePositionM(Def), TravelTowns);
}

bool AEvsGameMode::RecordFluteAtVault(FName VaultId, FString& OutMessage)
{
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	const FEvsServiceDef* Vault = EvsFindVault(Master, VaultId);
	if (!Vault || !Progress)
	{
		OutMessage = TEXT("いまは使えません");
		return false;
	}
	const FName Town = GetServiceTownId(*Vault);
	if (Town.IsNone())
	{
		OutMessage = Vault->Name + TEXT("：ここは町の中にないので、笛に記録できない");
		return false;
	}
	TArray<FName> Flags;
	Progress->GetFlags(Flags);
	const FName Before = EvsTravel::FluteTown(Flags);
	EvsTravel::RecordFlute(Flags, Town);
	Progress->SetFlags(Flags);
	OutMessage = FString::Printf(TEXT("%s：かぜのふえに「%s」を 記録した%s"), *Vault->Name, *GetTownName(Town),
		!Before.IsNone() && Before != Town ? *FString::Printf(TEXT("（前の記録「%s」は消えた）"), *GetTownName(Before)) : TEXT(""));
	return true;
}

bool AEvsGameMode::RegisterFlyAtVault(FName VaultId, FString& OutMessage)
{
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	UEvsScreenFlowSubsystem* Flow = GetWorld() ? GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>() : nullptr;
	const FEvsServiceDef* Vault = EvsFindVault(Master, VaultId);
	if (!Vault || !Progress)
	{
		OutMessage = TEXT("いまは使えません");
		return false;
	}
	const FName Town = GetServiceTownId(*Vault);
	if (Town.IsNone())
	{
		OutMessage = Vault->Name + TEXT("：ここは町の中にないので、フライに登録できない");
		return false;
	}
	TArray<FName> Flags;
	Progress->GetFlags(Flags);
	switch (EvsTravel::RegisterFly(Flags, Town))
	{
	case EvsTravel::ERegisterFly::Added:
		Progress->SetFlags(Flags);
		OutMessage = FString::Printf(TEXT("%s：フライに「%s」を 登録した（%d / %d）"), *Vault->Name, *GetTownName(Town), EvsTravel::FlyTowns(Flags).Num(), EvsTravel::MaxFlyTowns);
		return true;
	case EvsTravel::ERegisterFly::AlreadyRegistered:
		OutMessage = FString::Printf(TEXT("%s：「%s」は もう フライに 登録してある"), *Vault->Name, *GetTownName(Town));
		return false;
	case EvsTravel::ERegisterFly::Full:
		if (!Flow || !Flow->SwitchToFlyReplace(EvsTravel::FlyTowns(Flags).Num()))
		{
			OutMessage = TEXT("いまは使えません");
			return false;
		}
		PendingFlyRegisterTown = Town;
		OutMessage = FString::Printf(TEXT("登録は %d か所で いっぱい。「%s」を登録するために、どの町を 消しますか？"), EvsTravel::MaxFlyTowns, *GetTownName(Town));
		return true;
	case EvsTravel::ERegisterFly::NoTown:
		break;
	}
	OutMessage = Vault->Name + TEXT("：町が分からない");
	return false;
}

bool AEvsGameMode::BeginFlight(FName TownId)
{
	const EvsTravel::FTownSite* Town = TravelTowns.FindByPredicate([TownId](const EvsTravel::FTownSite& T) { return T.Id == TownId; });
	return Town && BeginFlightAt(GetLandingM(*Town));
}

bool AEvsGameMode::IsLandingFree(const FVector2D& PosM, FString* OutReason) const
{
	auto Fail = [OutReason](const TCHAR* Reason) { if (OutReason) { *OutReason = Reason; } return false; };
	UWorld* World = GetWorld();
	if (!World)
	{
		return true;
	}
	const FVector2D Cm = PosM * 100.0;
	const UEvsGroundSubsystem* Ground = World->GetSubsystem<UEvsGroundSubsystem>();
	if (Ground && Ground->HasWaterRule() && Ground->IsBlockedAt(Cm.X, Cm.Y))
	{
		return Fail(Ground->IsDeepWaterAt(Cm.X, Cm.Y) ? TEXT("入れない水") : TEXT("倒木・大岩の列のそば"));
	}
	// ダンジョンの並びの範囲なら、壁のマスには降りない（町の中のほこらなど）。
	for (const FEvsWorldDungeon& D : LevelDungeons)
	{
		const FVector2D Off = PosM - EvsDungeon::BoundsCenterM(D.Layout);
		const FVector2D Half = EvsDungeon::BoundsHalfSizeM(D.Layout);
		if (FMath::Abs(Off.X) <= Half.X && FMath::Abs(Off.Y) <= Half.Y)
		{
			const FIntPoint Cell = EvsDungeon::CellAtM(D.Layout, PosM);
			if (!EvsDungeon::IsWalkable(EvsDungeon::CellAt(D.Layout, Cell.X, Cell.Y)))
			{
				return Fail(TEXT("ダンジョンの壁"));
			}
		}
	}
	// 話す人・井戸などの目印と、施設の目印のそばには降りない（重なって話しかけられなくなるため）。
	const double ClearCm = EvsTravel::LandingClearM * 100.0;
	for (const AEvsTalker* Talker : Talkers)
	{
		if (Talker && FVector2D::DistSquared(FVector2D(Talker->GetActorLocation()), Cm) < ClearCm * ClearCm)
		{
			return Fail(TEXT("人の目印のそば"));
		}
	}
	for (const AEvsServicePoint* Point : Services)
	{
		if (Point && FVector2D::DistSquared(FVector2D(Point->GetActorLocation()), Cm) < ClearCm * ClearCm)
		{
			return Fail(TEXT("施設の目印のそば"));
		}
	}
	// 建物・屋台・小物：主人公の体（カプセル）を立たせて、動かない物に重なるかを調べる。
	const double GroundCm = Ground && Ground->HasTerrain() ? Ground->GetGroundZ(Cm.X, Cm.Y) : 0.0;
	float Radius = 42.f;
	float HalfHeight = 96.f;
	TArray<const AActor*> Ignore;
	for (TActorIterator<AEvsPlayerCharacter> It(World); It; ++It)
	{
		Radius = It->GetCapsuleComponent()->GetScaledCapsuleRadius();
		HalfHeight = It->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		Ignore.Add(*It);
	}
	FCollisionQueryParams Query(SCENE_QUERY_STAT(EvsLanding), false);
	Query.AddIgnoredActors(Ignore);
	// 足元は地面に少し埋まるので、30cm 浮かせて調べる（坂の地面そのものには当てない）。
	const FVector Center(Cm.X, Cm.Y, GroundCm + HalfHeight + 30.0);
	FCollisionObjectQueryParams Objects;
	Objects.AddObjectTypesToQuery(ECC_WorldStatic);
	Objects.AddObjectTypesToQuery(ECC_WorldDynamic);
	TArray<FOverlapResult> Hits;
	if (World->OverlapMultiByObjectType(Hits, Center, FQuat::Identity, Objects, FCollisionShape::MakeCapsule(Radius, HalfHeight), Query) || Hits.Num() > 0)
	{
		if (OutReason)
		{
			const AActor* Hit = Hits.Num() > 0 ? Hits[0].GetActor() : nullptr;
			*OutReason = FString::Printf(TEXT("物に重なる（%s）"), Hit ? *Hit->GetActorNameOrLabel() : TEXT("?"));
		}
		return false;
	}
	return true;
}

FVector2D AEvsGameMode::GetLandingM(const EvsTravel::FTownSite& Town, bool* bOutMoved, bool* bOutFound) const
{
	// 探すのは町の円の中だけ（町の外へ降りると、町に着いたことにならない）。
	bool bFound = true;
	const FVector2D Spot = EvsTravel::FindLandingSpotM(Town.Center, FMath::Max(0.0, Town.RadiusM - 1.0), [this](const FVector2D& P) { return IsLandingFree(P); }, bFound);
	if (bOutMoved)
	{
		*bOutMoved = !Spot.Equals(Town.Center, 0.01);
	}
	if (bOutFound)
	{
		*bOutFound = bFound;
	}
	return Spot;
}

void AEvsGameMode::LogLandingSpots() const
{
	if (TravelTowns.Num() == 0)
	{
		return;
	}
	int32 AtCenter = 0;
	TArray<FString> Moved;
	TArray<FString> NotFound;
	for (const EvsTravel::FTownSite& Town : TravelTowns)
	{
		bool bMoved = false;
		bool bFound = true;
		const FVector2D Spot = GetLandingM(Town, &bMoved, &bFound);
		if (!bFound)
		{
			NotFound.Add(Town.Name);
		}
		else if (bMoved)
		{
			FString Reason;
			IsLandingFree(Town.Center, &Reason);
			Moved.Add(FString::Printf(TEXT("%s：中心 (%.0f, %.0f) は%s → (%.0f, %.0f) へ %.0fm ずらす"), *Town.Name, Town.Center.X, Town.Center.Y, *Reason, Spot.X, Spot.Y, FVector2D::Distance(Spot, Town.Center)));
		}
		else
		{
			++AtCenter;
		}
	}
	UE_LOG(LogEvsGame, Display, TEXT("笛・フライの降りる所：町 %d のうち 広場の中心 %d・ずらした %d（%s）・空きが無く中心のまま %d（%s）"),
		TravelTowns.Num(), AtCenter, Moved.Num(), *FString::Join(Moved, TEXT("、")), NotFound.Num(), *FString::Join(NotFound, TEXT("、")));
	if (NotFound.Num() > 0)
	{
		UE_LOG(LogEvsGame, Warning, TEXT("笛・フライで降りる所が空いていない町があります（町の中心に降ります）：%s"), *FString::Join(NotFound, TEXT("、")));
	}
}

void AEvsGameMode::PlanFlightAt(const FVector2D& CenterM, EvsTravel::FFlightPlan& OutPlan, TArray<double>& OutGroundZ) const
{
	UWorld* World = GetWorld();
	UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	OutGroundZ.Reset();
	if (!Units)
	{
		OutPlan = EvsTravel::FFlightPlan();
		return;
	}
	const UEvsGroundSubsystem* Ground = World->GetSubsystem<UEvsGroundSubsystem>();
	const FVector Start = Units->GetLeaderLocation();
	auto GroundZ = [Ground, &Start](double XCm, double YCm) { return Ground && Ground->HasTerrain() ? Ground->GetGroundZ(XCm, YCm) : Start.Z; };
	const FVector End(CenterM.X * 100.0, CenterM.Y * 100.0, GroundZ(CenterM.X * 100.0, CenterM.Y * 100.0));
	OutPlan = EvsTravel::MakeFlightPlan(Start, End, GroundZ);
	constexpr int32 Samples = 64;
	for (int32 Index = 0; Index <= Samples; ++Index)
	{
		const double Alpha = static_cast<double>(Index) / static_cast<double>(Samples);
		OutGroundZ.Add(GroundZ(FMath::Lerp(Start.X, End.X, Alpha), FMath::Lerp(Start.Y, End.Y, Alpha)));
	}
}

bool AEvsGameMode::BeginFlightAt(const FVector2D& CenterM)
{
	UWorld* World = GetWorld();
	UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	UEvsScreenFlowSubsystem* Flow = World ? World->GetSubsystem<UEvsScreenFlowSubsystem>() : nullptr;
	if (!Units || !Flow || bFlying)
	{
		return false;
	}
	// メニュー・ギルドの選びの中から使ったときは、それを閉じてから飛ぶ。ほかの画面（店・題名など）では飛ばない。
	const EEvsScreen Screen = Flow->GetState().Screen;
	if (Screen != EEvsScreen::Playing && Screen != EEvsScreen::Menu && Screen != EEvsScreen::GuildMenu)
	{
		return false;
	}
	const UEvsGroundSubsystem* Ground = World->GetSubsystem<UEvsGroundSubsystem>();
	const FVector Start = Units->GetLeaderLocation();
	auto GroundZ = [Ground, &Start](double XCm, double YCm) { return Ground && Ground->HasTerrain() ? Ground->GetGroundZ(XCm, YCm) : Start.Z; };
	const FVector End(CenterM.X * 100.0, CenterM.Y * 100.0, GroundZ(CenterM.X * 100.0, CenterM.Y * 100.0));
	FlightPlan = EvsTravel::MakeFlightPlan(Start, End, GroundZ);
	CaptureCompanionZOffsets(Start);
	if (Screen == EEvsScreen::Menu)
	{
		Flow->CloseMenu();
	}
	else if (Screen == EEvsScreen::GuildMenu)
	{
		Flow->CloseGuildMenu();
	}
	if (!Flow->OpenFlight())
	{
		return false;
	}
	bFlying = true;
	FlightElapsedSec = 0.0;
	{
		const FVector Heading = End - Start;
		const bool bHasHeading = FVector2D(Heading).Size() > 100.0;	// 同じ所へ飛ぶときは、向きを変えない
		const float HeadingYaw = FMath::RadiansToDegrees(FMath::Atan2(Heading.Y, Heading.X));
		for (TActorIterator<AEvsPlayerCharacter> It(World); It; ++It)
		{
			It->SetFlightView(true, bHasHeading ? HeadingYaw : It->GetControlRotation().Yaw);
		}
		if (AEvsPlayerController* FlightPc = Cast<AEvsPlayerController>(World->GetFirstPlayerController()))
		{
			FlightPc->SetFullTickWhenPaused(true);
		}
	}
	// 飛んでいる間はゲームを止める（世界の時計も止まる）ので、止まらない時計で進める。
	FlightTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float DeltaSec)
	{
		AdvanceFlight(DeltaSec);
		return bFlying;
	}));
	return true;
}

void AEvsGameMode::ApplyFlightPosition(const FVector& FeetCm)
{
	UWorld* World = GetWorld();
	UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	if (!Units)
	{
		return;
	}
	for (TActorIterator<AEvsPlayerCharacter> It(World); It; ++It)
	{
		It->SetActorLocation(FeetCm + FVector(0.0, 0.0, It->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 20.0), false, nullptr, ETeleportType::TeleportPhysics);
	}
	Units->SetLeaderLocation(FeetCm);
	// 同行中の仲間も一緒に。主人公の周りへ円に並べ、高さは飛ぶ前の主人公との差を保つ。
	int32 Index = 0;
	const int32 Count = CompanionUnitByPerson.Num();
	for (const TPair<int32, int32>& Pair : CompanionUnitByPerson)
	{
		const double* ZOffset = FlightCompanionZOffsetCm.Find(Pair.Value);
		if (!ZOffset)
		{
			continue;
		}
		const double Angle = 2.0 * UE_DOUBLE_PI * static_cast<double>(Index++) / static_cast<double>(FMath::Max(Count, 1));
		Units->SetUnitLocation(Pair.Value, FVector(FeetCm.X + FMath::Cos(Angle) * 300.0, FeetCm.Y + FMath::Sin(Angle) * 300.0, FeetCm.Z + *ZOffset));
	}
}

void AEvsGameMode::AdvanceFlight(double DeltaSec)
{
	if (!bFlying)
	{
		return;
	}
	FlightElapsedSec += FMath::Max(DeltaSec, 0.0);
	ApplyFlightPosition(EvsTravel::FlightPosition(FlightPlan, FlightElapsedSec));
	if (FlightElapsedSec >= FlightPlan.TotalSec())
	{
		EndFlight();
	}
}

void AEvsGameMode::EndFlight()
{
	if (!bFlying)
	{
		return;
	}
	ApplyFlightPosition(FlightPlan.EndCm);
	bFlying = false;
	if (UEvsScreenFlowSubsystem* Flow = GetWorld() ? GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>() : nullptr)
	{
		Flow->CloseFlight();
	}
	for (TActorIterator<AEvsPlayerCharacter> It(GetWorld()); It; ++It)
	{
		It->SetFlightView(false, 0.f);
	}
	if (AEvsPlayerController* FlightPc = GetWorld() ? Cast<AEvsPlayerController>(GetWorld()->GetFirstPlayerController()) : nullptr)
	{
		FlightPc->SetFullTickWhenPaused(false);
	}
	if (UEvsNoticeSubsystem* Notice = GetGameSubsystem<UEvsNoticeSubsystem>(this))
	{
		const FName Here = GetCurrentTownId();
		Notice->Post(Here.IsNone() ? FString(TEXT("目的の場所に 着いた")) : FString::Printf(TEXT("「%s」に 着いた"), *GetTownName(Here)));
	}
}

bool AEvsGameMode::UseTravelItem(FName ItemId, FString& OutMessage)
{
	UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	const UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	const EEvsTravelTool Tool = EvsTravel::ToolOfItem(ItemId);
	if (!Inventory || !Progress || Tool == EEvsTravelTool::None)
	{
		OutMessage = TEXT("使えません");
		return false;
	}
	if (bFlying)
	{
		OutMessage = TEXT("いまは 飛んでいる");
		return false;
	}
	// 持ち物の写しで確かめる：断ったときは、持ち物を書き換えない（品が減らない）。
	TArray<FName> Flags;
	Progress->GetFlags(Flags);
	FVector2D EntranceCm;
	const bool bHasEntrance = EvsTravel::EntranceOf(Flags, EntranceCm);
	FEvsInventoryState Items = Inventory->GetState();
	if (!EvsTravel::TryUseItem(Items, ItemId, GetCurrentPlaceKind(), bHasEntrance, OutMessage))
	{
		return false;
	}
	if (Tool == EEvsTravelTool::PrayerRing)
	{
		// いのりのわ：ダンジョンの中で、入った入口の外へ出る（飛ばず、すぐ着く）。メニューから使ったときは閉じる。
		if (!ReturnToEntrance(EntranceCm))
		{
			OutMessage = TEXT("いのりのわ：いまは使えない（品は減らない）");
			return false;
		}
		UEvsScreenFlowSubsystem* Flow = GetWorld() ? GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>() : nullptr;
		if (Flow && Flow->GetState().Screen == EEvsScreen::Menu)
		{
			Flow->CloseMenu();
		}
		Inventory->SetState(Items);
		return true;
	}
	const FName Destination = EvsTravel::FluteTown(Flags);
	if (Destination.IsNone())
	{
		OutMessage = TEXT("かぜのふえ：記録した町が まだ無い（魂の保管所で、笛に町を記録する。笛は減らない）");
		return false;
	}
	if (Destination == GetCurrentTownId())
	{
		OutMessage = FString::Printf(TEXT("かぜのふえ：もう記録した町「%s」の中にいる（笛は減らない）"), *GetTownName(Destination));
		return false;
	}
	if (!BeginFlight(Destination))
	{
		OutMessage = TEXT("かぜのふえ：いまは飛べない、または記録した町の場所が分からない（笛は減らない）");
		return false;
	}
	Inventory->SetState(Items);
	OutMessage = FString::Printf(TEXT("%s。「%s」へ 飛んでいく"), *OutMessage, *GetTownName(Destination));
	return true;
}

bool AEvsGameMode::PrepareFly(int32 CasterPersonId, FString& OutMessage, const FEvsSpellDef*& OutSpell, int32& OutUnitId, float& OutMp) const
{
	const UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const UEvsUnitSubsystem* Units = GetWorld() ? GetWorld()->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	if (!Party || !Master || !Units)
	{
		OutMessage = TEXT("使えません");
		return false;
	}
	OutSpell = Master->Get().Spells.FindByPredicate([](const FEvsSpellDef& S) { return S.Travel == FName(TEXT("Fly")); });
	const FEvsPartyMember* Caster = EvsParty::Find(Party->GetRoster(), CasterPersonId);
	if (!OutSpell || !Caster)
	{
		OutMessage = TEXT("フライ：唱える人かフライの定義が ありません");
		return false;
	}
	OutUnitId = Caster->Protagonist ? Units->GetLeaderUnitId() : FindCompanionUnitId(CasterPersonId);
	float MaxMp = 0.f;
	OutMp = 0.f;
	if (OutUnitId == 0 || !Units->GetUnitMp(OutUnitId, OutMp, MaxMp))
	{
		OutMessage = FString::Printf(TEXT("フライ：%s は いま ワールドにいない"), *Caster->Name);
		return false;
	}
	const UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	TArray<FName> Flags;
	if (Progress)
	{
		Progress->GetFlags(Flags);
	}
	return EvsTravel::CanCastFly(*Caster, EvsTravel::FlyLearned(Flags), *OutSpell, OutMp, GetCurrentPlaceKind(), OutMessage);
}

int32 AEvsGameMode::PickFlyCaster(FString& OutError) const
{
	// 原作の ROM では MP はパーティー全体で 1 つ（区画 15 の $4A・$4B）。今作は人ごとに MP を持つので（DEC-341）、
	// 同行中の人のうち、フライを唱えられる（MP が足りる）人で、MP がいちばん多い人が唱える（同じなら名簿の先）。
	const UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	int32 Best = 0;
	float BestMp = -1.f;
	FString BestFailure = TEXT("フライを 唱えられる人がいない");
	float BestFailureMp = -1.f;
	if (Party)
	{
		for (const FEvsPartyMember& Member : Party->GetRoster().Members)
		{
			FString Message;
			const FEvsSpellDef* Spell = nullptr;
			int32 UnitId = 0;
			float Mp = 0.f;
			if (PrepareFly(Member.PersonId, Message, Spell, UnitId, Mp))
			{
				if (Mp > BestMp)
				{
					Best = Member.PersonId;
					BestMp = Mp;
				}
			}
			else if (UnitId != 0 && Mp > BestFailureMp)
			{
				BestFailure = Message;	// MP が足りない・場所が使えない・まだ手に入れていない、など。MP が多い人の理由を出す
				BestFailureMp = Mp;
			}
		}
	}
	if (Best == 0)
	{
		OutError = BestFailure;
	}
	return Best;
}

bool AEvsGameMode::CastFly(FString& OutMessage)
{
	const UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	UEvsScreenFlowSubsystem* Flow = GetWorld() ? GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>() : nullptr;
	const UEvsBattleSubsystem* Battle = GetWorld() ? GetWorld()->GetSubsystem<UEvsBattleSubsystem>() : nullptr;
	if (!Progress || !Flow || bFlying)
	{
		OutMessage = TEXT("使えません");
		return false;
	}
	if (Battle && Battle->IsInBattle())
	{
		OutMessage = TEXT("フライ：戦闘中は唱えられない（MP は減らない）");	// 原作の ROM では、戦闘で唱える魔法の効き目の表にフライが無い（推定）
		return false;
	}
	const int32 CasterPersonId = PickFlyCaster(OutMessage);
	if (CasterPersonId == 0)
	{
		return false;
	}
	TArray<FName> Flags;
	Progress->GetFlags(Flags);
	const int32 Registered = EvsTravel::FlyTowns(Flags).Num();
	if (Registered == 0)
	{
		OutMessage = TEXT("フライ：登録した町が まだ無い（魂の保管所で、町を登録する。MP は減らない）");
		return false;
	}
	if (Flow->GetState().Screen == EEvsScreen::Menu)
	{
		Flow->CloseMenu();	// 持ち物の画面から選んだときは、閉じてから行き先の選びを出す
	}
	if (!Flow->OpenFlyTownChoice(Registered))
	{
		OutMessage = TEXT("フライ：いまは唱えられない（MP は減らない）");
		return false;
	}
	PendingFlyCasterPerson = CasterPersonId;
	OutMessage = TEXT("フライ：どの町へ とびますか？");
	return true;
}

bool AEvsGameMode::CastStep(FString& OutMessage)
{
	UWorld* World = GetWorld();
	const UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	const UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	UEvsScreenFlowSubsystem* Flow = World ? World->GetSubsystem<UEvsScreenFlowSubsystem>() : nullptr;
	const UEvsBattleSubsystem* Battle = World ? World->GetSubsystem<UEvsBattleSubsystem>() : nullptr;
	const FEvsSpellDef* Spell = Master ? Master->Get().Spells.FindByPredicate([](const FEvsSpellDef& S) { return S.Travel == FName(TEXT("Step")); }) : nullptr;
	if (!Progress || !Party || !Units || !Flow || !Spell || bFlying)
	{
		OutMessage = TEXT("使えません");
		return false;
	}
	if (Battle && Battle->IsInBattle())
	{
		OutMessage = TEXT("ステップ：戦闘中は唱えられない（MP は減らない）");
		return false;
	}
	TArray<FName> Flags;
	Progress->GetFlags(Flags);
	FVector2D EntranceCm;
	const bool bHasEntrance = EvsTravel::EntranceOf(Flags, EntranceCm);
	// 【仮】唱える人はフライと同じ決め方：唱えられる同行中の人のうち、MP がいちばん多い人（同じなら名簿の先）。
	int32 BestUnit = 0;
	float BestMp = -1.f;
	FString BestFailure = TEXT("ステップを 唱えられる人がいない");
	float BestFailureMp = -1.f;
	for (const FEvsPartyMember& Member : Party->GetRoster().Members)
	{
		const int32 UnitId = Member.Protagonist ? Units->GetLeaderUnitId() : FindCompanionUnitId(Member.PersonId);
		float Mp = 0.f;
		float MaxMp = 0.f;
		if (UnitId == 0 || !Units->GetUnitMp(UnitId, Mp, MaxMp))
		{
			continue;
		}
		FString Reason;
		if (EvsTravel::CanCastStep(Member, EvsTravel::StepLearned(Flags), *Spell, Mp, GetCurrentPlaceKind(), bHasEntrance, Reason))
		{
			if (Mp > BestMp)
			{
				BestUnit = UnitId;
				BestMp = Mp;
			}
		}
		else if (Mp > BestFailureMp)
		{
			BestFailure = Reason;
			BestFailureMp = Mp;
		}
	}
	if (BestUnit == 0)
	{
		OutMessage = BestFailure;
		return false;
	}
	if (!ReturnToEntrance(EntranceCm))
	{
		OutMessage = TEXT("ステップ：いまは唱えられない（MP は減らない）");
		return false;
	}
	Units->SetUnitMp(BestUnit, BestMp - Spell->MpCost);
	if (Flow->GetState().Screen == EEvsScreen::Menu)
	{
		Flow->CloseMenu();
	}
	OutMessage = TEXT("ステップを 唱えた（入った入口の外へ出る）");
	return true;
}

bool AEvsGameMode::ConfirmTownChoice(FString& OutMessage)
{
	UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	UEvsScreenFlowSubsystem* Flow = GetWorld() ? GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>() : nullptr;
	UEvsUnitSubsystem* Units = GetWorld() ? GetWorld()->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	if (!Progress || !Flow || !Units || Flow->GetState().Screen != EEvsScreen::GuildMenu || Flow->GetState().GuildPane == EEvsGuildPane::Root)
	{
		return false;
	}
	TArray<FName> Flags;
	Progress->GetFlags(Flags);
	const TArray<FName> Registered = EvsTravel::FlyTowns(Flags);
	const int32 Index = Flow->GetState().GuildCursor;
	if (!Registered.IsValidIndex(Index))
	{
		OutMessage = TEXT("町を 選べません");
		return false;
	}
	if (Flow->GetState().GuildPane == EEvsGuildPane::FlyTownReplace)
	{
		const FName Old = Registered[Index];
		if (!EvsTravel::ReplaceFly(Flags, Old, PendingFlyRegisterTown))
		{
			OutMessage = TEXT("登録を 入れ替えられません");
			return false;
		}
		Progress->SetFlags(Flags);
		OutMessage = FString::Printf(TEXT("「%s」を 消して、「%s」を フライに 登録した"), *GetTownName(Old), *GetTownName(PendingFlyRegisterTown));
		PendingFlyRegisterTown = NAME_None;
		Flow->BackToGuildRoot();
		return true;
	}
	// フライの行き先：唱えた人と、その時の MP・場所をもう一度確かめてから飛ぶ。
	const FName Destination = Registered[Index];
	const FEvsSpellDef* Spell = nullptr;
	int32 UnitId = 0;
	float Mp = 0.f;
	if (!PrepareFly(PendingFlyCasterPerson, OutMessage, Spell, UnitId, Mp))
	{
		return false;
	}
	if (Destination == GetCurrentTownId())
	{
		OutMessage = FString::Printf(TEXT("フライ：もう「%s」の中にいる（MP は減らない）"), *GetTownName(Destination));
		return false;
	}
	if (!BeginFlight(Destination))
	{
		OutMessage = TEXT("フライ：いまは飛べない、またはその町の場所が分からない（MP は減らない）");
		return false;
	}
	Units->SetUnitMp(UnitId, Mp - Spell->MpCost);
	PendingFlyCasterPerson = 0;
	OutMessage = FString::Printf(TEXT("フライを 唱えた。「%s」へ 飛んでいく"), *GetTownName(Destination));
	return true;
}

bool AEvsGameMode::LearnScroll(FName ItemId, int32 PersonId, FString& OutMessage)
{
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const FEvsItemDef* Item = Master ? Master->Get().FindItem(ItemId) : nullptr;
	if (!Party || !Inventory || !Item)
	{
		OutMessage = TEXT("使えません：仕組みがそろっていません");
		return false;
	}
	FEvsPartyRoster Roster = Party->GetRoster();
	FEvsInventoryState Items = Inventory->GetState();
	FEvsPartyMember* Member = EvsParty::Find(Roster, PersonId);
	if (!Member)
	{
		OutMessage = TEXT("覚えさせる人がいません");
		return false;
	}
	if (!EvsScroll::Learn(*Member, Items, Master->Get().UnitTypes, Master->Get().Spells, *Item, OutMessage))
	{
		return false;	// 断ったときは名簿も持ち物も書き換えない
	}
	Party->SetRoster(Roster);
	Inventory->SetState(Items);
	return true;
}

int32 AEvsGameMode::PayMercenaryUpkeep()
{
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	if (!Party || !Inventory)
	{
		return 0;
	}
	FEvsPartyRoster Roster = Party->GetRoster();
	FEvsInventoryState Items = Inventory->GetState();
	int32 Paid = 0;
	const TArray<TPair<int32, FString>> Dismissed = EvsServices::PayUpkeep(Roster, Items, Paid);
	if (Paid == 0 && Dismissed.Num() == 0)
	{
		return 0;	// 傭兵がいない
	}
	Party->SetRoster(Roster);
	Inventory->SetState(Items);
	TArray<FString> Names;
	for (const TPair<int32, FString>& Gone : Dismissed)
	{
		if (const int32* UnitId = CompanionUnitByPerson.Find(Gone.Key))
		{
			if (Units)
			{
				Units->DespawnUnit(*UnitId);
			}
			CompanionUnitByPerson.Remove(Gone.Key);
		}
		Names.Add(Gone.Value);
	}
	SyncPartyOrders();	// 去った傭兵への号令を、人物の側の表からも消す（仕様書 06.03.03）
	if (UEvsNoticeSubsystem* Notice = GetGameSubsystem<UEvsNoticeSubsystem>(this))
	{
		Notice->Post(Dismissed.Num() > 0
			? FString::Printf(TEXT("傭兵の維持費 %d を払った。お金が足りず %s が去った"), Paid, *FString::Join(Names, TEXT("・")))
			: FString::Printf(TEXT("傭兵の維持費 %d を払った"), Paid));
	}
	return Dismissed.Num();
}

void AEvsGameMode::SyncPartyOrders()
{
	UEvsUnitSubsystem* Units = GetWorld() ? GetWorld()->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	const UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	if (Units && Party)
	{
		Units->SetPersonOrders(EvsParty::PersonOrders(Party->GetRoster()));
	}
}

bool AEvsGameMode::ApplyBehaviorProgram(const FEvsBehaviorProgram& Program, FString& OutError)
{
	UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	TArray<FString> Errors;
	if (!Units || Units->RegisterBehaviorProgram(Program, Errors) == INDEX_NONE)
	{
		OutError = FString::Join(Errors, TEXT(" / "));
		return false;
	}
	return true;
}

bool AEvsGameMode::MakePersonalBehaviorForSelected(FString& OutMessage)
{
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	UEvsBehaviorEditSubsystem* Edit = GetGameSubsystem<UEvsBehaviorEditSubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	if (!Party || !Edit || !Master)
	{
		OutMessage = TEXT("この人だけのプログラムを作れません：仕組みがそろっていません");
		return false;
	}
	const int32 PersonId = Party->GetSelectedPersonId();
	const TArray<FEvsBehaviorProgram> SavedPrograms = Edit->GetPrograms();
	FEvsPartyRoster Roster = Party->GetRoster();
	if (!Edit->MakePersonalProgram(Roster, PersonId, OutMessage))
	{
		return false;
	}
	// 動いている人物へ反映する。反映できなければ、編集中の中身も名簿も元のまま。
	const FEvsBehaviorProgram* Made = Edit->GetPrograms().FindByPredicate([PersonId](const FEvsBehaviorProgram& P) { return P.Name == EvsParty::PersonalProgramName(PersonId); });
	FString Error;
	if (!Made || !ApplyBehaviorProgram(*Made, Error))
	{
		Edit->RestorePrograms(SavedPrograms);
		OutMessage = TEXT("この人だけのプログラムを作れませんでした（反映できないので、元のままです）：") + Error;
		return false;
	}
	Party->SetRoster(Roster);
	const FEvsPartyMember* Member = EvsParty::Find(Party->GetRoster(), PersonId);
	const int32 UnitId = FindCompanionUnitId(PersonId);
	if (Units && Member && UnitId != 0 && !Units->SetUnitProgram(UnitId, FindBehaviorIndex(Member->BehaviorOverride)))
	{
		OutMessage += TEXT("　（動いている人物へは、まだ反映できていません）");
	}
	return true;
}

bool AEvsGameMode::ClearPersonalBehaviorForSelected(FString& OutMessage)
{
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	UEvsBehaviorEditSubsystem* Edit = GetGameSubsystem<UEvsBehaviorEditSubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	if (!Party || !Edit || !Master)
	{
		OutMessage = TEXT("この人だけのプログラムをやめられません：仕組みがそろっていません");
		return false;
	}
	const int32 PersonId = Party->GetSelectedPersonId();
	FEvsPartyRoster Roster = Party->GetRoster();
	if (!Edit->ClearPersonalProgram(Roster, PersonId, OutMessage))
	{
		return false;
	}
	Party->SetRoster(Roster);
	const FEvsPartyMember* Member = EvsParty::Find(Party->GetRoster(), PersonId);
	const FEvsUnitTypeDef* Type = Member ? Master->Get().FindUnitType(Member->UnitType) : nullptr;
	const int32 UnitId = FindCompanionUnitId(PersonId);
	if (Units && Member && Type && UnitId != 0 && !Units->SetUnitProgram(UnitId, FindBehaviorIndex(EvsParty::BehaviorNameFor(*Member, *Type))))
	{
		OutMessage += TEXT("　（動いている人物へは、まだ反映できていません）");
	}
	return true;
}

int32 AEvsGameMode::GetProtagonistPersonId() const
{
	const UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	const FEvsPartyMember* Protagonist = Party ? EvsParty::FindProtagonist(Party->GetRoster()) : nullptr;
	return Protagonist ? Protagonist->PersonId : 0;
}

bool AEvsGameMode::EquipBest(int32 PersonId, FString& OutMessage)
{
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	if (!Party || !Inventory || !Master)
	{
		OutMessage = TEXT("装備できません：仕組みがそろっていません");
		return false;
	}
	// 写しの上で付け替え、すべて成り立ってから書き戻す。
	FEvsPartyRoster Roster = Party->GetRoster();
	FEvsInventoryState Items = Inventory->GetState();
	FEvsPartyMember* Member = EvsParty::Find(Roster, PersonId);
	if (!Member)
	{
		OutMessage = TEXT("装備できません：その人は名簿にいません");
		return false;
	}
	const TArray<FEvsItemDef>& Defs = Master->Get().Items;
	auto Score = [&Defs](FName Id)
	{
		const FEvsItemDef* Def = Id.IsNone() ? nullptr : Defs.FindByPredicate([Id](const FEvsItemDef& Item) { return Item.Id == Id; });
		return Def ? Def->AttackBonus + Def->DefenseBonus + Def->MaxHpBonus : -1.f;
	};
	if (const UEvsBattleSubsystem* Battle = GetWorld()->GetSubsystem<UEvsBattleSubsystem>(); Battle && Battle->IsInBattle())
	{
		OutMessage = TEXT("戦闘中は装備を付け替えられません");	// 原作どおり（DEC-174）
		return false;
	}
	const EEvsJob Job = EvsEquipment::JobOf(*Member, Master->Get().UnitTypes);
	TArray<FString> Changed;
	for (int32 Index = 0; Index < static_cast<int32>(EEvsEquipSlot::Count); ++Index)
	{
		const EEvsEquipSlot Slot = static_cast<EEvsEquipSlot>(Index);
		if (!EvsEquipment::SlotUsable(Job, Slot))
		{
			continue;
		}
		const FEvsItemDef* Best = EvsEquipment::FindBest(Items, Defs, Slot, Job);
		FString Error;
		if (Best && Score(Best->Id) > Score(EvsEquipment::GetEquipped(*Member, Slot)) && EvsEquipment::Equip(*Member, Items, *Best, Error))
		{
			Changed.Add(FString::Printf(TEXT("%s：%s"), EvsEquipment::SlotName(Slot), *Best->Name));
		}
	}
	if (Changed.Num() == 0)
	{
		OutMessage = FString::Printf(TEXT("%s：付け替える装備がありません"), *Member->Name);
		return false;
	}
	const FString Name = Member->Name;
	Party->SetRoster(Roster);
	Inventory->SetState(Items);
	RefreshMemberStats(PersonId);
	OutMessage = FString::Printf(TEXT("%s が装備しました（%s）"), *Name, *FString::Join(Changed, TEXT("・")));
	return true;
}

bool AEvsGameMode::RefreshMemberStats(int32 PersonId)
{
	UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	const UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const FEvsPartyMember* Member = Party ? EvsParty::Find(Party->GetRoster(), PersonId) : nullptr;
	int32 TypeIndex = INDEX_NONE;
	const FEvsUnitTypeDef* Type = (Member && Master) ? Master->Get().FindUnitType(Member->UnitType, &TypeIndex) : nullptr;
	if (!Units || !Type)
	{
		return false;
	}
	const FEvsUnitSpawnParams Params = EvsGameplay::MakeMemberSpawnParams(*Type, TypeIndex, *Member, INDEX_NONE, Master->Get().Items, Master->Get().Spells, Master->Get().Growth);
	int32 UnitId = 0;
	AEvsPlayerCharacter* Hero = nullptr;
	if (Member->Protagonist)
	{
		for (TActorIterator<AEvsPlayerCharacter> It(GetWorld()); It; ++It)
		{
			Hero = *It;
			UnitId = Hero->GetUnitId();
		}
	}
	else if (const int32* Found = CompanionUnitByPerson.Find(PersonId))
	{
		UnitId = *Found;
	}
	if (UnitId == 0 || !Units->SetUnitCombatStats(UnitId, Params.MaxHp, Params.Attack, Params.Defense)
		|| !Units->SetUnitAttackModes(UnitId, Params.RangeCm, Params.MeleeAttack, Params.MeleeRangeCm)
		|| !Units->SetUnitAgility(UnitId, Params.Agility)
		|| !Units->SetUnitGazeProof(UnitId, Params.bGazeProof))
	{
		return false;
	}
	if (Hero)
	{
		Hero->SetAttackPower(Params.Attack);
	}
	return true;
}

bool AEvsGameMode::SaveToSlotIndex(int32 Index, FString& OutMessage)
{
	UEvsSaveSubsystem* Save = GetGameSubsystem<UEvsSaveSubsystem>(this);
	const FString Slot = UEvsSaveSubsystem::SlotName(Index);
	if (!Save || Slot.IsEmpty())
	{
		OutMessage = TEXT("記録できませんでした：枠がありません");
		return false;
	}
	// 飛んでいる間は記録しない（空中の位置を残すと、読み込んだときに空中から始まる。DEC-340）。
	if (bFlying)
	{
		OutMessage = TEXT("記録できませんでした：飛んでいる間は 記録できない");
		return false;
	}
	// 主人公の足元。主人公のアクターがいない（自動試験）なら、主人公の人物の位置。
	FVector Location = FVector::ZeroVector;
	if (const UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>())
	{
		Location = Units->GetLeaderLocation();
	}
	for (TActorIterator<AEvsPlayerCharacter> It(GetWorld()); It; ++It)
	{
		Location = It->GetFeetLocation();
	}
	SyncPoisonToRoster();	// 仲間の毒の重さを、記録の前に名簿へ写す（DEC-209）
	FString Error;
	if (!Save->SaveToSlot(Slot, Location, Error))
	{
		OutMessage = FString::Printf(TEXT("記録できませんでした：%s"), *Error);
		return false;
	}
	OutMessage = Index == EvsSave::AutoSlotIndex ? FString(TEXT("自動で記録しました")) : FString::Printf(TEXT("%d に記録しました"), Index + 1);
	return true;
}

bool AEvsGameMode::AutoSave(const TCHAR* Reason)
{
	FString Message;
	const bool bSaved = SaveToSlotIndex(EvsSave::AutoSlotIndex, Message);
	if (UEvsNoticeSubsystem* Notice = GetGameSubsystem<UEvsNoticeSubsystem>(this))
	{
		Notice->Post(FString::Printf(TEXT("%s（%s）"), *Message, Reason));
	}
	return bSaved;
}

bool AEvsGameMode::LoadFromSlotIndex(int32 Index, FString& OutMessage)
{
	UEvsSaveSubsystem* Save = GetGameSubsystem<UEvsSaveSubsystem>(this);
	const FString Slot = UEvsSaveSubsystem::SlotName(Index);
	if (!Save || Slot.IsEmpty())
	{
		OutMessage = TEXT("読み込めませんでした：枠がありません");
		return false;
	}
	// 飛んでいる間は読み込まない（飛ぶ処理が、読み込んだ位置を上書きしてしまう。DEC-340）。
	if (bFlying)
	{
		OutMessage = TEXT("読み込めませんでした：飛んでいる間は 読み込めない");
		return false;
	}
	FString Error;
	FVector Location;
	if (!Save->LoadFromSlot(Slot, Location, Error))
	{
		OutMessage = FString::Printf(TEXT("読み込めませんでした：%s"), *Error);
		return false;
	}
	for (TActorIterator<AEvsPlayerCharacter> It(GetWorld()); It; ++It)
	{
		It->SetActorLocation(Location + FVector(0.0, 0.0, It->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 20.0), false, nullptr, ETeleportType::TeleportPhysics);
	}
	if (UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>(); Units && !Units->GetLeaderActor())
	{
		Units->SetLeaderLocation(Location);	// 主人公のアクターのいない自動試験
	}
	if (UEvsWorldTimeSubsystem* Time = GetWorld()->GetSubsystem<UEvsWorldTimeSubsystem>())
	{
		Time->OnWorldStateReplaced();	// 天候の固定は保存しないので、読み込みで解く
	}
	RegisterBehaviors();	// 保存した行動プログラムを登録し直す
	RebuildUnitsFromState();
	// 護衛で連れていた人は、置かれた場所へ戻す（連れている間なら、次の確かめで主人公の後ろへ移る）。
	for (AEvsTalker* Talker : Talkers)
	{
		if (Talker)
		{
			Talker->ResetToHome();
		}
	}
	ResetDialogue();	// 会話の窓と読み返しは保存しない（DEC-291）
	OutMessage = Index == EvsSave::AutoSlotIndex ? FString(TEXT("自動の記録から始めます")) : FString::Printf(TEXT("%d の記録から始めます"), Index + 1);
	return true;
}

bool AEvsGameMode::ReviveAtGuild(FName GuildId, FString& OutMessage)
{
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	const FEvsServiceDef* Def = Master ? Master->Get().Scenario.Services.FindByPredicate([GuildId](const FEvsServiceDef& Service) { return Service.Id == GuildId; }) : nullptr;
	if (!Def || Def->Kind != EEvsServiceKind::Guild || !Inventory || !Party)
	{
		OutMessage = TEXT("いまは使えません");
		return false;
	}
	FEvsPartyRoster Roster = Party->GetRoster();
	FEvsInventoryState Items = Inventory->GetState();
	int32 Revived = 0;
	FString Error;
	if (!EvsServices::ReviveAtGuild(Roster, Items, Def->Price, Revived, Error))
	{
		OutMessage = Def->Name + TEXT("：") + Error;
		return false;
	}
	Party->SetRoster(Roster);
	Inventory->SetState(Items);
	SpawnMissingCompanions();
	const int32 Left = EvsParty::CountByState(Roster, EEvsMemberState::Down);
	OutMessage = FString::Printf(TEXT("%s：%d 人を生き返らせた（%d 払った）%s"), *Def->Name, Revived, Revived * Def->Price,
		Left > 0 ? *FString::Printf(TEXT("。お金が足りず %d 人は戦闘不能のまま"), Left) : TEXT(""));
	return true;
}

bool AEvsGameMode::ConfirmGuildMenu(FString& OutMessage)
{
	UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
	if (!Flow || Flow->GetState().Screen != EEvsScreen::GuildMenu)
	{
		return false;
	}
	if (Flow->GetState().GuildPane != EEvsGuildPane::Root)
	{
		return ConfirmTownChoice(OutMessage);	// フライの行き先・消す町の選び
	}
	if (Flow->GetState().bGuildVault)
	{
		// 魂の保管所：きろくする・ふえにきろくする・フライをとうろくする。
		const FName VaultId = Flow->GetState().GuildId;
		switch (Flow->GetState().GuildCursor)
		{
		case EvsScreenFlow::VaultFluteRow:
			return RecordFluteAtVault(VaultId, OutMessage);
		case EvsScreenFlow::VaultFlyRow:
			return RegisterFlyAtVault(VaultId, OutMessage);
		default:
			break;
		}
		Flow->CloseGuildMenu();
		if (!Flow->OpenSaveSlots(false))
		{
			OutMessage = TEXT("いまは記録できません");
			return false;
		}
		OutMessage = TEXT("どこに きろくしますか？");
		return true;
	}
	if (Flow->GetState().GuildCursor == EvsScreenFlow::GuildFluteRow)
	{
		return RecordFluteAtVault(Flow->GetState().GuildId, OutMessage);
	}
	if (Flow->GetState().GuildCursor == EvsScreenFlow::GuildFlyRow)
	{
		return RegisterFlyAtVault(Flow->GetState().GuildId, OutMessage);
	}
	if (Flow->GetState().GuildCursor == EvsScreenFlow::GuildSaveRow)
	{
		// きろくする：ギルドの選択を閉じて、記録の枠の画面へ（閉じると遊びへ戻る）。
		Flow->CloseGuildMenu();
		if (!Flow->OpenSaveSlots(false))
		{
			OutMessage = TEXT("いまは記録できません");
			return false;
		}
		OutMessage = TEXT("どこに きろくしますか？");
		return true;
	}
	// いきかえらせる：生き返らせても、続けて記録できるよう、ギルドの選択は開いたままにする。
	return ReviveAtGuild(Flow->GetState().GuildId, OutMessage);
}

bool AEvsGameMode::ConfirmSaveSlot(FString& OutMessage)
{
	UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
	if (!Flow || Flow->GetState().Screen != EEvsScreen::SaveSlots)
	{
		return false;
	}
	const int32 Index = Flow->GetState().SlotCursor;
	if (Flow->GetState().bSlotsLoad)
	{
		return Flow->ContinueFromSlot(Index, OutMessage);
	}
	const bool bSaved = SaveToSlotIndex(Index, OutMessage);
	if (bSaved)
	{
		Flow->CloseSaveSlots();
	}
	return bSaved;
}

void AEvsGameMode::SetupTitleScreen()
{
	UWorld* World = GetWorld();
#if UE_BUILD_SHIPPING
	// 出荷用の構成では、検証用の起動引数を読まない（引数の文字列もバイナリに残さない。DEC-268）。
	const bool bVerification = false;
	const bool bShotScreens = false;
#else
	const bool bVerification = FParse::Param(FCommandLine::Get(), TEXT("EvsAutoShot")) || FParse::Param(FCommandLine::Get(), TEXT("EvsBench"));
	const bool bShotScreens = FParse::Param(FCommandLine::Get(), TEXT("EvsShotScreens"));
#endif
	if (!World || !World->GetGameViewport() || (bVerification && !bShotScreens))
	{
		return;	// 画面のない実行（自動試験）と、検証用の起動では題名を出さない
	}
	UEvsScreenFlowSubsystem* Flow = World->GetSubsystem<UEvsScreenFlowSubsystem>();
	if (!Flow)
	{
		return;
	}
	Flow->EnterTitle();
#if !UE_BUILD_SHIPPING
	if (!bShotScreens)
	{
		return;
	}
	// 【検証用】-EvsShotScreens：題名 → はじめから → メニューの項目を順に開き、画面を Work/Screens/ へ保存して終了する。
	// 題名とメニューの間はゲームが止まり、ワールドのタイマーも止まるので、止まらない時計（FTSTicker）で進める。
	// 各段階で「止まっているか」をログへ書く（自動試験では操作役がいないため、一時停止はここで確かめる）。
	const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Work") / TEXT("Screens"));
	TWeakObjectPtr<UEvsScreenFlowSubsystem> WeakFlow = Flow;
	TWeakObjectPtr<UEvsBattleSubsystem> WeakBattle = World->GetSubsystem<UEvsBattleSubsystem>();
	TWeakObjectPtr<AEvsGameMode> WeakMode = this;
	auto Report = [WeakFlow, WeakBattle](const TCHAR* Label)
	{
		const bool bPaused = WeakBattle.IsValid() && WeakBattle->IsPaused();
		const int32 Screen = WeakFlow.IsValid() ? static_cast<int32>(WeakFlow->GetState().Screen) : -1;
		UE_LOG(LogEvsGame, Display, TEXT("画面の確認：%s → 画面 %d（0 題名・1 遊ぶ・2 メニュー）、止まっている %s"), Label, Screen, bPaused ? TEXT("はい") : TEXT("いいえ"));
	};
	auto Shot = [Dir, Report](const TCHAR* Name, const TCHAR* Label)
	{
		return [Dir, Name, Label, Report]() { Report(Label); FScreenshotRequest::RequestScreenshot(Dir / FString(Name), true, false); };
	};
	struct FStep
	{
		double Time;
		TFunction<void()> Action;
	};
	TArray<FStep> Steps = {
		{ 3.0, Shot(TEXT("screens_1_title.png"), TEXT("題名")) },
		{ 4.0, [WeakFlow]() { if (WeakFlow.IsValid()) { WeakFlow->StartNewGame(); } } },
		{ 5.0, Shot(TEXT("screens_2_playing.png"), TEXT("はじめから")) },
		// 会話の窓（DEC-291）：依頼人の 2m 手前へ移り、依頼を受けてから話し直して、ふだんの台詞を窓に出す。
		{ 5.2, [WeakMode]()
			{
				AEvsGameMode* Mode = WeakMode.Get();
				AEvsTalker* Villager = Mode ? Mode->FindTalker(TEXT("talker_a")) : nullptr;
				APawn* HeroPawn = Mode && Mode->GetWorld()->GetFirstPlayerController() ? Mode->GetWorld()->GetFirstPlayerController()->GetPawn() : nullptr;
				if (!Villager || !HeroPawn)
				{
					return;
				}
				HeroPawn->SetActorLocation(Villager->GetActorLocation() - FVector(200.0, 0.0, 0.0) + FVector(0.0, 0.0, 50.0));
				FString Speaker, Line, Message;
				if (Mode->Talk(TEXT("talker_a"), Speaker, Line))
				{
					Mode->AcceptQuestOffer(Message);
				}
				Mode->CloseDialogue();
				Mode->Talk(TEXT("talker_a"), Speaker, Line);
			} },
		{ 6.4, Shot(TEXT("screens_2b_talk.png"), TEXT("会話の窓")) },
		{ 6.5, [WeakMode]() { if (AEvsGameMode* Mode = WeakMode.Get()) { Mode->AdvanceDialogue(FPlatformTime::Seconds() + 1.0); } } },
		{ 6.8, [WeakFlow]() { if (WeakFlow.IsValid()) { WeakFlow->OpenMenu(EEvsMenuTab::Party); } } },
		{ 7.0, Shot(TEXT("screens_3_menu_party.png"), TEXT("メニュー：仲間")) },
		{ 8.0, [WeakFlow]() { if (WeakFlow.IsValid()) { WeakFlow->CycleTab(1); } } },
		{ 9.0, Shot(TEXT("screens_4_menu_items.png"), TEXT("メニュー：持ち物")) },
		{ 10.0, [WeakFlow]() { if (WeakFlow.IsValid()) { WeakFlow->CycleTab(-1); WeakFlow->CycleTab(-1); } } },
		{ 11.0, Shot(TEXT("screens_5_menu_settings.png"), TEXT("メニュー：設定")) },
		{ 11.3, [WeakFlow]() { if (WeakFlow.IsValid()) { WeakFlow->CycleTab(-1); WeakFlow->CycleTab(-1); WeakFlow->CycleTab(-1); } } },	// 設定 → 地図 → 行動 → 会話
		{ 11.6, Shot(TEXT("screens_6_menu_talklog.png"), TEXT("メニュー：会話")) },
		{ 12.0, [WeakFlow, Report]() { if (WeakFlow.IsValid()) { WeakFlow->CloseMenu(); } Report(TEXT("メニューを閉じた")); } },
		// 利用者が P キーで止めてからメニューを開いて閉じると、止めたままになるか。
		{ 13.0, [WeakFlow, WeakBattle, Report]()
			{
				if (WeakFlow.IsValid() && WeakBattle.IsValid())
				{
					WeakBattle->SetPaused(true);
					WeakFlow->OpenMenu(EEvsMenuTab::Party);
					WeakFlow->CloseMenu();
				}
				Report(TEXT("利用者が止めてからメニューを開いて閉じた"));
				if (WeakBattle.IsValid())
				{
					WeakBattle->SetPaused(false);
				}
				Report(TEXT("利用者が再開した"));
			} },
		{ 15.0, []() { FPlatformMisc::RequestExit(false); } },
	};
	const double Start = FPlatformTime::Seconds();
	TSharedRef<int32> Next = MakeShared<int32>(0);
	FTSTicker::GetCoreTicker().AddTicker(TEXT("EvsShotScreens"), 0.f, [Steps, Start, Next](float) -> bool
	{
		const double Elapsed = FPlatformTime::Seconds() - Start;
		while (*Next < Steps.Num() && Elapsed >= Steps[*Next].Time)
		{
			Steps[(*Next)++].Action();
		}
		return *Next < Steps.Num();
	});
#else
	(void)bShotScreens;
#endif	// !UE_BUILD_SHIPPING
}

void AEvsGameMode::StartPlay()
{
	// 行動プログラムは、人物を出す前に登録しておく。
	RegisterBehaviors();
	// ここで各アクターの BeginPlay が呼ばれ、主人公が人物として登録される。
	Super::StartPlay();
	if (!bSceneBuilt)
	{
		return;
	}
	LogLandingSpots();	// 人と施設を出した後に、町ごとの降りる所を確かめる（DEC-341）
	UWorld* World = GetWorld();
	UEvsUnitSubsystem* Units = World->GetSubsystem<UEvsUnitSubsystem>();
	if (Units)
	{
		if (!Units->GetLeaderActor())
		{
			// 主人公のいないワールド（自動試験）では、出発点を主人公の位置として扱う。
			Units->SetLeaderLocation(StartLocation);
		}
		Units->OnUnitDied.AddUObject(this, &AEvsGameMode::HandleUnitDied);
		Units->OnCombatEvent.AddUObject(this, &AEvsGameMode::HandleCombatEvent);
	}
	if (UEvsBattleSubsystem* Battle = World->GetSubsystem<UEvsBattleSubsystem>())
	{
		Battle->SetRespawnLocation(StartLocation);
		Battle->OnBattleStateChanged.AddUObject(this, &AEvsGameMode::HandleBattleStateChanged);
	}
	SpawnMissingCompanions();
	SpawnEnemies();
	SpawnChests();
	SpawnDungeons();
	SpawnSpecialTerrain();
	SpawnServices();
	SpawnTalkers();
	GetWorldTimerManager().SetTimer(QuestGoalTimer, this, &AEvsGameMode::UpdateQuestGoals, 0.25f, true);
	SetupTitleScreen();
	AudioSceneTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float)
	{
		UpdateAudioScene();
		return true;
	}), 0.1f);
	UpdateAudioScene();
	SetupAutoShot();
	if (EvsPlayTest::IsRequested())
	{
		EvsPlayTest::Start(this);
	}
}

void AEvsGameMode::UpdateAudioScene() const
{
	UWorld* World = GetWorld();
	UEvsAudioSubsystem* Audio = GetGameSubsystem<UEvsAudioSubsystem>(this);
	if (!World || !Audio)
	{
		return;
	}
	const UEvsScreenFlowSubsystem* Flow = World->GetSubsystem<UEvsScreenFlowSubsystem>();
	const bool bOnTitle = Flow && Flow->GetState().Screen == EEvsScreen::Title;
	Audio->SetScreen(bOnTitle, bOnTitle && Flow->IsGameOver());
	Audio->SetPlace(!GetCurrentTownId().IsNone());
}

// 【検証用】起動の引数で、決まった時刻に画面を保存して終了する。遊びの機能ではない。
//   -EvsAutoShot : 8 秒後と 20 秒後に画面を Work/Screens/ へ保存し、24 秒後に終了する。
//                  10 秒後に、主人公を最初の敵の群れの手前へ移して号令を「攻撃」にする。
//   -EvsBench    : -EvsAutoShot に加えて、3 秒後に味方 100・敵 200 を主人公の前へ出して戦わせ、
//                  12〜20 秒の平均の速さを Work/CombatProto/bench_latest.json へ書く（主人公は移さない）。
// 画面を出さない実行（-RenderOffscreen）で、表示と速さの目安を確かめるために使う。
void AEvsGameMode::SetupAutoShot()
{
#if UE_BUILD_SHIPPING
	return;	// 出荷用の構成では、検証用の起動引数を受け付けない（DEC-268）
#else
	const bool bBench = FParse::Param(FCommandLine::Get(), TEXT("EvsBench"));
	if (!bBench && !FParse::Param(FCommandLine::Get(), TEXT("EvsAutoShot")))
	{
		return;
	}
	const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Work") / TEXT("Screens"));
	const FString Prefix = bBench ? TEXT("bench") : TEXT("autoshot");
	FTimerManager& Timers = GetWorldTimerManager();
	// タイマーごとに別の管理用の変数を使う（同じ変数を使い回すと、前のタイマーが取り消される）。
	FTimerHandle FirstShotHandle;
	FTimerHandle MoveHandle;
	FTimerHandle MeasureStartHandle;
	FTimerHandle SecondShotHandle;

	Timers.SetTimer(FirstShotHandle, FTimerDelegate::CreateWeakLambda(this, [Dir, Prefix]()
	{
		FScreenshotRequest::RequestScreenshot(Dir / (Prefix + TEXT("_1.png")), true, false);
	}), 8.f, false);

	if (bBench)
	{
		Timers.SetTimer(MoveHandle, FTimerDelegate::CreateWeakLambda(this, [this]() { SpawnBenchArmies(100, 200); }), 3.f, false);
	}
	else
	{
		Timers.SetTimer(MoveHandle, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			// 主人公を最初の敵の群れの手前へ移し、号令を「攻撃」にする。
			const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
			UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
			const UEvsGroundSubsystem* Ground = GetWorld()->GetSubsystem<UEvsGroundSubsystem>();
			if (!Master || !Units || Master->Get().Scenario.EnemyGroups.Num() == 0)
			{
				return;
			}
			const FEvsEnemyGroupDef& Group = Master->Get().Scenario.EnemyGroups[0];
			for (TActorIterator<AEvsPlayerCharacter> It(GetWorld()); It; ++It)
			{
				FVector Location((ScenarioOrigin.X + Group.Center.X - 22.0) * 100.0, (ScenarioOrigin.Y + Group.Center.Y) * 100.0, 0.0);
				Location.Z = (Ground ? Ground->GetGroundZ(Location.X, Location.Y) : 0.0) + It->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 20.0;
				It->SetActorLocation(Location, false, nullptr, ETeleportType::TeleportPhysics);
				if (AController* PlayerController = It->GetController())
				{
					PlayerController->SetControlRotation(FRotator(-30.0, 0.0, 0.0));
				}
			}
			Units->SetPartyOrder(EEvsPartyOrder::Attack);
		}), 10.f, false);
	}

	// 12 秒から 20 秒までの平均の速さを測る。
	struct FMeasure
	{
		double StartSeconds = 0.0;
		uint64 StartFrame = 0;
	};
	const TSharedRef<FMeasure> Measure = MakeShared<FMeasure>();
	Timers.SetTimer(MeasureStartHandle, FTimerDelegate::CreateWeakLambda(this, [Measure]()
	{
		Measure->StartSeconds = FPlatformTime::Seconds();
		Measure->StartFrame = GFrameCounter;
	}), 12.f, false);

	Timers.SetTimer(SecondShotHandle, FTimerDelegate::CreateWeakLambda(this, [this, Dir, Prefix, Measure, bBench]()
	{
		const double Elapsed = FPlatformTime::Seconds() - Measure->StartSeconds;
		const uint64 Frames = GFrameCounter - Measure->StartFrame;
		const double Fps = Elapsed > 0.0 ? Frames / Elapsed : 0.0;
		const UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
		const int32 Allies = Units ? Units->GetAliveCount(EEvsTeam::Ally) : 0;
		const int32 Enemies = Units ? Units->GetAliveCount(EEvsTeam::Enemy) : 0;
		const double ProcessorMs = Units ? Units->Stats.GetAverageMs() : 0.0;
		UE_LOG(LogEvsGame, Display, TEXT("検証用：12〜20 秒の平均 %.1f fps（%llu フレーム / %.2f 秒）。味方 %d・敵 %d。人物の処理 平均 %.3f ms。画面を出さない実行での参考値"),
			Fps, Frames, Elapsed, Allies, Enemies, ProcessorMs);
		const FString Report = FString::Printf(
			TEXT("{\n  \"mode\": \"%s\",\n  \"averageFps\": %.2f,\n  \"frames\": %llu,\n  \"seconds\": %.3f,\n  \"alliesAlive\": %d,\n  \"enemiesAlive\": %d,\n  \"processorAvgMs\": %.4f,\n")
			TEXT("  \"note\": \"画面を出さない実行（-RenderOffscreen）での参考値。正式な確認は、利用者が窓で実行して行う\"\n}\n"),
			bBench ? TEXT("bench100v200") : TEXT("autoshot"), Fps, Frames, Elapsed, Allies, Enemies, ProcessorMs);
		FFileHelper::SaveStringToFile(Report, *(FPaths::ProjectDir() / TEXT("Work") / TEXT("CombatProto") / (bBench ? TEXT("bench_latest.json") : TEXT("autoshot_latest.json"))),
			FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		FScreenshotRequest::RequestScreenshot(Dir / (Prefix + TEXT("_2.png")), true, false);
	}), 20.f, false);

	// 終了だけは、ゲームの時間ではなく実時間で数える。途中で主人公が倒れてゲームオーバーになると
	// ゲームが一時停止し、ゲームの時間のタイマーが止まって、いつまでも終わらなくなるため（DEC-180）。
	const double ExitAt = FPlatformTime::Seconds() + 24.0;
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([ExitAt](float)
	{
		if (FPlatformTime::Seconds() < ExitAt)
		{
			return true;
		}
		FPlatformMisc::RequestExit(false);
		return false;
	}));
#endif	// UE_BUILD_SHIPPING
}

// 【検証用】味方と敵を、主人公の前へ向かい合わせに出す（速さの目安を測るため）。名簿には載らない。
void AEvsGameMode::SpawnBenchArmies(int32 AllyCount, int32 EnemyCount)
{
	UWorld* World = GetWorld();
	UEvsUnitSubsystem* Units = World->GetSubsystem<UEvsUnitSubsystem>();
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const UEvsGroundSubsystem* Ground = World->GetSubsystem<UEvsGroundSubsystem>();
	if (!Units || !Master)
	{
		return;
	}
	int32 AllyTypeIndex = INDEX_NONE;
	int32 EnemyTypeIndex = INDEX_NONE;
	const FEvsUnitTypeDef* AllyType = Master->Get().FindUnitType(TEXT("ally_fighter"), &AllyTypeIndex);
	const FEvsUnitTypeDef* EnemyType = Master->Get().FindUnitType(TEXT("enemy_grunt"), &EnemyTypeIndex);
	if (!AllyType || !EnemyType)
	{
		return;
	}
	const FVector Origin = Units->GetLeaderLocation();
	auto SpawnBlock = [&](const FEvsUnitTypeDef& Type, int32 TypeIndex, EEvsTeam Team, int32 Count, double OffsetXCm)
	{
		const int32 BehaviorIndex = FindBehaviorIndex(Type.Behavior);
		const int32 PerRow = 25;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			FEvsUnitSpawnParams Params = EvsGameplay::MakeSpawnParams(Type, TypeIndex, 1, BehaviorIndex);
			Params.Team = Team;
			// 計測の間に人数が減らないよう、体力を 20 倍にする（300 人が戦い続ける状態で測るため）。
			Params.MaxHp *= 20.f;
			const double Depth = (Index / PerRow) * 150.0 * (OffsetXCm >= 0.0 ? 1.0 : -1.0);
			Params.Location = FVector(Origin.X + OffsetXCm + Depth, Origin.Y + ((Index % PerRow) - PerRow * 0.5) * 150.0, 0.0);
			Params.Location.Z = (Ground && Ground->HasTerrain()) ? Ground->GetGroundZ(Params.Location.X, Params.Location.Y) : 0.0;
			Units->SpawnUnit(Params);
		}
	};
	SpawnBlock(*AllyType, AllyTypeIndex, EEvsTeam::Ally, AllyCount, 800.0);
	SpawnBlock(*EnemyType, EnemyTypeIndex, EEvsTeam::Enemy, EnemyCount, 2600.0);
	Units->SetPartyOrder(EEvsPartyOrder::Attack);
	Units->Stats.Reset();
}

int32 AEvsGameMode::SpawnMissingCompanions()
{
	UWorld* World = GetWorld();
	UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	const UEvsGroundSubsystem* Ground = World ? World->GetSubsystem<UEvsGroundSubsystem>() : nullptr;
	if (!Units || !Master || !Party)
	{
		return 0;
	}
	const FVector Around = Units->GetLeaderLocation();
	int32 Spawned = 0;
	int32 Slot = 0;
	for (const FEvsPartyMember& Member : Party->GetRoster().Members)
	{
		if (Member.Protagonist || Member.State != EEvsMemberState::Active)
		{
			continue;
		}
		++Slot;
		if (CompanionUnitByPerson.Contains(Member.PersonId))
		{
			continue;
		}
		int32 TypeIndex = INDEX_NONE;
		const FEvsUnitTypeDef* Type = Master->Get().FindUnitType(Member.UnitType, &TypeIndex);
		if (!Type)
		{
			UE_LOG(LogEvsGame, Error, TEXT("%s の単位の種類「%s」がありません。ワールドへ出せません"), *Member.Name, *Member.UnitType.ToString());
			continue;
		}
		FEvsUnitSpawnParams Params = EvsGameplay::MakeMemberSpawnParams(*Type, TypeIndex, Member, FindBehaviorIndex(EvsParty::BehaviorNameFor(Member, *Type)), Master->Get().Items, Master->Get().Spells, Master->Get().Growth);
		Params.PersonId = Member.PersonId;
		Params.Team = EEvsTeam::Ally;
		const FVector2D Offset = ScatterOffset(Slot, 400.f);
		Params.Location = FVector(Around.X + Offset.X, Around.Y + Offset.Y, Around.Z);
		if (Ground && Ground->HasTerrain())
		{
			Params.Location.Z = Ground->GetGroundZ(Params.Location.X, Params.Location.Y);
		}
		const int32 NewUnitId = Units->SpawnUnit(Params);
		if (NewUnitId != 0)
		{
			CompanionUnitByPerson.Add(Member.PersonId, NewUnitId);
			++Spawned;
		}
	}
	SyncPartyOrders();	// 組・1 人への号令を、出した人物にも効かせる（DEC-171）
	return Spawned;
}

void AEvsGameMode::SpawnEnemies()
{
	UWorld* World = GetWorld();
	UEvsUnitSubsystem* Units = World->GetSubsystem<UEvsUnitSubsystem>();
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const UEvsGroundSubsystem* Ground = World->GetSubsystem<UEvsGroundSubsystem>();
	if (!Units || !Master)
	{
		return;
	}
	// 世界のレベルの世界情報（世界の文書）の群れと、仮の場面の群れを、両方出す（利用者の決定 2026-12-08。DEC-287）。
	TArray<EvsEnemySource::FPlacedGroup> Groups;
	EnemySource = EvsEnemySource::Resolve(LevelEnemyGroups, Master->Get().Scenario.EnemyGroups, ScenarioOrigin, Groups);
	EnemyGroupCount = Groups.Num();
	UE_LOG(LogEvsGame, Display, TEXT("敵の群れの出どころ：%s（群れ %d）"), EvsEnemySource::SourceName(EnemySource), EnemyGroupCount);
	for (const EvsEnemySource::FPlacedGroup& Group : Groups)
	{
		int32 TypeIndex = INDEX_NONE;
		const FEvsUnitTypeDef* Type = Master->Get().FindUnitType(Group.UnitType, &TypeIndex);
		if (!Type)
		{
			if (Group.bFromWorld)
			{
				UE_LOG(LogEvsGame, Warning, TEXT("世界の文書の敵の群れの種類「%s」が unit_types.json にありません。この群れは出しません"), *Group.UnitType.ToString());
			}
			continue;
		}
		const int32 BehaviorIndex = FindBehaviorIndex(Type->Behavior);
		// 群れで出す敵（イルガルーン：8〜12 体）は、場面に書いた数が群れの範囲に入らなければ、群れの数にする（仕様書 05.07.04）。
		const int32 PackSeed = FMath::RoundToInt(Group.PackSeedBase.X * 7.f + Group.PackSeedBase.Y * 13.f);
		const int32 GroupCount = EvsTrait::PackCount(Type->PackMin, Type->PackMax, Group.Count, PackSeed);
		for (int32 Index = 0; Index < GroupCount; ++Index)
		{
			FEvsUnitSpawnParams Params = EvsGameplay::MakeSpawnParams(*Type, TypeIndex, 1, BehaviorIndex);
			Params.Team = EEvsTeam::Enemy;
			EvsGameplay::AddSpells(Params, *Type, Master->Get().Spells);	// ロック・フレイアは魔法を唱える（DEC-182 の変更。説明書の伝承 4 の N）
			const FVector2D Offset = ScatterOffset(Index, Group.SpreadM * 100.f);
			Params.Location = FVector(Group.CenterM.X * 100.0 + Offset.X, Group.CenterM.Y * 100.0 + Offset.Y, 0.0);
			if (Ground && Ground->HasTerrain())
			{
				Params.Location.Z = Ground->GetGroundZ(Params.Location.X, Params.Location.Y);
			}
			const int32 SpawnedId = Units->SpawnUnit(Params);
			if (Type->DamageTakenScale != 1.f)
			{
				Units->SetUnitDamageTakenScale(SpawnedId, Type->DamageTakenScale);	// 無敵の敵（DEC-230）
			}
		}
	}
}

void AEvsGameMode::SpawnChests()
{
	UWorld* World = GetWorld();
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const UEvsGroundSubsystem* Ground = World->GetSubsystem<UEvsGroundSubsystem>();
	if (!Master)
	{
		return;
	}
	// 世界の宝箱と仮の場面の宝箱を両方出す（DEC-289）。出せない世界の宝箱は、理由を警告に出して飛ばす。
	TSet<FName> ItemIds;
	for (const FEvsItemDef& Item : Master->Get().Items)
	{
		ItemIds.Add(Item.Id);
	}
	TArray<FEvsChestDef> Defs;
	TArray<FString> Skipped;
	EvsChestSource::Resolve(LevelChests, Master->Get().Scenario.Chests, ScenarioOrigin, ItemIds, Defs, Skipped);
	for (const FString& Reason : Skipped)
	{
		UE_LOG(LogEvsGame, Warning, TEXT("%s"), *Reason);
	}
	if (LevelChests.Num() > 0)
	{
		UE_LOG(LogEvsGame, Display, TEXT("宝箱：世界の宝箱 %d と仮の場面の宝箱 %d から、%d を出します"), LevelChests.Num(), Master->Get().Scenario.Chests.Num(), Defs.Num());
	}
	for (const FEvsChestDef& Def : Defs)
	{
		FVector Location((ScenarioOrigin.X + Def.Location.X) * 100.0, (ScenarioOrigin.Y + Def.Location.Y) * 100.0, 0.0);
		if (Ground && Ground->HasTerrain())
		{
			Location.Z = Ground->GetGroundZ(Location.X, Location.Y);
		}
		Location.Z += 30.0;
		if (AEvsChest* Chest = World->SpawnActor<AEvsChest>(Location, FRotator::ZeroRotator))
		{
			Chest->Setup(Def);
			Chests.Add(Chest);
		}
	}
}

void AEvsGameMode::SpawnDungeons()
{
	UWorld* World = GetWorld();
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const UEvsGroundSubsystem* Ground = World->GetSubsystem<UEvsGroundSubsystem>();
	if (!Master)
	{
		return;
	}
	const FEvsMasterData& Data = Master->Get();
	const auto GroundZ = [Ground](double XCm, double YCm) { return Ground && Ground->HasTerrain() ? Ground->GetGroundZ(XCm, YCm) : 0.0; };
	TArray<FEvsDungeonLayout> Placed;
	for (int32 Index = 0; Index < Data.Scenario.Dungeons.Num() && Index < Data.Dungeons.Num(); ++Index)
	{
		const FEvsScenarioDungeonDef& Def = Data.Scenario.Dungeons[Index];
		FEvsDungeonLayout Layout = Data.Dungeons[Index];
		if (!EvsDungeon::PlaceEntranceAt(Layout, ScenarioOrigin + Def.Entrance))
		{
			continue;	// 読み込みの確かめで入口の無い並びは断っている
		}
		if (AEvsDungeonActor* Actor = World->SpawnActor<AEvsDungeonActor>(FVector::ZeroVector, FRotator::ZeroRotator))
		{
			Actor->Build(Layout, GroundZ);
			DungeonActors.Add(Actor);
		}
		Placed.Add(Layout);
		// 輪・ステップの範囲は並び全体の長方形（円だと角の外まで中になる）。
		EvsTravel::FDungeonSite Site;
		Site.Id = Def.Id;
		Site.Center = EvsDungeon::BoundsCenterM(Layout);
		Site.HalfSizeM = EvsDungeon::BoundsHalfSizeM(Layout);
		TravelDungeons.Add(Site);
		UE_LOG(LogEvsGame, Display, TEXT("ダンジョン %s を組み立てました：%d×%d マス・種 %d・入口 (%.0f, %.0f) m"),
			*Def.Id.ToString(), Layout.Width, Layout.Height, Layout.Seed, ScenarioOrigin.X + Def.Entrance.X, ScenarioOrigin.Y + Def.Entrance.Y);
	}
	// 世界のダンジョン（DEC-290）。並びは置いた位置のまま持っている。
	LavaBoxesM.Reset();
	HeatBoxesM.Reset();
	HeatFloorPointsM.Reset();
	for (const FEvsWorldDungeon& Dungeon : LevelDungeons)
	{
		if (!EvsDungeon::Check(Dungeon.Layout).bOk)
		{
			UE_LOG(LogEvsGame, Warning, TEXT("世界のダンジョン %s（%s）の並びが成り立たないので、組み立てません"), *Dungeon.Id, *Dungeon.Name);
			continue;
		}
		// 閉じた扉と鍵穴のマスは、壁として組み立てる（DEC-310）。仕掛けが無ければ、並びのまま。
		TMap<FString, FIntPoint>& Rocks = RockAt.FindOrAdd(Dungeon.Id);
		Rocks = EvsDungeonGimmick::InitialRocks(Dungeon.Gimmicks);
		// 説明書の地形（DEC-327）：地底湖のマスは歩くときは壁、溶岩のマスは床のまま（被害は UpdateSpecialTerrain）。
		const TArray<FIntPoint> LakeCells = Data.DungeonLake.FindRef(Dungeon.Key);
		const TArray<FIntPoint> LavaCells = Data.DungeonLava.FindRef(Dungeon.Key);
		const FEvsDungeonLayout PlayLayout = EvsDungeonPlacement::WithLakeWalls(
			EvsDungeonGimmick::RuntimeLayout(Dungeon.Layout, Dungeon.Gimmicks, OpenGimmicks.FindRef(Dungeon.Id), &Rocks), LakeCells);
		for (const FIntPoint& Cell : LavaCells)
		{
			const FVector2D Center = EvsDungeon::CellCenterM(Dungeon.Layout, Cell);
			const FVector2D Half(Dungeon.Layout.CellM * 0.5, Dungeon.Layout.CellM * 0.5);
			LavaBoxesM.Add(FBox2D(Center - Half, Center + Half));
			HeatBoxesM.Add(EvsSpecialTerrain::HeatBoxFor(LavaBoxesM.Last(), Dungeon.Layout.CellM));
		}
		// 試験用：熱だけを受ける歩けるマス（溶岩の隣で、溶岩でない床）の中心。
		for (const FIntPoint& Cell : LavaCells)
		{
			for (const FIntPoint& Step : { FIntPoint(1, 0), FIntPoint(-1, 0), FIntPoint(0, 1), FIntPoint(0, -1) })
			{
				const FIntPoint Next = Cell + Step;
				if (!LavaCells.Contains(Next) && EvsDungeon::IsWalkable(EvsDungeon::CellAt(PlayLayout, Next.X, Next.Y)))
				{
					HeatFloorPointsM.Add(EvsDungeon::CellCenterM(Dungeon.Layout, Next));
				}
			}
		}
		if (AEvsDungeonActor* Actor = World->SpawnActor<AEvsDungeonActor>(FVector::ZeroVector, FRotator::ZeroRotator))
		{
			TArray<FIntPoint> RockCells;
			Rocks.GenerateValueArray(RockCells);
			Actor->SetRockCells(RockCells);
			Actor->SetSpecialCells(LavaCells, LakeCells);
			Actor->Build(PlayLayout, GroundZ);
			GimmickActorIndex.Add(Dungeon.Id, DungeonActors.Num());
			DungeonActors.Add(Actor);
		}
		GimmickPlacedIndex.Add(Dungeon.Id, Placed.Num());
		Placed.Add(PlayLayout);
		EvsTravel::FDungeonSite Site;
		Site.Id = FName(*Dungeon.Id);
		Site.Center = EvsDungeon::BoundsCenterM(Dungeon.Layout);
		Site.HalfSizeM = EvsDungeon::BoundsHalfSizeM(Dungeon.Layout);
		if (Dungeon.bHasExitTo)
		{
			const TArray<FIntPoint> ExitCells = EvsDungeon::FindCells(Dungeon.Layout, EvsDungeon::Exit);
			if (ExitCells.Num() > 0)
			{
				Site.bHasExitTo = true;
				Site.ExitCellM = EvsDungeon::CellCenterM(Dungeon.Layout, ExitCells[0]);
				Site.ExitCellHalfM = Dungeon.Layout.CellM * 0.5;
				Site.ExitToM = FVector2D(Dungeon.ExitToX, Dungeon.ExitToY);
			}
		}
		TravelDungeons.Add(Site);
	}
	// ダンジョンの中のいずみ（原作の命の泉。DEC-298）：置き方の表で "spring" の付いたダンジョンに、宝箱と群れのいない部屋を 1 つ選んで置く。
	// 並びは置き直さない（置き直すと宝箱の ID が変わり、保存と合わなくなる）。
	if (LevelDungeons.Num() > 0)
	{
		FEvsDungeonPlacementRules SpringRules;
		FString RulesError;
		UEvsMasterDataSubsystem* ServiceMaster = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
		if (ServiceMaster && EvsDungeonPlacement::ReadRules(EvsDungeonPlacement::DefaultRulesPath(), SpringRules, RulesError))
		{
			TArray<FEvsServiceDef> WithSprings = ServiceMaster->Get().Scenario.Services;
			const int32 Before = WithSprings.Num();
			for (const FEvsWorldDungeon& Dungeon : LevelDungeons)
			{
				const FEvsDungeonPlanEntry* Entry = SpringRules.Find(Dungeon.Key);
				FVector2D SpringM;
				if (!Entry || !Entry->bSpring)
				{
					continue;
				}
				if (!EvsDungeonPlacement::SpringSpot(Dungeon, SpringM))
				{
					UE_LOG(LogEvsGame, Warning, TEXT("ダンジョン %s（%s）に、いずみを置く空いた部屋がありません"), *Dungeon.Id, *Dungeon.Name);
					continue;
				}
				const FName SpringId(*FString::Printf(TEXT("dungeon_%s_spring"), *Dungeon.Key));
				if (WithSprings.ContainsByPredicate([SpringId](const FEvsServiceDef& S) { return S.Id == SpringId; }))
				{
					continue;
				}
				FEvsServiceDef Spring;
				Spring.Id = SpringId;
				Spring.Name = Dungeon.Name + TEXT("のいずみ");
				Spring.Kind = EEvsServiceKind::Spring;
				Spring.Location = SpringM - ScenarioOrigin;
				WithSprings.Add(Spring);
			}
			if (WithSprings.Num() != Before)
			{
				ServiceMaster->SetActiveServices(WithSprings);
				UE_LOG(LogEvsGame, Display, TEXT("ダンジョンの中のいずみを %d 置きました"), WithSprings.Num() - Before);
			}
		}
		else if (ServiceMaster)
		{
			UE_LOG(LogEvsGame, Warning, TEXT("ダンジョンの置き方の表を読めないので、ダンジョンの中のいずみを置きません：%s"), *RulesError);
		}
	}
	if (LevelDungeons.Num() > 0)
	{
		UE_LOG(LogEvsGame, Display, TEXT("ダンジョン：世界のダンジョン %d と仮の場面のダンジョン %d を組み立てました"), LevelDungeons.Num(), Data.Scenario.Dungeons.Num());
	}
	// 仲間と敵は、洞窟の中では歩けるマスをたどり、壁を通り抜けない（利用者の決定「洞窟だけ道をたどる」）。
	if (UEvsUnitSubsystem* DungeonUnits = World->GetSubsystem<UEvsUnitSubsystem>())
	{
		DungeonUnits->SetDungeons(Placed);
	}
	PlacedLayouts = Placed;
}

const TSet<FString>& AEvsGameMode::GetOpenGimmicks(const FString& DungeonId) const
{
	static const TSet<FString> None;
	const TSet<FString>* Found = OpenGimmicks.Find(DungeonId);
	return Found ? *Found : None;
}

TMap<FString, FIntPoint> AEvsGameMode::GetRockPositions(const FString& DungeonId) const
{
	const TMap<FString, FIntPoint>* Found = RockAt.Find(DungeonId);
	return Found ? *Found : TMap<FString, FIntPoint>();
}

void AEvsGameMode::RebuildGimmickDungeon(const FEvsWorldDungeon& Dungeon)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	const TSet<FString>& Open = OpenGimmicks.FindOrAdd(Dungeon.Id);
	TMap<FString, FIntPoint>& Rocks = RockAt.FindOrAdd(Dungeon.Id);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const FEvsDungeonLayout PlayLayout = EvsDungeonPlacement::WithLakeWalls(EvsDungeonGimmick::RuntimeLayout(Dungeon.Layout, Dungeon.Gimmicks, Open, &Rocks),
		Master ? Master->Get().DungeonLake.FindRef(Dungeon.Key) : TArray<FIntPoint>());
	const UEvsGroundSubsystem* Ground = World->GetSubsystem<UEvsGroundSubsystem>();
	const auto GroundZ = [Ground](double XCm, double YCm) { return Ground && Ground->HasTerrain() ? Ground->GetGroundZ(XCm, YCm) : 0.0; };
	if (const int32* ActorIndex = GimmickActorIndex.Find(Dungeon.Id))
	{
		if (DungeonActors.IsValidIndex(*ActorIndex) && DungeonActors[*ActorIndex])
		{
			TArray<FIntPoint> RockCells;
			Rocks.GenerateValueArray(RockCells);
			DungeonActors[*ActorIndex]->SetRockCells(RockCells);
			DungeonActors[*ActorIndex]->Build(PlayLayout, GroundZ);
		}
	}
	if (const int32* PlacedIndex = GimmickPlacedIndex.Find(Dungeon.Id))
	{
		if (PlacedLayouts.IsValidIndex(*PlacedIndex))
		{
			PlacedLayouts[*PlacedIndex] = PlayLayout;
			if (UEvsUnitSubsystem* DungeonUnits = World->GetSubsystem<UEvsUnitSubsystem>())
			{
				DungeonUnits->SetDungeons(PlacedLayouts);
			}
		}
	}
}

void AEvsGameMode::UpdateDungeonGimmicks()
{
	UWorld* World = GetWorld();
	const UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	if (!Units || LevelDungeons.Num() == 0)
	{
		return;
	}
	const FVector Leader = Units->GetLeaderLocation();
	const FVector2D LeaderM(Leader.X * 0.01, Leader.Y * 0.01);
	// 開いた扉は、進行の印として保存される（鍵を使って開けたあと、読み込み直しても閉じ直らないため。DEC-312）。
	const auto FlagOf = [](const FEvsWorldDungeon& D, const FString& GimmickId) { return FName(*FString::Printf(TEXT("gimmick_open:%s:%s"), *D.Id, *GimmickId)); };
	for (const FEvsWorldDungeon& Dungeon : LevelDungeons)
	{
		if (Dungeon.Gimmicks.Num() == 0)
		{
			continue;
		}
		TSet<FString>& Open = OpenGimmicks.FindOrAdd(Dungeon.Id);
		TMap<FString, FIntPoint>& Rocks = RockAt.FindOrAdd(Dungeon.Id);
		bool bChanged = false;
		if (Progress)
		{
			for (const FEvsWorldGimmick& G : Dungeon.Gimmicks)
			{
				if ((G.Kind == EvsDungeonGimmick::Door || G.Kind == EvsDungeonGimmick::Lock) && !Open.Contains(G.Id) && Progress->HasFlag(FlagOf(Dungeon, G.Id)))
				{
					Open.Add(G.Id);	// 読み込んだ保存の、開いた扉
					bChanged = true;
				}
			}
		}
		const auto OpenDoor = [&](const FString& DoorId)
		{
			if (!Open.Contains(DoorId))
			{
				Open.Add(DoorId);
				if (Progress) { Progress->SetFlag(FlagOf(Dungeon, DoorId)); }
				bChanged = true;
			}
		};
		if (!EvsDungeon::ContainsM(Dungeon.Layout, LeaderM))
		{
			// 出た：岩は始めへ戻る（動かしすぎて詰んでも、出入りで直せる）。
			const TMap<FString, FIntPoint> Start = EvsDungeonGimmick::InitialRocks(Dungeon.Gimmicks);
			bool bMoved = false;
			for (const TPair<FString, FIntPoint>& Pair : Start)
			{
				const FIntPoint* Now = Rocks.Find(Pair.Key);
				bMoved |= !Now || *Now != Pair.Value;
			}
			if (bMoved)
			{
				Rocks = Start;
				bChanged = true;
			}
			if (PushHoldKey.StartsWith(Dungeon.Id)) { PushHoldKey.Reset(); PushHoldCount = 0; }
			if (bChanged) { RebuildGimmickDungeon(Dungeon); }
			continue;
		}
		const FIntPoint Cell = EvsDungeon::CellAtM(Dungeon.Layout, LeaderM);
		for (const FEvsWorldGimmick& G : Dungeon.Gimmicks)
		{
			if (G.Kind == EvsDungeonGimmick::Switch && Cell == FIntPoint(G.Col, G.Row))
			{
				OpenDoor(G.Target);	// スイッチを踏んだ：つないだ扉が開く
			}
			else if (G.Kind == EvsDungeonGimmick::Lock && !Open.Contains(G.Id) && Inventory
				&& FMath::Abs(Cell.X - G.Col) + FMath::Abs(Cell.Y - G.Row) == 1)
			{
				FEvsInventoryState State = Inventory->GetState();
				if (EvsInventory::Remove(State, FName(*G.Item), 1))	// 鍵穴のすぐ隣で、鍵を持っている：使って開ける
				{
					Inventory->SetState(State);
					OpenDoor(G.Id);
				}
			}
		}
		// 押す岩：隣のマスから、岩の向きを 2 回続けて向いていると 1 マス押せる（0.5 秒）。行き先は空いた部屋のマスだけ。
		{
			const FEvsDungeonLayout Current = EvsDungeonGimmick::RuntimeLayout(Dungeon.Layout, Dungeon.Gimmicks, Open, &Rocks);
			const FVector2D Forward = Units->GetLeaderForward();
			FString Candidate;
			FIntPoint CandidateDir(0, 0);
			const FEvsWorldGimmick* CandidateRock = nullptr;
			for (const FEvsWorldGimmick& G : Dungeon.Gimmicks)
			{
				const FIntPoint* At = G.Kind == EvsDungeonGimmick::Rock ? Rocks.Find(G.Id) : nullptr;
				if (!At) { continue; }
				const FIntPoint D = *At - Cell;
				if (FMath::Abs(D.X) + FMath::Abs(D.Y) != 1) { continue; }
				const FVector2D WorldDir(-D.Y, D.X);	// 行が増えるのは南（-X）、列が増えるのは東（+Y）
				if (FVector2D::DotProduct(Forward, WorldDir) > 0.7)
				{
					Candidate = Dungeon.Id + TEXT(":") + G.Id;
					CandidateDir = D;
					CandidateRock = &G;
					break;
				}
			}
			if (!CandidateRock)
			{
				if (PushHoldKey.StartsWith(Dungeon.Id)) { PushHoldKey.Reset(); PushHoldCount = 0; }
			}
			else
			{
				PushHoldCount = (PushHoldKey == Candidate) ? PushHoldCount + 1 : 1;
				PushHoldKey = Candidate;
				if (PushHoldCount >= 2)
				{
					PushHoldKey.Reset();
					PushHoldCount = 0;
					const FIntPoint To = Rocks[CandidateRock->Id] + CandidateDir;
					const bool bChest = Dungeon.Chests.ContainsByPredicate([&](const FEvsWorldChest& C) { return EvsDungeon::CellAtM(Dungeon.Layout, C.Center) == To; });
					if (EvsDungeon::CellAt(Current, To.X, To.Y) == EvsDungeon::Room && !bChest && To != Cell)
					{
						Rocks[CandidateRock->Id] = To;
						bChanged = true;
						for (const FEvsWorldGimmick& P : Dungeon.Gimmicks)
						{
							if (P.Kind == EvsDungeonGimmick::Plate && FIntPoint(P.Col, P.Row) == To)
							{
								OpenDoor(P.Target);	// 板に岩がのった：つないだ扉が開く
							}
						}
					}
				}
			}
		}
		if (bChanged)
		{
			RebuildGimmickDungeon(Dungeon);
			UE_LOG(LogEvsGame, Display, TEXT("ダンジョン %s の仕掛けが働きました（開いたもの %d）"), *Dungeon.Id, Open.Num());
		}
	}
}

void AEvsGameMode::HandleCombatEvent(EEvsCombatEvent Event)
{
	UEvsAudioSubsystem* Audio = GetGameSubsystem<UEvsAudioSubsystem>(this);
	if (!Audio)
	{
		return;
	}
	switch (Event)
	{
	case EEvsCombatEvent::EnemyHit: Audio->RequestCue(TEXT("EnemyHit")); break;
	case EEvsCombatEvent::AllyHurt: Audio->RequestCue(TEXT("AllyHurt")); break;
	case EEvsCombatEvent::Spell: Audio->RequestCue(TEXT("Spell")); break;
	default: break;
	}
}

void AEvsGameMode::HandleUnitDied(const FEvsUnitDeath& Death)
{
	// 章の敵を倒した（DEC-325）：印を立てる。手順は UpdateChapter が進める。
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	FName LostFoe;
	if (const TPair<FName, double>* Lost = ChapterFoeLost.Find(Death.UnitId))
	{
		LostFoe = Lost->Key;	// 消えたのを先に見つけていた番人
		ChapterFoeLost.Remove(Death.UnitId);
	}
	for (TPair<FName, int32>& Pair : ChapterFoeUnits)
	{
		if (((Pair.Value != 0 && Pair.Value == Death.UnitId) || Pair.Key == LostFoe) && Master && Progress)
		{
			Pair.Value = Pair.Value == Death.UnitId ? 0 : Pair.Value;
			for (const FEvsChapterDef& Chapter : Master->Get().Chapters.Chapters)
			{
				for (const FEvsChapterFoeDef& Foe : Chapter.Foes)
				{
					if (Foe.Id == Pair.Key)
					{
						Progress->SetFlag(Foe.Flag);
						UE_LOG(LogEvsGame, Display, TEXT("章の敵 %s を倒しました（印 %s）"), *Foe.Id.ToString(), *Foe.Flag.ToString());
					}
				}
			}
		}
	}
	if (Death.Team == EEvsTeam::Ally && Death.PersonId > 0)
	{
		CompanionUnitByPerson.Remove(Death.PersonId);
	}
}

static int32 FindMemberUnitId(const AEvsGameMode& Mode, UWorld* World, const FEvsPartyMember& Member);	// 定義は下

void AEvsGameMode::HandleBattleStateChanged(bool bInBattle)
{
	if (bInBattle)
	{
		return;
	}
	// 戦闘で名簿から外れた傭兵（雇い直せる）への号令を、人物の側の表からも消す（仕様書 06.03.03）。
	SyncPartyOrders();
	// 傭兵だけ、戦闘の後に自分で体力が最大まで戻り、毒が消える（原作どおり。DEC-229）。物語の仲間と主人公はそのまま。
	{
		UWorld* World = GetWorld();
		UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
		const UEvsPartySubsystem* RosterParty = GetGameSubsystem<UEvsPartySubsystem>(this);
		if (Units && RosterParty)
		{
			for (const FEvsPartyMember& Member : RosterParty->GetRoster().Members)
			{
				const int32 UnitId = EvsParty::RecoversAfterBattle(Member) ? FindMemberUnitId(*this, World, Member) : 0;
				float Hp = 0.f;
				float MaxHp = 0.f;
				if (UnitId != 0 && Units->GetUnitHealth(UnitId, Hp, MaxHp) && Hp > 0.f)
				{
					Units->SetUnitHealth(UnitId, MaxHp);
					Units->CureUnitPoison(UnitId, TNumericLimits<int32>::Max());
				}
			}
		}
	}
	// 戦闘不能の仲間は、戦闘が終わっても戻らない。マジックギルドで生き返らせる（原作どおり。DEC-174）。
	const UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	const int32 Down = Party ? EvsParty::CountByState(Party->GetRoster(), EEvsMemberState::Down) : 0;
	UEvsNoticeSubsystem* Notice = GetGameSubsystem<UEvsNoticeSubsystem>(this);
	if (Down > 0 && Notice)
	{
		Notice->Post(FString::Printf(TEXT("戦闘不能の仲間が %d 人いる（マジックギルドで生き返らせる）"), Down));
	}
}

TArray<const FEvsItemDef*> AEvsGameMode::GetShopItems(FName ServiceId) const
{
	TArray<const FEvsItemDef*> Result;
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const FEvsServiceDef* Def = Master ? Master->Get().Scenario.Services.FindByPredicate([ServiceId](const FEvsServiceDef& Service) { return Service.Id == ServiceId; }) : nullptr;
	if (!Def || Def->Kind != EEvsServiceKind::Shop)
	{
		return Result;
	}
	for (const FName ItemId : Def->Items)
	{
		if (const FEvsItemDef* Item = Master->Get().Items.FindByPredicate([ItemId](const FEvsItemDef& D) { return D.Id == ItemId; }))
		{
			Result.Add(Item);
		}
	}
	return Result;
}

bool AEvsGameMode::BuyFromShop(FName ServiceId, int32 Index, FString& OutMessage)
{
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	const FEvsServiceDef* Def = Master ? Master->Get().Scenario.Services.FindByPredicate([ServiceId](const FEvsServiceDef& Service) { return Service.Id == ServiceId; }) : nullptr;
	const TArray<const FEvsItemDef*> Items = GetShopItems(ServiceId);
	if (!Def || !Inventory || !Items.IsValidIndex(Index))
	{
		OutMessage = TEXT("いまは買えません");
		return false;
	}
	FEvsInventoryState State = Inventory->GetState();
	FString Error;
	if (!EvsServices::Buy(State, *Items[Index], Error))
	{
		OutMessage = Def->Name + TEXT("：") + Error;
		return false;
	}
	Inventory->SetState(State);
	if (UEvsAudioSubsystem* Audio = GetGameSubsystem<UEvsAudioSubsystem>(this))
	{
		Audio->RequestCue(TEXT("Buy"));
	}
	OutMessage = FString::Printf(TEXT("%s：%s を %d で買った（残り %d）"), *Def->Name, *Items[Index]->Name, Items[Index]->Price, State.Gold);
	return true;
}

bool AEvsGameMode::BuyAtShopCursor(FString& OutMessage)
{
	const UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
	if (!Flow || Flow->GetState().Screen != EEvsScreen::Shop)
	{
		OutMessage = TEXT("店の一覧が開いていません");
		return false;
	}
	return BuyFromShop(Flow->GetState().ShopId, Flow->GetState().ShopCursor, OutMessage);
}

TArray<const FEvsItemDef*> AEvsGameMode::GetSellableItems() const
{
	TArray<const FEvsItemDef*> Result;
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	if (!Master || !Inventory)
	{
		return Result;
	}
	for (const FEvsItemDef& Item : Master->Get().Items)
	{
		if (Inventory->GetCount(Item.Id) > 0 && EvsServices::SellPrice(Item) > 0)
		{
			Result.Add(&Item);
		}
	}
	return Result;
}

bool AEvsGameMode::SellAtShop(FName ServiceId, int32 Index, FString& OutMessage)
{
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	const FEvsServiceDef* Def = Master ? Master->Get().Scenario.Services.FindByPredicate([ServiceId](const FEvsServiceDef& Service) { return Service.Id == ServiceId; }) : nullptr;
	const TArray<const FEvsItemDef*> Items = GetSellableItems();
	if (!Def || Def->Kind != EEvsServiceKind::Shop || !Inventory || !Items.IsValidIndex(Index))
	{
		OutMessage = TEXT("いまは売れません");
		return false;
	}
	FEvsInventoryState State = Inventory->GetState();
	FString Error;
	if (!EvsServices::Sell(State, *Items[Index], Error))
	{
		OutMessage = Def->Name + TEXT("：") + Error;
		return false;
	}
	Inventory->SetState(State);
	if (UEvsAudioSubsystem* Audio = GetGameSubsystem<UEvsAudioSubsystem>(this))
	{
		Audio->RequestCue(TEXT("Sell"));
	}
	OutMessage = FString::Printf(TEXT("%s：%s を %d で売った（所持金 %d）"), *Def->Name, *Items[Index]->Name, EvsServices::SellPrice(*Items[Index]), State.Gold);
	if (UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>())
	{
		Flow->ClampShopCursor(GetSellableItems().Num());
	}
	return true;
}

bool AEvsGameMode::ConfirmAtShopCursor(FString& OutMessage)
{
	const UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
	if (!Flow || Flow->GetState().Screen != EEvsScreen::Shop)
	{
		return false;
	}
	return Flow->GetState().bShopSelling ? SellAtShop(Flow->GetState().ShopId, Flow->GetState().ShopCursor, OutMessage) : BuyAtShopCursor(OutMessage);
}

int32 AEvsGameMode::GetShopListCount() const
{
	const UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
	if (!Flow || Flow->GetState().Screen != EEvsScreen::Shop)
	{
		return 0;
	}
	return Flow->GetState().bShopSelling ? GetSellableItems().Num() : GetShopItems(Flow->GetState().ShopId).Num();
}

void AEvsGameMode::ResetForNewGame()
{
	if (UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this))
	{
		Party->ResetToInitial();
	}
	if (UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this))
	{
		Inventory->SetState(FEvsInventoryState());
	}
	if (UEvsQuestSubsystem* Quests = GetGameSubsystem<UEvsQuestSubsystem>(this))
	{
		Quests->ResetToInitial();
	}
	if (UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this))
	{
		Progress->SetFlags({});
		Progress->PlayTimeSec = 0.0;
		Progress->TimeOfDayHours = 8.0;
		Progress->DayIndex = 0;
		Progress->ChapterId = EvsChapter::FirstChapter;
		Progress->ChapterStep = 0;
	}
	if (UEvsWorldTimeSubsystem* Time = GetWorld()->GetSubsystem<UEvsWorldTimeSubsystem>())
	{
		Time->OnWorldStateReplaced();	// 天候の固定は保存しないので、はじめからで解く
	}
	if (UEvsBehaviorEditSubsystem* Edit = GetGameSubsystem<UEvsBehaviorEditSubsystem>(this))
	{
		Edit->ResetToMaster();
	}
	RegisterBehaviors();	// 編集で変えたプログラムを、マスターデータのものへ戻して登録し直す
	if (UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>())
	{
		Units->SetPartyOrder(EEvsPartyOrder::Follow);
		Units->SetPersonOrders({});
		Units->SetAllySpellsAllowed(true);
	}
	RebuildUnitsFromState();
	if (UEvsBattleSubsystem* Battle = GetWorld()->GetSubsystem<UEvsBattleSubsystem>())
	{
		Battle->CloseCommand();
		Battle->RespawnLeader();
	}
	// 護衛で連れていた人も、置かれた場所へ戻す。
	for (AEvsTalker* Talker : Talkers)
	{
		if (Talker)
		{
			Talker->ResetToHome();
		}
	}
	ResetDialogue();
}

// 仲間ごとの、ワールドの単位ID。主人公は操作する人物の単位、仲間は出した単位。いなければ 0。
static int32 FindMemberUnitId(const AEvsGameMode& Mode, UWorld* World, const FEvsPartyMember& Member)
{
	if (Member.Protagonist)
	{
		int32 UnitId = 0;
		for (TActorIterator<AEvsPlayerCharacter> It(World); It; ++It)
		{
			UnitId = It->GetUnitId();
		}
		return UnitId;
	}
	return Mode.FindCompanionUnitId(Member.PersonId);
}

void AEvsGameMode::SyncPoisonToRoster()
{
	UWorld* World = GetWorld();
	UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	if (!Units || !Party)
	{
		return;
	}
	FEvsPartyRoster Roster = Party->GetRoster();
	bool bChanged = false;
	for (FEvsPartyMember& Member : Roster.Members)
	{
		// ワールドにいない人（離脱中など）は、名簿に残っている値のまま。倒れた人は、毒も抜ける。
		int32 Level = Member.PoisonLevel;
		const int32 UnitId = FindMemberUnitId(*this, World, Member);
		if (UnitId != 0)
		{
			Level = Units->GetUnitPoisonLevel(UnitId);
		}
		else if (Member.State == EEvsMemberState::Down)
		{
			Level = 0;
		}
		if (Level != Member.PoisonLevel)
		{
			Member.PoisonLevel = Level;
			bChanged = true;
		}
	}
	if (bChanged)
	{
		Party->SetRoster(Roster);
	}
}

void AEvsGameMode::ApplyPoisonFromRoster()
{
	UWorld* World = GetWorld();
	UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	const UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	if (!Units || !Party)
	{
		return;
	}
	for (const FEvsPartyMember& Member : Party->GetRoster().Members)
	{
		if (Member.PoisonLevel <= 0)
		{
			continue;
		}
		const int32 UnitId = FindMemberUnitId(*this, World, Member);
		if (UnitId != 0)
		{
			Units->AddUnitStatus(UnitId, EEvsStatusKind::Poison, 1.f, static_cast<float>(Member.PoisonLevel));	// 毒は時間で消えない形で付く
		}
	}
}

void AEvsGameMode::SpawnSpecialTerrain()
{
	UWorld* World = GetWorld();
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const UEvsGroundSubsystem* Ground = World ? World->GetSubsystem<UEvsGroundSubsystem>() : nullptr;
	if (!World || !Master)
	{
		return;
	}
	const FEvsSpecialTerrainFile& Terrain = Master->Get().SpecialTerrain;
	const auto GroundZ = [Ground](double XCm, double YCm) { return Ground && Ground->HasTerrain() ? Ground->GetGroundZ(XCm, YCm) : 0.0; };
	AEvsSpecialTerrainActor* Actor = nullptr;
	auto GetActor = [&]()
	{
		if (!Actor)
		{
			Actor = World->SpawnActor<AEvsSpecialTerrainActor>(FVector::ZeroVector, FRotator::ZeroRotator);
			SpecialTerrainActor = Actor;
		}
		return Actor;
	};
	for (const FEvsQuicksandDef& Sand : Terrain.Quicksands)
	{
		if (Sand.World != TerrainWorldId || Sand.Polygon.Num() < 3)
		{
			continue;
		}
		FVector2D Center = FVector2D::ZeroVector;
		for (const FEvsFootingPoint& P : Sand.Polygon)
		{
			Center += FVector2D(P.X, P.Y) / Sand.Polygon.Num();
		}
		double Radius = 0.0;
		for (const FEvsFootingPoint& P : Sand.Polygon)
		{
			Radius = FMath::Max(Radius, FVector2D::Distance(Center, FVector2D(P.X, P.Y)));
		}
		if (AEvsSpecialTerrainActor* A = GetActor())
		{
			A->AddQuicksand(Center, Radius, GroundZ(Center.X * 100.0, Center.Y * 100.0));
		}
	}
	// 霧の壁：霧の海の線の上の、深い海の所だけに立てる（陸が世界の端まで来ている所には立てない）。
	if (const FEvsFogSeaDef* Fog = EvsSpecialTerrain::FogSeaFor(Terrain, TerrainWorldId); Fog && Ground && Ground->HasTerrain())
	{
		const double Step = AEvsSpecialTerrainActor::FogSegmentM;
		const double Half = Fog->InsideHalfM;
		const int32 Count = FMath::CeilToInt32(Half * 2.0 / Step);
		for (int32 Side = 0; Side < 4; ++Side)
		{
			for (int32 I = 0; I < Count; ++I)
			{
				const double T = -Half + (I + 0.5) * Step;
				// 0 北・1 南（東西に伸びる）・2 東・3 西（南北に伸びる）
				const FVector2D At = Side == 0 ? FVector2D(Half, T) : Side == 1 ? FVector2D(-Half, T) : Side == 2 ? FVector2D(T, Half) : FVector2D(T, -Half);
				if (Ground->IsDeepWaterAt(At.X * 100.0, At.Y * 100.0))
				{
					if (AEvsSpecialTerrainActor* A = GetActor())
					{
						A->AddFogSegment(At, Side >= 2, Step, GroundZ(At.X * 100.0, At.Y * 100.0));
						// 霧の奥の光：何区切りかごとに、霧の線の外の空に光の玉を置く。
						if (I % AEvsSpecialTerrainActor::FogLightEverySegments == AEvsSpecialTerrainActor::FogLightEverySegments / 2)
						{
							const double Out = AEvsSpecialTerrainActor::FogLightOutsideM;
							const FVector2D Beyond = At + (Side == 0 ? FVector2D(Out, 0.0) : Side == 1 ? FVector2D(-Out, 0.0) : Side == 2 ? FVector2D(0.0, Out) : FVector2D(0.0, -Out));
							A->AddFogLight(Beyond, GroundZ(At.X * 100.0, At.Y * 100.0));
						}
					}
				}
			}
		}
	}
	if (Actor)
	{
		UE_LOG(LogEvsGame, Display, TEXT("説明書の地形：流砂 %d・霧の壁 %d 区切り・霧の奥の光 %d・溶岩のマス %d"), Actor->GetQuicksandCount(), Actor->GetFogSegmentCount(), Actor->GetFogLightCount(), LavaBoxesM.Num());
	}
}

void AEvsGameMode::UpdateSpecialTerrain(float DeltaSeconds)
{
	UWorld* World = GetWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	AEvsPlayerCharacter* Hero = PC ? Cast<AEvsPlayerCharacter>(PC->GetPawn()) : nullptr;
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	if (!Hero || !Master || !Units)
	{
		return;
	}
	const FVector Feet = Hero->GetFeetLocation();
	const FVector2D HeroM(Feet.X / 100.0, Feet.Y / 100.0);
	LavaNoticeCooldown = FMath::Max(0.0, LavaNoticeCooldown - DeltaSeconds);

	// 溶岩の川（ラゴンの血）：主人公と仲間のうち、溶岩のマスにいる者の体力が 1 秒 50、溶岩の隣の 8 マス（熱）にいる者は 1 秒 10 減る。
	// サラマンダのかわを持っていれば、どちらも減らない。
	HeatNoticeCooldown = FMath::Max(0.0, HeatNoticeCooldown - DeltaSeconds);
	if (LavaBoxesM.Num() > 0)
	{
		const UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
		const bool bWarded = Inventory && Inventory->GetCount(EvsSpecialTerrain::LavaWardItem()) > 0;
		using EvsSpecialTerrain::ELavaZone;
		const bool bWasOnLava = bHeroOnLava;
		const bool bWasInHeat = bHeroInHeat;
		const ELavaZone HeroZone = EvsSpecialTerrain::LavaZoneAt(LavaBoxesM, HeatBoxesM, HeroM);
		bHeroOnLava = HeroZone == ELavaZone::Lava;
		bHeroInHeat = HeroZone == ELavaZone::Heat;
		TArray<int32> Burning;
		TArray<int32> Heated;
		auto Sort = [&Burning, &Heated](int32 UnitId, ELavaZone Zone)
		{
			if (Zone == ELavaZone::Lava) { Burning.Add(UnitId); }
			else if (Zone == ELavaZone::Heat) { Heated.Add(UnitId); }
		};
		if (Hero->GetUnitId() != 0)
		{
			Sort(Hero->GetUnitId(), HeroZone);
		}
		if (const UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this))
		{
			for (const FEvsPartyMember& Member : Party->GetRoster().Members)
			{
				const int32 UnitId = FindMemberUnitId(*this, World, Member);
				FVector At;
				if (UnitId != 0 && UnitId != Hero->GetUnitId() && Units->GetUnitLocation(UnitId, At))
				{
					Sort(UnitId, EvsSpecialTerrain::LavaZoneAt(LavaBoxesM, HeatBoxesM, FVector2D(At.X / 100.0, At.Y / 100.0)));
				}
			}
		}
		const int32 LavaHit = EvsSpecialTerrain::LavaDamage(Burning.Num() > 0 ? DeltaSeconds : 0.0, bWarded, LavaCarry);
		const int32 HeatHit = EvsSpecialTerrain::HeatDamage(Heated.Num() > 0 ? DeltaSeconds : 0.0, bWarded, HeatCarry);
		for (const int32 UnitId : Burning)
		{
			if (LavaHit > 0)
			{
				Units->QueueTerrainDamage(UnitId, static_cast<float>(LavaHit));
			}
		}
		for (const int32 UnitId : Heated)
		{
			if (HeatHit > 0)
			{
				Units->QueueTerrainDamage(UnitId, static_cast<float>(HeatHit));
			}
		}
		if (bHeroOnLava && !bWasOnLava && LavaNoticeCooldown <= 0.0)
		{
			LavaNoticeCooldown = 5.0;
			if (UEvsNoticeSubsystem* Notice = GetGameSubsystem<UEvsNoticeSubsystem>(this))
			{
				Notice->Post(bWarded ? TEXT("サラマンダのかわが、溶岩の熱を防いでいる") : TEXT("溶岩が体を焼く（サラマンダのかわがあれば防げる）"));
			}
		}
		if (bHeroInHeat && !bWasInHeat && !bWasOnLava && HeatNoticeCooldown <= 0.0 && !bWarded)
		{
			HeatNoticeCooldown = 5.0;
			if (UEvsNoticeSubsystem* Notice = GetGameSubsystem<UEvsNoticeSubsystem>(this))
			{
				Notice->Post(TEXT("溶岩の熱で、そばにいるだけで体が焼ける"));
			}
		}
	}
	else
	{
		bHeroOnLava = false;
		bHeroInHeat = false;
	}

	const FEvsSpecialTerrainFile& Terrain = Master->Get().SpecialTerrain;
	// 流砂：踏むと飲み込まれ、近くの町の外れで目覚める（説明書。持ち物や体力は変わらない）。
	if (const FEvsQuicksandDef* Sand = EvsSpecialTerrain::QuicksandAt(Terrain, TerrainWorldId, HeroM))
	{
		const EvsTravel::FTownSite* Town = TravelTowns.FindByPredicate([Sand](const EvsTravel::FTownSite& Site) { return Site.Id == FName(*Sand->Town); });
		if (Town)
		{
			const FVector2D ToM = EvsSpecialTerrain::OutskirtsM(Town->Center, Town->RadiusM, HeroM);
			if (UEvsNoticeSubsystem* Notice = GetGameSubsystem<UEvsNoticeSubsystem>(this))
			{
				Notice->Post(FString::Printf(TEXT("流砂に飲み込まれた……%s の外れで目を覚ました"), *Town->Name));
			}
			WarpPartyNear(ToM * 100.0, Feet.Z, FString::Printf(TEXT("流砂 %s から %s の外れ"), *Sand->Id.ToString(), *Town->Name));
			// 流砂に運ばれたことを覚える（運ばれた先の町の人が話を変える。保存される進行の印）。
			if (UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this))
			{
				Progress->SetFlag(EvsSpecialTerrain::QuicksandCarriedFlag());
			}
			return;
		}
		UE_LOG(LogEvsGame, Warning, TEXT("流砂 %s の運ばれる先の町 %s が、この世界にありません"), *Sand->Id.ToString(), *Sand->Town);
	}
	// 霧の海：世界の端の深い海は、霧で先へ進めない（押し戻す）。
	if (const FEvsFogSeaDef* Fog = EvsSpecialTerrain::FogSeaFor(Terrain, TerrainWorldId))
	{
		const UEvsGroundSubsystem* Ground = World->GetSubsystem<UEvsGroundSubsystem>();
		if (EvsSpecialTerrain::OutsideFogLine(*Fog, HeroM) && Ground && Ground->IsDeepWaterAt(Feet.X, Feet.Y))
		{
			const FVector2D BackM = EvsSpecialTerrain::PushBackFromFog(*Fog, HeroM);
			Hero->SetActorLocation(FVector(BackM.X * 100.0, BackM.Y * 100.0, Hero->GetActorLocation().Z), false, nullptr, ETeleportType::TeleportPhysics);
			if (UEvsNoticeSubsystem* Notice = GetGameSubsystem<UEvsNoticeSubsystem>(this))
			{
				Notice->Post(TEXT("霧が深く、この先へは進めない"));
			}
		}
	}
}

void AEvsGameMode::RebuildUnitsFromState()
{
	UWorld* World = GetWorld();
	UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	if (!Units)
	{
		return;
	}
	Units->DespawnAllUnits();
	CompanionUnitByPerson.Reset();
	ChapterFoeUnits.Reset();	// 章の敵は UpdateChapterFoes が出し直す
	ChapterFoeLost.Reset();
	ChapterFoeRuns.Reset();
	for (TActorIterator<AEvsPlayerCharacter> It(World); It; ++It)
	{
		It->RegisterUnit();
	}
	if (!Units->GetLeaderActor())
	{
		Units->SetLeaderLocation(StartLocation);
	}
	SpawnMissingCompanions();
	ApplyPoisonFromRoster();	// 読み込みで、毒の人は毒のまま出る（DEC-209）
	// 【暫定】敵は、倒した数に関係なく最初の配置で出し直す（敵の状態は保存していない）。
	SpawnEnemies();
	for (AEvsChest* Chest : Chests)
	{
		if (Chest)
		{
			Chest->RefreshVisual();
		}
	}
}
