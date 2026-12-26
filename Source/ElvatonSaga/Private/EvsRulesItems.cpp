// ゲームの決まり（世界に触れない計算。宣言は EvsGameRules.h）：装備・施設・たま・札・巻物・いずみ・階級。
#include "EvsGameRules.h"
#include "Misc/ConfigCacheIni.h"
#include "Algo/StableSort.h"
#include "JsonObjectConverter.h"
#include "InputCoreTypes.h"

// ---------------- EvsEquipment ----------------

bool EvsEquipment::SlotForKind(EEvsItemKind Kind, EEvsEquipSlot& OutSlot)
{
	switch (Kind)
	{
	case EEvsItemKind::Weapon:
	case EEvsItemKind::Staff: OutSlot = EEvsEquipSlot::Weapon; return true;
	case EEvsItemKind::Bow: OutSlot = EEvsEquipSlot::Bow; return true;
	case EEvsItemKind::Shield: OutSlot = EEvsEquipSlot::Shield; return true;
	case EEvsItemKind::Armor: OutSlot = EEvsEquipSlot::Armor; return true;
	case EEvsItemKind::Helmet: OutSlot = EEvsEquipSlot::Helmet; return true;
	default: return false;	// 消耗品・貴重品・装飾品（欄が無い）
	}
}

namespace
{
	FName& SlotRef(FEvsPartyMember& Member, EEvsEquipSlot Slot)
	{
		switch (Slot)
		{
		case EEvsEquipSlot::Bow: return Member.Bow;
		case EEvsEquipSlot::Shield: return Member.Shield;
		case EEvsEquipSlot::Armor: return Member.Armor;
		case EEvsEquipSlot::Helmet: return Member.Helmet;
		case EEvsEquipSlot::Weapon:
		default: return Member.Weapon;
		}
	}

	const FEvsItemDef* FindItem(const TArray<FEvsItemDef>& Items, FName Id)
	{
		return Items.FindByPredicate([Id](const FEvsItemDef& Item) { return Item.Id == Id; });
	}
}

FName EvsEquipment::GetEquipped(const FEvsPartyMember& Member, EEvsEquipSlot Slot)
{
	return SlotRef(const_cast<FEvsPartyMember&>(Member), Slot);
}

const TCHAR* EvsEquipment::SlotName(EEvsEquipSlot Slot)
{
	switch (Slot)
	{
	case EEvsEquipSlot::Weapon: return TEXT("武器");
	case EEvsEquipSlot::Bow: return TEXT("弓");
	case EEvsEquipSlot::Shield: return TEXT("盾");
	case EEvsEquipSlot::Armor: return TEXT("鎧");
	case EEvsEquipSlot::Helmet: return TEXT("兜");
	default: return TEXT("");
	}
}

bool EvsEquipment::Equip(FEvsPartyMember& Member, FEvsInventoryState& Inventory, const FEvsItemDef& Item, FString& OutError)
{
	EEvsEquipSlot Slot;
	if (!SlotForKind(Item.Kind, Slot))
	{
		OutError = FString::Printf(TEXT("%s は装備できません"), *Item.Name);
		return false;
	}
	FName& Equipped = SlotRef(Member, Slot);
	// 外す物を持ち物へ戻せない（99 個ある）なら、何も変えない。
	if (!Equipped.IsNone() && Equipped != Item.Id && !EvsInventory::HasRoom(Inventory, Equipped, 1))
	{
		OutError = TEXT("外す物の置き場がありません（同じ品は 99 個まで）");
		return false;
	}
	if (!EvsInventory::Remove(Inventory, Item.Id, 1))
	{
		OutError = FString::Printf(TEXT("%s を持っていません"), *Item.Name);
		return false;
	}
	if (!Equipped.IsNone())
	{
		EvsInventory::Add(Inventory, Equipped, 1);
	}
	Equipped = Item.Id;
	return true;
}

bool EvsEquipment::Unequip(FEvsPartyMember& Member, FEvsInventoryState& Inventory, EEvsEquipSlot Slot)
{
	FName& Equipped = SlotRef(Member, Slot);
	if (Equipped.IsNone() || !EvsInventory::Add(Inventory, Equipped, 1))
	{
		return false;	// 付いていない、または持ち物に戻せない（99 個ある）
	}
	Equipped = NAME_None;
	return true;
}

FEvsEquipBonus EvsEquipment::Sum(const FEvsPartyMember& Member, const TArray<FEvsItemDef>& Items)
{
	FEvsEquipBonus Bonus;
	for (const FName Id : { Member.Weapon, Member.Bow, Member.Shield, Member.Armor, Member.Helmet })
	{
		if (const FEvsItemDef* Item = Id.IsNone() ? nullptr : FindItem(Items, Id))
		{
			Bonus.Defense += Item->DefenseBonus;
			Bonus.MaxHp += Item->MaxHpBonus;
			Bonus.Agility += Item->AgilityBonus;
			Bonus.bGazeProof = Bonus.bGazeProof || Item->GazeProof;
			Bonus.FireTaken *= Item->FireTakenScale;
			Bonus.IceTaken *= Item->IceTakenScale;
			Bonus.WaterTaken *= Item->WaterTakenScale;
			Bonus.AquaticScale *= Item->AquaticMultiplier;
			if (Id == Member.Bow)
			{
				Bonus.BowAttack += Item->AttackBonus;	// 弓の攻撃は遠くの攻撃だけに効く（DEC-174）
				Bonus.BowRangeM = FMath::Max(Bonus.BowRangeM, Item->RangeM);
				continue;
			}
			Bonus.Attack += Item->AttackBonus;
			if (Id == Member.Weapon)
			{
				Bonus.WeaponAttack += Item->AttackBonus;
				Bonus.bHasWeapon = true;
			}
		}
	}
	return Bonus;
}

EvsEquipment::FPreview EvsEquipment::PreviewChange(const FEvsPartyMember& Member, EEvsEquipSlot Slot, FName NextItem, const TArray<FEvsItemDef>& Items)
{
	FEvsPartyMember Copy = Member;
	SlotRef(Copy, Slot) = NextItem;
	return { Sum(Member, Items), Sum(Copy, Items) };
}

FString EvsEquipment::PreviewText(const EvsPartyView::FMemberStats& Stats, EEvsEquipSlot Slot, const FPreview& Preview)
{
	auto Line = [](const TCHAR* Name, float Base, float Now, float After)
	{
		const int32 A = FMath::RoundToInt32(Base + Now), B = FMath::RoundToInt32(Base + After);
		return FString::Printf(TEXT("%s %d → %d（%s）"), Name, A, B, A == B ? TEXT("±0") : *FString::Printf(TEXT("%+d"), B - A));
	};
	// 弓の攻撃は強さに足さない（DEC-374）ので、弓の欄では弓の攻撃だけを比べる。
	const FString Attack = Slot == EEvsEquipSlot::Bow
		? Line(TEXT("攻撃"), 0.f, Preview.Now.BowAttack, Preview.After.BowAttack)
		: Line(TEXT("攻撃"), Stats.Attack.Base, Preview.Now.Attack, Preview.After.Attack);
	return FString::Join(TArray<FString>{ Attack,
		Line(TEXT("守り"), Stats.Defense.Base, Preview.Now.Defense, Preview.After.Defense),
		Line(TEXT("最大体力"), Stats.MaxHp.Base, Preview.Now.MaxHp, Preview.After.MaxHp),
		Line(TEXT("速さ"), Stats.Agility.Base, Preview.Now.Agility, Preview.After.Agility) }, TEXT("　"));
}

const FEvsItemDef* EvsEquipment::FindBest(const FEvsInventoryState& Inventory, const TArray<FEvsItemDef>& Items, EEvsEquipSlot Slot, EEvsJob Job)
{
	const FEvsItemDef* Best = nullptr;
	float BestScore = -1.f;
	for (const FEvsItemDef& Item : Items)
	{
		EEvsEquipSlot ItemSlot;
		FString Ignored;
		if (!SlotForKind(Item.Kind, ItemSlot) || ItemSlot != Slot || EvsInventory::GetCount(Inventory, Item.Id) <= 0 || !CanEquip(Job, Item, Ignored))
		{
			continue;
		}
		const float Score = Item.AttackBonus + Item.DefenseBonus + Item.MaxHpBonus;
		if (!Best || Score > BestScore || (Score == BestScore && Item.Id.LexicalLess(Best->Id)))
		{
			Best = &Item;
			BestScore = Score;
		}
	}
	return Best;
}

// ---------------- EvsServices ----------------

bool EvsServices::Buy(FEvsInventoryState& Inventory, const FEvsItemDef& Item, FString& OutError)
{
	if (Item.Price < 0)
	{
		OutError = FString::Printf(TEXT("%s の値段が正しくありません"), *Item.Name);
		return false;
	}
	if (Inventory.Gold < Item.Price)
	{
		OutError = FString::Printf(TEXT("お金が足りません（%s は %d）"), *Item.Name, Item.Price);
		return false;
	}
	if (!EvsInventory::HasRoom(Inventory, Item.Id, 1))
	{
		OutError = FString::Printf(TEXT("%s はこれ以上持てません（同じ品は %d 個まで）"), *Item.Name, EvsInventory::MaxStack);
		return false;
	}
	EvsInventory::SpendGold(Inventory, Item.Price);
	EvsInventory::Add(Inventory, Item.Id, 1);
	return true;
}

int32 EvsServices::SellPrice(const FEvsItemDef& Item)
{
	return FMath::Max(0, Item.Price) / 2;
}

bool EvsServices::Sell(FEvsInventoryState& Inventory, const FEvsItemDef& Item, FString& OutError)
{
	const int32* Owned = Inventory.Items.Find(Item.Id);
	if (!Owned || *Owned <= 0)
	{
		OutError = FString::Printf(TEXT("%s を持っていません"), *Item.Name);
		return false;
	}
	const int32 Price = SellPrice(Item);
	if (Price <= 0)
	{
		OutError = FString::Printf(TEXT("%s は売れません"), *Item.Name);
		return false;
	}
	if (*Owned <= 1)
	{
		Inventory.Items.Remove(Item.Id);
	}
	else
	{
		Inventory.Items[Item.Id] = *Owned - 1;
	}
	Inventory.Gold += Price;
	return true;
}

int32 EvsServices::InnFee(const FEvsPartyRoster& Roster, int32 PricePerPerson)
{
	return PricePerPerson * EvsParty::CountByState(Roster, EEvsMemberState::Active);
}

bool EvsServices::PayInn(FEvsInventoryState& Inventory, int32 Price, FString& OutError)
{
	if (Price < 0 || Inventory.Gold < Price)
	{
		OutError = FString::Printf(TEXT("お金が足りません（宿は %d）"), Price);
		return false;
	}
	EvsInventory::SpendGold(Inventory, Price);
	return true;
}

bool EvsServices::Hire(FEvsPartyRoster& Roster, FEvsInventoryState& Inventory, const FEvsPersonDef& Person, const FEvsGrowthTable& Table, int32 TierRank, FString& OutError)
{
	if (Person.Protagonist || EvsParty::Find(Roster, Person.PersonId))
	{
		OutError = FString::Printf(TEXT("%s はもう仲間です"), *Person.Name);
		return false;
	}
	const FEvsMercRankDef* Tier = Table.MercRanks.FindByPredicate([TierRank](const FEvsMercRankDef& Def) { return Def.Rank == TierRank; });
	if (!Tier || Tier->HirePrice <= 0)
	{
		OutError = FString::Printf(TEXT("階級 %d は雇えません"), TierRank);
		return false;
	}
	if (Inventory.Gold < Tier->HirePrice)
	{
		OutError = FString::Printf(TEXT("お金が足りません（%s の段で雇うには %d）"), *Tier->Name, Tier->HirePrice);
		return false;
	}
	// 名簿へ加えられることを先に確かめてから、お金を払う。
	FEvsPartyRoster Next = Roster;
	if (!EvsParty::AddMember(Next, Person, OutError))
	{
		return false;
	}
	Next.Members.Last().bMercenary = true;	// 雇った人は傭兵（DEC-174）。選んだ段の階級と始めの経験値から始まる（原作どおり）
	Next.Members.Last().Rank = Tier->Rank;
	Next.Members.Last().RankExp = Tier->HireStartExp;
	EvsInventory::SpendGold(Inventory, Tier->HirePrice);
	Roster = MoveTemp(Next);
	return true;
}

bool EvsServices::ReviveAtGuild(FEvsPartyRoster& Roster, FEvsInventoryState& Inventory, int32 PricePerPerson, int32& OutRevived, FString& OutError)
{
	OutRevived = 0;
	if (PricePerPerson < 0)
	{
		OutError = TEXT("値段が正しくありません");
		return false;
	}
	if (!Roster.Members.ContainsByPredicate([](const FEvsPartyMember& M) { return !M.Protagonist && M.State == EEvsMemberState::Down; }))
	{
		OutError = TEXT("戦闘不能の仲間はいません");
		return false;
	}
	if (Inventory.Gold < PricePerPerson)
	{
		OutError = FString::Printf(TEXT("お金が足りません（1 人 %d）"), PricePerPerson);
		return false;
	}
	for (FEvsPartyMember& Member : Roster.Members)
	{
		if (!Member.Protagonist && Member.State == EEvsMemberState::Down && Inventory.Gold >= PricePerPerson)
		{
			if (PricePerPerson > 0)
			{
				EvsInventory::SpendGold(Inventory, PricePerPerson);
			}
			Member.State = EEvsMemberState::Active;
			++OutRevived;
		}
	}
	return true;
}

bool EvsShip::CanBoard(const FEvsInventoryState& Inventory, FString& OutError)
{
	if (EvsInventory::GetCount(Inventory, ShipItem) > 0)
	{
		return true;
	}
	OutError = TEXT("せいなるふねを　もっていない");
	return false;
}

TArray<FEvsServiceDef> EvsShip::Destinations(const TArray<FEvsServiceDef>& Services, FName FromPier)
{
	const FEvsServiceDef* From = Services.FindByPredicate([FromPier](const FEvsServiceDef& S) { return S.Id == FromPier && S.Kind == EEvsServiceKind::Pier; });
	TArray<FEvsServiceDef> Out;
	if (!From)
	{
		return Out;
	}
	auto KeyOf = [](const FEvsServiceDef& S) { return S.Town.IsNone() ? S.Id : S.Town; };
	TSet<FName> Seen = { KeyOf(*From) };
	for (const FEvsServiceDef& Service : Services)
	{
		if (Service.Kind == EEvsServiceKind::Pier && !Seen.Contains(KeyOf(Service)))
		{
			Seen.Add(KeyOf(Service));
			Out.Add(Service);
		}
	}
	return Out;
}

TArray<FEvsServiceDef> EvsShip::Destinations(const TArray<FEvsServiceDef>& Services, FName FromPier, TFunctionRef<bool(FName Flag)> HasFlag)
{
	return Destinations(Services, FromPier).FilterByPredicate([&HasFlag](const FEvsServiceDef& S) { return S.Pier.Flag.IsNone() || HasFlag(S.Pier.Flag); });
}

FString EvsShip::ChoiceHeader(bool bSeaFogged)
{
	const FString Header = TEXT("せいなるふね\nどの町へ いきますか？");
	return bSeaFogged ? Header + TEXT("\n沖は　きりで　でられない") : Header;
}

bool EvsServices::ValidateStock(const TArray<FEvsServiceDef>& Services, const TArray<FEvsItemDef>& Items, const TArray<FEvsPersonDef>& People, TArray<FString>& OutErrors)
{
	const int32 Before = OutErrors.Num();
	TSet<FName> ServiceIds;
	for (const FEvsServiceDef& Service : Services)
	{
		const FString Id = Service.Id.ToString();
		bool bAlready = false;
		ServiceIds.Add(Service.Id, &bAlready);
		if (Service.Id.IsNone() || bAlready)
		{
			OutErrors.Add(FString::Printf(TEXT("施設の ID が空か重複している: %s"), *Id));
		}
		switch (Service.Kind)
		{
		case EEvsServiceKind::Shop:
		{
			if (Service.Items.Num() == 0)
			{
				OutErrors.Add(FString::Printf(TEXT("店 %s に売る品が 1 つも無い"), *Id));
			}
			TSet<FName> Seen;
			for (const FName ItemId : Service.Items)
			{
				bool bTwice = false;
				Seen.Add(ItemId, &bTwice);
				if (bTwice)
				{
					OutErrors.Add(FString::Printf(TEXT("店 %s に同じ品「%s」が二度ある"), *Id, *ItemId.ToString()));
				}
				const FEvsItemDef* Item = Items.FindByPredicate([ItemId](const FEvsItemDef& D) { return D.Id == ItemId; });
				if (Item && Item->Price <= 0)
				{
					OutErrors.Add(FString::Printf(TEXT("店 %s の品「%s」の値段が 0 以下（ただで買える）"), *Id, *ItemId.ToString()));
				}
			}
			break;
		}
		case EEvsServiceKind::Inn:
		case EEvsServiceKind::Guild:
		case EEvsServiceKind::Fortune:
			if (Service.Price < 0)
			{
				OutErrors.Add(FString::Printf(TEXT("施設 %s の値段が負"), *Id));
			}
			break;
		case EEvsServiceKind::Pier:
			break;
		case EEvsServiceKind::TavernHire:
		case EEvsServiceKind::Recruiter:
		{
			if (Service.People.Num() == 0)
			{
				OutErrors.Add(FString::Printf(TEXT("雇い場 %s に雇える人が 1 人もいない"), *Id));
			}
			TSet<int32> Seen;
			for (const int32 PersonId : Service.People)
			{
				bool bTwice = false;
				Seen.Add(PersonId, &bTwice);
				if (bTwice)
				{
					OutErrors.Add(FString::Printf(TEXT("雇い場 %s に同じ人 %d が二度いる"), *Id, PersonId));
				}
				const FEvsPersonDef* Person = People.FindByPredicate([PersonId](const FEvsPersonDef& P) { return P.PersonId == PersonId; });
				if (Person && (Person->Protagonist || Person->InitiallyJoined))
				{
					OutErrors.Add(FString::Printf(TEXT("雇い場 %s の人 %d は主人公か始めから仲間で、雇えない"), *Id, PersonId));
				}
			}
			break;
		}
		default:
			break;
		}
	}
	return OutErrors.Num() == Before;
}

TArray<FEvsTalkerDef> EvsServices::HireTalkers(const TArray<FEvsServiceDef>& Services, const TArray<FEvsPersonDef>& People)
{
	TArray<FEvsTalkerDef> Out;
	for (const FEvsServiceDef& Service : Services)
	{
		const int32 Count = Service.Kind == EEvsServiceKind::Recruiter ? FMath::Min3(Service.HireSpots.Num(), Service.People.Num(), MaxHireStand) : 0;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const int32 PersonId = Service.People[Index];
			const FEvsPersonDef* Person = People.FindByPredicate([PersonId](const FEvsPersonDef& P) { return P.PersonId == PersonId; });
			if (!Person)
			{
				continue;
			}
			const FVector2D Spot = Service.HireSpots[Index];
			FEvsTalkerDef& Talker = Out.AddDefaulted_GetRef();
			Talker.Id = FName(*FString::Printf(TEXT("hire_%d"), PersonId));
			Talker.Name = Person->Name;
			Talker.NearService = Service.Id;
			Talker.Location = Spot;
			Talker.YawDeg = static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(-Spot.Y, -Spot.X)));
			Talker.HirePerson = PersonId;
		}
	}
	return Out;
}

EvsGrowth::FExpResult EvsGrowth::AwardExp(FEvsPartyRoster& Roster, int32 Exp, int32 KillerPersonId, const FEvsGrowthTable& Table)
{
	FExpResult Result;
	if (KillerPersonId > 0)
	{
		FEvsPartyMember* Killer = EvsParty::Find(Roster, KillerPersonId);
		if (Killer && Killer->bMercenary && Killer->State == EEvsMemberState::Active)
		{
			Result.MercenaryPersonId = KillerPersonId;
			Result.RankUps = AddRankExp(*Killer, Exp, Table);
			return Result;
		}
	}
	for (FEvsPartyMember& Member : Roster.Members)
	{
		if (Member.Protagonist && Member.State == EEvsMemberState::Active)
		{
			Result.HeroLevelUps = AddExp(Member, Exp, Table);
			break;
		}
	}
	return Result;
}

const FEvsMercRankDef* EvsGrowth::RankDef(const FEvsGrowthTable& Table, int32 Rank)
{
	if (Table.MercRanks.Num() == 0)
	{
		return nullptr;
	}
	return &Table.MercRanks[FMath::Clamp(Rank, 1, Table.MercRanks.Num()) - 1];
}

int32 EvsGrowth::RankForExp(const FEvsGrowthTable& Table, int32 Exp)
{
	int32 Rank = 1;
	for (const FEvsMercRankDef& Def : Table.MercRanks)
	{
		if (Def.MinExp <= Exp)
		{
			Rank = Def.Rank;
		}
	}
	return Rank;
}

int32 EvsGrowth::AddRankExp(FEvsPartyMember& Member, int32 Exp, const FEvsGrowthTable& Table)
{
	const FEvsMercRankDef* Current = RankDef(Table, Member.Rank);
	if (Exp <= 0 || !Current)
	{
		return 0;
	}
	Member.Rank = Current->Rank;
	const int64 Floor = FMath::Max<int64>(Member.RankExp, Current->MinExp);
	const int32 Total = static_cast<int32>(FMath::Min<int64>(Floor + Exp, Table.MercExpCap));
	const int32 NewRank = FMath::Max(Member.Rank, RankForExp(Table, Total));
	const int32 Ups = NewRank - Member.Rank;
	Member.Rank = NewRank;
	Member.RankExp = Total;
	return Ups;
}

FString EvsGrowth::RankName(const FEvsGrowthTable& Table, int32 Rank)
{
	const FEvsMercRankDef* Def = RankDef(Table, Rank);
	return Def ? Def->Name : FString();
}

TArray<int32> EvsGrowth::HireRanks(const FEvsGrowthTable& Table)
{
	TArray<int32> Ranks;
	for (const FEvsMercRankDef& Def : Table.MercRanks)
	{
		if (Def.HirePrice > 0)
		{
			Ranks.Add(Def.Rank);
		}
	}
	return Ranks;
}

void EvsGameplay::AddSpells(FEvsUnitSpawnParams& Params, const FEvsUnitTypeDef& Type, const TArray<FEvsSpellDef>& SpellDefs)
{
	const int32 First = Params.Spells.Num();
	AddSpells(Params, Type.Spells, SpellDefs);
	if (Type.SpellIntervalSec > 0.f)
	{
		// 種類が撃つ間隔を決めているとき（アグーラ。DEC-442）は、足した魔法の待ち時間をそれに替える。
		for (int32 Index = First; Index < Params.Spells.Num(); ++Index)
		{
			Params.Spells[Index].CooldownSec = Type.SpellIntervalSec;
		}
	}
}

void EvsGameplay::AddSpells(FEvsUnitSpawnParams& Params, const TArray<FName>& SpellIds, const TArray<FEvsSpellDef>& SpellDefs)
{
	for (const FName Id : SpellIds)
	{
		const FEvsSpellDef* Def = SpellDefs.FindByPredicate([Id](const FEvsSpellDef& D) { return D.Id == Id; });
		if (!Def || !Def->Travel.IsNone())
		{
			continue;	// 定義が無い魔法と、移動の魔法（フライ）は、戦闘の魔法の枠に入れない
		}
		FEvsSpellSlot Slot;
		Slot.Id = Def->Id;
		Slot.Power = Def->Power;
		Slot.RadiusCm = Def->RadiusM * 100.f;
		Slot.RangeCm = Def->RangeM * 100.f;
		Slot.CooldownSec = Def->CooldownSec;
		Slot.Element = Def->Element;
		Slot.Status = Def->Status;
		Slot.StatusSec = Def->StatusSec;
		Slot.StatusMagnitude = Def->StatusMagnitude;
		Slot.MpCost = Def->MpCost;
		Params.Spells.Add(Slot);
	}
}

FEvsUnitSpawnParams EvsGameplay::MakeMemberSpawnParams(const FEvsUnitTypeDef& Type, int32 TypeIndex, const FEvsPartyMember& Member, int32 BehaviorIndex, const TArray<FEvsItemDef>& Items, const TArray<FEvsSpellDef>& SpellDefs, const FEvsGrowthTable& Growth)
{
	const FEvsEquipBonus Bonus = EvsEquipment::Sum(Member, Items);
	// 傭兵の体力・強さ・守り・速さは、階級の表の値（原作）。種類の値の代わりに使い、装備の分を足す。
	FEvsUnitTypeDef Adjusted;
	const FEvsMercRankDef* Rank = Member.bMercenary ? EvsGrowth::RankDef(Growth, Member.Rank) : nullptr;
	if (Rank)
	{
		Adjusted = Type;
		Adjusted.MaxHp = Rank->Hp;
		Adjusted.Attack = Rank->Strength;
		Adjusted.Defense = Rank->Defense;
		Adjusted.Agility = Rank->Agility;
	}
	FEvsUnitSpawnParams Params = MakeSpawnParams(Rank ? Adjusted : Type, TypeIndex, Member.Level, BehaviorIndex, Bonus, 1.f);
	AddSpells(Params, EvsScroll::SpellsOf(Member, &Type), SpellDefs);	// 種類の魔法に、巻物で覚えた魔法を足す（DEC-224）
	if (Member.Protagonist)
	{
		const EvsGrowth::FHeroGrowth HeroUp = EvsGrowth::HeroGrowth(Member.Level);
		Params.MaxHp += HeroUp.MaxHp;
		Params.Attack += HeroUp.Attack;
		Params.MeleeAttack += Params.MeleeAttack > 0.f ? HeroUp.Attack : 0.f;
		Params.Defense += HeroUp.Defense;
		Params.Agility += HeroUp.Agility;
	}
	return Params;
}

FName EvsEquipment::NextChoice(const FEvsPartyMember& Member, const FEvsInventoryState& Inventory, const TArray<FEvsItemDef>& Items, EEvsEquipSlot Slot, EEvsJob Job)
{
	const FName Current = GetEquipped(Member, Slot);
	TArray<FName> Choices;
	for (const FEvsItemDef& Item : Items)
	{
		EEvsEquipSlot ItemSlot;
		FString Ignored;
		if (SlotForKind(Item.Kind, ItemSlot) && ItemSlot == Slot && (Item.Id == Current || (EvsInventory::GetCount(Inventory, Item.Id) > 0 && CanEquip(Job, Item, Ignored))))
		{
			Choices.Add(Item.Id);
		}
	}
	if (Current.IsNone())
	{
		return Choices.Num() > 0 ? Choices[0] : NAME_None;
	}
	const int32 At = Choices.Find(Current);
	return At != INDEX_NONE && At + 1 < Choices.Num() ? Choices[At + 1] : NAME_None;
}

TArray<const FEvsItemDef*> EvsInventoryView::Owned(const FEvsInventoryState& Inventory, const TArray<FEvsItemDef>& Items)
{
	TArray<const FEvsItemDef*> Out;
	for (const FEvsItemDef& Item : Items)
	{
		if (EvsInventory::GetCount(Inventory, Item.Id) > 0)
		{
			Out.Add(&Item);
		}
	}
	return Out;
}

bool EvsEquipment::CanEquip(EEvsJob Job, const FEvsItemDef& Item, FString& OutError)
{
	bool bOk = true;
	switch (Item.Kind)
	{
	case EEvsItemKind::Weapon: bOk = Job == EEvsJob::Hero || Job == EEvsJob::Commoner; break;
	case EEvsItemKind::Staff: bOk = Job == EEvsJob::Priest || Job == EEvsJob::Mage; break;
	case EEvsItemKind::Bow: bOk = Job == EEvsJob::Commoner; break;
	case EEvsItemKind::Shield:
	case EEvsItemKind::Armor:
	case EEvsItemKind::Helmet: bOk = Item.Jobs.Num() == 0 || Item.Jobs.Contains(Job); break;
	default:
		OutError = FString::Printf(TEXT("%s は装備できません"), *Item.Name);
		return false;
	}
	// 武器も、品に持てる職業が書いてあれば、それに従う（伝説の武具は主人公だけ。DEC-227）
	bOk = bOk && (Item.Jobs.Num() == 0 || Item.Jobs.Contains(Job));
	if (!bOk)
	{
		OutError = FString::Printf(TEXT("%s は %s には持てません"), *Item.Name, JobName(Job));
	}
	return bOk;
}

bool EvsEquipment::SlotUsable(EEvsJob Job, EEvsEquipSlot Slot)
{
	return Slot != EEvsEquipSlot::Bow || Job == EEvsJob::Commoner;
}

const TCHAR* EvsEquipment::JobName(EEvsJob Job)
{
	switch (Job)
	{
	case EEvsJob::Hero: return TEXT("主人公");
	case EEvsJob::Priest: return TEXT("神官");
	case EEvsJob::Mage: return TEXT("魔導師");
	default: return TEXT("一般の仲間");
	}
}

EEvsJob EvsEquipment::JobOf(const FEvsPartyMember& Member, const TArray<FEvsUnitTypeDef>& Types)
{
	const FEvsUnitTypeDef* Type = Types.FindByPredicate([&Member](const FEvsUnitTypeDef& T) { return T.Id == Member.UnitType; });
	return Type ? Type->Job : EEvsJob::Commoner;
}

int32 EvsEquipment::MigrateLegacyAccessory(FEvsPartyRoster& Roster, FEvsInventoryState& Inventory)
{
	int32 Moved = 0;
	for (FEvsPartyMember& Member : Roster.Members)
	{
		if (!Member.Accessory.IsNone() && EvsInventory::Add(Inventory, Member.Accessory, 1))
		{
			Member.Accessory = NAME_None;
			++Moved;
		}
	}
	return Moved;
}

// ---------------- EvsBall ----------------

int32 EvsBall::PickTarget(const FVector& Origin, const FVector2D& Forward, const TArray<FCandidate>& Candidates)
{
	if (Forward.IsNearlyZero())
	{
		return 0;
	}
	const FVector2D Facing = Forward.GetSafeNormal();
	const double MinCos = FMath::Cos(FMath::DegreesToRadians(static_cast<double>(HalfAngleDeg)));
	int32 BestId = 0;
	double BestDistSq = FMath::Square(static_cast<double>(RangeCm));
	for (const FCandidate& Candidate : Candidates)
	{
		const FVector2D To(Candidate.Location.X - Origin.X, Candidate.Location.Y - Origin.Y);
		const double DistSq = To.SizeSquared();
		if (Candidate.UnitId == 0 || DistSq > BestDistSq)
		{
			continue;
		}
		// 真下・真上にいるほど近い相手は、向きが決まらないので前とみなす。
		if (DistSq > 1.0 && FVector2D::DotProduct(Facing, To / FMath::Sqrt(DistSq)) < MinCos - 1e-6)
		{
			continue;
		}
		BestDistSq = DistSq;
		BestId = Candidate.UnitId;
	}
	return BestId;
}

float EvsBall::ElementMultiplierFor(const FEvsItemDef& Ball, float ResistFire, float ResistIce)
{
	switch (Ball.BallElement)
	{
	case EEvsElement::Fire: return FMath::Max(0.f, ResistFire);
	case EEvsElement::Ice: return FMath::Max(0.f, ResistIce);
	default: return 1.f;
	}
}

float EvsBall::Damage(const FEvsItemDef& Ball, float TargetDefense, bool bTargetEvil, float ElementMultiplier)
{
	// 邪悪の倍率は、守りを引く前の威力に掛ける（利用者の決定 2026-12-05。DEC-236）。守りの高い邪悪な敵にも効くように。
	// 属性の耐性の倍率も、守りを引く前の威力に掛ける（スレトのつめ＝火。DEC-305）。
	const float Power = Ball.BallDamage * (bTargetEvil ? FMath::Max(1.f, Ball.EvilMultiplier) : 1.f) * FMath::Max(0.f, ElementMultiplier);
	const float Raw = Ball.BallIgnoresDefense ? Power : Power - FMath::Max(0.f, TargetDefense) * 0.5f;
	return FMath::Max(1.f, FMath::RoundToFloat(Raw));
}

TArray<const FEvsItemDef*> EvsBall::Owned(const FEvsInventoryState& Inventory, const TArray<FEvsItemDef>& Items)
{
	TArray<const FEvsItemDef*> Result;
	for (const FEvsItemDef* Item : EvsInventoryView::Owned(Inventory, Items))
	{
		if (Item->Kind == EEvsItemKind::Ball)
		{
			Result.Add(Item);
		}
	}
	return Result;
}

FName EvsBall::ResolveSelected(FName Selected, const TArray<const FEvsItemDef*>& OwnedBalls)
{
	if (OwnedBalls.ContainsByPredicate([Selected](const FEvsItemDef* Item) { return Item->Id == Selected; }))
	{
		return Selected;
	}
	return OwnedBalls.Num() > 0 ? OwnedBalls[0]->Id : FName();
}

// ---------------- EvsCharm ----------------

bool EvsCharm::Grant(FEvsInventoryState& Inventory, const TArray<FEvsItemDef>& Items, FName& OutItem, FString& OutReason)
{
	OutItem = NAME_None;
	if (Owned(Inventory, Items).ContainsByPredicate([](const FEvsItemDef* Item) { return !Item->CharmDaily; }))
	{
		OutReason = TEXT("まもりふだは もう持っている。使ったら また来なさい");
		return false;
	}
	const FEvsItemDef* Charm = Items.FindByPredicate([](const FEvsItemDef& Item) { return IsCharm(Item) && !Item.CharmDaily; });
	if (!Charm || !EvsInventory::Add(Inventory, Charm->Id, 1))
	{
		OutReason = TEXT("いまは まもりふだを出せない");
		return false;
	}
	OutItem = Charm->Id;
	return true;
}

bool EvsCharm::IsCharm(const FEvsItemDef& Item)
{
	return Item.CharmDamage > 0.f && Item.CharmRadiusM > 0.f;
}

TArray<const FEvsItemDef*> EvsCharm::Owned(const FEvsInventoryState& Inventory, const TArray<FEvsItemDef>& Items)
{
	TArray<const FEvsItemDef*> Result;
	for (const FEvsItemDef* Item : EvsInventoryView::Owned(Inventory, Items))
	{
		if (IsCharm(*Item))
		{
			Result.Add(Item);
		}
	}
	return Result;
}

bool EvsCharm::CanUse(const FEvsItemDef& Item, int32 CountOwned, bool bHeroAlive, FString& OutError)
{
	if (!IsCharm(Item))
	{
		OutError = FString::Printf(TEXT("%s は戦いでは使えない"), *Item.Name);
		return false;
	}
	if (CountOwned <= 0)
	{
		OutError = FString::Printf(TEXT("%s が 1 枚もない（札をくれる神官に会うと出してもらえる）"), *Item.Name);
		return false;
	}
	if (!bHeroAlive)
	{
		OutError = TEXT("主人公が倒れているので使えない");
		return false;
	}
	return true;
}

float EvsCharm::Damage(const FEvsItemDef& Item)
{
	return FMath::Max(1.f, FMath::RoundToFloat(Item.CharmDamage));
}

TArray<int32> EvsCharm::PickTargets(const FVector& Origin, float RadiusM, const TArray<EvsBall::FCandidate>& Candidates)
{
	const double RadiusCm = static_cast<double>(RadiusM) * 100.0;
	TArray<TPair<double, int32>> Hits;
	if (RadiusCm <= 0.0)
	{
		return TArray<int32>();
	}
	for (const EvsBall::FCandidate& Candidate : Candidates)
	{
		const double DistSq = FVector2D::DistSquared(FVector2D(Candidate.Location.X, Candidate.Location.Y), FVector2D(Origin.X, Origin.Y));
		if (Candidate.UnitId != 0 && DistSq <= RadiusCm * RadiusCm)
		{
			Hits.Emplace(DistSq, Candidate.UnitId);
		}
	}
	Hits.Sort([](const TPair<double, int32>& A, const TPair<double, int32>& B)
	{
		return A.Key < B.Key || (A.Key == B.Key && A.Value < B.Value);
	});
	TArray<int32> Result;
	for (const TPair<double, int32>& Hit : Hits)
	{
		Result.Add(Hit.Value);
	}
	return Result;
}

namespace
{
	FString EvsCharmDayPrefix(const FEvsItemDef& Item)
	{
		return FString::Printf(TEXT("charm.day.%s."), *Item.Id.ToString());
	}
}

bool EvsCharm::UsedToday(const FEvsItemDef& Item, const TArray<FName>& Flags, int32 DayIndex)
{
	return Item.CharmDaily && Flags.Contains(FName(*(EvsCharmDayPrefix(Item) + FString::FromInt(DayIndex))));
}

void EvsCharm::MarkUsed(const FEvsItemDef& Item, TArray<FName>& Flags, int32 DayIndex)
{
	const FString Prefix = EvsCharmDayPrefix(Item);
	Flags.RemoveAll([&Prefix](const FName& Flag) { return Flag.ToString().StartsWith(Prefix); });
	Flags.Add(FName(*(Prefix + FString::FromInt(DayIndex))));
}

const FEvsItemDef* EvsCharm::PickToUse(const TArray<const FEvsItemDef*>& OwnedCharms, const TArray<FName>& Flags, int32 DayIndex)
{
	const FEvsItemDef* Plain = nullptr;
	for (const FEvsItemDef* Item : OwnedCharms)
	{
		if (Item->CharmDaily)
		{
			if (!UsedToday(*Item, Flags, DayIndex))
			{
				return Item;
			}
		}
		else if (!Plain)
		{
			Plain = Item;
		}
	}
	return Plain;
}

// ---------------- EvsSeaQuiet ----------------

bool EvsSeaQuiet::IsFlute(const FEvsItemDef& Item)
{
	return Item.SeaQuietSec > 0.f;
}

bool EvsSeaQuiet::CanUse(const FEvsItemDef& Item, int32 CountOwned, EEvsPlaceKind Place, double SeaDistanceM, FString& OutError)
{
	if (!IsFlute(Item) || CountOwned <= 0)
	{
		OutError = TEXT("その品物を 持っていない");
		return false;
	}
	if (Place != EEvsPlaceKind::Overworld)
	{
		OutError = FString::Printf(TEXT("%s：ここでは 潮風が とどかない"), *Item.Name);
		return false;
	}
	if (SeaDistanceM > Item.SeaQuietRangeM)
	{
		OutError = FString::Printf(TEXT("%s：海が 遠すぎる"), *Item.Name);
		return false;
	}
	return true;
}

float EvsSeaQuiet::NoticeScale(const FEvsItemDef& Item, double LeftSec, EEvsPlaceKind Place, double SeaDistanceM)
{
	const bool bWorks = IsFlute(Item) && LeftSec > 0.0 && Place != EEvsPlaceKind::Dungeon && SeaDistanceM <= Item.SeaQuietRangeM;
	return bWorks ? Item.SeaQuietNoticeScale : 1.f;
}

// ---------------- EvsItemCheck ----------------

void EvsItemCheck::Effects(const FEvsItemDef& Item, TArray<FString>& OutErrors)
{
	bool bTakenRange = true;
	bool bTakenPlain = true;
	for (const float Scale : { Item.FireTakenScale, Item.IceTakenScale, Item.WaterTakenScale })
	{
		bTakenRange &= Scale >= 0.f && Scale <= 1.f;
		bTakenPlain &= Scale == 1.f;
	}
	if (!bTakenRange)
	{
		OutErrors.Add(FString::Printf(TEXT("items.json: %s の受ける被害の倍率（fireTakenScale・iceTakenScale・waterTakenScale）は 0 以上 1 以下にしてください"), *Item.Id.ToString()));
	}
	if (!bTakenPlain && Item.Kind != EEvsItemKind::Armor)
	{
		OutErrors.Add(FString::Printf(TEXT("items.json: %s の受ける被害の倍率は、防具（Armor）だけに書けます"), *Item.Id.ToString()));
	}
	if (Item.AquaticMultiplier < 1.f)
	{
		OutErrors.Add(FString::Printf(TEXT("items.json: %s の水の魔物への倍率（aquaticMultiplier）は 1 以上にしてください"), *Item.Id.ToString()));
	}
	if (Item.AquaticMultiplier != 1.f && Item.Kind != EEvsItemKind::Weapon)
	{
		OutErrors.Add(FString::Printf(TEXT("items.json: %s の水の魔物への倍率は、武器（Weapon）だけに書けます"), *Item.Id.ToString()));
	}
	if (Item.CharmDaily && (Item.Kind != EEvsItemKind::KeyItem || !EvsCharm::IsCharm(Item)))
	{
		OutErrors.Add(FString::Printf(TEXT("items.json: %s の 1 日 1 回の印（charmDaily）は、大技の欄を持つ貴重品（KeyItem）だけに書けます"), *Item.Id.ToString()));
	}
	if (Item.KeepWhenOpening && Item.Kind != EEvsItemKind::KeyItem)
	{
		OutErrors.Add(FString::Printf(TEXT("items.json: %s の減らない鍵の印（keepWhenOpening）は、貴重品（KeyItem）だけに書けます"), *Item.Id.ToString()));
	}
}

const TCHAR* EvsBattleCommand::Name(EEvsBattleCommand Command)
{
	switch (Command)
	{
	case EEvsBattleCommand::Medicine: return TEXT("くすり");
	case EEvsBattleCommand::Ball: return TEXT("たま");
	case EEvsBattleCommand::Magic: return TEXT("まほう");
	case EEvsBattleCommand::Treasure: return TEXT("たから");
	case EEvsBattleCommand::Talk: return TEXT("はなす");
	case EEvsBattleCommand::Mercenary: return TEXT("ようへい");
	default: return TEXT("");
	}
}

TSet<int32> EvsBattleCommand::MercenaryStandDown(const FEvsPartyRoster& Roster, int32& OutMercenaries)
{
	TSet<int32> StandDown;
	OutMercenaries = 0;
	const FEvsPartyMember* Hero = EvsParty::FindProtagonist(Roster);
	for (const FEvsPartyMember& Member : Roster.Members)
	{
		if (Hero && Member.PersonId == Hero->PersonId)
		{
			continue;	// 主人公は人物の仕組みの外（体当たり・たまを止める）
		}
		if (Member.bMercenary)
		{
			OutMercenaries += Member.State == EEvsMemberState::Active ? 1 : 0;
		}
		else
		{
			StandDown.Add(Member.PersonId);
		}
	}
	return StandDown;
}

FString EvsBattleCommand::PickTalkLine(const FEvsBattleTalkFile& Talk, float Roll, const FString& SpeakerName)
{
	if (!SpeakerName.IsEmpty())
	{
		for (const FEvsTalkSpecial& Special : Talk.Special)
		{
			if (Special.Speaker == SpeakerName && !Special.Line.IsEmpty())
			{
				return Special.Line;
			}
		}
	}
	if (Talk.Common.Num() == 0)
	{
		return FString();
	}
	const int32 Index = FMath::Clamp(FMath::FloorToInt(Roll * Talk.Common.Num()), 0, Talk.Common.Num() - 1);
	return Talk.Common[Index];
}

int32 EvsServices::UpkeepFor(int32 Rank)
{
	return 10 + 5 * (FMath::Clamp(Rank, 1, EvsGrowth::MaxRank) - 1);	// 【暫定】仮の値
}

TArray<TPair<int32, FString>> EvsServices::PayUpkeep(FEvsPartyRoster& Roster, FEvsInventoryState& Inventory, int32& OutPaid)
{
	TArray<TPair<int32, FString>> Dismissed;
	auto Total = [&Roster]()
	{
		int64 Sum = 0;
		for (const FEvsPartyMember& M : Roster.Members)
		{
			Sum += M.bMercenary ? UpkeepFor(M.Rank) : 0;
		}
		return Sum;
	};
	while (Total() > Inventory.Gold)
	{
		int32 Pick = INDEX_NONE;
		for (int32 I = 0; I < Roster.Members.Num(); ++I)
		{
			if (Roster.Members[I].bMercenary && (Pick == INDEX_NONE || Roster.Members[I].Rank >= Roster.Members[Pick].Rank))
			{
				Pick = I;
			}
		}
		if (Pick == INDEX_NONE)
		{
			break;
		}
		Dismissed.Add({ Roster.Members[Pick].PersonId, Roster.Members[Pick].Name });
		Roster.Members.RemoveAt(Pick);
	}
	OutPaid = static_cast<int32>(Total());
	if (OutPaid > 0)
	{
		EvsInventory::SpendGold(Inventory, OutPaid);
	}
	return Dismissed;
}

bool EvsServices::Dismiss(FEvsPartyRoster& Roster, FEvsInventoryState& Inventory, const TArray<FEvsItemDef>& Items, int32 PersonId, FString& OutError)
{
	const FEvsPartyMember* Member = EvsParty::Find(Roster, PersonId);
	if (!Member || !Member->bMercenary)
	{
		OutError = Member ? FString::Printf(TEXT("%s は傭兵ではないので、わかれられません"), *Member->Name) : FString(TEXT("その人は名簿にいません"));
		return false;
	}
	FEvsInventoryState Next = Inventory;	// 1 つでも戻せなければ、何も変えない
	for (const FName ItemId : { Member->Weapon, Member->Bow, Member->Shield, Member->Armor, Member->Helmet, Member->Accessory })
	{
		if (!ItemId.IsNone() && !EvsInventory::Add(Next, ItemId, 1))
		{
			const FEvsItemDef* Item = Items.FindByPredicate([ItemId](const FEvsItemDef& D) { return D.Id == ItemId; });
			OutError = FString::Printf(TEXT("持ち物がいっぱいで、%s を戻せません"), Item ? *Item->Name : *ItemId.ToString());
			return false;
		}
	}
	Inventory = Next;
	Roster.Members.RemoveAll([PersonId](const FEvsPartyMember& M) { return M.PersonId == PersonId; });
	return true;
}

// ---------------- 主人公の体当たり（DEC-201） ----------------

bool EvsBump::IsBumping(const FVector2D& HeroPos, const FVector2D& MoveDir, const FVector2D& EnemyPos)
{
	const FVector2D ToEnemy = EnemyPos - HeroPos;
	if (MoveDir.IsNearlyZero() || ToEnemy.SizeSquared() > FMath::Square(ReachCm))
	{
		return false;
	}
	// 重なっている（中心がほぼ同じ）ときは、どちらへ歩いていても触れている。
	if (ToEnemy.SizeSquared() < 1.0)
	{
		return true;
	}
	return FVector2D::DotProduct(MoveDir.GetSafeNormal(), ToEnemy.GetSafeNormal()) >= FacingCos;
}

int32 EvsBump::PickVariant(int32 Previous, uint32 Roll, int32 Count)
{
	if (Count <= 1)
	{
		return 0;
	}
	if (Previous < 0 || Previous >= Count)
	{
		return static_cast<int32>(Roll % static_cast<uint32>(Count));
	}
	// 前の番号を除いた Count-1 個から選ぶ。
	const int32 Pick = static_cast<int32>(Roll % static_cast<uint32>(Count - 1));
	return Pick >= Previous ? Pick + 1 : Pick;
}

// ---------------- EvsSpring ----------------

int32 EvsSpring::Apply(TArray<FVitals>& Party)
{
	int32 Healed = 0;
	for (FVitals& Member : Party)
	{
		// 戦闘不能（体力 0 以下）は戻らない。MP と毒には触れない。
		if (Member.Hp > 0.f && Member.Hp < Member.MaxHp)
		{
			Member.Hp = Member.MaxHp;
			++Healed;
		}
	}
	return Healed;
}

// ---------------- EvsScroll ----------------

bool EvsScroll::IsScroll(const FEvsItemDef& Item)
{
	return !Item.LearnSpell.IsNone();
}

TArray<FName> EvsScroll::SpellsOf(const FEvsPartyMember& Member, const FEvsUnitTypeDef* Type)
{
	TArray<FName> Out;
	if (Type)
	{
		for (const FName Id : Type->Spells)
		{
			Out.AddUnique(Id);
		}
	}
	for (const FName Id : Member.LearnedSpells)
	{
		Out.AddUnique(Id);
	}
	return Out;
}

bool EvsScroll::CanLearn(const FEvsPartyMember& Member, const TArray<FEvsUnitTypeDef>& Types, const FEvsItemDef& Item, FString& OutError)
{
	if (!IsScroll(Item))
	{
		OutError = FString::Printf(TEXT("%s は魔法を覚える品物ではありません"), *Item.Name);
		return false;
	}
	const FEvsUnitTypeDef* Type = Types.FindByPredicate([&Member](const FEvsUnitTypeDef& T) { return T.Id == Member.UnitType; });
	if (!Type)
	{
		OutError = FString::Printf(TEXT("%s の種類が分かりません"), *Member.Name);
		return false;
	}
	if (Item.Jobs.Num() > 0 && !Item.Jobs.Contains(Type->Job))
	{
		OutError = FString::Printf(TEXT("%s（%s）は、%s では魔法を覚えられません"), *Member.Name, EvsEquipment::JobName(Type->Job), *Item.Name);
		return false;
	}
	const TArray<FName> Have = SpellsOf(Member, Type);
	if (Have.Contains(Item.LearnSpell))
	{
		OutError = FString::Printf(TEXT("%s は、もうその魔法を覚えています"), *Member.Name);
		return false;
	}
	if (Have.Num() >= MaxSpells)
	{
		OutError = FString::Printf(TEXT("%s は、もう魔法を %d つ覚えていて、これ以上は覚えられません"), *Member.Name, MaxSpells);
		return false;
	}
	return true;
}

bool EvsScroll::Learn(FEvsPartyMember& Member, FEvsInventoryState& Inventory, const TArray<FEvsUnitTypeDef>& Types, const TArray<FEvsSpellDef>& Spells, const FEvsItemDef& Item, FString& OutMessage)
{
	if (!CanLearn(Member, Types, Item, OutMessage))
	{
		return false;
	}
	// 先に巻物を減らせるか確かめる（減らせないのに覚えることを防ぐ）。
	if (!EvsInventory::Remove(Inventory, Item.Id, 1))
	{
		OutMessage = FString::Printf(TEXT("%s を持っていません"), *Item.Name);
		return false;
	}
	Member.LearnedSpells.Add(Item.LearnSpell);
	const FEvsSpellDef* Def = Spells.FindByPredicate([&Item](const FEvsSpellDef& S) { return S.Id == Item.LearnSpell; });
	OutMessage = FString::Printf(TEXT("%s は「%s」を覚えた"), *Member.Name, Def ? *Def->Name : *Item.LearnSpell.ToString());
	return true;
}
