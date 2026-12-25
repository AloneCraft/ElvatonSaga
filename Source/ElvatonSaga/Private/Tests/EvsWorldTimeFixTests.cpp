// 昼夜と天候の残りの試験（仕様書 04.11.02・04.12.02）。
// 確かめること：(1) 6 時・12 時・18 時・24 時の境の前後で、天候と昼夜が揺れない（境で 1 回だけ替わる）。
// (2) 宿で朝まで進める・読み込みなど時間を飛ばした後も、通常に進めたときと同じ時刻なら同じ天候・同じ見た目に決まる。
// (3) 天候の固定と解除：固定中は時刻が進んでも自然な変化で上書きされず、解除すると自然な天候へ 4 秒かけて戻る。固定は保存しない。
// 確かめない案：画面での見え方（手での確認）、遊びの数値への効果（天候は見た目だけ。DEC-257）、操作役を動かす試験。
#include "Misc/AutomationTest.h"
#include "EvsTestTiming.h"
#include "EvsTestParty.h"
#include "Tests/AutomationCommon.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "HAL/FileManager.h"
#include "EvsGameRules.h"
#include "EvsSkyLook.h"
#include "EvsGameSubsystems.h"
#include "EvsWorldTimeSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags WtfFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
	using EvsTestTiming::FrameSec;	// 共通の刻み（EvsTestTiming.h）
	constexpr EEvsWeather WtfAllWeathers[] = { EEvsWeather::Clear, EEvsWeather::Cloudy, EEvsWeather::Rain };
	// 天候の移り変わり（4 秒）が終わるのに足りるコマ数（4 秒 + 余裕 0.5 秒）。
	const int32 WtfSettleFrames = FMath::CeilToInt32((EvsSkyLook::TransitionSeconds + 0.5) / FrameSec);

	EEvsWeather WtfPickOther(EEvsWeather Than)
	{
		for (const EEvsWeather Weather : WtfAllWeathers)
		{
			if (Weather != Than)
			{
				return Weather;
			}
		}
		return Than;
	}

	// 「ほかの天候」を 2 つ選ぶ（Than とも、お互いとも違う）。
	EEvsWeather WtfPickThird(EEvsWeather A, EEvsWeather B)
	{
		for (const EEvsWeather Weather : WtfAllWeathers)
		{
			if (Weather != A && Weather != B)
			{
				return Weather;
			}
		}
		return A;
	}

	void WtfTickFrames(FTestWorldWrapper& Wrapper, int32 Frames)
	{
		for (int32 Frame = 0; Frame < Frames; ++Frame)
		{
			Wrapper.TickTestWorld(FrameSec);
		}
	}

	// 見た目の度合いが、その天候の値になっているか。
	bool WtfParamsMatch(const EvsSkyLook::FWeatherParams& Params, EEvsWeather Weather)
	{
		const EvsSkyLook::FWeatherParams Want = EvsSkyLook::ParamsFor(Weather);
		return FMath::IsNearlyEqual(Params.SunScale, Want.SunScale, 1e-6) && FMath::IsNearlyEqual(Params.RainAmount, Want.RainAmount, 1e-6) &&
			FMath::IsNearlyEqual(Params.FogScale, Want.FogScale, 1e-6);
	}

	// 昼かどうか（6 時以上 18 時未満）。
	bool WtfIsDaytime(double Hours)
	{
		return Hours >= 6.0 && Hours < 18.0;
	}
}

// 境の前後（画面なし）：天候は 6 時間ごと、昼夜は 6 時と 18 時で、境のちょうど前後でも一つに決まり揺れない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldTimeBoundaryRulesTest, "Evs.Game.Rules.WorldTimeFix.Boundary", WtfFlags)
bool FEvsWorldTimeBoundaryRulesTest::RunTest(const FString& Parameters)
{
	constexpr double Eps = 1e-6;
	for (const int64 Seed : { int64(20261127), int64(1), int64(987654321) })
	{
		for (int32 Day = 0; Day < 8; ++Day)
		{
			// 境の直前と直後：直前は前の 6 時間の天候、直後は次の 6 時間の天候。
			for (const double Boundary : { 6.0, 12.0, 18.0 })
			{
				const EEvsWeather Before = EvsWorldTime::WeatherAt(Seed, Day, Boundary - Eps);
				const EEvsWeather After = EvsWorldTime::WeatherAt(Seed, Day, Boundary);
				const EEvsWeather AfterLater = EvsWorldTime::WeatherAt(Seed, Day, Boundary + Eps);
				const EEvsWeather PeriodBefore = EvsWorldTime::WeatherAt(Seed, Day, Boundary - 3.0);
				const EEvsWeather PeriodAfter = EvsWorldTime::WeatherAt(Seed, Day, Boundary + 3.0);
				if (Before != PeriodBefore || After != PeriodAfter || AfterLater != PeriodAfter)
				{
					AddError(FString::Printf(TEXT("種 %lld・%d 日目の %.0f 時の前後で、天候が 6 時間のまとまりと食い違う"), Seed, Day, Boundary));
				}
			}
			// 24 時の境：その日の最後（23.999 時）は、次の日の 0 時台とは別のまとまり。次の日の 0 時台は、次の日の最初のまとまり。
			const EEvsWeather Last = EvsWorldTime::WeatherAt(Seed, Day, 23.999);
			if (Last != EvsWorldTime::WeatherAt(Seed, Day, 18.0))
			{
				AddError(FString::Printf(TEXT("種 %lld・%d 日目の 23.999 時が 18 時のまとまりと違う"), Seed, Day));
			}
			if (EvsWorldTime::WeatherAt(Seed, Day + 1, 0.0) != EvsWorldTime::WeatherAt(Seed, Day + 1, 5.999))
			{
				AddError(FString::Printf(TEXT("種 %lld・%d 日目の 0 時と 5.999 時で天候が違う"), Seed, Day + 1));
			}
		}
	}

	// 通常の進み方（1 コマずつ）で 3 日分たどる：天候は 6 時間のまとまりの途中では変わらず、昼夜は 6 時と 18 時の 1 回ずつだけ替わる。
	constexpr int64 Seed = 20261127;
	double Hours = 0.0;
	int32 Day = 0;
	int32 DayNightFlips = 0;
	int32 WeatherChanges = 0;
	int32 WeatherChangesOffBoundary = 0;
	bool bWasDay = WtfIsDaytime(Hours);
	EEvsWeather PreviousWeather = EvsWorldTime::WeatherAt(Seed, Day, Hours);
	int32 PreviousPeriod = 0;
	for (int64 Step = 0; Step < 3 * 24 * 3600; ++Step)
	{
		EvsWorldTime::Advance(Hours, Day, FrameSec);
		const int32 Period = Day * 4 + FMath::FloorToInt32(Hours / EvsWorldTime::WeatherPeriodHours);
		const EEvsWeather Weather = EvsWorldTime::WeatherAt(Seed, Day, Hours);
		if (Weather != PreviousWeather)
		{
			++WeatherChanges;
			if (Period == PreviousPeriod)
			{
				++WeatherChangesOffBoundary;	// 同じ 6 時間のまとまりの中で変わった
			}
		}
		if (Period < PreviousPeriod)
		{
			AddError(TEXT("6 時間のまとまりの番号が戻った"));
			break;
		}
		PreviousWeather = Weather;
		PreviousPeriod = Period;
		const bool bIsDay = WtfIsDaytime(Hours);
		if (bIsDay != bWasDay)
		{
			++DayNightFlips;
			bWasDay = bIsDay;
		}
		// 太陽の高さの正負と昼夜が合う（境の ±1e-3 時間は丸めの揺れを避けて見ない）。
		if (FMath::Abs(Hours - 6.0) > 1e-3 && FMath::Abs(Hours - 18.0) > 1e-3 && (EvsWorldTime::SunElevationDeg(Hours) > 0.0) != bIsDay)
		{
			AddError(FString::Printf(TEXT("%.4f 時で、昼夜と太陽の高さの正負が食い違う"), Hours));
			break;
		}
	}
	TestEqual(TEXT("同じ 6 時間のまとまりの中では天候が変わらない"), WeatherChangesOffBoundary, 0);
	TestTrue(FString::Printf(TEXT("3 日（12 のまとまり）で天候が変わる回数は 11 回以下（%d 回）"), WeatherChanges), WeatherChanges <= 11);
	TestEqual(TEXT("3 日で昼夜は 6 回（日の出と日の入り 3 日分）だけ替わる"), DayNightFlips, 6);

	// 見た目：境の前後は同じ天候ならなめらかにつながる（1 コマごとの明るさの変化が小さい）。24 時をまたぐところも切れない。
	for (const EEvsWeather Weather : WtfAllWeathers)
	{
		for (const double Boundary : { 0.0, 6.0, 12.0, 18.0, 24.0 })
		{
			const double Before = EvsSkyLook::Brightness(EvsSkyLook::Compute(Boundary - 1e-3, Weather));
			const double After = EvsSkyLook::Brightness(EvsSkyLook::Compute(Boundary + 1e-3, Weather));
			if (FMath::Abs(After - Before) > 0.02)
			{
				AddError(FString::Printf(TEXT("%.0f 時の前後で明るさが跳ぶ（%s：%.4f → %.4f）"), Boundary, EvsWorldTime::WeatherName(Weather), Before, After));
			}
		}
		// 24 時と 0 時は同じ時刻：同じ見た目。
		const EvsSkyLook::FLook Late = EvsSkyLook::Compute(24.0, Weather);
		const EvsSkyLook::FLook Early = EvsSkyLook::Compute(0.0, Weather);
		TestTrue(TEXT("24 時と 0 時は同じ見た目"), FMath::IsNearlyEqual(EvsSkyLook::Brightness(Late), EvsSkyLook::Brightness(Early), 1e-9) && Late.FogColor.Equals(Early.FogColor, 1e-6f));
	}
	return true;
}

// 世界の中：時間を飛ばした後（宿で朝まで・読み込み）に、天候と見た目が一つに決まり、通常に進めたときと同じになる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldTimeJumpLoopTest, "Evs.Game.Loop.WorldTimeFix.Jump", WtfFlags)
bool FEvsWorldTimeJumpLoopTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper Wrapper;
	if (!TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)) ||
		!TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithEveryone(Wrapper)))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	UWorld* World = Wrapper.GetTestWorld();
	UEvsWorldTimeSubsystem* Time = World->GetSubsystem<UEvsWorldTimeSubsystem>();
	UEvsProgressSubsystem* Progress = World->GetGameInstance()->GetSubsystem<UEvsProgressSubsystem>();
	UEvsSaveSubsystem* Save = World->GetGameInstance()->GetSubsystem<UEvsSaveSubsystem>();
	if (TestNotNull(TEXT("時刻の仕組み"), Time) && TestNotNull(TEXT("進行の役"), Progress) && TestNotNull(TEXT("保存の役"), Save))
	{
		const int64 Seed = Time->WeatherSeed;

		// (1) 宿：夜に泊まって次の朝へ。天候は、その朝（6 時）の自然な天候で、見た目も一つに決まる。
		Progress->DayIndex = 3;
		Time->SetHours(22.0);
		TestEqual(TEXT("泊まる前の天候は 3 日目の 22 時の天候"), Time->GetWeather(), EvsWorldTime::WeatherAt(Seed, 3, 22.0));
		const int32 Slept = Time->SleepUntilMorning();
		TestEqual(TEXT("夜に泊まると 1 日進む"), Slept, 1);
		TestTrue(TEXT("次の日の朝 6 時になる"), Time->GetDay() == 4 && FMath::IsNearlyEqual(Time->GetHours(), EvsWorldTime::MorningHour, 1e-9));
		TestEqual(TEXT("泊まった後の天候は 4 日目の朝の天候"), Time->GetWeather(), EvsWorldTime::WeatherAt(Seed, 4, EvsWorldTime::MorningHour));
		TestEqual(TEXT("固定していなければ、いまの天候は自然な天候"), Time->GetEffectiveWeather(), Time->GetWeather());
		WtfTickFrames(Wrapper, WtfSettleFrames);
		TestTrue(TEXT("朝を迎えた後は昼として扱う（太陽が地平線より上）"), WtfIsDaytime(Time->GetHours()) && EvsWorldTime::SunElevationDeg(Time->GetHours()) > 0.0);
		TestFalse(TEXT("数秒たてば、見た目の移り変わりは終わっている"), Time->IsWeatherTransitioning());
		TestTrue(TEXT("見た目の度合いは、いまの天候の値"), WtfParamsMatch(Time->GetCurrentWeatherParams(), Time->GetEffectiveWeather()));

		// (2) 夜明け前に泊まると、同じ日の朝。
		Time->SetHours(3.0);
		const int32 DayBeforeSleep = Time->GetDay();
		TestEqual(TEXT("夜明け前に泊まると 0 日進む"), Time->SleepUntilMorning(), 0);
		TestTrue(TEXT("同じ日の朝 6 時になる"), Time->GetDay() == DayBeforeSleep && FMath::IsNearlyEqual(Time->GetHours(), EvsWorldTime::MorningHour, 1e-9));

		// (3) 時間を飛ばした先と、通常に進めて着いた先で、同じ時刻なら同じ天候・同じ見た目（昼夜・天候の境から離れた時刻で比べる）。
		for (const double Target : { 0.5, 6.5, 12.25, 18.5, 23.5 })
		{
			Progress->DayIndex = 5;
			Time->SetHours(Target);
			Time->SnapLook();
			Wrapper.TickTestWorld(FrameSec);
			const EEvsWeather Jumped = Time->GetEffectiveWeather();

			// 0.05 ゲーム時間（3 秒）手前から通常に進めて着く。
			Progress->DayIndex = 5;
			Time->SetHours(Target - 0.05);
			Time->SnapLook();
			WtfTickFrames(Wrapper, FMath::RoundToInt32(0.05 * EvsWorldTime::SecondsPerGameHour / FrameSec));
			TestTrue(FString::Printf(TEXT("%.2f 時：通常に進めて着いた時刻が合う（%.4f）"), Target, Time->GetHours()), FMath::Abs(Time->GetHours() - Target) < 0.01);
			TestEqual(FString::Printf(TEXT("%.2f 時：飛ばしても通常に進めても同じ天候"), Target), Time->GetEffectiveWeather(), Jumped);
			WtfTickFrames(Wrapper, WtfSettleFrames);
			// 同じ時刻・同じ天候なら、見た目の値も同じ（飛ばして着いた側は、その時刻と天候から決まる値を直に求める）。
			const EvsSkyLook::FLook JumpedLook = EvsSkyLook::Compute(Time->GetHours(), EvsSkyLook::ParamsFor(Jumped));
			TestTrue(FString::Printf(TEXT("%.2f 時：同じ昼夜・天候なら見た目の値も同じ"), Target), WtfParamsMatch(Time->GetCurrentWeatherParams(), Jumped) &&
				FMath::IsNearlyEqual(EvsSkyLook::Brightness(Time->GetCurrentLook()), EvsSkyLook::Brightness(JumpedLook), 1e-6));
		}

		// (4) 読み込み：保存した時刻へ戻り、いまの天候はその時刻の自然な天候に決まる。固定は保存しないので、読み込むと解ける。
		Progress->DayIndex = 9;
		Time->SetHours(14.0);
		FString Error;
		const FString Slot = TEXT("test_world_time_jump");
		if (TestTrue(TEXT("保存できる"), Save->SaveToSlot(Slot, FVector::ZeroVector, Error)))
		{
			const EEvsWeather SavedNatural = EvsWorldTime::WeatherAt(Seed, 9, 14.0);
			Progress->DayIndex = 2;
			Time->SetHours(1.0);
			Time->FixWeather(WtfPickOther(SavedNatural));
			FVector Location;
			TestTrue(TEXT("読み込める"), Save->LoadFromSlot(Slot, Location, Error));
			Time->OnWorldStateReplaced();	// 読み込みの後に、ゲームの本体（AEvsGameMode）が呼ぶ
			TestTrue(TEXT("読み込むと保存した日と時刻へ戻る"), Time->GetDay() == 9 && FMath::IsNearlyEqual(Time->GetHours(), 14.0, 1e-6));
			TestFalse(TEXT("読み込むと固定は解ける（固定は保存しない）"), Time->IsWeatherFixed());
			TestEqual(TEXT("読み込んだ後の天候は、その時刻の自然な天候"), Time->GetEffectiveWeather(), SavedNatural);
			TestFalse(TEXT("読み込んだ直後は、移り変わりの途中ではなく、すぐ合っている"), Time->IsWeatherTransitioning());
			TestTrue(TEXT("見た目の度合いも読み込んだ時刻の天候の値"), WtfParamsMatch(Time->GetCurrentWeatherParams(), SavedNatural));
			IFileManager::Get().Delete(*UEvsSaveSubsystem::GetSlotPath(Slot));
		}
	}
	Wrapper.DestroyTestWorld(true);
	return true;
}

// 世界の中：境をまたぐ間、いまの天候が 1 回だけ替わる（揺れない）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldTimeBoundaryLoopTest, "Evs.Game.Loop.WorldTimeFix.BoundaryTick", WtfFlags)
bool FEvsWorldTimeBoundaryLoopTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper Wrapper;
	if (!TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)) ||
		!TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithEveryone(Wrapper)))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	UWorld* World = Wrapper.GetTestWorld();
	UEvsWorldTimeSubsystem* Time = World->GetSubsystem<UEvsWorldTimeSubsystem>();
	UEvsProgressSubsystem* Progress = World->GetGameInstance()->GetSubsystem<UEvsProgressSubsystem>();
	if (TestNotNull(TEXT("時刻の仕組み"), Time) && TestNotNull(TEXT("進行の役"), Progress))
	{
		const int64 Seed = Time->WeatherSeed;
		// 5.99・11.99・17.99・23.99 時の少し手前から、境を越えて 0.02 ゲーム時間（1.2 秒）進める。
		for (const double Start : { 5.99, 11.99, 17.99, 23.99 })
		{
			Progress->DayIndex = 4;
			Time->SetHours(Start);
			Time->SnapLook();
			int32 Changes = 0;
			int32 DayNightFlips = 0;
			EEvsWeather Previous = Time->GetEffectiveWeather();
			bool bWasDay = WtfIsDaytime(Time->GetHours());
			bool bConsistent = true;
			const int32 Frames = FMath::RoundToInt32(0.02 * EvsWorldTime::SecondsPerGameHour / FrameSec);
			for (int32 Frame = 0; Frame < Frames; ++Frame)
			{
				Wrapper.TickTestWorld(FrameSec);
				const EEvsWeather Now = Time->GetEffectiveWeather();
				Changes += (Now != Previous) ? 1 : 0;
				Previous = Now;
				const bool bIsDay = WtfIsDaytime(Time->GetHours());
				DayNightFlips += (bIsDay != bWasDay) ? 1 : 0;
				bWasDay = bIsDay;
				// いまの天候は、いまの日・時刻から決まる天候と常に同じ。
				bConsistent = bConsistent && Now == EvsWorldTime::WeatherAt(Seed, Time->GetDay(), Time->GetHours());
			}
			TestTrue(FString::Printf(TEXT("%.2f 時から境をまたいでも、天候は食い違わない"), Start), bConsistent);
			TestTrue(FString::Printf(TEXT("%.2f 時から境をまたぐ間、天候が替わるのは多くて 1 回（%d 回）"), Start, Changes), Changes <= 1);
			const bool bDayBoundary = (Start > 5.0 && Start < 6.0) || (Start > 17.0 && Start < 18.0);
			TestEqual(FString::Printf(TEXT("%.2f 時から境をまたぐ間、昼夜が替わる回数"), Start), DayNightFlips, bDayBoundary ? 1 : 0);
		}
		// 23.99 時を越えると日が進む。
		TestEqual(TEXT("24 時を越えて次の日になる"), Time->GetDay(), 5);
	}
	Wrapper.DestroyTestWorld(true);
	return true;
}

// 世界の中：天候の固定と解除。【仮】固定している間は自然な変化で上書きしない。解除すると、その時刻の自然な天候へ 4 秒かけて戻る。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldTimeFixLoopTest, "Evs.Game.Loop.WorldTimeFix.Fix", WtfFlags)
bool FEvsWorldTimeFixLoopTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper Wrapper;
	if (!TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)) ||
		!TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithEveryone(Wrapper)))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	UWorld* World = Wrapper.GetTestWorld();
	UEvsWorldTimeSubsystem* Time = World->GetSubsystem<UEvsWorldTimeSubsystem>();
	UEvsProgressSubsystem* Progress = World->GetGameInstance()->GetSubsystem<UEvsProgressSubsystem>();
	if (TestNotNull(TEXT("時刻の仕組み"), Time) && TestNotNull(TEXT("進行の役"), Progress))
	{
		Progress->DayIndex = 2;
		Time->SetHours(12.5);
		const EEvsWeather Natural = Time->GetWeather();
		const EEvsWeather Fixed = WtfPickOther(Natural);
		Time->SnapLook();
		Wrapper.TickTestWorld(FrameSec);
		TestFalse(TEXT("はじめは固定していない"), Time->IsWeatherFixed());
		TestEqual(TEXT("固定していなければ、いまの天候は自然な天候"), Time->GetEffectiveWeather(), Natural);

		// 固定する：いまの天候が替わり、自然な天候は変わらず、4 秒かけて移る。
		Time->FixWeather(Fixed);
		TestTrue(TEXT("固定している"), Time->IsWeatherFixed());
		TestEqual(TEXT("いまの天候は固定した天候"), Time->GetEffectiveWeather(), Fixed);
		TestEqual(TEXT("自然な天候は固定の影響を受けない"), Time->GetWeather(), Natural);
		WtfTickFrames(Wrapper, 2 * 60);	// 2 秒
		const double NaturalSun = EvsSkyLook::ParamsFor(Natural).SunScale;
		const double FixedSun = EvsSkyLook::ParamsFor(Fixed).SunScale;
		const double MidSun = Time->GetCurrentWeatherParams().SunScale;
		TestTrue(TEXT("固定した直後は移り変わりの途中"), Time->IsWeatherTransitioning());
		TestTrue(FString::Printf(TEXT("途中の太陽の通り %.3f は、前と後の間"), MidSun), MidSun > FMath::Min(NaturalSun, FixedSun) && MidSun < FMath::Max(NaturalSun, FixedSun));
		WtfTickFrames(Wrapper, WtfSettleFrames);
		TestFalse(TEXT("数秒たてば移り変わりは終わる"), Time->IsWeatherTransitioning());
		TestTrue(TEXT("見た目は固定した天候"), WtfParamsMatch(Time->GetCurrentWeatherParams(), Fixed));

		// 固定中：時刻が自然な天候の境を越えても、宿で朝まで進めても、固定した天候のまま。
		for (const double Hours : { 0.5, 6.5, 12.5, 18.5 })
		{
			for (const int32 Day : { 3, 4, 5 })
			{
				Progress->DayIndex = Day;
				Time->SetHours(Hours);
				Wrapper.TickTestWorld(FrameSec);
				if (!Time->IsWeatherFixed() || Time->GetEffectiveWeather() != Fixed)
				{
					AddError(FString::Printf(TEXT("固定中に %d 日目 %.1f 時で天候が上書きされた"), Day, Hours));
				}
			}
		}
		Time->SleepUntilMorning();
		WtfTickFrames(Wrapper, WtfSettleFrames);
		TestTrue(TEXT("宿で朝まで進めても固定は保たれる"), Time->IsWeatherFixed() && Time->GetEffectiveWeather() == Fixed && WtfParamsMatch(Time->GetCurrentWeatherParams(), Fixed));

		// 解除：その時刻の自然な天候へ戻る。いきなり切り替えず、4 秒かけて移る。
		const EEvsWeather NaturalNow = Time->GetWeather();
		Time->FixWeather(WtfPickOther(NaturalNow));	// 自然な天候と違う固定にしてから解く
		WtfTickFrames(Wrapper, WtfSettleFrames);
		const EEvsWeather HeldFixed = Time->GetEffectiveWeather();
		const double HeldSun = Time->GetCurrentWeatherParams().SunScale;
		Time->ReleaseWeatherFix();
		TestFalse(TEXT("解除すると固定していない"), Time->IsWeatherFixed());
		TestEqual(TEXT("解除すると、いまの天候はその時刻の自然な天候"), Time->GetEffectiveWeather(), NaturalNow);
		TestTrue(TEXT("解除した瞬間は、見た目がまだ固定のまま（いきなり切り替えない）"), FMath::IsNearlyEqual(Time->GetCurrentWeatherParams().SunScale, HeldSun, 1e-9));
		WtfTickFrames(Wrapper, 2 * 60);
		const double BackSun = EvsSkyLook::ParamsFor(NaturalNow).SunScale;
		const double MidBack = Time->GetCurrentWeatherParams().SunScale;
		TestTrue(TEXT("解除した後は移り変わりの途中"), Time->IsWeatherTransitioning());
		TestTrue(FString::Printf(TEXT("途中の太陽の通り %.3f は、固定の天候（%s）と自然な天候の間"), MidBack, EvsWorldTime::WeatherName(HeldFixed)),
			MidBack > FMath::Min(HeldSun, BackSun) && MidBack < FMath::Max(HeldSun, BackSun));
		WtfTickFrames(Wrapper, WtfSettleFrames);
		TestFalse(TEXT("数秒たてば戻り終わる"), Time->IsWeatherTransitioning());
		TestTrue(TEXT("見た目は自然な天候"), WtfParamsMatch(Time->GetCurrentWeatherParams(), NaturalNow));
		Time->ReleaseWeatherFix();	// 固定していないときに解いても、何も起きない
		TestFalse(TEXT("固定していないときの解除は何もしない（移り変わりも始まらない）"), Time->IsWeatherTransitioning());
		Wrapper.TickTestWorld(FrameSec);
		TestFalse(TEXT("解除を重ねても移り変わりは起きない"), Time->IsWeatherTransitioning());

		// 移り変わりの途中の固定・解除：途中の見た目から、新しい目標へ向かう（飛ばない）。
		const EEvsWeather NaturalA = Time->GetWeather();
		const EEvsWeather FirstFix = WtfPickOther(NaturalA);
		const EEvsWeather SecondFix = WtfPickThird(NaturalA, FirstFix);
		Time->FixWeather(FirstFix);
		WtfTickFrames(Wrapper, 60);	// 1 秒：途中
		const double SunAtSwitch = Time->GetCurrentWeatherParams().SunScale;
		Time->FixWeather(SecondFix);	// 固定したまま天候だけ替える
		Wrapper.TickTestWorld(FrameSec);
		TestTrue(TEXT("途中で固定を替えても、見た目は飛ばず前の途中の値の近くから動く"), FMath::Abs(Time->GetCurrentWeatherParams().SunScale - SunAtSwitch) < 0.05);
		WtfTickFrames(Wrapper, WtfSettleFrames);
		TestTrue(TEXT("固定を替えた先の天候へ落ち着く"), Time->IsWeatherFixed() && WtfParamsMatch(Time->GetCurrentWeatherParams(), SecondFix));
		Time->ReleaseWeatherFix();
		WtfTickFrames(Wrapper, 60);
		Time->FixWeather(SecondFix);	// 戻る途中でもう一度固定
		WtfTickFrames(Wrapper, WtfSettleFrames);
		TestTrue(TEXT("戻る途中で固定し直しても、その天候へ落ち着く"), WtfParamsMatch(Time->GetCurrentWeatherParams(), SecondFix));

		// 固定は保存しない：読み込み・はじめからの後（OnWorldStateReplaced）で解け、見た目はすぐ自然な天候に合う。
		TestTrue(TEXT("ここまで固定している"), Time->IsWeatherFixed());
		Time->OnWorldStateReplaced();
		TestFalse(TEXT("世界の状態が丸ごと替わると、固定は解ける"), Time->IsWeatherFixed());
		TestFalse(TEXT("そのとき移り変わりの途中にならない"), Time->IsWeatherTransitioning());
		TestTrue(TEXT("見た目は自然な天候にすぐ合う"), WtfParamsMatch(Time->GetCurrentWeatherParams(), Time->GetWeather()));
	}
	Wrapper.DestroyTestWorld(true);
	return true;
}

#endif
