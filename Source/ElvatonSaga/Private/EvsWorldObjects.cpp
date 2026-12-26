// 世界に置く物：話せる人・施設の目印・宝箱。
#include "EvsGameFrameworkInternal.h"

using namespace EvsGameInternal;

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
	else if (Def.Look == TEXT("ferryboat") || Def.Look == TEXT("ferryboatfloat"))
	{
		// 2 隻目の渡し舟（DEC-409）：専用の形ができるまで、いまの渡し舟の形をそのまま使う。原点は船底の中央。
		AddActorWorldOffset(FVector(0.0, 0.0, -90.0));
		if (UStaticMesh* Boat = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Evs/Art/Morning/MorningFerry.MorningFerry"), nullptr, LOAD_NoWarn | LOAD_Quiet))
		{
			// BeginPlay が円柱の大きさと水色の材質を入れているので、舟の元のものへ戻す。
			Mesh->SetStaticMesh(Boat);
			Mesh->SetWorldScale3D(FVector::OneVector);
			Mesh->EmptyOverrideMaterials();
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("渡し舟の形（/Game/Evs/Art/Morning/MorningFerry）を読めません。箱で代わりに出します"));
			AddActorWorldOffset(FVector(0.0, 0.0, 45.0));	// 箱は中心が原点
			Mesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
			Mesh->SetWorldScale3D(FVector(8.0, 3.2, 0.9));
		}
		HomeLocation = GetActorLocation();
		if (Def.Look == TEXT("ferryboatfloat"))
		{
			Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		}
		Avatar->SetVisibility(false);
		Mesh->SetVisibility(true);
	}
	else if (Def.Look == TEXT("spot"))
	{
		// レベルの美術にある物（舟着き場の杭など）を調べる場所：名札だけを出し、形も当たりも足さない。
		Mesh->SetVisibility(false);
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Avatar->SetVisibility(false);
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
	else if (Def.Look == TEXT("slab") || Def.Look == TEXT("ship") || Def.Look == TEXT("bell") || Def.Look == TEXT("starstone"))
	{
		// 洞窟の奥で調べる物（DEC-485）：石の板（手形の壁・石碑）・古い船・氷の中の鐘・黒い星の石。【暫定】専用の素材が来るまで、色を付けた単純な形で代わりにする。
		struct FShape { const TCHAR* Path; FVector Size; FLinearColor Color; };
		const FShape Shape = Def.Look == TEXT("slab") ? FShape{ TEXT("/Engine/BasicShapes/Cube.Cube"), FVector(0.4, 2.4, 2.2), FLinearColor(0.32f, 0.29f, 0.25f) }
			: Def.Look == TEXT("ship") ? FShape{ TEXT("/Engine/BasicShapes/Cube.Cube"), FVector(2.4, 8.0, 1.6), FLinearColor(0.16f, 0.10f, 0.06f) }
			: Def.Look == TEXT("bell") ? FShape{ TEXT("/Engine/BasicShapes/Cone.Cone"), FVector(1.8, 1.8, 2.2), FLinearColor(0.55f, 0.75f, 0.85f) }
			: FShape{ TEXT("/Engine/BasicShapes/Sphere.Sphere"), FVector(1.6, 1.6, 1.4), FLinearColor(0.02f, 0.02f, 0.03f) };
		if (UStaticMesh* Loaded = LoadObject<UStaticMesh>(nullptr, Shape.Path))
		{
			Mesh->SetStaticMesh(Loaded);
			Mesh->SetWorldScale3D(Shape.Size);
		}
		if (UMaterialInstanceDynamic* Material = EvsVisual::MakeColorMaterial(this, Shape.Color))
		{
			Mesh->SetMaterial(0, Material);
		}
		AddActorWorldOffset(FVector(0.0, 0.0, Shape.Size.Z * 50.0 - 90.0));	// 話せる人は地面 + 0.9m に置かれる。底を地面に合わせる
		HomeLocation = GetActorLocation();
		Avatar->SetVisibility(false);
		Mesh->SetVisibility(true);
		UE_LOG(LogTemp, Display, TEXT("【暫定】%s は、専用の素材が無いので単純な形で出しています"), *Def.Name);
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
	else if (Def.Look == TEXT("brazier") || Def.Look == TEXT("brazierlit"))
	{
		// 運命の塔の火皿（DEC-397。大きさと色は【仮】）：本物の形ができるまでの石の円柱。火は、上にのせた橙の球で表す。
		AddActorWorldOffset(FVector(0.0, 0.0, -45.0));	// 高さ 0.9m を地面から立てる（話せる人は地面 + 0.9m に置かれる）
		HomeLocation = GetActorLocation();
		if (UStaticMesh* Cylinder = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder")))
		{
			Mesh->SetStaticMesh(Cylinder);
			Mesh->SetWorldScale3D(FVector(1.2, 1.2, 0.9));
		}
		if (UMaterialInstanceDynamic* Stone = EvsVisual::MakeColorMaterial(this, FLinearColor(0.30f, 0.28f, 0.26f)))
		{
			Mesh->SetMaterial(0, Stone);
		}
		Avatar->SetVisibility(false);
		Mesh->SetVisibility(true);
		if (Def.Look == TEXT("brazierlit"))
		{
			UStaticMeshComponent* Flame = NewObject<UStaticMeshComponent>(this);
			Flame->SetupAttachment(Mesh);
			Flame->SetUsingAbsoluteScale(true);
			Flame->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Flame->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere")));
			Flame->RegisterComponent();
			Flame->SetWorldLocation(GetActorLocation() + FVector(0.0, 0.0, 60.0));
			Flame->SetWorldScale3D(FVector(0.5));
			if (UMaterialInstanceDynamic* Orange = EvsVisual::MakeColorMaterial(this, FLinearColor(1.0f, 0.45f, 0.08f)))
			{
				Flame->SetMaterial(0, Orange);
			}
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
	// いまいない人（章の間だけの人・雇ったあとの傭兵）には、画面の名札を出さない（DEC-447）。
	if (!bPresent)
	{
		return FString();
	}
	return Def.Name;	// 操作の説明は付けない（DEC-458）
}

bool AEvsTalker::Interact(AEvsPlayerCharacter* By, FString& OutMessage)
{
	AEvsGameMode* GameMode = GetWorld() ? GetWorld()->GetAuthGameMode<AEvsGameMode>() : nullptr;
	if (bPresent && GameMode && Def.HirePerson != 0)
	{
		return GameMode->TalkToHire(Def.NearService, Def.HirePerson, OutMessage);	// 雇い場の傭兵は、雇う窓を開く（DEC-447）
	}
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
	if (Def.Kind == EEvsServiceKind::Pier)
	{
		Mesh->SetWorldScale3D(FVector(0.3, 0.3, 2.2));	// 桟橋の目印の杭（桟橋そのものは AEvsPier）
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
	else if (Def.Kind == EEvsServiceKind::Fortune)
	{
		Color = FLinearColor(0.35f, 0.15f, 0.55f);
	}
	else if (Def.Kind == EEvsServiceKind::TavernHire)
	{
		Color = FLinearColor(0.55f, 0.30f, 0.15f);	// 【仮】
	}
	else if (Def.Kind == EEvsServiceKind::Pier)
	{
		Color = FLinearColor(0.10f, 0.35f, 0.55f);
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
		: Def.Kind == EEvsServiceKind::Spring ? TEXT("体力が全快する") : Def.Kind == EEvsServiceKind::CharmPriest ? TEXT("まもりふだをもらう") : Def.Kind == EEvsServiceKind::Fortune ? TEXT("占う") : Def.Kind == EEvsServiceKind::Pier ? TEXT("船に乗る") : Def.Kind == EEvsServiceKind::TavernHire ? TEXT("酒場") : TEXT("店");
	if (Def.Kind == EEvsServiceKind::Recruiter)
	{
		// 雇う前に、選んでいる値段の段と維持費が分かるように出す（DEC-177：ゲームの中の 1 日ごとに、傭兵の全員分を払う。階級が上がると高くなる）。
		const UEvsPartySubsystem* TierParty = GetGameSubsystem<UEvsPartySubsystem>(this);
		const UEvsMasterDataSubsystem* TierMaster = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
		const FEvsMercRankDef* Tier = (TierParty && TierMaster) ? EvsGrowth::RankDef(TierMaster->Get().Growth, TierParty->GetRecruitTier()) : nullptr;
		if (Tier)
		{
			return FString::Printf(TEXT("%s（%s・◀%s %d▶・いじひ 1 日 %d から）"), *Def.Name, Kind, *Tier->Name, Tier->HirePrice, EvsServices::UpkeepFor(Tier->Rank));
		}
		return FString::Printf(TEXT("%s（%s・いじひ 1 日 %d から）"), *Def.Name, Kind, EvsServices::UpkeepFor(1));
	}
	if (Def.Kind == EEvsServiceKind::Inn)
	{
		// 泊まる前に、人数で決まる宿泊料が分かるように出す（DEC-386）。
		if (const UEvsPartySubsystem* InnParty = GetGameSubsystem<UEvsPartySubsystem>(this))
		{
			const int32 Fee = EvsServices::InnFee(InnParty->GetRoster(), Def.Price);
			return FString::Printf(TEXT("%s（%s・%d 人で %d）"), *Def.Name, Kind, EvsParty::CountByState(InnParty->GetRoster(), EEvsMemberState::Active), Fee);
		}
	}
	return FString::Printf(TEXT("%s（%s）"), *Def.Name, Kind);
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

AEvsTimeGatePoint::AEvsTimeGatePoint()
{
	PrimaryActorTick.bCanEverTick = false;
	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	SetRootComponent(Mesh);
	Mesh->SetMobility(EComponentMobility::Movable);
}

void AEvsTimeGatePoint::BeginPlay()
{
	Super::BeginPlay();
	if (UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")))
	{
		Mesh->SetStaticMesh(Cube);
		Mesh->SetWorldScale3D(FVector(0.3, 2.4, 3.2));
	}
	if (UMaterialInstanceDynamic* Material = EvsVisual::MakeColorMaterial(this, FLinearColor(0.45f, 0.85f, 1.0f)))
	{
		Mesh->SetMaterial(0, Material);
	}
}

FString AEvsTimeGatePoint::GetLabel() const
{
	return TEXT("時の門");
}

bool AEvsTimeGatePoint::Interact(AEvsPlayerCharacter* By, FString& OutMessage)
{
	AEvsGameMode* GameMode = GetWorld() ? GetWorld()->GetAuthGameMode<AEvsGameMode>() : nullptr;
	return GameMode && GameMode->UseTimeGate(GateId, OutMessage);
}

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

bool AEvsChest::IsLocked() const
{
	const UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	return !Def.OpenFlag.IsNone() && !(Progress && Progress->HasFlag(Def.OpenFlag));
}

void AEvsChest::RefreshVisual()
{
	const TArray<int32> Taken = GetTaken();
	const bool bEmpty = EvsChest::IsEmpty(EvsChest::Contents(Def), Taken);
	const bool bTouched = bEmpty || Taken.ContainsByPredicate([](int32 N) { return N > 0; });
	// 【暫定】見た目は色だけ：閉じた箱は赤茶、一部だけ受け取った箱は少し暗く、空の箱はもっと暗い。
	// まだ開かない箱は暗い紫【仮】。
	const FLinearColor Color = IsLocked() ? FLinearColor(0.16f, 0.06f, 0.24f) : bEmpty ? FLinearColor(0.12f, 0.08f, 0.05f) : (bTouched ? FLinearColor(0.30f, 0.12f, 0.05f) : FLinearColor(0.50f, 0.18f, 0.06f));	// 赤茶色（黄色の店と見分ける）
	ShownColor = Color;
	if (UMaterialInstanceDynamic* Material = EvsVisual::MakeColorMaterial(this, Color))
	{
		Mesh->SetMaterial(0, Material);
	}
}

bool AEvsChest::PutBack(FName ItemId)
{
	UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	const TArray<FEvsChestEntry> Contents = EvsChest::Contents(Def);
	TArray<int32> Taken = GetTaken();
	bool bBack = false;
	for (int32 Row = 0; Row < Contents.Num(); ++Row)
	{
		if (Contents[Row].Item == ItemId && Taken[Row] > 0)
		{
			Taken[Row] = 0;
			bBack = true;
		}
	}
	if (!Progress || !bBack)
	{
		return false;
	}
	// 空の印をやめ、残りの行の受け取った数だけを書き直す。
	Progress->ClearFlag(GetFlagName());
	for (int32 Row = 0; Row < Contents.Num(); ++Row)
	{
		for (int32 Count = 1; Count <= Contents[Row].Count; ++Count)
		{
			Progress->ClearFlag(EvsChest::TakenFlag(Def.Id, Row, Count));
		}
		if (Taken[Row] > 0)
		{
			Progress->SetFlag(EvsChest::TakenFlag(Def.Id, Row, Taken[Row]));
		}
	}
	RefreshVisual();
	return true;
}

FString AEvsChest::GetLabel() const
{
	if (IsLocked())
	{
		return TEXT("宝箱（閉じている）");	// 【仮】
	}
	const TArray<int32> Taken = GetTaken();
	if (EvsChest::IsEmpty(EvsChest::Contents(Def), Taken))
	{
		return TEXT("宝箱（空）");
	}
	return Taken.ContainsByPredicate([](int32 N) { return N > 0; }) ? FString(TEXT("宝箱（まだ中身がある）")) : FString(TEXT("宝箱"));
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
	if (IsLocked())
	{
		OutMessage = TEXT("【仮】ふたが動かない。強い力で閉じられている。");	// 箱に鍵は無い（DEC-247）ので、鍵が要るとは読ませない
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
	// 移動の魔法（フライ・ステップ・スルー）の品を受け取ったら、パーティー全体の印を立てる（原作の ROM どおり。誰でも唱えられる）。
	FString Learned;
	for (int32 Row = 0; Row < Contents.Num(); ++Row)
	{
		const FEvsItemDef* RowItem = Give[Row] > 0 ? Master->Get().FindItem(Contents[Row].Item) : nullptr;
		const FName LearnFlag = RowItem && Inventory->GetCount(Contents[Row].Item) > 0 ? EvsTravel::LearnFlagFor(RowItem->GrantsTravel) : NAME_None;
		if (LearnFlag.IsNone())
		{
			continue;
		}
		Progress->SetFlag(LearnFlag);
		const FEvsSpellDef* Spell = Master->Get().Spells.FindByPredicate([RowItem](const FEvsSpellDef& S) { return S.Travel == RowItem->GrantsTravel; });
		Learned += FString::Printf(TEXT("（%sを 全員が唱えられる。持ち物の画面で選ぶ）"), Spell ? *Spell->Name : TEXT("移動の魔法"));
	}
	OutMessage = FString::Join(Got, TEXT("、")) + TEXT("手に入れた") + Learned;
	if (!bEmpty)
	{
		OutMessage += TEXT("。持ち物がいっぱいで、残りは宝箱に入ったまま（同じ品は 99 個まで）");
	}
	return true;
}
