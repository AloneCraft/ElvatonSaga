// 性能の計測の記録（仕様書 20.01 フレームレート・19.12 プロファイリング）の試験。
// 確かめるのは集計の正しさと記録の形だけ。時間の長さで合否を決める試験は、機械の速さで揺れるので作らない。
// 世界を進めない（時間は与えた数字だけ）ので、1 コマの秒は使わない。
#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "EvsPerfRecord.h"
#include "EvsUnitSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags PftFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	bool PftNear(double A, double B, double Tolerance = 1e-9)
	{
		return FMath::Abs(A - B) <= Tolerance;
	}

	TArray<float> PftRange(int32 First, int32 Last)
	{
		TArray<float> Values;
		for (int32 Value = First; Value <= Last; ++Value)
		{
			Values.Add(static_cast<float>(Value));
		}
		return Values;
	}

	FEvsPerfSummary PftSummary(double MeanMs, double LongRatio)
	{
		FEvsPerfSummary Summary;
		Summary.MeanMs = MeanMs;
		Summary.LongRatio = LongRatio;
		return Summary;
	}

	// 人物の処理の時間（ms）を、エンジンの時刻の数え方（サイクル）に直して入れる。
	uint64 PftCycles(double Ms)
	{
		return static_cast<uint64>(Ms / 1000.0 / FPlatformTime::GetSecondsPerCycle64());
	}

	// 6 コマ・2 本の内訳＋参考 1 本の記録。数字はどれも 2 進数で正確に表せる（JSON を往復しても変わらない）。
	FEvsPerfRecord PftMakeRecord()
	{
		FEvsPerfRecord Record;
		Record.Condition.Scene = TEXT("味方100・敵200");
		Record.Condition.Allies = 100;
		Record.Condition.Enemies = 200;
		Record.Condition.bVisuals = true;
		Record.Condition.Build = TEXT("Development");
		Record.Condition.Engine = TEXT("5.8.4");
		Record.Condition.Platform = TEXT("Windows");
		Record.Condition.Cpu = TEXT("テスト用CPU");
		Record.Condition.Gpu = TEXT("テスト用GPU");
		Record.Condition.Cores = 8;
		Record.Condition.bRendering = false;
		Record.Condition.Note = TEXT("計測の道具の負荷は含まない");
		Record.LongFrameMs = 4.0;
		FEvsPerfExclusion Warmup;
		Warmup.StartFrame = 0;
		Warmup.Length = 2;
		Warmup.Reason = TEXT("立ち上がり");
		Record.Exclusions.Add(Warmup);
		Record.TotalSeries = { 8.f, 6.f, 2.f, 2.5f, 5.f, 2.f };
		FEvsPerfChannel A;
		A.Name = TEXT("a");
		A.Series = { 5.f, 4.f, 1.f, 1.5f, 3.f, 1.f };
		FEvsPerfChannel B;
		B.Name = TEXT("b");
		B.Series = { 3.f, 2.f, 1.f, 1.f, 2.f, 1.f };
		FEvsPerfChannel Wall;
		Wall.Name = TEXT("wall");
		Wall.bPartOfTotal = false;
		Wall.Series = { 9.f, 7.f, 3.f, 3.5f, 6.f, 3.f };
		Record.Channels = { A, B, Wall };
		Record.Recompute();
		return Record;
	}
}

// 平均・中央値・上位の分位・最大・長いコマの数と連なりが、与えた列から正しく出る。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPerfSummaryTest, "Evs.Mass.Perf.Summary", PftFlags)
bool FEvsPerfSummaryTest::RunTest(const FString& Parameters)
{
	const TArray<FEvsPerfExclusion> None;
	const FEvsPerfSummary S = EvsPerf::Summarize(PftRange(1, 10), None, 8.5);
	TestEqual(TEXT("コマ数"), S.IncludedFrames, 10);
	TestEqual(TEXT("除外は 0"), S.ExcludedFrames, 0);
	TestTrue(TEXT("合計 55"), PftNear(S.SumMs, 55.0));
	TestTrue(TEXT("平均 5.5"), PftNear(S.MeanMs, 5.5));
	TestTrue(TEXT("中央値（偶数個は真ん中 2 つの平均）5.5"), PftNear(S.MedianMs, 5.5));
	TestTrue(TEXT("95 分位（順位法）は 10 番目 = 10"), PftNear(S.P95Ms, 10.0));
	TestTrue(TEXT("99 分位は 10"), PftNear(S.P99Ms, 10.0));
	TestTrue(TEXT("最小 1・最大 10"), PftNear(S.MinMs, 1.0) && PftNear(S.MaxMs, 10.0));
	TestEqual(TEXT("最大だったコマの番号"), S.MaxFrame, 9);
	TestEqual(TEXT("閾値 8.5 より長いコマは 2 つ"), S.LongFrames, 2);
	TestTrue(TEXT("長いコマの割合 0.2"), PftNear(S.LongRatio, 0.2));
	TestEqual(TEXT("長いコマの連なりの最長は 2 コマ"), S.LongestRunFrames, 2);
	TestEqual(TEXT("連なりは 8 コマ目から"), S.LongestRunStart, 8);
	TestTrue(TEXT("連なりの時間の合計 19"), PftNear(S.LongestRunMs, 19.0));

	// 閾値と同じ値は長いコマに数えない。
	TestEqual(TEXT("閾値ちょうどは長いコマではない"), EvsPerf::Summarize(PftRange(1, 10), None, 10.0).LongFrames, 0);

	// 順位法：20 個なら 95 分位はちょうど 19 番目、100 分位は最後、0 分位は最初。
	TArray<double> Sorted;
	for (int32 Value = 1; Value <= 20; ++Value) { Sorted.Add(Value); }
	TestTrue(TEXT("20 個の 95 分位は 19"), PftNear(EvsPerf::Percentile(Sorted, 95.0), 19.0));
	TestTrue(TEXT("100 分位は最後"), PftNear(EvsPerf::Percentile(Sorted, 100.0), 20.0));
	TestTrue(TEXT("0 分位は最初"), PftNear(EvsPerf::Percentile(Sorted, 0.0), 1.0));
	TestTrue(TEXT("空の列は 0"), PftNear(EvsPerf::Percentile(TArray<double>(), 95.0), 0.0));

	// 奇数個の中央値・1 個だけ・空・同じ値ばかり。
	const FEvsPerfSummary Odd = EvsPerf::Summarize(TArray<float>({ 3.f, 1.f, 2.f }), None, 100.0);
	TestTrue(TEXT("奇数個の中央値は真ん中の値（並べ替えてから）"), PftNear(Odd.MedianMs, 2.0));
	const FEvsPerfSummary One = EvsPerf::Summarize(TArray<float>({ 7.f }), None, 100.0);
	TestTrue(TEXT("1 個だけなら平均も中央値も最大も同じ"), PftNear(One.MeanMs, 7.0) && PftNear(One.MedianMs, 7.0) && PftNear(One.P95Ms, 7.0) && PftNear(One.MaxMs, 7.0) && PftNear(One.MinMs, 7.0));
	const FEvsPerfSummary Empty = EvsPerf::Summarize(TArray<float>(), None, 100.0);
	TestTrue(TEXT("空の列は全部 0 で、最大のコマは無い"), Empty.IncludedFrames == 0 && PftNear(Empty.MeanMs, 0.0) && PftNear(Empty.LongRatio, 0.0) && Empty.MaxFrame == -1 && Empty.LongestRunStart == -1);
	const FEvsPerfSummary Same = EvsPerf::Summarize(TArray<float>({ 5.f, 5.f, 5.f }), None, 100.0);
	TestEqual(TEXT("同じ値なら最大は先のコマ"), Same.MaxFrame, 0);
	return true;
}

// 除外したコマは集計に入らない。除外の理由は記録に残り、最大のコマの番号は元の列の番号のまま。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPerfExclusionTest, "Evs.Mass.Perf.Exclusion", PftFlags)
bool FEvsPerfExclusionTest::RunTest(const FString& Parameters)
{
	const TArray<float> Series = { 100.f, 2.f, 2.f, 50.f, 2.f, 2.f };
	TArray<FEvsPerfExclusion> Exclusions;
	FEvsPerfExclusion Warmup;
	Warmup.StartFrame = 0;
	Warmup.Length = 1;
	Warmup.Reason = TEXT("立ち上がり");
	FEvsPerfExclusion Loading;
	Loading.StartFrame = 3;
	Loading.Length = 1;
	Loading.Reason = TEXT("読み込み待ち");
	Exclusions = { Warmup, Loading };

	const FEvsPerfSummary All = EvsPerf::Summarize(Series, TArray<FEvsPerfExclusion>(), 10.0);
	const FEvsPerfSummary S = EvsPerf::Summarize(Series, Exclusions, 10.0);
	TestTrue(TEXT("除外しなければ最大は 100（0 番目）"), PftNear(All.MaxMs, 100.0) && All.MaxFrame == 0);
	TestEqual(TEXT("数えたコマ 4・除外 2・列の長さ 6"), S.IncludedFrames * 100 + S.ExcludedFrames * 10 + S.TotalFrames, 4 * 100 + 2 * 10 + 6);
	TestTrue(TEXT("除外すると平均 2・最大 2"), PftNear(S.MeanMs, 2.0) && PftNear(S.MaxMs, 2.0));
	TestEqual(TEXT("最大のコマの番号は元の列の番号（先に出た 1 番目）"), S.MaxFrame, 1);
	TestEqual(TEXT("除外したコマの大きな値は長いコマに数えない"), S.LongFrames, 0);
	TestTrue(TEXT("除外の判定"), EvsPerf::IsExcluded(Exclusions, 0) && !EvsPerf::IsExcluded(Exclusions, 1) && EvsPerf::IsExcluded(Exclusions, 3) && !EvsPerf::IsExcluded(Exclusions, 4));

	// 除外したコマをまたいで、長いコマが「続いた」とは数えない。
	const TArray<float> Long = { 20.f, 20.f, 20.f, 20.f };
	TArray<FEvsPerfRun> Runs;
	FEvsPerfExclusion Middle;
	Middle.StartFrame = 1;
	Middle.Length = 1;
	Middle.Reason = TEXT("描画停止");
	const FEvsPerfSummary Split = EvsPerf::Summarize(Long, TArray<FEvsPerfExclusion>({ Middle }), 10.0, &Runs);
	TestEqual(TEXT("除外で連なりが 2 つに分かれる"), Runs.Num(), 2);
	TestEqual(TEXT("最長は 2 コマ（2 番目から）"), Split.LongestRunFrames * 100 + Split.LongestRunStart, 2 * 100 + 2);
	const FEvsPerfSummary Joined = EvsPerf::Summarize(Long, TArray<FEvsPerfExclusion>(), 10.0, &Runs);
	TestTrue(TEXT("除外しなければ 4 コマ続く 1 つの連なり"), Runs.Num() == 1 && Joined.LongestRunFrames == 4);
	return true;
}

// 長いコマの連なり（位置・長さ・時間）を、出来事に結び付けられる形で出す。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPerfRunsTest, "Evs.Mass.Perf.Runs", PftFlags)
bool FEvsPerfRunsTest::RunTest(const FString& Parameters)
{
	TArray<FEvsPerfRun> Runs;
	const FEvsPerfSummary S = EvsPerf::Summarize(TArray<float>({ 20.f, 20.f, 1.f, 20.f, 1.f, 20.f, 20.f }), TArray<FEvsPerfExclusion>(), 10.0, &Runs);
	if (!TestEqual(TEXT("連なりは 3 つ"), Runs.Num(), 3))
	{
		return false;
	}
	TestTrue(TEXT("1 つめ：0 コマ目から 2 コマ・40ms・最大 20ms"), Runs[0].StartFrame == 0 && Runs[0].Length == 2 && PftNear(Runs[0].SumMs, 40.0) && PftNear(Runs[0].MaxMs, 20.0));
	TestTrue(TEXT("2 つめ：3 コマ目から 1 コマ"), Runs[1].StartFrame == 3 && Runs[1].Length == 1);
	TestTrue(TEXT("3 つめ：5 コマ目から 2 コマ"), Runs[2].StartFrame == 5 && Runs[2].Length == 2);
	TestEqual(TEXT("長いコマは全部で 5 つ"), S.LongFrames, 5);
	TestEqual(TEXT("最長が同じ長さなら先の連なり"), S.LongestRunStart, 0);

	// 遅いコマの内訳：遅い順、同じ値は番号の小さい順、除外したコマは入らない。
	const FEvsPerfRecord Record = PftMakeRecord();
	if (!TestEqual(TEXT("遅いコマは、除外を除いた 4 つ"), Record.Worst.Num(), 4))
	{
		return false;
	}
	TestTrue(TEXT("いちばん遅いのは 4 コマ目（5ms）で、内訳が付く（a=3・b=2・wall=6）"), Record.Worst[0].Frame == 4 && PftNear(Record.Worst[0].TotalMs, 5.0)
		&& Record.Worst[0].ChannelMs.Num() == 3 && PftNear(Record.Worst[0].ChannelMs[0], 3.0) && PftNear(Record.Worst[0].ChannelMs[1], 2.0) && PftNear(Record.Worst[0].ChannelMs[2], 6.0));
	TestTrue(TEXT("次は 3 コマ目（2.5ms）"), Record.Worst[1].Frame == 3);
	TestTrue(TEXT("同じ 2ms は番号の小さい 2 コマ目が先、次が 5 コマ目"), Record.Worst[2].Frame == 2 && Record.Worst[3].Frame == 5);
	TestTrue(TEXT("除外した 0・1 コマ目（8ms・6ms）は入らない"), Record.Worst.FilterByPredicate([](const FEvsPerfWorstFrame& W) { return W.Frame < 2; }).Num() == 0);
	TestEqual(TEXT("件数の指定で絞れる"), EvsPerf::FindWorstFrames(Record.TotalSeries, Record.Channels, Record.Exclusions, 2).Num(), 2);
	TestEqual(TEXT("0 件指定なら空"), EvsPerf::FindWorstFrames(Record.TotalSeries, Record.Channels, Record.Exclusions, 0).Num(), 0);
	return true;
}

// 判定表：目標内・許容内・不合格を区別し、平均が目標内でも長いコマが多ければ不合格にする。
// 基準の数値はここだけの試験用（目標の数値は決まっていない）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPerfJudgeTest, "Evs.Mass.Perf.Judge", PftFlags)
bool FEvsPerfJudgeTest::RunTest(const FString& Parameters)
{
	FEvsPerfCriteria Criteria;
	Criteria.TargetMeanMs = 10.0;
	Criteria.ToleranceMeanMs = 14.0;
	Criteria.MaxLongRatio = 0.05;
	TestTrue(TEXT("平均が目標内で長いコマが少ない：目標内"), EvsPerf::Judge(PftSummary(9.0, 0.0), Criteria) == EEvsPerfVerdict::Pass);
	TestTrue(TEXT("目標ちょうど・割合の上限ちょうどは目標内"), EvsPerf::Judge(PftSummary(10.0, 0.05), Criteria) == EEvsPerfVerdict::Pass);
	TestTrue(TEXT("目標を超え許容内：許容内"), EvsPerf::Judge(PftSummary(12.0, 0.0), Criteria) == EEvsPerfVerdict::Tolerable);
	TestTrue(TEXT("許容ちょうどは許容内"), EvsPerf::Judge(PftSummary(14.0, 0.0), Criteria) == EEvsPerfVerdict::Tolerable);
	TestTrue(TEXT("許容を超えたら不合格"), EvsPerf::Judge(PftSummary(14.5, 0.0), Criteria) == EEvsPerfVerdict::Fail);
	TestTrue(TEXT("平均が目標内でも、長いコマが上限を超えたら不合格"), EvsPerf::Judge(PftSummary(9.0, 0.06), Criteria) == EEvsPerfVerdict::Fail);
	TestTrue(TEXT("許容内の平均でも、長いコマが多ければ不合格"), EvsPerf::Judge(PftSummary(12.0, 0.06), Criteria) == EEvsPerfVerdict::Fail);

	// 列から集計して判定する（平均は良いが、ときどき止まる記録）。
	TArray<float> Steady;
	for (int32 Index = 0; Index < 90; ++Index) { Steady.Add(1.f); }
	for (int32 Index = 0; Index < 10; ++Index) { Steady.Add(20.f); }
	const FEvsPerfSummary Spiky = EvsPerf::Summarize(Steady, TArray<FEvsPerfExclusion>(), 10.0);
	TestTrue(TEXT("平均は目標内（2.9ms）"), Spiky.MeanMs <= Criteria.TargetMeanMs);
	TestTrue(TEXT("長いコマが 1 割あるので不合格"), EvsPerf::Judge(Spiky, Criteria) == EEvsPerfVerdict::Fail);
	TArray<float> Smooth;
	for (int32 Index = 0; Index < 99; ++Index) { Smooth.Add(1.f); }
	Smooth.Add(20.f);
	TestTrue(TEXT("長いコマが 1 割より少なければ（1%）目標内"), EvsPerf::Judge(EvsPerf::Summarize(Smooth, TArray<FEvsPerfExclusion>(), 10.0), Criteria) == EEvsPerfVerdict::Pass);
	TestEqual(TEXT("判定の名前"), FString(EvsPerf::VerdictName(EEvsPerfVerdict::Tolerable)), FString(TEXT("tolerable")));

	// 利用者の目標（2026-12-06）：平均 60 コマ／秒・遅い方 5% でも 45 コマ／秒。下回れば不合格。
	const FEvsPerfCriteria Normal = EvsPerf::UserTargetNormal();
	TArray<float> Fine;
	for (int32 Index = 0; Index < 100; ++Index) { Fine.Add(Index < 95 ? 15.f : 22.f); }
	TestTrue(TEXT("平均 15.35ms・95 分位 15ms：目標内"), EvsPerf::Judge(EvsPerf::Summarize(Fine, TArray<FEvsPerfExclusion>(), 50.0), Normal) == EEvsPerfVerdict::Pass);
	TArray<float> SlowTail;
	for (int32 Index = 0; Index < 100; ++Index) { SlowTail.Add(Index < 90 ? 12.f : 30.f); }
	const FEvsPerfSummary SlowTailSummary = EvsPerf::Summarize(SlowTail, TArray<FEvsPerfExclusion>(), 50.0);
	TestTrue(TEXT("平均は 60 コマ以内（13.8ms）"), SlowTailSummary.MeanMs <= Normal.TargetMeanMs);
	TestTrue(TEXT("遅い方 5% が 45 コマ／秒（22.2ms）より遅いので不合格"), EvsPerf::Judge(SlowTailSummary, Normal) == EEvsPerfVerdict::Fail);
	TArray<float> Heavy;
	for (int32 Index = 0; Index < 100; ++Index) { Heavy.Add(18.f); }
	TestTrue(TEXT("平均 18ms は 60 コマ／秒を下回るので不合格（許容の幅は無い）"), EvsPerf::Judge(EvsPerf::Summarize(Heavy, TArray<FEvsPerfExclusion>(), 50.0), Normal) == EEvsPerfVerdict::Fail);
	const FEvsPerfCriteria Big = EvsPerf::UserTargetBigBattle();
	TestTrue(TEXT("大きな戦闘は平均 30 コマ／秒（33.3ms）まで目標内"), EvsPerf::Judge(EvsPerf::Summarize(Heavy, TArray<FEvsPerfExclusion>(), 50.0), Big) == EEvsPerfVerdict::Pass);
	return true;
}

// 人物の処理の時間の列（FEvsFrameStats）：計測するときだけ溜め、内訳の合計が全体と合い、長すぎれば止め、Reset で空にする。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPerfFrameStatsTest, "Evs.Mass.Perf.FrameStats", PftFlags)
bool FEvsPerfFrameStatsTest::RunTest(const FString& Parameters)
{
	const int32 Actor = static_cast<int32>(EEvsProcessorId::ActorSync);
	const int32 Steering = static_cast<int32>(EEvsProcessorId::Steering);
	{
		FEvsFrameStats Stats;
		Stats.bRecordSeries = true;
		for (int32 Frame = 0; Frame < 5; ++Frame)
		{
			Stats.CyclesThisFrame[Actor].store(PftCycles(1.0));
			Stats.CyclesThisFrame[Steering].store(PftCycles(2.0 + Frame));
			Stats.EndFrame();
		}
		Stats.EndFrame();	// 何も動かなかったコマは数えない
		TestEqual(TEXT("数えたコマは 5"), Stats.Frames, 5);
		TestEqual(TEXT("全体の列も内訳の列も 5 コマ分（動かなかったコマは入らない）"), Stats.TotalSeries.Num() * 100 + Stats.ProcessorSeries[Actor].Num() * 10 + Stats.ProcessorSeries[Steering].Num(), 5 * 100 + 5 * 10 + 5);
		bool bSumsMatch = true;
		bool bValuesMatch = true;
		for (int32 Frame = 0; Frame < Stats.TotalSeries.Num(); ++Frame)
		{
			double Sum = 0.0;
			for (int32 Index = 0; Index < FEvsFrameStats::NumProcessors; ++Index)
			{
				Sum += Stats.ProcessorSeries[Index][Frame];
			}
			bSumsMatch &= PftNear(Sum, Stats.TotalSeries[Frame], 1e-3);
			bValuesMatch &= PftNear(Stats.ProcessorSeries[Actor][Frame], 1.0, 0.01) && PftNear(Stats.ProcessorSeries[Steering][Frame], 2.0 + Frame, 0.01);
		}
		TestTrue(TEXT("どのコマも、内訳の合計が全体と合う"), bSumsMatch);
		TestTrue(TEXT("内訳の値が与えた時間と合う（誤差 0.01ms 以内）"), bValuesMatch);
		TestTrue(TEXT("列の合計が、これまでの集計（TotalMs）と合う"), PftNear(Stats.TotalMs, EvsPerf::Summarize(Stats.TotalSeries, TArray<FEvsPerfExclusion>(), 1000.0).SumMs, 1e-3));

		Stats.Reset();
		TestTrue(TEXT("Reset で列が空になり、打ち切りの印も消える"), Stats.TotalSeries.Num() == 0 && Stats.ProcessorSeries[Actor].Num() == 0 && !Stats.bSeriesTruncated && Stats.Frames == 0);
		TestTrue(TEXT("Reset しても、列を溜める指定は変わらない"), Stats.bRecordSeries);
	}
	{
		FEvsFrameStats Stats;	// 既定では溜めない
		Stats.CyclesThisFrame[Actor].store(PftCycles(1.0));
		Stats.EndFrame();
		TestTrue(TEXT("溜める指定が無ければ、集計は進むが列は空"), Stats.Frames == 1 && Stats.TotalSeries.Num() == 0 && Stats.ProcessorSeries[Actor].Num() == 0);
	}
	{
		FEvsFrameStats Stats;
		Stats.bRecordSeries = true;
		const int32 Over = 3;
		for (int32 Frame = 0; Frame < FEvsFrameStats::MaxSeriesFrames + Over; ++Frame)
		{
			Stats.CyclesThisFrame[Actor].store(PftCycles(0.5));
			Stats.EndFrame();
		}
		TestEqual(TEXT("列は上限で止まる"), Stats.TotalSeries.Num(), FEvsFrameStats::MaxSeriesFrames);
		TestTrue(TEXT("止めたことが印として残る"), Stats.bSeriesTruncated);
		TestEqual(TEXT("集計（コマ数）は止まらない"), Stats.Frames, FEvsFrameStats::MaxSeriesFrames + Over);
		const FEvsPerfRecord Record = FEvsPerfRecord::FromFrameStats(Stats, FEvsPerfCondition(), TArray<FEvsPerfExclusion>(), 4.0);
		TestTrue(TEXT("記録にも打ち切りの印が引き継がれる"), Record.bSeriesTruncated);
	}
	return true;
}

// 人物の処理の列から記録を作る：内訳の名前・割合・集計。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPerfFromStatsTest, "Evs.Mass.Perf.FromFrameStats", PftFlags)
bool FEvsPerfFromStatsTest::RunTest(const FString& Parameters)
{
	const int32 Actor = static_cast<int32>(EEvsProcessorId::ActorSync);
	const int32 Behavior = static_cast<int32>(EEvsProcessorId::Behavior);
	FEvsFrameStats Stats;
	Stats.bRecordSeries = true;
	for (int32 Frame = 0; Frame < 4; ++Frame)
	{
		Stats.CyclesThisFrame[Actor].store(PftCycles(1.0));
		Stats.CyclesThisFrame[Behavior].store(PftCycles(3.0));
		Stats.EndFrame();
	}
	const FEvsPerfRecord Record = FEvsPerfRecord::FromFrameStats(Stats, FEvsPerfCondition(), TArray<FEvsPerfExclusion>(), 10.0);
	if (!TestEqual(TEXT("内訳は処理の数だけある"), Record.Channels.Num(), FEvsFrameStats::NumProcessors))
	{
		return false;
	}
	TestEqual(TEXT("内訳の名前は処理の名前"), Record.Channels[Behavior].Name, FString(FEvsFrameStats::GetProcessorName(EEvsProcessorId::Behavior)));
	TestEqual(TEXT("全体の集計は 4 コマ"), Record.TotalSummary.IncludedFrames, 4);
	TestTrue(TEXT("全体の平均は約 4ms（1+3）"), PftNear(Record.TotalSummary.MeanMs, 4.0, 0.02));
	TestTrue(TEXT("behavior の割合は約 75%、actorSync は約 25%"), PftNear(Record.ChannelShare[Behavior], 0.75, 0.01) && PftNear(Record.ChannelShare[Actor], 0.25, 0.01));
	double ShareSum = 0.0;
	for (const double Share : Record.ChannelShare) { ShareSum += Share; }
	TestTrue(TEXT("内訳の割合の合計は 1"), PftNear(ShareSum, 1.0, 1e-6));
	return true;
}

// 記録の形：条件・除外の理由・要約・長いコマの連なり・遅いコマの内訳が出る。生の列つきで保存すれば、読み戻して同じ集計をやり直せる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPerfRecordTest, "Evs.Mass.Perf.Record", PftFlags)
bool FEvsPerfRecordTest::RunTest(const FString& Parameters)
{
	const FEvsPerfRecord Record = PftMakeRecord();
	TestEqual(TEXT("数えたコマ（除外 2 を引いた 4）"), Record.TotalSummary.IncludedFrames, 4);
	TestTrue(TEXT("全体の平均 2.875・最大 5（4 コマ目）"), PftNear(Record.TotalSummary.MeanMs, 2.875) && PftNear(Record.TotalSummary.MaxMs, 5.0) && Record.TotalSummary.MaxFrame == 4);
	TestTrue(TEXT("長いコマ（4ms 超）は 1 つで、連なりは 4 コマ目から 1 コマ"), Record.TotalSummary.LongFrames == 1 && Record.LongRuns.Num() == 1 && Record.LongRuns[0].StartFrame == 4);
	TestTrue(TEXT("内訳の割合：a は 6.5/11.5・b は 5/11.5、別枠の wall は 0"), PftNear(Record.ChannelShare[0], 6.5 / 11.5) && PftNear(Record.ChannelShare[1], 5.0 / 11.5) && PftNear(Record.ChannelShare[2], 0.0));
	TestTrue(TEXT("a と b の割合の合計は 1"), PftNear(Record.ChannelShare[0] + Record.ChannelShare[1], 1.0));

	// 生の列つき：読み戻して同じ集計になる。
	const FString WithSeries = Record.ToJson(true);
	FEvsPerfRecord Back;
	if (!TestTrue(TEXT("生の列つきの記録を読み戻せる"), FEvsPerfRecord::FromJson(WithSeries, Back)))
	{
		return false;
	}
	TestTrue(TEXT("条件が戻る（日本語の文字も）"), Back.Condition.Scene == Record.Condition.Scene && Back.Condition.Allies == 100 && Back.Condition.Enemies == 200 && Back.Condition.bVisuals
		&& Back.Condition.Build == TEXT("Development") && Back.Condition.Cpu == Record.Condition.Cpu && Back.Condition.Cores == 8 && !Back.Condition.bRendering && Back.Condition.Note == Record.Condition.Note);
	TestTrue(TEXT("除外とその理由が戻る"), Back.Exclusions.Num() == 1 && Back.Exclusions[0].StartFrame == 0 && Back.Exclusions[0].Length == 2 && Back.Exclusions[0].Reason == TEXT("立ち上がり"));
	TestTrue(TEXT("全体の列が一致する"), Back.TotalSeries == Record.TotalSeries);
	bool bChannelsMatch = Back.Channels.Num() == Record.Channels.Num();
	for (int32 Index = 0; bChannelsMatch && Index < Record.Channels.Num(); ++Index)
	{
		bChannelsMatch &= Back.Channels[Index].Name == Record.Channels[Index].Name && Back.Channels[Index].bPartOfTotal == Record.Channels[Index].bPartOfTotal && Back.Channels[Index].Series == Record.Channels[Index].Series;
	}
	TestTrue(TEXT("内訳の列・名前・別枠の印が一致する"), bChannelsMatch);
	TestTrue(TEXT("読み戻して集計し直すと、平均・分位・最大・長いコマが一致する"), PftNear(Back.TotalSummary.MeanMs, Record.TotalSummary.MeanMs) && PftNear(Back.TotalSummary.P95Ms, Record.TotalSummary.P95Ms)
		&& PftNear(Back.TotalSummary.MaxMs, Record.TotalSummary.MaxMs) && Back.TotalSummary.MaxFrame == Record.TotalSummary.MaxFrame && Back.TotalSummary.LongFrames == Record.TotalSummary.LongFrames);
	TestTrue(TEXT("遅いコマの内訳も一致する"), Back.Worst.Num() == Record.Worst.Num() && Back.Worst[0].Frame == Record.Worst[0].Frame && PftNear(Back.Worst[0].ChannelMs[0], Record.Worst[0].ChannelMs[0]));
	TestEqual(TEXT("条件の識別が一致する"), EvsPerf::MakeConditionKey(Back.Condition, Back.LongFrameMs), EvsPerf::MakeConditionKey(Record.Condition, Record.LongFrameMs));
	TestEqual(TEXT("もう一度書いても同じ文字列になる"), Back.ToJson(true), WithSeries);

	// 要約だけ：生の列を入れない。読み戻しはできない（再集計の材料が無い）。
	const FString SummaryOnly = Record.ToJson(false);
	TestFalse(TEXT("要約だけの記録に、生の列は入らない"), SummaryOnly.Contains(TEXT("\"series\"")));
	TestTrue(TEXT("要約・割合・除外の理由・条件・遅いコマ・長いコマの連なりが入る"), SummaryOnly.Contains(TEXT("\"p95Ms\"")) && SummaryOnly.Contains(TEXT("\"shareOfTotal\"")) && SummaryOnly.Contains(TEXT("立ち上がり"))
		&& SummaryOnly.Contains(TEXT("\"conditionKey\"")) && SummaryOnly.Contains(TEXT("\"worstFrames\"")) && SummaryOnly.Contains(TEXT("\"longRuns\"")));
	FEvsPerfRecord Unused;
	TestFalse(TEXT("要約だけの記録は再集計できないので読み戻さない"), FEvsPerfRecord::FromJson(SummaryOnly, Unused));
	TestFalse(TEXT("壊れた文字列は読み戻さない"), FEvsPerfRecord::FromJson(TEXT("これは JSON ではない"), Unused));
	return true;
}

// 条件が違う結果を、同じ条件として混ぜない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPerfConditionKeyTest, "Evs.Mass.Perf.ConditionKey", PftFlags)
bool FEvsPerfConditionKeyTest::RunTest(const FString& Parameters)
{
	FEvsPerfCondition Base;
	Base.Scene = TEXT("戦闘");
	Base.Allies = 100;
	Base.Enemies = 200;
	Base.bVisuals = true;
	Base.Build = TEXT("Development");
	Base.Engine = TEXT("5.8.4");
	Base.Cpu = TEXT("X");
	Base.Gpu = TEXT("Y");
	Base.Cores = 8;
	const FString Key = EvsPerf::MakeConditionKey(Base, 4.0);
	TestEqual(TEXT("同じ条件は同じ識別"), EvsPerf::MakeConditionKey(Base, 4.0), Key);

	FEvsPerfCondition Other = Base;
	Other.Note = TEXT("備考だけ違う");
	TestEqual(TEXT("備考（自由な文章）だけの違いは、同じ条件"), EvsPerf::MakeConditionKey(Other, 4.0), Key);

	Other = Base; Other.Allies = 50;
	TestTrue(TEXT("味方の数が違えば別"), EvsPerf::MakeConditionKey(Other, 4.0) != Key);
	Other = Base; Other.Enemies = 100;
	TestTrue(TEXT("敵の数が違えば別"), EvsPerf::MakeConditionKey(Other, 4.0) != Key);
	Other = Base; Other.bVisuals = false;
	TestTrue(TEXT("人物の表示の有無が違えば別"), EvsPerf::MakeConditionKey(Other, 4.0) != Key);
	Other = Base; Other.bRendering = true;
	TestTrue(TEXT("描画の有無が違えば別"), EvsPerf::MakeConditionKey(Other, 4.0) != Key);
	Other = Base; Other.Build = TEXT("Debug");
	TestTrue(TEXT("ビルドの種類が違えば別"), EvsPerf::MakeConditionKey(Other, 4.0) != Key);
	Other = Base; Other.Gpu = TEXT("Z");
	TestTrue(TEXT("機材が違えば別"), EvsPerf::MakeConditionKey(Other, 4.0) != Key);
	Other = Base; Other.Scene = TEXT("静止");
	TestTrue(TEXT("場面が違えば別"), EvsPerf::MakeConditionKey(Other, 4.0) != Key);
	TestTrue(TEXT("長いコマの閾値が違えば別"), EvsPerf::MakeConditionKey(Base, 8.0) != Key);
	return true;
}

// 描画を含むコマの時間の列（DEC-348(8)）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPerfFrameTimeRecorderTest, "Evs.Mass.Perf.FrameTimeRecorder", PftFlags)
bool FEvsPerfFrameTimeRecorderTest::RunTest(const FString& Parameters)
{
	FEvsFrameTimeRecorder Recorder;
	Recorder.OnFrame(1.0);
	TestEqual(TEXT("始める前は記録しない"), Recorder.GetSeries().Num(), 0);
	auto Feed = [&Recorder]() { for (const double Now : { 0.0, 0.016, 0.033, 0.060 }) { Recorder.OnFrame(Now); } };
	Recorder.Start(100);
	Recorder.OnFrame(0.0);
	TestEqual(TEXT("最初の 1 回は基準だけ"), Recorder.GetSeries().Num(), 0);
	Recorder.Start(100);
	Feed();
	if (TestEqual(TEXT("コマは 3 つ"), Recorder.GetSeries().Num(), 3))
	{
		TestTrue(TEXT("16・17・27ms"), PftNear(Recorder.GetSeries()[0], 16.0, 0.001) && PftNear(Recorder.GetSeries()[1], 17.0, 0.001) && PftNear(Recorder.GetSeries()[2], 27.0, 0.001));
	}
	TestFalse(TEXT("上限までは切れない"), Recorder.IsTruncated());
	Recorder.Start(2);
	Feed();
	TestTrue(TEXT("上限を超えた分は足さず、印を残す"), Recorder.GetSeries().Num() == 2 && Recorder.IsTruncated());
	Recorder.Start(2);
	TestTrue(TEXT("始め直すと空になる"), Recorder.GetSeries().Num() == 0 && !Recorder.IsTruncated() && Recorder.IsRecording());
	Recorder.Stop();
	Feed();
	TestTrue(TEXT("止めたら足さない"), Recorder.GetSeries().Num() == 0 && !Recorder.IsRecording());
	return true;
}

// 描画ありの記録だけに合否を付け、2 回とも目標内なら合格にする（DEC-378）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPerfRenderedJudgeTest, "Evs.Mass.Perf.RenderedJudge", PftFlags)
bool FEvsPerfRenderedJudgeTest::RunTest(const FString& Parameters)
{
	FEvsPerfCondition Condition;
	TestFalse(TEXT("描画なしの記録は、合否を付けない"), EvsPerf::IsJudgeable(Condition));
	Condition.bRendering = true;
	TestTrue(TEXT("描画ありなら、合否を付ける"), EvsPerf::IsJudgeable(Condition));
	auto Flat = [&Condition](float Ms)
	{
		TArray<float> Series;
		Series.Init(Ms, 100);
		return FEvsPerfRecord::FromFrameTimes(Series, false, Condition, {}, 33.4);
	};
	const FEvsPerfRecord Fast = Flat(16.f);
	TestTrue(TEXT("列と平均がそのまま入る"), Fast.TotalSeries.Num() == 100 && Fast.TotalSeries[0] == 16.f && PftNear(Fast.TotalSummary.MeanMs, 16.0, 0.0001) && Fast.Channels.Num() == 0);
	TestTrue(TEXT("普通の場面：16ms が 2 回で合格"), EvsPerf::JudgeTwice(Fast.TotalSummary, Fast.TotalSummary, EvsPerf::UserTargetNormal()));
	TestFalse(TEXT("普通の場面：1 回が 18ms なら不合格"), EvsPerf::JudgeTwice(Fast.TotalSummary, Flat(18.f).TotalSummary, EvsPerf::UserTargetNormal()));
	TestFalse(TEXT("順が逆でも不合格"), EvsPerf::JudgeTwice(Flat(18.f).TotalSummary, Fast.TotalSummary, EvsPerf::UserTargetNormal()));
	const FEvsPerfRecord Big = Flat(30.f);
	TestTrue(TEXT("大きな戦闘：30ms が 2 回で合格"), EvsPerf::JudgeTwice(Big.TotalSummary, Big.TotalSummary, EvsPerf::UserTargetBigBattle()));
	return true;
}

// メモリの判定（DEC-348(9)・352(3)・378）：最大・GPU・30 分の増え方。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPerfMemoryJudgeTest, "Evs.Mass.Perf.MemoryJudge", PftFlags)
bool FEvsPerfMemoryJudgeTest::RunTest(const FString& Parameters)
{
	constexpr uint64 MB = 1024ull * 1024;
	constexpr uint64 GB = 1024ull * MB;
	TestTrue(TEXT("ちょうど 8GB は良い"), EvsPerf::JudgeMemory({}, 8 * GB, true).bPeakOk);
	TestFalse(TEXT("8GB を 1 バイトでも超えれば悪い"), EvsPerf::JudgeMemory({}, 8 * GB + 1, true).bPeakOk);

	FEvsMemorySample One;
	One.UsedPhysicalBytes = 9 * GB;
	One.GpuTextureBytes = 12 * GB + 1;
	const FEvsMemoryVerdict Drawn = EvsPerf::JudgeMemory({ One }, GB, true);
	TestTrue(TEXT("標本の最大も見る"), !Drawn.bPeakOk && Drawn.PeakBytes == 9 * GB);
	TestTrue(TEXT("GPU は 12GB を超えれば悪い"), Drawn.bGpuJudged && !Drawn.bGpuOk);
	TestFalse(TEXT("描画なしなら GPU は判定しない"), EvsPerf::JudgeMemory({ One }, GB, false).bGpuJudged);
	TestFalse(TEXT("30 分に足りなければ、増え方は判定しない"), Drawn.bGrowthJudged);

	// 始めの 5 分で 4GB から 5GB へ増え、そのあとは、後半 10 分だけ TailMB 増える。SpikeAt 秒に 1 秒だけ 500MB 跳ねる。
	auto Run = [&](double TailMB, int32 SpikeAt = -1)
	{
		TArray<FEvsMemorySample> Samples;
		for (int32 Second = 0; Second <= 1800; ++Second)
		{
			FEvsMemorySample& Sample = Samples.AddDefaulted_GetRef();
			Sample.Seconds = Second;
			Sample.UsedPhysicalBytes = 4 * GB + static_cast<uint64>(GB * FMath::Min(1.0, Second / 300.0)) + static_cast<uint64>(TailMB * MB * FMath::Max(0.0, (Second - 1200) / 600.0))
				+ (Second == SpikeAt ? 500 * MB : 0);
		}
		return EvsPerf::JudgeMemory(Samples, 0, false);
	};
	const FEvsMemoryVerdict Flat = Run(0.0);
	TestTrue(TEXT("始めの増えは数えない"), Flat.bGrowthJudged && Flat.bGrowthOk && FMath::Abs(Flat.GrowthBytes) < static_cast<int64>(MB));
	TestFalse(TEXT("10 分で 120MB の増えは悪い"), Run(120.0).bGrowthOk);
	TestTrue(TEXT("10 分で 95MB の増えは良い"), Run(95.0).bGrowthOk);
	TestTrue(TEXT("途中の一時の波では変わらない"), Run(0.0, 1500).bGrowthOk && Run(0.0, 1795).bGrowthOk);
	return true;
}

// 待ち時間の判定（仕様書 20.06.02・20.06.03）：3 回の中央値を目標と比べる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPerfWaitJudgeTest, "Evs.Mass.Perf.WaitJudge", PftFlags)
bool FEvsPerfWaitJudgeTest::RunTest(const FString& Parameters)
{
	const FEvsWaitVerdict Three = EvsPerf::JudgeWait({ 40.0, 8.0, 9.0 }, 10.0);
	TestTrue(TEXT("1 回だけ遅くても、中央値 9 秒で合格"), Three.bJudged && Three.bOk && Three.Count == 3 && PftNear(Three.MedianSeconds, 9.0));
	TestFalse(TEXT("2 回遅ければ不合格"), EvsPerf::JudgeWait({ 40.0, 8.0, 11.0 }, 10.0).bOk);
	TestTrue(TEXT("目標ちょうどは合格"), EvsPerf::JudgeWait({ 10.0, 10.0, 10.0 }, 10.0).bOk);
	const FEvsWaitVerdict Missing = EvsPerf::JudgeWait({ 5.0, -1.0, 7.0 }, 10.0);
	TestTrue(TEXT("測れなかった回があれば判定しない（合格にもしない）"), !Missing.bJudged && !Missing.bOk && Missing.Count == 2 && PftNear(Missing.MedianSeconds, 6.0));
	const FEvsWaitVerdict None = EvsPerf::JudgeWait({}, 10.0);
	TestTrue(TEXT("値が無ければ判定しない"), !None.bJudged && !None.bOk && None.Count == 0 && None.MedianSeconds == 0.0);
	return true;
}

// 動いている環境の記録と、計測の道具の負荷。値の大小で合否を決めない（機械で変わる）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPerfEnvironmentTest, "Evs.Mass.Perf.Environment", PftFlags)
bool FEvsPerfEnvironmentTest::RunTest(const FString& Parameters)
{
	FEvsPerfCondition Condition;
	EvsPerf::FillEnvironment(Condition);
	TestFalse(TEXT("ビルドの種類が入る"), Condition.Build.IsEmpty());
	TestFalse(TEXT("エンジンの版が入る"), Condition.Engine.IsEmpty());
	TestFalse(TEXT("動いている機械の種類が入る"), Condition.Platform.IsEmpty());
	TestTrue(TEXT("コア数が入る"), Condition.Cores > 0);
	const double Overhead = EvsPerf::MeasureTimerOverheadMs();
	TestTrue(TEXT("計測の道具の負荷は 0 以上の数"), Overhead >= 0.0 && FMath::IsFinite(Overhead));
	return true;
}

#endif
