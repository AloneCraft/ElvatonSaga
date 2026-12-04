#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "EvsUnitSubsystem.h"
#include "EvsBattleSubsystem.generated.h"

DECLARE_MULTICAST_DELEGATE_OneParam(FEvsOnBattleStateChanged, bool /*bInBattle*/);

// 戦闘の進行（仕様書 07.01）と、戦闘の結果をほかの仕組みへつなぐ役（仕様書 12.06 戦闘報酬）。
// 探索と同じ空間で戦うので、画面は切り替えない（決定記録 DEC-022）。
//
// 人物が倒れた知らせ（EvsMass）を受け、経験値・お金・クエスト・名簿へ配る。
// EvsMass 側はゲームの決まりごとを知らないので、ここが唯一のつなぎ目である。
UCLASS()
class ELVATONSAGA_API UEvsBattleSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	// 戦闘中かどうか。主人公の近く（BattleRadiusCm 以内）に敵がいれば戦闘中。
	// 敵がいなくなって LeaveDelaySec たつと探索中へ戻る。
	bool IsInBattle() const { return bInBattle; }
	// 戦闘のコマンド（DEC-175・176）：C で開閉する。開いている間も時間は進み、主人公だけが止まる。
	// 主人公を全回復して出発点へ戻す（ゲームオーバーの後の「はじめから」で使う）。
	void RespawnLeader();
	bool IsCommandOpen() const { return bCommandOpen; }
	void ToggleCommand() { bCommandOpen = !bCommandOpen; bBallListOpen = false; }
	void CloseCommand() { bCommandOpen = false; bBallListOpen = false; }
	int32 GetCommandCursor() const { return CommandCursor; }
	void MoveCommandCursor(int32 Direction);
	// マウスで行を直接選ぶ（DEC-191）。
	void SetCommandCursor(int32 Index);
	// たまの選び（DEC-223）：コマンドの「たま」を決めると、持っているたまの一覧に切り替わる（↑↓ で選び、決めると投げる種類になる）。
	// 選んだ種類は覚えておき、A・左クリックで投げるのはその種類。空なら、持っているうちの最初の種類（EvsBall::ResolveSelected）。
	bool IsBallListOpen() const { return bBallListOpen; }
	void OpenBallList(int32 OwnedCount, int32 CurrentIndex);
	void CloseBallList() { bBallListOpen = false; }
	int32 GetBallCursor() const { return BallCursor; }
	void SetBallCursor(int32 Index, int32 OwnedCount);
	void MoveBallCursor(int32 Direction, int32 OwnedCount);
	FName GetSelectedBall() const { return SelectedBall; }
	void SetSelectedBall(FName ItemId) { SelectedBall = ItemId; }
	int32 GetNearbyEnemyCount() const { return NearbyEnemies; }
	int32 GetTotalKills() const { return TotalKills; }

	// 一時停止（決定記録 DEC-037）。停止中は人物の処理も止まる。
	void SetPaused(bool bPaused);
	bool IsPaused() const;

	// 持ち物の回復薬を1つ使い、主人公を回復する。使えなければ理由を返す。
	bool UsePotionOnLeader(FName ItemId, FString& OutMessage);
	// 回復の品を 1 つ使い、並べた人物（単位ID）の全員を回復する（原作どおり全員に効く。DEC-174）。
	// 倒れている人・満タンの人は回復しない。回復の要る人が 1 人もいなければ、品物を減らさずに false。
	bool UseHealItemOnUnits(FName ItemId, const TArray<int32>& UnitIds, FString& OutMessage);

	// 主人公が倒れたときに戻る場所（cm）。
	void SetRespawnLocation(const FVector& Location) { RespawnLocation = Location; }

	FEvsOnBattleStateChanged OnBattleStateChanged;

	static constexpr float BattleRadiusCm = 4000.f;
	static constexpr float LeaveDelaySec = 3.f;
	static constexpr float RespawnDelaySec = 3.f;

private:
	void HandleUnitDied(const FEvsUnitDeath& Death);

	FDelegateHandle DiedHandle;
	bool bInBattle = false;
	int32 NearbyEnemies = 0;
	int32 TotalKills = 0;
	double LastEnemySeenTime = -1000.0;
	double LeaderDownTime = -1.0;
	bool bCommandOpen = false;
	int32 CommandCursor = 0;
	bool bBallListOpen = false;
	int32 BallCursor = 0;
	FName SelectedBall;
	FVector RespawnLocation = FVector::ZeroVector;
};
