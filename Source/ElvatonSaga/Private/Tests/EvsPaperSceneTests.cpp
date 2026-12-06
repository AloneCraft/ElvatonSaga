#include "Misc/AutomationTest.h"
#include "EvsPaperScene.h"

#if WITH_DEV_AUTOMATION_TESTS

// 紙の地図を開く一連の流れ（カメラが目の位置へ寄る → 紙が開く → たたむ → カメラが戻る）の計算の試験。画面も世界も要らない。
// 実際のカメラへの反映（EvsPaperCameraRig）と見た目は、画面の確認で見る（未検証）。

namespace
{
	const EAutomationTestFlags EvsPaperSceneTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	bool EvsPaperSceneTestSamePose(const FEvsPaperCameraPose& A, const FEvsPaperCameraPose& B)
	{
		return A.Location.Equals(B.Location, 0.01) && FMath::Abs(A.Rotation | B.Rotation) > 0.99999;	// q と -q は同じ向き
	}

	// 時間を進めて、指定の段階になるまで刻む。刻みの数を返す（上限を超えたら -1）。
	int32 EvsPaperSceneTestRunUntil(FEvsPaperSceneState& State, bool bWantOpen, EEvsPaperScenePhase Goal, const FEvsPaperSceneSettings& Settings)
	{
		for (int32 Count = 1; Count <= 5000; ++Count)
		{
			EvsPaperScene::Step(State, bWantOpen, 0.02f, Settings);
			if (State.Phase == Goal)
			{
				return Count;
			}
		}
		return -1;
	}

	// 刻みごとに段階を記録して、並びの重複を詰めたものを返す。
	TArray<EEvsPaperScenePhase> EvsPaperSceneTestPhases(FEvsPaperSceneState& State, bool bWantOpen, int32 Steps, const FEvsPaperSceneSettings& Settings)
	{
		TArray<EEvsPaperScenePhase> Out;
		for (int32 Count = 0; Count < Steps; ++Count)
		{
			EvsPaperScene::Step(State, bWantOpen, 0.02f, Settings);
			if (Out.IsEmpty() || Out.Last() != State.Phase)
			{
				Out.Add(State.Phase);
			}
		}
		return Out;
	}
}

// 段階が順に進む：何もしない → 寄る → 紙 → （閉じると）紙のまま紙がたたまれ → 戻る → 何もしない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGamePaperSceneStagesTest, "Evs.Game.PaperScene.Stages", EvsPaperSceneTestFlags)
bool FEvsGamePaperSceneStagesTest::RunTest(const FString& Parameters)
{
	const FEvsPaperSceneSettings Settings;
	FEvsPaperSceneState State;
	TestTrue(TEXT("はじめは何もしていない"), State.Phase == EEvsPaperScenePhase::Idle);

	// 開きたくなければ、何もしないまま（焼いていないときに、カメラを動かさない）。
	const TArray<EEvsPaperScenePhase> Quiet = EvsPaperSceneTestPhases(State, false, 100, Settings);
	TestTrue(TEXT("開きたくなければ、いつまでも何もしない"), Quiet.Num() == 1 && Quiet[0] == EEvsPaperScenePhase::Idle && State.CameraBlend == 0.f);

	// 開く：寄る → 紙。寄っている間は紙は開かない。
	TArray<EEvsPaperScenePhase> Opening;
	bool bPaperWaitedForCamera = true;
	for (int32 Count = 0; Count < 200; ++Count)
	{
		EvsPaperScene::Step(State, true, 0.02f, Settings);
		if (Opening.IsEmpty() || Opening.Last() != State.Phase)
		{
			Opening.Add(State.Phase);
		}
		if (State.CameraBlend < 1.f && State.Unfold.Progress > 0.f)
		{
			bPaperWaitedForCamera = false;
		}
	}
	TestTrue(TEXT("開く段階は 寄る → 紙 の順"), Opening.Num() == 2 && Opening[0] == EEvsPaperScenePhase::MovingIn && Opening[1] == EEvsPaperScenePhase::Paper);
	TestTrue(TEXT("カメラが着くまで、紙は開き始めない"), bPaperWaitedForCamera);
	TestTrue(TEXT("開ききった：カメラは目の位置・紙は開いている"), State.CameraBlend == 1.f && State.Unfold.Phase == EEvsPaperUnfoldPhase::Open);

	// 閉じる：紙がたたまれてから、カメラが戻る。カメラが戻り始めるとき、紙はもう出ていない。
	TArray<EEvsPaperScenePhase> Closing;
	bool bCameraWaitedForPaper = true;
	for (int32 Count = 0; Count < 200; ++Count)
	{
		EvsPaperScene::Step(State, false, 0.02f, Settings);
		if (Closing.IsEmpty() || Closing.Last() != State.Phase)
		{
			Closing.Add(State.Phase);
		}
		if (State.CameraBlend < 1.f && State.Unfold.Progress > 0.f)
		{
			bCameraWaitedForPaper = false;
		}
	}
	TestTrue(TEXT("閉じる段階は 紙 → 戻る → 何もしない の順"),
		Closing.Num() == 3 && Closing[0] == EEvsPaperScenePhase::Paper && Closing[1] == EEvsPaperScenePhase::MovingOut && Closing[2] == EEvsPaperScenePhase::Idle);
	TestTrue(TEXT("紙をたたみきるまで、カメラは戻り始めない"), bCameraWaitedForPaper);
	TestTrue(TEXT("戻りきった：カメラは三人称・紙は出ていない"), State.CameraBlend == 0.f && State.Unfold.Phase == EEvsPaperUnfoldPhase::Closed);

	// かかる時間：寄るのは設定の時間ほど。
	FEvsPaperSceneState Timing;
	const int32 InSteps = EvsPaperSceneTestRunUntil(Timing, true, EEvsPaperScenePhase::Paper, Settings);
	TestTrue(TEXT("寄る時間は設定の長さほど"), InSteps > 0 && FMath::Abs(InSteps * 0.02f - Settings.MoveSec) < 0.06f);
	return true;
}

// 途中で閉じたら、いまの位置から戻る（飛ばない）。途中で開き直しても、いまの位置から進む。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGamePaperSceneInterruptTest, "Evs.Game.PaperScene.Interrupt", EvsPaperSceneTestFlags)
bool FEvsGamePaperSceneInterruptTest::RunTest(const FString& Parameters)
{
	const FEvsPaperSceneSettings Settings;

	// 寄っている途中で閉じる：カメラの進みは連続して減る。紙は開いていないので、すぐ戻る。
	FEvsPaperSceneState State;
	for (int32 Count = 0; Count < 15; ++Count)
	{
		EvsPaperScene::Step(State, true, 0.02f, Settings);
	}
	const float Mid = State.CameraBlend;
	TestTrue(TEXT("寄っている途中"), Mid > 0.1f && Mid < 0.9f && State.Phase == EEvsPaperScenePhase::MovingIn);
	EvsPaperScene::Step(State, false, 0.02f, Settings);
	TestTrue(TEXT("途中で閉じると、いまの位置から戻り始める（連続）"), State.Phase == EEvsPaperScenePhase::MovingOut && State.CameraBlend < Mid && State.CameraBlend > Mid - 0.1f);
	TestTrue(TEXT("戻りきるまで刻める"), EvsPaperSceneTestRunUntil(State, false, EEvsPaperScenePhase::Idle, Settings) > 0 && State.CameraBlend == 0.f);

	// 戻っている途中で開き直す：いまの位置から寄り直す。
	FEvsPaperSceneState Back;
	for (int32 Count = 0; Count < 15; ++Count)
	{
		EvsPaperScene::Step(Back, true, 0.02f, Settings);
	}
	for (int32 Count = 0; Count < 5; ++Count)
	{
		EvsPaperScene::Step(Back, false, 0.02f, Settings);
	}
	const float Returning = Back.CameraBlend;
	EvsPaperScene::Step(Back, true, 0.02f, Settings);
	TestTrue(TEXT("戻っている途中で開き直すと、いまの位置から寄る"), Back.Phase == EEvsPaperScenePhase::MovingIn && Back.CameraBlend > Returning && Back.CameraBlend < Returning + 0.1f);

	// 紙が開いている途中で閉じる：紙は逆へ進み、その間カメラは目の位置のまま。
	FEvsPaperSceneState Paper;
	EvsPaperSceneTestRunUntil(Paper, true, EEvsPaperScenePhase::Paper, Settings);
	for (int32 Count = 0; Count < 10; ++Count)
	{
		EvsPaperScene::Step(Paper, true, 0.02f, Settings);
	}
	TestTrue(TEXT("紙が開いている途中"), Paper.Unfold.Progress > 0.f && Paper.Unfold.Progress < 1.f);
	const float PaperMid = Paper.Unfold.Progress;
	EvsPaperScene::Step(Paper, false, 0.02f, Settings);
	TestTrue(TEXT("紙の途中で閉じると、紙は逆へ進み、カメラは動かない"), Paper.Unfold.Progress < PaperMid && Paper.CameraBlend == 1.f && Paper.Phase == EEvsPaperScenePhase::Paper);

	// 1 回の刻みが長くても範囲を越えない。時間 0 では進まない。
	FEvsPaperSceneState Long;
	EvsPaperScene::Step(Long, true, 0.f, Settings);
	TestTrue(TEXT("時間 0 の刻みでは進まない"), Long.CameraBlend == 0.f && Long.Phase == EEvsPaperScenePhase::MovingIn);
	EvsPaperScene::Step(Long, true, 100.f, Settings);
	TestTrue(TEXT("長い刻みでも、カメラは着くところまで"), Long.CameraBlend == 1.f);
	return true;
}

// カメラの姿勢：三人称は支点の後ろ、一人称は目の高さ。着いた位置が目の高さ、戻ったら元の位置と向きに一致する。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGamePaperScenePoseTest, "Evs.Game.PaperScene.Pose", EvsPaperSceneTestFlags)
bool FEvsGamePaperScenePoseTest::RunTest(const FString& Parameters)
{
	const FEvsPaperSceneSettings Settings;
	const FVector Hero(1000.0, -500.0, 190.0);
	const float HeroYaw = 130.f;
	const FVector Pivot = Hero + FVector(0.0, 0.0, 60.0);
	const FRotator Control(-35.f, 40.f, 0.f);
	const float Arm = 1100.f;

	const FEvsPaperCameraPose Third = EvsPaperScene::ThirdPersonPose(Pivot, Control, Arm);
	TestTrue(TEXT("三人称は支点から腕の長さだけ離れる"), FMath::Abs(FVector::Distance(Third.Location, Pivot) - Arm) < 0.01);
	TestTrue(TEXT("三人称は支点のほうを向く"), (Third.Rotation.GetForwardVector() | (Pivot - Third.Location).GetSafeNormal()) > 0.9999);
	TestTrue(TEXT("三人称のカメラは主人公より高い（上から見下ろす）"), Third.Location.Z > Hero.Z);

	const FEvsPaperCameraPose Eye = EvsPaperScene::EyePose(Hero, HeroYaw, Settings);
	TestTrue(TEXT("目の高さは、主人公の中心から設定の高さ"), FMath::Abs(Eye.Location.Z - (Hero.Z + Settings.EyeHeightCm)) < 0.01);
	TestTrue(TEXT("目の位置は主人公のすぐ近く（設定の前への出しだけ）"), FMath::Abs(FVector2D::Distance(FVector2D(Eye.Location), FVector2D(Hero)) - Settings.EyeForwardCm) < 0.01);
	const FRotator EyeRot = Eye.Rotation.Rotator();
	TestTrue(TEXT("目線は主人公の向き（左右）で、設定の上下"), FMath::Abs(FRotator::NormalizeAxis(EyeRot.Yaw - HeroYaw)) < 0.01 && FMath::Abs(EyeRot.Pitch - Settings.EyePitchDeg) < 0.01);

	TestTrue(TEXT("動き 0 で三人称の姿勢"), EvsPaperSceneTestSamePose(EvsPaperScene::BlendPose(Third, Eye, 0.f), Third));
	TestTrue(TEXT("動き 1 で目の姿勢（着いた位置が目の高さ）"), EvsPaperSceneTestSamePose(EvsPaperScene::BlendPose(Third, Eye, 1.f), Eye));

	// 途中：支点→目の距離が単調に縮み、止まらずに進む。
	bool bCloser = true;
	double Previous = FVector::Distance(Third.Location, Eye.Location);
	for (int32 Index = 1; Index <= 20; ++Index)
	{
		const double Now = FVector::Distance(EvsPaperScene::BlendPose(Third, Eye, Index / 20.f).Location, Eye.Location);
		bCloser = bCloser && Now <= Previous + 1.0e-6;
		Previous = Now;
	}
	TestTrue(TEXT("寄る間、目の位置までの距離は縮み続ける"), bCloser);

	// 開いて閉じる一巡：元の位置と向きに一致する（開く前と同じ三人称の姿勢が計算で出る）。
	FEvsPaperSceneState State;
	EvsPaperSceneTestRunUntil(State, true, EEvsPaperScenePhase::Paper, Settings);
	for (int32 Count = 0; Count < 100; ++Count)
	{
		EvsPaperScene::Step(State, true, 0.02f, Settings);
	}
	TestTrue(TEXT("開ききったとき、カメラは目の姿勢"), EvsPaperSceneTestSamePose(EvsPaperScene::BlendPose(Third, Eye, State.CameraBlend), Eye));
	EvsPaperSceneTestRunUntil(State, false, EEvsPaperScenePhase::Idle, Settings);
	TestTrue(TEXT("閉じきったとき、カメラは元の三人称の姿勢（位置・向きとも）に戻る"), EvsPaperSceneTestSamePose(EvsPaperScene::BlendPose(Third, Eye, State.CameraBlend), Third));

	// 主人公の体：目の位置へほぼ着いている間だけ隠す。寄る途中・戻った後は隠さない。
	FEvsPaperSceneState Body;
	TestFalse(TEXT("三人称では体を隠さない"), EvsPaperScene::ShouldHideBody(Body, Settings));
	Body.CameraBlend = 0.5f;
	TestFalse(TEXT("寄っている途中は体を隠さない"), EvsPaperScene::ShouldHideBody(Body, Settings));
	Body.CameraBlend = 1.f;
	TestTrue(TEXT("目の位置に着いたら体を隠す"), EvsPaperScene::ShouldHideBody(Body, Settings));
	TestFalse(TEXT("戻りきったら体を隠さない"), EvsPaperScene::ShouldHideBody(State, Settings));
	return true;
}

#endif
