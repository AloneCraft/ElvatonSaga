// ダンジョンと建物の中の暗さ（DEC-345・436、手引き 47）。
#include "EvsIndoorLook.h"
#include "CollisionQueryParams.h"
#include "Components/PointLightComponent.h"
#include "Components/PostProcessComponent.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "EvsDungeonActor.h"
#include "EvsGameFramework.h"
#include "EvsGameRules.h"
#include "EvsSkyLook.h"
#include "EvsUnitSubsystem.h"
#include "EvsWorldActors.h"
#include "EvsWorldTimeSubsystem.h"
#include "GameFramework/PlayerController.h"

namespace
{
	const FLinearColor EvsIndoorLampColor(1.0f, 0.93f, 0.82f);	// わずかに暖かい白【仮】
	constexpr float EvsIndoorLampFalloff = 2.f;	// 端へ向かってゆるやかに弱くなる【仮】
	constexpr float EvsIndoorPriority = 100.f;	// 世界に置いた補正（第 1 章の川岸など）より後に掛ける
}

UEvsIndoorLookSettings::UEvsIndoorLookSettings()
{
	CategoryName = TEXT("Plugins");
	SectionName = TEXT("Elvaton 中の暗さ");
}

// ---------------- 値を決める関数 ----------------

float EvsIndoorLook::StepWeight(float Weight, bool bWantDark, float DeltaSec, float FadeSec)
{
	const float Target = bWantDark ? 1.f : 0.f;
	const float Fade = FMath::Min(FadeSec, MaxFadeSec);
	if (Fade <= UE_KINDA_SMALL_NUMBER)
	{
		return Target;
	}
	return FMath::FInterpConstantTo(FMath::Clamp(Weight, 0.f, 1.f), Target, FMath::Max(DeltaSec, 0.f), 1.f / Fade);
}

float EvsIndoorLook::Ease(float Weight)
{
	return FMath::SmoothStep(0.f, 1.f, Weight);
}

float EvsIndoorLook::SceneScale(const FEvsIndoorDarknessDef& Def)
{
	return FMath::Clamp(Def.SceneBrightness, 0.05f, 1.f);
}

float EvsIndoorLook::LampIntensity(const FEvsIndoorDarknessDef& Def, double OutdoorLight, float LampShare, float EasedWeight)
{
	const double Lift = 1.0 / SceneScale(Def) - 1.0;
	return static_cast<float>(FMath::Max(OutdoorLight, 0.0) * FMath::Clamp(LampShare, 0.f, 1.f) * Lift * FMath::Clamp(EasedWeight, 0.f, 1.f));
}

float EvsIndoorLook::LampRadiusCm(const FEvsIndoorDarknessDef& Def)
{
	return FMath::Clamp(Def.SightRadiusM, 1.f, 50.f) * 100.f;
}

// ---------------- 世界の役 ----------------

TStatId UEvsIndoorLookSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UEvsIndoorLookSubsystem, STATGROUP_Tickables);
}

bool UEvsIndoorLookSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UEvsIndoorLookSubsystem::Tick(float DeltaTime)
{
	PlaceTimer += DeltaTime;
	if (PlaceTimer >= EvsIndoorLook::PlaceCheckIntervalSec - UE_KINDA_SMALL_NUMBER)
	{
		PlaceTimer = 0.f;
		Place = FindPlace();
	}
	const bool bWantDark = Place.bInside && !IsViewAway();
	if (!bWantDark && DarkWeight <= 0.f)
	{
		return;	// 外にいる：何も作らず、何も変えない
	}
	const UEvsIndoorLookSettings* Settings = GetDefault<UEvsIndoorLookSettings>();
	if (Place.bInside)
	{
		// 外へ出たあとは、消えるまで、出る前の強さのままにする。
		const float WantShare = Place.bCovered ? Settings->CoveredLampShare : 1.f;
		LampShare = DarkWeight <= 0.f ? WantShare : FMath::FInterpConstantTo(LampShare, WantShare, DeltaTime, 1.f / EvsIndoorLook::MaxFadeSec);
	}
	DarkWeight = EvsIndoorLook::StepWeight(DarkWeight, bWantDark, DeltaTime, Settings->FadeSec);
	EnsureParts();
	ApplyParts();
}

EvsIndoorLook::FPlace UEvsIndoorLookSubsystem::FindPlace() const
{
	static const FName BuildingKind(TEXT("Building"));	// 世界を作るときに建物へ付ける種類（EvsWorldApplier）
	EvsIndoorLook::FPlace Out;
	const UWorld* World = GetWorld();
	const UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	const AEvsGameMode* GameMode = World ? World->GetAuthGameMode<AEvsGameMode>() : nullptr;
	if (!Units || !GameMode)
	{
		return Out;
	}
	Out.bInside = GameMode->GetCurrentPlaceKind() == EEvsPlaceKind::Dungeon;
	// 頭の上を調べる。橋・門・木・岩の下は中ではないので、建物とダンジョンの床の板だけを見る。
	const FVector Start = Units->GetLeaderLocation() + FVector(0.0, 0.0, 100.0);
	const FVector End = Start + FVector(0.0, 0.0, EvsSkyLook::RoofCheckUpCm);
	TArray<FHitResult> Hits;
	World->LineTraceMultiByObjectType(Hits, Start, End, FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionQueryParams(SCENE_QUERY_STAT(EvsIndoorCheck), false));
	for (const FHitResult& Hit : Hits)
	{
		const AActor* Above = Hit.GetActor();
		const AEvsGeneratedActor* Generated = Cast<AEvsGeneratedActor>(Above);
		if (Generated && Generated->Kind == BuildingKind)
		{
			Out.bInside = true;
			Out.bCovered = true;
		}
		else if (Out.bInside && Cast<AEvsDungeonActor>(Above))
		{
			Out.bCovered = true;
		}
	}
	return Out;
}

bool UEvsIndoorLookSubsystem::IsViewAway() const
{
	// 飛んでいる間は、ダンジョンや建物の上を通るだけ（ダンジョンの範囲は高さを見ない）。
	// 場面のカメラが映すのは町の地点。主人公が古い水路の中にいても、映る町は暗くしない。
	const AEvsGameMode* GameMode = GetWorld()->GetAuthGameMode<AEvsGameMode>();
	if (GameMode && (GameMode->IsFlying() || GameMode->IsSceneCameraAway()))
	{
		return true;
	}
	// 主人公のカメラを預かるのは、紙の地図の場面だけ（FEvsPaperCameraRig）。
	const APlayerController* Controller = GetWorld()->GetFirstPlayerController();
	const AEvsPlayerCharacter* Hero = Controller ? Cast<AEvsPlayerCharacter>(Controller->GetPawn()) : nullptr;
	return Hero && Hero->IsCameraHeld();
}

void UEvsIndoorLookSubsystem::EnsureParts()
{
	if (IsValid(Lamp) && IsValid(SceneTint))
	{
		return;
	}
	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transient;
	AActor* Holder = GetWorld()->SpawnActor<AActor>(FVector::ZeroVector, FRotator::ZeroRotator, Params);
	if (!Holder)
	{
		return;
	}
	Lamp = NewObject<UPointLightComponent>(Holder, TEXT("IndoorLamp"), RF_Transient);
	Lamp->SetMobility(EComponentMobility::Movable);
	Lamp->SetCastShadows(false);	// 軽くするため、影・照り返し・映り込み・霧の計算に入れない
	Lamp->SetAffectGlobalIllumination(false);
	Lamp->SetAffectReflection(false);
	Lamp->SetVolumetricScatteringIntensity(0.f);
	Lamp->SetSpecularScale(0.f);	// 補助の光なので、床や水に光の点を映さない
	Lamp->SetUseInverseSquaredFalloff(false);	// 頭のすぐ近くだけが白く飛ばないように、ゆるやかに弱くする
	Lamp->SetLightFalloffExponent(EvsIndoorLampFalloff);
	Lamp->SetLightColor(EvsIndoorLampColor, false);
	Lamp->SetIntensity(0.f);
	Holder->SetRootComponent(Lamp);
	Holder->AddInstanceComponent(Lamp);
	Lamp->RegisterComponent();

	SceneTint = NewObject<UPostProcessComponent>(Holder, TEXT("IndoorTint"), RF_Transient);
	SceneTint->SetupAttachment(Lamp);
	SceneTint->bUnbound = true;
	SceneTint->Priority = EvsIndoorPriority;
	SceneTint->BlendWeight = 0.f;
	// 景色の色に掛ける倍率。明るさの自動調整のあとに掛かるので、調整で明るく戻されない。窓と文字には掛からない。
	SceneTint->Settings.bOverride_SceneColorTint = true;
	SceneTint->Settings.bOverride_AutoExposureSpeedUp = true;
	SceneTint->Settings.bOverride_AutoExposureSpeedDown = true;
	Holder->AddInstanceComponent(SceneTint);
	SceneTint->RegisterComponent();
}

void UEvsIndoorLookSubsystem::ApplyParts()
{
	if (!IsValid(Lamp) || !IsValid(SceneTint))
	{
		return;
	}
	const UEvsIndoorLookSettings* Settings = GetDefault<UEvsIndoorLookSettings>();
	const FEvsIndoorDarknessDef& Def = Settings->Darkness;
	const float Eased = EvsIndoorLook::Ease(DarkWeight);
	const bool bShown = DarkWeight > 0.f;

	const float Scale = EvsIndoorLook::SceneScale(Def);
	SceneTint->Settings.SceneColorTint = FLinearColor(Scale, Scale, Scale);
	SceneTint->Settings.AutoExposureSpeedUp = Settings->ExposureSpeed;
	SceneTint->Settings.AutoExposureSpeedDown = Settings->ExposureSpeed;
	SceneTint->BlendWeight = Eased;
	SceneTint->bEnabled = bShown;

	const UWorld* World = GetWorld();
	if (const UEvsUnitSubsystem* Units = World->GetSubsystem<UEvsUnitSubsystem>())
	{
		Lamp->SetWorldLocation(Units->GetLeaderLocation() + FVector(0.0, 0.0, Settings->LampHeightM * 100.0));
	}
	const UEvsWorldTimeSubsystem* WorldTime = World->GetSubsystem<UEvsWorldTimeSubsystem>();
	Lamp->SetAttenuationRadius(EvsIndoorLook::LampRadiusCm(Def));
	Lamp->SetIntensity(EvsIndoorLook::LampIntensity(Def, WorldTime ? WorldTime->GetOutdoorLight() : 0.0, LampShare, Eased));
	Lamp->SetVisibility(bShown);
}
