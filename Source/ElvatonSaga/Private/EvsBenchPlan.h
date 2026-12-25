#pragma once

// 計測と長い遊びの起動（検証用）の、手順の決まりだけを集めた関数。ワールドにも画面にも触れないので、画面なしの試験で確かめられる。
// 動かす側は EvsBenchRun.cpp（場面の計測・30 分の周・待ち時間）と EvsPlayTest.cpp（2 時間の周）。出荷用の構成には入らない（DEC-268）。

#include "CoreMinimal.h"
#include "EvsGameRules.h"
#include "EvsPerfRecord.h"

#if !UE_BUILD_SHIPPING

namespace EvsBenchPlan
{
	// ---------------- 起動の引数 ----------------

	// 測る場面（仕様書 20.01.01・20.02.03）。
	enum class EScene : uint8
	{
		None,
		Walk,	// 探索：第 1 章の林縁から川底まで歩く
		Town,	// 町：サイナス城下の固定の視点
		Battle,	// 戦闘：人数の段階（20.04.03）と役割の割合（20.07.01）
		Round,	// 30 分の周：町と野外の往復・戦闘・メニュー・記録と読み込み
	};

	struct FOptions
	{
		EScene Scene = EScene::None;
		int32 People = 0;				// Battle のときの、味方と敵の合計
		double RoundMinutes = 30.0;		// Round のとき回す長さ（分）
		FString Error;					// 引数の誤り。空でなければ測らない（黙って別の場面を測らない）
	};

	// -EvsBenchScene=・-EvsBenchPeople= を読む。どちらも無ければ Scene は None（いままでの -EvsBench のまま）。
	FOptions ParseOptions(const TCHAR* CommandLine);
	// -EvsBenchWait：待ち時間（起動・はじめから・読み込み）を測る起動か。
	bool IsWaitRequested(const TCHAR* CommandLine);
	// -EvsBench と -EvsBenchGpu：測る区間の GPU の時間と内訳を、エンジンの CSV の記録で取る起動か。記録そのものが重いので、合否は付けない。
	bool IsGpuCaptureRequested(const TCHAR* CommandLine);
	// 利用者の記録と設定に触らないよう、計測用の枠（bench_）を使う起動か。
	bool UsesOwnSlots(const TCHAR* CommandLine);
	// 結果の名前（walk・town・battle_300・round）。
	FString SceneName(const FOptions& Options);
	// 結果を書くファイルの名前。GPU の内訳を取る起動は別の名前にし、合否の付く結果を上書きしない。
	FString ResultFile(const FString& Name, bool bGpuCapture);

	// ---------------- 場面の計測 ----------------

	// 目標を決めた画面の大きさ（20.01.01・DEC-259）。違う大きさで測った値には、合否を付けない。
	inline constexpr int32 ScreenWidth = 1920;
	inline constexpr int32 ScreenHeight = 1080;
	// 描いている大きさが条件を満たさないとき、その理由。満たせば空。
	FString ScreenSizeProblem(const FVector2D& Size);

	inline constexpr double SettleSeconds = 5.0;	// 場面を作ってから、測り始めるまで（20.01.01【仮】）
	inline constexpr double MeasureSeconds = 60.0;	// 測る長さ（20.01.01【仮】）
	inline constexpr int32 BigBattlePeople = 300;	// 目標の決まっている大きな戦闘（仲間 100・敵 200）

	// 場面ごとの目標。決まっていない場面（人数の違う戦闘・周）は false（測るだけで、合否は付けない）。
	bool TargetFor(EScene Scene, int32 People, FEvsPerfCriteria& OutCriteria);
	double LongFrameMsFor(EScene Scene);

	// 人数の段階（20.04.03）。合計の 3 分の 1 が味方（300 なら味方 100・敵 200）。
	bool IsPeopleStep(int32 People);
	void SplitPeople(int32 People, int32& OutAllies, int32& OutEnemies);
	// 味方の役割：10 人ごとに前衛 4・盾役 2・斥候 2・支援役 2（20.07.01【仮】）。
	FName AllyTypeAt(int32 Index);
	// 敵の種類：図鑑の始めの 10 種を順に【仮】。
	FName EnemyTypeAt(int32 Index);

	// 負荷を上げる計測を途中で止めるか（20.07.03【仮】）：平均で 1 秒 15 コマを下回ったとき、または 10 分たったとき。止めるなら理由を返す。
	bool ShouldStopBattle(double MeasuredSeconds, double MeanMs, FString& OutReason);

	// 歩く道の点（世界の位置。cm）：林縁 → 川岸 → 川底。端まで行ったら折り返す。
	const TArray<FVector2D>& WalkRouteCm();
	// 着いた点の次の点と向き。Count が 2 より少なければ動かない。
	void AdvanceRoute(int32 Count, int32& InOutIndex, int32& InOutDirection);

	// ---------------- 30 分の周 ----------------

	enum class EPhase : uint8
	{
		Field,	// 野外：林縁から川底まで歩いて戻る
		Town,	// 町：広場のまわりを歩く
		Battle,	// 町の広場で戦う
		Menu,	// メニューを開き、全部の項目をめくって閉じる
		Save,	// 記録する
		Load,	// 題名へ戻り、つづきから始める
		Count
	};
	const TCHAR* PhaseName(EPhase Phase);
	// 次の段。最後の段の次は最初へ戻り、bOutLapDone が true（1 周が終わった）。
	EPhase NextPhase(EPhase Phase, bool& bOutLapDone);
	// その段に許す時間（秒）。過ぎたら「周が止まった」とみなして失敗にする。
	double PhaseTimeLimit(EPhase Phase);
	// 周を続けるか。始めた周は最後まで回す。
	bool ShouldStartLap(double ElapsedSeconds, double TotalSeconds);

	enum class EResult : uint8 { Pass, Fail, NotJudged };
	const TCHAR* ResultName(EResult Result);
	// 周の合否。止まった・メモリが上限を超えた・増え続けたなら不合格。30 分に足りない、または描画なしなら判定しない。
	EResult JudgeRound(bool bStopped, const FEvsMemoryVerdict& Memory);

	// ---------------- 2 時間の周（遊びの試験を繰り返す）----------------

	// -EvsPlayTestMinutes=分：遊びの試験の 1 周を、この長さになるまで続ける。無い・0 以下なら false（いままでどおり 1 周）。
	bool ReadSoakMinutes(const TCHAR* CommandLine, double& OutMinutes);
	// 次の周を始めるか。短い長さを渡しても、周の戻し方を確かめるため必ず 2 周は回す。
	bool ShouldStartSoakLap(int32 LapsDone, double ElapsedSeconds, double TotalSeconds);

	// 途中で入れる障害。並びは入れる順（20.08.03）。
	enum class EFault : uint8
	{
		SaveFailure,	// 記録の失敗
		BrokenSave,		// 壊れた記録
		PadLost,		// コントローラーが抜ける
		Count
	};
	const TCHAR* FaultName(EFault Fault);
	// 周と周の間で入れる障害。4 分の 1・半分・4 分の 3 を過ぎたら 1 つずつ【仮】。最後の周の後（bLast）は、まだの物を全部入れる。
	TArray<EFault> FaultsDue(int32 FaultsDone, double ElapsedSeconds, double TotalSeconds, bool bLast);

	// 周の終わりの画面から題名へ戻すための、次の 1 手。Done になるまで繰り返す。
	enum class ERestore : uint8
	{
		Done,			// 題名にいる
		OpenMenu,
		ReturnToTitle,
		CloseSaveSlots,
		CloseShop,
		CloseGuildMenu,
		CloseQuestOffer,
		Wait,			// 飛んでいる間は着くまで待つ
	};
	ERestore NextRestore(EEvsScreen Screen);
}

#endif	// !UE_BUILD_SHIPPING
