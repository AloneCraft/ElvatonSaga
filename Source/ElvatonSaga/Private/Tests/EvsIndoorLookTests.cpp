// ダンジョンと建物の中の暗さの試験（DEC-345・436、手引き 47）。
// 確かめるのは外から見える結果：中で暗くなり光が付くこと、出て 1 秒以内に戻ること、太陽と取り合わないこと、対象になる所とならない所。
// 画の見え方（暗すぎないか・壁の向こうの漏れ）は、手で見る。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/PostProcessComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "EvsGameFramework.h"
#include "EvsGameRules.h"
#include "EvsIndoorLook.h"
#include "EvsUnitSubsystem.h"
#include "EvsWorldActors.h"
#include "EvsWorldTimeSubsystem.h"
#include "GameFramework/CharacterMovementComponent.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsIndoorLookTest
{
	const EAutomationTestFlags Flags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	struct FRig
	{
		FTestWorldWrapper Wrapper;
		UWorld* World = nullptr;
		AEvsGameMode* GameMode = nullptr;
		UEvsUnitSubsystem* Units = nullptr;
		UEvsWorldTimeSubsystem* Time = nullptr;
		UEvsIndoorLookSubsystem* Indoor = nullptr;

		// 場面のデータの物から遠い所に主人公を置き、晴れの昼にする。
		bool Open(FAutomationTestBase& Test, const FVector& At)
		{
			if (Test.TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)) && Test.TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithPair(Wrapper)))
			{
				World = Wrapper.GetTestWorld();
				GameMode = World->GetAuthGameMode<AEvsGameMode>();
				Units = World->GetSubsystem<UEvsUnitSubsystem>();
				Time = World->GetSubsystem<UEvsWorldTimeSubsystem>();
				Indoor = World->GetSubsystem<UEvsIndoorLookSubsystem>();
				if (Test.TestTrue(TEXT("仕組みがそろう"), GameMode && Units && Time && Indoor))
				{
					GameMode->SetTravelTowns({});
					GameMode->SetTravelDungeons({});
					Units->SetLeaderLocation(At);
					Time->SetHours(12.0);
					Time->FixWeather(EEvsWeather::Clear);
					Time->SnapLook();
					return true;
				}
			}
			Close(Test);
			return false;
		}
		void Close(FAutomationTestBase& Test)
		{
			Wrapper.ForwardErrorMessages(&Test);
			Wrapper.DestroyTestWorld(true);
		}
		// 0.05 秒ずつ進める。
		void Run(float Seconds)
		{
			const int32 Frames = FMath::RoundToInt32(Seconds / 0.05f);
			for (int32 Frame = 0; Frame < Frames; ++Frame)
			{
				Wrapper.TickTestWorld(0.05f);
			}
		}
		void PutDungeonAround(const FVector& At)
		{
			EvsTravel::FDungeonSite Site;
			Site.Id = TEXT("indoor_test");
			Site.Center = FVector2D(At.X * 0.01, At.Y * 0.01);
			Site.HalfSizeM = FVector2D(20.0, 20.0);
			GameMode->SetTravelDungeons({ Site });
		}
		float SunIntensity() const
		{
			for (TActorIterator<ADirectionalLight> It(World); It; ++It)
			{
				if (!It->ActorHasTag(TEXT("EVS_Moon")))
				{
					return It->GetLightComponent()->Intensity;
				}
			}
			return -1.f;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsIndoorLookRulesTest, "Evs.Game.Rules.IndoorLook", EvsIndoorLookTest::Flags)
bool FEvsIndoorLookRulesTest::RunTest(const FString& Parameters)
{
	using namespace EvsIndoorLook;
	const UEvsIndoorLookSettings* Settings = GetDefault<UEvsIndoorLookSettings>();
	const FEvsIndoorDarknessDef& Dark = Settings->Darkness;

	// 利用者が画を見て決めた暗さ（DEC-436）。
	TestTrue(TEXT("景色の明るさは、外の 0.2 倍"), FMath::IsNearlyEqual(SceneScale(Dark), 0.2f, 1e-4f));
	TestTrue(TEXT("まわりを見せる広さは 10m"), FMath::IsNearlyEqual(LampRadiusCm(Dark), 1000.f, 0.1f));

	// 主人公のまわりの光：外では 0。昼も夜も、外の光に合わせる。
	TestEqual(TEXT("外では光を出さない"), LampIntensity(Dark, 10.0, 1.f, 0.f), 0.f);
	TestTrue(TEXT("いちばん近い所は、外と同じ明るさに戻る"), FMath::IsNearlyEqual((10.f + LampIntensity(Dark, 10.0, 1.f, 1.f)) * SceneScale(Dark), 10.f, 0.01f));
	TestTrue(TEXT("外の光が弱い夜は、まわりの光も弱い"), LampIntensity(Dark, 3.0, 1.f, 1.f) < LampIntensity(Dark, 10.0, 1.f, 1.f));
	TestTrue(TEXT("天井のある所は、光を弱くする"), LampIntensity(Dark, 10.0, Settings->CoveredLampShare, 1.f) < LampIntensity(Dark, 10.0, 1.f, 1.f));

	// おかしな設定でも、範囲に収まる。
	const FEvsIndoorDarknessDef Broken(0.f, -5.f);
	TestTrue(TEXT("明るさ 0 の設定でも、真っ暗や無限の光にならない"), SceneScale(Broken) > 0.f && FMath::IsFinite(LampIntensity(Broken, 10.0, 1.f, 1.f)) && LampRadiusCm(Broken) > 0.f);
	TestEqual(TEXT("外の光が負でも、光は 0 を下回らない"), LampIntensity(Dark, -1.0, 1.f, 1.f), 0.f);

	// 移り変わり：設定の時間が長くても、行きも帰りも 1 秒以内。行き過ぎない。
	for (const float FadeSec : { 0.f, Settings->FadeSec, 30.f })
	{
		float In = 0.f;
		float Out = 1.f;
		for (int32 Frame = 0; Frame < 61; ++Frame)
		{
			In = StepWeight(In, true, 1.f / 60.f, FadeSec);
			Out = StepWeight(Out, false, 1.f / 60.f, FadeSec);
		}
		TestEqual(FString::Printf(TEXT("設定 %.1f 秒でも、1 秒で暗くなり終わる"), FadeSec), In, 1.f);
		TestEqual(FString::Printf(TEXT("設定 %.1f 秒でも、1 秒で戻り終わる"), FadeSec), Out, 0.f);
	}
	const float Half = StepWeight(0.f, true, Settings->FadeSec * 0.5f, Settings->FadeSec);
	TestTrue(TEXT("途中は、外と中の間"), Half > 0.f && Half < 1.f);
	TestTrue(TEXT("なめらかにしても、端は変わらない"), Ease(0.f) == 0.f && Ease(1.f) == 1.f && Ease(Half) > 0.f && Ease(Half) < 1.f);
	return true;
}

// ダンジョンへ入る → 暗くなって光が付く → 出ると 1 秒以内に戻る。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsIndoorLookLoopTest, "Evs.Game.Loop.IndoorLook", EvsIndoorLookTest::Flags)
bool FEvsIndoorLookLoopTest::RunTest(const FString& Parameters)
{
	using namespace EvsIndoorLookTest;
	const FVector Here(300000.0, 300000.0, 0.0);
	FRig Rig;
	if (!Rig.Open(*this, Here))
	{
		return false;
	}
	const UEvsIndoorLookSettings* Settings = GetDefault<UEvsIndoorLookSettings>();
	Rig.Run(0.5f);
	TestEqual(TEXT("外では暗くしない"), Rig.Indoor->GetDarkWeight(), 0.f);
	TestTrue(TEXT("外では部品を作らない"), Rig.Indoor->GetLamp() == nullptr && Rig.Indoor->GetSceneTint() == nullptr);
	const float SunBefore = Rig.SunIntensity();

	Rig.PutDungeonAround(Here);
	Rig.Run(0.3f);
	TestTrue(TEXT("入った直後は、移り変わりの途中"), Rig.Indoor->GetDarkWeight() > 0.f && Rig.Indoor->GetDarkWeight() < 1.f);
	Rig.Run(1.f);
	const UPointLightComponent* Lamp = Rig.Indoor->GetLamp();
	const UPostProcessComponent* Tint = Rig.Indoor->GetSceneTint();
	if (TestTrue(TEXT("ダンジョンの中では、暗さと光の部品がある"), Lamp && Tint))
	{
		TestTrue(TEXT("暗さが効いている"), Tint->bEnabled && Tint->bUnbound && FMath::IsNearlyEqual(Tint->BlendWeight, 1.f, 1e-4f));
		TestTrue(TEXT("設定の欄の暗さになる"), FMath::IsNearlyEqual(Tint->Settings.SceneColorTint.R, EvsIndoorLook::SceneScale(Settings->Darkness), 1e-4f));
		TestTrue(TEXT("設定の欄の広さになる"), FMath::IsNearlyEqual(Lamp->AttenuationRadius, EvsIndoorLook::LampRadiusCm(Settings->Darkness), 0.1f));
		TestTrue(TEXT("光が付いている"), Lamp->IsVisible() && Lamp->Intensity > 0.f);
		TestTrue(TEXT("光は影を落とさない"), Lamp->CastShadows == 0);
		TestTrue(TEXT("光は主人公の真上"), FVector::Dist2D(Lamp->GetComponentLocation(), Rig.Units->GetLeaderLocation()) < 1.0 && Lamp->GetComponentLocation().Z > Rig.Units->GetLeaderLocation().Z);
		TestTrue(TEXT("太陽の強さは変えない"), SunBefore > 0.f && FMath::IsNearlyEqual(Rig.SunIntensity(), SunBefore, SunBefore * 0.01f));

		const FVector Moved = Here + FVector(500.0, 300.0, 0.0);
		Rig.Units->SetLeaderLocation(Moved);
		Rig.Run(0.1f);
		TestTrue(TEXT("歩くと、光も付いて動く"), FVector::Dist2D(Lamp->GetComponentLocation(), Moved) < 1.0);

		// 場面のカメラが町の地点を映している間は、主人公が中にいても暗くしない。
		Rig.GameMode->SetSceneCameraAwayForTest(true);
		Rig.Run(1.f);
		TestTrue(TEXT("場面のカメラが別の地点を映している間は、暗くしない"), Rig.Indoor->GetPlace().bInside && Rig.Indoor->GetDarkWeight() == 0.f);
		Rig.GameMode->SetSceneCameraAwayForTest(false);
		Rig.Run(1.f);
		TestEqual(TEXT("主人公へ戻ると、また暗い"), Rig.Indoor->GetDarkWeight(), 1.f);

		// 飛んでいる間は、ダンジョンの範囲の上にいても暗くしない。中へ降りれば、また暗い。
		if (TestTrue(TEXT("飛び始める"), Rig.GameMode->FlyToPlace(FVector2D(Here.X * 0.01, Here.Y * 0.01))))
		{
			Rig.Run(1.f);
			TestTrue(TEXT("ダンジョンの上を飛んでいる間は、暗くしない"), Rig.GameMode->IsFlying() && Rig.Indoor->GetDarkWeight() == 0.f);
			Rig.GameMode->AdvanceFlight(1000.0);
			Rig.Run(1.f);
			TestTrue(TEXT("中へ降りると、また暗い"), !Rig.GameMode->IsFlying() && FMath::IsNearlyEqual(Rig.Indoor->GetDarkWeight(), 1.f));
		}

		// 外へ出る：1 秒以内に戻る（場所の確かめの間隔を含む）。
		Rig.GameMode->SetTravelDungeons({});
		Rig.Run(0.2f);
		TestTrue(TEXT("出た直後は、まだ途中（ぱっと切り替えない）"), Rig.Indoor->GetDarkWeight() > 0.f);
		Rig.Run(0.8f);
		TestEqual(TEXT("出て 1 秒で、外と同じ"), Rig.Indoor->GetDarkWeight(), 0.f);
		TestTrue(TEXT("暗さも光も消えている"), !Tint->bEnabled && !Lamp->IsVisible());
	}
	Rig.Close(*this);
	return true;
}

// 対象になる所：建物の中。ならない所：外、橋の下。紙の地図でカメラを預けている間は、中でも暗くしない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsIndoorLookPlacesTest, "Evs.Game.Loop.IndoorLookPlaces", EvsIndoorLookTest::Flags)
bool FEvsIndoorLookPlacesTest::RunTest(const FString& Parameters)
{
	using namespace EvsIndoorLookTest;
	const FVector Here(300000.0, -300000.0, 5000.0);
	FRig Rig;
	if (!Rig.Open(*this, Here))
	{
		return false;
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// 橋の板の下は外のまま。
	AEvsGeneratedActor* Deck = Rig.World->SpawnActor<AEvsGeneratedActor>(Here + FVector(0.0, 0.0, 600.0), FRotator::ZeroRotator, Params);
	Deck->Kind = TEXT("Bridge");
	Deck->BuildSolidBox(FVector(6.0, 6.0, 0.5), FLinearColor::Gray);
	Rig.Run(0.5f);
	TestTrue(TEXT("橋の下は中ではない"), !Rig.Indoor->GetPlace().bInside && Rig.Indoor->GetDarkWeight() == 0.f);
	Deck->Destroy();

	AEvsGeneratedActor* House = Rig.World->SpawnActor<AEvsGeneratedActor>(Here, FRotator::ZeroRotator, Params);
	House->Kind = TEXT("Building");
	House->BuildBuilding(FVector(6.0, 6.0, 3.5), FEvsBuildingShape(), FLinearColor::Gray);
	Rig.Run(1.2f);
	TestTrue(TEXT("建物の中は対象で、天井がある"), Rig.Indoor->GetPlace().bInside && Rig.Indoor->GetPlace().bCovered);
	TestEqual(TEXT("建物の中は暗くなり終わる"), Rig.Indoor->GetDarkWeight(), 1.f);

	// 扉の外（建物の正面から 3m）へ出ると、1 秒で戻る。
	Rig.Units->SetLeaderLocation(Here + FVector(600.0, 0.0, 0.0));
	Rig.Run(1.f);
	TestTrue(TEXT("扉の外は対象でない"), !Rig.Indoor->GetPlace().bInside);
	TestEqual(TEXT("外へ出て 1 秒で戻る"), Rig.Indoor->GetDarkWeight(), 0.f);

	// 紙の地図：主人公を操作役が動かす形にして、もう一度中へ入り、カメラを預ける。
	AEvsPlayerCharacter* Hero = Rig.World->SpawnActor<AEvsPlayerCharacter>(AEvsPlayerCharacter::StaticClass(), Here + FVector(0.0, 0.0, 120.0), FRotator::ZeroRotator, Params);
	AEvsPlayerController* Controller = Rig.World->SpawnActor<AEvsPlayerController>(AEvsPlayerController::StaticClass(), Here, FRotator::ZeroRotator, Params);
	if (TestTrue(TEXT("主人公と操作役"), Hero && Controller))
	{
		Hero->GetCharacterMovement()->GravityScale = 0.f;	// 空中の家なので、落ちないように
		Controller->Possess(Hero);
		Rig.Run(1.2f);
		TestEqual(TEXT("中に戻ると、また暗い"), Rig.Indoor->GetDarkWeight(), 1.f);
		Hero->SetCameraHeld(true);
		Rig.Run(1.f);
		TestEqual(TEXT("紙の地図の間は、中でも暗くしない"), Rig.Indoor->GetDarkWeight(), 0.f);
		TestTrue(TEXT("場所の判定は中のまま"), Rig.Indoor->GetPlace().bInside);
		Hero->SetCameraHeld(false);
		Rig.Run(1.f);
		TestEqual(TEXT("地図を閉じると、また暗い"), Rig.Indoor->GetDarkWeight(), 1.f);
	}
	Rig.Close(*this);
	return true;
}

#endif
