#include "EvsBattleSubsystem.h"
#include "EvsGameSubsystems.h"
#include "EvsGameRules.h"
#include "EvsGameFramework.h"
#include "EvsScreenFlowSubsystem.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "Kismet/GameplayStatics.h"
#include "GameFramework/Actor.h"

void UEvsBattleSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (UEvsUnitSubsystem* Units = InWorld.GetSubsystem<UEvsUnitSubsystem>())
	{
		DiedHandle = Units->OnUnitDied.AddUObject(this, &UEvsBattleSubsystem::HandleUnitDied);
	}
}

void UEvsBattleSubsystem::Deinitialize()
{
	if (UWorld* World = GetWorld())
	{
		if (UEvsUnitSubsystem* Units = World->GetSubsystem<UEvsUnitSubsystem>())
		{
			Units->OnUnitDied.Remove(DiedHandle);
		}
	}
	Super::Deinitialize();
}

TStatId UEvsBattleSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UEvsBattleSubsystem, STATGROUP_Tickables);
}

void UEvsBattleSubsystem::EnterMercenaryMode(const TSet<int32>& StandDownPersons)
{
	bMercenaryMode = true;
	if (UEvsUnitSubsystem* Units = GetWorld() ? GetWorld()->GetSubsystem<UEvsUnitSubsystem>() : nullptr)
	{
		Units->SetStandDownPersons(StandDownPersons);
	}
}

void UEvsBattleSubsystem::ExitMercenaryMode()
{
	bMercenaryMode = false;
	if (UEvsUnitSubsystem* Units = GetWorld() ? GetWorld()->GetSubsystem<UEvsUnitSubsystem>() : nullptr)
	{
		Units->SetStandDownPersons({});
	}
}

void UEvsBattleSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	UWorld* World = GetWorld();
	UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	if (!Units)
	{
		return;
	}
	const double Now = World->GetTimeSeconds();

	if (UGameInstance* GameInstance = World->GetGameInstance())
	{
		if (UEvsProgressSubsystem* Progress = GameInstance->GetSubsystem<UEvsProgressSubsystem>())
		{
			Progress->PlayTimeSec += DeltaTime;
		}
	}

	// 主人公の近くにいる敵を数える。人物の処理が終わった後なので、升目の表を読んでよい。
	// 敵ごとに、その敵の気づく距離（戦闘中は見失う距離）の内側にいるかを見る（DEC-176 ③）。
	// 隠れている敵は表に入らないので、ここでは数えない。
	const UEvsMasterDataSubsystem* Master = nullptr;
	if (UGameInstance* GameInstance = World->GetGameInstance())
	{
		Master = GameInstance->GetSubsystem<UEvsMasterDataSubsystem>();
	}
	const TArray<FEvsUnitTypeDef>* Types = Master ? &Master->Get().UnitTypes : nullptr;
	// しおかぜのふえ：感知の処理と同じ倍率を掛ける。片方だけだと、追って来ない敵で戦闘が始まる（DEC-417(1)）。
	const float NoticeScale = Units->GetEnemyNoticeScale();
	auto HoldRadiusOf = [this, Types, NoticeScale](int32 TypeIndex)
	{
		if (Types && Types->IsValidIndex(TypeIndex))
		{
			const FEvsUnitTypeDef& Type = (*Types)[TypeIndex];
			return EvsBattle::EnemyHoldRadiusCm(Type.AggroM * 100.f * (Type.Boss ? 1.f : NoticeScale), Type.AggroKeepScale, bInBattle);
		}
		return EvsBattle::EnemyHoldRadiusCm(FallbackAggroCm * NoticeScale, 1.f, bInBattle);
	};
	// 表を引く半径は、敵の種類のうち最も遠い距離にそろえる（その外には、どの敵の距離も届かない）。
	float SearchRadiusCm = FallbackAggroCm;
	if (Types)
	{
		for (const FEvsUnitTypeDef& Type : *Types)
		{
			if (Type.Team == EEvsTeam::Enemy)
			{
				SearchRadiusCm = FMath::Max(SearchRadiusCm, EvsBattle::EnemyHoldRadiusCm(Type.AggroM * 100.f, Type.AggroKeepScale, true));
			}
		}
	}
	NearbyEnemies = 0;
	EvsAudio::EFoe NearbyFoe = EvsAudio::EFoe::Normal;
	Units->SpatialHash.ForEachInRadius(Units->GetLeaderLocation(), SearchRadiusCm, [this, &HoldRadiusOf, &NearbyFoe, Types](const FEvsSpatialEntry& Entry, double DistSq)
	{
		if (Entry.Team == EEvsTeam::Enemy && !Entry.bUnaware && DistSq <= FMath::Square<double>(HoldRadiusOf(Entry.TypeIndex)))
		{
			++NearbyEnemies;
			if (Types && Types->IsValidIndex(Entry.TypeIndex))
			{
				NearbyFoe = FMath::Max(NearbyFoe, EvsAudio::FoeOf((*Types)[Entry.TypeIndex]));
			}
		}
	});
	if (NearbyEnemies > 0)
	{
		LastEnemySeenTime = Now;
	}
	const bool bNowInBattle = (Now - LastEnemySeenTime) < LeaveDelaySec;
	// 曲を選ぶための相手の格。戦闘に入る合図より先に知らせ、ふつうの戦闘の曲をはさまない。
	BattleFoe = bNowInBattle ? FMath::Max(BattleFoe, NearbyFoe) : EvsAudio::EFoe::Normal;
	UEvsAudioSubsystem* Audio = World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<UEvsAudioSubsystem>() : nullptr;
	if (Audio && bNowInBattle)
	{
		Audio->SetBattleFoe(BattleFoe);
	}
	if (bNowInBattle != bInBattle)
	{
		bInBattle = bNowInBattle;
		if (!bInBattle && bMercenaryMode)
		{
			ExitMercenaryMode();	// 戦闘が終わると、ようへいモードを抜ける
		}
		OnBattleStateChanged.Broadcast(bInBattle);
		if (Audio)
		{
			Audio->RequestCue(bInBattle ? TEXT("BattleStart") : TEXT("BattleEnd"));
			Audio->SetBattleFoe(BattleFoe);	// 終わった後は「ふつう」へ戻す（合図より先に戻すと、終わる間際にふつうの戦闘の曲が鳴る）
		}
	}

	if (LeaderDownTime >= 0.0 && Now - LeaderDownTime >= RespawnDelaySec)
	{
		// 主人公が死ぬとゲームオーバー：題名画面へ戻り、「つづきから」で最後に保存した所から始める（DEC-175・176）。
		LeaderDownTime = -1.0;
		bCommandOpen = false;
		if (UEvsScreenFlowSubsystem* Flow = World->GetSubsystem<UEvsScreenFlowSubsystem>())
		{
			if (!Flow->FadeThen([Flow]() { Flow->EnterGameOver(); }))
			{
				Flow->EnterGameOver();
			}
		}
	}
}

void UEvsBattleSubsystem::SetCommandCursor(int32 Index)
{
	if (Index >= 0 && Index < static_cast<int32>(EEvsBattleCommand::Count))
	{
		CommandCursor = Index;
	}
}

void UEvsBattleSubsystem::MoveCommandCursor(int32 Direction)
{
	const int32 Count = static_cast<int32>(EEvsBattleCommand::Count);
	CommandCursor = ((CommandCursor + Direction) % Count + Count) % Count;
}

void UEvsBattleSubsystem::OpenBallList(int32 OwnedCount, int32 CurrentIndex)
{
	bBallListOpen = OwnedCount > 0;
	BallCursor = OwnedCount > 0 ? FMath::Clamp(CurrentIndex, 0, OwnedCount - 1) : 0;
}

void UEvsBattleSubsystem::SetBallCursor(int32 Index, int32 OwnedCount)
{
	if (Index >= 0 && Index < OwnedCount)
	{
		BallCursor = Index;
	}
}

void UEvsBattleSubsystem::MoveBallCursor(int32 Direction, int32 OwnedCount)
{
	if (OwnedCount > 0)
	{
		BallCursor = ((BallCursor + Direction) % OwnedCount + OwnedCount) % OwnedCount;
	}
}

void UEvsBattleSubsystem::HandleUnitDied(const FEvsUnitDeath& Death)
{
	UWorld* World = GetWorld();
	UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
	if (!GameInstance)
	{
		return;
	}
	const UEvsMasterDataSubsystem* Master = GameInstance->GetSubsystem<UEvsMasterDataSubsystem>();
	UEvsPartySubsystem* Party = GameInstance->GetSubsystem<UEvsPartySubsystem>();
	UEvsNoticeSubsystem* Notice = GameInstance->GetSubsystem<UEvsNoticeSubsystem>();
	UEvsAudioSubsystem* Audio = GameInstance->GetSubsystem<UEvsAudioSubsystem>();

	if (Death.bActorDriven)
	{
		if (Audio)
		{
			Audio->RequestCueAt(TEXT("AllyDown"), Death.Location);
		}
		// 主人公が倒れたら、少し待ってゲームオーバー（DEC-175・176）。
		if (LeaderDownTime < 0.0)
		{
			LeaderDownTime = World->GetTimeSeconds();
			if (Notice)
			{
				Notice->Post(TEXT("主人公が倒れた"));
			}
		}
		return;
	}

	if (Death.Team == EEvsTeam::Ally)
	{
		if (Audio)
		{
			Audio->RequestCueAt(TEXT("AllyDown"), Death.Location);
		}
		if (Party && Death.PersonId > 0)
		{
			const FEvsPartyMember* Before = EvsParty::Find(Party->GetRoster(), Death.PersonId);
			const FString FallenName = Before ? Before->Name : FString();
			bool bRemoved = false;
			Party->MarkFallen(Death.PersonId, bRemoved);
			if (bRemoved && Notice)
			{
				Notice->Post(FString::Printf(TEXT("傭兵 %s が倒れた（雇い直せる）"), *FallenName));
			}
			else if (const FEvsPartyMember* Member = EvsParty::Find(Party->GetRoster(), Death.PersonId))
			{
				if (Notice)
				{
					Notice->Post(FString::Printf(TEXT("%s が戦闘不能になった"), *Member->Name));
				}
			}
		}
		return;
	}

	// 敵が倒れた：経験値・お金・クエスト・音へ配る。
	++TotalKills;
	const FEvsUnitTypeDef* Type = (Master && Master->Get().UnitTypes.IsValidIndex(Death.TypeIndex)) ? &Master->Get().UnitTypes[Death.TypeIndex] : nullptr;
	if (!Type)
	{
		UE_LOG(LogEvsGame, Warning, TEXT("倒れた敵の種類（番号 %d）がマスターデータにありません。報酬を出しません"), Death.TypeIndex);
		return;
	}
	if (Party)
	{
		UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
		const int32 KillerPersonId = Units ? Units->GetUnitPersonId(Death.KillerUnitId) : 0;
		const EvsGrowth::FExpResult Exp = Party->AwardExp(Type->ExpReward, KillerPersonId);
		if (Exp.HeroLevelUps > 0)
		{
			if (Notice)
			{
				Notice->Post(TEXT("主人公のレベルが上がった"));
			}
			if (Audio)
			{
				Audio->RequestCue(TEXT("LevelUp"));
			}
			// 強さをすぐ反映する（以前は傭兵の階級が上がったときだけ反映し、主人公は装備を替えるまで強くならなかった）。
			const FEvsPartyMember* Hero = EvsParty::FindProtagonist(Party->GetRoster());
			AEvsGameMode* GameMode = World ? World->GetAuthGameMode<AEvsGameMode>() : nullptr;
			if (Hero && GameMode)
			{
				GameMode->RefreshMemberStats(Hero->PersonId);
			}
		}
		if (Exp.RankUps > 0)
		{
			const FEvsPartyMember* Merc = EvsParty::Find(Party->GetRoster(), Exp.MercenaryPersonId);
			if (Merc && Notice)
			{
				Notice->Post(FString::Printf(TEXT("傭兵 %s の階級が %s に上がった"), *Merc->Name, Master ? *EvsGrowth::RankName(Master->Get().Growth, Merc->Rank) : TEXT("")));
			}
			if (AEvsGameMode* GameMode = World ? World->GetAuthGameMode<AEvsGameMode>() : nullptr)
			{
				GameMode->RefreshMemberStats(Exp.MercenaryPersonId);	// 強さをすぐ反映する
			}
		}
	}
	if (UEvsInventorySubsystem* Inventory = GameInstance->GetSubsystem<UEvsInventorySubsystem>())
	{
		Inventory->AddGold(Type->GoldReward);
		// 落とし物：種類に落とす品があれば、確率で手に入る。持ち物がいっぱい（同じ品が 99 個）なら受け取れず、品は消える（箱と違い、敵の落とし物は後で取りに行けない）。
		const float Chance = DropChance >= 0.f ? DropChance : EvsDrop::Chance;
		const FEvsItemDef* DropDef = (Master && !Type->DropItemId.IsNone()) ? Master->Get().FindItem(Type->DropItemId) : nullptr;
		const bool bKeyItem = DropDef && DropDef->Kind == EEvsItemKind::KeyItem;	// 貴重品は 1 個まで（持っていれば落とさない）
		const EvsDrop::EOutcome Drop = EvsDrop::Decide(Type->DropItemId, DropSeed, TotalKills, Chance, Inventory->GetState(), bKeyItem);
		if (Drop == EvsDrop::EOutcome::Received || Drop == EvsDrop::EOutcome::Full)
		{
			const FString DropName = DropDef ? DropDef->Name : Type->DropItemId.ToString();
			if (Drop == EvsDrop::EOutcome::Received && Inventory->AddItem(Type->DropItemId, 1))
			{
				if (Notice)
				{
					Notice->Post(FString::Printf(TEXT("%s を手に入れた"), *DropName));
				}
			}
			else if (Notice)
			{
				Notice->Post(FString::Printf(TEXT("持ち物がいっぱいで、%s を受け取れなかった（同じ品は %d 個まで）"), *DropName, EvsInventory::MaxStack));
			}
		}
	}
	if (UEvsQuestSubsystem* Quest = GameInstance->GetSubsystem<UEvsQuestSubsystem>())
	{
		Quest->NotifyKill(Type->Id);
	}
	if (Audio)
	{
		Audio->RequestCueAt(TEXT("EnemyDown"), Death.Location);
	}
}

void UEvsBattleSubsystem::RespawnLeader()
{
	LeaderDownTime = -1.0;
	UWorld* World = GetWorld();
	UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	if (!Units)
	{
		return;
	}
	const int32 LeaderUnitId = Units->GetLeaderUnitId();
	float Hp = 0.f;
	float MaxHp = 0.f;
	if (Units->GetUnitHealth(LeaderUnitId, Hp, MaxHp))
	{
		Units->SetUnitHealth(LeaderUnitId, MaxHp);
	}
	if (AActor* Leader = Units->GetLeaderActor())
	{
		Leader->SetActorLocation(RespawnLocation + FVector(0.0, 0.0, Units->GetLeaderFeetOffsetCm() + 20.0), false, nullptr, ETeleportType::TeleportPhysics);
	}
	if (UGameInstance* GameInstance = World->GetGameInstance())
	{
		if (UEvsNoticeSubsystem* Notice = GameInstance->GetSubsystem<UEvsNoticeSubsystem>())
		{
			Notice->Post(TEXT("出発点へ戻った"));
		}
	}
}

void UEvsBattleSubsystem::SetPaused(bool bPaused)
{
	if (UWorld* World = GetWorld())
	{
		UGameplayStatics::SetGamePaused(World, bPaused);
	}
}

bool UEvsBattleSubsystem::IsPaused() const
{
	const UWorld* World = GetWorld();
	return World && World->IsPaused();
}

bool UEvsBattleSubsystem::UsePotionOnLeader(FName ItemId, FString& OutMessage)
{
	UEvsUnitSubsystem* Units = GetWorld() ? GetWorld()->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	if (!Units || Units->GetLeaderUnitId() == 0)
	{
		OutMessage = TEXT("主人公がいません");
		return false;
	}
	return UseHealItemOnUnits(ItemId, { Units->GetLeaderUnitId() }, OutMessage);
}

bool UEvsBattleSubsystem::UseHealItemOnUnits(FName ItemId, const TArray<int32>& UnitIds, FString& OutMessage)
{
	UWorld* World = GetWorld();
	UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
	UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	if (!GameInstance || !Units)
	{
		OutMessage = TEXT("いまは使えません");
		return false;
	}
	const UEvsMasterDataSubsystem* Master = GameInstance->GetSubsystem<UEvsMasterDataSubsystem>();
	UEvsInventorySubsystem* Inventory = GameInstance->GetSubsystem<UEvsInventorySubsystem>();
	const FEvsItemDef* Item = Master ? Master->Get().FindItem(ItemId) : nullptr;
	if (!Item || Item->Kind != EEvsItemKind::Consumable || (Item->HealAmount <= 0.f && Item->MpRestore <= 0.f && Item->CurePoison <= 0))
	{
		OutMessage = TEXT("回復に使える品物ではありません");
		return false;
	}
	if (!Inventory || Inventory->GetCount(ItemId) <= 0)
	{
		OutMessage = FString::Printf(TEXT("%s を持っていません"), *Item->Name);
		return false;
	}
	TArray<int32> Needs;
	for (const int32 UnitId : UnitIds)
	{
		float Hp = 0.f;
		float MaxHp = 0.f;
		float Mp = 0.f;
		float MaxMp = 0.f;
		const bool bAlive = Units->GetUnitHealth(UnitId, Hp, MaxHp) && Hp > 0.f;
		const bool bNeedsHp = Item->HealAmount > 0.f && Hp < MaxHp;
		const bool bNeedsMp = Item->MpRestore > 0.f && Units->GetUnitMp(UnitId, Mp, MaxMp) && Mp < MaxMp;	// クコの水は MP を持つ人だけ
		const bool bNeedsCure = Item->CurePoison > 0 && Units->GetUnitPoisonLevel(UnitId) > 0;	// どくけし は毒の人だけ（DEC-209）
		if (bAlive && (bNeedsHp || bNeedsMp || bNeedsCure))
		{
			Needs.Add(UnitId);
		}
	}
	if (Needs.Num() == 0)
	{
		OutMessage = TEXT("回復が要る人がいません（倒れている人には効きません）");
		return false;
	}
	// 先に品物を減らし、減らせたときだけ回復する（品物が減らずに回復することを防ぐ）。
	if (!Inventory->RemoveItem(ItemId, 1))
	{
		OutMessage = FString::Printf(TEXT("%s を使えませんでした"), *Item->Name);
		return false;
	}
	TArray<FString> PoisonEased;	// どくけしで軽くなった毒のお知らせ（DEC-228）
	for (const int32 UnitId : Needs)
	{
		float Hp = 0.f;
		float MaxHp = 0.f;
		Units->GetUnitHealth(UnitId, Hp, MaxHp);
		if (Item->HealAmount > 0.f)
		{
			Units->SetUnitHealth(UnitId, FMath::Min(MaxHp, Hp + Item->HealAmount));
		}
		float Mp = 0.f;
		float MaxMp = 0.f;
		if (Item->MpRestore > 0.f && Units->GetUnitMp(UnitId, Mp, MaxMp))
		{
			Units->SetUnitMp(UnitId, Mp + Item->MpRestore);
		}
		if (Item->CurePoison > 0)
		{
			// 原作どおり、軽い毒は 1 回で治り、重い毒は何回か使う（1 回で重さを CurePoison 段下げる）。
			const FString BeforeName = Units->GetUnitPoisonName(UnitId);
			Units->CureUnitPoison(UnitId, Item->CurePoison);
			const FString AfterName = Units->GetUnitPoisonName(UnitId);
			if (!BeforeName.IsEmpty() && !AfterName.IsEmpty() && BeforeName != AfterName)
			{
				PoisonEased.AddUnique(FString::Printf(TEXT("%sが %sに なった"), *BeforeName, *AfterName));
			}
		}
	}
	OutMessage = FString::Printf(TEXT("%s を使った（%d 人が回復）"), *Item->Name, Needs.Num());
	if (PoisonEased.Num() > 0)
	{
		OutMessage += FString::Printf(TEXT("　%s"), *FString::Join(PoisonEased, TEXT("、")));
	}
	return true;
}
