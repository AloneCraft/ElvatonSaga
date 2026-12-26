// ゲームモード：会話・イベント・章・クエスト。
#include "EvsGameFrameworkInternal.h"
#include "EvsCinematic.h"
#include "LevelSequence.h"
#include "LevelSequenceActor.h"
#include "LevelSequencePlayer.h"
#include "MovieScene.h"

using namespace EvsGameInternal;

bool AEvsGameMode::Talk(FName TalkerId, FString& OutSpeaker, FString& OutLine)
{
	return ExamineMountainStone(TalkerId, OutSpeaker, OutLine) || StartTalkEvent(TalkerId, TEXT("talk"), OutSpeaker, OutLine);
}

EvsEvent::FContext AEvsGameMode::MakeEventContext()
{
	EvsEvent::FContext Context;
	TWeakObjectPtr<AEvsGameMode> Self = this;
	Context.HasFlag = [Self](FName Flag)
	{
		const UEvsProgressSubsystem* Progress = Self.IsValid() ? GetGameSubsystem<UEvsProgressSubsystem>(Self.Get()) : nullptr;
		if (Progress && EvsRumor::IsTownFlag(Flag))
		{
			// うわさが町に伝わったかは、残した日と今日から決める（DEC-433）。
			const UEvsMasterDataSubsystem* RumorMaster = GetGameSubsystem<UEvsMasterDataSubsystem>(Self.Get());
			TArray<FName> Marks;
			Progress->GetFlags(Marks);
			return RumorMaster && EvsRumor::HasReached(RumorMaster->Get().Rumors, Flag, Marks, Progress->DayIndex);
		}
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
		// うわさの元の出来事なら、起きた日も残す。町へ伝わる日を、ここから数える（DEC-433）。
		if (const FName RumorDay = FlagMaster ? EvsRumor::DayMark(FlagMaster->Get().Rumors, Flag, Progress->DayIndex) : FName(NAME_None); !RumorDay.IsNone())
		{
			Progress->SetFlag(RumorDay);
		}
		// 塞ぐ山の印は、台詞と画で分かるので知らせない（DEC-406）。
		const bool bMountainFlag = FlagMaster && EvsMountainBreak::IsStoryFlag(FlagMaster->Get().MountainBreaks, Flag);
		const bool bChapterFlag = FlagMaster && FlagMaster->Get().Chapters.Chapters.ContainsByPredicate([Flag](const FEvsChapterDef& Chapter)
		{
			auto InSteps = [Flag](const TArray<FEvsChapterStepDef>& Steps) { return Steps.ContainsByPredicate([Flag](const FEvsChapterStepDef& Step) { return Step.Flags.Contains(Flag); }); };
			return InSteps(Chapter.Steps) || Chapter.Strands.ContainsByPredicate([&InSteps](const FEvsChapterStrandDef& Strand) { return InSteps(Strand.Steps); });
		});
		// 会話の中だけで使う印は知らせない（台詞が中身を伝える。DEC-379・387・409・411）。
		if (Notice && !bChapterFlag && !bMountainFlag && Flag.ToString().StartsWith(TEXT("story.")) && !EvsEvent::IsQuietFlag(Flag))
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
	Context.HasRoom = [Self](FName ItemId)
	{
		const UEvsInventorySubsystem* Inventory = Self.IsValid() ? GetGameSubsystem<UEvsInventorySubsystem>(Self.Get()) : nullptr;
		return Inventory && EvsInventory::HasRoom(Inventory->GetState(), ItemId, 1);
	};
	Context.HasItem = [Self](FName ItemId)
	{
		const UEvsInventorySubsystem* Inventory = Self.IsValid() ? GetGameSubsystem<UEvsInventorySubsystem>(Self.Get()) : nullptr;
		return Inventory && Inventory->GetCount(ItemId) > 0;
	};
	Context.RemoveItem = [Self](FName ItemId, int32 Count)
	{
		if (UEvsInventorySubsystem* Inventory = Self.IsValid() ? GetGameSubsystem<UEvsInventorySubsystem>(Self.Get()) : nullptr)
		{
			Inventory->RemoveItem(ItemId, Count);
		}
	};
	Context.AddGold = [Self](int32 Amount)
	{
		if (UEvsInventorySubsystem* Inventory = Self.IsValid() ? GetGameSubsystem<UEvsInventorySubsystem>(Self.Get()) : nullptr)
		{
			Inventory->AddGold(Amount);
		}
	};
	Context.Join = [Self](int32 PersonId) { if (Self.IsValid()) { Self->AddPeopleToRoster({ PersonId }); } };
	Context.Away = [Self](int32 PersonId) { if (Self.IsValid()) { Self->SetMemberAway(PersonId); } };
	Context.Return = [Self](int32 PersonId) { if (Self.IsValid()) { Self->ReturnMember(PersonId); } };
	Context.PlayCinematic = [Self](const FEvsEventCommand& Command) { return Self.IsValid() && Self->StartCinematic(Command); };
	Context.AddItem = [Self](FName ItemId, int32 Count)
	{
		UEvsInventorySubsystem* Inventory = Self.IsValid() ? GetGameSubsystem<UEvsInventorySubsystem>(Self.Get()) : nullptr;
		UEvsProgressSubsystem* Progress = Self.IsValid() ? GetGameSubsystem<UEvsProgressSubsystem>(Self.Get()) : nullptr;
		const UEvsMasterDataSubsystem* Master = Self.IsValid() ? GetGameSubsystem<UEvsMasterDataSubsystem>(Self.Get()) : nullptr;
		const FEvsItemDef* Item = Master ? Master->Get().FindItem(ItemId) : nullptr;
		if (!Inventory || !Item || !Inventory->AddItem(ItemId, Count))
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
	if (bTrialSession)
	{
		ApplyTrialConditions(Context);
	}
	return Context;
}

void AEvsGameMode::ApplyTrialConditions(EvsEvent::FContext& Context)
{
	TWeakObjectPtr<AEvsGameMode> Self = this;
	Context.TrialCondition = [Self](const FString& Cond, bool& bOutValue)
	{
		const bool* Found = Self.IsValid() ? Self->TrialConditions.Find(Cond) : nullptr;
		if (Found)
		{
			bOutValue = *Found;
		}
		return Found != nullptr;
	};
	// 台本が状態を変えたら、その条件の試しの印は忘れ、ここからは本当の状態で答える。
	auto Forget = [Self](const TCHAR* Head, FName Name)
	{
		if (Self.IsValid())
		{
			Self->TrialConditions.Remove(Head + Name.ToString());
		}
	};
	Context.SetFlag = [Forget, Base = MoveTemp(Context.SetFlag)](FName Flag)
	{
		Base(Flag);
		Forget(TEXT(""), Flag);
	};
	Context.ClearFlag = [Forget, Base = MoveTemp(Context.ClearFlag)](FName Flag)
	{
		Base(Flag);
		Forget(TEXT(""), Flag);
	};
	Context.AddItem = [Forget, Base = MoveTemp(Context.AddItem)](FName ItemId, int32 Count)
	{
		Base(ItemId, Count);
		Forget(TEXT("item:"), ItemId);
		Forget(TEXT("room:"), ItemId);
	};
	Context.RemoveItem = [Forget, Base = MoveTemp(Context.RemoveItem)](FName ItemId, int32 Count)
	{
		Base(ItemId, Count);
		Forget(TEXT("item:"), ItemId);
		Forget(TEXT("room:"), ItemId);
	};
	Context.Report = [Forget, Base = MoveTemp(Context.Report)](FName QuestId, FString& OutMessage)
	{
		const bool bReported = Base(QuestId, OutMessage);
		if (bReported)
		{
			Forget(TEXT("can_report:"), QuestId);
			Forget(TEXT("can_offer:"), QuestId);
			Forget(TEXT("quest."), QuestId);
		}
		return bReported;
	};
}

void AEvsGameMode::PrepareTrialState()
{
	UEvsQuestSubsystem* Quests = GetGameSubsystem<UEvsQuestSubsystem>(this);
	UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	if (!Quests || !Inventory || !Master)
	{
		return;
	}
	auto GiveAtLeast = [Inventory](FName ItemId, int32 Need)
	{
		if (const int32 Have = Inventory->GetCount(ItemId); Have < Need)
		{
			Inventory->AddItem(ItemId, Need - Have);
		}
	};
	FEvsQuestLog Log = Quests->GetLog();
	auto SetQuest = [&Log, Master](FName QuestId, EEvsQuestState State) -> const FEvsQuestDef*
	{
		const FEvsQuestDef* Def = Master->Get().FindQuest(QuestId);
		if (!Def)
		{
			return nullptr;
		}
		FEvsQuestProgress* Progress = EvsQuest::Find(Log, QuestId);
		if (!Progress)
		{
			FEvsQuestProgress New;
			New.Id = QuestId;
			Progress = &Log.Quests.Add_GetRef(New);
		}
		Progress->State = State;
		Progress->Count = State == EEvsQuestState::Completed ? FMath::Max(1, Def->TargetCount) : 0;
		return Def;
	};
	for (const TPair<FString, bool>& Pair : TrialConditions)
	{
		if (!Pair.Value)
		{
			continue;
		}
		if (Pair.Key.StartsWith(TEXT("can_offer:")))
		{
			SetQuest(FName(*Pair.Key.RightChop(10)), EEvsQuestState::Inactive);
		}
		else if (Pair.Key.StartsWith(TEXT("can_report:")))
		{
			const FEvsQuestDef* Def = SetQuest(FName(*Pair.Key.RightChop(11)), EEvsQuestState::Completed);
			if (Def && Def->Kind == EEvsQuestKind::Collect)
			{
				GiveAtLeast(Def->TargetItem, FMath::Max(1, Def->TargetCount));
			}
		}
		else if (Pair.Key.StartsWith(TEXT("item:")))
		{
			GiveAtLeast(FName(*Pair.Key.RightChop(5)), 1);
		}
	}
	Quests->SetLog(Log);
}

bool AEvsGameMode::StartEventTrial(const FEvsEventTrial& Trial, FString& OutError)
{
	bTrialSession = true;	// 流せなくても、この場では記録を書かない
	AEvsTalker* Talker = FindTalker(Trial.Event.Who);
	if (!Talker)
	{
		OutError = FString::Printf(TEXT("相手「%s」が、いま開いている世界にいません"), *Trial.Event.Who.ToString());
		return false;
	}
	UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
	if (Flow && Flow->GetState().Screen == EEvsScreen::Title)
	{
		Flow->StartNewGame();
		if (AEvsPlayerController* PC = Cast<AEvsPlayerController>(GetWorld()->GetFirstPlayerController()))
		{
			PC->ApplyPlayInputMode();
		}
	}
	if (!Flow || !Flow->AllowsGameplayInput())
	{
		OutError = TEXT("遊ぶ画面になっていないので、流せません");
		return false;
	}
	CloseDialogue();
	TrialTalker = Trial.Event.Who;
	Talker->SetPresent(true);
	TrialConditions = Trial.Conditions;
	PrepareTrialState();
	WarpPartyNear(FVector2D(Talker->GetActorLocation()), Talker->GetActorLocation().Z - 90.0, FString::Printf(TEXT("%s のそば（試しの場）"), *TrialTalker.ToString()));
	FName Who;
	FString Text;
	EvsEvent::FRunner::EStop Stop = EvsEvent::FRunner::EStop::Finished;
	if (Trial.FromLine <= 0)
	{
		Stop = EventRunner.Start(Trial.Event, MakeEventContext(), Who, Text);
	}
	else if (!EventRunner.StartFrom(Trial.Event, Trial.FromLine, Trial.FromColumn, MakeEventContext(), Stop, Who, Text))
	{
		OutError = FString::Printf(TEXT("%d 行の命令が見つかりません"), Trial.FromLine);
		return false;
	}
	UE_LOG(LogEvsGame, Display, TEXT("試しの場：イベント %s を %s流します"), *Trial.Event.Id.ToString(), Trial.FromLine > 0 ? *FString::Printf(TEXT("%d 行から"), Trial.FromLine) : TEXT("始めから"));
	if (Stop != EvsEvent::FRunner::EStop::Finished)
	{
		DialogueTalker = TrialTalker;
		BumpBlockedTalker = TrialTalker;
		if (Stop != EvsEvent::FRunner::EStop::WaitCinematic)
		{
			ShowEventLine(Who, Text);
		}
	}
	return true;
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
	// 品を使っただけなら、話しかけてはいない。
	if (UEvsQuestSubsystem* Quests = GetGameSubsystem<UEvsQuestSubsystem>(this); Quests && By != EvsMountainBreak::UseTrigger)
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
	DialogueTalker = TalkerId;
	BumpBlockedTalker = TalkerId;	// 話した相手とは、一度離れるまでぶつかっても話し始めない
	if (Stop == EvsEvent::FRunner::EStop::WaitCinematic)
	{
		return true;	// 映像から始まる台本。窓は、映像のあとの台詞で出す
	}
	ShowEventLine(Who, Text);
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
	if (CinematicPlayer)
	{
		// 映像の途中の台詞を送り終えた。映像の続きを流す（同じ時刻に次の目印があれば、続けて台詞を出す）。
		if (!CinematicPlayer->IsPaused() || !RunCinematic())
		{
			return EvsTalkWindow::EStep::Closed;
		}
		if (Now >= 0.0)
		{
			Dialogue.PageShownAt = Now;	// 試験が渡した時刻に合わせる
		}
		return EvsTalkWindow::EStep::NextLine;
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

bool AEvsGameMode::StartCinematic(const FEvsEventCommand& Command, bool bHold)
{
	// 名前だけで読むので、台本と章のデータが指す映像は、書き出しのときに EvsEventCook が配布物へ足す。
	ULevelSequence* Sequence = EvsCinematic::Find(Command.Name.ToString());
	FMovieSceneSequencePlaybackSettings Playback;
	Playback.bDisableMovementInput = true;
	Playback.bDisableLookAtInput = true;
	Playback.bHideHud = true;
	EndCinematic();
	ALevelSequenceActor* Actor = nullptr;
	ULevelSequencePlayer* Player = Sequence && Sequence->GetMovieScene() ? ULevelSequencePlayer::CreateLevelSequencePlayer(this, Sequence, Playback, Actor) : nullptr;
	if (!Player)
	{
		UE_LOG(LogEvsGame, Display, TEXT("映像「%s」がまだ無いので、流さずに先へ進めます"), *EvsEvent::CinematicObjectPath(Command.Name.ToString()));
		return false;
	}
	EvsTalkWindow::Close(Dialogue);
	CinematicPlayer = Player;
	CinematicActor = Actor;
	Actor->SetTickableWhenPaused(true);	// 世界を止めている間も、映像は進む
	if (UEvsAudioSubsystem* Audio = GetGameSubsystem<UEvsAudioSubsystem>(this))
	{
		Audio->SetMusicSuspended(true);
	}
	CastCinematicRoles(Command);
	// 目印のある台詞を、目印の早い順に並べる。同じ時刻なら、書いた順。
	const FFrameRate Ticks = Sequence->GetMovieScene()->GetTickResolution();
	const TArray<EvsCinematic::FLineMark> Marks = EvsCinematic::LineMarks(*Sequence);
	for (const FEvsEventCommand& Line : Command.Then)
	{
		if (Line.Kind != EEvsEventCommand::Say)
		{
			continue;
		}
		const EvsCinematic::FLineMark* Mark = Marks.FindByPredicate([&Line](const EvsCinematic::FLineMark& M) { return M.Line == Line.Id; });
		if (!Mark)
		{
			UE_LOG(LogEvsGame, Display, TEXT("映像「%s」に台詞「%s」の目印が無いので、この台詞は出しません"), *Command.Name.ToString(), *Line.Id.ToString());
			continue;
		}
		CinematicLines.Add({ FFrameRate::TransformTime(FFrameTime(Mark->Tick), Ticks, Player->GetFrameRate()), Line.Who, Line.Text });
	}
	CinematicLines.StableSort([](const FCinematicLine& A, const FCinematicLine& B) { return A.At < B.At; });
	bCinematicHeld = bHold;
	if (bHold || (CinematicLines.Num() > 0 && CinematicLines[0].At <= Player->GetCurrentTime().Time))
	{
		// 暗転を待つか、始まりの時刻に目印がある：最初の絵を出して止める。続きは、次に UpdateCinematic が見る。
		Player->Play();
		Player->Pause();
	}
	else
	{
		RunCinematic();
	}
	return true;
}

void AEvsGameMode::CastCinematicRoles(const FEvsEventCommand& Command)
{
	const TArray<FName> InSequence = EvsCinematic::Roles(*CastChecked<ULevelSequence>(CinematicPlayer->GetSequence()));
	for (const FEvsEventRole& Casting : Command.Roles)
	{
		AActor* Person = nullptr;
		if (Casting.Who == EvsEvent::HeroSpeaker)
		{
			const APlayerController* PC = GetWorld()->GetFirstPlayerController();
			Person = PC ? PC->GetPawn() : nullptr;
		}
		else if (AEvsTalker* Talker = FindTalker(Casting.Who); Talker && Talker->IsPresent())
		{
			Person = Talker;
		}
		if (!Person || !InSequence.Contains(Casting.Role))
		{
			UE_LOG(LogEvsGame, Display, TEXT("映像「%s」の役「%s」に「%s」を当てはめられないので、映像の中の人物のまま流します"), *Command.Name.ToString(), *Casting.Role.ToString(), *Casting.Who.ToString());
			continue;
		}
		CinematicActor->AddBindingByTag(Casting.Role, Person);
	}
}

bool AEvsGameMode::RunCinematic()
{
	if (CinematicLines.IsValidIndex(NextCinematicLine))
	{
		// 過ぎた時刻を PlayTo に渡すと逆向きに流れるので、もう来ている目印は、流さずに台詞を出す。
		const FFrameTime At = CinematicLines[NextCinematicLine].At;
		if (At <= CinematicPlayer->GetCurrentTime().Time)
		{
			ShowCinematicLine();
			return true;
		}
		CinematicPlayer->PlayTo(FMovieSceneSequencePlaybackParams(At, EUpdatePositionMethod::Play), FMovieSceneSequencePlayToParams());
		return false;
	}
	CinematicPlayer->Play();
	return false;
}

void AEvsGameMode::ShowCinematicLine()
{
	const FCinematicLine Line = CinematicLines[NextCinematicLine++];
	ShowEventLine(Line.Who.IsNone() && EventRunner.GetEvent() ? EventRunner.GetEvent()->Who : Line.Who, Line.Text);
}

void AEvsGameMode::EndCinematic()
{
	if (!CinematicPlayer)
	{
		return;
	}
	ULevelSequencePlayer* Player = CinematicPlayer;
	CinematicPlayer = nullptr;
	CinematicLines.Reset();
	NextCinematicLine = 0;
	bCinematicHeld = false;
	if (Player->IsPlaying() || Player->IsPaused())	// 台詞の目印で止まっているときも、最後の絵まで進める
	{
		Player->Pause();	// 次の目印で止める約束（PlayTo）を消す。残すと、最後へ進めても目印の絵で止まる
		Player->GoToEndAndStop();
	}
	if (CinematicActor)
	{
		CinematicActor->Destroy();
		CinematicActor = nullptr;
	}
	if (const APlayerController* PC = GetWorld()->GetFirstPlayerController(); PC && PC->PlayerCameraManager)
	{
		PC->PlayerCameraManager->SetGameCameraCutThisFrame();	// 主人公の視点へは、場面の切り替えとして戻す（前の絵を引きずらない）
	}
	if (UEvsAudioSubsystem* Audio = GetGameSubsystem<UEvsAudioSubsystem>(this))
	{
		Audio->SetMusicSuspended(false);
	}
}

void AEvsGameMode::UpdateStageHold()
{
	UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
	if (!Flow)
	{
		return;
	}
	if (Flow->IsHoldingForScene())
	{
		UpdateCinematic();
		UpdateSceneCamera();
		UpdateSceneMark();
	}
	const UEvsBattleSubsystem* Battle = GetWorld()->GetSubsystem<UEvsBattleSubsystem>();
	const bool bWas = Flow->IsHoldingForScene();
	Flow->SetSceneHold(CanSkipScript() && !(Battle && Battle->IsInBattle()));
	const bool bNow = Flow->IsHoldingForScene();
	if (AEvsPlayerController* PC = Cast<AEvsPlayerController>(GetWorld()->GetFirstPlayerController()); PC && bWas != bNow)
	{
		PC->SetFullTickWhenPaused(bNow);
	}
}

bool AEvsGameMode::HidesHudForCinematic() const
{
	const UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
	return IsCinematicPlaying() && !IsDialogueOpen() && !(Flow && Flow->IsFading());
}

void AEvsGameMode::UpdateCinematic()
{
	// 映像の間に戦闘が始まるか、全滅・題名の画面になったら、会話と同じに途中で閉じる（残りの台本は行わない）。
	if (CinematicPlayer)
	{
		const UEvsBattleSubsystem* Battle = GetWorld()->GetSubsystem<UEvsBattleSubsystem>();
		const UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
		if (SceneWindow.Num() > 0 && !(Battle && Battle->IsInBattle()) && Flow && Flow->GetState().Screen == EEvsScreen::Menu)
		{
			// コントローラーが抜けてメニューが開いた。手順はもう進んでいて台詞は二度と出ないので、映像だけをやめ、台詞は残す。
			EndCinematic();
			OpenSceneWindow();
			return;
		}
		if ((Battle && Battle->IsInBattle()) || (Flow && Flow->GetState().Screen != EEvsScreen::Playing))
		{
			CloseDialogue();
			return;
		}
	}
	if (CinematicPlayer && bCinematicHeld)
	{
		const UEvsScreenFlowSubsystem* FadeFlow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
		if (!FadeFlow || !FadeFlow->IsFading())
		{
			bCinematicHeld = false;
			RunCinematic();
		}
		return;
	}
	if (!CinematicPlayer || CinematicPlayer->IsPlaying() || Dialogue.IsOpen())
	{
		return;	// 流れている途中か、目印で止まって台詞を出している
	}
	if (CinematicLines.IsValidIndex(NextCinematicLine))
	{
		ShowCinematicLine();	// 目印で止まった
		return;
	}
	EndCinematic();
	if (SceneWindow.Num() > 0)
	{
		OpenSceneWindow();	// 章の映像のあとの台詞
		return;
	}
	FName Who;
	FString Text;
	if (EventRunner.IsWaitingCinematic() && EventRunner.FinishCinematic(MakeEventContext(), Who, Text) != EvsEvent::FRunner::EStop::Finished && !Text.IsEmpty())
	{
		ShowEventLine(Who, Text);
	}
}

void AEvsGameMode::CloseDialogue()
{
	EndCinematic();
	SceneWindow.Reset();
	EvsTalkWindow::Close(Dialogue);
	EventRunner.Stop();	// 途中で閉じたイベントの残りは行わない
}

bool AEvsGameMode::CanSkipScript() const
{
	if (CinematicPlayer)
	{
		return true;
	}
	if (!Dialogue.IsOpen())
	{
		return false;
	}
	return DialogueTalker.IsNone() ? SceneCameraLines.Num() > 0 || SceneMarkLines.Num() > 0
		: EventRunner.IsRunning() && EvsEvent::UsesCamera(*EventRunner.GetEvent());
}

bool AEvsGameMode::SkipScript()
{
	if (!CanSkipScript())
	{
		return false;
	}
	UE_LOG(LogEvsGame, Display, TEXT("演出を飛ばしました：%s"), EventRunner.IsRunning() ? *EventRunner.GetEvent()->Id.ToString() : TEXT("章の場面"));
	EndCinematic();
	if (SceneWindow.Num() > 0)
	{
		OpenSceneWindow();	// 章の映像だけを飛ばし、台詞は出す
		return true;
	}
	FName Who;
	FString Text;
	// 章の場面の印・時刻は、場面を出す前に済んでいる（UpdateChapter）ので、窓を閉じるだけでよい。
	if (EventRunner.IsRunning() && EventRunner.Skip(MakeEventContext(), Who, Text) == EvsEvent::FRunner::EStop::WaitOffer)
	{
		if (!Text.IsEmpty())
		{
			ShowEventLine(Who, Text);
		}
		return true;
	}
	EvsTalkWindow::Close(Dialogue);
	return true;
}

void AEvsGameMode::ContinueAfterOffer(bool bAccepted)
{
	const bool bSkipping = EventRunner.IsSkipping();
	FName Who;
	FString Text;
	if (EventRunner.Decide(bAccepted, MakeEventContext(), Who, Text) != EvsEvent::FRunner::EStop::Finished)
	{
		if (!Text.IsEmpty())
		{
			ShowEventLine(Who, Text);
		}
	}
	else if (bSkipping)
	{
		EvsTalkWindow::Close(Dialogue);	// 飛ばしている途中なら、依頼の文も残さない
	}
}

void AEvsGameMode::ResetDialogue()
{
	EndCinematic();
	SceneWindow.Reset();
	EvsTalkWindow::Close(Dialogue);
	EventRunner.Stop();
	DialogueTalker = NAME_None;
	BumpBlockedTalker = NAME_None;
	DialogueHistory.Reset();
	MountainScenePending = NAME_None;
	MountainAskId = NAME_None;
	bSealScenePending = false;	// 読み込んだ別の記録で、前の場面を出さない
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
		// 映像の途中の台詞も、映像が人を動かすことがあるので、離れても閉じない。
		const AEvsTalker* With = FindTalker(DialogueTalker);
		if (bInBattle || (!CinematicPlayer && !DialogueTalker.IsNone() && (!With || FVector2D::Distance(Hero, FVector2D(With->GetActorLocation())) > EvsTalkWindow::CloseDistanceCm)))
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
	if (Dialogue.IsOpen() || CinematicPlayer || bInBattle || (Flow && !Flow->AllowsGameplayInput()) || (Battle && Battle->IsCommandOpen()) || MoveDir.IsNearlyZero())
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

bool AEvsGameMode::GetChapterFoeBaseM(const FEvsChapterDef& Chapter, const FEvsChapterFoeDef& Foe, FVector2D& OutM) const
{
	if (!Foe.Dungeon.IsEmpty())
	{
		const FEvsWorldDungeon* In = LevelDungeons.FindByPredicate([&Foe](const FEvsWorldDungeon& D) { return D.Key == Foe.Dungeon; });
		return In && EvsDungeonPlacement::TalkerSpot(In->Layout, Foe.Spot.ToString(), OutM);
	}
	if (Foe.Town.IsEmpty())
	{
		return GetChapterTownCenterM(Chapter, OutM);
	}
	const EvsTravel::FTownSite* Town = TravelTowns.FindByPredicate([&Foe](const EvsTravel::FTownSite& T) { return T.Id == FName(*Foe.Town); });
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
	if (Def.HirePerson != 0)
	{
		// 雇い場の傭兵は、名簿にいない間だけ立つ。倒れても、わかれても、名簿から外れるのでまた立つ（DEC-447）。
		return Party && !EvsParty::Find(Party->GetRoster(), Def.HirePerson);
	}
	if (bTrialSession && Def.Id == TrialTalker)
	{
		return true;
	}
	// 仲間になる人は、名簿にいる間は、ここには立たない（DEC-489）。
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
	UpdateMountainScene();	// 山が割れた景色になってから、台詞を出す
	UpdateYuriaIsland();
	UpdateChapterFoes();
	UpdateDungeonBosses();
	UpdateDungeonFoes();
	UpdateSealRoom();
	UpdateCinematic();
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

void AEvsGameMode::ShowScene(const TArray<FEvsChapterLineDef>& Lines, const FEvsChapterDef* Chapter, const FString& Cinematic)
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
	if (Window.Num() == 0 && Cinematic.IsEmpty())
	{
		return;
	}
	EndCinematic();
	EventRunner.Stop();
	SceneWindow = MoveTemp(Window);
	if (!Cinematic.IsEmpty() && AllowsChapterCinematics())
	{
		FEvsEventCommand Film;
		Film.Kind = EEvsEventCommand::PlayCinematic;
		Film.Name = FName(*Cinematic);
		if (StartCinematic(Film, true))
		{
			DialogueTalker = NAME_None;
			return;	// 台詞は、映像が終わるか飛ばしたときに出す
		}
	}
	OpenSceneWindow();
}

void AEvsGameMode::OpenSceneWindow()
{
	const TArray<EvsTalkWindow::FLine> Window = MoveTemp(SceneWindow);
	SceneWindow.Reset();
	if (Window.Num() == 0)
	{
		return;
	}
	const UEvsSettingsSubsystem* Settings = GetGameSubsystem<UEvsSettingsSubsystem>(this);
	EvsTalkWindow::Open(Dialogue, Window, EvsDialogueNow(-1.0), EvsTalkWindow::CharsPerSecond(Settings ? Settings->Get().TalkSpeed : FEvsSettings().TalkSpeed));
	for (const EvsTalkWindow::FLine& Line : Window)
	{
		EvsTalkWindow::AddHistory(DialogueHistory, Line);
	}
	DialogueTalker = NAME_None;	// 相手のいない窓（離れても閉じない）
}

bool AEvsGameMode::AllowsChapterCinematics() const
{
	return bChapterCinematicsForTest || (GetWorld()->GetGameViewport() && EvsChapter::AllowsCinematics(FCommandLine::Get()));
}

void AEvsGameMode::PlayChapterOpening()
{
	const UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const FEvsChapterDef* Chapter = Progress && Master ? EvsChapter::Find(Master->Get().Chapters, Progress->ChapterId) : nullptr;
	FVector2D TownM;
	// 映像は章の町を写す。町の無い世界（試しのレベル）では流さない。
	if (Chapter && (bChapterCinematicsForTest || GetChapterTownCenterM(*Chapter, TownM)))
	{
		// 映像の間は世界が止まり、主人公の Tick から呼ばれない。まっ暗なうちに、人の出し入れと橋・川を最初の章に合わせておく。
		UpdateTalkerPresence();
		ShowScene({}, nullptr, EvsChapter::OpeningCinematic(Master->Get().Chapters, Progress->ChapterId, Progress->ChapterStep));
	}
}

bool AEvsGameMode::UpdateChapter(const FVector& HeroFeet)
{
	UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const UEvsBattleSubsystem* Battle = GetWorld()->GetSubsystem<UEvsBattleSubsystem>();
	const UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
	if (bTrialSession || !Progress || !Master || Dialogue.IsOpen() || IsCinematicPlaying() || (Battle && Battle->IsInBattle()) || (Flow && !Flow->AllowsGameplayInput()))
	{
		return false;
	}
	const FEvsChapterDef* Chapter = EvsChapter::Find(Master->Get().Chapters, Progress->ChapterId);
	auto HasFlag = [Progress](FName Flag) { return Progress->HasFlag(Flag); };
	// 終えた章のまま保存した物（その時は次の章が無かった）と、始まる印を待っていた章：あとで次の章を足したら、その最初の手順へ進める（DEC-323）。
	if (Chapter && Progress->ChapterStep >= Chapter->Steps.Num())
	{
		// 封じたあとの場面を待つ間は、その場面より先に次の章の目的を出さない。
		if (const FEvsChapterDef* Later = bSealScenePending ? nullptr : EvsChapter::NextReady(Master->Get().Chapters, Chapter->Id, HasFlag))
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
	ShowScene(Step.Scene, Chapter, Step.Cinematic);
	AddPeopleToRoster(Step.JoinPeople);	// 加わる人（DEC-355(1)）。加わる台詞は場面の最後にある
	GiveChapterItems(Step.GiveItems, Step.GiveFrom, true);
	// 名を明かす（鎧の預かり札。DEC-216・321）。場面の窓の名は、出したときの名のまま。
	if (!Step.HeroName.IsEmpty())
	{
		if (UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this))
		{
			Party->SetProtagonistName(Step.HeroName);
		}
	}
	// 時刻を送る（「その日の夜」「翌朝」）。空と明るさは時刻の仕組みが合わせる。
	if (Step.NextDay || Step.SetHours >= 0.0)
	{
		auto PassTime = [WeakThis = TWeakObjectPtr<AEvsGameMode>(this), bNextDay = Step.NextDay, Hours = Step.SetHours]()
		{
			AEvsGameMode* This = WeakThis.Get();
			UEvsProgressSubsystem* Now = This ? GetGameSubsystem<UEvsProgressSubsystem>(This) : nullptr;
			if (!Now)
			{
				return;
			}
			Now->DayIndex += bNextDay ? 1 : 0;
			if (Hours >= 0.0)
			{
				if (UEvsWorldTimeSubsystem* Time = This->GetWorld()->GetSubsystem<UEvsWorldTimeSubsystem>())
				{
					Time->SetHours(Hours);
				}
				else
				{
					Now->TimeOfDayHours = Hours;
				}
			}
		};
		UEvsScreenFlowSubsystem* FadeFlow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
		if (FadeFlow)
		{
			FadeFlow->RunPendingSwitch();	// 前の手順の時刻がまだなら、先に送る
		}
		if (!FadeFlow || !FadeFlow->FadeThen(PassTime))
		{
			PassTime();	// もう暗転している：その中で送る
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
	// 次の章があり、始まる印も立っていれば、その最初の手順へ進む（無ければ、終えた章の終わりの文を出したまま）。
	if (const FEvsChapterDef* NextChapter = EvsChapter::NextReady(Master->Get().Chapters, Chapter->Id, HasFlag))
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
	if (bAccepted)
	{
		TrialConditions.Remove(TEXT("can_offer:") + QuestId.ToString());	// 受けたので、試しの場でも二度は依頼しない
	}
	// イベントが依頼の返事を待っていれば、受けた（accepted）・受けられなかった（declined）の塊へ進める。
	if (EventRunner.IsRunning() && EventRunner.GetWaitingOffer() == QuestId)
	{
		ContinueAfterOffer(bAccepted);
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
		ContinueAfterOffer(false);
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
	UpdateSeaQuiet();	// しおかぜのふえを吹いている間だけ働く
	UpdateDungeonExitTo();	// 出口の先を持つダンジョン（坑道）だけ働く（DEC-333）
	UpdateDungeonBackEntrance();	// 出口の先の口からも入れるダンジョンだけ働く（DEC-413(2)）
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
