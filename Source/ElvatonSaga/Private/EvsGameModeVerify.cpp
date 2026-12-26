// ゲームモード：検証用の撮影と測定。
#include "EvsGameFrameworkInternal.h"
#include "Camera/CameraActor.h"
#include "Dom/JsonObject.h"
#include "EvsBenchPlan.h"
#include "EvsBenchRun.h"
#include "EvsPaperMapSubsystem.h"
#include "EvsPerfRecord.h"
#include "HAL/FileManager.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

using namespace EvsGameInternal;

#if !UE_BUILD_SHIPPING
namespace
{
	void WriteBenchJson(const TSharedRef<FJsonObject>& Object, const FString& FileName)
	{
		EvsBenchRun::WriteJson(Object, EvsBenchRun::OutputPath(FileName));
	}

	// 描画込みのコマの時間を、大きな戦闘の目標で判定して書く（DEC-348(8)）。
	void WriteBenchFrameTimes(const FEvsFrameTimeRecorder& Recorder, int32 Allies, int32 Enemies)
	{
		constexpr double LongFrameMs = 33.4;	// 大きな戦闘の目標 33.3ms の少し上
		FEvsPerfCondition Condition;
		EvsPerf::FillEnvironment(Condition);
		Condition.Scene = TEXT("bench100v200");
		Condition.Allies = Allies;
		Condition.Enemies = Enemies;
		Condition.bVisuals = true;
		Condition.Note = TEXT("描画を含む 1 コマの実時間（12〜20 秒）。画面を出さない実行");
		const FEvsPerfRecord Record = FEvsPerfRecord::FromFrameTimes(Recorder.GetSeries(), Recorder.IsTruncated(), Condition, {}, LongFrameMs);
		TSharedPtr<FJsonObject> Object;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Record.ToJson(false));
		if (!FJsonSerializer::Deserialize(Reader, Object) || !Object.IsValid())
		{
			return;
		}
		const bool bGpuCapture = EvsBenchRun::IsGpuCaptureRequested();
		const bool bJudged = !bGpuCapture && EvsPerf::IsJudgeable(Condition) && Record.TotalSummary.IncludedFrames > 0;
		Object->SetBoolField(TEXT("judged"), bJudged);
		Object->SetStringField(TEXT("verdict"), bJudged ? EvsPerf::VerdictName(EvsPerf::Judge(Record.TotalSummary, EvsPerf::UserTargetBigBattle())) : TEXT("not_judged"));
		EvsBenchRun::AddRunFields(Object.ToSharedRef(), 100, 200);	// 出した人数（SetupAutoShot）。生き残りの数は回ごとに違うので、2 回の比べにはこちらを使う
		if (bGpuCapture)
		{
			Object->SetStringField(TEXT("whyNotJudged"), EvsBenchRun::GpuNotJudgedReason);
		}
		WriteBenchJson(Object.ToSharedRef(), EvsBenchPlan::ResultFile(TEXT("perf"), bGpuCapture));
		int32 Run = 0;
		if (!bGpuCapture && FParse::Value(FCommandLine::Get(), TEXT("EvsBenchRun="), Run) && Run > 0)
		{
			WriteBenchJson(Object.ToSharedRef(), FString::Printf(TEXT("bench_perf_run%d.json"), Run));
		}
	}

	void WriteBenchMemory(const TArray<FEvsMemorySample>& Samples)
	{
		const TSharedRef<FJsonObject> Object = EvsBenchRun::MakeMemoryJson(Samples, TEXT("戦闘を出して立っているだけの目安。町と野外の往復などは入っていない。GPU はテクスチャの分だけ"));
		WriteBenchJson(Object, TEXT("bench_memory_latest.json"));
	}
}
#endif

void AEvsGameMode::SetupTitleScreen()
{
	UWorld* World = GetWorld();
#if UE_BUILD_SHIPPING
	// 出荷用の構成では、検証用の起動引数を読まない（引数の文字列もバイナリに残さない。DEC-268）。
	const bool bVerification = false;
	const bool bShotMaps = false;
	const bool bShotScreens = false;
#else
	const bool bVerification = FParse::Param(FCommandLine::Get(), TEXT("EvsAutoShot")) || FParse::Param(FCommandLine::Get(), TEXT("EvsBench"))
		|| IsMeetingForCheck();
	const bool bShotMaps = FParse::Param(FCommandLine::Get(), TEXT("EvsShotMaps"));
	const bool bShotScreens = bShotMaps || FParse::Param(FCommandLine::Get(), TEXT("EvsShotScreens"));
#endif
	if (!World || !World->GetGameViewport() || (bVerification && !bShotScreens))
	{
		return;	// 画面のない実行（自動試験）と、検証用の起動では題名を出さない
	}
	UEvsScreenFlowSubsystem* Flow = World->GetSubsystem<UEvsScreenFlowSubsystem>();
	if (!Flow)
	{
		return;
	}
	Flow->EnterTitle();
#if !UE_BUILD_SHIPPING
	if (!bShotScreens)
	{
		return;
	}
	// 【検証用】-EvsShotScreens（紙の地図 2 枚だけを撮るときは -EvsShotMaps）：題名 → はじめから → メニューの項目を順に開き、画面を Work/Screens/ へ保存して終了する。
	// 題名とメニューの間はゲームが止まり、ワールドのタイマーも止まるので、止まらない時計（FTSTicker）で進める。
	// 各段階で「止まっているか」をログへ書く（自動試験では操作役がいないため、一時停止はここで確かめる）。
	const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Work") / TEXT("Screens"));
	TWeakObjectPtr<UEvsScreenFlowSubsystem> WeakFlow = Flow;
	TWeakObjectPtr<UEvsBattleSubsystem> WeakBattle = World->GetSubsystem<UEvsBattleSubsystem>();
	TWeakObjectPtr<AEvsGameMode> WeakMode = this;
	const auto Turn = [WeakFlow](int32 Direction, int32 Times)
	{
		for (int32 Index = 0; WeakFlow.IsValid() && Index < Times; ++Index)
		{
			WeakFlow->CycleTab(Direction);
		}
	};
	auto Report = [WeakFlow, WeakBattle](const TCHAR* Label)
	{
		const bool bPaused = WeakBattle.IsValid() && WeakBattle->IsPaused();
		const int32 Screen = WeakFlow.IsValid() ? static_cast<int32>(WeakFlow->GetState().Screen) : -1;
		UE_LOG(LogEvsGame, Display, TEXT("画面の確認：%s → 画面 %d（0 題名・1 遊ぶ・2 メニュー）、止まっている %s"), Label, Screen, bPaused ? TEXT("はい") : TEXT("いいえ"));
	};
	auto Shot = [Dir, Report](const TCHAR* Name, const TCHAR* Label)
	{
		return [Dir, Name, Label, Report]() { Report(Label); FScreenshotRequest::RequestScreenshot(Dir / FString(Name), true, false); };
	};
	struct FStep
	{
		double Time;
		TFunction<void()> Action;
	};
	TArray<FStep> Steps = {
		{ 3.0, Shot(TEXT("screens_1_title.png"), TEXT("題名")) },
		{ 4.0, [WeakFlow]() { if (WeakFlow.IsValid()) { WeakFlow->StartNewGame(); } } },
		{ 4.2, [WeakMode]() { if (AEvsGameMode* Mode = WeakMode.Get()) { Mode->AddPeopleToRoster({ 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 }); } } },	// 始めは主人公 1 人なので、一行を写すために加える（DEC-489）
		{ 5.0, Shot(TEXT("screens_2_playing.png"), TEXT("はじめから")) },
		// 会話の窓（DEC-291）：依頼人の 2m 手前へ移り、依頼を受けてから話し直して、ふだんの台詞を窓に出す。
		{ 5.2, [WeakMode]()
			{
				AEvsGameMode* Mode = WeakMode.Get();
				AEvsTalker* Villager = Mode ? Mode->FindTalker(TEXT("talker_a")) : nullptr;
				APawn* HeroPawn = Mode && Mode->GetWorld()->GetFirstPlayerController() ? Mode->GetWorld()->GetFirstPlayerController()->GetPawn() : nullptr;
				if (!Villager || !HeroPawn)
				{
					return;
				}
				HeroPawn->SetActorLocation(Villager->GetActorLocation() - FVector(200.0, 0.0, 0.0) + FVector(0.0, 0.0, 50.0));
				FString Speaker, Line, Message;
				if (Mode->Talk(TEXT("talker_a"), Speaker, Line))
				{
					Mode->AcceptQuestOffer(Message);
				}
				Mode->CloseDialogue();
				Mode->Talk(TEXT("talker_a"), Speaker, Line);
			} },
		{ 6.4, Shot(TEXT("screens_2b_talk.png"), TEXT("会話の窓")) },
		{ 6.5, [WeakMode]() { if (AEvsGameMode* Mode = WeakMode.Get()) { Mode->AdvanceDialogue(FPlatformTime::Seconds() + 1.0); } } },
		{ 6.8, [WeakFlow]() { if (WeakFlow.IsValid()) { WeakFlow->OpenMenu(EEvsMenuTab::Party); } } },
		{ 7.8, Shot(TEXT("screens_3_menu_party.png"), TEXT("メニュー：仲間")) },
		{ 8.0, [WeakFlow]() { if (WeakFlow.IsValid()) { WeakFlow->CycleTab(1); } } },
		{ 9.0, Shot(TEXT("screens_4_menu_items.png"), TEXT("メニュー：持ち物")) },
		{ 10.0, [WeakFlow]() { if (WeakFlow.IsValid()) { WeakFlow->CycleTab(-1); WeakFlow->CycleTab(-1); } } },
		{ 11.0, Shot(TEXT("screens_5_menu_settings.png"), TEXT("メニュー：設定")) },
		{ 11.3, [WeakFlow]() { if (WeakFlow.IsValid()) { WeakFlow->CycleTab(-1); WeakFlow->CycleTab(-1); WeakFlow->CycleTab(-1); } } },	// 設定 → 地図 → 行動 → 会話
		{ 11.6, Shot(TEXT("screens_6_menu_talklog.png"), TEXT("メニュー：会話")) },
		{ 11.8, [WeakMode, Turn]()
			{
				Turn(1, 1);	// 会話 → 行動。いちばん下の「初めに戻す」の行まで送る
				if (UEvsBehaviorEditSubsystem* Edit = GetGameSubsystem<UEvsBehaviorEditSubsystem>(WeakMode.Get()))
				{
					Edit->MoveCursor(1000);
				}
			} },
		{ 12.4, Shot(TEXT("screens_7_menu_behavior.png"), TEXT("メニュー：行動")) },
		{ 12.6, [Turn]() { Turn(1, 1); } },	// 行動 → 地図
		{ 14.6, Shot(TEXT("screens_8_menu_map.png"), TEXT("メニュー：地図")) },	// カメラが寄り（0.6 秒）、紙が開ききる（0.9 秒）のを待つ
		{ 14.8, [Turn]() { Turn(-1, 4); } },	// 地図 → 装備
		{ 16.6, Shot(TEXT("screens_9_menu_equipment.png"), TEXT("メニュー：装備")) },	// 紙がたたまれるのを待つ
		{ 17.0, [WeakFlow, Report]() { if (WeakFlow.IsValid()) { WeakFlow->CloseMenu(); } Report(TEXT("メニューを閉じた")); } },
		// 利用者が P キーで止めてからメニューを開いて閉じると、止めたままになるか。
		{ 18.0, [WeakFlow, WeakBattle, Report]()
			{
				if (WeakFlow.IsValid() && WeakBattle.IsValid())
				{
					WeakBattle->SetPaused(true);
					WeakFlow->OpenMenu(EEvsMenuTab::Party);
					WeakFlow->CloseMenu();
				}
				Report(TEXT("利用者が止めてからメニューを開いて閉じた"));
				if (WeakBattle.IsValid())
				{
					WeakBattle->SetPaused(false);
				}
				Report(TEXT("利用者が再開した"));
			} },
		{ 20.0, []() { FPlatformMisc::RequestExit(false); } },
	};
	if (bShotMaps)
	{
		// 【検証用】-EvsShotMaps：紙の地図 2 枚（DEC-451）。開く途中は、紙の開きを決まった所で止めて撮る。
		TWeakObjectPtr<UEvsPaperMapSubsystem> WeakMap = GetGameSubsystem<UEvsPaperMapSubsystem>(this);
		const auto OpenTo = [WeakMap](float Limit) { return [WeakMap, Limit]() { if (WeakMap.IsValid()) { WeakMap->SetOpenLimit(Limit); } }; };
		Steps = TArray<FStep>{
			{ 4.0, [WeakFlow]() { if (WeakFlow.IsValid()) { WeakFlow->StartNewGame(); } } },
			{ 6.4, OpenTo(0.3f) },
			{ 6.6, [WeakFlow]() { if (WeakFlow.IsValid()) { WeakFlow->OpenMenu(EEvsMenuTab::Map); } } },
			{ 9.0, Shot(TEXT("maps_1_south_opening_a.png"), TEXT("南の地図：開く途中 1")) },
			{ 9.2, OpenTo(0.6f) },
			{ 10.0, Shot(TEXT("maps_2_south_opening_b.png"), TEXT("南の地図：開く途中 2")) },
			{ 10.2, OpenTo(0.8f) },
			{ 11.0, Shot(TEXT("maps_3_south_opening_c.png"), TEXT("南の地図：開く途中 3")) },
			{ 11.2, OpenTo(1.f) },
			{ 12.2, Shot(TEXT("maps_4_south_open.png"), TEXT("南の地図：開ききった")) },
			// 丸を 2 つ。あとで開く世界地図の、同じ場所に出る。
			{ 12.4, [WeakMap]()
				{
					if (!WeakMap.IsValid())
					{
						return;
					}
					for (const FVector2D& AtM : { FVector2D(-1200.0, -2200.0), FVector2D(1500.0, 1400.0) })
					{
						WeakMap->Click(WeakMap->GetProjector().WorldToScreen(AtM));
						WeakMap->SetPendingNote(TEXT("ここ"));
						WeakMap->EndNote(true);
					}
				} },
			{ 12.8, Shot(TEXT("maps_5_south_marks.png"), TEXT("南の地図：丸")) },
			{ 13.0, [WeakMap]() { if (WeakMap.IsValid()) { WeakMap->ZoomAt(WeakMap->GetProjector().WorldToScreen(FVector2D(-1200.0, -2200.0)), 8.0); } } },
			{ 13.4, Shot(TEXT("maps_6_south_zoom.png"), TEXT("南の地図：拡大")) },
			{ 13.6, [WeakFlow, WeakMode]()
				{
					if (WeakFlow.IsValid())
					{
						WeakFlow->CloseMenu();
					}
					if (UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(WeakMode.Get()))
					{
						Inventory->AddItem(TEXT("key_world_map"), 1);	// メモルが世界に無く、もらいに行けないので、ここで持たせる
					}
				} },
			{ 16.0, OpenTo(0.3f) },
			{ 16.2, [WeakFlow]() { if (WeakFlow.IsValid()) { WeakFlow->OpenMenu(EEvsMenuTab::Map); } } },
			{ 17.0, Shot(TEXT("maps_7_list.png"), TEXT("地図を選ぶ一覧")) },
			{ 17.2, [WeakMap]() { if (WeakMap.IsValid()) { WeakMap->SetListCursor(1); WeakMap->OpenAtCursor(); } } },
			{ 19.6, Shot(TEXT("maps_8_world_opening_a.png"), TEXT("世界地図：開く途中 1")) },
			{ 19.8, OpenTo(0.6f) },
			{ 20.6, Shot(TEXT("maps_9_world_opening_b.png"), TEXT("世界地図：開く途中 2")) },
			{ 20.8, OpenTo(0.8f) },
			{ 21.6, Shot(TEXT("maps_10_world_opening_c.png"), TEXT("世界地図：開く途中 3")) },
			{ 21.8, OpenTo(1.f) },
			{ 22.8, Shot(TEXT("maps_11_world_open.png"), TEXT("世界地図：開ききった")) },
			{ 24.8, []() { FPlatformMisc::RequestExit(false); } },
		};
	}
	// 1 コマで進める時間に上限を置き、1 コマに 1 手順だけ行う。起動の直後の長いコマで、残りの手順が 1 度に済んでしまわないように。
	constexpr double MaxStepSec = 0.05;
	TSharedRef<int32> Next = MakeShared<int32>(0);
	TSharedRef<double> Elapsed = MakeShared<double>(0.0);
	FTSTicker::GetCoreTicker().AddTicker(TEXT("EvsShotScreens"), 0.f, [Steps, Elapsed, Next](float DeltaSec) -> bool
	{
		*Elapsed += FMath::Min(static_cast<double>(DeltaSec), MaxStepSec);
		if (*Next < Steps.Num() && *Elapsed >= Steps[*Next].Time)
		{
			Steps[(*Next)++].Action();
		}
		return *Next < Steps.Num();
	});
#else
	(void)bShotMaps;
	(void)bShotScreens;
#endif	// !UE_BUILD_SHIPPING
}

bool AEvsGameMode::IsMeetingForCheck()
{
#if UE_BUILD_SHIPPING
	return false;
#else
	FString Ids;
	return FParse::Value(FCommandLine::Get(), TEXT("EvsMeet="), Ids, false) || FParse::Value(FCommandLine::Get(), TEXT("EvsShotUnits="), Ids, false);
#endif
}

TArray<int32> AEvsGameMode::SpawnAheadForCheck(const TArray<FString>& Ids, double AheadCm)
{
	TArray<int32> Spawned;
	UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const UEvsGroundSubsystem* Ground = GetWorld()->GetSubsystem<UEvsGroundSubsystem>();
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	if (!Units || !Master || !Player)
	{
		return Spawned;
	}
	const FVector Forward = FRotator(0.0, Player->GetControlRotation().Yaw, 0.0).Vector();
	const FVector Right(-Forward.Y, Forward.X, 0.0);
	// 大きい体の敵（中ボス。DEC-423）は、体の表面が AheadCm の所に来るように遠ざけ、隣と重ならないように間をあける。
	double BigCm = 0.0;
	for (const FString& Id : Ids)
	{
		if (const FEvsUnitTypeDef* Type = Master->Get().FindUnitType(FName(*Id)))
		{
			BigCm = FMath::Max(BigCm, static_cast<double>(EvsCombat::BigBodyExtraCm(Type->RadiusM * 100.f)));
		}
	}
	for (int32 Index = 0; Index < Ids.Num(); ++Index)
	{
		int32 TypeIndex = INDEX_NONE;
		const FEvsUnitTypeDef* Type = Master->Get().FindUnitType(FName(*Ids[Index]), &TypeIndex);
		if (!Type)
		{
			UE_LOG(LogEvsGame, Warning, TEXT("検証用：敵の種類 %s がない"), *Ids[Index]);
			continue;
		}
		FEvsUnitSpawnParams Params = EvsGameplay::MakeSpawnParams(*Type, TypeIndex, 1, FindBehaviorIndex(Type->Behavior));
		EvsGameplay::AddSpells(Params, *Type, Master->Get().Spells);	// 魔法を持つ敵（ボスなど）は、ここでも唱える
		Params.Location = Units->GetLeaderLocation() + Forward * (AheadCm + BigCm) + Right * ((Index - (Ids.Num() - 1) * 0.5) * (380.0 + BigCm * 2.0));
		Params.Location.Z = Ground ? Ground->GetGroundZ(Params.Location.X, Params.Location.Y) : Params.Location.Z;
		Spawned.Add(Units->SpawnUnit(Params));
	}
	return Spawned;
}

// 【検証用】起動の引数で、決まった時刻に画面を保存して終了する。遊びの機能ではない。
//   -EvsAutoShot : 8 秒後と 20 秒後に画面を Work/Screens/ へ保存し、24 秒後に終了する。
//                  10 秒後に、主人公を最初の敵の群れの手前へ移して号令を「攻撃」にする。
//   -EvsBench    : -EvsAutoShot に加えて、3 秒後に味方 100・敵 200 を主人公の前へ出して戦わせ、
//                  12〜20 秒の平均の速さを Work/CombatProto/bench_latest.json へ書く（主人公は移さない）。
//                  描画込みのコマの時間と合否は bench_perf_latest.json へ書く。-EvsBenchRun=番号 を足すと、bench_perf_run番号.json にも残す（2 回測るため）。
//   -EvsBenchGpu : -EvsBench と一緒に使う（-EvsBenchScene も付けられる。round だけは付けられない）。同じ区間の GPU の時間と内訳を bench_gpu.csv へ、場面と条件を bench_gpu_scene.json へ書く。
//                  合否は付けず、ほかの結果のファイルは書き換えない（-EvsMemMinutes は、一緒に付けても効かない）。Tools/bench_gpu.bat が流して、Tools/bench_gpu.py が表にする（仕様書 20.03.03）。
//   -EvsMemMinutes=分 : -EvsBench と一緒に使う。終わりをその分だけ延ばし、1 秒ごとのメモリの標本から bench_memory_latest.json を書く。
//   -EvsBenchScene=walk・town・battle・round : -EvsBench と一緒に使う。上の戦闘の代わりに、その場面を測る（中身は EvsBenchRun.cpp。仕様書 20.01.01）。
//                  walk は第 1 章の林縁から川底までの往復、town はサイナス城下の固定の視点、battle は人数の段階。5 秒待って 60 秒測り、bench_場面_latest.json へ書く（画像は撮らない）。
//                  round は、野外・町・戦闘・メニュー・記録・読み込みを -EvsMemMinutes 分（無ければ 30）繰り返し、メモリの増え方を見る（仕様書 20.02.03）。
//   -EvsBenchPeople=30・100・300・600 : 戦闘の人数（味方と敵の合計）。-EvsBenchScene が無ければ battle とみなす（仕様書 20.04.03）。
//   -EvsBenchWait : 題名を出して始め、起動・はじめから・読み込みの待ち時間を測る（Tools/wait_times.py が 3 回起動する。仕様書 20.06）。
//   -EvsShotTalk=人,人 : -EvsAutoShot と一緒に使う。主人公を、その人の前へ順に移して話しかけ、Work/Screens/talk_人.png へ撮って終わる（人の置き場所と台詞の窓の確かめ。宝箱の ID も書ける）。
//   -EvsShotUnits=種類,種類 : -EvsAutoShot と一緒に使う。その敵を主人公の前へ出し、待機・攻撃・食らい・倒れるを Work/Screens/units_番号.png へ撮って終わる。
//   -EvsMeet=種類,種類 : 利用者が手で確かめるための起動（Tools/meet_monsters.bat）。題名を出さずに始め、その敵を主人公の前へ出す。全部倒すと、また出す。終了はしない。
//                  仲間は出さず、主人公は体力が減らない。記録はできない（遊んでいる記録を上書きしない）。
// -EvsBench と -EvsBenchWait は、画面が 1920×1080 でなければ測らずに閉じる（合否なし）。-RenderOffscreen では、-ResX・-ResY と一緒に -ForceRes が要る（手引き 16 の 4 節）。
// 画面を出さない実行（-RenderOffscreen）で、表示と速さの目安を確かめるために使う。
void AEvsGameMode::SetupAutoShot()
{
#if UE_BUILD_SHIPPING
	return;	// 出荷用の構成では、検証用の起動引数を受け付けない（DEC-268）
#else
	if (EvsBenchRun::StartWait(this))
	{
		return;
	}
	FString MeetUnits;
	if (FParse::Value(FCommandLine::Get(), TEXT("EvsMeet="), MeetUnits, false))
	{
		TArray<FString> Ids;
		MeetUnits.ParseIntoArray(Ids, TEXT(","));
		const TSharedRef<TArray<int32>> Alive = MakeShared<TArray<int32>>();
		FTimerHandle Handle;
		// 3 秒ごとに見て、出した敵が残っていなければ、また出す。
		GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [this, Ids, Alive]()
		{
			UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
			if (Units)
			{
				Units->SetUnitDamageTakenScale(Units->GetLeaderUnitId(), 0.f);	// ゆっくり見られるように、主人公は体力が減らない
			}
			const bool bAnyAlive = Units && Alive->ContainsByPredicate([Units](int32 UnitId)
			{
				float Hp = 0.f;
				float MaxHp = 0.f;
				return Units->GetUnitHealth(UnitId, Hp, MaxHp) && Hp > 0.f;
			});
			if (!bAnyAlive)
			{
				*Alive = SpawnAheadForCheck(Ids, 900.0);
				UE_LOG(LogEvsGame, Display, TEXT("検証用：確かめる敵を %d 体出しました"), Alive->Num());
			}
		}), 3.f, true);
	}
	const bool bBench = FParse::Param(FCommandLine::Get(), TEXT("EvsBench"));
	if (!bBench && !FParse::Param(FCommandLine::Get(), TEXT("EvsAutoShot")))
	{
		return;
	}
	if (bBench && EvsBenchRun::StartScene(this))
	{
		return;	// 場面を選んだ計測。引数の無い -EvsBench は、下のいままでの大きな戦闘のまま
	}
	const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Work") / TEXT("Screens"));
	const FString Prefix = bBench ? TEXT("bench") : TEXT("autoshot");
	FTimerManager& Timers = GetWorldTimerManager();
	FString ShotUnits;
	if (FParse::Value(FCommandLine::Get(), TEXT("EvsShotUnits="), ShotUnits, false))
	{
		TArray<FString> Ids;
		ShotUnits.ParseIntoArray(Ids, TEXT(","));
		constexpr double ShotTurnDeg = 90.0;
		const TSharedRef<TArray<int32>> Spawned = MakeShared<TArray<int32>>();
		auto At = [this, &Timers](float Seconds, TFunction<void()> Work)
		{
			FTimerHandle Handle;
			Timers.SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [Work]() { Work(); }), Seconds, false);
		};
		At(4.f, [this, Ids, Spawned]()
		{
			UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
			const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
			APlayerController* Player = GetWorld()->GetFirstPlayerController();
			if (!Units || !Master || !Player)
			{
				return;
			}
			Player->SetControlRotation(Player->GetControlRotation() + FRotator(0.0, ShotTurnDeg, 0.0));	// 始めの向きには屋台があり、敵が隠れる
			const FVector Forward = FRotator(0.0, Player->GetControlRotation().Yaw, 0.0).Vector();
			const FVector Right(-Forward.Y, Forward.X, 0.0);
			// 主人公の背中に隠れないよう、斜め横から撮る。
			// 小さい敵だけのときは、近くから撮る。
			double Tallest = 0.0;
			for (const FString& Id : Ids)
			{
				if (const FEvsUnitTypeDef* Type = Master->Get().FindUnitType(FName(*Id)))
				{
					Tallest = FMath::Max(Tallest, static_cast<double>(Type->VisualModelHeightM * Type->VisualScale));
				}
			}
			const double Near = Tallest > 0.0 && Tallest < 1.3 ? 0.55 : 1.0;
			FVector Aim = Units->GetLeaderLocation() + Forward * 260.0 + FVector(0.0, 0.0, 120.0 * Near);
			FVector Eye = Aim + (Forward * -520.0 - Right * 330.0 + FVector(0.0, 0.0, 210.0)) * Near;
			if (Tallest > 5.0)
			{
				// 中ボス（DEC-423）は、体の全部と主人公が入る所まで下がって撮る。
				const double TallCm = Tallest * 100.0;
				Aim = Units->GetLeaderLocation() + Forward * 700.0 + FVector(0.0, 0.0, TallCm * 0.42);
				Eye = Units->GetLeaderLocation() - Forward * TallCm * 0.8 - Right * TallCm * 0.55 + FVector(0.0, 0.0, TallCm * 0.3);
				if (const UEvsGroundSubsystem* Ground = GetWorld()->GetSubsystem<UEvsGroundSubsystem>())
				{
					Eye.Z = FMath::Max(Eye.Z, Ground->GetGroundZ(Eye.X, Eye.Y) + 200.0);
				}
			}
			if (ACameraActor* Camera = GetWorld()->SpawnActor<ACameraActor>(Eye, (Aim - Eye).Rotation()))
			{
				Player->SetViewTarget(Camera);
			}
			*Spawned = SpawnAheadForCheck(Ids, 550.0);
		});
		const float ShotAt[] = { 4.4f, 5.4f, 6.f, 6.6f, 7.1f, 7.8f, 8.4f };
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(ShotAt); ++Index)
		{
			At(ShotAt[Index], [Dir, Index]() { FScreenshotRequest::RequestScreenshot(Dir / FString::Printf(TEXT("units_%d.png"), Index + 1), false, false); });
		}
		auto HitAll = [this, Spawned](float Damage)
		{
			UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
			for (const int32 UnitId : *Spawned)
			{
				FEvsDamageRequest Hit;
				if (Units && Units->GetUnitEntityHandle(UnitId, Hit.Target))
				{
					Hit.Input.Attack = Damage;
					Hit.bFixedDamage = true;
					Units->DamageRequests.Add(Hit);
				}
			}
		};
		At(7.f, [HitAll]() { HitAll(1.f); });
		At(7.4f, [HitAll]() { HitAll(1.0e7f); });
		At(9.5f, []() { FPlatformMisc::RequestExit(false); });
		return;
	}
	FString ShotTalk;
	if (FParse::Value(FCommandLine::Get(), TEXT("EvsShotTalk="), ShotTalk, false))
	{
		TArray<FString> Ids;
		ShotTalk.ParseIntoArray(Ids, TEXT(","));
		constexpr float FirstSeconds = 8.f;
		constexpr float EachSeconds = 6.f;
		auto At = [this, &Timers](float Seconds, TFunction<void()> Work)
		{
			FTimerHandle Handle;
			Timers.SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [Work]() { Work(); }), Seconds, false);
		};
		for (int32 Index = 0; Index < Ids.Num(); ++Index)
		{
			const FString Id = Ids[Index];
			const float Base = FirstSeconds + EachSeconds * Index;
			At(Base, [this, Id]()
			{
				const AEvsTalker* Who = FindTalker(FName(*Id));
				const TObjectPtr<AEvsChest>* Chest = Chests.FindByPredicate([&Id](const AEvsChest* C) { return C && C->GetChestId() == FName(*Id); });
				const UEvsGroundSubsystem* Ground = GetWorld()->GetSubsystem<UEvsGroundSubsystem>();
				if (!Who && !Chest)
				{
					UE_LOG(LogEvsGame, Warning, TEXT("検証用：話せる人・宝箱 %s がいない"), *Id);
					return;
				}
				const FVector At = Who ? Who->GetActorLocation() : (*Chest)->GetActorLocation();
				UE_LOG(LogEvsGame, Display, TEXT("検証用：%s は %s（いる %d）"), *Id, *At.ToString(), !Who || Who->IsPresent() ? 1 : 0);
				for (TActorIterator<AEvsPlayerCharacter> It(GetWorld()); It; ++It)
				{
					FVector Location = At + FVector(-180.0, 0.0, 0.0);
					Location.Z = (Ground ? Ground->GetGroundZ(Location.X, Location.Y) : At.Z) + It->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 20.0;
					It->SetActorLocation(Location, false, nullptr, ETeleportType::TeleportPhysics);
					if (AController* PlayerController = It->GetController())
					{
						PlayerController->SetControlRotation(FRotator(-18.0, 25.0, 0.0));
					}
				}
			});
			At(Base + 2.f, [this, Id]()
			{
				FString Speaker, Line;
				const bool bTalked = Talk(FName(*Id), Speaker, Line);
				UE_LOG(LogEvsGame, Display, TEXT("検証用：%s に話しかけた（%d）%s「%s」"), *Id, bTalked ? 1 : 0, *Speaker, *Line);
			});
			At(Base + 5.f, [Dir, Id]() { FScreenshotRequest::RequestScreenshot(Dir / FString::Printf(TEXT("talk_%s.png"), *Id), true, false); });
		}
		At(FirstSeconds + EachSeconds * Ids.Num() + 1.f, []() { FPlatformMisc::RequestExit(false); });
		return;
	}
	// タイマーごとに別の管理用の変数を使う（同じ変数を使い回すと、前のタイマーが取り消される）。
	FTimerHandle FirstShotHandle;
	FTimerHandle MoveHandle;
	FTimerHandle MeasureStartHandle;
	FTimerHandle SecondShotHandle;

	Timers.SetTimer(FirstShotHandle, FTimerDelegate::CreateWeakLambda(this, [Dir, Prefix]()
	{
		FScreenshotRequest::RequestScreenshot(Dir / (Prefix + TEXT("_1.png")), true, false);
	}), 8.f, false);

	if (bBench)
	{
		Timers.SetTimer(MoveHandle, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			const bool bGpuCapture = EvsBenchRun::IsGpuCaptureRequested();
			if (!EvsBenchRun::StopIfScreenDiffers(EvsBenchRun::OutputPath(EvsBenchPlan::ResultFile(TEXT("perf"), bGpuCapture))))
			{
				SpawnBenchArmies(100, 200);
				return;
			}
			float Minutes = 0.f;
			if (!bGpuCapture && FParse::Value(FCommandLine::Get(), TEXT("EvsMemMinutes="), Minutes) && Minutes > 0.f)
			{
				// メモリも測らずに終わる。前の回の合否を、今回の物と取り違えないように消す。
				IFileManager::Get().Delete(*EvsBenchRun::OutputPath(TEXT("bench_memory_latest.json")), false, true, true);
			}
		}), 3.f, false);
	}
	else
	{
		Timers.SetTimer(MoveHandle, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			// 主人公を最初の敵の群れの手前へ移し、号令を「攻撃」にする。
			const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
			UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
			const UEvsGroundSubsystem* Ground = GetWorld()->GetSubsystem<UEvsGroundSubsystem>();
			if (!Master || !Units || Master->Get().Scenario.EnemyGroups.Num() == 0)
			{
				return;
			}
			const FEvsEnemyGroupDef& Group = Master->Get().Scenario.EnemyGroups[0];
			for (TActorIterator<AEvsPlayerCharacter> It(GetWorld()); It; ++It)
			{
				FVector Location((ScenarioOrigin.X + Group.Center.X - 22.0) * 100.0, (ScenarioOrigin.Y + Group.Center.Y) * 100.0, 0.0);
				Location.Z = (Ground ? Ground->GetGroundZ(Location.X, Location.Y) : 0.0) + It->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 20.0;
				It->SetActorLocation(Location, false, nullptr, ETeleportType::TeleportPhysics);
				if (AController* PlayerController = It->GetController())
				{
					PlayerController->SetControlRotation(FRotator(-30.0, 0.0, 0.0));
				}
			}
			Units->SetPartyOrder(EEvsPartyOrder::Attack);
		}), 10.f, false);
	}

	// 12 秒から 20 秒までの平均の速さを測る。
	struct FMeasure
	{
		double StartSeconds = 0.0;
		uint64 StartFrame = 0;
	};
	const TSharedRef<FMeasure> Measure = MakeShared<FMeasure>();
	// 描画込みのコマの時間（DEC-348(8)）。記録している間だけ、毎コマ時刻を渡す。
	const TSharedRef<FEvsFrameTimeRecorder> Recorder = MakeShared<FEvsFrameTimeRecorder>();
	Timers.SetTimer(MeasureStartHandle, FTimerDelegate::CreateWeakLambda(this, [Measure, Recorder, bBench]()
	{
		Measure->StartSeconds = FPlatformTime::Seconds();
		Measure->StartFrame = GFrameCounter;
		if (bBench)
		{
			constexpr int32 MaxFrames = 20000;	// 8 秒に十分な余裕
			Recorder->Start(MaxFrames);
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Recorder](float)
			{
				Recorder->OnFrame(FPlatformTime::Seconds());
				return Recorder->IsRecording();
			}));
			EvsBenchRun::BeginGpuCapture();
		}
	}), 12.f, false);

	const TSharedRef<bool> bMeasured = MakeShared<bool>(false);
	Timers.SetTimer(SecondShotHandle, FTimerDelegate::CreateWeakLambda(this, [this, Dir, Prefix, Measure, Recorder, bBench, bMeasured]()
	{
		Recorder->Stop();	// 画面の保存の重さを入れないよう、先に止める
		EvsBenchRun::EndGpuCapture();
		const bool bGpuCapture = EvsBenchRun::IsGpuCaptureRequested();
		const double Elapsed = FPlatformTime::Seconds() - Measure->StartSeconds;
		const uint64 Frames = GFrameCounter - Measure->StartFrame;
		const double Fps = Elapsed > 0.0 ? Frames / Elapsed : 0.0;
		const UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
		const int32 Allies = Units ? Units->GetAliveCount(EEvsTeam::Ally) : 0;
		const int32 Enemies = Units ? Units->GetAliveCount(EEvsTeam::Enemy) : 0;
		const double ProcessorMs = Units ? Units->Stats.GetAverageMs() : 0.0;
		UE_LOG(LogEvsGame, Display, TEXT("検証用：12〜20 秒の平均 %.1f fps（%llu フレーム / %.2f 秒）。味方 %d・敵 %d。人物の処理 平均 %.3f ms。画面を出さない実行での参考値"),
			Fps, Frames, Elapsed, Allies, Enemies, ProcessorMs);
		const FString Report = FString::Printf(
			TEXT("{\n  \"mode\": \"%s\",\n  \"averageFps\": %.2f,\n  \"frames\": %llu,\n  \"seconds\": %.3f,\n  \"alliesAlive\": %d,\n  \"enemiesAlive\": %d,\n  \"processorAvgMs\": %.4f,\n")
			TEXT("  \"note\": \"画面を出さない実行（-RenderOffscreen）での参考値。正式な確認は、利用者が窓で実行して行う\"\n}\n"),
			bBench ? TEXT("bench100v200") : TEXT("autoshot"), Fps, Frames, Elapsed, Allies, Enemies, ProcessorMs);
		if (!bGpuCapture)
		{
			FFileHelper::SaveStringToFile(Report, *(FPaths::ProjectDir() / TEXT("Work") / TEXT("CombatProto") / (bBench ? TEXT("bench_latest.json") : TEXT("autoshot_latest.json"))),
				FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		}
		if (bBench)
		{
			WriteBenchFrameTimes(*Recorder, Allies, Enemies);
		}
		if (!bGpuCapture)	// GPU の記録は止めた後も 1 コマ続くので、画面の保存を混ぜない
		{
			FScreenshotRequest::RequestScreenshot(Dir / (Prefix + TEXT("_2.png")), true, false);
		}
		*bMeasured = true;
	}), 20.f, false);

	// 終了だけは、ゲームの時間ではなく実時間で数える。途中で主人公が倒れてゲームオーバーになると
	// ゲームが一時停止し、ゲームの時間のタイマーが止まって、いつまでも終わらなくなるため（DEC-180）。
	// 起動直後の長いコマでは、ゲームの時間が実時間より遅れる。測り終える前に閉じないよう、測り終わるまで GraceSec だけ待つ。
	float MemoryMinutes = 0.f;
	if (bBench && !EvsBenchRun::IsGpuCaptureRequested())	// GPU の記録の分が混ざるので、一緒には測らない
	{
		FParse::Value(FCommandLine::Get(), TEXT("EvsMemMinutes="), MemoryMinutes);
	}
	const double BeginAt = FPlatformTime::Seconds();
	const double ExitAt = BeginAt + 24.0 + FMath::Max(0.f, MemoryMinutes) * 60.0;
	const TSharedRef<TArray<FEvsMemorySample>> MemorySamples = MakeShared<TArray<FEvsMemorySample>>();
	if (MemoryMinutes > 0.f)
	{
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([MemorySamples, BeginAt](float)
		{
			MemorySamples->Add(EvsBenchRun::TakeMemorySample(BeginAt));
			return true;
		}), static_cast<float>(EvsPerf::MemorySampleIntervalSec));
	}
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([ExitAt, MemorySamples, bMeasured](float)
	{
		constexpr double GraceSec = 60.0;
		const double Now = FPlatformTime::Seconds();
		if (Now < ExitAt || ((!*bMeasured || !EvsBenchRun::IsGpuCaptureDone()) && Now < ExitAt + GraceSec))
		{
			return true;
		}
		if (MemorySamples->Num() > 0)
		{
			WriteBenchMemory(*MemorySamples);
		}
		FPlatformMisc::RequestExit(false);
		return false;
	}));
#endif	// UE_BUILD_SHIPPING
}

// 【検証用】味方と敵を、主人公の前へ向かい合わせに出す（速さの目安を測るため）。名簿には載らない。
void AEvsGameMode::SpawnBenchArmies(int32 AllyCount, int32 EnemyCount)
{
	UWorld* World = GetWorld();
	UEvsUnitSubsystem* Units = World->GetSubsystem<UEvsUnitSubsystem>();
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const UEvsGroundSubsystem* Ground = World->GetSubsystem<UEvsGroundSubsystem>();
	if (!Units || !Master)
	{
		return;
	}
	int32 AllyTypeIndex = INDEX_NONE;
	int32 EnemyTypeIndex = INDEX_NONE;
	const FEvsUnitTypeDef* AllyType = Master->Get().FindUnitType(TEXT("ally_fighter"), &AllyTypeIndex);
	const FEvsUnitTypeDef* EnemyType = Master->Get().FindUnitType(TEXT("enemy_grunt"), &EnemyTypeIndex);
	if (!AllyType || !EnemyType)
	{
		return;
	}
	const FVector Origin = Units->GetLeaderLocation();
	auto SpawnBlock = [&](const FEvsUnitTypeDef& Type, int32 TypeIndex, EEvsTeam Team, int32 Count, double OffsetXCm)
	{
		const int32 BehaviorIndex = FindBehaviorIndex(Type.Behavior);
		const int32 PerRow = 25;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			FEvsUnitSpawnParams Params = EvsGameplay::MakeSpawnParams(Type, TypeIndex, 1, BehaviorIndex);
			Params.Team = Team;
			// 計測の間に人数が減らないよう、体力を 20 倍にする（300 人が戦い続ける状態で測るため）。
			Params.MaxHp *= 20.f;
			const double Depth = (Index / PerRow) * 150.0 * (OffsetXCm >= 0.0 ? 1.0 : -1.0);
			Params.Location = FVector(Origin.X + OffsetXCm + Depth, Origin.Y + ((Index % PerRow) - PerRow * 0.5) * 150.0, 0.0);
			Params.Location.Z = (Ground && Ground->HasTerrain()) ? Ground->GetGroundZ(Params.Location.X, Params.Location.Y) : 0.0;
			Units->SpawnUnit(Params);
		}
	};
	SpawnBlock(*AllyType, AllyTypeIndex, EEvsTeam::Ally, AllyCount, 800.0);
	SpawnBlock(*EnemyType, EnemyTypeIndex, EEvsTeam::Enemy, EnemyCount, 2600.0);
	Units->SetPartyOrder(EEvsPartyOrder::Attack);
	Units->Stats.Reset();
}
