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

	// 南の地図（縦 3・横 1）と世界地図（縦 2・横 2）の折り目。
	TArray<FEvsPaperShape> EvsPaperUnfoldTestShapes()
	{
		TArray<FEvsPaperShape> Shapes;
		Shapes.SetNum(2);
		Shapes[0].FoldsV = { 0.25, 0.5, 0.75 };
		Shapes[0].FoldsH = { 0.5 };
		Shapes[1].FoldsV = { 0.3333, 0.6667 };
		Shapes[1].FoldsH = { 0.3333, 0.6667 };
		return Shapes;
	}

	FEvsPaperSurface EvsPaperUnfoldTestSurface(const FEvsPaperShape& Shape, float Progress, const FEvsPaperUnfoldSettings& Settings, const FEvsPaperView& View = FEvsPaperView())
	{
		FEvsPaperUnfoldState State;
		State.Phase = Progress >= 1.f ? EEvsPaperUnfoldPhase::Open : EEvsPaperUnfoldPhase::Opening;
		State.Progress = Progress;
		return EvsPaperUnfold::MakeSurface(Shape, EvsPaperUnfold::MakePose(State, Settings), Settings, View);
	}

	// 見えている形を囲む四角（画面の上）。
	FBox2D EvsPaperUnfoldTestBounds(const FEvsPaperSurface& Surface)
	{
		FBox2D Box(ForceInit);
		for (const FEvsPaperPanel& Panel : Surface.Panels)
		{
			for (const FVector2D& Uv : { Panel.UvMin, Panel.UvMax, FVector2D(Panel.UvMin.X, Panel.UvMax.Y), FVector2D(Panel.UvMax.X, Panel.UvMin.Y) })
			{
				Box += Surface.ProjectOn(Panel, Uv);
			}
		}
		return Box;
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

	// 検証用の止め：途中の画を撮るために、決まった所で止まる。外すと開ききる。
	FEvsPaperUnfoldSettings Held = Settings;
	Held.OpenLimit = 0.6f;
	EvsPaperUnfold::Step(State, true, 100.f, Held);
	TestTrue(TEXT("止めた所より先へは開かず、開ききったことにもならない"), State.Phase == EEvsPaperUnfoldPhase::Opening && State.Progress == Held.OpenLimit);
	EvsPaperUnfold::Step(State, true, 100.f, Settings);
	TestTrue(TEXT("止めを外すと開ききる"), State.Phase == EEvsPaperUnfoldPhase::Open);
	return true;
}

// (d) 姿勢：たたんだ紙は折り重なって画面の下にあり、後ろは暗くない。開ききると決まった大きさ・傾き・暗さになる。同じ状態からは同じ姿勢。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGamePaperUnfoldPoseTest, "Evs.Game.PaperUnfold.Pose", EvsPaperUnfoldTestFlags)
bool FEvsGamePaperUnfoldPoseTest::RunTest(const FString& Parameters)
{
	const FEvsPaperUnfoldSettings Settings;
	FEvsPaperUnfoldState Closed;
	const FEvsPaperPose PoseClosed = EvsPaperUnfold::MakePose(Closed, Settings);
	TestTrue(TEXT("たたんだ紙は、縦も横も折り重なっている"), PoseClosed.OpenV == 0.f && PoseClosed.OpenH == 0.f);
	TestEqual(TEXT("たたんだときは後ろを暗くしない"), PoseClosed.Dim, 0.f);
	TestTrue(TEXT("たたんだ紙は下にある"), PoseClosed.OffsetY > 0.f);

	FEvsPaperUnfoldState Open;
	Open.Phase = EEvsPaperUnfoldPhase::Open;
	Open.Progress = 1.f;
	const FEvsPaperPose PoseOpen = EvsPaperUnfold::MakePose(Open, Settings);
	TestTrue(TEXT("開ききった紙は、縦も横も広がっている"), PoseOpen.OpenV == 1.f && PoseOpen.OpenH == 1.f);
	TestTrue(TEXT("紙の高さは設定どおりで、開く途中でも変わらない"), PoseOpen.Scale == Settings.RestHeight && PoseClosed.Scale == Settings.RestHeight);
	TestEqual(TEXT("開ききった紙は持ち上がりが終わっている"), PoseOpen.OffsetY, 0.f);
	TestEqual(TEXT("開ききったときの暗さは設定どおり"), PoseOpen.Dim, Settings.DimMax);
	TestTrue(TEXT("画面の大部分を占めるが、いっぱいではない"), PoseOpen.Scale >= 0.6f && PoseOpen.Scale < 1.f);
	TestTrue(TEXT("開いた紙は設定の傾きに近い（息づかいの揺れの範囲）"),
		FMath::Abs(PoseOpen.PitchDeg - Settings.TiltPitchDeg) <= Settings.BreathDeg + 0.001f && FMath::Abs(PoseOpen.YawDeg - Settings.TiltYawDeg) <= Settings.BreathDeg + 0.001f);

	// 開く途中：折り目が開き、位置は上がり、暗さが増える（逆戻りしない）。
	bool bMonotone = true;
	FEvsPaperPose Previous = PoseClosed;
	for (int32 Index = 1; Index <= 20; ++Index)
	{
		FEvsPaperUnfoldState Mid;
		Mid.Phase = EEvsPaperUnfoldPhase::Opening;
		Mid.Progress = Index / 20.f;
		const FEvsPaperPose Now = EvsPaperUnfold::MakePose(Mid, Settings);
		bMonotone = bMonotone && Now.OpenH >= Previous.OpenH && Now.OpenV >= Previous.OpenV && Now.OffsetY <= Previous.OffsetY && Now.Dim >= Previous.Dim;
		Previous = Now;
	}
	TestTrue(TEXT("開く途中で、折り目・位置・暗さが一方向に進む"), bMonotone);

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

// (e) 折れた面：折り目で面がつながる。開ききった紙は画面に収まり、面は互い違いに傾く。たたんだ紙は面 1 枚の大きさ。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGamePaperUnfoldProjectTest, "Evs.Game.PaperUnfold.Project", EvsPaperUnfoldTestFlags)
bool FEvsGamePaperUnfoldProjectTest::RunTest(const FString& Parameters)
{
	const FEvsPaperUnfoldSettings Settings;
	for (const FEvsPaperShape& Shape : EvsPaperUnfoldTestShapes())
	{
		const int32 Cols = Shape.FoldsV.Num() + 1;
		const int32 Rows = Shape.FoldsH.Num() + 1;
		const FString Name = FString::Printf(TEXT("縦 %d・横 %d の折り目："), Cols - 1, Rows - 1);

		// 開いている途中のどこでも、隣の面と、折り目の線の両端で重なる。
		double Gap = 0.0;
		bool bInside = true;
		for (int32 Step = 0; Step <= 20; ++Step)
		{
			const FEvsPaperSurface Surface = EvsPaperUnfoldTestSurface(Shape, Step / 20.f, Settings);
			if (!TestEqual(Name + TEXT("面の数"), Surface.Panels.Num(), Cols * Rows))
			{
				return false;
			}
			for (const FEvsPaperPanel& A : Surface.Panels)
			{
				for (const FEvsPaperPanel& B : Surface.Panels)
				{
					if (B.Col == A.Col + 1 && B.Row == A.Row)
					{
						Gap = FMath::Max(Gap, (A.Corner + A.AxisU - B.Corner).Size() + (A.Corner + A.AxisU + A.AxisV - B.Corner - B.AxisV).Size());
					}
					if (B.Row == A.Row + 1 && B.Col == A.Col)
					{
						Gap = FMath::Max(Gap, (A.Corner + A.AxisV - B.Corner).Size() + (A.Corner + A.AxisU + A.AxisV - B.Corner - B.AxisU).Size());
					}
				}
			}
			const FBox2D Box = EvsPaperUnfoldTestBounds(Surface);
			bInside = bInside && Box.Min.X >= -0.5 * Shape.Aspect && Box.Max.X <= 0.5 * Shape.Aspect && Box.Min.Y >= -0.5;	// 下は、まだ上がりきっていないので見ない
		}
		TestTrue(Name + TEXT("折り目で面がつながる"), Gap < 1.0e-6);
		TestTrue(Name + TEXT("開く途中で、紙が画面の上・左・右へはみ出さない"), bInside);

		// 開ききった紙：画面（縦が ±0.5、横が ±0.5×紙の比）に収まり、大部分を占める。
		const FEvsPaperSurface Open = EvsPaperUnfoldTestSurface(Shape, 1.f, Settings);
		const FBox2D OpenBox = EvsPaperUnfoldTestBounds(Open);
		TestTrue(Name + TEXT("開ききった紙は、画面に収まる"), OpenBox.Min.Y > -0.5 && OpenBox.Max.Y < 0.5 && OpenBox.Min.X > -0.5 * Shape.Aspect && OpenBox.Max.X < 0.5 * Shape.Aspect);
		TestTrue(Name + TEXT("画面の大部分（縦の 6 割以上）を占める"), OpenBox.GetSize().Y >= 0.6);
		bool bAllFront = true;
		bool bAlternate = true;
		TMap<FIntPoint, const FEvsPaperPanel*> At;
		for (const FEvsPaperPanel& Panel : Open.Panels)
		{
			bAllFront = bAllFront && Panel.bFront;
			At.Add(FIntPoint(Panel.Col, Panel.Row), &Panel);
		}
		for (int32 Col = 0; Col + 1 < Cols; ++Col)
		{
			// 隣り合う面は、左上からの光で明るさが違う（折り目が山と谷に見える）。
			bAlternate = bAlternate && FMath::Abs(At[FIntPoint(Col, 0)]->Shade - At[FIntPoint(Col + 1, 0)]->Shade) > 0.02;
			bAlternate = bAlternate && (Col + 2 >= Cols || FMath::Abs(At[FIntPoint(Col, 0)]->Shade - At[FIntPoint(Col + 2, 0)]->Shade) < 0.001);
		}
		TestTrue(Name + TEXT("開ききると、どの面も絵の側が見える"), bAllFront);
		TestTrue(Name + TEXT("開ききっても、面は互い違いに傾いている"), bAlternate);

		// たたんだ紙：折り重なって、面 1 枚分の大きさになる（遠近の分のゆとりを見る）。
		const FVector2D ClosedSize = EvsPaperUnfoldTestBounds(EvsPaperUnfoldTestSurface(Shape, 0.001f, Settings)).GetSize();
		TestTrue(Name + TEXT("たたんだ姿は、折り目の数だけ小さい"), ClosedSize.X < OpenBox.GetSize().X / Cols * 1.25 && ClosedSize.Y < OpenBox.GetSize().Y / Rows * 1.25);
		TestTrue(Name + TEXT("たたんだ紙は、画面の下に隠れている"), EvsPaperUnfoldTestBounds(EvsPaperUnfoldTestSurface(Shape, 0.001f, Settings)).Min.Y > 0.5);

		// 面は奥から手前の順（手前の面をあとに描く）。
		bool bSorted = true;
		const FEvsPaperSurface Half = EvsPaperUnfoldTestSurface(Shape, 0.5f, Settings);
		for (int32 Index = 1; Index < Half.Panels.Num(); ++Index)
		{
			bSorted = bSorted && Half.Panels[Index - 1].Depth >= Half.Panels[Index].Depth;
		}
		TestTrue(Name + TEXT("描く順は、奥から手前"), bSorted);
	}

	// 傾けず・揺らさず・折り目が無ければ、紙の中心は画面の中心で、長方形に見える。上を奥へ傾けると、上の縁が短く見える。
	FEvsPaperUnfoldSettings Flat = Settings;
	Flat.TiltYawDeg = 0.f;
	Flat.TiltPitchDeg = 0.f;
	Flat.BreathDeg = 0.f;
	const FEvsPaperSurface Plain = EvsPaperUnfoldTestSurface(FEvsPaperShape(), 1.f, Flat);
	TestTrue(TEXT("傾けなければ、紙の中心は画面の中心"), Plain.Project(FVector2D(0.5, 0.5)).IsNearlyZero(1.0e-6));
	TestTrue(TEXT("傾けなければ、縁は水平と垂直"), FMath::Abs(Plain.Project(FVector2D(0.0, 0.0)).Y - Plain.Project(FVector2D(1.0, 0.0)).Y) < 1.0e-6
		&& FMath::Abs(Plain.Project(FVector2D(0.0, 0.0)).X - Plain.Project(FVector2D(0.0, 1.0)).X) < 1.0e-6);
	const FEvsPaperSurface Tilted = EvsPaperUnfoldTestSurface(FEvsPaperShape(), 1.f, Settings);
	TestTrue(TEXT("上の縁は下の縁より短く見える（上が奥）"), Tilted.Project(FVector2D(1.0, 0.0)).X - Tilted.Project(FVector2D(0.0, 0.0)).X < Tilted.Project(FVector2D(1.0, 1.0)).X - Tilted.Project(FVector2D(0.0, 1.0)).X);
	TestTrue(TEXT("右の縁は左の縁より短く見える（右が奥）"), Tilted.Project(FVector2D(1.0, 1.0)).Y - Tilted.Project(FVector2D(1.0, 0.0)).Y < Tilted.Project(FVector2D(0.0, 1.0)).Y - Tilted.Project(FVector2D(0.0, 0.0)).Y);
	return true;
}

#endif
