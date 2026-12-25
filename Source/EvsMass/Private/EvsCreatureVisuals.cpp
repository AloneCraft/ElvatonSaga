// 専用のモデルを持つ種類の人物を、1 体ずつ描く（AEvsUnitVisualizer の一部。DEC-391）。
// 骨付きモデル（エルダなど）は待機・移動・攻撃・食らい・倒れるの動きを、0.2 秒でつないで流す（EvsBlendAnimInstance.h）。Niagara（イド）は、揺れ・突進・怒りの光・消え方をここで決める。
// 骨付きモデルの隣に NS_名前 があれば（フレイア）、body の骨に付けて、同じ値（Fury・Hurt・Fade）を渡す。
#include "EvsUnitVisualizer.h"
#include "EvsBlendAnimInstance.h"
#include "EvsCombatMath.h"
#include "EvsUnitSubsystem.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "Misc/PackageName.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "ReferenceSkeleton.h"

namespace
{
	// 攻撃の動きは、当たる瞬間が被害の瞬間に近づくよう、引く動作の途中から流す。
	const float AttackSkipSec = 0.2f;
	const double AttackGuardSec = 0.3;	// 攻撃を流し始めてからこの間（当たる瞬間まで）は、食らいで中断しない
	const float WalkSpeedCm = 30.f;		// この速さから移動の動きにする
	// Niagara の動き。長さは大きさ 1 のときの cm。
	const double LungeSec = 0.55;
	const double LungeCm = 55.0;
	const double BobCm = 7.0;
	const double FadeSec = 0.7;			// 倒れてから目と口が消えるまで
	const double EffectGoneSec = 3.0;	// 倒れてから残りの煙が消えるまで
	const double BodyGoneSec = 1.2;		// 倒れる動きが終わってから片付けるまで
	const double EffectHurtSec = 0.5;	// 食らいで煙が散ってから、顔に戻るまで
	const double EffectHurtPeakSec = 0.07;
	const double KnockCm = 34.0;
	const double KnockPitchDeg = 16.0;
	const FName FuryName(TEXT("Fury"));
	const FName HurtName(TEXT("Hurt"));
	const FName FadeName(TEXT("Fade"));
	const FName ChargeName(TEXT("Charge"));	// 荷電粒子砲の溜め 0→1（撃つと 0 へ）
	const FName BeamName(TEXT("Beam"));		// 荷電粒子砲の光線の強さ 0〜1

	// 食らいの長さ。Niagara は動きの素材を持たないので、ここで決めた長さを使う。食らいの動きが無い骨付きモデルは 0。
	double HurtSec(const FEvsCreatureModel& Model)
	{
		return Model.Hurt ? Model.Hurt->GetPlayLength() : Cast<UNiagaraSystem>(Model.Asset) ? EffectHurtSec : 0.0;
	}

	// 体に付ける Niagara は、モデルと同じ原点・向きで作ってある。body の骨に付けたときも同じ所へ重なるよう、骨の初めの姿勢の逆を掛ける。
	void AttachToBody(UNiagaraComponent& Effect, USkeletalMeshComponent& Skinned)
	{
		const FName Bone(TEXT("body"));
		const FReferenceSkeleton& Skeleton = Skinned.GetSkeletalMeshAsset()->GetRefSkeleton();
		FTransform Rest = FTransform::Identity;
		const int32 Found = Skeleton.FindBoneIndex(Bone);
		for (int32 Index = Found; Index != INDEX_NONE; Index = Skeleton.GetParentIndex(Index))
		{
			Rest = Rest * Skeleton.GetRefBonePose()[Index];
		}
		Effect.SetupAttachment(&Skinned, Found == INDEX_NONE ? NAME_None : Bone);
		Effect.SetRelativeTransform(Rest.Inverse());
	}

	void DestroyBody(FEvsCreatureBody& Body)
	{
		if (Body.Effect && Body.Effect != Body.Component)
		{
			Body.Effect->DestroyComponent();
		}
		if (Body.Component)
		{
			Body.Component->DestroyComponent();
		}
	}
}

FString EvsVisual::CreatureEffectPath(const FString& ModelPath)
{
	// …/Freya/Meshes/SK_Freya → …/Freya/NS_Freya
	FString Root, Asset;
	return ModelPath.Split(TEXT("/Meshes/SK_"), &Root, &Asset, ESearchCase::CaseSensitive, ESearchDir::FromEnd) ? FString::Printf(TEXT("%s/NS_%s"), *Root, *Asset) : FString();
}

FString EvsVisual::CreatureClipPath(const FString& ModelPath, const TCHAR* Clip)
{
	// …/Elda/Meshes/SK_Elda → …/Elda/Animations/AS_Elda_Idle
	FString Folder, Asset, Root, MeshFolder;
	if (!ModelPath.Split(TEXT("/"), &Folder, &Asset, ESearchCase::CaseSensitive, ESearchDir::FromEnd)
		|| !Folder.Split(TEXT("/"), &Root, &MeshFolder, ESearchCase::CaseSensitive, ESearchDir::FromEnd)
		|| !Asset.RemoveFromStart(TEXT("SK_"), ESearchCase::CaseSensitive))
	{
		return FString();
	}
	return FString::Printf(TEXT("%s/Animations/AS_%s_%s"), *Root, *Asset, Clip);
}

const FEvsCreatureModel& AEvsUnitVisualizer::FindCreatureModel(int32 TypeIndex, const FEvsTypeVisual& Visual)
{
	if (const FEvsCreatureModel* Known = CreatureModels.Find(TypeIndex))
	{
		return *Known;
	}
	FEvsCreatureModel& Model = CreatureModels.Add(TypeIndex);
	if (!Visual.Model.IsEmpty())
	{
		Model.Asset = LoadObject<UObject>(nullptr, *Visual.Model);
		if (Cast<USkeletalMesh>(Model.Asset))
		{
			auto Load = [&Visual](const TCHAR* Clip) { return LoadObject<UAnimSequence>(nullptr, *EvsVisual::CreatureClipPath(Visual.Model, Clip)); };
			Model.Idle = Load(TEXT("Idle"));
			Model.Walk = Load(TEXT("Walk"));
			Model.Attack = Load(TEXT("Attack"));
			Model.Death = Load(TEXT("Death"));
			// 食らいの動きが無いモデルもある。無い物を読むと警告が出るので、先に有無を確かめる。
			if (FPackageName::DoesPackageExist(EvsVisual::CreatureClipPath(Visual.Model, TEXT("Hurt"))))
			{
				Model.Hurt = Load(TEXT("Hurt"));
			}
			if (FPackageName::DoesPackageExist(EvsVisual::CreatureClipPath(Visual.Model, TEXT("Beam"))))
			{
				Model.Beam = Load(TEXT("Beam"));
			}
			const FString EffectPath = EvsVisual::CreatureEffectPath(Visual.Model);
			if (!EffectPath.IsEmpty() && FPackageName::DoesPackageExist(EffectPath))
			{
				Model.Effect = LoadObject<UNiagaraSystem>(nullptr, *EffectPath);
			}
		}
		else if (!Cast<UNiagaraSystem>(Model.Asset))
		{
			UE_LOG(LogEvsMass, Warning, TEXT("種類 %d のモデル %s を読めないので、仮の形で描く"), TypeIndex, *Visual.Model);
			Model.Asset = nullptr;
		}
	}
	return Model;
}

void AEvsUnitVisualizer::SetCreatures(const TMap<int32, TArray<FEvsTypedVisualSample>>& SamplesByType, const TMap<int32, FEvsTypeVisual>& Visuals, const TSet<int32>& DiedUnitIds)
{
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	TSet<int32> Seen;
	for (const TPair<int32, TArray<FEvsTypedVisualSample>>& Pair : SamplesByType)
	{
		const FEvsTypeVisual* Visual = Visuals.Find(Pair.Key);
		if (!Visual || Visual->Model.IsEmpty())
		{
			continue;
		}
		const FEvsCreatureModel Model = FindCreatureModel(Pair.Key, *Visual);
		if (!Model.Asset)
		{
			continue;
		}
		for (const FEvsTypedVisualSample& Sample : Pair.Value)
		{
			Seen.Add(Sample.UnitId);
			FEvsCreatureBody& Body = Creatures.FindOrAdd(Sample.UnitId);
			if (!Body.Component)
			{
				Body.TypeIndex = Pair.Key;
				Body.SeenAttackTime = Sample.LastAttackTime;
				Body.SeenHurtTime = Sample.LastHurtTime;
				if (USkeletalMesh* Mesh = Cast<USkeletalMesh>(Model.Asset))
				{
					USkeletalMeshComponent* Skinned = NewObject<USkeletalMeshComponent>(this);
					Skinned->SetSkeletalMesh(Mesh);
					Skinned->SetCollisionEnabled(ECollisionEnabled::NoCollision);
					Skinned->KinematicBonesUpdateType = EKinematicBonesUpdateToPhysics::SkipAllBones;	// 見た目だけなので、骨を物理へ写さない（エディターでは当たりなしでも物理の体ができ、毎コマの写しが重い）
					Skinned->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
					Skinned->bEnableUpdateRateOptimizations = true;
					UEvsBlendAnimInstance::Install(*Skinned);
					Body.Component = Skinned;
				}
				else
				{
					UNiagaraComponent* Effect = NewObject<UNiagaraComponent>(this);
					Effect->SetAsset(CastChecked<UNiagaraSystem>(Model.Asset));
					Effect->SetAutoActivate(true);
					Effect->SetAutoDestroy(false);
					Body.Component = Effect;
					Body.Effect = Effect;
				}
				Body.Component->SetupAttachment(GetRootComponent());
				Body.Component->SetCanEverAffectNavigation(false);
				Body.Component->SetMobility(EComponentMobility::Movable);
				// Niagara は登録と同時に始まるので、先に場所を決める（原点に煙を残さない）。
				Body.Component->SetWorldTransform(FTransform(Sample.Feet.GetRotation(), Sample.Feet.GetLocation(), FVector(Visual->Scale)));
				Body.Component->RegisterComponent();
				if (USkeletalMeshComponent* Skinned = Cast<USkeletalMeshComponent>(Body.Component); Skinned && Model.Effect)
				{
					Body.Effect = NewObject<UNiagaraComponent>(this);
					Body.Effect->SetAsset(Model.Effect);
					Body.Effect->SetAutoActivate(true);
					Body.Effect->SetAutoDestroy(false);
					Body.Effect->SetCanEverAffectNavigation(false);
					AttachToBody(*Body.Effect, *Skinned);
					Body.Effect->RegisterComponent();
				}
			}
			if (Sample.LastAttackTime > Body.SeenAttackTime)
			{
				Body.SeenAttackTime = Sample.LastAttackTime;
				Body.AttackStart = Now;
			}
			if (Sample.LastHurtTime > Body.SeenHurtTime)
			{
				Body.SeenHurtTime = Sample.LastHurtTime;
				// 食らいの途中で当たっても、始めからは流し直さない（続けて当たると、固まって見えるため）。
				const bool bStillHurting = Body.HurtStart > Body.AttackStart && Now < Body.HurtStart + HurtSec(Model);
				if (HurtSec(Model) > 0.0 && !bStillHurting && Now >= Body.AttackStart + AttackGuardSec)
				{
					Body.HurtStart = Now;
				}
			}
			// モデルの正面は +Y なので、人物の向き（+X）へ合わせて -90 度回す。
			FRotator Facing = Sample.Feet.GetRotation().Rotator() + FRotator(0.0, -90.0, 0.0);
			FVector Location = Sample.Feet.GetLocation();
			// 炎や煙に渡す値。攻撃（Fury）は 0→1→0。食らい（Hurt）はすばやく上がり、ゆっくり戻る。攻撃を出したら、そちらを優先する。
			const double AttackSec = Model.Attack ? FMath::Max(LungeSec, Model.Attack->GetPlayLength() - AttackSkipSec) : LungeSec;
			const double Attack = (Now - Body.AttackStart) / AttackSec;
			const double Lunge = Attack >= 0.0 && Attack < 1.0 ? FMath::Sin(UE_DOUBLE_PI * Attack) : 0.0;
			const double SinceHurt = Body.HurtStart > Body.AttackStart ? Now - Body.HurtStart : EffectHurtSec;
			const double Hurt = SinceHurt < EffectHurtPeakSec ? SinceHurt / EffectHurtPeakSec : 1.0 - FMath::SmoothStep(EffectHurtPeakSec, EffectHurtSec, SinceHurt);
			if (Body.Effect)
			{
				Body.Effect->SetVariableFloat(FuryName, static_cast<float>(Lunge));
				Body.Effect->SetVariableFloat(HurtName, static_cast<float>(Hurt));
				if (Model.Beam)
				{
					using namespace EvsCombat::ParticleBeam;
					const double Since = Sample.BeamStartTime >= 0.0 ? Now - Sample.BeamStartTime : -1.0;
					const double Firing = Since - ChargeSec;
					Body.Effect->SetVariableFloat(ChargeName, static_cast<float>(Since < 0.0 ? 0.0 : Firing < 0.0 ? Since / ChargeSec : FMath::Max(0.0, 1.0 - Firing / 0.1)));
					Body.Effect->SetVariableFloat(BeamName, static_cast<float>(Since < 0.0 || Firing < 0.0 ? 0.0 : FMath::Min(1.0, Firing / 0.05) * FMath::Clamp((FireSec + 0.2 - Firing) / 0.2, 0.0, 1.0)));
				}
			}
			if (USkeletalMeshComponent* Skinned = Cast<USkeletalMeshComponent>(Body.Component))
			{
				// 攻撃と食らいは、あとから始まった方を流す。
				// 荷電粒子砲の間は、食らっても形を崩さず、最後まで流す。
				const bool bBeaming = Model.Beam && Sample.BeamStartTime >= 0.0;
				const bool bHurting = !bBeaming && Model.Hurt && Body.HurtStart > Body.AttackStart && Now < Body.HurtStart + HurtSec(Model);
				const bool bAttacking = !bBeaming && !bHurting && Model.Attack && Body.AttackStart >= Body.HurtStart && Now < Body.AttackStart + Model.Attack->GetPlayLength() - AttackSkipSec;
				const bool bOnce = bBeaming || bHurting || bAttacking;
				const double Start = bBeaming ? Sample.BeamStartTime : bHurting ? Body.HurtStart : Body.AttackStart;
				UAnimSequence* Anim = bBeaming ? Model.Beam.Get() : bHurting ? Model.Hurt.Get() : bAttacking ? Model.Attack.Get() : (Sample.SpeedCmPerSec >= WalkSpeedCm && Model.Walk ? Model.Walk.Get() : Model.Idle.Get());
				// 攻撃や食らいが続くときは、同じ動きでも始めから流し直す。
				if (Anim && (Body.Playing != Anim || (bOnce && Body.PlayedStart != Start)))
				{
					UEvsBlendAnimInstance::PlayMotion(*Skinned, *Anim, !bOnce, Body.Playing != nullptr);	// 現れて最初の動きだけは混ぜない
					if (bAttacking)
					{
						Skinned->SetPosition(AttackSkipSec, false);
					}
					if (bOnce)
					{
						Body.PlayedStart = Start;
					}
					Body.Playing = Anim;
				}
			}
			else
			{
				// 煙だけの体：攻撃で前へ突っこみ、食らいで後ろへ押される。
				Location += Sample.Feet.GetRotation().GetForwardVector() * ((LungeCm * Lunge - KnockCm * Hurt) * Visual->Scale);
				Facing = (FRotator(KnockPitchDeg * Hurt, Sample.Feet.GetRotation().Rotator().Yaw, 0.0).Quaternion() * FRotator(0.0, -90.0, 0.0).Quaternion()).Rotator();
				Location.Z += BobCm * Visual->Scale * (1.0 + FMath::Sin(Now * 1.7 + Sample.UnitId));
			}
			Body.Component->SetWorldLocationAndRotation(Location, Facing);
		}
	}
	for (auto It = Creatures.CreateIterator(); It; ++It)
	{
		FEvsCreatureBody& Body = It.Value();
		if (Seen.Contains(It.Key()) || Body.GoneAt > 0.0)
		{
			continue;
		}
		if (!DiedUnitIds.Contains(It.Key()) || !Body.Component)
		{
			// 倒れたのでなく、霧になった・隠れた・片付けられた人物は、すぐに消す。
			DestroyBody(Body);
			It.RemoveCurrent();
			continue;
		}
		Body.DiedAt = Now;
		if (USkeletalMeshComponent* Skinned = Cast<USkeletalMeshComponent>(Body.Component))
		{
			UAnimSequence* Death = CreatureModels.FindRef(Body.TypeIndex).Death;
			Body.GoneAt = Now + BodyGoneSec + (Death ? Death->GetPlayLength() : 0.f);
			if (Death)
			{
				UEvsBlendAnimInstance::PlayMotion(*Skinned, *Death, false, true);
			}
		}
		else
		{
			Body.GoneAt = Now + EffectGoneSec;
		}
		if (Body.Effect)
		{
			Body.Effect->SetVariableFloat(ChargeName, 0.f);
			Body.Effect->SetVariableFloat(BeamName, 0.f);
			Body.Effect->Deactivate();	// 新しい煙や炎を止める。出ている物は寿命まで残る
		}
		SetActorTickEnabled(true);
	}
}

void AEvsUnitVisualizer::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	// 倒れた者の後始末だけをする。人物が 1 人もいなくなると SetCreatures は呼ばれないので、ここで進める。
	const double Now = GetWorld()->GetTimeSeconds();
	const bool bAllyFallen = ClearFallen(EEvsTeam::Ally, Now);	// 人の形で描いていた人（EvsUnitVisualizer.cpp）
	const bool bEnemyFallen = ClearFallen(EEvsTeam::Enemy, Now);
	bool bAny = bAllyFallen || bEnemyFallen;
	for (auto It = Creatures.CreateIterator(); It; ++It)
	{
		FEvsCreatureBody& Body = It.Value();
		if (Body.GoneAt <= 0.0)
		{
			continue;
		}
		if (Now >= Body.GoneAt || !Body.Component)
		{
			DestroyBody(Body);
			It.RemoveCurrent();
			continue;
		}
		bAny = true;
		if (Body.Effect)
		{
			Body.Effect->SetVariableFloat(FadeName, static_cast<float>(FMath::Clamp(1.0 - (Now - Body.DiedAt) / FadeSec, 0.0, 1.0)));
		}
	}
	if (!bAny)
	{
		SetActorTickEnabled(false);
	}
}

int32 AEvsUnitVisualizer::GetCreatureCount(int32 TypeIndex, bool bFallen) const
{
	int32 Count = 0;
	for (const TPair<int32, FEvsCreatureBody>& Pair : Creatures)
	{
		Count += (Pair.Value.TypeIndex == TypeIndex && (Pair.Value.GoneAt > 0.0) == bFallen) ? 1 : 0;
	}
	return Count;
}

const FEvsCreatureBody* AEvsUnitVisualizer::FindCreature(int32 UnitId) const
{
	return Creatures.Find(UnitId);
}
