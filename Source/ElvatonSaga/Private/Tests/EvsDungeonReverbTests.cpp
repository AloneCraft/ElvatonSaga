// ダンジョンの中の音の響きの試験（DEC-345・446、手引き 50）。
// 確かめるのは、響かせる所と響かせない所、移る時間、出入りで切り替わること。音を出す装置が無くても落ちないこと。
// 本当に響いて聞こえるか・強さがよいかは、耳で確かめる。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "Engine/World.h"
#include "EvsDungeonReverb.h"
#include "EvsGameFramework.h"
#include "EvsUnitSubsystem.h"
#include "EvsWorldActors.h"
#include "Sound/ReverbEffect.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsDungeonReverbTest
{
	const EAutomationTestFlags Flags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDungeonReverbRulesTest, "Evs.Game.Audio.DungeonReverb.Rule", EvsDungeonReverbTest::Flags)
bool FEvsDungeonReverbRulesTest::RunTest(const FString& Parameters)
{
	using namespace EvsDungeonReverb;
	TestTrue(TEXT("ダンジョンの中は響く"), WantsReverb(EEvsPlaceKind::Dungeon, false, false));
	for (const EEvsPlaceKind Place : { EEvsPlaceKind::Overworld, EEvsPlaceKind::Town, EEvsPlaceKind::Sea })
	{
		TestFalse(TEXT("ダンジョンでない所は響かない"), WantsReverb(Place, false, false));
	}
	TestFalse(TEXT("ダンジョンの上を飛んでいる間は響かない"), WantsReverb(EEvsPlaceKind::Dungeon, true, false));
	TestFalse(TEXT("場面のカメラが別の地点を映す間は響かない"), WantsReverb(EEvsPlaceKind::Dungeon, false, true));

	const UEvsDungeonReverbSettings* Settings = GetDefault<UEvsDungeonReverbSettings>();
	const FTarget In = TargetFor(true, false, Settings->ReverbVolume, Settings->FadeSec);
	const FTarget Out = TargetFor(false, false, Settings->ReverbVolume, Settings->FadeSec);
	TestTrue(TEXT("入ると、響きが付く"), In.Volume > 0.f && In.Volume <= 1.f);
	TestEqual(TEXT("入るとき 1 秒で移す"), In.FadeSec, 1.f);
	TestEqual(TEXT("出ると、響きは 0"), Out.Volume, 0.f);
	TestEqual(TEXT("出るときも 1 秒で移す"), Out.FadeSec, 1.f);
	TestEqual(TEXT("始めの 1 回は、すぐ合わせる"), TargetFor(true, true, Settings->ReverbVolume, Settings->FadeSec).FadeSec, 0.f);
	const FTarget Broken = TargetFor(true, false, 9.f, 30.f);
	TestTrue(TEXT("おかしな設定でも、強さは 1 まで、時間は 1 秒まで"), Broken.Volume == 1.f && Broken.FadeSec == 1.f);
	const FTarget Negative = TargetFor(true, false, -1.f, -1.f);
	TestTrue(TEXT("負の設定は 0 にする"), Negative.Volume == 0.f && Negative.FadeSec == 0.f);
	return true;
}

// 外 → ダンジョン → 場面のカメラ・飛ぶ → 外。建物の中は響かない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDungeonReverbLoopTest, "Evs.Game.Audio.DungeonReverb.Loop", EvsDungeonReverbTest::Flags)
bool FEvsDungeonReverbLoopTest::RunTest(const FString& Parameters)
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
	AEvsGameMode* GameMode = World->GetAuthGameMode<AEvsGameMode>();
	UEvsUnitSubsystem* Units = World->GetSubsystem<UEvsUnitSubsystem>();
	const UEvsDungeonReverbSubsystem* Reverb = World->GetSubsystem<UEvsDungeonReverbSubsystem>();
	if (TestTrue(TEXT("仕組みがそろう"), GameMode && Units && Reverb))
	{
		const auto Run = [&Wrapper]()
		{
			for (int32 Frame = 0; Frame < 4; ++Frame)
			{
				Wrapper.TickTestWorld(0.05f);
			}
		};
		// 場面のデータの物から遠い所。
		const FVector Here(300000.0, 300000.0, 0.0);
		GameMode->SetTravelTowns({});
		GameMode->SetTravelDungeons({});
		Units->SetLeaderLocation(Here);
		Run();
		TestTrue(TEXT("外では響かない"), !Reverb->IsReverbOn() && Reverb->GetTarget().Volume == 0.f);

		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AEvsGeneratedActor* House = World->SpawnActor<AEvsGeneratedActor>(Here, FRotator::ZeroRotator, Params);
		House->Kind = TEXT("Building");
		House->BuildBuilding(FVector(6.0, 6.0, 3.5), FEvsBuildingShape(), FLinearColor::Gray);
		Run();
		TestFalse(TEXT("建物の中は響かない"), Reverb->IsReverbOn());
		House->Destroy();

		EvsTravel::FDungeonSite Site;
		Site.Id = TEXT("reverb_test");
		Site.Center = FVector2D(Here.X * 0.01, Here.Y * 0.01);
		Site.HalfSizeM = FVector2D(20.0, 20.0);
		GameMode->SetTravelDungeons({ Site });
		Run();
		TestTrue(TEXT("ダンジョンへ入ると、1 秒で響きが付く"), Reverb->IsReverbOn() && Reverb->GetTarget().Volume > 0.f && Reverb->GetTarget().FadeSec == 1.f);
		TestTrue(TEXT("響きの長さは、設定の欄のとおり"), Reverb->GetEffect() && FMath::IsNearlyEqual(Reverb->GetEffect()->DecayTime, GetDefault<UEvsDungeonReverbSettings>()->DecaySec));

		// 試験は音なしで流すので、終わった世界が残る誤りは出ない。作り方で確かめる。
		TestTrue(TEXT("響きの物は、世界の中に作らない"), Reverb->GetEffect() && !Reverb->GetEffect()->IsIn(World));

		GameMode->SetSceneCameraAwayForTest(true);
		Run();
		TestFalse(TEXT("場面のカメラが別の地点を映す間は響かない"), Reverb->IsReverbOn());
		GameMode->SetSceneCameraAwayForTest(false);
		Run();
		TestTrue(TEXT("主人公へ戻ると、また響く"), Reverb->IsReverbOn());

		if (TestTrue(TEXT("飛び始める"), GameMode->FlyToPlace(FVector2D(Here.X * 0.01, Here.Y * 0.01))))
		{
			Run();
			TestTrue(TEXT("ダンジョンの上を飛んでいる間は響かない"), GameMode->IsFlying() && !Reverb->IsReverbOn());
			GameMode->AdvanceFlight(1000.0);
			Run();
			TestTrue(TEXT("中へ降りると、また響く"), !GameMode->IsFlying() && Reverb->IsReverbOn());
		}

		GameMode->SetTravelDungeons({});
		Run();
		TestTrue(TEXT("外へ出ると、1 秒で響きが消える"), !Reverb->IsReverbOn() && Reverb->GetTarget().Volume == 0.f && Reverb->GetTarget().FadeSec == 1.f);
	}
	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

#endif
