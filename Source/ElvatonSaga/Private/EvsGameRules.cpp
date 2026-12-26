#include "EvsGameRules.h"
#include "EvsPaperMarks.h"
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
		break;
	case EScene::Battle:
		Show.bPartyHealth = true;
		break;
	default:
		break;
	}
	return Show;
}

float EvsFade::Alpha(const FState& State)
{
	switch (State.Phase)
	{
	case EPhase::Out: return static_cast<float>(FMath::Clamp(State.PhaseSec / OutSec, 0.0, 1.0));
	case EPhase::Hold: return 1.f;
	case EPhase::In: return static_cast<float>(1.0 - FMath::Clamp(State.PhaseSec / InSec, 0.0, 1.0));
	default: return 0.f;
	}
}

bool EvsFade::Begin(FState& State)
{
	if (State.Phase != EPhase::Idle)
	{
		return false;
	}
	State = { EPhase::Out, 0.0 };
	return true;
}

EvsFade::EStep EvsFade::Advance(FState& State, double DeltaSec)
{
	const double Step = FMath::Clamp(DeltaSec, 0.0, MaxStepSec);
	switch (State.Phase)
	{
	case EPhase::Out:
		State.PhaseSec += Step;
		if (State.PhaseSec >= OutSec)
		{
			State = { EPhase::Hold, 0.0 };
		}
		break;
	case EPhase::Hold:
		// まっ暗な絵が 1 コマ出てから切り替える。
		State = { EPhase::In, 0.0 };
		return EStep::RunSwitch;
	case EPhase::In:
		State.PhaseSec += Step;
		if (State.PhaseSec >= InSec)
		{
			State = FState();
		}
		break;
	default:
		break;
	}
	return EStep::None;
}

FString EvsHud::SelectedMemberLine(const FSelectedMember& Member)
{
	FString Text = FString::Printf(TEXT("選んだ仲間：%s  Lv %d  %s"), *Member.Name, Member.Level, *Member.Role);
	if (Member.bHasHp)
	{
		Text += FString::Printf(TEXT("  体力 %d / %d"), FMath::CeilToInt32(Member.Hp), FMath::CeilToInt32(Member.MaxHp));
	}
	if (Member.bHasMp)
	{
		Text += FString::Printf(TEXT("  MP %.0f / %.0f"), Member.Mp, Member.MaxMp);
	}
	if (!Member.StatusNames.IsEmpty())
	{
		Text += FString::Printf(TEXT("（%s）"), *Member.StatusNames);
	}
	return Text + TEXT("  号令：") + Member.OrderName;
}

FString EvsHud::DebugPersonText(const FDebugPerson& Person)
{
	const FString Head = FString::Printf(TEXT("【開発用】%d %s"), Person.PersonId, *Person.Name);
	if (!Person.bInWorld)
	{
		return Head + TEXT("\n世界にいない");
	}
	return Head + FString::Printf(TEXT("\n体力 %.1f / %.1f\n行動 %s\nブロック %s（プログラム %s）"), Person.Hp, Person.MaxHp, *Person.ActionName,
		Person.BlockId >= 0 ? *FString::FromInt(Person.BlockId) : TEXT("なし"), Person.ProgramName.IsEmpty() ? TEXT("なし") : *Person.ProgramName);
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

TArray<FVector> EvsSceneCamera::EyeOffsetsCm()
{
	TArray<FVector> Offsets = { OffsetCm };
	const FVector Side = OffsetCm.GetSafeNormal2D();
	const double Length = OffsetCm.Size();
	for (const float Pitch : RaisedPitchDeg)
	{
		const double Rad = FMath::DegreesToRadians(static_cast<double>(Pitch));
		Offsets.Add(Side * (Length * FMath::Cos(Rad)) + FVector(0.0, 0.0, Length * FMath::Sin(Rad)));
	}
	return Offsets;
}

FVector EvsSceneCamera::PickEyeCm(const FVector& Target, TFunctionRef<bool(const FVector& Eye)> IsHidden)
{
	FVector Eye = Target;
	for (const FVector& Offset : EyeOffsetsCm())
	{
		Eye = Target + Offset;
		if (!IsHidden(Eye))
		{
			break;
		}
	}
	return Eye;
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

bool EvsQuest::HasReward(const FEvsQuestDef& Def)
{
	return Def.RewardGold > 0 || Def.RewardExp > 0 || (!Def.RewardItem.IsNone() && Def.RewardItemCount > 0);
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

bool EvsQuest::ValidateLinks(const TArray<FEvsQuestDef>& Defs, const TSet<FName>& TalkerIds, const TSet<FName>& ItemIds, TArray<FString>& OutErrors, const TSet<FName>& UntilTalkerIds)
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
		if (!Def.Giver.IsNone() && UntilTalkerIds.Contains(Def.Giver))
		{
			OutErrors.Add(FString::Printf(TEXT("クエスト %s の依頼人「%s」に消える条件（until）が付いている（依頼人は消えてはいけない）"), *Id, *Def.Giver.ToString()));
		}
		if ((Def.Kind == EEvsQuestKind::Talk || Def.Kind == EEvsQuestKind::Escort) && !Def.TargetTalker.IsNone() && !TalkerIds.Contains(Def.TargetTalker))
		{
			OutErrors.Add(FString::Printf(TEXT("クエスト %s の相手「%s」が話せる人にいない"), *Id, *Def.TargetTalker.ToString()));
		}
		if ((Def.Kind == EEvsQuestKind::Talk || Def.Kind == EEvsQuestKind::Escort) && UntilTalkerIds.Contains(Def.TargetTalker))
		{
			OutErrors.Add(FString::Printf(TEXT("クエスト %s の相手「%s」に消える条件（until）が付いている"), *Id, *Def.TargetTalker.ToString()));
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
			? FString::Printf(TEXT("進行中  %s  %d / %d"), *Def.Title, Progress.Count, Def.TargetCount)
			: FString::Printf(TEXT("進行中  %s"), *Def.Title);
	case EEvsQuestState::Completed:
		return GiverName.IsEmpty() ? FString::Printf(TEXT("報告待ち  %s"), *Def.Title)
			: FString::Printf(TEXT("報告待ち  %s  （%s へ）"), *Def.Title, *GiverName);
	case EEvsQuestState::Rewarded:
		return FString::Printf(TEXT("達成  %s"), *Def.Title);
	default:
		return FString();
	}
}

TArray<const FEvsQuestProgress*> EvsQuest::DisplayOrder(const FEvsQuestLog& Log)
{
	TArray<const FEvsQuestProgress*> Order;
	for (const EEvsQuestState State : { EEvsQuestState::Completed, EEvsQuestState::Active, EEvsQuestState::Rewarded })
	{
		for (const FEvsQuestProgress& Progress : Log.Quests)
		{
			if (Progress.State == State)
			{
				Order.Add(&Progress);
			}
		}
	}
	return Order;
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
		TEXT("Four"), TEXT("Five"),	// 号令の 4・5（ここへ行く・この敵を攻める。DEC-345）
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

int32 EvsSave::NewestSlot(const TArray<FEvsSaveSummary>& Summaries)
{
	int32 Best = INDEX_NONE;
	FDateTime BestAt;
	for (int32 Index = 0; Index < Summaries.Num(); ++Index)
	{
		FDateTime At;
		if (Summaries[Index].bReadable && FDateTime::ParseIso8601(*Summaries[Index].SavedAt, At) && (Best == INDEX_NONE || At > BestAt))
		{
			Best = Index;
			BestAt = At;
		}
	}
	return Best;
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
	MigrateStory(Data);
	OutData = MoveTemp(Data);
	return true;
}

void EvsSave::MigrateStory(FEvsSaveData& Data)
{
	if (Data.StoryRevision >= 1)
	{
		return;
	}
	// 0（ガレリアに着く前）は 0 のまま：足した手順から始まる。
	constexpr int32 AddedSteps = 2;
	if (Data.ChapterId == FName(TEXT("ch05")) && Data.ChapterStep >= 1)
	{
		Data.ChapterStep = FMath::Min(Data.ChapterStep, TNumericLimits<int32>::Max() - AddedSteps) + AddedSteps;
	}
	Data.StoryRevision = 1;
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
	Fixed += EvsPaperMarks::Clamp(Data.PaperMarks);
	return Fixed;
}

bool EvsSave::FitToData(FEvsSaveData& Data, const TArray<FEvsPersonDef>& People, const TArray<FEvsUnitTypeDef>& UnitTypes, const TArray<FEvsItemDef>& Items, FDataFix& OutFix, FString& OutError)
{
	OutFix = FDataFix();
	FEvsPartyRoster Roster = Data.Roster;
	FEvsInventoryState Bag = Data.Inventory;
	FDataFix Fix;

	TSet<FName> ItemIds;
	for (const FEvsItemDef& Item : Items)
	{
		ItemIds.Add(Item.Id);
	}
	const auto IsUnknownItem = [&ItemIds](FName Id)
	{
		return ItemIds.Num() > 0 && !ItemIds.Contains(Id);
	};
	const auto NoteUnknown = [&Fix](FName Id, int32 Count)
	{
		Fix.UnknownItems.AddUnique(Id);
		Fix.RemovedItemCount += Count;
	};
	// 身に付けた品の欄（装飾品は古い記録にだけ残る）。
	const auto GearSlots = [](FEvsPartyMember& Member)
	{
		return TArray<FName*, TInlineAllocator<6>>({ &Member.Weapon, &Member.Bow, &Member.Shield, &Member.Armor, &Member.Helmet, &Member.Accessory });
	};

	// ① 人物の表に無い人を外す。種類の確かめより先に行う（無い人は種類も無いことが多く、それで読み込みを断らないため）。
	if (People.Num() > 0)
	{
		for (int32 Index = 0; Index < Roster.Members.Num();)
		{
			FEvsPartyMember& Member = Roster.Members[Index];
			const int32 PersonId = Member.PersonId;
			if (Member.Protagonist || People.ContainsByPredicate([PersonId](const FEvsPersonDef& Person) { return Person.PersonId == PersonId; }))
			{
				++Index;
				continue;
			}
			for (const FName* Gear : GearSlots(Member))
			{
				if (Gear->IsNone())
				{
					continue;
				}
				if (IsUnknownItem(*Gear))
				{
					NoteUnknown(*Gear, 1);
				}
				else if (!EvsInventory::Add(Bag, *Gear, 1))
				{
					++Fix.LostGearCount;
				}
			}
			Fix.RemovedPeople.Add(FString::Printf(TEXT("%d %s"), PersonId, *Member.Name));
			Roster.Members.RemoveAt(Index);
		}
	}

	// ② 残った人の種類。
	if (UnitTypes.Num() > 0)
	{
		for (const FEvsPartyMember& Member : Roster.Members)
		{
			const FName Type = Member.UnitType;
			if (!UnitTypes.ContainsByPredicate([Type](const FEvsUnitTypeDef& Def) { return Def.Id == Type; }))
			{
				OutError = FString::Printf(TEXT("記録の人物「%s」の種類「%s」が、ゲームのデータにありません"), *Member.Name, *Type.ToString());
				return false;
			}
		}
	}

	// ③ 品の表に無い品。
	for (auto It = Bag.Items.CreateIterator(); It; ++It)
	{
		if (IsUnknownItem(It->Key))
		{
			NoteUnknown(It->Key, It->Value);
			It.RemoveCurrent();
		}
	}
	for (FEvsPartyMember& Member : Roster.Members)
	{
		for (FName* Gear : GearSlots(Member))
		{
			if (!Gear->IsNone() && IsUnknownItem(*Gear))
			{
				NoteUnknown(*Gear, 1);
				*Gear = NAME_None;
			}
		}
	}

	Data.Roster = MoveTemp(Roster);
	Data.Inventory = MoveTemp(Bag);
	OutFix = MoveTemp(Fix);
	return true;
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
	Params.ResistFire = Type.ResistFire * Bonus.FireTaken;
	Params.ResistIce = Type.ResistIce * Bonus.IceTaken;
	Params.ResistWater = Bonus.WaterTaken;	// 敵の種類には水の効きやすさを付けない（DEC-344(4)）ので、装備の分だけ
	Params.AquaticScale = Bonus.AquaticScale;
	Params.bAquatic = Type.Aquatic;
	Params.bBoss = Type.Boss;
	Params.ResistMagic = Type.ResistMagic;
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
	Params.bDeathGaze = Type.DeathGaze;	// デスゲイズの即死の目
	Params.bParticleBeam = Type.ParticleBeam;	// エレメンタルの荷電粒子砲（DEC-421）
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
	Params.SpellAttack = Type.SpellAttack * Scale * Type.DealtDamageScale;	// 強さの倍率は、ふつうの攻撃と同じに掛ける
	Params.BehaviorIndex = BehaviorIndex;
	return Params;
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
		Def.OpenFlag = World.OpenFlag.IsEmpty() ? FName() : FName(*World.OpenFlag);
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

void EvsChestSource::DropDeadOpenFlags(TArray<FEvsChestDef>& Chests, const TArray<FEvsUnitTypeDef>& UnitTypes, TArray<FString>& OutWarnings)
{
	for (FEvsChestDef& Def : Chests)
	{
		if (!Def.OpenFlag.IsNone() && !UnitTypes.ContainsByPredicate([&Def](const FEvsUnitTypeDef& T) { return T.DefeatFlag == Def.OpenFlag; }))
		{
			OutWarnings.Add(FString::Printf(TEXT("宝箱 %s の開く印 %s を立てる敵がいないので、初めから開く箱にします"), *Def.Id.ToString(), *Def.OpenFlag.ToString()));
			Def.OpenFlag = FName();
		}
	}
}

// ---------------- ラゴンの影（手引き 01 の手順 4）----------------

bool EvsSeal::ShouldShowShadows(FName ChapterId, int32 ChapterStep, bool bSealed, bool bHeroInTemple)
{
	// 第 8 章の手順の数（GameData/chapters.json）。ChapterStep がこの数に来たら、章を終えた。
	constexpr int32 Ch08StepCount = 3;
	return bHeroInTemple && !bSealed && ChapterId == FName(TEXT("ch08")) && ChapterStep >= Ch08StepCount;
}
