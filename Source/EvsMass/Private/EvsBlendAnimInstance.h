#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "EvsBlendAnimInstance.generated.h"

class UAnimSequence;
class USkeletalMeshComponent;

// 1 本の動きを流し、替えるときは、見えていた姿勢から 0.2 秒で新しい動きへ混ぜる（DEC-345。手引き 40）。
// 前の動きは、替えた瞬間の姿勢で止めて混ぜる。1 人が読む動きはいつも 1 本なので、大勢が同時に替えても重くならない。
UCLASS(Transient, NotBlueprintable)
class UEvsBlendAnimInstance : public UAnimSingleNodeInstance
{
	GENERATED_BODY()

public:
	static constexpr double BlendSec = 0.2;	// 【仮】

	// Body の動きを、この作りで流すようにする。Body を登録する前に呼ぶ。
	static void Install(USkeletalMeshComponent& Body);
	// 動きを始めから流す。bBlend が偽なら、混ぜずにすぐ切り替える（部品を別の人に使い回すとき）。
	// USkeletalMeshComponent::PlayAnimation は、エンジンの混ぜない作りへ戻すので使わない。
	static void PlayMotion(USkeletalMeshComponent& Body, UAnimSequence& Motion, bool bLoop, bool bBlend);

protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;
};
