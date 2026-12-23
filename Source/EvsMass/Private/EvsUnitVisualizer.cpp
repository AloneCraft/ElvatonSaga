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

void AEvsUnitVisualizer::SetInstances(EEvsTeam Team, const TArray<FEvsUnitVisualSample>& Samples)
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
		ByDistance.Reserve(Samples.Num());
		for (int32 I = 0; I < Samples.Num(); ++I)
		{
			ByDistance.Add({ FVector::DistSquared2D(Samples[I].Feet.GetLocation(), Focus), I });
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
			(Shot.Area.Element == EEvsElement::Water ? WaterOrbs : Orbs).Add(FTransform(FQuat::Identity, Shot.Location, FVector(0.45)));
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
	TArray<FPlayNote>& Notes = bAlly ? AllyNotes : EnemyNotes;
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	USkeletalMesh* Model = bAlly ? AllyModel : EnemyModel;
	// 診断（進捗管理 U16。歩きの動きの根の動きの取り出しで、前の位置が長さを超える確かめの失敗）：
	// 動きを替えた直後は再生位置が 0 のはず。替えた次の更新で 0.25 秒を超えていれば、別の動きの位置が持ち越されたとみて記録する。
	auto PlayLogged = [](USkeletalMeshComponent* Body, UAnimSequence* Anim, bool bLoop, FPlayNote& Note)
	{
		const UAnimSingleNodeInstance* Before = Body->GetSingleNodeInstance();
		Note.PreviousAssetName = (Before && Before->GetAnimationAsset()) ? Before->GetAnimationAsset()->GetFName() : NAME_None;
		Note.bParallelAtCall = Body->IsRunningParallelEvaluation();
		Body->PlayAnimation(Anim, bLoop);
		Note.bPending = true;
		Note.AssetName = Anim->GetFName();
		Note.Frame = GFrameCounter;
		if (const UAnimSingleNodeInstance* After = Body->GetSingleNodeInstance())
		{
			const float Time = After->GetCurrentTime();
			if (Time > 0.001f)
			{
				UE_LOG(LogEvsMass, Display, TEXT("【診断 U16】動きを替えた直後の再生位置が 0 でない：%s → %s・位置 %.2f 秒・並行評価中 %d"),
					*Note.PreviousAssetName.ToString(), *Note.AssetName.ToString(), Time, Note.bParallelAtCall ? 1 : 0);
			}
		}
	};
	auto CheckPlayed = [](USkeletalMeshComponent* Body, FPlayNote& Note, double Now)
	{
		if (!Note.bPending)
		{
			return;
		}
		Note.bPending = false;
		const UAnimSingleNodeInstance* Single = Body->GetSingleNodeInstance();
		const UAnimSequence* Seq = Single ? Cast<UAnimSequence>(Single->GetAnimationAsset()) : nullptr;
		if (!Seq)
		{
			return;
		}
		const float Time = Single->GetCurrentTime();
		if (Time > 0.25f)
		{
			UE_LOG(LogEvsMass, Display, TEXT("【診断 U16】替えて %llu フレーム後の再生位置が大きい：%s → %s・位置 %.2f 秒（長さ %.2f 秒）・替えたとき並行評価中 %d・世界の時刻 %.2f"),
				GFrameCounter - Note.Frame, *Note.PreviousAssetName.ToString(), *Note.AssetName.ToString(), Time, Seq->GetPlayLength(), Note.bParallelAtCall ? 1 : 0, Now);
		}
	};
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
		DodgeUntil.Add(-1.0);
		Notes.AddDefaulted();
	}
	for (int32 K = 0; K < Bodies.Num(); ++K)
	{
		USkeletalMeshComponent* Body = Bodies[K];
		CheckPlayed(Body, Notes[K], Now);
		if (!Nearest.IsValidIndex(K))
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
		const FEvsUnitVisualSample& Sample = Samples[Nearest[K]];
		const FTransform& T = Sample.Feet;
		const FVector Feet = T.GetLocation();
		// モデルの正面は +Y なので、人物の向き（+X）へ合わせて -90 度回す。
		const FRotator Facing = T.GetRotation().Rotator() + FRotator(0.0, -90.0, 0.0);
		Body->SetWorldLocationAndRotation(Feet, Facing);
		// 攻撃をよけた人（DEC-213）は、よける動きを少しの間流す。その間は歩き・待機に戻さない。
		const bool bDodging = DodgeAnim && DodgeLocations.ContainsByPredicate([&Feet](const FVector& D) { return FVector::DistSquared2D(D, Feet) < 25.0; });
		if (bDodging && Now >= DodgeUntil[K])
		{
			PlayLogged(Body, DodgeAnim, false, Notes[K]);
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
		if (Anim && (!Single || Single->GetAnimationAsset() != Anim))
		{
			PlayLogged(Body, Anim, true, Notes[K]);
		}
	}
}
