#include "EvsUnitVisualizer.h"
#include "EvsBlendAnimInstance.h"
#include "EvsUnitSubsystem.h"
#include "EvsCombatMath.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "EvsWorldActors.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Components/SceneComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
	// 円柱（直径 100cm・高さ 100cm、中心が原点）を、人の大きさ（直径 80cm・高さ 180cm）にする。
	const FVector BodyScale(0.8, 0.8, 1.8);
	const double BodyHalfHeightCm = 90.0;
	// マネキンがあるときの、足元の陣営の円盤（直径 90cm・厚さ 4cm）。
	const FVector DiscScale(0.9, 0.9, 0.04);
	const double DiscHalfHeightCm = 2.0;
	// 人の形の攻撃と倒れる動き（DEC-345）。値は専用のモデル（EvsCreatureVisuals.cpp）と同じ【仮】。
	const float HumanAttackSkipSec = 0.2f;	// 引く動作の途中から流し、当たる瞬間を被害の瞬間に近づける
	const double HumanGoneSec = 1.2;		// 倒れる動きが終わってから片付けるまで
}

TArray<int32> EvsVisual::PickBodies(const TArray<FEvsUnitVisualSample>& Samples, const FVector& Focus, int32 Max)
{
	TArray<int32> Picked;
	Picked.Reserve(Samples.Num());
	for (int32 I = 0; I < Samples.Num(); ++I)
	{
		Picked.Add(I);
	}
	Max = FMath::Max(0, Max);
	if (Picked.Num() > Max)
	{
		TArray<double> DistSq;
		DistSq.Reserve(Samples.Num());
		for (const FEvsUnitVisualSample& Sample : Samples)
		{
			DistSq.Add(FVector::DistSquared2D(Sample.Feet.GetLocation(), Focus));
		}
		Picked.Sort([&Samples, &DistSq](int32 A, int32 B)
		{
			if (Samples[A].bFocused != Samples[B].bFocused)
			{
				return Samples[A].bFocused;
			}
			return DistSq[A] != DistSq[B] ? DistSq[A] < DistSq[B] : A < B;
		});
		Picked.SetNum(Max);
		Picked.Sort();
	}
	return Picked;
}

int32 EvsVisual::PickAttackClip(int32 UnitId, int32 MeleeCount, int32 ClipCount)
{
	return ClipCount > 0 ? static_cast<int32>((static_cast<uint32>(UnitId) + static_cast<uint32>(MeleeCount)) % static_cast<uint32>(ClipCount)) : INDEX_NONE;
}

FVector EvsVisual::AreaShotLocation(const FEvsProjectile& Shot)
{
	if (Shot.FallHeightCm <= 0.f)
	{
		return Shot.Location;
	}
	const double Total = FVector::Dist(Shot.Start, Shot.AimPoint);
	const double Left = Total > 1.0 ? FMath::Clamp(FVector::Dist(Shot.Location, Shot.AimPoint) / Total, 0.0, 1.0) : 0.0;
	return Shot.AimPoint + FVector(0.0, 0.0, Shot.FallHeightCm * Left);
}

AEvsUnitVisualizer::AEvsUnitVisualizer()
{
	// 倒れた者の後始末がある間だけ動かす（EvsCreatureVisuals.cpp）。
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));

	auto MakeMesh = [this](const TCHAR* Name)
	{
		UInstancedStaticMeshComponent* Mesh = CreateDefaultSubobject<UInstancedStaticMeshComponent>(Name);
		Mesh->SetupAttachment(GetRootComponent());
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Mesh->SetCanEverAffectNavigation(false);
		Mesh->SetMobility(EComponentMobility::Movable);
		return Mesh;
	};
	AllyMesh = MakeMesh(TEXT("AllyMesh"));
	EnemyMesh = MakeMesh(TEXT("EnemyMesh"));
	ArrowMesh = MakeMesh(TEXT("ArrowMesh"));
	OrbMesh = MakeMesh(TEXT("OrbMesh"));
	WaterOrbMesh = MakeMesh(TEXT("WaterOrbMesh"));
	EyeShotMesh = MakeMesh(TEXT("EyeShotMesh"));
	EyeShotMesh->SetCastShadow(false);
	ArrowMesh->SetCastShadow(false);
	OrbMesh->SetCastShadow(false);
	WaterOrbMesh->SetCastShadow(false);
}

void AEvsUnitVisualizer::BeginPlay()
{
	Super::BeginPlay();
	UStaticMesh* Cylinder = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (!Cylinder)
	{
		UE_LOG(LogEvsMass, Warning, TEXT("人物の仮の形（円柱）を読めません。人物は表示されません"));
		return;
	}
	AllyMesh->SetStaticMesh(Cylinder);
	// 色だけに頼らない表示：敵は四角（立方体）、味方は丸（円柱）。足元の円盤も、遠くの人物の柱も、陣営ごとに形が違う。
	UStaticMesh* EnemyShape = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	EnemyMesh->SetStaticMesh(EnemyShape ? EnemyShape : Cylinder);
	ArrowMesh->SetStaticMesh(Cylinder);
	if (UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere")))
	{
		OrbMesh->SetStaticMesh(Sphere);
		WaterOrbMesh->SetStaticMesh(Sphere);
		EyeShotMesh->SetStaticMesh(Sphere);
	}
	if (UMaterialInstanceDynamic* EyeWhite = EvsVisual::MakeColorMaterial(this, FLinearColor(1.0f, 1.0f, 0.95f)))
	{
		EyeShotMesh->SetMaterial(0, EyeWhite);
	}
	if (UMaterialInstanceDynamic* Wood = EvsVisual::MakeColorMaterial(this, FLinearColor(0.85f, 0.75f, 0.45f)))
	{
		ArrowMesh->SetMaterial(0, Wood);
	}
	if (UMaterialInstanceDynamic* Fire = EvsVisual::MakeColorMaterial(this, FLinearColor(1.0f, 0.45f, 0.05f)))
	{
		OrbMesh->SetMaterial(0, Fire);
	}
	// 水の属性（フレア・メタフレア。DEC-229 の (8)）の玉は青い光。
	if (UMaterialInstanceDynamic* Water = EvsVisual::MakeColorMaterial(this, FLinearColor(0.10f, 0.45f, 1.0f)))
	{
		WaterOrbMesh->SetMaterial(0, Water);
	}
	AllyModel = EvsVisual::LoadMannequin(false);
	EnemyModel = EvsVisual::LoadMannequin(true);
	IdleAnim = EvsVisual::LoadMannequinAnim(TEXT("Idle"));
	WalkAnim = EvsVisual::LoadMannequinAnim(TEXT("Walk"));
	JogAnim = EvsVisual::LoadMannequinAnim(TEXT("Jog"));
	DodgeAnim = EvsVisual::LoadMannequinAnim(TEXT("Dodge"));
	for (const TCHAR* Name : { TEXT("Attack1"), TEXT("Attack2"), TEXT("Attack3"), TEXT("AttackCharged") })
	{
		if (UAnimSequence* Attack = EvsVisual::LoadMannequinAnim(Name))
		{
			AttackAnims.Add(Attack);
		}
	}
	DeathAnim = EvsVisual::LoadMannequinAnim(TEXT("Death"));
	if (!AllyModel || !EnemyModel)
	{
		UE_LOG(LogEvsMass, Warning, TEXT("マネキンの素材（/Game/Characters/Mannequins）を読めません。人物は陣営の色の円柱で描きます（Tools/setup_mannequin.bat で写せます）"));
	}
	if (UMaterialInstanceDynamic* Blue = EvsVisual::MakeColorMaterial(this, FLinearColor(0.10f, 0.35f, 0.95f)))
	{
		AllyMesh->SetMaterial(0, Blue);
	}
	if (UMaterialInstanceDynamic* Red = EvsVisual::MakeColorMaterial(this, FLinearColor(0.90f, 0.12f, 0.10f)))
	{
		EnemyMesh->SetMaterial(0, Red);
	}
}

void AEvsUnitVisualizer::SetTypedInstances(const TMap<int32, TArray<FEvsTypedVisualSample>>& SamplesByType, const TMap<int32, FEvsTypeVisual>& Visuals, const TSet<int32>& DiedUnitIds)
{
	SetCreatures(SamplesByType, Visuals, DiedUnitIds);
	// この呼び出しに無い種類は消す。
	for (TPair<int32, TObjectPtr<UInstancedStaticMeshComponent>>& Pair : TypeMeshes)
	{
		if (Pair.Value && !SamplesByType.Contains(Pair.Key) && Pair.Value->GetInstanceCount() > 0)
		{
			Pair.Value->ClearInstances();
		}
	}
	for (const TPair<int32, TArray<FEvsTypedVisualSample>>& Pair : SamplesByType)
	{
		const FEvsTypeVisual* Visual = Visuals.Find(Pair.Key);
		if (!Visual || CreatureModels.FindRef(Pair.Key).Asset)	// 専用のモデルで描いた種類は除く
		{
			continue;
		}
		TObjectPtr<UInstancedStaticMeshComponent>& Mesh = TypeMeshes.FindOrAdd(Pair.Key);
		if (!Mesh)
		{
			static const TCHAR* Paths[] = { TEXT("/Engine/BasicShapes/Cube.Cube"), TEXT("/Engine/BasicShapes/Sphere.Sphere"), TEXT("/Engine/BasicShapes/Cylinder.Cylinder"), TEXT("/Engine/BasicShapes/Cone.Cone") };
			Mesh = NewObject<UInstancedStaticMeshComponent>(this);
			Mesh->SetupAttachment(GetRootComponent());
			Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Mesh->SetCanEverAffectNavigation(false);
			Mesh->SetMobility(EComponentMobility::Movable);
			Mesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, Paths[static_cast<int32>(Visual->Shape)]));
			if (UMaterialInstanceDynamic* Material = EvsVisual::MakeColorMaterial(this, Visual->Color))
			{
				Mesh->SetMaterial(0, Material);
			}
			Mesh->RegisterComponent();
		}
		// 基本の形は 1m の大きさで中心が原点。足元に底を合わせる。
		Scratch.Reset(Pair.Value.Num());
		for (const FEvsTypedVisualSample& Sample : Pair.Value)
		{
			const FTransform& Feet = Sample.Feet;
			Scratch.Add(FTransform(Feet.GetRotation(), Feet.GetLocation() + FVector(0.0, 0.0, 50.0 * Visual->Scale), FVector(Visual->Scale)));
		}
		if (Mesh->GetInstanceCount() != Scratch.Num())
		{
			Mesh->ClearInstances();
			Mesh->AddInstances(Scratch, false, true);
		}
		else if (Scratch.Num() > 0)
		{
			Mesh->BatchUpdateInstancesTransforms(0, Scratch, true, true, false);
		}
	}
}

int32 AEvsUnitVisualizer::GetTypedInstanceCount(int32 TypeIndex) const
{
	const TObjectPtr<UInstancedStaticMeshComponent>* Mesh = TypeMeshes.Find(TypeIndex);
	return (Mesh && *Mesh) ? (*Mesh)->GetInstanceCount() : 0;
}

void AEvsUnitVisualizer::SetInstances(EEvsTeam Team, const TArray<FEvsUnitVisualSample>& Samples, const TSet<int32>& DiedUnitIds)
{
	UInstancedStaticMeshComponent* Mesh = (Team == EEvsTeam::Ally) ? AllyMesh : EnemyMesh;
	if (!Mesh)
	{
		return;
	}
	const bool bModels = AllyModel && EnemyModel;
	// 号令で指された敵と、主人公（いなければ原点）に近い人を、合わせて MaxBodiesPerTeam 人まで選ぶ。倒れて残っている体も、この数に入れる。
	TArray<int32> Nearest;
	if (bModels)
	{
		FVector Focus = FVector::ZeroVector;
		if (const UWorld* World = GetWorld())
		{
			if (const APlayerController* PC = World->GetFirstPlayerController())
			{
				if (const APawn* Pawn = PC->GetPawn())
				{
					Focus = Pawn->GetActorLocation();
				}
			}
		}
		BeginFalls(Team, DiedUnitIds);
		Nearest = EvsVisual::PickBodies(Samples, Focus, MaxBodiesPerTeam - GetHumanCount(Team, true));
	}
	Scratch.Reset(Samples.Num());
	int32 NearCursor = 0;
	for (int32 I = 0; I < Samples.Num(); ++I)
	{
		const FTransform& Feet = Samples[I].Feet;
		const bool bHasBody = NearCursor < Nearest.Num() && Nearest[NearCursor] == I;
		NearCursor += bHasBody ? 1 : 0;
		// マネキンで描く人は足元の円盤、それ以外は人の大きさの円柱。
		FTransform Body = bHasBody
			? FTransform(Feet.GetRotation(), Feet.GetLocation() + FVector(0.0, 0.0, DiscHalfHeightCm), DiscScale)
			: FTransform(Feet.GetRotation(), Feet.GetLocation() + FVector(0.0, 0.0, BodyHalfHeightCm), BodyScale);
		Scratch.Add(Body);
	}
	if (bModels)
	{
		UpdateBodies(Team, Samples, Nearest);
	}
	if (Mesh->GetInstanceCount() != Scratch.Num())
	{
		Mesh->ClearInstances();
		if (Scratch.Num() > 0)
		{
			Mesh->AddInstances(Scratch, false, true);
		}
	}
	else if (Scratch.Num() > 0)
	{
		Mesh->BatchUpdateInstancesTransforms(0, Scratch, true, true, false);
	}
}

void AEvsUnitVisualizer::SetProjectiles(const TArray<FEvsProjectile>& Projectiles)
{
	TArray<FTransform> Arrows;
	TArray<FTransform> Orbs;
	TArray<FTransform> WaterOrbs;
	TArray<FTransform> EyeShots;
	for (const FEvsProjectile& Shot : Projectiles)
	{
		if (Shot.bArea)
		{
			// 玉の色は属性で決める（水は青、それ以外は橙）。
			(Shot.Area.Element == EEvsElement::Water ? WaterOrbs : Orbs).Add(FTransform(FQuat::Identity, EvsVisual::AreaShotLocation(Shot), FVector(0.45)));
		}
		else if (Shot.bEyeShot)
		{
			EyeShots.Add(FTransform(FQuat::Identity, Shot.Location, FVector(0.3)));	// 直径 30cm の白い玉
		}
		else
		{
			// 円柱（高さ 100cm、縦が Z）を、進む向きへ倒して細長くする（長さ 80cm・太さ 5cm）。
			const FQuat Facing = FRotationMatrix::MakeFromZ(Shot.Direction.GetSafeNormal()).ToQuat();
			Arrows.Add(FTransform(Facing, Shot.Location, FVector(0.05, 0.05, 0.8)));
		}
	}
	auto Apply = [](UInstancedStaticMeshComponent* Mesh, const TArray<FTransform>& Transforms)
	{
		if (!Mesh || !Mesh->GetStaticMesh())
		{
			return;
		}
		if (Mesh->GetInstanceCount() != Transforms.Num())
		{
			Mesh->ClearInstances();
			if (Transforms.Num() > 0)
			{
				Mesh->AddInstances(Transforms, false, true);
			}
		}
		else if (Transforms.Num() > 0)
		{
			Mesh->BatchUpdateInstancesTransforms(0, Transforms, true, true, false);
		}
	};
	Apply(ArrowMesh, Arrows);
	Apply(OrbMesh, Orbs);
	Apply(WaterOrbMesh, WaterOrbs);
	Apply(EyeShotMesh, EyeShots);
}

int32 AEvsUnitVisualizer::GetProjectileInstanceCount() const
{
	return (ArrowMesh ? ArrowMesh->GetInstanceCount() : 0) + (OrbMesh ? OrbMesh->GetInstanceCount() : 0) + (WaterOrbMesh ? WaterOrbMesh->GetInstanceCount() : 0) + (EyeShotMesh ? EyeShotMesh->GetInstanceCount() : 0);
}

void AEvsUnitVisualizer::SetStatusMarks(const TArray<FEvsStatusMark>& Marks)
{
	// 色ごとに 1 つの ISM（球）。1 回の描画で全員分の印を出す。使わない色の ISM は空にする。
	TMap<EEvsStatusKind, TArray<FTransform>> ByKind;
	for (const FEvsStatusMark& Mark : Marks)
	{
		ByKind.FindOrAdd(Mark.Kind).Add(FTransform(FQuat::Identity, Mark.Location, FVector(StatusMarkScale)));
	}
	for (TPair<EEvsStatusKind, TArray<FTransform>>& Pair : ByKind)
	{
		TObjectPtr<UInstancedStaticMeshComponent>& Mesh = StatusMeshes.FindOrAdd(Pair.Key);
		if (!Mesh)
		{
			// 色だけに頼らない表示：状態ごとに形も違える（毒＝円錐・ストップ＝立方体・攻撃が上がる＝円柱・前ぶれ＝球）。
			static const TCHAR* ShapePaths[] = {
				TEXT("/Engine/BasicShapes/Sphere.Sphere"), TEXT("/Engine/BasicShapes/Cube.Cube"),
				TEXT("/Engine/BasicShapes/Cylinder.Cylinder"), TEXT("/Engine/BasicShapes/Cone.Cone") };
			UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, ShapePaths[static_cast<int32>(EvsStatusMark::ShapeOf(Pair.Key))]);
			if (!Sphere)
			{
				continue;
			}
			Mesh = NewObject<UInstancedStaticMeshComponent>(this);
			Mesh->SetupAttachment(GetRootComponent());
			Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Mesh->SetCanEverAffectNavigation(false);
			Mesh->SetMobility(EComponentMobility::Movable);
			Mesh->SetCastShadow(false);
			Mesh->SetStaticMesh(Sphere);
			if (UMaterialInstanceDynamic* Material = EvsVisual::MakeColorMaterial(this, EvsStatusMark::ColorOf(Pair.Key)))
			{
				Mesh->SetMaterial(0, Material);
			}
			Mesh->RegisterComponent();
		}
		if (Mesh->GetInstanceCount() != Pair.Value.Num())
		{
			Mesh->ClearInstances();
			Mesh->AddInstances(Pair.Value, false, true);
		}
		else
		{
			Mesh->BatchUpdateInstancesTransforms(0, Pair.Value, true, true, false);
		}
	}
	for (TPair<EEvsStatusKind, TObjectPtr<UInstancedStaticMeshComponent>>& Pair : StatusMeshes)
	{
		if (Pair.Value && !ByKind.Contains(Pair.Key) && Pair.Value->GetInstanceCount() > 0)
		{
			Pair.Value->ClearInstances();
		}
	}
}

int32 AEvsUnitVisualizer::GetStatusMarkInstanceCount() const
{
	int32 Count = 0;
	for (const TPair<EEvsStatusKind, TObjectPtr<UInstancedStaticMeshComponent>>& Pair : StatusMeshes)
	{
		Count += Pair.Value ? Pair.Value->GetInstanceCount() : 0;
	}
	return Count;
}

int32 AEvsUnitVisualizer::GetInstanceCount(EEvsTeam Team) const
{
	const UInstancedStaticMeshComponent* Mesh = (Team == EEvsTeam::Ally) ? AllyMesh : EnemyMesh;
	return Mesh ? Mesh->GetInstanceCount() : 0;
}

void AEvsUnitVisualizer::UpdateBodies(EEvsTeam Team, const TArray<FEvsUnitVisualSample>& Samples, const TArray<int32>& Nearest)
{
	const bool bAlly = Team == EEvsTeam::Ally;
	TArray<TObjectPtr<USkeletalMeshComponent>>& Bodies = bAlly ? AllyBodies : EnemyBodies;
	TArray<double>& DodgeUntil = bAlly ? AllyDodgeUntil : EnemyDodgeUntil;
	TArray<FHuman>& Humans = bAlly ? AllyHumans : EnemyHumans;
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	USkeletalMesh* Model = bAlly ? AllyModel : EnemyModel;
	auto Play = [](USkeletalMeshComponent* Body, UAnimSequence* Anim, bool bLoop, FHuman& Human)
	{
		UEvsBlendAnimInstance::PlayMotion(*Body, *Anim, bLoop, !Human.bFresh);
		Human.bFresh = false;
	};
	// 前から描いている人は、同じ部品のままにする（途中の動きを引き継ぐ）。SampleOf：部品ごとの、描く人の番号（Samples の添字）。
	TMap<int32, int32> Waiting;	// 人物の番号 → Samples の添字
	for (const int32 Index : Nearest)
	{
		if (Samples[Index].UnitId != INDEX_NONE)
		{
			Waiting.Add(Samples[Index].UnitId, Index);
		}
	}
	TArray<int32> SampleOf;
	SampleOf.Init(INDEX_NONE, Bodies.Num());
	TSet<int32> Placed;
	for (int32 K = 0; K < Bodies.Num(); ++K)
	{
		if (Humans[K].GoneAt > 0.0)
		{
			continue;
		}
		if (const int32* Index = Humans[K].UnitId != INDEX_NONE ? Waiting.Find(Humans[K].UnitId) : nullptr)
		{
			SampleOf[K] = *Index;
			Placed.Add(*Index);
			continue;
		}
		Humans[K] = FHuman();
	}
	// 部品は最大 MaxBodiesPerTeam 個まで作って使い回す（毎フレーム作ったり消したりしない）。余った部品は隠す。
	int32 FreeCursor = 0;
	for (const int32 Index : Nearest)
	{
		if (Placed.Contains(Index))
		{
			continue;
		}
		while (FreeCursor < Bodies.Num() && (Humans[FreeCursor].GoneAt > 0.0 || SampleOf[FreeCursor] != INDEX_NONE))
		{
			++FreeCursor;
		}
		if (FreeCursor < Bodies.Num())
		{
			// 新しい人に替わる部品は、前の人のよける動きも姿勢（FHuman::bFresh）も引き継がない。
			Humans[FreeCursor].UnitId = Samples[Index].UnitId;
			SampleOf[FreeCursor] = Index;
			DodgeUntil[FreeCursor] = -1.0;
			continue;
		}
		USkeletalMeshComponent* Body = NewObject<USkeletalMeshComponent>(this);
		Body->SetupAttachment(GetRootComponent());
		Body->SetSkeletalMesh(Model);
		Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Body->KinematicBonesUpdateType = EKinematicBonesUpdateToPhysics::SkipAllBones;	// 見た目だけなので、骨を物理へ写さない（エディターでは当たりなしでも物理の体ができ、毎コマの写しが重い）
		Body->SetCanEverAffectNavigation(false);
		Body->SetMobility(EComponentMobility::Movable);
		Body->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
		Body->bEnableUpdateRateOptimizations = true;	// 遠くの人物はアニメーションの更新を間引く
		UEvsBlendAnimInstance::Install(*Body);
		Body->RegisterComponent();
		Bodies.Add(Body);
		DodgeUntil.Add(-1.0);
		Humans.AddDefaulted_GetRef().UnitId = Samples[Index].UnitId;
		SampleOf.Add(Index);
	}
	for (int32 K = 0; K < Bodies.Num(); ++K)
	{
		USkeletalMeshComponent* Body = Bodies[K];
		if (Humans[K].GoneAt > 0.0)
		{
			continue;	// 倒れる動きの途中。倒れた所に残す
		}
		if (SampleOf[K] == INDEX_NONE)
		{
			if (Body->IsVisible())
			{
				Body->SetVisibility(false);
			}
			DodgeUntil[K] = -1.0;
			continue;
		}
		if (!Body->IsVisible())
		{
			Body->SetVisibility(true);
		}
		const FEvsUnitVisualSample& Sample = Samples[SampleOf[K]];
		const FTransform& T = Sample.Feet;
		const FVector Feet = T.GetLocation();
		// モデルの正面は +Y なので、人物の向き（+X）へ合わせて -90 度回す。
		const FRotator Facing = T.GetRotation().Rotator() + FRotator(0.0, -90.0, 0.0);
		Body->SetWorldLocationAndRotation(Feet, Facing);
		// 近くの攻撃を出した人は、攻撃の動きを流す（DEC-345）。被害は動きを待たない。途中から描き始めた人は、進んだ所から流す。
		const int32 Clip = Sample.LastMeleeTime >= 0.0 ? EvsVisual::PickAttackClip(Sample.UnitId, Sample.MeleeCount, AttackAnims.Num()) : INDEX_NONE;
		if (UAnimSequence* Attack = Clip != INDEX_NONE ? AttackAnims[Clip].Get() : nullptr; Attack && Now < Sample.LastMeleeTime + Attack->GetPlayLength() - HumanAttackSkipSec)
		{
			if (Humans[K].PlayedMelee != Sample.LastMeleeTime)
			{
				Play(Body, Attack, false, Humans[K]);
				Body->SetPosition(HumanAttackSkipSec + static_cast<float>(Now - Sample.LastMeleeTime), false);
				Humans[K].PlayedMelee = Sample.LastMeleeTime;
			}
			DodgeUntil[K] = -1.0;
			continue;
		}
		// 攻撃をよけた人（DEC-213）は、よける動きを少しの間流す。その間は歩き・待機に戻さない。
		const bool bDodging = DodgeAnim && DodgeLocations.ContainsByPredicate([&Feet](const FVector& D) { return FVector::DistSquared2D(D, Feet) < 25.0; });
		if (bDodging && Now >= DodgeUntil[K])
		{
			Play(Body, DodgeAnim, false, Humans[K]);
			DodgeUntil[K] = Now + EvsCombat::DodgeShowSec;
		}
		if (Now < DodgeUntil[K])
		{
			continue;
		}
		DodgeUntil[K] = -1.0;
		const FName Motion(EvsVisual::PickLocomotionAnim(Sample.SpeedCmPerSec));
		static const FName Walk(TEXT("Walk"));
		static const FName Jog(TEXT("Jog"));
		UAnimSequence* Anim = IdleAnim;
		if (Motion == Jog && JogAnim)
		{
			Anim = JogAnim;
		}
		else if ((Motion == Walk || Motion == Jog) && WalkAnim)
		{
			Anim = WalkAnim;
		}
		const UAnimSingleNodeInstance* Single = Body->GetSingleNodeInstance();
		if (Anim && (Humans[K].bFresh || !Single || Single->GetAnimationAsset() != Anim))
		{
			Play(Body, Anim, true, Humans[K]);
		}
	}
}

void AEvsUnitVisualizer::BeginFalls(EEvsTeam Team, const TSet<int32>& DiedUnitIds)
{
	if (DiedUnitIds.IsEmpty() || !DeathAnim)
	{
		return;	// 動きを読めなければ、今までどおりすぐに消える
	}
	const bool bAlly = Team == EEvsTeam::Ally;
	TArray<TObjectPtr<USkeletalMeshComponent>>& Bodies = bAlly ? AllyBodies : EnemyBodies;
	TArray<FHuman>& Humans = bAlly ? AllyHumans : EnemyHumans;
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	for (int32 K = 0; K < Humans.Num(); ++K)
	{
		if (Humans[K].UnitId == INDEX_NONE || Humans[K].GoneAt > 0.0 || !DiedUnitIds.Contains(Humans[K].UnitId))
		{
			continue;
		}
		if (GetHumanCount(Team, true) >= MaxFallenPerTeam)
		{
			int32 First = INDEX_NONE;
			for (int32 Other = 0; Other < Humans.Num(); ++Other)
			{
				if (Humans[Other].GoneAt > 0.0 && (First == INDEX_NONE || Humans[Other].GoneAt < Humans[First].GoneAt))
				{
					First = Other;
				}
			}
			Bodies[First]->SetVisibility(false);
			Humans[First] = FHuman();
		}
		UEvsBlendAnimInstance::PlayMotion(*Bodies[K], *DeathAnim, false, !Humans[K].bFresh);
		(bAlly ? AllyDodgeUntil : EnemyDodgeUntil)[K] = -1.0;
		Humans[K].GoneAt = Now + DeathAnim->GetPlayLength() + HumanGoneSec;
		SetActorTickEnabled(true);
	}
}

bool AEvsUnitVisualizer::ClearFallen(EEvsTeam Team, double Now)
{
	const bool bAlly = Team == EEvsTeam::Ally;
	TArray<TObjectPtr<USkeletalMeshComponent>>& Bodies = bAlly ? AllyBodies : EnemyBodies;
	TArray<FHuman>& Humans = bAlly ? AllyHumans : EnemyHumans;
	bool bAny = false;
	for (int32 K = 0; K < Humans.Num(); ++K)
	{
		if (Humans[K].GoneAt <= 0.0)
		{
			continue;
		}
		if (Now >= Humans[K].GoneAt)
		{
			Bodies[K]->SetVisibility(false);
			Humans[K] = FHuman();
			continue;
		}
		bAny = true;
	}
	return bAny;
}

int32 AEvsUnitVisualizer::GetHumanCount(EEvsTeam Team, bool bFallen) const
{
	int32 Count = 0;
	for (const FHuman& Human : Team == EEvsTeam::Ally ? AllyHumans : EnemyHumans)
	{
		Count += (Human.UnitId != INDEX_NONE && (Human.GoneAt > 0.0) == bFallen) ? 1 : 0;
	}
	return Count;
}

const USkeletalMeshComponent* AEvsUnitVisualizer::FindHuman(int32 UnitId) const
{
	if (UnitId == INDEX_NONE)
	{
		return nullptr;
	}
	for (const bool bAlly : { true, false })
	{
		const int32 K = (bAlly ? AllyHumans : EnemyHumans).IndexOfByPredicate([UnitId](const FHuman& Human) { return Human.UnitId == UnitId; });
		if (K != INDEX_NONE)
		{
			return (bAlly ? AllyBodies : EnemyBodies)[K];
		}
	}
	return nullptr;
}
