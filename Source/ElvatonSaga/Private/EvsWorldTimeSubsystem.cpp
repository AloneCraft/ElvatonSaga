#include "EvsWorldTimeSubsystem.h"
#include "EvsGameSubsystems.h"
#include "EvsGameFramework.h"
#include "EvsChapters.h"
#include "Engine/DirectionalLight.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"

namespace
{
	UEvsProgressSubsystem* GetProgress(const UWorld* World)
	{
		UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
		return GameInstance ? GameInstance->GetSubsystem<UEvsProgressSubsystem>() : nullptr;
	}
}

TStatId UEvsWorldTimeSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UEvsWorldTimeSubsystem, STATGROUP_Tickables);
}

void UEvsWorldTimeSubsystem::Tick(float DeltaTime)
{
	UEvsProgressSubsystem* Progress = GetProgress(GetWorld());
	if (!Progress)
	{
		return;
	}
	const int32 DayBefore = Progress->DayIndex;
	// 時刻を止める章（脚本「準備中は夜にならない」。DEC-320）の間は、時刻を進めない。
	const UEvsMasterDataSubsystem* Master = GetWorld()->GetGameInstance() ? GetWorld()->GetGameInstance()->GetSubsystem<UEvsMasterDataSubsystem>() : nullptr;
	const FEvsChapterDef* Chapter = Master ? EvsChapter::Find(Master->Get().Chapters, Progress->ChapterId) : nullptr;
	const bool bFrozen = Chapter && Chapter->FreezeTime && Chapter->Steps.IsValidIndex(Progress->ChapterStep);
	if (!bFrozen)
	{
		EvsWorldTime::Advance(Progress->TimeOfDayHours, Progress->DayIndex, DeltaTime);
	}
	PayUpkeepSince(DayBefore);
	UpdateSun();
	UpdateLook(DeltaTime);
}

void UEvsWorldTimeSubsystem::PayUpkeepSince(int32 DayBefore)
{
	// 日付が変わったら、変わった日の数だけ傭兵の維持費を払う（DEC-177）。
	const UEvsProgressSubsystem* Progress = GetProgress(GetWorld());
	if (AEvsGameMode* GameMode = (Progress && Progress->DayIndex > DayBefore) ? GetWorld()->GetAuthGameMode<AEvsGameMode>() : nullptr)
	{
		for (int32 Day = DayBefore; Day < Progress->DayIndex; ++Day)
		{
			GameMode->PayMercenaryUpkeep();
		}
	}
}

int32 UEvsWorldTimeSubsystem::SleepUntilMorning()
{
	UEvsProgressSubsystem* Progress = GetProgress(GetWorld());
	if (!Progress)
	{
		return 0;
	}
	const int32 DayBefore = Progress->DayIndex;
	const int32 Days = EvsWorldTime::SleepUntilMorning(Progress->TimeOfDayHours, Progress->DayIndex);
	PayUpkeepSince(DayBefore);
	UpdateSun();
	bApplyLookNow = true;
	return Days;
}

void UEvsWorldTimeSubsystem::SetSun(ADirectionalLight* InSun)
{
	Sun = InSun;
	UpdateSun();
	bApplyLookNow = true;
}

double UEvsWorldTimeSubsystem::GetHours() const
{
	const UEvsProgressSubsystem* Progress = GetProgress(GetWorld());
	return Progress ? Progress->TimeOfDayHours : 0.0;
}

int32 UEvsWorldTimeSubsystem::GetDay() const
{
	const UEvsProgressSubsystem* Progress = GetProgress(GetWorld());
	return Progress ? Progress->DayIndex : 0;
}

EEvsWeather UEvsWorldTimeSubsystem::GetWeather() const
{
	return EvsWorldTime::WeatherAt(WeatherSeed, GetDay(), GetHours());
}

void UEvsWorldTimeSubsystem::SetHours(double Hours)
{
	if (UEvsProgressSubsystem* Progress = GetProgress(GetWorld()))
	{
		Progress->TimeOfDayHours = FMath::Clamp(Hours, 0.0, 23.999);
	}
	UpdateSun();
	bApplyLookNow = true;
}

double UEvsWorldTimeSubsystem::GetSunPitchDeg() const
{
	// 太陽が高いほど、光は下向き（ピッチは負）。夜は地平線の下から照らさないよう、少し上向きにする。
	return -EvsWorldTime::SunElevationDeg(GetHours());
}

void UEvsWorldTimeSubsystem::UpdateSun()
{
	if (ADirectionalLight* Light = Sun.Get())
	{
		// 太陽は東（+Y）から昇り、西へ沈む。向きのヨーは時刻で回す。
		const double Yaw = 90.0 + (GetHours() - 6.0) / 12.0 * 180.0;
		Light->SetActorRotation(FRotator(GetSunPitchDeg(), Yaw, 0.0));
	}
}
