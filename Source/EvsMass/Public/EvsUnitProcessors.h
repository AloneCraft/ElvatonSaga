#pragma once

#include "CoreMinimal.h"
#include "MassProcessor.h"
#include "MassEntityQuery.h"
#include "EvsMassTypes.h"
#include "EvsUnitProcessors.generated.h"

// 人物を毎フレーム動かす処理。順序と役割は 仕様書/実装仕様/全体骨格.md「Processor の順序」。
// 他の Entity を書き換えるのは「被害の反映」だけで、ほかは自分の Fragment と、読むだけの表を使う。

// 1 主人公のアクターの位置を Entity へ写す（ゲームスレッド）。
UCLASS()
class EVSMASS_API UEvsActorSyncProcessor : public UMassProcessor
{
	GENERATED_BODY()
public:
	UEvsActorSyncProcessor();
protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;
	FMassEntityQuery EntityQuery;
};

// 2 全員を 5m 升目の表へ入れる。
UCLASS()
class EVSMASS_API UEvsSpatialHashProcessor : public UMassProcessor
{
	GENERATED_BODY()
public:
	UEvsSpatialHashProcessor();
protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;
	FMassEntityQuery EntityQuery;
};

// 3 最も近い敵を選び、判断に使う値を埋める（感知）。
UCLASS()
class EVSMASS_API UEvsTargetingProcessor : public UMassProcessor
{
	GENERATED_BODY()
public:
	UEvsTargetingProcessor();
protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;
	FMassEntityQuery EntityQuery;
};

// 4 行動プログラムを評価して行動を1つ選ぶ。
UCLASS()
class EVSMASS_API UEvsBehaviorProcessor : public UMassProcessor
{
	GENERATED_BODY()
public:
	UEvsBehaviorProcessor();
protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;
	FMassEntityQuery EntityQuery;
};

// 5 行動に応じた目標へ向かう。近い人から離れる。地面の高さに合わせる。
UCLASS()
class EVSMASS_API UEvsSteeringProcessor : public UMassProcessor
{
	GENERATED_BODY()
public:
	UEvsSteeringProcessor();
protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;
	FMassEntityQuery EntityQuery;
};

// 6 届く距離で間隔が空いていれば、被害の要求を出す。
UCLASS()
class EVSMASS_API UEvsAttackProcessor : public UMassProcessor
{
	GENERATED_BODY()
public:
	UEvsAttackProcessor();
protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;
	FMassEntityQuery EntityQuery;
};

// 7 被害を体力へ反映する。体力 0 の Entity を破棄し、倒れた記録を残す（ゲームスレッド）。
UCLASS()
class EVSMASS_API UEvsDamageProcessor : public UMassProcessor
{
	GENERATED_BODY()
public:
	UEvsDamageProcessor();
protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;
	FMassEntityQuery EntityQuery;
};

// 4.5 状態異常の時間を進め、毒の被害を出し、ストップの間の速さの倍率を決める（ゲームスレッド）。
UCLASS()
class EVSMASS_API UEvsStatusProcessor : public UMassProcessor
{
	GENERATED_BODY()
public:
	UEvsStatusProcessor();
protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;
	FMassEntityQuery EntityQuery;
};

// 8 表示用のインスタンスへ位置を写す（ゲームスレッド）。
UCLASS()
class EVSMASS_API UEvsVisualSyncProcessor : public UMassProcessor
{
	GENERATED_BODY()
public:
	UEvsVisualSyncProcessor();
protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;
	FMassEntityQuery EntityQuery;

	TArray<FEvsUnitVisualSample> AllySamples;
	TArray<FEvsUnitVisualSample> EnemySamples;
	TMap<int32, TArray<FEvsTypedVisualSample>> TypedSamples;	// 見た目が決めてある種類（DEC-178）
};
