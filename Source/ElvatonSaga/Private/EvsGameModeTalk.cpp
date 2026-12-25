// ゲームモード：会話・イベント・章・クエスト。
#include "EvsGameFrameworkInternal.h"

using namespace EvsGameInternal;

bool AEvsGameMode::Talk(FName TalkerId, FString& OutSpeaker, FString& OutLine)
{
	return StartTalkEvent(TalkerId, TEXT("talk"), OutSpeaker, OutLine);
}

EvsEvent::FContext AEvsGameMode::MakeEventContext()
{
	EvsEvent::FContext Context;
	TWeakObjectPtr<AEvsGameMode> Self = this;
	Context.HasFlag = [Self](FName Flag)
	{
		const UEvsProgressSubsystem* Progress = Self.IsValid() ? GetGameSubsystem<UEvsProgressSubsystem>(Self.Get()) : nullptr;
		return Progress && Progress->HasFlag(Flag);
	};
	Context.SetFlag = [Self](FName Flag)
	{
		UEvsProgressSubsystem* Progress = Self.IsValid() ? GetGameSubsystem<UEvsProgressSubsystem>(Self.Get()) : nullptr;
		if (!Progress || Progress->HasFlag(Flag))
		{
			return;
		}
		Progress->SetFlag(Flag);
		UEvsNoticeSubsystem* Notice = GetGameSubsystem<UEvsNoticeSubsystem>(Self.Get());
		// 章の手順の印は、章の仕組みが新しい目的を知らせるので、ここでは知らせない（DEC-318）。
		const UEvsMasterDataSubsystem* FlagMaster = GetGameSubsystem<UEvsMasterDataSubsystem>(Self.Get());
		const bool bChapterFlag = FlagMaster && FlagMaster->Get().Chapters.Chapters.ContainsByPredicate([Flag](const FEvsChapterDef& Chapter)
		{
			auto InSteps = [Flag](const TArray<FEvsChapterStepDef>& Steps) { return Steps.ContainsByPredicate([Flag](const FEvsChapterStepDef& Step) { return Step.Flags.Contains(Flag); }); };
			return InSteps(Chapter.Steps) || Chapter.Strands.ContainsByPredicate([&InSteps](const FEvsChapterStrandDef& Strand) { return InSteps(Strand.Steps); });
		});
		// 山にいる人を下ろした印は、台詞で分かるので知らせない（DEC-442）。
		const bool bMountainFlag = FlagMaster && FlagMaster->Get().MountainBreaks.Breaks.ContainsByPredicate([Flag](const FEvsMountainBreakDef& Def) { return Def.NeedFlags.Contains(Flag); });
		// 島が現れた印・時の門が開いた印・じゅもんのしょを預けた印・予言を聞いた印も、台詞で分かるので知らせない（DEC-460）。
		const bool bIslandFlag = FlagMaster && (FlagMaster->Get().TimeGates.Gates.ContainsByPredicate([Flag](const FEvsTimeGateDef& Def) { return Def.Flag == Flag; })
			|| FlagMaster->Get().YuriaIsland.Islands.ContainsByPredicate([Flag](const FEvsYuriaIslandDef& Def) { return Def.RisenFlag == Flag; })
			|| Flag == FName(TEXT("story.sara_book")) || Flag == FName(TEXT("story.louida_prophecy")));
		// 神殿でまきものを受け取った印は、台詞が受け取りを伝えるので知らせない（DEC-379・387）。
		if (Notice && !bChapterFlag && !bMountainFlag && !bIslandFlag && Flag.ToString().StartsWith(TEXT("story.")) && !Flag.ToString().StartsWith(TEXT("story.temple_scroll_")))
		{
			Notice->Post(TEXT("物語が進んだ（【仮】中身は未作成）"));
		}
	};
	Context.Warp = [Self](FName TalkerId)
	{
		if (Self.IsValid())
		{
			Self->PendingWarpTalker = TalkerId;	// 窓が閉じてから移す（窓が開いたまま離れると閉じてしまう）
		}
	};
	Context.Camera = [Self](const FString& Spec)
	{
		if (Self.IsValid())
		{
			Self->EventCameraSpec = Spec;	// 次に窓へ出る台詞から、カメラを移す（DEC-323）
		}
	};
	// 仲間の加わり・一時離脱・戻り（DEC-461）。お知らせは出さない（DEC-375(5)）。
	Context.Join = [Self](int32 PersonId) { if (Self.IsValid()) { Self->AddPersonToRoster(PersonId); } };
	Context.Away = [Self](int32 PersonId) { if (Self.IsValid()) { Self->SetMemberAway(PersonId); } };
	Context.Return = [Self](int32 PersonId) { if (Self.IsValid()) { Self->ReturnMember(PersonId); } };
	Context.HasRoom = [Self](FName ItemId)
	{
		const UEvsInventorySubsystem* Inventory = Self.IsValid() ? GetGameSubsystem<UEvsInventorySubsystem>(Self.Get()) : nullptr;
		return Inventory && EvsInventory::HasRoom(Inventory->GetState(), ItemId, 1);
	};
	Context.HasItem = [Self](FName ItemId)
	{
		const UEvsInventorySubsystem* Inventory = Self.IsValid() ? GetGameSubsystem<UEvsInventorySubsystem>(Self.Get()) : nullptr;
		return Inventory && EvsInventory::GetCount(Inventory->GetState(), ItemId) > 0;
	};
	Context.AddItem = [Self](FName ItemId)
	{
		UEvsInventorySubsystem* Inventory = Self.IsValid() ? GetGameSubsystem<UEvsInventorySubsystem>(Self.Get()) : nullptr;
		UEvsProgressSubsystem* Progress = Self.IsValid() ? GetGameSubsystem<UEvsProgressSubsystem>(Self.Get()) : nullptr;
		const UEvsMasterDataSubsystem* Master = Self.IsValid() ? GetGameSubsystem<UEvsMasterDataSubsystem>(Self.Get()) : nullptr;
		const FEvsItemDef* Item = Master ? Master->Get().FindItem(ItemId) : nullptr;
		if (!Inventory || !Item || !Inventory->AddItem(ItemId, 1))
		{
			return;
		}
		// 移動の魔法のまきものは、宝箱と同じくパーティー全体の「覚えた」印を立てる（DEC-278）。
		const FName LearnFlag = EvsTravel::LearnFlagFor(Item->GrantsTravel);
		if (Progress && !LearnFlag.IsNone())
		{
			Progress->SetFlag(LearnFlag);
		}
	};
	Context.RemoveItem = [Self](FName ItemId)
	{
		if (UEvsInventorySubsystem* Inventory = Self.IsValid() ? GetGameSubsystem<UEvsInventorySubsystem>(Self.Get()) : nullptr)
		{
			Inventory->RemoveItem(ItemId, 1);
		}
	};
	Context.AtChapter = [Self](FName Chapter, int32 StepNumber)
	{
		const UEvsProgressSubsystem* Progress = Self.IsValid() ? GetGameSubsystem<UEvsProgressSubsystem>(Self.Get()) : nullptr;
		const UEvsMasterDataSubsystem* Master = Self.IsValid() ? GetGameSubsystem<UEvsMasterDataSubsystem>(Self.Get()) : nullptr;
		return Progress && Master && EvsChapter::AtLeast(Master->Get().Chapters, Progress->ChapterId, Progress->ChapterStep, Chapter, StepNumber);
	};
	Context.ClearFlag = [Self](FName Flag)
	{
		if (UEvsProgressSubsystem* Progress = Self.IsValid() ? GetGameSubsystem<UEvsProgressSubsystem>(Self.Get()) : nullptr)
		{
			Progress->ClearFlag(Flag);
		}
	};
	Context.CanReport = [Self](FName QuestId)
	{
		const UEvsQuestSubsystem* Quests = Self.IsValid() ? GetGameSubsystem<UEvsQuestSubsystem>(Self.Get()) : nullptr;
		const FEvsQuestProgress* P = Quests ? EvsQuest::Find(Quests->GetLog(), QuestId) : nullptr;
		return P && P->State == EEvsQuestState::Completed;
	};
	Context.CanOffer = [Self](FName QuestId)
	{
		const UEvsQuestSubsystem* Quests = Self.IsValid() ? GetGameSubsystem<UEvsQuestSubsystem>(Self.Get()) : nullptr;
		const UEvsMasterDataSubsystem* Master = Self.IsValid() ? GetGameSubsystem<UEvsMasterDataSubsystem>(Self.Get()) : nullptr;
		const FEvsQuestDef* Def = Master ? Master->Get().FindQuest(QuestId) : nullptr;
		return Quests && Def && EvsQuest::IsOffered(Quests->GetLog(), *Def);
	};
	Context.Report = [Self](FName QuestId, FString& OutMessage)
	{
		UEvsQuestSubsystem* Quests = Self.IsValid() ? GetGameSubsystem<UEvsQuestSubsystem>(Self.Get()) : nullptr;
		const bool bReported = Quests && Quests->Report(QuestId, OutMessage);
		if (bReported)
		{
			Self->AutoSave(TEXT("クエストを報告した"));
		}
		return bReported;
	};
	Context.Offer = [Self](FName QuestId, FString& OutText)
	{
		const UEvsMasterDataSubsystem* Master = Self.IsValid() ? GetGameSubsystem<UEvsMasterDataSubsystem>(Self.Get()) : nullptr;
		UEvsScreenFlowSubsystem* Flow = Self.IsValid() ? Self->GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>() : nullptr;
		const FEvsQuestDef* Def = Master ? Master->Get().FindQuest(QuestId) : nullptr;
		if (!Def || !Flow || !Flow->OpenQuestOffer(QuestId))
		{
			return false;
		}
		OutText = FString::Printf(TEXT("【依頼】%s：%s"), *Def->Title, *Def->Description);
		return true;
	};
	return Context;
}

void AEvsGameMode::ShowEventLine(FName Who, const FString& Text)
{
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const FEvsTalkerDef* Def = Master ? Master->Get().Scenario.Talkers.FindByPredicate([Who](const FEvsTalkerDef& Talker) { return Talker.Id == Who; }) : nullptr;
	const EvsTalkWindow::FLine Line{ Who == EvsEvent::HeroSpeaker ? GetHeroDisplayName() : Def ? Def->Name : Who.ToString(), Text };
	const UEvsSettingsSubsystem* Settings = GetGameSubsystem<UEvsSettingsSubsystem>(this);
	const double CharsPerSec = EvsTalkWindow::CharsPerSecond(Settings ? Settings->Get().TalkSpeed : FEvsSettings().TalkSpeed);
	EvsTalkWindow::Open(Dialogue, { Line }, EvsDialogueNow(-1.0), CharsPerSec);
	EvsTalkWindow::AddHistory(DialogueHistory, Line);
}

bool AEvsGameMode::StartTalkEvent(FName TalkerId, FName By, FString& OutSpeaker, FString& OutLine)
{
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	const FEvsEventDef* Event = Master ? Master->Get().FindEvent(TalkerId, By) : nullptr;
	if (!Event || !Progress || (Event->bOnce && Progress->HasFlag(EvsEvent::OnceFlag(Event->Id))))
	{
		return false;
	}
	if (const AEvsTalker* Present = FindTalker(TalkerId); Present && !Present->IsPresent())
	{
		return false;	// 章の間だけいる人が、いまはいない（DEC-320）
	}
	// 話す目標のクエスト（DEC-183）は、イベントの中身によらず、話しかけたことで進める。
	if (UEvsQuestSubsystem* Quests = GetGameSubsystem<UEvsQuestSubsystem>(this))
	{
		Quests->NotifyTalk(TalkerId);
	}
	EvsTalkWindow::Close(Dialogue);
	FName Who;
	FString Text;
	const EvsEvent::FRunner::EStop Stop = EventRunner.Start(*Event, MakeEventContext(), Who, Text);
	if (Stop == EvsEvent::FRunner::EStop::Finished)
	{
		return false;	// 窓に出すものが無かった（印だけのイベントなど）
	}
	ShowEventLine(Who, Text);
	DialogueTalker = TalkerId;
	BumpBlockedTalker = TalkerId;	// 話した相手とは、一度離れるまでぶつかっても話し始めない
	OutSpeaker = Dialogue.Lines[0].Speaker;
	OutLine = Dialogue.Lines[0].Text;
	return true;
}

EvsTalkWindow::EStep AEvsGameMode::AdvanceDialogue(double Now)
{
	const EvsTalkWindow::EStep Step = EvsTalkWindow::Advance(Dialogue, EvsDialogueNow(Now));
	if (Step != EvsTalkWindow::EStep::Closed || !EventRunner.IsRunning())
	{
		return Step;
	}
	// 台詞を送り終えたら、イベントの続きを進める。次の台詞があれば窓に出す。
	FName Who;
	FString Text;
	const EvsEvent::FRunner::EStop Stop = EventRunner.Continue(MakeEventContext(), Who, Text);
	if (Stop == EvsEvent::FRunner::EStop::Finished || Text.IsEmpty())
	{
		return EvsTalkWindow::EStep::Closed;
	}
	ShowEventLine(Who, Text);
	if (Now >= 0.0)
	{
		Dialogue.PageShownAt = Now;	// 試験が渡した時刻に合わせる
	}
	return EvsTalkWindow::EStep::NextLine;
}

void AEvsGameMode::CloseDialogue()
{
	EvsTalkWindow::Close(Dialogue);
	EventRunner.Stop();	// 途中で閉じたイベントの残りは行わない
}

void AEvsGameMode::ResetDialogue()
{
	EvsTalkWindow::Close(Dialogue);
	EventRunner.Stop();
	DialogueTalker = NAME_None;
	BumpBlockedTalker = NAME_None;
	MountainScenePending = NAME_None;
	DialogueHistory.Reset();
}

bool AEvsGameMode::GetDialogueView(FString& OutSpeaker, FString& OutVisibleText, bool& bOutPageDone, double Now) const
{
	if (!Dialogue.IsOpen())
	{
		return false;
	}
	const double At = EvsDialogueNow(Now);
	OutSpeaker = Dialogue.Lines[Dialogue.Line].Speaker;
	OutVisibleText = EvsTalkWindow::VisibleText(Dialogue, At);
	bOutPageDone = EvsTalkWindow::IsPageDone(Dialogue, At);
	return true;
}

bool AEvsGameMode::UpdateDialogue(const FVector& HeroFeet, const FVector2D& MoveDir)
{
	const UEvsBattleSubsystem* Battle = GetWorld()->GetSubsystem<UEvsBattleSubsystem>();
	const bool bInBattle = Battle && Battle->IsInBattle();
	const FVector2D Hero(HeroFeet);
	// 窓を閉じる：相手から離れたとき・戦闘が始まったとき（時間がたっても閉じない。DEC-291）。
	if (Dialogue.IsOpen())
	{
		// 場面の窓（相手のいない窓。DEC-318）は、離れても閉じない。
		const AEvsTalker* With = FindTalker(DialogueTalker);
		if (bInBattle || (!DialogueTalker.IsNone() && (!With || FVector2D::Distance(Hero, FVector2D(With->GetActorLocation())) > EvsTalkWindow::CloseDistanceCm)))
		{
			CloseDialogue();
		}
	}
	// 話した相手から一度離れたら、またぶつかって話せる。
	if (!BumpBlockedTalker.IsNone())
	{
		const AEvsTalker* Blocked = FindTalker(BumpBlockedTalker);
		if (!Blocked || FVector2D::Distance(Hero, FVector2D(Blocked->GetActorLocation())) > EvsTalkWindow::BumpRearmCm)
		{
			BumpBlockedTalker = NAME_None;
		}
	}
	// ぶつかって話す：窓が閉じていて、戦闘中でなく、遊ぶ画面のとき。
	const UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
	if (Dialogue.IsOpen() || bInBattle || (Flow && !Flow->AllowsGameplayInput()) || (Battle && Battle->IsCommandOpen()) || MoveDir.IsNearlyZero())
	{
		return false;
	}
	for (const AEvsTalker* Talker : Talkers)
	{
		if (Talker && Talker->IsPresent() && EvsTalkWindow::ShouldBumpTalk(Hero, MoveDir, FVector2D(Talker->GetActorLocation()), Talker->GetTalkerId() != BumpBlockedTalker))
		{
			FString Speaker;
			FString Line;
			return StartTalkEvent(Talker->GetTalkerId(), TEXT("bump"), Speaker, Line);
		}
	}
	return false;
}

bool AEvsGameMode::GetChapterTownCenterM(const FEvsChapterDef& Chapter, FVector2D& OutM) const
{
	const EvsTravel::FTownSite* Town = TravelTowns.FindByPredicate([&Chapter](const EvsTravel::FTownSite& T) { return T.Id == FName(*Chapter.Town); });
	if (!Town)
	{
		return false;
	}
	OutM = Town->Center;
	return true;
}

FString AEvsGameMode::GetChapterHudLine() const
{
	const UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const FEvsChapterDef* Chapter = Progress && Master ? EvsChapter::Find(Master->Get().Chapters, Progress->ChapterId) : nullptr;
	return Chapter ? EvsChapter::HudLine(*Chapter, Progress->ChapterStep, [Progress](FName Flag) { return Progress->HasFlag(Flag); }) : FString();
}

bool AEvsGameMode::IsTalkerPresent(const FEvsTalkerDef& Def) const
{
	const UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	if (!Progress || !Master)
	{
		return true;
	}
	// 仲間になる人は、名簿にいる間は、ここには立たない（DEC-461）。
	if (Def.Person != 0 && Party && EvsParty::Find(Party->GetRoster(), Def.Person))
	{
		return false;
	}
	return EvsChapter::IsPresent(Master->Get().Chapters, Progress->ChapterId, Progress->ChapterStep, Def.From, Def.Until,
		[Progress](FName Flag) { return Progress->HasFlag(Flag); });
}

void AEvsGameMode::UpdateTalkerPresence()
{
	const UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	if (!Progress || !Master)
	{
		return;
	}
	for (AEvsTalker* Talker : Talkers)
	{
		if (Talker)
		{
			Talker->SetPresent(IsTalkerPresent(Talker->GetDef()));
		}
	}
	ApplyChapterWorldChanges();
	ShowPendingMountainScene();
	UpdateYuriaIsland();
	UpdateChapterFoes();
	UpdateDungeonBosses();
	UpdateSealRoom();
	UpdateSceneCamera();
	UpdateSceneMark();
	ApplyPendingWarp();
}

bool AEvsGameMode::GetTalkerTownCenterM(FName TalkerId, FVector2D& OutM) const
{
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const FEvsTalkerDef* Def = Master ? Master->Get().Scenario.Talkers.FindByPredicate([TalkerId](const FEvsTalkerDef& T) { return T.Id == TalkerId; }) : nullptr;
	const EvsTravel::FTownSite* Town = Def && !Def->Town.IsEmpty() ? TravelTowns.FindByPredicate([Def](const EvsTravel::FTownSite& T) { return T.Id == FName(*Def->Town); }) : nullptr;
	if (!Town)
	{
		return false;
	}
	OutM = Town->Center;
	return true;
}

void AEvsGameMode::ApplyPendingWarp()
{
	if (PendingWarpTalker.IsNone() || Dialogue.IsOpen() || EventRunner.IsRunning())
	{
		return;
	}
	const FName TalkerId = PendingWarpTalker;
	PendingWarpTalker = NAME_None;
	const AEvsTalker* To = FindTalker(TalkerId);
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	APawn* HeroPawn = PC ? PC->GetPawn() : nullptr;
	if (!To || !HeroPawn)
	{
		UE_LOG(LogEvsGame, Warning, TEXT("移す先の人 %s か主人公がいないので、移しませんでした"), *TalkerId.ToString());
		return;
	}
	WarpPartyNear(FVector2D(To->GetActorLocation()), To->GetActorLocation().Z - 90.0, FString::Printf(TEXT("%s のそば"), *TalkerId.ToString()));
}

bool AEvsGameMode::IsFreeForParty(const FVector2D& Cm) const
{
	// ダンジョンの並びの範囲なら、壁のマスにも置かない（DEC-324。壁の箱の中に入ってしまう）。
	const FVector2D PM = Cm / 100.0;
	for (const FEvsWorldDungeon& D : LevelDungeons)
	{
		const FVector2D Off = PM - EvsDungeon::BoundsCenterM(D.Layout);
		const FVector2D Half = EvsDungeon::BoundsHalfSizeM(D.Layout);
		if (FMath::Abs(Off.X) <= Half.X && FMath::Abs(Off.Y) <= Half.Y)
		{
			const FIntPoint Cell = EvsDungeon::CellAtM(D.Layout, PM);
			if (!EvsDungeon::IsWalkable(EvsDungeon::CellAt(D.Layout, Cell.X, Cell.Y)))
			{
				return false;
			}
		}
	}
	const UEvsGroundSubsystem* Ground = GetWorld()->GetSubsystem<UEvsGroundSubsystem>();
	return !Ground || !Ground->HasWaterRule() || !Ground->IsBlockedAt(Cm.X, Cm.Y);
}

void AEvsGameMode::WarpPartyNear(const FVector2D& BaseCm, double FallbackGroundCm, const FString& Where)
{
	// 移す先のそばで、入れない水でなく、倒木・大岩の列のそばでもない所（8 方向を順に見る）。
	const UEvsGroundSubsystem* Ground = GetWorld()->GetSubsystem<UEvsGroundSubsystem>();
	const FVector2D Base = BaseCm;
	const auto FreeAt = [this](const FVector2D& P) { return IsFreeForParty(P); };
	FVector2D Spot = Base;
	for (int32 Dir = 0; Dir < 8; ++Dir)
	{
		const double Angle = UE_DOUBLE_PI * 0.25 * Dir;
		const FVector2D P = Base + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * EvsSceneCamera::WarpBesideCm;
		if (FreeAt(P))
		{
			Spot = P;
			break;
		}
	}
	const double GroundCm = Ground && Ground->HasTerrain() ? Ground->GetGroundZ(Spot.X, Spot.Y) : FallbackGroundCm;
	const FVector FeetCm(Spot.X, Spot.Y, GroundCm);
	for (TActorIterator<AEvsPlayerCharacter> It(GetWorld()); It; ++It)
	{
		It->SetActorLocation(FeetCm + FVector(0.0, 0.0, It->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 20.0), false, nullptr, ETeleportType::TeleportPhysics);
	}
	if (UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>())
	{
		Units->SetLeaderLocation(FeetCm);
		// 同行中の仲間も、主人公のそばの水でない所へ（無ければ主人公の足元）。
		int32 Index = 0;
		for (const TPair<int32, int32>& Pair : CompanionUnitByPerson)
		{
			const double Angle = 2.0 * UE_DOUBLE_PI * (Index++) / FMath::Max(CompanionUnitByPerson.Num(), 1);
			FVector2D P = Spot + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * EvsSceneCamera::WarpBesideCm;
			P = FreeAt(P) && (!Ground || !Ground->IsBarrierObstructing(Spot, P)) ? P : Spot;
			Units->SetUnitLocation(Pair.Value, FVector(P.X, P.Y, Ground && Ground->HasTerrain() ? Ground->GetGroundZ(P.X, P.Y) : GroundCm));
		}
	}
	UE_LOG(LogEvsGame, Display, TEXT("主人公を %s へ移しました"), *Where);
}

bool AEvsGameMode::MovePartyForChapterPreview(const FVector& GroundLocation)
{
#if !UE_BUILD_SHIPPING
	FString Spot;
	if (FParse::Value(FCommandLine::Get(), TEXT("EvsChapter01Preview="), Spot)
		&& !GroundLocation.ContainsNaN()
		&& GetWorld() && GetWorld()->GetMapName() == TEXT("L_EvsWorld_W1"))
	{
		WarpPartyNear(FVector2D(GroundLocation), GroundLocation.Z, TEXT("第1章の美術確認地点"));
		return true;
	}
#endif
	return false;
}

FString AEvsGameMode::GetHeroDisplayName() const
{
	const UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	const FEvsPartyMember* Hero = Party ? EvsParty::FindProtagonist(Party->GetRoster()) : nullptr;
	return Hero && !Hero->Name.IsEmpty() ? Hero->Name : FString(TEXT("主人公"));
}

void AEvsGameMode::ShowScene(const TArray<FEvsChapterLineDef>& Lines, const FEvsChapterDef* Chapter)
{
	// 名を明かす前は「主人公」、明かしたあとは仲間の一覧の名（DEC-216・321）。
	const FString HeroName = GetHeroDisplayName();
	SceneCameraLines.Reset();
	SceneCameraLine = INDEX_NONE;
	SceneMarkLines.Reset();
	SceneMarkPointsM.Reset();
	if (Chapter && Chapter->MarkLine.Num() >= 3 && Lines.ContainsByPredicate([](const FEvsChapterLineDef& L) { return !L.Mark.IsEmpty(); }))
	{
		FVector2D TownM;
		if (GetChapterTownCenterM(*Chapter, TownM))
		{
			SceneMarkLines = Lines;
			for (const FVector2D& P : Chapter->MarkLine)
			{
				SceneMarkPointsM.Add(TownM + P);
			}
		}
	}
	if (Chapter && Lines.ContainsByPredicate([](const FEvsChapterLineDef& L) { return !L.Camera.IsEmpty(); }))
	{
		FVector2D TownM;
		if (GetChapterTownCenterM(*Chapter, TownM))
		{
			SceneCameraLines = Lines;
			SceneCameraTownM = TownM;
		}
	}
	TArray<EvsTalkWindow::FLine> Window;
	for (const FEvsChapterLineDef& Line : Lines)
	{
		Window.Add({ Line.Who == TEXT("hero") ? HeroName : Line.Who, Line.Text });
	}
	if (Window.Num() == 0)
	{
		return;
	}
	EventRunner.Stop();
	const UEvsSettingsSubsystem* Settings = GetGameSubsystem<UEvsSettingsSubsystem>(this);
	EvsTalkWindow::Open(Dialogue, Window, EvsDialogueNow(-1.0), EvsTalkWindow::CharsPerSecond(Settings ? Settings->Get().TalkSpeed : FEvsSettings().TalkSpeed));
	for (const EvsTalkWindow::FLine& Line : Window)
	{
		EvsTalkWindow::AddHistory(DialogueHistory, Line);
	}
	DialogueTalker = NAME_None;	// 相手のいない窓（離れても閉じない）
}

bool AEvsGameMode::UpdateChapter(const FVector& HeroFeet)
{
	UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const UEvsBattleSubsystem* Battle = GetWorld()->GetSubsystem<UEvsBattleSubsystem>();
	const UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
	if (!Progress || !Master || Dialogue.IsOpen() || (Battle && Battle->IsInBattle()) || (Flow && !Flow->AllowsGameplayInput()))
	{
		return false;
	}
	const FEvsChapterDef* Chapter = EvsChapter::Find(Master->Get().Chapters, Progress->ChapterId);
	// 終えた章のまま保存した物（その時は次の章が無かった）：あとで次の章を足したら、その最初の手順へ進める（DEC-323）。
	if (Chapter && Progress->ChapterStep >= Chapter->Steps.Num())
	{
		if (const FEvsChapterDef* Later = EvsChapter::Next(Master->Get().Chapters, Chapter->Id))
		{
			Progress->ChapterId = Later->Id;
			Progress->ChapterStep = 0;
			if (UEvsNoticeSubsystem* LaterNotice = GetGameSubsystem<UEvsNoticeSubsystem>(this); LaterNotice && Later->Steps.Num() > 0)
			{
				LaterNotice->Post(FString::Printf(TEXT("第 %d 章「%s」　目的：%s"), Later->Number, *Later->Title, *Later->Steps[0].Goal));
			}
			return true;
		}
	}
	if (!Chapter || !Chapter->Steps.IsValidIndex(Progress->ChapterStep))
	{
		return false;
	}
	FVector2D TownM;
	const bool bHasTown = GetChapterTownCenterM(*Chapter, TownM);
	const EvsChapter::FAdvance Done = EvsChapter::Advance(*Chapter, Progress->ChapterStep,
		[Progress](FName Flag) { return Progress->HasFlag(Flag); }, [Progress](FName Flag) { Progress->SetFlag(Flag); },
		FVector2D(HeroFeet) * 0.01, TownM, bHasTown);
	if (!Done.Step)
	{
		return false;
	}
	const FEvsChapterStepDef& Step = *Done.Step;
	ShowScene(Step.Scene, Chapter);
	// 名を明かす（鎧の預かり札。DEC-216・321）。場面の窓の名は、出したときの名のまま。
	if (!Step.HeroName.IsEmpty())
	{
		if (UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this))
		{
			Party->SetProtagonistName(Step.HeroName);
		}
	}
	// この手順で加わる人（DEC-461）。加わったことは台詞で分かるので、お知らせは出さない（DEC-375(5)）。
	for (const int32 PersonId : Step.JoinPeople)
	{
		AddPersonToRoster(PersonId);
	}
	// 時刻を送る（「その日の夜」「翌朝」）。空と明るさは時刻の仕組みが合わせる。
	if (Step.NextDay)
	{
		++Progress->DayIndex;
	}
	if (Step.SetHours >= 0.0)
	{
		if (UEvsWorldTimeSubsystem* Time = GetWorld()->GetSubsystem<UEvsWorldTimeSubsystem>())
		{
			Time->SetHours(Step.SetHours);
		}
		else
		{
			Progress->TimeOfDayHours = Step.SetHours;
		}
	}
	UEvsNoticeSubsystem* Notice = GetGameSubsystem<UEvsNoticeSubsystem>(this);
	if (Done.Strand)
	{
		// 筋の手順（DEC-320）：その筋の次の目的か、筋を終えたことを知らせる。章の手順は進まない。
		const int32 Next = EvsChapter::StrandStep(*Chapter, *Done.Strand, [Progress](FName Flag) { return Progress->HasFlag(Flag); });
		UE_LOG(LogEvsGame, Display, TEXT("章 %s の筋 %s の手順 %d を済ませました"), *Chapter->Id.ToString(), *Done.Strand->Id.ToString(), Next);
		if (Notice)
		{
			Notice->Post(Done.Strand->Steps.IsValidIndex(Next)
				? FString::Printf(TEXT("%s：%s"), *Done.Strand->Name, *Done.Strand->Steps[Next].Goal)
				: FString::Printf(TEXT("%s の仕事を終えた"), *Done.Strand->Name));
		}
		return true;
	}
	UE_LOG(LogEvsGame, Display, TEXT("章 %s の手順 %d を済ませました"), *Chapter->Id.ToString(), Progress->ChapterStep);
	if (Chapter->Steps.IsValidIndex(Progress->ChapterStep))
	{
		if (Notice) { Notice->Post(FString::Printf(TEXT("目的：%s"), *Chapter->Steps[Progress->ChapterStep].Goal)); }
		return true;
	}
	if (Notice) { Notice->Post(FString::Printf(TEXT("第 %d 章「%s」おわり"), Chapter->Number, *Chapter->Title)); }
	// 次の章があれば、その最初の手順へ進む（無ければ、終えた章の終わりの文を出したまま）。
	if (const FEvsChapterDef* NextChapter = EvsChapter::Next(Master->Get().Chapters, Chapter->Id))
	{
		Progress->ChapterId = NextChapter->Id;
		Progress->ChapterStep = 0;
		if (Notice && NextChapter->Steps.Num() > 0)
		{
			Notice->Post(FString::Printf(TEXT("第 %d 章「%s」　目的：%s"), NextChapter->Number, *NextChapter->Title, *NextChapter->Steps[0].Goal));
		}
	}
	return true;
}

bool AEvsGameMode::AcceptQuestOffer(FString& OutMessage)
{
	UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
	UEvsQuestSubsystem* Quests = GetGameSubsystem<UEvsQuestSubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	if (!Flow || Flow->GetState().Screen != EEvsScreen::QuestOffer)
	{
		return false;
	}
	const FName QuestId = Flow->GetState().OfferQuestId;
	Flow->CloseQuestOffer();
	const FEvsQuestDef* Def = Master ? Master->Get().FindQuest(QuestId) : nullptr;
	const bool bAccepted = Def && Quests && Quests->Accept(QuestId);
	// イベントが依頼の返事を待っていれば、受けた（accepted）・受けられなかった（declined）の塊へ進める。
	if (EventRunner.IsRunning() && EventRunner.GetWaitingOffer() == QuestId)
	{
		FName Who;
		FString Text;
		if (EventRunner.Decide(bAccepted, MakeEventContext(), Who, Text) != EvsEvent::FRunner::EStop::Finished && !Text.IsEmpty())
		{
			ShowEventLine(Who, Text);
		}
	}
	if (!bAccepted)
	{
		OutMessage = TEXT("依頼を受けられませんでした");
		return false;
	}
	OutMessage = FString::Printf(TEXT("クエストを受けた：%s"), *Def->Title);
	UpdateQuestGoals();	// 集める品物を、もう持っているかもしれない
	return true;
}

bool AEvsGameMode::DeclineQuestOffer(FString& OutMessage)
{
	UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
	const FName QuestId = Flow ? Flow->GetState().OfferQuestId : NAME_None;
	if (!Flow || !Flow->CloseQuestOffer())
	{
		return false;
	}
	if (EventRunner.IsRunning() && EventRunner.GetWaitingOffer() == QuestId)
	{
		FName Who;
		FString Text;
		if (EventRunner.Decide(false, MakeEventContext(), Who, Text) != EvsEvent::FRunner::EStop::Finished && !Text.IsEmpty())
		{
			ShowEventLine(Who, Text);
		}
	}
	OutMessage = TEXT("依頼を断った（また話せば受けられる）");
	return true;
}

AEvsTalker* AEvsGameMode::FindTalker(FName TalkerId) const
{
	for (AEvsTalker* Talker : Talkers)
	{
		if (Talker && Talker->GetTalkerId() == TalkerId)
		{
			return Talker;
		}
	}
	return nullptr;
}

bool AEvsGameMode::GetTalkerLocationM(FName TalkerId, FVector2D& OutLocationM) const
{
	const AEvsTalker* Talker = FindTalker(TalkerId);
	if (!Talker)
	{
		return false;
	}
	const FVector L = Talker->GetActorLocation();
	OutLocationM = FVector2D(L.X * 0.01 - ScenarioOrigin.X, L.Y * 0.01 - ScenarioOrigin.Y);
	return true;
}

void AEvsGameMode::UpdateQuestGoals()
{
	UEvsQuestSubsystem* Quests = GetGameSubsystem<UEvsQuestSubsystem>(this);
	const UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	UpdateDungeonEntrance();	// ダンジョンの円がある所だけ働く
	if (!UpdateDungeonExitTo())	// 出口の先を持つダンジョン（坑道）だけ働く（DEC-333）
	{
		UpdateDungeonMouth();	// 両口のダンジョンだけ働く（DEC-437）
	}
	UpdateDungeonGimmicks();	// 仕掛けのあるダンジョンだけ働く（DEC-310）
	if (!Quests || !Units)
	{
		return;
	}
	for (AEvsTalker* Talker : Talkers)
	{
		if (Talker)
		{
			Talker->SetFollowing(Quests->IsEscorting(Talker->GetTalkerId()));
		}
	}
	const FVector Leader = Units->GetLeaderLocation();
	const FVector2D HeroM(Leader.X * 0.01 - ScenarioOrigin.X, Leader.Y * 0.01 - ScenarioOrigin.Y);
	Quests->UpdateGoals(HeroM, [this](FName TalkerId, FVector2D& OutM) { return GetTalkerLocationM(TalkerId, OutM); });
	// 果たした護衛の人は、ついて歩くのをやめる。
	for (AEvsTalker* Talker : Talkers)
	{
		if (Talker && Talker->IsFollowing() && !Quests->IsEscorting(Talker->GetTalkerId()))
		{
			Talker->SetFollowing(false);
		}
	}
}

bool AEvsGameMode::GetCurrentDialogue(FString& OutSpeaker, FString& OutLine) const
{
	if (!Dialogue.IsOpen())
	{
		return false;
	}
	OutSpeaker = Dialogue.Lines[Dialogue.Line].Speaker;
	OutLine = Dialogue.Lines[Dialogue.Line].Text;
	return true;
}
