// 空と明るさと雨の見た目を、世界のライト・霧・雨粒へ当てる（UEvsWorldTimeSubsystem の一部。利用者の決定 2026-12-06）。
// 見た目の値は EvsSkyLook の純粋な関数で決める。ここは、それを世界の部品へ当てるだけ。
#include "EvsWorldTimeSubsystem.h"
#include "EvsGameSubsystems.h"
#include "EvsGameRules.h"
#include "EvsGameFramework.h"
#include "Engine/GameInstance.h"
#include "Engine/DirectionalLight.h"
#include "Engine/SkyLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "Camera/PlayerCameraManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Math/RandomStream.h"

EEvsWeather UEvsWorldTimeSubsystem::GetEffectiveWeather() const
{
	return FixedWeather.IsSet() ? FixedWeather.GetValue() : GetWeather();
}

// 固定と解除は目標の天候を替えるだけ。見た目の移り変わり（4 秒）は UpdateLook が目標の変化を見て始める。
void UEvsWorldTimeSubsystem::FixWeather(EEvsWeather Weather)
{
	FixedWeather = Weather;
}

void UEvsWorldTimeSubsystem::ReleaseWeatherFix()
{
	FixedWeather.Reset();
}

void UEvsWorldTimeSubsystem::OnWorldStateReplaced()
{
	FixedWeather.Reset();
	SnapLook();
}

void UEvsWorldTimeSubsystem::SnapLook()
{
	TransitionTarget = GetEffectiveWeather();
	CurrentParams = EvsSkyLook::ParamsFor(TransitionTarget);
	TransitionSource = CurrentParams;
	TransitionAlpha = 1.0;
	bLookInitialized = true;
	bApplyLookNow = true;
}

void UEvsWorldTimeSubsystem::CaptureBases()
{
	// 基準の強さは、そのライトを初めて見たときの値。倍率をかけた後の値を、また基準にしない。
	if (ADirectionalLight* SunActor = Sun.Get())
	{
		if (BasedSun.Get() != SunActor)
		{
			BasedSun = SunActor;
			if (const ULightComponent* Light = SunActor->GetLightComponent())
			{
				BaseSunIntensity = FMath::Max<double>(Light->Intensity, 0.1);
			}
		}
	}
	if (ASkyLight* SkyActor = SkyLight.Get())
	{
		if (BasedSky.Get() != SkyActor)
		{
			BasedSky = SkyActor;
			if (const USkyLightComponent* Light = SkyActor->GetLightComponent())
			{
				BaseSkyIntensity = FMath::Max<double>(Light->Intensity, 0.01);
			}
		}
	}
	if (AExponentialHeightFog* FogActor = Fog.Get())
	{
		if (BasedFog.Get() != FogActor)
		{
			BasedFog = FogActor;
			if (const UExponentialHeightFogComponent* Component = FogActor->GetComponent())
			{
				BaseFogDensity = FMath::Max<double>(Component->FogDensity, 0.0005);
			}
		}
	}
}

void UEvsWorldTimeSubsystem::CollectSky()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	for (TActorIterator<ASkyLight> It(World); It; ++It)
	{
		SkyLight = *It;
		break;
	}
	for (TActorIterator<AExponentialHeightFog> It(World); It; ++It)
	{
		Fog = *It;
		break;
	}
	if (ASkyLight* SkyActor = SkyLight.Get())
	{
		// 明るさを時刻で変えるので、動く光にして、空の光は撮り直し続ける。
		if (USkyLightComponent* Light = SkyActor->GetLightComponent())
		{
			if (Light->Mobility != EComponentMobility::Movable)
			{
				Light->SetMobility(EComponentMobility::Movable);
			}
			if (!Light->bRealTimeCapture)
			{
				Light->SetRealTimeCapture(true);
			}
		}
	}
	EnsureMoon();
	CaptureBases();
	bApplyLookNow = true;
}

void UEvsWorldTimeSubsystem::EnsureMoon()
{
	UWorld* World = GetWorld();
	if (!World || Moon.IsValid())
	{
		return;
	}
	for (TActorIterator<ADirectionalLight> It(World); It; ++It)
	{
		if (It->ActorHasTag(TEXT("EVS_Moon")))
		{
			Moon = *It;
			return;
		}
	}
	// 夜でも遊べる明るさを残すための、弱い青白い光。影は落とさない（費用を抑える）。
	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transient;
	if (ADirectionalLight* MoonActor = World->SpawnActor<ADirectionalLight>(FVector::ZeroVector, FRotator(-35.0, 270.0, 0.0), Params))
	{
		MoonActor->Tags.Add(TEXT("EVS_Moon"));
		if (UDirectionalLightComponent* Light = Cast<UDirectionalLightComponent>(MoonActor->GetLightComponent()))
		{
			Light->SetMobility(EComponentMobility::Movable);
			Light->SetAtmosphereSunLight(false);
			Light->SetCastShadows(false);
			Light->SetIntensity(0.f);
		}
		Moon = MoonActor;
	}
}

void UEvsWorldTimeSubsystem::UpdateLook(float DeltaTime)
{
	const EEvsWeather Target = GetEffectiveWeather();
	if (!bLookInitialized)
	{
		SnapLook();
	}
	else if (Target != TransitionTarget)
	{
		// 天候が変わった：いまの度合いから、数秒かけて新しい天候へ。
		TransitionSource = CurrentParams;
		TransitionTarget = Target;
		TransitionAlpha = 0.0;
	}
	if (TransitionAlpha < 1.0)
	{
		// 設定の「点滅・光の明滅」を弱める・止めるにすると、光の移り変わりをゆっくりにする（急な明るさの変化を和らげる）。
		const UWorld* LookWorld = GetWorld();
		const UEvsSettingsSubsystem* LookSettings = LookWorld && LookWorld->GetGameInstance() ? LookWorld->GetGameInstance()->GetSubsystem<UEvsSettingsSubsystem>() : nullptr;
		const double Slowdown = LookSettings ? EvsSettings::WeatherTransitionScale(LookSettings->Get()) : 1.0;
		TransitionAlpha = FMath::Min(1.0, TransitionAlpha + DeltaTime / (EvsSkyLook::TransitionSeconds * Slowdown));
		const double Eased = TransitionAlpha * TransitionAlpha * (3.0 - 2.0 * TransitionAlpha);
		CurrentParams = EvsSkyLook::Lerp(TransitionSource, EvsSkyLook::ParamsFor(TransitionTarget), Eased);
	}
	// 光と霧の更新は 1 秒に 10 回まで（霧の色の変更は描画の更新が重いため）。雨粒は毎フレーム動かす。
	LookApplyTimer += DeltaTime;
	if (bApplyLookNow || LookApplyTimer >= 0.1f)
	{
		LookApplyTimer = 0.f;
		bApplyLookNow = false;
		ApplyLook(EvsSkyLook::Compute(GetHours(), CurrentParams));
	}
	UpdateRoofCheck(DeltaTime);
	UpdateRain(DeltaTime);
}

void UEvsWorldTimeSubsystem::ApplyLook(const EvsSkyLook::FLook& Look)
{
	CaptureBases();
	if (ADirectionalLight* SunActor = Sun.Get())
	{
		if (ULightComponent* Light = SunActor->GetLightComponent())
		{
			Light->SetIntensity(static_cast<float>(BaseSunIntensity * Look.SunScale));
			Light->SetLightColor(Look.SunColor, false);
		}
	}
	EnsureMoon();
	if (ADirectionalLight* MoonActor = Moon.Get())
	{
		// 月は太陽の反対側から、地平線より上に。
		const double SunYaw = 90.0 + (GetHours() - 6.0) / 12.0 * 180.0;
		MoonActor->SetActorRotation(FRotator(-35.0, SunYaw + 180.0, 0.0));
		if (ULightComponent* Light = MoonActor->GetLightComponent())
		{
			Light->SetIntensity(static_cast<float>(BaseSunIntensity * Look.MoonScale));
			Light->SetLightColor(Look.MoonColor, false);
		}
	}
	if (ASkyLight* SkyActor = SkyLight.Get())
	{
		if (USkyLightComponent* Light = SkyActor->GetLightComponent())
		{
			Light->SetIntensity(static_cast<float>(BaseSkyIntensity * Look.SkyScale));
			Light->SetLightColor(Look.SkyColor);
		}
	}
	if (AExponentialHeightFog* FogActor = Fog.Get())
	{
		if (UExponentialHeightFogComponent* Component = FogActor->GetComponent())
		{
			Component->SetFogDensity(static_cast<float>(BaseFogDensity * Look.FogDensityScale));
			Component->SetFogInscatteringColor(Look.FogColor);
		}
	}
}

FVector UEvsWorldTimeSubsystem::GetRainCenter() const
{
	if (const UWorld* World = GetWorld())
	{
		if (const APlayerController* Controller = World->GetFirstPlayerController())
		{
			if (const APlayerCameraManager* Camera = Controller->PlayerCameraManager)
			{
				return Camera->GetCameraLocation();
			}
			if (const APawn* Pawn = Controller->GetPawn())
			{
				return Pawn->GetActorLocation();
			}
		}
	}
	return FVector::ZeroVector;
}

void UEvsWorldTimeSubsystem::EnsureRain()
{
	UWorld* World = GetWorld();
	if (RainMesh || bRainMeshMissing || !World)
	{
		return;
	}
	// 新しいアセットは作らず、エンジン標準の円柱を細く伸ばして雨粒にする。
	UStaticMesh* Cylinder = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"), nullptr, LOAD_Quiet | LOAD_NoWarn);
	if (!Cylinder)
	{
		bRainMeshMissing = true;
		UE_LOG(LogTemp, Display, TEXT("雨粒の元の形（/Engine/BasicShapes/Cylinder）を読めないため、雨粒は出しません"));
		return;
	}
	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transient;
	AActor* Actor = World->SpawnActor<AActor>(FVector::ZeroVector, FRotator::ZeroRotator, Params);
	if (!Actor)
	{
		bRainMeshMissing = true;
		return;
	}
	UInstancedStaticMeshComponent* Mesh = NewObject<UInstancedStaticMeshComponent>(Actor, TEXT("RainDrops"), RF_Transient);
	Mesh->SetMobility(EComponentMobility::Movable);
	Mesh->SetStaticMesh(Cylinder);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetGenerateOverlapEvents(false);
	Mesh->SetCastShadow(false);
	Mesh->bAffectDistanceFieldLighting = false;
	Mesh->bNeverDistanceCull = true;
	Actor->SetRootComponent(Mesh);
	Actor->AddInstanceComponent(Mesh);
	Mesh->RegisterComponent();
	// 色は、標準の材質に薄い青灰色を付けて見やすくする（材質の資産は作らない）。
	if (UMaterialInterface* Base = Cylinder->GetMaterial(0))
	{
		RainMaterial = UMaterialInstanceDynamic::Create(Base, Actor);
		if (RainMaterial)
		{
			RainMaterial->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.55f, 0.65f, 0.8f));
			Mesh->SetMaterial(0, RainMaterial);
		}
	}
	// 雨粒の位置は種を決めて作る（毎回同じ並び）。z は 0〜RainHeightCm のどこまで落ちているか。
	FRandomStream Random(20261206);
	RainOffsets.SetNum(EvsSkyLook::MaxRainDrops);
	for (FVector& Offset : RainOffsets)
	{
		const double Angle = Random.FRandRange(0.0, UE_DOUBLE_TWO_PI);
		const double Radius = EvsSkyLook::RainRadiusCm * FMath::Sqrt(Random.FRand());
		Offset = FVector(FMath::Cos(Angle) * Radius, FMath::Sin(Angle) * Radius, Random.FRandRange(0.0, EvsSkyLook::RainHeightCm));
	}
	const FTransform Hidden(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector);
	for (int32 Index = 0; Index < EvsSkyLook::MaxRainDrops; ++Index)
	{
		Mesh->AddInstance(Hidden, true);
	}
	Mesh->SetVisibility(false);
	RainActor = Actor;
	RainMesh = Mesh;
}

void UEvsWorldTimeSubsystem::UpdateRoofCheck(float DeltaTime)
{
	RoofCheckTimer += DeltaTime;
	if (RoofCheckTimer < EvsSkyLook::RoofCheckIntervalSec - UE_KINDA_SMALL_NUMBER)
	{
		return;
	}
	RoofCheckTimer = 0.f;
	if (UnderRoofOverride.IsSet())
	{
		bUnderRoof = UnderRoofOverride.GetValue();
		return;
	}
	bUnderRoof = false;
	UWorld* World = GetWorld();
	// ダンジョンには天井の当たりが無いので、場所の種類で決める。
	if (const AEvsGameMode* GameMode = World ? World->GetAuthGameMode<AEvsGameMode>() : nullptr; GameMode && GameMode->GetCurrentPlaceKind() == EEvsPlaceKind::Dungeon)
	{
		bUnderRoof = true;
		return;
	}
	const APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
	const APawn* Pawn = Controller ? Controller->GetPawn() : nullptr;
	if (!Pawn)
	{
		return;
	}
	// 頭の上に物があれば屋根の下。木と草（まとめて描く部品）は屋根にしない。
	const FVector Start = Pawn->GetActorLocation();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(EvsRoofCheck), false, Pawn);
	TArray<FHitResult> Hits;
	World->LineTraceMultiByObjectType(Hits, Start, Start + FVector(0.0, 0.0, EvsSkyLook::RoofCheckUpCm), FCollisionObjectQueryParams(ECC_WorldStatic), Params);
	bUnderRoof = Hits.ContainsByPredicate([](const FHitResult& Hit) { return !Cast<UHierarchicalInstancedStaticMeshComponent>(Hit.GetComponent()); });
}

void UEvsWorldTimeSubsystem::UpdateRain(float DeltaTime)
{
	const int32 Count = EvsSkyLook::RainDropCountUnder(CurrentParams.RainAmount, bUnderRoof);
	if (Count <= 0 && ActiveRainDrops <= 0)
	{
		return;	// 降っていなくて、まだ出してもいない：何も作らない
	}
	EnsureRain();
	if (!RainMesh)
	{
		return;
	}
	if (Count <= 0)
	{
		// 止んだ：隠して、数を 0 に戻す。
		RainMesh->SetVisibility(false);
		ActiveRainDrops = 0;
		return;
	}
	constexpr double FallSpeedCmPerSec = 1800.0;	// 【仮】
	constexpr double WindTiltDeg = 8.0;			// 【仮】わずかに斜めに降る
	const FVector Center = GetRainCenter();
	const FQuat Tilt(FRotator(0.0, 0.0, WindTiltDeg));
	// 細い線にする：円柱は幅 100cm・高さ 100cm なので、幅 2cm・長さ 60cm。
	const FVector Scale(0.02, 0.02, 0.6);
	TArray<FTransform> Transforms;
	Transforms.SetNum(EvsSkyLook::MaxRainDrops);
	for (int32 Index = 0; Index < EvsSkyLook::MaxRainDrops; ++Index)
	{
		FVector& Offset = RainOffsets[Index];
		Offset.Z -= FallSpeedCmPerSec * DeltaTime;
		if (Offset.Z < 0.0)
		{
			Offset.Z += EvsSkyLook::RainHeightCm;
		}
		if (Index < Count)
		{
			Transforms[Index] = FTransform(Tilt, FVector(Center.X + Offset.X, Center.Y + Offset.Y, Center.Z - 300.0 + Offset.Z), Scale);
		}
		else
		{
			Transforms[Index] = FTransform(FQuat::Identity, Center, FVector::ZeroVector);	// 使わない粒は大きさ 0
		}
	}
	RainMesh->BatchUpdateInstancesTransforms(0, Transforms, true, true, true);
	RainMesh->SetVisibility(true);
	ActiveRainDrops = Count;
}
