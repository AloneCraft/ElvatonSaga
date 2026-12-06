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

namespace EvsPerf
{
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
	static FEvsPerfRecord FromFrameStats(const FEvsFrameStats& Stats, const FEvsPerfCondition& Condition, const TArray<FEvsPerfExclusion>& Exclusions, double LongFrameMs);
};
