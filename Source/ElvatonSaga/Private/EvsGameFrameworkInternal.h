#pragma once

// ゲームの進行（EvsGameFramework.h のクラス）を分けて書いた .cpp が、共通で使う物。Private の外からは使わない。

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
#include "EvsSealMath.h"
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
#include "EvsIceBridge.h"
#include "EvsPier.h"
#include "EvsShip.h"
#include "EvsSpecialTerrainActor.h"

namespace EvsGameInternal
{
	inline const FName PotionItemId(TEXT("potion"));

	template <typename SubsystemType>
	SubsystemType* GetGameSubsystem(const UObject* WorldContext)
	{
		const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
		UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
		return GameInstance ? GameInstance->GetSubsystem<SubsystemType>() : nullptr;
	}

	// 升目からはみ出さない、種から決まる散らし方。
	inline FVector2D ScatterOffset(int32 Index, float SpreadCm)
	{
		const double Angle = Index * 2.39996322972865332;
		const double Radius = SpreadCm * FMath::Sqrt((Index + 0.5) / 16.0);
		return FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * FMath::Min<double>(Radius, SpreadCm * 3.0);
	}

	// 会話の時計：試験が時刻を渡したらそれを、渡さなければ実時間を使う。
	inline double EvsDialogueNow(double Now)
	{
		return Now >= 0.0 ? Now : FPlatformTime::Seconds();
	}

	// 名簿の人の、世界での番号（主人公と仲間。いなければ 0）。
	int32 FindMemberUnitId(const AEvsGameMode& Mode, UWorld* World, const FEvsPartyMember& Member);
}
