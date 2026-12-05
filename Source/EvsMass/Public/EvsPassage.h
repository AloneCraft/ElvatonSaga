#pragma once

#include "CoreMinimal.h"
#include "MassEntityTypes.h"
#include "MassProcessor.h"
#include "MassEntityQuery.h"
#include "Subsystems/WorldSubsystem.h"
#include "Mass/ExternalSubsystemTraits.h"
#include "EvsPassage.generated.h"

// 通行検査の人物（実装仕様 M1_レベルエディター/07「通行検査」、DEC-139）。
// 人物は MassEntity の Entity として持ち、自作の Processor で動かす（エンジンの Steering・回避・表示の Trait は使わない。DEC-071）。
// Processor は自動では動かさず、UEvsPathSubsystem::Step が決まった順に呼ぶ。そのため、エディターの世界でも画面なしで動かせる。

// 人物の通し番号（報告と並びの ID。Entity のハンドルは使わない）。
USTRUCT()
struct EVSMASS_API FEvsPersonIdFragment : public FMassFragment
{
	GENERATED_BODY()
	int32 PersonId = 0;
};

// 経路の番号（UEvsPathSubsystem が預かる点列）と、いま向かっている点。
USTRUCT()
struct EVSMASS_API FEvsPathFragment : public FMassFragment
{
	GENERATED_BODY()
	int32 PathIndex = INDEX_NONE;
	int32 NextPoint = 0;
	bool bArrived = false;
	FVector Velocity = FVector::ZeroVector;	// cm/s
};

// 歩いた記録。
USTRUCT()
struct EVSMASS_API FEvsPassageStatsFragment : public FMassFragment
{
	GENERATED_BODY()
	FVector LastLocation = FVector::ZeroVector;
	double DistanceCm = 0.0;
	float StillSec = 0.f;		// 速さ 0.2m/s 未満が続いている時間
	float LongestStillSec = 0.f;
	FVector LongestStillAt = FVector::ZeroVector;
	float ArrivalSec = -1.f;	// 着いた時刻（着いていなければ負）
	int32 SnapMisses = 0;		// ナビメッシュの面が見つからなかった回数
};

USTRUCT()
struct EVSMASS_API FEvsWalkerTag : public FMassTag
{
	GENERATED_BODY()
};

// 読み出し用の、人物 1 人の状態。
struct FEvsWalkerState
{
	int32 PersonId = 0;
	int32 PathIndex = INDEX_NONE;
	FVector Location = FVector::ZeroVector;
	bool bArrived = false;
	float ArrivalSec = -1.f;
	float LongestStillSec = 0.f;
	FVector LongestStillAt = FVector::ZeroVector;
	double DistanceCm = 0.0;
	int32 SnapMisses = 0;
	int32 NextPoint = 0;
	FVector Velocity = FVector::ZeroVector;
};

// 歩き方の設定（07「人物の定義」）。
struct FEvsWalkerSettings
{
	float RadiusCm = 40.f;
	float MaxSpeedCm = 450.f;
	float AccelCm = 800.f;
	float ReachCm = 100.f;		// 経路点に着いたとみなす水平距離
	float FinalReachCm = 50.f;	// 最後の点
	float CornerSideCm = 10.f;	// 45 度より急な角は、次の区間の線からこれより内側にいる間は飛ばさない（U17。DEC-241）
	float StillSpeedCm = 20.f;	// これより遅いと止まっているとみなす
};

// 経路をたどる：次の点へ向かう速度を決め、近くの人とは離れる。Fragment と UEvsPathSubsystem の読み取りだけ（別スレッドでもよい）。
UCLASS()
class EVSMASS_API UEvsPathFollowProcessor : public UMassProcessor
{
	GENERATED_BODY()
public:
	UEvsPathFollowProcessor();
protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;
	FMassEntityQuery EntityQuery;
};

// 動かして、ナビメッシュの面に合わせる。壁（ナビメッシュの縁）は越えない。ナビへ問い合わせるのでゲームスレッドで動かす。
UCLASS()
class EVSMASS_API UEvsGroundSnapProcessor : public UMassProcessor
{
	GENERATED_BODY()
public:
	UEvsGroundSnapProcessor();
protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;
	FMassEntityQuery EntityQuery;
};

// 止まっている時間と、進んだ距離を数える。
UCLASS()
class EVSMASS_API UEvsPassageStatsProcessor : public UMassProcessor
{
	GENERATED_BODY()
public:
	UEvsPassageStatsProcessor();
protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;
	FMassEntityQuery EntityQuery;
};

// 経路の点列を番号で預かり、通行検査の人物を作って、Processor を一歩ずつ動かす。
UCLASS()
class EVSMASS_API UEvsPathSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()
public:
	// 経路を預ける。番号を返す。
	int32 AddPath(TArray<FVector>&& PointsCm);
	const TArray<FVector>& GetPath(int32 PathIndex) const { return Paths[PathIndex]; }
	int32 NumPaths() const { return Paths.Num(); }

	// 人物を作る。始めの位置は経路の最初の点。
	bool SpawnWalker(int32 PersonId, int32 PathIndex);
	// 人物 PersonId の経路を、新しい点列に置き換える（進めなくなった人の引き直し。Step の合間にだけ呼ぶ）。点列の最初は今の位置。
	bool ReplacePath(int32 PersonId, TArray<FVector>&& PointsCm);
	// 時間を Dt 秒進める（経路をたどる → 動かして面に合わせる → 集計、の順）。
	void Step(float Dt);
	// 人物と経路をすべて消す。
	void Clear();

	TArray<FEvsWalkerState> GetWalkers() const;
	int32 NumWalkers() const { return Walkers.Num(); }
	float GetTime() const { return TimeSec; }

	FEvsWalkerSettings Settings;

	// Processor が読む（Step の中で、処理の前に作り直す）。近くの人を探すための升目（升目の辺 2m）。
	struct FNeighborGrid
	{
		TMap<FIntPoint, TArray<int32>> Cells;
		TArray<FVector> Locations;
		static FIntPoint Cell(const FVector& L) { return FIntPoint(FMath::FloorToInt32(L.X / 200.0), FMath::FloorToInt32(L.Y / 200.0)); }
	};
	FNeighborGrid Grid;
	float StepDt = 0.f;

	virtual void Deinitialize() override;

private:
	bool EnsureReady();
	TArray<TArray<FVector>> Paths;
	TArray<FMassEntityHandle> Walkers;
	FMassArchetypeHandle Archetype;
	UPROPERTY() TObjectPtr<UEvsPathFollowProcessor> FollowProcessor;
	UPROPERTY() TObjectPtr<UEvsGroundSnapProcessor> SnapProcessor;
	UPROPERTY() TObjectPtr<UEvsPassageStatsProcessor> StatsProcessor;
	float TimeSec = 0.f;
};

template<>
struct TMassExternalSubsystemTraits<UEvsPathSubsystem> final
{
	enum
	{
		GameThreadOnly = false,
		ThreadSafeWrite = false,
	};
};
