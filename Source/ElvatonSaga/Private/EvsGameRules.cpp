#include "EvsGameRules.h"
#include "Misc/ConfigCacheIni.h"
#include "Algo/StableSort.h"
#include "JsonObjectConverter.h"
#include "InputCoreTypes.h"

DEFINE_LOG_CATEGORY(LogEvsGame);

// ---------------- 持ち物 ----------------

int32 EvsInventory::GetCount(const FEvsInventoryState& State, FName ItemId)
{
	return State.Items.FindRef(ItemId);
}

bool EvsInventory::Add(FEvsInventoryState& State, FName ItemId, int32 Count)
{
	if (ItemId.IsNone() || Count <= 0)
	{
		return false;
	}
	if (!HasRoom(State, ItemId, Count))
	{
		return false;
	}
	State.Items.FindOrAdd(ItemId) += Count;
	return true;
}

bool EvsInventory::HasRoom(const FEvsInventoryState& State, FName ItemId, int32 Count)
{
	return Count >= 0 && static_cast<int64>(GetCount(State, ItemId)) + Count <= MaxStack;
}

float EvsHud::PulseAlpha(double Now, float FlashScale)
{
	return PulseBaseAlpha + PulseSwing * FMath::Clamp(FlashScale, 0.f, 1.f) * static_cast<float>(FMath::Sin(Now * 5.0));
}

TArray<EvsHud::FNoticeLine> EvsHud::VisibleNotices(const TArray<FNoticeIn>& NewestFirst, double Now)
{
	TArray<FNoticeLine> Lines;
	FString Last;
	int32 Repeat = 0;
	double NewestAge = 0.0;
	auto Flush = [&Lines, &Last, &Repeat, &NewestAge]()
	{
		if (Repeat > 0 && Lines.Num() < NoticeLines)
		{
			FNoticeLine Line;
			Line.Text = Repeat > 1 ? FString::Printf(TEXT("%s（×%d）"), *Last, Repeat) : Last;
			const double FadeStart = NoticeSeconds - NoticeFadeSeconds;
			Line.Alpha = NewestAge <= FadeStart ? 1.f : static_cast<float>(FMath::Clamp((NoticeSeconds - NewestAge) / NoticeFadeSeconds, 0.0, 1.0));
			Lines.Add(Line);
		}
	};
	for (const FNoticeIn& Notice : NewestFirst)
	{
		const double Age = Now - Notice.PostedAt;
		if (Age > NoticeSeconds || Age < 0.0)
		{
			if (Age > NoticeSeconds)
			{
				break;	// 新しい順なので、ここから先はもっと古い
			}
			continue;
		}
		if (Repeat > 0 && Notice.Text == Last)
		{
			++Repeat;
			continue;
		}
		Flush();
		Last = Notice.Text;
		Repeat = 1;
		NewestAge = Age;
	}
	Flush();
	return Lines;
}

EvsHud::EScene EvsHud::SceneFor(bool bInBattle, bool bTalking)
{
	return bTalking ? EScene::Talk : (bInBattle ? EScene::Battle : EScene::Explore);
}

EvsHud::FShow EvsHud::ShowFor(EScene Scene)
{
	FShow Show;
	switch (Scene)
	{
	case EScene::Talk:
		Show.bFullStatus = false;
		Show.bQuests = false;
		Show.bNotices = false;
		Show.bHelp = false;
		break;
	case EScene::Battle:
		Show.bHelp = false;
		Show.bPartyHealth = true;
		break;
	default:
		break;
	}
	return Show;
}

FString EvsHud::PartyHealthLine(const TArray<FMemberHealth>& Members)
{
	if (Members.Num() == 0)
	{
		return FString();
	}
	float Hp = 0.f;
	float MaxHp = 0.f;
	const FMemberHealth* Lowest = nullptr;
	for (const FMemberHealth& Member : Members)
	{
		Hp += FMath::Max(0.f, Member.Hp);
		MaxHp += FMath::Max(0.f, Member.MaxHp);
		const float Ratio = Member.MaxHp > 0.f ? Member.Hp / Member.MaxHp : 1.f;
		const float LowestRatio = Lowest && Lowest->MaxHp > 0.f ? Lowest->Hp / Lowest->MaxHp : 2.f;
		if (!Lowest || Ratio < LowestRatio)
		{
			Lowest = &Member;
		}
	}
	const int32 Percent = Lowest && Lowest->MaxHp > 0.f ? FMath::RoundToInt32(100.f * FMath::Max(0.f, Lowest->Hp) / Lowest->MaxHp) : 100;
	return FString::Printf(TEXT("仲間の体力 %d / %d（いちばん低い %s %d%%）"), FMath::CeilToInt32(Hp), FMath::CeilToInt32(MaxHp), Lowest ? *Lowest->Name : TEXT(""), Percent);
}

FVector2D EvsBump::BlockMove(const FVector2D& HeroPos, const FVector2D& MoveDir, const TArray<FVector2D>& Enemies)
{
	FVector2D Result = MoveDir;
	for (const FVector2D& Enemy : Enemies)
	{
		const FVector2D Offset = Enemy - HeroPos;
		const double Dist = Offset.Size();
		if (Dist > BlockCm || Dist <= KINDA_SMALL_NUMBER)
		{
			continue;
		}
		const FVector2D Toward = Offset / Dist;
		const double Into = FVector2D::DotProduct(Result, Toward);
		if (Into > 0.0)
		{
			Result -= Toward * Into;	// 敵の方へ進む分だけを消す
		}
	}
	return Result;
}

FVector2D EvsInput::MoveDirection(const FVector2D& Input, float CameraYawDeg)
{
	const double Yaw = FMath::DegreesToRadians(static_cast<double>(CameraYawDeg));
	const FVector2D Forward(FMath::Cos(Yaw), FMath::Sin(Yaw));
	const FVector2D Right(-FMath::Sin(Yaw), FMath::Cos(Yaw));
	const FVector2D Wanted = Forward * Input.Y + Right * Input.X;
	return Wanted.SizeSquared() > 1.0 ? Wanted.GetSafeNormal() : Wanted;
}

bool EvsInput::ShouldPauseOnPadLost(bool bPlayingScreen, bool bCommandWindowOpen)
{
	return bPlayingScreen && !bCommandWindowOpen;
}

FString EvsInput::PadLostNotice()
{
	return TEXT("コントローラーが外れました。つなぎ直すか、キーボードでメニューを閉じると続けます");
}

float EvsCamera::ClampPitch(float PitchDeg)
{
	return FMath::Clamp(FRotator::NormalizeAxis(PitchDeg), PitchMin, PitchMax);
}

float EvsCamera::ZoomStep(float DesiredCm, float Notches)
{
	return FMath::Clamp(DesiredCm - Notches * ZoomStepCm, ArmMinCm, ArmMaxCm);
}

float EvsCamera::NextArmLength(float CurrentCm, float DesiredCm, float BlockedCm, float DeltaSec)
{
	const float Goal = BlockedCm >= 0.f ? FMath::Min(DesiredCm, BlockedCm) : DesiredCm;
	if (Goal <= CurrentCm)
	{
		return Goal;	// 壁の手前へ（または縮めた希望の距離へ）すぐ寄る
	}
	const float Alpha = FMath::Clamp(DeltaSec * ArmReturnPerSec, 0.f, 1.f);
	return FMath::Min(Goal, CurrentCm + (Goal - CurrentCm) * Alpha);
}

FRotator EvsCamera::ResetStep(const FRotator& Start, const FRotator& Target, float Alpha)
{
	const float A = FMath::Clamp(Alpha, 0.f, 1.f);
	const float StartYaw = FRotator::NormalizeAxis(Start.Yaw);
	const float YawDelta = FRotator::NormalizeAxis(Target.Yaw - StartYaw);
	const float StartPitch = ClampPitch(Start.Pitch);
	const float TargetPitch = ClampPitch(Target.Pitch);
	return FRotator(StartPitch + (TargetPitch - StartPitch) * A, FRotator::NormalizeAxis(StartYaw + YawDelta * A), 0.f);
}

FRotator EvsCamera::ResetTarget(float ActorYawDeg)
{
	return FRotator(DefaultPitch, FRotator::NormalizeAxis(ActorYawDeg), 0.f);
}

int32 EvsInteract::PickTarget(const FVector2D& From, const FVector2D& Forward, const TArray<FCandidate>& Candidates, float RadiusCm)
{
	const FVector2D Facing = Forward.GetSafeNormal();
	int32 Best = INDEX_NONE;
	double BestCost = 0.0;
	for (int32 Index = 0; Index < Candidates.Num(); ++Index)
	{
		const FVector2D Offset = Candidates[Index].Location - From;
		const double Dist = Offset.Size();
		if (Dist > RadiusCm)
		{
			continue;
		}
		// 真上・同じ場所に重なっている物は、正面にあるとみなす。向きが分からないときも角度を見ない。
		double AngleDeg = 0.0;
		if (Dist > KINDA_SMALL_NUMBER && !Facing.IsNearlyZero())
		{
			AngleDeg = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector2D::DotProduct(Offset / Dist, Facing), -1.0, 1.0)));
		}
		const double Cost = AngleDeg / AngleWeightDeg + Dist / FMath::Max(1.f, RadiusCm);
		const bool bBetter = Best == INDEX_NONE || Cost < BestCost - 1e-6
			|| (FMath::Abs(Cost - BestCost) <= 1e-6 && Candidates[Index].Name < Candidates[Best].Name);
		if (bBetter)
		{
			Best = Index;
			BestCost = Cost;
		}
	}
	return Best;
}

TArray<FEvsChestEntry> EvsChest::Contents(const FEvsChestDef& Def)
{
	if (Def.Items.Num() > 0)
	{
		return Def.Items;
	}
	FEvsChestEntry Only;
	Only.Item = Def.Item;
	Only.Count = Def.Count;
	return { Only };
}

TArray<int32> EvsChest::Receivable(const TArray<FEvsChestEntry>& Contents, const TArray<int32>& Taken, const FEvsInventoryState& Inventory)
{
	TArray<int32> Result;
	Result.Init(0, Contents.Num());
	// 同じ品の行が続いても、合わせて持ち物の空きを超えないよう、品ごとに残りの空きを数えながら配る。
	TMap<FName, int32> Room;
	for (int32 Row = 0; Row < Contents.Num(); ++Row)
	{
		const FEvsChestEntry& Entry = Contents[Row];
		const int32 Left = FMath::Max(0, Entry.Count - (Taken.IsValidIndex(Row) ? Taken[Row] : 0));
		int32& Space = Room.FindOrAdd(Entry.Item, FMath::Max(0, EvsInventory::MaxStack - EvsInventory::GetCount(Inventory, Entry.Item)));
		Result[Row] = FMath::Min(Left, Space);
		Space -= Result[Row];
	}
	return Result;
}

bool EvsChest::IsEmpty(const TArray<FEvsChestEntry>& Contents, const TArray<int32>& Taken)
{
	for (int32 Row = 0; Row < Contents.Num(); ++Row)
	{
		if ((Taken.IsValidIndex(Row) ? Taken[Row] : 0) < Contents[Row].Count)
		{
			return false;
		}
	}
	return true;
}

FName EvsChest::EmptyFlag(FName ChestId)
{
	return FName(*FString::Printf(TEXT("chest.%s"), *ChestId.ToString()));
}

FName EvsChest::TakenFlag(FName ChestId, int32 Row, int32 Count)
{
	return FName(*FString::Printf(TEXT("chest.%s.%d.%d"), *ChestId.ToString(), Row, Count));
}

double EvsDrop::Roll01(int64 Seed, int32 Index)
{
	// splitmix64。種と番号を混ぜて、上位 53 ビットを 0 以上 1 未満にする。
	uint64 X = static_cast<uint64>(Seed) + 0x9E3779B97F4A7C15ull * (static_cast<uint64>(static_cast<uint32>(Index)) + 1ull);
	X = (X ^ (X >> 30)) * 0xBF58476D1CE4E5B9ull;
	X = (X ^ (X >> 27)) * 0x94D049BB133111EBull;
	X ^= X >> 31;
	return static_cast<double>(X >> 11) / 9007199254740992.0;
}

bool EvsDrop::Rolls(int64 Seed, int32 Index, float InChance)
{
	return Roll01(Seed, Index) < static_cast<double>(InChance);
}

EvsDrop::EOutcome EvsDrop::Decide(FName DropItemId, int64 Seed, int32 Index, float InChance, const FEvsInventoryState& Inventory, bool bKeyItem)
{
	if (DropItemId.IsNone())
	{
		return EOutcome::NoItem;
	}
	if (bKeyItem && EvsInventory::GetCount(Inventory, DropItemId) > 0)
	{
		return EOutcome::Owned;
	}
	if (!Rolls(Seed, Index, InChance))
	{
		return EOutcome::Missed;
	}
	return EvsInventory::HasRoom(Inventory, DropItemId, 1) ? EOutcome::Received : EOutcome::Full;
}

bool EvsDrop::Validate(const TArray<FEvsUnitTypeDef>& UnitTypes, const TSet<FName>& ItemIds, TArray<FString>& OutErrors)
{
	const int32 Before = OutErrors.Num();
	for (const FEvsUnitTypeDef& Type : UnitTypes)
	{
		if (Type.DropItemId.IsNone())
		{
			if (!Type.DropItem.IsEmpty())
			{
				OutErrors.Add(FString::Printf(TEXT("unit_types.json: %s の dropItem「%s」に対応する dropItemId がありません（落とす品の ID を items.json の id で書いてください）"), *Type.Id.ToString(), *Type.DropItem));
			}
		}
		else if (!ItemIds.Contains(Type.DropItemId))
		{
			OutErrors.Add(FString::Printf(TEXT("unit_types.json: %s の dropItemId「%s」が items.json にありません"), *Type.Id.ToString(), *Type.DropItemId.ToString()));
		}
	}
	return OutErrors.Num() == Before;
}

bool EvsChest::Validate(const TArray<FEvsChestDef>& Chests, const TSet<FName>& ItemIds, TArray<FString>& OutErrors)
{
	const int32 Before = OutErrors.Num();
	TSet<FName> Ids;
	for (const FEvsChestDef& Chest : Chests)
	{
		bool bDuplicate = false;
		Ids.Add(Chest.Id, &bDuplicate);
		if (Chest.Id.IsNone() || bDuplicate)
		{
			OutErrors.Add(FString::Printf(TEXT("scenario_minimal.json: 宝箱の名前「%s」が空か、ほかの宝箱と重なっています"), *Chest.Id.ToString()));
		}
		for (const FEvsChestEntry& Entry : Contents(Chest))
		{
			if (!ItemIds.Contains(Entry.Item))
			{
				OutErrors.Add(FString::Printf(TEXT("scenario_minimal.json: 宝箱 %s の品物「%s」がありません"), *Chest.Id.ToString(), *Entry.Item.ToString()));
			}
			if (Entry.Count < 1 || Entry.Count > EvsInventory::MaxStack)
			{
				OutErrors.Add(FString::Printf(TEXT("scenario_minimal.json: 宝箱 %s の品物「%s」の個数 %d は 1〜%d にしてください"), *Chest.Id.ToString(), *Entry.Item.ToString(), Entry.Count, EvsInventory::MaxStack));
			}
		}
	}
	return OutErrors.Num() == Before;
}

bool EvsInventory::Remove(FEvsInventoryState& State, FName ItemId, int32 Count)
{
	if (Count <= 0)
	{
		return false;
	}
	int32* Current = State.Items.Find(ItemId);
	if (!Current || *Current < Count)
	{
		return false;
	}
	*Current -= Count;
	if (*Current == 0)
	{
		State.Items.Remove(ItemId);
	}
	return true;
}

bool EvsInventory::AddGold(FEvsInventoryState& State, int32 Amount)
{
	if (Amount <= 0)
	{
		return false;
	}
	State.Gold = static_cast<int32>(FMath::Min<int64>(static_cast<int64>(State.Gold) + Amount, MAX_int32));
	return true;
}

bool EvsInventory::SpendGold(FEvsInventoryState& State, int32 Amount)
{
	if (Amount <= 0 || State.Gold < Amount)
	{
		return false;
	}
	State.Gold -= Amount;
	return true;
}

// ---------------- 成長 ----------------

int32 EvsGrowth::LevelMinExp(const FEvsGrowthTable& Table, int32 Level)
{
	const int32 Clamped = FMath::Clamp(Level, 0, MaxLevel);
	return (Clamped == 0 || !Table.HeroLevelFirstExp.IsValidIndex(Clamped - 1)) ? 0 : Table.HeroLevelFirstExp[Clamped - 1];
}

int32 EvsGrowth::LevelForExp(const FEvsGrowthTable& Table, int32 Exp)
{
	int32 Level = 0;
	while (Level < MaxLevel && Table.HeroLevelFirstExp.IsValidIndex(Level) && Table.HeroLevelFirstExp[Level] <= Exp)
	{
		++Level;
	}
	return Level;
}

int32 EvsGrowth::AddExp(FEvsPartyMember& Member, int32 Exp, const FEvsGrowthTable& Table)
{
	if (Exp <= 0)
	{
		return 0;
	}
	Member.Level = FMath::Clamp(Member.Level, 0, MaxLevel);
	const int64 Floor = FMath::Max<int64>(Member.Exp, LevelMinExp(Table, Member.Level));
	const int32 Total = static_cast<int32>(FMath::Min<int64>(Floor + Exp, MaxExp));
	const int32 NewLevel = FMath::Max(Member.Level, LevelForExp(Table, Total));
	const int32 Gained = NewLevel - Member.Level;
	Member.Level = NewLevel;
	Member.Exp = Total;
	return Gained;
}

EvsGrowth::FHeroGrowth EvsGrowth::HeroGrowth(int32 Level)
{
	const int32 L = FMath::Clamp(Level, 0, MaxLevel);
	FHeroGrowth Out;
	Out.MaxHp = 16.f * L;
	Out.Attack = static_cast<float>((L + 1) / 2);	// 切り上げ
	Out.Defense = static_cast<float>(L / 2);		// 切り捨て
	Out.Agility = static_cast<float>(L);
	return Out;
}

// ---------------- 名簿 ----------------

FEvsPartyMember* EvsParty::Find(FEvsPartyRoster& Roster, int32 PersonId)
{
	return Roster.Members.FindByPredicate([PersonId](const FEvsPartyMember& Member) { return Member.PersonId == PersonId; });
}

const FEvsPartyMember* EvsParty::Find(const FEvsPartyRoster& Roster, int32 PersonId)
{
	return Roster.Members.FindByPredicate([PersonId](const FEvsPartyMember& Member) { return Member.PersonId == PersonId; });
}

bool EvsParty::AddMember(FEvsPartyRoster& Roster, const FEvsPersonDef& Person, FString& OutError)
{
	if (Person.PersonId <= 0)
	{
		OutError = TEXT("人物ID が正しくありません");
		return false;
	}
	if (Find(Roster, Person.PersonId))
	{
		OutError = FString::Printf(TEXT("人物 %d は既に名簿にいます"), Person.PersonId);
		return false;
	}
	if (Person.Protagonist && FindProtagonist(Roster))
	{
		OutError = TEXT("主人公は1人だけです");
		return false;
	}
	FEvsPartyMember Member;
	Member.PersonId = Person.PersonId;
	Member.Name = Person.Name;
	Member.UnitType = Person.UnitType;
	Member.Role = Person.Role;
	Member.Protagonist = Person.Protagonist;
	Member.Level = FMath::Clamp(Person.Level, 0, EvsGrowth::MaxLevel);
	Member.Weapon = Person.Weapon;	// 初期装備（DEC-220）
	Member.Bow = Person.Bow;
	Member.Shield = Person.Shield;
	Member.Armor = Person.Armor;
	Member.Helmet = Person.Helmet;
	Roster.Members.Add(Member);
	return true;
}

bool EvsParty::RemoveMember(FEvsPartyRoster& Roster, int32 PersonId, FString& OutError)
{
	const int32 Index = Roster.Members.IndexOfByPredicate([PersonId](const FEvsPartyMember& Member) { return Member.PersonId == PersonId; });
	if (Index == INDEX_NONE)
	{
		OutError = FString::Printf(TEXT("人物 %d は名簿にいません"), PersonId);
		return false;
	}
	if (Roster.Members[Index].Protagonist)
	{
		OutError = TEXT("主人公は名簿から外せません");
		return false;
	}
	Roster.Members.RemoveAt(Index);
	return true;
}

int32 EvsParty::CountByState(const FEvsPartyRoster& Roster, EEvsMemberState State)
{
	int32 Count = 0;
	for (const FEvsPartyMember& Member : Roster.Members)
	{
		Count += (Member.State == State) ? 1 : 0;
	}
	return Count;
}

bool EvsParty::RecoversAfterBattle(const FEvsPartyMember& Member)
{
	return Member.bMercenary && !Member.Protagonist && Member.State == EEvsMemberState::Active;
}

const FEvsPartyMember* EvsParty::FindProtagonist(const FEvsPartyRoster& Roster)
{
	return Roster.Members.FindByPredicate([](const FEvsPartyMember& Member) { return Member.Protagonist; });
}

bool EvsParty::SetProtagonistName(FEvsPartyRoster& Roster, const FString& Name)
{
	FEvsPartyMember* Hero = Roster.Members.FindByPredicate([](const FEvsPartyMember& Member) { return Member.Protagonist; });
	if (!Hero || Name.IsEmpty())
	{
		return false;
	}
	Hero->Name = Name;
	return true;
}

// ---------------- クエスト ----------------

FEvsQuestProgress* EvsQuest::Find(FEvsQuestLog& Log, FName QuestId)
{
	return Log.Quests.FindByPredicate([QuestId](const FEvsQuestProgress& Progress) { return Progress.Id == QuestId; });
}

const FEvsQuestProgress* EvsQuest::Find(const FEvsQuestLog& Log, FName QuestId)
{
	return Log.Quests.FindByPredicate([QuestId](const FEvsQuestProgress& Progress) { return Progress.Id == QuestId; });
}

FName EvsQuest::DoneFlagName(FName QuestId)
{
	return QuestId.IsNone() ? NAME_None : FName(*(TEXT("quest.") + QuestId.ToString()));
}

bool EvsQuest::IsOffered(const FEvsQuestLog& Log, const FEvsQuestDef& Def)
{
	if (Def.Id.IsNone())
	{
		return false;
	}
	const FEvsQuestProgress* Progress = Find(Log, Def.Id);
	if (Progress && Progress->State != EEvsQuestState::Inactive)
	{
		return false;
	}
	if (Def.RequiresQuest.IsNone())
	{
		return true;
	}
	const FEvsQuestProgress* Required = Find(Log, Def.RequiresQuest);
	return Required && Required->State == EEvsQuestState::Rewarded;
}

bool EvsQuest::Accept(FEvsQuestLog& Log, const FEvsQuestDef& Def)
{
	if (Def.Id.IsNone())
	{
		return false;
	}
	FEvsQuestProgress* Progress = Find(Log, Def.Id);
	if (!Progress)
	{
		FEvsQuestProgress New;
		New.Id = Def.Id;
		Progress = &Log.Quests.Add_GetRef(New);
	}
	if (Progress->State != EEvsQuestState::Inactive)
	{
		return false;
	}
	Progress->State = EEvsQuestState::Active;
	Progress->Count = 0;
	return true;
}

bool EvsQuest::NotifyKill(FEvsQuestLog& Log, const FEvsQuestDef& Def, FName KilledUnitType)
{
	FEvsQuestProgress* Progress = Find(Log, Def.Id);
	if (!Progress || Progress->State != EEvsQuestState::Active || Def.Kind != EEvsQuestKind::KillCount)
	{
		return false;
	}
	if (!Def.TargetUnitType.IsNone() && Def.TargetUnitType != KilledUnitType)
	{
		return false;
	}
	Progress->Count = FMath::Min(Progress->Count + 1, FMath::Max(1, Def.TargetCount));
	if (Progress->Count >= Def.TargetCount)
	{
		Progress->State = EEvsQuestState::Completed;
	}
	return true;
}

bool EvsQuest::NotifyTalk(FEvsQuestLog& Log, const FEvsQuestDef& Def, FName TalkerId)
{
	FEvsQuestProgress* Progress = Find(Log, Def.Id);
	if (!Progress || Progress->State != EEvsQuestState::Active || Def.Kind != EEvsQuestKind::Talk || TalkerId.IsNone() || Def.TargetTalker != TalkerId)
	{
		return false;
	}
	Progress->Count = 1;
	Progress->State = EEvsQuestState::Completed;
	return true;
}

bool EvsQuest::NotifyLocation(FEvsQuestLog& Log, const FEvsQuestDef& Def, const FVector2D& LocationM)
{
	FEvsQuestProgress* Progress = Find(Log, Def.Id);
	if (!Progress || Progress->State != EEvsQuestState::Active || (Def.Kind != EEvsQuestKind::Reach && Def.Kind != EEvsQuestKind::Escort))
	{
		return false;
	}
	if (FVector2D::Distance(LocationM, Def.TargetLocation) > FMath::Max(0.5f, Def.TargetRadiusM))
	{
		return false;
	}
	Progress->Count = 1;
	Progress->State = EEvsQuestState::Completed;
	return true;
}

bool EvsQuest::UpdateCollect(FEvsQuestLog& Log, const FEvsQuestDef& Def, int32 OwnedCount)
{
	FEvsQuestProgress* Progress = Find(Log, Def.Id);
	if (!Progress || Def.Kind != EEvsQuestKind::Collect
		|| (Progress->State != EEvsQuestState::Active && Progress->State != EEvsQuestState::Completed))
	{
		return false;
	}
	const int32 Target = FMath::Max(1, Def.TargetCount);
	const int32 NewCount = FMath::Clamp(OwnedCount, 0, Target);
	const EEvsQuestState NewState = NewCount >= Target ? EEvsQuestState::Completed : EEvsQuestState::Active;
	if (NewCount == Progress->Count && NewState == Progress->State)
	{
		return false;
	}
	Progress->Count = NewCount;
	Progress->State = NewState;
	return true;
}

bool EvsQuest::Validate(const TArray<FEvsQuestDef>& Defs, TArray<FString>& OutErrors)
{
	const int32 Before = OutErrors.Num();
	TMap<FName, const FEvsQuestDef*> ById;
	for (const FEvsQuestDef& Def : Defs)
	{
		if (ById.Contains(Def.Id))
		{
			OutErrors.Add(FString::Printf(TEXT("クエスト %s が二つある"), *Def.Id.ToString()));
		}
		ById.Add(Def.Id, &Def);
	}
	for (const FEvsQuestDef& Def : Defs)
	{
		const FString Id = Def.Id.ToString();
		if (!Def.RequiresQuest.IsNone() && !ById.Contains(Def.RequiresQuest))
		{
			OutErrors.Add(FString::Printf(TEXT("クエスト %s の前提 %s が無い"), *Id, *Def.RequiresQuest.ToString()));
		}
		switch (Def.Kind)
		{
		case EEvsQuestKind::Collect:
			if (Def.TargetItem.IsNone()) { OutErrors.Add(FString::Printf(TEXT("クエスト %s（集める）に品物が無い"), *Id)); }
			break;
		case EEvsQuestKind::Talk:
		case EEvsQuestKind::Escort:
			if (Def.TargetTalker.IsNone()) { OutErrors.Add(FString::Printf(TEXT("クエスト %s に相手の人が無い"), *Id)); }
			break;
		default:
			break;
		}
		// 前提をたどって自分へ戻れば輪になっている（どれも受けられない）。
		TSet<FName> Seen;
		FName Cursor = Def.RequiresQuest;
		while (!Cursor.IsNone())
		{
			if (Cursor == Def.Id)
			{
				OutErrors.Add(FString::Printf(TEXT("クエスト %s の前提が輪になっている（受けられない）"), *Id));
				break;
			}
			if (Seen.Contains(Cursor))
			{
				break;
			}
			Seen.Add(Cursor);
			const FEvsQuestDef* const* Next = ById.Find(Cursor);
			Cursor = Next ? (*Next)->RequiresQuest : NAME_None;
		}
	}
	return OutErrors.Num() == Before;
}

bool EvsQuest::ClaimReward(FEvsQuestLog& Log, const FEvsQuestDef& Def)
{
	FEvsQuestProgress* Progress = Find(Log, Def.Id);
	if (!Progress || Progress->State != EEvsQuestState::Completed)
	{
		return false;
	}
	Progress->State = EEvsQuestState::Rewarded;
	return true;
}

bool EvsQuest::ValidateLinks(const TArray<FEvsQuestDef>& Defs, const TSet<FName>& TalkerIds, const TSet<FName>& ItemIds, TArray<FString>& OutErrors)
{
	const int32 Before = OutErrors.Num();
	for (const FEvsQuestDef& Def : Defs)
	{
		const FString Id = Def.Id.ToString();
		if (Def.Giver.IsNone())
		{
			if (!Def.AutoAccept)
			{
				OutErrors.Add(FString::Printf(TEXT("クエスト %s に依頼人が無い（自動の受注でもないので、出せない）"), *Id));
			}
		}
		else if (!TalkerIds.Contains(Def.Giver))
		{
			OutErrors.Add(FString::Printf(TEXT("クエスト %s の依頼人「%s」が話せる人にいない"), *Id, *Def.Giver.ToString()));
		}
		if ((Def.Kind == EEvsQuestKind::Talk || Def.Kind == EEvsQuestKind::Escort) && !Def.TargetTalker.IsNone() && !TalkerIds.Contains(Def.TargetTalker))
		{
			OutErrors.Add(FString::Printf(TEXT("クエスト %s の相手「%s」が話せる人にいない"), *Id, *Def.TargetTalker.ToString()));
		}
		if (Def.Kind == EEvsQuestKind::Collect && !Def.TargetItem.IsNone() && !ItemIds.Contains(Def.TargetItem))
		{
			OutErrors.Add(FString::Printf(TEXT("クエスト %s の集める品物「%s」が品物にない"), *Id, *Def.TargetItem.ToString()));
		}
		if ((Def.Kind == EEvsQuestKind::Reach || Def.Kind == EEvsQuestKind::Escort) && Def.TargetRadiusM <= 0.f)
		{
			OutErrors.Add(FString::Printf(TEXT("クエスト %s の場所の半径が 0 以下"), *Id));
		}
		if (Def.RewardGold < 0 || Def.RewardExp < 0 || Def.RewardItemCount < 0)
		{
			OutErrors.Add(FString::Printf(TEXT("クエスト %s の報酬の数が負"), *Id));
		}
		if (Def.RewardItem.IsNone() != (Def.RewardItemCount <= 0))
		{
			OutErrors.Add(FString::Printf(TEXT("クエスト %s の報酬は、品物と数の片方だけで、品物が渡らない"), *Id));
		}
		if (Def.RewardItemCount > EvsInventory::MaxStack)
		{
			OutErrors.Add(FString::Printf(TEXT("クエスト %s の報酬の品物の数 %d が、持てる上限 %d を超える（渡せない）"), *Id, Def.RewardItemCount, EvsInventory::MaxStack));
		}
	}
	return OutErrors.Num() == Before;
}

bool EvsQuest::RewardFits(const FEvsInventoryState& Inventory, const FEvsQuestDef& Def)
{
	if (Def.RewardItem.IsNone() || Def.RewardItemCount <= 0)
	{
		return true;
	}
	int64 Owned = EvsInventory::GetCount(Inventory, Def.RewardItem);
	// 集める品物は、報告のときに渡すので、その分を引いた数で数える。
	if (Def.Kind == EEvsQuestKind::Collect && Def.TargetItem == Def.RewardItem)
	{
		Owned -= FMath::Max(1, Def.TargetCount);
	}
	return Owned + Def.RewardItemCount <= EvsInventory::MaxStack;
}

FString EvsQuest::ProgressLine(const FEvsQuestDef& Def, const FEvsQuestProgress& Progress, const FString& GiverName)
{
	switch (Progress.State)
	{
	case EEvsQuestState::Active:
		return (Def.Kind == EEvsQuestKind::KillCount || Def.Kind == EEvsQuestKind::Collect)
			? FString::Printf(TEXT("クエスト：%s  %d / %d"), *Def.Title, Progress.Count, Def.TargetCount)
			: FString::Printf(TEXT("クエスト：%s  進行中"), *Def.Title);
	case EEvsQuestState::Completed:
		return GiverName.IsEmpty() ? FString::Printf(TEXT("クエスト：%s  報告待ち"), *Def.Title)
			: FString::Printf(TEXT("クエスト：%s  報告待ち（%s へ）"), *Def.Title, *GiverName);
	case EEvsQuestState::Rewarded:
		return FString::Printf(TEXT("クエスト：%s  達成"), *Def.Title);
	default:
		return FString();
	}
}

// ---------------- 保存 ----------------

namespace
{
	struct FEvsKeyRow
	{
		const TCHAR* Id;
		const TCHAR* Label;
		const TCHAR* Default;
	};
	const FEvsKeyRow GKeyRows[] = {
		{ TEXT("interact"), TEXT("調べる・話す"), TEXT("E") },
		{ TEXT("potion"), TEXT("回復薬"), TEXT("Q") },
		{ TEXT("pause"), TEXT("一時停止"), TEXT("P") },
		{ TEXT("order_follow"), TEXT("号令：追従"), TEXT("One") },
		{ TEXT("order_attack"), TEXT("号令：攻撃"), TEXT("Two") },
		{ TEXT("order_hold"), TEXT("号令：待機"), TEXT("Three") },
		{ TEXT("command"), TEXT("戦闘のコマンド"), TEXT("C") },
		{ TEXT("inventory"), TEXT("持ち物"), TEXT("I") },
	};
	// 変えられないキー：移動・マウス・メニューの操作と、メニューの中だけで使う編集のキー。
	const TCHAR* GReservedKeys[] = {
		TEXT("W"), TEXT("A"), TEXT("S"), TEXT("D"), TEXT("Tab"), TEXT("Escape"), TEXT("Enter"),
		TEXT("LeftShift"), TEXT("RightShift"),	// 走る・仲間の選択を足す
		TEXT("Up"), TEXT("Down"), TEXT("Left"), TEXT("Right"), TEXT("LeftMouseButton"), TEXT("RightMouseButton"),
		TEXT("MouseX"), TEXT("MouseY"), TEXT("Mouse2D"), TEXT("MouseWheelAxis"), TEXT("MouseScrollUp"), TEXT("MouseScrollDown"),
		TEXT("MiddleMouseButton"),	// 視点を戻す（仕様書 15.05.03）
		TEXT("LeftBracket"), TEXT("RightBracket"), TEXT("N"), TEXT("F"), TEXT("Delete"), TEXT("PageUp"), TEXT("PageDown"),
		TEXT("V"), TEXT("Z"), TEXT("X"), TEXT("G"), TEXT("R"), TEXT("T"), TEXT("B"),
		TEXT("F1"), TEXT("F2"), TEXT("F3"), TEXT("F4"), TEXT("F5"), TEXT("F6"), TEXT("F7"), TEXT("F8"), TEXT("F9"), TEXT("F10"), TEXT("F11"), TEXT("F12"),
	};
}

int32 EvsSettings::KeyCount() { return UE_ARRAY_COUNT(GKeyRows); }
FName EvsSettings::KeyId(int32 Index) { return Index >= 0 && Index < KeyCount() ? FName(GKeyRows[Index].Id) : NAME_None; }
const TCHAR* EvsSettings::KeyLabel(int32 Index) { return Index >= 0 && Index < KeyCount() ? GKeyRows[Index].Label : TEXT(""); }
FName EvsSettings::KeyDefault(int32 Index) { return Index >= 0 && Index < KeyCount() ? FName(GKeyRows[Index].Default) : NAME_None; }

FString EvsSettings::KeyDisplayName(FName Key)
{
	static const TMap<FName, const TCHAR*> Names = {
		{ TEXT("SpaceBar"), TEXT("スペース") }, { TEXT("LeftShift"), TEXT("左Shift") }, { TEXT("RightShift"), TEXT("右Shift") },
		{ TEXT("LeftControl"), TEXT("左Ctrl") }, { TEXT("RightControl"), TEXT("右Ctrl") }, { TEXT("LeftAlt"), TEXT("左Alt") }, { TEXT("RightAlt"), TEXT("右Alt") },
		{ TEXT("Zero"), TEXT("0") }, { TEXT("One"), TEXT("1") }, { TEXT("Two"), TEXT("2") }, { TEXT("Three"), TEXT("3") }, { TEXT("Four"), TEXT("4") },
		{ TEXT("Five"), TEXT("5") }, { TEXT("Six"), TEXT("6") }, { TEXT("Seven"), TEXT("7") }, { TEXT("Eight"), TEXT("8") }, { TEXT("Nine"), TEXT("9") },
		{ TEXT("MiddleMouseButton"), TEXT("ホイールのクリック") }, { TEXT("ThumbMouseButton"), TEXT("マウスの横ボタン 1") }, { TEXT("ThumbMouseButton2"), TEXT("マウスの横ボタン 2") },
		{ TEXT("BackSpace"), TEXT("BackSpace") }, { TEXT("CapsLock"), TEXT("CapsLock") },
	};
	if (const TCHAR* const* Found = Names.Find(Key))
	{
		return *Found;
	}
	const FKey AsKey(Key);
	return AsKey.IsValid() ? AsKey.GetDisplayName().ToString() : Key.ToString();
}

bool EvsSettings::IsReservedKey(FName Key)
{
	for (const TCHAR* Reserved : GReservedKeys)
	{
		if (Key == FName(Reserved))
		{
			return true;
		}
	}
	return Key.IsNone();
}

FName EvsSettings::KeyFor(const FEvsSettings& Settings, int32 Index)
{
	const FName* Found = Settings.Keys.Find(KeyId(Index));
	return Found && !Found->IsNone() ? *Found : KeyDefault(Index);
}

void EvsSettings::Clamp(FEvsSettings& Settings)
{
	auto Snap = [](int32 Value, int32 Min, int32 Max) { return FMath::Clamp((Value + 5) / 10 * 10, Min, Max); };
	Settings.MasterVolume = Snap(Settings.MasterVolume, 0, 100);
	Settings.MusicVolume = Snap(Settings.MusicVolume, 0, 100);
	Settings.SfxVolume = Snap(Settings.SfxVolume, 0, 100);
	Settings.TextSize = FMath::Clamp(Settings.TextSize, 0, 2);
	Settings.CameraSpeed = Snap(Settings.CameraSpeed, 50, 200);
	Settings.FlashReduce = FMath::Clamp(Settings.FlashReduce, 0, 2);
	Settings.TalkSpeed = FMath::Clamp(Settings.TalkSpeed, 0, 2);
	// 知らない操作・変えられないキー・重なったキーは捨てる（既定に戻る）。
	TMap<FName, FName> Kept;
	TSet<FName> Used;
	for (int32 Index = 0; Index < KeyCount(); ++Index)
	{
		const FName* Key = Settings.Keys.Find(KeyId(Index));
		if (Key && !IsReservedKey(*Key) && !Used.Contains(*Key))
		{
			Kept.Add(KeyId(Index), *Key);
		}
		Used.Add(Kept.Contains(KeyId(Index)) ? Kept[KeyId(Index)] : KeyDefault(Index));
	}
	Settings.Keys = Kept;
}

bool EvsSettings::Step(FEvsSettings& Settings, int32 Row, int32 Direction)
{
	if (Direction == 0)
	{
		return false;
	}
	const int32 Sign = Direction > 0 ? 1 : -1;
	const FEvsSettings Before = Settings;
	switch (Row)
	{
	case 0: Settings.MasterVolume += 10 * Sign; break;
	case 1: Settings.MusicVolume += 10 * Sign; break;
	case 2: Settings.SfxVolume += 10 * Sign; break;
	case 3: Settings.TextSize += Sign; break;
	case 4: Settings.CameraSpeed += 10 * Sign; break;
	case 5: Settings.bInvertY = !Settings.bInvertY; break;
	case SubtitleRow: Settings.bSubtitles = !Settings.bSubtitles; break;
	case FlashRow: Settings.FlashReduce += Sign; break;
	case TalkSpeedRow: Settings.TalkSpeed += Sign; break;
	default: return false;
	}
	Clamp(Settings);
	return Settings.MasterVolume != Before.MasterVolume || Settings.MusicVolume != Before.MusicVolume || Settings.SfxVolume != Before.SfxVolume
		|| Settings.TextSize != Before.TextSize || Settings.CameraSpeed != Before.CameraSpeed || Settings.bInvertY != Before.bInvertY
		|| Settings.bSubtitles != Before.bSubtitles || Settings.FlashReduce != Before.FlashReduce || Settings.TalkSpeed != Before.TalkSpeed;
}

bool EvsSettings::ResetItem(FEvsSettings& Settings, int32 Row)
{
	const FEvsSettings Defaults;
	const FEvsSettings Before = Settings;
	switch (Row)
	{
	case 0: Settings.MasterVolume = Defaults.MasterVolume; break;
	case 1: Settings.MusicVolume = Defaults.MusicVolume; break;
	case 2: Settings.SfxVolume = Defaults.SfxVolume; break;
	case 3: Settings.TextSize = Defaults.TextSize; break;
	case 4: Settings.CameraSpeed = Defaults.CameraSpeed; break;
	case 5: Settings.bInvertY = Defaults.bInvertY; break;
	case SubtitleRow: Settings.bSubtitles = Defaults.bSubtitles; break;
	case FlashRow: Settings.FlashReduce = Defaults.FlashReduce; break;
	case TalkSpeedRow: Settings.TalkSpeed = Defaults.TalkSpeed; break;
	default:
		if (Row >= FirstKeyRow() && Row < ResetRow())
		{
			const FName Id = KeyId(Row - FirstKeyRow());
			return Settings.Keys.Remove(Id) > 0;
		}
		return false;
	}
	return Settings.MasterVolume != Before.MasterVolume || Settings.MusicVolume != Before.MusicVolume || Settings.SfxVolume != Before.SfxVolume
		|| Settings.TextSize != Before.TextSize || Settings.CameraSpeed != Before.CameraSpeed || Settings.bInvertY != Before.bInvertY
		|| Settings.bSubtitles != Before.bSubtitles || Settings.FlashReduce != Before.FlashReduce || Settings.TalkSpeed != Before.TalkSpeed;
}

float EvsSettings::FlashScale(const FEvsSettings& Settings)
{
	return Settings.FlashReduce >= 2 ? 0.f : Settings.FlashReduce == 1 ? 0.35f : 1.f;
}

double EvsSettings::WeatherTransitionScale(const FEvsSettings& Settings)
{
	return Settings.FlashReduce >= 2 ? 6.0 : Settings.FlashReduce == 1 ? 3.0 : 1.0;
}

bool EvsSettings::Cycle(FEvsSettings& Settings, int32 Row)
{
	if (Row < 0 || Row >= ValueRowCount)
	{
		return false;
	}
	if (Step(Settings, Row, 1))
	{
		return true;
	}
	// いちばん上だったので、最小へ戻す（反転の行は Step で必ず変わるので、ここへは来ない）。
	while (Step(Settings, Row, -1))
	{
	}
	return true;
}

float EvsSettings::TextScale(const FEvsSettings& Settings)
{
	return Settings.TextSize >= 2 ? 1.5f : Settings.TextSize == 1 ? 1.25f : 1.f;
}

FString EvsSettings::ValueText(const FEvsSettings& Settings, int32 Row)
{
	switch (Row)
	{
	case 0: return FString::Printf(TEXT("全体の音量　%d"), Settings.MasterVolume);
	case 1: return FString::Printf(TEXT("曲の音量　%d"), Settings.MusicVolume);
	case 2: return FString::Printf(TEXT("効果音の音量　%d"), Settings.SfxVolume);
	case 3: return FString::Printf(TEXT("文字の大きさ　%s"), Settings.TextSize >= 2 ? TEXT("とても大きい") : Settings.TextSize == 1 ? TEXT("大きい") : TEXT("ふつう"));
	case 4: return FString::Printf(TEXT("カメラの速さ　%d%%"), Settings.CameraSpeed);
	case 5: return FString::Printf(TEXT("マウスの上下　%s"), Settings.bInvertY ? TEXT("反対") : TEXT("ふつう"));
	case SubtitleRow: return FString::Printf(TEXT("音の字幕（お知らせの行に出す）　%s"), Settings.bSubtitles ? TEXT("出す") : TEXT("出さない"));
	case FlashRow: return FString::Printf(TEXT("点滅・光の明滅　%s"), Settings.FlashReduce >= 2 ? TEXT("止める") : Settings.FlashReduce == 1 ? TEXT("弱める") : TEXT("ふつう"));
	case TalkSpeedRow: return FString::Printf(TEXT("会話の文字の速さ　%s"), Settings.TalkSpeed >= 2 ? TEXT("すぐ") : Settings.TalkSpeed == 1 ? TEXT("ふつう") : TEXT("ゆっくり"));
	default: break;
	}
	if (Row >= FirstKeyRow() && Row < ResetRow())
	{
		const int32 Index = Row - FirstKeyRow();
		return FString::Printf(TEXT("%s　%s"), KeyLabel(Index), *KeyDisplayName(KeyFor(Settings, Index)));
	}
	return Row == ResetRow() ? FString(TEXT("すべて既定に戻す"))
		: Row == CancelRow() ? FString(TEXT("取り消して閉じる（開いたときの値へ戻す）"))
		: Row == TitleRow() ? FString(TEXT("題名へ戻る（記録していない進み具合は失われる）")) : FString();
}

bool EvsSettings::Same(const FEvsSettings& A, const FEvsSettings& B)
{
	if (A.MasterVolume != B.MasterVolume || A.MusicVolume != B.MusicVolume || A.SfxVolume != B.SfxVolume || A.TextSize != B.TextSize
		|| A.CameraSpeed != B.CameraSpeed || A.bInvertY != B.bInvertY || A.bSubtitles != B.bSubtitles || A.FlashReduce != B.FlashReduce || A.TalkSpeed != B.TalkSpeed
		|| A.Keys.Num() != B.Keys.Num())
	{
		return false;
	}
	for (const TPair<FName, FName>& Pair : A.Keys)
	{
		const FName* Other = B.Keys.Find(Pair.Key);
		if (!Other || *Other != Pair.Value)
		{
			return false;
		}
	}
	return true;
}

FString EvsSettings::RowLabel(int32 Row)
{
	switch (Row)
	{
	case 0: return TEXT("全体の音量");
	case 1: return TEXT("曲の音量");
	case 2: return TEXT("効果音の音量");
	case 3: return TEXT("文字の大きさ");
	case 4: return TEXT("カメラの速さ");
	case 5: return TEXT("マウスの上下");
	case SubtitleRow: return TEXT("音の字幕");
	case FlashRow: return TEXT("点滅・光の明滅");
	case TalkSpeedRow: return TEXT("会話の文字の速さ");
	default: break;
	}
	return Row >= FirstKeyRow() && Row < ResetRow() ? FString(KeyLabel(Row - FirstKeyRow())) : FString();
}

bool EvsSettings::Bind(FEvsSettings& Settings, int32 Index, FName Key, FString& OutError)
{
	if (Index < 0 || Index >= KeyCount())
	{
		return false;
	}
	if (IsReservedKey(Key))
	{
		OutError = FString::Printf(TEXT("%s は変えられないキーです（移動やメニューで使う）"), *KeyDisplayName(Key));
		return false;
	}
	for (int32 Other = 0; Other < KeyCount(); ++Other)
	{
		if (Other != Index && KeyFor(Settings, Other) == Key)
		{
			OutError = FString::Printf(TEXT("%s は「%s」で使っています"), *KeyDisplayName(Key), KeyLabel(Other));
			return false;
		}
	}
	if (Key == KeyDefault(Index))
	{
		Settings.Keys.Remove(KeyId(Index));
	}
	else
	{
		Settings.Keys.Add(KeyId(Index), Key);
	}
	return true;
}

bool EvsSettings::ToJson(const FEvsSettings& Settings, FString& OutJson)
{
	return FJsonObjectConverter::UStructToJsonObjectString(Settings, OutJson, 0, 0, 0, nullptr, true);
}

bool EvsSettings::FromJson(const FString& Json, FEvsSettings& OutSettings)
{
	FEvsSettings Parsed;
	if (!FJsonObjectConverter::JsonObjectStringToUStruct(Json, &Parsed, 0, 0))
	{
		return false;
	}
	Clamp(Parsed);
	OutSettings = Parsed;
	return true;
}

FString EvsSave::SlotBaseName(int32 Index)
{
	if (Index >= 0 && Index < ManualSlotCount)
	{
		return FString::Printf(TEXT("slot%d"), Index + 1);
	}
	return Index == AutoSlotIndex ? FString(TEXT("auto")) : FString();
}

FEvsSaveSummary EvsSave::Summarize(const FEvsSaveData& Data)
{
	FEvsSaveSummary Summary;
	Summary.bExists = true;
	Summary.bReadable = true;
	Summary.SavedAt = Data.SavedAt;
	Summary.PlayTimeSec = Data.PlayTimeSec;
	if (const FEvsPartyMember* Hero = Data.Roster.Members.FindByPredicate([](const FEvsPartyMember& M) { return M.Protagonist; }))
	{
		Summary.HeroName = Hero->Name;
		Summary.HeroLevel = Hero->Level;
	}
	return Summary;
}

bool EvsSave::ToJson(const FEvsSaveData& Data, FString& OutJson)
{
	return FJsonObjectConverter::UStructToJsonObjectString(Data, OutJson, 0, 0, 0, nullptr, true);
}

bool EvsSave::FromJson(const FString& Json, FEvsSaveData& OutData, FString& OutError)
{
	FEvsSaveData Data;
	Data.FormatVersion = 0;
	if (!FJsonObjectConverter::JsonObjectStringToUStruct(Json, &Data, 0, 0))
	{
		OutError = TEXT("保存データを解釈できません（壊れている可能性があります）");
		return false;
	}
	if (Data.FormatVersion <= 0)
	{
		OutError = TEXT("保存データに版の番号がありません");
		return false;
	}
	if (Data.FormatVersion > CurrentFormatVersion)
	{
		OutError = FString::Printf(TEXT("保存データの版（%d）が、この版が対応する %d より新しいため読めません"), Data.FormatVersion, CurrentFormatVersion);
		return false;
	}
	// 直せる食い違い（組が 1〜4 の外・同じ人物ID の二重・主人公の個別の号令）は直して読む。直さないと、組に入らない人（組への号令が届かない）が出る。
	if (const int32 Repaired = EvsParty::Repair(Data.Roster); Repaired > 0)
	{
		UE_LOG(LogEvsGame, Warning, TEXT("保存データの名簿の食い違いを %d 件直して読みました（組の範囲・二重の人物・主人公の号令）"), Repaired);
	}
	if (!EvsParty::FindProtagonist(Data.Roster))
	{
		OutError = TEXT("保存データに主人公がいません");
		return false;
	}
	if (const int32 Clamped = ClampValues(Data); Clamped > 0)
	{
		UE_LOG(LogEvsGame, Warning, TEXT("保存データのありえない値を %d 件、範囲へ収めて読みました（お金・品の数・クエストの数・レベル・経験値など）"), Clamped);
	}
	OutData = MoveTemp(Data);
	return true;
}

int32 EvsSave::ClampValues(FEvsSaveData& Data)
{
	int32 Fixed = 0;
	auto Fix = [&Fixed](auto& Value, auto Low, auto High)
	{
		const auto Clamped = FMath::Clamp(Value, Low, High);
		if (Clamped != Value)
		{
			Value = Clamped;
			++Fixed;
		}
	};
	Fix(Data.Inventory.Gold, 0, TNumericLimits<int32>::Max());
	for (auto It = Data.Inventory.Items.CreateIterator(); It; ++It)
	{
		if (It->Value <= 0)
		{
			It.RemoveCurrent();
			++Fixed;
			continue;
		}
		Fix(It->Value, 1, EvsInventory::MaxStack);
	}
	for (FEvsQuestProgress& Quest : Data.QuestLog.Quests)
	{
		Fix(Quest.Count, 0, TNumericLimits<int32>::Max());
	}
	for (FEvsPartyMember& Member : Data.Roster.Members)
	{
		Fix(Member.Level, 0, EvsGrowth::MaxLevel);
		Fix(Member.Exp, 0, EvsGrowth::MaxExp);
		Fix(Member.RankExp, 0, TNumericLimits<int32>::Max());
		Fix(Member.Rank, 1, EvsGrowth::MaxRank);
		Fix(Member.PoisonLevel, 0, TNumericLimits<int32>::Max());
	}
	Fix(Data.PlayTimeSec, 0.0, TNumericLimits<double>::Max());
	Fix(Data.DayIndex, 0, TNumericLimits<int32>::Max());
	Fix(Data.ChapterStep, 0, TNumericLimits<int32>::Max());
	return Fixed;
}

// ---------------- 人物の生成 ----------------

FEvsUnitSpawnParams EvsGameplay::MakeSpawnParams(const FEvsUnitTypeDef& Type, int32 TypeIndex, int32 Level, int32 BehaviorIndex, const FEvsEquipBonus& Bonus, float ScaleIn)
{
	const float Scale = ScaleIn >= 0.f ? ScaleIn : 1.f;
	FEvsUnitSpawnParams Params;
	Params.TypeIndex = TypeIndex;
	Params.Team = Type.Team;
	Params.MaxHp = Type.MaxHp * Scale + Bonus.MaxHp;
	Params.Attack = Type.Attack * Scale + Bonus.Attack;
	Params.Defense = Type.Defense * Scale + Bonus.Defense;
	Params.Agility = Type.Agility * Scale + Bonus.Agility;
	Params.RangeCm = Type.RangeM * 100.f;
	if (Bonus.BowRangeM > 0.f)
	{
		// 弓を持つ（DEC-174）：遠くの攻撃は弓の距離と強さ（剣・杖の分は入れない）。剣も持てば、近くは剣で斬る。
		Params.RangeCm = Bonus.BowRangeM * 100.f;
		Params.Attack = Type.Attack * Scale + (Bonus.Attack - Bonus.WeaponAttack) + Bonus.BowAttack;
		Params.MeleeAttack = Bonus.bHasWeapon ? Type.Attack * Scale + Bonus.Attack : 0.f;
		Params.MeleeRangeCm = FMath::Max(Type.RangeM, 1.5f) * 100.f;
	}
	Params.IntervalSec = Type.IntervalSec;
	Params.SpeedCm = Type.SpeedM * 100.f;
	Params.RadiusCm = Type.RadiusM * 100.f;
	Params.AggroCm = Type.AggroM * 100.f;
	Params.HealPower = Type.HealPower * Scale;
	Params.HealCooldownSec = Type.HealCooldownSec;
	Params.ResistFire = Type.ResistFire;
	Params.ResistIce = Type.ResistIce;
	Params.SpellPower = Type.SpellPower;
	Params.SpellRadiusCm = Type.SpellRadiusM * 100.f;
	Params.SpellRangeCm = Type.SpellRangeM * 100.f;
	Params.SpellCooldownSec = Type.SpellCooldownSec;
	Params.MaxMp = Type.MaxMp;
	Params.SpellMpCost = Type.SpellMpCost;
	Params.SpellElement = Type.SpellElement;
	Params.SpellStatus = Type.SpellStatus;
	Params.SpellStatusSec = Type.SpellStatusSec;
	Params.SpellStatusMagnitude = Type.SpellStatusMagnitude;
	Params.HitPoisonLevel = Type.PoisonLevel;	// 原作の図鑑で毒を持つ敵は、攻撃が当たると毒にする（DEC-209）
	Params.bDeathGaze = Type.DeathGaze;	// デスアイの即死の目
	Params.bGazeProof = Bonus.bGazeProof;	// 即死の目を必ず防ぐ防具（せいなるマント）
	// 説明書にある敵の性質（仕様書 05.07.04）。ふつうの人物は倍率 1 なので変わらない。
	Params.SpeedCm *= Type.WalkSpeedScale;
	Params.IntervalSec *= Type.IntervalScale;
	Params.Attack *= Type.DealtDamageScale;
	Params.MeleeAttack *= Type.DealtDamageScale;
	if (Type.SoundRangeM > 0.f)
	{
		Params.RangeCm = FMath::Max(Params.RangeCm, Type.SoundRangeM * 100.f);	// 離れた所へ届く音の攻撃
		Params.bSonic = true;
	}
	if (Type.EyeShotRangeM > 0.f)
	{
		// 分裂した目の弾（デスアイ）：遠くへは弾（矢と同じ仕組み・攻撃力は倍率を掛ける）、近くは体当たり（もとの攻撃力）。
		// 剣も持つ扱い（MeleeAttack > 0）にして、近づかれても下がらないようにする。
		const float BodyAttack = Params.MeleeAttack > 0.f ? Params.MeleeAttack : Params.Attack;
		Params.MeleeAttack = BodyAttack;
		Params.MeleeRangeCm = FMath::Max(Params.MeleeRangeCm, FMath::Max(Type.RangeM, 1.5f) * 100.f);
		Params.Attack = BodyAttack * Type.EyeShotDamageScale;
		Params.RangeCm = FMath::Max(Params.RangeCm, Type.EyeShotRangeM * 100.f);
	}
	Params.LeashCm = Type.LeashM * 100.f;
	Params.AggroKeepScale = Type.AggroKeepScale;
	Params.StillAggroScale = Type.StillAggroScale;
	Params.HiddenRevealCm = Type.HiddenRevealM * 100.f;
	Params.bStationary = Type.Stationary;
	Params.DefenseEffectScale = Type.DefenseEffectScale;
	Params.BackDamageScale = Type.BackDamageScale;
	Params.SpellStartCm = Type.SpellStartM * 100.f;
	Params.BehaviorIndex = BehaviorIndex;
	return Params;
}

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
			if (Service.Price < 0)
			{
				OutErrors.Add(FString::Printf(TEXT("施設 %s の値段が負"), *Id));
			}
			break;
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

// ---------------- EvsTalkWindow ----------------

namespace
{
	// 行の頭に置かない字（句読点・閉じかっこ・のばす棒など）。
	bool TalkIsNoLineHead(TCHAR C)
	{
		static const TCHAR* Chars = TEXT("、。，．,.」』）)】〉》！？!?ー…‥・ぁぃぅぇぉっゃゅょァィゥェォッャュョ");
		for (const TCHAR* P = Chars; *P; ++P)
		{
			if (*P == C)
			{
				return true;
			}
		}
		return false;
	}

	int32 TalkCountShownChars(const FString& Page)
	{
		int32 Count = 0;
		for (const TCHAR C : Page)
		{
			Count += C == TEXT('\n') ? 0 : 1;
		}
		return Count;
	}
}

double EvsTalkWindow::CharsPerSecond(int32 TalkSpeed)
{
	return TalkSpeed >= 2 ? 0.0 : TalkSpeed == 0 ? 15.0 : 30.0;
}

TArray<FString> EvsTalkWindow::SplitPages(const FString& Text, int32 InCharsPerLine, int32 InLinesPerPage)
{
	const int32 PerLine = FMath::Max(1, InCharsPerLine);
	const int32 PerPage = FMath::Max(1, InLinesPerPage);
	// 改行と字数で行に分ける。
	TArray<FString> Rows;
	FString Row;
	bool bRowOpen = false;
	for (int32 Index = 0; Index < Text.Len(); ++Index)
	{
		const TCHAR C = Text[Index];
		if (C == TEXT('\r'))
		{
			continue;
		}
		if (C == TEXT('\n'))
		{
			Rows.Add(Row);
			Row.Reset();
			bRowOpen = false;
			continue;
		}
		// 字数を超えたら折る。ただし行の頭に置かない字は、いまの行の終わりに付ける。
		if (Row.Len() >= PerLine && !TalkIsNoLineHead(C))
		{
			Rows.Add(Row);
			Row.Reset();
		}
		Row.AppendChar(C);
		bRowOpen = true;
	}
	if (bRowOpen || Rows.Num() == 0 || !Row.IsEmpty())
	{
		Rows.Add(Row);
	}
	TArray<FString> Pages;
	for (int32 Start = 0; Start < Rows.Num(); Start += PerPage)
	{
		FString Page;
		for (int32 Index = Start; Index < FMath::Min(Start + PerPage, Rows.Num()); ++Index)
		{
			if (Index > Start)
			{
				Page.AppendChar(TEXT('\n'));
			}
			Page += Rows[Index];
		}
		Pages.Add(Page);
	}
	return Pages;
}

namespace
{
	void TalkShowLine(EvsTalkWindow::FState& State, int32 Line, double Now)
	{
		State.Line = Line;
		State.Pages = EvsTalkWindow::SplitPages(State.Lines[Line].Text);
		State.Page = 0;
		State.PageShownAt = Now;
		State.bRevealAll = false;
	}
}

bool EvsTalkWindow::Open(FState& State, const TArray<FLine>& Lines, double Now, double CharsPerSec)
{
	if (Lines.Num() == 0)
	{
		return false;
	}
	State = FState();
	State.Lines = Lines;
	State.CharsPerSec = CharsPerSec;
	TalkShowLine(State, 0, Now);
	return true;
}

void EvsTalkWindow::Close(FState& State)
{
	State = FState();
}

int32 EvsTalkWindow::VisibleChars(const FState& State, double Now)
{
	if (!State.IsOpen() || !State.Pages.IsValidIndex(State.Page))
	{
		return 0;
	}
	const int32 Total = TalkCountShownChars(State.Pages[State.Page]);
	if (State.bRevealAll || State.CharsPerSec <= 0.0)
	{
		return Total;
	}
	const double Elapsed = FMath::Max(0.0, Now - State.PageShownAt);
	// 小さな余裕を足す：0.3 秒 × 毎秒 10 字が小数の誤差で 2.999… になり、1 字足りなくならないように。
	return static_cast<int32>(FMath::Min<double>(Total, FMath::FloorToDouble(Elapsed * State.CharsPerSec + 1e-6)));
}

FString EvsTalkWindow::VisibleText(const FState& State, double Now)
{
	const int32 Shown = VisibleChars(State, Now);
	if (Shown <= 0)
	{
		return FString();
	}
	const FString& Page = State.Pages[State.Page];
	FString Out;
	int32 Count = 0;
	for (const TCHAR C : Page)
	{
		if (C == TEXT('\n'))
		{
			Out.AppendChar(C);
			continue;
		}
		if (Count >= Shown)
		{
			break;
		}
		Out.AppendChar(C);
		++Count;
	}
	return Out;
}

bool EvsTalkWindow::IsPageDone(const FState& State, double Now)
{
	return State.IsOpen() && State.Pages.IsValidIndex(State.Page) && VisibleChars(State, Now) >= TalkCountShownChars(State.Pages[State.Page]);
}

EvsTalkWindow::EStep EvsTalkWindow::Advance(FState& State, double Now)
{
	if (!State.IsOpen() || Now - State.PageShownAt < InputGuardSec)
	{
		return EStep::Ignored;
	}
	if (!IsPageDone(State, Now))
	{
		State.bRevealAll = true;
		return EStep::ShowAll;
	}
	if (State.Page + 1 < State.Pages.Num())
	{
		++State.Page;
		State.PageShownAt = Now;
		State.bRevealAll = false;
		return EStep::NextPage;
	}
	if (State.Line + 1 < State.Lines.Num())
	{
		TalkShowLine(State, State.Line + 1, Now);
		return EStep::NextLine;
	}
	Close(State);
	return EStep::Closed;
}

void EvsTalkWindow::AddHistory(TArray<FLine>& History, const FLine& Line)
{
	History.Add(Line);
	if (History.Num() > HistoryMax)
	{
		History.RemoveAt(0, History.Num() - HistoryMax);
	}
}

bool EvsTalkWindow::ShouldBumpTalk(const FVector2D& HeroPos, const FVector2D& MoveDir, const FVector2D& TalkerPos, bool bArmed)
{
	if (!bArmed || MoveDir.IsNearlyZero())
	{
		return false;
	}
	const FVector2D ToTalker = TalkerPos - HeroPos;
	const double Distance = ToTalker.Size();
	if (Distance > BumpTalkCm)
	{
		return false;
	}
	// 重なるほど近ければ、向きは問わない。
	if (Distance < 1.0)
	{
		return true;
	}
	return FVector2D::DotProduct(MoveDir.GetSafeNormal(), ToTalker / Distance) >= BumpFacingCos;
}

// ---------------- EvsDialogue ----------------

int32 EvsDialogue::CountStoryFlags(const TArray<FName>& Flags)
{
	int32 Count = 0;
	for (const FName Flag : Flags)
	{
		Count += Flag.ToString().StartsWith(TEXT("story.")) ? 1 : 0;
	}
	return Count;
}

bool EvsDialogue::ValidateTalkers(const TArray<FEvsTalkerDef>& Talkers, TArray<FString>& OutErrors)
{
	const int32 Before = OutErrors.Num();
	TSet<FName> TalkerIds;
	for (const FEvsTalkerDef& Talker : Talkers)
	{
		const FString Id = Talker.Id.ToString();
		bool bAlready = false;
		TalkerIds.Add(Talker.Id, &bAlready);
		if (Talker.Id.IsNone() || bAlready)
		{
			OutErrors.Add(FString::Printf(TEXT("話せる人の ID が空か重複している: %s"), *Id));
		}
		if (Talker.Name.IsEmpty())
		{
			OutErrors.Add(FString::Printf(TEXT("話せる人 %s の名前（話者）が空"), *Id));
		}
		static const TSet<FName> Looks = { TEXT("pin"), TEXT("well"), TEXT("gate"), TEXT("light"), TEXT("stairs"), TEXT("stars"), TEXT("wellclear") };
		if (!Talker.Look.IsNone() && !Looks.Contains(Talker.Look))
		{
			OutErrors.Add(FString::Printf(TEXT("話せる人 %s の見た目（look）「%s」は、空か pin・well・wellclear・gate・light・stairs・stars にしてください"), *Id, *Talker.Look.ToString()));
		}
		if (!Talker.Dungeon.IsEmpty() && (!Talker.Town.IsEmpty() || (Talker.Spot != TEXT("entrance") && Talker.Spot != TEXT("mid") && Talker.Spot != TEXT("far"))))
		{
			OutErrors.Add(FString::Printf(TEXT("話せる人 %s はダンジョンの中に立つので、town を書かず、spot を entrance・mid・far のどれかにしてください"), *Id));
		}
	}
	return OutErrors.Num() == Before;
}

// ---------------- EvsBehaviorEdit ----------------

FEvsBehaviorEditTypes EvsBehaviorEdit::MakeTypes(const TArray<FEvsUnitTypeDef>& UnitTypes, const TArray<FEvsSpellDef>* SpellDefs)
{
	FEvsBehaviorEditTypes Types;
	for (const FEvsUnitTypeDef& Type : UnitTypes)
	{
		Types.Names.Add(Type.Id, Type.Name);
		if (Type.Team == EEvsTeam::Enemy)
		{
			Types.EnemyTypes.Add(Type.Id);
		}
	}
	if (SpellDefs)
	{
		for (const FEvsSpellDef& Spell : *SpellDefs)
		{
			if (!Spell.Travel.IsNone())
			{
				continue;	// 移動の魔法（フライ）は、戦闘の行動に選べない
			}
			Types.Spells.Add(Spell.Id);
			Types.SpellNames.Add(Spell.Id, Spell.Name);
		}
	}
	return Types;
}

const TCHAR* EvsBehaviorEdit::ActionName(EEvsAction Action)
{
	switch (Action)
	{
	case EEvsAction::AttackNearest: return TEXT("近い敵を攻撃する");
	case EEvsAction::AttackWeakest: return TEXT("いちばん弱った敵を攻撃する");
	case EEvsAction::Retreat: return TEXT("下がる（敵から離れる）");
	case EEvsAction::FollowLeader: return TEXT("主人公に付いていく");
	case EEvsAction::HoldPosition: return TEXT("その場で待つ");
	case EEvsAction::HealWeakestAlly: return TEXT("弱った味方を回復する");
	case EEvsAction::CastSpell: return TEXT("魔法を使う");
	case EEvsAction::CureAlly: return TEXT("状態異常の味方を治す");
	case EEvsAction::BuffAllies: return TEXT("近くの味方を強める");
	case EEvsAction::None:
	default: return TEXT("何もしない");
	}
}

FString EvsBehaviorEdit::ConditionText(const FEvsBehaviorBlock& Block, const FEvsBehaviorEditTypes* Types)
{
	switch (Block.Condition)
	{
	case EEvsCondition::SelfMpBelow: return FString::Printf(TEXT("自分の MP が %.0f%% 未満"), Block.Param);
	case EEvsCondition::EnemiesAtLeast: return FString::Printf(TEXT("10m 以内の敵が %d 人以上"), FMath::RoundToInt32(Block.Param));
	case EEvsCondition::AllyHasStatus: return TEXT("近くの味方が状態異常にかかっている");
	case EEvsCondition::NearestEnemyTypeIs:
	{
		const FString* Name = Types ? Types->Names.Find(Block.EnemyType) : nullptr;
		return FString::Printf(TEXT("いちばん近い敵が「%s」"), Name ? **Name : (Block.EnemyType.IsNone() ? TEXT("（未設定）") : *Block.EnemyType.ToString()));
	}
	case EEvsCondition::EnemyWithin: return FString::Printf(TEXT("敵が %.0fm 以内にいる"), Block.Param);
	case EEvsCondition::SelfHpBelow: return FString::Printf(TEXT("自分の体力が %.0f%% 未満"), Block.Param);
	case EEvsCondition::AllyHpBelow: return FString::Printf(TEXT("近くの味方の体力が %.0f%% 未満"), Block.Param);
	case EEvsCondition::OrderIs:
	{
		const EEvsPartyOrder Order = static_cast<EEvsPartyOrder>(FMath::RoundToInt32(Block.Param));
		return FString::Printf(TEXT("号令が「%s」"), Order == EEvsPartyOrder::Attack ? TEXT("攻撃") : (Order == EEvsPartyOrder::Hold ? TEXT("待機") : TEXT("追従")));
	}
	case EEvsCondition::Always:
	default: return TEXT("常に");
	}
}

namespace
{
	void FlattenInto(const FEvsBehaviorProgram& Program, const TArray<int32>& Ids, int32 Depth, TArray<FEvsBlockLine>& Out, TSet<int32>& Visited, const FEvsBehaviorEditTypes* Types)
	{
		for (const int32 Id : Ids)
		{
			const FEvsBehaviorBlock* Block = Program.Blocks.FindByPredicate([Id](const FEvsBehaviorBlock& B) { return B.Id == Id; });
			if (!Block || Visited.Contains(Id) || Depth > 8)
			{
				continue;	// 壊れたプログラムでも止まらないように（正しさは Compile が確かめる）
			}
			Visited.Add(Id);
			if (Block->Kind == EEvsBlockKind::If)
			{
				Out.Add({ Id, Depth, FString::Printf(TEXT("もし %s なら"), *EvsBehaviorEdit::ConditionText(*Block, Types)) });
				FlattenInto(Program, Block->Then, Depth + 1, Out, Visited, Types);
				if (Block->Else.Num() > 0)
				{
					Out.Add({ -1, Depth, TEXT("そうでなければ") });
					FlattenInto(Program, Block->Else, Depth + 1, Out, Visited, Types);
				}
			}
			else if (Block->Action == EEvsAction::CastSpell)
			{
				// 唱える魔法を添える（DEC-213）。選んでいなければ自動。
				const FString* SpellName = (Types && !Block->Spell.IsNone()) ? Types->SpellNames.Find(Block->Spell) : nullptr;
				const FString Which = Block->Spell.IsNone() ? FString(TEXT("自動")) : (SpellName ? *SpellName : Block->Spell.ToString());
				Out.Add({ Id, Depth, FString::Printf(TEXT("%s（%s）"), EvsBehaviorEdit::ActionName(Block->Action), *Which) });
			}
			else
			{
				Out.Add({ Id, Depth, EvsBehaviorEdit::ActionName(Block->Action) });
			}
		}
	}
}

TArray<FEvsBlockLine> EvsBehaviorEdit::Flatten(const FEvsBehaviorProgram& Program, const FEvsBehaviorEditTypes* Types)
{
	TArray<FEvsBlockLine> Lines;
	TSet<int32> Visited;
	FlattenInto(Program, Program.Root, 0, Lines, Visited, Types);
	return Lines;
}

bool EvsBehaviorEdit::ChangeBlock(FEvsBehaviorProgram& Program, int32 BlockId, FString& OutDescription, const FEvsBehaviorEditTypes* Types)
{
	FEvsBehaviorBlock* Block = Program.Blocks.FindByPredicate([BlockId](const FEvsBehaviorBlock& B) { return B.Id == BlockId; });
	if (!Block)
	{
		OutDescription = TEXT("ブロックを選んでください");
		return false;
	}
	const FEvsBehaviorBlock Before = *Block;
	if (Block->Kind == EEvsBlockKind::Action)
	{
		static const EEvsAction Order[] = { EEvsAction::AttackNearest, EEvsAction::AttackWeakest, EEvsAction::FollowLeader, EEvsAction::HoldPosition, EEvsAction::HealWeakestAlly, EEvsAction::CureAlly, EEvsAction::BuffAllies, EEvsAction::CastSpell, EEvsAction::Retreat };
		int32 Index = 0;
		for (int32 I = 0; I < UE_ARRAY_COUNT(Order); ++I)
		{
			Index = (Order[I] == Block->Action) ? I : Index;
		}
		// 実装済みの行動だけを選ぶ（未実装の行動を選べるようにしない）。
		for (int32 Step = 1; Step <= UE_ARRAY_COUNT(Order); ++Step)
		{
			const EEvsAction Next = Order[(Index + Step) % UE_ARRAY_COUNT(Order)];
			if (EvsBehavior::IsActionSupported(Next))
			{
				Block->Action = Next;
				break;
			}
		}
		OutDescription = FString::Printf(TEXT("行動を「%s」→「%s」に変えた"), ActionName(Before.Action), ActionName(Block->Action));
	}
	else if (Block->Condition == EEvsCondition::EnemyWithin || Block->Condition == EEvsCondition::SelfHpBelow || Block->Condition == EEvsCondition::AllyHpBelow
		|| Block->Condition == EEvsCondition::SelfMpBelow)
	{
		Block->Param = Block->Param + 10.f > 100.f ? 10.f : FMath::RoundToFloat((Block->Param + 10.f) / 10.f) * 10.f;
		OutDescription = FString::Printf(TEXT("条件を「%s」→「%s」に変えた"), *ConditionText(Before, Types), *ConditionText(*Block, Types));
	}
	else if (Block->Condition == EEvsCondition::EnemiesAtLeast)
	{
		// 敵の数は 1 → 2 → … → 10 → 1 と回す。
		Block->Param = static_cast<float>(FMath::RoundToInt32(Block->Param) % 10 + 1);
		OutDescription = FString::Printf(TEXT("条件を「%s」→「%s」に変えた"), *ConditionText(Before, Types), *ConditionText(*Block, Types));
	}
	else if (Block->Condition == EEvsCondition::NearestEnemyTypeIs)
	{
		if (!Types || Types->EnemyTypes.Num() == 0)
		{
			OutDescription = TEXT("敵の種類の一覧が無いので、変えられません");
			return false;
		}
		// 敵の種類を、マスターデータの並び順で次へ回す。
		const int32 Index = Types->EnemyTypes.IndexOfByKey(Block->EnemyType);
		Block->EnemyType = Types->EnemyTypes[(Index + 1) % Types->EnemyTypes.Num()];
		OutDescription = FString::Printf(TEXT("条件を「%s」→「%s」に変えた"), *ConditionText(Before, Types), *ConditionText(*Block, Types));
	}
	else if (Block->Condition == EEvsCondition::OrderIs)
	{
		// 号令は 追従 → 攻撃 → 待機 → 追従 と回す。
		Block->Param = static_cast<float>((FMath::RoundToInt32(Block->Param) + 1) % 3);
		OutDescription = FString::Printf(TEXT("条件を「%s」→「%s」に変えた"), *ConditionText(Before, Types), *ConditionText(*Block, Types));
	}
	else
	{
		OutDescription = TEXT("このブロックは、いまの編集画面では変えられません（【仮】形だけの編集）");
		return false;
	}
	FEvsCompiledProgram Compiled;
	TArray<FString> Errors;
	if (!EvsBehavior::Compile(Program, Compiled, Errors))
	{
		*Block = Before;
		OutDescription = TEXT("変えると成り立たないので、変えませんでした：") + FString::Join(Errors, TEXT(" / "));
		return false;
	}
	return true;
}

namespace
{
	// ブロックを含む並び（最上位か、どこかの「なら」「そうでなければ」）を探す。
	TArray<int32>* FindParentList(FEvsBehaviorProgram& Program, int32 BlockId)
	{
		if (Program.Root.Contains(BlockId))
		{
			return &Program.Root;
		}
		for (FEvsBehaviorBlock& Block : Program.Blocks)
		{
			if (Block.Then.Contains(BlockId))
			{
				return &Block.Then;
			}
			if (Block.Else.Contains(BlockId))
			{
				return &Block.Else;
			}
		}
		return nullptr;
	}

	int32 NextBlockId(const FEvsBehaviorProgram& Program)
	{
		int32 MaxId = 0;
		for (const FEvsBehaviorBlock& Block : Program.Blocks)
		{
			MaxId = FMath::Max(MaxId, Block.Id);
		}
		return MaxId + 1;
	}

	// 変えた後のプログラムが成り立つか確かめ、成り立たなければ元へ戻す。
	bool KeepIfValid(FEvsBehaviorProgram& Program, const FEvsBehaviorProgram& Before, FString& OutDescription)
	{
		FEvsCompiledProgram Compiled;
		TArray<FString> Errors;
		if (EvsBehavior::Compile(Program, Compiled, Errors))
		{
			return true;
		}
		Program = Before;
		OutDescription = TEXT("変えると成り立たないので、変えませんでした：") + FString::Join(Errors, TEXT(" / "));
		return false;
	}

	float DefaultParam(EEvsCondition Condition)
	{
		switch (Condition)
		{
		case EEvsCondition::EnemyWithin: return 10.f;
		case EEvsCondition::SelfHpBelow: return 50.f;
		case EEvsCondition::AllyHpBelow: return 50.f;
		case EEvsCondition::OrderIs: return static_cast<float>(EEvsPartyOrder::Follow);
		case EEvsCondition::SelfMpBelow: return 30.f;
		case EEvsCondition::EnemiesAtLeast: return 3.f;
		default: return 0.f;
		}
	}
}

bool EvsBehaviorEdit::AddBlockAfter(FEvsBehaviorProgram& Program, int32 AfterBlockId, EEvsBlockKind Kind, int32& OutNewId, FString& OutDescription)
{
	const FEvsBehaviorProgram Before = Program;
	TArray<int32>* List = FindParentList(Program, AfterBlockId);
	const int32 Insert = List ? List->IndexOfByKey(AfterBlockId) + 1 : Program.Root.Num();
	if (!List)
	{
		List = &Program.Root;
	}
	FEvsBehaviorBlock Block;
	Block.Id = NextBlockId(Program);
	Block.Kind = Kind;
	if (Kind == EEvsBlockKind::If)
	{
		Block.Condition = EEvsCondition::EnemyWithin;
		Block.Param = DefaultParam(Block.Condition);
		FEvsBehaviorBlock Child;
		Child.Id = Block.Id + 1;
		Child.Kind = EEvsBlockKind::Action;
		Child.Action = EEvsAction::HoldPosition;
		Block.Then = { Child.Id };
		List->Insert(Block.Id, Insert);
		Program.Blocks.Add(Block);
		Program.Blocks.Add(Child);
		OutDescription = FString::Printf(TEXT("「もし %s なら（その場で待つ）」を足した"), *ConditionText(Block));
	}
	else
	{
		Block.Action = EEvsAction::HoldPosition;
		List->Insert(Block.Id, Insert);
		Program.Blocks.Add(Block);
		OutDescription = FString::Printf(TEXT("「%s」を足した"), ActionName(Block.Action));
	}
	OutNewId = Block.Id;
	return KeepIfValid(Program, Before, OutDescription);
}

bool EvsBehaviorEdit::RemoveBlock(FEvsBehaviorProgram& Program, int32 BlockId, FString& OutDescription)
{
	const FEvsBehaviorProgram Before = Program;
	TArray<int32>* List = FindParentList(Program, BlockId);
	if (!List)
	{
		OutDescription = TEXT("消すブロックを選んでください");
		return false;
	}
	List->Remove(BlockId);
	// 中身ごと消す（どこからも指されなくなったブロックを取り除く）。
	TArray<int32> Stack = { BlockId };
	TSet<int32> Removed;
	while (Stack.Num() > 0)
	{
		const int32 Id = Stack.Pop();
		if (Removed.Contains(Id))
		{
			continue;
		}
		Removed.Add(Id);
		if (const FEvsBehaviorBlock* Block = Program.Blocks.FindByPredicate([Id](const FEvsBehaviorBlock& B) { return B.Id == Id; }))
		{
			Stack.Append(Block->Then);
			Stack.Append(Block->Else);
		}
	}
	Program.Blocks.RemoveAll([&Removed](const FEvsBehaviorBlock& B) { return Removed.Contains(B.Id); });
	OutDescription = FString::Printf(TEXT("ブロックを %d 個消した"), Removed.Num());
	return KeepIfValid(Program, Before, OutDescription);
}

bool EvsBehaviorEdit::MoveBlock(FEvsBehaviorProgram& Program, int32 BlockId, int32 Direction, FString& OutDescription)
{
	TArray<int32>* List = FindParentList(Program, BlockId);
	if (!List || Direction == 0)
	{
		OutDescription = TEXT("動かすブロックを選んでください");
		return false;
	}
	const int32 From = List->IndexOfByKey(BlockId);
	const int32 To = From + (Direction < 0 ? -1 : 1);
	if (!List->IsValidIndex(To))
	{
		OutDescription = Direction < 0 ? TEXT("もう一番上です") : TEXT("もう一番下です");
		return false;
	}
	const FEvsBehaviorProgram Before = Program;
	List->Swap(From, To);
	OutDescription = Direction < 0 ? TEXT("1つ上へ動かした（先に評価される）") : TEXT("1つ下へ動かした（後で評価される）");
	return KeepIfValid(Program, Before, OutDescription);
}

bool EvsBehaviorEdit::CycleCondition(FEvsBehaviorProgram& Program, int32 BlockId, FString& OutDescription, const FEvsBehaviorEditTypes* Types)
{
	FEvsBehaviorBlock* Block = Program.Blocks.FindByPredicate([BlockId](const FEvsBehaviorBlock& B) { return B.Id == BlockId; });
	if (Block && Block->Kind == EEvsBlockKind::Action && Block->Action == EEvsAction::CastSpell)
	{
		// 唱える魔法を次へ（自動 → 魔法の並び → 自動。DEC-213）。
		if (!Types || Types->Spells.Num() == 0)
		{
			OutDescription = TEXT("魔法の一覧がありません");
			return false;
		}
		const int32 At = Block->Spell.IsNone() ? INDEX_NONE : Types->Spells.IndexOfByKey(Block->Spell);
		const int32 Next = At + 1;
		Block->Spell = Next < Types->Spells.Num() ? Types->Spells[Next] : NAME_None;
		const FString* Name = Block->Spell.IsNone() ? nullptr : Types->SpellNames.Find(Block->Spell);
		OutDescription = FString::Printf(TEXT("唱える魔法を %s にしました"), Block->Spell.IsNone() ? TEXT("自動") : (Name ? **Name : *Block->Spell.ToString()));
		return true;
	}
	if (!Block || Block->Kind != EEvsBlockKind::If)
	{
		OutDescription = TEXT("条件のブロック（もし〜なら）か、「魔法を使う」のブロックを選んでください");
		return false;
	}
	const FEvsBehaviorProgram Before = Program;
	static const EEvsCondition Order[] = { EEvsCondition::EnemyWithin, EEvsCondition::SelfHpBelow, EEvsCondition::AllyHpBelow, EEvsCondition::OrderIs,
		EEvsCondition::SelfMpBelow, EEvsCondition::EnemiesAtLeast, EEvsCondition::NearestEnemyTypeIs, EEvsCondition::AllyHasStatus };
	const bool bCanPickType = Types && Types->EnemyTypes.Num() > 0;
	int32 Index = INDEX_NONE;
	for (int32 I = 0; I < UE_ARRAY_COUNT(Order); ++I)
	{
		Index = Order[I] == Block->Condition ? I : Index;
	}
	const FString OldText = ConditionText(*Block, Types);
	EEvsCondition Next = Order[(Index + 1) % UE_ARRAY_COUNT(Order)];
	if (Next == EEvsCondition::NearestEnemyTypeIs && !bCanPickType)
	{
		Next = Order[(Index + 2) % UE_ARRAY_COUNT(Order)];	// 敵の種類の一覧が無ければ、敵の種類の条件は飛ばす
	}
	Block->Condition = Next;
	Block->Param = DefaultParam(Block->Condition);
	Block->EnemyType = Next == EEvsCondition::NearestEnemyTypeIs ? Types->EnemyTypes[0] : NAME_None;
	OutDescription = FString::Printf(TEXT("条件を「%s」→「%s」に変えた"), *OldText, *ConditionText(*Block, Types));
	return KeepIfValid(Program, Before, OutDescription);
}

FString EvsParty::BehaviorNameFor(const FEvsPartyMember& Member, const FEvsUnitTypeDef& Type)
{
	return Member.BehaviorOverride.IsEmpty() ? Type.Behavior : Member.BehaviorOverride;
}

FString EvsParty::PersonalProgramName(int32 PersonId)
{
	return FString::Printf(TEXT("person_%d"), PersonId);
}

bool EvsBehaviorEdit::MakePersonalProgram(TArray<FEvsBehaviorProgram>& Programs, FEvsPartyMember& Member, const FEvsUnitTypeDef& Type, FString& OutName, FString& OutError)
{
	const FString Name = EvsParty::PersonalProgramName(Member.PersonId);
	if (Member.BehaviorOverride == Name && Programs.ContainsByPredicate([&Name](const FEvsBehaviorProgram& P) { return P.Name == Name; }))
	{
		OutName = Name;
		return true;
	}
	const FString BaseName = EvsParty::BehaviorNameFor(Member, Type);
	const FEvsBehaviorProgram* Base = Programs.FindByPredicate([&BaseName](const FEvsBehaviorProgram& P) { return P.Name == BaseName; });
	if (!Base)
	{
		OutError = FString::Printf(TEXT("%s の元にする行動プログラム「%s」がありません"), *Member.Name, *BaseName);
		return false;
	}
	FEvsBehaviorProgram Personal = *Base;
	Personal.Name = Name;
	Programs.RemoveAll([&Name](const FEvsBehaviorProgram& P) { return P.Name == Name; });
	Programs.Add(Personal);
	Member.BehaviorOverride = Name;
	OutName = Name;
	return true;
}

bool EvsBehaviorEdit::ClearPersonalProgram(TArray<FEvsBehaviorProgram>& Programs, FEvsPartyMember& Member, FString& OutError)
{
	if (Member.BehaviorOverride.IsEmpty())
	{
		OutError = FString::Printf(TEXT("%s は役割の行動プログラムを使っています"), *Member.Name);
		return false;
	}
	const FString Name = Member.BehaviorOverride;
	// 一覧から消すのは、この人だけのプログラム（person_<人物ID>）に限る。役割で選んだ共有のプログラム（companion_* など）は、ほかの人も使うので消さない。
	if (Name == EvsParty::PersonalProgramName(Member.PersonId))
	{
		Programs.RemoveAll([&Name](const FEvsBehaviorProgram& P) { return P.Name == Name; });
	}
	Member.BehaviorOverride.Reset();
	return true;
}

TArray<FEvsBehaviorProgram> EvsBehaviorEdit::MergePrograms(const TArray<FEvsBehaviorProgram>& Master, const TArray<FEvsBehaviorProgram>& Saved)
{
	TArray<FEvsBehaviorProgram> Result = Master;
	for (const FEvsBehaviorProgram& Program : Saved)
	{
		FEvsBehaviorProgram* Same = Result.FindByPredicate([&Program](const FEvsBehaviorProgram& P) { return P.Name == Program.Name; });
		if (Same)
		{
			*Same = Program;
		}
		else
		{
			Result.Add(Program);
		}
	}
	return Result;
}

TArray<FEvsBehaviorProgram> EvsBehaviorEdit::MergeValidPrograms(const TArray<FEvsBehaviorProgram>& Master, const TArray<FEvsBehaviorProgram>& Saved, TArray<FString>& OutErrors)
{
	TArray<FEvsBehaviorProgram> Usable;
	for (const FEvsBehaviorProgram& Program : Saved)
	{
		FEvsCompiledProgram Compiled;
		TArray<FString> Errors;
		if (EvsBehavior::Compile(Program, Compiled, Errors))
		{
			Usable.Add(Program);
		}
		else
		{
			OutErrors.Add(FString::Printf(TEXT("保存の行動プログラム「%s」は成り立たないので使いません：%s"), *Program.Name, *FString::Join(Errors, TEXT(" / "))));
		}
	}
	return MergePrograms(Master, Usable);
}

FString EvsBehaviorEdit::PlaceText(const FEvsBehaviorProgram& Program, int32 BlockId)
{
	if (Program.Root.Contains(BlockId))
	{
		return TEXT("最上位");
	}
	for (const FEvsBehaviorBlock& Block : Program.Blocks)
	{
		if (Block.Then.Contains(BlockId))
		{
			return FString::Printf(TEXT("ブロック %d の「なら」の中"), Block.Id);
		}
		if (Block.Else.Contains(BlockId))
		{
			return FString::Printf(TEXT("ブロック %d の「そうでなければ」の中"), Block.Id);
		}
	}
	return TEXT("どこにもつながっていない");
}

bool EvsBehaviorEdit::IndentBlock(FEvsBehaviorProgram& Program, int32 BlockId, FString& OutDescription)
{
	TArray<int32>* List = FindParentList(Program, BlockId);
	if (!List)
	{
		OutDescription = TEXT("中へ入れるブロックを選んでください");
		return false;
	}
	const int32 At = List->IndexOfByKey(BlockId);
	if (At <= 0)
	{
		OutDescription = FString::Printf(TEXT("ブロック %d はいちばん上なので、中へ入れられません（すぐ上に「もし」がありません）"), BlockId);
		return false;
	}
	const int32 AboveId = (*List)[At - 1];
	FEvsBehaviorBlock* Above = Program.Blocks.FindByPredicate([AboveId](const FEvsBehaviorBlock& B) { return B.Id == AboveId; });
	if (!Above || Above->Kind != EEvsBlockKind::If)
	{
		OutDescription = FString::Printf(TEXT("すぐ上のブロック %d は「もし」ではないので、ブロック %d を中へ入れられません"), AboveId, BlockId);
		return false;
	}
	const FEvsBehaviorProgram Before = Program;
	List->RemoveAt(At);
	Above->Then.Add(BlockId);
	OutDescription = FString::Printf(TEXT("ブロック %d を、ブロック %d の「なら」の中へ入れた"), BlockId, AboveId);
	return KeepIfValid(Program, Before, OutDescription);
}

bool EvsBehaviorEdit::OutdentBlock(FEvsBehaviorProgram& Program, int32 BlockId, FString& OutDescription)
{
	if (Program.Root.Contains(BlockId))
	{
		OutDescription = FString::Printf(TEXT("ブロック %d はもう一番外側です"), BlockId);
		return false;
	}
	FEvsBehaviorBlock* Parent = Program.Blocks.FindByPredicate([BlockId](const FEvsBehaviorBlock& B) { return B.Then.Contains(BlockId) || B.Else.Contains(BlockId); });
	if (!Parent)
	{
		OutDescription = TEXT("外へ出すブロックを選んでください");
		return false;
	}
	const int32 ParentId = Parent->Id;
	TArray<int32>* Outer = FindParentList(Program, ParentId);
	if (!Outer)
	{
		OutDescription = FString::Printf(TEXT("ブロック %d の外がどこにもつながっていないので、出せません"), BlockId);
		return false;
	}
	const FEvsBehaviorProgram Before = Program;
	const int32 Insert = Outer->IndexOfByKey(ParentId) + 1;
	Parent->Then.Remove(BlockId);
	Parent->Else.Remove(BlockId);
	Outer->Insert(BlockId, Insert);
	OutDescription = FString::Printf(TEXT("ブロック %d を、ブロック %d の外（すぐ後ろ）へ出した"), BlockId, ParentId);
	return KeepIfValid(Program, Before, OutDescription);
}

bool EvsBehaviorEdit::PersonIdOfProgram(const FString& ProgramName, int32& OutPersonId)
{
	const FString Prefix = TEXT("person_");
	if (!ProgramName.StartsWith(Prefix) || ProgramName.Len() == Prefix.Len())
	{
		return false;
	}
	const FString Digits = ProgramName.Mid(Prefix.Len());
	for (const TCHAR Ch : Digits)
	{
		if (Ch < TEXT('0') || Ch > TEXT('9'))
		{
			return false;
		}
	}
	OutPersonId = FCString::Atoi(*Digits);
	return true;
}

TArray<EvsBehaviorEdit::FEvsBlockIssue> EvsBehaviorEdit::FindUnusableBlocks(const FEvsBehaviorProgram& Program, const FEvsPartyMember& Member, const FEvsUnitTypeDef& Type)
{
	TArray<FEvsBlockIssue> Issues;
	const bool bCanHeal = Type.HealPower > 0.f;
	const TArray<FName> Spells = EvsScroll::SpellsOf(Member, &Type);
	const bool bHasSpell = Spells.Num() > 0 || Type.SpellPower > 0.f;
	for (const FEvsBehaviorBlock& Block : Program.Blocks)
	{
		if (Block.Kind != EEvsBlockKind::Action)
		{
			continue;
		}
		FString Reason;
		switch (Block.Action)
		{
		case EEvsAction::HealWeakestAlly:
		case EEvsAction::CureAlly:
		case EEvsAction::BuffAllies:
			if (!bCanHeal)
			{
				Reason = TEXT("回復の力を持っていません");
			}
			break;
		case EEvsAction::CastSpell:
			if (!bHasSpell)
			{
				Reason = TEXT("魔法を持っていません");
			}
			else if (!Block.Spell.IsNone() && Spells.Num() > 0 && !Spells.Contains(Block.Spell))
			{
				Reason = FString::Printf(TEXT("魔法「%s」を覚えていません"), *Block.Spell.ToString());
			}
			break;
		default:
			break;
		}
		if (!Reason.IsEmpty())
		{
			Issues.Add({ Block.Id, Block.Action, FString::Printf(TEXT("ブロック %d「%s」（%s）：%sは%s"), Block.Id, ActionName(Block.Action), *PlaceText(Program, Block.Id), *Member.Name, *Reason) });
		}
	}
	return Issues;
}

namespace
{
	// Before になかった「使えない行動」の文を挙げる（同じブロックで同じ行動のものはもとからあったとみなす）。
	TArray<FString> NewUnusableTexts(const FEvsBehaviorProgram& Program, const FEvsBehaviorProgram& Before, const FEvsPartyMember& Member, const FEvsUnitTypeDef& Type)
	{
		const TArray<EvsBehaviorEdit::FEvsBlockIssue> Old = EvsBehaviorEdit::FindUnusableBlocks(Before, Member, Type);
		TArray<FString> Out;
		for (const EvsBehaviorEdit::FEvsBlockIssue& Issue : EvsBehaviorEdit::FindUnusableBlocks(Program, Member, Type))
		{
			const bool bExisting = Old.ContainsByPredicate([&Issue](const EvsBehaviorEdit::FEvsBlockIssue& O) { return O.BlockId == Issue.BlockId && O.Action == Issue.Action; });
			if (!bExisting)
			{
				Out.Add(Issue.Text);
			}
		}
		return Out;
	}
}

bool EvsBehaviorEdit::KeepIfUsable(FEvsBehaviorProgram& Program, const FEvsBehaviorProgram& Before, const FEvsPartyMember& Member, const FEvsUnitTypeDef& Type, FString& OutDescription)
{
	const TArray<FString> Added = NewUnusableTexts(Program, Before, Member, Type);
	if (Added.Num() == 0)
	{
		return true;
	}
	Program = Before;
	OutDescription = TEXT("この人には使えない行動なので、変えませんでした：") + FString::Join(Added, TEXT(" / "));
	return false;
}

bool EvsBehaviorEdit::ChangeBlockFor(FEvsBehaviorProgram& Program, int32 BlockId, FString& OutDescription, const FEvsBehaviorEditTypes* Types, const FEvsPartyMember& Member, const FEvsUnitTypeDef& Type)
{
	const FEvsBehaviorProgram Original = Program;
	FString Skipped;
	for (int32 Attempt = 0; Attempt < 16; ++Attempt)
	{
		FString Description;
		if (!ChangeBlock(Program, BlockId, Description, Types))
		{
			Program = Original;
			OutDescription = Description;
			return false;
		}
		const TArray<FString> Added = NewUnusableTexts(Program, Original, Member, Type);
		if (Added.Num() == 0)
		{
			OutDescription = Description + Skipped;
			return true;
		}
		// 使えない行動に回った。理由を覚えて、さらに次へ回す。
		Skipped += FString::Printf(TEXT("（飛ばした：%s）"), *FString::Join(Added, TEXT(" / ")));
	}
	Program = Original;
	OutDescription = TEXT("この人が使える行動がほかにないので、変えませんでした") + Skipped;
	return false;
}

// ---------------- EvsWorldTime ----------------

void EvsWorldTime::Advance(double& InOutHours, int32& InOutDay, double DeltaSeconds)
{
	if (DeltaSeconds <= 0.0)
	{
		return;
	}
	InOutHours += DeltaSeconds / SecondsPerGameHour;
	while (InOutHours >= 24.0)
	{
		InOutHours -= 24.0;
		++InOutDay;
	}
}

int32 EvsWorldTime::SleepUntilMorning(double& InOutHours, int32& InOutDay)
{
	const int32 Days = InOutHours < MorningHour ? 0 : 1;
	InOutDay += Days;
	InOutHours = MorningHour;
	return Days;
}

double EvsWorldTime::SunElevationDeg(double Hours)
{
	return 60.0 * FMath::Sin((Hours - 6.0) / 12.0 * UE_DOUBLE_PI);	// PI は float なので、6 時・18 時で 0 にならない
}

EEvsWeather EvsWorldTime::WeatherAt(int64 Seed, int32 Day, double Hours)
{
	const int64 Period = static_cast<int64>(Day) * 4 + static_cast<int64>(FMath::FloorToInt32(Hours / WeatherPeriodHours));
	// SplitMix64 相当の混ぜ方（EvsRng と同じ考え方）。
	uint64 X = static_cast<uint64>(Seed) ^ (static_cast<uint64>(Period) * 0x9E3779B97F4A7C15ull);
	X = (X ^ (X >> 30)) * 0xBF58476D1CE4E5B9ull;
	X = (X ^ (X >> 27)) * 0x94D049BB133111EBull;
	X = X ^ (X >> 31);
	const uint64 Roll = X % 10;	// 晴れ 6・くもり 3・雨 1 の割合（仮）
	return Roll < 6 ? EEvsWeather::Clear : (Roll < 9 ? EEvsWeather::Cloudy : EEvsWeather::Rain);
}

const TCHAR* EvsWorldTime::WeatherName(EEvsWeather Weather)
{
	switch (Weather)
	{
	case EEvsWeather::Cloudy: return TEXT("くもり");
	case EEvsWeather::Rain: return TEXT("雨");
	case EEvsWeather::Clear:
	default: return TEXT("晴れ");
	}
}

// ---------------- EvsScreenFlow ----------------

bool EvsScreenFlow::StartNew(FEvsScreenFlowState& State)
{
	if (State.Screen != EEvsScreen::Title)
	{
		return false;
	}
	State.Screen = EEvsScreen::Playing;
	return true;
}

bool EvsScreenFlow::CanContinue(const FEvsScreenFlowState& State, bool bSaveExists)
{
	return State.Screen == EEvsScreen::Title && bSaveExists;
}

bool EvsScreenFlow::Continue(FEvsScreenFlowState& State, bool bSaveExists)
{
	if (!CanContinue(State, bSaveExists))
	{
		return false;
	}
	State.Screen = EEvsScreen::Playing;
	return true;
}

bool EvsScreenFlow::OpenMenu(FEvsScreenFlowState& State, EEvsMenuTab Tab)
{
	if (State.Screen != EEvsScreen::Playing || Tab >= EEvsMenuTab::Count)
	{
		return false;
	}
	State.Screen = EEvsScreen::Menu;
	State.Tab = Tab;
	return true;
}

bool EvsScreenFlow::CloseMenu(FEvsScreenFlowState& State)
{
	if (State.Screen != EEvsScreen::Menu)
	{
		return false;
	}
	State.Screen = EEvsScreen::Playing;
	return true;
}

bool EvsScreenFlow::CycleTab(FEvsScreenFlowState& State, int32 Direction)
{
	if (State.Screen != EEvsScreen::Menu || Direction == 0)
	{
		return false;
	}
	const int32 Count = static_cast<int32>(EEvsMenuTab::Count);
	const int32 Next = ((static_cast<int32>(State.Tab) + (Direction > 0 ? 1 : -1)) % Count + Count) % Count;
	State.Tab = static_cast<EEvsMenuTab>(Next);
	State.SettingsCursor = -1;	// 設定の行は、項目の並びの行から始める
	return true;
}

bool EvsScreenFlow::OpenShop(FEvsScreenFlowState& State, FName ShopId)
{
	if (State.Screen != EEvsScreen::Playing || ShopId.IsNone())
	{
		return false;
	}
	State.Screen = EEvsScreen::Shop;
	State.ShopId = ShopId;
	State.ShopCursor = 0;
	State.bShopSelling = false;
	return true;
}

bool EvsScreenFlow::CloseShop(FEvsScreenFlowState& State)
{
	if (State.Screen != EEvsScreen::Shop)
	{
		return false;
	}
	State.Screen = EEvsScreen::Playing;
	State.ShopId = NAME_None;
	State.ShopCursor = 0;
	State.bShopSelling = false;
	return true;
}

bool EvsScreenFlow::ToggleShopSelling(FEvsScreenFlowState& State)
{
	if (State.Screen != EEvsScreen::Shop)
	{
		return false;
	}
	State.bShopSelling = !State.bShopSelling;
	State.ShopCursor = 0;
	return true;
}

void EvsScreenFlow::ClampShopCursor(FEvsScreenFlowState& State, int32 ItemCount)
{
	State.ShopCursor = FMath::Clamp(State.ShopCursor, 0, FMath::Max(0, ItemCount - 1));
}

bool EvsScreenFlow::OpenSaveSlots(FEvsScreenFlowState& State, bool bLoad)
{
	const EEvsScreen Need = bLoad ? EEvsScreen::Title : EEvsScreen::Playing;
	if (State.Screen != Need)
	{
		return false;
	}
	State.SlotsReturnScreen = State.Screen;
	State.Screen = EEvsScreen::SaveSlots;
	State.bSlotsLoad = bLoad;
	State.SlotCursor = 0;
	return true;
}

bool EvsScreenFlow::CloseSaveSlots(FEvsScreenFlowState& State)
{
	if (State.Screen != EEvsScreen::SaveSlots)
	{
		return false;
	}
	State.Screen = State.SlotsReturnScreen;
	State.SlotCursor = 0;
	return true;
}

bool EvsScreenFlow::MoveSlotCursor(FEvsScreenFlowState& State, int32 Direction)
{
	if (State.Screen != EEvsScreen::SaveSlots || Direction == 0)
	{
		return false;
	}
	const int32 Count = State.bSlotsLoad ? EvsSave::SlotCount : EvsSave::ManualSlotCount;
	State.SlotCursor = ((State.SlotCursor + (Direction > 0 ? 1 : -1)) % Count + Count) % Count;
	return true;
}

bool EvsScreenFlow::OpenGuildMenu(FEvsScreenFlowState& State, FName GuildId, bool bVault)
{
	if (State.Screen != EEvsScreen::Playing || GuildId.IsNone())
	{
		return false;
	}
	State.Screen = EEvsScreen::GuildMenu;
	State.GuildId = GuildId;
	State.GuildCursor = 0;
	State.bGuildVault = bVault;
	State.GuildPane = EEvsGuildPane::Root;
	State.GuildChoiceCount = 0;
	return true;
}

bool EvsScreenFlow::CloseGuildMenu(FEvsScreenFlowState& State)
{
	if (State.Screen != EEvsScreen::GuildMenu)
	{
		return false;
	}
	State.Screen = EEvsScreen::Playing;
	State.GuildId = NAME_None;
	State.GuildCursor = 0;
	State.bGuildVault = false;
	State.GuildPane = EEvsGuildPane::Root;
	State.GuildChoiceCount = 0;
	return true;
}

int32 EvsScreenFlow::GuildRowCount(const FEvsScreenFlowState& State)
{
	if (State.Screen != EEvsScreen::GuildMenu)
	{
		return 0;
	}
	if (State.GuildPane != EEvsGuildPane::Root)
	{
		return State.GuildChoiceCount;
	}
	return State.bGuildVault ? 3 : 4;
}

bool EvsScreenFlow::MoveGuildCursor(FEvsScreenFlowState& State, int32 Direction)
{
	const int32 Count = GuildRowCount(State);
	if (Count <= 0 || Direction == 0)
	{
		return false;
	}
	State.GuildCursor = ((State.GuildCursor + (Direction > 0 ? 1 : -1)) % Count + Count) % Count;	// 2 つのときは、どちらへ押しても入れ替わる
	return true;
}

bool EvsScreenFlow::OpenFlyTownChoice(FEvsScreenFlowState& State, int32 Count)
{
	if (State.Screen != EEvsScreen::Playing || Count <= 0)
	{
		return false;
	}
	State.Screen = EEvsScreen::GuildMenu;
	State.GuildId = NAME_None;
	State.GuildCursor = 0;
	State.bGuildVault = false;
	State.GuildPane = EEvsGuildPane::FlyTownCast;
	State.GuildChoiceCount = Count;
	return true;
}

bool EvsScreenFlow::SwitchToFlyReplace(FEvsScreenFlowState& State, int32 Count)
{
	if (State.Screen != EEvsScreen::GuildMenu || State.GuildId.IsNone() || State.GuildPane != EEvsGuildPane::Root || Count <= 0)
	{
		return false;
	}
	State.GuildPane = EEvsGuildPane::FlyTownReplace;
	State.GuildChoiceCount = Count;
	State.GuildCursor = 0;
	return true;
}

bool EvsScreenFlow::BackToGuildRoot(FEvsScreenFlowState& State)
{
	if (State.Screen != EEvsScreen::GuildMenu || State.GuildPane == EEvsGuildPane::Root)
	{
		return false;
	}
	State.GuildPane = EEvsGuildPane::Root;
	State.GuildChoiceCount = 0;
	State.GuildCursor = State.bGuildVault ? EvsScreenFlow::VaultFlyRow : EvsScreenFlow::GuildFlyRow;
	return true;
}

bool EvsScreenFlow::OpenFlight(FEvsScreenFlowState& State)
{
	if (State.Screen != EEvsScreen::Playing)
	{
		return false;
	}
	State.Screen = EEvsScreen::Flying;
	return true;
}

bool EvsScreenFlow::CloseFlight(FEvsScreenFlowState& State)
{
	if (State.Screen != EEvsScreen::Flying)
	{
		return false;
	}
	State.Screen = EEvsScreen::Playing;
	return true;
}

bool EvsScreenFlow::MoveSettingsCursor(FEvsScreenFlowState& State, int32 Direction)
{
	if (State.Screen != EEvsScreen::Menu || State.Tab != EEvsMenuTab::Settings || Direction == 0)
	{
		return false;
	}
	// -1（項目の並び）から最後の行までを回る。
	const int32 Count = EvsSettings::RowCount() + 1;
	const int32 Shifted = State.SettingsCursor + 1;
	State.SettingsCursor = ((Shifted + (Direction > 0 ? 1 : -1)) % Count + Count) % Count - 1;
	return true;
}

bool EvsScreenFlow::ReturnToTitle(FEvsScreenFlowState& State)
{
	if (State.Screen != EEvsScreen::Menu)
	{
		return false;
	}
	State.Screen = EEvsScreen::Title;
	State.Tab = EEvsMenuTab::Party;
	return true;
}

bool EvsScreenFlow::OpenQuestOffer(FEvsScreenFlowState& State, FName QuestId)
{
	if (State.Screen != EEvsScreen::Playing || QuestId.IsNone())
	{
		return false;
	}
	State.Screen = EEvsScreen::QuestOffer;
	State.OfferQuestId = QuestId;
	return true;
}

bool EvsScreenFlow::CloseQuestOffer(FEvsScreenFlowState& State)
{
	if (State.Screen != EEvsScreen::QuestOffer)
	{
		return false;
	}
	State.Screen = EEvsScreen::Playing;
	State.OfferQuestId = NAME_None;
	return true;
}

bool EvsScreenFlow::MoveShopCursor(FEvsScreenFlowState& State, int32 Direction, int32 ItemCount)
{
	if (State.Screen != EEvsScreen::Shop || Direction == 0 || ItemCount <= 0)
	{
		return false;
	}
	State.ShopCursor = ((State.ShopCursor + (Direction > 0 ? 1 : -1)) % ItemCount + ItemCount) % ItemCount;
	return true;
}

bool EvsScreenFlow::AllowsGameplayInput(const FEvsScreenFlowState& State)
{
	return State.Screen == EEvsScreen::Playing;
}

FString EvsScreenFlow::ProjectVersion()
{
	FString Version;
	GConfig->GetString(TEXT("/Script/EngineSettings.GeneralProjectSettings"), TEXT("ProjectVersion"), Version, GGameIni);
	return Version;
}

FString EvsScreenFlow::VersionText(const FString& ProjectVersion)
{
	return ProjectVersion.IsEmpty() ? FString() : FString::Printf(TEXT("版 %s"), *ProjectVersion);
}

const TCHAR* EvsScreenFlow::TabName(EEvsMenuTab Tab)
{
	switch (Tab)
	{
	case EEvsMenuTab::Party: return TEXT("仲間");
	case EEvsMenuTab::Items: return TEXT("持ち物");
	case EEvsMenuTab::Equipment: return TEXT("装備");
	case EEvsMenuTab::Quests: return TEXT("クエスト");
	case EEvsMenuTab::TalkLog: return TEXT("会話");
	case EEvsMenuTab::Behavior: return TEXT("行動");
	case EEvsMenuTab::Map: return TEXT("地図");
	case EEvsMenuTab::Settings: return TEXT("設定");
	default: return TEXT("");
	}
}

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
	AddSpells(Params, Type.Spells, SpellDefs);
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
	if (Owned(Inventory, Items).Num() > 0)
	{
		OutReason = TEXT("まもりふだは もう持っている。使ったら また来なさい");
		return false;
	}
	const FEvsItemDef* Charm = Items.FindByPredicate([](const FEvsItemDef& Item) { return IsCharm(Item); });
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

// ---------------- EvsTravel（場所の種類と、帰還の品・魔法。DEC-229 の (4)） ----------------

bool EvsTravel::IsInsideTown(const FVector2D& PosM, const TArray<FTownCircle>& Towns)
{
	for (const FTownCircle& Town : Towns)
	{
		if (Town.RadiusM > 0.0 && FVector2D::DistSquared(PosM, Town.Center) <= FMath::Square(Town.RadiusM))
		{
			return true;
		}
	}
	return false;
}

EEvsPlaceKind EvsTravel::KindAt(const FPlaceFacts& Facts)
{
	if (Facts.bOnSea)
	{
		return EEvsPlaceKind::Sea;
	}
	if (Facts.bInDungeon)
	{
		return EEvsPlaceKind::Dungeon;
	}
	return Facts.bInsideTown ? EEvsPlaceKind::Town : EEvsPlaceKind::Overworld;
}

const TCHAR* EvsTravel::KindName(EEvsPlaceKind Kind)
{
	switch (Kind)
	{
	case EEvsPlaceKind::Overworld: return TEXT("地上");
	case EEvsPlaceKind::Dungeon: return TEXT("ダンジョン");
	case EEvsPlaceKind::Sea: return TEXT("海の上");
	case EEvsPlaceKind::Town: return TEXT("町");
	}
	return TEXT("");
}

EEvsTravelTool EvsTravel::ToolOfItem(FName ItemId)
{
	if (ItemId == FName(TEXT("tool_kaze_no_fue")))
	{
		return EEvsTravelTool::WindFlute;
	}
	if (ItemId == FName(TEXT("tool_inori_no_wa")))
	{
		return EEvsTravelTool::PrayerRing;
	}
	return EEvsTravelTool::None;
}

bool EvsTravel::CanUse(EEvsTravelTool Tool, EEvsPlaceKind Kind, FString& OutError)
{
	const bool bGroundOrTown = Kind == EEvsPlaceKind::Overworld || Kind == EEvsPlaceKind::Town;
	switch (Tool)
	{
	case EEvsTravelTool::WindFlute:
		if (!bGroundOrTown)
		{
			OutError = TEXT("笛が湿っている");	// 説明書の「水に弱い」。地上と町以外では吹けない
			return false;
		}
		return true;
	case EEvsTravelTool::Fly:
		if (!bGroundOrTown)
		{
			OutError = FString::Printf(TEXT("%sでは フライを 使えない"), KindName(Kind));
			return false;
		}
		return true;
	case EEvsTravelTool::PrayerRing:
	case EEvsTravelTool::Step:
		if (Kind != EEvsPlaceKind::Dungeon)
		{
			OutError = FString::Printf(TEXT("%sでは %sを 使えない（ダンジョンの中だけ）"), KindName(Kind), Tool == EEvsTravelTool::PrayerRing ? TEXT("いのりのわ") : TEXT("ステップ"));
			return false;
		}
		return true;
	case EEvsTravelTool::None:
		break;
	}
	OutError = TEXT("帰還の品でも魔法でもありません");
	return false;
}

bool EvsTravel::TryUseItem(FEvsInventoryState& Inventory, FName ItemId, EEvsPlaceKind Kind, bool bHasDungeonEntrance, FString& OutMessage)
{
	const EEvsTravelTool Tool = ToolOfItem(ItemId);
	if (!CanUse(Tool, Kind, OutMessage))
	{
		return false;
	}
	if (Tool == EEvsTravelTool::PrayerRing && !bHasDungeonEntrance)
	{
		OutMessage = TEXT("入ってきた入口が分からないので、いのりのわを 使えない");
		return false;
	}
	if (EvsInventory::GetCount(Inventory, ItemId) <= 0 || !EvsInventory::Remove(Inventory, ItemId, 1))
	{
		OutMessage = TEXT("その品物を 持っていない");
		return false;
	}
	OutMessage = Tool == EEvsTravelTool::WindFlute ? TEXT("かぜのふえを 吹いた（笛は砕けた）") : TEXT("いのりのわを 使った（入った入口の外へ出る）");
	return true;
}

int32 EvsTravel::FindTownAt(const FVector2D& PosM, const TArray<FTownSite>& Towns)
{
	int32 Best = INDEX_NONE;
	double BestDistSq = 0.0;
	for (int32 Index = 0; Index < Towns.Num(); ++Index)
	{
		const FTownSite& Town = Towns[Index];
		const double DistSq = FVector2D::DistSquared(PosM, Town.Center);
		if (Town.RadiusM > 0.0 && DistSq <= FMath::Square(Town.RadiusM) && (Best == INDEX_NONE || DistSq < BestDistSq))
		{
			Best = Index;
			BestDistSq = DistSq;
		}
	}
	return Best;
}

namespace
{
	const TCHAR* const EvsTravelFlutePrefix = TEXT("town.flute.");
	const TCHAR* const EvsTravelFlyPrefix = TEXT("town.fly.");

	FName EvsTravelFlagName(const TCHAR* Prefix, FName TownId)
	{
		return FName(*(FString(Prefix) + TownId.ToString()));
	}

	// 接頭辞のついた印すべてから、町の ID を取り出す（印の並びのまま）。
	TArray<FName> EvsTravelTownsFromFlags(const TArray<FName>& Flags, const TCHAR* Prefix)
	{
		const FString Head(Prefix);
		TArray<FName> Out;
		for (const FName Flag : Flags)
		{
			const FString Text = Flag.ToString();
			if (Text.StartsWith(Head))
			{
				Out.Add(FName(*Text.RightChop(Head.Len())));
			}
		}
		return Out;
	}

	void EvsTravelRemoveFlags(TArray<FName>& Flags, const TCHAR* Prefix)
	{
		const FString Head(Prefix);
		Flags.RemoveAll([&Head](const FName& Flag) { return Flag.ToString().StartsWith(Head); });
	}
}

FName EvsTravel::TownOfVault(FName Explicit, const FVector2D& PosM, const TArray<FTownSite>& Towns)
{
	if (!Explicit.IsNone() && Towns.ContainsByPredicate([Explicit](const FTownSite& T) { return T.Id == Explicit; }))
	{
		return Explicit;
	}
	const int32 Index = FindTownAt(PosM, Towns);
	return Towns.IsValidIndex(Index) ? Towns[Index].Id : NAME_None;
}

FName EvsTravel::FluteTown(const TArray<FName>& Flags)
{
	const TArray<FName> Found = EvsTravelTownsFromFlags(Flags, EvsTravelFlutePrefix);
	return Found.Num() > 0 ? Found[0] : NAME_None;
}

void EvsTravel::RecordFlute(TArray<FName>& Flags, FName TownId)
{
	if (TownId.IsNone())
	{
		return;
	}
	EvsTravelRemoveFlags(Flags, EvsTravelFlutePrefix);	// 記録は 1 か所：上書き
	Flags.AddUnique(EvsTravelFlagName(EvsTravelFlutePrefix, TownId));
}

TArray<FName> EvsTravel::FlyTowns(const TArray<FName>& Flags)
{
	TArray<FName> Out = EvsTravelTownsFromFlags(Flags, EvsTravelFlyPrefix);
	Out.Sort([](const FName& A, const FName& B) { return A.LexicalLess(B); });
	return Out;
}

EvsTravel::ERegisterFly EvsTravel::RegisterFly(TArray<FName>& Flags, FName TownId)
{
	if (TownId.IsNone())
	{
		return ERegisterFly::NoTown;
	}
	const TArray<FName> Have = FlyTowns(Flags);
	if (Have.Contains(TownId))
	{
		return ERegisterFly::AlreadyRegistered;
	}
	if (Have.Num() >= MaxFlyTowns)
	{
		return ERegisterFly::Full;
	}
	Flags.AddUnique(EvsTravelFlagName(EvsTravelFlyPrefix, TownId));
	return ERegisterFly::Added;
}

bool EvsTravel::ReplaceFly(TArray<FName>& Flags, FName OldTown, FName NewTown)
{
	const TArray<FName> Have = FlyTowns(Flags);
	if (OldTown.IsNone() || NewTown.IsNone() || !Have.Contains(OldTown) || Have.Contains(NewTown))
	{
		return false;
	}
	Flags.Remove(EvsTravelFlagName(EvsTravelFlyPrefix, OldTown));
	Flags.AddUnique(EvsTravelFlagName(EvsTravelFlyPrefix, NewTown));
	return true;
}

EvsTravel::FFlightPlan EvsTravel::MakeFlightPlan(const FVector& StartCm, const FVector& EndCm, TFunctionRef<double(double, double)> GroundZ)
{
	FFlightPlan Plan;
	Plan.StartCm = StartCm;
	Plan.EndCm = EndCm;
	const double HorizontalCm = FVector2D::Distance(FVector2D(StartCm.X, StartCm.Y), FVector2D(EndCm.X, EndCm.Y));
	const int32 Steps = FMath::Clamp(FMath::CeilToInt(HorizontalCm / FlightSampleStepCm), 1, 4000);
	double HighestGround = FMath::Max(GroundZ(StartCm.X, StartCm.Y), GroundZ(EndCm.X, EndCm.Y));
	for (int32 Step = 0; Step <= Steps; ++Step)
	{
		const double Alpha = static_cast<double>(Step) / static_cast<double>(Steps);
		HighestGround = FMath::Max(HighestGround, GroundZ(FMath::Lerp(StartCm.X, EndCm.X, Alpha), FMath::Lerp(StartCm.Y, EndCm.Y, Alpha)));
	}
	Plan.CruiseZCm = FMath::Max(FMath::Max3(HighestGround, StartCm.Z, EndCm.Z) + FlightClearanceCm, FMath::Max(StartCm.Z, EndCm.Z) + FlightMinApexCm);
	Plan.CruiseSec = FlightSec;
	return Plan;
}

FVector2D EvsTravel::FindLandingSpotM(const FVector2D& CenterM, double MaxRadiusM, TFunctionRef<bool(const FVector2D&)> IsFree, bool& bOutFound)
{
	bOutFound = true;
	if (IsFree(CenterM))
	{
		return CenterM;
	}
	for (double RadiusM = LandingStepM; RadiusM <= MaxRadiusM + KINDA_SMALL_NUMBER; RadiusM += LandingStepM)
	{
		// 円の上を、弧の長さがおよそ LandingStepM になる数に分ける（少なくとも 8 方向）。北（+X）から順に回る。
		const int32 Count = FMath::Max(8, FMath::CeilToInt32(2.0 * UE_DOUBLE_PI * RadiusM / LandingStepM));
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const double Angle = 2.0 * UE_DOUBLE_PI * static_cast<double>(Index) / static_cast<double>(Count);
			const FVector2D P = CenterM + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * RadiusM;
			if (IsFree(P))
			{
				return P;
			}
		}
	}
	bOutFound = false;
	return CenterM;
}

FVector EvsTravel::FlightPosition(const FFlightPlan& Plan, double ElapsedSec)
{
	if (Plan.TotalSec() <= 0.0)
	{
		return Plan.EndCm;
	}
	const double Alpha = FMath::Clamp(ElapsedSec / Plan.TotalSec(), 0.0, 1.0);
	// 進んだ割合：始めは止まっていて、ゆっくり加速し、中ほど（頂点）で最高速になり、ゆっくり減って、着くとき止まる。
	// 速さの形は 1 - cos(2πAlpha)。割合 = Alpha - sin(2πAlpha) / 2π。
	const double Progress = Alpha - FMath::Sin(2.0 * UE_DOUBLE_PI * Alpha) / (2.0 * UE_DOUBLE_PI);
	// 高さは、始めと終わりを結ぶ直線から、頂点（Progress = 0.5）まで放物線で持ち上げる。割合で決めるので、上がり始めと降り終わりは速さ 0。
	const double BaseZ = FMath::Lerp(Plan.StartCm.Z, Plan.EndCm.Z, Progress);
	const double MidZ = (Plan.StartCm.Z + Plan.EndCm.Z) * 0.5;
	const double ArcZ = 4.0 * (Plan.CruiseZCm - MidZ) * Progress * (1.0 - Progress);
	return FVector(FMath::Lerp(Plan.StartCm.X, Plan.EndCm.X, Progress), FMath::Lerp(Plan.StartCm.Y, Plan.EndCm.Y, Progress), BaseZ + ArcZ);
}

bool EvsTravel::FlyLearned(const TArray<FName>& Flags)
{
	return Flags.Contains(FName(TEXT("magic.fly")));
}

void EvsTravel::LearnFly(TArray<FName>& Flags)
{
	Flags.AddUnique(FName(TEXT("magic.fly")));
}

bool EvsTravel::CanCastFly(const FEvsPartyMember& Caster, bool bLearned, const FEvsSpellDef& Spell, float CurrentMp, EEvsPlaceKind Kind, FString& OutError)
{
	if (Spell.Travel != FName(TEXT("Fly")))
	{
		OutError = TEXT("フライではありません");
		return false;
	}
	if (Caster.State != EEvsMemberState::Active)
	{
		OutError = FString::Printf(TEXT("%s は いま 魔法を 唱えられない"), *Caster.Name);
		return false;
	}
	if (!bLearned)
	{
		OutError = TEXT("フライを まだ 手に入れていない（フライのまきものを拾うと、全員が唱えられる）");
		return false;
	}
	if (!CanUse(EEvsTravelTool::Fly, Kind, OutError))
	{
		return false;
	}
	if (CurrentMp < Spell.MpCost)
	{
		OutError = FString::Printf(TEXT("MP が足りない（フライは %d 要る）"), FMath::CeilToInt(Spell.MpCost));
		return false;
	}
	return true;
}

int32 EvsTravel::FindDungeonAt(const FVector2D& PosM, const TArray<FDungeonSite>& Dungeons)
{
	int32 Best = INDEX_NONE;
	double BestDistSq = 0.0;
	for (int32 Index = 0; Index < Dungeons.Num(); ++Index)
	{
		const FDungeonSite& Site = Dungeons[Index];
		const double DistSq = FVector2D::DistSquared(PosM, Site.Center);
		const bool bRect = Site.HalfSizeM.X > 0.0 && Site.HalfSizeM.Y > 0.0;
		const bool bInside = bRect
			? FMath::Abs(PosM.X - Site.Center.X) <= Site.HalfSizeM.X && FMath::Abs(PosM.Y - Site.Center.Y) <= Site.HalfSizeM.Y
			: Site.RadiusM > 0.0 && DistSq <= FMath::Square(Site.RadiusM);
		if (bInside && (Best == INDEX_NONE || DistSq < BestDistSq))
		{
			Best = Index;
			BestDistSq = DistSq;
		}
	}
	return Best;
}

namespace
{
	const TCHAR* const EvsTravelEntrancePrefix = TEXT("dungeon.entrance.");
}

bool EvsTravel::EntranceOf(const TArray<FName>& Flags, FVector2D& OutPosCm)
{
	const FString Head(EvsTravelEntrancePrefix);
	for (const FName Flag : Flags)
	{
		const FString Text = Flag.ToString();
		FString XText;
		FString YText;
		if (Text.StartsWith(Head) && Text.RightChop(Head.Len()).Split(TEXT("."), &XText, &YText) && XText.IsNumeric() && YText.IsNumeric())
		{
			OutPosCm = FVector2D(FCString::Atod(*XText), FCString::Atod(*YText));
			return true;
		}
	}
	return false;
}

void EvsTravel::RememberEntrance(TArray<FName>& Flags, const FVector2D& PosCm)
{
	ForgetEntrance(Flags);	// 入口は 1 つ：置き換え
	Flags.AddUnique(FName(*FString::Printf(TEXT("%s%d.%d"), EvsTravelEntrancePrefix, FMath::RoundToInt(PosCm.X), FMath::RoundToInt(PosCm.Y))));
}

bool EvsTravel::ForgetEntrance(TArray<FName>& Flags)
{
	const FString Head(EvsTravelEntrancePrefix);
	return Flags.RemoveAll([&Head](const FName& Flag) { return Flag.ToString().StartsWith(Head); }) > 0;
}

bool EvsTravel::FEntranceWatch::Observe(bool bInDungeon, const FVector2D& PosCm, TArray<FName>& Flags)
{
	if (!bInDungeon)
	{
		bHasOutside = true;
		LastOutsideCm = PosCm;
		bWasInside = false;
		return ForgetEntrance(Flags);
	}
	if (bWasInside)
	{
		return false;
	}
	bWasInside = true;
	if (!bHasOutside)
	{
		return false;	// 外の位置を知らない（最初から中）。保存から戻した印があれば、そのまま使う
	}
	RememberEntrance(Flags, LastOutsideCm);
	return true;
}

bool EvsTravel::StepLearned(const TArray<FName>& Flags)
{
	return Flags.Contains(FName(TEXT("magic.step")));
}

void EvsTravel::LearnStep(TArray<FName>& Flags)
{
	Flags.AddUnique(FName(TEXT("magic.step")));
}

bool EvsTravel::CanCastStep(const FEvsPartyMember& Caster, bool bLearned, const FEvsSpellDef& Spell, float CurrentMp, EEvsPlaceKind Kind, bool bHasDungeonEntrance, FString& OutError)
{
	if (Spell.Travel != FName(TEXT("Step")))
	{
		OutError = TEXT("ステップではありません");
		return false;
	}
	if (Caster.State != EEvsMemberState::Active)
	{
		OutError = FString::Printf(TEXT("%s は いま 魔法を 唱えられない"), *Caster.Name);
		return false;
	}
	if (!bLearned)
	{
		OutError = TEXT("ステップを まだ 覚えていない");
		return false;
	}
	if (!CanUse(EEvsTravelTool::Step, Kind, OutError))
	{
		return false;
	}
	if (!bHasDungeonEntrance)
	{
		OutError = TEXT("入ってきた入口が分からないので、ステップを 使えない");
		return false;
	}
	if (CurrentMp < Spell.MpCost)
	{
		OutError = FString::Printf(TEXT("MP が足りない（ステップは %d 要る）"), FMath::CeilToInt(Spell.MpCost));
		return false;
	}
	return true;
}

// ---- 世界のレベルで出す敵の群れの出どころ ----
EvsEnemySource::ESource EvsEnemySource::Resolve(const TArray<FEvsWorldEnemyGroup>& WorldGroups, const TArray<FEvsEnemyGroupDef>& ScenarioGroups, const FVector2D& ScenarioOrigin, TArray<FPlacedGroup>& OutGroups)
{
	OutGroups.Reset();
	for (const FEvsWorldEnemyGroup& Group : WorldGroups)
	{
		FPlacedGroup Placed;
		Placed.UnitType = FName(*Group.UnitType);
		Placed.Count = Group.Count;
		Placed.CenterM = Group.Center;
		Placed.SpreadM = static_cast<float>(Group.SpreadM);
		Placed.PackSeedBase = Group.Center;
		Placed.bFromWorld = true;
		OutGroups.Add(Placed);
	}
	for (const FEvsEnemyGroupDef& Group : ScenarioGroups)
	{
		FPlacedGroup Placed;
		Placed.UnitType = Group.UnitType;
		Placed.Count = Group.Count;
		Placed.CenterM = ScenarioOrigin + Group.Center;
		Placed.SpreadM = Group.SpreadM;
		Placed.PackSeedBase = Group.Center;
		OutGroups.Add(Placed);
	}
	if (WorldGroups.Num() > 0)
	{
		return ScenarioGroups.Num() > 0 ? ESource::Both : ESource::World;
	}
	return ESource::Scenario;
}

const TCHAR* EvsEnemySource::SourceName(ESource Source)
{
	switch (Source)
	{
	case ESource::World: return TEXT("世界の文書の敵の群れ");
	case ESource::Both: return TEXT("世界の文書と仮の場面の敵の群れ");
	default: return TEXT("仮の場面の敵の群れ");
	}
}

void EvsChestSource::Resolve(const TArray<FEvsWorldChest>& WorldChests, const TArray<FEvsChestDef>& ScenarioChests, const FVector2D& ScenarioOrigin, const TSet<FName>& ItemIds, TArray<FEvsChestDef>& OutChests, TArray<FString>& OutSkipped)
{
	OutChests.Reset();
	TSet<FName> Seen;
	for (const FEvsWorldChest& World : WorldChests)
	{
		FEvsChestDef Def;
		Def.Id = FName(*World.Id);
		Def.Location = World.Center - ScenarioOrigin;
		for (const FEvsWorldChestItem& Line : World.Items)
		{
			FEvsChestEntry Entry;
			Entry.Item = FName(*Line.Item);
			Entry.Count = Line.Count;
			Def.Items.Add(Entry);
		}
		TArray<FString> Errors;
		if (World.Id.IsEmpty() || !EvsChest::Validate({ Def }, ItemIds, Errors))
		{
			OutSkipped.Add(FString::Printf(TEXT("世界の宝箱 %s を出しません：%s"), *World.Id, Errors.Num() > 0 ? *FString::Join(Errors, TEXT(" / ")) : TEXT("名前が空です")));
			continue;
		}
		if (Seen.Contains(Def.Id))
		{
			OutSkipped.Add(FString::Printf(TEXT("世界の宝箱 %s を出しません：同じ名前の宝箱があります"), *World.Id));
			continue;
		}
		Seen.Add(Def.Id);
		OutChests.Add(MoveTemp(Def));
	}
	for (const FEvsChestDef& Def : ScenarioChests)
	{
		if (Seen.Contains(Def.Id))
		{
			OutSkipped.Add(FString::Printf(TEXT("仮の場面の宝箱 %s を出しません：同じ名前の世界の宝箱があります"), *Def.Id.ToString()));
			continue;
		}
		Seen.Add(Def.Id);
		OutChests.Add(Def);
	}
}
