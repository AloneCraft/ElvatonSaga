// 計測と長い遊びの起動（仕様書 20.01・20.02.03・20.04.03・20.06・20.08.03）の手順の決まりの試験。
// 計測そのものは画面のある別の起動で行う（Tools/bench_twice.bat ほか）。時間の長さで合否を決める試験は作らない（DEC-259(6)）。
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "EvsBenchPlan.h"
#include "EvsBenchRun.h"
#include "EvsFooting.h"
#include "EvsFootingData.h"
#include "EvsGameSubsystems.h"
#include "EvsMapImport.h"
#include "EvsWorldDoc.h"
#include "EvsWorldGen.h"
#include "HAL/IConsoleManager.h"
#include "Misc/Paths.h"

namespace EvsBenchPlanAcceptance
{
	const EAutomationTestFlags BenchFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	// 中央値の判定に使う、待ち時間の 1 回分。
	TSharedPtr<FJsonObject> BenchWaitRun(double Boot, double NewGame, double Load, bool bRendering = true)
	{
		const TSharedPtr<FJsonObject> Run = MakeShared<FJsonObject>();
		Run->SetNumberField(TEXT("bootSeconds"), Boot);
		Run->SetNumberField(TEXT("newGameSeconds"), NewGame);
		Run->SetNumberField(TEXT("loadSeconds"), Load);
		Run->SetBoolField(TEXT("rendering"), bRendering);
		return Run;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsBenchPlanOptionsTest, "Evs.Game.BenchPlan.Options", EvsBenchPlanAcceptance::BenchFlags)
bool FEvsBenchPlanOptionsTest::RunTest(const FString& Parameters)
{
	using namespace EvsBenchPlan;
	// いままでの起動（引数なし・メモリの目安）は変わらない。
	TestTrue(TEXT("-EvsBench だけなら、場面は選ばれない"), ParseOptions(TEXT("-EvsBench")).Scene == EScene::None);
	TestTrue(TEXT("-EvsMemMinutes を足しても同じ"), ParseOptions(TEXT("-EvsBench -EvsMemMinutes=5 -EvsBenchRun=1")).Scene == EScene::None);
	TestFalse(TEXT("いままでの起動は、記録の枠を変えない"), UsesOwnSlots(TEXT("-EvsBench -EvsBenchRun=2")));

	TestTrue(TEXT("walk"), ParseOptions(TEXT("-EvsBench -EvsBenchScene=walk")).Scene == EScene::Walk);
	TestTrue(TEXT("town"), ParseOptions(TEXT("-EvsBench -EvsBenchScene=town")).Scene == EScene::Town);
	const FOptions Battle = ParseOptions(TEXT("-EvsBench -EvsBenchScene=battle"));
	TestTrue(TEXT("battle は、人数が無ければ 300 人"), Battle.Scene == EScene::Battle && Battle.People == 300 && Battle.Error.IsEmpty());
	const FOptions Step = ParseOptions(TEXT("-EvsBench -EvsBenchPeople=600 -EvsBenchRun=1"));
	TestTrue(TEXT("人数だけでも戦闘"), Step.Scene == EScene::Battle && Step.People == 600 && Step.Error.IsEmpty());
	TestEqual(TEXT("結果の名前に人数が入る"), SceneName(Step), FString(TEXT("battle_600")));
	const FOptions Round = ParseOptions(TEXT("-EvsBench -EvsBenchScene=round"));
	TestTrue(TEXT("round は 30 分"), Round.Scene == EScene::Round && Round.RoundMinutes == 30.0);
	TestTrue(TEXT("round の長さは -EvsMemMinutes で変わる"), FMath::IsNearlyEqual(ParseOptions(TEXT("-EvsBenchScene=round -EvsMemMinutes=3")).RoundMinutes, 3.0));
	TestTrue(TEXT("0 分は 30 分とみなす"), ParseOptions(TEXT("-EvsBenchScene=round -EvsMemMinutes=0")).RoundMinutes == 30.0);

	// 誤った引数は、黙って別の場面を測らない。
	TestFalse(TEXT("知らない場面は誤り"), ParseOptions(TEXT("-EvsBenchScene=field")).Error.IsEmpty());
	TestFalse(TEXT("決めていない人数は誤り"), ParseOptions(TEXT("-EvsBenchPeople=200")).Error.IsEmpty());
	TestFalse(TEXT("数でない人数は誤り"), ParseOptions(TEXT("-EvsBenchPeople=many")).Error.IsEmpty());
	TestFalse(TEXT("歩く場面に人数は付けられない"), ParseOptions(TEXT("-EvsBenchScene=walk -EvsBenchPeople=300")).Error.IsEmpty());

	TestTrue(TEXT("場面の計測は、計測用の枠を使う"), UsesOwnSlots(TEXT("-EvsBench -EvsBenchScene=round")));
	TestTrue(TEXT("待ち時間の計測も、計測用の枠を使う"), IsWaitRequested(TEXT("-EvsBenchWait")) && UsesOwnSlots(TEXT("-EvsBenchWait -EvsBenchWaitFrom=1.5")));
	TestFalse(TEXT("-EvsBenchWaitFrom だけでは、待ち時間を測らない"), IsWaitRequested(TEXT("-EvsBenchWaitFrom=1.5")));
	return true;
}

// 頼んだ大きさで描けていない計測（-ForceRes が無く、888×500 で描いていた）に、合否を付けない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsBenchPlanScreenSizeTest, "Evs.Game.BenchPlan.ScreenSize", EvsBenchPlanAcceptance::BenchFlags)
bool FEvsBenchPlanScreenSizeTest::RunTest(const FString& Parameters)
{
	using namespace EvsBenchPlan;
	TestTrue(TEXT("1920×1080 なら測る"), ScreenSizeProblem(FVector2D(1920.0, 1080.0)).IsEmpty());
	const FString Small = ScreenSizeProblem(FVector2D(888.0, 500.0));
	TestTrue(TEXT("888×500 は、条件を満たさない。理由に、いまの大きさと、要る大きさが入る"), Small.Contains(TEXT("条件を満たさない")) && Small.Contains(TEXT("888×500")) && Small.Contains(TEXT("1920×1080")));
	for (const FVector2D& Size : { FVector2D(1920.0, 1079.0), FVector2D(1919.0, 1080.0), FVector2D(1080.0, 1920.0), FVector2D(3840.0, 2160.0), FVector2D::ZeroVector })
	{
		TestFalse(FString::Printf(TEXT("%.0f×%.0f も測らない"), Size.X, Size.Y), ScreenSizeProblem(Size).IsEmpty());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsBenchPlanGpuCaptureTest, "Evs.Game.BenchPlan.GpuCapture", EvsBenchPlanAcceptance::BenchFlags)
bool FEvsBenchPlanGpuCaptureTest::RunTest(const FString& Parameters)
{
	using namespace EvsBenchPlan;
	// 合否を付ける計測には、GPU の記録を混ぜない。
	TestFalse(TEXT("-EvsBench だけなら取らない"), IsGpuCaptureRequested(TEXT("-EvsBench -EvsBenchRun=1")));
	TestFalse(TEXT("-EvsBench が無ければ取らない"), IsGpuCaptureRequested(TEXT("-EvsAutoShot -EvsBenchGpu")));
	TestTrue(TEXT("いままでの戦闘で取れる"), IsGpuCaptureRequested(TEXT("-EvsBench -EvsBenchGpu")));
	TestTrue(TEXT("GPU の引数だけでは、場面は変わらない"), ParseOptions(TEXT("-EvsBench -EvsBenchGpu")).Scene == EScene::None);
	for (const TCHAR* Scene : { TEXT("walk"), TEXT("town"), TEXT("battle") })
	{
		const FString Line = FString::Printf(TEXT("-EvsBench -EvsBenchScene=%s -EvsBenchGpu"), Scene);
		TestTrue(FString::Printf(TEXT("%s で取れる"), Scene), IsGpuCaptureRequested(*Line) && ParseOptions(*Line).Error.IsEmpty());
	}
	TestFalse(TEXT("30 分の周では取らない（誤りにする）"), ParseOptions(TEXT("-EvsBench -EvsBenchScene=round -EvsBenchGpu")).Error.IsEmpty());

	// 合否の付く結果を上書きしない。
	TestEqual(TEXT("ふだんの結果の名前は変わらない"), ResultFile(TEXT("walk"), false), FString(TEXT("bench_walk_latest.json")));
	TestEqual(TEXT("いままでの戦闘の結果の名前も変わらない"), ResultFile(TEXT("perf"), false), FString(TEXT("bench_perf_latest.json")));
	TestNotEqual(TEXT("GPU の記録は、別の名前"), ResultFile(TEXT("walk"), true), ResultFile(TEXT("walk"), false));

	TestFalse(TEXT("この試験の起動では頼まれていない"), EvsBenchRun::IsGpuCaptureRequested());
	TestTrue(TEXT("頼まれていなければ、書き終わりを待たない"), EvsBenchRun::IsGpuCaptureDone());
	// エンジンの版を上げて変数の名前が変わると、内訳が黙って空になる。
	TestNotNull(TEXT("GPU の仕事ごとの時間を CSV に出す変数がある"), IConsoleManager::Get().FindConsoleVariable(TEXT("r.GPUCsvStatsEnabled")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsBenchPlanBattleTest, "Evs.Game.BenchPlan.Battle", EvsBenchPlanAcceptance::BenchFlags)
bool FEvsBenchPlanBattleTest::RunTest(const FString& Parameters)
{
	using namespace EvsBenchPlan;
	// 目標：ふだんは平均 60 コマ・遅い 5% でも 45 コマ、大きな戦闘（300 人）は平均 30 コマ。ほかの人数は決まっていない。
	FEvsPerfCriteria Criteria;
	TestTrue(TEXT("歩く場面の目標"), TargetFor(EScene::Walk, 0, Criteria) && FMath::IsNearlyEqual(Criteria.TargetMeanMs, 1000.0 / 60.0) && FMath::IsNearlyEqual(Criteria.MaxP95Ms, 1000.0 / 45.0));
	TestTrue(TEXT("町の目標も同じ"), TargetFor(EScene::Town, 0, Criteria) && FMath::IsNearlyEqual(Criteria.TargetMeanMs, 1000.0 / 60.0));
	TestTrue(TEXT("300 人の戦闘の目標"), TargetFor(EScene::Battle, 300, Criteria) && FMath::IsNearlyEqual(Criteria.TargetMeanMs, 1000.0 / 30.0));
	for (const int32 People : { 30, 100, 600 })
	{
		TestFalse(FString::Printf(TEXT("%d 人の目標は決まっていないので、合否を付けない"), People), TargetFor(EScene::Battle, People, Criteria));
	}
	TestFalse(TEXT("周に、コマの目標は無い"), TargetFor(EScene::Round, 0, Criteria));

	FEvsMasterData Data;
	TArray<FString> Errors;
	if (!TestTrue(TEXT("実データを読める"), Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors)))
	{
		return false;
	}
	for (const int32 People : { 30, 100, 300, 600 })
	{
		int32 Allies = 0;
		int32 Enemies = 0;
		SplitPeople(People, Allies, Enemies);
		TestTrue(FString::Printf(TEXT("%d 人を分けても、合計は変わらず、敵の方が多い（%d・%d）"), People, Allies, Enemies), IsPeopleStep(People) && Allies + Enemies == People && Allies > 0 && Enemies > Allies);
		bool bAllFound = true;
		for (int32 Index = 0; Index < People; ++Index)
		{
			bAllFound &= Data.FindUnitType(Index < Allies ? AllyTypeAt(Index) : EnemyTypeAt(Index - Allies)) != nullptr;
		}
		TestTrue(FString::Printf(TEXT("%d 人の種類は、全部データにある"), People), bAllFound);
	}
	int32 Allies = 0;
	int32 Enemies = 0;
	SplitPeople(300, Allies, Enemies);
	TestTrue(TEXT("300 人は、いままでと同じ味方 100・敵 200"), Allies == 100 && Enemies == 200);
	TMap<FName, int32> Roles;
	for (int32 Index = 0; Index < 100; ++Index)
	{
		++Roles.FindOrAdd(AllyTypeAt(Index));
	}
	TestTrue(TEXT("役割の割合は、前衛 4・盾役 2・斥候 2・支援役 2"), Roles.FindRef(TEXT("ally_fighter")) == 40 && Roles.FindRef(TEXT("ally_guard")) == 20
		&& Roles.FindRef(TEXT("ally_scout")) == 20 && Roles.FindRef(TEXT("ally_healer")) == 20);

	// 途中で止める条件。
	FString Reason;
	TestFalse(TEXT("1 秒 16 コマなら続ける"), ShouldStopBattle(30.0, 1000.0 / 16.0, Reason));
	TestTrue(TEXT("理由は空のまま"), Reason.IsEmpty());
	TestTrue(TEXT("1 秒 14 コマなら止め、理由が付く"), ShouldStopBattle(30.0, 1000.0 / 14.0, Reason) && !Reason.IsEmpty());
	TestFalse(TEXT("始めの数秒の重さでは止めない"), ShouldStopBattle(3.0, 1000.0, Reason));
	TestTrue(TEXT("10 分で止める"), ShouldStopBattle(600.0, 10.0, Reason));
	return true;
}

// 歩く計測の道：点の順、W1 の地面で通れること、川底がぬかるみの中にあること。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsBenchPlanRouteTest, "Evs.Game.BenchPlan.Route", EvsBenchPlanAcceptance::BenchFlags)
bool FEvsBenchPlanRouteTest::RunTest(const FString& Parameters)
{
	using namespace EvsBenchPlan;
	TArray<int32> Visited;
	int32 Index = 0;
	int32 Direction = 1;
	for (int32 Step = 0; Step < 6; ++Step)
	{
		AdvanceRoute(3, Index, Direction);
		Visited.Add(Index);
	}
	TestTrue(TEXT("端まで行ったら折り返す"), Visited == TArray<int32>({ 1, 2, 1, 0, 1, 2 }));
	Index = 0;
	AdvanceRoute(1, Index, Direction);
	TestEqual(TEXT("点が 1 つなら動かない"), Index, 0);

	const TArray<FVector2D>& Route = WalkRouteCm();
	FEvsWorldDoc Doc;
	TArray<FString> Errors;
	FEvsMasterData Data;
	if (!TestTrue(TEXT("道の点がある"), Route.Num() >= 2)
		|| !TestTrue(TEXT("W1 を読める"), EvsWorldDocIO::Load(FPaths::ProjectDir() / TEXT("WorldData/W1"), Doc, Errors))
		|| !TestTrue(TEXT("実データを読める"), Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors)))
	{
		return false;
	}
	const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
	const FEvsGenTerrain Terrain(Doc.MakeTerrainSampler(), Plan);
	const FEvsMaskTerrain* Mask = Terrain.GetBase().GetMaskTerrain();
	TArray<FVector2D> Pairs;
	for (const FEvsBarrierDef& Barrier : Doc.Sketch.Barriers)
	{
		EvsBarrier::AppendSegments(Barrier, Pairs);
	}
	TestTrue(TEXT("大岩と倒木の列を読める"), Pairs.Num() >= 2);
	double NearestM = TNumericLimits<double>::Max();
	double SteepestM = 0.0;
	bool bWater = false;
	for (int32 Leg = 0; Leg + 1 < Route.Num(); ++Leg)
	{
		const FVector2D From = Route[Leg] / 100.0;
		const FVector2D To = Route[Leg + 1] / 100.0;
		double LastHeightM = Terrain.HeightM(From.X, From.Y);
		constexpr int32 Samples = 40;
		for (int32 Sample = 1; Sample <= Samples; ++Sample)
		{
			const FVector2D At = FMath::Lerp(From, To, static_cast<double>(Sample) / Samples);
			const double HeightM = Terrain.HeightM(At.X, At.Y);
			SteepestM = FMath::Max(SteepestM, FMath::Abs(HeightM - LastHeightM) / (FVector2D::Distance(From, To) / Samples));
			LastHeightM = HeightM;
			bWater |= Mask && Mask->IsBlockedWaterAt(At.X, At.Y, HeightM);
			for (int32 Pair = 0; Pair + 1 < Pairs.Num(); Pair += 2)
			{
				NearestM = FMath::Min(NearestM, FVector2D::Distance(At, FMath::ClosestPointOnSegment2D(At, Pairs[Pair], Pairs[Pair + 1])));
			}
		}
	}
	TestFalse(TEXT("道は、入れない水を通らない"), bWater);
	TestTrue(FString::Printf(TEXT("道は、大岩と倒木の列に当たらない（いちばん近い所 %.1fm）"), NearestM), NearestM > EvsBarrier::BlockDistanceM);
	TestTrue(FString::Printf(TEXT("歩いて上れる坂（いちばん急な所 1m で %.2fm）"), SteepestM), SteepestM < 1.0);
	const TArray<FEvsFootingArea> Areas = EvsFootingData::Select(Data.Footing, TEXT("W1"));
	TestTrue(TEXT("川底は、ぬかるみの中（遅くなる）"), EvsFooting::ScaleAt(Areas, Route.Last().X / 100.0, Route.Last().Y / 100.0) < 1.f);
	return true;
}

// 30 分の周：6 つの段を順に回り、止まった・使いすぎ・増え続けは不合格。測れていないことは合格にしない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsBenchPlanRoundTest, "Evs.Game.BenchPlan.Round", EvsBenchPlanAcceptance::BenchFlags)
bool FEvsBenchPlanRoundTest::RunTest(const FString& Parameters)
{
	using namespace EvsBenchPlan;
	TSet<FString> Names;
	EPhase Phase = EPhase::Field;
	int32 Steps = 0;
	for (bool bLapDone = false; !bLapDone && Steps < 20; ++Steps)
	{
		Names.Add(PhaseName(Phase));
		TestTrue(TEXT("どの段にも制限時間がある"), PhaseTimeLimit(Phase) > 0.0);
		Phase = NextPhase(Phase, bLapDone);
	}
	TestTrue(TEXT("6 つの段（野外・町・戦闘・メニュー・記録・読み込み）で 1 周し、野外へ戻る"), Steps == 6 && Names.Num() == 6 && Phase == EPhase::Field);
	TestTrue(TEXT("時間の内なら次の周を始める"), ShouldStartLap(1799.0, 1800.0));
	TestFalse(TEXT("30 分たったら始めない"), ShouldStartLap(1800.0, 1800.0));

	auto Samples = [](double Seconds, double GrowthMb)
	{
		TArray<FEvsMemorySample> Out;
		for (double At = 0.0; At <= Seconds; At += 1.0)
		{
			FEvsMemorySample& Sample = Out.AddDefaulted_GetRef();
			Sample.Seconds = At;
			Sample.UsedPhysicalBytes = static_cast<uint64>((4096.0 + GrowthMb * At / Seconds) * 1024.0 * 1024.0);
			Sample.GpuTextureBytes = 1ull * 1024 * 1024 * 1024;
		}
		return Out;
	};
	TestTrue(TEXT("増えなければ合格"), JudgeRound(false, EvsPerf::JudgeMemory(Samples(1800.0, 0.0), 0, true)) == EResult::Pass);
	TestTrue(TEXT("増え続ければ不合格"), JudgeRound(false, EvsPerf::JudgeMemory(Samples(1800.0, 3000.0), 0, true)) == EResult::Fail);
	TestTrue(TEXT("途中で止まれば、メモリがよくても不合格"), JudgeRound(true, EvsPerf::JudgeMemory(Samples(1800.0, 0.0), 0, true)) == EResult::Fail);
	TestTrue(TEXT("8GB を超えれば不合格"), JudgeRound(false, EvsPerf::JudgeMemory(Samples(60.0, 0.0), 9ull * 1024 * 1024 * 1024, true)) == EResult::Fail);
	TestTrue(TEXT("短ければ判定しない"), JudgeRound(false, EvsPerf::JudgeMemory(Samples(60.0, 0.0), 0, true)) == EResult::NotJudged);
	TestTrue(TEXT("描画なしなら判定しない"), JudgeRound(false, EvsPerf::JudgeMemory(Samples(1800.0, 0.0), 0, false)) == EResult::NotJudged);
	TestTrue(TEXT("標本が無ければ判定しない"), JudgeRound(false, EvsPerf::JudgeMemory({}, 0, true)) == EResult::NotJudged);
	return true;
}

// 2 時間の周：長さ、障害を入れる順、題名への戻し方。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsBenchPlanSoakTest, "Evs.Game.BenchPlan.Soak", EvsBenchPlanAcceptance::BenchFlags)
bool FEvsBenchPlanSoakTest::RunTest(const FString& Parameters)
{
	using namespace EvsBenchPlan;
	double Minutes = 0.0;
	TestFalse(TEXT("長さが無ければ、いままでどおり 1 周"), ReadSoakMinutes(TEXT("-EvsPlayTest -EvsPlayTestOut=a.txt"), Minutes));
	TestFalse(TEXT("0 分も 1 周"), ReadSoakMinutes(TEXT("-EvsPlayTest -EvsPlayTestMinutes=0"), Minutes));
	TestTrue(TEXT("120 分"), ReadSoakMinutes(TEXT("-EvsPlayTest -EvsPlayTestMinutes=120"), Minutes) && Minutes == 120.0);
	TestTrue(TEXT("短くても 2 周は回す"), ShouldStartSoakLap(1, 600.0, 60.0));
	TestFalse(TEXT("2 周して時間が過ぎたら終わる"), ShouldStartSoakLap(2, 600.0, 60.0));
	TestTrue(TEXT("時間の内なら 3 周目へ"), ShouldStartSoakLap(2, 600.0, 7200.0));

	// 10 分の周を 2 時間：障害は 1 つずつ、決めた順に 1 回だけ入る。
	TArray<EFault> Order;
	for (int32 Lap = 1; Lap <= 12; ++Lap)
	{
		const TArray<EFault> Due = FaultsDue(Order.Num(), Lap * 600.0, 7200.0, Lap == 12);
		TestTrue(FString::Printf(TEXT("%d 周目の後に入る障害は 1 つまで"), Lap), Due.Num() <= 1);
		Order.Append(Due);
	}
	const TArray<EFault> All = { EFault::SaveFailure, EFault::BrokenSave, EFault::PadLost };
	TestTrue(TEXT("記録の失敗・壊れた記録・コントローラーの順に全部入る"), Order == All);
	TestTrue(TEXT("最初の周の後には、まだ入れない"), FaultsDue(0, 600.0, 7200.0, false).Num() == 0);
	TestTrue(TEXT("最後の周の後には、残りを全部入れる"), FaultsDue(1, 60.0, 7200.0, true) == TArray<EFault>({ EFault::BrokenSave, EFault::PadLost }));
	TestTrue(TEXT("全部入れた後は、もう入れない"), FaultsDue(3, 7200.0, 7200.0, true).Num() == 0);

	// どの画面で周が終わっても、題名へ戻る手がある。
	for (const EEvsScreen Screen : { EEvsScreen::Playing, EEvsScreen::Menu, EEvsScreen::Shop, EEvsScreen::QuestOffer, EEvsScreen::SaveSlots, EEvsScreen::GuildMenu })
	{
		TestTrue(FString::Printf(TEXT("画面 %d から次の手がある"), static_cast<int32>(Screen)), NextRestore(Screen) != ERestore::Wait && NextRestore(Screen) != ERestore::Done);
	}
	TestTrue(TEXT("題名なら終わり・飛んでいる間は待つ"), NextRestore(EEvsScreen::Title) == ERestore::Done && NextRestore(EEvsScreen::Flying) == ERestore::Wait);
	return true;
}

// 待ち時間のまとめ（仕様書 20.06）：3 回の中央値。1 つでも測れなければ、全体の合否を付けない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsBenchPlanWaitSummaryTest, "Evs.Game.BenchPlan.WaitSummary", EvsBenchPlanAcceptance::BenchFlags)
bool FEvsBenchPlanWaitSummaryTest::RunTest(const FString& Parameters)
{
	using namespace EvsBenchPlanAcceptance;
	auto Verdict = [](const TArray<TSharedPtr<FJsonObject>>& Runs) { return EvsBenchRun::MakeWaitSummary(Runs)->GetStringField(TEXT("verdict")); };
	const TSharedRef<FJsonObject> Good = EvsBenchRun::MakeWaitSummary({ BenchWaitRun(28.0, 15.0, 9.0), BenchWaitRun(60.0, 12.0, 8.0), BenchWaitRun(25.0, 14.0, 40.0) });
	TestEqual(TEXT("1 回ずつ遅くても、中央値が目標の内なら合格"), Good->GetStringField(TEXT("verdict")), FString(TEXT("pass")));
	TestTrue(TEXT("起動の中央値 28 秒"), FMath::IsNearlyEqual(Good->GetObjectField(TEXT("bootSeconds"))->GetNumberField(TEXT("medianSeconds")), 28.0));
	TestEqual(TEXT("読み込みが 2 回遅ければ不合格"), Verdict({ BenchWaitRun(28.0, 15.0, 11.0), BenchWaitRun(20.0, 12.0, 8.0), BenchWaitRun(25.0, 14.0, 40.0) }), FString(TEXT("fail")));
	TestEqual(TEXT("2 回だけなら判定しない"), Verdict({ BenchWaitRun(28.0, 15.0, 9.0), BenchWaitRun(20.0, 12.0, 8.0) }), FString(TEXT("not_judged")));
	TestEqual(TEXT("測れなかった値があれば判定しない"), Verdict({ BenchWaitRun(-1.0, 15.0, 9.0), BenchWaitRun(20.0, 12.0, 8.0), BenchWaitRun(25.0, 14.0, 9.0) }), FString(TEXT("not_judged")));
	TestEqual(TEXT("描画なしの回があれば判定しない"), Verdict({ BenchWaitRun(28.0, 15.0, 9.0, false), BenchWaitRun(20.0, 12.0, 8.0), BenchWaitRun(25.0, 14.0, 9.0) }), FString(TEXT("not_judged")));
	TestEqual(TEXT("記録が無ければ判定しない"), Verdict({}), FString(TEXT("not_judged")));
	return true;
}

#endif	// WITH_DEV_AUTOMATION_TESTS
