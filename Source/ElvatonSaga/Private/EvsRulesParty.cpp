// ゲームの決まり（世界に触れない計算。宣言は EvsGameRules.h）：部隊・号令・役割・仲間の画面の並び。
#include "EvsGameRules.h"
#include "Misc/ConfigCacheIni.h"
#include "Algo/StableSort.h"
#include "JsonObjectConverter.h"
#include "InputCoreTypes.h"

// ---------------- 部隊・号令・役割（DEC-171） ----------------

namespace
{
	bool EvsPartyEditable(FEvsPartyRoster& Roster, int32 PersonId, FEvsPartyMember*& OutMember, FString& OutError)
	{
		OutMember = EvsParty::Find(Roster, PersonId);
		if (!OutMember)
		{
			OutError = TEXT("その人は名簿にいません");
			return false;
		}
		if (OutMember->Protagonist)
		{
			OutError = TEXT("主人公には組・号令・役割はありません");
			return false;
		}
		return true;
	}
}

bool EvsParty::SetSquad(FEvsPartyRoster& Roster, int32 PersonId, int32 Squad, FString& OutError)
{
	FEvsPartyMember* Member = nullptr;
	if (!EvsPartyEditable(Roster, PersonId, Member, OutError))
	{
		return false;
	}
	if (Squad < 1 || Squad > SquadCount)
	{
		OutError = FString::Printf(TEXT("組は 1〜%d です"), SquadCount);
		return false;
	}
	Member->Squad = Squad;
	return true;
}

void EvsParty::OrderAll(FEvsPartyRoster& Roster, EEvsPartyOrder& InOutGlobal, EEvsPartyOrder Order)
{
	InOutGlobal = Order;
	for (FEvsPartyMember& Member : Roster.Members)
	{
		Member.bHasOrder = false;
	}
}

int32 EvsParty::OrderSquad(FEvsPartyRoster& Roster, int32 Squad, EEvsPartyOrder Order)
{
	int32 Count = 0;
	for (FEvsPartyMember& Member : Roster.Members)
	{
		if (!Member.Protagonist && Member.Squad == Squad)
		{
			Member.bHasOrder = true;
			Member.Order = Order;
			++Count;
		}
	}
	return Count;
}

bool EvsParty::OrderPerson(FEvsPartyRoster& Roster, int32 PersonId, EEvsPartyOrder Order, FString& OutError)
{
	FEvsPartyMember* Member = nullptr;
	if (!EvsPartyEditable(Roster, PersonId, Member, OutError))
	{
		return false;
	}
	Member->bHasOrder = true;
	Member->Order = Order;
	return true;
}

bool EvsParty::ClearOrder(FEvsPartyRoster& Roster, int32 PersonId, FString& OutError)
{
	FEvsPartyMember* Member = nullptr;
	if (!EvsPartyEditable(Roster, PersonId, Member, OutError))
	{
		return false;
	}
	if (!Member->bHasOrder)
	{
		OutError = TEXT("その人に個別の号令はありません（全体の号令に従っています）");
		return false;
	}
	Member->bHasOrder = false;
	Member->Order = EEvsPartyOrder::Follow;
	return true;
}

EEvsPartyOrder EvsParty::EffectiveOrder(const FEvsPartyMember& Member, EEvsPartyOrder Global)
{
	return Member.bHasOrder ? Member.Order : Global;
}

TMap<int32, EEvsPartyOrder> EvsParty::PersonOrders(const FEvsPartyRoster& Roster)
{
	TMap<int32, EEvsPartyOrder> Out;
	for (const FEvsPartyMember& Member : Roster.Members)
	{
		if (Member.bHasOrder && !Member.Protagonist)
		{
			Out.Add(Member.PersonId, Member.Order);
		}
	}
	return Out;
}

const TCHAR* EvsParty::OrderName(EEvsPartyOrder Order)
{
	switch (Order)
	{
	case EEvsPartyOrder::Attack: return TEXT("攻撃");
	case EEvsPartyOrder::Hold: return TEXT("待機");
	case EEvsPartyOrder::Guard: return TEXT("守れ");
	default: return TEXT("追従");
	}
}

TArray<const FEvsUnitTypeDef*> EvsParty::RoleTypes(const TArray<FEvsUnitTypeDef>& Types)
{
	TArray<const FEvsUnitTypeDef*> Out;
	for (const FEvsUnitTypeDef& Type : Types)
	{
		if (Type.Team == EEvsTeam::Ally && !Type.Behavior.IsEmpty() && !Type.Character)
		{
			Out.Add(&Type);
		}
	}
	return Out;
}

FName EvsParty::RoleOf(const FEvsPartyMember& Member, const TArray<FEvsUnitTypeDef>& Types)
{
	FString Behavior = Member.BehaviorOverride;
	if (Behavior.IsEmpty())
	{
		const FEvsUnitTypeDef* Own = Types.FindByPredicate([&Member](const FEvsUnitTypeDef& T) { return T.Id == Member.UnitType; });
		if (!Own || !Own->Character)
		{
			return Member.UnitType;
		}
		Behavior = Own->Behavior;	// 決まった人物は、同じ行動プログラムの役割の型を役割とみなす（DEC-213）
	}
	for (const FEvsUnitTypeDef* Type : RoleTypes(Types))
	{
		if (Type->Behavior == Behavior)
		{
			return Type->Id;
		}
	}
	return NAME_None;
}

bool EvsParty::SetRole(FEvsPartyRoster& Roster, int32 PersonId, FName RoleType, const TArray<FEvsUnitTypeDef>& Types, FString& OutError)
{
	FEvsPartyMember* Member = nullptr;
	if (!EvsPartyEditable(Roster, PersonId, Member, OutError))
	{
		return false;
	}
	const TArray<const FEvsUnitTypeDef*> Roles = RoleTypes(Types);
	const FEvsUnitTypeDef* const* Found = Roles.FindByPredicate([RoleType](const FEvsUnitTypeDef* T) { return T->Id == RoleType; });
	if (!Found)
	{
		OutError = FString::Printf(TEXT("役割「%s」は選べません"), *RoleType.ToString());
		return false;
	}
	// 自分の種類と同じ行動プログラムの役割を選んだら、上書きを消して元に戻す（決まった人物も同じ。DEC-213）。
	const FEvsUnitTypeDef* Own = Types.FindByPredicate([Member](const FEvsUnitTypeDef& T) { return T.Id == Member->UnitType; });
	const bool bOwn = RoleType == Member->UnitType || (Own && Own->Behavior == (*Found)->Behavior);
	Member->BehaviorOverride = bOwn ? FString() : (*Found)->Behavior;
	Member->Role = (*Found)->Name;
	return true;
}

bool EvsParty::Validate(const FEvsPartyRoster& Roster, const TArray<FEvsUnitTypeDef>& Types, TArray<FString>& OutIssues)
{
	OutIssues.Reset();
	TSet<int32> Seen;
	int32 ProtagonistCount = 0;
	for (const FEvsPartyMember& Member : Roster.Members)
	{
		if (Member.PersonId <= 0)
		{
			OutIssues.Add(FString::Printf(TEXT("人物ID %d は正しくありません（%s）"), Member.PersonId, *Member.Name));
		}
		bool bAlready = false;
		Seen.Add(Member.PersonId, &bAlready);
		if (bAlready)
		{
			OutIssues.Add(FString::Printf(TEXT("人物 %d（%s）が名簿に二人います"), Member.PersonId, *Member.Name));
		}
		if (Member.Protagonist)
		{
			++ProtagonistCount;
			if (Member.bHasOrder)
			{
				OutIssues.Add(FString::Printf(TEXT("主人公 %d に個別の号令が付いています"), Member.PersonId));
			}
		}
		if (Member.Squad < 1 || Member.Squad > SquadCount)
		{
			OutIssues.Add(FString::Printf(TEXT("人物 %d（%s）の組 %d は 1〜%d の外です"), Member.PersonId, *Member.Name, Member.Squad, SquadCount));
		}
		if (Types.Num() > 0 && !Types.ContainsByPredicate([&Member](const FEvsUnitTypeDef& Type) { return Type.Id == Member.UnitType; }))
		{
			OutIssues.Add(FString::Printf(TEXT("人物 %d（%s）の種類「%s」がありません"), Member.PersonId, *Member.Name, *Member.UnitType.ToString()));
		}
	}
	if (ProtagonistCount != 1)
	{
		OutIssues.Add(FString::Printf(TEXT("主人公は一人のはずですが %d 人います"), ProtagonistCount));
	}
	return OutIssues.Num() == 0;
}

int32 EvsParty::Repair(FEvsPartyRoster& Roster)
{
	int32 Fixed = 0;
	TSet<int32> Seen;
	for (int32 Index = 0; Index < Roster.Members.Num();)
	{
		bool bAlready = false;
		Seen.Add(Roster.Members[Index].PersonId, &bAlready);
		if (bAlready)
		{
			Roster.Members.RemoveAt(Index);
			++Fixed;
			continue;
		}
		++Index;
	}
	for (FEvsPartyMember& Member : Roster.Members)
	{
		if (Member.Squad < 1 || Member.Squad > SquadCount)
		{
			Member.Squad = 1;
			++Fixed;
		}
		if (Member.Protagonist && Member.bHasOrder)
		{
			Member.bHasOrder = false;
			++Fixed;
		}
	}
	return Fixed;
}

const TCHAR* EvsPartyView::SortName(EEvsPartySort Sort)
{
	switch (Sort)
	{
	case EEvsPartySort::Name: return TEXT("名前");
	case EEvsPartySort::Level: return TEXT("レベル");
	case EEvsPartySort::Squad: return TEXT("組");
	case EEvsPartySort::Role: return TEXT("役割");
	default: return TEXT("名簿の順");
	}
}

FString EvsPartyView::FilterName(int32 Filter)
{
	if (Filter >= 1 && Filter <= EvsParty::SquadCount)
	{
		return FString::Printf(TEXT("%d 組"), Filter);
	}
	return Filter == EvsParty::SquadCount + 1 ? TEXT("戦闘不能") : TEXT("全員");
}

bool EvsPartyView::Passes(const FEvsPartyMember& Member, int32 Filter)
{
	if (Filter >= 1 && Filter <= EvsParty::SquadCount)
	{
		return !Member.Protagonist && Member.Squad == Filter;
	}
	if (Filter == EvsParty::SquadCount + 1)
	{
		return Member.State == EEvsMemberState::Down;
	}
	return true;
}

TArray<int32> EvsPartyView::Rows(const FEvsPartyRoster& Roster, EEvsPartySort Sort, int32 Filter)
{
	TArray<const FEvsPartyMember*> Picked;
	for (const FEvsPartyMember& Member : Roster.Members)
	{
		if (Passes(Member, Filter))
		{
			Picked.Add(&Member);
		}
	}
	Algo::StableSort(Picked, [Sort](const FEvsPartyMember* A, const FEvsPartyMember* B)
	{
		switch (Sort)
		{
		case EEvsPartySort::Name: return A->Name < B->Name;
		case EEvsPartySort::Level: return A->Level > B->Level;
		case EEvsPartySort::Squad: return (A->Protagonist ? 0 : A->Squad) < (B->Protagonist ? 0 : B->Squad);
		case EEvsPartySort::Role: return A->Role < B->Role;
		default: return false;
		}
	});
	TArray<int32> Out;
	for (const FEvsPartyMember* Member : Picked)
	{
		Out.Add(Member->PersonId);
	}
	return Out;
}

int32 EvsPartyView::KeepSelection(const TArray<int32>& Rows, int32 SelectedPersonId)
{
	if (Rows.Contains(SelectedPersonId))
	{
		return SelectedPersonId;
	}
	return Rows.Num() > 0 ? Rows[0] : 0;
}

int32 EvsPartyView::SettleSelection(const TArray<int32>& Rows, int32 SelectedPersonId, bool& bOutLost)
{
	bOutLost = SelectedPersonId != 0 && !Rows.Contains(SelectedPersonId);
	return KeepSelection(Rows, SelectedPersonId);
}

FString EvsPartyView::LostSelectionNotice(const FString& Name)
{
	return FString::Printf(TEXT("%s は 一覧に いません"), Name.IsEmpty() ? TEXT("選んでいた人") : *Name);
}

bool EvsParty::SetAway(FEvsPartyRoster& Roster, int32 PersonId, FString& OutError)
{
	FEvsPartyMember* Member = Find(Roster, PersonId);
	if (!Member || Member->Protagonist || Member->State == EEvsMemberState::Away)
	{
		OutError = !Member ? TEXT("名簿にいません") : Member->Protagonist ? TEXT("主人公は離脱できません") : TEXT("もう離脱中です");
		return false;
	}
	Member->State = EEvsMemberState::Away;
	return true;
}

bool EvsParty::ReturnFromAway(FEvsPartyRoster& Roster, int32 PersonId, FString& OutError)
{
	FEvsPartyMember* Member = Find(Roster, PersonId);
	if (!Member || Member->State != EEvsMemberState::Away)
	{
		OutError = TEXT("離脱中の人ではありません");
		return false;
	}
	Member->State = EEvsMemberState::Active;
	return true;
}

const TCHAR* EvsParty::StateName(EEvsMemberState State)
{
	return State == EEvsMemberState::Down ? TEXT("戦闘不能") : State == EEvsMemberState::Away ? TEXT("離脱中") : TEXT("");
}

bool EvsParty::IsFarFromLeader(const FVector& LeaderCm, const FVector& MemberCm)
{
	return FVector::DistSquared2D(LeaderCm, MemberCm) > FMath::Square(FarFromLeaderCm);
}

const TCHAR* EvsParty::FarMark()
{
	return TEXT("はなれている");
}

FString EvsPartyView::DisplayName(const FEvsPartyRoster& Roster, const FEvsPartyMember& Member)
{
	int32 Same = 0;
	for (const FEvsPartyMember& Other : Roster.Members)
	{
		Same += Other.Name == Member.Name ? 1 : 0;
	}
	return Same >= 2 ? FString::Printf(TEXT("%s #%d"), *Member.Name, Member.PersonId) : Member.Name;
}

EvsPartyView::FMemberStats EvsPartyView::MemberStats(const FEvsPartyMember& Member, const FEvsUnitTypeDef* Type, const FEvsGrowthTable& Growth, const TArray<FEvsItemDef>& Items)
{
	FMemberStats Out;
	if (Type)
	{
		Out.MaxHp.Base = Type->MaxHp;
		Out.Attack.Base = Type->Attack;
		Out.Defense.Base = Type->Defense;
		Out.Agility.Base = Type->Agility;
		Out.MaxMp = Type->MaxMp;
		// 傭兵は、種類の値の代わりに階級の表の値を使う（DEC-174）。
		if (const FEvsMercRankDef* Rank = Member.bMercenary ? EvsGrowth::RankDef(Growth, Member.Rank) : nullptr)
		{
			Out.MaxHp.Base = Rank->Hp;
			Out.Attack.Base = Rank->Strength;
			Out.Defense.Base = Rank->Defense;
			Out.Agility.Base = Rank->Agility;
		}
		if (Member.Protagonist)
		{
			const EvsGrowth::FHeroGrowth Up = EvsGrowth::HeroGrowth(Member.Level);
			Out.MaxHp.Base += Up.MaxHp;
			Out.Attack.Base += Up.Attack;
			Out.Defense.Base += Up.Defense;
			Out.Agility.Base += Up.Agility;
		}
	}
	const FEvsEquipBonus Bonus = EvsEquipment::Sum(Member, Items);
	Out.MaxHp.Equip = Bonus.MaxHp;
	Out.Attack.Equip = Bonus.Attack;
	Out.Defense.Equip = Bonus.Defense;
	Out.Agility.Equip = Bonus.Agility;
	return Out;
}

FString EvsPartyView::StatText(const TCHAR* Name, const FStatLine& Line)
{
	return FString::Printf(TEXT("%s %.0f + %.0f = %.0f"), Name, Line.Base, Line.Equip, Line.Total());
}

FString EvsPartyView::LevelText(const FEvsPartyMember& Member, const FEvsGrowthTable& Growth)
{
	if (Member.Protagonist)
	{
		return Member.Level >= EvsGrowth::MaxLevel
			? FString::Printf(TEXT("Lv %d（いちばん上）"), Member.Level)
			: FString::Printf(TEXT("Lv %d（次のレベルまで あと %d）"), Member.Level, FMath::Max(0, EvsGrowth::LevelMinExp(Growth, Member.Level + 1) - Member.Exp));
	}
	const FString Rank = Member.bMercenary ? FString::Printf(TEXT("傭兵・%s　"), *EvsGrowth::RankName(Growth, Member.Rank)) : FString();
	return Rank + FString::Printf(TEXT("Lv %d（レベルは上がらない）"), Member.Level);
}
