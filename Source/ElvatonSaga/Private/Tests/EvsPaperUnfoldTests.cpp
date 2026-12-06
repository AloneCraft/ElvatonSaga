#include "Misc/AutomationTest.h"
#include "EvsPaperUnfold.h"

#if WITH_DEV_AUTOMATION_TESTS

// 紙の地図を一人称で広げる見せ方の計算の試験（仕様書 14.08.04・DEC-246）。画面もファイルも要らない。
// 数値（時間・傾き・大きさ）は【仮】なので、設定の値からの相対で確かめる。画面に出ること・見た目は、画面の確認で見る（未検証）。

namespace
{
	const EAutomationTestFlags EvsPaperUnfoldTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	// 開く向きで、開ききるまで刻みを進める。刻みの数を返す（上限を超えたら -1）。
	int32 EvsPaperUnfoldTestRunToEnd(FEvsPaperUnfoldState& State, bool bWantOpen, float Dt, const FEvsPaperUnfoldSettings& Settings)
	{
		for (int32 Count = 1; Count <= 10000; ++Count)
		{
			EvsPaperUnfold::Step(State, bWantOpen, Dt, Settings);
			if (bWantOpen ? State.Phase == EEvsPaperUnfoldPhase::Open : State.Phase == EEvsPaperUnfoldPhase::Closed)
			{
				return Count;
			}
		}
		return -1;
	}
}

// (a) なめらかな進み：端が 0 と 1、増えるだけ、範囲外は収める。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGamePaperUnfoldEaseTest, "Evs.Game.PaperUnfold.Ease", EvsPaperUnfoldTestFlags)
bool FEvsGamePaperUnfoldEaseTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("0 は 0"), EvsPaperUnfold::Ease(0.f), 0.f);
	TestEqual(TEXT("1 は 1"), EvsPaperUnfold::Ease(1.f), 1.f);
	TestEqual(TEXT("負は 0 に収める"), EvsPaperUnfold::Ease(-3.f), 0.f);
	TestEqual(TEXT("1 より大きいのは 1 に収める"), EvsPaperUnfold::Ease(9.f), 1.f);
	float Previous = -1.f;
	bool bIncreasing = true;
	for (int32 Index = 0; Index <= 20; ++Index)
	{
		const float Value = EvsPaperUnfold::Ease(Index / 20.f);
		bIncreasing = bIncreasing && Value > Previous;
		Previous = Value;
	}
	TestTrue(TEXT("進みは増え続ける"), bIncreasing);
	return true;
}

// (c) 広げる状態：閉じている → 開いている途中 → 開いた、閉じると 閉じている途中 → 閉じた。描画が無くても進む。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGamePaperUnfoldStatesTest, "Evs.Game.PaperUnfold.States", EvsPaperUnfoldTestFlags)
bool FEvsGamePaperUnfoldStatesTest::RunTest(const FString& Parameters)
{
	const FEvsPaperUnfoldSettings Settings;
	FEvsPaperUnfoldState State;
	TestTrue(TEXT("はじめは閉じている"), State.Phase == EEvsPaperUnfoldPhase::Closed && State.Progress == 0.f);
	TestFalse(TEXT("閉じている間は出さない"), EvsPaperUnfold::IsVisible(State));

	// 開かない意志のままなら、いつまでも閉じたまま（焼いていないときに、紙を出したふりをしない）。
	for (int32 Count = 0; Count < 200; ++Count)
	{
		EvsPaperUnfold::Step(State, false, 0.05f, Settings);
	}
	TestTrue(TEXT("開く意志がなければ閉じたまま・出さない"), State.Phase == EEvsPaperUnfoldPhase::Closed && State.Progress == 0.f && !EvsPaperUnfold::IsVisible(State));

	// 時間 0 の刻みでは進まない。
	EvsPaperUnfold::Step(State, true, 0.f, Settings);
	TestEqual(TEXT("時間 0 の刻みでは進まない"), State.Progress, 0.f);

	// 開く：最初の刻みで「開いている途中」、いつかは「開いた」。
	EvsPaperUnfold::Step(State, true, 0.05f, Settings);
	TestTrue(TEXT("開く刻みの後は、開いている途中"), State.Phase == EEvsPaperUnfoldPhase::Opening && State.Progress > 0.f && State.Progress < 1.f);
	TestTrue(TEXT("開いている途中は出す"), EvsPaperUnfold::IsVisible(State));
	const int32 OpenSteps = EvsPaperUnfoldTestRunToEnd(State, true, 0.05f, Settings);
	TestTrue(TEXT("開ききる"), OpenSteps > 0 && State.Phase == EEvsPaperUnfoldPhase::Open && State.Progress == 1.f);
	TestTrue(TEXT("かかる時間は設定の長さほど"), FMath::Abs((OpenSteps + 1) * 0.05f - Settings.DurationSec) < 0.12f);
	const float ClockOpen = State.Clock;
	EvsPaperUnfold::Step(State, true, 0.05f, Settings);
	TestTrue(TEXT("開いたままなら開いたまま・時計だけ進む（息づかい）"), State.Phase == EEvsPaperUnfoldPhase::Open && State.Clock > ClockOpen);

	// 閉じる：「閉じている途中」を経て「閉じた」。
	EvsPaperUnfold::Step(State, false, 0.05f, Settings);
	TestTrue(TEXT("閉じる刻みの後は、閉じている途中"), State.Phase == EEvsPaperUnfoldPhase::Closing && State.Progress < 1.f && State.Progress > 0.f);
	TestTrue(TEXT("閉じている途中も出す（閉じる動きを見せる）"), EvsPaperUnfold::IsVisible(State));

	// 閉じている途中で、また開く向きになったら、いまの進みから開き直す。
	const float Mid = State.Progress;
	EvsPaperUnfold::Step(State, true, 0.05f, Settings);
	TestTrue(TEXT("途中で開き直すと、いまの進みから増える"), State.Phase != EEvsPaperUnfoldPhase::Closed && State.Progress > Mid);
	EvsPaperUnfold::Step(State, false, 0.05f, Settings);
	const int32 CloseSteps = EvsPaperUnfoldTestRunToEnd(State, false, 0.05f, Settings);
	TestTrue(TEXT("閉じきる"), CloseSteps > 0 && State.Phase == EEvsPaperUnfoldPhase::Closed && State.Progress == 0.f);
	TestEqual(TEXT("閉じたら時計は 0 へ戻る"), State.Clock, 0.f);
	TestFalse(TEXT("閉じきったら出さない"), EvsPaperUnfold::IsVisible(State));

	// 1 回の刻みが長くても（落ちた画面の間など）、範囲を越えない。
	EvsPaperUnfold::Step(State, true, 100.f, Settings);
	TestTrue(TEXT("長い刻みでも、一度に開ききる・範囲を越えない"), State.Phase == EEvsPaperUnfoldPhase::Open && State.Progress == 1.f);
	EvsPaperUnfold::Step(State, false, 100.f, Settings);
	TestTrue(TEXT("長い刻みで、一度に閉じきる"), State.Phase == EEvsPaperUnfoldPhase::Closed && State.Progress == 0.f);
	return true;
}

// (d) 姿勢：たたんだ紙は縦に潰れて下にあり、後ろは暗くない。開ききると決まった大きさ・傾き・暗さになる。同じ状態からは同じ姿勢。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGamePaperUnfoldPoseTest, "Evs.Game.PaperUnfold.Pose", EvsPaperUnfoldTestFlags)
bool FEvsGamePaperUnfoldPoseTest::RunTest(const FString& Parameters)
{
	const FEvsPaperUnfoldSettings Settings;
	FEvsPaperUnfoldState Closed;
	const FEvsPaperPose PoseClosed = EvsPaperUnfold::MakePose(Closed, Settings);
	TestEqual(TEXT("たたんだ紙は縦に潰れている"), PoseClosed.HeightScale, 0.f);
	TestEqual(TEXT("たたんだときは後ろを暗くしない"), PoseClosed.Dim, 0.f);
	TestTrue(TEXT("たたんだ紙は下にある"), PoseClosed.OffsetY > 0.f);

	FEvsPaperUnfoldState Open;
	Open.Phase = EEvsPaperUnfoldPhase::Open;
	Open.Progress = 1.f;
	const FEvsPaperPose PoseOpen = EvsPaperUnfold::MakePose(Open, Settings);
	TestEqual(TEXT("開ききった紙の高さは設定どおり"), PoseOpen.HeightScale, Settings.RestHeight);
	TestEqual(TEXT("開ききった紙は持ち上がりが終わっている"), PoseOpen.OffsetY, 0.f);
	TestEqual(TEXT("開ききったときの暗さは設定どおり"), PoseOpen.Dim, Settings.DimMax);
	TestTrue(TEXT("画面の大部分を占めるが、いっぱいではない"), PoseOpen.HeightScale >= 0.6f && PoseOpen.HeightScale < 1.f);
	TestTrue(TEXT("開いた紙は設定の傾きに近い（息づかいの揺れの範囲）"),
		FMath::Abs(PoseOpen.PitchDeg - Settings.TiltPitchDeg) <= Settings.BreathDeg + 0.001f && FMath::Abs(PoseOpen.YawDeg - Settings.TiltYawDeg) <= Settings.BreathDeg + 0.001f);

	// 開く途中：縦の大きさが増え、位置は上がり、暗さが増える（逆戻りしない）。
	bool bMonotone = true;
	FEvsPaperPose Previous = PoseClosed;
	for (int32 Index = 1; Index <= 20; ++Index)
	{
		FEvsPaperUnfoldState Mid;
		Mid.Phase = EEvsPaperUnfoldPhase::Opening;
		Mid.Progress = Index / 20.f;
		const FEvsPaperPose Now = EvsPaperUnfold::MakePose(Mid, Settings);
		bMonotone = bMonotone && Now.HeightScale >= Previous.HeightScale && Now.OffsetY <= Previous.OffsetY && Now.Dim >= Previous.Dim;
		Previous = Now;
	}
	TestTrue(TEXT("開く途中で、高さ・位置・暗さが一方向に進む"), bMonotone);

	// 息づかい：時計が進むと姿勢がわずかに変わる。揺れは設定の大きさの範囲。
	FEvsPaperUnfoldState Breathing = Open;
	bool bMoves = false;
	bool bBounded = true;
	for (int32 Index = 1; Index <= 40; ++Index)
	{
		Breathing.Clock = Index * 0.25f;
		const FEvsPaperPose Pose = EvsPaperUnfold::MakePose(Breathing, Settings);
		bMoves = bMoves || FMath::Abs(Pose.RollDeg) > 0.01f || FMath::Abs(Pose.PitchDeg - Settings.TiltPitchDeg) > 0.01f;
		bBounded = bBounded && FMath::Abs(Pose.RollDeg) <= Settings.BreathDeg && FMath::Abs(Pose.PitchDeg - Settings.TiltPitchDeg) <= Settings.BreathDeg + 0.001f;
	}
	TestTrue(TEXT("息づかいで姿勢がわずかに動く"), bMoves);
	TestTrue(TEXT("息づかいの揺れは設定の範囲に収まる"), bBounded);

	// 決定的：同じ状態から、同じ姿勢。
	const FEvsPaperPose A = EvsPaperUnfold::MakePose(Breathing, Settings);
	const FEvsPaperPose B = EvsPaperUnfold::MakePose(Breathing, Settings);
	TestTrue(TEXT("同じ状態から同じ姿勢"), A.PitchDeg == B.PitchDeg && A.YawDeg == B.YawDeg && A.RollDeg == B.RollDeg && A.OffsetY == B.OffsetY);
	return true;
}

// (e) 投影：開いた紙は画面に収まる。傾けた向き（上の縁が奥・右の縁が奥）が、遠近として縮んで見える。傾きなしなら長方形。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGamePaperUnfoldProjectTest, "Evs.Game.PaperUnfold.Project", EvsPaperUnfoldTestFlags)
bool FEvsGamePaperUnfoldProjectTest::RunTest(const FString& Parameters)
{
	const FEvsPaperUnfoldSettings Settings;
	FEvsPaperUnfoldState Open;
	Open.Phase = EEvsPaperUnfoldPhase::Open;
	Open.Progress = 1.f;
	const FEvsPaperPose Pose = EvsPaperUnfold::MakePose(Open, Settings);
	const FVector2D TL = EvsPaperUnfold::ProjectPoint(Pose, Settings, 0.f, 0.f);
	const FVector2D TR = EvsPaperUnfold::ProjectPoint(Pose, Settings, 1.f, 0.f);
	const FVector2D BL = EvsPaperUnfold::ProjectPoint(Pose, Settings, 0.f, 1.f);
	const FVector2D BR = EvsPaperUnfold::ProjectPoint(Pose, Settings, 1.f, 1.f);

	// 画面に収まる（画面の短い辺を 1 として、中心から ±0.5 が画面の縁。横長の画面なら横にはさらに余裕がある）。
	const double MinY = FMath::Min(TL.Y, TR.Y);
	const double MaxY = FMath::Max(BL.Y, BR.Y);
	TestTrue(TEXT("開いた紙は、画面の縦に収まる"), MinY > -0.5 && MaxY < 0.5);
	TestTrue(TEXT("開いた紙は、画面の大部分（縦の 6 割以上）を占める"), MaxY - MinY >= 0.6);
	TestTrue(TEXT("上の縁は下の縁より上にある"), TL.Y < BL.Y && TR.Y < BR.Y);
	TestTrue(TEXT("左の縁は右の縁より左にある"), TL.X < TR.X && BL.X < BR.X);

	// 遠近：上の縁を奥へ傾けているので、上の縁のほうが短く見える。右の縁を奥へ傾けているので、右の縁のほうが低く（短く）見える。
	TestTrue(TEXT("上の縁は下の縁より短く見える（上が奥）"), (TR.X - TL.X) < (BR.X - BL.X));
	TestTrue(TEXT("右の縁は左の縁より短く見える（右が奥）"), (BR.Y - TR.Y) < (BL.Y - TL.Y));

	// 傾けず・揺らさなければ、紙の中心は画面の中心で、長方形に見える（遠近の歪みなし）。
	FEvsPaperUnfoldSettings Flat = Settings;
	Flat.TiltYawDeg = 0.f;
	Flat.TiltPitchDeg = 0.f;
	Flat.BreathDeg = 0.f;
	const FEvsPaperPose FlatPose = EvsPaperUnfold::MakePose(Open, Flat);
	const FVector2D FTL = EvsPaperUnfold::ProjectPoint(FlatPose, Flat, 0.f, 0.f);
	const FVector2D FTR = EvsPaperUnfold::ProjectPoint(FlatPose, Flat, 1.f, 0.f);
	const FVector2D FBL = EvsPaperUnfold::ProjectPoint(FlatPose, Flat, 0.f, 1.f);
	const FVector2D Center = EvsPaperUnfold::ProjectPoint(FlatPose, Flat, 0.5f, 0.5f);
	TestTrue(TEXT("傾けなければ、紙の中心は画面の中心"), FMath::Abs(Center.X) < 1.0e-6 && FMath::Abs(Center.Y) < 1.0e-6);
	TestTrue(TEXT("傾けなければ、上の縁は水平で、左の縁は垂直"), FMath::Abs(FTL.Y - FTR.Y) < 1.0e-6 && FMath::Abs(FTL.X - FBL.X) < 1.0e-6);

	// たたんだ紙（縦が潰れている）は、上下の縁が同じ位置に重なる。
	FEvsPaperUnfoldState Closed;
	const FEvsPaperPose ClosedPose = EvsPaperUnfold::MakePose(Closed, Settings);
	TestTrue(TEXT("たたんだ紙は、上下の縁が（ほぼ）重なる"), FMath::Abs(EvsPaperUnfold::ProjectPoint(ClosedPose, Settings, 0.5f, 0.f).Y - EvsPaperUnfold::ProjectPoint(ClosedPose, Settings, 0.5f, 1.f).Y) < 1.0e-6);
	return true;
}

#endif
