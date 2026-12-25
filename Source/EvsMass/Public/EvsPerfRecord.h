#pragma once

#include "CoreMinimal.h"

struct FEvsFrameStats;

// 性能の計測の記録（仕様書 20.01 フレームレート・19.12 プロファイリング）。
// 時間の列（1 コマずつの ms）から、平均・中央値・上位の分位・最大・長いコマの数と連なりを集計し、
// 条件（場面・人数・機材・版）と除外した区間（理由つき）といっしょに JSON へ残す。
// 目標の数値（何 ms・何割まで）は決まっていないので、ここでは持たない。判定する側が渡す（EvsPerf::Judge）。

// 集計から外すコマ（立ち上がり・読み込み待ちなど）。理由を必ず付ける。
struct EVSMASS_API FEvsPerfExclusion
{
	int32 StartFrame = 0;
	int32 Length = 0;
	FString Reason;
};

// 一回の計測の条件。条件が違う結果は同じものとして混ぜない（MakeConditionKey で見分ける）。
struct EVSMASS_API FEvsPerfCondition
{
	FString Scene;		// 場面の名前
	int32 Allies = 0;
	int32 Enemies = 0;
	bool bVisuals = false;	// 人物の表示を動かしたか
	FString Build;		// Debug・Development など
	FString Engine;
	FString Platform;
	FString Cpu;
	FString Gpu;
	int32 Cores = 0;
	bool bRendering = false;	// 描画ありか（-nullrhi なら false）
	FString Note;		// 計測の手順・計測自体の負荷など
};

// 1 つの時間の列の集計。数えるのは除外されなかったコマだけ。長いコマ＝閾値より「大きい」コマ。
struct EVSMASS_API FEvsPerfSummary
{
	int32 TotalFrames = 0;		// 列の長さ（除外を含む）
	int32 IncludedFrames = 0;
	int32 ExcludedFrames = 0;
	double SumMs = 0.0;
	double MeanMs = 0.0;
	double MedianMs = 0.0;		// 偶数個なら真ん中 2 つの平均
	double P95Ms = 0.0;			// 順位法（小さい順に並べ、ceil(95% × 個数) 番目）
	double P99Ms = 0.0;
	double MinMs = 0.0;
	double MaxMs = 0.0;
	int32 MaxFrame = -1;		// 最大だったコマ（列の元の番号。同じ値なら先のコマ）
	double LongFrameMs = 0.0;	// 長いコマの閾値
	int32 LongFrames = 0;
	double LongRatio = 0.0;		// 長いコマ ÷ 数えたコマ
	int32 LongestRunFrames = 0;	// 長いコマが途切れず続いた最長（除外されたコマで途切れる）
	int32 LongestRunStart = -1;
	double LongestRunMs = 0.0;	// その区間の時間の合計
};

// 長いコマが続いた区間。
struct EVSMASS_API FEvsPerfRun
{
	int32 StartFrame = 0;
	int32 Length = 0;
	double SumMs = 0.0;
	double MaxMs = 0.0;
};

// 時間の列 1 本。bPartOfTotal が true のものは、足し合わせると全体になる内訳（処理ごと）。false は別枠の参考値（ワールド全体の実時間など）。
struct EVSMASS_API FEvsPerfChannel
{
	FString Name;
	bool bPartOfTotal = true;
	TArray<float> Series;
};

// いちばん遅かったコマと、その内訳。
struct EVSMASS_API FEvsPerfWorstFrame
{
	int32 Frame = 0;
	double TotalMs = 0.0;
	TArray<double> ChannelMs;	// Channels と同じ並び
};

enum class EEvsPerfVerdict : uint8
{
	Pass,		// 目標内
	Tolerable,	// 目標は超えたが許容の範囲内
	Fail,		// 許容の外、または長いコマが多すぎる（平均が良くても不合格になる）
};

// 判定の基準。呼ぶ側が渡す。利用者の決めた目標は EvsPerf::UserTargetNormal・UserTargetBigBattle（2026-12-06）。
struct EVSMASS_API FEvsPerfCriteria
{
	double TargetMeanMs = 0.0;
	double ToleranceMeanMs = 0.0;
	double MaxLongRatio = 0.0;
	double MaxP95Ms = 0.0;		// 95 分位のコマの上限（遅い方から 5% のコマでもこの時間以内）。0 なら見ない
};

// 描画を含む 1 コマの時間の列を作る（時刻の差。DEC-348(8)）。時刻は呼ぶ側が渡す。
class EVSMASS_API FEvsFrameTimeRecorder
{
public:
	void Start(int32 InMaxFrames);
	void OnFrame(double NowSeconds);	// 始めの 1 回は基準の時刻を覚えるだけ
	void Stop() { bRecording = false; }
	bool IsRecording() const { return bRecording; }
	bool IsTruncated() const { return bTruncated; }
	const TArray<float>& GetSeries() const { return Series; }

private:
	TArray<float> Series;
	double LastSeconds = -1.0;
	int32 MaxFrames = 0;
	bool bRecording = false;
	bool bTruncated = false;
};

// メモリの標本 1 点（DEC-348(9)）。
struct EVSMASS_API FEvsMemorySample
{
	double Seconds = 0.0;			// 計測を始めてからの秒
	uint64 UsedPhysicalBytes = 0;
	uint64 GpuTextureBytes = 0;		// テクスチャの分だけ（バッファと描画先は入らない）
};

struct EVSMASS_API FEvsMemoryVerdict
{
	bool bPeakOk = false;
	bool bGpuJudged = false;	// 描画ありのときだけ判定する
	bool bGpuOk = false;
	bool bGrowthJudged = false;	// 30 分以上走ったときだけ判定する
	bool bGrowthOk = false;
	uint64 PeakBytes = 0;
	uint64 GpuPeakBytes = 0;
	int64 GrowthBytes = 0;
};

// 待ち時間（起動・はじめから・記録の読み込み）の判定（仕様書 20.06）。
struct EVSMASS_API FEvsWaitVerdict
{
	int32 Count = 0;			// 使えた値の数（負の値と数でない値は、測れなかった回として除く）
	double MedianSeconds = 0.0;	// 使えた値の中央値。無ければ 0
	bool bJudged = false;		// 値が WaitRuns 個そろったときだけ判定する
	bool bOk = false;
};

namespace EvsPerf
{
	// 待ち時間の目標（20.06.02。起動は【仮】）と、測る回数（20.06.03【仮】）。
	inline constexpr double WaitBootMaxSeconds = 30.0;
	inline constexpr double WaitNewGameMaxSeconds = 20.0;
	inline constexpr double WaitLoadMaxSeconds = 10.0;
	inline constexpr int32 WaitRuns = 3;
	// 待ち時間の中央値を目標と比べる。目標ちょうどは合格。
	EVSMASS_API FEvsWaitVerdict JudgeWait(const TArray<double>& Seconds, double MaxSeconds);

	// メモリの上限と測り方（DEC-352(3)・378）。
	inline constexpr uint64 MemoryMaxBytes = 8ull * 1024 * 1024 * 1024;
	inline constexpr uint64 GpuMemoryMaxBytes = 12ull * 1024 * 1024 * 1024;
	inline constexpr int64 MemoryGrowthMaxBytes = 100ll * 1024 * 1024;
	inline constexpr double MemoryRunSeconds = 1800.0;
	inline constexpr double MemoryWarmupSeconds = 300.0;
	inline constexpr double MemoryGrowthWindowSeconds = 600.0;
	inline constexpr double MemorySampleIntervalSec = 1.0;
	inline constexpr double MemoryAverageSeconds = 30.0;	// 増え方は、この長さの平均どうしで比べる（一時の波を拾わない）

	// 合否を付けてよい記録か（描画ありのときだけ）。
	EVSMASS_API bool IsJudgeable(const FEvsPerfCondition& Condition);
	// 同じ条件で 2 回測り、2 回とも目標内なら合格（DEC-378）。
	EVSMASS_API bool JudgeTwice(const FEvsPerfSummary& First, const FEvsPerfSummary& Second, const FEvsPerfCriteria& Criteria);
	EVSMASS_API FEvsMemoryVerdict JudgeMemory(const TArray<FEvsMemorySample>& Samples, uint64 PeakUsedPhysicalBytes, bool bRendering);
	// 小さい順に並んだ列から順位法で分位を返す。空なら 0。
	EVSMASS_API double Percentile(const TArray<double>& SortedAscending, double Percent);
	EVSMASS_API bool IsExcluded(const TArray<FEvsPerfExclusion>& Exclusions, int32 Frame);
	EVSMASS_API FEvsPerfSummary Summarize(TConstArrayView<float> Series, const TArray<FEvsPerfExclusion>& Exclusions, double LongFrameMs, TArray<FEvsPerfRun>* OutRuns = nullptr);
	// 遅い順（同じ値は番号の小さい順）に Count 件。除外されたコマは数えない。
	EVSMASS_API TArray<FEvsPerfWorstFrame> FindWorstFrames(const TArray<float>& Total, const TArray<FEvsPerfChannel>& Channels, const TArray<FEvsPerfExclusion>& Exclusions, int32 Count);
	// 利用者の決めた目標（2026-12-06）：平均で 1 秒 60 コマ以上、遅い方から 5% のコマでも 1 秒 45 コマ以上。下回れば不合格（許容の幅は無い）。
	EVSMASS_API FEvsPerfCriteria UserTargetNormal();
	// 大きな戦闘（仲間 100・敵 200）：平均で 1 秒 30 コマ以上。
	EVSMASS_API FEvsPerfCriteria UserTargetBigBattle();
	EVSMASS_API EEvsPerfVerdict Judge(const FEvsPerfSummary& Summary, const FEvsPerfCriteria& Criteria);
	EVSMASS_API const TCHAR* VerdictName(EEvsPerfVerdict Verdict);
	// 条件の同一性を見分ける文字列（機材・版・場面・人数・表示・描画の有無・長いコマの閾値）。
	EVSMASS_API FString MakeConditionKey(const FEvsPerfCondition& Condition, double LongFrameMs);
	// 版・機材の欄を、いま動いている環境で埋める。
	EVSMASS_API void FillEnvironment(FEvsPerfCondition& Condition);
	// 計測の道具（時刻を 2 回読む）1 回あたりの負荷（ms）。記録に添えるだけで、合否には使わない。
	EVSMASS_API double MeasureTimerOverheadMs();
}

// 一回の計測の記録。Recompute で集計し、ToJson で保存し、FromJson で読み戻して同じ集計をやり直せる。
struct EVSMASS_API FEvsPerfRecord
{
	FEvsPerfCondition Condition;
	double LongFrameMs = 0.0;
	TArray<FEvsPerfExclusion> Exclusions;
	TArray<float> TotalSeries;
	TArray<FEvsPerfChannel> Channels;
	bool bSeriesTruncated = false;	// 列が長すぎて途中で記録をやめたか
	int32 WorstCount = 5;

	// Recompute の結果（Series から作り直せる）
	FEvsPerfSummary TotalSummary;
	TArray<FEvsPerfRun> LongRuns;
	TArray<FEvsPerfSummary> ChannelSummaries;
	TArray<double> ChannelShare;	// 内訳の合計時間 ÷ 全体の合計時間（別枠は 0）
	TArray<FEvsPerfWorstFrame> Worst;

	void Recompute();
	// bIncludeSeries が false なら生の列を入れない（読みやすい要約だけ）。true なら FromJson で再集計できる。
	FString ToJson(bool bIncludeSeries) const;
	static bool FromJson(const FString& Json, FEvsPerfRecord& OutRecord);
	// 人物の処理の記録（FEvsFrameStats の列）から作る。FEvsFrameStats::bRecordSeries を true にして集めておくこと。
	// 描画を含むコマの時間の列（FEvsFrameTimeRecorder）から作る。内訳は無い。
	static FEvsPerfRecord FromFrameTimes(const TArray<float>& FrameMs, bool bTruncated, const FEvsPerfCondition& Condition, const TArray<FEvsPerfExclusion>& Exclusions, double LongFrameMs);
	static FEvsPerfRecord FromFrameStats(const FEvsFrameStats& Stats, const FEvsPerfCondition& Condition, const TArray<FEvsPerfExclusion>& Exclusions, double LongFrameMs);
};
