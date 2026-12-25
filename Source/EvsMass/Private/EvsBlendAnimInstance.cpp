#include "EvsBlendAnimInstance.h"
#include "Animation/AnimNodeBase.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimSingleNodeInstanceProxy.h"
#include "BoneContainer.h"
#include "BonePose.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"

namespace
{
	// 覚えておく姿勢。距離で骨の数が替わってもずれないよう、モデルの骨の番号で持つ。
	struct FEvsKeptPose
	{
		TArray<FTransform> Bones;
		TBitArray<> Known;		// その骨の姿勢があるか
		double KeptAt = -1.0;	// 覚えた時刻。負なら、まだ無い

		void Keep(const FCompactPose& Pose, double Now)
		{
			const FBoneContainer& Container = Pose.GetBoneContainer();
			Bones.SetNum(Container.GetNumBones());
			Known.Init(false, Container.GetNumBones());
			for (const FCompactPoseBoneIndex Index : Pose.ForEachBoneIndex())
			{
				const int32 MeshIndex = Container.MakeMeshPoseIndex(Index).GetInt();
				Bones[MeshIndex] = Pose[Index];
				Known[MeshIndex] = true;
			}
			KeptAt = Now;
		}

		// Pose を、この姿勢へ Weight（0〜1）だけ寄せる。
		void MixInto(FCompactPose& Pose, float Weight) const
		{
			const FBoneContainer& Container = Pose.GetBoneContainer();
			for (const FCompactPoseBoneIndex Index : Pose.ForEachBoneIndex())
			{
				const int32 MeshIndex = Container.MakeMeshPoseIndex(Index).GetInt();
				if (Known.IsValidIndex(MeshIndex) && Known[MeshIndex])
				{
					Pose[Index].BlendWith(Bones[MeshIndex], Weight);
				}
			}
		}
	};

	// 姿勢を作る所。Evaluate は別のスレッドで動くことがあるので、時刻は PreUpdate（ゲームのスレッド）で写しておく。
	struct FEvsBlendProxy : public FAnimSingleNodeInstanceProxy
	{
		explicit FEvsBlendProxy(UAnimInstance* InAnimInstance)
			: FAnimSingleNodeInstanceProxy(InAnimInstance)
		{
		}

		void BeginMotion(double Now, bool bBlend)
		{
			if (!bBlend)
			{
				Shown.KeptAt = -1.0;	// 前の人の姿勢を捨てる
			}
			// 長く姿勢を作っていなかった（画面の外にいた）部品は、昔の姿勢から混ぜない。
			bMixing = Shown.KeptAt >= 0.0 && Now - Shown.KeptAt <= UEvsBlendAnimInstance::BlendSec;
			if (bMixing)
			{
				From = Shown;
				MixStart = Now;
			}
		}

		virtual void PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds) override
		{
			FAnimSingleNodeInstanceProxy::PreUpdate(InAnimInstance, DeltaSeconds);
			const UWorld* World = InAnimInstance->GetWorld();
			ClockSec = World ? World->GetTimeSeconds() : 0.0;
		}

		virtual bool Evaluate(FPoseContext& Output) override
		{
			EvaluateMotion(Output);
			Output.Pose.NormalizeRotations();
			if (bMixing)
			{
				const float FromWeight = static_cast<float>(1.0 - FMath::SmoothStep(0.0, 1.0, (ClockSec - MixStart) / UEvsBlendAnimInstance::BlendSec));
				bMixing = FromWeight > 0.f;
				if (bMixing)
				{
					From.MixInto(Output.Pose, FromWeight);
				}
			}
			Shown.Keep(Output.Pose, ClockSec);
			return true;
		}

		// いまの動きの、いまの位置の姿勢。
		// エンジンの作りは、動きを替えても「前のコマの再生位置」を消さない。更新より先に姿勢を作ると、前の動きの位置で
		// 新しい動きの長さを確かめて失敗し、報告を作る間（10 秒ほど）止まる。根の動きは使わないので、その位置を渡さない。
		void EvaluateMotion(FPoseContext& Output)
		{
			const UAnimSequence* Motion = Cast<UAnimSequence>(CurrentAsset);
			if (!Motion || Motion->HasAnyFlags(RF_BeginDestroyed) || Motion->IsValidAdditive())
			{
				FAnimSingleNodeInstanceProxy::Evaluate(Output);
				return;
			}
			FAnimationPoseData Pose(Output);
			Motion->GetAnimationPose(Pose, FAnimExtractContext(static_cast<double>(GetCurrentTime()), Motion->bEnableRootMotion, FDeltaTimeRecord(), IsLooping()));
		}

		FEvsKeptPose Shown;		// 最後に出した姿勢
		FEvsKeptPose From;		// 動きを替えたときに見えていた姿勢
		double ClockSec = 0.0;
		double MixStart = 0.0;
		bool bMixing = false;
	};
}

void UEvsBlendAnimInstance::Install(USkeletalMeshComponent& Body)
{
	Body.SetAnimInstanceClass(StaticClass());
}

void UEvsBlendAnimInstance::PlayMotion(USkeletalMeshComponent& Body, UAnimSequence& Motion, bool bLoop, bool bBlend)
{
	UEvsBlendAnimInstance* Player = Cast<UEvsBlendAnimInstance>(Body.GetAnimInstance());
	const UWorld* World = Body.GetWorld();
	if (!Player || !World)
	{
		return;	// モデルの無い部品
	}
	Player->SetAnimationAsset(&Motion, bLoop);
	Player->SetPlaying(true);	// 1 回きりの動きが終わると止まっているので、毎回動かす
	Player->GetProxyOnGameThread<FEvsBlendProxy>().BeginMotion(World->GetTimeSeconds(), bBlend);
}

FAnimInstanceProxy* UEvsBlendAnimInstance::CreateAnimInstanceProxy()
{
	return new FEvsBlendProxy(this);
}
