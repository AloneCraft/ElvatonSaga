#include "EvsPlayTest.h"
#include "EvsSpecialTerrain.h"
#include "EvsSpecialTerrainActor.h"
#include "Algo/Reverse.h"
#include "EvsBenchPlan.h"
#include "EvsBenchRun.h"
#include "Dom/JsonObject.h"
#include "EvsGroundSubsystem.h"
#include "EvsGameFramework.h"
#include "EvsGameSubsystems.h"
#include "EvsGameRules.h"
#include "EvsBattleSubsystem.h"
#include "EvsScreenFlowSubsystem.h"
#include "EvsUnitSubsystem.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/OverlapResult.h"
#include "GameFramework/Pawn.h"
#include "Containers/Ticker.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/PlatformMemory.h"
#include "InputCoreTypes.h"
#include "InputKeyEventArgs.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

#if UE_BUILD_SHIPPING
// 出荷用の構成では遊びテストを含めない（起動引数も読まない。DEC-268）
bool EvsPlayTest::IsRequested()
{
	return false;
}

void EvsPlayTest::Start(AEvsGameMode*)
{
}
#else

namespace
{
	// 1 つの段階。Begin で操作を始め、Update が true を返すか MinWaitSec が過ぎたら Check で確かめる。
	// Update があるときは、TimeoutSec までに true を返さなければ「時間切れ」で不合格。
	struct FPlayStep
	{
		FString Label;
		TFunction<void()> Begin;
		TFunction<bool(double Elapsed)> Update;
		TFunction<bool(FString& Detail)> Check;
		double MinWaitSec = 0.3;
		double TimeoutSec = 10.0;
		// 空でなければ、確かめる直前に画面の画像を撮る（様子を人が見るため。合否には使わない）。
		FString ShotName;
	};

	// 結果のファイルの場所。画像はその隣の shots フォルダへ置く。
	FString ResultPath()
	{
		FString OutPath;
		if (!FParse::Value(FCommandLine::Get(), TEXT("EvsPlayTestOut="), OutPath))
		{
			OutPath = FPaths::ProjectSavedDir() / TEXT("PlayTest") / TEXT("result.txt");
		}
		return OutPath;
	}
	FString ShotDir() { return FPaths::GetPath(ResultPath()) / TEXT("shots"); }

	class FPlayTestRunner : public TSharedFromThis<FPlayTestRunner>
	{
	public:
		explicit FPlayTestRunner(AEvsGameMode* InGameMode)
			: GameMode(InGameMode), World(InGameMode->GetWorld())
		{
		}

		// 2 時間の周（仕様書 20.08.03）で使う。終わりの知らせ先が空なら、いままでどおり結果のファイルを書いてゲームを終わらせる。
		struct FOutcome
		{
			FString Summary;
			FString Abort;			// 途中で止まった訳（最後まで回ったなら空）
			TArray<FString> Lines;	// 段階ごとの結果
			int32 Steps = 0;
			int32 Failed = 0;
		};
		TFunction<void(const FOutcome&)> OnFinished;
		bool bTakeShots = true;

		void Run()
		{
			BuildSteps();
			if (bTakeShots)
			{
				AssignShots();
			}
			RunSteps();
		}

		// 周と周の間：障害を入れて遊びが続けられることを確かめ、RestoreView があれば、次の周のために題名へ戻す。
		void RunGap(const TArray<EvsBenchPlan::EFault>& Faults, const TOptional<FRotator>& RestoreView)
		{
			AddFaultSteps(Faults);
			if (RestoreView.IsSet())
			{
				AddRestoreStep(RestoreView.GetValue());
			}
			RunSteps();
		}

	private:
		void RunSteps()
		{
			UE_LOG(LogEvsGame, Display, TEXT("遊びの試験：%d 段階を始めます（キーは作り物の入力として操作役へ渡す）"), Steps.Num());
			RunStart = FPlatformTime::Seconds();
			TSharedRef<FPlayTestRunner> Self = AsShared();
			FTSTicker::GetCoreTicker().AddTicker(TEXT("EvsPlayTest"), 0.f, [Self](float) { return Self->Tick(); });
		}

		// ---------------- 画面の画像 ----------------

		// 場面が変わる所だけ撮る。最後の段階は、撮り終える前に終了するので撮らない。
		void AssignShots()
		{
			const TCHAR* Table[][2] = {
				{ TEXT("題名画面が出て"), TEXT("title") },
				{ TEXT("Enter で「はじめから」"), TEXT("start") },
				{ TEXT("E で話す"), TEXT("talk") },
				{ TEXT("E で宝箱を開ける"), TEXT("chest") },
				{ TEXT("Tab でメニュー"), TEXT("menu") },
				{ TEXT("B でいちばん強い装備を付ける"), TEXT("equip") },
				{ TEXT("N で行動のブロックを足す"), TEXT("behavior") },
				{ TEXT("P で一時停止すると"), TEXT("pause") },
				{ TEXT("E で店を使い"), TEXT("shop") },
				{ TEXT("E で宿に泊まる"), TEXT("inn") },
				{ TEXT("記録から始める"), TEXT("load") },
				{ TEXT("E でギルドを使うと"), TEXT("guild") },
				{ TEXT("「一時停止」のキーの行を選ぶ"), TEXT("settings") },
			};
			for (const auto& Row : Table)
			{
				for (int32 I = 0; I < Steps.Num() - 1; ++I)
				{
					if (Steps[I].ShotName.IsEmpty() && Steps[I].Label.Contains(Row[0]))
					{
						Steps[I].ShotName = Row[1];
						break;
					}
				}
			}
		}

		void Shot(const FString& Name)
		{
			if (!bTakeShots)
			{
				return;
			}
			const FString Path = ShotDir() / FString::Printf(TEXT("%02d_%s.png"), Index + 1, *Name);
			FScreenshotRequest::RequestScreenshot(Path, true, false);
			UE_LOG(LogEvsGame, Display, TEXT("遊びの試験：画像を撮る %s"), *Path);
		}

		// ---------------- 状態を読む ----------------

		UWorld* GetWorld() const { return World.Get(); }
		UGameInstance* GI() const { return GetWorld() ? GetWorld()->GetGameInstance() : nullptr; }
		template <typename T> T* GameSub() const { return GI() ? GI()->GetSubsystem<T>() : nullptr; }
		template <typename T> T* WorldSub() const { return GetWorld() ? GetWorld()->GetSubsystem<T>() : nullptr; }
		APlayerController* PC() const { return GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr; }
		AEvsPlayerCharacter* Hero() const { return PC() ? Cast<AEvsPlayerCharacter>(PC()->GetPawn()) : nullptr; }
		const FEvsScenarioDef* Scenario() const
		{
			const UEvsMasterDataSubsystem* Master = GameSub<UEvsMasterDataSubsystem>();
			return Master && Master->IsLoaded() ? &Master->Get().Scenario : nullptr;
		}
		FVector2D HeroPos() const
		{
			const AEvsPlayerCharacter* H = Hero();
			return H ? FVector2D(H->GetActorLocation()) : FVector2D::ZeroVector;
		}
		int32 ItemCount(FName Item) const
		{
			const UEvsInventorySubsystem* Inv = GameSub<UEvsInventorySubsystem>();
			const int32* Count = Inv ? Inv->GetState().Items.Find(Item) : nullptr;
			return Count ? *Count : 0;
		}
		int32 Gold() const
		{
			const UEvsInventorySubsystem* Inv = GameSub<UEvsInventorySubsystem>();
			return Inv ? Inv->GetState().Gold : 0;
		}
		const FEvsPartyMember* Protagonist() const
		{
			const UEvsPartySubsystem* Party = GameSub<UEvsPartySubsystem>();
			return Party ? Party->GetRoster().Members.FindByPredicate([](const FEvsPartyMember& M) { return M.Protagonist; }) : nullptr;
		}
		int32 RosterCount() const
		{
			const UEvsPartySubsystem* Party = GameSub<UEvsPartySubsystem>();
			return Party ? Party->GetRoster().Members.Num() : 0;
		}
		int32 TotalLevels() const
		{
			int32 Sum = 0;
			if (const UEvsPartySubsystem* Party = GameSub<UEvsPartySubsystem>())
			{
				for (const FEvsPartyMember& M : Party->GetRoster().Members)
				{
					Sum += M.Level;
				}
			}
			return Sum;
		}
		EEvsQuestState QuestState() const
		{
			const UEvsQuestSubsystem* Quest = GameSub<UEvsQuestSubsystem>();
			const FEvsQuestProgress* P = Quest ? EvsQuest::Find(Quest->GetLog(), TEXT("q_first_hunt")) : nullptr;
			return P ? P->State : EEvsQuestState::Inactive;
		}
		int32 QuestCount() const
		{
			const UEvsQuestSubsystem* Quest = GameSub<UEvsQuestSubsystem>();
			const FEvsQuestProgress* P = Quest ? EvsQuest::Find(Quest->GetLog(), TEXT("q_first_hunt")) : nullptr;
			return P ? P->Count : -1;
		}
		bool HasFlag(FName Flag) const
		{
			const UEvsProgressSubsystem* Progress = GameSub<UEvsProgressSubsystem>();
			return Progress && Progress->HasFlag(Flag);
		}
		FString RecentNotices(int32 Count = 3) const
		{
			TArray<FString> Out;
			if (const UEvsNoticeSubsystem* Notice = GameSub<UEvsNoticeSubsystem>())
			{
				Notice->GetRecent(Count, Out);
			}
			return FString::Join(Out, TEXT(" ／ "));
		}
		EEvsScreen Screen() const
		{
			const UEvsScreenFlowSubsystem* Flow = WorldSub<UEvsScreenFlowSubsystem>();
			return Flow ? Flow->GetState().Screen : EEvsScreen::Playing;
		}
		// 選んでいる行動プログラム（読めなければ nullptr）と、その行の数・選んでいる行のブロック。
		const FEvsBehaviorProgram* BehaviorProgram() const
		{
			const UEvsBehaviorEditSubsystem* E = GameSub<UEvsBehaviorEditSubsystem>();
			return (E && E->GetPrograms().IsValidIndex(E->GetSelectedProgram())) ? &E->GetPrograms()[E->GetSelectedProgram()] : nullptr;
		}
		int32 BehaviorLineCount() const
		{
			const FEvsBehaviorProgram* P = BehaviorProgram();
			return P ? EvsBehaviorEdit::Flatten(*P).Num() : -1;
		}
		int32 BehaviorSelectedLine() const
		{
			const UEvsBehaviorEditSubsystem* E = GameSub<UEvsBehaviorEditSubsystem>();
			return E ? E->GetSelectedLine() : -1;
		}
		// 選んでいる行のブロックの ID（「そうでなければ」の行や、読めなければ -1）。
		int32 BehaviorSelectedBlockId() const
		{
			const FEvsBehaviorProgram* P = BehaviorProgram();
			if (!P)
			{
				return -1;
			}
			const TArray<FEvsBlockLine> BlockLines = EvsBehaviorEdit::Flatten(*P);
			return BlockLines.IsValidIndex(BehaviorSelectedLine()) ? BlockLines[BehaviorSelectedLine()].BlockId : -1;
		}
		const FEvsBehaviorBlock* BehaviorBlock(int32 BlockId) const
		{
			const FEvsBehaviorProgram* P = BehaviorProgram();
			return P ? P->Blocks.FindByPredicate([BlockId](const FEvsBehaviorBlock& B) { return B.Id == BlockId; }) : nullptr;
		}
		EEvsMenuTab Tab() const
		{
			const UEvsScreenFlowSubsystem* Flow = WorldSub<UEvsScreenFlowSubsystem>();
			return Flow ? Flow->GetState().Tab : EEvsMenuTab::Party;
		}
		bool WorldPaused() const { return GetWorld() && UGameplayStatics::IsGamePaused(GetWorld()); }
		// ホイールで決めた希望の距離（壁で縮めた実際の距離ではない。仕様書 15.05.02）。
		float ArmLength() const { return Hero() ? Hero()->GetDesiredArmLength() : -1.f; }
		// 画面の表示の種類。エンジンの開発用のキー（F5 でシェーダーの重さの表示など）が動くと、ライトありから変わる。
		int32 ViewMode() const { UGameViewportClient* V = GetWorld() ? GetWorld()->GetGameViewport() : nullptr; return V ? V->ViewModeIndex : -1; }
		bool ViewIsLit() const { return ViewMode() == VMI_Lit; }
		// 主人公が体当たりで攻撃した回数（読めなければ 0）。
		int32 HeroBumps() const { return Hero() ? Hero()->GetBumpAttackCount() : 0; }
		double ControlYaw() const { return PC() ? PC()->GetControlRotation().Yaw : 0.0; }
		// ゲームの時間（一時停止で止まる）［秒］。
		double GameSeconds() const { const AEvsGameMode* Mode = GameMode.Get(); return Mode && Mode->GetWorld() ? Mode->GetWorld()->GetTimeSeconds() : 0.0; }
		// 場面の位置（m、基準の位置からのずれ）を世界の位置（cm）にする。世界のレベルでは基準の町の広場を足す（DEC-143）。
		FVector2D M(const FVector2D& Meters) const
		{
			const AEvsGameMode* Mode = GameMode.Get();
			return ((Mode ? Mode->GetScenarioOrigin() : FVector2D::ZeroVector) + Meters) * 100.0;
		}

		// 施設の世界の位置（cm）。ゲームが施設を置くのと同じ計算を使う：町のデータの施設はその町の広場の中心から、
		// 始めの町の施設は始めの町の広場から、ほかは基準の位置からのずれ（DEC-283・284）。
		FVector2D SvcM(const FEvsServiceDef& Def) const
		{
			const AEvsGameMode* Mode = GameMode.Get();
			return Mode ? Mode->GetServicePositionM(Def) * 100.0 : M(Def.Location);
		}

		// ---------------- たまの段階の補助（DEC-223）----------------

		// 試験用に出した敵の体力（いなければ -1）と位置。
		float BallEnemyHp() const
		{
			const UEvsUnitSubsystem* U = WorldSub<UEvsUnitSubsystem>();
			float Hp = 0.f, MaxHp = 0.f;
			return U && BallEnemyId != 0 && U->GetUnitHealth(BallEnemyId, Hp, MaxHp) ? Hp : -1.f;
		}
		// 主人公を、試験用の敵の方（bAway なら反対の向き）へ向ける。止まっている間は向きが変わらないので、段の始めに 1 回呼べばよい。
		void FaceBallEnemy(bool bAway)
		{
			const UEvsUnitSubsystem* U = WorldSub<UEvsUnitSubsystem>();
			AEvsPlayerCharacter* H = Hero();
			FVector At = FVector::ZeroVector;
			if (U && H && U->GetUnitLocation(BallEnemyId, At))
			{
				FVector2D To = FVector2D(At) - HeroPos();
				To = bAway ? -To : To;
				H->SetActorRotation(FRotator(0.0, FMath::RadiansToDegrees(FMath::Atan2(To.Y, To.X)), 0.0));
			}
		}

		// ---------------- 作り物のマウスの矢印（DEC-292） ----------------
		// 窓の無い起動には本物の矢印が無いので、矢印の位置をコントローラーへ差し替えて渡す。
		AEvsPlayerController* EvsController() const { return Cast<AEvsPlayerController>(PC()); }
		void PointAt(const FVector2D& Screen)
		{
			if (AEvsPlayerController* C = EvsController())
			{
				C->SetPointerOverride(Screen);
			}
		}
		void PointerOff()
		{
			if (AEvsPlayerController* C = EvsController())
			{
				C->SetPointerOverride(TOptional<FVector2D>());
			}
		}
		bool PointAtWorld(const FVector& At)
		{
			FVector2D Screen;
			AEvsPlayerController* C = EvsController();
			if (!C || !C->ProjectWorldLocationToScreen(At, Screen, false))
			{
				return false;
			}
			C->SetPointerOverride(Screen);
			return true;
		}
		bool PointAtUnit(int32 UnitId)
		{
			const UEvsUnitSubsystem* U = WorldSub<UEvsUnitSubsystem>();
			FVector At;
			return U && U->GetUnitLocation(UnitId, At) && PointAtWorld(At + FVector(0.0, 0.0, EvsMouseInput::PickBodyCm));
		}
		FVector2D ViewSize() const
		{
			FVector2D Size(1280.0, 720.0);
			if (GEngine && GEngine->GameViewport)
			{
				GEngine->GameViewport->GetViewportSize(Size);
			}
			return Size;
		}
		// 画面に写っている仲間（主人公は除く）を 1 人。人物の番号と人物の番号の表の ID。
		bool FindVisibleCompanion(int32& OutPersonId, int32& OutUnitId) const
		{
			const UEvsPartySubsystem* Party = GameSub<UEvsPartySubsystem>();
			const AEvsGameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AEvsGameMode>() : nullptr;
			const UEvsUnitSubsystem* U = WorldSub<UEvsUnitSubsystem>();
			const AEvsPlayerController* C = EvsController();
			if (!Party || !GM || !U || !C)
			{
				return false;
			}
			// 画面の真ん中にいちばん近い仲間を選ぶ。画面の端の遠い仲間は小さく、歩いていると
			// ダブルクリックの 2 回目で矢印の下から外れることがある（遊びの試験で起きた）。
			const FVector2D Size = ViewSize();
			double BestDist = TNumericLimits<double>::Max();
			for (const FEvsPartyMember& M : Party->GetRoster().Members)
			{
				const int32 UnitId = M.Protagonist ? 0 : GM->FindCompanionUnitId(M.PersonId);
				FVector At;
				FVector2D Screen;
				if (UnitId != 0 && U->GetUnitLocation(UnitId, At)
					&& C->ProjectWorldLocationToScreen(At + FVector(0.0, 0.0, EvsMouseInput::PickBodyCm), Screen, false)
					&& Screen.X > 40.0 && Screen.Y > 40.0 && Screen.X < Size.X - 40.0 && Screen.Y < Size.Y - 40.0)
				{
					const double Dist = FVector2D::Distance(Screen, Size * 0.5);
					if (Dist < BestDist)
					{
						BestDist = Dist;
						OutPersonId = M.PersonId;
						OutUnitId = UnitId;
					}
				}
			}
			return BestDist < TNumericLimits<double>::Max();
		}
		// 主人公の前の地面で、矢印で指しても人（仲間・敵）に当たらない点を探す。まっすぐ前から左右へ順にずらして試す。
		// 仲間の並びは毎回すこし違うので、決まった 1 点だと仲間を指してしまうことがある（GPU の試験の版で起きた）。
		// GoalCount が 1 以上なら、その人数ぶんの行き先が全部、立てる所になる点を選ぶ（箱などに重なると、その人には号令が出ない）。
		FVector ClearGroundAhead(double DistCm, int32 GoalCount = 0) const
		{
			const AEvsPlayerCharacter* H = Hero();
			const AEvsPlayerController* C = EvsController();
			const UEvsUnitSubsystem* U = WorldSub<UEvsUnitSubsystem>();
			if (!H || !C)
			{
				return FVector::ZeroVector;
			}
			const FVector Feet = H->GetActorLocation() - FVector(0.0, 0.0, H->GetSimpleCollisionHalfHeight());
			const FVector2D Size = ViewSize();
			FVector First = FVector::ZeroVector;
			for (const double Offset : { 0.0, 25.0, -25.0, 50.0, -50.0, 75.0, -75.0 })
			{
				FVector At = Feet + FRotator(0.0, ControlYaw() + Offset, 0.0).Vector() * DistCm;
				// 坂では、足元の高さのままだと、矢印が当たる地面が調べた点からずれる。
				if (const UEvsGroundSubsystem* Ground = WorldSub<UEvsGroundSubsystem>(); Ground && Ground->HasTerrain())
				{
					At.Z = Ground->GetGroundZ(At.X, At.Y, Feet.Z);
				}
				if (First.IsZero())
				{
					First = At;
				}
				FVector2D Screen;
				if (!C->ProjectWorldLocationToScreen(At, Screen, false) || Screen.X < 60.0 || Screen.Y < 60.0 || Screen.X > Size.X - 60.0 || Screen.Y > Size.Y - 60.0)
				{
					continue;
				}
				bool bClear = true;
				const AEvsGameMode* Mode = GameMode.Get();
				for (int32 GoalIndex = 0; bClear && Mode && GoalIndex < GoalCount; ++GoalIndex)
				{
					bClear = Mode->CanStandAtGoal(FVector(EvsMouseInput::GoalSpread(FVector2D(At), GoalIndex), At.Z), At);
				}
				if (U && bClear)
				{
					U->SpatialHash.ForEachInRadius(At, 3000.0, [&](const FEvsSpatialEntry& Entry, double)
					{
						FVector2D Body;
						if (bClear && C->ProjectWorldLocationToScreen(Entry.Location + FVector(0.0, 0.0, EvsMouseInput::PickBodyCm), Body, false)
							&& FVector2D::Distance(Body, Screen) < EvsMouseInput::PickScreenPxFor(ViewSize().X) * 2.0)
						{
							bClear = false;
						}
					});
				}
				if (bClear)
				{
					return At;
				}
			}
			return First;
		}
		// 歩く速さを測り始める。WalkSpeed() は、そこからの平均の速さ（cm/秒）を返す。
		void StartWalk()
		{
			WalkStartedPos = HeroPos();
			WalkStartedAt = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
		}
		double WalkSpeed() const
		{
			const double Sec = GetWorld() ? GetWorld()->GetTimeSeconds() - WalkStartedAt : 0.0;
			return Sec > 0.0 ? FVector2D::Distance(WalkStartedPos, HeroPos()) / Sec : 0.0;
		}
		// 左ボタンのダブルクリックを 1 コマずつ送る（押す・離す・押す・離す）。終わって 3 コマ待ったら true。
		// 人物をダブルクリックする。1 回目を押す直前に、矢印を MouseFollowUnit の体へ合わせ直す（人は歩くので、
		// 段の初めに合わせただけでは、重いコマのあとに矢印から離れて地面を押してしまう）。押してからは人と同じく手を止める
		// （動かすとドラッグや、ずれた 2 回目のクリックになる）。
		bool DoubleClickStep(int32 Frame)
		{
			if (MouseFollowUnit != 0 && Frame == 1)
			{
				PointAtUnit(MouseFollowUnit);
			}
			if (Frame == 1 || Frame == 3)
			{
				Press(EKeys::LeftMouseButton);
			}
			else if (Frame == 2 || Frame == 4)
			{
				Release(EKeys::LeftMouseButton);
			}
			return Frame >= 7;
		}
		// 号令の輪の項目を指す。輪が開いていなければ false。
		bool PointAtRingItem(EvsMouseInput::ERingItem Item)
		{
			const AEvsPlayerController* C = EvsController();
			FVector2D Center;
			if (!C || !C->GetRingCenter(Center))
			{
				return false;
			}
			PointAt(EvsMouseInput::RingItemCenter(Center, static_cast<int32>(Item)));
			return true;
		}
		// 試験の後片付け：その人の個別の号令と指図を消し、全体の号令に戻す。
		void ClearPersonOrderForTest(int32 PersonId)
		{
			UGameInstance* GI = GetWorld() ? GetWorld()->GetGameInstance() : nullptr;
			UEvsPartySubsystem* Party = GI ? GI->GetSubsystem<UEvsPartySubsystem>() : nullptr;
			AEvsGameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AEvsGameMode>() : nullptr;
			if (Party && GM)
			{
				FEvsPartyRoster Roster = Party->GetRoster();
				FString Error;
				EvsParty::ClearOrder(Roster, PersonId, Error);
				Party->SetRoster(Roster);
				GM->SyncPartyOrders();
			}
			if (UEvsUnitSubsystem* U = GetWorld() ? GetWorld()->GetSubsystem<UEvsUnitSubsystem>() : nullptr)
			{
				U->ClearPersonCommand(PersonId);
			}
		}
		// コントローラーの右スティックを、号令の輪の Item 番の向きへ倒す（Amount 0 で戻す）。
		void PushRightStickToRing(int32 Item, float Amount)
		{
			const FVector2D Dir = (EvsMouseInput::RingItemCenter(FVector2D::ZeroVector, Item)).GetSafeNormal();
			SendKey(EKeys::Gamepad_RightX, IE_Axis, Amount * (float)Dir.X);
			SendKey(EKeys::Gamepad_RightY, IE_Axis, Amount * (float)-Dir.Y);	// 画面は下が +Y、スティックは上が +Y
		}
		// 左スティックを、カメラの向きを基準に世界の向き Toward（水平）へ倒す。ゼロなら戻す。
		void PushLeftStickToward(const FVector& Toward)
		{
			FVector2D Stick = FVector2D::ZeroVector;
			if (PC() && !Toward.IsNearlyZero())
			{
				const double Yaw = FMath::DegreesToRadians(PC()->GetControlRotation().Yaw);
				const FVector Dir = Toward.GetSafeNormal2D();
				Stick = FVector2D(-FMath::Sin(Yaw) * Dir.X + FMath::Cos(Yaw) * Dir.Y, FMath::Cos(Yaw) * Dir.X + FMath::Sin(Yaw) * Dir.Y);
			}
			SendKey(EKeys::Gamepad_LeftX, IE_Axis, (float)Stick.X);
			SendKey(EKeys::Gamepad_LeftY, IE_Axis, (float)Stick.Y);
		}
		int32 MouseStepFrame = 0;
		double MouseSavedYaw = 0.0;
		bool MouseSawHiddenWalk = false;	// 右ドラッグで回しながら W で歩く段：矢印が消えている間があった
		int32 MouseHoldDoneFrame = 0;		// 同じ段：W と右ボタンを離したコマ（0 はまだ）
		FVector2D MouseWalkLastPos = FVector2D::ZeroVector;	// 同じ段：前のコマの主人公の位置
		double MouseWalkPathCm = 0.0;		// 同じ段：歩いた道のり
		FVector MouseWalkStart = FVector::ZeroVector;		// 同じ段：段の前の主人公の位置（後片付けで戻す）
		FRotator MouseWalkView = FRotator::ZeroRotator;	// 同じ段：段の前のカメラの向き（後片付けで戻す）
		FRotator MouseSavedView = FRotator::ZeroRotator;	// 右ドラッグの前のカメラの向き（後片付けで戻す）
		FVector MouseWalkTarget = FVector::ZeroVector;
		int32 MousePickedPerson = 0;
		// ダブルクリックで指し続ける人物（0 なら矢印を動かさない）。
		int32 MouseFollowUnit = 0;
		bool MouseRingWasOpen = false;
		double MouseRetryAt = -1.0;	// 押し直す時刻（段の初めからの秒。負なら押し直さない）
		FRotator PadSavedView = FRotator::ZeroRotator;	// コントローラーの輪の前のカメラの向き（後片付けで戻す）
		FVector PadHeroBefore = FVector::ZeroVector;
		double PadStickFrom = -1.0;	// 印を動かす段で、左スティックを倒し始めた時（段の始まりからの秒）
		int32 PadStickDoneFrame = 0;
		int32 KeyPartyOrderBefore = -1;	// 数字キーの段の前の全体の号令
		bool KeySawGoHere = false;
		FVector2D MouseRingCenterSeen = FVector2D::ZeroVector;

		// ---------------- 作り物のキー入力 ----------------

		void SendKey(const FKey& Key, EInputEvent Event, float Amount = 1.f)
		{
			if (APlayerController* Controller = PC())
			{
				Controller->InputKey(FInputKeyEventArgs::CreateSimulated(Key, Event, Amount));
			}
		}
		void Press(const FKey& Key)
		{
			if (!Held.Contains(Key))
			{
				Held.Add(Key);
				SendKey(Key, IE_Pressed);
			}
		}
		void Release(const FKey& Key)
		{
			if (Held.Remove(Key) > 0)
			{
				SendKey(Key, IE_Released, 0.f);
			}
		}
		// 段の終わりに押しているキーを離さない（次の段が続けて使い、自分で離す。画像を撮るまで押したままにしたいとき）。1 段かぎり。
		bool bKeepHeldOnce = false;
		void ReleaseAll()
		{
			const TArray<FKey> Keys = Held.Array();
			for (const FKey& Key : Keys)
			{
				Release(Key);
			}
		}
		// 押して、2 フレーム後に離す（人がキーを1回たたくのと同じ）。
		void Tap(const FKey& Key)
		{
			Press(Key);
			PendingReleases.Add({ Key, 2 });
			LastTapAt = FPlatformTime::Seconds();
		}
		// 続けてたたくとき用。前のキーを離してから 0.15 秒たっていれば、たたいて true。
		// 離したのと同じフレームで押し直すと、入力の仕組みには押しっぱなしに見え、2 回目が数えられない。
		bool TapAgain(const FKey& Key)
		{
			if (PendingReleases.Num() > 0 || FPlatformTime::Seconds() - LastTapAt < 0.15)
			{
				return false;
			}
			Tap(Key);
			return true;
		}
		// 目標の位置へ、移動キー（W・A・S・D）を人のように押し分けて歩く。着いたら true。
		void ResetWalk()
		{
			WalkCheckPos = HeroPos();
			WalkCheckAt = FPlatformTime::Seconds();
			DetourUntil = 0.0;
			DetourCount = 0;
			WalkPath.Reset();
			bWalkPathTried = false;
			bWalkPathAllowed = false;
			WalkPathNote.Reset();
		}

		// 建物を回り込む道を探す（人が遊ぶときに道を回って着くのと同じ）。主人公と目標を囲む範囲を 1m のマスに分け、
		// 地面の高さで主人公の体（本当の半径 + 5cm の余裕）を置いて、主人公の体を止める物（建物・塀・露店。人の体は除く）に重なるマスを通れないとする。
		// 8 方向の A* で、目標から StopCm + 40cm 以内のマスまでの道を探し、マスを 1 つずつたどる点の並びにする（間引くと、点と点を結ぶ線が壁の角を横切る）。
		// 目標が動かない「〜まで歩く」段（WalkStep）で、町の中の近い目標（60m 以内）へだけ、歩き出す前に使う。
		// 戦いの段は目標の敵が刻々と変わるので使わない（古い道に沿って歩き、敵に体当たりできず主人公が倒れた。2026-12-15）。
		// 近い目標へ使う訳（まっすぐ歩くと、戸口から家の中へ入り込んで出られなくなる。2026-12-15）。
		// 遠い目標（野原）へは使わない（範囲が広く重い。野原は前から、まっすぐ歩いてよける歩き方で通っている）。
		// 範囲が広すぎる（250m 四方を超える）ときと、道が見つからないときは探さず、まっすぐ歩く（道が無い訳は WalkPathNote に残す）。
		void PlanWalkPath(const FVector2D& TargetCm, double StopCm)
		{
			bWalkPathTried = true;
			WalkPath.Reset();
			UWorld* PathWorld = GetWorld();
			const UEvsGroundSubsystem* Ground = WorldSub<UEvsGroundSubsystem>();
			if (!PathWorld || !Ground || !Ground->HasTerrain())
			{
				return;
			}
			constexpr double CellCm = 100.0;
			constexpr double MarginCm = 4000.0;
			const FVector2D Start = HeroPos();
			const FVector2D Min(FMath::Min(Start.X, TargetCm.X) - MarginCm, FMath::Min(Start.Y, TargetCm.Y) - MarginCm);
			const FVector2D Max(FMath::Max(Start.X, TargetCm.X) + MarginCm, FMath::Max(Start.Y, TargetCm.Y) + MarginCm);
			const int32 NX = FMath::CeilToInt32((Max.X - Min.X) / CellCm);
			const int32 NY = FMath::CeilToInt32((Max.Y - Min.Y) / CellCm);
			if (NX > 250 || NY > 250)
			{
				WalkPathNote = TEXT("遠いので道を探さない");
				return;
			}
			auto CellCenter = [&](int32 X, int32 Y) { return FVector2D(Min.X + (X + 0.5) * CellCm, Min.Y + (Y + 0.5) * CellCm); };
			auto CellOf = [&](const FVector2D& P) { return FIntPoint(FMath::Clamp(FMath::FloorToInt32((P.X - Min.X) / CellCm), 0, NX - 1), FMath::Clamp(FMath::FloorToInt32((P.Y - Min.Y) / CellCm), 0, NY - 1)); };
			FCollisionQueryParams Query(SCENE_QUERY_STAT(EvsPlayTestPath), false);
			if (const AEvsPlayerCharacter* H = Hero())
			{
				Query.AddIgnoredActor(H);
			}
			const UCapsuleComponent* HeroCapsule = Hero() ? Hero()->GetCapsuleComponent() : nullptr;
			const float BodyRadius = (HeroCapsule ? HeroCapsule->GetScaledCapsuleRadius() : 35.f) + 5.f;
			const FCollisionShape Body = FCollisionShape::MakeCapsule(BodyRadius, FMath::Max(55.f, BodyRadius));
			TArray<uint8> Blocked;
			Blocked.SetNumZeroed(NX * NY);
			for (int32 Y = 0; Y < NY; ++Y)
			{
				for (int32 X = 0; X < NX; ++X)
				{
					const FVector2D C = CellCenter(X, Y);
					// 体の下端を地面から 45cm 上げる（地面の起伏や段差には当てない。上れない高さの物だけが当たる）。
					const FVector Pos(C.X, C.Y, Ground->GetGroundZ(C.X, C.Y) + 45.0 + FMath::Max(55.0, static_cast<double>(BodyRadius)));
					// 主人公の体と同じ当たり方（Pawn の当たり）で調べる。町の家は「動かない物」の種類ではないので、種類で絞ると見落とす。
					// 人の体（仲間・村人・敵）は動くので数えない。
					TArray<FOverlapResult> Overlaps;
					PathWorld->OverlapMultiByChannel(Overlaps, Pos, FQuat::Identity, ECC_Pawn, Body, Query);
					bool bHit = false;
					for (const FOverlapResult& O : Overlaps)
					{
						const UPrimitiveComponent* Comp = O.GetComponent();
						if (O.bBlockingHit && !Cast<APawn>(O.GetActor()) && Comp && Comp->GetCollisionObjectType() != ECC_Pawn)
						{
							bHit = true;
							break;
						}
					}
					Blocked[Y * NX + X] = bHit ? 1 : 0;
				}
			}
			const FIntPoint S = CellOf(Start);
			Blocked[S.Y * NX + S.X] = 0;	// 壁ぎわに立っていても、いまいるマスからは出られる
			// マスからとなりのマスへ、主人公の体を滑らせて当たりを見る（主人公が実際に歩くのと同じ）。
			// 体を置いて重なりを見るだけでは、中が空いた殻の形の家を見落とした（2026-12-15）。結果は覚えておく。
			TMap<uint64, bool> StepCache;
			auto CanStep = [&](int32 AX, int32 AY, int32 BX, int32 BY) -> bool
			{
				const int32 IA = AY * NX + AX;
				const int32 IB = BY * NX + BX;
				const uint64 Key = (static_cast<uint64>(FMath::Min(IA, IB)) << 32) | static_cast<uint32>(FMath::Max(IA, IB));
				if (const bool* Known = StepCache.Find(Key))
				{
					return *Known;
				}
				const FVector2D A = CellCenter(AX, AY);
				const FVector2D B = CellCenter(BX, BY);
				const double Lift = 45.0 + FMath::Max(55.0, static_cast<double>(BodyRadius));
				const FVector From(A.X, A.Y, Ground->GetGroundZ(A.X, A.Y) + Lift);
				const FVector To(B.X, B.Y, Ground->GetGroundZ(B.X, B.Y) + Lift);
				TArray<FHitResult> Hits;
				PathWorld->SweepMultiByChannel(Hits, From, To, FQuat::Identity, ECC_Pawn, Body, Query);
				bool bFree = true;
				for (const FHitResult& H : Hits)
				{
					const UPrimitiveComponent* Comp = H.GetComponent();
					if (H.bBlockingHit && !Cast<APawn>(H.GetActor()) && Comp && Comp->GetCollisionObjectType() != ECC_Pawn)
					{
						bFree = false;
						break;
					}
				}
				StepCache.Add(Key, bFree);
				return bFree;
			};
			TArray<double> Cost;
			Cost.Init(TNumericLimits<double>::Max(), NX * NY);
			TArray<int32> From;
			From.Init(INDEX_NONE, NX * NY);
			struct FOpen { double F; int32 Cell; bool operator<(const FOpen& O) const { return F < O.F; } };
			TArray<FOpen> Open;
			auto Heur = [&](int32 Cell) { return FVector2D::Distance(CellCenter(Cell % NX, Cell / NX), TargetCm); };
			const int32 StartIndex = S.Y * NX + S.X;
			Cost[StartIndex] = 0.0;
			Open.HeapPush({ Heur(StartIndex), StartIndex });
			int32 Goal = INDEX_NONE;
			while (Open.Num() > 0)
			{
				FOpen Top;
				Open.HeapPop(Top);
				const int32 X = Top.Cell % NX;
				const int32 Y = Top.Cell / NX;
				if (Heur(Top.Cell) <= StopCm + 40.0)	// 段の合格（目標から StopCm + 50cm 以内）と同じ近さ。入口は壁ぎわなので、すぐ前のマスはふさがっていることがある
				{
					Goal = Top.Cell;
					break;
				}
				for (int32 DY = -1; DY <= 1; ++DY)
				{
					for (int32 DX = -1; DX <= 1; ++DX)
					{
						const int32 X2 = X + DX;
						const int32 Y2 = Y + DY;
						if ((DX == 0 && DY == 0) || X2 < 0 || Y2 < 0 || X2 >= NX || Y2 >= NY || Blocked[Y2 * NX + X2])
						{
							continue;
						}
						if (DX != 0 && DY != 0 && (Blocked[Y * NX + X2] || Blocked[Y2 * NX + X]))
						{
							continue;	// 角をすり抜けない
						}
						const int32 Next = Y2 * NX + X2;
						if (!CanStep(X, Y, X2, Y2))
						{
							continue;
						}
						const double NewCost = Cost[Top.Cell] + ((DX != 0 && DY != 0) ? 1.4142 : 1.0) * CellCm;
						if (NewCost < Cost[Next])
						{
							Cost[Next] = NewCost;
							From[Next] = Top.Cell;
							Open.HeapPush({ NewCost + Heur(Next), Next });
						}
					}
				}
			}
			if (Goal == INDEX_NONE)
			{
				// 訳を見分けるため、通れないマスの割合と、主人公（S）と目標（G）のまわりの地図（2m 刻み、# が通れない）を記録へ書く。
				int32 BlockedCount = 0;
				for (const uint8 B : Blocked)
				{
					BlockedCount += B;
				}
				WalkPathNote = FString::Printf(TEXT("建物を避ける道が見つからない（通れないマス %d / %d）"), BlockedCount, NX * NY);
				const FIntPoint G = CellOf(TargetCm);
				UE_LOG(LogEvsGame, Display, TEXT("遊びの試験：道探しの地図（行が北→南、列が西→東、2m 刻み）S=%d,%d G=%d,%d"), S.X, S.Y, G.X, G.Y);
				for (int32 X = NX - 1; X >= 0; X -= 2)
				{
					FString Row;
					for (int32 Y = 0; Y < NY; Y += 2)
					{
						const bool bS = FMath::Abs(X - S.X) <= 1 && FMath::Abs(Y - S.Y) <= 1;
						const bool bG = FMath::Abs(X - G.X) <= 1 && FMath::Abs(Y - G.Y) <= 1;
						Row.AppendChar(bS ? TEXT('S') : (bG ? TEXT('G') : (Blocked[Y * NX + X] ? TEXT('#') : TEXT('.'))));
					}
					UE_LOG(LogEvsGame, Display, TEXT("道探し|%s"), *Row);
				}
				return;
			}
			TArray<FVector2D> Cells;
			for (int32 Cell = Goal; Cell != INDEX_NONE; Cell = From[Cell])
			{
				Cells.Add(CellCenter(Cell % NX, Cell / NX));
			}
			Algo::Reverse(Cells);
			for (int32 Step = 1; Step < Cells.Num(); ++Step)
			{
				WalkPath.Add(Cells[Step]);
			}
			WalkPathNote = FString::Printf(TEXT("道の点 %d"), WalkPath.Num());
		}

		bool WalkTowards(const FVector2D& TargetCm, double StopCm)
		{
			const FVector2D Delta = TargetCm - HeroPos();
			if (Delta.Size() <= StopCm)
			{
				for (const FKey& Key : { EKeys::W, EKeys::A, EKeys::S, EKeys::D })
				{
					Release(Key);
				}
				return true;
			}
			if (bWalkPathAllowed && !bWalkPathTried && Delta.Size() < 6000.0)
			{
				PlanWalkPath(TargetCm, StopCm);
				DetourUntil = 0.0;	// 道が見つかったら、よけるのをやめて道に沿う
			}
			// 道の点に近づいたら次の点へ。点が尽きたら目標へまっすぐ。
			while (WalkPath.Num() > 0 && FVector2D::Distance(HeroPos(), WalkPath[0]) < 70.0)
			{
				WalkPath.RemoveAt(0);
			}
			FVector2D Dir = (WalkPath.Num() > 0 ? WalkPath[0] - HeroPos() : Delta).GetSafeNormal();
			// 試験の歩き方は、はじめは道を探さずまっすぐ歩く。箱や仲間に引っかかって 1 秒で 30cm も進まなければ、
			// 行きたい向きの横へ 1 秒歩いてよける（2 回続けて引っかかったら反対の横へ）。人が遊ぶときに回り込むのと同じ。近い目標へは、初めから上の道探しの道に沿う。
			const double Now = FPlatformTime::Seconds();
			if (Now < DetourUntil)
			{
				Dir = DetourDir;
			}
			else if (Now - WalkCheckAt > 1.0)
			{
				if (FVector2D::Distance(HeroPos(), WalkCheckPos) < 30.0)
				{
					++DetourCount;
					const double Side = ((DetourCount - 1) / 2) % 2 == 0 ? 1.0 : -1.0;
					DetourDir = FVector2D(-Dir.Y, Dir.X) * Side;
					DetourUntil = Now + 1.0;
					Dir = DetourDir;
					UE_LOG(LogEvsGame, Display, TEXT("遊びの試験：引っかかったので横へよける（%d 回目）"), DetourCount);
				}
				WalkCheckPos = HeroPos();
				WalkCheckAt = Now;
			}
			const double YawRad = FMath::DegreesToRadians(ControlYaw());
			const FVector2D Forward(FMath::Cos(YawRad), FMath::Sin(YawRad));
			const FVector2D Right(-Forward.Y, Forward.X);
			const double F = FVector2D::DotProduct(Dir, Forward);
			const double R = FVector2D::DotProduct(Dir, Right);
			auto Set = [this](const FKey& Key, bool bDown) { bDown ? Press(Key) : Release(Key); };
			Set(EKeys::W, F > 0.38);
			Set(EKeys::S, F < -0.38);
			Set(EKeys::D, R > 0.38);
			Set(EKeys::A, R < -0.38);
			return false;
		}
		// キーを押し続ける段は、実時間ではなく、ゲームの中の時間で GameSec たつまで待つ。
		// 1 フレームで進める量には上限があるので、起動直後などに長い 1 フレームが挟まると、
		// 実時間で測ると歩いた量が足りなくなる（2026-12-02 に 1 フレーム約 25 秒の止まりで落ちた）。
		void BeginHold()
		{
			HoldGameStart = GetWorld()->GetTimeSeconds();
			HoldLastReal = FPlatformTime::Seconds();
			HoldLongestFrame = 0.0;
		}
		bool UpdateHold(double GameSec)
		{
			const double Now = FPlatformTime::Seconds();
			HoldLongestFrame = FMath::Max(HoldLongestFrame, Now - HoldLastReal);
			HoldLastReal = Now;
			return GetWorld()->GetTimeSeconds() - HoldGameStart >= GameSec;
		}
		FString HoldText() const
		{
			return FString::Printf(TEXT("ゲームの中の時間 %.1f 秒・いちばん長い 1 フレーム %.2f 秒"), GetWorld()->GetTimeSeconds() - HoldGameStart, HoldLongestFrame);
		}

		FPlayStep WalkStep(const FString& Label, TFunction<FVector2D()> TargetCm, double StopCm, double TimeoutSec)
		{
			TimeoutSec *= WalkTimeScale;
			FPlayStep Step;
			Step.Label = Label;
			Step.Begin = [this]() { ResetWalk(); bWalkPathAllowed = true; };
			Step.Update = [this, TargetCm, StopCm](double) { return WalkTowards(TargetCm(), StopCm); };
			Step.Check = [this, TargetCm, StopCm](FString& Detail)
			{
				const double Dist = FVector2D::Distance(HeroPos(), TargetCm());
				Detail = FString::Printf(TEXT("目標まで %.1fm"), Dist / 100.0);
				if (Dist > StopCm + 50.0)
				{
					// 着かなかったときだけ、止まっている訳を分けるための様子を足す。
					const AEvsPlayerCharacter* H = Hero();
					const AEvsPlayerController* C = EvsController();
					const AEvsGameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AEvsGameMode>() : nullptr;
					Detail += FString::Printf(TEXT("・主人公 (%.0f, %.0f)・倒れている %d・速さ %.0f・マウスの歩き %d・会話の窓 %d・移動を受けない %d・向き %.0f 度"),
						HeroPos().X, HeroPos().Y, H && H->IsDown(), H ? H->GetVelocity().Size2D() : -1.0, C && C->HasMouseWalk(), GM && GM->IsDialogueOpen(),
						PC() && PC()->IsMoveInputIgnored(), ControlYaw());
					if (!WalkPathNote.IsEmpty())
					{
						Detail += FString::Printf(TEXT("・道探し：%s（残りの点 %d）"), *WalkPathNote, WalkPath.Num());
						// 行く手をふさいでいる物：主人公の体の形を、次の道の点（無ければ目標）へ 3m 滑らせて、最初に当たった物を書く。
						if (H && GetWorld())
						{
							const FVector2D Next = WalkPath.Num() > 0 ? WalkPath[0] : TargetCm();
							const FVector From = H->GetActorLocation();
							const FVector2D Way = (Next - FVector2D(From.X, From.Y)).GetSafeNormal();
							FHitResult Hit;
							FCollisionQueryParams Q(SCENE_QUERY_STAT(EvsPlayTestBlocker), false, H);
							const UCapsuleComponent* Capsule = H->GetCapsuleComponent();
							const FCollisionShape Shape = Capsule ? Capsule->GetCollisionShape() : FCollisionShape::MakeCapsule(35.f, 90.f);
							if (GetWorld()->SweepSingleByChannel(Hit, From, From + FVector(Way.X, Way.Y, 0.0) * 300.0, FQuat::Identity, ECC_Pawn, Shape, Q))
							{
								const AActor* A = Hit.GetActor();
								Detail += FString::Printf(TEXT("・行く手の物 %s（%s・%s）%.0fcm 先・当たった面の傾き %.0f 度"),
									A ? *A->GetName() : TEXT("-"), A ? *A->GetClass()->GetName() : TEXT("-"),
									Hit.Component.IsValid() ? *Hit.Component->GetName() : TEXT("-"), Hit.Distance,
									FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(Hit.ImpactNormal.Z, -1.0, 1.0))));
								// 形と高さ：当たった所の高さ、主人公の足元、地面の高さの関数の値、当たった物の形と大きさ。
								const UEvsGroundSubsystem* G = WorldSub<UEvsGroundSubsystem>();
								const UStaticMeshComponent* SMC = Cast<UStaticMeshComponent>(Hit.Component.Get());
								const FBox B = Hit.Component.IsValid() ? Hit.Component->Bounds.GetBox() : FBox(ForceInit);
								Detail += FString::Printf(TEXT("・当たった高さ %.0f・足元 %.0f・地面の関数 %.0f・形 %s・大きさ (%.0f, %.0f, %.0f) 中心 (%.0f, %.0f, %.0f)"),
									Hit.ImpactPoint.Z, From.Z - (Capsule ? Capsule->GetScaledCapsuleHalfHeight() : 90.f), G ? G->GetGroundZ(From.X, From.Y) : -1.0,
									SMC && SMC->GetStaticMesh() ? *SMC->GetStaticMesh()->GetName() : TEXT("-"),
									B.GetSize().X, B.GetSize().Y, B.GetSize().Z, B.GetCenter().X, B.GetCenter().Y, B.GetCenter().Z);
							}
							else
							{
								Detail += TEXT("・行く手に当たる物は無い");
							}
						}
					}
				}
				return Dist <= StopCm + 50.0;
			};
			Step.MinWaitSec = 0.0;
			Step.TimeoutSec = TimeoutSec;
			return Step;
		}

		// ---------------- 段階 ----------------

		void BuildSteps();

		bool Tick()
		{
			if (!GetWorld() || !GameMode.IsValid())
			{
				Finish(TEXT("ワールドが無くなった"));
				return false;
			}
			// 試験の作りの誤りなどで止まったままにならないよう、全体の時間で打ち切る。
			if (FPlatformTime::Seconds() - RunStart > MaxRunSec)
			{
				Finish(FString::Printf(TEXT("全体の時間切れ（%.0f 秒）。%d 段階目「%s」で止まった"), MaxRunSec, Index + 1, Steps.IsValidIndex(Index) ? *Steps[Index].Label : TEXT("-")));
				return false;
			}
			for (int32 I = PendingReleases.Num() - 1; I >= 0; --I)
			{
				if (--PendingReleases[I].Value <= 0)
				{
					Release(PendingReleases[I].Key);
					PendingReleases.RemoveAt(I);
				}
			}
			if (Index >= Steps.Num())
			{
				Finish(FString());
				return false;
			}
			// 暗転の間は押下が捨てられ、画面もまだ切り替わらない。明け終わるまで、確かめも次の段も待つ。
			if (const UEvsScreenFlowSubsystem* FadeFlow = WorldSub<UEvsScreenFlowSubsystem>(); FadeFlow && FadeFlow->IsFading())
			{
				return true;
			}
			FPlayStep& Step = Steps[Index];
			const double Now = FPlatformTime::Seconds();
			if (!bStarted)
			{
				bStarted = true;
				bUpdateFinished = false;
				StepStart = Now;
				StepWaitSec = 0.0;
				LastTickAt = Now;
				if (Step.Begin)
				{
					Step.Begin();
				}
				return true;
			}
			const double Elapsed = Now - StepStart;
			// 重いコマの間、ゲームの中の時間はほとんど進まない。実際の時間で待つと、動きが終わる前に確かめてしまう。
			StepWaitSec += FMath::Min(Now - LastTickAt, 1.0 / 30.0);
			LastTickAt = Now;
			bool bReady = StepWaitSec >= Step.MinWaitSec;
			if (Step.Update && !bUpdateFinished)
			{
				const bool bDone = Step.Update(Elapsed);
				if (!bDone && Elapsed < Step.TimeoutSec)
				{
					return true;
				}
				bUpdateFinished = true;
			}
			if (Step.Update)
			{
				bReady = true;
			}
			if (!bReady || PendingReleases.Num() > 0)
			{
				return true;
			}
			if (!Step.ShotName.IsEmpty())
			{
				Shot(Step.ShotName);
			}
			FString Detail;
			const bool bTimedOut = Step.Update && Elapsed >= Step.TimeoutSec;
			bool bOk = Step.Check ? Step.Check(Detail) : true;
			if (bTimedOut && !bOk)
			{
				Detail = FString::Printf(TEXT("時間切れ（%.0f 秒）。%s"), Step.TimeoutSec, *Detail);
			}
			if (!bKeepHeldOnce)
			{
				ReleaseAll();
			}
			bKeepHeldOnce = false;
			const FString Line = FString::Printf(TEXT("遊びの試験 %02d「%s」→ %s：%s ／ お知らせ：%s"),
				Index + 1, *Step.Label, bOk ? TEXT("合格") : TEXT("不合格"), *Detail, *RecentNotices(2));
			UE_LOG(LogEvsGame, Display, TEXT("%s"), *Line);
			Lines.Add(Line);
			Failed += bOk ? 0 : 1;
			++Index;
			bStarted = false;
			bUpdateFinished = false;
			return true;
		}

		// ---------------- 周と周の間（2 時間の周だけ。仕様書 20.08.03）----------------

		// 開いている窓と画面を 1 つずつ閉じる。遊ぶ画面で動いていれば true。
		bool CloseToPlaying()
		{
			UEvsScreenFlowSubsystem* Flow = WorldSub<UEvsScreenFlowSubsystem>();
			AEvsGameMode* Mode = GameMode.Get();
			if (!Flow || !Mode)
			{
				return false;
			}
			if (Mode->IsCinematicPlaying() && Mode->SkipScript())
			{
				return false;
			}
			if (Mode->IsDialogueOpen())
			{
				Mode->CloseDialogue();
				return false;
			}
			switch (EvsBenchPlan::NextRestore(Flow->GetState().Screen))
			{
			case EvsBenchPlan::ERestore::OpenMenu: return !WorldPaused();	// 遊ぶ画面
			case EvsBenchPlan::ERestore::ReturnToTitle: Flow->CloseMenu(); return false;
			case EvsBenchPlan::ERestore::CloseSaveSlots: Flow->CloseSaveSlots(); return false;
			case EvsBenchPlan::ERestore::CloseShop: Flow->CloseShop(); return false;
			case EvsBenchPlan::ERestore::CloseGuildMenu: Flow->CloseGuildMenu(); return false;
			case EvsBenchPlan::ERestore::CloseQuestOffer: Flow->CloseQuestOffer(); return false;
			default: return false;
			}
		}
		static FString SlotPath(int32 Slot) { return UEvsSaveSubsystem::GetSlotPath(UEvsSaveSubsystem::SlotName(Slot)); }
		static void DeleteSlots()
		{
			for (int32 Slot = 0; Slot < EvsSave::SlotCount; ++Slot)
			{
				IFileManager::Get().Delete(*SlotPath(Slot), false, true, true);
			}
		}
		// いまの状態を枠 1 へ記録し、中身を文にして返す（書いた時刻は除く）。記録できなければ空。
		FString StateText()
		{
			FString Message;
			FString Json;
			FEvsSaveData Data;
			if (!GameMode->SaveToSlotIndex(0, Message) || !FFileHelper::LoadFileToString(Json, *SlotPath(0)) || !EvsSave::FromJson(Json, Data, Message))
			{
				return FString();
			}
			Data.SavedAt.Reset();
			FString Text;
			return EvsSave::ToJson(Data, Text) ? Text : FString();
		}
		// 障害の後も、W の入力が主人公に届く（壁ぎわでも分かるよう、位置ではなく加速で見る）。
		void AddStillPlayableStep(const FString& After)
		{
			Steps.Add({ After + TEXT("の後も、W で動ける"),
				[this]() { bMoveAccepted = false; BeginHold(); Press(EKeys::W); },
				[this](double)
				{
					bMoveAccepted |= Hero() && !Hero()->GetCharacterMovement()->GetCurrentAcceleration().IsNearlyZero();
					return UpdateHold(1.0);
				},
				[this](FString& D) { D = FString::Printf(TEXT("動きの入力が届いた %d・止まっている %d"), bMoveAccepted, WorldPaused()); return bMoveAccepted && !WorldPaused(); }, 0.0, 30.0 });
		}
		void AddFaultSteps(const TArray<EvsBenchPlan::EFault>& Faults)
		{
			if (Faults.Num() > 0)
			{
				Steps.Add({ TEXT("障害の準備：窓を閉じて、遊ぶ画面にする"), nullptr, [this](double) { return CloseToPlaying(); },
					[this](FString& D) { D = FString::Printf(TEXT("画面 %d（1 遊ぶ）・止まっている %d"), (int32)Screen(), WorldPaused()); return Screen() == EEvsScreen::Playing && !WorldPaused(); }, 0.0, 30.0 });
			}
			for (const EvsBenchPlan::EFault Fault : Faults)
			{
				switch (Fault)
				{
				case EvsBenchPlan::EFault::SaveFailure:
					Steps.Add({ TEXT("障害：記録の失敗では、前の記録がそのまま残り、書けなかったと分かる"),
						[this]()
						{
							// 書きかけのファイルと同じ名前のフォルダーを置いて、書けなくする（利用者の枠には触らない）。
							const FString Block = SlotPath(0) + TEXT(".tmp");
							FString Message;
							FString Before;
							FString After;
							FaultMessage.Reset();
							bFaultOk = GameMode->SaveToSlotIndex(0, Message) && FFileHelper::LoadFileToString(Before, *SlotPath(0)) && IFileManager::Get().MakeDirectory(*Block, true);
							bFaultOk = bFaultOk && !GameMode->SaveToSlotIndex(0, FaultMessage);
							IFileManager::Get().DeleteDirectory(*Block, false, true);
							const UEvsSaveSubsystem* Save = GameSub<UEvsSaveSubsystem>();
							bFaultOk = bFaultOk && FFileHelper::LoadFileToString(After, *SlotPath(0)) && After == Before
								&& Save && Save->ReadSummary(UEvsSaveSubsystem::SlotName(0)).bReadable;
						}, nullptr,
						[this](FString& D) { D = FString::Printf(TEXT("前の記録が残った %d・文 %s"), bFaultOk, *FaultMessage); return bFaultOk && FaultMessage.Contains(TEXT("記録できませんでした")); } });
					AddStillPlayableStep(TEXT("記録の失敗"));
					Steps.Add({ TEXT("記録の失敗の後、もう一度記録すると書ける"), [this]() { bFaultOk = GameMode->SaveToSlotIndex(0, FaultMessage); }, nullptr,
						[this](FString& D) { D = FaultMessage; return bFaultOk; } });
					break;
				case EvsBenchPlan::EFault::BrokenSave:
					Steps.Add({ TEXT("障害：壊れた記録は読めず、いまの遊びは変わらない"),
						[this]()
						{
							const FString Before = StateText();
							FaultMessage.Reset();
							bFaultOk = !Before.IsEmpty() && FFileHelper::SaveStringToFile(TEXT("{ \"FormatVersion\": 1, \"Roster\": "), *SlotPath(1), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
							bFaultOk = bFaultOk && !GameMode->LoadFromSlotIndex(1, FaultMessage) && StateText() == Before;
							IFileManager::Get().Delete(*SlotPath(1), false, true, true);
						}, nullptr,
						[this](FString& D) { D = FString::Printf(TEXT("変わらない %d・文 %s"), bFaultOk, *FaultMessage); return bFaultOk && FaultMessage.Contains(TEXT("読み込めませんでした")); } });
					AddStillPlayableStep(TEXT("壊れた記録"));
					break;
				case EvsBenchPlan::EFault::PadLost:
					Steps.Add({ TEXT("障害：コントローラーが抜けると、メニューが開いて止まり、知らせが出る"),
						[this]() { if (AEvsPlayerController* Evs = EvsController()) { Evs->HandleGamepadLost(); } }, nullptr,
						[this](FString& D)
						{
							D = FString::Printf(TEXT("画面 %d（2 メニュー）・止まっている %d・お知らせ %s"), (int32)Screen(), WorldPaused(), *RecentNotices());
							return Screen() == EEvsScreen::Menu && WorldPaused() && RecentNotices().Contains(TEXT("コントローラーが外れました"));
						} });
					Steps.Add({ TEXT("コントローラーが抜けた後、Esc でメニューを閉じると動き出す"), [this]() { Tap(EKeys::Escape); }, nullptr,
						[this](FString& D) { D = FString::Printf(TEXT("画面 %d（1 遊ぶ）・止まっている %d"), (int32)Screen(), WorldPaused()); return Screen() == EEvsScreen::Playing && !WorldPaused(); } });
					AddStillPlayableStep(TEXT("コントローラーが抜けた"));
					break;
				default:
					break;
				}
			}
		}
		// 次の周が前の周と同じ所から始まるよう、記録・設定・カメラを戻し、メニューから題名へ戻る。
		// 名簿・持ち物・進行・主人公の場所は、題名の「はじめから」が最初へ戻す（AEvsGameMode::ResetForNewGame）。
		void AddRestoreStep(const FRotator& View)
		{
			Steps.Add({ TEXT("次の周の準備：記録と設定を消し、題名へ戻る"),
				[this, View]()
				{
					PointerOff();
					DeleteSlots();	// 読める記録があると、題名が「つづきから」を選んで始まる
					if (UEvsSettingsSubsystem* Settings = GameSub<UEvsSettingsSubsystem>())
					{
						Settings->ResetToDefaults();
					}
					if (Hero() && PC())
					{
						Hero()->ZoomInput(EvsCamera::ArmMaxCm);	// 下限（標準の距離）まで寄せる
						PC()->SetControlRotation(View);
					}
				},
				[this](double)
				{
					UEvsScreenFlowSubsystem* Flow = WorldSub<UEvsScreenFlowSubsystem>();
					if (!Flow)
					{
						return false;
					}
					switch (EvsBenchPlan::NextRestore(Flow->GetState().Screen))
					{
					case EvsBenchPlan::ERestore::Done: return true;
					case EvsBenchPlan::ERestore::ReturnToTitle: Flow->ReturnToTitle(); return false;
					case EvsBenchPlan::ERestore::OpenMenu:
						if (CloseToPlaying())
						{
							if (Hero())
							{
								Hero()->ZoomInput(EvsCamera::ArmMaxCm);	// 下限（標準の距離）まで寄せる。場面の窓の間は効かないので、窓を閉じてから
							}
							Flow->OpenMenu(EEvsMenuTab::Settings);
						}
						return false;
					default: CloseToPlaying(); return false;
					}
				},
				[this](FString& D)
				{
					const UEvsScreenFlowSubsystem* Flow = WorldSub<UEvsScreenFlowSubsystem>();
					D = FString::Printf(TEXT("画面 %d（0 題名）・止まっている %d・つづきから %d（0 選べない）"), (int32)Screen(), WorldPaused(), Flow && Flow->CanContinue());
					return Screen() == EEvsScreen::Title && WorldPaused() && Flow && !Flow->CanContinue();
				}, 0.0, 30.0 });
		}

		void Finish(const FString& Abort)
		{
			if (!Abort.IsEmpty())
			{
				++Failed;
				Lines.Add(TEXT("中断：") + Abort);
			}
			const FString Summary = FString::Printf(TEXT("遊びの試験の結果：%d 段階のうち 不合格 %d"), Steps.Num(), Failed);
			UE_LOG(LogEvsGame, Display, TEXT("%s"), *Summary);
			if (OnFinished)
			{
				ReleaseAll();
				OnFinished({ Summary, Abort, Lines, Steps.Num(), Failed });
				return;
			}
			const FString OutPath = ResultPath();
			const FString Text = FString(Failed == 0 ? TEXT("PASS") : TEXT("FAIL")) + TEXT("\n") + Summary + TEXT("\n") + FString::Join(Lines, TEXT("\n")) + TEXT("\n");
			FFileHelper::SaveStringToFile(Text, *OutPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
			FPlatformMisc::RequestExitWithStatus(false, Failed == 0 ? 0 : 1);
		}

		TWeakObjectPtr<AEvsGameMode> GameMode;
		TWeakObjectPtr<UWorld> World;
		TArray<FPlayStep> Steps;
		TArray<FString> Lines;
		TSet<FKey> Held;
		TArray<TPair<FKey, int32>> PendingReleases;
		int32 Index = 0;
		int32 Failed = 0;
		bool bStarted = false;
		bool bUpdateFinished = false;	// Update が終わった（true を返した、または時間切れ）
		double LastTapAt = 0.0;
		int32 AxisFrames = 0;
		// 歩く段階で、引っかかりを見つけるための値
		FVector2D WalkCheckPos = FVector2D::ZeroVector;
		double WalkCheckAt = 0.0;
		double DetourUntil = 0.0;
		FVector2D DetourDir = FVector2D::ZeroVector;
		int32 DetourCount = 0;	// マウスの段階で、入力を送ったフレームの数
		TArray<FVector2D> WalkPath;	// 建物を回り込む道の点（cm）。PlanWalkPath が作る
		bool bWalkPathTried = false;
		bool bWalkPathAllowed = false;	// 目標が動かない段（WalkStep）だけ道を探す
		FString WalkPathNote;	// 道を探した結果（着かなかったときの訳に出す）
		double BattleSeenAt = -1.0;	// 戦闘の段階で、初めて戦闘中と分かった時刻（段階の始めからの秒）
		bool bBattleShot = false;
		double RunStart = 0.0;
		static constexpr double MaxRunSec = 900.0;
		// 歩く速さは秒速 6m から 1.6m に変わった（DEC-336・BaseWalkSpeedCm 600 → 160）。歩く段階の制限時間と押し続けの時間は、この比で延ばす。
		static constexpr double WalkTimeScale = 600.0 / 160.0;
		double StepStart = 0.0;
		double StepWaitSec = 0.0;	// 段が始まってから待った時間。1 コマは 1/30 秒までしか数えない
		double LastTickAt = 0.0;

		// 段階をまたいで覚えておく値
		FVector2D SavedPos = FVector2D::ZeroVector;
		double SavedYaw = 0.0;
		// 押し続ける段で使う。ゲームの中の時間で測り、いちばん長かった 1 フレーム（実時間）も記録する。
		double HoldGameStart = 0.0;
		double HoldLastReal = 0.0;
		double HoldLongestFrame = 0.0;
		float SavedArm = 0.f;
		int32 SavedCount = 0;
		// たまの段階（DEC-223）：試験用に出した敵の単位ID と、投げる前の体力・個数。
		int32 BallEnemyId = 0;
		FName SavedChapter;			// 第 7 章の番人の段の前の章（終えたら戻す）
		int32 SavedChapterStep = 0;
		bool bGuardBallQueued = false;	// 番人へたまを投げられたか（観測点）
		bool bGuardHpSet = false;
		float GuardHealedBefore = 0.f;	// 回復の合計（観測点）
		FString GuardHpTrace;			// 投げた後の番人の体力の移り（観測点）
		int32 ZoneMaxMode = 0;			// 第 8 章のゾーンの逃げ場の動きで、見えた一番大きい段（観測点）
		float ZoneHpSet = 0.f;			// 逃げ場の段の初めに下げた体力
		float ZoneHpBest = 0.f;			// 逃げ場で取り戻した体力の一番大きい値
		FString ZoneTrace;				// 逃げ場の動きの移り（観測点）
		float BallEnemyHpBefore = 0.f;
		int32 BallCountBefore = 0;
		FName SoldItem;		// 店で売った品（DEC-184）
		double WalkedBeforeLoad = 0.0;	// 記録の後、読み込む前に S で歩けた速さ（cm/秒。ゲームの中の時間で測る）
		double WalkStartedAt = 0.0;
		FVector2D WalkStartedPos = FVector2D::ZeroVector;
		// 古い入力の段（仕様書 15.04、DEC：画面から戻ったとき古い入力で動かない）：段の進み具合と、画面を閉じたときの位置。
		int32 StaleStage = 0;
		FVector2D StaleClosedAt = FVector2D::ZeroVector;
		int32 SoldPrice = 0;
		int32 SavedGold = 0;
		int32 SavedDay = 0;
		int32 ExpectedInnDays = 0;
		int32 ExpectedInnGold = 0;
		int32 SavedInnFee = 0;
		int32 SavedKills = 0;
		int32 SavedLevels = 0;
		int32 SavedQuest = 0;
		int32 SavedPotions = 0;
		// 行動ブロックの編集の段階の値
		int32 SavedLineCount = 0;
		int32 SavedPersonId = 0;	// 管理画面で選んだ仲間（DEC-171）
		int32 PadSavedPerson = 0;	// コントローラーの十字キーの段で、押す前に選んでいた仲間（DEC-222）
		FName SavedRole;
		TArray<FEvsBehaviorProgram> SavedPrograms;
		int32 SavedBlockId = -1;
		EEvsCondition SavedCondition = EEvsCondition::Always;
		float SavedParam = 0.f;
		// 体当たりの回数（戦闘の段階の始め）
		int32 SavedBumps = 0;
		// メニューの間に、マウスの操作がゲームへ届かないかの段（仕様書 15.02.03）
		int32 SavedBalls = 0;
		// 周と周の間の障害の段（仕様書 20.08.03）
		bool bFaultOk = false;
		bool bMoveAccepted = false;
		FString FaultMessage;
	};

	// ---------------- 2 時間の周（-EvsPlayTestMinutes。仕様書 20.08.01〜20.08.03）----------------

	// 遊びの試験の 1 周を繰り返し、周と周の間に障害を入れる。1 秒ごとにメモリを読み、1 分ごとに 1 行、周ごとにまとめを書く。
	class FSoakRunner : public TSharedFromThis<FSoakRunner>
	{
	public:
		FSoakRunner(AEvsGameMode* InGameMode, double Minutes) : GameMode(InGameMode), TotalSeconds(Minutes * 60.0) {}

		void Run()
		{
			StartAt = FPlatformTime::Seconds();
			const APlayerController* Controller = GameMode->GetWorld()->GetFirstPlayerController();
			StartView = Controller ? Controller->GetControlRotation() : FRotator::ZeroRotator;
			for (const FString& File : { MinutePath(), JsonPath() })
			{
				IFileManager::Get().Delete(*File, false, true, true);	// 前の回の結果と取り違えないように
			}
			const TSharedRef<FSoakRunner> Self = AsShared();
			FTSTicker::GetCoreTicker().AddTicker(TEXT("EvsPlayTestSoak"), static_cast<float>(EvsPerf::MemorySampleIntervalSec), [Self](float) { return Self->Sample(); });
			StartLap();
		}

	private:
		static FString MinutePath() { return FPaths::GetPath(ResultPath()) / TEXT("soak_minutes.jsonl"); }
		static FString JsonPath() { return FPaths::GetPath(ResultPath()) / TEXT("soak.json"); }
		double Elapsed() const { return FPlatformTime::Seconds() - StartAt; }

		bool Sample()
		{
			if (bFinished)
			{
				return false;
			}
			const FEvsMemorySample Now = EvsBenchRun::TakeMemorySample(StartAt);
			Samples.Add(Now);
			if (Now.Seconds >= NextMinute * 60.0)
			{
				EvsBenchRun::AppendMinuteLine(MinutePath(), GameMode.Get(), Now, LapsDone + 1, bInGap ? TEXT("周の間") : TEXT("遊び"));
				NextMinute = FMath::FloorToInt32(Now.Seconds / 60.0) + 1;
			}
			return true;
		}

		void StartLap()
		{
			bInGap = false;
			const TSharedRef<FPlayTestRunner> Lap = MakeShared<FPlayTestRunner>(GameMode.Get());
			Lap->bTakeShots = LapsDone == 0;	// 画像は 1 周目だけ（重ねて撮ると、記録の置き場所と時間を使う）
			Lap->OnFinished = [Self = AsShared()](const FPlayTestRunner::FOutcome& Outcome) { Self->OnLapFinished(Outcome); };
			Lap->Run();
		}

		void OnLapFinished(const FPlayTestRunner::FOutcome& Outcome)
		{
			++LapsDone;
			AddOutcome(FString::Printf(TEXT("%d 周目"), LapsDone), Outcome);
			if (!Outcome.Abort.IsEmpty())
			{
				Finish(FString::Printf(TEXT("%d 周目が途中で止まった：%s"), LapsDone, *Outcome.Abort));
				return;
			}
			bMore = EvsBenchPlan::ShouldStartSoakLap(LapsDone, Elapsed(), TotalSeconds);
			const TArray<EvsBenchPlan::EFault> Faults = EvsBenchPlan::FaultsDue(FaultsDone, Elapsed(), TotalSeconds, !bMore);
			if (!bMore && Faults.Num() == 0)
			{
				Finish(FString());
				return;
			}
			FaultsDone += Faults.Num();
			FString Name = FString::Printf(TEXT("%d 周目の後"), LapsDone);
			for (const EvsBenchPlan::EFault Fault : Faults)
			{
				Name += FString(TEXT("・")) + EvsBenchPlan::FaultName(Fault);
			}
			bInGap = true;
			const TSharedRef<FPlayTestRunner> Gap = MakeShared<FPlayTestRunner>(GameMode.Get());
			Gap->bTakeShots = false;
			Gap->OnFinished = [Self = AsShared(), Name](const FPlayTestRunner::FOutcome& GapOutcome) { Self->OnGapFinished(Name, GapOutcome); };
			Gap->RunGap(Faults, bMore ? TOptional<FRotator>(StartView) : TOptional<FRotator>());
		}

		void OnGapFinished(const FString& Name, const FPlayTestRunner::FOutcome& Outcome)
		{
			AddOutcome(Name, Outcome);
			if (!Outcome.Abort.IsEmpty())
			{
				Finish(FString::Printf(TEXT("%sで止まった：%s"), *Name, *Outcome.Abort));
			}
			else if (bMore)
			{
				StartLap();
			}
			else
			{
				Finish(FString());
			}
		}

		// まとめを 1 行足す。不合格の段は、いつ・何の操作だったかを追えるよう、そのまま残す（20.08.03.01）。
		void AddOutcome(const FString& Name, const FPlayTestRunner::FOutcome& Outcome)
		{
			FailedSteps += Outcome.Failed;
			Lines.Add(FString::Printf(TEXT("%s（始めから %.0f 秒・メモリ %.2f GB）：%s"), *Name, Elapsed(),
				FPlatformMemory::GetStats().UsedPhysical / (1024.0 * 1024.0 * 1024.0), *Outcome.Summary));
			for (const FString& Line : Outcome.Lines)
			{
				if (Line.Contains(TEXT("→ 不合格")) || Line.StartsWith(TEXT("中断")))
				{
					Lines.Add(TEXT("  ") + Line);
				}
			}
			UE_LOG(LogEvsGame, Display, TEXT("長い遊びの試験：%s"), *Lines.Last());
		}

		void Finish(const FString& StopReason)
		{
			bFinished = true;
			FEvsMemoryVerdict Memory;
			const TSharedRef<FJsonObject> Object = EvsBenchRun::MakeMemoryJson(Samples, TEXT("遊びの試験を繰り返した。GPU はテクスチャの分だけ"), &Memory);
			const bool bStopped = !StopReason.IsEmpty() || FailedSteps > 0;
			const bool bPass = EvsBenchPlan::JudgeRound(bStopped, Memory) != EvsBenchPlan::EResult::Fail;	// 短い確かめで増え方を判定できないだけなら、不合格にしない
			const FString Summary = FString::Printf(TEXT("長い遊びの試験：%d 周・%.1f 分・不合格の段 %d・障害 %d 種・メモリの増え方の判定 %s%s"), LapsDone, Elapsed() / 60.0, FailedSteps, FaultsDone,
				!Memory.bGrowthJudged ? TEXT("なし（30 分に足りない）") : Memory.bGrowthOk ? TEXT("合格") : TEXT("不合格"), StopReason.IsEmpty() ? TEXT("") : *(TEXT("・") + StopReason));
			Object->SetStringField(TEXT("verdict"), bPass ? TEXT("pass") : TEXT("fail"));
			Object->SetStringField(TEXT("stopped"), StopReason);
			Object->SetNumberField(TEXT("requestedMinutes"), TotalSeconds / 60.0);
			Object->SetNumberField(TEXT("lapsDone"), LapsDone);
			Object->SetNumberField(TEXT("faultsDone"), FaultsDone);
			Object->SetNumberField(TEXT("failedSteps"), FailedSteps);
			EvsBenchRun::WriteJson(Object, JsonPath());
			const FString Text = FString(bPass ? TEXT("PASS") : TEXT("FAIL")) + TEXT("\n") + Summary + TEXT("\n") + FString::Join(Lines, TEXT("\n")) + TEXT("\n");
			FFileHelper::SaveStringToFile(Text, *ResultPath(), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
			UE_LOG(LogEvsGame, Display, TEXT("%s"), *Summary);
			FPlatformMisc::RequestExitWithStatus(false, bPass ? 0 : 1);
		}

		TWeakObjectPtr<AEvsGameMode> GameMode;
		double TotalSeconds = 0.0;
		double StartAt = 0.0;
		FRotator StartView = FRotator::ZeroRotator;
		TArray<FEvsMemorySample> Samples;
		TArray<FString> Lines;
		int32 LapsDone = 0;
		int32 FaultsDone = 0;
		int32 FailedSteps = 0;
		int32 NextMinute = 0;
		bool bInGap = false;
		bool bMore = false;
		bool bFinished = false;
	};

	void FPlayTestRunner::BuildSteps()
	{
		const FEvsScenarioDef* Def = Scenario();
		if (!Def)
		{
			return;
		}
		auto FindTalker = [Def](int32 I) { return Def->Talkers.IsValidIndex(I) ? Def->Talkers[I] : FEvsTalkerDef(); };
		auto FindChest = [Def](FName Item) -> FEvsChestDef
		{
			const FEvsChestDef* Found = Def->Chests.FindByPredicate([Item](const FEvsChestDef& C) { return C.Item == Item; });
			return Found ? *Found : FEvsChestDef();
		};
		auto FindService = [Def](EEvsServiceKind Kind) -> FEvsServiceDef
		{
			const FEvsServiceDef* Found = Def->Services.FindByPredicate([Kind](const FEvsServiceDef& S) { return S.Kind == Kind; });
			return Found ? *Found : FEvsServiceDef();
		};
		const FEvsTalkerDef Talker = FindTalker(0);
		const FEvsChestDef Sword = FindChest(TEXT("old_sword"));
		const FEvsChestDef Armor = FindChest(TEXT("rough_armor"));
		const FEvsServiceDef Shop = FindService(EEvsServiceKind::Shop);
		const FEvsServiceDef Inn = FindService(EEvsServiceKind::Inn);
		const FEvsServiceDef Recruiter = FindService(EEvsServiceKind::Recruiter);
		const FEvsServiceDef Vault = FindService(EEvsServiceKind::SoulVault);
		const FEvsServiceDef Guild = FindService(EEvsServiceKind::Guild);
		const FEvsEnemyGroupDef Enemies = Def->EnemyGroups.Num() > 0 ? Def->EnemyGroups[0] : FEvsEnemyGroupDef();
		const FName Potion(TEXT("potion"));

		// 1. 題名
		Steps.Add({ TEXT("題名画面が出て、ゲームが止まっている"), nullptr, nullptr,
			[this](FString& D) { D = FString::Printf(TEXT("画面 %d（0 題名）・止まっている %d"), (int32)Screen(), WorldPaused()); return Screen() == EEvsScreen::Title && WorldPaused(); }, 2.0 });
		Steps.Add({ TEXT("題名で W を押しても、主人公は動かない"),
			[this]() { SavedPos = HeroPos(); Press(EKeys::W); }, nullptr,
			[this](FString& D) { const double Moved = FVector2D::Distance(SavedPos, HeroPos()); D = FString::Printf(TEXT("動いた距離 %.0fcm"), Moved); return Moved < 10.0; }, 1.0 });
		// 途中で止まった前の回の記録が残っていると、題名は「つづきから」を選んで始まる（その記録は、この試験の始めに消している）。
		Steps.Add({ TEXT("題名で ↑ を押して「はじめから」を選ぶ"),
			[this]()
			{
				const UEvsScreenFlowSubsystem* Flow = WorldSub<UEvsScreenFlowSubsystem>();
				if (Flow && Flow->GetState().TitleCursor != 0)
				{
					Tap(EKeys::Up);
				}
			}, nullptr,
			[this](FString& D)
			{
				const UEvsScreenFlowSubsystem* Flow = WorldSub<UEvsScreenFlowSubsystem>();
				D = FString::Printf(TEXT("選んでいる行 %d（0 はじめから）"), Flow ? Flow->GetState().TitleCursor : -1);
				return Flow && Flow->GetState().TitleCursor == 0;
			}, 0.5 });
		Steps.Add({ TEXT("Enter で「はじめから」を選ぶと、名前の画面を通らず遊び始める（主人公の名前は伏せたまま「主人公」。DEC-216）"), [this]() { Tap(EKeys::Enter); }, nullptr,
			[this](FString& D)
			{
				const UEvsPartySubsystem* Party = GameSub<UEvsPartySubsystem>();
				const FEvsPartyMember* Hero = Party ? EvsParty::FindProtagonist(Party->GetRoster()) : nullptr;
				D = FString::Printf(TEXT("画面 %d（1 遊ぶ）・止まっている %d・名前 %s・装備 %s/%s/%s"), (int32)Screen(), WorldPaused(), Hero ? *Hero->Name : TEXT("?"),
					Hero ? *Hero->Weapon.ToString() : TEXT("?"), Hero ? *Hero->Armor.ToString() : TEXT("?"), Hero ? *Hero->Shield.ToString() : TEXT("?"));
				// 主人公は原作の初期装備（たんけん・ぬののふく・せともののたて。DEC-220）を付けて始まる。
				return Screen() == EEvsScreen::Playing && !WorldPaused() && Hero && Hero->Name == TEXT("主人公")
					&& Hero->Weapon == FName(TEXT("eq_tanken")) && Hero->Armor == FName(TEXT("eq_nuno_fuku")) && Hero->Shield == FName(TEXT("eq_setomono_tate"));
			}, 0.5 });

		// 物語の仲間は章の手順で加わる（DEC-355(1)）。この試験は章を進めないので、先に 10 人を足しておく。
		Steps.Add({ TEXT("試験の準備：物語の仲間 10 人を加える"),
			[this]()
			{
				if (AEvsGameMode* Mode = GameMode.Get())
				{
					Mode->AddPeopleToRoster({ 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 });
				}
			}, nullptr,
			[this](FString& D) { D = FString::Printf(TEXT("名簿 %d 人（11 のはず）"), RosterCount()); return RosterCount() == 11; }, 0.5 });

		// 2. 歩く・カメラ
		Steps.Add({ TEXT("W を押し続けると、カメラの前へ歩く"),
			[this]() { SavedPos = HeroPos(); SavedYaw = ControlYaw(); BeginHold(); Press(EKeys::W); },
			[this](double) { return UpdateHold(1.5 * WalkTimeScale); },
			[this](FString& D)
			{
				const FVector2D Move = HeroPos() - SavedPos;
				const double YawRad = FMath::DegreesToRadians(SavedYaw);
				const double Along = FVector2D::DotProduct(Move, FVector2D(FMath::Cos(YawRad), FMath::Sin(YawRad)));
				D = FString::Printf(TEXT("動いた距離 %.0fcm、うち前へ %.0fcm・%s"), Move.Size(), Along, *HoldText());
				return Along > 300.0 && Along > Move.Size() * 0.9;
			}, 0.0, 120.0 });
		Steps.Add({ TEXT("D を押し続けると、カメラの右へ歩く"),
			[this]() { SavedPos = HeroPos(); SavedYaw = ControlYaw(); BeginHold(); Press(EKeys::D); },
			[this](double) { return UpdateHold(1.0 * WalkTimeScale); },
			[this](FString& D)
			{
				const FVector2D Move = HeroPos() - SavedPos;
				const double YawRad = FMath::DegreesToRadians(SavedYaw);
				const double Along = FVector2D::DotProduct(Move, FVector2D(-FMath::Sin(YawRad), FMath::Cos(YawRad)));
				D = FString::Printf(TEXT("動いた距離 %.0fcm、うち右へ %.0fcm・%s"), Move.Size(), Along, *HoldText());
				return Along > 200.0 && Along > Move.Size() * 0.9;
			}, 0.0, 120.0 });
		Steps.Add({ TEXT("W と S を一緒に押し続けると、打ち消し合って動かない（仕様書 15.01.03）"),
			[this]() { SavedPos = HeroPos(); BeginHold(); Press(EKeys::W); Press(EKeys::S); },
			[this](double) { return UpdateHold(1.0 * WalkTimeScale); },
			[this](FString& D)
			{
				const double Moved = FVector2D::Distance(SavedPos, HeroPos());
				D = FString::Printf(TEXT("動いた距離 %.0fcm・%s"), Moved, *HoldText());
				return Moved < 30.0;
			}, 0.0, 120.0 });
		Steps.Add({ TEXT("W と D を一緒に押し続けると、斜め（前と右の間）へ歩く（仕様書 15.01.03）"),
			[this]() { SavedPos = HeroPos(); SavedYaw = ControlYaw(); BeginHold(); Press(EKeys::W); Press(EKeys::D); },
			[this](double) { return UpdateHold(1.0 * WalkTimeScale); },
			[this](FString& D)
			{
				const FVector2D Move = HeroPos() - SavedPos;
				const double YawRad = FMath::DegreesToRadians(SavedYaw);
				const double Forward = FVector2D::DotProduct(Move, FVector2D(FMath::Cos(YawRad), FMath::Sin(YawRad)));
				const double Right = FVector2D::DotProduct(Move, FVector2D(-FMath::Sin(YawRad), FMath::Cos(YawRad)));
				D = FString::Printf(TEXT("前へ %.0fcm・右へ %.0fcm・%s"), Forward, Right, *HoldText());
				return Forward > 150.0 && Right > 150.0;
			}, 0.0, 120.0 });
		Steps.Add({ TEXT("コントローラーが外れると、メニューを開いてゲームが止まり、知らせが出る（仕様書 15.03.03）"),
			[this]() { if (AEvsPlayerController* Evs = Cast<AEvsPlayerController>(PC())) { Evs->HandleGamepadLost(); } }, nullptr,
			[this](FString& D)
			{
				D = FString::Printf(TEXT("画面 %d（2 メニュー）・止まっている %d・お知らせ %s"), (int32)Screen(), WorldPaused(), *RecentNotices());
				return Screen() == EEvsScreen::Menu && WorldPaused() && RecentNotices().Contains(TEXT("コントローラーが外れました"));
			}, 0.3 });
		Steps.Add({ TEXT("Esc でメニューを閉じると続けられる"), [this]() { Tap(EKeys::Escape); }, nullptr,
			[this](FString& D) { D = FString::Printf(TEXT("画面 %d（1 遊ぶ）・止まっている %d"), (int32)Screen(), WorldPaused()); return Screen() == EEvsScreen::Playing && !WorldPaused(); }, 0.3 });
		Steps.Add({ TEXT("右ボタンを押さずにマウスを右へ動かしても、カメラは回らない（右ドラッグの間だけ回る。DEC-292）"),
			[this]() { SavedYaw = ControlYaw(); AxisFrames = 0; },
			// マウスの入力は「1 フレームで動いた量」なので、時間で送ると回る角度がフレームの速さで変わる。
			// 決まったフレーム数だけ送り、速さに左右されないようにする。
			[this](double) { if (AxisFrames < 30) { SendKey(EKeys::MouseX, IE_Axis, 4.f); ++AxisFrames; } return AxisFrames >= 30; },
			[this](FString& D) { const double Turned = FRotator::NormalizeAxis(ControlYaw() - SavedYaw); D = FString::Printf(TEXT("回った角度 %.1f 度"), Turned); return FMath::Abs(Turned) < 0.5; }, 0.3, 3.0 });
		// 標準の距離は下限（0.9m。DEC-337）なので、寄る前に一度引いておく。
		Steps.Add({ TEXT("寄る試験の準備：ホイールを後ろへ 2 目盛り回して、標準より遠くする"),
			[this]() { SendKey(EKeys::MouseWheelAxis, IE_Axis, -2.f); }, nullptr,
			[this](FString& D) { D = FString::Printf(TEXT("腕の長さ %.0f"), ArmLength()); return ArmLength() > EvsCamera::ArmMinCm + 1.f; }, 0.3 });
		Steps.Add({ TEXT("ホイールを前へ回すと、カメラが寄る"),
			[this]() { SavedArm = ArmLength(); SendKey(EKeys::MouseWheelAxis, IE_Axis, 1.f); }, nullptr,
			[this](FString& D) { D = FString::Printf(TEXT("腕の長さ %.0f → %.0f"), SavedArm, ArmLength()); return ArmLength() < SavedArm - 1.f; }, 0.3 });
		Steps.Add({ TEXT("ホイールを後ろへ回すと、カメラが引く"),
			[this]() { SavedArm = ArmLength(); SendKey(EKeys::MouseWheelAxis, IE_Axis, -1.f); }, nullptr,
			[this](FString& D) { D = FString::Printf(TEXT("腕の長さ %.0f → %.0f"), SavedArm, ArmLength()); return ArmLength() > SavedArm + 1.f; }, 0.3 });
		Steps.Add({ TEXT("ホイールのクリックで、視点が主人公の後ろ・標準の高さへ戻る（仕様書 15.05.03）"),
			[this]() { Tap(EKeys::MiddleMouseButton); }, nullptr,
			[this](FString& D)
			{
				const double HeroYaw = Hero() ? Hero()->GetActorRotation().Yaw : 0.0;
				const double YawGap = FMath::Abs(FRotator::NormalizeAxis(ControlYaw() - HeroYaw));
				const double Pitch = PC() ? FRotator::NormalizeAxis(PC()->GetControlRotation().Pitch) : 0.0;
				D = FString::Printf(TEXT("カメラと主人公の向きの差 %.1f 度・上下 %.1f 度"), YawGap, Pitch);
				return YawGap < 2.0 && FMath::Abs(Pitch - EvsCamera::DefaultPitch) < 2.0;
			}, 0.6 });

		// 3. 話す
		Steps.Add(WalkStep(FString::Printf(TEXT("「%s」まで歩く"), *Talker.Name), [this, Talker]() { return M(Talker.Location); }, 150.0, 30.0));
		Steps.Add({ TEXT("E で話す"), [this]() { Tap(EKeys::E); }, nullptr,
			[this, Talker](FString& D)
			{
				FString Speaker, Line;
				const bool bShown = GameMode.IsValid() && GameMode->GetCurrentDialogue(Speaker, Line);
				// 話しかけのイベントが立てる物語の印（DEC-291。イベントの JSON の flag）。
				const UEvsMasterDataSubsystem* Master = GameSub<UEvsMasterDataSubsystem>();
				const FEvsEventDef* Event = Master ? Master->Get().FindEvent(Talker.Id, TEXT("talk")) : nullptr;
				TArray<FName> Flags;
				if (Event)
				{
					EvsEvent::CollectFlags(*Event, Flags);
				}
				const FName Flag = Flags.Num() > 0 ? Flags[0] : FName(TEXT("（イベントに印が無い）"));
				D = FString::Printf(TEXT("会話「%s：%s」・印 %s %d・画面 %d（4 依頼）"), *Speaker, *Line, *Flag.ToString(), HasFlag(Flag), (int32)Screen());
				return bShown && Speaker == Talker.Name && HasFlag(Flag) && Screen() == EEvsScreen::QuestOffer && WorldPaused();
			} });
		Steps.Add({ TEXT("Enter で依頼を受ける（DEC-183）"), [this]() { Tap(EKeys::Enter); }, nullptr,
			[this](FString& D)
			{
				D = FString::Printf(TEXT("クエストの状態 %d（1 進行中）・画面 %d・止まっている %d"), (int32)QuestState(), (int32)Screen(), WorldPaused());
				return QuestState() == EEvsQuestState::Active && Screen() == EEvsScreen::Playing && !WorldPaused();
			} });

		// 4. 宝箱
		Steps.Add(WalkStep(TEXT("剣の宝箱まで歩く"), [this, Sword]() { return M(Sword.Location); }, 120.0, 30.0));
		Steps.Add({ TEXT("E で宝箱を開ける"), [this, Sword]() { SavedCount = ItemCount(Sword.Item); Tap(EKeys::E); }, nullptr,
			[this, Sword](FString& D)
			{
				const FName Flag(*FString::Printf(TEXT("chest.%s"), *Sword.Id.ToString()));
				D = FString::Printf(TEXT("%s %d → %d・開けた印 %d"), *Sword.Item.ToString(), SavedCount, ItemCount(Sword.Item), HasFlag(Flag));
				return ItemCount(Sword.Item) == SavedCount + Sword.Count && HasFlag(Flag);
			} });
		Steps.Add({ TEXT("同じ宝箱をもう一度調べても、増えない"), [this, Sword]() { SavedCount = ItemCount(Sword.Item); Tap(EKeys::E); }, nullptr,
			[this, Sword](FString& D) { D = FString::Printf(TEXT("%s %d → %d"), *Sword.Item.ToString(), SavedCount, ItemCount(Sword.Item)); return ItemCount(Sword.Item) == SavedCount; } });
		Steps.Add(WalkStep(TEXT("鎧の宝箱まで歩く"), [this, Armor]() { return M(Armor.Location); }, 120.0, 30.0));
		Steps.Add({ TEXT("E で宝箱を開ける"), [this, Armor]() { SavedCount = ItemCount(Armor.Item); Tap(EKeys::E); }, nullptr,
			[this, Armor](FString& D) { D = FString::Printf(TEXT("%s %d → %d"), *Armor.Item.ToString(), SavedCount, ItemCount(Armor.Item)); return ItemCount(Armor.Item) == SavedCount + Armor.Count; } });

		// 5. メニューと装備
		Steps.Add({ TEXT("Tab でメニューを開くと、ゲームが止まる"), [this]() { Tap(EKeys::Tab); }, nullptr,
			[this](FString& D) { D = FString::Printf(TEXT("画面 %d（2 メニュー）・止まっている %d"), (int32)Screen(), WorldPaused()); return Screen() == EEvsScreen::Menu && WorldPaused(); } });
		Steps.Add({ TEXT("メニューの間は W を押しても動かない"), [this]() { SavedPos = HeroPos(); Press(EKeys::W); }, nullptr,
			[this](FString& D) { const double Moved = FVector2D::Distance(SavedPos, HeroPos()); D = FString::Printf(TEXT("動いた距離 %.0fcm"), Moved); return Moved < 10.0; }, 0.8 });
		// メニューの上で押した左ボタンとホイールが、うしろのゲームへ届かない（仕様書 15.02.01・15.02.03）。
		Steps.Add({ TEXT("マウス：メニューの行を左クリックしても、主人公は歩き出さず、たまも減らない"),
			[this]()
			{
				if (UEvsInventorySubsystem* Inv = GameSub<UEvsInventorySubsystem>())
				{
					Inv->AddItem(TEXT("ball_adan"), 1);	// 投げる物が無いと「減らない」を確かめられない（この段の終わりに戻す）
				}
				SavedBalls = ItemCount(TEXT("ball_adan"));
				SavedPos = HeroPos();
				const UEvsPartySubsystem* P = GameSub<UEvsPartySubsystem>();
				const TArray<int32> Rows = P ? P->GetRows() : TArray<int32>();
				if (AEvsPlayerController* C = EvsController(); C && Rows.Num() > 1)
				{
					C->ClickMenuRow(Rows[1]);
				}
				PointAt(ViewSize() * 0.5);
				Tap(EKeys::LeftMouseButton);
			}, nullptr,
			[this](FString& D)
			{
				PointerOff();
				const int32 Balls = ItemCount(TEXT("ball_adan"));
				const double Moved = FVector2D::Distance(SavedPos, HeroPos());
				const bool bWalk = !EvsController() || EvsController()->HasMouseWalk();
				if (UEvsInventorySubsystem* Inv = GameSub<UEvsInventorySubsystem>())
				{
					Inv->RemoveItem(TEXT("ball_adan"), 1);
				}
				D = FString::Printf(TEXT("動いた距離 %.0fcm・マウスで歩く %d・たま %d → %d・画面 %d（2 メニュー）"), Moved, bWalk, SavedBalls, Balls, (int32)Screen());
				return SavedBalls > 0 && Balls == SavedBalls && Moved < 10.0 && !bWalk && Screen() == EEvsScreen::Menu;
			}, 0.8 });
		Steps.Add({ TEXT("マウス：メニューの間にホイールを回しても、カメラの距離は変わらない"),
			[this]() { SavedArm = ArmLength(); SendKey(EKeys::MouseWheelAxis, IE_Axis, -1.f); }, nullptr,
			[this](FString& D) { D = FString::Printf(TEXT("腕の長さ %.0f → %.0f"), SavedArm, ArmLength()); return SavedArm > 0.f && FMath::IsNearlyEqual(ArmLength(), SavedArm, 0.1f); }, 0.3 });
		// パーティーの管理（仕様書 06.07・06.08・14.04、DEC-171）。メニューは「仲間」の項目で開く。
		// マウス（DEC-191）：一覧の行のクリックでその人を選び、「号令の相手」のボタンで相手が切り替わる（2 回で元に戻す）。
		Steps.Add({ TEXT("マウス：仲間の一覧の 3 人目の行をクリックすると、その人を選ぶ"),
			[this]()
			{
				const UEvsPartySubsystem* P = GameSub<UEvsPartySubsystem>();
				const TArray<int32> Rows = P ? P->GetRows() : TArray<int32>();
				SavedPersonId = Rows.Num() > 2 ? Rows[2] : 0;
				if (AEvsPlayerController* PC = Cast<AEvsPlayerController>(GetWorld()->GetFirstPlayerController()))
				{
					PC->ClickMenuRow(SavedPersonId);
				}
			}, nullptr,
			[this](FString& D)
			{
				const UEvsPartySubsystem* P = GameSub<UEvsPartySubsystem>();
				D = FString::Printf(TEXT("選んだ人 %d（%d のはず）"), P ? P->GetSelectedPersonId() : -1, SavedPersonId);
				return P && SavedPersonId != 0 && P->GetSelectedPersonId() == SavedPersonId;
			} });
		Steps.Add({ TEXT("マウス：「号令の相手」のボタンで、相手が「組」に切り替わる"),
			[this]() { if (AEvsPlayerController* PC = Cast<AEvsPlayerController>(GetWorld()->GetFirstPlayerController())) { PC->RunMenuAction(TEXT("target")); } }, nullptr,
			[this](FString& D)
			{
				const UEvsPartySubsystem* P = GameSub<UEvsPartySubsystem>();
				const bool bSquad = P && P->IsOrderToSquad();
				if (AEvsPlayerController* PC = Cast<AEvsPlayerController>(GetWorld()->GetFirstPlayerController()))
				{
					PC->RunMenuAction(TEXT("target"));	// 元に戻す（後ろの段は「選んだ 1 人」を前提にしている）
				}
				D = FString::Printf(TEXT("押した後 %d（1 組）・戻した後 %d（0 1 人）"), bSquad, P && P->IsOrderToSquad());
				return bSquad && P && !P->IsOrderToSquad();
			} });
		Steps.Add({ TEXT("仲間の管理：↓ で仲間を 1 人選ぶ"), [this]() { Tap(EKeys::Down); }, nullptr,
			[this](FString& D)
			{
				const UEvsPartySubsystem* P = GameSub<UEvsPartySubsystem>();
				const FEvsPartyMember* M = P ? EvsParty::Find(P->GetRoster(), P->GetSelectedPersonId()) : nullptr;
				SavedPersonId = M ? M->PersonId : 0;
				D = FString::Printf(TEXT("項目 %d（0 仲間）・選んだ人 %s"), (int32)Tab(), M ? *M->Name : TEXT("-"));
				return Tab() == EEvsMenuTab::Party && M && !M->Protagonist;
			} });
		Steps.Add({ TEXT("G で選んだ仲間を 2 組へ移す"), [this]() { Tap(EKeys::G); }, nullptr,
			[this](FString& D)
			{
				const UEvsPartySubsystem* P = GameSub<UEvsPartySubsystem>();
				const FEvsPartyMember* M = P ? EvsParty::Find(P->GetRoster(), SavedPersonId) : nullptr;
				D = FString::Printf(TEXT("組 %d（2 のはず）"), M ? M->Squad : -1);
				return M && M->Squad == 2;
			} });
		Steps.Add({ TEXT("R で役割（行動の型）を変える"),
			[this]()
			{
				const UEvsPartySubsystem* P = GameSub<UEvsPartySubsystem>();
				const UEvsMasterDataSubsystem* Master = GameSub<UEvsMasterDataSubsystem>();
				const FEvsPartyMember* M = P ? EvsParty::Find(P->GetRoster(), SavedPersonId) : nullptr;
				SavedRole = M && Master ? EvsParty::RoleOf(*M, Master->Get().UnitTypes) : NAME_None;
				Tap(EKeys::R);
			}, nullptr,
			[this](FString& D)
			{
				const UEvsPartySubsystem* P = GameSub<UEvsPartySubsystem>();
				const UEvsMasterDataSubsystem* Master = GameSub<UEvsMasterDataSubsystem>();
				const FEvsPartyMember* M = P ? EvsParty::Find(P->GetRoster(), SavedPersonId) : nullptr;
				const FName Now = M && Master ? EvsParty::RoleOf(*M, Master->Get().UnitTypes) : NAME_None;
				D = FString::Printf(TEXT("役割 %s → %s（表示 %s）"), *SavedRole.ToString(), *Now.ToString(), M ? *M->Role : TEXT("-"));
				return !SavedRole.IsNone() && !Now.IsNone() && Now != SavedRole;
			} });
		Steps.Add({ TEXT("3 で選んだ仲間だけに「待機」（全体の号令は変わらない）"), [this]() { Tap(EKeys::Three); }, nullptr,
			[this](FString& D)
			{
				const UEvsUnitSubsystem* U = WorldSub<UEvsUnitSubsystem>();
				D = FString::Printf(TEXT("選んだ人の号令 %d（2 待機）・全体 %d（0 追従）"), U ? (int32)U->GetOrderFor(SavedPersonId) : -1, U ? (int32)U->GetPartyOrder() : -1);
				return U && U->GetOrderFor(SavedPersonId) == EEvsPartyOrder::Hold && U->GetPartyOrder() == EEvsPartyOrder::Follow;
			} });
		Steps.Add({ TEXT("T で号令の相手を「選んだ人の組」にする"), [this]() { Tap(EKeys::T); }, nullptr,
			[this](FString& D) { const UEvsPartySubsystem* P = GameSub<UEvsPartySubsystem>(); D = FString::Printf(TEXT("組へ %d"), P && P->IsOrderToSquad()); return P && P->IsOrderToSquad(); } });
		Steps.Add({ TEXT("2 で 2 組へ「攻撃」（ほかの組は全体の号令のまま）"), [this]() { Tap(EKeys::Two); }, nullptr,
			[this](FString& D)
			{
				const UEvsUnitSubsystem* U = WorldSub<UEvsUnitSubsystem>();
				const UEvsPartySubsystem* P = GameSub<UEvsPartySubsystem>();
				int32 Others = 0;
				int32 OthersFollow = 0;
				for (const FEvsPartyMember& M : P ? P->GetRoster().Members : TArray<FEvsPartyMember>())
				{
					if (!M.Protagonist && M.Squad != 2)
					{
						++Others;
						OthersFollow += U && U->GetOrderFor(M.PersonId) == EEvsPartyOrder::Follow ? 1 : 0;
					}
				}
				D = FString::Printf(TEXT("選んだ人の号令 %d（1 攻撃）・ほかの組 %d 人のうち追従 %d 人"), U ? (int32)U->GetOrderFor(SavedPersonId) : -1, Others, OthersFollow);
				return U && U->GetOrderFor(SavedPersonId) == EEvsPartyOrder::Attack && OthersFollow == Others;
			} });
		Steps.Add({ TEXT("T で相手を 1 人に戻し、R を押して元の役割へ戻す"), [this]() { Tap(EKeys::T); },
			[this](double Elapsed)
			{
				const UEvsPartySubsystem* P = GameSub<UEvsPartySubsystem>();
				const UEvsMasterDataSubsystem* Master = GameSub<UEvsMasterDataSubsystem>();
				const FEvsPartyMember* M = P ? EvsParty::Find(P->GetRoster(), SavedPersonId) : nullptr;
				if (M && Master && EvsParty::RoleOf(*M, Master->Get().UnitTypes) == SavedRole)
				{
					return true;
				}
				if (Elapsed > 0.1)
				{
					TapAgain(EKeys::R);
				}
				return false;
			},
			[this](FString& D)
			{
				const UEvsPartySubsystem* P = GameSub<UEvsPartySubsystem>();
				const UEvsMasterDataSubsystem* Master = GameSub<UEvsMasterDataSubsystem>();
				const FEvsPartyMember* M = P ? EvsParty::Find(P->GetRoster(), SavedPersonId) : nullptr;
				const FName Now = M && Master ? EvsParty::RoleOf(*M, Master->Get().UnitTypes) : NAME_None;
				D = FString::Printf(TEXT("相手が組 %d（0 のはず）・役割 %s（元 %s）"), P && P->IsOrderToSquad(), *Now.ToString(), *SavedRole.ToString());
				return P && !P->IsOrderToSquad() && Now == SavedRole;
			}, 0.0, 5.0 });
		Steps.Add({ TEXT("→ を押して「装備」の項目へ移る"), nullptr,
			[this](double Elapsed)
			{
				if (Tab() == EEvsMenuTab::Equipment)
				{
					return true;
				}
				if (Elapsed > 0.1)
				{
					TapAgain(EKeys::Right);
				}
				return false;
			},
			[this](FString& D) { D = FString::Printf(TEXT("項目 %d（2 装備）"), (int32)Tab()); return Tab() == EEvsMenuTab::Equipment; }, 0.0, 5.0 });
		Steps.Add({ TEXT("↑ を押して主人公を選ぶ"), nullptr,
			[this](double Elapsed)
			{
				const UEvsPartySubsystem* P = GameSub<UEvsPartySubsystem>();
				const FEvsPartyMember* Hero = Protagonist();
				if (P && Hero && P->GetSelectedPersonId() == Hero->PersonId)
				{
					return true;
				}
				if (Elapsed > 0.1)
				{
					TapAgain(EKeys::Up);
				}
				return false;
			},
			[this](FString& D)
			{
				const UEvsPartySubsystem* P = GameSub<UEvsPartySubsystem>();
				const FEvsPartyMember* Hero = Protagonist();
				D = FString::Printf(TEXT("選んだ人 %d（主人公 %d）"), P ? P->GetSelectedPersonId() : -1, Hero ? Hero->PersonId : -1);
				return P && Hero && P->GetSelectedPersonId() == Hero->PersonId;
			}, 0.0, 5.0 });
		Steps.Add({ TEXT("B でいちばん強い装備を付ける"), [this]() { Tap(EKeys::B); }, nullptr,
			[this, Sword, Armor](FString& D)
			{
				const FEvsPartyMember* P = Protagonist();
				D = FString::Printf(TEXT("主人公の武器 %s・防具 %s"), P ? *P->Weapon.ToString() : TEXT("-"), P ? *P->Armor.ToString() : TEXT("-"));
				// 主人公は始めから たんけん（強さ +4）・ぬののふく（守り +2）を付けている（DEC-220）。強さは「強さ＋守り＋最大体力」で比べる。
				// 古びた剣（+5）と、仮の革鎧（守り +2・最大体力 +10）は強いので、どちらも付け替わる。
				return P && P->Weapon == Sword.Item && P->Armor == Armor.Item;
			} });
		// 行動ブロックの編集（決定記録 DEC-110）。メニューは開いたまま、「行動」の項目へ移って操作する。
		// 「装備」から → を 3 回で「行動」（装備 → クエスト → 会話 → 行動）。閉じるのは次の Esc が、どの項目からでも行う。
		Steps.Add({ TEXT("→ を押して「行動」の項目へ移る"),
			[this]()
			{
				// 後片付けのため、試験で変える前の行動プログラムを覚えておく。
				const UEvsBehaviorEditSubsystem* E = GameSub<UEvsBehaviorEditSubsystem>();
				SavedPrograms = E ? E->GetPrograms() : TArray<FEvsBehaviorProgram>();
			},
			[this](double Elapsed)
			{
				if (Tab() == EEvsMenuTab::Behavior)
				{
					return true;
				}
				if (Elapsed > 0.1)
				{
					TapAgain(EKeys::Right);
				}
				return false;
			},
			[this](FString& D) { D = FString::Printf(TEXT("項目 %d（5 行動）・行の数 %d"), (int32)Tab(), BehaviorLineCount()); return Tab() == EEvsMenuTab::Behavior && BehaviorLineCount() > 0; }, 0.0, 5.0 });
		Steps.Add({ TEXT("N で行動のブロックを足すと、行が 1 つ増える"), [this]() { SavedLineCount = BehaviorLineCount(); Tap(EKeys::N); }, nullptr,
			[this](FString& D) { D = FString::Printf(TEXT("行の数 %d → %d（+1 のはず）"), SavedLineCount, BehaviorLineCount()); return SavedLineCount > 0 && BehaviorLineCount() == SavedLineCount + 1; } });
		Steps.Add({ TEXT("Delete で足したブロックを消すと、行の数が元に戻る"), [this]() { Tap(EKeys::Delete); }, nullptr,
			[this](FString& D) { D = FString::Printf(TEXT("行の数 %d（足す前は %d）"), BehaviorLineCount(), SavedLineCount); return BehaviorLineCount() == SavedLineCount; } });
		Steps.Add({ TEXT("↑↓ で条件の行（もし〜なら）を選ぶ"), nullptr,
			[this](double Elapsed)
			{
				const FEvsBehaviorProgram* P = BehaviorProgram();
				if (!P)
				{
					return true;
				}
				const TArray<FEvsBlockLine> Lines = EvsBehaviorEdit::Flatten(*P);
				const int32 Target = Lines.IndexOfByPredicate([this](const FEvsBlockLine& L) { const FEvsBehaviorBlock* B = BehaviorBlock(L.BlockId); return B && B->Kind == EEvsBlockKind::If; });
				if (Target == INDEX_NONE || BehaviorSelectedLine() == Target)
				{
					return true;
				}
				if (Elapsed > 0.1)
				{
					TapAgain(BehaviorSelectedLine() < Target ? EKeys::Down : EKeys::Up);
				}
				return false;
			},
			[this](FString& D)
			{
				const FEvsBehaviorBlock* B = BehaviorBlock(BehaviorSelectedBlockId());
				D = FString::Printf(TEXT("選んだ行 %d・ブロック %d・条件の行か %d"), BehaviorSelectedLine(), BehaviorSelectedBlockId(), B && B->Kind == EEvsBlockKind::If);
				return B && B->Kind == EEvsBlockKind::If;
			}, 0.0, 5.0 });
		Steps.Add({ TEXT("V で条件の種類を変えられる"),
			[this]()
			{
				SavedBlockId = BehaviorSelectedBlockId();
				const FEvsBehaviorBlock* B = BehaviorBlock(SavedBlockId);
				SavedCondition = B ? B->Condition : EEvsCondition::Always;
				SavedParam = B ? B->Param : 0.f;
				Tap(EKeys::V);
			}, nullptr,
			[this](FString& D)
			{
				const FEvsBehaviorBlock* B = BehaviorBlock(SavedBlockId);
				D = FString::Printf(TEXT("ブロック %d の条件の種類 %d → %d、数値 %.0f → %.0f"), SavedBlockId, (int32)SavedCondition, B ? (int32)B->Condition : -1, SavedParam, B ? B->Param : -1.f);
				return B && B->Kind == EEvsBlockKind::If && B->Condition != SavedCondition;
			} });
		// 後の段階（戦闘など）で、仲間の行動を変えたままにしないよう、種類が一巡して元に戻るまで V を押す（種類は 8 つで一巡）。
		Steps.Add({ TEXT("V を続けて押すと、条件の種類が一巡して元に戻る"), nullptr,
			[this](double Elapsed)
			{
				const FEvsBehaviorBlock* B = BehaviorBlock(SavedBlockId);
				if (!B || B->Condition == SavedCondition)
				{
					return true;
				}
				if (Elapsed > 0.1)
				{
					TapAgain(EKeys::V);
				}
				return false;
			},
			[this](FString& D)
			{
				const FEvsBehaviorBlock* B = BehaviorBlock(SavedBlockId);
				D = FString::Printf(TEXT("条件の種類 %d（元は %d）・数値 %.0f（元は %.0f。種類を変えると数値は初期値になる）"), B ? (int32)B->Condition : -1, (int32)SavedCondition, B ? B->Param : -1.f, SavedParam);
				return B && B->Condition == SavedCondition;
			}, 0.0, 5.0 });
		// 条件の種類を回すと数値が初期値になる（敵の「40m 以内」が「10m 以内」になるなど）。後の戦闘の段階に響かないよう、
		// 試験で変えた行動プログラムを元へ戻し、動いている人物へも反映し直す（試験の後片付け。キー入力ではない）。
		Steps.Add({ TEXT("試験で変えた行動プログラムを元へ戻す（後片付け）"),
			[this]()
			{
				UEvsBehaviorEditSubsystem* E = GameSub<UEvsBehaviorEditSubsystem>();
				AEvsGameMode* Mode = GameMode.Get();
				if (E && Mode && SavedPrograms.Num() > 0)
				{
					E->SetPrograms(SavedPrograms);
					FString Error;
					for (const FEvsBehaviorProgram& Program : SavedPrograms)
					{
						Mode->ApplyBehaviorProgram(Program, Error);
					}
				}
			}, nullptr,
			[this](FString& D)
			{
				const FEvsBehaviorBlock* B = BehaviorBlock(SavedBlockId);
				D = FString::Printf(TEXT("条件の種類 %d・数値 %.0f（元は %d・%.0f）"), B ? (int32)B->Condition : -1, B ? B->Param : -1.f, (int32)SavedCondition, SavedParam);
				return B && B->Condition == SavedCondition && B->Param == SavedParam;
			} });
		// 巻物で魔法を覚える（DEC-224）。メニューの「持ち物」で、ストップのまきものを使い、覚えさせる人を選ぶ。
		// 試験のため、巻物を 1 つ持ち物へ足す（置き場所は未定なので、いまの遊びでは手に入らない）。覚えさせたあとは、名簿を元へ戻す（後片付け）。
		Steps.Add({ TEXT("メニューの「持ち物」の項目へ移り、ストップのまきものを選ぶ"),
			[this]()
			{
				if (UEvsInventorySubsystem* Inv = GameSub<UEvsInventorySubsystem>())
				{
					Inv->AddItem(TEXT("scroll_stop"), 1);
				}
				if (AEvsPlayerController* PC = Cast<AEvsPlayerController>(GetWorld()->GetFirstPlayerController()))
				{
					PC->SelectMenuTab(static_cast<int32>(EEvsMenuTab::Items));
				}
				const UEvsInventorySubsystem* Inv = GameSub<UEvsInventorySubsystem>();
				const UEvsMasterDataSubsystem* Master = GameSub<UEvsMasterDataSubsystem>();
				UEvsPartySubsystem* P = GameSub<UEvsPartySubsystem>();
				if (Inv && Master && P)
				{
					const TArray<const FEvsItemDef*> Owned = EvsInventoryView::Owned(Inv->GetState(), Master->Get().Items);
					const int32 At = Owned.IndexOfByPredicate([](const FEvsItemDef* Item) { return Item->Id == TEXT("scroll_stop"); });
					P->SetItemCursor(At, Owned.Num());
				}
				SavedPersonId = 0;
				if (const UEvsPartySubsystem* Party = GameSub<UEvsPartySubsystem>())
				{
					for (const FEvsPartyMember& Member : Party->GetRoster().Members)
					{
						if (SavedPersonId == 0 && Master && EvsEquipment::JobOf(Member, Master->Get().UnitTypes) == EEvsJob::Priest)
						{
							SavedPersonId = Member.PersonId;	// 神官の仲間（ストップを覚えられる人）
						}
					}
				}
			}, nullptr,
			[this](FString& D)
			{
				const UEvsPartySubsystem* P = GameSub<UEvsPartySubsystem>();
				const UEvsInventorySubsystem* Inv = GameSub<UEvsInventorySubsystem>();
				const UEvsMasterDataSubsystem* Master = GameSub<UEvsMasterDataSubsystem>();
				const TArray<const FEvsItemDef*> Owned = Inv && Master ? EvsInventoryView::Owned(Inv->GetState(), Master->Get().Items) : TArray<const FEvsItemDef*>();
				const bool bOnScroll = P && Owned.IsValidIndex(P->GetItemCursor()) && Owned[P->GetItemCursor()]->Id == TEXT("scroll_stop");
				D = FString::Printf(TEXT("項目 %d（1 持ち物）・巻物を選んでいる %d・神官の人物ID %d"), (int32)Tab(), bOnScroll, SavedPersonId);
				return Tab() == EEvsMenuTab::Items && bOnScroll && SavedPersonId != 0;
			} });
		Steps.Add({ TEXT("Enter でまきものを使うと、覚えさせる人を選ぶ画面になる（巻物はまだ減らない）"), [this]() { Tap(EKeys::Enter); }, nullptr,
			[this](FString& D)
			{
				const UEvsPartySubsystem* P = GameSub<UEvsPartySubsystem>();
				D = FString::Printf(TEXT("選ぶ巻物 %s・巻物の数 %d（1 のはず）"), P ? *P->GetScrollTarget().ToString() : TEXT("-"), ItemCount(TEXT("scroll_stop")));
				return P && P->GetScrollTarget() == FName(TEXT("scroll_stop")) && ItemCount(TEXT("scroll_stop")) == 1;
			} });
		Steps.Add({ TEXT("主人公を選んで Enter：職業が違うので断られ、巻物は減らない"),
			[this]()
			{
				UEvsPartySubsystem* P = GameSub<UEvsPartySubsystem>();
				const FEvsPartyMember* Hero = Protagonist();
				if (P && Hero)
				{
					P->SelectPerson(Hero->PersonId);
				}
				Tap(EKeys::Enter);
			}, nullptr,
			[this](FString& D)
			{
				const UEvsPartySubsystem* P = GameSub<UEvsPartySubsystem>();
				const FEvsPartyMember* Hero = Protagonist();
				D = FString::Printf(TEXT("巻物の数 %d（1 のはず）・主人公の覚えた魔法 %d・選びが続いている %d"), ItemCount(TEXT("scroll_stop")), Hero ? Hero->LearnedSpells.Num() : -1, P && !P->GetScrollTarget().IsNone());
				return ItemCount(TEXT("scroll_stop")) == 1 && Hero && Hero->LearnedSpells.Num() == 0 && P && !P->GetScrollTarget().IsNone();
			} });
		Steps.Add({ TEXT("神官を選んで Enter：ストップを覚え、巻物が減る"),
			[this]()
			{
				if (UEvsPartySubsystem* P = GameSub<UEvsPartySubsystem>())
				{
					P->SelectPerson(SavedPersonId);
				}
				Tap(EKeys::Enter);
			}, nullptr,
			[this](FString& D)
			{
				const UEvsPartySubsystem* P = GameSub<UEvsPartySubsystem>();
				const UEvsMasterDataSubsystem* Master = GameSub<UEvsMasterDataSubsystem>();
				const FEvsPartyMember* Member = P ? EvsParty::Find(P->GetRoster(), SavedPersonId) : nullptr;
				const FEvsUnitTypeDef* Type = Member && Master ? Master->Get().FindUnitType(Member->UnitType) : nullptr;
				const bool bHasStop = Member && EvsScroll::SpellsOf(*Member, Type).Contains(FName(TEXT("stop")));
				D = FString::Printf(TEXT("魔法にストップがある %d・巻物の数 %d（0 のはず）・選びが終わった %d"), bHasStop, ItemCount(TEXT("scroll_stop")), P && P->GetScrollTarget().IsNone());
				return bHasStop && ItemCount(TEXT("scroll_stop")) == 0 && P && P->GetScrollTarget().IsNone();
			} });
		Steps.Add({ TEXT("覚えさせた記録を元へ戻す（後片付け）"),
			[this]()
			{
				UEvsPartySubsystem* P = GameSub<UEvsPartySubsystem>();
				if (P)
				{
					FEvsPartyRoster Roster = P->GetRoster();
					if (FEvsPartyMember* Member = EvsParty::Find(Roster, SavedPersonId))
					{
						Member->LearnedSpells.Reset();
					}
					P->SetRoster(Roster);
				}
			}, nullptr,
			[this](FString& D)
			{
				const UEvsPartySubsystem* P = GameSub<UEvsPartySubsystem>();
				const FEvsPartyMember* Member = P ? EvsParty::Find(P->GetRoster(), SavedPersonId) : nullptr;
				D = FString::Printf(TEXT("覚えた魔法 %d（0 のはず）"), Member ? Member->LearnedSpells.Num() : -1);
				return Member && Member->LearnedSpells.Num() == 0;
			} });
		Steps.Add({ TEXT("Esc でメニューを閉じると、ゲームが動き出す"), [this]() { Tap(EKeys::Escape); }, nullptr,
			[this](FString& D) { D = FString::Printf(TEXT("画面 %d・止まっている %d"), (int32)Screen(), WorldPaused()); return Screen() == EEvsScreen::Playing && !WorldPaused(); } });
		Steps.Add({ TEXT("メニューを閉じた後は、ホイールでカメラの距離がまた変わる"),
			[this]() { SavedArm = ArmLength(); SendKey(EKeys::MouseWheelAxis, IE_Axis, -1.f); }, nullptr,
			[this](FString& D)
			{
				const float After = ArmLength();
				if (Hero())
				{
					Hero()->ZoomInput((After - SavedArm) / EvsCamera::ZoomStepCm);	// 後ろの段のために元の距離へ戻す
				}
				D = FString::Printf(TEXT("腕の長さ %.0f → %.0f"), SavedArm, After);
				return After > SavedArm + 1.f;
			}, 0.3 });

		// コントローラーと右クリック（DEC-222）：遊んでいる間の B・右クリックでメニューが開き、メニューでは十字キーで選び、B・右クリックで閉じる。
		// 十字キーの上で号令が変わる。キーボードの段と同じ入力の仕組みを通る（作り物のキー入力でコントローラーのキーも送れる）。
		// 号令が出ている間の B は、先に号令を取り消す（DEC-379(7)）。ここまでの段で、仲間に別々の号令が出ている。
		Steps.Add({ TEXT("コントローラー：号令が出ている間の B は、号令を取り消し、メニューは開かない"), [this]() { Tap(EKeys::Gamepad_FaceButton_Right); }, nullptr,
			[this](FString& D) { D = FString::Printf(TEXT("画面 %d（1 遊び）・止まっている %d"), (int32)Screen(), WorldPaused()); return Screen() == EEvsScreen::Playing && !WorldPaused(); } });
		Steps.Add({ TEXT("コントローラー：遊んでいる間に B でメニューが開き、ゲームが止まる"), [this]() { Tap(EKeys::Gamepad_FaceButton_Right); }, nullptr,
			[this](FString& D) { D = FString::Printf(TEXT("画面 %d（2 メニュー）・止まっている %d"), (int32)Screen(), WorldPaused()); return Screen() == EEvsScreen::Menu && WorldPaused(); } });
		Steps.Add({ TEXT("コントローラー：メニューで十字キーの下を押すと、選ぶ人が変わる"),
			[this]()
			{
				const UEvsPartySubsystem* P = GameSub<UEvsPartySubsystem>();
				PadSavedPerson = P ? P->GetSelectedPersonId() : 0;
				Tap(EKeys::Gamepad_DPad_Down);
			}, nullptr,
			[this](FString& D)
			{
				const UEvsPartySubsystem* P = GameSub<UEvsPartySubsystem>();
				const int32 Now = P ? P->GetSelectedPersonId() : -1;
				D = FString::Printf(TEXT("選んだ人 %d（押す前は %d）"), Now, PadSavedPerson);
				return Screen() == EEvsScreen::Menu && Now != PadSavedPerson;
			} });
		Steps.Add({ TEXT("コントローラー：十字キーの上を押すと、選ぶ人が元へ戻る（後片付け）"), [this]() { Tap(EKeys::Gamepad_DPad_Up); }, nullptr,
			[this](FString& D)
			{
				const UEvsPartySubsystem* P = GameSub<UEvsPartySubsystem>();
				const int32 Now = P ? P->GetSelectedPersonId() : -1;
				D = FString::Printf(TEXT("選んだ人 %d（元は %d）"), Now, PadSavedPerson);
				return Screen() == EEvsScreen::Menu && Now == PadSavedPerson;
			} });
		Steps.Add({ TEXT("コントローラー：B でメニューが閉じ、ゲームが動き出す"), nullptr,
			[this](double) { return TapAgain(EKeys::Gamepad_FaceButton_Right); },
			[this](FString& D) { D = FString::Printf(TEXT("画面 %d（1 遊び）・止まっている %d"), (int32)Screen(), WorldPaused()); return Screen() == EEvsScreen::Playing && !WorldPaused(); }, 0.5, 5.0 });
		Steps.Add({ TEXT("マウス：遊んでいる間の右クリックでメニューが開く"), [this]() { Tap(EKeys::RightMouseButton); }, nullptr,
			[this](FString& D) { D = FString::Printf(TEXT("画面 %d（2 メニュー）・止まっている %d"), (int32)Screen(), WorldPaused()); return Screen() == EEvsScreen::Menu && WorldPaused(); } });
		// 右クリックは離したときに働く（DEC-292）。押して離すまで待ってから確かめる。
		Steps.Add({ TEXT("マウス：メニューの右クリックは、いままでどおり閉じる"), [this]() { Tap(EKeys::RightMouseButton); }, nullptr,
			[this](FString& D) { D = FString::Printf(TEXT("画面 %d（1 遊び）・止まっている %d"), (int32)Screen(), WorldPaused()); return Screen() == EEvsScreen::Playing && !WorldPaused(); }, 0.5, 5.0 });
		Steps.Add({ TEXT("マウス：右ドラッグでカメラが回る。離してもメニューは開かず、矢印は戻る（DEC-292）"),
			[this]()
			{
				MouseSavedYaw = ControlYaw();
				MouseSavedView = PC() ? PC()->GetControlRotation() : FRotator::ZeroRotator;
				MouseStepFrame = 0;
				PointAt(ViewSize() * 0.5);
				Press(EKeys::RightMouseButton);
			},
			[this](double)
			{
				// 押した所から右へ 40 点ずつ、10 コマ動かしてから離す。
				AEvsPlayerController* C = EvsController();
				if (++MouseStepFrame <= 10)
				{
					PointAt(ViewSize() * 0.5 + FVector2D(40.0, 0.0));
					return false;
				}
				Release(EKeys::RightMouseButton);
				return C != nullptr && MouseStepFrame >= 14;	// 離してから 3 コマ待つ（ゲームが「離した」を処理してから確かめる）
			},
			[this](FString& D)
			{
				const AEvsPlayerController* C = EvsController();
				const double Turned = FMath::Abs(FRotator::NormalizeAxis(ControlYaw() - MouseSavedYaw));
				D = FString::Printf(TEXT("向き %.1f 度回った・画面 %d（1 遊び）・回している途中 %d・矢印 %d"), Turned, (int32)Screen(), C && C->IsRotatingCamera(), C && C->ShouldShowMouseCursor());
				return Turned > 5.0 && Screen() == EEvsScreen::Playing && C && !C->IsRotatingCamera() && C->ShouldShowMouseCursor();
			}, 0.3, 5.0, TEXT("mouse_rotate") });
		Steps.Add({ TEXT("マウス＋キーボード：右ドラッグでカメラを回して矢印が消えている間も、W で歩ける"),
			[this]()
			{
				SavedPos = HeroPos();
				MouseWalkLastPos = SavedPos;
				MouseWalkStart = Hero() ? Hero()->GetActorLocation() : FVector::ZeroVector;
				MouseWalkView = PC() ? PC()->GetControlRotation() : FRotator::ZeroRotator;
				MouseWalkPathCm = 0.0;
				MouseStepFrame = 0;
				MouseSawHiddenWalk = false;
				PointAt(ViewSize() * 0.5);
				Press(EKeys::RightMouseButton);
				BeginHold();
				Press(EKeys::W);
			},
			[this](double)
			{
				// W を押したまま、右ボタンを押した所から右へ 20 点ずつ動かし続ける（回している間は矢印が消える）。
				AEvsPlayerController* C = EvsController();
				++MouseStepFrame;
				// カメラが回ると歩く向きも変わり円を描くので、出発点からの距離でなく、歩いた道のりを足して測る。
				if (MouseHoldDoneFrame == 0)
				{
					MouseWalkPathCm += FVector2D::Distance(HeroPos(), MouseWalkLastPos);
					MouseWalkLastPos = HeroPos();
					PointAt(ViewSize() * 0.5 + FVector2D(20.0, 0.0));
					MouseSawHiddenWalk |= C && C->IsRotatingCamera() && !C->ShouldShowMouseCursor();
					if (UpdateHold(1.0 * WalkTimeScale))
					{
						MouseHoldDoneFrame = MouseStepFrame;
						Release(EKeys::W);
						Release(EKeys::RightMouseButton);
					}
					return false;
				}
				if (MouseStepFrame == MouseHoldDoneFrame + 3)
				{
					// 立つ所とカメラの向きを段の前へ戻す（このあとの段は、仲間や話せる相手との並びを前提に矢印を合わせる）。
					if (AEvsPlayerCharacter* H = Hero())
					{
						H->SetActorLocation(MouseWalkStart, false, nullptr, ETeleportType::TeleportPhysics);
					}
					if (PC())
					{
						PC()->SetControlRotation(MouseWalkView);
					}
				}
				return MouseStepFrame >= MouseHoldDoneFrame + 8;
			},
			[this](FString& D)
			{
				const AEvsPlayerController* C = EvsController();
				const double Moved = MouseWalkPathCm;	// 押している間だけ足した（段の前へ戻した分は入らない）
				// 遊び始めた後も、マウスはボタンを押している間だけ窓に閉じ込める（いつも閉じ込めると、窓をクリックした時点で矢印が消える）。
				const bool bCaptureWhileDown = GEngine && GEngine->GameViewport && GEngine->GameViewport->GetMouseCaptureMode() == EMouseCaptureMode::CaptureDuringMouseDown;
				D = FString::Printf(TEXT("歩いた道のり %.0fcm（出発点から %.0fcm）・回している間に矢印が消えていた %d・画面 %d（1 遊び）・離したあと矢印 %d・押している間だけ閉じ込める %d・%s"),
					Moved, (HeroPos() - SavedPos).Size(), MouseSawHiddenWalk, (int32)Screen(), C && C->ShouldShowMouseCursor(), bCaptureWhileDown, *HoldText());
				MouseHoldDoneFrame = 0;
				return Moved > 150.0 && MouseSawHiddenWalk && Screen() == EEvsScreen::Playing && C && C->ShouldShowMouseCursor() && bCaptureWhileDown;
			}, 0.0, 10.0, TEXT("mouse_rotate_walk") });
		Steps.Add({ TEXT("マウス：地面を左クリックすると、そこへ歩く（DEC-292）"),
			[this]()
			{
				MouseWalkTarget = ClearGroundAhead(600.0);
				PointAtWorld(MouseWalkTarget);
				Tap(EKeys::LeftMouseButton);
			},
			[this](double) { return FVector2D::Distance(HeroPos(), FVector2D(MouseWalkTarget)) < 150.0; },
			[this](FString& D)
			{
				const AEvsPlayerController* C = EvsController();
				const AEvsGameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AEvsGameMode>() : nullptr;
				D = FString::Printf(TEXT("先まで %.0f cm・歩きの途中 %d・会話の窓 %d"), FVector2D::Distance(HeroPos(), FVector2D(MouseWalkTarget)), C && C->HasMouseWalk(), GM && GM->IsDialogueOpen());
				return FVector2D::Distance(HeroPos(), FVector2D(MouseWalkTarget)) < 150.0;
			}, 0.3, 10.0 });
		// 仲間をクリックする試験と囲んで選ぶ試験は、仲間が画面に写っている前提。標準の距離（0.9m）では後ろ寄りの仲間が写りにくいので、先に引いて写す。
		Steps.Add({ TEXT("仲間を選ぶ準備：ホイールを後ろへ 3 目盛り回して、仲間が写る距離まで引く"),
			[this]() { SendKey(EKeys::MouseWheelAxis, IE_Axis, -3.f); }, nullptr,
			[this](FString& D) { D = FString::Printf(TEXT("腕の長さ %.0f"), ArmLength()); return ArmLength() > 400.f; }, 0.3 });
		Steps.Add({ TEXT("マウス：仲間を左クリックすると、その仲間が選ばれる（DEC-292）"),
			[this]()
			{
				int32 UnitId = 0;
				MouseStepFrame = 0;
				MousePickedPerson = 0;
				if (FindVisibleCompanion(MousePickedPerson, UnitId))
				{
					PointAtUnit(UnitId);
				}
				MouseFollowUnit = UnitId;
			},
			[this](double)
			{
				// 押す直前に矢印を仲間へ合わせ直す（仲間は歩くので、段の初めに合わせただけでは離れていることがある）。
				++MouseStepFrame;
				if (MouseStepFrame == 1)
				{
					if (MouseFollowUnit != 0)
					{
						PointAtUnit(MouseFollowUnit);
					}
					Press(EKeys::LeftMouseButton);
				}
				else if (MouseStepFrame == 2)
				{
					Release(EKeys::LeftMouseButton);
				}
				return MouseStepFrame >= 5;
			},
			[this](FString& D)
			{
				const AEvsPlayerController* C = EvsController();
				D = FString::Printf(TEXT("指した人 %d・選んだ人 %s"), MousePickedPerson, C ? *FString::JoinBy(C->GetSelectedPersons(), TEXT(","), [](int32 Id) { return FString::FromInt(Id); }) : TEXT("-"));
				return MousePickedPerson != 0 && C && C->GetSelectedPersons() == TArray<int32>({ MousePickedPerson });
			}, 0.3, 5.0, TEXT("mouse_select_one") });
		Steps.Add({ TEXT("マウス：左ドラッグで画面全体を囲むと、写っている仲間がまとめて選ばれる（DEC-292）"),
			[this]()
			{
				MouseStepFrame = 0;
				PointAt(FVector2D(2.0, 2.0));
				Press(EKeys::LeftMouseButton);
			},
			[this](double)
			{
				if (++MouseStepFrame <= 4)
				{
					PointAt(FVector2D(2.0, 2.0) + (ViewSize() - FVector2D(4.0, 4.0)) * (MouseStepFrame / 4.0));
					return false;
				}
				Release(EKeys::LeftMouseButton);
				return MouseStepFrame >= 8;	// 離してから 3 コマ待つ
			},
			[this](FString& D)
			{
				const AEvsPlayerController* C = EvsController();
				D = FString::Printf(TEXT("選んだ人数 %d・お知らせ %s"), C ? C->GetSelectedPersons().Num() : -1, *RecentNotices(1));
				return C && C->GetSelectedPersons().Num() >= 2 && RecentNotices(1).Contains(TEXT("選んだ"));
			}, 0.3, 5.0, TEXT("mouse_select_box") });
		// 号令の輪（DEC-293）：選んだ仲間の左ダブルクリックで開き、項目をクリックで選ぶ。「ここへ行く」は地面を指す。右クリックで閉じる。
		Steps.Add({ TEXT("号令の輪：選んでいる仲間を左ダブルクリックすると、矢印の所に号令の輪が開く（DEC-293）"),
			[this]()
			{
				MouseStepFrame = 0;
				int32 UnitId = 0;
				MousePickedPerson = 0;
				if (FindVisibleCompanion(MousePickedPerson, UnitId))
				{
					PointAtUnit(UnitId);
				}
				MouseFollowUnit = UnitId;
			},
			[this](double) { return DoubleClickStep(++MouseStepFrame); },
			[this](FString& D)
			{
				const AEvsPlayerController* C = EvsController();
				FVector2D Center;
				const bool bOpen = C && C->GetRingCenter(Center);
				const bool bIn = C && C->GetSelectedPersons().Contains(MousePickedPerson);
				D = FString::Printf(TEXT("輪 %d・選んだ人数 %d・指した人 %d が選びに入っている %d"), bOpen, C ? C->GetSelectedPersons().Num() : -1, MousePickedPerson, bIn);
				return bOpen && bIn;
			}, 0.2, 5.0, TEXT("mouse_ring") });
		Steps.Add({ TEXT("号令の輪：「ここへ行く」を選んで地面を指すと、選んだ仲間が待機になってそこへ歩く（DEC-293）"),
			[this]() { MouseStepFrame = 0; },
			[this](double)
			{
				++MouseStepFrame;
				if (MouseStepFrame == 1)
				{
					PointAtRingItem(EvsMouseInput::ERingItem::GoHere);
					Tap(EKeys::LeftMouseButton);
				}
				else if (MouseStepFrame == 8)
				{
					MouseWalkTarget = ClearGroundAhead(900.0, EvsController() ? EvsController()->GetSelectedPersons().Num() : 0);
					PointAtWorld(MouseWalkTarget);
					Tap(EKeys::LeftMouseButton);
				}
				if (MouseStepFrame < 14)
				{
					return false;
				}
				const AEvsPlayerController* C = EvsController();
				const UEvsUnitSubsystem* U = WorldSub<UEvsUnitSubsystem>();
				const AEvsGameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AEvsGameMode>() : nullptr;
				if (!C || !U || !GM || C->GetSelectedPersons().Num() == 0)
				{
					return true;
				}
				const int32 P = C->GetSelectedPersons()[0];
				const FVector* Goal = U->GetPersonGoals().Find(P);
				FVector At;
				return !Goal || (U->GetUnitLocation(GM->FindCompanionUnitId(P), At) && FVector::Dist2D(At, *Goal) < 250.0);
			},
			[this](FString& D)
			{
				const AEvsPlayerController* C = EvsController();
				const UEvsUnitSubsystem* U = WorldSub<UEvsUnitSubsystem>();
				const AEvsGameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AEvsGameMode>() : nullptr;
				if (!C || !U || !GM || C->GetSelectedPersons().Num() == 0)
				{
					D = TEXT("選んだ仲間がいない");
					return false;
				}
				const int32 P = C->GetSelectedPersons()[0];
				const FVector* Goal = U->GetPersonGoals().Find(P);
				FVector At = FVector::ZeroVector;
				U->GetUnitLocation(GM->FindCompanionUnitId(P), At);
				const double Dist = Goal ? FVector::Dist2D(At, *Goal) : -1.0;
				D = FString::Printf(TEXT("行き先 %d か所（選んだ %d 人）・人 %d の号令 %d（2 待機）・行き先まで %.0f cm・指し方 %d・お知らせ %s"),
					U->GetPersonGoals().Num(), C->GetSelectedPersons().Num(), P, (int32)U->GetOrderFor(P), Dist, (int32)C->GetPointMode(), *RecentNotices(1));
				return Goal && U->GetOrderFor(P) == EEvsPartyOrder::Hold && Dist >= 0.0 && Dist < 250.0
					&& U->GetPersonGoals().Num() == C->GetSelectedPersons().Num() && C->GetPointMode() == EvsMouseInput::EPointMode::None;
			}, 0.3, 20.0, TEXT("mouse_ring_goal") });
		Steps.Add({ TEXT("号令の輪：右クリックで輪を閉じる（メニューは開かない）"),
			[this]()
			{
				MouseStepFrame = 0;
				int32 UnitId = 0;
				MousePickedPerson = 0;
				if (FindVisibleCompanion(MousePickedPerson, UnitId))
				{
					PointAtUnit(UnitId);
				}
				MouseFollowUnit = UnitId;
			},
			[this](double)
			{
				++MouseStepFrame;
				DoubleClickStep(MouseStepFrame);
				if (MouseStepFrame == 10)
				{
					MouseRingWasOpen = EvsController() && EvsController()->GetRingCenter(MouseRingCenterSeen);
					if (MouseRingWasOpen)	// 輪が無いのに押すとメニューが開いて止まり、あとの段も巻き添えで落ちる
					{
						Tap(EKeys::RightMouseButton);
					}
				}
				return MouseStepFrame >= 16;
			},
			[this](FString& D)
			{
				const AEvsPlayerController* C = EvsController();
				FVector2D Center;
				const bool bOpen = C && C->GetRingCenter(Center);
				D = FString::Printf(TEXT("右クリックの前の輪 %d・後の輪 %d・画面 %d（1 遊び）・止まっている %d"), MouseRingWasOpen, bOpen, (int32)Screen(), WorldPaused());
				return MouseRingWasOpen && !bOpen && Screen() == EEvsScreen::Playing && !WorldPaused();
			}, 0.3, 5.0 });
		Steps.Add({ TEXT("号令の輪：「追従」を選ぶと、その仲間の行き先が消えて号令が追従になる"),
			[this]()
			{
				MouseStepFrame = 0;
				int32 UnitId = 0;
				MousePickedPerson = 0;
				if (FindVisibleCompanion(MousePickedPerson, UnitId))
				{
					PointAtUnit(UnitId);
				}
				MouseFollowUnit = UnitId;
				MouseRetryAt = -1.0;
			},
			[this](double Elapsed)
			{
				// 仲間は歩くので、押す直前にほかの仲間が前へ入ると、別の人を押すことがある。そのときは輪を閉じ、ダブルクリックの間を空けて押し直す。
				if (MouseRetryAt >= 0.0)
				{
					if (Elapsed < MouseRetryAt)
					{
						return false;
					}
					MouseRetryAt = -1.0;
					MouseStepFrame = 0;
					if (FindVisibleCompanion(MousePickedPerson, MouseFollowUnit))
					{
						PointAtUnit(MouseFollowUnit);
					}
				}
				++MouseStepFrame;
				DoubleClickStep(MouseStepFrame);
				if (MouseStepFrame == 10)
				{
					const AEvsPlayerController* C = EvsController();
					FVector2D Center;
					const bool bOpen = C && C->GetRingCenter(Center);
					if (!bOpen || !C->GetSelectedPersons().Contains(MousePickedPerson))
					{
						if (bOpen)
						{
							Tap(EKeys::RightMouseButton);
						}
						MouseRetryAt = Elapsed + 1.0;
						return false;
					}
					PointAtRingItem(EvsMouseInput::ERingItem::Follow);
					Tap(EKeys::LeftMouseButton);
				}
				return MouseStepFrame >= 16;
			},
			[this](FString& D)
			{
				const UEvsUnitSubsystem* U = WorldSub<UEvsUnitSubsystem>();
				const bool bGoal = U && U->GetPersonGoals().Contains(MousePickedPerson);
				const int32 Order = U ? (int32)U->GetOrderFor(MousePickedPerson) : -1;
				D = FString::Printf(TEXT("人 %d の行き先 %d・号令 %d（0 追従）・お知らせ %s"), MousePickedPerson, bGoal, Order, *RecentNotices(1));
				return MousePickedPerson != 0 && !bGoal && Order == (int32)EEvsPartyOrder::Follow && RecentNotices(1).Contains(TEXT("追従"));
			}, 0.3, 10.0 });
		Steps.Add({ TEXT("マウス：地面を左クリックすると、選びが消える（後片付け。矢印も本物へ戻す）"),
			[this]()
			{
				PointAtWorld(ClearGroundAhead(300.0));
				Tap(EKeys::LeftMouseButton);
			},
			nullptr,
			[this](FString& D)
			{
				const AEvsPlayerController* C = EvsController();
				D = FString::Printf(TEXT("選んだ人数 %d"), C ? C->GetSelectedPersons().Num() : -1);
				const bool bOk = C && C->GetSelectedPersons().Num() == 0;
				if (bOk)
				{
					PointerOff();
					// カメラの向きを右ドラッグの前へ戻す。このあとの歩く段は、カメラの向きに対する 8 方向のキーで歩くので、
					// 向きが変わったままだと道筋が変わり、障害物に掛かって着けなくなる（2026-12-09 に村人の 16.6m 手前で止まった）。
					if (PC())
					{
						PC()->SetControlRotation(MouseSavedView);
					}
				}
				return bOk;
			}, 0.3, 5.0 });
		Steps.Add({ TEXT("コントローラー：十字キーの上で号令「攻撃」（メニューの選びとは二重にならない）"), [this]() { Tap(EKeys::Gamepad_DPad_Up); }, nullptr,
			[this](FString& D) { const UEvsUnitSubsystem* U = WorldSub<UEvsUnitSubsystem>(); D = FString::Printf(TEXT("号令 %d（1 攻撃）・画面 %d（1 遊び）"), U ? (int32)U->GetPartyOrder() : -1, (int32)Screen()); return U && U->GetPartyOrder() == EEvsPartyOrder::Attack && Screen() == EEvsScreen::Playing; } });
		Steps.Add({ TEXT("コントローラー：十字キーの左で号令「追従」へ戻す（後片付け）"), [this]() { Tap(EKeys::Gamepad_DPad_Left); }, nullptr,
			[this](FString& D) { const UEvsUnitSubsystem* U = WorldSub<UEvsUnitSubsystem>(); D = FString::Printf(TEXT("号令 %d（0 追従）"), U ? (int32)U->GetPartyOrder() : -1); return U && U->GetPartyOrder() == EEvsPartyOrder::Follow; } });

		// 戦闘のコマンド（DEC-175・176）：C で開くと主人公だけ止まり、はなすは近くに敵がいなければ話せない。
		Steps.Add({ TEXT("C で戦闘のコマンドを開くと、W を押しても主人公は動かない（ゲームは止まらない）"), [this]() { Tap(EKeys::C); SavedPos = HeroPos(); }, [this](double Elapsed) { if (Elapsed > 0.2) { Press(EKeys::W); } return Elapsed > 1.0; },
			[this](FString& D)
			{
				const UEvsBattleSubsystem* B = WorldSub<UEvsBattleSubsystem>();
				const double Moved = FVector2D::Distance(SavedPos, HeroPos());
				D = FString::Printf(TEXT("開いている %d・止まっている %d・動いた距離 %.0fcm"), B && B->IsCommandOpen(), WorldPaused(), Moved);
				return B && B->IsCommandOpen() && !WorldPaused() && Moved < 10.0;
			}, 0.0, 3.0 });
		Steps.Add({ TEXT("↓ で「はなす」を選び Enter：近くに敵がいなければ話せない"), nullptr,
			[this](double Elapsed)
			{
				const UEvsBattleSubsystem* B = WorldSub<UEvsBattleSubsystem>();
				if (B && B->GetCommandCursor() == static_cast<int32>(EEvsBattleCommand::Talk))
				{
					return TapAgain(EKeys::Enter);	// 前のキーから間を空けて押せたときだけ済み
				}
				if (Elapsed > 0.1)
				{
					TapAgain(EKeys::Down);
				}
				return false;
			},
			[this](FString& D)
			{
				const UEvsBattleSubsystem* B = WorldSub<UEvsBattleSubsystem>();
				D = FString::Printf(TEXT("開いている %d（閉じるはず）・お知らせ %s"), B && B->IsCommandOpen(), *RecentNotices());
				return B && !B->IsCommandOpen() && RecentNotices().Contains(TEXT("話せる相手が近くにいない"));
			}, 0.5, 5.0 });

		// 6. 号令と一時停止
		// （店と雇い場は、品と人に値段があり、始めの所持金が 0 なので、戦闘でお金を得た後に回す）
		Steps.Add({ TEXT("3 で号令「待機」"), [this]() { Tap(EKeys::Three); }, nullptr,
			[this](FString& D) { const UEvsUnitSubsystem* U = WorldSub<UEvsUnitSubsystem>(); D = FString::Printf(TEXT("号令 %d（2 待機）"), U ? (int32)U->GetPartyOrder() : -1); return U && U->GetPartyOrder() == EEvsPartyOrder::Hold; } });
		Steps.Add({ TEXT("1 で号令「追従」"), [this]() { Tap(EKeys::One); }, nullptr,
			[this](FString& D) { const UEvsUnitSubsystem* U = WorldSub<UEvsUnitSubsystem>(); D = FString::Printf(TEXT("号令 %d（0 追従）"), U ? (int32)U->GetPartyOrder() : -1); return U && U->GetPartyOrder() == EEvsPartyOrder::Follow; } });
		Steps.Add({ TEXT("P で一時停止すると、W を押しても動かない"), [this]() { Tap(EKeys::P); SavedPos = HeroPos(); },
			[this](double Elapsed) { if (Elapsed > 0.2) { Press(EKeys::W); } return Elapsed > 1.0; },
			[this](FString& D)
			{
				const UEvsBattleSubsystem* B = WorldSub<UEvsBattleSubsystem>();
				const double Moved = FVector2D::Distance(SavedPos, HeroPos());
				D = FString::Printf(TEXT("止める要求 %d・ワールドが止まっている %d・動いた距離 %.0fcm"), B && B->IsPaused(), WorldPaused(), Moved);
				return B && B->IsPaused() && WorldPaused() && Moved < 10.0;
			}, 0.0, 3.0 });
		Steps.Add({ TEXT("もう一度 P で再開する"), [this]() { Tap(EKeys::P); }, nullptr,
			[this](FString& D) { D = FString::Printf(TEXT("ワールドが止まっている %d"), WorldPaused()); return !WorldPaused(); } });

		// 7. 戦闘とレベルアップ
		Steps.Add({ TEXT("2 で号令「攻撃」"), [this]() { Tap(EKeys::Two); }, nullptr,
			[this](FString& D) { const UEvsUnitSubsystem* U = WorldSub<UEvsUnitSubsystem>(); D = FString::Printf(TEXT("号令 %d（1 攻撃）"), U ? (int32)U->GetPartyOrder() : -1); return U && U->GetPartyOrder() == EEvsPartyOrder::Attack; } });
		Steps.Add({ TEXT("敵の群れへ歩いて、仲間と一緒に戦って倒す（主人公の体当たりの回数は記録だけ。DEC-201）"),
			[this]()
			{
				const UEvsBattleSubsystem* B = WorldSub<UEvsBattleSubsystem>();
				SavedKills = B ? B->GetTotalKills() : 0;
				SavedBumps = HeroBumps();
				ResetWalk();
				SavedGold = Gold();
				SavedLevels = TotalLevels();
				SavedQuest = QuestCount();
			},
			[this, Enemies](double Elapsed)
			{
				const UEvsBattleSubsystem* B = WorldSub<UEvsBattleSubsystem>();
				// 戦闘に入るまでは群れの手前まで歩く。入ったら、いちばん近い敵へ向かって歩き続ける（触れると体当たりの攻撃が出る）。
				FVector2D Target = M(Enemies.Center);
				double StopCm = 300.0;
				const UEvsUnitSubsystem* U = WorldSub<UEvsUnitSubsystem>();
				int32 EnemyId = 0;
				FVector EnemyAt = FVector::ZeroVector;
				if (B && B->IsInBattle() && U && Hero() && U->FindNearestUnit(Hero()->GetFeetLocation(), 5000.f, EEvsTeam::Enemy, EnemyId, EnemyAt))
				{
					Target = FVector2D(EnemyAt);
					StopCm = 0.0;
				}
				WalkTowards(Target, StopCm);
				// 戦闘に入って 3 秒たったら、戦いの最中の画像を 1 枚撮る。
				if (B && B->IsInBattle())
				{
					if (BattleSeenAt < 0.0)
					{
						BattleSeenAt = Elapsed;
					}
					else if (!bBattleShot && Elapsed - BattleSeenAt > 3.0)
					{
						bBattleShot = true;
						Shot(TEXT("battle"));
					}
				}
				// 群れの数だけ倒し、戦闘が終わったら次へ
				return B && B->GetTotalKills() >= SavedKills + Enemies.Count && !B->IsInBattle();
			},
			[this, Enemies](FString& D)
			{
				const UEvsBattleSubsystem* B = WorldSub<UEvsBattleSubsystem>();
				const int32 Kills = B ? B->GetTotalKills() - SavedKills : 0;
				D = FString::Printf(TEXT("倒した数 %d・体当たり %d 回・所持金 %d → %d・レベルの合計 %d → %d・クエスト %d → %d"), Kills, HeroBumps() - SavedBumps, SavedGold, Gold(), SavedLevels, TotalLevels(), SavedQuest, QuestCount());
				// 調べるための値：主人公の位置と高さ、群れの中心までの距離、その場所の地面の高さ。
				if (const AEvsPlayerCharacter* H = Hero())
				{
					const UEvsGroundSubsystem* G = WorldSub<UEvsGroundSubsystem>();
					const FVector L = H->GetActorLocation();
					D += FString::Printf(TEXT("・主人公 (%.1f, %.1f, %.2f)m・地面 %.2fm・群れまで %.1fm"), L.X * 0.01, L.Y * 0.01, L.Z * 0.01,
						G ? G->GetGroundZ(L.X, L.Y) * 0.01 : 0.0, FVector2D::Distance(FVector2D(L.X, L.Y), M(Enemies.Center)) * 0.01);
				}
				if (const AEvsPlayerCharacter* H = Hero())
				{
					// 調べる：群れの方向へ胸の高さで当たりを見る。地面の高さも 10m ごとに。
					const FVector From = H->GetActorLocation() + FVector(0.0, 0.0, 50.0);
					const FVector2D T2 = M(Enemies.Center);
					const FVector To(T2.X, T2.Y, From.Z);
					FHitResult Hit;
					FCollisionQueryParams Q;
					Q.AddIgnoredActor(H);
					if (H->GetWorld()->LineTraceSingleByChannel(Hit, From, To, ECC_Pawn, Q))
					{
						D += FString::Printf(TEXT("・群れの方向に当たる物 %s（%.1fm 先）"), Hit.GetActor() ? *Hit.GetActor()->GetName() : TEXT("?"), Hit.Distance * 0.01);
					}
					const UEvsGroundSubsystem* G = WorldSub<UEvsGroundSubsystem>();
					FString Profile;
					for (int32 K = 0; K <= 10 && G; ++K)
					{
						const FVector P = FMath::Lerp(From, To, K / 10.0);
						Profile += FString::Printf(TEXT("%.1f "), G->GetGroundZ(P.X, P.Y) * 0.01);
					}
					D += TEXT("・地面の高さの変化 ") + Profile;
				}
				if (const UEvsUnitSubsystem* U = WorldSub<UEvsUnitSubsystem>())
				{
					FVector Leader = FVector::ZeroVector, Ally = FVector::ZeroVector;
					U->GetUnitLocation(U->GetLeaderUnitId(), Leader);
					U->GetUnitLocation(2, Ally);
					D += FString::Printf(TEXT("・人物の処理 %d フレーム・操舵 %.3fms・主人公の人物 (%.1f, %.1f, %.2f)m・人物 2 (%.1f, %.1f, %.2f)m"), U->Stats.Frames, U->Stats.GetAverageMs(EEvsProcessorId::Steering),
						Leader.X * 0.01, Leader.Y * 0.01, Leader.Z * 0.01, Ally.X * 0.01, Ally.Y * 0.01, Ally.Z * 0.01);
				}
				// レベルは、倒した分の経験値では上がらないことがある。上がることは、報告の段で確かめる。
				return Kills > 0 && Gold() > SavedGold && QuestCount() > SavedQuest && QuestState() == EEvsQuestState::Completed;
			}, 0.0, 150.0 });

		// 7b. 依頼人へ報告して、報酬を受け取る（DEC-183）
		Steps.Add(WalkStep(FString::Printf(TEXT("依頼人「%s」まで戻る"), *Talker.Name), [this, Talker]() { return M(Talker.Location); }, 150.0, 60.0));
		Steps.Add({ TEXT("E で報告すると、報酬を受け取り、主人公のレベルが上がる"), [this]() { SavedGold = Gold(); Tap(EKeys::E); }, nullptr,
			[this](FString& D)
			{
				D = FString::Printf(TEXT("クエストの状態 %d（3 受け取った）・所持金 %d → %d・レベルの合計 %d → %d"), (int32)QuestState(), SavedGold, Gold(), SavedLevels, TotalLevels());
				return QuestState() == EEvsQuestState::Rewarded && Gold() > SavedGold && TotalLevels() > SavedLevels;
			} });

		// 7c. たま（DEC-223）：試験用の敵を主人公の前 10m に出し、A・左クリックで投げる。敵は倒れない体力にして、他の段の数（倒した数・お金・クエスト）を変えない。
		Steps.Add({ TEXT("たま：持ち物にアダンのみ 5 個・スレトのつめ 1 個を足し、主人公の前 10m に試験用の敵を出す"),
			[this]()
			{
				UEvsInventorySubsystem* Inv = GameSub<UEvsInventorySubsystem>();
				const UEvsMasterDataSubsystem* Master = GameSub<UEvsMasterDataSubsystem>();
				UEvsUnitSubsystem* U = WorldSub<UEvsUnitSubsystem>();
				AEvsPlayerCharacter* H = Hero();
				if (!Inv || !Master || !U || !H)
				{
					return;
				}
				Inv->AddItem(TEXT("ball_adan"), 5);
				Inv->AddItem(TEXT("ball_sureto"), 1);
				if (UEvsBattleSubsystem* B = WorldSub<UEvsBattleSubsystem>())
				{
					B->SetSelectedBall(FName());
				}
				int32 EnemyType = INDEX_NONE;
				Master->Get().FindUnitType(TEXT("enemy_grunt"), &EnemyType);
				H->SetActorRotation(FRotator(0.0, 0.0, 0.0));
				FEvsUnitSpawnParams Spawn;
				Spawn.Team = EEvsTeam::Enemy;
				Spawn.TypeIndex = EnemyType;
				Spawn.Location = H->GetFeetLocation() + FVector(1000.0, 0.0, 0.0);
				Spawn.MaxHp = 100000.f;
				BallEnemyId = U->SpawnUnit(Spawn);
			}, nullptr,
			[this](FString& D)
			{
				D = FString::Printf(TEXT("試験用の敵の体力 %.0f・アダン %d・スレト %d"), BallEnemyHp(), ItemCount(TEXT("ball_adan")), ItemCount(TEXT("ball_sureto")));
				return BallEnemyHp() > 0.f && ItemCount(TEXT("ball_adan")) == 5 && ItemCount(TEXT("ball_sureto")) == 1;
			}, 0.5, 3.0 });
		Steps.Add({ TEXT("たま：敵の方を向いて A（コントローラー）を押すと、アダンのみが 1 減り、たまが飛んで敵の体力が減る"),
			[this]()
			{
				FaceBallEnemy(false);
				BallCountBefore = ItemCount(TEXT("ball_adan"));
				BallEnemyHpBefore = BallEnemyHp();
				Tap(EKeys::Gamepad_FaceButton_Bottom);
			},
			[this](double) { return BallEnemyHp() < BallEnemyHpBefore; },
			[this](FString& D)
			{
				D = FString::Printf(TEXT("アダン %d → %d・敵の体力 %.0f → %.0f・お知らせ %s"), BallCountBefore, ItemCount(TEXT("ball_adan")), BallEnemyHpBefore, BallEnemyHp(), *RecentNotices(2));
				return ItemCount(TEXT("ball_adan")) == BallCountBefore - 1 && BallEnemyHp() <= BallEnemyHpBefore - 20.f + 0.01f && RecentNotices(2).Contains(TEXT("アダンのみ を投げた"));
			}, 0.3, 4.0 });
		Steps.Add({ TEXT("たま：敵を左クリックすると、後ろ向きでもその敵へ投げる（アダンのみが 1 減り、敵の体力が減る。DEC-292）"),
			[this]()
			{
				FaceBallEnemy(true);
				BallCountBefore = ItemCount(TEXT("ball_adan"));
				BallEnemyHpBefore = BallEnemyHp();
				PointAtUnit(BallEnemyId);
				Tap(EKeys::LeftMouseButton);
			},
			// 仲間の攻撃でも敵の体力は減るので、たまが減って、たまの分の被害が入るまで待つ。
			[this](double) { return ItemCount(TEXT("ball_adan")) < BallCountBefore && BallEnemyHp() <= BallEnemyHpBefore - 20.f; },
			[this](FString& D)
			{
				D = FString::Printf(TEXT("アダン %d → %d・敵の体力 %.0f → %.0f"), BallCountBefore, ItemCount(TEXT("ball_adan")), BallEnemyHpBefore, BallEnemyHp());
				return ItemCount(TEXT("ball_adan")) == BallCountBefore - 1 && BallEnemyHp() <= BallEnemyHpBefore - 20.f + 0.01f;
			}, 0.3, 4.0 });
		Steps.Add({ TEXT("号令の輪：仲間をダブルクリックし、「この敵を攻める」で試験用の敵を指すと、その仲間が攻撃の号令でその敵を狙う（DEC-293）"),
			[this]()
			{
				MouseStepFrame = 0;
				int32 UnitId = 0;
				MousePickedPerson = 0;
				if (FindVisibleCompanion(MousePickedPerson, UnitId))
				{
					PointAtUnit(UnitId);
				}
				MouseFollowUnit = UnitId;
			},
			[this](double)
			{
				++MouseStepFrame;
				DoubleClickStep(MouseStepFrame);
				if (MouseStepFrame == 10)
				{
					PointAtRingItem(EvsMouseInput::ERingItem::AttackThis);
					Tap(EKeys::LeftMouseButton);
				}
				else if (MouseStepFrame == 16)
				{
					PointAtUnit(BallEnemyId);
					Tap(EKeys::LeftMouseButton);
				}
				return MouseStepFrame >= 22;
			},
			[this](FString& D)
			{
				const UEvsUnitSubsystem* U = WorldSub<UEvsUnitSubsystem>();
				const int32 Focus = U ? U->GetPersonFocusUnitId(MousePickedPerson) : 0;
				const int32 Order = U ? (int32)U->GetOrderFor(MousePickedPerson) : -1;
				D = FString::Printf(TEXT("人 %d の狙う敵 %d（試験用の敵 %d）・号令 %d（1 攻撃）・お知らせ %s"), MousePickedPerson, Focus, BallEnemyId, Order, *RecentNotices(1));
				const bool bOk = MousePickedPerson != 0 && Focus == BallEnemyId && Order == (int32)EEvsPartyOrder::Attack;
				ClearPersonOrderForTest(MousePickedPerson);	// 後片付け：この後の段へ個別の号令を残さない
				return bOk;
			}, 0.3, 6.0, TEXT("mouse_ring_attack") });
		// コントローラーで仲間を選び、号令の輪と行き先・攻める敵を指す（DEC-295）。
		Steps.Add({ TEXT("コントローラー：LT を押したまま B で選びを消し、十字キーの右・上・右で仲間を 2 人選ぶ（候補は金色の印。DEC-295）"),
			[this]() { MouseStepFrame = 0; PadSavedView = PC() ? PC()->GetControlRotation() : FRotator::ZeroRotator; },
			[this](double)
			{
				++MouseStepFrame;
				switch (MouseStepFrame)
				{
				case 1: Press(EKeys::Gamepad_LeftTrigger); break;
				case 4: Tap(EKeys::Gamepad_FaceButton_Right); break;
				case 8: Tap(EKeys::Gamepad_DPad_Right); break;
				case 12: Tap(EKeys::Gamepad_DPad_Up); break;
				case 16: Tap(EKeys::Gamepad_DPad_Right); break;
				default: break;
				}
				bKeepHeldOnce = true;	// LT は次の段で離す（候補の金色の印を画像に写す）
				return MouseStepFrame >= 20;
			},
			[this](FString& D)
			{
				const AEvsPlayerController* C = EvsController();
				D = FString::Printf(TEXT("選んでいる途中 %d・候補 %d・選んだ %d 人・画面 %d（1 遊び）"), C && C->IsPadSelecting(), C ? C->GetPadCandidate() : -1, C ? C->GetSelectedPersons().Num() : -1, (int32)Screen());
				return C && C->IsPadSelecting() && C->GetSelectedPersons().Num() == 2 && C->GetSelectedPersons().Contains(C->GetPadCandidate()) && Screen() == EEvsScreen::Playing;
			}, 0.2, 5.0, TEXT("pad_select") });
		Steps.Add({ TEXT("コントローラー：LT を離しても、選んだ 2 人はそのまま"),
			[this]() { Release(EKeys::Gamepad_LeftTrigger); }, nullptr,
			[this](FString& D)
			{
				const AEvsPlayerController* C = EvsController();
				D = FString::Printf(TEXT("選んでいる途中 %d・選んだ %d 人"), C && C->IsPadSelecting(), C ? C->GetSelectedPersons().Num() : -1);
				return C && !C->IsPadSelecting() && C->GetSelectedPersons().Num() == 2;
			}, 0.3, 3.0 });
		Steps.Add({ TEXT("コントローラー：RT を押したまま右スティックを「待機」の向きへ倒すと、真ん中に輪が出て、その項目が明るくなる"),
			[this]() { MouseStepFrame = 0; },
			[this](double)
			{
				++MouseStepFrame;
				if (MouseStepFrame == 1)
				{
					Press(EKeys::Gamepad_RightTrigger);
				}
				else if (MouseStepFrame >= 3)
				{
					PushRightStickToRing(static_cast<int32>(EvsMouseInput::ERingItem::Hold), 1.f);
				}
				bKeepHeldOnce = true;	// RT は次の段で離す（輪を画像に写す）
				return MouseStepFrame >= 8;
			},
			[this](FString& D)
			{
				const AEvsPlayerController* C = EvsController();
				FVector2D Center;
				const bool bOpen = C && C->GetRingCenter(Center);
				D = FString::Printf(TEXT("輪 %d・コントローラーの輪 %d・指している項目 %d（2 待機）"), bOpen, C && C->IsPadRing(), C ? C->GetPadRingItem() : -9);
				return bOpen && C->IsPadRing() && WorldPaused() && C->GetPadRingItem() == static_cast<int32>(EvsMouseInput::ERingItem::Hold);	// 輪の間はゲームが止まる（DEC-369(7)）
			}, 0.2, 5.0, TEXT("pad_ring") });
		Steps.Add({ TEXT("コントローラー：RT を離すと、選んだ 2 人の号令が待機になる"),
			[this]() { MouseStepFrame = 0; },
			[this](double)
			{
				// 前の段の画像（輪が出ているところ）を撮り終えるまで、数コマ待ってから離す。
				++MouseStepFrame;
				if (MouseStepFrame == 6)
				{
					Release(EKeys::Gamepad_RightTrigger);
				}
				else if (MouseStepFrame == 8)
				{
					PushRightStickToRing(0, 0.f);
				}
				return MouseStepFrame >= 13;
			},
			[this](FString& D)
			{
				const AEvsPlayerController* C = EvsController();
				const UEvsUnitSubsystem* U = WorldSub<UEvsUnitSubsystem>();
				FVector2D Center;
				int32 Holding = 0;
				for (const int32 P : C ? C->GetSelectedPersons() : TArray<int32>())
				{
					Holding += U && U->GetOrderFor(P) == EEvsPartyOrder::Hold ? 1 : 0;
				}
				D = FString::Printf(TEXT("輪 %d・待機の人 %d（選んだ %d 人）・お知らせ %s"), C && C->GetRingCenter(Center), Holding, C ? C->GetSelectedPersons().Num() : -1, *RecentNotices(1));
				return C && !C->GetRingCenter(Center) && Holding == 2 && C->GetSelectedPersons().Num() == 2;
			}, 0.3, 4.0 });
		Steps.Add({ TEXT("コントローラー：輪で「ここへ行く」を選ぶと地面に印が出て、左スティックで動かせる（主人公は動かない）"),
			[this]()
			{
				MouseStepFrame = 0;
				PadStickFrom = -1.0;
				PadStickDoneFrame = 0;
				const APawn* Hero = PC() ? PC()->GetPawn() : nullptr;
				PadHeroBefore = Hero ? Hero->GetActorLocation() : FVector::ZeroVector;
			},
			[this](double Elapsed)
			{
				++MouseStepFrame;
				if (MouseStepFrame == 1)
				{
					Press(EKeys::Gamepad_RightTrigger);
				}
				else if (MouseStepFrame >= 3 && MouseStepFrame < 7)
				{
					PushRightStickToRing(static_cast<int32>(EvsMouseInput::ERingItem::GoHere), 1.f);
				}
				else if (MouseStepFrame == 7)
				{
					Release(EKeys::Gamepad_RightTrigger);
				}
				else if (MouseStepFrame == 9)
				{
					PushRightStickToRing(0, 0.f);
				}
				else if (MouseStepFrame >= 11 && PadStickDoneFrame == 0)
				{
					// 印は時間で動くので、倒す長さもコマの数ではなく時間で決める（書き出した物はコマが速く、30 コマでは足りなかった）。
					if (PadStickFrom < 0.0)
					{
						PadStickFrom = Elapsed;
					}
					if (Elapsed - PadStickFrom < 0.5)
					{
						SendKey(EKeys::Gamepad_LeftY, IE_Axis, 1.f);	// 前へ倒し続ける
					}
					else
					{
						SendKey(EKeys::Gamepad_LeftY, IE_Axis, 0.f);
						PadStickDoneFrame = MouseStepFrame;
					}
				}
				return PadStickDoneFrame != 0 && MouseStepFrame >= PadStickDoneFrame + 3;
			},
			[this](FString& D)
			{
				const AEvsPlayerController* C = EvsController();
				const APawn* Hero = PC() ? PC()->GetPawn() : nullptr;
				FVector Marker;
				int32 Enemy = 0;
				const bool bMarker = C && C->GetPadMarker(Marker, Enemy);
				const double Moved = Hero ? FVector::Dist2D(Hero->GetActorLocation(), PadHeroBefore) : -1.0;
				const double Ahead = Hero ? FVector::Dist2D(Marker, Hero->GetActorLocation()) : -1.0;
				D = FString::Printf(TEXT("印 %d・主人公から印まで %.0f cm（出したときは %.0f）・主人公の動き %.0f cm・お知らせ %s"), bMarker, Ahead, EvsPadCommand::MarkerStartCm, Moved, *RecentNotices(1));
				return bMarker && Ahead > EvsPadCommand::MarkerStartCm + 150.0 && Moved < 60.0 && C->GetPointMode() == EvsMouseInput::EPointMode::GoHere;
			}, 0.2, 6.0, TEXT("pad_marker") });
		Steps.Add({ TEXT("コントローラー：A で印の所を行き先に決めると、選んだ 2 人が待機のままそこへ歩く"),
			[this]() { Tap(EKeys::Gamepad_FaceButton_Bottom); },
			[this](double)
			{
				const AEvsPlayerController* C = EvsController();
				const UEvsUnitSubsystem* U = WorldSub<UEvsUnitSubsystem>();
				const AEvsGameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AEvsGameMode>() : nullptr;
				if (!C || !U || !GM || C->GetSelectedPersons().Num() == 0)
				{
					return true;
				}
				const FVector* Goal = U->GetPersonGoals().Find(C->GetSelectedPersons()[0]);
				FVector At;
				return Goal && U->GetUnitLocation(GM->FindCompanionUnitId(C->GetSelectedPersons()[0]), At) && FVector::Dist2D(At, *Goal) < 250.0;
			},
			[this](FString& D)
			{
				const AEvsPlayerController* C = EvsController();
				const UEvsUnitSubsystem* U = WorldSub<UEvsUnitSubsystem>();
				int32 Goals = 0, Holding = 0;
				for (const int32 P : C ? C->GetSelectedPersons() : TArray<int32>())
				{
					Goals += U && U->GetPersonGoals().Contains(P) ? 1 : 0;
					Holding += U && U->GetOrderFor(P) == EEvsPartyOrder::Hold ? 1 : 0;
				}
				FVector Marker;
				int32 Enemy = 0;
				D = FString::Printf(TEXT("行き先のある人 %d・待機 %d（選んだ %d 人）・印 %d・お知らせ %s"), Goals, Holding, C ? C->GetSelectedPersons().Num() : -1, C && C->GetPadMarker(Marker, Enemy), *RecentNotices(1));
				return Goals == 2 && Holding == 2 && C && !C->GetPadMarker(Marker, Enemy);
			}, 0.3, 15.0 });
		Steps.Add({ TEXT("コントローラー：輪で「この敵を攻める」を選び、左スティックで印を試験用の敵へ合わせて A を押すと、2 人がその敵を狙う"),
			[this]() { MouseStepFrame = 0; },
			[this](double)
			{
				++MouseStepFrame;
				const AEvsPlayerController* C = EvsController();
				if (MouseStepFrame == 1)
				{
					Press(EKeys::Gamepad_RightTrigger);
				}
				else if (MouseStepFrame >= 3 && MouseStepFrame < 7)
				{
					PushRightStickToRing(static_cast<int32>(EvsMouseInput::ERingItem::AttackThis), 1.f);
				}
				else if (MouseStepFrame == 7)
				{
					Release(EKeys::Gamepad_RightTrigger);
				}
				else if (MouseStepFrame == 9)
				{
					PushRightStickToRing(0, 0.f);
				}
				else if (MouseStepFrame >= 11)
				{
					// 印を敵へ寄せる。合ったらスティックを戻して A。
					FVector Marker, Enemy;
					int32 Snapped = 0;
					const UEvsUnitSubsystem* U = WorldSub<UEvsUnitSubsystem>();
					if (!C || !U || !C->GetPadMarker(Marker, Snapped) || !U->GetUnitLocation(BallEnemyId, Enemy))
					{
						return MouseStepFrame > 20;	// 指していない（輪で選べなかった）：結果で分かる
					}
					if (Snapped == BallEnemyId)
					{
						PushLeftStickToward(FVector::ZeroVector);
						Tap(EKeys::Gamepad_FaceButton_Bottom);
						return true;
					}
					const FVector Toward = Enemy - Marker;
					PushLeftStickToward(Toward.Size2D() > 120.0 ? Toward : Toward * 0.3);
				}
				return false;
			},
			[this](FString& D)
			{
				PushLeftStickToward(FVector::ZeroVector);
				const AEvsPlayerController* C = EvsController();
				const UEvsUnitSubsystem* U = WorldSub<UEvsUnitSubsystem>();
				int32 Focused = 0, Attacking = 0;
				for (const int32 P : C ? C->GetSelectedPersons() : TArray<int32>())
				{
					Focused += U && U->GetPersonFocusUnitId(P) == BallEnemyId ? 1 : 0;
					Attacking += U && U->GetOrderFor(P) == EEvsPartyOrder::Attack ? 1 : 0;
				}
				D = FString::Printf(TEXT("試験用の敵 %d を狙う人 %d・攻撃 %d（選んだ %d 人）・お知らせ %s"), BallEnemyId, Focused, Attacking, C ? C->GetSelectedPersons().Num() : -1, *RecentNotices(1));
				return Focused == 2 && Attacking == 2;
			}, 0.3, 12.0, TEXT("pad_attack") });
		Steps.Add({ TEXT("コントローラー：LT を押して B で選びを消す（後片付け。号令とカメラの向きも元へ）"),
			[this]()
			{
				MouseStepFrame = 0;
				if (const AEvsPlayerController* C = EvsController())
				{
					for (const int32 P : C->GetSelectedPersons())
					{
						ClearPersonOrderForTest(P);
					}
				}
			},
			[this](double)
			{
				++MouseStepFrame;
				if (MouseStepFrame == 1)
				{
					Press(EKeys::Gamepad_LeftTrigger);
				}
				else if (MouseStepFrame == 4)
				{
					Tap(EKeys::Gamepad_FaceButton_Right);
				}
				else if (MouseStepFrame == 8)
				{
					Release(EKeys::Gamepad_LeftTrigger);
					if (PC())
					{
						PC()->SetControlRotation(PadSavedView);
					}
				}
				return MouseStepFrame >= 12;
			},
			[this](FString& D)
			{
				const AEvsPlayerController* C = EvsController();
				D = FString::Printf(TEXT("選んだ %d 人・選んでいる途中 %d・画面 %d（1 遊び。B でメニューが開かない）・お知らせ %s"), C ? C->GetSelectedPersons().Num() : -1, C && C->IsPadSelecting(), (int32)Screen(), *RecentNotices(2));
				return C && C->GetSelectedPersons().Num() == 0 && !C->IsPadSelecting() && Screen() == EEvsScreen::Playing && RecentNotices(2).Contains(TEXT("選びを消した"));
			}, 0.3, 4.0 });
		// キーボードで仲間を選び、号令の輪と数字キーで号令を出す（DEC-296）。行き先・攻める敵はマウスで指す（キーボードは操作を足すもの）。
		Steps.Add({ TEXT("キーボード：Ctrl を押したまま → ↑ → で仲間を 2 人選ぶ（最初の → は真ん中の仲間を候補にする）"),
			[this]() { MouseStepFrame = 0; },
			[this](double)
			{
				++MouseStepFrame;
				switch (MouseStepFrame)
				{
				case 1: Press(EKeys::LeftControl); break;
				case 4: Tap(EKeys::Right); break;
				case 8: Tap(EKeys::Up); break;
				case 12: Tap(EKeys::Right); break;
				default: break;
				}
				bKeepHeldOnce = true;	// Ctrl は次の段で離す（候補の金色の印を画像に写す）
				return MouseStepFrame >= 16;
			},
			[this](FString& D)
			{
				const AEvsPlayerController* C = EvsController();
				D = FString::Printf(TEXT("選んでいる途中 %d・候補 %d・選んだ %d 人・画面 %d（1 遊び）"), C && C->IsPadSelecting(), C ? C->GetPadCandidate() : -1, C ? C->GetSelectedPersons().Num() : -1, (int32)Screen());
				return C && C->IsPadSelecting() && C->GetSelectedPersons().Num() == 2 && C->GetSelectedPersons().Contains(C->GetPadCandidate()) && Screen() == EEvsScreen::Playing;
			}, 0.2, 5.0, TEXT("key_select") });
		Steps.Add({ TEXT("キーボード：Ctrl を離しても、選んだ 2 人はそのまま"),
			[this]() { Release(EKeys::LeftControl); }, nullptr,
			[this](FString& D)
			{
				const AEvsPlayerController* C = EvsController();
				D = FString::Printf(TEXT("選んでいる途中 %d・選んだ %d 人・お知らせ %s"), C && C->IsPadSelecting(), C ? C->GetSelectedPersons().Num() : -1, *RecentNotices(1));
				return C && !C->IsPadSelecting() && C->GetSelectedPersons().Num() == 2;
			}, 0.3, 3.0 });
		Steps.Add({ TEXT("キーボード：R で真ん中に号令の輪が出て（項目に数字キーを書く）、→ → で「待機」が明るくなる"),
			[this]() { MouseStepFrame = 0; },
			[this](double)
			{
				++MouseStepFrame;
				switch (MouseStepFrame)
				{
				case 1: Tap(EKeys::R); break;
				case 5: Tap(EKeys::Right); break;
				case 10: Tap(EKeys::Right); break;
				default: break;
				}
				return MouseStepFrame >= 14;
			},
			[this](FString& D)
			{
				const AEvsPlayerController* C = EvsController();
				FVector2D Center;
				const bool bOpen = C && C->GetRingCenter(Center);
				D = FString::Printf(TEXT("輪 %d・キーボードの輪 %d・指している項目 %d（2 待機）・待機の数字キー「%s」"), bOpen, C && C->IsKeyRing(), C ? C->GetKeyRingItem() : -9,
					C ? *C->GetRingItemKeyName(static_cast<int32>(EvsMouseInput::ERingItem::Hold)) : TEXT(""));
				return bOpen && C->IsKeyRing() && WorldPaused() && C->GetKeyRingItem() == static_cast<int32>(EvsMouseInput::ERingItem::Hold)
					&& C->GetRingItemKeyName(static_cast<int32>(EvsMouseInput::ERingItem::Hold)) == TEXT("3");
			}, 0.2, 5.0, TEXT("key_ring") });
		Steps.Add({ TEXT("キーボード：Enter で決めると、選んだ 2 人の号令が待機になる"),
			[this]() { MouseStepFrame = 0; },
			[this](double)
			{
				// 前の段の画像（輪が出ているところ）を撮り終えるまで、数コマ待ってから押す。
				++MouseStepFrame;
				if (MouseStepFrame == 4)
				{
					Tap(EKeys::Enter);
				}
				return MouseStepFrame >= 10;
			},
			[this](FString& D)
			{
				const AEvsPlayerController* C = EvsController();
				const UEvsUnitSubsystem* U = WorldSub<UEvsUnitSubsystem>();
				FVector2D Center;
				int32 Holding = 0;
				for (const int32 P : C ? C->GetSelectedPersons() : TArray<int32>())
				{
					Holding += U && U->GetOrderFor(P) == EEvsPartyOrder::Hold ? 1 : 0;
				}
				D = FString::Printf(TEXT("輪 %d・待機の人 %d（選んだ %d 人）・お知らせ %s"), C && C->GetRingCenter(Center), Holding, C ? C->GetSelectedPersons().Num() : -1, *RecentNotices(1));
				return C && !C->GetRingCenter(Center) && Holding == 2 && C->GetSelectedPersons().Num() == 2;
			}, 0.3, 4.0 });
		Steps.Add({ TEXT("キーボード：1 で、選んだ 2 人だけが追従になる（全体の号令は変わらない）"),
			[this]()
			{
				const UEvsUnitSubsystem* U = WorldSub<UEvsUnitSubsystem>();
				KeyPartyOrderBefore = U ? static_cast<int32>(U->GetPartyOrder()) : -1;
				Tap(EKeys::One);
			}, nullptr,
			[this](FString& D)
			{
				const AEvsPlayerController* C = EvsController();
				const UEvsUnitSubsystem* U = WorldSub<UEvsUnitSubsystem>();
				int32 Following = 0;
				for (const int32 P : C ? C->GetSelectedPersons() : TArray<int32>())
				{
					Following += U && U->GetOrderFor(P) == EEvsPartyOrder::Follow ? 1 : 0;
				}
				const int32 Party = U ? static_cast<int32>(U->GetPartyOrder()) : -1;
				D = FString::Printf(TEXT("追従の人 %d（選んだ %d 人）・全体の号令 %d（前 %d）"), Following, C ? C->GetSelectedPersons().Num() : -1, Party, KeyPartyOrderBefore);
				return Following == 2 && Party == KeyPartyOrderBefore;
			}, 0.3, 3.0 });
		Steps.Add({ TEXT("キーボード：4 で「ここへ行く」の指し方になり（地面をクリックで指す）、Esc でやめる（メニューは開かない）"),
			[this]() { MouseStepFrame = 0; KeySawGoHere = false; },
			[this](double)
			{
				++MouseStepFrame;
				if (MouseStepFrame == 1)
				{
					Tap(EKeys::Four);
				}
				else if (MouseStepFrame == 5)
				{
					const AEvsPlayerController* C = EvsController();
					KeySawGoHere = C && C->GetPointMode() == EvsMouseInput::EPointMode::GoHere;
				}
				else if (MouseStepFrame == 8)
				{
					Tap(EKeys::Escape);
				}
				return MouseStepFrame >= 12;
			},
			[this](FString& D)
			{
				const AEvsPlayerController* C = EvsController();
				D = FString::Printf(TEXT("4 のあと「ここへ行く」%d・いまの指し方 %d（0 無し）・画面 %d（1 遊び）・お知らせ %s"), KeySawGoHere, C ? (int32)C->GetPointMode() : -1, (int32)Screen(), *RecentNotices(2));
				return KeySawGoHere && C && C->GetPointMode() == EvsMouseInput::EPointMode::None && Screen() == EEvsScreen::Playing;
			}, 0.3, 4.0 });
		Steps.Add({ TEXT("キーボード：Ctrl を押したまま → のあと Esc で選びを消す（後片付け。号令も元へ。メニューは開かない）"),
			[this]()
			{
				MouseStepFrame = 0;
				if (const AEvsPlayerController* C = EvsController())
				{
					for (const int32 P : C->GetSelectedPersons())
					{
						ClearPersonOrderForTest(P);
					}
				}
			},
			[this](double)
			{
				++MouseStepFrame;
				switch (MouseStepFrame)
				{
				case 1: Press(EKeys::LeftControl); break;
				case 4: Tap(EKeys::Right); break;
				case 8: Tap(EKeys::Escape); break;
				case 12: Release(EKeys::LeftControl); break;
				default: break;
				}
				return MouseStepFrame >= 15;
			},
			[this](FString& D)
			{
				const AEvsPlayerController* C = EvsController();
				D = FString::Printf(TEXT("選んだ %d 人・選んでいる途中 %d・画面 %d（1 遊び）・お知らせ %s"), C ? C->GetSelectedPersons().Num() : -1, C && C->IsPadSelecting(), (int32)Screen(), *RecentNotices(2));
				return C && C->GetSelectedPersons().Num() == 0 && !C->IsPadSelecting() && Screen() == EEvsScreen::Playing && RecentNotices(2).Contains(TEXT("選びを消した"));
			}, 0.3, 4.0 });
		Steps.Add({ TEXT("たま：敵と反対の向き（後ろ）で A を押しても、投げない（アダンは減らず、お知らせ「たまを投げる相手がいない」）"),
			[this]()
			{
				FaceBallEnemy(true);
				BallCountBefore = ItemCount(TEXT("ball_adan"));
				Tap(EKeys::Gamepad_FaceButton_Bottom);
			}, nullptr,
			[this](FString& D)
			{
				D = FString::Printf(TEXT("アダン %d → %d・お知らせ %s"), BallCountBefore, ItemCount(TEXT("ball_adan")), *RecentNotices(2));
				return ItemCount(TEXT("ball_adan")) == BallCountBefore && RecentNotices(2).Contains(TEXT("たまを投げる相手がいない"));
			}, 0.4, 3.0 });
		Steps.Add({ TEXT("たま：C でコマンドを開き、「たま」を選んで Enter すると、持っているたまの一覧に切り替わる"),
			[this]() { FaceBallEnemy(false); Tap(EKeys::C); },
			[this](double Elapsed)
			{
				const UEvsBattleSubsystem* B = WorldSub<UEvsBattleSubsystem>();
				if (!B)
				{
					return false;
				}
				if (B->IsBallListOpen())
				{
					return true;
				}
				if (!B->IsCommandOpen())
				{
					return false;	// C が効くのを待つ
				}
				if (B->GetCommandCursor() == static_cast<int32>(EEvsBattleCommand::Ball))
				{
					TapAgain(EKeys::Enter);
				}
				else if (Elapsed > 0.1)
				{
					TapAgain(EKeys::Down);
				}
				return false;
			},
			[this](FString& D)
			{
				const UEvsBattleSubsystem* B = WorldSub<UEvsBattleSubsystem>();
				D = FString::Printf(TEXT("窓 %d・たまの一覧 %d・選び %d（0 アダンのみ）"), B && B->IsCommandOpen(), B && B->IsBallListOpen(), B ? B->GetBallCursor() : -1);
				return B && B->IsCommandOpen() && B->IsBallListOpen() && B->GetBallCursor() == 0;
			}, 0.3, 6.0 });
		Steps.Add({ TEXT("たま：↓ で 2 つ目（スレトのつめ）を選び Enter すると、投げる種類になり、窓が閉じる"), nullptr,
			[this](double Elapsed)
			{
				const UEvsBattleSubsystem* B = WorldSub<UEvsBattleSubsystem>();
				if (!B)
				{
					return false;
				}
				if (!B->IsBallListOpen())
				{
					return true;
				}
				if (B->GetBallCursor() == 1)
				{
					TapAgain(EKeys::Enter);
				}
				else if (Elapsed > 0.1)
				{
					TapAgain(EKeys::Down);
				}
				return false;
			},
			[this](FString& D)
			{
				const UEvsBattleSubsystem* B = WorldSub<UEvsBattleSubsystem>();
				D = FString::Printf(TEXT("選んだたま %s・窓 %d・お知らせ %s"), B ? *B->GetSelectedBall().ToString() : TEXT("?"), B && B->IsCommandOpen(), *RecentNotices(2));
				return B && B->GetSelectedBall() == FName(TEXT("ball_sureto")) && !B->IsCommandOpen() && !B->IsBallListOpen();
			}, 0.3, 6.0 });
		Steps.Add({ TEXT("たま：A を押すと、選んだスレトのつめが 1 つ飛ぶ（被害 40）"),
			[this]()
			{
				FaceBallEnemy(false);
				BallCountBefore = ItemCount(TEXT("ball_sureto"));
				BallEnemyHpBefore = BallEnemyHp();
				Tap(EKeys::Gamepad_FaceButton_Bottom);
			},
			[this](double) { return BallEnemyHp() < BallEnemyHpBefore; },
			[this](FString& D)
			{
				D = FString::Printf(TEXT("スレト %d → %d・敵の体力 %.0f → %.0f・お知らせ %s"), BallCountBefore, ItemCount(TEXT("ball_sureto")), BallEnemyHpBefore, BallEnemyHp(), *RecentNotices(2));
				return ItemCount(TEXT("ball_sureto")) == BallCountBefore - 1 && BallEnemyHp() <= BallEnemyHpBefore - 40.f + 0.01f;
			}, 0.3, 4.0 });
		Steps.Add({ TEXT("たま：後片付け（試験用の敵とたまを片付け、選びを元へ戻す）"),
			[this]()
			{
				if (UEvsUnitSubsystem* U = WorldSub<UEvsUnitSubsystem>())
				{
					U->DespawnUnit(BallEnemyId);
				}
				if (UEvsInventorySubsystem* Inv = GameSub<UEvsInventorySubsystem>())
				{
					for (const TCHAR* Id : { TEXT("ball_adan"), TEXT("ball_sureto") })
					{
						Inv->RemoveItem(Id, ItemCount(Id));
					}
				}
				if (UEvsBattleSubsystem* B = WorldSub<UEvsBattleSubsystem>())
				{
					B->SetSelectedBall(FName());
				}
			}, nullptr,
			[this](FString& D)
			{
				D = FString::Printf(TEXT("試験用の敵の体力 %.0f（-1 は片付いた）・アダン %d・スレト %d"), BallEnemyHp(), ItemCount(TEXT("ball_adan")), ItemCount(TEXT("ball_sureto")));
				return BallEnemyHp() < 0.f && ItemCount(TEXT("ball_adan")) == 0 && ItemCount(TEXT("ball_sureto")) == 0;
			}, 0.3, 3.0 });

		// 8. 店・雇い場（戦闘で得たお金で払う。品と人の値段は、店や雇い場ではなく、品と人のデータが持つ）
		// 店は露店の模型で当たりがあり、中心まで近づけないので、調べられる距離（3m）の内の 2.2m で止まる（DEC-181）。
		// 店は始めの町の広場にある（町のデータ。DEC-283・284）。仮の場面は町の外なので、戦った所から約 300m 歩く（1 秒に約 5m）。そのため 120 秒まで待つ。
		Steps.Add(WalkStep(FString::Printf(TEXT("「%s」まで戻る"), *Shop.Name), [this, Shop]() { return SvcM(Shop); }, 220.0, 120.0));
		Steps.Add({ TEXT("E で店を使い、品と値段の一覧を開く（ゲームが止まる。DEC-181）"), [this]() { Tap(EKeys::E); }, nullptr,
			[this](FString& D) { D = FString::Printf(TEXT("画面 %d（3 店）・止まっている %d"), (int32)Screen(), WorldPaused()); return Screen() == EEvsScreen::Shop && WorldPaused(); } });
		Steps.Add({ TEXT("Enter で先頭の薬を買う（所持金から値段を払う）"), [this, Potion]() { SavedCount = ItemCount(Potion); SavedGold = Gold(); Tap(EKeys::Enter); }, nullptr,
			[this, Potion](FString& D) { D = FString::Printf(TEXT("薬 %d → %d・所持金 %d → %d"), SavedCount, ItemCount(Potion), SavedGold, Gold()); return ItemCount(Potion) > SavedCount && Gold() < SavedGold; } });
		Steps.Add({ TEXT("→ で「うる」に切り替える（DEC-184）"), [this]() { Tap(EKeys::Right); }, nullptr,
			[this](FString& D)
			{
				const UEvsScreenFlowSubsystem* F = WorldSub<UEvsScreenFlowSubsystem>();
				D = FString::Printf(TEXT("画面 %d（3 店）・うる %d"), (int32)Screen(), F && F->GetState().bShopSelling);
				return Screen() == EEvsScreen::Shop && F && F->GetState().bShopSelling;
			} });
		Steps.Add({ TEXT("Enter で先頭の品を売る（買値の半分）"),
			[this]()
			{
				SavedGold = Gold();
				const AEvsGameMode* Mode = GameMode.Get();
				const TArray<const FEvsItemDef*> Sellable = Mode ? Mode->GetSellableItems() : TArray<const FEvsItemDef*>();
				SoldItem = Sellable.Num() > 0 ? Sellable[0]->Id : NAME_None;
				SoldPrice = Sellable.Num() > 0 ? EvsServices::SellPrice(*Sellable[0]) : -1;
				SavedCount = ItemCount(SoldItem);
				Tap(EKeys::Enter);
			}, nullptr,
			[this](FString& D)
			{
				D = FString::Printf(TEXT("売った品 %s %d → %d・所持金 %d → %d（売値 %d）"), *SoldItem.ToString(), SavedCount, ItemCount(SoldItem), SavedGold, Gold(), SoldPrice);
				return !SoldItem.IsNone() && ItemCount(SoldItem) == SavedCount - 1 && Gold() == SavedGold + SoldPrice;
			} });
		Steps.Add({ TEXT("Esc で店を出ると、ゲームが動き出す"), [this]() { Tap(EKeys::Escape); }, nullptr,
			[this](FString& D) { D = FString::Printf(TEXT("画面 %d・止まっている %d"), (int32)Screen(), WorldPaused()); return Screen() == EEvsScreen::Playing && !WorldPaused(); } });
		Steps.Add(WalkStep(FString::Printf(TEXT("「%s」まで歩く"), *Recruiter.Name), [this, Recruiter]() { return SvcM(Recruiter); }, 150.0, 30.0));
		Steps.Add({ TEXT("E で雇う（所持金から雇う値段を払う）"), [this]()
			{
				// 歩く途中で町の人にぶつかると会話の窓が開き、E は会話を送るほうに使われる。
				if (AEvsGameMode* Mode = GameMode.Get())
				{
					Mode->CloseDialogue();
				}
				SavedCount = RosterCount();
				SavedGold = Gold();
				Tap(EKeys::E);
			}, nullptr,
			[this](FString& D) { D = FString::Printf(TEXT("名簿 %d → %d 人・所持金 %d → %d"), SavedCount, RosterCount(), SavedGold, Gold()); return RosterCount() == SavedCount + 1 && Gold() <= SavedGold; } });

		// 9. 宿
		Steps.Add(WalkStep(FString::Printf(TEXT("「%s」まで歩く"), *Inn.Name), [this, Inn]() { return SvcM(Inn); }, 150.0, 30.0));
		// 泊まると次の朝になり、日が変われば雇った傭兵の維持費も払う（利用者の決定 2026-12-06・DEC-177）。払った後の所持金は、同じ決まりで先に計算しておく。
		Steps.Add({ TEXT("E で宿に泊まる（お金が足りれば払い、朝になる）"), [this, Inn]()
			{
				SavedGold = Gold();
				const UEvsProgressSubsystem* Progress = GameSub<UEvsProgressSubsystem>();
				const UEvsPartySubsystem* Party = GameSub<UEvsPartySubsystem>();
				const UEvsInventorySubsystem* Inv = GameSub<UEvsInventorySubsystem>();
				SavedDay = Progress ? Progress->DayIndex : 0;
				ExpectedInnDays = (Progress && Progress->TimeOfDayHours >= EvsWorldTime::MorningHour) ? 1 : 0;
				ExpectedInnGold = SavedGold;
				SavedInnFee = Party ? EvsServices::InnFee(Party->GetRoster(), Inn.Price) : Inn.Price;
				if (Party && Inv && SavedGold >= SavedInnFee)
				{
					FEvsPartyRoster Roster = Party->GetRoster();
					FEvsInventoryState Items = Inv->GetState();
					Items.Gold -= SavedInnFee;
					int32 Paid = 0;
					for (int32 Day = 0; Day < ExpectedInnDays; ++Day)
					{
						EvsServices::PayUpkeep(Roster, Items, Paid);
					}
					ExpectedInnGold = Items.Gold;
				}
				Tap(EKeys::E);
			}, nullptr,
			[this](FString& D)
			{
				const UEvsProgressSubsystem* Progress = GameSub<UEvsProgressSubsystem>();
				const double Hours = Progress ? Progress->TimeOfDayHours : -1.0;
				const int32 Day = Progress ? Progress->DayIndex : -1;
				D = FString::Printf(TEXT("所持金 %d → %d（値段 %d・見込み %d）・%d 日目 → %d 日目 %.2f 時"), SavedGold, Gold(), SavedInnFee, ExpectedInnGold, SavedDay, Day, Hours);
				if (SavedGold < SavedInnFee)
				{
					return Gold() == SavedGold && Day == SavedDay;
				}
				return Gold() == ExpectedInnGold && Day == SavedDay + ExpectedInnDays && Hours >= EvsWorldTime::MorningHour && Hours < EvsWorldTime::MorningHour + 1.0;
			} });

		// 10. 記録と読み込み（DEC-186）：宿の後は自動の枠に記録される。保管所で 1 に記録し、歩いた後、題名へ戻って「つづきから」で 1 を選ぶ。
		Steps.Add({ TEXT("宿に泊まると、自動の枠に記録される"), nullptr, nullptr,
			[this](FString& D)
			{
				const FString Path = UEvsSaveSubsystem::GetSlotPath(UEvsSaveSubsystem::SlotName(EvsSave::AutoSlotIndex));
				D = FString::Printf(TEXT("自動の枠 %s・ファイル %d"), *UEvsSaveSubsystem::SlotName(EvsSave::AutoSlotIndex), FPaths::FileExists(Path));
				return FPaths::FileExists(Path);
			} });
		// マジックギルド（DEC-190）：「なにを しますか？」が出て、「きろくする」で記録の枠の画面へ移る。
		// ギルドと保管所は始めの町の円の中にある（仮の置き場所）。場面の施設から遠いので、歩かず施設の前へ移る。
		auto FrontStep = [this](const FEvsServiceDef& Def) -> FPlayStep
		{
			FPlayStep Step;
			Step.Label = FString::Printf(TEXT("「%s」の前へ移る（始めの町の中。遠いので歩かず移す）"), *Def.Name);
			Step.Begin = [this, Def]()
			{
				AEvsPlayerCharacter* H = Hero();
				const AEvsGameMode* Mode = GameMode.Get();
				if (H && Mode)
				{
					const FVector2D At = Mode->GetServicePositionM(Def) * 100.0 + FVector2D(150.0, 0.0);
					const UEvsGroundSubsystem* G = WorldSub<UEvsGroundSubsystem>();
					const double Ground = G && G->HasTerrain() ? G->GetGroundZ(At.X, At.Y) : H->GetActorLocation().Z;
					H->SetActorLocation(FVector(At.X, At.Y, Ground + H->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 20.0), false, nullptr, ETeleportType::TeleportPhysics);
				}
			};
			Step.Check = [this, Def](FString& D)
			{
				const AEvsGameMode* Mode = GameMode.Get();
				const double Dist = Mode ? FVector2D::Distance(HeroPos(), Mode->GetServicePositionM(Def) * 100.0) : -1.0;
				D = FString::Printf(TEXT("施設まで %.0fcm"), Dist);
				return Mode && Dist >= 0.0 && Dist < 250.0;
			};
			Step.MinWaitSec = 0.5;
			return Step;
		};
		Steps.Add(FrontStep(Guild));
		Steps.Add({ TEXT("E でギルドを使うと「なにを しますか？」が出て、ゲームが止まる"), [this]() { Tap(EKeys::E); }, nullptr,
			[this](FString& D) { D = FString::Printf(TEXT("画面 %d（6 ギルド）・止まっている %d"), (int32)Screen(), WorldPaused()); return Screen() == EEvsScreen::GuildMenu && WorldPaused(); } });
		Steps.Add({ TEXT("↓ で「きろくする」を選ぶ"), [this]() { Tap(EKeys::Down); }, nullptr,
			[this](FString& D) { const UEvsScreenFlowSubsystem* F = WorldSub<UEvsScreenFlowSubsystem>(); D = FString::Printf(TEXT("選んでいる %d（1 きろくする）"), F ? F->GetState().GuildCursor : -1); return F && F->GetState().GuildCursor == EvsScreenFlow::GuildSaveRow; } });
		Steps.Add({ TEXT("Enter で記録の枠の画面へ移る"), [this]() { Tap(EKeys::Enter); }, nullptr,
			[this](FString& D) { const UEvsScreenFlowSubsystem* F = WorldSub<UEvsScreenFlowSubsystem>(); D = FString::Printf(TEXT("画面 %d（5 枠）・読み込み %d"), (int32)Screen(), F && F->GetState().bSlotsLoad); return Screen() == EEvsScreen::SaveSlots && F && !F->GetState().bSlotsLoad; } });
		Steps.Add({ TEXT("Esc で記録せずに閉じると、ゲームが動き出す"), [this]() { Tap(EKeys::Escape); }, nullptr,
			[this](FString& D) { D = FString::Printf(TEXT("画面 %d・止まっている %d"), (int32)Screen(), WorldPaused()); return Screen() == EEvsScreen::Playing && !WorldPaused(); } });
		// マウスでの操作（DEC-191）：矢印が出て、「きろくする」の行のクリックで枠の画面へ、右クリックで戻る。
		// 本物のマウスは動かせないので、行のクリックと右クリックの入口を直に呼ぶ（行の見た目とクリックの当たりは手での確認 H-165）。
		auto EvsPC = [this]() { return Cast<AEvsPlayerController>(GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr); };
		Steps.Add({ TEXT("もう一度 E でギルドを使うと、マウスの矢印が出る"), [this]() { Tap(EKeys::E); }, nullptr,
			[this, EvsPC](FString& D)
			{
				const AEvsPlayerController* PC = EvsPC();
				D = FString::Printf(TEXT("画面 %d（6 ギルド）・矢印 %d"), (int32)Screen(), PC && PC->ShouldShowMouseCursor());
				return Screen() == EEvsScreen::GuildMenu && PC && PC->IsMouseUiActive() && PC->ShouldShowMouseCursor();
			} });
		Steps.Add({ TEXT("「きろくする」の行をクリックすると、枠の画面へ移る"), [EvsPC]() { if (AEvsPlayerController* PC = EvsPC()) { PC->ClickChoice(EvsScreenFlow::GuildSaveRow); } }, nullptr,
			[this](FString& D) { D = FString::Printf(TEXT("画面 %d（5 枠）"), (int32)Screen()); return Screen() == EEvsScreen::SaveSlots; } });
		Steps.Add({ TEXT("右クリックで閉じると、遊びへ戻る（矢印は遊んでいる間も出たまま。DEC-292）"), [EvsPC]() { if (AEvsPlayerController* PC = EvsPC()) { PC->BackFromScreen(); } }, nullptr,
			[this, EvsPC](FString& D)
			{
				const AEvsPlayerController* PC = EvsPC();
				D = FString::Printf(TEXT("画面 %d・止まっている %d・矢印 %d・画面の選び %d"), (int32)Screen(), WorldPaused(), PC && PC->ShouldShowMouseCursor(), PC && PC->IsMouseUiActive());
				return Screen() == EEvsScreen::Playing && !WorldPaused() && PC && PC->ShouldShowMouseCursor() && !PC->IsMouseUiActive();
			}, 0.5 });
		Steps.Add(FrontStep(Vault));
		Steps.Add({ TEXT("E で保管所を使うと「なにを しますか？」が出て、ゲームが止まる"),
			[this, Potion]() { SavedPos = HeroPos(); SavedGold = Gold(); SavedPotions = ItemCount(Potion); Tap(EKeys::E); }, nullptr,
			[this](FString& D)
			{
				const UEvsScreenFlowSubsystem* F = WorldSub<UEvsScreenFlowSubsystem>();
				D = FString::Printf(TEXT("画面 %d（6 ギルドの選び）・保管所 %d・選んでいる %d（0 きろくする）・止まっている %d"), (int32)Screen(), F && F->GetState().bGuildVault, F ? F->GetState().GuildCursor : -1, WorldPaused());
				return Screen() == EEvsScreen::GuildMenu && F && F->GetState().bGuildVault && F->GetState().GuildCursor == EvsScreenFlow::VaultSaveRow && WorldPaused();
			} });
		Steps.Add({ TEXT("Enter で「きろくする」を選ぶと、記録の枠の画面が開き、ゲームが止まる"), [this]() { Tap(EKeys::Enter); }, nullptr,
			[this](FString& D)
			{
				const UEvsScreenFlowSubsystem* F = WorldSub<UEvsScreenFlowSubsystem>();
				D = FString::Printf(TEXT("画面 %d（5 枠）・読み込み %d・止まっている %d"), (int32)Screen(), F && F->GetState().bSlotsLoad, WorldPaused());
				return Screen() == EEvsScreen::SaveSlots && F && !F->GetState().bSlotsLoad && WorldPaused();
			} });
		Steps.Add({ TEXT("Enter で 1 に記録する"), [this]() { Tap(EKeys::Enter); }, nullptr,
			[this](FString& D)
			{
				const FString Path = UEvsSaveSubsystem::GetSlotPath(UEvsSaveSubsystem::SlotName(0));
				D = FString::Printf(TEXT("枠 %s・ファイル %d・画面 %d・表示はライトありのまま %d（表示の種類 %d）"), *UEvsSaveSubsystem::SlotName(0), FPaths::FileExists(Path), (int32)Screen(), ViewIsLit(), ViewMode());
				return FPaths::FileExists(Path) && Screen() == EEvsScreen::Playing && !WorldPaused() && ViewIsLit();
			} });
		Steps.Add({ TEXT("記録の後に S で歩いて、記録した位置から離れる"),
			[this]() { StartWalk(); Press(EKeys::S); }, nullptr,
			[this](FString& D)
			{
				WalkedBeforeLoad = WalkSpeed();
				const double Away = FVector2D::Distance(SavedPos, HeroPos());
				D = FString::Printf(TEXT("記録した位置から %.0fcm・速さ %.0fcm/秒・カメラの向き %.0f 度・位置 (%.0f, %.0f)cm"), Away, WalkedBeforeLoad, ControlYaw(), HeroPos().X, HeroPos().Y);
				return Away > 100.0;
			}, 1.0 });
		Steps.Add({ TEXT("Tab でメニューを開き、← で「設定」へ移る"), [this]() { Release(EKeys::S); Tap(EKeys::Tab); },
			[this](double Elapsed)
			{
				const UEvsScreenFlowSubsystem* F = WorldSub<UEvsScreenFlowSubsystem>();
				if (F && F->GetState().Screen == EEvsScreen::Menu && F->GetState().Tab != EEvsMenuTab::Settings)
				{
					TapAgain(EKeys::Left);
				}
				return F && F->GetState().Screen == EEvsScreen::Menu && F->GetState().Tab == EEvsMenuTab::Settings;
			},
			[this](FString& D)
			{
				const UEvsScreenFlowSubsystem* F = WorldSub<UEvsScreenFlowSubsystem>();
				D = FString::Printf(TEXT("画面 %d・項目 %d（%d 設定）"), (int32)Screen(), F ? (int32)F->GetState().Tab : -1, (int32)EEvsMenuTab::Settings);
				return F && F->GetState().Screen == EEvsScreen::Menu && F->GetState().Tab == EEvsMenuTab::Settings;
			}, 0.3, 5.0 });
		// 設定（DEC-188）：カメラの速さを変え、回復薬のキーを K に変え、既定に戻してから、一番下の「題名へ戻る」を選ぶ。
		auto CursorStep = [this](const FString& Label, TFunction<int32()> Target)
		{
			return FPlayStep{ Label, nullptr,
				[this, Target](double Elapsed)
				{
					const UEvsScreenFlowSubsystem* F = WorldSub<UEvsScreenFlowSubsystem>();
					if (F && F->GetState().SettingsCursor != Target())
					{
						TapAgain(EKeys::Down);
					}
					return F && F->GetState().SettingsCursor == Target();
				},
				[this, Target](FString& D)
				{
					const UEvsScreenFlowSubsystem* F = WorldSub<UEvsScreenFlowSubsystem>();
					D = FString::Printf(TEXT("選んでいる行 %d（%d のはず）"), F ? F->GetState().SettingsCursor : -9, Target());
					return F && F->GetState().SettingsCursor == Target();
				}, 0.3, 8.0 };
		};
		auto SettingsNow = [this]() { const UEvsSettingsSubsystem* S = GameSub<UEvsSettingsSubsystem>(); return S ? S->Get() : FEvsSettings(); };
		Steps.Add(CursorStep(TEXT("↓ で「カメラの速さ」の行を選ぶ"), []() { return 4; }));
		Steps.Add({ TEXT("→ でカメラを速くする（100% → 110%）"), [this]() { Tap(EKeys::Right); }, nullptr,
			[SettingsNow](FString& D) { D = FString::Printf(TEXT("カメラの速さ %d%%"), SettingsNow().CameraSpeed); return SettingsNow().CameraSpeed == 110; } });
		Steps.Add(CursorStep(TEXT("↓ で「一時停止」のキーの行を選ぶ"), []() { return EvsSettings::FirstKeyRow() + 1; }));
		Steps.Add({ TEXT("Enter のあと K を押すと、一時停止が K になる"), [this]() { Tap(EKeys::Enter); }, nullptr,
			[this, SettingsNow](FString& D)
			{
				const AEvsPlayerController* PC = Cast<AEvsPlayerController>(GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr);
				if (PC && PC->IsCapturingKey())
				{
					TapAgain(EKeys::K);
				}
				D = FString::Printf(TEXT("一時停止のキー %s・待ち %d"), *EvsSettings::KeyFor(SettingsNow(), 1).ToString(), PC && PC->IsCapturingKey());
				return EvsSettings::KeyFor(SettingsNow(), 1) == FName(TEXT("K"));
			}, 0.6 });
		Steps.Add(CursorStep(TEXT("↓ で「すべて既定に戻す」の行を選ぶ"), []() { return EvsSettings::ResetRow(); }));
		Steps.Add({ TEXT("Enter で既定に戻す（カメラ 100%・一時停止 P）"), [this]() { Tap(EKeys::Enter); }, nullptr,
			[SettingsNow](FString& D)
			{
				D = FString::Printf(TEXT("カメラの速さ %d%%・一時停止のキー %s"), SettingsNow().CameraSpeed, *EvsSettings::KeyFor(SettingsNow(), 1).ToString());
				return SettingsNow().CameraSpeed == 100 && EvsSettings::KeyFor(SettingsNow(), 1) == FName(TEXT("P"));
			} });
		Steps.Add(CursorStep(TEXT("↓ で「題名へ戻る」の行を選ぶ"), []() { return EvsSettings::TitleRow(); }));
		Steps.Add({ TEXT("Enter で題名へ戻る"), [this]() { Tap(EKeys::Enter); }, nullptr,
			[this](FString& D) { D = FString::Printf(TEXT("画面 %d（0 題名）・止まっている %d"), (int32)Screen(), WorldPaused()); return Screen() == EEvsScreen::Title && WorldPaused(); } });
		Steps.Add({ TEXT("C で「つづきから」の枠の一覧を開く"), [this]() { Tap(EKeys::C); }, nullptr,
			[this](FString& D)
			{
				const UEvsScreenFlowSubsystem* F = WorldSub<UEvsScreenFlowSubsystem>();
				D = FString::Printf(TEXT("画面 %d（5 枠）・読み込み %d"), (int32)Screen(), F && F->GetState().bSlotsLoad);
				return Screen() == EEvsScreen::SaveSlots && F && F->GetState().bSlotsLoad;
			} });
		Steps.Add({ TEXT("Enter で 1 の記録から始めると、記録したときに戻る"), [this]() { WorldSub<UEvsScreenFlowSubsystem>()->SetSlotCursor(0); Tap(EKeys::Enter); }, nullptr,
			[this, Potion, Inn](FString& D)
			{
				const double Dist = FVector2D::Distance(SavedPos, HeroPos());
				// 調べるための値：カメラの前（W の向き）が宿の箱の方を向いているか（前と宿の向きの内積。1 に近いほど宿の方）。
				const double YawRad = FMath::DegreesToRadians(ControlYaw());
				const FVector2D ToInn = (SvcM(Inn) - HeroPos()).GetSafeNormal();
				const double FacingInn = FVector2D::DotProduct(FVector2D(FMath::Cos(YawRad), FMath::Sin(YawRad)), ToInn);
				D = FString::Printf(TEXT("記録した位置から %.0fcm・所持金 %d（記録時 %d）・薬 %d（記録時 %d）・位置 (%.0f, %.0f)cm・向き %.0f 度・宿への向きとの内積 %.2f"),
					Dist, Gold(), SavedGold, ItemCount(Potion), SavedPotions, HeroPos().X, HeroPos().Y, ControlYaw(), FacingInn);
				D += FString::Printf(TEXT("・表示はライトありのまま %d・画面 %d・止まっている %d"), ViewIsLit(), (int32)Screen(), WorldPaused());
				return Dist < 100.0 && Gold() == SavedGold && ItemCount(Potion) == SavedPotions && ViewIsLit() && Screen() == EEvsScreen::Playing && !WorldPaused();
			}, 1.0 });
		// 記録した位置は保管所の箱のそばで、S の向きは箱に少し引っかかることがある（読み込む前も 113cm だった）。
		// 確かめたいのは「読み込んだ後も、読み込む前と同じように歩ける」こと。読み込む前に同じ場所から同じ向きへ歩けた速さと比べる。
		// 距離で比べると、重いコマで片方だけ長く測ったときに、正しく歩けていても落ちる（2 時間の試験の 31 周目）。
		Steps.Add({ TEXT("読み込んだ後も、読み込む前に歩けた向き（S）へ同じように歩ける"), [this]() { StartWalk(); Press(EKeys::S); }, nullptr,
			[this](FString& D)
			{
				const double Moved = FVector2D::Distance(WalkStartedPos, HeroPos());
				const double Speed = WalkSpeed();
				D = FString::Printf(TEXT("動いた距離 %.0fcm・速さ %.0fcm/秒（読み込む前は %.0fcm/秒）・カメラの向き %.0f 度・位置 (%.0f, %.0f)cm"), Moved, Speed, WalkedBeforeLoad, ControlYaw(), HeroPos().X, HeroPos().Y);
				return Moved > 100.0 && Speed >= WalkedBeforeLoad * 0.7;
			}, 1.0 });
		// 画面から戻ったときに古い入力で動かない（仕様書 15.04）。主人公が少し歩くので、ほかの段の道すじを変えないよう最後に置く。：W を押したまま画面を開き、開いている間に W を離してから閉じる。
		// 閉じた後に主人公が歩き続けていれば、離したことが届かず押したままになっている。
		auto StaleInputStep = [this](const TCHAR* Label, const FKey OpenKey, const FKey CloseKey)
		{
			FPlayStep Step;
			Step.Label = Label;
			Step.Begin = [this]() { StaleStage = 0; Press(EKeys::W); };
			Step.Update = [this, OpenKey, CloseKey](double Elapsed)
			{
				if (StaleStage == 0 && Elapsed >= 0.4) { Tap(OpenKey); StaleStage = 1; }	// 歩いている途中で開く
				else if (StaleStage == 1 && Elapsed >= 0.8) { Release(EKeys::W); StaleStage = 2; }	// 開いている間に離す
				else if (StaleStage == 2 && Elapsed >= 1.2) { Tap(CloseKey); StaleStage = 3; }	// 閉じる
				else if (StaleStage == 3 && Elapsed >= 1.4) { StaleClosedAt = HeroPos(); StaleStage = 4; }
				return StaleStage == 4 && Elapsed >= 2.4;	// 閉じてから 1 秒見る
			};
			Step.Check = [this](FString& D)
			{
				const double Moved = FVector2D::Distance(StaleClosedAt, HeroPos());
				D = FString::Printf(TEXT("閉じた後 1 秒で動いた距離 %.0fcm・画面 %d・止まっている %d"), Moved, (int32)Screen(), WorldPaused());
				return Moved < 30.0 && Screen() == EEvsScreen::Playing && !WorldPaused();
			};
			Step.MinWaitSec = 0.0;
			Step.TimeoutSec = 10.0;
			return Step;
		};
		Steps.Add(StaleInputStep(TEXT("W を押したままメニューを開き、メニューの間に離して閉じると、主人公は止まっている（仕様書 15.04）"), EKeys::Tab, EKeys::Tab));
		Steps.Add(StaleInputStep(TEXT("W を押したまま戦闘のコマンドを開き、開いている間に離して閉じると、主人公は止まっている（仕様書 15.04）"), EKeys::C, EKeys::C));

		// 章の敵（DEC-325）：第 7 章の手順 2 にすると、ガレリアの大階段の踊り場に光の番人が出る。倒すと印が立って手順が進み、
		// ノバンのストップで止まった 2 体目が出る。最後に元の章へ戻す（ほかの段より後に置く）。
		const FName Guard1(TEXT("ch07_guard1"));
		const FName Guard2(TEXT("ch07_guard2"));
		auto GuardInfo = [this](FName Foe, FVector& OutAt, float& OutHp)
		{
			const AEvsGameMode* Mode = GameMode.Get();
			const UEvsUnitSubsystem* U = WorldSub<UEvsUnitSubsystem>();
			const int32 Unit = Mode ? Mode->GetChapterFoeUnit(Foe) : 0;
			float MaxHp = 0.f;
			return U && Unit != 0 && U->GetUnitLocation(Unit, OutAt) && U->GetUnitHealth(Unit, OutHp, MaxHp);
		};
		auto LandingCm = [this]()
		{
			const UEvsMasterDataSubsystem* Master = GameSub<UEvsMasterDataSubsystem>();
			const FEvsChapterDef* Seven = Master ? EvsChapter::Find(Master->Get().Chapters, TEXT("ch07")) : nullptr;
			FVector2D TownM;
			return Seven && GameMode.Get() && GameMode->GetChapterTownCenterM(*Seven, TownM) ? (TownM + FVector2D(-39.0, 10.0)) * 100.0 : FVector2D(FLT_MAX);
		};
		Steps.Add({ TEXT("章の敵：第 7 章の手順 2（番人を退ける）にし、主人公をガレリアの大階段の 14m 東へ移すと、光の番人が踊り場（地面より高い）に出る"),
			[this, LandingCm]()
			{
				UEvsProgressSubsystem* Progress = GameSub<UEvsProgressSubsystem>();
				AEvsPlayerCharacter* H = Hero();
				const FVector2D Landing = LandingCm();
				if (!Progress || !H || Landing.X == FLT_MAX)
				{
					return;
				}
				SavedChapter = Progress->ChapterId;
				SavedChapterStep = Progress->ChapterStep;
				for (const TCHAR* Flag : { TEXT("story.ch07_guard1"), TEXT("story.ch07_guard2"), TEXT("story.ch07_bucket") })
				{
					Progress->ClearFlag(Flag);
				}
				Progress->ChapterId = TEXT("ch07");
				Progress->ChapterStep = 1;
				const FVector2D At = Landing + FVector2D(0.0, 1400.0);
				const UEvsGroundSubsystem* G = WorldSub<UEvsGroundSubsystem>();
				const double Ground = G && G->HasTerrain() ? G->GetGroundZ(At.X, At.Y) : H->GetActorLocation().Z;
				H->SetActorLocation(FVector(At.X, At.Y, Ground + H->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 20.0), false, nullptr, ETeleportType::TeleportPhysics);
			}, nullptr,
			[this, GuardInfo, LandingCm, Guard1](FString& D)
			{
				FVector At = FVector::ZeroVector;
				float Hp = 0.f;
				const bool bHere = GuardInfo(Guard1, At, Hp);
				const UEvsGroundSubsystem* G = WorldSub<UEvsGroundSubsystem>();
				const double Raised = G && G->HasTerrain() ? At.Z - G->GetGroundZ(LandingCm().X, LandingCm().Y + 1400.0) : 0.0;	// 主人公を移した所（建物の無い地面）
				const double Dist = FVector2D::Distance(FVector2D(At), LandingCm());
				D = FString::Printf(TEXT("番人 %s・体力 %.0f・踊り場の中心から %.0fcm・東 14m の地面より %.0fcm 高い"), bHere ? TEXT("あり") : TEXT("なし"), Hp, Dist, Raised);
				return bHere && Hp > 0.f && Dist < 400.0 && Raised > 120.0;
			}, 0.5, 5.0, TEXT("chapter7_guardian") });
		Steps.Add({ TEXT("章の敵：番人を倒すと、印 story.ch07_guard1 が立ち、第 7 章の手順が進み、止まった 2 体目が出る"),
			[this, Guard1]()
			{
				UEvsUnitSubsystem* U = WorldSub<UEvsUnitSubsystem>();
				AEvsPlayerCharacter* H = Hero();
				const int32 Unit = GameMode.Get() ? GameMode->GetChapterFoeUnit(Guard1) : 0;
				if (U && H && Unit != 0)
				{
					bGuardHpSet = U->SetUnitHealth(Unit, 1.f);
					GuardHealedBefore = U->TotalHealed;
					GuardHpTrace.Reset();
					bGuardBallQueued = U->QueueThrownBall(H->GetFeetLocation() + FVector(0.0, 0.0, 100.0), Unit, 50.f, 4000.f, H->GetUnitId());
				}
			},
			[this, GuardInfo](double Elapsed)
			{
				FVector At;
				float Hp = -1.f;
				if (GuardHpTrace.Len() < 200)
				{
					GuardInfo(TEXT("ch07_guard1"), At, Hp);
					GuardHpTrace += FString::Printf(TEXT("%.0f,"), Hp);
				}
				return Elapsed > 1.0;
			},
			[this, GuardInfo, Guard2](FString& D)
			{
				const UEvsProgressSubsystem* Progress = GameSub<UEvsProgressSubsystem>();
				const UEvsUnitSubsystem* U = WorldSub<UEvsUnitSubsystem>();
				FVector At = FVector::ZeroVector;
				float Hp = 0.f, Stop = 0.f;
				const bool bSecond = GuardInfo(Guard2, At, Hp);
				const bool bStopped = bSecond && U && U->GetUnitStatus(GameMode->GetChapterFoeUnit(Guard2), EEvsStatusKind::Stop, Stop) && Stop > 0.f;
				const bool bFlag = Progress && Progress->HasFlag(TEXT("story.ch07_guard1"));
				const int32 Step = Progress ? Progress->ChapterStep : -1;
				FVector FirstAt = FVector::ZeroVector;
				float FirstHp = -1.f;
				const bool bFirst = GuardInfo(TEXT("ch07_guard1"), FirstAt, FirstHp);
				D = FString::Printf(TEXT("印 %d・手順 %d・1 体目 %d（残る %d・体力 %.0f・体力を 1 に %d・たま %d）・2 体目 %d・ストップの残り %.0f 秒・回復の増え %.0f・体力の移り %s"), bFlag, Step, GameMode->GetChapterFoeUnit(TEXT("ch07_guard1")),
					bFirst, FirstHp, bGuardHpSet, bGuardBallQueued, bSecond, Stop, U ? U->TotalHealed - GuardHealedBefore : -1.f, *GuardHpTrace);
				return bFlag && Step == 2 && GameMode->GetChapterFoeUnit(TEXT("ch07_guard1")) == 0 && bSecond && bStopped;
			}, 0.5, 8.0, TEXT("chapter7_stopped_guardian") });
		Steps.Add({ TEXT("章の敵：元の章へ戻すと、番人は消える"),
			[this]()
			{
				UEvsProgressSubsystem* Progress = GameSub<UEvsProgressSubsystem>();
				if (GameMode.Get() && GameMode->IsDialogueOpen())
				{
					GameMode->CloseDialogue();
				}
				if (Progress)
				{
					Progress->ChapterId = SavedChapter;
					Progress->ChapterStep = SavedChapterStep;
					for (const TCHAR* Flag : { TEXT("story.ch07_guard1"), TEXT("story.ch07_guard2"), TEXT("story.ch07_bucket") })
					{
						Progress->ClearFlag(Flag);
					}
				}
			}, nullptr,
			[this, Guard1, Guard2](FString& D)
			{
				const int32 A = GameMode.Get() ? GameMode->GetChapterFoeUnit(Guard1) : -1;
				const int32 B = GameMode.Get() ? GameMode->GetChapterFoeUnit(Guard2) : -1;
				D = FString::Printf(TEXT("1 体目 %d・2 体目 %d"), A, B);
				return A == 0 && B == 0;
			}, 0.5, 5.0 });

		// 第 8 章のゾーン（DEC-326）：体力が半分を切ると逃げ場（地下への階段の口）へ走って取り戻す。そばに味方がいると塞がれる。
		const FName Zone(TEXT("ch08_zone"));
		auto ZoneLocalCm = [this](const FVector2D& Local)
		{
			const UEvsMasterDataSubsystem* Master = GameSub<UEvsMasterDataSubsystem>();
			const FEvsChapterDef* Eight = Master ? EvsChapter::Find(Master->Get().Chapters, TEXT("ch08")) : nullptr;
			FVector2D TownM;
			return Eight && GameMode.Get() && GameMode->GetChapterTownCenterM(*Eight, TownM) ? (TownM + Local) * 100.0 : FVector2D(FLT_MAX);
		};
		auto ClearZoneFlags = [this]()
		{
			if (UEvsProgressSubsystem* Progress = GameSub<UEvsProgressSubsystem>())
			{
				for (const TCHAR* Flag : { TEXT("story.ch08_zone"), TEXT("story.ch08_zone_blocked") })
				{
					Progress->ClearFlag(Flag);
				}
			}
		};
		auto MoveHeroTo = [this](const FVector2D& Cm)
		{
			AEvsPlayerCharacter* H = Hero();
			if (H && Cm.X != FLT_MAX)
			{
				const UEvsGroundSubsystem* G = WorldSub<UEvsGroundSubsystem>();
				const double Ground = G && G->HasTerrain() ? G->GetGroundZ(Cm.X, Cm.Y) : H->GetActorLocation().Z;
				H->SetActorLocation(FVector(Cm.X, Cm.Y, Ground + H->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 20.0), false, nullptr, ETeleportType::TeleportPhysics);
			}
		};
		Steps.Add({ TEXT("最後の敵：第 8 章の手順 2（ゾーンを広場に押しとどめる）にし、主人公を広場の 14m 東へ移すと、ゾーンが神殿の前の広場に出る"),
			[this, ClearZoneFlags, MoveHeroTo, ZoneLocalCm]()
			{
				UEvsProgressSubsystem* Progress = GameSub<UEvsProgressSubsystem>();
				if (!Progress)
				{
					return;
				}
				SavedChapter = Progress->ChapterId;
				SavedChapterStep = Progress->ChapterStep;
				ClearZoneFlags();
				Progress->ChapterId = TEXT("ch08");
				Progress->ChapterStep = 1;
				MoveHeroTo(ZoneLocalCm(FVector2D(-34.0, -13.0)));
			}, nullptr,
			[this, GuardInfo, Zone, ZoneLocalCm](FString& D)
			{
				FVector At = FVector::ZeroVector;
				float Hp = 0.f;
				const bool bHere = GuardInfo(Zone, At, Hp);
				const double Dist = FVector2D::Distance(FVector2D(At), ZoneLocalCm(FVector2D(-34.0, -27.0)));
				D = FString::Printf(TEXT("ゾーン %s・体力 %.0f・広場の中心から %.0fcm"), bHere ? TEXT("あり") : TEXT("なし"), Hp, Dist);
				return bHere && Hp > 0.f && Dist < 1500.0;
			}, 0.5, 5.0, TEXT("chapter8_zone") });
		Steps.Add({ TEXT("最後の敵：ゾーンの体力を 4 割にすると、逃げ場（地下への階段の口）へ走り、着いて体力を取り戻す"),
			[this, Zone]()
			{
				UEvsUnitSubsystem* U = WorldSub<UEvsUnitSubsystem>();
				const int32 Unit = GameMode.Get() ? GameMode->GetChapterFoeUnit(Zone) : 0;
				float Hp = 0.f, MaxHp = 0.f;
				ZoneMaxMode = 0;
				ZoneTrace.Reset();
				if (U && Unit != 0 && U->GetUnitHealth(Unit, Hp, MaxHp))
				{
					ZoneHpSet = MaxHp * 0.4f;
					ZoneHpBest = ZoneHpSet;
					U->SetUnitHealth(Unit, ZoneHpSet);
				}
			},
			[this, GuardInfo, Zone](double Elapsed)
			{
				FVector At;
				float Hp = 0.f;
				const int32 Mode = GameMode.Get() ? GameMode->GetChapterFoeRefugeMode(Zone) : -1;
				if (GuardInfo(Zone, At, Hp))
				{
					ZoneHpBest = FMath::Max(ZoneHpBest, Hp);
				}
				if (Mode != ZoneMaxMode && ZoneTrace.Len() < 200)
				{
					ZoneTrace += FString::Printf(TEXT("%.1f秒で %d（体力 %.0f）,"), Elapsed, Mode, Hp);
				}
				ZoneMaxMode = FMath::Max(ZoneMaxMode, Mode);
				return (ZoneMaxMode == 2 && ZoneHpBest > ZoneHpSet * 1.5f) || Elapsed > 10.0;
			},
			[this, GuardInfo, Zone, ZoneLocalCm](FString& D)
			{
				FVector At = FVector::ZeroVector;
				float Hp = 0.f;
				GuardInfo(Zone, At, Hp);
				const double Dist = FVector2D::Distance(FVector2D(At), ZoneLocalCm(FVector2D(-27.0, -31.0)));
				const UEvsProgressSubsystem* Progress = GameSub<UEvsProgressSubsystem>();
				const bool bBlocked = Progress && Progress->HasFlag(TEXT("story.ch08_zone_blocked"));
				D = FString::Printf(TEXT("一番大きい段 %d・下げた体力 %.0f・取り戻した体力 %.0f・逃げ場から %.0fcm・塞がれた印 %d・移り %s"), ZoneMaxMode, ZoneHpSet, ZoneHpBest, Dist, bBlocked, *ZoneTrace);
				return ZoneMaxMode == 2 && ZoneHpBest > ZoneHpSet * 1.5f && Dist < 300.0 && !bBlocked;
			}, 0.5, 12.0, TEXT("chapter8_zone_refuge") });
		Steps.Add({ TEXT("最後の敵：主人公が逃げ場に立つと、ゾーンは逃げ場を塞がれ（印 story.ch08_zone_blocked）、体力を取り戻せない"),
			[this, Zone, MoveHeroTo, ZoneLocalCm]()
			{
				MoveHeroTo(ZoneLocalCm(FVector2D(-27.0, -31.0)));
				UEvsUnitSubsystem* U = WorldSub<UEvsUnitSubsystem>();
				const int32 Unit = GameMode.Get() ? GameMode->GetChapterFoeUnit(Zone) : 0;
				float Hp = 0.f, MaxHp = 0.f;
				ZoneTrace.Reset();
				if (U && Unit != 0 && U->GetUnitHealth(Unit, Hp, MaxHp))
				{
					ZoneHpSet = MaxHp * 0.4f;
					U->SetUnitHealth(Unit, ZoneHpSet);
				}
				ZoneHpBest = 0.f;
			},
			[this, GuardInfo, Zone](double Elapsed)
			{
				FVector At;
				float Hp = 0.f;
				if (GuardInfo(Zone, At, Hp))
				{
					ZoneHpBest = FMath::Max(ZoneHpBest, Hp);
				}
				const UEvsProgressSubsystem* Progress = GameSub<UEvsProgressSubsystem>();
				return (Progress && Progress->HasFlag(TEXT("story.ch08_zone_blocked"))) || Elapsed > 15.0;
			},
			[this, Zone](FString& D)
			{
				const UEvsProgressSubsystem* Progress = GameSub<UEvsProgressSubsystem>();
				const bool bBlocked = Progress && Progress->HasFlag(TEXT("story.ch08_zone_blocked"));
				const int32 Mode = GameMode.Get() ? GameMode->GetChapterFoeRefugeMode(Zone) : -1;
				D = FString::Printf(TEXT("塞がれた印 %d・いまの段 %d・下げた体力 %.0f・その後の一番大きい体力 %.0f"), bBlocked, Mode, ZoneHpSet, ZoneHpBest);
				return bBlocked && Mode == 0 && ZoneHpBest < ZoneHpSet * 1.2f;
			}, 0.5, 18.0, TEXT("chapter8_zone_blocked") });
		Steps.Add({ TEXT("最後の敵：ゾーンを倒すと、印 story.ch08_zone が立ち、第 8 章の手順が進む（翌朝へ）"),
			[this, Zone]()
			{
				UEvsUnitSubsystem* U = WorldSub<UEvsUnitSubsystem>();
				AEvsPlayerCharacter* H = Hero();
				const int32 Unit = GameMode.Get() ? GameMode->GetChapterFoeUnit(Zone) : 0;
				if (U && H && Unit != 0)
				{
					bGuardHpSet = U->SetUnitHealth(Unit, 1.f);
					bGuardBallQueued = U->QueueThrownBall(H->GetFeetLocation() + FVector(0.0, 0.0, 100.0), Unit, 50.f, 4000.f, H->GetUnitId());
				}
			},
			// 章の手順は戦いの最中は進まない（UpdateChapter）。ゾーンは主人公と戦っていたので、戦いが終わるまで待つ。
			[this](double Elapsed)
			{
				const UEvsProgressSubsystem* Progress = GameSub<UEvsProgressSubsystem>();
				const UEvsBattleSubsystem* Battle = WorldSub<UEvsBattleSubsystem>();
				ZoneTrace = FString::Printf(TEXT("%.1f 秒・戦いの最中 %d"), Elapsed, Battle && Battle->IsInBattle());
				return (Progress && Progress->ChapterStep == 2) || Elapsed > 8.0;
			},
			[this, Zone](FString& D)
			{
				const UEvsProgressSubsystem* Progress = GameSub<UEvsProgressSubsystem>();
				const bool bFlag = Progress && Progress->HasFlag(TEXT("story.ch08_zone"));
				const int32 Step = Progress ? Progress->ChapterStep : -1;
				const int32 Unit = GameMode.Get() ? GameMode->GetChapterFoeUnit(Zone) : -1;
				D = FString::Printf(TEXT("印 %d・手順 %d・ゾーン %d・体力を 1 に %d・たま %d・待ち %s"), bFlag, Step, Unit, bGuardHpSet, bGuardBallQueued, *ZoneTrace);
				return bFlag && Step == 2 && Unit == 0;
			}, 0.5, 12.0, TEXT("chapter8_zone_down") });
		Steps.Add({ TEXT("最後の敵：元の章へ戻すと、ゾーンは出ない"),
			[this, ClearZoneFlags]()
			{
				UEvsProgressSubsystem* Progress = GameSub<UEvsProgressSubsystem>();
				if (GameMode.Get() && GameMode->IsDialogueOpen())
				{
					GameMode->CloseDialogue();
				}
				if (Progress)
				{
					Progress->ChapterId = SavedChapter;
					Progress->ChapterStep = SavedChapterStep;
				}
				ClearZoneFlags();
			}, nullptr,
			[this, Zone](FString& D)
			{
				const int32 Unit = GameMode.Get() ? GameMode->GetChapterFoeUnit(Zone) : -1;
				D = FString::Printf(TEXT("ゾーン %d"), Unit);
				return Unit == 0;
			}, 0.5, 5.0 });
		// 説明書の地形（DEC-327）：溶岩の川（ラゴンの神殿）と流砂（ハダルの近く）。世界のレベルで、溶岩のマスがあるときだけ。
		if (GameMode.Get() && GameMode->GetLavaBoxCount() > 0)
		{
			struct FTerrainState
			{
				FVector HeroAt = FVector::ZeroVector;
				int32 SkinCount = 0;
				float HpBefore = 0.f;
				float HpFirstSample = -1.f;	// かわを足した段で、溶岩の上へ置いたあと最初に確かめたときの体力（記録用）
				bool bBaselineTaken = false;	// かわを足した段で、基準の体力を取り終えたか
				double PlacedAt = -1.0;		// 溶岩の上へ置いたときの段の経過時間（置いてから溶岩の判定へ反映されるまで待つため）
			};
			TSharedRef<FTerrainState> State = MakeShared<FTerrainState>();
			const FName Skin = EvsSpecialTerrain::LavaWardItem();
			auto PlaceHeroM = [this](const FVector2D& M)
			{
				AEvsPlayerCharacter* H = Hero();
				if (H)
				{
					const UEvsGroundSubsystem* G = WorldSub<UEvsGroundSubsystem>();
					const double Ground = G && G->HasTerrain() ? G->GetGroundZ(M.X * 100.0, M.Y * 100.0) : H->GetActorLocation().Z;
					H->SetActorLocation(FVector(M.X * 100.0, M.Y * 100.0, Ground + H->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 20.0), false, nullptr, ETeleportType::TeleportPhysics);
				}
			};
			auto HeroHp = [this]()
			{
				float Hp = 0.f, MaxHp = 0.f;
				const UEvsUnitSubsystem* Units = WorldSub<UEvsUnitSubsystem>();
				AEvsPlayerCharacter* H = Hero();
				return Units && H && Units->GetUnitHealth(H->GetUnitId(), Hp, MaxHp) ? Hp : -1.f;
			};
			Steps.Add({ TEXT("溶岩の川：サラマンダのかわを持たずにラゴンの神殿の溶岩のマスに立つと、体力が減る"),
				[this, State, Skin, PlaceHeroM, HeroHp]()
				{
					if (AEvsPlayerCharacter* H = Hero())
					{
						State->HeroAt = H->GetActorLocation();
					}
					if (UEvsInventorySubsystem* Inventory = GameSub<UEvsInventorySubsystem>())
					{
						State->SkinCount = Inventory->GetCount(Skin);
						if (State->SkinCount > 0)
						{
							Inventory->RemoveItem(Skin, State->SkinCount);
						}
					}
					State->HpBefore = HeroHp();
					PlaceHeroM(GameMode->GetLavaBoxesM()[0].GetCenter());
				}, nullptr,
				[this, State, HeroHp](FString& D)
				{
					const float Hp = HeroHp();
					D = FString::Printf(TEXT("溶岩の上 %d・体力 %.0f → %.0f"), GameMode->IsHeroOnLava() ? 1 : 0, State->HpBefore, Hp);
					return GameMode->IsHeroOnLava() && Hp >= 0.f && State->HpBefore - Hp >= 40.f;
				}, 1.0, 6.0, TEXT("lava_river") });
			Steps.Add({ TEXT("溶岩のそばの熱：サラマンダのかわを持たずに溶岩の隣の床に立つと、溶岩より少しずつ体力が減る"),
				[this, State, PlaceHeroM, HeroHp]()
				{
					State->HpBefore = HeroHp();
					if (GameMode->GetHeatFloorPointsM().Num() > 0)
					{
						PlaceHeroM(GameMode->GetHeatFloorPointsM()[0]);
					}
				}, nullptr,
				[this, State, HeroHp](FString& D)
				{
					const float Hp = HeroHp();
					const float Lost = State->HpBefore - Hp;
					D = FString::Printf(TEXT("熱の範囲 %d・溶岩の上 %d・熱だけの床 %d・体力 %.0f → %.0f"), GameMode->IsHeroInHeat() ? 1 : 0, GameMode->IsHeroOnLava() ? 1 : 0,
						GameMode->GetHeatFloorPointsM().Num(), State->HpBefore, Hp);
					// 1 秒 10 なので、1 秒を待つと 8 以上減る。溶岩（1 秒 50）なら 1 秒で 40 を超える。
					return GameMode->IsHeroInHeat() && !GameMode->IsHeroOnLava() && Hp >= 0.f && Lost >= 8.f && Lost < 40.f;
				}, 1.0, 3.0, TEXT("lava_heat") });
			Steps.Add({ TEXT("溶岩の川：サラマンダのかわを持てば、溶岩の上でも体力が減らない"),
				[this, State, Skin]()
				{
					if (UEvsInventorySubsystem* Inventory = GameSub<UEvsInventorySubsystem>())
					{
						Inventory->AddItem(Skin, 1);
					}
					State->HpFirstSample = -1.f;
					State->bBaselineTaken = false;
				},
				// 前の段（溶岩のそばの熱）が積んだ被害が、まだ適用されずに残っていることがある（画面が大きくてフレームが長いと起きる。2026-12-16 の調べ）。
				// それを基準の体力に混ぜないよう、被害の待ち行列が空になってから基準を取り、そのあとで溶岩の上へ置く。
				[this, State, PlaceHeroM, HeroHp](double Elapsed)
				{
					if (State->bBaselineTaken)
					{
						// 置いたあと、溶岩の判定へ反映されるまで（1 秒）待つ。
						return Elapsed - State->PlacedAt >= 1.0;
					}
					if (const UEvsUnitSubsystem* Units = WorldSub<UEvsUnitSubsystem>())
					{
						if (Units->DamageRequests.Num() > 0)
						{
							return false;
						}
					}
					State->HpBefore = HeroHp();
					State->bBaselineTaken = true;
					State->PlacedAt = Elapsed;
					PlaceHeroM(GameMode->GetLavaBoxesM()[0].GetCenter());
					return false;
				},
				[this, State, HeroHp](FString& D)
				{
					const float Hp = HeroHp();
					if (State->HpFirstSample < 0.f)
					{
						State->HpFirstSample = Hp;
					}
					D = FString::Printf(TEXT("溶岩の上 %d・体力 %.0f → %.0f（置いたあと最初に確かめたとき %.0f・基準を取った %d）"), GameMode->IsHeroOnLava() ? 1 : 0, State->HpBefore, Hp, State->HpFirstSample, State->bBaselineTaken ? 1 : 0);
					return State->bBaselineTaken && GameMode->IsHeroOnLava() && Hp >= State->HpBefore;
				}, 1.5, 4.0 });
			Steps.Add({ TEXT("流砂：ハダルの近くの流砂を踏むと、飲み込まれてハダルの外れへ運ばれ、運ばれた印が立つ"),
				[this, State, Skin, PlaceHeroM]()
				{
					if (UEvsInventorySubsystem* Inventory = GameSub<UEvsInventorySubsystem>())
					{
						Inventory->RemoveItem(Skin, 1);
						if (State->SkinCount > 0)
						{
							Inventory->AddItem(Skin, State->SkinCount);
						}
					}
					const UEvsMasterDataSubsystem* Master = GameSub<UEvsMasterDataSubsystem>();
					if (Master && Master->Get().SpecialTerrain.Quicksands.Num() > 0)
					{
						FVector2D Center = FVector2D::ZeroVector;
						const TArray<FEvsFootingPoint>& Polygon = Master->Get().SpecialTerrain.Quicksands[0].Polygon;
						for (const FEvsFootingPoint& P : Polygon)
						{
							Center += FVector2D(P.X, P.Y) / Polygon.Num();
						}
						PlaceHeroM(Center);
					}
				}, nullptr,
				[this](FString& D)
				{
					AEvsPlayerCharacter* H = Hero();
					const EvsTravel::FTownSite* Hadar = GameMode->GetTravelTowns().FindByPredicate([](const EvsTravel::FTownSite& T) { return T.Id == FName(TEXT("TWN-000013")); });
					if (!H || !Hadar)
					{
						D = TEXT("主人公かハダルが無い");
						return false;
					}
					const double Dist = FVector2D::Distance(FVector2D(H->GetActorLocation()) / 100.0, Hadar->Center);
					const UEvsProgressSubsystem* Progress = GameSub<UEvsProgressSubsystem>();
					const bool bCarried = Progress && Progress->HasFlag(EvsSpecialTerrain::QuicksandCarriedFlag());
					D = FString::Printf(TEXT("ハダルの中心から %.0fm（半径 %.0fm）・運ばれた印 %d"), Dist, Hadar->RadiusM, bCarried ? 1 : 0);
					// 運ばれた印が立つと、ハダルの老人が「流砂に救われた」話に変える。
					return Dist > Hadar->RadiusM && Dist < Hadar->RadiusM + 40.0 && bCarried;
				}, 0.5, 5.0, TEXT("quicksand") });
			Steps.Add({ TEXT("説明書の地形の見た目：流砂の円が 3 つ、霧の海の線の深い海に霧の壁があり、霧の外の空に光の玉が浮かぶ"),
				[]() {}, nullptr,
				[this](FString& D)
				{
					const AEvsSpecialTerrainActor* Actor = GameMode->GetSpecialTerrainActor();
					const int32 Sands = Actor ? Actor->GetQuicksandCount() : 0;
					const int32 Fogs = Actor ? Actor->GetFogSegmentCount() : 0;
					const int32 Lights = Actor ? Actor->GetFogLightCount() : 0;
					D = FString::Printf(TEXT("流砂の円 %d・霧の壁 %d 区切り・霧の奥の光 %d"), Sands, Fogs, Lights);
					return Sands == 3 && Fogs > 0 && Lights > 0 && Lights <= Fogs / AEvsSpecialTerrainActor::FogLightEverySegments + 4;
				}, 0.1, 1.0 });
			Steps.Add({ TEXT("説明書の地形の後片付け：主人公を元の場所へ戻す"),
				[this, State]()
				{
					if (AEvsPlayerCharacter* H = Hero())
					{
						H->SetActorLocation(State->HeroAt, false, nullptr, ETeleportType::TeleportPhysics);
					}
				}, nullptr,
				[this](FString& D)
				{
					D = FString::Printf(TEXT("溶岩の上 %d"), GameMode->IsHeroOnLava() ? 1 : 0);
					return !GameMode->IsHeroOnLava();
				}, 0.3, 3.0 });
		}
	}
}

bool EvsPlayTest::IsRequested()
{
	return FParse::Param(FCommandLine::Get(), TEXT("EvsPlayTest"));
}


void EvsPlayTest::Start(AEvsGameMode* GameMode)
{
	if (!GameMode || !GameMode->GetWorld())
	{
		return;
	}
	// 前回の遊びの試験の記録を消してから始める（「playtest_」の付いた枠だけ。利用者の記録には触らない）。
	for (int32 Index = 0; Index < EvsSave::SlotCount; ++Index)
	{
		IFileManager::Get().Delete(*UEvsSaveSubsystem::GetSlotPath(UEvsSaveSubsystem::SlotName(Index)), false, true, true);
	}
	// 前回の遊びの試験の設定（「playtest_」の付いたファイル）を消す。
	IFileManager::Get().Delete(*UEvsSettingsSubsystem::GetSettingsPath(), false, true, true);
	// 前回の画像を消す（今回の様子だけを残す）。
	IFileManager::Get().DeleteDirectory(*ShotDir(), false, true);
	double SoakMinutes = 0.0;
	if (EvsBenchPlan::ReadSoakMinutes(FCommandLine::Get(), SoakMinutes))
	{
		MakeShared<FSoakRunner>(GameMode, SoakMinutes)->Run();
		return;
	}
	MakeShared<FPlayTestRunner>(GameMode)->Run();
}
#endif	// UE_BUILD_SHIPPING
