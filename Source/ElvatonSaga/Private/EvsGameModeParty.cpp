// ゲームモード：号令・組・役割・装備・行動プログラム。
#include "EvsGameFrameworkInternal.h"

using namespace EvsGameInternal;

bool AEvsGameMode::IssueOrderAll(EEvsPartyOrder Order, FString& OutMessage)
{
	UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	if (!Units || !Party)
	{
		OutMessage = TEXT("号令を出せません：仕組みがそろっていません");
		return false;
	}
	FEvsPartyRoster Roster = Party->GetRoster();
	EEvsPartyOrder Global = Units->GetPartyOrder();
	EvsParty::OrderAll(Roster, Global, Order);
	Party->SetRoster(Roster);
	Units->SetPartyOrder(Global);
	SyncPartyOrders();
	OutMessage = FString::Printf(TEXT("号令（全体）：%s"), EvsParty::OrderName(Order));
	return true;
}

bool AEvsGameMode::IssueOrderFromPartyScreen(EEvsPartyOrder Order, FString& OutMessage)
{
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	if (!Party)
	{
		OutMessage = TEXT("号令を出せません：仕組みがそろっていません");
		return false;
	}
	FEvsPartyRoster Roster = Party->GetRoster();
	const FEvsPartyMember* Member = EvsParty::Find(Roster, Party->GetSelectedPersonId());
	if (!Member || Member->Protagonist)
	{
		OutMessage = TEXT("号令を出せません：仲間を選んでください（主人公には出せません）");
		return false;
	}
	FString Error;
	if (Party->IsOrderToSquad())
	{
		const int32 Squad = Member->Squad;
		const int32 Count = EvsParty::OrderSquad(Roster, Squad, Order);
		OutMessage = FString::Printf(TEXT("号令（%d 組・%d 人）：%s"), Squad, Count, EvsParty::OrderName(Order));
	}
	else
	{
		const FString Name = Member->Name;
		if (!EvsParty::OrderPerson(Roster, Member->PersonId, Order, Error))
		{
			OutMessage = TEXT("号令を出せません：") + Error;
			return false;
		}
		OutMessage = FString::Printf(TEXT("号令（%s）：%s"), *Name, EvsParty::OrderName(Order));
	}
	Party->SetRoster(Roster);
	SyncPartyOrders();
	return true;
}

int32 AEvsGameMode::OrderPersons(const TArray<int32>& Persons, EEvsPartyOrder Order, FString& OutMessage)
{
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	if (!Party || !Units)
	{
		OutMessage = TEXT("号令を出せません：仕組みがそろっていません");
		return 0;
	}
	FEvsPartyRoster Roster = Party->GetRoster();
	TArray<FString> Names;
	for (const int32 PersonId : Persons)
	{
		const FEvsPartyMember* Member = EvsParty::Find(Roster, PersonId);
		FString Error;
		if (Member && !Member->Protagonist)
		{
			const FString Name = Member->Name;
			if (EvsParty::OrderPerson(Roster, PersonId, Order, Error))
			{
				Names.Add(Name);
				Units->ClearPersonCommand(PersonId);
			}
		}
	}
	if (Names.Num() == 0)
	{
		OutMessage = TEXT("号令を出せません：仲間を選んでください（主人公には出せません）");
		return 0;
	}
	Party->SetRoster(Roster);
	SyncPartyOrders();
	OutMessage = Names.Num() == 1
		? FString::Printf(TEXT("号令（%s）：%s"), *Names[0], EvsParty::OrderName(Order))
		: FString::Printf(TEXT("号令（選んだ %d 人）：%s"), Names.Num(), EvsParty::OrderName(Order));
	return Names.Num();
}

int32 AEvsGameMode::SendPersonsTo(const TArray<int32>& Persons, const FVector& Point, FString& OutMessage)
{
	UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	const UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	// 先に 1 人ごとの行き先を決め、入れない所になった人には号令を出さない（前の号令と行き先のまま。DEC-345）。
	TArray<int32> Going;
	TArray<FVector> Goals;
	int32 Blocked = 0;
	int32 Index = 0;
	for (const int32 PersonId : Persons)
	{
		const FEvsPartyMember* Member = Party ? EvsParty::Find(Party->GetRoster(), PersonId) : nullptr;
		if (!Member || Member->Protagonist)
		{
			continue;
		}
		const FVector2D At = EvsMouseInput::GoalSpread(FVector2D(Point), Index++);
		const FVector Goal(At.X, At.Y, Point.Z);
		if (FString Reason; !CanStandAtGoal(Goal, Point, &Reason))
		{
			UE_LOG(LogEvsGame, Display, TEXT("ここへ行く：人物 %d は行けない（%s）。行き先 %s・指した点 %s"), PersonId, *Reason, *Goal.ToCompactString(), *Point.ToCompactString());
			++Blocked;
			continue;
		}
		Going.Add(PersonId);
		Goals.Add(Goal);
	}
	if (Going.Num() == 0 && Blocked > 0)
	{
		OutMessage = TEXT("指した所には行けない");
		return 0;
	}
	const int32 Count = OrderPersons(Going, EEvsPartyOrder::Hold, OutMessage);
	if (Count == 0 || !Units || !Party)
	{
		return 0;
	}
	for (int32 GoalIndex = 0; GoalIndex < Going.Num(); ++GoalIndex)
	{
		Units->SetPersonGoal(Going[GoalIndex], Goals[GoalIndex]);
	}
	OutMessage = Count == 1 && Blocked == 0 ? TEXT("指した所へ行って待つ") : FString::Printf(TEXT("選んだ %d 人が、指した所へ行って待つ"), Count);
	if (Blocked > 0)
	{
		OutMessage += FString::Printf(TEXT("（%d 人は行けない）"), Blocked);
	}
	return Count;
}

bool AEvsGameMode::CanStandAtGoal(const FVector& Goal, const FVector& Point, FString* OutReason) const
{
	const FVector2D GoalM = FVector2D(Goal) * 0.01;
	if (IsPositionOpen(GoalM, false, &Goal.Z, OutReason))
	{
		return true;
	}
	// 坂では、指した点からずれた所の地面の高さが違う。その分だけ足元を動かして、もう一度見る（地面そのものに当てない）。
	const UEvsGroundSubsystem* Ground = GetWorld() ? GetWorld()->GetSubsystem<UEvsGroundSubsystem>() : nullptr;
	if (!Ground || !Ground->HasTerrain())
	{
		return false;
	}
	const double FeetZ = Point.Z + Ground->GetGroundZ(Goal.X, Goal.Y, Point.Z) - Ground->GetGroundZ(Point.X, Point.Y, Point.Z);
	return IsPositionOpen(GoalM, false, &FeetZ, OutReason);
}

int32 AEvsGameMode::SendPersonsAgainst(const TArray<int32>& Persons, int32 EnemyUnitId, FString& OutMessage)
{
	UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	float Hp = 0.f, MaxHp = 0.f;
	if (!Units || !Units->GetUnitHealth(EnemyUnitId, Hp, MaxHp) || Hp <= 0.f)
	{
		OutMessage = TEXT("その敵はもういない");
		return 0;
	}
	const int32 Count = OrderPersons(Persons, EEvsPartyOrder::Attack, OutMessage);
	if (Count == 0)
	{
		return 0;
	}
	int32 Focused = 0;
	const UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	for (const int32 PersonId : Persons)
	{
		const FEvsPartyMember* Member = Party ? EvsParty::Find(Party->GetRoster(), PersonId) : nullptr;
		if (Member && !Member->Protagonist)
		{
			Focused += Units->SetPersonFocus(PersonId, EnemyUnitId) ? 1 : 0;
		}
	}
	OutMessage = Count == 1 ? TEXT("指した敵を攻める") : FString::Printf(TEXT("選んだ %d 人が、指した敵を攻める"), Count);
	return Focused > 0 ? Count : 0;
}

bool AEvsGameMode::ClearOrderFromPartyScreen(FString& OutMessage)
{
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	if (!Party)
	{
		OutMessage = TEXT("号令を取り消せません：仕組みがそろっていません");
		return false;
	}
	FEvsPartyRoster Roster = Party->GetRoster();
	const FEvsPartyMember* Member = EvsParty::Find(Roster, Party->GetSelectedPersonId());
	if (!Member)
	{
		OutMessage = TEXT("号令を取り消せません：仲間を選んでください");
		return false;
	}
	const FString Name = Member->Name;
	FString Error;
	if (!EvsParty::ClearOrder(Roster, Member->PersonId, Error))
	{
		OutMessage = TEXT("号令を取り消せません：") + Error;
		return false;
	}
	Party->SetRoster(Roster);
	SyncPartyOrders();
	const UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	OutMessage = FString::Printf(TEXT("%s の個別の号令を取り消しました（全体の号令：%s に従います）"), *Name, EvsParty::OrderName(Units ? Units->GetPartyOrder() : EEvsPartyOrder::Follow));
	return true;
}

bool AEvsGameMode::CycleSelectedSquad(FString& OutMessage)
{
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	if (!Party)
	{
		return false;
	}
	FEvsPartyRoster Roster = Party->GetRoster();
	const int32 PersonId = Party->GetSelectedPersonId();
	const FEvsPartyMember* Member = EvsParty::Find(Roster, PersonId);
	FString Error;
	const int32 Next = Member ? Member->Squad % EvsParty::SquadCount + 1 : 1;
	if (!Member || !EvsParty::SetSquad(Roster, PersonId, Next, Error))
	{
		OutMessage = TEXT("組を変えられません：") + (Member ? Error : FString(TEXT("仲間を選んでください")));
		return false;
	}
	const FString Name = Member->Name;
	Party->SetRoster(Roster);
	Party->SelectPerson(PersonId);	// 組で絞り込んでいると一覧から外れることがある。そのときは一覧の先頭を選ぶ
	OutMessage = FString::Printf(TEXT("%s を %d 組へ移しました"), *Name, Next);
	return true;
}

bool AEvsGameMode::CycleSelectedRole(FString& OutMessage)
{
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	if (!Party || !Master)
	{
		return false;
	}
	const TArray<FEvsUnitTypeDef>& Types = Master->Get().UnitTypes;
	FEvsPartyRoster Roster = Party->GetRoster();
	const int32 PersonId = Party->GetSelectedPersonId();
	const FEvsPartyMember* Member = EvsParty::Find(Roster, PersonId);
	const TArray<const FEvsUnitTypeDef*> Roles = EvsParty::RoleTypes(Types);
	if (!Member || Roles.Num() == 0)
	{
		OutMessage = TEXT("役割を変えられません：仲間を選んでください");
		return false;
	}
	const FName Current = EvsParty::RoleOf(*Member, Types);
	const int32 At = Roles.IndexOfByPredicate([Current](const FEvsUnitTypeDef* T) { return T->Id == Current; });
	const FEvsUnitTypeDef* Next = Roles[(At == INDEX_NONE ? 0 : At + 1) % Roles.Num()];
	return SetPersonsRole({ PersonId }, Next->Id, OutMessage);
}

bool AEvsGameMode::SetPersonsRole(const TArray<int32>& Persons, FName RoleType, FString& OutMessage)
{
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	if (!Party || !Master)
	{
		return false;
	}
	const TArray<FEvsUnitTypeDef>& Types = Master->Get().UnitTypes;
	const FEvsUnitTypeDef* Wanted = Master->Get().FindUnitType(RoleType);
	const FString RoleName = Wanted ? Wanted->Name : RoleType.ToString();
	TArray<FString> Names;
	FString Error, NotApplied;
	for (const int32 PersonId : Persons)
	{
		FEvsPartyRoster Roster = Party->GetRoster();
		if (!EvsParty::SetRole(Roster, PersonId, RoleType, Types, Error))
		{
			continue;
		}
		Party->SetRoster(Roster);
		// 動いていれば、行動プログラムをすぐ付け替える。
		const FEvsPartyMember* Changed = EvsParty::Find(Party->GetRoster(), PersonId);
		const FEvsUnitTypeDef* OwnType = Changed ? Master->Get().FindUnitType(Changed->UnitType) : nullptr;
		const int32 UnitId = FindCompanionUnitId(PersonId);
		if (Units && UnitId != 0 && OwnType && !Units->SetUnitProgram(UnitId, FindMemberBehaviorIndex(*Changed, *OwnType)))
		{
			NotApplied = Changed->Name;
		}
		Names.Add(Changed ? Changed->Name : FString());
	}
	if (Names.Num() == 0)
	{
		OutMessage = TEXT("役割を変えられません：") + Error;
		return false;
	}
	if (!NotApplied.IsEmpty())
	{
		OutMessage = FString::Printf(TEXT("%s の役割を %s にしましたが、動いている人物へ反映できませんでした"), *NotApplied, *RoleName);
		return false;
	}
	OutMessage = Names.Num() == 1
		? FString::Printf(TEXT("%s の役割を %s にしました（行動の型が変わります）"), *Names[0], *RoleName)
		: FString::Printf(TEXT("選んだ %d 人の役割を %s にしました"), Names.Num(), *RoleName);
	return true;
}

bool AEvsGameMode::SetPersonsSquad(const TArray<int32>& Persons, int32 Squad, FString& OutMessage)
{
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	if (!Party)
	{
		return false;
	}
	FEvsPartyRoster Roster = Party->GetRoster();
	TArray<FString> Names;
	FString Error;
	for (const int32 PersonId : Persons)
	{
		if (EvsParty::SetSquad(Roster, PersonId, Squad, Error))
		{
			Names.Add(EvsParty::Find(Roster, PersonId)->Name);
		}
	}
	if (Names.Num() == 0)
	{
		OutMessage = TEXT("組を変えられません：") + Error;
		return false;
	}
	Party->SetRoster(Roster);
	SyncPartyOrders();
	OutMessage = Names.Num() == 1
		? FString::Printf(TEXT("%s を %d 組へ移しました"), *Names[0], Squad)
		: FString::Printf(TEXT("選んだ %d 人を %d 組へ移しました"), Names.Num(), Squad);
	return true;
}

bool AEvsGameMode::ClearPersonsOrder(const TArray<int32>& Persons, FString& OutMessage)
{
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	if (!Party)
	{
		return false;
	}
	FEvsPartyRoster Roster = Party->GetRoster();
	int32 Count = 0;
	FString Error;
	for (const int32 PersonId : Persons)
	{
		Count += EvsParty::ClearOrder(Roster, PersonId, Error) ? 1 : 0;
	}
	if (Count == 0)
	{
		OutMessage = TEXT("号令を取り消せません：") + Error;
		return false;
	}
	Party->SetRoster(Roster);
	SyncPartyOrders();
	OutMessage = FString::Printf(TEXT("%d 人が、全体の号令に従います"), Count);
	return true;
}

bool AEvsGameMode::EquipPersons(const TArray<int32>& Persons, EEvsEquipSlot Slot, FName Item, FString& OutMessage)
{
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	if (!Party || !Inventory || !Master)
	{
		OutMessage = TEXT("装備できません：仕組みがそろっていません");
		return false;
	}
	if (const UEvsBattleSubsystem* Battle = GetWorld()->GetSubsystem<UEvsBattleSubsystem>(); Battle && Battle->IsInBattle())
	{
		OutMessage = TEXT("戦闘中は装備を付け替えられません");	// 原作どおり（DEC-174）
		return false;
	}
	const TArray<FEvsItemDef>& Defs = Master->Get().Items;
	const FEvsItemDef* Def = Item.IsNone() ? nullptr : Defs.FindByPredicate([Item](const FEvsItemDef& I) { return I.Id == Item; });
	// 写しの上で付け替え、まとめて書き戻す（DEC-088）。
	FEvsPartyRoster Roster = Party->GetRoster();
	FEvsInventoryState Items = Inventory->GetState();
	TArray<int32> Changed;
	FString Name, Error;
	for (const int32 PersonId : Persons)
	{
		FEvsPartyMember* Member = EvsParty::Find(Roster, PersonId);
		if (Member && Member->State == EEvsMemberState::Away)
		{
			Error = EvsParty::StateName(Member->State);
			continue;
		}
		if (!Member || !EvsEquipment::SlotUsable(EvsEquipment::JobOf(*Member, Master->Get().UnitTypes), Slot))
		{
			continue;
		}
		if (Def ? EvsEquipment::GetEquipped(*Member, Slot) != Item && EvsEquipment::Equip(*Member, Items, *Def, Error) : EvsEquipment::Unequip(*Member, Items, Slot))
		{
			Changed.Add(PersonId);
			Name = Member->Name;
		}
	}
	if (Changed.Num() == 0)
	{
		OutMessage = Error.IsEmpty() ? TEXT("付け替える装備がありません") : TEXT("装備できません：") + Error;
		return false;
	}
	Party->SetRoster(Roster);
	Inventory->SetState(Items);
	for (const int32 PersonId : Changed)
	{
		RefreshMemberStats(PersonId);
	}
	const FString Who = Changed.Num() == 1 ? Name : FString::Printf(TEXT("%d 人"), Changed.Num());
	OutMessage = Def ? FString::Printf(TEXT("%s の%sに %s を付けました"), *Who, EvsEquipment::SlotName(Slot), *Def->Name)
		: FString::Printf(TEXT("%s の%sを外しました"), *Who, EvsEquipment::SlotName(Slot));
	return true;
}

bool AEvsGameMode::CycleEquipForSelected(FString& OutMessage)
{
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	if (!Party || !Inventory || !Master)
	{
		OutMessage = TEXT("装備できません：仕組みがそろっていません");
		return false;
	}
	const TArray<FEvsItemDef>& Defs = Master->Get().Items;
	const EEvsEquipSlot Slot = static_cast<EEvsEquipSlot>(Party->GetEquipSlot());
	const int32 PersonId = Party->GetSelectedPersonId();
	// 写しの上で付け替え、成り立ってから書き戻す（DEC-088）。
	FEvsPartyRoster Roster = Party->GetRoster();
	FEvsInventoryState Items = Inventory->GetState();
	FEvsPartyMember* Member = EvsParty::Find(Roster, PersonId);
	if (!Member)
	{
		OutMessage = TEXT("装備できません：人を選んでください");
		return false;
	}
	if (Member->State == EEvsMemberState::Away)
	{
		OutMessage = TEXT("装備できません：離脱中");
		return false;
	}
	if (const UEvsBattleSubsystem* Battle = GetWorld()->GetSubsystem<UEvsBattleSubsystem>(); Battle && Battle->IsInBattle())
	{
		OutMessage = TEXT("戦闘中は装備を付け替えられません");	// 原作どおり（DEC-174）
		return false;
	}
	const EEvsJob Job = EvsEquipment::JobOf(*Member, Master->Get().UnitTypes);
	if (!EvsEquipment::SlotUsable(Job, Slot))
	{
		OutMessage = FString::Printf(TEXT("%s（%s）は%sを持てません"), *Member->Name, EvsEquipment::JobName(Job), EvsEquipment::SlotName(Slot));
		return false;
	}
	const FName Next = EvsEquipment::NextChoice(*Member, Items, Defs, Slot, Job);
	FString Error;
	if (Next.IsNone())
	{
		if (!EvsEquipment::Unequip(*Member, Items, Slot))
		{
			OutMessage = FString::Printf(TEXT("%s の%sに付けられる物を持っていません"), *Member->Name, EvsEquipment::SlotName(Slot));
			return false;
		}
		OutMessage = FString::Printf(TEXT("%s の%sを外しました"), *Member->Name, EvsEquipment::SlotName(Slot));
	}
	else
	{
		const FEvsItemDef* Def = Defs.FindByPredicate([Next](const FEvsItemDef& Item) { return Item.Id == Next; });
		if (!Def || !EvsEquipment::Equip(*Member, Items, *Def, Error))
		{
			OutMessage = TEXT("装備できません：") + Error;
			return false;
		}
		OutMessage = FString::Printf(TEXT("%s の%sに %s を付けました"), *Member->Name, EvsEquipment::SlotName(Slot), *Def->Name);
	}
	Party->SetRoster(Roster);
	Inventory->SetState(Items);
	RefreshMemberStats(PersonId);
	return true;
}

void AEvsGameMode::SyncPartyOrders()
{
	UEvsUnitSubsystem* Units = GetWorld() ? GetWorld()->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	const UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	if (Units && Party)
	{
		Units->SetPersonOrders(EvsParty::PersonOrders(Party->GetRoster()));
	}
}

bool AEvsGameMode::ApplyBehaviorProgram(const FEvsBehaviorProgram& Program, FString& OutError)
{
	UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	TArray<FString> Errors;
	if (!Units || Units->RegisterBehaviorProgram(Program, Errors) == INDEX_NONE)
	{
		OutError = FString::Join(Errors, TEXT(" / "));
		return false;
	}
	return true;
}

bool AEvsGameMode::UndoBehaviorEdit()
{
	UEvsBehaviorEditSubsystem* Edit = GetGameSubsystem<UEvsBehaviorEditSubsystem>(this);
	FEvsBehaviorProgram Restored;
	if (!Edit || !Edit->RevertLastEdit(Restored))
	{
		return false;
	}
	FString Error;
	if (!ApplyBehaviorProgram(Restored, Error))
	{
		UE_LOG(LogEvsGame, Warning, TEXT("元に戻した行動プログラムを反映できません: %s"), *Error);
	}
	return true;
}

bool AEvsGameMode::ResetSelectedBehavior()
{
	UEvsBehaviorEditSubsystem* Edit = GetGameSubsystem<UEvsBehaviorEditSubsystem>(this);
	FEvsBehaviorProgram Changed;
	if (!Edit || !Edit->ResetSelectedToMaster(Changed))
	{
		return false;
	}
	FString Error;
	if (!ApplyBehaviorProgram(Changed, Error))
	{
		Edit->RevertLastEdit();	// 動いている人物は元のまま。編集中の中身も合わせる
		UE_LOG(LogEvsGame, Warning, TEXT("初めに戻した行動プログラムを反映できません: %s"), *Error);
		return false;
	}
	return true;
}

bool AEvsGameMode::MakePersonalBehaviorForSelected(FString& OutMessage)
{
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	UEvsBehaviorEditSubsystem* Edit = GetGameSubsystem<UEvsBehaviorEditSubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	if (!Party || !Edit || !Master)
	{
		OutMessage = TEXT("この人だけのプログラムを作れません：仕組みがそろっていません");
		return false;
	}
	const int32 PersonId = Party->GetSelectedPersonId();
	const TArray<FEvsBehaviorProgram> SavedPrograms = Edit->GetPrograms();
	FEvsPartyRoster Roster = Party->GetRoster();
	if (!Edit->MakePersonalProgram(Roster, PersonId, OutMessage))
	{
		return false;
	}
	// 動いている人物へ反映する。反映できなければ、編集中の中身も名簿も元のまま。
	const FEvsBehaviorProgram* Made = Edit->GetPrograms().FindByPredicate([PersonId](const FEvsBehaviorProgram& P) { return P.Name == EvsParty::PersonalProgramName(PersonId); });
	FString Error;
	if (!Made || !ApplyBehaviorProgram(*Made, Error))
	{
		Edit->RestorePrograms(SavedPrograms);
		OutMessage = TEXT("この人だけのプログラムを作れませんでした（反映できないので、元のままです）：") + Error;
		return false;
	}
	Party->SetRoster(Roster);
	const FEvsPartyMember* Member = EvsParty::Find(Party->GetRoster(), PersonId);
	const int32 UnitId = FindCompanionUnitId(PersonId);
	if (Units && Member && UnitId != 0 && !Units->SetUnitProgram(UnitId, FindBehaviorIndex(Member->BehaviorOverride)))
	{
		OutMessage += TEXT("　（動いている人物へは、まだ反映できていません）");
	}
	return true;
}

bool AEvsGameMode::ClearPersonalBehaviorForSelected(FString& OutMessage)
{
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	UEvsBehaviorEditSubsystem* Edit = GetGameSubsystem<UEvsBehaviorEditSubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	if (!Party || !Edit || !Master)
	{
		OutMessage = TEXT("この人だけのプログラムをやめられません：仕組みがそろっていません");
		return false;
	}
	const int32 PersonId = Party->GetSelectedPersonId();
	FEvsPartyRoster Roster = Party->GetRoster();
	if (!Edit->ClearPersonalProgram(Roster, PersonId, OutMessage))
	{
		return false;
	}
	Party->SetRoster(Roster);
	const FEvsPartyMember* Member = EvsParty::Find(Party->GetRoster(), PersonId);
	const FEvsUnitTypeDef* Type = Member ? Master->Get().FindUnitType(Member->UnitType) : nullptr;
	const int32 UnitId = FindCompanionUnitId(PersonId);
	if (Units && Member && Type && UnitId != 0 && !Units->SetUnitProgram(UnitId, FindMemberBehaviorIndex(*Member, *Type)))
	{
		OutMessage += TEXT("　（動いている人物へは、まだ反映できていません）");
	}
	return true;
}

int32 AEvsGameMode::GetProtagonistPersonId() const
{
	const UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	const FEvsPartyMember* Protagonist = Party ? EvsParty::FindProtagonist(Party->GetRoster()) : nullptr;
	return Protagonist ? Protagonist->PersonId : 0;
}

bool AEvsGameMode::EquipBest(int32 PersonId, FString& OutMessage)
{
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	if (!Party || !Inventory || !Master)
	{
		OutMessage = TEXT("装備できません：仕組みがそろっていません");
		return false;
	}
	// 写しの上で付け替え、すべて成り立ってから書き戻す。
	FEvsPartyRoster Roster = Party->GetRoster();
	FEvsInventoryState Items = Inventory->GetState();
	FEvsPartyMember* Member = EvsParty::Find(Roster, PersonId);
	if (!Member)
	{
		OutMessage = TEXT("装備できません：その人は名簿にいません");
		return false;
	}
	if (Member->State == EEvsMemberState::Away)
	{
		OutMessage = TEXT("装備できません：離脱中");
		return false;
	}
	const TArray<FEvsItemDef>& Defs = Master->Get().Items;
	auto Score = [&Defs](FName Id)
	{
		const FEvsItemDef* Def = Id.IsNone() ? nullptr : Defs.FindByPredicate([Id](const FEvsItemDef& Item) { return Item.Id == Id; });
		return Def ? Def->AttackBonus + Def->DefenseBonus + Def->MaxHpBonus : -1.f;
	};
	if (const UEvsBattleSubsystem* Battle = GetWorld()->GetSubsystem<UEvsBattleSubsystem>(); Battle && Battle->IsInBattle())
	{
		OutMessage = TEXT("戦闘中は装備を付け替えられません");	// 原作どおり（DEC-174）
		return false;
	}
	const EEvsJob Job = EvsEquipment::JobOf(*Member, Master->Get().UnitTypes);
	TArray<FString> Changed;
	for (int32 Index = 0; Index < static_cast<int32>(EEvsEquipSlot::Count); ++Index)
	{
		const EEvsEquipSlot Slot = static_cast<EEvsEquipSlot>(Index);
		if (!EvsEquipment::SlotUsable(Job, Slot))
		{
			continue;
		}
		const FEvsItemDef* Best = EvsEquipment::FindBest(Items, Defs, Slot, Job);
		FString Error;
		if (Best && Score(Best->Id) > Score(EvsEquipment::GetEquipped(*Member, Slot)) && EvsEquipment::Equip(*Member, Items, *Best, Error))
		{
			Changed.Add(FString::Printf(TEXT("%s：%s"), EvsEquipment::SlotName(Slot), *Best->Name));
		}
	}
	if (Changed.Num() == 0)
	{
		OutMessage = FString::Printf(TEXT("%s：付け替える装備がありません"), *Member->Name);
		return false;
	}
	const FString Name = Member->Name;
	Party->SetRoster(Roster);
	Inventory->SetState(Items);
	RefreshMemberStats(PersonId);
	OutMessage = FString::Printf(TEXT("%s が装備しました（%s）"), *Name, *FString::Join(Changed, TEXT("・")));
	return true;
}

bool AEvsGameMode::RefreshMemberStats(int32 PersonId)
{
	UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	const UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const FEvsPartyMember* Member = Party ? EvsParty::Find(Party->GetRoster(), PersonId) : nullptr;
	int32 TypeIndex = INDEX_NONE;
	const FEvsUnitTypeDef* Type = (Member && Master) ? Master->Get().FindUnitType(Member->UnitType, &TypeIndex) : nullptr;
	if (!Units || !Type)
	{
		return false;
	}
	const FEvsUnitSpawnParams Params = EvsGameplay::MakeMemberSpawnParams(*Type, TypeIndex, *Member, INDEX_NONE, Master->Get().Items, Master->Get().Spells, Master->Get().Growth);
	int32 UnitId = 0;
	AEvsPlayerCharacter* Hero = nullptr;
	if (Member->Protagonist)
	{
		for (TActorIterator<AEvsPlayerCharacter> It(GetWorld()); It; ++It)
		{
			Hero = *It;
			UnitId = Hero->GetUnitId();
		}
	}
	else if (const int32* Found = CompanionUnitByPerson.Find(PersonId))
	{
		UnitId = *Found;
	}
	if (UnitId == 0 || !Units->SetUnitCombatStats(UnitId, Params.MaxHp, Params.Attack, Params.Defense)
		|| !Units->SetUnitAttackModes(UnitId, Params.RangeCm, Params.MeleeAttack, Params.MeleeRangeCm)
		|| !Units->SetUnitAgility(UnitId, Params.Agility)
		|| !Units->SetUnitGazeProof(UnitId, Params.bGazeProof)
		|| !Units->SetUnitResists(UnitId, Params.ResistFire, Params.ResistIce, Params.ResistWater)
		|| !Units->SetUnitAquaticScale(UnitId, Params.AquaticScale))
	{
		return false;
	}
	if (Hero)
	{
		Hero->SetAttackPower(Params.Attack);
	}
	return true;
}
