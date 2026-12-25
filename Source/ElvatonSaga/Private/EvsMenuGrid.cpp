#include "EvsMenuGrid.h"
#include "EvsBattleSubsystem.h"
#include "EvsGameFramework.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsGridSubsystem.h"
#include "EvsScreenFlowSubsystem.h"
#include "EvsUnitSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"

namespace EvsMenuGrid
{
	const FName Party(TEXT("party"));
	const FName Equip(TEXT("equip"));
	const FName Items(TEXT("items"));

	namespace
	{
		const TCHAR* KindName(EEvsItemKind Kind)
		{
			switch (Kind)
			{
			case EEvsItemKind::Weapon: return TEXT("剣");
			case EEvsItemKind::Armor: return TEXT("鎧");
			case EEvsItemKind::Accessory: return TEXT("装飾品");
			case EEvsItemKind::KeyItem: return TEXT("貴重品");
			case EEvsItemKind::Staff: return TEXT("杖");
			case EEvsItemKind::Bow: return TEXT("弓");
			case EEvsItemKind::Shield: return TEXT("盾");
			case EEvsItemKind::Helmet: return TEXT("兜");
			case EEvsItemKind::Ball: return TEXT("たま");
			default: return TEXT("道具");
			}
		}

		UWorld* WorldOf(const UGameInstance* GameInstance) { return GameInstance ? GameInstance->GetWorld() : nullptr; }

		void Post(UGameInstance* GameInstance, const FString& Message)
		{
			UEvsNoticeSubsystem* Notice = GameInstance ? GameInstance->GetSubsystem<UEvsNoticeSubsystem>() : nullptr;
			if (Notice && !Message.IsEmpty())
			{
				Notice->Post(Message);
			}
		}

		void BuildParty(const UGameInstance* GameInstance, const UEvsPartySubsystem& PartyData, FModel& Out)
		{
			Out.Columns = { { TEXT("name"), TEXT("名前") }, { TEXT("mp"), TEXT("MP") }, { TEXT("level"), TEXT("Lv") }, { TEXT("squad"), TEXT("組") },
				{ TEXT("role"), TEXT("役割") }, { TEXT("order"), TEXT("行動") }, { TEXT("state"), TEXT("状態") }, { TEXT("merc"), TEXT("傭兵") } };
			UWorld* World = WorldOf(GameInstance);
			const UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
			const AEvsGameMode* GameMode = World ? World->GetAuthGameMode<AEvsGameMode>() : nullptr;
			const UEvsMasterDataSubsystem* Master = GameInstance->GetSubsystem<UEvsMasterDataSubsystem>();
			const EEvsPartyOrder Global = Units ? Units->GetPartyOrder() : EEvsPartyOrder::Follow;
			auto AddState = [](FString& Text, const FString& More) { Text += (Text.IsEmpty() || More.IsEmpty() ? TEXT("") : TEXT("・")) + More; };
			for (const FEvsPartyMember& Member : PartyData.GetRoster().Members)
			{
				EvsGrid::FRow& Row = Out.Rows.AddDefaulted_GetRef();
				Row.Id = Member.PersonId;
				const FString Name = EvsPartyView::DisplayName(PartyData.GetRoster(), Member);
				FString StateText = EvsParty::StateName(Member.State);
				if (Member.Protagonist)
				{
					Row.Cells = { Name, FString(), EvsGrid::FCell(FString::FromInt(Member.Level), Member.Level), FString(), FString(TEXT("主人公")), FString(), StateText, FString() };
					continue;
				}
				EvsGrid::FCell Mp;
				float Now = 0.f, Max = 0.f;
				const int32 UnitId = GameMode ? GameMode->FindCompanionUnitId(Member.PersonId) : 0;
				if (Units && UnitId != 0)
				{
					if (Units->GetUnitMp(UnitId, Now, Max))
					{
						Mp = EvsGrid::FCell(FString::Printf(TEXT("%.0f/%.0f"), Now, Max), Now);	// DEC-177
					}
					AddState(StateText, EvsStatusMark::WithSymbols(Units->GetUnitStatusText(UnitId)));	// 状態の名前（DEC-226）
					FVector At;
					if (Units->GetUnitLocation(UnitId, At) && EvsParty::IsFarFromLeader(Units->GetLeaderLocation(), At))
					{
						AddState(StateText, EvsParty::FarMark());
					}
				}
				const FString Rank = (Member.bMercenary && Master) ? EvsGrowth::RankName(Master->Get().Growth, Member.Rank) : FString();
				const FString Order = FString(EvsParty::OrderName(EvsParty::EffectiveOrder(Member, Global))) + (Member.bHasOrder ? TEXT("（個別）") : TEXT(""));
				Row.Cells = { Name, Mp, EvsGrid::FCell(FString::FromInt(Member.Level), Member.Level),
					EvsGrid::FCell(FString::Printf(TEXT("%d 組"), Member.Squad), Member.Squad), Member.Role, Order, StateText, Rank };
			}
		}

		// 表の列の番号から装備の欄。装備の列でなければ偽。
		bool SlotOfColumn(const FModel& Model, int32 Column, EEvsEquipSlot& OutSlot)
		{
			const int32 Slot = Column - 1;
			if (Model.Screen != Equip || Slot < 0 || Slot >= static_cast<int32>(EEvsEquipSlot::Count))
			{
				return false;
			}
			OutSlot = static_cast<EEvsEquipSlot>(Slot);
			return true;
		}

		void BuildEquip(const UGameInstance* GameInstance, const UEvsPartySubsystem& PartyData, FModel& Out)
		{
			const UEvsMasterDataSubsystem* Master = GameInstance->GetSubsystem<UEvsMasterDataSubsystem>();
			if (!Master)
			{
				return;
			}
			const TArray<FEvsItemDef>& Defs = Master->Get().Items;
			Out.Columns = { { TEXT("name"), TEXT("名前") } };
			for (int32 Slot = 0; Slot < static_cast<int32>(EEvsEquipSlot::Count); ++Slot)
			{
				const TCHAR* Title = EvsEquipment::SlotName(static_cast<EEvsEquipSlot>(Slot));
				Out.Columns.Add({ FName(*FString::Printf(TEXT("slot%d"), Slot)), Title });
			}
			Out.Columns.Append({ { TEXT("attack"), TEXT("攻撃") }, { TEXT("defense"), TEXT("防御") }, { TEXT("hp"), TEXT("最大体力") } });
			for (const FEvsPartyMember& Member : PartyData.GetRoster().Members)
			{
				EvsGrid::FRow& Row = Out.Rows.AddDefaulted_GetRef();
				Row.Id = Member.PersonId;
				Row.Cells.Add(Member.Name);
				const EEvsJob Job = EvsEquipment::JobOf(Member, Master->Get().UnitTypes);
				for (int32 Index = 0; Index < static_cast<int32>(EEvsEquipSlot::Count); ++Index)
				{
					const EEvsEquipSlot Slot = static_cast<EEvsEquipSlot>(Index);
					const FName Id = EvsEquipment::GetEquipped(Member, Slot);
					const FEvsItemDef* Def = Id.IsNone() ? nullptr : Defs.FindByPredicate([Id](const FEvsItemDef& Item) { return Item.Id == Id; });
					Row.Cells.Add(!EvsEquipment::SlotUsable(Job, Slot) ? FString(TEXT("―")) : Def ? Def->Name : FString(TEXT("なし")));
				}
				const FEvsEquipBonus Bonus = EvsEquipment::Sum(Member, Defs);
				Row.Cells.Add(EvsGrid::FCell(FString::Printf(TEXT("+%.0f"), Bonus.Attack), Bonus.Attack));
				Row.Cells.Add(EvsGrid::FCell(FString::Printf(TEXT("+%.0f"), Bonus.Defense), Bonus.Defense));
				Row.Cells.Add(EvsGrid::FCell(FString::Printf(TEXT("+%.0f"), Bonus.MaxHp), Bonus.MaxHp));
			}
		}

		void BuildItems(const UGameInstance* GameInstance, FModel& Out)
		{
			const UEvsMasterDataSubsystem* Master = GameInstance->GetSubsystem<UEvsMasterDataSubsystem>();
			const UEvsInventorySubsystem* Inventory = GameInstance->GetSubsystem<UEvsInventorySubsystem>();
			if (!Master || !Inventory)
			{
				return;
			}
			Out.Columns = { { TEXT("name"), TEXT("名前") }, { TEXT("kind"), TEXT("種類") }, { TEXT("count"), TEXT("個数") } };
			// 行の番号は、持ち物の並び（マスターデータの順）の番号。持ち物の矢印の番号と同じ。
			const TArray<const FEvsItemDef*> Owned = EvsInventoryView::Owned(Inventory->GetState(), Master->Get().Items);
			for (int32 Index = 0; Index < Owned.Num(); ++Index)
			{
				const int32 Count = Inventory->GetCount(Owned[Index]->Id);
				EvsGrid::FRow& Row = Out.Rows.AddDefaulted_GetRef();
				Row.Id = Index;
				Row.Cells = { Owned[Index]->Name, FString(KindName(Owned[Index]->Kind)), EvsGrid::FCell(FString::FromInt(Count), Count) };
			}
		}

		// 押した行が選びに入っていれば選び全部、そうでなければその行だけ。
		TArray<int32> Targets(const UGameInstance* GameInstance, const FModel& Model, int32 RowId)
		{
			const UEvsGridSubsystem* Grid = GameInstance->GetSubsystem<UEvsGridSubsystem>();
			TArray<int32> Out;
			if (Grid && Grid->GetSelection(Model.Screen).Contains(RowId))
			{
				for (const int32 Id : Model.Shown)
				{
					if (Grid->GetSelection(Model.Screen).Contains(Id))
					{
						Out.Add(Id);
					}
				}
			}
			else
			{
				Out.Add(RowId);
			}
			return Out;
		}

		// 装備を替えると、能力がどう変わるか（DEC-345）。
		FString PreviewOf(const UEvsMasterDataSubsystem& Master, const FEvsPartyMember& Member, EEvsEquipSlot Slot, FName NextItem)
		{
			const FEvsMasterData& Data = Master.Get();
			const EvsPartyView::FMemberStats Stats = EvsPartyView::MemberStats(Member, Data.FindUnitType(Member.UnitType), Data.Growth, Data.Items);
			return EvsEquipment::PreviewText(Stats, Slot, EvsEquipment::PreviewChange(Member, Slot, NextItem, Data.Items));
		}

		bool IsProtagonist(const UGameInstance* GameInstance, int32 PersonId)
		{
			const UEvsPartySubsystem* PartyData = GameInstance->GetSubsystem<UEvsPartySubsystem>();
			const FEvsPartyMember* Member = PartyData ? EvsParty::Find(PartyData->GetRoster(), PersonId) : nullptr;
			return !Member || Member->Protagonist;
		}
	}

	FName ScreenOf(const UGameInstance* GameInstance)
	{
		const UWorld* World = WorldOf(GameInstance);
		const UEvsScreenFlowSubsystem* Flow = World ? World->GetSubsystem<UEvsScreenFlowSubsystem>() : nullptr;
		if (!Flow || Flow->GetState().Screen != EEvsScreen::Menu)
		{
			return NAME_None;
		}
		const UEvsPartySubsystem* PartyData = GameInstance->GetSubsystem<UEvsPartySubsystem>();
		switch (Flow->GetState().Tab)
		{
		case EEvsMenuTab::Party: return Party;
		case EEvsMenuTab::Equipment: return Equip;
		// 巻物を覚えさせる人を選んでいる間は、表ではなく人の一覧（DEC-224）。
		case EEvsMenuTab::Items: return PartyData && !PartyData->GetScrollTarget().IsNone() ? NAME_None : Items;
		default: return NAME_None;
		}
	}

	bool Build(const UGameInstance* GameInstance, FName Screen, FModel& Out)
	{
		Out = FModel();
		Out.Screen = Screen;
		const UEvsPartySubsystem* PartyData = GameInstance ? GameInstance->GetSubsystem<UEvsPartySubsystem>() : nullptr;
		UEvsGridSubsystem* Grid = GameInstance ? GameInstance->GetSubsystem<UEvsGridSubsystem>() : nullptr;
		if (!PartyData || !Grid || Screen.IsNone())
		{
			return false;
		}
		if (Screen == Items)
		{
			BuildItems(GameInstance, Out);
			Out.Shown = EvsGrid::Apply(Out.Columns, Out.Rows, Grid->View(Screen));
			Out.Cursor = PartyData->GetItemCursor();
			return true;
		}
		Screen == Equip ? BuildEquip(GameInstance, *PartyData, Out) : BuildParty(GameInstance, *PartyData, Out);
		// 人の行は、キーの操作の並び（Z・X）を先に当ててから、見出しの並べ替えと絞り込みを当てる。
		const TArray<EvsGrid::FRow> All = Out.Rows;
		TArray<EvsGrid::FRow> Ordered;
		for (const int32 Id : EvsPartyView::Rows(PartyData->GetRoster(), PartyData->GetSort(), PartyData->GetFilter()))
		{
			if (const EvsGrid::FRow* Row = All.FindByPredicate([Id](const EvsGrid::FRow& R) { return R.Id == Id; }))
			{
				Ordered.Add(*Row);
			}
		}
		Out.Shown = EvsGrid::Apply(Out.Columns, Ordered, Grid->View(Screen));
		Out.Cursor = PartyData->GetSelectedPersonId();
		return true;
	}

	TArray<int32> ApplyPersonView(const UGameInstance* GameInstance, const TArray<int32>& Base)
	{
		UEvsGridSubsystem* Grid = GameInstance ? GameInstance->GetSubsystem<UEvsGridSubsystem>() : nullptr;
		const UEvsPartySubsystem* PartyData = GameInstance ? GameInstance->GetSubsystem<UEvsPartySubsystem>() : nullptr;
		if (!Grid || !PartyData)
		{
			return Base;
		}
		const FName Screen = ScreenOf(GameInstance) == Equip ? Equip : Party;
		const EvsGrid::FView& View = Grid->View(Screen);
		if (View.IsDefault())
		{
			return Base;
		}
		FModel Model;
		Screen == Equip ? BuildEquip(GameInstance, *PartyData, Model) : BuildParty(GameInstance, *PartyData, Model);
		TArray<EvsGrid::FRow> Ordered;
		for (const int32 Id : Base)
		{
			if (const EvsGrid::FRow* Row = Model.Find(Id))
			{
				Ordered.Add(*Row);
			}
		}
		return EvsGrid::Apply(Model.Columns, Ordered, View);
	}

	void MoveItemCursor(UGameInstance* GameInstance, int32 Direction)
	{
		UEvsPartySubsystem* PartyData = GameInstance ? GameInstance->GetSubsystem<UEvsPartySubsystem>() : nullptr;
		FModel Model;
		if (!PartyData || !Build(GameInstance, Items, Model) || Model.Shown.Num() == 0)
		{
			return;
		}
		const int32 At = Model.Shown.Find(PartyData->GetItemCursor());
		const int32 Next = FMath::Clamp(At == INDEX_NONE ? 0 : At + Direction, 0, Model.Shown.Num() - 1);
		PartyData->SetItemCursor(Model.Shown[Next], Model.Rows.Num());
	}

	TArray<FChoice> CellChoices(UGameInstance* GameInstance, const FModel& Model, int32 RowId, int32 Column)
	{
		TArray<FChoice> Out;
		UWorld* World = WorldOf(GameInstance);
		AEvsGameMode* GameMode = World ? World->GetAuthGameMode<AEvsGameMode>() : nullptr;
		const UEvsMasterDataSubsystem* Master = GameInstance ? GameInstance->GetSubsystem<UEvsMasterDataSubsystem>() : nullptr;
		if (!GameMode || !Master || !Model.Columns.IsValidIndex(Column))
		{
			return Out;
		}
		const TArray<int32> Persons = Targets(GameInstance, Model, RowId);
		const FName Id = Model.Columns[Column].Id;
		auto Add = [&Out, GameInstance](const FString& Label, TFunction<bool(FString&)> Do)
		{
			Out.Add({ Label, [GameInstance, Do]() { FString Message; Do(Message); Post(GameInstance, Message); } });
		};
		if (Model.Screen == Party)
		{
			if (IsProtagonist(GameInstance, RowId))
			{
				return Out;
			}
			if (Id == TEXT("squad"))
			{
				for (int32 Squad = 1; Squad <= EvsParty::SquadCount; ++Squad)
				{
					Add(FString::Printf(TEXT("%d 組"), Squad), [GameMode, Persons, Squad](FString& M) { return GameMode->SetPersonsSquad(Persons, Squad, M); });
				}
			}
			else if (Id == TEXT("role"))
			{
				for (const FEvsUnitTypeDef* Role : EvsParty::RoleTypes(Master->Get().UnitTypes))
				{
					const FName RoleId = Role->Id;
					Add(Role->Name, [GameMode, Persons, RoleId](FString& M) { return GameMode->SetPersonsRole(Persons, RoleId, M); });
				}
			}
			else if (Id == TEXT("order"))
			{
				for (const EEvsPartyOrder Order : { EEvsPartyOrder::Follow, EEvsPartyOrder::Attack, EEvsPartyOrder::Hold })
				{
					Add(EvsParty::OrderName(Order), [GameMode, Persons, Order](FString& M) { return GameMode->OrderPersons(Persons, Order, M) > 0; });
				}
				Add(TEXT("全体に合わせる"), [GameMode, Persons](FString& M) { return GameMode->ClearPersonsOrder(Persons, M); });
			}
			else if (Id == TEXT("merc"))
			{
				// 傭兵に暇を出す（DEC-376(2)）。押した 1 人だけ。名前を出して確かめる。
				const UEvsPartySubsystem* PartyData = GameInstance->GetSubsystem<UEvsPartySubsystem>();
				const FEvsPartyMember* Member = PartyData ? EvsParty::Find(PartyData->GetRoster(), RowId) : nullptr;
				if (Member && Member->bMercenary)
				{
					Add(FString::Printf(TEXT("%s と わかれる"), *Member->Name), [GameMode, RowId](FString& M) { return GameMode->DismissMercenary(RowId, M); });
					Add(TEXT("やめる"), [](FString&) { return false; });
				}
			}
			return Out;
		}
		EEvsEquipSlot Slot;
		if (!SlotOfColumn(Model, Column, Slot))
		{
			return Out;
		}
		const UEvsPartySubsystem* PartyData = GameInstance->GetSubsystem<UEvsPartySubsystem>();
		const UEvsInventorySubsystem* Inventory = GameInstance->GetSubsystem<UEvsInventorySubsystem>();
		const FEvsPartyMember* Member = PartyData ? EvsParty::Find(PartyData->GetRoster(), RowId) : nullptr;
		if (!Member || !Inventory || !EvsEquipment::SlotUsable(EvsEquipment::JobOf(*Member, Master->Get().UnitTypes), Slot))
		{
			return Out;
		}
		// 持っている品のうち、押した人が付けられる物。
		for (const FEvsItemDef& Item : Master->Get().Items)
		{
			EEvsEquipSlot ItemSlot;
			FEvsPartyMember Copy = *Member;
			FEvsInventoryState Stock = Inventory->GetState();
			FString Error;
			if (EvsEquipment::SlotForKind(Item.Kind, ItemSlot) && ItemSlot == Slot && EvsEquipment::Equip(Copy, Stock, Item, Error))
			{
				const FName ItemId = Item.Id;
				Add(Item.Name, [GameMode, Persons, Slot, ItemId](FString& M) { return GameMode->EquipPersons(Persons, Slot, ItemId, M); });
				Out.Last().Preview = PreviewOf(*Master, *Member, Slot, ItemId);
			}
		}
		Add(TEXT("外す"), [GameMode, Persons, Slot](FString& M) { return GameMode->EquipPersons(Persons, Slot, NAME_None, M); });
		Out.Last().Preview = PreviewOf(*Master, *Member, Slot, NAME_None);
		return Out;
	}

	FString PersonDetail(const UGameInstance* GameInstance)
	{
		const UEvsPartySubsystem* PartyData = GameInstance ? GameInstance->GetSubsystem<UEvsPartySubsystem>() : nullptr;
		const UEvsMasterDataSubsystem* Master = GameInstance ? GameInstance->GetSubsystem<UEvsMasterDataSubsystem>() : nullptr;
		const FEvsPartyMember* Member = PartyData ? EvsParty::Find(PartyData->GetRoster(), PartyData->GetSelectedPersonId()) : nullptr;
		if (!Member || !Master)
		{
			return FString();
		}
		const FEvsMasterData& Data = Master->Get();
		UWorld* World = WorldOf(GameInstance);
		const UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
		const AEvsGameMode* GameMode = World ? World->GetAuthGameMode<AEvsGameMode>() : nullptr;
		const EvsPartyView::FMemberStats Stats = EvsPartyView::MemberStats(*Member, Data.FindUnitType(Member->UnitType), Data.Growth, Data.Items);
		const int32 UnitId = !Units ? 0 : Member->Protagonist ? Units->GetLeaderUnitId() : GameMode ? GameMode->FindCompanionUnitId(Member->PersonId) : 0;
		// いまの体力と MP は動いている人物から。ワールドにいなければ、いちばん多いときの値だけ。
		float Hp = 0.f, MaxHp = 0.f, Mp = 0.f, MaxMp = 0.f;
		const FString HpText = UnitId != 0 && Units->GetUnitHealth(UnitId, Hp, MaxHp)
			? FString::Printf(TEXT("体力 %d / %d"), FMath::CeilToInt32(Hp), FMath::CeilToInt32(MaxHp)) : FString::Printf(TEXT("体力 %.0f"), Stats.MaxHp.Total());
		const FString MpText = UnitId != 0 && Units->GetUnitMp(UnitId, Mp, MaxMp)
			? FString::Printf(TEXT("　MP %.0f / %.0f"), Mp, MaxMp) : Stats.MaxMp > 0.f ? FString::Printf(TEXT("　MP %.0f"), Stats.MaxMp) : FString();
		FString Status = Member->State != EEvsMemberState::Active ? FString(EvsParty::StateName(Member->State)) : UnitId != 0 ? EvsStatusMark::WithSymbols(Units->GetUnitStatusText(UnitId)) : FString();
		if (Status.IsEmpty())
		{
			Status = TEXT("なし");
		}
		FString Text = FString::Printf(TEXT("%s　%s　%s　%s\n%s%s　%s\n%s　%s　%s\n状態：%s"),
			*EvsPartyView::DisplayName(PartyData->GetRoster(), *Member), EvsEquipment::JobName(EvsEquipment::JobOf(*Member, Data.UnitTypes)),
			Member->Protagonist ? TEXT("主人公") : *Member->Role, *EvsPartyView::LevelText(*Member, Data.Growth),
			*HpText, *MpText, *EvsPartyView::StatText(TEXT("最大体力"), Stats.MaxHp),
			*EvsPartyView::StatText(TEXT("強さ"), Stats.Attack), *EvsPartyView::StatText(TEXT("守り"), Stats.Defense), *EvsPartyView::StatText(TEXT("速さ"), Stats.Agility),
			*Status);
		if (!Member->Protagonist)
		{
			Text += FString::Printf(TEXT("　%d 組　号令：%s"), Member->Squad, EvsParty::OrderName(EvsParty::EffectiveOrder(*Member, Units ? Units->GetPartyOrder() : EEvsPartyOrder::Follow)));
		}
		TArray<FString> SpellNames;
		for (const FName SpellId : EvsScroll::SpellsOf(*Member, Data.FindUnitType(Member->UnitType)))
		{
			const FEvsSpellDef* Spell = Data.Spells.FindByPredicate([SpellId](const FEvsSpellDef& S) { return S.Id == SpellId; });
			SpellNames.Add(Spell ? Spell->Name : SpellId.ToString());
		}
		if (SpellNames.Num() > 0)
		{
			Text += TEXT("\n魔法：") + FString::Join(SpellNames, TEXT("・"));
		}
		return Text;
	}

	FString EquipPreview(const UGameInstance* GameInstance)
	{
		const UEvsPartySubsystem* PartyData = GameInstance ? GameInstance->GetSubsystem<UEvsPartySubsystem>() : nullptr;
		const UEvsMasterDataSubsystem* Master = GameInstance ? GameInstance->GetSubsystem<UEvsMasterDataSubsystem>() : nullptr;
		const UEvsInventorySubsystem* Inventory = GameInstance ? GameInstance->GetSubsystem<UEvsInventorySubsystem>() : nullptr;
		const FEvsPartyMember* Member = PartyData ? EvsParty::Find(PartyData->GetRoster(), PartyData->GetSelectedPersonId()) : nullptr;
		if (!Member || !Master || !Inventory)
		{
			return FString();
		}
		const FEvsMasterData& Data = Master->Get();
		const EEvsEquipSlot Slot = static_cast<EEvsEquipSlot>(PartyData->GetEquipSlot());
		const EEvsJob Job = EvsEquipment::JobOf(*Member, Data.UnitTypes);
		const FName Now = EvsEquipment::GetEquipped(*Member, Slot);
		const FName Next = EvsEquipment::NextChoice(*Member, Inventory->GetState(), Data.Items, Slot, Job);
		if (!EvsEquipment::SlotUsable(Job, Slot) || (Now.IsNone() && Next.IsNone()))
		{
			return FString();
		}
		auto NameOf = [&Data](FName Id) { const FEvsItemDef* Item = Id.IsNone() ? nullptr : Data.FindItem(Id); return Item ? Item->Name : FString(TEXT("なし")); };
		return FString::Printf(TEXT("%s　%s：%s → %s\n%s"), *Member->Name, EvsEquipment::SlotName(Slot), *NameOf(Now), *NameOf(Next), *PreviewOf(*Master, *Member, Slot, Next));
	}

	TArray<FChoice> HeaderChoices(UGameInstance* GameInstance, const FModel& Model, int32 Column)
	{
		TArray<FChoice> Out;
		UWorld* World = WorldOf(GameInstance);
		AEvsGameMode* GameMode = World ? World->GetAuthGameMode<AEvsGameMode>() : nullptr;
		const UEvsGridSubsystem* Grid = GameInstance ? GameInstance->GetSubsystem<UEvsGridSubsystem>() : nullptr;
		if (!GameMode || !Grid || Model.Screen != Party || !Model.Columns.IsValidIndex(Column) || Model.Columns[Column].Id != TEXT("order"))
		{
			return Out;
		}
		const TSet<int32>& Selected = Grid->GetSelection(Model.Screen);
		TArray<int32> Persons;
		for (const int32 Id : Model.Shown)
		{
			if (!IsProtagonist(GameInstance, Id) && (Selected.Num() == 0 || Selected.Contains(Id)))
			{
				Persons.Add(Id);
			}
		}
		const bool bEveryone = Persons.Num() == Model.Rows.Num() - 1;
		for (const EEvsPartyOrder Order : { EEvsPartyOrder::Follow, EEvsPartyOrder::Attack, EEvsPartyOrder::Hold })
		{
			Out.Add({ EvsParty::OrderName(Order), [GameInstance, GameMode, Persons, Order, bEveryone]()
			{
				FString Message;
				bEveryone ? static_cast<void>(GameMode->IssueOrderAll(Order, Message)) : static_cast<void>(GameMode->OrderPersons(Persons, Order, Message));
				Post(GameInstance, Message);
			} });
		}
		return Out;
	}
}
