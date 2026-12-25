#include "EvsBenchRun.h"

#if !UE_BUILD_SHIPPING

#include "EvsBenchPlan.h"
#include "EvsGameFrameworkInternal.h"
#include "Async/TaskGraphInterfaces.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/Engine.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMemory.h"
#include "HAL/PlatformProperties.h"
#include "ProfilingDebugging/CsvProfiler.h"
#include "RHI.h"
#include "RHIStats.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

// 無名の名前空間は使わない（まとめて組み立てるとき、ほかの .cpp の同じ名前とぶつかるため）。
namespace EvsBenchRunInternal
{
	using namespace EvsBenchPlan;

	// 町の固定の視点：サイナス城下の広場から城の方【仮】（広場 (-1036, -2807)m から見て、城は (-1031, -2893)m）。
	const TCHAR* const TownId = TEXT("TWN-000801");
	const FRotator TownView(-8.0, -87.0, 0.0);
	constexpr double WalkViewPitch = -12.0;
	constexpr double ArriveCm = 60.0;
	constexpr double BootTimeoutSeconds = 300.0;	// 起動の直後は、素材の準備で長いコマが続く

	// 計測の起動に共通の補助。
	class FRunnerBase
	{
	public:
		explicit FRunnerBase(AEvsGameMode* InMode) : Mode(InMode), World(InMode->GetWorld()) {}
		virtual ~FRunnerBase() = default;

	protected:
		template <typename T> T* GameSub() const { return Mode.IsValid() ? EvsGameInternal::GetGameSubsystem<T>(Mode.Get()) : nullptr; }
		template <typename T> T* WorldSub() const { return World.IsValid() ? World->GetSubsystem<T>() : nullptr; }
		AEvsPlayerController* PC() const { return World.IsValid() ? Cast<AEvsPlayerController>(World->GetFirstPlayerController()) : nullptr; }
		AEvsPlayerCharacter* Hero() const { return PC() ? Cast<AEvsPlayerCharacter>(PC()->GetPawn()) : nullptr; }
		FVector2D HeroPos() const { return Hero() ? FVector2D(Hero()->GetActorLocation()) : FVector2D::ZeroVector; }
		bool IsPaused() const { return World.IsValid() && World->IsPaused(); }

		// 主人公を地面の上へ移し、視点を向ける。移せなければ false。
		bool PutHero(const FVector2D& AtCm, const FRotator& View) const
		{
			AEvsPlayerCharacter* H = Hero();
			const UEvsGroundSubsystem* Ground = WorldSub<UEvsGroundSubsystem>();
			if (!H || !Ground || !Ground->HasTerrain())
			{
				return false;
			}
			const FVector Location(AtCm.X, AtCm.Y, Ground->GetGroundZ(AtCm.X, AtCm.Y) + H->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 20.0);
			H->SetActorLocation(Location, false, nullptr, ETeleportType::TeleportPhysics);
			PC()->SetControlRotation(View);
			return true;
		}

		// 主人公が倒れてゲームオーバーになると計測が止まるので、受ける被害を 0 にする。読み込みで人物を出し直した後は、もう一度呼ぶ。
		void ProtectHero() const
		{
			if (UEvsUnitSubsystem* Units = WorldSub<UEvsUnitSubsystem>())
			{
				Units->SetUnitDamageTakenScale(Units->GetLeaderUnitId(), 0.f);
			}
		}

		// 町の広場の、降りられる所（cm）。
		bool FindTownCm(FVector2D& OutCm) const
		{
			const EvsTravel::FTownSite* Town = Mode.IsValid()
				? Mode->GetTravelTowns().FindByPredicate([](const EvsTravel::FTownSite& T) { return T.Id == FName(TownId); }) : nullptr;
			if (Town)
			{
				OutCm = Mode->GetLandingM(*Town) * 100.0;
			}
			return Town != nullptr;
		}

		// 役割と種類を混ぜた味方と敵を、主人公の前へ向かい合わせに出す（名簿には載らない）。出した単位の番号を返す。
		TArray<int32> SpawnMixed(int32 AllyCount, int32 EnemyCount, float HpScale, int32& OutAllies, int32& OutEnemies) const
		{
			TArray<int32> Spawned;
			OutAllies = 0;
			OutEnemies = 0;
			UEvsUnitSubsystem* Units = WorldSub<UEvsUnitSubsystem>();
			const UEvsMasterDataSubsystem* Master = GameSub<UEvsMasterDataSubsystem>();
			const UEvsGroundSubsystem* Ground = WorldSub<UEvsGroundSubsystem>();
			if (!Units || !Master || !Master->IsLoaded())
			{
				return Spawned;
			}
			const FVector Origin = Units->GetLeaderLocation();
			// 並べ方は、いままでの大きな戦闘（AEvsGameMode::SpawnBenchArmies）と同じ：25 人ずつの列、味方は 8m 先、敵は 26m 先から。
			auto SpawnSide = [&](EEvsTeam Team, int32 Count, double AheadCm, int32& OutCount)
			{
				constexpr int32 PerRow = 25;
				constexpr double GapCm = 150.0;
				for (int32 Index = 0; Index < Count; ++Index)
				{
					int32 TypeIndex = INDEX_NONE;
					const FName TypeId = Team == EEvsTeam::Ally ? AllyTypeAt(Index) : EnemyTypeAt(Index);
					const FEvsUnitTypeDef* Type = Master->Get().FindUnitType(TypeId, &TypeIndex);
					if (!Type)
					{
						UE_LOG(LogEvsGame, Error, TEXT("計測：人物の種類 %s がない"), *TypeId.ToString());
						continue;
					}
					FEvsUnitSpawnParams Params = EvsGameplay::MakeSpawnParams(*Type, TypeIndex, 1, Mode->FindBehaviorIndex(Type->Behavior));
					Params.Team = Team;
					Params.MaxHp *= HpScale;
					Params.Location = FVector(Origin.X + AheadCm + (Index / PerRow) * GapCm, Origin.Y + ((Index % PerRow) - (PerRow - 1) * 0.5) * GapCm, 0.0);
					Params.Location.Z = Ground && Ground->HasTerrain() ? Ground->GetGroundZ(Params.Location.X, Params.Location.Y) : Origin.Z;
					Spawned.Add(Units->SpawnUnit(Params));
					++OutCount;
				}
			};
			SpawnSide(EEvsTeam::Ally, AllyCount, 800.0, OutAllies);
			SpawnSide(EEvsTeam::Enemy, EnemyCount, 2600.0, OutEnemies);
			Units->SetPartyOrder(EEvsPartyOrder::Attack);
			Units->Stats.Reset();
			return Spawned;
		}

		// 計測用の枠（bench_）の記録を消す。
		static void DeleteSlots()
		{
			for (int32 Index = 0; Index < EvsSave::SlotCount; ++Index)
			{
				IFileManager::Get().Delete(*UEvsSaveSubsystem::GetSlotPath(UEvsSaveSubsystem::SlotName(Index)), false, true, true);
			}
		}

		// 歩いている間に人へぶつかって開いた窓と映像を閉じ、遊ぶ画面へ戻す。戻れなければ false。
		bool CloseWindows() const
		{
			UEvsScreenFlowSubsystem* Flow = WorldSub<UEvsScreenFlowSubsystem>();
			if (!Flow)
			{
				return false;
			}
			if (Mode->IsCinematicPlaying())
			{
				Mode->SkipScript();
			}
			if (Mode->IsDialogueOpen())
			{
				Mode->CloseDialogue();
			}
			switch (NextRestore(Flow->GetState().Screen))
			{
			case ERestore::CloseShop: Flow->CloseShop(); break;
			case ERestore::CloseGuildMenu: Flow->CloseGuildMenu(); break;
			case ERestore::CloseQuestOffer: Flow->CloseQuestOffer(); break;
			case ERestore::CloseSaveSlots: Flow->CloseSaveSlots(); break;
			default: break;
			}
			return Flow->GetState().Screen == EEvsScreen::Playing;
		}

		int32 AliveCount(EEvsTeam Team) const
		{
			const UEvsUnitSubsystem* Units = WorldSub<UEvsUnitSubsystem>();
			return Units ? Units->GetAliveCount(Team) : 0;
		}

		TWeakObjectPtr<AEvsGameMode> Mode;
		TWeakObjectPtr<UWorld> World;
	};

	// ---------------- 場面の計測と、30 分の周 ----------------

	class FSceneRunner : public FRunnerBase, public TSharedFromThis<FSceneRunner>
	{
	public:
		FSceneRunner(AEvsGameMode* InMode, const FOptions& InOptions) : FRunnerBase(InMode), Options(InOptions), Name(SceneName(InOptions)) {}

		void Run()
		{
			RunStart = FPlatformTime::Seconds();
			// 前の回の結果が残っていると、途中で落ちたときに今回の物と取り違えるので、先に消す。
			for (const FString& File : { LatestPath(), MinutePath() })
			{
				IFileManager::Get().Delete(*File, false, true, true);
			}
			const TSharedRef<FSceneRunner> Self = AsShared();
			FTSTicker::GetCoreTicker().AddTicker(TEXT("EvsBenchScene"), 0.f, [Self](float DeltaSec) { return Self->Tick(DeltaSec); });
		}

	private:
		enum class EStage : uint8 { Boot, Settle, Measure, WriteGpu, Round };

		FString LatestPath() const { return EvsBenchRun::OutputPath(ResultFile(Name, EvsBenchRun::IsGpuCaptureRequested())); }
		FString MinutePath() const { return EvsBenchRun::OutputPath(FString::Printf(TEXT("bench_%s_minutes.jsonl"), *Name)); }

		bool Tick(float DeltaSec)
		{
			const double Now = FPlatformTime::Seconds();
			if (!Mode.IsValid() || !World.IsValid())
			{
				return Fail(TEXT("ワールドが無くなった"));
			}
			// 待つ長さは、1 コマで進む量に上限を付けて数える。起動の直後の長いコマで、待ちが一度に済んでしまわないように。
			Waited += FMath::Min(static_cast<double>(DeltaSec), 0.1);
			switch (Stage)
			{
			case EStage::Boot:
				if (Waited < 3.0 || !Hero())
				{
					return Now - RunStart < BootTimeoutSeconds ? true : Fail(TEXT("主人公が出ない"));
				}
				if (EvsBenchRun::StopIfScreenDiffers(LatestPath()))
				{
					return false;
				}
				CloseWindows();
				ProtectHero();
				if (Options.Scene == EScene::Round)
				{
					BeginRound(Now);
					return true;
				}
				if (!BuildScene())
				{
					return Fail(TEXT("場面を作れない（世界 W1 のレベルか、町・人物のデータが無い）"));
				}
				Stage = EStage::Settle;
				Waited = 0.0;
				return true;
			case EStage::Settle:
				CloseWindows();	// 章の始めの場面などが開いていれば、測る前に閉じる
				StepWalk();
				if (Waited >= SettleSeconds)
				{
					Stage = EStage::Measure;
					MeasureStart = Now;
					MeasureStartPos = HeroPos();
					LastPos = MeasureStartPos;
					FarPointVisits = 0;
					constexpr int32 MaxFrames = 200000;	// 60 秒に十分な余裕（1 秒 3000 コマ）
					Recorder.Start(MaxFrames);
					Recorder.OnFrame(Now);
					EvsBenchRun::BeginGpuCapture();
				}
				return true;
			case EStage::Measure:
				return TickMeasure(Now);
			case EStage::WriteGpu:
			{
				constexpr double WriteTimeoutSeconds = 60.0;
				if (EvsBenchRun::IsGpuCaptureDone())
				{
					FPlatformMisc::RequestExitWithStatus(false, 0);
					return false;
				}
				return Now - WriteStart < WriteTimeoutSeconds ? true : Fail(TEXT("GPU の記録を書き終わらない"));
			}
			default:
				return TickRound(Now);
			}
		}

		bool BuildScene()
		{
			switch (Options.Scene)
			{
			case EScene::Walk:
				return BeginWalk();
			case EScene::Town:
			{
				FVector2D At;
				return FindTownCm(At) && PutHero(At, TownView);
			}
			case EScene::Battle:
			{
				int32 Allies = 0;
				int32 Enemies = 0;
				SplitPeople(Options.People, Allies, Enemies);
				// 計測の間に人数が減らないよう、体力を 20 倍にする（いままでの大きな戦闘と同じ）。
				SpawnMixed(Allies, Enemies, 20.f, SpawnedAllies, SpawnedEnemies);
				return SpawnedAllies == Allies && SpawnedEnemies == Enemies;
			}
			default:
				return false;
			}
		}

		// ---- 歩く ----

		bool BeginWalk()
		{
			const TArray<FVector2D>& Route = WalkRouteCm();
			const FVector2D Way = Route.Last() - Route[0];
			RouteIndex = 0;
			RouteDirection = 1;
			AdvanceRoute(Route.Num(), RouteIndex, RouteDirection);
			bWalking = PutHero(Route[0], FRotator(WalkViewPitch, FMath::RadiansToDegrees(FMath::Atan2(Way.Y, Way.X)), 0.0));
			return bWalking;
		}

		// 決めた点を順に歩く。戻りの端（林縁）へ着くたびに true。
		bool StepWalk()
		{
			AEvsPlayerCharacter* H = Hero();
			if (!bWalking || !H || IsPaused())
			{
				return false;
			}
			const TArray<FVector2D>& Route = WalkRouteCm();
			bool bBackAtStart = false;
			if (FVector2D::Distance(HeroPos(), Route[RouteIndex]) <= ArriveCm)
			{
				FarPointVisits += RouteIndex == Route.Num() - 1 ? 1 : 0;
				bBackAtStart = RouteIndex == 0;
				AdvanceRoute(Route.Num(), RouteIndex, RouteDirection);
			}
			H->MoveWorld((Route[RouteIndex] - HeroPos()).GetSafeNormal());
			return bBackAtStart;
		}

		// ---- 1 分の計測 ----

		bool TickMeasure(double Now)
		{
			Recorder.OnFrame(Now);
			PausedFrames += IsPaused() ? 1 : 0;
			StepWalk();
			WalkedCm += FVector2D::Distance(HeroPos(), LastPos);
			LastPos = HeroPos();
			const double Measured = Now - MeasureStart;
			FString StopReason;
			const int32 Frames = Recorder.GetSeries().Num();
			const bool bStop = Options.Scene == EScene::Battle && Frames > 0 && ShouldStopBattle(Measured, Measured * 1000.0 / Frames, StopReason);
			if (Measured < MeasureSeconds && !bStop)
			{
				return true;
			}
			Recorder.Stop();
			EvsBenchRun::EndGpuCapture();
			return FinishMeasure(Measured, StopReason);
		}

		bool FinishMeasure(double Measured, const FString& StopReason)
		{
			FEvsPerfCondition Condition;
			EvsPerf::FillEnvironment(Condition);
			Condition.Scene = Name;
			Condition.Allies = SpawnedAllies;	// 出した人数。生き残りの数は回ごとに違うので、条件には入れない
			Condition.Enemies = SpawnedEnemies;
			Condition.bVisuals = true;
			Condition.Note = FString::Printf(TEXT("描画を含む 1 コマの実時間。場面を作ってから %.0f 秒待ち、%.1f 秒測った。画面を出さない実行。測る間は画像を撮らない"), SettleSeconds, Measured);
			const FEvsPerfRecord Record = FEvsPerfRecord::FromFrameTimes(Recorder.GetSeries(), Recorder.IsTruncated(), Condition, {}, LongFrameMsFor(Options.Scene));
			TSharedPtr<FJsonObject> Object;
			const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Record.ToJson(false));
			if (!FJsonSerializer::Deserialize(Reader, Object) || !Object.IsValid())
			{
				return Fail(TEXT("記録を作れない"));
			}
			// 決めたとおりの場面を測れていないときは、合否を付けない。
			FEvsPerfCriteria Criteria;
			FString WhyNot;
			if (!EvsPerf::IsJudgeable(Condition) || Record.TotalSummary.IncludedFrames == 0) { WhyNot = TEXT("描画なし、またはコマが無い"); }
			else if (!TargetFor(Options.Scene, Options.People, Criteria)) { WhyNot = TEXT("この場面の目標は決まっていない（測るだけ）"); }
			else if (PausedFrames > 0) { WhyNot = TEXT("途中でゲームが止まった"); }
			else if (Recorder.IsTruncated()) { WhyNot = TEXT("コマの列が長すぎて途中で切れた"); }
			else if (Options.Scene == EScene::Walk && FarPointVisits == 0) { WhyNot = TEXT("川底まで歩けていない"); }
			else if (Options.Scene == EScene::Town && FVector2D::Distance(HeroPos(), MeasureStartPos) > 100.0) { WhyNot = TEXT("固定の視点が動いた"); }
			const bool bGpuCapture = EvsBenchRun::IsGpuCaptureRequested();
			if (bGpuCapture && WhyNot.IsEmpty())
			{
				WhyNot = EvsBenchRun::GpuNotJudgedReason;
			}
			const bool bJudged = WhyNot.IsEmpty();
			Object->SetBoolField(TEXT("judged"), bJudged);
			Object->SetStringField(TEXT("verdict"), bJudged ? EvsPerf::VerdictName(EvsPerf::Judge(Record.TotalSummary, Criteria)) : TEXT("not_judged"));
			Object->SetStringField(TEXT("whyNotJudged"), WhyNot);
			Object->SetStringField(TEXT("stoppedEarly"), StopReason);
			Object->SetNumberField(TEXT("measuredSeconds"), Measured);
			Object->SetNumberField(TEXT("walkedM"), WalkedCm / 100.0);
			Object->SetNumberField(TEXT("riverbedVisits"), FarPointVisits);
			Object->SetNumberField(TEXT("alliesAliveAtEnd"), AliveCount(EEvsTeam::Ally));
			Object->SetNumberField(TEXT("enemiesAliveAtEnd"), AliveCount(EEvsTeam::Enemy));
			EvsBenchRun::AddRunFields(Object.ToSharedRef(), SpawnedAllies, SpawnedEnemies);
			const FEvsMemorySample Memory = EvsBenchRun::TakeMemorySample(MeasureStart);
			Object->SetNumberField(TEXT("peakBytes"), static_cast<double>(FPlatformMemory::GetStats().PeakUsedPhysical));
			Object->SetNumberField(TEXT("gpuTextureBytes"), static_cast<double>(Memory.GpuTextureBytes));
			EvsBenchRun::WriteJson(Object.ToSharedRef(), LatestPath());
			int32 RunNumber = 0;
			if (!bGpuCapture && FParse::Value(FCommandLine::Get(), TEXT("EvsBenchRun="), RunNumber) && RunNumber > 0)
			{
				EvsBenchRun::WriteJson(Object.ToSharedRef(), EvsBenchRun::OutputPath(FString::Printf(TEXT("bench_perf_run%d.json"), RunNumber)));
			}
			UE_LOG(LogEvsGame, Display, TEXT("計測：%s 平均 %.2f ms・95%% 点 %.2f ms・%s %s"), *Name, Record.TotalSummary.MeanMs, Record.TotalSummary.P95Ms,
				*Object->GetStringField(TEXT("verdict")), *WhyNot);
			if (bGpuCapture)
			{
				Stage = EStage::WriteGpu;	// 記録を書き終わってから閉じる
				WriteStart = FPlatformTime::Seconds();
				return true;
			}
			FPlatformMisc::RequestExitWithStatus(false, 0);	// 測れたら 0。合否は Tools/bench_judge.py が 2 回分で決める
			return false;
		}

		// ---- 30 分の周（仕様書 20.02.03）----

		void BeginRound(double Now)
		{
			Stage = EStage::Round;
			MeasureStart = Now;
			DeleteSlots();
			EnterPhase(EPhase::Field, Now);
		}

		void SampleMemory(double Now)
		{
			if (Samples.Num() > 0 && Now - MeasureStart < Samples.Last().Seconds + EvsPerf::MemorySampleIntervalSec)
			{
				return;
			}
			const FEvsMemorySample Sample = EvsBenchRun::TakeMemorySample(MeasureStart);
			Samples.Add(Sample);
			LapPeakBytes = FMath::Max(LapPeakBytes, Sample.UsedPhysicalBytes);
			if (Sample.Seconds >= NextMinute * 60.0)
			{
				EvsBenchRun::AppendMinuteLine(MinutePath(), Mode.Get(), Sample, LapsDone + 1, PhaseName(Phase));
				NextMinute = FMath::FloorToInt32(Sample.Seconds / 60.0) + 1;
			}
		}

		bool TickRound(double Now)
		{
			SampleMemory(Now);
			const double InPhase = Now - PhaseStart;
			bool bDone = false;
			if (!PhaseError.IsEmpty() || !TickPhase(InPhase, bDone))
			{
				return FinishRound(FString::Printf(TEXT("%d 周目の「%s」：%s"), LapsDone + 1, PhaseName(Phase), PhaseError.IsEmpty() ? TEXT("続けられない") : *PhaseError));
			}
			if (!bDone)
			{
				return InPhase < PhaseTimeLimit(Phase) ? true
					: FinishRound(FString::Printf(TEXT("%d 周目の「%s」が %.0f 秒で終わらない"), LapsDone + 1, PhaseName(Phase), PhaseTimeLimit(Phase)));
			}
			bool bLapDone = false;
			const EPhase Next = NextPhase(Phase, bLapDone);
			if (bLapDone)
			{
				++LapsDone;
				// 毎周、同じ所（記録した所へ戻った直後）の量と、その周の最大を並べる（20.02.03 の受入条件）。
				const TSharedRef<FJsonObject> Lap = MakeShared<FJsonObject>();
				Lap->SetNumberField(TEXT("lap"), LapsDone);
				Lap->SetNumberField(TEXT("seconds"), Now - MeasureStart);
				Lap->SetNumberField(TEXT("peakBytes"), static_cast<double>(LapPeakBytes));
				Lap->SetNumberField(TEXT("returnBytes"), static_cast<double>(FPlatformMemory::GetStats().UsedPhysical));
				Lap->SetNumberField(TEXT("allies"), AliveCount(EEvsTeam::Ally));
				Lap->SetNumberField(TEXT("enemies"), AliveCount(EEvsTeam::Enemy));
				Laps.Add(MakeShared<FJsonValueObject>(Lap));
				LapPeakBytes = 0;
				if (!ShouldStartLap(Now - MeasureStart, Options.RoundMinutes * 60.0))
				{
					return FinishRound(FString());
				}
			}
			EnterPhase(Next, Now);
			return true;
		}

		// 段の始めの操作。できなければ PhaseError へ理由を入れる（次のコマで失敗になる）。
		void EnterPhase(EPhase InPhase, double Now)
		{
			Phase = InPhase;
			PhaseStart = Now;
			PhaseError.Reset();
			bWalking = false;
			UEvsScreenFlowSubsystem* Flow = WorldSub<UEvsScreenFlowSubsystem>();
			if (!CloseWindows())
			{
				PhaseError = TEXT("遊ぶ画面へ戻れない");
				return;
			}
			switch (Phase)
			{
			case EPhase::Field:
				PhaseError = BeginWalk() ? TEXT("") : TEXT("野外へ移れない");
				break;
			case EPhase::Town:
				PhaseError = FindTownCm(TownCm) && PutHero(TownCm, TownView) ? TEXT("") : TEXT("町へ移れない");
				break;
			case EPhase::Battle:
			{
				int32 Allies = 0;
				int32 Enemies = 0;
				SplitPeople(30, Allies, Enemies);
				int32 GotAllies = 0;
				int32 GotEnemies = 0;
				BattleUnits = SpawnMixed(Allies, Enemies, 1.f, GotAllies, GotEnemies);
				PhaseError = GotAllies == Allies && GotEnemies == Enemies ? TEXT("") : TEXT("戦う相手を出せない");
				break;
			}
			case EPhase::Menu:
				TabsTurned = 0;
				PhaseError = Flow && Flow->OpenMenu(EEvsMenuTab::Party) ? TEXT("") : TEXT("メニューが開かない");
				break;
			case EPhase::Save:
			{
				SavedPos = HeroPos();
				FString Message;
				PhaseError = Mode->SaveToSlotIndex(0, Message) ? FString() : Message;
				break;
			}
			case EPhase::Load:
			{
				// 遊ぶ人と同じ順：メニューから題名へ戻り、「つづきから」で枠を選ぶ。
				FString Message;
				const bool bTitle = Flow && Flow->OpenMenu(EEvsMenuTab::Settings) && Flow->ReturnToTitle() && Flow->ContinueGame(Message);
				if (bTitle)
				{
					Flow->SetSlotCursor(0);
				}
				PhaseError = bTitle && Mode->ConfirmSaveSlot(Message) ? FString() : TEXT("つづきから始められない：") + Message;
				break;
			}
			default:
				break;
			}
		}

		// 段を 1 コマ進める。終わったら bOutDone。続けられなければ PhaseError を入れて false。
		bool TickPhase(double InPhase, bool& bOutDone)
		{
			UEvsScreenFlowSubsystem* Flow = WorldSub<UEvsScreenFlowSubsystem>();
			if (!Flow)
			{
				return false;
			}
			switch (Phase)
			{
			case EPhase::Field:
				if (IsPaused())
				{
					CloseWindows();	// 章の場面が始まってゲームが止まったら、飛ばして歩き続ける
				}
				bOutDone = StepWalk();
				return true;
			case EPhase::Town:
				if (IsPaused())
				{
					CloseWindows();
				}
				// 広場の降りた所を中心に、3 秒ごとに向きを変えて歩く。
				if (AEvsPlayerCharacter* H = Hero())
				{
					const double Angle = UE_DOUBLE_HALF_PI * FMath::FloorToDouble(InPhase / 3.0);
					H->MoveWorld(FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)));
				}
				bOutDone = InPhase >= 12.0;
				return true;
			case EPhase::Battle:
			{
				UEvsUnitSubsystem* Units = WorldSub<UEvsUnitSubsystem>();
				const bool bFighting = Units && BattleUnits.ContainsByPredicate([Units](int32 Id)
				{
					float Hp = 0.f;
					float MaxHp = 0.f;
					return Units->GetUnitHealth(Id, Hp, MaxHp) && Hp > 0.f;
				});
				if (!bFighting || InPhase >= 40.0)
				{
					for (const int32 Id : BattleUnits)
					{
						if (Units)
						{
							Units->DespawnUnit(Id);
						}
					}
					BattleUnits.Reset();
					if (Units)
					{
						Units->SetPartyOrder(EEvsPartyOrder::Follow);
					}
					bOutDone = true;
				}
				return true;
			}
			case EPhase::Menu:
				if (TabsTurned < static_cast<int32>(EEvsMenuTab::Count))
				{
					if (InPhase >= 0.5 * (TabsTurned + 1))
					{
						Flow->CycleTab(1);
						++TabsTurned;
					}
					return true;
				}
				bOutDone = Flow->CloseMenu();
				return bOutDone;
			case EPhase::Save:
				bOutDone = InPhase >= 0.5;
				return true;
			case EPhase::Load:
				if (Flow->GetState().Screen == EEvsScreen::Playing && IsPaused() && !Flow->IsFading())
				{
					CloseWindows();
				}
				if (Flow->IsFading() || Flow->GetState().Screen != EEvsScreen::Playing || IsPaused())
				{
					return true;	// 読めなければ枠の画面のまま明けるので、時間切れで失敗になる
				}
				ProtectHero();
				if (FVector2D::Distance(HeroPos(), SavedPos) > 300.0)
				{
					PhaseError = TEXT("記録した所へ戻っていない");
					return false;
				}
				bOutDone = true;
				return true;
			default:
				return false;
			}
		}

		bool FinishRound(const FString& StopReason)
		{
			DeleteSlots();
			FEvsMemoryVerdict Verdict;
			const TSharedRef<FJsonObject> Object = EvsBenchRun::MakeMemoryJson(Samples, TEXT("野外・町・戦闘・メニュー・記録・読み込みを繰り返した。GPU はテクスチャの分だけ"), &Verdict);
			const EResult Result = JudgeRound(!StopReason.IsEmpty(), Verdict);
			Object->SetStringField(TEXT("verdict"), ResultName(Result));
			Object->SetStringField(TEXT("stopped"), StopReason);
			Object->SetNumberField(TEXT("requestedMinutes"), Options.RoundMinutes);
			Object->SetNumberField(TEXT("lapsDone"), LapsDone);
			Object->SetArrayField(TEXT("laps"), Laps);
			EvsBenchRun::AddRunFields(Object, 0, 0);
			EvsBenchRun::WriteJson(Object, LatestPath());
			UE_LOG(LogEvsGame, Display, TEXT("計測：30 分の周 %d 周・%s %s"), LapsDone, ResultName(Result), *StopReason);
			FPlatformMisc::RequestExitWithStatus(false, Result == EResult::Pass ? 0 : Result == EResult::Fail ? 1 : 2);
			return false;
		}

		bool Fail(const FString& Reason)
		{
			UE_LOG(LogEvsGame, Error, TEXT("計測：%s を測れない：%s"), *Name, *Reason);
			const TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
			Object->SetBoolField(TEXT("judged"), false);
			Object->SetStringField(TEXT("verdict"), TEXT("not_judged"));
			Object->SetStringField(TEXT("whyNotJudged"), Reason);
			EvsBenchRun::WriteJson(Object, LatestPath());
			FPlatformMisc::RequestExitWithStatus(false, 1);
			return false;
		}

		FOptions Options;
		FString Name;
		EStage Stage = EStage::Boot;
		double RunStart = 0.0;
		double Waited = 0.0;
		double MeasureStart = 0.0;
		double WriteStart = 0.0;
		FEvsFrameTimeRecorder Recorder;
		int32 SpawnedAllies = 0;
		int32 SpawnedEnemies = 0;
		int32 PausedFrames = 0;
		FVector2D MeasureStartPos = FVector2D::ZeroVector;
		FVector2D LastPos = FVector2D::ZeroVector;
		double WalkedCm = 0.0;
		bool bWalking = false;
		int32 RouteIndex = 0;
		int32 RouteDirection = 1;
		int32 FarPointVisits = 0;	// 川底まで着いた回数
		// 30 分の周
		EPhase Phase = EPhase::Field;
		double PhaseStart = 0.0;
		FString PhaseError;
		int32 LapsDone = 0;
		int32 NextMinute = 0;
		int32 TabsTurned = 0;
		uint64 LapPeakBytes = 0;
		FVector2D TownCm = FVector2D::ZeroVector;
		FVector2D SavedPos = FVector2D::ZeroVector;
		TArray<int32> BattleUnits;
		TArray<FEvsMemorySample> Samples;
		TArray<TSharedPtr<FJsonValue>> Laps;
	};

	// ---------------- 待ち時間（仕様書 20.06）----------------

	class FWaitRunner : public FRunnerBase, public TSharedFromThis<FWaitRunner>
	{
	public:
		explicit FWaitRunner(AEvsGameMode* InMode) : FRunnerBase(InMode) {}

		void Run()
		{
			RunStart = FPlatformTime::Seconds();
			DeleteSlots();
			const TSharedRef<FWaitRunner> Self = AsShared();
			FTSTicker::GetCoreTicker().AddTicker(TEXT("EvsBenchWait"), 0.f, [Self](float) { return Self->Tick(); });
		}

	private:
		enum class EStage : uint8 { Title, Rest, NewGame, Play, Load };

		// 移動の入力が効くか：遊ぶ画面で、暗転も止まりも無く、歩く入力が主人公の動きに届いている（壁ぎわでも分かるよう、位置でなく加速で見る）。
		bool HeroAcceptsMove() const
		{
			const UEvsScreenFlowSubsystem* Flow = WorldSub<UEvsScreenFlowSubsystem>();
			AEvsPlayerCharacter* H = Hero();
			if (!Flow || !H || Flow->GetState().Screen != EEvsScreen::Playing || !Flow->AllowsGameplayInput() || IsPaused() || PC()->IsMoveInputIgnored() || Mode->IsCinematicPlaying())
			{
				return false;
			}
			const bool bMoving = !H->GetCharacterMovement()->GetCurrentAcceleration().IsNearlyZero();
			H->MoveWorld(FVector2D(1.0, 0.0));
			return bMoving;
		}

		bool Tick()
		{
			const double Now = FPlatformTime::Seconds();
			UEvsScreenFlowSubsystem* Flow = WorldSub<UEvsScreenFlowSubsystem>();
			if (!Flow || !Mode.IsValid())
			{
				return Finish(TEXT("ワールドが無くなった"));
			}
			// 始まりの場面が流れると、終わるまで動けない。見る時間は読み込みの待ちではないので、飛ばして数えない。
			if (Stage != EStage::Title && Stage != EStage::Rest && !Flow->IsFading() && Mode->CanSkipScript() && Mode->SkipScript())
			{
				bSkippedScene = true;
			}
			constexpr double StageTimeoutSeconds = 300.0;	// 止まったままにしないための打ち切り。合否の目標ではない
			if (Now - (StageStart > 0.0 ? StageStart : RunStart) > StageTimeoutSeconds)
			{
				return Finish(TEXT("時間切れ"));
			}
			switch (Stage)
			{
			case EStage::Title:
				if (Flow->GetState().Screen == EEvsScreen::Title && !Flow->IsFading() && PC() && Hero())
				{
					BootSeconds = SecondsSinceLaunch();
					MemoryAtTitle = FPlatformMemory::GetStats().UsedPhysical;
					Enter(EStage::Rest);
				}
				return true;
			case EStage::Rest:
				// 題名の間も裏の読み込みが続く。人が題名を見て選ぶまでの間として 2 秒待つ【仮】。
				if (Now - StageStart >= 2.0)
				{
					if (const FString Problem = ScreenSizeProblem(EvsBenchRun::ScreenSize()); !Problem.IsEmpty())
					{
						BootSeconds = -1.0;	// 条件の違う値を残さない
						return Finish(Problem);
					}
					Enter(EStage::NewGame);
					PC()->StartNewFromTitle();
				}
				return true;
			case EStage::NewGame:
				if (HeroAcceptsMove())
				{
					NewGameSeconds = Now - StageStart;
					MemoryAfterNewGame = FPlatformMemory::GetStats().UsedPhysical;
					Enter(EStage::Play);
				}
				return true;
			case EStage::Play:
				if (Now - StageStart < 2.0)
				{
					return true;
				}
				return BeginLoad(*Flow);
			default:
				if (HeroAcceptsMove())
				{
					LoadSeconds = Now - StageStart;
					MemoryAfterLoad = FPlatformMemory::GetStats().UsedPhysical;
					return Finish(FString());
				}
				return true;
			}
		}

		// 第 1 章を少し進めた枠 1（20.06.03【仮】）を作り、題名へ戻って「つづきから」で選ぶ。
		bool BeginLoad(UEvsScreenFlowSubsystem& Flow)
		{
			if (UEvsProgressSubsystem* Progress = GameSub<UEvsProgressSubsystem>())
			{
				Progress->ChapterId = EvsChapter::FirstChapter;
				Progress->ChapterStep = 1;
			}
			FString Message;
			if (!Mode->SaveToSlotIndex(0, Message) || !Flow.OpenMenu(EEvsMenuTab::Settings) || !Flow.ReturnToTitle() || !Flow.ContinueGame(Message))
			{
				return Finish(TEXT("記録から始める準備ができない：") + Message);
			}
			Flow.SetSlotCursor(0);
			Enter(EStage::Load);
			if (!Mode->ConfirmSaveSlot(Message))
			{
				return Finish(TEXT("枠を選べない：") + Message);
			}
			return true;
		}

		void Enter(EStage InStage)
		{
			Stage = InStage;
			StageStart = FPlatformTime::Seconds();
		}

		// exe を起動した時刻は Tools/wait_times.py が -EvsBenchWaitFrom=（世界協定時の秒）で渡す。無ければ測れない（-1）。
		static double SecondsSinceLaunch()
		{
			double From = 0.0;
			if (!FParse::Value(FCommandLine::Get(), TEXT("EvsBenchWaitFrom="), From) || From <= 0.0)
			{
				return -1.0;
			}
			const double Seconds = FDateTime::UtcNow().ToUnixTimestampDecimal() - From;
			return Seconds >= 0.0 ? Seconds : -1.0;
		}

		bool Finish(const FString& Error)
		{
			DeleteSlots();
			FEvsPerfCondition Condition;
			EvsPerf::FillEnvironment(Condition);
			const TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
			Object->SetNumberField(TEXT("bootSeconds"), BootSeconds);
			Object->SetNumberField(TEXT("newGameSeconds"), NewGameSeconds);
			Object->SetNumberField(TEXT("loadSeconds"), LoadSeconds);
			Object->SetBoolField(TEXT("skippedScene"), bSkippedScene);
			// 題名・はじめから・読み込みの場面のメモリ（仕様書 20.02.01）。
			Object->SetNumberField(TEXT("bootBytes"), static_cast<double>(MemoryAtTitle));
			Object->SetNumberField(TEXT("newGameBytes"), static_cast<double>(MemoryAfterNewGame));
			Object->SetNumberField(TEXT("loadBytes"), static_cast<double>(MemoryAfterLoad));
			Object->SetNumberField(TEXT("peakBytes"), static_cast<double>(FPlatformMemory::GetStats().PeakUsedPhysical));
			Object->SetStringField(TEXT("error"), Error);
			Object->SetBoolField(TEXT("rendering"), Condition.bRendering);
			Object->SetBoolField(TEXT("cooked"), FPlatformProperties::RequiresCookedData());	// false はエディターの exe での値（書き出した物より遅い）
			Object->SetStringField(TEXT("build"), Condition.Build);
			Object->SetStringField(TEXT("engine"), Condition.Engine);
			Object->SetStringField(TEXT("cpu"), Condition.Cpu);
			Object->SetStringField(TEXT("gpu"), Condition.Gpu);
			EvsBenchRun::AddRunFields(Object, 0, 0);
			int32 RunNumber = 0;
			FParse::Value(FCommandLine::Get(), TEXT("EvsBenchRun="), RunNumber);
			if (RunNumber >= 1 && RunNumber <= EvsPerf::WaitRuns)
			{
				EvsBenchRun::WriteJson(Object, RunPath(RunNumber));
				TArray<TSharedPtr<FJsonObject>> Runs;
				for (int32 Index = 1; Index <= EvsPerf::WaitRuns; ++Index)
				{
					FString Text;
					TSharedPtr<FJsonObject> Loaded;
					if (FFileHelper::LoadFileToString(Text, *RunPath(Index)) && FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Loaded) && Loaded.IsValid())
					{
						Runs.Add(Loaded);
					}
				}
				EvsBenchRun::WriteJson(EvsBenchRun::MakeWaitSummary(Runs), EvsBenchRun::OutputPath(TEXT("wait_latest.json")));
			}
			else
			{
				EvsBenchRun::WriteJson(Object, EvsBenchRun::OutputPath(TEXT("wait_single.json")));	// 番号なし：初回だけを別に測る回
			}
			UE_LOG(LogEvsGame, Display, TEXT("待ち時間：起動 %.2f 秒・はじめから %.2f 秒・読み込み %.2f 秒（-1 は測れなかった）%s"), BootSeconds, NewGameSeconds, LoadSeconds, *Error);
			FPlatformMisc::RequestExitWithStatus(false, Error.IsEmpty() ? 0 : 1);
			return false;
		}

		static FString RunPath(int32 RunNumber) { return EvsBenchRun::OutputPath(FString::Printf(TEXT("wait_run%d.json"), RunNumber)); }

		EStage Stage = EStage::Title;
		double RunStart = 0.0;
		double StageStart = 0.0;
		bool bSkippedScene = false;	// 始まりの場面を飛ばしたか
		double BootSeconds = -1.0;
		double NewGameSeconds = -1.0;
		double LoadSeconds = -1.0;
		uint64 MemoryAtTitle = 0;
		uint64 MemoryAfterNewGame = 0;
		uint64 MemoryAfterLoad = 0;
	};
}

bool EvsBenchRun::IsGpuCaptureRequested()
{
	return EvsBenchPlan::IsGpuCaptureRequested(FCommandLine::Get());
}

void EvsBenchRun::BeginGpuCapture()
{
	if (!IsGpuCaptureRequested())
	{
		return;
	}
	// GPU の仕事ごとの時間は、この変数を入れないと列に出ない（初めは 0）。
	IConsoleVariable* GpuStats = IConsoleManager::Get().FindConsoleVariable(TEXT("r.GPUCsvStatsEnabled"));
	if (!GpuStats)
	{
		UE_LOG(LogEvsGame, Error, TEXT("計測：r.GPUCsvStatsEnabled が無い。GPU の内訳を取れない"));
		return;
	}
	GpuStats->Set(1);
	FCsvProfiler::Get()->BeginCapture(-1, OutputPath(FString()), TEXT("bench_gpu.csv"));
}

void EvsBenchRun::EndGpuCapture()
{
	if (IsGpuCaptureRequested() && FCsvProfiler::IsCapturing())
	{
		FCsvProfiler::Get()->EndCapture();
	}
}

bool EvsBenchRun::IsGpuCaptureDone()
{
	const FCsvProfiler* Csv = FCsvProfiler::Get();
	return !IsGpuCaptureRequested() || (!FCsvProfiler::IsCapturing() && !Csv->IsWritingFile() && !Csv->IsEndCapturePending());
}

FString EvsBenchRun::OutputPath(const FString& FileName)
{
	return FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Work") / TEXT("CombatProto") / FileName);
}

void EvsBenchRun::WriteJson(const TSharedRef<FJsonObject>& Object, const FString& Path)
{
	FString Text;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Text);
	if (!FJsonSerializer::Serialize(Object, Writer) || !FFileHelper::SaveStringToFile(Text, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		UE_LOG(LogEvsGame, Error, TEXT("計測の結果を書けない：%s"), *Path);
	}
}

FVector2D EvsBenchRun::ScreenSize()
{
	FVector2D Size = FVector2D::ZeroVector;
	if (GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->GetViewportSize(Size);
	}
	return Size;
}

bool EvsBenchRun::StopIfScreenDiffers(const FString& LatestPath)
{
	const FString Problem = EvsBenchPlan::ScreenSizeProblem(ScreenSize());
	if (Problem.IsEmpty())
	{
		// 測る条件は、画面の中を描く細かさ 100%（20.01.01）。エンジン任せ（0）だと、1920×1080 では粗く描いて引き伸ばす。
		if (IConsoleVariable* Percentage = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage")))
		{
			Percentage->Set(100.f, ECVF_SetByConsole);
		}
		return false;
	}
	UE_LOG(LogEvsGame, Error, TEXT("計測をやめました：%s"), *Problem);
	const TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
	Object->SetBoolField(TEXT("judged"), false);
	Object->SetStringField(TEXT("verdict"), TEXT("not_judged"));
	Object->SetStringField(TEXT("whyNotJudged"), Problem);
	AddRunFields(Object, 0, 0);
	WriteJson(Object, LatestPath);
	int32 RunNumber = 0;
	if (!IsGpuCaptureRequested() && FParse::Value(FCommandLine::Get(), TEXT("EvsBenchRun="), RunNumber) && RunNumber > 0)
	{
		WriteJson(Object, OutputPath(FString::Printf(TEXT("bench_perf_run%d.json"), RunNumber)));	// Tools/bench_judge.py が理由を出す
	}
	FPlatformMisc::RequestExitWithStatus(false, 2);
	return true;
}

void EvsBenchRun::AddRunFields(const TSharedRef<FJsonObject>& Object, int32 SpawnedAllies, int32 SpawnedEnemies)
{
	const FVector2D Size = ScreenSize();
	Object->SetNumberField(TEXT("screenWidth"), Size.X);
	Object->SetNumberField(TEXT("screenHeight"), Size.Y);
	// 画面の中を描く細かさ（%）。0 は「エンジンに任せる」で、1920×1080 では 100% より粗くなりうる（手引き 16 の 4 節）。
	const IConsoleVariable* Percentage = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage"));
	Object->SetNumberField(TEXT("screenPercentage"), Percentage ? Percentage->GetFloat() : -1.0);
	Object->SetNumberField(TEXT("spawnedAllies"), SpawnedAllies);
	Object->SetNumberField(TEXT("spawnedEnemies"), SpawnedEnemies);
}

FEvsMemorySample EvsBenchRun::TakeMemorySample(double BeginAt)
{
	FEvsMemorySample Sample;
	Sample.Seconds = FPlatformTime::Seconds() - BeginAt;
	Sample.UsedPhysicalBytes = FPlatformMemory::GetStats().UsedPhysical;
	if (FApp::CanEverRender())
	{
		FTextureMemoryStats Stats;
		RHIGetTextureMemoryStats(Stats);
		Sample.GpuTextureBytes = static_cast<uint64>(FMath::Max<int64>(0, Stats.StreamingMemorySize)) + static_cast<uint64>(FMath::Max<int64>(0, Stats.NonStreamingMemorySize));
	}
	return Sample;
}

TSharedRef<FJsonObject> EvsBenchRun::MakeMemoryJson(const TArray<FEvsMemorySample>& Samples, const TCHAR* Note, FEvsMemoryVerdict* OutVerdict)
{
	const bool bRendering = FApp::CanEverRender();
	const FEvsMemoryVerdict Verdict = EvsPerf::JudgeMemory(Samples, FPlatformMemory::GetStats().PeakUsedPhysical, bRendering);
	const TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
	Object->SetNumberField(TEXT("samples"), Samples.Num());
	Object->SetNumberField(TEXT("seconds"), Samples.Num() > 0 ? Samples.Last().Seconds : 0.0);
	Object->SetBoolField(TEXT("rendering"), bRendering);
	Object->SetNumberField(TEXT("peakBytes"), static_cast<double>(Verdict.PeakBytes));
	Object->SetBoolField(TEXT("peakOk"), Verdict.bPeakOk);
	Object->SetNumberField(TEXT("gpuTexturePeakBytes"), static_cast<double>(Verdict.GpuPeakBytes));
	Object->SetBoolField(TEXT("gpuJudged"), Verdict.bGpuJudged);
	Object->SetBoolField(TEXT("gpuOk"), Verdict.bGpuOk);
	Object->SetNumberField(TEXT("growthBytes"), static_cast<double>(Verdict.GrowthBytes));
	Object->SetBoolField(TEXT("growthJudged"), Verdict.bGrowthJudged);
	Object->SetBoolField(TEXT("growthOk"), Verdict.bGrowthOk);
	Object->SetStringField(TEXT("note"), Note);
	if (OutVerdict)
	{
		*OutVerdict = Verdict;
	}
	return Object;
}

void EvsBenchRun::AppendMinuteLine(const FString& Path, const AEvsGameMode* GameMode, const FEvsMemorySample& Sample, int32 Lap, const FString& Doing)
{
	const UWorld* World = GameMode ? GameMode->GetWorld() : nullptr;
	const UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	const FString Line = FString::Printf(TEXT("{\"seconds\": %.0f, \"usedBytes\": %llu, \"gpuTextureBytes\": %llu, \"allies\": %d, \"enemies\": %d, \"lap\": %d, \"doing\": \"%s\"}\n"),
		Sample.Seconds, Sample.UsedPhysicalBytes, Sample.GpuTextureBytes, Units ? Units->GetAliveCount(EEvsTeam::Ally) : 0, Units ? Units->GetAliveCount(EEvsTeam::Enemy) : 0,
		Lap, *Doing.ReplaceCharWithEscapedChar());
	FFileHelper::SaveStringToFile(Line, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM, &IFileManager::Get(), FILEWRITE_Append);
}

TSharedRef<FJsonObject> EvsBenchRun::MakeWaitSummary(const TArray<TSharedPtr<FJsonObject>>& Runs)
{
	bool bRendering = Runs.Num() > 0;
	for (const TSharedPtr<FJsonObject>& Run : Runs)
	{
		bool bValue = false;
		bRendering &= Run.IsValid() && Run->TryGetBoolField(TEXT("rendering"), bValue) && bValue;
	}
	const TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();
	bool bAllJudged = bRendering;
	bool bAllOk = true;
	const TPair<const TCHAR*, double> Spans[] = {
		{ TEXT("bootSeconds"), EvsPerf::WaitBootMaxSeconds }, { TEXT("newGameSeconds"), EvsPerf::WaitNewGameMaxSeconds }, { TEXT("loadSeconds"), EvsPerf::WaitLoadMaxSeconds },
	};
	for (const TPair<const TCHAR*, double>& Span : Spans)
	{
		TArray<double> Values;
		for (const TSharedPtr<FJsonObject>& Run : Runs)
		{
			double Value = -1.0;
			if (Run.IsValid() && Run->TryGetNumberField(FString(Span.Key), Value))
			{
				Values.Add(Value);
			}
		}
		const FEvsWaitVerdict Verdict = EvsPerf::JudgeWait(Values, Span.Value);
		const TSharedRef<FJsonObject> Item = MakeShared<FJsonObject>();
		Item->SetNumberField(TEXT("runs"), Verdict.Count);
		Item->SetNumberField(TEXT("medianSeconds"), Verdict.MedianSeconds);
		Item->SetNumberField(TEXT("maxSeconds"), Span.Value);
		Item->SetStringField(TEXT("verdict"), !bRendering || !Verdict.bJudged ? TEXT("not_judged") : Verdict.bOk ? TEXT("pass") : TEXT("fail"));
		Out->SetObjectField(FString(Span.Key), Item);
		bAllJudged &= Verdict.bJudged;
		bAllOk &= Verdict.bOk;
	}
	Out->SetBoolField(TEXT("rendering"), bRendering);
	Out->SetStringField(TEXT("verdict"), !bAllJudged ? TEXT("not_judged") : bAllOk ? TEXT("pass") : TEXT("fail"));
	return Out;
}

bool EvsBenchRun::StartScene(AEvsGameMode* GameMode)
{
	const EvsBenchPlan::FOptions Options = EvsBenchPlan::ParseOptions(FCommandLine::Get());
	if (!Options.Error.IsEmpty())
	{
		UE_LOG(LogEvsGame, Error, TEXT("計測の引数の誤り：%s"), *Options.Error);
		FPlatformMisc::RequestExitWithStatus(false, 1);
		return true;
	}
	if (Options.Scene == EvsBenchPlan::EScene::None || !GameMode || !GameMode->GetWorld())
	{
		return false;
	}
	MakeShared<EvsBenchRunInternal::FSceneRunner>(GameMode, Options)->Run();
	return true;
}

bool EvsBenchRun::StartWait(AEvsGameMode* GameMode)
{
	if (!GameMode || !GameMode->GetWorld() || !EvsBenchPlan::IsWaitRequested(FCommandLine::Get()))
	{
		return false;
	}
	MakeShared<EvsBenchRunInternal::FWaitRunner>(GameMode)->Run();
	return true;
}

#endif	// !UE_BUILD_SHIPPING
