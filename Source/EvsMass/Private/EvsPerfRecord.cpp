#include "EvsPerfRecord.h"
#include "EvsUnitSubsystem.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformProperties.h"
#include "HAL/PlatformTime.h"
#include "Misc/App.h"
#include "Misc/EngineVersion.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

// ---------------- 集計 ----------------

double EvsPerf::Percentile(const TArray<double>& SortedAscending, double Percent)
{
	if (SortedAscending.Num() == 0)
	{
		return 0.0;
	}
	const double Clamped = FMath::Clamp(Percent, 0.0, 100.0);
	// 先に個数を掛けてから 100 で割る（95 × 20 ÷ 100 を ちょうど 19 にするため）。
	const int32 Rank = FMath::Clamp(FMath::CeilToInt(Clamped * SortedAscending.Num() / 100.0), 1, SortedAscending.Num());
	return SortedAscending[Rank - 1];
}

bool EvsPerf::IsExcluded(const TArray<FEvsPerfExclusion>& Exclusions, int32 Frame)
{
	for (const FEvsPerfExclusion& Exclusion : Exclusions)
	{
		if (Frame >= Exclusion.StartFrame && Frame < Exclusion.StartFrame + Exclusion.Length)
		{
			return true;
		}
	}
	return false;
}

FEvsPerfSummary EvsPerf::Summarize(TConstArrayView<float> Series, const TArray<FEvsPerfExclusion>& Exclusions, double LongFrameMs, TArray<FEvsPerfRun>* OutRuns)
{
	FEvsPerfSummary Summary;
	Summary.TotalFrames = Series.Num();
	Summary.LongFrameMs = LongFrameMs;
	if (OutRuns)
	{
		OutRuns->Reset();
	}

	TArray<double> Values;
	Values.Reserve(Series.Num());
	FEvsPerfRun Current;
	bool bInRun = false;
	const auto CloseRun = [&]()
	{
		if (!bInRun)
		{
			return;
		}
		bInRun = false;
		if (OutRuns)
		{
			OutRuns->Add(Current);
		}
		if (Current.Length > Summary.LongestRunFrames)
		{
			Summary.LongestRunFrames = Current.Length;
			Summary.LongestRunStart = Current.StartFrame;
			Summary.LongestRunMs = Current.SumMs;
		}
	};

	for (int32 Frame = 0; Frame < Series.Num(); ++Frame)
	{
		if (IsExcluded(Exclusions, Frame))
		{
			CloseRun();	// 除外したコマをまたいで「続いた」とは数えない
			continue;
		}
		const double Ms = Series[Frame];
		Values.Add(Ms);
		Summary.SumMs += Ms;
		if (Summary.MaxFrame < 0 || Ms > Summary.MaxMs)
		{
			Summary.MaxMs = Ms;
			Summary.MaxFrame = Frame;
		}
		if (Values.Num() == 1 || Ms < Summary.MinMs)
		{
			Summary.MinMs = Ms;
		}
		if (Ms > LongFrameMs)
		{
			++Summary.LongFrames;
			if (!bInRun)
			{
				Current = FEvsPerfRun();
				Current.StartFrame = Frame;
				bInRun = true;
			}
			++Current.Length;
			Current.SumMs += Ms;
			Current.MaxMs = FMath::Max(Current.MaxMs, Ms);
		}
		else
		{
			CloseRun();
		}
	}
	CloseRun();

	Summary.IncludedFrames = Values.Num();
	Summary.ExcludedFrames = Summary.TotalFrames - Summary.IncludedFrames;
	if (Values.Num() > 0)
	{
		Summary.MeanMs = Summary.SumMs / Values.Num();
		Summary.LongRatio = static_cast<double>(Summary.LongFrames) / Values.Num();
		Values.Sort();
		const int32 Count = Values.Num();
		Summary.MedianMs = (Count % 2 == 1) ? Values[Count / 2] : (Values[Count / 2 - 1] + Values[Count / 2]) * 0.5;
		Summary.P95Ms = Percentile(Values, 95.0);
		Summary.P99Ms = Percentile(Values, 99.0);
	}
	return Summary;
}

TArray<FEvsPerfWorstFrame> EvsPerf::FindWorstFrames(const TArray<float>& Total, const TArray<FEvsPerfChannel>& Channels, const TArray<FEvsPerfExclusion>& Exclusions, int32 Count)
{
	TArray<int32> Indices;
	for (int32 Frame = 0; Frame < Total.Num(); ++Frame)
	{
		if (!IsExcluded(Exclusions, Frame))
		{
			Indices.Add(Frame);
		}
	}
	Indices.Sort([&Total](int32 A, int32 B)
	{
		return Total[A] != Total[B] ? Total[A] > Total[B] : A < B;
	});

	TArray<FEvsPerfWorstFrame> Worst;
	for (int32 Rank = 0; Rank < FMath::Min(Count, Indices.Num()); ++Rank)
	{
		FEvsPerfWorstFrame Entry;
		Entry.Frame = Indices[Rank];
		Entry.TotalMs = Total[Entry.Frame];
		for (const FEvsPerfChannel& Channel : Channels)
		{
			Entry.ChannelMs.Add(Channel.Series.IsValidIndex(Entry.Frame) ? Channel.Series[Entry.Frame] : 0.0);
		}
		Worst.Add(MoveTemp(Entry));
	}
	return Worst;
}

FEvsPerfCriteria EvsPerf::UserTargetNormal()
{
	FEvsPerfCriteria Criteria;
	Criteria.TargetMeanMs = 1000.0 / 60.0;
	Criteria.ToleranceMeanMs = Criteria.TargetMeanMs;
	Criteria.MaxLongRatio = 1.0;	// 長いコマの割合ではなく、95 分位で見る
	Criteria.MaxP95Ms = 1000.0 / 45.0;
	return Criteria;
}

FEvsPerfCriteria EvsPerf::UserTargetBigBattle()
{
	FEvsPerfCriteria Criteria;
	Criteria.TargetMeanMs = 1000.0 / 30.0;
	Criteria.ToleranceMeanMs = Criteria.TargetMeanMs;
	Criteria.MaxLongRatio = 1.0;
	return Criteria;
}

EEvsPerfVerdict EvsPerf::Judge(const FEvsPerfSummary& Summary, const FEvsPerfCriteria& Criteria)
{
	// 平均がどれだけ良くても、長いコマの割合が上限を超えたら不合格（平均では隠れる停止を拾うため）。
	if (Summary.LongRatio > Criteria.MaxLongRatio)
	{
		return EEvsPerfVerdict::Fail;
	}
	if (Criteria.MaxP95Ms > 0.0 && Summary.P95Ms > Criteria.MaxP95Ms)
	{
		return EEvsPerfVerdict::Fail;
	}
	if (Summary.MeanMs <= Criteria.TargetMeanMs)
	{
		return EEvsPerfVerdict::Pass;
	}
	return Summary.MeanMs <= Criteria.ToleranceMeanMs ? EEvsPerfVerdict::Tolerable : EEvsPerfVerdict::Fail;
}

void FEvsFrameTimeRecorder::Start(int32 InMaxFrames)
{
	Series.Reset();
	LastSeconds = -1.0;
	MaxFrames = InMaxFrames;
	bRecording = true;
	bTruncated = false;
}

void FEvsFrameTimeRecorder::OnFrame(double NowSeconds)
{
	if (!bRecording)
	{
		return;
	}
	if (LastSeconds >= 0.0)
	{
		if (Series.Num() >= MaxFrames)
		{
			bTruncated = true;
			return;
		}
		Series.Add(static_cast<float>((NowSeconds - LastSeconds) * 1000.0));
	}
	LastSeconds = NowSeconds;
}

bool EvsPerf::IsJudgeable(const FEvsPerfCondition& Condition)
{
	return Condition.bRendering;
}

bool EvsPerf::JudgeTwice(const FEvsPerfSummary& First, const FEvsPerfSummary& Second, const FEvsPerfCriteria& Criteria)
{
	return Judge(First, Criteria) == EEvsPerfVerdict::Pass && Judge(Second, Criteria) == EEvsPerfVerdict::Pass;
}

FEvsMemoryVerdict EvsPerf::JudgeMemory(const TArray<FEvsMemorySample>& Samples, uint64 PeakUsedPhysicalBytes, bool bRendering)
{
	FEvsMemoryVerdict Out;
	Out.PeakBytes = PeakUsedPhysicalBytes;
	for (const FEvsMemorySample& Sample : Samples)
	{
		Out.PeakBytes = FMath::Max(Out.PeakBytes, Sample.UsedPhysicalBytes);
		Out.GpuPeakBytes = FMath::Max(Out.GpuPeakBytes, Sample.GpuTextureBytes);
	}
	Out.bPeakOk = Out.PeakBytes <= MemoryMaxBytes;
	Out.bGpuJudged = bRendering && Samples.Num() > 0;
	Out.bGpuOk = Out.bGpuJudged && Out.GpuPeakBytes <= GpuMemoryMaxBytes;
	const double End = Samples.Num() > 0 ? Samples.Last().Seconds : 0.0;
	if (End >= MemoryRunSeconds)
	{
		const double Begin = FMath::Max(MemoryWarmupSeconds, End - MemoryGrowthWindowSeconds);
		auto Average = [&Samples](double From, double To)
		{
			double Sum = 0.0;
			int32 Count = 0;
			for (const FEvsMemorySample& Sample : Samples)
			{
				if (Sample.Seconds >= From && Sample.Seconds <= To)
				{
					Sum += static_cast<double>(Sample.UsedPhysicalBytes);
					++Count;
				}
			}
			return Count > 0 ? Sum / Count : -1.0;
		};
		const double Before = Average(Begin, Begin + MemoryAverageSeconds);
		const double After = Average(End - MemoryAverageSeconds, End);
		Out.bGrowthJudged = Before >= 0.0 && After >= 0.0;
		Out.GrowthBytes = Out.bGrowthJudged ? static_cast<int64>(After - Before) : 0;
		Out.bGrowthOk = Out.bGrowthJudged && Out.GrowthBytes <= MemoryGrowthMaxBytes;
	}
	return Out;
}

FEvsWaitVerdict EvsPerf::JudgeWait(const TArray<double>& Seconds, double MaxSeconds)
{
	TArray<double> Valid;
	for (const double Value : Seconds)
	{
		if (FMath::IsFinite(Value) && Value >= 0.0)
		{
			Valid.Add(Value);
		}
	}
	Valid.Sort();
	FEvsWaitVerdict Out;
	Out.Count = Valid.Num();
	if (Valid.Num() > 0)
	{
		const int32 Middle = Valid.Num() / 2;
		Out.MedianSeconds = Valid.Num() % 2 == 1 ? Valid[Middle] : (Valid[Middle - 1] + Valid[Middle]) * 0.5;
	}
	Out.bJudged = Valid.Num() >= WaitRuns;
	Out.bOk = Out.bJudged && Out.MedianSeconds <= MaxSeconds;
	return Out;
}

const TCHAR* EvsPerf::VerdictName(EEvsPerfVerdict Verdict)
{
	switch (Verdict)
	{
	case EEvsPerfVerdict::Pass: return TEXT("pass");
	case EEvsPerfVerdict::Tolerable: return TEXT("tolerable");
	default: return TEXT("fail");
	}
}

FString EvsPerf::MakeConditionKey(const FEvsPerfCondition& Condition, double LongFrameMs)
{
	return FString::Printf(TEXT("scene=%s|allies=%d|enemies=%d|visuals=%d|build=%s|engine=%s|platform=%s|cpu=%s|cores=%d|gpu=%s|rendering=%d|longMs=%.4f"),
		*Condition.Scene, Condition.Allies, Condition.Enemies, Condition.bVisuals ? 1 : 0, *Condition.Build, *Condition.Engine, *Condition.Platform,
		*Condition.Cpu, Condition.Cores, *Condition.Gpu, Condition.bRendering ? 1 : 0, LongFrameMs);
}

void EvsPerf::FillEnvironment(FEvsPerfCondition& Condition)
{
	Condition.Build = LexToString(FApp::GetBuildConfiguration());
	Condition.Engine = FEngineVersion::Current().ToString();
	Condition.Platform = FPlatformProperties::PlatformName();
	Condition.Cpu = FPlatformMisc::GetCPUBrand();
	Condition.Gpu = FPlatformMisc::GetPrimaryGPUBrand();
	Condition.Cores = FPlatformMisc::NumberOfCores();
	Condition.bRendering = FApp::CanEverRender();
}

double EvsPerf::MeasureTimerOverheadMs()
{
	constexpr int32 Iterations = 10000;
	uint64 Sink = 0;
	const uint64 Begin = FPlatformTime::Cycles64();
	for (int32 Index = 0; Index < Iterations; ++Index)
	{
		const uint64 Start = FPlatformTime::Cycles64();
		Sink += FPlatformTime::Cycles64() - Start;
	}
	const uint64 End = FPlatformTime::Cycles64();
	(void)Sink;
	return FPlatformTime::ToMilliseconds64(End - Begin) / Iterations;
}

// ---------------- 記録 ----------------

void FEvsPerfRecord::Recompute()
{
	TotalSummary = EvsPerf::Summarize(TotalSeries, Exclusions, LongFrameMs, &LongRuns);
	ChannelSummaries.Reset();
	ChannelShare.Reset();
	for (const FEvsPerfChannel& Channel : Channels)
	{
		const FEvsPerfSummary Summary = EvsPerf::Summarize(Channel.Series, Exclusions, LongFrameMs);
		ChannelSummaries.Add(Summary);
		ChannelShare.Add((Channel.bPartOfTotal && TotalSummary.SumMs > 0.0) ? Summary.SumMs / TotalSummary.SumMs : 0.0);
	}
	Worst = EvsPerf::FindWorstFrames(TotalSeries, Channels, Exclusions, WorstCount);
}

namespace
{
	// 時間の列の数字は、float を取り戻せる桁（9 桁）で書く。
	TSharedPtr<FJsonValue> PrfNumberText(double Value)
	{
		return MakeShared<FJsonValueNumberString>(FString::Printf(TEXT("%.9g"), Value));
	}

	TArray<TSharedPtr<FJsonValue>> PrfSeriesToJson(const TArray<float>& Series)
	{
		TArray<TSharedPtr<FJsonValue>> Values;
		Values.Reserve(Series.Num());
		for (const float Ms : Series)
		{
			Values.Add(PrfNumberText(Ms));
		}
		return Values;
	}

	TSharedRef<FJsonObject> PrfSummaryToJson(const FEvsPerfSummary& Summary)
	{
		TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
		Object->SetNumberField(TEXT("totalFrames"), Summary.TotalFrames);
		Object->SetNumberField(TEXT("includedFrames"), Summary.IncludedFrames);
		Object->SetNumberField(TEXT("excludedFrames"), Summary.ExcludedFrames);
		Object->SetNumberField(TEXT("sumMs"), Summary.SumMs);
		Object->SetNumberField(TEXT("meanMs"), Summary.MeanMs);
		Object->SetNumberField(TEXT("medianMs"), Summary.MedianMs);
		Object->SetNumberField(TEXT("p95Ms"), Summary.P95Ms);
		Object->SetNumberField(TEXT("p99Ms"), Summary.P99Ms);
		Object->SetNumberField(TEXT("minMs"), Summary.MinMs);
		Object->SetNumberField(TEXT("maxMs"), Summary.MaxMs);
		Object->SetNumberField(TEXT("maxFrame"), Summary.MaxFrame);
		Object->SetNumberField(TEXT("longFrameMs"), Summary.LongFrameMs);
		Object->SetNumberField(TEXT("longFrames"), Summary.LongFrames);
		Object->SetNumberField(TEXT("longRatio"), Summary.LongRatio);
		Object->SetNumberField(TEXT("longestRunFrames"), Summary.LongestRunFrames);
		Object->SetNumberField(TEXT("longestRunStart"), Summary.LongestRunStart);
		Object->SetNumberField(TEXT("longestRunMs"), Summary.LongestRunMs);
		return Object;
	}

	bool PrfReadSeries(const TSharedPtr<FJsonObject>& Object, TArray<float>& OutSeries)
	{
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!Object.IsValid() || !Object->TryGetArrayField(TEXT("series"), Values))
		{
			return false;
		}
		OutSeries.Reset();
		for (const TSharedPtr<FJsonValue>& Value : *Values)
		{
			double Number = 0.0;
			if (!Value.IsValid() || !Value->TryGetNumber(Number))
			{
				return false;
			}
			OutSeries.Add(static_cast<float>(Number));
		}
		return true;
	}
}

FString FEvsPerfRecord::ToJson(bool bIncludeSeries) const
{
	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetNumberField(TEXT("schema"), 1);
	Root->SetStringField(TEXT("conditionKey"), EvsPerf::MakeConditionKey(Condition, LongFrameMs));

	TSharedRef<FJsonObject> ConditionObject = MakeShared<FJsonObject>();
	ConditionObject->SetStringField(TEXT("scene"), Condition.Scene);
	ConditionObject->SetNumberField(TEXT("allies"), Condition.Allies);
	ConditionObject->SetNumberField(TEXT("enemies"), Condition.Enemies);
	ConditionObject->SetBoolField(TEXT("visuals"), Condition.bVisuals);
	ConditionObject->SetStringField(TEXT("build"), Condition.Build);
	ConditionObject->SetStringField(TEXT("engine"), Condition.Engine);
	ConditionObject->SetStringField(TEXT("platform"), Condition.Platform);
	ConditionObject->SetStringField(TEXT("cpu"), Condition.Cpu);
	ConditionObject->SetStringField(TEXT("gpu"), Condition.Gpu);
	ConditionObject->SetNumberField(TEXT("cores"), Condition.Cores);
	ConditionObject->SetBoolField(TEXT("rendering"), Condition.bRendering);
	ConditionObject->SetStringField(TEXT("note"), Condition.Note);
	Root->SetObjectField(TEXT("condition"), ConditionObject);

	Root->SetNumberField(TEXT("longFrameMs"), LongFrameMs);
	Root->SetNumberField(TEXT("worstCount"), WorstCount);
	Root->SetBoolField(TEXT("seriesTruncated"), bSeriesTruncated);

	TArray<TSharedPtr<FJsonValue>> ExclusionValues;
	for (const FEvsPerfExclusion& Exclusion : Exclusions)
	{
		TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
		Object->SetNumberField(TEXT("startFrame"), Exclusion.StartFrame);
		Object->SetNumberField(TEXT("length"), Exclusion.Length);
		Object->SetStringField(TEXT("reason"), Exclusion.Reason);
		ExclusionValues.Add(MakeShared<FJsonValueObject>(Object));
	}
	Root->SetArrayField(TEXT("exclusions"), ExclusionValues);

	TSharedRef<FJsonObject> TotalObject = MakeShared<FJsonObject>();
	TotalObject->SetObjectField(TEXT("summary"), PrfSummaryToJson(TotalSummary));
	if (bIncludeSeries)
	{
		TotalObject->SetArrayField(TEXT("series"), PrfSeriesToJson(TotalSeries));
	}
	Root->SetObjectField(TEXT("total"), TotalObject);

	TArray<TSharedPtr<FJsonValue>> ChannelValues;
	for (int32 Index = 0; Index < Channels.Num(); ++Index)
	{
		TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
		Object->SetStringField(TEXT("name"), Channels[Index].Name);
		Object->SetBoolField(TEXT("partOfTotal"), Channels[Index].bPartOfTotal);
		Object->SetNumberField(TEXT("shareOfTotal"), ChannelShare.IsValidIndex(Index) ? ChannelShare[Index] : 0.0);
		if (ChannelSummaries.IsValidIndex(Index))
		{
			Object->SetObjectField(TEXT("summary"), PrfSummaryToJson(ChannelSummaries[Index]));
		}
		if (bIncludeSeries)
		{
			Object->SetArrayField(TEXT("series"), PrfSeriesToJson(Channels[Index].Series));
		}
		ChannelValues.Add(MakeShared<FJsonValueObject>(Object));
	}
	Root->SetArrayField(TEXT("channels"), ChannelValues);

	TArray<TSharedPtr<FJsonValue>> RunValues;
	for (const FEvsPerfRun& Run : LongRuns)
	{
		TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
		Object->SetNumberField(TEXT("startFrame"), Run.StartFrame);
		Object->SetNumberField(TEXT("length"), Run.Length);
		Object->SetNumberField(TEXT("sumMs"), Run.SumMs);
		Object->SetNumberField(TEXT("maxMs"), Run.MaxMs);
		RunValues.Add(MakeShared<FJsonValueObject>(Object));
	}
	Root->SetArrayField(TEXT("longRuns"), RunValues);

	TArray<TSharedPtr<FJsonValue>> WorstValues;
	for (const FEvsPerfWorstFrame& Entry : Worst)
	{
		TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
		Object->SetNumberField(TEXT("frame"), Entry.Frame);
		Object->SetNumberField(TEXT("totalMs"), Entry.TotalMs);
		TSharedRef<FJsonObject> ByChannel = MakeShared<FJsonObject>();
		for (int32 Index = 0; Index < Channels.Num() && Index < Entry.ChannelMs.Num(); ++Index)
		{
			ByChannel->SetNumberField(Channels[Index].Name, Entry.ChannelMs[Index]);
		}
		Object->SetObjectField(TEXT("channelMs"), ByChannel);
		WorstValues.Add(MakeShared<FJsonValueObject>(Object));
	}
	Root->SetArrayField(TEXT("worstFrames"), WorstValues);

	FString Out;
	if (bIncludeSeries)
	{
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out);
		FJsonSerializer::Serialize(Root, Writer);
	}
	else
	{
		const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Out);
		FJsonSerializer::Serialize(Root, Writer);
	}
	return Out;
}

bool FEvsPerfRecord::FromJson(const FString& Json, FEvsPerfRecord& OutRecord)
{
	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		return false;
	}

	FEvsPerfRecord Record;
	const TSharedPtr<FJsonObject>* ConditionObject = nullptr;
	if (!Root->TryGetObjectField(TEXT("condition"), ConditionObject))
	{
		return false;
	}
	const TSharedPtr<FJsonObject>& C = *ConditionObject;
	double Number = 0.0;
	C->TryGetStringField(TEXT("scene"), Record.Condition.Scene);
	if (C->TryGetNumberField(TEXT("allies"), Number)) { Record.Condition.Allies = static_cast<int32>(Number); }
	if (C->TryGetNumberField(TEXT("enemies"), Number)) { Record.Condition.Enemies = static_cast<int32>(Number); }
	C->TryGetBoolField(TEXT("visuals"), Record.Condition.bVisuals);
	C->TryGetStringField(TEXT("build"), Record.Condition.Build);
	C->TryGetStringField(TEXT("engine"), Record.Condition.Engine);
	C->TryGetStringField(TEXT("platform"), Record.Condition.Platform);
	C->TryGetStringField(TEXT("cpu"), Record.Condition.Cpu);
	C->TryGetStringField(TEXT("gpu"), Record.Condition.Gpu);
	if (C->TryGetNumberField(TEXT("cores"), Number)) { Record.Condition.Cores = static_cast<int32>(Number); }
	C->TryGetBoolField(TEXT("rendering"), Record.Condition.bRendering);
	C->TryGetStringField(TEXT("note"), Record.Condition.Note);

	Root->TryGetNumberField(TEXT("longFrameMs"), Record.LongFrameMs);
	if (Root->TryGetNumberField(TEXT("worstCount"), Number)) { Record.WorstCount = static_cast<int32>(Number); }
	Root->TryGetBoolField(TEXT("seriesTruncated"), Record.bSeriesTruncated);

	const TArray<TSharedPtr<FJsonValue>>* ExclusionValues = nullptr;
	if (Root->TryGetArrayField(TEXT("exclusions"), ExclusionValues))
	{
		for (const TSharedPtr<FJsonValue>& Value : *ExclusionValues)
		{
			const TSharedPtr<FJsonObject>* Object = nullptr;
			if (!Value.IsValid() || !Value->TryGetObject(Object))
			{
				return false;
			}
			FEvsPerfExclusion Exclusion;
			if ((*Object)->TryGetNumberField(TEXT("startFrame"), Number)) { Exclusion.StartFrame = static_cast<int32>(Number); }
			if ((*Object)->TryGetNumberField(TEXT("length"), Number)) { Exclusion.Length = static_cast<int32>(Number); }
			(*Object)->TryGetStringField(TEXT("reason"), Exclusion.Reason);
			Record.Exclusions.Add(Exclusion);
		}
	}

	// 生の列が入っていない記録（要約だけ）は、再集計できないので読み戻さない。
	const TSharedPtr<FJsonObject>* TotalObject = nullptr;
	if (!Root->TryGetObjectField(TEXT("total"), TotalObject) || !PrfReadSeries(*TotalObject, Record.TotalSeries))
	{
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* ChannelValues = nullptr;
	if (Root->TryGetArrayField(TEXT("channels"), ChannelValues))
	{
		for (const TSharedPtr<FJsonValue>& Value : *ChannelValues)
		{
			const TSharedPtr<FJsonObject>* Object = nullptr;
			if (!Value.IsValid() || !Value->TryGetObject(Object))
			{
				return false;
			}
			FEvsPerfChannel Channel;
			(*Object)->TryGetStringField(TEXT("name"), Channel.Name);
			(*Object)->TryGetBoolField(TEXT("partOfTotal"), Channel.bPartOfTotal);
			if (!PrfReadSeries(*Object, Channel.Series))
			{
				return false;
			}
			Record.Channels.Add(MoveTemp(Channel));
		}
	}
	Record.Recompute();
	OutRecord = MoveTemp(Record);
	return true;
}

FEvsPerfRecord FEvsPerfRecord::FromFrameTimes(const TArray<float>& FrameMs, bool bTruncated, const FEvsPerfCondition& Condition, const TArray<FEvsPerfExclusion>& Exclusions, double LongFrameMs)
{
	FEvsPerfRecord Record;
	Record.Condition = Condition;
	Record.Exclusions = Exclusions;
	Record.LongFrameMs = LongFrameMs;
	Record.TotalSeries = FrameMs;
	Record.bSeriesTruncated = bTruncated;
	Record.Recompute();
	return Record;
}

FEvsPerfRecord FEvsPerfRecord::FromFrameStats(const FEvsFrameStats& Stats, const FEvsPerfCondition& Condition, const TArray<FEvsPerfExclusion>& Exclusions, double LongFrameMs)
{
	FEvsPerfRecord Record;
	Record.Condition = Condition;
	Record.Exclusions = Exclusions;
	Record.LongFrameMs = LongFrameMs;
	Record.TotalSeries = Stats.TotalSeries;
	Record.bSeriesTruncated = Stats.bSeriesTruncated;
	for (int32 Index = 0; Index < FEvsFrameStats::NumProcessors; ++Index)
	{
		FEvsPerfChannel Channel;
		Channel.Name = FEvsFrameStats::GetProcessorName(static_cast<EEvsProcessorId>(Index));
		Channel.bPartOfTotal = true;
		Channel.Series = Stats.ProcessorSeries[Index];
		Record.Channels.Add(MoveTemp(Channel));
	}
	Record.Recompute();
	return Record;
}
