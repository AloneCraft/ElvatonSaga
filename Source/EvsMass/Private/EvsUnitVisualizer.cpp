#include "EvsUnitVisualizer.h"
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
	// これより速く動いていれば歩くアニメーション（1 回の更新で 2cm 以上）。
	const double WalkThresholdCm = 2.0;
}

AEvsUnitVisualizer::AEvsUnitVisualizer()
{
	PrimaryActorTick.bCanEverTick = false;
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
	ArrowMesh->SetCastShadow(false);
	OrbMesh->SetCastShadow(false);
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
	EnemyMesh->SetStaticMesh(Cylinder);
	ArrowMesh->SetStaticMesh(Cylinder);
	if (UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere")))
	{
		OrbMesh->SetStaticMesh(Sphere);
	}
	if (UMaterialInstanceDynamic* Wood = EvsVisual::MakeColorMaterial(this, FLinearColor(0.85f, 0.75f, 0.45f)))
	{
		ArrowMesh->SetMaterial(0, Wood);
	}
	if (UMaterialInstanceDynamic* Fire = EvsVisual::MakeColorMaterial(this, FLinearColor(1.0f, 0.45f, 0.05f)))
	{
		OrbMesh->SetMaterial(0, Fire);
	}
	AllyModel = EvsVisual::LoadMannequin(false);
	EnemyModel = EvsVisual::LoadMannequin(true);
	IdleAnim = EvsVisual::LoadMannequinAnim(TEXT("Idle"));
	WalkAnim = EvsVisual::LoadMannequinAnim(TEXT("Walk"));
	DodgeAnim = EvsVisual::LoadMannequinAnim(TEXT("Dodge"));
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

void AEvsUnitVisualizer::SetTypedInstances(const TMap<int32, TArray<FTransform>>& FeetByType, const TMap<int32, FEvsTypeVisual>& Visuals)
{
	// この呼び出しに無い種類は消す。
	for (TPair<int32, TObjectPtr<UInstancedStaticMeshComponent>>& Pair : TypeMeshes)
	{
		if (Pair.Value && !FeetByType.Contains(Pair.Key) && Pair.Value->GetInstanceCount() > 0)
		{
			Pair.Value->ClearInstances();
		}
	}
	for (const TPair<int32, TArray<FTransform>>& Pair : FeetByType)
	{
		const FEvsTypeVisual* Visual = Visuals.Find(Pair.Key);
		if (!Visual)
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
		for (const FTransform& Feet : Pair.Value)
		{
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

void AEvsUnitVisualizer::SetInstances(EEvsTeam Team, const TArray<FTransform>& FeetTransforms)
{
	UInstancedStaticMeshComponent* Mesh = (Team == EEvsTeam::Ally) ? AllyMesh : EnemyMesh;
	if (!Mesh)
	{
		return;
	}
	const bool bModels = AllyModel && EnemyModel;
	// 主人公（いなければ原点）に近い順に MaxBodiesPerTeam 人を選ぶ。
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
		TArray<TPair<double, int32>> ByDistance;
		ByDistance.Reserve(FeetTransforms.Num());
		for (int32 I = 0; I < FeetTransforms.Num(); ++I)
		{
			ByDistance.Add({ FVector::DistSquared2D(FeetTransforms[I].GetLocation(), Focus), I });
		}
		const int32 Count = FMath::Min(MaxBodiesPerTeam, ByDistance.Num());
		if (Count < ByDistance.Num())
		{
			ByDistance.Sort([](const TPair<double, int32>& A, const TPair<double, int32>& B) { return A.Key != B.Key ? A.Key < B.Key : A.Value < B.Value; });
		}
		for (int32 K = 0; K < Count; ++K)
		{
			Nearest.Add(ByDistance[K].Value);
		}
		Nearest.Sort();
	}
	Scratch.Reset(FeetTransforms.Num());
	int32 NearCursor = 0;
	for (int32 I = 0; I < FeetTransforms.Num(); ++I)
	{
		const FTransform& Feet = FeetTransforms[I];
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
		UpdateBodies(Team, FeetTransforms, Nearest);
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
	for (const FEvsProjectile& Shot : Projectiles)
	{
		if (Shot.bArea)
		{
			Orbs.Add(FTransform(FQuat::Identity, Shot.Location, FVector(0.45)));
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
}

int32 AEvsUnitVisualizer::GetProjectileInstanceCount() const
{
	return (ArrowMesh ? ArrowMesh->GetInstanceCount() : 0) + (OrbMesh ? OrbMesh->GetInstanceCount() : 0);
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
			UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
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

void AEvsUnitVisualizer::UpdateBodies(EEvsTeam Team, const TArray<FTransform>& FeetTransforms, const TArray<int32>& Nearest)
{
	const bool bAlly = Team == EEvsTeam::Ally;
	TArray<TObjectPtr<USkeletalMeshComponent>>& Bodies = bAlly ? AllyBodies : EnemyBodies;
	TArray<FVector>& Last = bAlly ? AllyLast : EnemyLast;
	TArray<bool>& Walking = bAlly ? AllyWalking : EnemyWalking;
	TArray<double>& DodgeUntil = bAlly ? AllyDodgeUntil : EnemyDodgeUntil;
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	USkeletalMesh* Model = bAlly ? AllyModel : EnemyModel;
	// 部品は最大 MaxBodiesPerTeam 個まで作って使い回す（毎フレーム作ったり消したりしない）。余った部品は隠す。
	while (Bodies.Num() < Nearest.Num())
	{
		USkeletalMeshComponent* Body = NewObject<USkeletalMeshComponent>(this);
		Body->SetupAttachment(GetRootComponent());
		Body->SetSkeletalMesh(Model);
		Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Body->SetCanEverAffectNavigation(false);
		Body->SetMobility(EComponentMobility::Movable);
		Body->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
		Body->bEnableUpdateRateOptimizations = true;	// 遠くの人物はアニメーションの更新を間引く
		Body->RegisterComponent();
		if (IdleAnim)
		{
			Body->PlayAnimation(IdleAnim, true);
		}
		Bodies.Add(Body);
		Last.Add(FVector::ZeroVector);
		Walking.Add(false);
		DodgeUntil.Add(-1.0);
	}
	for (int32 K = 0; K < Bodies.Num(); ++K)
	{
		USkeletalMeshComponent* Body = Bodies[K];
		if (!Nearest.IsValidIndex(K))
		{
			if (Body->IsVisible())
			{
				Body->SetVisibility(false);
			}
			Last[K] = FVector::ZeroVector;
			continue;
		}
		if (!Body->IsVisible())
		{
			Body->SetVisibility(true);
		}
		const FTransform& T = FeetTransforms[Nearest[K]];
		const FVector Feet = T.GetLocation();
		// モデルの正面は +Y なので、人物の向き（+X）へ合わせて -90 度回す。
		const FRotator Facing = T.GetRotation().Rotator() + FRotator(0.0, -90.0, 0.0);
		Body->SetWorldLocationAndRotation(Feet, Facing);
		// 部品の受け持ちが別の人へ移ったとき（前の位置から大きく離れた）は、歩いたとはみなさない。
		const double Moved = FVector::Dist2D(Feet, Last[K]);
		const bool bWalk = !Last[K].IsZero() && Moved > WalkThresholdCm && Moved < 300.0;
		// 攻撃をよけた人（DEC-213）は、よける動きを少しの間流す。その間は歩き・待機に戻さない。
		const bool bDodging = DodgeAnim && DodgeLocations.ContainsByPredicate([&Feet](const FVector& D) { return FVector::DistSquared2D(D, Feet) < 25.0; });
		if (bDodging && Now >= DodgeUntil[K])
		{
			Body->PlayAnimation(DodgeAnim, false);
			DodgeUntil[K] = Now + EvsCombat::DodgeShowSec;
		}
		if (Now < DodgeUntil[K])
		{
			Last[K] = Feet;
			continue;
		}
		if (DodgeUntil[K] >= 0.0)
		{
			DodgeUntil[K] = -1.0;
			Walking[K] = !bWalk;	// 流し終えたら、いまの速さに合う動きへ戻す
		}
		if (bWalk != Walking[K])
		{
			if (UAnimSequence* Anim = bWalk ? WalkAnim : IdleAnim)
			{
				Body->PlayAnimation(Anim, true);
			}
			Walking[K] = bWalk;
		}
		Last[K] = Feet;
	}
}
