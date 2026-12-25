// ゲームモード：宿・店・ギルド・まきもの・維持費・記録。
#include "EvsGameFrameworkInternal.h"

using namespace EvsGameInternal;

void AEvsGameMode::HealAllAllies()
{
	UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	if (!Units)
	{
		return;
	}
	TArray<int32> UnitIds;
	CompanionUnitByPerson.GenerateValueArray(UnitIds);
	for (TActorIterator<AEvsPlayerCharacter> It(GetWorld()); It; ++It)
	{
		UnitIds.Add(It->GetUnitId());
	}
	for (const int32 UnitId : UnitIds)
	{
		float Hp = 0.f;
		float MaxHp = 0.f;
		if (UnitId != 0 && Units->GetUnitHealth(UnitId, Hp, MaxHp))
		{
			Units->SetUnitHealth(UnitId, MaxHp);
		}
		float Mp = 0.f;
		float MaxMp = 0.f;
		if (UnitId != 0 && Units->GetUnitMp(UnitId, Mp, MaxMp))
		{
			Units->SetUnitMp(UnitId, MaxMp);	// 宿では MP も回復する（原作どおり。DEC-177）
		}
		if (UnitId != 0)
		{
			Units->CureUnitPoison(UnitId, TNumericLimits<int32>::Max());	// 宿では毒もすべて治る（DEC-209）
		}
	}
}

int32 AEvsGameMode::HealAlliesAtSpring()
{
	UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	if (!Units)
	{
		return 0;
	}
	TArray<int32> UnitIds;
	CompanionUnitByPerson.GenerateValueArray(UnitIds);
	for (TActorIterator<AEvsPlayerCharacter> It(GetWorld()); It; ++It)
	{
		UnitIds.Add(It->GetUnitId());
	}
	// 体力だけを写して、純粋な決まりで全快させ、体力だけを書き戻す（MP と毒は触らない）。
	TArray<int32> Ids;
	TArray<EvsSpring::FVitals> Party;
	for (const int32 UnitId : UnitIds)
	{
		EvsSpring::FVitals Vitals;
		if (UnitId != 0 && Units->GetUnitHealth(UnitId, Vitals.Hp, Vitals.MaxHp))
		{
			Ids.Add(UnitId);
			Party.Add(Vitals);
		}
	}
	const int32 Healed = EvsSpring::Apply(Party);
	for (int32 Index = 0; Index < Ids.Num(); ++Index)
	{
		Units->SetUnitHealth(Ids[Index], Party[Index].Hp);
	}
	return Healed;
}

namespace
{
	// 施設の並びのうち、名簿にいない先頭の人。いなければ 0。
	int32 FindHirable(const FEvsServiceDef& Service, const TArray<FEvsPersonDef>& People, const FEvsPartyRoster& Roster)
	{
		const int32* Found = Service.People.FindByPredicate([&People, &Roster](int32 Id)
		{
			return !EvsParty::Find(Roster, Id) && People.ContainsByPredicate([Id](const FEvsPersonDef& P) { return P.PersonId == Id; });
		});
		return Found ? *Found : 0;
	}
}

bool AEvsGameMode::HireMercenary(const FEvsServiceDef& Def, int32 PersonId, int32 Tier, FString& OutMessage)
{
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	const FEvsPersonDef* Person = Master ? Master->Get().People.FindByPredicate([PersonId](const FEvsPersonDef& P) { return P.PersonId == PersonId; }) : nullptr;
	if (!Person || !Inventory || !Party)
	{
		OutMessage = TEXT("いまは使えません");
		return false;
	}
	FEvsPartyRoster Roster = Party->GetRoster();
	FEvsInventoryState Items = Inventory->GetState();
	FString Error;
	if (!EvsServices::Hire(Roster, Items, *Person, Master->Get().Growth, Tier, Error))
	{
		OutMessage = Def.Name + TEXT("：") + Error;
		return false;
	}
	Party->SetRoster(Roster);
	Inventory->SetState(Items);
	SpawnMissingCompanions();
	const FEvsMercRankDef* TierDef = EvsGrowth::RankDef(Master->Get().Growth, Tier);
	OutMessage = FString::Printf(TEXT("%s：%s を %s の段（%d）で雇った"), *Def.Name, *Person->Name, TierDef ? *TierDef->Name : TEXT(""), TierDef ? TierDef->HirePrice : 0);
	return true;
}

void AEvsGameMode::DescribeTavernHire(FString& OutHeader, TArray<FString>& OutRows) const
{
	OutHeader.Reset();
	OutRows.Reset();
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	const FEvsPersonDef* Person = Master ? Master->Get().People.FindByPredicate([this](const FEvsPersonDef& P) { return P.PersonId == TavernPerson; }) : nullptr;
	if (!Person || !Inventory)
	{
		return;
	}
	OutHeader = Person->Name;
	if (!Person->HireLine.IsEmpty())
	{
		// 窓の上の文は自動で折り返さないので、文の切れ目で改行する。
		FString Line = Person->HireLine;
		Line.ReplaceInline(TEXT("。"), TEXT("。\n"));
		Line.RemoveFromEnd(TEXT("\n"));
		OutHeader += FString::Printf(TEXT("\n「%s」"), *Line);
	}
	OutHeader += FString::Printf(TEXT("\nしょじきん %d G"), Inventory->GetState().Gold);
	for (const int32 Rank : EvsGrowth::HireRanks(Master->Get().Growth))
	{
		if (const FEvsMercRankDef* Tier = EvsGrowth::RankDef(Master->Get().Growth, Rank))
		{
			OutRows.Add(FString::Printf(TEXT("%s\t%d\tG\t1 日\t%d\tG"), *Tier->Name, Tier->HirePrice, EvsServices::UpkeepFor(Rank)));
		}
	}
}

bool AEvsGameMode::OpenHireWindow(const FEvsServiceDef& Def, int32 PersonId, FString& OutMessage)
{
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
	const UEvsBattleSubsystem* Battle = GetWorld()->GetSubsystem<UEvsBattleSubsystem>();
	if (!Master || !Flow || bFlying || (Battle && Battle->IsInBattle()) || !Flow->OpenTavernHire(EvsGrowth::HireRanks(Master->Get().Growth).Num()))
	{
		OutMessage = Def.Name + TEXT("：いまは使えません");
		return false;
	}
	TavernService = Def.Id;
	TavernPerson = PersonId;
	OutMessage.Reset();
	return true;
}

bool AEvsGameMode::TalkToHire(FName ServiceId, int32 PersonId, FString& OutMessage)
{
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	const FEvsServiceDef* Def = Master ? Master->Get().Scenario.Services.FindByPredicate([ServiceId](const FEvsServiceDef& S) { return S.Id == ServiceId; }) : nullptr;
	if (!Def || !Party || !Def->People.Contains(PersonId) || EvsParty::Find(Party->GetRoster(), PersonId))
	{
		OutMessage = TEXT("いまは話せません");
		return false;
	}
	return OpenHireWindow(*Def, PersonId, OutMessage);
}

bool AEvsGameMode::ConfirmTavernHire(FString& OutMessage)
{
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
	const FEvsServiceDef* Def = Master ? Master->Get().Scenario.Services.FindByPredicate([this](const FEvsServiceDef& S) { return S.Id == TavernService && (S.Kind == EEvsServiceKind::TavernHire || S.Kind == EEvsServiceKind::Recruiter); }) : nullptr;
	const TArray<int32> Ranks = Master ? EvsGrowth::HireRanks(Master->Get().Growth) : TArray<int32>();
	if (!Flow || !Def || !Def->People.Contains(TavernPerson) || !Ranks.IsValidIndex(Flow->GetState().GuildCursor))
	{
		OutMessage = TEXT("いまは使えません");
		return false;
	}
	if (!HireMercenary(*Def, TavernPerson, Ranks[Flow->GetState().GuildCursor], OutMessage))
	{
		return false;	// お金が足りないときは、ほかの段を選べるように開いたままにする【仮】
	}
	Flow->CloseGuildMenu();
	TavernService = NAME_None;
	TavernPerson = 0;
	return true;
}

bool AEvsGameMode::UseService(FName ServiceId, FString& OutMessage)
{
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	const FEvsServiceDef* Def = Master ? Master->Get().Scenario.Services.FindByPredicate([ServiceId](const FEvsServiceDef& Service) { return Service.Id == ServiceId; }) : nullptr;
	if (!Def || !Inventory || !Party)
	{
		OutMessage = TEXT("いまは使えません");
		return false;
	}
	// 写しの上で決まりを通し、成り立ったときだけ書き戻す。
	FEvsInventoryState Items = Inventory->GetState();
	FString Error;
	switch (Def->Kind)
	{
	case EEvsServiceKind::Shop:
	{
		// 原作の店と同じく、品と値段の一覧を開く（DEC-181）。買うのは一覧で選んで Enter。
		UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
		if (GetShopItems(Def->Id).Num() == 0 || !Flow || !Flow->OpenShop(Def->Id))
		{
			OutMessage = Def->Name + TEXT("：いまは売る物がありません");
			return false;
		}
		OutMessage = Def->Name + TEXT("：なにを かいますか？");
		return true;
	}
	case EEvsServiceKind::Inn:
	{
		UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
		if (Flow && Flow->IsFading())
		{
			return false;	// もう泊まっている（二重に払わない）
		}
		const int32 Fee = EvsServices::InnFee(Party->GetRoster(), Def->Price);
		if (!EvsServices::PayInn(Items, Fee, Error))
		{
			OutMessage = Def->Name + TEXT("：") + Error;
			return false;
		}
		Inventory->SetState(Items);
		HealAllAllies();
		// 原作どおり、宿では戦闘不能の仲間は戻らない（マジックギルドで生き返らせる。DEC-174）。
		const int32 Down = EvsParty::CountByState(Party->GetRoster(), EEvsMemberState::Down);
		OutMessage = FString::Printf(TEXT("%s：%d 払って泊まった。朝になり、全員が回復した%s"), *Def->Name, Fee,
			Down > 0 ? *FString::Printf(TEXT("（戦闘不能の仲間 %d 人はマジックギルドで生き返らせる）"), Down) : TEXT(""));
		// サイナスの王のお触れがその町に伝わったあとは、宿の主人が声をかける。宿代は変えない（DEC-363・433）。
		const UEvsProgressSubsystem* InnProgress = GetGameSubsystem<UEvsProgressSubsystem>(this);
		TArray<FName> InnMarks;
		if (InnProgress)
		{
			InnProgress->GetFlags(InnMarks);
		}
		if (InnProgress && EvsRumor::HasReachedService(Master->Get().Rumors, FName(TEXT("story.folk_sinas_decree")), Def->Id, InnMarks, InnProgress->DayIndex))
		{
			OutMessage += TEXT("。宿の主人「お触れの若者だね」");
		}
		if (UEvsAudioSubsystem* Audio = GetGameSubsystem<UEvsAudioSubsystem>(this))
		{
			Audio->RequestCue(TEXT("Inn"));
		}
		// 泊まると次の朝になる（利用者の決定 2026-12-06）。日が変われば傭兵の維持費も払う（DEC-177）。自動の記録は、朝の時刻で残す。
		auto Sleep = [WeakThis = TWeakObjectPtr<AEvsGameMode>(this)]()
		{
			if (AEvsGameMode* This = WeakThis.Get())
			{
				if (UEvsWorldTimeSubsystem* Time = This->GetWorld()->GetSubsystem<UEvsWorldTimeSubsystem>())
				{
					Time->SleepUntilMorning();
				}
				// 宿で戻る強敵（DEC-397(6)）。記録より先に印を消す（あとだと、読んだときに倒れたままになる）。
				const UEvsMasterDataSubsystem* FoeMaster = GetGameSubsystem<UEvsMasterDataSubsystem>(This);
				UEvsProgressSubsystem* FoeProgress = GetGameSubsystem<UEvsProgressSubsystem>(This);
				if (FoeMaster && FoeProgress)
				{
					for (const FEvsDungeonFoeDef& Foe : FoeMaster->Get().DungeonFoes.Foes)
					{
						if (Foe.ReturnAtInn)
						{
							FoeProgress->ClearFlag(EvsDungeonFoe::DownFlag(Foe.Id));
						}
					}
				}
				This->AutoSave(TEXT("宿に泊まった"));
			}
		};
		Flow ? static_cast<void>(Flow->FadeThen(Sleep)) : Sleep();
		return true;
	}
	case EEvsServiceKind::Spring:
	{
		// いずみ（DEC-229 の (11)）：お金は要らない。体力だけが全快し、毒と MP は戻らない。
		const int32 Healed = HealAlliesAtSpring();
		OutMessage = Healed > 0 ? FString::Printf(TEXT("%s：同行している %d 人の体力が全快した（毒と MP は戻らない）"), *Def->Name, Healed)
			: FString::Printf(TEXT("%s：体力を戻す人はいない"), *Def->Name);
		return Healed > 0;
	}
	case EEvsServiceKind::CharmPriest:
	{
		// 札の神官（DEC-298）：札が無いときだけ 1 枚くれる。お金は要らない。
		FName Given;
		if (!EvsCharm::Grant(Items, Master->Get().Items, Given, Error))
		{
			OutMessage = Def->Name + TEXT("：") + Error;
			return false;
		}
		Inventory->SetState(Items);
		const FEvsItemDef* Charm = Master->Get().FindItem(Given);
		OutMessage = FString::Printf(TEXT("%s：%s を 1 まい もらった"), *Def->Name, Charm ? *Charm->Name : *Given.ToString());
		return true;
	}
	case EEvsServiceKind::Fortune:
	{
		// 酒場の占い師（DEC-371(2)）：何度でも占える。占っても、進み具合は変わらない。
		const UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
		const FEvsChapterDef* Chapter = Progress ? EvsChapter::Find(Master->Get().Chapters, Progress->ChapterId) : nullptr;
		if (!Chapter)
		{
			OutMessage = TEXT("いまは使えません");
			return false;
		}
		if (!EvsInventory::SpendGold(Items, Def->Price))
		{
			OutMessage = FString::Printf(TEXT("%s：お金が足りません（占いは %d G）"), *Def->Name, Def->Price);
			return false;
		}
		const FString Name = Def->Name;
		Inventory->SetState(Items);
		ShowScene(EvsChapter::FortuneLines(*Chapter, Progress->ChapterStep, [Progress](FName Flag) { return Progress->HasFlag(Flag); }, GetFortunePlaceTownName(*Chapter, Progress->ChapterStep)));
		OutMessage = Name + TEXT("：占ってもらった");
		return true;
	}
	case EEvsServiceKind::Pier:
	{
		UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
		const UEvsBattleSubsystem* Battle = GetWorld()->GetSubsystem<UEvsBattleSubsystem>();
		if (!Flow || bFlying || (Battle && Battle->IsInBattle()))
		{
			OutMessage = Def->Name + TEXT("：いまは使えません");
			return false;
		}
		if (!EvsShip::CanBoard(Items, Error))
		{
			OutMessage = Def->Name + TEXT("：") + Error;
			return false;
		}
		const int32 Count = EvsShip::Destinations(Master->Get().Scenario.Services, Def->Id).Num();
		if (Count == 0)
		{
			OutMessage = Def->Name + TEXT("：行ける港が無い");
			return false;
		}
		if (!Flow->OpenShipChoice(Count))
		{
			OutMessage = Def->Name + TEXT("：いまは使えません");
			return false;
		}
		ShipFromPier = Def->Id;
		OutMessage = TEXT("せいなるふね：どの町へ いきますか？");
		return true;
	}
	case EEvsServiceKind::SoulVault:
	{
		UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
		// 魂の保管所：まず「なにを しますか？」（きろくする・ふえにきろくする・フライをとうろくする）を出す。
		if (!Flow || !Flow->OpenGuildMenu(Def->Id, true))
		{
			OutMessage = Def->Name + TEXT("：いまは使えません");
			return false;
		}
		OutMessage = Def->Name + TEXT("：なにを しますか？");
		return true;
	}
	case EEvsServiceKind::Guild:
	{
		// マジックギルド（DEC-190）：まず「なにを しますか？」（いきかえらせる・きろくする）を出す。勝手に生き返らせない。
		UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
		if (!Flow || !Flow->OpenGuildMenu(Def->Id))
		{
			OutMessage = Def->Name + TEXT("：いまは使えません");
			return false;
		}
		OutMessage = Def->Name + TEXT("：なにを しますか？");
		return true;
	}
	case EEvsServiceKind::Recruiter:
	{
		const int32 PersonId = FindHirable(*Def, Master->Get().People, Party->GetRoster());
		if (PersonId == 0)
		{
			OutMessage = FString::Printf(TEXT("%s：いま雇える人はいません"), *Def->Name);
			return false;
		}
		// 値段の段は、遊んでいる間に ←→ で選んでおく（原作どおり、雇うときに段を選ぶ）。
		return HireMercenary(*Def, PersonId, Party->GetRecruitTier(), OutMessage);
	}
	case EEvsServiceKind::TavernHire:
	{
		// 雇う前に台詞と値段を見せるため、雇い場と違って窓で段を選ぶ（DEC-415）。
		const int32 PersonId = FindHirable(*Def, Master->Get().People, Party->GetRoster());
		if (PersonId == 0)
		{
			OutMessage = Def->Name + TEXT("：いま雇える人はいません");
			return false;
		}
		return OpenHireWindow(*Def, PersonId, OutMessage);
	}
	default:
		OutMessage = TEXT("いまは使えません");
		return false;
	}
}

bool AEvsGameMode::LearnScroll(FName ItemId, int32 PersonId, FString& OutMessage)
{
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const FEvsItemDef* Item = Master ? Master->Get().FindItem(ItemId) : nullptr;
	if (!Party || !Inventory || !Item)
	{
		OutMessage = TEXT("使えません：仕組みがそろっていません");
		return false;
	}
	FEvsPartyRoster Roster = Party->GetRoster();
	FEvsInventoryState Items = Inventory->GetState();
	FEvsPartyMember* Member = EvsParty::Find(Roster, PersonId);
	if (!Member)
	{
		OutMessage = TEXT("覚えさせる人がいません");
		return false;
	}
	if (!EvsScroll::Learn(*Member, Items, Master->Get().UnitTypes, Master->Get().Spells, *Item, OutMessage))
	{
		return false;	// 断ったときは名簿も持ち物も書き換えない
	}
	Party->SetRoster(Roster);
	Inventory->SetState(Items);
	return true;
}

FString AEvsGameMode::GetFortunePlaceTownName(const FEvsChapterDef& Chapter, int32 Step) const
{
	FVector2D TownM = FVector2D::ZeroVector;
	const bool bHasTown = GetChapterTownCenterM(Chapter, TownM);
	FVector2D PlaceM;
	if (Chapter.Steps.IsValidIndex(Step) && Chapter.Steps[Step].RadiusM > 0.0 && TravelTowns.Num() > 0 && EvsChapter::PlaceWorldM(Chapter.Steps[Step], TownM, bHasTown, PlaceM))
	{
		// 町の外の場所は、いちばん近い町の名で言う。
		const EvsTravel::FTownSite* Best = &TravelTowns[0];
		for (const EvsTravel::FTownSite& Town : TravelTowns)
		{
			if (FVector2D::DistSquared(Town.Center, PlaceM) < FVector2D::DistSquared(Best->Center, PlaceM))
			{
				Best = &Town;
			}
		}
		const int32 Inside = EvsTravel::FindTownAt(PlaceM, TravelTowns);
		return GetTownName(TravelTowns.IsValidIndex(Inside) ? TravelTowns[Inside].Id : Best->Id);
	}
	if (Chapter.Steps.IsValidIndex(Step) && !Chapter.Steps[Step].Town.IsEmpty())
	{
		return GetTownName(FName(*Chapter.Steps[Step].Town));
	}
	return bHasTown ? GetTownName(FName(*Chapter.Town)) : FString();
}

bool AEvsGameMode::DismissMercenary(int32 PersonId, FString& OutMessage)
{
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const UEvsBattleSubsystem* Battle = GetWorld()->GetSubsystem<UEvsBattleSubsystem>();
	if (!Party || !Inventory || !Master)
	{
		OutMessage = TEXT("いまは使えません");
		return false;
	}
	if (Battle && Battle->IsInBattle())
	{
		OutMessage = TEXT("戦闘中は わかれられない");	// 【仮】
		return false;
	}
	FEvsPartyRoster Roster = Party->GetRoster();
	FEvsInventoryState Items = Inventory->GetState();
	const FEvsPartyMember* Member = EvsParty::Find(Roster, PersonId);
	const FString Name = Member ? Member->Name : FString();
	if (!EvsServices::Dismiss(Roster, Items, Master->Get().Items, PersonId, OutMessage))
	{
		return false;
	}
	Party->SetRoster(Roster);
	Inventory->SetState(Items);
	int32 UnitId = 0;
	if (CompanionUnitByPerson.RemoveAndCopyValue(PersonId, UnitId))
	{
		if (UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>())
		{
			Units->DespawnUnit(UnitId);
		}
	}
	SyncPartyOrders();
	OutMessage = FString::Printf(TEXT("%s に ひまを だした"), *Name);	// 【仮】
	return true;
}

int32 AEvsGameMode::PayMercenaryUpkeep()
{
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	if (!Party || !Inventory)
	{
		return 0;
	}
	FEvsPartyRoster Roster = Party->GetRoster();
	FEvsInventoryState Items = Inventory->GetState();
	int32 Paid = 0;
	const TArray<TPair<int32, FString>> Dismissed = EvsServices::PayUpkeep(Roster, Items, Paid);
	if (Paid == 0 && Dismissed.Num() == 0)
	{
		return 0;	// 傭兵がいない
	}
	Party->SetRoster(Roster);
	Inventory->SetState(Items);
	TArray<FString> Names;
	for (const TPair<int32, FString>& Gone : Dismissed)
	{
		if (const int32* UnitId = CompanionUnitByPerson.Find(Gone.Key))
		{
			if (Units)
			{
				Units->DespawnUnit(*UnitId);
			}
			CompanionUnitByPerson.Remove(Gone.Key);
		}
		Names.Add(Gone.Value);
	}
	SyncPartyOrders();	// 去った傭兵への号令を、人物の側の表からも消す（仕様書 06.03.03）
	if (UEvsNoticeSubsystem* Notice = GetGameSubsystem<UEvsNoticeSubsystem>(this))
	{
		Notice->Post(Dismissed.Num() > 0
			? FString::Printf(TEXT("傭兵の維持費 %d を払った。お金が足りず %s が去った"), Paid, *FString::Join(Names, TEXT("・")))
			: FString::Printf(TEXT("傭兵の維持費 %d を払った"), Paid));
	}
	return Dismissed.Num();
}

bool AEvsGameMode::SaveToSlotIndex(int32 Index, FString& OutMessage)
{
	UEvsSaveSubsystem* Save = GetGameSubsystem<UEvsSaveSubsystem>(this);
	const FString Slot = UEvsSaveSubsystem::SlotName(Index);
	if (IsMeetingForCheck())
	{
		OutMessage = TEXT("記録できませんでした：敵を確かめる起動では 記録できない");	// 遊んでいる記録を上書きしないため
		return false;
	}
	if (bTrialSession)
	{
		OutMessage = TEXT("記録できませんでした：イベントの試しの場では 記録できない");	// 遊んでいる記録を上書きしないため
		return false;
	}
	if (!Save || Slot.IsEmpty())
	{
		OutMessage = TEXT("記録できませんでした：枠がありません");
		return false;
	}
	// 暗転の途中なら、送るはずの時刻を先に送る（送る前の時刻で残さない）。
	if (UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>())
	{
		Flow->RunPendingSwitch();
	}
	// 飛んでいる間は記録しない（空中の位置を残すと、読み込んだときに空中から始まる。DEC-340）。
	if (bFlying)
	{
		OutMessage = TEXT("記録できませんでした：飛んでいる間は 記録できない");
		return false;
	}
	// 主人公の足元。主人公のアクターがいない（自動試験）なら、主人公の人物の位置。
	FVector Location = FVector::ZeroVector;
	if (const UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>())
	{
		Location = Units->GetLeaderLocation();
	}
	for (TActorIterator<AEvsPlayerCharacter> It(GetWorld()); It; ++It)
	{
		Location = It->GetFeetLocation();
	}
	SyncPoisonToRoster();	// 仲間の毒の重さを、記録の前に名簿へ写す（DEC-209）
	FString Error;
	if (!Save->SaveToSlot(Slot, Location, Error))
	{
		OutMessage = FString::Printf(TEXT("記録できませんでした：%s"), *Error);
		return false;
	}
	OutMessage = Index == EvsSave::AutoSlotIndex ? FString(TEXT("自動で記録しました")) : FString::Printf(TEXT("%d に記録しました"), Index + 1);
	return true;
}

bool AEvsGameMode::AutoSave(const TCHAR* Reason)
{
	if (bTrialSession)
	{
		return false;	// イベントの試しの場では、自動の記録もしない（お知らせも出さない）
	}
	FString Message;
	const bool bSaved = SaveToSlotIndex(EvsSave::AutoSlotIndex, Message);
	if (UEvsNoticeSubsystem* Notice = GetGameSubsystem<UEvsNoticeSubsystem>(this))
	{
		Notice->Post(FString::Printf(TEXT("%s（%s）"), *Message, Reason));
	}
	return bSaved;
}

FVector AEvsGameMode::ResolveLoadedLocation(const FVector& SavedCm, FString& OutHow) const
{
	const UEvsGroundSubsystem* Ground = GetWorld() ? GetWorld()->GetSubsystem<UEvsGroundSubsystem>() : nullptr;
	const bool bTerrain = Ground && Ground->HasTerrain();
	const FVector2D PosM = FVector2D(SavedCm) * 0.01;
	auto OnGround = [&](const FVector2D& P) { return FVector(P.X * 100.0, P.Y * 100.0, bTerrain ? Ground->GetGroundZ(P.X * 100.0, P.Y * 100.0) : SavedCm.Z); };
	if (IsPositionOpen(PosM, false, &SavedCm.Z, nullptr))
	{
		// ダンジョンの床は地形の高さと別なので、触らない。
		const bool bInDungeon = LevelDungeons.ContainsByPredicate([&PosM](const FEvsWorldDungeon& D)
		{
			const FVector2D Off = PosM - EvsDungeon::BoundsCenterM(D.Layout);
			const FVector2D Half = EvsDungeon::BoundsHalfSizeM(D.Layout);
			return FMath::Abs(Off.X) <= Half.X && FMath::Abs(Off.Y) <= Half.Y;
		});
		const FVector Snapped = OnGround(PosM);
		const bool bKeep = bInDungeon || FMath::Abs(Snapped.Z - SavedCm.Z) <= EvsSave::GroundSnapCm;
		OutHow = bKeep ? TEXT("kept") : TEXT("snapped");
		return bKeep ? SavedCm : Snapped;
	}
	bool bFound = false;
	const FVector2D Near = EvsTravel::FindLandingSpotM(PosM, EvsSave::RelocateRadiusM, [this](const FVector2D& P) { return IsPositionOpen(P, false, nullptr, nullptr); }, bFound);
	if (bFound)
	{
		OutHow = TEXT("nearby");
		return OnGround(Near);
	}
	// 「最後に記録した町」は、笛への記録（保存に入る印）。無ければ始めの町【仮】。
	TArray<FName> Flags;
	if (const UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this))
	{
		Progress->GetFlags(Flags);
	}
	const FName Recorded = EvsTravel::FluteTown(Flags);
	const FName TownId = !Recorded.IsNone() ? Recorded : bHasStartTown ? StartTownId : NAME_None;
	const EvsTravel::FTownSite* Town = TownId.IsNone() ? nullptr : TravelTowns.FindByPredicate([TownId](const EvsTravel::FTownSite& T) { return T.Id == TownId; });
	if (Town)
	{
		OutHow = TEXT("town");
		return OnGround(GetLandingM(*Town));
	}
	OutHow = TEXT("failed");
	UE_LOG(LogEvsGame, Warning, TEXT("記録の位置（%s）は入れない所ですが、移す先の町が分かりません。そのまま使います"), *SavedCm.ToCompactString());
	return SavedCm;
}

bool AEvsGameMode::LoadFromSlotIndex(int32 Index, FString& OutMessage)
{
	UEvsSaveSubsystem* Save = GetGameSubsystem<UEvsSaveSubsystem>(this);
	const FString Slot = UEvsSaveSubsystem::SlotName(Index);
	if (!Save || Slot.IsEmpty())
	{
		OutMessage = TEXT("読み込めませんでした：枠がありません");
		return false;
	}
	// 飛んでいる間は読み込まない（飛ぶ処理が、読み込んだ位置を上書きしてしまう。DEC-340）。
	if (bFlying)
	{
		OutMessage = TEXT("読み込めませんでした：飛んでいる間は 読み込めない");
		return false;
	}
	FString Error;
	FVector Location;
	if (!Save->LoadFromSlot(Slot, Location, Error))
	{
		OutMessage = FString::Printf(TEXT("読み込めませんでした：%s"), *Error);
		return false;
	}
	bMouthLastKnown = false;	// 読み込んだ場所が口の中でも、歩いて入ったことにしない
	FString How;
	const FVector SavedLocation = Location;
	ApplyChapterWorldChanges();	// 崩した山の道の上で記録したとき、閉じたままの山とみなして別の所へ移さない
	Location = ResolveLoadedLocation(SavedLocation, How);
	if (Location != SavedLocation)
	{
		UE_LOG(LogEvsGame, Display, TEXT("記録の位置を直しました（%s）：%s → %s"), *How, *SavedLocation.ToCompactString(), *Location.ToCompactString());
	}
	for (TActorIterator<AEvsPlayerCharacter> It(GetWorld()); It; ++It)
	{
		It->SetActorLocation(Location + FVector(0.0, 0.0, It->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 20.0), false, nullptr, ETeleportType::TeleportPhysics);
	}
	if (UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>(); Units && !Units->GetLeaderActor())
	{
		Units->SetLeaderLocation(Location);	// 主人公のアクターのいない自動試験
	}
	if (UEvsWorldTimeSubsystem* Time = GetWorld()->GetSubsystem<UEvsWorldTimeSubsystem>())
	{
		Time->OnWorldStateReplaced();	// 天候の固定は保存しないので、読み込みで解く
	}
	RegisterBehaviors();	// 保存した行動プログラムを登録し直す
	// 済んだ手順で加わるはずの人が名簿にいなければ足す（足すだけで、外さない。古い記録の 10 人はそのまま）。
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	if (const UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this); Progress && Master)
	{
		auto HasFlag = [Progress](FName Flag) { return Progress->HasFlag(Flag); };
		TArray<int32> Joiners;
		EvsChapter::CollectJoiners(Master->Get().Chapters, Progress->ChapterId, Progress->ChapterStep, HasFlag, Joiners);
		AddPeopleToRoster(Joiners);
		// 済んだ手順で渡すはずの品も、渡した印が無ければ足す（この仕組みができる前の記録）。
		TArray<FName> Gifts;
		EvsChapter::CollectGifts(Master->Get().Chapters, Progress->ChapterId, Progress->ChapterStep, HasFlag, Gifts);
		GiveChapterItems(Gifts, FString(), false);
	}
	RebuildUnitsFromState();
	// 護衛で連れていた人は、置かれた場所へ戻す（連れている間なら、次の確かめで主人公の後ろへ移る）。
	for (AEvsTalker* Talker : Talkers)
	{
		if (Talker)
		{
			Talker->ResetToHome();
		}
	}
	if (UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>(); Units && !Units->GetLeaderActor())
	{
		Units->SetLeaderLocation(Location);	// 出し直しは始めの場所へ戻すので、読み込んだ位置にもう一度置く（主人公のアクターのいない自動試験）
	}
	ResetDialogue();	// 会話の窓と読み返しは保存しない（DEC-291）
	// 保存の行動プログラムが読めずに使わなかったら、数だけ 1 行で知らせる（DEC-369。理由はログに出ている）。
	const UEvsBehaviorEditSubsystem* Edit = GetGameSubsystem<UEvsBehaviorEditSubsystem>(this);
	UEvsNoticeSubsystem* Notice = GetGameSubsystem<UEvsNoticeSubsystem>(this);
	if (const int32 Dropped = Edit ? Edit->GetLoadErrors().Num() : 0; Notice && Dropped > 0)
	{
		Notice->Post(FString::Printf(TEXT("読めない行動プログラムが %d 個あったので、初めの設定を使います"), Dropped));
	}
	OutMessage = Index == EvsSave::AutoSlotIndex ? FString(TEXT("自動の記録から始めます")) : FString::Printf(TEXT("%d の記録から始めます"), Index + 1);
	return true;
}

bool AEvsGameMode::ReviveAtGuild(FName GuildId, FString& OutMessage)
{
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	const FEvsServiceDef* Def = Master ? Master->Get().Scenario.Services.FindByPredicate([GuildId](const FEvsServiceDef& Service) { return Service.Id == GuildId; }) : nullptr;
	if (!Def || Def->Kind != EEvsServiceKind::Guild || !Inventory || !Party)
	{
		OutMessage = TEXT("いまは使えません");
		return false;
	}
	FEvsPartyRoster Roster = Party->GetRoster();
	FEvsInventoryState Items = Inventory->GetState();
	int32 Revived = 0;
	FString Error;
	if (!EvsServices::ReviveAtGuild(Roster, Items, Def->Price, Revived, Error))
	{
		OutMessage = Def->Name + TEXT("：") + Error;
		return false;
	}
	Party->SetRoster(Roster);
	Inventory->SetState(Items);
	SpawnMissingCompanions();
	const int32 Left = EvsParty::CountByState(Roster, EEvsMemberState::Down);
	OutMessage = FString::Printf(TEXT("%s：%d 人を生き返らせた（%d 払った）%s"), *Def->Name, Revived, Revived * Def->Price,
		Left > 0 ? *FString::Printf(TEXT("。お金が足りず %d 人は戦闘不能のまま"), Left) : TEXT(""));
	return true;
}

bool AEvsGameMode::ConfirmGuildMenu(FString& OutMessage)
{
	UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
	if (!Flow || Flow->GetState().Screen != EEvsScreen::GuildMenu)
	{
		return false;
	}
	if (Flow->GetState().GuildPane == EEvsGuildPane::ShipPort)
	{
		return ConfirmShipChoice(OutMessage);
	}
	if (Flow->GetState().GuildPane == EEvsGuildPane::TavernHire)
	{
		return ConfirmTavernHire(OutMessage);
	}
	if (Flow->GetState().GuildPane == EEvsGuildPane::MountainAsk)
	{
		return ConfirmMountainAsk(OutMessage);
	}
	if (Flow->GetState().GuildPane != EEvsGuildPane::Root)
	{
		return ConfirmTownChoice(OutMessage);	// フライの行き先・消す町の選び
	}
	if (Flow->GetState().bGuildVault)
	{
		// 魂の保管所：きろくする・ふえにきろくする・フライをとうろくする。
		const FName VaultId = Flow->GetState().GuildId;
		switch (Flow->GetState().GuildCursor)
		{
		case EvsScreenFlow::VaultFluteRow:
			return RecordFluteAtVault(VaultId, OutMessage);
		case EvsScreenFlow::VaultFlyRow:
			return RegisterFlyAtVault(VaultId, OutMessage);
		default:
			break;
		}
		Flow->CloseGuildMenu();
		if (!Flow->OpenSaveSlots(false))
		{
			OutMessage = TEXT("いまは記録できません");
			return false;
		}
		OutMessage = TEXT("どこに きろくしますか？");
		return true;
	}
	if (Flow->GetState().GuildCursor == EvsScreenFlow::GuildFluteRow)
	{
		return RecordFluteAtVault(Flow->GetState().GuildId, OutMessage);
	}
	if (Flow->GetState().GuildCursor == EvsScreenFlow::GuildFlyRow)
	{
		return RegisterFlyAtVault(Flow->GetState().GuildId, OutMessage);
	}
	if (Flow->GetState().GuildCursor == EvsScreenFlow::GuildSaveRow)
	{
		// きろくする：ギルドの選択を閉じて、記録の枠の画面へ（閉じると遊びへ戻る）。
		Flow->CloseGuildMenu();
		if (!Flow->OpenSaveSlots(false))
		{
			OutMessage = TEXT("いまは記録できません");
			return false;
		}
		OutMessage = TEXT("どこに きろくしますか？");
		return true;
	}
	// いきかえらせる：生き返らせても、続けて記録できるよう、ギルドの選択は開いたままにする。
	return ReviveAtGuild(Flow->GetState().GuildId, OutMessage);
}

bool AEvsGameMode::ConfirmSaveSlot(FString& OutMessage)
{
	UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
	if (!Flow || Flow->GetState().Screen != EEvsScreen::SaveSlots)
	{
		return false;
	}
	const int32 Index = Flow->GetState().SlotCursor;
	if (Flow->GetState().bSlotsLoad)
	{
		if (!Flow->UsesFade())
		{
			return Flow->ContinueFromSlot(Index, OutMessage);
		}
		// 暗くしてから読む。読めなければ枠の画面のまま明け、理由をお知らせに出す。
		OutMessage.Reset();
		return Flow->FadeThen([WeakThis = TWeakObjectPtr<AEvsGameMode>(this), Flow, Index]()
		{
			FString Message;
			Flow->ContinueFromSlot(Index, Message);
			UEvsNoticeSubsystem* Notice = WeakThis.IsValid() ? GetGameSubsystem<UEvsNoticeSubsystem>(WeakThis.Get()) : nullptr;
			if (Notice && !Message.IsEmpty())
			{
				Notice->Post(Message);
			}
		}, true);
	}
	const bool bSaved = SaveToSlotIndex(Index, OutMessage);
	if (bSaved)
	{
		Flow->CloseSaveSlots();
	}
	return bSaved;
}

TArray<const FEvsItemDef*> AEvsGameMode::GetShopItems(FName ServiceId) const
{
	TArray<const FEvsItemDef*> Result;
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const FEvsServiceDef* Def = Master ? Master->Get().Scenario.Services.FindByPredicate([ServiceId](const FEvsServiceDef& Service) { return Service.Id == ServiceId; }) : nullptr;
	if (!Def || Def->Kind != EEvsServiceKind::Shop)
	{
		return Result;
	}
	TArray<FName> Stock = Def->Items;
	const UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	if (!Def->AfterFlag.IsNone() && Progress && Progress->HasFlag(Def->AfterFlag))
	{
		Stock.Append(Def->AfterItems);	// 後ろに足す（買うときの番号がずれない）
	}
	for (const FName ItemId : Stock)
	{
		if (const FEvsItemDef* Item = Master->Get().Items.FindByPredicate([ItemId](const FEvsItemDef& D) { return D.Id == ItemId; }))
		{
			Result.Add(Item);
		}
	}
	return Result;
}

bool AEvsGameMode::BuyFromShop(FName ServiceId, int32 Index, FString& OutMessage)
{
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	const FEvsServiceDef* Def = Master ? Master->Get().Scenario.Services.FindByPredicate([ServiceId](const FEvsServiceDef& Service) { return Service.Id == ServiceId; }) : nullptr;
	const TArray<const FEvsItemDef*> Items = GetShopItems(ServiceId);
	if (!Def || !Inventory || !Items.IsValidIndex(Index))
	{
		OutMessage = TEXT("いまは買えません");
		return false;
	}
	FEvsInventoryState State = Inventory->GetState();
	FString Error;
	if (!EvsServices::Buy(State, *Items[Index], Error))
	{
		OutMessage = Def->Name + TEXT("：") + Error;
		return false;
	}
	Inventory->SetState(State);
	if (UEvsAudioSubsystem* Audio = GetGameSubsystem<UEvsAudioSubsystem>(this))
	{
		Audio->RequestCue(TEXT("Buy"));
	}
	OutMessage = FString::Printf(TEXT("%s：%s を %d で買った（残り %d）"), *Def->Name, *Items[Index]->Name, Items[Index]->Price, State.Gold);
	return true;
}

bool AEvsGameMode::BuyAtShopCursor(FString& OutMessage)
{
	const UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
	if (!Flow || Flow->GetState().Screen != EEvsScreen::Shop)
	{
		OutMessage = TEXT("店の一覧が開いていません");
		return false;
	}
	return BuyFromShop(Flow->GetState().ShopId, Flow->GetState().ShopCursor, OutMessage);
}

TArray<const FEvsItemDef*> AEvsGameMode::GetSellableItems() const
{
	TArray<const FEvsItemDef*> Result;
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	if (!Master || !Inventory)
	{
		return Result;
	}
	for (const FEvsItemDef& Item : Master->Get().Items)
	{
		if (Inventory->GetCount(Item.Id) > 0 && EvsServices::SellPrice(Item) > 0)
		{
			Result.Add(&Item);
		}
	}
	return Result;
}

bool AEvsGameMode::SellAtShop(FName ServiceId, int32 Index, FString& OutMessage)
{
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	const FEvsServiceDef* Def = Master ? Master->Get().Scenario.Services.FindByPredicate([ServiceId](const FEvsServiceDef& Service) { return Service.Id == ServiceId; }) : nullptr;
	const TArray<const FEvsItemDef*> Items = GetSellableItems();
	if (!Def || Def->Kind != EEvsServiceKind::Shop || !Inventory || !Items.IsValidIndex(Index))
	{
		OutMessage = TEXT("いまは売れません");
		return false;
	}
	FEvsInventoryState State = Inventory->GetState();
	FString Error;
	if (!EvsServices::Sell(State, *Items[Index], Error))
	{
		OutMessage = Def->Name + TEXT("：") + Error;
		return false;
	}
	Inventory->SetState(State);
	if (UEvsAudioSubsystem* Audio = GetGameSubsystem<UEvsAudioSubsystem>(this))
	{
		Audio->RequestCue(TEXT("Sell"));
	}
	OutMessage = FString::Printf(TEXT("%s：%s を %d で売った（所持金 %d）"), *Def->Name, *Items[Index]->Name, EvsServices::SellPrice(*Items[Index]), State.Gold);
	if (UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>())
	{
		Flow->ClampShopCursor(GetSellableItems().Num());
	}
	return true;
}

bool AEvsGameMode::ConfirmAtShopCursor(FString& OutMessage)
{
	const UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
	if (!Flow || Flow->GetState().Screen != EEvsScreen::Shop)
	{
		return false;
	}
	return Flow->GetState().bShopSelling ? SellAtShop(Flow->GetState().ShopId, Flow->GetState().ShopCursor, OutMessage) : BuyAtShopCursor(OutMessage);
}

int32 AEvsGameMode::GetShopListCount() const
{
	const UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
	if (!Flow || Flow->GetState().Screen != EEvsScreen::Shop)
	{
		return 0;
	}
	return Flow->GetState().bShopSelling ? GetSellableItems().Num() : GetShopItems(Flow->GetState().ShopId).Num();
}
