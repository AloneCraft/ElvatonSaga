// ゲームモード：検証用の撮影と測定。
#include "EvsGameFrameworkInternal.h"
#include "Camera/CameraActor.h"

using namespace EvsGameInternal;

void AEvsGameMode::SetupTitleScreen()
{
	UWorld* World = GetWorld();
#if UE_BUILD_SHIPPING
	// 出荷用の構成では、検証用の起動引数を読まない（引数の文字列もバイナリに残さない。DEC-268）。
	const bool bVerification = false;
	const bool bShotScreens = false;
#else
	const bool bVerification = FParse::Param(FCommandLine::Get(), TEXT("EvsAutoShot")) || FParse::Param(FCommandLine::Get(), TEXT("EvsBench"))
		|| IsMeetingForCheck();
	const bool bShotScreens = FParse::Param(FCommandLine::Get(), TEXT("EvsShotScreens"));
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
	// 【検証用】-EvsShotScreens：題名 → はじめから → メニューの項目を順に開き、画面を Work/Screens/ へ保存して終了する。
	// 題名とメニューの間はゲームが止まり、ワールドのタイマーも止まるので、止まらない時計（FTSTicker）で進める。
	// 各段階で「止まっているか」をログへ書く（自動試験では操作役がいないため、一時停止はここで確かめる）。
	const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Work") / TEXT("Screens"));
	TWeakObjectPtr<UEvsScreenFlowSubsystem> WeakFlow = Flow;
	TWeakObjectPtr<UEvsBattleSubsystem> WeakBattle = World->GetSubsystem<UEvsBattleSubsystem>();
	TWeakObjectPtr<AEvsGameMode> WeakMode = this;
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
		{ 4.0, [WeakFlow, WeakMode]()
			{
				if (WeakFlow.IsValid()) { WeakFlow->StartNewGame(); }
				if (AEvsGameMode* Mode = WeakMode.Get()) { Mode->AddEveryoneForCheck(); }	// 仲間の一覧に人が並ぶ画像を撮る
			} },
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
		{ 12.0, [WeakFlow, Report]() { if (WeakFlow.IsValid()) { WeakFlow->CloseMenu(); } Report(TEXT("メニューを閉じた")); } },
		// 利用者が P キーで止めてからメニューを開いて閉じると、止めたままになるか。
		{ 13.0, [WeakFlow, WeakBattle, Report]()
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
		{ 15.0, []() { FPlatformMisc::RequestExit(false); } },
	};
	const double Start = FPlatformTime::Seconds();
	TSharedRef<int32> Next = MakeShared<int32>(0);
	FTSTicker::GetCoreTicker().AddTicker(TEXT("EvsShotScreens"), 0.f, [Steps, Start, Next](float) -> bool
	{
		const double Elapsed = FPlatformTime::Seconds() - Start;
		while (*Next < Steps.Num() && Elapsed >= Steps[*Next].Time)
		{
			Steps[(*Next)++].Action();
		}
		return *Next < Steps.Num();
	});
#else
	(void)bShotScreens;
#endif	// !UE_BUILD_SHIPPING
}

void AEvsGameMode::AddEveryoneForCheck()
{
#if !UE_BUILD_SHIPPING
	if (const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this))
	{
		for (const int32 PersonId : Master->Get().GetStoryPeople())
		{
			AddPersonToRoster(PersonId);
		}
	}
#endif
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
//   -EvsShotTalk=人,人 : -EvsAutoShot と一緒に使う。主人公を、その人の前へ順に移して話しかけ、Work/Screens/talk_人.png へ撮って終わる（人の置き場所と台詞の窓の確かめ）。
//   -EvsShotUnits=種類,種類 : -EvsAutoShot と一緒に使う。その敵を主人公の前へ出し、待機・攻撃・食らい・倒れるを Work/Screens/units_番号.png へ撮って終わる。
//   -EvsMeet=種類,種類 : 利用者が手で確かめるための起動（Tools/meet_monsters.bat）。題名を出さずに始め、その敵を主人公の前へ出す。全部倒すと、また出す。終了はしない。
//                  仲間は出さず、主人公は体力が減らない。記録はできない（遊んでいる記録を上書きしない）。
// 画面を出さない実行（-RenderOffscreen）で、表示と速さの目安を確かめるために使う。
void AEvsGameMode::SetupAutoShot()
{
#if UE_BUILD_SHIPPING
	return;	// 出荷用の構成では、検証用の起動引数を受け付けない（DEC-268）
#else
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
				const UEvsGroundSubsystem* Ground = GetWorld()->GetSubsystem<UEvsGroundSubsystem>();
				if (!Who)
				{
					UE_LOG(LogEvsGame, Warning, TEXT("検証用：話せる人 %s がいない"), *Id);
					return;
				}
				const FVector At = Who->GetActorLocation();
				UE_LOG(LogEvsGame, Display, TEXT("検証用：%s は %s（いる %d）"), *Id, *At.ToString(), Who->IsPresent() ? 1 : 0);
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
		Timers.SetTimer(MoveHandle, FTimerDelegate::CreateWeakLambda(this, [this]() { SpawnBenchArmies(100, 200); }), 3.f, false);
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
	Timers.SetTimer(MeasureStartHandle, FTimerDelegate::CreateWeakLambda(this, [Measure]()
	{
		Measure->StartSeconds = FPlatformTime::Seconds();
		Measure->StartFrame = GFrameCounter;
	}), 12.f, false);

	Timers.SetTimer(SecondShotHandle, FTimerDelegate::CreateWeakLambda(this, [this, Dir, Prefix, Measure, bBench]()
	{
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
		FFileHelper::SaveStringToFile(Report, *(FPaths::ProjectDir() / TEXT("Work") / TEXT("CombatProto") / (bBench ? TEXT("bench_latest.json") : TEXT("autoshot_latest.json"))),
			FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		FScreenshotRequest::RequestScreenshot(Dir / (Prefix + TEXT("_2.png")), true, false);
	}), 20.f, false);

	// 終了だけは、ゲームの時間ではなく実時間で数える。途中で主人公が倒れてゲームオーバーになると
	// ゲームが一時停止し、ゲームの時間のタイマーが止まって、いつまでも終わらなくなるため（DEC-180）。
	const double ExitAt = FPlatformTime::Seconds() + 24.0;
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([ExitAt](float)
	{
		if (FPlatformTime::Seconds() < ExitAt)
		{
			return true;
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
