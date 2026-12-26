// ゲームモード：戦闘のコマンド・たま・薬・持ち物を使う。
#include "EvsGameFrameworkInternal.h"

using namespace EvsGameInternal;

bool AEvsGameMode::ExecuteBattleCommand(EEvsBattleCommand Command, FString& OutMessage)
{
	UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	if (!Units || !Master || !Inventory)
	{
		OutMessage = TEXT("いまは使えません");
		return false;
	}
	switch (Command)
	{
	case EEvsBattleCommand::Medicine:
	{
		// 持っている回復の品のうち、マスターデータの順で最初の物を全員に使う（DEC-174）。
		for (const FEvsItemDef* Item : EvsInventoryView::Owned(Inventory->GetState(), Master->Get().Items))
		{
			if (Item->Kind == EEvsItemKind::Consumable && Item->HealAmount > 0.f)
			{
				return UseHealItemOnParty(Item->Id, OutMessage);	// 体力の品を先に（MP の品は持ち物の画面から）
			}
		}
		OutMessage = TEXT("くすり：回復の品を持っていない");
		return false;
	}
	case EEvsBattleCommand::Talk:
	{
		// 10m 以内のいちばん近い敵に話しかける（DEC-176）。
		const FVector Center = Units->GetLeaderLocation();
		int32 Nearest = 0;
		double Best = TNumericLimits<double>::Max();
		Units->SpatialHash.ForEachInRadius(Center, 1000.f, [&](const FEvsSpatialEntry& Entry, double)
		{
			const double D = FVector::DistSquared(Entry.Location, Center);
			if (Entry.Team == EEvsTeam::Enemy && D < Best && Units->FloorGapCm(Entry.Location, Center) <= 0.0)
			{
				Best = D;
				Nearest = Entry.UnitId;
			}
		});
		if (Nearest == 0)
		{
			OutMessage = TEXT("はなす：話せる相手が近くにいない");
			return false;
		}
		const int32 TypeIndex = Units->GetUnitTypeIndex(Nearest);
		const FString Speaker = Master->Get().UnitTypes.IsValidIndex(TypeIndex) ? Master->Get().UnitTypes[TypeIndex].Name : FString(TEXT("敵"));
		const FString Line = EvsBattleCommand::PickTalkLine(Master->Get().BattleTalk, FMath::FRand(), Speaker);
		OutMessage = FString::Printf(TEXT("%s「%s」"), *Speaker, *Line);
		return !Line.IsEmpty();
	}
	case EEvsBattleCommand::Ball:
	{
		// 持っているたまの一覧へ切り替える（↑↓ で選んで決める。DEC-223）。
		UEvsBattleSubsystem* Battle = GetWorld()->GetSubsystem<UEvsBattleSubsystem>();
		const TArray<const FEvsItemDef*> Balls = GetOwnedBalls();
		if (!Battle || Balls.Num() == 0)
		{
			OutMessage = TEXT("たま：たまを持っていない");
			return false;
		}
		const FName Current = EvsBall::ResolveSelected(Battle->GetSelectedBall(), Balls);
		Battle->OpenBallList(Balls.Num(), Balls.IndexOfByPredicate([Current](const FEvsItemDef* Item) { return Item->Id == Current; }));
		OutMessage = TEXT("たま：投げるたまを えらんでください");
		return true;
	}
	// 【暫定】まだ品物・仲間・仕組みが無いので、その理由をそのまま出す（成功を装わない。進捗管理のスタブ一覧）。
	case EEvsBattleCommand::Magic:
		// 原作の「魔法を使え／なにもつかわない」の切り替え（DEC-177）。
		Units->SetAllySpellsAllowed(!Units->AreAllySpellsAllowed());
		OutMessage = Units->AreAllySpellsAllowed() ? TEXT("まほう：魔法を使え（魔導師が MP を使って唱える）") : TEXT("まほう：なにもつかわない（魔法を唱えさせない）");
		return true;
	case EEvsBattleCommand::Treasure:
		// 戦いで使えるたからは、まもりふだ（原作どおり。DEC-229 の (14)）と、星のまもりふだ（DEC-412(4)）だけ。
		return UseMamorifuda(OutMessage);
	case EEvsBattleCommand::Mercenary:
	{
		// ようへいモード（利用者の決定 2026-12-06。原作の「ようへいモード」）：主人公と傭兵でない仲間は下がり、傭兵だけが戦う。
		// もう一度選ぶか、戦闘が終わると抜ける。経験値は倒した傭兵に入る（DEC-172・174）。
		UEvsBattleSubsystem* Battle = GetWorld()->GetSubsystem<UEvsBattleSubsystem>();
		const UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
		if (!Battle || !Party)
		{
			OutMessage = TEXT("いまは使えません");
			return false;
		}
		if (Battle->IsMercenaryMode())
		{
			Battle->ExitMercenaryMode();
			OutMessage = TEXT("ようへい：みんなで たたかう");
			return true;
		}
		int32 Mercenaries = 0;
		const TSet<int32> StandDown = EvsBattleCommand::MercenaryStandDown(Party->GetRoster(), Mercenaries);
		if (Mercenaries == 0)
		{
			OutMessage = TEXT("ようへい：たたかえる ようへいが いない");
			return false;
		}
		Battle->EnterMercenaryMode(StandDown);
		OutMessage = FString::Printf(TEXT("ようへい：ようへい %d 人に まかせる（もう一度えらぶと もどる）"), Mercenaries);
		return true;
	}
	default:
		OutMessage = TEXT("いまは使えません");
		return false;
	}
}

void AEvsGameMode::ConfirmBattleCommand(FString& OutMessage)
{
	UEvsBattleSubsystem* Battle = GetWorld()->GetSubsystem<UEvsBattleSubsystem>();
	if (!Battle)
	{
		OutMessage = TEXT("いまは使えません");
		return;
	}
	if (Battle->IsBallListOpen())
	{
		// たまの一覧：選んだ種類を、投げる種類にして閉じる。
		const TArray<const FEvsItemDef*> Balls = GetOwnedBalls();
		if (Balls.IsValidIndex(Battle->GetBallCursor()))
		{
			Battle->SetSelectedBall(Balls[Battle->GetBallCursor()]->Id);
			OutMessage = FString::Printf(TEXT("投げるたま：%s"), *Balls[Battle->GetBallCursor()]->Name);
		}
		else
		{
			OutMessage = TEXT("たま：たまを持っていない");
		}
		Battle->CloseCommand();
		return;
	}
	ExecuteBattleCommand(static_cast<EEvsBattleCommand>(Battle->GetCommandCursor()), OutMessage);
	if (!Battle->IsBallListOpen())
	{
		Battle->CloseCommand();
	}
}

TArray<const FEvsItemDef*> AEvsGameMode::GetOwnedBalls() const
{
	const UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	return Inventory && Master ? EvsBall::Owned(Inventory->GetState(), Master->Get().Items) : TArray<const FEvsItemDef*>();
}

bool AEvsGameMode::ThrowBall(FString& OutMessage)
{
	bool bTooFar = false;
	return ThrowBallAt(0, OutMessage, bTooFar);
}

bool AEvsGameMode::ThrowBallAt(int32 ForcedTargetId, FString& OutMessage, bool& OutTooFar)
{
	OutTooFar = false;
	UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	UEvsBattleSubsystem* Battle = GetWorld()->GetSubsystem<UEvsBattleSubsystem>();
	UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	if (!Units || !Battle || !Inventory || !Master)
	{
		OutMessage = TEXT("いまは使えません");
		return false;
	}
	if (Battle->IsMercenaryMode())
	{
		OutMessage = TEXT("たま：ようへいに まかせている（もう一度「ようへい」をえらぶと もどる）");
		return false;
	}
	const TArray<const FEvsItemDef*> Balls = GetOwnedBalls();
	const FName Chosen = Battle->GetSelectedBall();
	// 選んでいる種類が手元に無いとき（売ったなど）は投げない。使い切ったときは、下で選びを空に戻す（次は最初の種類）。
	if (!Chosen.IsNone() && !Balls.ContainsByPredicate([Chosen](const FEvsItemDef* Item) { return Item->Id == Chosen; }))
	{
		const FEvsItemDef* Missing = Master->Get().FindItem(Chosen);
		OutMessage = FString::Printf(TEXT("%s を もっていない"), Missing ? *Missing->Name : *Chosen.ToString());
		return false;
	}
	const FName Id = EvsBall::ResolveSelected(Chosen, Balls);
	const FEvsItemDef* Ball = Id.IsNone() ? nullptr : Master->Get().FindItem(Id);
	if (!Ball)
	{
		OutMessage = TEXT("たまを もっていない");
		return false;
	}
	float LeaderHp = 0.f;
	float LeaderMaxHp = 0.f;
	if (Units->GetLeaderUnitId() == 0 || !Units->GetUnitHealth(Units->GetLeaderUnitId(), LeaderHp, LeaderMaxHp) || LeaderHp <= 0.f)
	{
		OutMessage = TEXT("いまは投げられない");
		return false;
	}
	// 前（向きから左右 60 度以内）の 20m 以内で、いちばん近い敵（DEC-223）。
	const FVector Origin = Units->GetLeaderLocation();
	TArray<EvsBall::FCandidate> Candidates;
	TMap<int32, float> DefenseById;
	TSet<int32> EvilIds;	// 邪悪の印のある敵（種類の番号はマスターデータの並び順。DEC-229）
	TMap<int32, float> ElementById;	// たまの属性に対する敵の耐性の倍率（DEC-305）
	Units->SpatialHash.ForEachInRadius(Origin, EvsBall::RangeCm, [&](const FEvsSpatialEntry& Entry, double)
	{
		if (Entry.Team == EEvsTeam::Enemy && Units->FloorGapCm(Entry.Location, Origin) <= 0.0)
		{
			Candidates.Add({ Entry.UnitId, Entry.Location });
			DefenseById.Add(Entry.UnitId, Entry.Defense);
			if (Master->Get().UnitTypes.IsValidIndex(Entry.TypeIndex))
			{
				const FEvsUnitTypeDef& EnemyType = Master->Get().UnitTypes[Entry.TypeIndex];
				ElementById.Add(Entry.UnitId, EvsBall::ElementMultiplierFor(*Ball, EnemyType.ResistFire, EnemyType.ResistIce));
				if (EnemyType.Evil)
				{
					EvilIds.Add(Entry.UnitId);
				}
			}
		}
	});
	// 向きは主人公のアクターの向き（人物の表は毎フレーム写すので、向けた直後は古いことがある）。アクターのいない自動試験は人物の表の向き。
	const AActor* LeaderActor = Units->GetLeaderActor();
	const FVector2D Facing = LeaderActor ? FVector2D(LeaderActor->GetActorForwardVector()) : Units->GetLeaderForward();
	// マウスで敵を選んだときはその敵（向きは問わない。届く 20m 以内のとき。DEC-292）。選んでいなければ前のいちばん近い敵。
	int32 TargetId = 0;
	if (ForcedTargetId != 0)
	{
		if (!Candidates.ContainsByPredicate([ForcedTargetId](const EvsBall::FCandidate& C) { return C.UnitId == ForcedTargetId; }))
		{
			OutTooFar = true;
			OutMessage = TEXT("たまが とどかない");
			return false;
		}
		TargetId = ForcedTargetId;
	}
	else
	{
		TargetId = EvsBall::PickTarget(Origin, Facing, Candidates);
	}
	if (TargetId == 0)
	{
		OutMessage = TEXT("たまを投げる相手がいない");
		return false;
	}
	const float Damage = EvsBall::Damage(*Ball, DefenseById.FindRef(TargetId), EvilIds.Contains(TargetId), ElementById.Contains(TargetId) ? ElementById.FindRef(TargetId) : 1.f);
	if (!Units->QueueThrownBall(Origin, TargetId, Damage, EvsBall::SpeedCm, Units->GetLeaderUnitId(), Ball->BallIgnoresDefense) || !Inventory->RemoveItem(Ball->Id, 1))
	{
		OutMessage = TEXT("たまを投げる相手がいない");
		return false;
	}
	if (UEvsAudioSubsystem* Audio = GetGameSubsystem<UEvsAudioSubsystem>(this))
	{
		Audio->RequestCueAt(TEXT("BallThrow"), Units->GetLeaderLocation());
	}
	const int32 Left = Inventory->GetCount(Ball->Id);
	if (Left <= 0)
	{
		Battle->SetSelectedBall(FName());	// 使い切った。次は持っているうちの最初の種類
	}
	OutMessage = FString::Printf(TEXT("%s を投げた（残り %d）"), *Ball->Name, Left);
	return true;
}

bool AEvsGameMode::UseMamorifuda(FString& OutMessage)
{
	UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	if (!Units || !Inventory || !Master)
	{
		OutMessage = TEXT("いまは使えません");
		return false;
	}
	UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	if (!Progress)
	{
		OutMessage = TEXT("いまは使えません");
		return false;
	}
	TArray<FName> Flags;
	Progress->GetFlags(Flags);
	// 今日まだ使える星の札、次に普通の札。1 枚も無ければ、大技を持つ品の最初の物で理由を出す。
	const TArray<const FEvsItemDef*> Owned = EvsCharm::Owned(Inventory->GetState(), Master->Get().Items);
	const FEvsItemDef* Charm = EvsCharm::PickToUse(Owned, Flags, Progress->DayIndex);
	if (!Charm && Owned.Num() > 0)
	{
		OutMessage = FString::Printf(TEXT("たから：%sは きょうは もう使った"), *Owned[0]->Name);
		return false;
	}
	if (!Charm)
	{
		for (const FEvsItemDef& Item : Master->Get().Items)
		{
			if (EvsCharm::IsCharm(Item))
			{
				Charm = &Item;
				break;
			}
		}
	}
	if (!Charm)
	{
		OutMessage = TEXT("たから：戦いで使えるたからが無い");
		return false;
	}
	float LeaderHp = 0.f;
	float LeaderMaxHp = 0.f;
	const bool bHeroAlive = Units->GetLeaderUnitId() != 0 && Units->GetUnitHealth(Units->GetLeaderUnitId(), LeaderHp, LeaderMaxHp) && LeaderHp > 0.f;
	FString Error;
	if (!EvsCharm::CanUse(*Charm, Inventory->GetCount(Charm->Id), bHeroAlive, Error))
	{
		OutMessage = FString::Printf(TEXT("たから：%s"), *Error);
		return false;
	}
	// 周り（水平）の敵すべて。
	const FVector Origin = Units->GetLeaderLocation();
	TArray<EvsBall::FCandidate> Candidates;
	Units->SpatialHash.ForEachInRadius(Origin, static_cast<double>(Charm->CharmRadiusM) * 100.0, [&](const FEvsSpatialEntry& Entry, double)
	{
		if (Entry.Team == EEvsTeam::Enemy && Units->FloorGapCm(Entry.Location, Origin) <= 0.0)
		{
			Candidates.Add({ Entry.UnitId, Entry.Location });
		}
	});
	const float Damage = EvsCharm::Damage(*Charm);
	int32 Hit = 0;
	for (const int32 TargetId : EvsCharm::PickTargets(Origin, Charm->CharmRadiusM, Candidates))
	{
		// たまと同じ弾の仕組みで、固定の被害（守りを引かない）を必ず当てる。ほぼ即座に着く。
		if (Units->QueueThrownBall(Origin, TargetId, Damage, EvsCharm::SpeedCm, Units->GetLeaderUnitId()))
		{
			++Hit;
		}
	}
	if (Hit == 0)
	{
		OutMessage = FString::Printf(TEXT("たから：%s の大技が届く所（%.0fm）に敵がいない"), *Charm->Name, Charm->CharmRadiusM);
		return false;
	}
	FString LeftText;
	if (Charm->CharmDaily)
	{
		EvsCharm::MarkUsed(*Charm, Flags, Progress->DayIndex);
		Progress->SetFlags(Flags);
	}
	else
	{
		Inventory->RemoveItem(Charm->Id, 1);	// 枚数は CanUse で確かめてある
		LeftText = FString::Printf(TEXT("（残り %d 枚）"), Inventory->GetCount(Charm->Id));
	}
	if (UEvsAudioSubsystem* Audio = GetGameSubsystem<UEvsAudioSubsystem>(this))
	{
		Audio->RequestCueAt(TEXT("Spell"), Units->GetLeaderLocation());
	}
	OutMessage = FString::Printf(TEXT("%s の大技！ 周りの敵 %d 体に %.0f の被害%s"), *Charm->Name, Hit, Damage, *LeftText);
	return true;
}

bool AEvsGameMode::UseHealItemOnParty(FName ItemId, FString& OutMessage)
{
	UEvsBattleSubsystem* Battle = GetWorld()->GetSubsystem<UEvsBattleSubsystem>();
	const UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	if (!Battle || !Units)
	{
		OutMessage = TEXT("いまは使えません");
		return false;
	}
	TArray<int32> UnitIds;
	if (Units->GetLeaderUnitId() != 0)
	{
		UnitIds.Add(Units->GetLeaderUnitId());
	}
	for (const TPair<int32, int32>& Pair : CompanionUnitByPerson)
	{
		UnitIds.Add(Pair.Value);
	}
	return Battle->UseHealItemOnUnits(ItemId, UnitIds, OutMessage);
}

bool AEvsGameMode::ReadBook(FName ItemId, FString& OutMessage)
{
	const UEvsBattleSubsystem* Battle = GetWorld()->GetSubsystem<UEvsBattleSubsystem>();
	UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
	const UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const FEvsBookDef* Book = Master ? EvsBook::Find(Master->Get().Books, ItemId) : nullptr;
	const FEvsItemDef* Item = Master ? Master->Get().FindItem(ItemId) : nullptr;
	if (!Flow || !Book || !Item || !Inventory || Inventory->GetCount(ItemId) <= 0)
	{
		OutMessage = TEXT("つかえません");
		return false;
	}
	if ((Battle && Battle->IsInBattle()) || Dialogue.IsOpen() || EventRunner.IsRunning() || IsCinematicPlaying() || bFlying || bRitual)
	{
		OutMessage = TEXT("いまは　つかえない");
		return false;
	}
	if (Flow->GetState().Screen == EEvsScreen::Menu)
	{
		Flow->CloseMenu();	// 会話の窓は遊ぶ画面でしか送れない
	}
	TArray<FEvsChapterLineDef> Lines;
	for (const FString& Page : Book->Pages)
	{
		FEvsChapterLineDef& Line = Lines.AddDefaulted_GetRef();
		Line.Who = Item->Name;
		Line.Text = Page;
	}
	ShowScene(Lines);
	OutMessage.Reset();
	return true;
}

bool AEvsGameMode::UseSelectedItem(FString& OutMessage)
{
	const UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	const UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	if (!Party || !Inventory || !Master)
	{
		OutMessage = TEXT("使えません：仕組みがそろっていません");
		return false;
	}
	const TArray<const FEvsItemDef*> Owned = EvsInventoryView::Owned(Inventory->GetState(), Master->Get().Items);
	if (!Owned.IsValidIndex(Party->GetItemCursor()))
	{
		OutMessage = TEXT("使えません：品物を持っていません");
		return false;
	}
	// 巻物：覚えさせる人を選ぶ画面へ移る。人を選んだあとの Enter・クリックで、その人に覚えさせる（DEC-224）。
	UEvsPartySubsystem* MutableParty = GetGameSubsystem<UEvsPartySubsystem>(this);
	if (const FEvsItemDef* Scroll = Master->Get().FindItem(MutableParty ? MutableParty->GetScrollTarget() : NAME_None))
	{
		const bool bLearned = LearnScroll(Scroll->Id, MutableParty->GetSelectedPersonId(), OutMessage);
		if (bLearned)
		{
			MutableParty->EndScrollTarget();
		}
		return bLearned;
	}
	const FEvsItemDef* Selected = Owned[Party->GetItemCursor()];
	// ひかりのしるし：封印の祈りを始める（回復の処理へは行かない。手引き 01 の手順 5）。
	if (Selected->Id == FName(TEXT("key_hikari_no_shirushi")))
	{
		return TryStartSealPrayer(OutMessage);
	}
	// 読む品：本文を会話の窓で読む。
	if (EvsBook::Find(Master->Get().Books, Selected->Id))
	{
		return ReadBook(Selected->Id, OutMessage);
	}
	// にじのたね：岬の道の切れ目でだけ、虹の橋を架ける（DEC-488）。
	if (EvsYuriaIsland::UsesItem(Master->Get().YuriaIsland, Selected->Id))
	{
		return TryPlantRainbow(Selected->Id, OutMessage);
	}
	if (EvsScroll::IsScroll(*Selected) && MutableParty)
	{
		MutableParty->BeginScrollTarget(Selected->Id);
		OutMessage = FString::Printf(TEXT("%s：だれに おぼえさせますか？"), *Selected->Name);
		return true;
	}
	// フライのまきもの：持ち物の画面で選ぶと、フライを唱える（行き先の選びが出る。原作のフィールドの魔法の一覧に当たる）。
	if (Selected->GrantsTravel == FName(TEXT("Step")))
	{
		return CastStep(OutMessage);
	}
	if (Selected->GrantsTravel == FName(TEXT("Through")))
	{
		return CastThrough(OutMessage);
	}
	if (!Selected->GrantsTravel.IsNone())
	{
		return CastFly(OutMessage);
	}
	if (EvsSeaQuiet::IsFlute(*Selected))
	{
		return UseSeaFlute(Selected->Id, OutMessage);
	}
	// 笛・輪：場所の種類で使えるかを確かめ、使えれば飛ぶ（DEC-229 の (4)）。
	if (EvsTravel::ToolOfItem(Selected->Id) != EEvsTravelTool::None)
	{
		return UseTravelItem(Selected->Id, OutMessage);
	}
	return UseHealItemOnParty(Selected->Id, OutMessage);
}
