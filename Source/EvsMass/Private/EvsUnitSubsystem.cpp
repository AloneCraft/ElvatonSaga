#include "EvsUnitSubsystem.h"
#include "EvsGroundSubsystem.h"
#include "EvsUnitVisualizer.h"
#include "EvsWorldActors.h"
#include "Animation/AnimSequence.h"
#include "Engine/SkeletalMesh.h"
#include "MassEntityManager.h"
#include "MassEntitySubsystem.h"
#include "Mass/EntityFragments.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"

DEFINE_LOG_CATEGORY(LogEvsMass);

namespace
{
	TAutoConsoleVariable<int32> CVarShowUnitVisuals(
		TEXT("evs.Units.ShowVisuals"), 1,
		TEXT("1: 人物の仮の表示（円柱）を出す。0: 出さない（処理時間の切り分け用）。"));
}

bool UEvsUnitSubsystem::ShouldShowVisuals()
{
	return CVarShowUnitVisuals.GetValueOnGameThread() != 0;
}

// ---------------- FEvsSpatialHash ----------------

void FEvsSpatialHash::Reset()
{
	Entries.Reset();
	MaxRadiusCm = 0.f;
	IndexByEntity.Reset();
	for (TPair<FIntPoint, TArray<int32>>& Cell : Cells)
	{
		Cell.Value.Reset();
	}
	// 人物が動き回ると空の升目がたまるので、ときどき捨てる。
	if (Cells.Num() > 4096)
	{
		Cells.Empty();
	}
}

void FEvsSpatialHash::Add(const FEvsSpatialEntry& Entry)
{
	const int32 Index = Entries.Add(Entry);
	MaxRadiusCm = FMath::Max(MaxRadiusCm, Entry.RadiusCm);
	const FIntPoint Key(FMath::FloorToInt32(Entry.Location.X / CellCm), FMath::FloorToInt32(Entry.Location.Y / CellCm));
	Cells.FindOrAdd(Key).Add(Index);
	IndexByEntity.Add(Entry.Entity, Index);
}

const FEvsSpatialEntry* FEvsSpatialHash::Find(FMassEntityHandle Entity) const
{
	if (const int32* Index = IndexByEntity.Find(Entity))
	{
		return &Entries[*Index];
	}
	return nullptr;
}

// ---------------- FEvsFrameStats ----------------

void FEvsFrameStats::EndFrame()
{
	double FrameMs = 0.0;
	double MsByProcessor[NumProcessors] = {};
	for (int32 Index = 0; Index < NumProcessors; ++Index)
	{
		const uint64 Cycles = CyclesThisFrame[Index].exchange(0, std::memory_order_relaxed);
		const double Ms = FPlatformTime::ToMilliseconds64(Cycles);
		MsByProcessor[Index] = Ms;
		TotalMsByProcessor[Index] += Ms;
		if (Ms > MaxMsByProcessor[Index])
		{
			MaxMsByProcessor[Index] = Ms;
			MaxFrameByProcessor[Index] = Frames;
		}
		FrameMs += Ms;
	}
	if (FrameMs <= 0.0)
	{
		return;	// 人物の処理が動かなかったフレームは数えない
	}
	if (bRecordSeries)
	{
		if (TotalSeries.Num() < MaxSeriesFrames)
		{
			TotalSeries.Add(static_cast<float>(FrameMs));
			for (int32 Index = 0; Index < NumProcessors; ++Index)
			{
				ProcessorSeries[Index].Add(static_cast<float>(MsByProcessor[Index]));
			}
		}
		else
		{
			bSeriesTruncated = true;
		}
	}
	TotalMs += FrameMs;
	if (FrameMs > MaxMs)
	{
		MaxMs = FrameMs;
		MaxFrameIndex = Frames;
	}
	++Frames;
}

void FEvsFrameStats::Reset()
{
	for (int32 Index = 0; Index < NumProcessors; ++Index)
	{
		CyclesThisFrame[Index].store(0, std::memory_order_relaxed);
		TotalMsByProcessor[Index] = 0.0;
		MaxMsByProcessor[Index] = 0.0;
		MaxFrameByProcessor[Index] = -1;
		ProcessorSeries[Index].Reset();
	}
	TotalSeries.Reset();
	bSeriesTruncated = false;
	TotalMs = 0.0;
	MaxMs = 0.0;
	Frames = 0;
	MaxFrameIndex = -1;
}

const TCHAR* FEvsFrameStats::GetProcessorName(EEvsProcessorId Id)
{
	switch (Id)
	{
	case EEvsProcessorId::ActorSync: return TEXT("actorSync");
	case EEvsProcessorId::SpatialHash: return TEXT("spatialHash");
	case EEvsProcessorId::Targeting: return TEXT("targeting");
	case EEvsProcessorId::Behavior: return TEXT("behavior");
	case EEvsProcessorId::Steering: return TEXT("steering");
	case EEvsProcessorId::Attack: return TEXT("attack");
	case EEvsProcessorId::Damage: return TEXT("damage");
	case EEvsProcessorId::VisualSync: return TEXT("visualSync");
	case EEvsProcessorId::Status: return TEXT("status");
	default: return TEXT("unknown");
	}
}

// ---------------- UEvsUnitSubsystem ----------------

void UEvsUnitSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Collection.InitializeDependency<UMassEntitySubsystem>();
	Super::Initialize(Collection);
	if (const UWorld* World = GetWorld(); World && World->IsGameWorld())
	{
		for (UObject* Asset : TArray<UObject*>{ EvsVisual::LoadMannequin(false), EvsVisual::LoadMannequin(true), EvsVisual::LoadMannequinAnim(TEXT("Idle")), EvsVisual::LoadMannequinAnim(TEXT("Walk")), EvsVisual::LoadMannequinAnim(TEXT("Jog")),
			EvsVisual::LoadMannequinAnim(TEXT("Dodge")), EvsVisual::LoadMannequinAnim(TEXT("Attack1")), EvsVisual::LoadMannequinAnim(TEXT("Attack2")), EvsVisual::LoadMannequinAnim(TEXT("Attack3")),
			EvsVisual::LoadMannequinAnim(TEXT("AttackCharged")), EvsVisual::LoadMannequinAnim(TEXT("Death")) })
		{
			if (Asset)
			{
				PreloadedVisuals.Add(Asset);
			}
		}
	}
}

void UEvsUnitSubsystem::Deinitialize()
{
	Units.Reset();
	OnUnitDied.Clear();
	OnCombatEvent.Clear();
	Super::Deinitialize();
}

TStatId UEvsUnitSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UEvsUnitSubsystem, STATGROUP_Tickables);
}

FMassEntityManager* UEvsUnitSubsystem::GetEntityManager() const
{
	if (const UWorld* World = GetWorld())
	{
		if (UMassEntitySubsystem* EntitySubsystem = World->GetSubsystem<UMassEntitySubsystem>())
		{
			return &EntitySubsystem->GetMutableEntityManager();
		}
	}
	return nullptr;
}

void UEvsUnitSubsystem::EnsureArchetypes(FMassEntityManager& EntityManager)
{
	if (UnitArchetype.IsValid())
	{
		return;
	}
	const UScriptStruct* Common[] = {
		FTransformFragment::StaticStruct(),
		FEvsUnitFragment::StaticStruct(),
		FEvsHealthFragment::StaticStruct(),
		FEvsCombatStatsFragment::StaticStruct(),
		FEvsAttackStateFragment::StaticStruct(),
		FEvsTargetFragment::StaticStruct(),
		FEvsPerceptionFragment::StaticStruct(),
		FEvsBehaviorFragment::StaticStruct(),
		FEvsMoveFragment::StaticStruct(),
		FEvsSpellFragment::StaticStruct(),
		FEvsStatusFragment::StaticStruct(),
		FEvsTraitFragment::StaticStruct(),
	};
	UnitArchetype = EntityManager.CreateArchetype(MakeArrayView(Common));

	TArray<const UScriptStruct*> WithTag(Common, UE_ARRAY_COUNT(Common));
	WithTag.Add(FEvsActorDrivenTag::StaticStruct());
	ActorDrivenArchetype = EntityManager.CreateArchetype(MakeArrayView(WithTag));
}

int32 UEvsUnitSubsystem::SpawnUnit(const FEvsUnitSpawnParams& Params)
{
	check(IsInGameThread());
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!EntityManager)
	{
		UE_LOG(LogEvsMass, Error, TEXT("人物を生成できません：MassEntity のサブシステムがありません"));
		return 0;
	}
	if (EntityManager->IsProcessing())
	{
		UE_LOG(LogEvsMass, Error, TEXT("人物の処理が動いている間は生成できません"));
		return 0;
	}
	EnsureArchetypes(*EntityManager);

	const FMassEntityHandle Entity = EntityManager->CreateEntity(Params.bActorDriven ? ActorDrivenArchetype : UnitArchetype);
	const int32 UnitId = NextUnitId++;

	EntityManager->GetFragmentDataChecked<FTransformFragment>(Entity).GetMutableTransform().SetLocation(Params.Location);

	FEvsUnitFragment& Unit = EntityManager->GetFragmentDataChecked<FEvsUnitFragment>(Entity);
	Unit.UnitId = UnitId;
	Unit.PersonId = Params.PersonId;
	Unit.TypeIndex = Params.TypeIndex;
	Unit.Team = Params.Team;
	// 並び番号は、生きている味方が使っていない、いちばん若い番号（倒れた・去った人の番号は空きとして再び使う）。
	const bool bSlotted = Params.Team == EEvsTeam::Ally && !Params.bActorDriven;
	Unit.FormationSlot = 0;
	if (bSlotted)
	{
		while (UsedAllySlots.Contains(Unit.FormationSlot))
		{
			++Unit.FormationSlot;
		}
		UsedAllySlots.Add(Unit.FormationSlot);
	}

	FEvsHealthFragment& Health = EntityManager->GetFragmentDataChecked<FEvsHealthFragment>(Entity);
	Health.MaxHp = FMath::Max(1.f, Params.MaxHp);
	Health.Hp = Params.Hp < 0.f ? Health.MaxHp : FMath::Min(Params.Hp, Health.MaxHp);

	FEvsCombatStatsFragment& Stat = EntityManager->GetFragmentDataChecked<FEvsCombatStatsFragment>(Entity);
	Stat.Attack = Params.Attack;
	Stat.Defense = Params.Defense;
	Stat.RangeCm = Params.RangeCm;
	Stat.MeleeAttack = FMath::Max(0.f, Params.MeleeAttack);
	Stat.MeleeRangeCm = Params.MeleeRangeCm;
	Stat.IntervalSec = FMath::Max(0.05f, Params.IntervalSec);
	Stat.SpeedCm = Params.SpeedCm;
	Stat.RadiusCm = Params.RadiusCm;
	Stat.AggroCm = Params.AggroCm;
	Stat.HealPower = FMath::Max(0.f, Params.HealPower);
	Stat.HealCooldownSec = FMath::Max(0.1f, Params.HealCooldownSec);
	Stat.ResistFire = FMath::Max(0.f, Params.ResistFire);
	Stat.ResistIce = FMath::Max(0.f, Params.ResistIce);
	Stat.ResistMagic = FMath::Max(0.f, Params.ResistMagic);
	Stat.ResistWater = FMath::Max(0.f, Params.ResistWater);
	Stat.AquaticScale = FMath::Max(0.f, Params.AquaticScale);
	Stat.bAquatic = Params.bAquatic;
	Stat.bBoss = Params.bBoss;
	Stat.HitPoisonLevel = FMath::Max(0, Params.HitPoisonLevel);
	Stat.Agility = FMath::Max(0.f, Params.Agility);
	Stat.bDeathGaze = Params.bDeathGaze;
	Stat.bParticleBeam = Params.bParticleBeam;
	Stat.bGazeProof = Params.bGazeProof;

	// 説明書にある敵の性質（仕様書 05.07.04）。持ち場は生まれた場所。
	FEvsTraitFragment& Trait = EntityManager->GetFragmentDataChecked<FEvsTraitFragment>(Entity);
	Trait.Home = Params.Location;
	Trait.LeashCm = FMath::Max(0.f, Params.LeashCm);
	Trait.AggroKeepScale = FMath::Max(1.f, Params.AggroKeepScale);
	Trait.UnawareAggroCm = FMath::Max(0.f, Params.UnawareAggroCm);
	Trait.StillAggroScale = FMath::Clamp(Params.StillAggroScale, 0.f, 1.f);
	Trait.HiddenRevealCm = FMath::Max(0.f, Params.HiddenRevealCm);
	Trait.bRevealed = Trait.HiddenRevealCm <= 0.f;
	Trait.bStationary = Params.bStationary;
	Trait.DefenseEffectScale = FMath::Clamp(Params.DefenseEffectScale, 0.f, 1.f);
	Trait.BackDamageScale = FMath::Max(0.f, Params.BackDamageScale);
	Trait.bSonic = Params.bSonic;
	Trait.SpellStartCm = FMath::Max(0.f, Params.SpellStartCm);

	FEvsSpellFragment& Spell = EntityManager->GetFragmentDataChecked<FEvsSpellFragment>(Entity);
	Spell.MaxMp = FMath::Max(0.f, Params.MaxMp);
	Spell.Mp = Spell.MaxMp;
	Spell.SpellAttack = FMath::Max(0.f, Params.SpellAttack);
	Spell.SlotCount = 0;
	auto AddSlot = [&Spell](const FEvsSpellSlot& In)
	{
		if (Spell.SlotCount >= FEvsSpellFragment::MaxSlots)
		{
			return;
		}
		FEvsSpellSlot& Slot = Spell.Slots[Spell.SlotCount++];
		Slot = In;
		Slot.Power = FMath::Max(0.f, In.Power);
		Slot.RadiusCm = FMath::Max(50.f, In.RadiusCm);
		Slot.RangeCm = FMath::Max(100.f, In.RangeCm);
		Slot.CooldownSec = FMath::Max(0.5f, In.CooldownSec);
		Slot.StatusSec = FMath::Max(0.f, In.StatusSec);
		Slot.StatusMagnitude = FMath::Max(0.f, In.StatusMagnitude);
		Slot.MpCost = FMath::Max(0.f, In.MpCost);
		Slot.NextTime = 0.0;
	};
	for (const FEvsSpellSlot& In : Params.Spells)
	{
		AddSlot(In);
	}
	if (Spell.SlotCount == 0 && EvsSpell::HasSpell(Params.SpellPower, Params.SpellStatus))
	{
		// 前の書き方（魔法 1 つ）。
		FEvsSpellSlot Legacy;
		Legacy.Power = Params.SpellPower;
		Legacy.RadiusCm = Params.SpellRadiusCm;
		Legacy.RangeCm = Params.SpellRangeCm;
		Legacy.CooldownSec = Params.SpellCooldownSec;
		Legacy.Element = Params.SpellElement;
		Legacy.Status = Params.SpellStatus;
		Legacy.StatusSec = Params.SpellStatusSec;
		Legacy.StatusMagnitude = Params.SpellStatusMagnitude;
		Legacy.MpCost = Params.SpellMpCost;
		AddSlot(Legacy);
	}
	EvsSpell::Activate(Spell, Spell.SlotCount > 0 ? 0 : INDEX_NONE);

	// 探す時刻を人ごとにずらし、同じフレームに探索が集中しないようにする。
	const double Now = GetWorld()->GetTimeSeconds();
	EntityManager->GetFragmentDataChecked<FEvsTargetFragment>(Entity).NextSearchTime = Now + (UnitId % 10) * 0.05;
	EntityManager->GetFragmentDataChecked<FEvsAttackStateFragment>(Entity).NextAttackTime = Now + (UnitId % 7) * 0.1;
	EntityManager->GetFragmentDataChecked<FEvsBehaviorFragment>(Entity).ProgramIndex = Programs.IsValidIndex(Params.BehaviorIndex) ? Params.BehaviorIndex : INDEX_NONE;

	FUnitRecord Record;
	Record.Entity = Entity;
	Record.Team = Params.Team;
	Record.bFormationSlotted = bSlotted;
	Record.FormationSlot = Unit.FormationSlot;
	Units.Add(UnitId, Record);
	++AliveCount[static_cast<int32>(Params.Team)];
	return UnitId;
}

void UEvsUnitSubsystem::DespawnAllUnits()
{
	check(IsInGameThread());
	FMassEntityManager* EntityManager = GetEntityManager();
	if (EntityManager && !EntityManager->IsProcessing())
	{
		TArray<FMassEntityHandle> Entities;
		for (const TPair<int32, FUnitRecord>& Pair : Units)
		{
			if (EntityManager->IsEntityValid(Pair.Value.Entity))
			{
				Entities.Add(Pair.Value.Entity);
			}
		}
		EntityManager->BatchDestroyEntities(Entities);
	}
	Units.Reset();
	UsedAllySlots.Reset();
	EnemyNoticeScale = 1.f;
	AliveCount[0] = AliveCount[1] = 0;
	LeaderUnitId = 0;
	LeaderActor.Reset();
	SpatialHash.Reset();
	DamageRequests.Reset();
	HealRequests.Reset();
	AreaAttacks.Reset();
	Projectiles.Reset();
	PendingDeaths.Reset();
	UpdateVisuals({}, {});
}

bool UEvsUnitSubsystem::DespawnUnit(int32 UnitId)
{
	check(IsInGameThread());
	const FUnitRecord* Record = Units.Find(UnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!Record || UnitId == LeaderUnitId || !EntityManager || EntityManager->IsProcessing())
	{
		return false;
	}
	if (EntityManager->IsEntityValid(Record->Entity))
	{
		EntityManager->DestroyEntity(Record->Entity);
	}
	NotifyUnitRemoved(UnitId);	// 人数の数と単位の表を直す（見た目と近くの表は毎フレーム作り直す）
	return true;
}

int32 UEvsUnitSubsystem::GetAliveCount(EEvsTeam Team) const
{
	return AliveCount[static_cast<int32>(Team)];
}

bool UEvsUnitSubsystem::GetUnitHealth(int32 UnitId, float& OutHp, float& OutMaxHp) const
{
	const FUnitRecord* Record = Units.Find(UnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!Record || !EntityManager || !EntityManager->IsEntityValid(Record->Entity))
	{
		return false;
	}
	const FEvsHealthFragment& Health = EntityManager->GetFragmentDataChecked<FEvsHealthFragment>(Record->Entity);
	OutHp = Health.Hp;
	OutMaxHp = Health.MaxHp;
	return true;
}

bool UEvsUnitSubsystem::SetUnitDamageTakenScale(int32 UnitId, float Scale)
{
	const FUnitRecord* Record = Units.Find(UnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!Record || !EntityManager || !EntityManager->IsEntityValid(Record->Entity))
	{
		return false;
	}
	EntityManager->GetFragmentDataChecked<FEvsCombatStatsFragment>(Record->Entity).DamageTakenScale = FMath::Max(0.f, Scale);
	return true;
}

bool UEvsUnitSubsystem::GetUnitDamageTakenScale(int32 UnitId, float& OutScale) const
{
	const FUnitRecord* Record = Units.Find(UnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!Record || !EntityManager || !EntityManager->IsEntityValid(Record->Entity))
	{
		return false;
	}
	OutScale = EntityManager->GetFragmentDataChecked<FEvsCombatStatsFragment>(Record->Entity).DamageTakenScale;
	return true;
}

int32 UEvsUnitSubsystem::GetUnitTargetUnitId(int32 UnitId) const
{
	const FUnitRecord* Record = Units.Find(UnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!Record || !EntityManager || !EntityManager->IsEntityValid(Record->Entity))
	{
		return 0;
	}
	const FEvsTargetFragment& Target = EntityManager->GetFragmentDataChecked<FEvsTargetFragment>(Record->Entity);
	const FEvsUnitFragment* Unit = Target.bHasTarget && EntityManager->IsEntityValid(Target.Target) ? EntityManager->GetFragmentDataPtr<FEvsUnitFragment>(Target.Target) : nullptr;
	return Unit ? Unit->UnitId : 0;
}

bool UEvsUnitSubsystem::IsUnitGuarding(int32 UnitId) const
{
	const FUnitRecord* Record = Units.Find(UnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!Record || !EntityManager || !EntityManager->IsEntityValid(Record->Entity))
	{
		return false;
	}
	return EntityManager->GetFragmentDataChecked<FEvsMoveFragment>(Record->Entity).bGuarding;
}

bool UEvsUnitSubsystem::SetUnitSealTraits(int32 UnitId, bool bUnkillable, bool bStatusImmune, float ChargeSec, float HitMaxHpRatio)
{
	const FUnitRecord* Record = Units.Find(UnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!Record || !EntityManager || !EntityManager->IsEntityValid(Record->Entity))
	{
		return false;
	}
	FEvsCombatStatsFragment& Stat = EntityManager->GetFragmentDataChecked<FEvsCombatStatsFragment>(Record->Entity);
	Stat.bUnkillable = bUnkillable;
	Stat.bStatusImmune = bStatusImmune;
	Stat.ChargeSec = FMath::Max(0.f, ChargeSec);
	Stat.HitMaxHpRatio = FMath::Max(0.f, HitMaxHpRatio);
	return true;
}

bool UEvsUnitSubsystem::GetUnitStatus(int32 UnitId, EEvsStatusKind Kind, float& OutRemainingSec) const
{
	const FUnitRecord* Record = Units.Find(UnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!Record || !EntityManager || !EntityManager->IsEntityValid(Record->Entity))
	{
		return false;
	}
	const FEvsStatusFragment& Status = EntityManager->GetFragmentDataChecked<FEvsStatusFragment>(Record->Entity);
	for (const FEvsStatusEffect& Effect : Status.Effects)
	{
		if (Effect.Kind == Kind && Effect.RemainingSec > 0.f)
		{
			OutRemainingSec = Effect.RemainingSec;
			return true;
		}
	}
	return false;
}

float UEvsUnitSubsystem::GetUnitSpeedScale(int32 UnitId) const
{
	const FUnitRecord* Record = Units.Find(UnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!Record || !EntityManager || !EntityManager->IsEntityValid(Record->Entity))
	{
		return 1.f;
	}
	return EntityManager->GetFragmentDataChecked<FEvsStatusFragment>(Record->Entity).SpeedScale;
}

float UEvsUnitSubsystem::GetUnitFootingScale(int32 UnitId) const
{
	const FUnitRecord* Record = Units.Find(UnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!Record || !EntityManager || !EntityManager->IsEntityValid(Record->Entity))
	{
		return 1.f;
	}
	return EntityManager->GetFragmentDataChecked<FEvsStatusFragment>(Record->Entity).FootingScale;
}

float UEvsUnitSubsystem::GetUnitWalkSpeedCm(int32 UnitId) const
{
	const FUnitRecord* Record = Units.Find(UnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!Record || !EntityManager || !EntityManager->IsEntityValid(Record->Entity))
	{
		return 0.f;
	}
	const FEvsStatusFragment& Status = EntityManager->GetFragmentDataChecked<FEvsStatusFragment>(Record->Entity);
	return EntityManager->GetFragmentDataChecked<FEvsCombatStatsFragment>(Record->Entity).SpeedCm * Status.SpeedScale * Status.FootingScale;
}

int32 UEvsUnitSubsystem::GetUnitPoisonLevel(int32 UnitId) const
{
	const FUnitRecord* Record = Units.Find(UnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!Record || !EntityManager || !EntityManager->IsEntityValid(Record->Entity))
	{
		return 0;
	}
	return EvsPoison::Level(EntityManager->GetFragmentDataChecked<FEvsStatusFragment>(Record->Entity));
}

FString UEvsUnitSubsystem::GetUnitPoisonName(int32 UnitId) const
{
	const FUnitRecord* Record = Units.Find(UnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!Record || !EntityManager || !EntityManager->IsEntityValid(Record->Entity))
	{
		return FString();
	}
	const FEvsStatusFragment& Status = EntityManager->GetFragmentDataChecked<FEvsStatusFragment>(Record->Entity);
	return EvsPoison::DisplayName(EvsPoison::Level(Status), Status.bPoisonEasedFromThree);
}

FString UEvsUnitSubsystem::GetUnitStatusText(int32 UnitId) const
{
	const FUnitRecord* Record = Units.Find(UnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!Record || !EntityManager || !EntityManager->IsEntityValid(Record->Entity))
	{
		return FString();
	}
	return EvsStatusMark::NamesWithPoisonName(EntityManager->GetFragmentDataChecked<FEvsStatusFragment>(Record->Entity));
}

bool UEvsUnitSubsystem::IsUnitBeaming(int32 UnitId) const
{
	const FUnitRecord* Record = Units.Find(UnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!Record || !EntityManager || !EntityManager->IsEntityValid(Record->Entity))
	{
		return false;
	}
	return EntityManager->GetFragmentDataChecked<FEvsAttackStateFragment>(Record->Entity).BeamStartTime >= 0.0;
}

bool UEvsUnitSubsystem::IsUnitGazeCharging(int32 UnitId) const
{
	const FUnitRecord* Record = Units.Find(UnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!Record || !EntityManager || !EntityManager->IsEntityValid(Record->Entity))
	{
		return false;
	}
	return EntityManager->GetFragmentDataChecked<FEvsAttackStateFragment>(Record->Entity).GazeFireTime > 0.0;
}

void UEvsUnitSubsystem::CollectStatusMarks(TArray<FEvsStatusMark>& OutMarks) const
{
	OutMarks.Reset();
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!EntityManager)
	{
		return;
	}
	for (const TPair<int32, FUnitRecord>& Pair : Units)
	{
		if (!EntityManager->IsEntityValid(Pair.Value.Entity))
		{
			continue;
		}
		// 状態を先に見て、かかっていない人（ほとんど）は、位置などを読まずに飛ばす。
		EEvsStatusKind Kind = EvsStatusMark::Pick(EntityManager->GetFragmentDataChecked<FEvsStatusFragment>(Pair.Value.Entity));
		// デスアイの目が光っている間は、白い印を優先する（避けられる合図）。
		if (EntityManager->GetFragmentDataChecked<FEvsAttackStateFragment>(Pair.Value.Entity).GazeFireTime > 0.0)
		{
			Kind = EEvsStatusKind::DeathGaze;
		}
		// 溜めの間（ラゴンの影の重い 1 撃。手引き 01 の手順 3／荷電粒子砲を撃つまで。DEC-421）は、紫の印を出す。
		const FEvsAttackStateFragment& Charge = EntityManager->GetFragmentDataChecked<FEvsAttackStateFragment>(Pair.Value.Entity);
		if (Charge.ChargeFireTime > 0.0 || (Charge.BeamStartTime >= 0.0 && Charge.BeamPulsesDone == 0))
		{
			Kind = EEvsStatusKind::Charging;
		}
		if (Kind == EEvsStatusKind::None ||EntityManager->GetFragmentDataChecked<FEvsHealthFragment>(Pair.Value.Entity).Hp <= 0.f)
		{
			continue;
		}
		float HeightCm = EvsStatusMark::DefaultHeightCm;
		if (const FEvsTypeVisual* Visual = TypeVisuals.Find(EntityManager->GetFragmentDataChecked<FEvsUnitFragment>(Pair.Value.Entity).TypeIndex))
		{
			HeightCm = Visual->HeightCm();
		}
		FEvsStatusMark& Mark = OutMarks.AddDefaulted_GetRef();
		Mark.Kind = Kind;
		Mark.Location = EntityManager->GetFragmentDataChecked<FTransformFragment>(Pair.Value.Entity).GetTransform().GetLocation()
			+ FVector(0.0, 0.0, HeightCm + EvsStatusMark::AboveHeadCm);
	}
}

int32 UEvsUnitSubsystem::CureUnitPoison(int32 UnitId, int32 Levels)
{
	const FUnitRecord* Record = Units.Find(UnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!Record || !EntityManager || !EntityManager->IsEntityValid(Record->Entity) || Levels <= 0)
	{
		return 0;
	}
	return EvsPoison::CureByAntidote(EntityManager->GetFragmentDataChecked<FEvsStatusFragment>(Record->Entity), Levels);
}

float UEvsUnitSubsystem::GetUnitAttackScale(int32 UnitId) const
{
	const FUnitRecord* Record = Units.Find(UnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!Record || !EntityManager || !EntityManager->IsEntityValid(Record->Entity))
	{
		return 1.f;
	}
	return EntityManager->GetFragmentDataChecked<FEvsStatusFragment>(Record->Entity).AttackScale;
}

bool UEvsUnitSubsystem::AddUnitStatus(int32 UnitId, EEvsStatusKind Kind, float Sec, float Magnitude)
{
	const FUnitRecord* Record = Units.Find(UnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!Record || !EntityManager || !EntityManager->IsEntityValid(Record->Entity) || Kind == EEvsStatusKind::None || Sec <= 0.f)
	{
		return false;
	}
	FEvsStatusFragment& Status = EntityManager->GetFragmentDataChecked<FEvsStatusFragment>(Record->Entity);
	Sec = EvsPoison::StartSec(Kind, Sec);
	if (Kind == EEvsStatusKind::Poison)
	{
		Status.bPoisonEasedFromThree = false;	// どくけし以外で毒の重さが変わる（DEC-228）
	}
	FEvsStatusEffect* Slot = nullptr;
	for (FEvsStatusEffect& Effect : Status.Effects)
	{
		if (Effect.Kind == Kind && Effect.RemainingSec > 0.f)
		{
			Effect.RemainingSec = FMath::Max(Effect.RemainingSec, Sec);
			Effect.Magnitude = FMath::Max(Effect.Magnitude, Magnitude);
			return true;
		}
		if (!Slot && (Effect.Kind == EEvsStatusKind::None || Effect.RemainingSec <= 0.f))
		{
			Slot = &Effect;
		}
	}
	if (!Slot)
	{
		return false;	// 空きが無い（試験の入口なので、入れ替えはしない）
	}
	Slot->Kind = Kind;
	Slot->RemainingSec = Sec;
	Slot->Magnitude = Magnitude;
	Slot->TickTimer = 0.f;
	Slot->SourceUnitId = 0;
	return true;
}

bool UEvsUnitSubsystem::SetUnitHealth(int32 UnitId, float Hp)
{
	const FUnitRecord* Record = Units.Find(UnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!Record || !EntityManager || !EntityManager->IsEntityValid(Record->Entity))
	{
		return false;
	}
	FEvsHealthFragment& Health = EntityManager->GetFragmentDataChecked<FEvsHealthFragment>(Record->Entity);
	Health.Hp = FMath::Clamp(Hp, 0.f, Health.MaxHp);
	return true;
}

bool UEvsUnitSubsystem::GetUnitCombatStats(int32 UnitId, float& OutMaxHp, float& OutAttack, float& OutDefense) const
{
	const FUnitRecord* Record = Units.Find(UnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!Record || !EntityManager || !EntityManager->IsEntityValid(Record->Entity))
	{
		return false;
	}
	const FEvsHealthFragment& Health = EntityManager->GetFragmentDataChecked<FEvsHealthFragment>(Record->Entity);
	const FEvsCombatStatsFragment& CombatStats = EntityManager->GetFragmentDataChecked<FEvsCombatStatsFragment>(Record->Entity);
	OutMaxHp = Health.MaxHp;
	OutAttack = CombatStats.Attack;
	OutDefense = CombatStats.Defense;
	return true;
}

bool UEvsUnitSubsystem::SetUnitCombatStats(int32 UnitId, float MaxHp, float Attack, float Defense)
{
	const FUnitRecord* Record = Units.Find(UnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!Record || !EntityManager || !EntityManager->IsEntityValid(Record->Entity) || MaxHp <= 0.f)
	{
		return false;
	}
	FEvsHealthFragment& Health = EntityManager->GetFragmentDataChecked<FEvsHealthFragment>(Record->Entity);
	FEvsCombatStatsFragment& CombatStats = EntityManager->GetFragmentDataChecked<FEvsCombatStatsFragment>(Record->Entity);
	const float Gain = FMath::Max(0.f, MaxHp - Health.MaxHp);
	Health.MaxHp = MaxHp;
	// 倒れている人（体力 0）は、装備を変えても起き上がらせない。
	Health.Hp = Health.Hp > 0.f ? FMath::Clamp(Health.Hp + Gain, 0.f, MaxHp) : 0.f;
	CombatStats.Attack = Attack;
	CombatStats.Defense = Defense;
	return true;
}

bool UEvsUnitSubsystem::SetUnitAttackModes(int32 UnitId, float RangeCm, float MeleeAttack, float MeleeRangeCm)
{
	const FUnitRecord* Record = Units.Find(UnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!Record || !EntityManager || !EntityManager->IsEntityValid(Record->Entity))
	{
		return false;
	}
	FEvsCombatStatsFragment& Stat = EntityManager->GetFragmentDataChecked<FEvsCombatStatsFragment>(Record->Entity);
	Stat.RangeCm = RangeCm;
	Stat.MeleeAttack = FMath::Max(0.f, MeleeAttack);
	Stat.MeleeRangeCm = MeleeRangeCm;
	return true;
}

bool UEvsUnitSubsystem::GetUnitAttackModes(int32 UnitId, float& OutRangeCm, float& OutMeleeAttack, float& OutMeleeRangeCm) const
{
	const FUnitRecord* Record = Units.Find(UnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!Record || !EntityManager || !EntityManager->IsEntityValid(Record->Entity))
	{
		return false;
	}
	const FEvsCombatStatsFragment& Stat = EntityManager->GetFragmentDataChecked<FEvsCombatStatsFragment>(Record->Entity);
	OutRangeCm = Stat.RangeCm;
	OutMeleeAttack = Stat.MeleeAttack;
	OutMeleeRangeCm = Stat.MeleeRangeCm;
	return true;
}

bool UEvsUnitSubsystem::SetPersonFocus(int32 PersonId, int32 EnemyUnitId)
{
	const FUnitRecord* Record = Units.Find(EnemyUnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (PersonId == 0 || !Record || Record->Team != EEvsTeam::Enemy || !EntityManager || !EntityManager->IsEntityValid(Record->Entity))
	{
		return false;
	}
	PersonFocus.Add(PersonId, Record->Entity);
	return true;
}

int32 UEvsUnitSubsystem::GetPersonFocusUnitId(int32 PersonId) const
{
	const FMassEntityHandle* Entity = PersonFocus.Find(PersonId);
	if (!Entity)
	{
		return 0;
	}
	for (const TPair<int32, FUnitRecord>& Pair : Units)
	{
		if (Pair.Value.Entity == *Entity)
		{
			return Pair.Key;
		}
	}
	return 0;
}

void UEvsUnitSubsystem::PrunePersonCommands()
{
	for (auto It = PersonGoals.CreateIterator(); It; ++It)
	{
		if (GetOrderFor(It.Key()) != EEvsPartyOrder::Hold)
		{
			It.RemoveCurrent();
		}
	}
	FMassEntityManager* EntityManager = GetEntityManager();
	for (auto It = PersonFocus.CreateIterator(); It; ++It)
	{
		bool bKeep = GetOrderFor(It.Key()) == EEvsPartyOrder::Attack && EntityManager && EntityManager->IsEntityValid(It.Value());
		if (bKeep)
		{
			const FEvsSpatialEntry* Entry = SpatialHash.Find(It.Value());
			// 空間の表がまだ作られていない（始まったばかり）ときは残す。表にあって体力が 0 なら倒れた。
			bKeep = !Entry ? SpatialHashFrame == 0 : Entry->HpPct > 0.f;
		}
		if (!bKeep)
		{
			It.RemoveCurrent();
		}
	}
}

bool UEvsUnitSubsystem::GetUnitLocation(int32 UnitId, FVector& OutLocation) const
{
	const FUnitRecord* Record = Units.Find(UnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!Record || !EntityManager || !EntityManager->IsEntityValid(Record->Entity))
	{
		return false;
	}
	OutLocation = EntityManager->GetFragmentDataChecked<FTransformFragment>(Record->Entity).GetTransform().GetLocation();
	return true;
}

void UEvsUnitSubsystem::FindUnitsInRadius(const FVector& Location, float RadiusCm, EEvsTeam Team, TArray<FVector>& OutLocations) const
{
	OutLocations.Reset();
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!EntityManager)
	{
		return;
	}
	const double RadiusSq = FMath::Square<double>(RadiusCm);
	for (const TPair<int32, FUnitRecord>& Pair : Units)
	{
		if (Pair.Value.Team != Team || !EntityManager->IsEntityValid(Pair.Value.Entity))
		{
			continue;
		}
		if (EntityManager->GetFragmentDataChecked<FEvsHealthFragment>(Pair.Value.Entity).Hp <= 0.f
			|| !EntityManager->GetFragmentDataChecked<FEvsTraitFragment>(Pair.Value.Entity).bRevealed)
		{
			continue;
		}
		const FVector At = EvsCombat::TouchPoint(Location, EntityManager->GetFragmentDataChecked<FTransformFragment>(Pair.Value.Entity).GetTransform().GetLocation(),
			EntityManager->GetFragmentDataChecked<FEvsCombatStatsFragment>(Pair.Value.Entity).RadiusCm);
		if (FVector::DistSquared2D(At, Location) <= RadiusSq && FloorGapCm(At, Location) <= 0.0)
		{
			OutLocations.Add(At);
		}
	}
}

bool UEvsUnitSubsystem::FindNearestUnit(const FVector& Location, float RadiusCm, EEvsTeam Team, int32& OutUnitId, FVector& OutLocation) const
{
	OutUnitId = 0;
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!EntityManager)
	{
		return false;
	}
	double BestSq = FMath::Square<double>(RadiusCm);
	for (const TPair<int32, FUnitRecord>& Pair : Units)
	{
		if (Pair.Value.Team != Team || !EntityManager->IsEntityValid(Pair.Value.Entity))
		{
			continue;
		}
		if (EntityManager->GetFragmentDataChecked<FEvsHealthFragment>(Pair.Value.Entity).Hp <= 0.f
			|| !EntityManager->GetFragmentDataChecked<FEvsTraitFragment>(Pair.Value.Entity).bRevealed)
		{
			continue;	// 倒れている・まだ隠れている（サンドマンなど）人物は探さない
		}
		const FVector At = EvsCombat::TouchPoint(Location, EntityManager->GetFragmentDataChecked<FTransformFragment>(Pair.Value.Entity).GetTransform().GetLocation(),
			EntityManager->GetFragmentDataChecked<FEvsCombatStatsFragment>(Pair.Value.Entity).RadiusCm);
		const double DistSq = FVector::DistSquared2D(At, Location);
		if (DistSq <= BestSq)
		{
			BestSq = DistSq;
			OutUnitId = Pair.Key;
			OutLocation = At;
		}
	}
	return OutUnitId != 0;
}

bool UEvsUnitSubsystem::SetUnitLocation(int32 UnitId, const FVector& Location)
{
	const FUnitRecord* Record = Units.Find(UnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!Record || !EntityManager || !EntityManager->IsEntityValid(Record->Entity))
	{
		return false;
	}
	EntityManager->GetFragmentDataChecked<FTransformFragment>(Record->Entity).GetMutableTransform().SetLocation(Location);
	return true;
}

int32 UEvsUnitSubsystem::GetUnitPersonId(int32 UnitId) const
{
	const FUnitRecord* Record = Units.Find(UnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!Record || !EntityManager || !EntityManager->IsEntityValid(Record->Entity))
	{
		return 0;
	}
	return EntityManager->GetFragmentDataChecked<FEvsUnitFragment>(Record->Entity).PersonId;
}

int32 UEvsUnitSubsystem::FindUnitByPersonId(int32 PersonId) const
{
	FMassEntityManager* EntityManager = GetEntityManager();
	if (PersonId == 0 || !EntityManager)
	{
		return 0;
	}
	int32 Found = 0;
	for (const TPair<int32, FUnitRecord>& Pair : Units)
	{
		if (!EntityManager->IsEntityValid(Pair.Value.Entity)
			|| EntityManager->GetFragmentDataChecked<FEvsUnitFragment>(Pair.Value.Entity).PersonId != PersonId)
		{
			continue;
		}
		// 同じ人物ID が 2 つ生きていることは想定しない。もしあれば、番号の小さい方で結果を一意にする。
		Found = Found == 0 ? Pair.Key : FMath::Min(Found, Pair.Key);
	}
	return Found;
}

bool UEvsUnitSubsystem::GetUnitEntityHandle(int32 UnitId, FMassEntityHandle& OutEntity) const
{
	const FUnitRecord* Record = Units.Find(UnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!Record || !EntityManager || !EntityManager->IsEntityValid(Record->Entity))
	{
		return false;
	}
	OutEntity = Record->Entity;
	return true;
}

bool UEvsUnitSubsystem::GetUnitMp(int32 UnitId, float& OutMp, float& OutMaxMp) const
{
	const FUnitRecord* Record = Units.Find(UnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!Record || !EntityManager || !EntityManager->IsEntityValid(Record->Entity))
	{
		return false;
	}
	const FEvsSpellFragment& Spell = EntityManager->GetFragmentDataChecked<FEvsSpellFragment>(Record->Entity);
	OutMp = Spell.Mp;
	OutMaxMp = Spell.MaxMp;
	return Spell.MaxMp > 0.f;
}

bool UEvsUnitSubsystem::SetUnitMp(int32 UnitId, float Mp)
{
	const FUnitRecord* Record = Units.Find(UnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!Record || !EntityManager || !EntityManager->IsEntityValid(Record->Entity))
	{
		return false;
	}
	FEvsSpellFragment& Spell = EntityManager->GetFragmentDataChecked<FEvsSpellFragment>(Record->Entity);
	if (Spell.MaxMp <= 0.f)
	{
		return false;
	}
	Spell.Mp = FMath::Clamp(Mp, 0.f, Spell.MaxMp);
	return true;
}

int32 UEvsUnitSubsystem::GetUnitTypeIndex(int32 UnitId) const
{
	const FUnitRecord* Record = Units.Find(UnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!Record || !EntityManager || !EntityManager->IsEntityValid(Record->Entity))
	{
		return INDEX_NONE;
	}
	return EntityManager->GetFragmentDataChecked<FEvsUnitFragment>(Record->Entity).TypeIndex;
}

bool UEvsUnitSubsystem::SetUnitProgram(int32 UnitId, int32 ProgramIndex)
{
	const FUnitRecord* Record = Units.Find(UnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!Record || !EntityManager || !EntityManager->IsEntityValid(Record->Entity) || !Programs.IsValidIndex(ProgramIndex))
	{
		return false;
	}
	EntityManager->GetFragmentDataChecked<FEvsBehaviorFragment>(Record->Entity).ProgramIndex = ProgramIndex;
	return true;
}

int32 UEvsUnitSubsystem::GetUnitFormationSlot(int32 UnitId) const
{
	const FUnitRecord* Record = Units.Find(UnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!Record || !Record->bFormationSlotted || !EntityManager || !EntityManager->IsEntityValid(Record->Entity))
	{
		return INDEX_NONE;
	}
	return EntityManager->GetFragmentDataChecked<FEvsUnitFragment>(Record->Entity).FormationSlot;
}

int32 UEvsUnitSubsystem::GetUnitProgram(int32 UnitId) const
{
	const FUnitRecord* Record = Units.Find(UnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!Record || !EntityManager || !EntityManager->IsEntityValid(Record->Entity))
	{
		return INDEX_NONE;
	}
	return EntityManager->GetFragmentDataChecked<FEvsBehaviorFragment>(Record->Entity).ProgramIndex;
}

bool UEvsUnitSubsystem::GetUnitAction(int32 UnitId, EEvsAction& OutAction, int32& OutBlockId) const
{
	const FUnitRecord* Record = Units.Find(UnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!Record || !EntityManager || !EntityManager->IsEntityValid(Record->Entity))
	{
		return false;
	}
	const FEvsBehaviorFragment& Behavior = EntityManager->GetFragmentDataChecked<FEvsBehaviorFragment>(Record->Entity);
	OutAction = Behavior.Action;
	OutBlockId = Behavior.BlockId;
	return true;
}

void UEvsUnitSubsystem::SetLeaderActor(AActor* Actor, int32 InLeaderUnitId, float FeetOffsetCm)
{
	LeaderActor = Actor;
	LeaderUnitId = InLeaderUnitId;
	LeaderFeetOffsetCm = FeetOffsetCm;
	LeaderTrailCm.Reset();
	if (Actor)
	{
		SetLeaderLocation(Actor->GetActorLocation() - FVector(0.0, 0.0, FeetOffsetCm));
		SetLeaderForward(FVector2D(Actor->GetActorForwardVector()));
	}
}

void UEvsUnitSubsystem::SetLeaderLocation(const FVector& Location)
{
	if (FVector::DistSquared2D(LeaderLocation, Location) > FMath::Square(500.0))
	{
		LeaderTrailCm.Reset();	// 場面移動で飛んだ区間は道として使わない。
	}
	LeaderLocation = Location;
	const FVector2D Point(Location);
	if (LeaderTrailCm.IsEmpty() || FVector2D::DistSquared(LeaderTrailCm.Last(), Point) >= FMath::Square(75.0))
	{
		if (LeaderTrailCm.Num() == 96)
		{
			LeaderTrailCm.RemoveAt(0, 1, EAllowShrinking::No);
		}
		LeaderTrailCm.Add(Point);
	}
}

FVector2D UEvsUnitSubsystem::GetFollowGoal(const FVector2D& From, const FVector2D& Slot, const UEvsGroundSubsystem& Ground) const
{
	const FVector2D Leader(LeaderLocation);
	if (!Ground.IsBarrierObstructing(From, Slot) && !Ground.IsBarrierObstructing(Leader, Slot))
	{
		return Slot;
	}
	// 隊列へ直接行けないとき、主人公の通った経路上でいちばん新しい、手前から行ける点へ向かう。
	if (!Ground.IsBlockedAt(Leader.X, Leader.Y) && !Ground.IsBarrierObstructing(From, Leader))
	{
		return Leader;
	}
	for (int32 Index = LeaderTrailCm.Num() - 1; Index >= 0; --Index)
	{
		const FVector2D& Point = LeaderTrailCm[Index];
		if (!Ground.IsBlockedAt(Point.X, Point.Y) && !Ground.IsBarrierObstructing(From, Point))
		{
			return Point;
		}
	}
	return From;
}

int32 UEvsUnitSubsystem::RegisterBehaviorProgram(const FEvsBehaviorProgram& Program, TArray<FString>& OutErrors)
{
	FEvsCompiledProgram Compiled;
	if (!EvsBehavior::Compile(Program, Compiled, OutErrors))
	{
		return INDEX_NONE;
	}
	const int32 Existing = FindBehaviorProgram(Program.Name);
	if (Existing != INDEX_NONE)
	{
		Programs[Existing] = MoveTemp(Compiled);
		return Existing;
	}
	return Programs.Add(MoveTemp(Compiled));
}

int32 UEvsUnitSubsystem::FindBehaviorProgram(const FString& Name) const
{
	return Programs.IndexOfByPredicate([&Name](const FEvsCompiledProgram& Program) { return Program.Name == Name; });
}

void UEvsUnitSubsystem::QueueAreaAttack(const FVector& Center, float RadiusCm, EEvsTeam AttackerTeam, float Attack, int32 AttackerUnitId)
{
	check(IsInGameThread());
	FEvsAreaAttack Area;
	Area.Center = Center;
	Area.RadiusCm = RadiusCm;
	Area.Attack = Attack;
	Area.AttackerTeam = AttackerTeam;
	Area.AttackerUnitId = AttackerUnitId;
	// ゲームの決まりごとからの範囲の攻撃は、主人公の体当たり（DEC-201）。体の攻撃なので、速さで外れることがある（DEC-213）。
	Area.AttackerAgility = GetUnitAgility(AttackerUnitId);
	Area.AquaticScale = GetUnitAquaticScale(AttackerUnitId);
	// 攻撃した人の位置（後ろからの攻撃の判定。仕様書 05.07.04）。
	Area.bHasOrigin = GetUnitLocation(AttackerUnitId, Area.Origin);
	AreaAttacks.Add(Area);
}

bool UEvsUnitSubsystem::IsUnitRevealed(int32 UnitId) const
{
	const FUnitRecord* Record = Units.Find(UnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!Record || !EntityManager || !EntityManager->IsEntityValid(Record->Entity))
	{
		return false;
	}
	return EntityManager->GetFragmentDataChecked<FEvsTraitFragment>(Record->Entity).bRevealed;
}

bool UEvsUnitSubsystem::QueueThrownBall(const FVector& From, int32 TargetUnitId, float Damage, float SpeedCm, int32 AttackerUnitId, bool bPierceInvulnerable)
{
	check(IsInGameThread());
	const FUnitRecord* Record = Units.Find(TargetUnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!Record || !EntityManager || !EntityManager->IsEntityValid(Record->Entity)
		|| EntityManager->GetFragmentDataChecked<FEvsHealthFragment>(Record->Entity).Hp <= 0.f)
	{
		return false;
	}
	// 矢と同じ弾の仕組みで飛ばす（相手を追いかけ、着いたら被害の要求になる）。
	FEvsProjectile Ball;
	Ball.Location = From + FVector(0.0, 0.0, ProjectileHeightCm);
	Ball.Target = Record->Entity;
	Ball.AimPoint = EntityManager->GetFragmentDataChecked<FTransformFragment>(Record->Entity).GetTransform().GetLocation();
	Ball.SpeedCm = SpeedCm;
	Ball.Hit.Target = Record->Entity;
	Ball.Hit.Input.Attack = Damage;
	Ball.Hit.AttackerUnitId = AttackerUnitId;
	Ball.Hit.AttackerAgility = -1.f;	// 必ず当たる
	Ball.Hit.bFixedDamage = true;
	Ball.Hit.bPierceInvulnerable = bPierceInvulnerable;
	Ball.Hit.bHasAttackerLocation = true;
	Ball.Hit.AttackerLocation = From;
	Projectiles.Add(Ball);
	return true;
}

bool UEvsUnitSubsystem::QueueTerrainDamage(int32 TargetUnitId, float Damage)
{
	check(IsInGameThread());
	const FUnitRecord* Record = Units.Find(TargetUnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (Damage <= 0.f || !Record || !EntityManager || !EntityManager->IsEntityValid(Record->Entity)
		|| EntityManager->GetFragmentDataChecked<FEvsHealthFragment>(Record->Entity).Hp <= 0.f)
	{
		return false;
	}
	FEvsDamageRequest Request;
	Request.Target = Record->Entity;
	Request.Input.Attack = Damage;
	Request.Input.Defense = 0.f;
	Request.AttackerAgility = -1.f;	// 必ず当たる
	Request.bFixedDamage = true;
	DamageRequests.Add(Request);
	return true;
}

bool UEvsUnitSubsystem::SetUnitAgility(int32 UnitId, float Agility)
{
	const FUnitRecord* Record = Units.Find(UnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!Record || !EntityManager || !EntityManager->IsEntityValid(Record->Entity))
	{
		return false;
	}
	EntityManager->GetFragmentDataChecked<FEvsCombatStatsFragment>(Record->Entity).Agility = FMath::Max(0.f, Agility);
	return true;
}

float UEvsUnitSubsystem::GetUnitAgility(int32 UnitId) const
{
	const FUnitRecord* Record = Units.Find(UnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!Record || !EntityManager || !EntityManager->IsEntityValid(Record->Entity))
	{
		return 0.f;
	}
	return EntityManager->GetFragmentDataChecked<FEvsCombatStatsFragment>(Record->Entity).Agility;
}

bool UEvsUnitSubsystem::SetUnitGazeProof(int32 UnitId, bool bGazeProof)
{
	const FUnitRecord* Record = Units.Find(UnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!Record || !EntityManager || !EntityManager->IsEntityValid(Record->Entity))
	{
		return false;
	}
	EntityManager->GetFragmentDataChecked<FEvsCombatStatsFragment>(Record->Entity).bGazeProof = bGazeProof;
	return true;
}

bool UEvsUnitSubsystem::GetUnitGazeProof(int32 UnitId) const
{
	const FUnitRecord* Record = Units.Find(UnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!Record || !EntityManager || !EntityManager->IsEntityValid(Record->Entity))
	{
		return false;
	}
	return EntityManager->GetFragmentDataChecked<FEvsCombatStatsFragment>(Record->Entity).bGazeProof;
}

bool UEvsUnitSubsystem::SetUnitResists(int32 UnitId, float Fire, float Ice, float Water)
{
	const FUnitRecord* Record = Units.Find(UnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!Record || !EntityManager || !EntityManager->IsEntityValid(Record->Entity))
	{
		return false;
	}
	FEvsCombatStatsFragment& Stat = EntityManager->GetFragmentDataChecked<FEvsCombatStatsFragment>(Record->Entity);
	Stat.ResistFire = FMath::Max(0.f, Fire);
	Stat.ResistIce = FMath::Max(0.f, Ice);
	Stat.ResistWater = FMath::Max(0.f, Water);
	return true;
}

bool UEvsUnitSubsystem::GetUnitResists(int32 UnitId, float& Fire, float& Ice, float& Water) const
{
	const FUnitRecord* Record = Units.Find(UnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!Record || !EntityManager || !EntityManager->IsEntityValid(Record->Entity))
	{
		return false;
	}
	const FEvsCombatStatsFragment& Stat = EntityManager->GetFragmentDataChecked<FEvsCombatStatsFragment>(Record->Entity);
	Fire = Stat.ResistFire;
	Ice = Stat.ResistIce;
	Water = Stat.ResistWater;
	return true;
}

bool UEvsUnitSubsystem::SetUnitAquaticScale(int32 UnitId, float Scale)
{
	const FUnitRecord* Record = Units.Find(UnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!Record || !EntityManager || !EntityManager->IsEntityValid(Record->Entity))
	{
		return false;
	}
	EntityManager->GetFragmentDataChecked<FEvsCombatStatsFragment>(Record->Entity).AquaticScale = FMath::Max(0.f, Scale);
	return true;
}

float UEvsUnitSubsystem::GetUnitAquaticScale(int32 UnitId) const
{
	const FUnitRecord* Record = Units.Find(UnitId);
	FMassEntityManager* EntityManager = GetEntityManager();
	if (!Record || !EntityManager || !EntityManager->IsEntityValid(Record->Entity))
	{
		return 1.f;
	}
	return EntityManager->GetFragmentDataChecked<FEvsCombatStatsFragment>(Record->Entity).AquaticScale;
}

bool UEvsUnitSubsystem::IsUnitDodging(int32 UnitId) const
{
	const double* Until = DodgeUntilByUnit.Find(UnitId);
	const UWorld* World = GetWorld();
	return Until && World && World->GetTimeSeconds() < *Until;
}

void UEvsUnitSubsystem::NoteDodge(int32 UnitId, double Now)
{
	DodgeUntilByUnit.Add(UnitId, Now + EvsCombat::DodgeShowSec);
	++DodgeCount;
}

void UEvsUnitSubsystem::NotifyUnitRemoved(int32 UnitId)
{
	FUnitRecord Record;
	if (Units.RemoveAndCopyValue(UnitId, Record))
	{
		if (Record.bFormationSlotted && Record.FormationSlot >= 0)
		{
			UsedAllySlots.Remove(Record.FormationSlot);
		}
		--AliveCount[static_cast<int32>(Record.Team)];
	}
}

void UEvsUnitSubsystem::SetTypeVisual(int32 TypeIndex, const FEvsTypeVisual& Visual)
{
	TypeVisuals.Add(TypeIndex, Visual);
	// 戦いの途中で初めて読むと止まるので、決めたときに読んでおく。
	if (!Visual.Model.IsEmpty() && ShouldShowVisuals())
	{
		PreloadedVisuals.Add(LoadObject<UObject>(nullptr, *Visual.Model));
	}
}

void UEvsUnitSubsystem::UpdateVisuals(const TArray<FEvsUnitVisualSample>& AllySamples, const TArray<FEvsUnitVisualSample>& EnemySamples)
{
	static const TMap<int32, TArray<FEvsTypedVisualSample>> NoTyped;
	UpdateVisuals(AllySamples, EnemySamples, NoTyped);
}

void UEvsUnitSubsystem::UpdateVisuals(const TArray<FEvsUnitVisualSample>& AllySamples, const TArray<FEvsUnitVisualSample>& EnemySamples, const TMap<int32, TArray<FEvsTypedVisualSample>>& TypedSamples)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	// 頭上の状態の印（DEC-226）。人物の描き方（円柱・マネキン・主人公のアクター）とは別に、記録のある全員から集める。
	TArray<FEvsStatusMark> StatusMarks;
	if (ShouldShowVisuals())
	{
		CollectStatusMarks(StatusMarks);
	}
	if (!Visualizer)
	{
		if (AllySamples.IsEmpty() && EnemySamples.IsEmpty() && TypedSamples.IsEmpty() && StatusMarks.IsEmpty())
		{
			return;
		}
		FActorSpawnParameters SpawnParams;
		SpawnParams.ObjectFlags |= RF_Transient;
		Visualizer = World->SpawnActor<AEvsUnitVisualizer>(SpawnParams);
	}
	if (Visualizer)
	{
		// よけている人の今の足元を渡す（同じ位置の部品が、よける動きを流す。DEC-213）。終わった記録は捨てる。
		TArray<FVector> DodgeLocations;
		const double Now = World->GetTimeSeconds();
		FMassEntityManager* EntityManager = GetEntityManager();
		for (auto It = DodgeUntilByUnit.CreateIterator(); It; ++It)
		{
			const FUnitRecord* Record = Units.Find(It.Key());
			if (Now >= It.Value() || !Record || !EntityManager || !EntityManager->IsEntityValid(Record->Entity))
			{
				It.RemoveCurrent();
				continue;
			}
			DodgeLocations.Add(EntityManager->GetFragmentDataChecked<FTransformFragment>(Record->Entity).GetTransform().GetLocation());
		}
		// 倒れた者は、見た目の側で倒れる動きを流してから消す（DEC-345・391）。
		TSet<int32> DiedUnitIds;
		for (const FEvsUnitDeath& Death : PendingDeaths)
		{
			DiedUnitIds.Add(Death.UnitId);
		}
		Visualizer->SetDodgeLocations(DodgeLocations);
		Visualizer->SetInstances(EEvsTeam::Ally, AllySamples, DiedUnitIds);
		Visualizer->SetInstances(EEvsTeam::Enemy, EnemySamples, DiedUnitIds);
		Visualizer->SetTypedInstances(TypedSamples, TypeVisuals, DiedUnitIds);
		Visualizer->SetProjectiles(Projectiles);
		Visualizer->SetStatusMarks(StatusMarks);
	}
}

void UEvsUnitSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	Stats.EndFrame();

	// このフレームに升目の表が作られなかった（人物が誰もいない）なら、古い中身を残さない。
	if (SpatialHashFrame != GFrameCounter && SpatialHash.Num() > 0)
	{
		SpatialHash.Reset();
		UpdateVisuals({}, {});
	}
	// 誰もいないと「被害の反映」が動かず、範囲攻撃の要求が残り続けるので捨てる。
	if (SpatialHashFrame != GFrameCounter)
	{
		AreaAttacks.Reset();
		DamageRequests.Reset();
		HealRequests.Reset();
	}

	if (PendingDeaths.Num() > 0)
	{
		// 配っている間に新しい記録が足されてもよいように、いったん取り出す。
		TArray<FEvsUnitDeath> Deaths = MoveTemp(PendingDeaths);
		PendingDeaths.Reset();
		for (const FEvsUnitDeath& Death : Deaths)
		{
			OnUnitDied.Broadcast(Death);
		}
	}

	// そのコマに起きた戦闘の出来事を、種類ごとに 1 回だけ配る。
	if (PendingCombatEventMask != 0)
	{
		const uint8 Mask = PendingCombatEventMask;
		PendingCombatEventMask = 0;
		for (uint8 Kind = 0; Kind < static_cast<uint8>(EEvsCombatEvent::Count); ++Kind)
		{
			if (Mask & (1u << Kind))
			{
				CombatEventLocation[Kind] = PendingCombatEventLocation[Kind];
				PendingCombatEventLocation[Kind].Reset();
				OnCombatEvent.Broadcast(static_cast<EEvsCombatEvent>(Kind));
			}
		}
	}
}

void UEvsUnitSubsystem::NoteCombatEventAt(EEvsCombatEvent Event, const FVector& Location)
{
	NoteCombatEvent(Event);
	TOptional<FVector>& Kept = PendingCombatEventLocation[static_cast<int32>(Event)];
	const FVector Leader = GetLeaderLocation();
	if (!Kept.IsSet() || FVector::DistSquared(Leader, Location) < FVector::DistSquared(Leader, Kept.GetValue()))
	{
		Kept = Location;
	}
}

bool UEvsUnitSubsystem::GetCombatEventLocation(EEvsCombatEvent Event, FVector& OutLocation) const
{
	const TOptional<FVector>& Kept = CombatEventLocation[static_cast<int32>(Event)];
	OutLocation = Kept.Get(FVector::ZeroVector);
	return Kept.IsSet();
}

void UEvsUnitSubsystem::SetDungeons(const TArray<FEvsDungeonLayout>& InDungeons, const TArray<double>& InBaseZCm)
{
	Dungeons = InDungeons;
	DungeonBaseZCm = InBaseZCm;
	DungeonBaseZCm.SetNumZeroed(Dungeons.Num());
	bHasFloors = Dungeons.ContainsByPredicate([](const FEvsDungeonLayout& L) { return EvsDungeon::FloorCount(L) > 1; });
}

float UEvsUnitSubsystem::FireFallHeightCm(const FVector& Aim) const
{
	const FVector2D AimM = FVector2D(Aim) * 0.01;
	return Dungeons.ContainsByPredicate([&AimM](const FEvsDungeonLayout& L) { return EvsDungeon::ContainsM(L, AimM); }) ? FireFallInDungeonCm : FireFallCm;
}

double UEvsUnitSubsystem::FloorGapCm(const FVector& A, const FVector& B) const
{
	// 階の差の半分より近ければ、同じ階か階段の上（ここで返ることがほとんど）。
	if (!bHasFloors || FMath::Abs(A.Z - B.Z) < EvsDungeon::FloorHeightM * 50.0)
	{
		return 0.0;
	}
	for (const FEvsDungeonLayout& L : Dungeons)
	{
		if (EvsDungeon::FloorCount(L) > 1 && EvsDungeon::ContainsM(L, FVector2D(A) * 0.01) && EvsDungeon::ContainsM(L, FVector2D(B) * 0.01))
		{
			return OtherFloorCm;
		}
	}
	return 0.0;
}
