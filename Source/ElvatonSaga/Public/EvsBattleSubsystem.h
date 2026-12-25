#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "EvsUnitSubsystem.h"
#include "EvsMonsterTraits.h"
#include "EvsAudioTypes.h"
#include "EvsBattleSubsystem.generated.h"

DECLARE_MULTICAST_DELEGATE_OneParam(FEvsOnBattleStateChanged, bool /*bInBattle*/);

namespace EvsBattle
{
	// 敵 1 人が「戦闘を成り立たせている」距離（主人公との水平の距離。仕様書 07.01、DEC-176 ③）。
	// その敵の気づく距離（AggroCm）まで近づくと戦闘が始まる。すでに戦闘中なら、追っている間の見失う距離
	// （気づく距離 × KeepScale。アイスナイト 1.5 倍）まで保つ。どの敵の距離の外へも出たら、逃げたことになる。
	// 【仮】敵が実際に主人公を追っているかは見ず、戦闘中なら見失う距離を使う。
	inline float EnemyHoldRadiusCm(float AggroCm, float KeepScale, bool bAlreadyInBattle)
	{
		return bAlreadyInBattle ? EvsTrait::KeepCm(AggroCm, KeepScale) : AggroCm;
	}
}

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

	// 戦闘中かどうか。主人公が、近くの敵のどれかの「気づく距離」（戦闘中は見失う距離。EvsBattle::EnemyHoldRadiusCm）の
	// 内側にいれば戦闘中。隠れている敵（サンドマン・サンドワーム）は人物の表に入らないので数えない（現れたら数える）。
	// どの敵の距離の外へも出て LeaveDelaySec たつと探索中へ戻る。
	bool IsInBattle() const { return bInBattle; }
	// ようへいモード（戦闘のコマンド「ようへい」。利用者の決定 2026-12-06）：主人公と傭兵でない仲間は下がって戦わず、傭兵だけが戦う。
	// 入るときに下がる人の一覧を人物の仕組みへ渡す。もう一度「ようへい」を選ぶか、戦闘が終わると抜ける（一覧を空にする）。
	bool IsMercenaryMode() const { return bMercenaryMode; }
	void EnterMercenaryMode(const TSet<int32>& StandDownPersons);
	void ExitMercenaryMode();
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
	// この戦闘で近くに来た相手のうち、いちばん強い格。戦闘の間は下げない（ボスの次の姿が出るまでの間も、曲を替えないため。DEC-345）。戦闘の外では「ふつう」。
	EvsAudio::EFoe GetBattleFoe() const { return BattleFoe; }
	// 倒した敵の落とし物の乱数。種と確率は試験で決められる（既定は種 20261206・確率 EvsDrop::Chance。確率に負を渡すと既定に戻る）。同じ種なら、同じ順に倒したとき同じ結果になる。
	void SetDropSeed(int64 Seed) { DropSeed = Seed; }
	void SetDropChance(float Chance) { DropChance = Chance; }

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

	// 敵の種類がマスターデータに無いときに使う、気づく距離（cm）。ふつうは使わない。
	static constexpr float FallbackAggroCm = 4000.f;
	static constexpr float LeaveDelaySec = 3.f;
	static constexpr float RespawnDelaySec = 3.f;

private:
	void HandleUnitDied(const FEvsUnitDeath& Death);

	FDelegateHandle DiedHandle;
	bool bInBattle = false;
	bool bMercenaryMode = false;
	int32 NearbyEnemies = 0;
	EvsAudio::EFoe BattleFoe = EvsAudio::EFoe::Normal;
	int32 TotalKills = 0;
	int64 DropSeed = 20261206;
	float DropChance = -1.f;	// 負なら既定（EvsDrop::Chance）
	double LastEnemySeenTime = -1000.0;
	double LeaderDownTime = -1.0;
	bool bCommandOpen = false;
	int32 CommandCursor = 0;
	bool bBallListOpen = false;
	int32 BallCursor = 0;
	FName SelectedBall;
	FVector RespawnLocation = FVector::ZeroVector;
};
