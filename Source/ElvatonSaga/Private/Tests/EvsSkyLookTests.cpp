// 空と明るさと雨の見た目の試験（仕様書 04.11・04.12、利用者の決定 2026-12-06）。
// 純粋な関数（EvsSkyLook）で、昼と夜・朝夕の赤み・夜の下限・くもりと雨の暗さ・雨粒の量・移り変わりの途中を確かめる。
// 画面での見え方（色の好み・雨粒の見やすさ）は手での確認。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "EvsGameRules.h"
#include "EvsGameFramework.h"
#include "EvsUnitSubsystem.h"
#include "EvsSkyLook.h"
#include "EvsWorldTimeSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsSkyLookTest
{
	const EAutomationTestFlags Flags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
	constexpr EEvsWeather AllWeathers[] = { EEvsWeather::Clear, EEvsWeather::Cloudy, EEvsWeather::Rain };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsSkyLookRulesTest, "Evs.Game.Rules.SkyLook", EvsSkyLookTest::Flags)
bool FEvsSkyLookRulesTest::RunTest(const FString& Parameters)
{
	using namespace EvsSkyLook;
	const FLook Noon = Compute(12.0, EEvsWeather::Clear);
	const FLook Midnight = Compute(0.0, EEvsWeather::Clear);

	// 屋根の下では雨粒を出さない（DEC-346(10)）。
	TestEqual(TEXT("屋根の下は 0"), RainDropCountUnder(1.0, true), 0);
	for (const double Amount : { 0.0, 0.3, 1.0 })
	{
		TestEqual(TEXT("屋根の外は、雨の量のとおり"), RainDropCountUnder(Amount, false), RainDropCount(Amount));
	}

	// (a) 昼は夜より明るい。
	TestTrue(TEXT("昼は夜より明るい"), Brightness(Noon) > Brightness(Midnight) * 2.0);
	TestTrue(TEXT("昼は太陽が強く、夜は太陽が無い"), Noon.SunScale > 0.9 && Midnight.SunScale < 0.01);

	// (b) 朝夕は赤みがある（昼より赤い）。
	for (const double Hours : { 6.5, 17.5 })
	{
		const FLook Dusk = Compute(Hours, EEvsWeather::Clear);
		TestTrue(FString::Printf(TEXT("%.1f 時の太陽は昼より赤みがある"), Hours), Warmth(Dusk.SunColor) > Warmth(Noon.SunColor) + 0.2);
		TestTrue(FString::Printf(TEXT("%.1f 時の霧は昼より赤みがある"), Hours), Warmth(Dusk.FogColor) > Warmth(Noon.FogColor));
	}
	TestTrue(TEXT("夜の空と月は青い"), Midnight.MoonColor.B > Midnight.MoonColor.R && Midnight.FogColor.B > Midnight.FogColor.R);

	// (c) 夜も下限より明るい（どの天候でも、どの時刻でも）。
	for (const EEvsWeather Weather : EvsSkyLookTest::AllWeathers)
	{
		for (double Hours = 0.0; Hours < 24.0; Hours += 0.25)
		{
			const double Value = Brightness(Compute(Hours, Weather));
			if (Value <= NightBrightnessFloor)
			{
				AddError(FString::Printf(TEXT("%.2f 時（%s）の明るさ %.3f が下限 %.2f 以下"), Hours, EvsWorldTime::WeatherName(Weather), Value, NightBrightnessFloor));
				break;
			}
		}
	}

	// (d) くもり・雨は晴れより暗い（昼）。夜の月も弱まる。
	const double ClearNoon = Brightness(Noon);
	const double CloudyNoon = Brightness(Compute(12.0, EEvsWeather::Cloudy));
	const double RainNoon = Brightness(Compute(12.0, EEvsWeather::Rain));
	TestTrue(TEXT("くもりは晴れより暗い"), CloudyNoon < ClearNoon);
	TestTrue(TEXT("雨はくもりより暗い"), RainNoon < CloudyNoon);
	TestTrue(TEXT("雨の霧は晴れより濃い"), Compute(12.0, EEvsWeather::Rain).FogDensityScale > Noon.FogDensityScale);
	TestTrue(TEXT("夜でも、雨の夜は晴れの夜より暗い"), Brightness(Compute(0.0, EEvsWeather::Rain)) < Brightness(Midnight));

	// (e) 雨のときだけ雨粒の量が 0 より多い。
	TestTrue(TEXT("雨のとき、雨の量が 0 より多い"), Compute(12.0, EEvsWeather::Rain).RainAmount > 0.0 && RainDropCount(Compute(12.0, EEvsWeather::Rain).RainAmount) > 0);
	TestTrue(TEXT("晴れ・くもりでは雨粒が 0"), RainDropCount(Noon.RainAmount) == 0 && RainDropCount(Compute(12.0, EEvsWeather::Cloudy).RainAmount) == 0);
	TestTrue(TEXT("雨粒の数は上限を超えない"), RainDropCount(1.0) == MaxRainDrops && RainDropCount(5.0) == MaxRainDrops && RainDropCount(-1.0) == 0);

	// (f) 移り変わりの途中は、前と後の間。
	const FWeatherParams Sunny = ParamsFor(EEvsWeather::Clear);
	const FWeatherParams Rainy = ParamsFor(EEvsWeather::Rain);
	const FWeatherParams Half = Lerp(Sunny, Rainy, 0.5);
	TestTrue(TEXT("途中の太陽の通りは前と後の間"), Half.SunScale < Sunny.SunScale && Half.SunScale > Rainy.SunScale);
	TestTrue(TEXT("途中の雨の量は前と後の間"), Half.RainAmount > Sunny.RainAmount && Half.RainAmount < Rainy.RainAmount);
	TestTrue(TEXT("途中の霧は前と後の間"), Half.FogScale > Sunny.FogScale && Half.FogScale < Rainy.FogScale);
	const double HalfBrightness = Brightness(Compute(12.0, Half));
	TestTrue(TEXT("途中の明るさは前と後の間"), HalfBrightness < ClearNoon && HalfBrightness > RainNoon);
	TestTrue(TEXT("度合い 0 は前、1 は後、範囲の外は丸める"), Lerp(Sunny, Rainy, 0.0).RainAmount == 0.0 && Lerp(Sunny, Rainy, 1.0).RainAmount == Rainy.RainAmount && Lerp(Sunny, Rainy, 9.0).RainAmount == Rainy.RainAmount && Lerp(Sunny, Rainy, -9.0).RainAmount == 0.0);

	// (g) 同じ入力から同じ値。
	const FLook A = Compute(7.3, EEvsWeather::Cloudy);
	const FLook B = Compute(7.3, EEvsWeather::Cloudy);
	TestTrue(TEXT("同じ入力から同じ値"), A.SunScale == B.SunScale && A.SunColor == B.SunColor && A.SkyColor == B.SkyColor && A.FogColor == B.FogColor && A.MoonScale == B.MoonScale && A.FogDensityScale == B.FogDensityScale);

	// 色と倍率は、どの時刻・天候でも有限で、負にならない。
	for (const EEvsWeather Weather : EvsSkyLookTest::AllWeathers)
	{
		for (double Hours = 0.0; Hours < 24.0; Hours += 0.5)
		{
			const FLook L = Compute(Hours, Weather);
			const bool bOk = FMath::IsFinite(L.SunScale) && L.SunScale >= 0.0 && L.MoonScale >= 0.0 && L.SkyScale > 0.0 &&
				L.FogDensityScale > 0.0 && L.SunColor.R >= 0.f && L.FogColor.B >= 0.f && L.RainAmount >= 0.0 && L.RainAmount <= 1.0;
			if (!bOk)
			{
				AddError(FString::Printf(TEXT("%.1f 時（%s）に範囲外の値がある"), Hours, EvsWorldTime::WeatherName(Weather)));
				break;
			}
		}
	}
	return true;
}

// 世界の中：天候を雨に固定すると、雨粒の部品が作られて落ちず、数秒かけて雨へ移り、止むと雨粒が消える。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsSkyLookLoopTest, "Evs.Game.Loop.SkyLook", EvsSkyLookTest::Flags)
bool FEvsSkyLookLoopTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper Wrapper;
	if (!TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)) ||
		!TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithPair(Wrapper)))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	UWorld* World = Wrapper.GetTestWorld();
	UEvsWorldTimeSubsystem* Time = World->GetSubsystem<UEvsWorldTimeSubsystem>();
	if (TestNotNull(TEXT("時刻の仕組み"), Time))
	{
		Time->SetHours(12.0);
		Time->FixWeather(EEvsWeather::Clear);
		Time->SnapLook();
		Wrapper.TickTestWorld(0.1f);
		TestEqual(TEXT("晴れでは雨粒を降らさない"), Time->GetActiveRainDrops(), 0);
		TestFalse(TEXT("晴れで落ち着いている間は、移り変わりの途中ではない"), Time->IsWeatherTransitioning());
		const double ClearSun = Time->GetCurrentWeatherParams().SunScale;

		Time->FixWeather(EEvsWeather::Rain);
		// 0.1 秒ずつ 10 回（1 秒。1 コマの上限は 0.1 秒。DEC-348）：まだ移り変わりの途中で、前と後の間にいる。
		for (int32 Frame = 0; Frame < 10; ++Frame)
		{
			Wrapper.TickTestWorld(0.1f);
		}
		const EvsSkyLook::FWeatherParams Mid = Time->GetCurrentWeatherParams();
		TestTrue(TEXT("天候が変わった直後は、移り変わりの途中"), Time->IsWeatherTransitioning());
		TestTrue(FString::Printf(TEXT("途中の太陽の通り %.2f は、晴れと雨の間"), Mid.SunScale), Mid.SunScale < ClearSun && Mid.SunScale > EvsSkyLook::ParamsFor(EEvsWeather::Rain).SunScale);
		TestTrue(TEXT("雨粒の部品が作られた"), Time->HasRainComponent());
		for (int32 Frame = 0; Frame < 60; ++Frame)
		{
			Wrapper.TickTestWorld(0.1f);
		}
		TestFalse(TEXT("数秒たてば移り変わりは終わる"), Time->IsWeatherTransitioning());
		TestEqual(TEXT("雨では雨粒が最大数降る"), Time->GetActiveRainDrops(), EvsSkyLook::MaxRainDrops);
		// 屋根の下（建物・ダンジョンの中）では止み、出るとまた降る。空の見た目は変えない（DEC-346(10)）。
		Time->SetUnderRoofOverride(true);
		for (int32 Frame = 0; Frame < 3; ++Frame) { Wrapper.TickTestWorld(0.1f); }
		TestEqual(TEXT("屋根の下では雨粒が 0"), Time->GetActiveRainDrops(), 0);
		TestEqual(TEXT("天候は雨のまま"), Time->GetEffectiveWeather(), EEvsWeather::Rain);
		Time->SetUnderRoofOverride(TOptional<bool>());
		if (AEvsGameMode* GameMode = World->GetAuthGameMode<AEvsGameMode>())
		{
			EvsTravel::FDungeonSite Site;
			Site.Id = TEXT("roof_test");
			Site.HalfSizeM = FVector2D(20.0, 20.0);
			const FVector Leader = World->GetSubsystem<UEvsUnitSubsystem>()->GetLeaderLocation();
			Site.Center = FVector2D(Leader.X * 0.01, Leader.Y * 0.01);
			GameMode->SetTravelDungeons({ Site });
			for (int32 Frame = 0; Frame < 3; ++Frame) { Wrapper.TickTestWorld(0.1f); }
			TestTrue(TEXT("ダンジョンの中は屋根の下"), Time->IsUnderRoof() && Time->GetActiveRainDrops() == 0);
			GameMode->SetTravelDungeons({});
		}
		for (int32 Frame = 0; Frame < 3; ++Frame) { Wrapper.TickTestWorld(0.1f); }
		TestEqual(TEXT("外へ出ると、また降る"), Time->GetActiveRainDrops(), EvsSkyLook::MaxRainDrops);
		TestTrue(TEXT("雨では太陽の通りが雨の値"), FMath::IsNearlyEqual(Time->GetCurrentWeatherParams().SunScale, EvsSkyLook::ParamsFor(EEvsWeather::Rain).SunScale, 1e-6));

		Time->FixWeather(EEvsWeather::Clear);
		for (int32 Frame = 0; Frame < 70; ++Frame)
		{
			Wrapper.TickTestWorld(0.1f);
		}
		TestEqual(TEXT("晴れに戻れば雨粒は 0"), Time->GetActiveRainDrops(), 0);
		TestTrue(TEXT("晴れに戻れば太陽の通りも戻る"), FMath::IsNearlyEqual(Time->GetCurrentWeatherParams().SunScale, ClearSun, 1e-6));

		// 時刻を飛ばしても（宿・読み込み）、落ちずに見た目が合う。
		Time->SetHours(0.0);
		Wrapper.TickTestWorld(0.1f);
		TestTrue(TEXT("夜でも明るさの下限を割らない"), EvsSkyLook::Brightness(Time->GetCurrentLook()) > EvsSkyLook::NightBrightnessFloor);
		Time->ReleaseWeatherFix();
	}
	Wrapper.DestroyTestWorld(true);
	return true;
}

#endif
