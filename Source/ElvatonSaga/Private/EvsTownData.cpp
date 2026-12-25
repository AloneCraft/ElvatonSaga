#include "EvsTownData.h"

namespace
{
	const TCHAR* const KnownFacilities[] = {
		TEXT("Inn"), TEXT("ItemShop"), TEXT("WeaponShop"), TEXT("SoulVault"), TEXT("Guild"), TEXT("Recruiter"),
		TEXT("Tavern"), TEXT("Clinic"), TEXT("SmallTemple"), TEXT("Spring"), TEXT("CharmPriest"), TEXT("Pier") };

	bool IsKnownFacility(const FString& Facility)
	{
		for (const TCHAR* Known : KnownFacilities)
		{
			if (Facility == Known)
			{
				return true;
			}
		}
		return false;
	}

	// まだ出せない施設（酒場・療養所・小さな神殿）。
	bool IsNotBuilt(const FString& Facility)
	{
		return Facility == TEXT("Tavern") || Facility == TEXT("Clinic") || Facility == TEXT("SmallTemple");
	}

	FString Squash(const FString& Text)
	{
		FString Out = Text;
		Out.ReplaceInline(TEXT(" "), TEXT(""));
		Out.ReplaceInline(TEXT("　"), TEXT(""));
		return Out;
	}

	void CheckStock(const FEvsTownFacilityDef& Town, const TCHAR* StockName, const TArray<FName>& Stock, bool bHasFacility, const TArray<FEvsItemDef>& Items, TArray<FString>& OutErrors)
	{
		if (!bHasFacility)
		{
			if (Stock.Num() > 0)
			{
				OutErrors.Add(FString::Printf(TEXT("町「%s」（札 %d）は、その施設が無いのに %s があります"), *Town.Name, Town.Tag, StockName));
			}
			return;
		}
		if (Stock.Num() == 0)
		{
			OutErrors.Add(FString::Printf(TEXT("町「%s」（札 %d）の %s が空です"), *Town.Name, Town.Tag, StockName));
		}
		TSet<FName> Seen;
		for (const FName ItemId : Stock)
		{
			bool bTwice = false;
			Seen.Add(ItemId, &bTwice);
			if (bTwice)
			{
				OutErrors.Add(FString::Printf(TEXT("町「%s」の %s に同じ品「%s」が二度あります"), *Town.Name, StockName, *ItemId.ToString()));
			}
			const FEvsItemDef* Item = Items.FindByPredicate([ItemId](const FEvsItemDef& D) { return D.Id == ItemId; });
			if (!Item)
			{
				OutErrors.Add(FString::Printf(TEXT("町「%s」の %s の品「%s」が items.json にありません"), *Town.Name, StockName, *ItemId.ToString()));
			}
			else if (Item->Price <= 0)
			{
				OutErrors.Add(FString::Printf(TEXT("町「%s」の %s の品「%s」の値段が 0 以下です（ただで買えてしまう）"), *Town.Name, StockName, *ItemId.ToString()));
			}
		}
	}

	FEvsServiceDef MakeService(int32 Tag, const TCHAR* Suffix, const FString& Name, EEvsServiceKind Kind, FName TownId)
	{
		FEvsServiceDef Def;
		Def.Id = FName(*FString::Printf(TEXT("town%d_%s"), Tag, Suffix));
		Def.Name = Name;
		Def.Kind = Kind;
		Def.Town = TownId;
		Def.AtTown = true;
		return Def;
	}
}

bool EvsTownData::NameMatches(const FEvsTownFacilityDef& Town, const FString& WorldTownName)
{
	const FString World = Squash(WorldTownName);
	return !World.IsEmpty() && World == Squash(Town.Name);
}

bool EvsTownData::Validate(const FEvsTownFile& File, const TArray<FEvsItemDef>& Items, const TArray<FEvsPersonDef>& People, TArray<FString>& OutErrors)
{
	const int32 Before = OutErrors.Num();
	if (File.GuildRevivePrice < 0)
	{
		OutErrors.Add(TEXT("guildRevivePrice（マジックギルドの生き返らせの値段）は 0 以上にしてください"));
	}
	TSet<int32> Tags;
	TSet<FString> Names;
	TSet<int32> Hirable;
	for (const FEvsTownFacilityDef& Town : File.Towns)
	{
		bool bTagTwice = false;
		Tags.Add(Town.Tag, &bTagTwice);
		if (Town.Tag <= 0 || bTagTwice)
		{
			OutErrors.Add(FString::Printf(TEXT("町「%s」の札の番号 %d が 0 以下か、重なっています"), *Town.Name, Town.Tag));
		}
		bool bNameTwice = false;
		Names.Add(Squash(Town.Name), &bNameTwice);
		if (Town.Name.IsEmpty() || bNameTwice)
		{
			OutErrors.Add(FString::Printf(TEXT("札 %d の町の名前「%s」が空か、重なっています"), Town.Tag, *Town.Name));
		}
		if (Town.InnPrice < 0)
		{
			OutErrors.Add(FString::Printf(TEXT("町「%s」の宿代 %d が負です"), *Town.Name, Town.InnPrice));
		}
		TSet<FString> Seen;
		for (const FString& Facility : Town.Facilities)
		{
			bool bTwice = false;
			Seen.Add(Facility, &bTwice);
			if (!IsKnownFacility(Facility) || bTwice)
			{
				OutErrors.Add(FString::Printf(TEXT("町「%s」の施設「%s」が知らない名前か、二度あります"), *Town.Name, *Facility));
			}
		}
		CheckStock(Town, TEXT("itemShop（道具屋の品）"), Town.ItemShop, Seen.Contains(TEXT("ItemShop")), Items, OutErrors);
		CheckStock(Town, TEXT("weaponShop（武器屋の品）"), Town.WeaponShop, Seen.Contains(TEXT("WeaponShop")), Items, OutErrors);
		CheckStock(Town, TEXT("guildShop（ギルドの売店の品）"), Town.GuildShop, Seen.Contains(TEXT("Guild")) && Town.GuildShop.Num() > 0, Items, OutErrors);
		if (Seen.Contains(TEXT("Pier")) == Town.Pier.Location.IsNearlyZero())
		{
			OutErrors.Add(FString::Printf(TEXT("町「%s」は、施設の Pier（桟橋）と pier の location（桟橋の場所）のどちらか片方しかありません"), *Town.Name));
		}
		if (Seen.Contains(TEXT("Recruiter")) != (Town.Recruits.Num() > 0))
		{
			OutErrors.Add(FString::Printf(TEXT("町「%s」は、雇い場と recruits（雇える人）のどちらか片方しかありません"), *Town.Name));
		}
		for (const int32 PersonId : Town.Recruits)
		{
			bool bTwice = false;
			Hirable.Add(PersonId, &bTwice);
			if (bTwice)
			{
				OutErrors.Add(FString::Printf(TEXT("人物 %d が複数の雇い場にいます（町「%s」）。傭兵は雇い場で分けます"), PersonId, *Town.Name));
			}
			const FEvsPersonDef* Person = People.FindByPredicate([PersonId](const FEvsPersonDef& P) { return P.PersonId == PersonId; });
			if (!Person)
			{
				OutErrors.Add(FString::Printf(TEXT("町「%s」の雇える人 %d が people.json にいません"), *Town.Name, PersonId));
			}
			else if (Person->Protagonist || Person->InitiallyJoined)
			{
				OutErrors.Add(FString::Printf(TEXT("町「%s」の人 %d は主人公か始めから仲間で、雇えません"), *Town.Name, PersonId));
			}
		}
	}
	TSet<FString> FarIds;
	for (const FEvsPierDef& Pier : File.FarPiers)
	{
		bool bTwice = false;
		FarIds.Add(Pier.World + TEXT(":") + Pier.Id.ToString(), &bTwice);
		if (Pier.Id.IsNone() || Pier.Name.IsEmpty() || Pier.World.IsEmpty() || bTwice)
		{
			OutErrors.Add(FString::Printf(TEXT("farPiers の桟橋「%s」（%s）は、id・name・world のどれかが空か、同じ世界に同じ id が二度あります"), *Pier.Id.ToString(), *Pier.Name));
		}
		if (!Pier.Flag.IsNone() && !Pier.Flag.ToString().StartsWith(TEXT("story.")))
		{
			OutErrors.Add(FString::Printf(TEXT("farPiers の桟橋「%s」の flag「%s」は story. で始めてください"), *Pier.Id.ToString(), *Pier.Flag.ToString()));
		}
	}
	return OutErrors.Num() == Before;
}

EvsTownData::FBuildResult EvsTownData::Build(const FEvsTownFile& File, const TArray<FTownRef>& WorldTowns, FName StartTownId, const TArray<FEvsServiceDef>& ScenarioServices)
{
	FBuildResult Result;
	TSet<int32> Claimed;	// 照合済みの世界の町（並びの番号）
	TSet<FName> MatchedWorldIds;

	for (const FEvsTownFacilityDef& Town : File.Towns)
	{
		// 名前が同じ町を探す。「札 N」は、まだ町に名前を付けていない世界のしるしなので、それでは照合しない
		// （名前を付ける前のレベルでは、仮の場面の施設のまま。2026-12-07：札で照合すると、作り直す前の W1 のレベルで店が入れ替わり、遊びの試験が仮の店を見失った）。
		int32 Found = INDEX_NONE;
		for (int32 Index = 0; Index < WorldTowns.Num(); ++Index)
		{
			if (!Claimed.Contains(Index) && NameMatches(Town, WorldTowns[Index].Name))
			{
				Found = Index;
				break;
			}
		}
		if (Found == INDEX_NONE)
		{
			++Result.SkippedTowns;
			Result.Warnings.Add(FString::Printf(TEXT("町のデータ「%s」（札 %d）に合う町が世界にありません。この町の施設は出しません"), *Town.Name, Town.Tag));
			continue;
		}
		Claimed.Add(Found);
		++Result.MatchedTowns;
		const FTownRef& World = WorldTowns[Found];
		MatchedWorldIds.Add(World.Id);

		// 出す施設の並び。宿（AtDoors の町では店と保管所も）は扉の外へ、残りは広場の中心のまわりに等間隔で置く。
		TArray<FEvsServiceDef> Made;
		auto Has = [&Town](const TCHAR* Facility) { return Town.Facilities.Contains(Facility); };
		if (Has(TEXT("Inn")))
		{
			FEvsServiceDef Inn = MakeService(Town.Tag, TEXT("inn"), FString::Printf(TEXT("%sの宿"), *Town.Name), EEvsServiceKind::Inn, World.Id);
			Inn.Price = Town.InnPrice;
			Made.Add(Inn);
		}
		if (Has(TEXT("ItemShop")))
		{
			FEvsServiceDef Shop = MakeService(Town.Tag, TEXT("item"), FString::Printf(TEXT("%sの道具屋"), *Town.Name), EEvsServiceKind::Shop, World.Id);
			Shop.Items = Town.ItemShop;
			Made.Add(Shop);
		}
		if (Has(TEXT("WeaponShop")))
		{
			FEvsServiceDef Shop = MakeService(Town.Tag, TEXT("weapon"), FString::Printf(TEXT("%sの武器屋"), *Town.Name), EEvsServiceKind::Shop, World.Id);
			Shop.Items = Town.WeaponShop;
			Made.Add(Shop);
		}
		if (Has(TEXT("Guild")))
		{
			FEvsServiceDef Guild = MakeService(Town.Tag, TEXT("guild"), FString::Printf(TEXT("%sのマジックギルド"), *Town.Name), EEvsServiceKind::Guild, World.Id);
			Guild.Price = File.GuildRevivePrice;
			Made.Add(Guild);
			if (Town.GuildShop.Num() > 0)
			{
				FEvsServiceDef Stall = MakeService(Town.Tag, TEXT("guildshop"), FString::Printf(TEXT("%sのギルドの売店"), *Town.Name), EEvsServiceKind::Shop, World.Id);
				Stall.Items = Town.GuildShop;
				Made.Add(Stall);
			}
		}
		if (Has(TEXT("SoulVault")))
		{
			Made.Add(MakeService(Town.Tag, TEXT("vault"), FString::Printf(TEXT("%sのたましいのほかんじょ"), *Town.Name), EEvsServiceKind::SoulVault, World.Id));
		}
		if (Has(TEXT("Recruiter")))
		{
			FEvsServiceDef Recruit = MakeService(Town.Tag, TEXT("recruit"), FString::Printf(TEXT("%sの雇い場"), *Town.Name), EEvsServiceKind::Recruiter, World.Id);
			Recruit.People = Town.Recruits;
			Made.Add(Recruit);
		}
		if (Has(TEXT("Spring")))
		{
			// 町の中のいずみ（原作の命の泉。DEC-298）。
			Made.Add(MakeService(Town.Tag, TEXT("spring"), FString::Printf(TEXT("%sのいずみ"), *Town.Name), EEvsServiceKind::Spring, World.Id));
		}
		if (Has(TEXT("CharmPriest")))
		{
			Made.Add(MakeService(Town.Tag, TEXT("charm"), FString::Printf(TEXT("%sの神殿の神官"), *Town.Name), EEvsServiceKind::CharmPriest, World.Id));
		}
		for (const FString& Facility : Town.Facilities)
		{
			Result.NotBuiltFacilities += IsNotBuilt(Facility) ? 1 : 0;
		}

		// 建物の扉の外へ置く施設なら、その扉。無ければ nullptr（広場のまわりに置く）。
		const int32 ItemAt = Town.Facilities.IndexOfByKey(FString(TEXT("ItemShop")));
		const int32 WeaponAt = Town.Facilities.IndexOfByKey(FString(TEXT("WeaponShop")));
		auto DoorOf = [&Town, &World, ItemAt, WeaponAt](const FEvsServiceDef& Def) -> const FVector2D*
		{
			auto At = [](const TArray<FVector2D>& Doors, int32 Index) { return Doors.IsValidIndex(Index) ? &Doors[Index] : nullptr; };
			if (Def.Kind == EEvsServiceKind::Inn)
			{
				return At(World.InnDoorsM, 0);
			}
			if (!Town.AtDoors)
			{
				return nullptr;
			}
			const FString Id = Def.Id.ToString();
			if (Id.EndsWith(TEXT("_item")))
			{
				return At(World.ShopDoorsM, WeaponAt != INDEX_NONE && WeaponAt < ItemAt ? 1 : 0);
			}
			if (Id.EndsWith(TEXT("_weapon")))
			{
				return At(World.ShopDoorsM, ItemAt != INDEX_NONE && ItemAt < WeaponAt ? 1 : 0);
			}
			return Def.Kind == EEvsServiceKind::SoulVault ? At(World.HallDoorsM, 0) : nullptr;
		};

		constexpr double RingRadiusM = 10.0;
		int32 RingIndex = 0;
		int32 RingCount = 0;
		for (const FEvsServiceDef& Def : Made)
		{
			RingCount += DoorOf(Def) ? 0 : 1;
		}
		for (FEvsServiceDef& Def : Made)
		{
			if (const FVector2D* Door = DoorOf(Def))
			{
				Def.Location = *Door - World.PlazaM;
			}
			else
			{
				const double Angle = (2.0 * PI * RingIndex / FMath::Max(1, RingCount)) + 0.5;
				Def.Location = FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * RingRadiusM;
				++RingIndex;
			}
			Result.Services.Add(Def);
		}
		if (Has(TEXT("Pier")))
		{
			// 桟橋は水ぎわにあるので、広場のまわりの輪に数えない（ほかの施設の並びも変えない）。
			FEvsServiceDef Pier = MakeService(Town.Tag, TEXT("pier"), FString::Printf(TEXT("%sの桟橋"), *Town.Name), EEvsServiceKind::Pier, World.Id);
			Pier.Location = Town.Pier.Location;
			Pier.Pier = Town.Pier;
			Result.Services.Add(Pier);
		}
	}

	Result.bUseTownData = Result.MatchedTowns > 0;
	if (!Result.bUseTownData)
	{
		Result.Services = ScenarioServices;
		// 1 つも合わない世界は、町のデータの世界（W1）とは別の世界（試験の小さな世界・T1 など）。町ごとの警告は役に立たないので出さず、
		// どちらを使ったかの知らせ（Summary）の 1 行にまとめる。一部だけ合わない世界では、合わない町ごとに警告を出す（上）。
		Result.Warnings.Reset();
		Result.Summary = FString::Printf(TEXT("施設は仮の場面のもの（%d 個）を使います（町のデータ %d 町のうち、世界の町と合ったものが無い）"), Result.Services.Num(), File.Towns.Num());
		return Result;
	}

	// 始めの町に町のデータが無ければ、仮の場面の「始めの町に置く施設」（魂の保管所・ギルド）だけ残す（始めの町に何も出ないのを避ける）。
	if (!MatchedWorldIds.Contains(StartTownId))
	{
		for (const FEvsServiceDef& Scenario : ScenarioServices)
		{
			if (Scenario.AtStartTown)
			{
				Result.Services.Add(Scenario);
				Result.bKeptStartPlaceholders = true;
			}
		}
		Result.Warnings.Add(FString::Printf(TEXT("始めの町（%s）に町のデータが合いません。仮の場面の、始めの町に置く施設だけ残します"), *StartTownId.ToString()));
	}
	Result.Summary = FString::Printf(TEXT("施設は町のデータ（towns.json）を使います：合った町 %d・飛ばした町 %d・出した施設 %d 個・まだ出せない施設 %d 個%s。仮の場面の施設は使いません"),
		Result.MatchedTowns, Result.SkippedTowns, Result.Services.Num(), Result.NotBuiltFacilities,
		Result.bKeptStartPlaceholders ? TEXT("（始めの町の仮の施設だけ残した）") : TEXT(""));
	return Result;
}

TArray<FEvsServiceDef> EvsTownData::FarPierServices(const FEvsTownFile& File, const FString& WorldId)
{
	TArray<FEvsServiceDef> Out;
	for (const FEvsPierDef& Pier : File.FarPiers)
	{
		if (Pier.World != WorldId)
		{
			continue;
		}
		FEvsServiceDef Def;
		Def.Id = Pier.Id;
		Def.Name = Pier.Name + TEXT("の桟橋");
		Def.Kind = EEvsServiceKind::Pier;
		Def.Location = Pier.Location;
		Def.AtWorld = true;
		Def.Pier = Pier;
		Out.Add(Def);
	}
	return Out;
}
