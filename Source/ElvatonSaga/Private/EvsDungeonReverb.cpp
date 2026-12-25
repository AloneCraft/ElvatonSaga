// ダンジョンの中の音の響き（DEC-345・446、手引き 50）。
#include "EvsDungeonReverb.h"
#include "Engine/World.h"
#include "EvsGameFramework.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/ReverbEffect.h"
#include "UObject/Package.h"

namespace
{
	const FName EvsDungeonReverbTag(TEXT("EvsDungeon"));	// エンジンに預ける響きの名前
	constexpr float EvsDungeonReverbPriority = 1.f;
	constexpr float EvsDungeonReverbGain = 0.8f;		// 響きの元の大きさ【仮】。細かい加減は設定の「響きの強さ」で行う
	constexpr float EvsDungeonReverbDelaySec = 0.02f;	// 音が壁から返り始めるまで【仮】
}

UEvsDungeonReverbSettings::UEvsDungeonReverbSettings()
{
	CategoryName = TEXT("Plugins");
	SectionName = TEXT("Elvaton ダンジョンの響き");
}

// ---------------- 値を決める関数 ----------------

bool EvsDungeonReverb::WantsReverb(EEvsPlaceKind Place, bool bFlying, bool bSceneCameraAway)
{
	return Place == EEvsPlaceKind::Dungeon && !bFlying && !bSceneCameraAway;
}

EvsDungeonReverb::FTarget EvsDungeonReverb::TargetFor(bool bWant, bool bFirst, float ReverbVolume, float FadeSec)
{
	FTarget Out;
	Out.Volume = bWant ? FMath::Clamp(ReverbVolume, 0.f, 1.f) : 0.f;
	Out.FadeSec = bFirst ? 0.f : FMath::Clamp(FadeSec, 0.f, MaxFadeSec);
	return Out;
}

// ---------------- 世界の役 ----------------

TStatId UEvsDungeonReverbSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UEvsDungeonReverbSubsystem, STATGROUP_Tickables);
}

bool UEvsDungeonReverbSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UEvsDungeonReverbSubsystem::Tick(float DeltaTime)
{
	const AEvsGameMode* GameMode = GetWorld() ? GetWorld()->GetAuthGameMode<AEvsGameMode>() : nullptr;
	const bool bWant = GameMode && EvsDungeonReverb::WantsReverb(GameMode->GetCurrentPlaceKind(), GameMode->IsFlying(), GameMode->IsSceneCameraAway());
	if (bStarted && bWant == bReverbOn)
	{
		return;
	}
	const UEvsDungeonReverbSettings* Settings = GetDefault<UEvsDungeonReverbSettings>();
	Target = EvsDungeonReverb::TargetFor(bWant, !bStarted, Settings->ReverbVolume, Settings->FadeSec);
	bStarted = true;
	bReverbOn = bWant;
	if (!Effect)
	{
		// 持ち主は世界の外にする。音の装置は、響きを外したあとも次の更新までこれを持つ。世界の中に作ると、終わった世界まで残る。
		Effect = NewObject<UReverbEffect>(GetTransientPackage(), NAME_None, RF_Transient);
		Effect->DecayTime = FMath::Clamp(Settings->DecaySec, 0.1f, 20.f);
		Effect->Gain = EvsDungeonReverbGain;
		Effect->LateDelay = EvsDungeonReverbDelaySec;
	}
	// 外でも、強さ 0 で預けたままにする。預けた響きを外すと、エンジンの既定（2 秒かけて戻る）になり、移る時間を決められない。
	// 強さの移り変わりはエンジンが行う。音を出す装置が無ければ、何もせずに戻る。
	UGameplayStatics::ActivateReverbEffect(this, Effect, EvsDungeonReverbTag, EvsDungeonReverbPriority, Target.Volume, Target.FadeSec);
}

void UEvsDungeonReverbSubsystem::Deinitialize()
{
	// 音の装置は世界より長く残るので、次の世界へ響きを持ち越さない。
	if (Effect)
	{
		UGameplayStatics::DeactivateReverbEffect(this, EvsDungeonReverbTag);
	}
	Super::Deinitialize();
}
