#include "EvsUnitProcessors.h"
#include "EvsUnitSubsystem.h"
#include "EvsMonsterTraits.h"
#include "EvsSealMath.h"
#include "EvsGroundSubsystem.h"
#include "EvsWorldActors.h"
#include "MassExecutionContext.h"
#include "MassEntityManager.h"
#include "MassCommandBuffer.h"
#include "Mass/EntityFragments.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

// 地面の高さは、作った後は変わらない計算式を読むだけなので、どのスレッドから使ってもよい。
template <>
struct TMassExternalSubsystemTraits<UEvsGroundSubsystem> final
{
	enum
	{
		GameThreadOnly = false,
		ThreadSafeWrite = false,
	};
};

namespace
{
	const FName NameActorSync(TEXT("EvsActorSyncProcessor"));
	const FName NameSpatialHash(TEXT("EvsSpatialHashProcessor"));
	const FName NameTargeting(TEXT("EvsTargetingProcessor"));
	const FName NameBehavior(TEXT("EvsBehaviorProcessor"));
	const FName NameSteering(TEXT("EvsSteeringProcessor"));
	const FName NameAttack(TEXT("EvsAttackProcessor"));
	const FName NameDamage(TEXT("EvsDamageProcessor"));
	const FName NameStatus(TEXT("EvsStatusProcessor"));

	// 状態異常を付ける。同じ種類があれば、残り時間と強さの大きい方を取る（重複方式：延長・強い方。仮）。
	// 毒は時間で消えず、強さは重さ（DEC-209）。空きがなければ、残り時間のいちばん短いものと入れ替える。
	bool ApplyStatus(FEvsStatusFragment& Status, EEvsStatusKind Kind, float Sec, float Magnitude, int32 SourceUnitId)
	{
		if (Kind == EEvsStatusKind::None || Sec <= 0.f)
		{
			return false;
		}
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
				Effect.SourceUnitId = SourceUnitId;
				return true;
			}
			if (!Slot && (Effect.Kind == EEvsStatusKind::None || Effect.RemainingSec <= 0.f))
			{
				Slot = &Effect;
			}
		}
		if (!Slot)
		{
			Slot = &Status.Effects[0];
			for (FEvsStatusEffect& Effect : Status.Effects)
			{
				Slot = Effect.RemainingSec < Slot->RemainingSec ? &Effect : Slot;
			}
		}
		Slot->Kind = Kind;
		Slot->RemainingSec = Sec;
		Slot->Magnitude = Magnitude;
		Slot->TickTimer = 0.f;
		Slot->SourceUnitId = SourceUnitId;
		return true;
	}

	float ResistFor(const FEvsCombatStatsFragment& Stat, EEvsElement Element)
	{
		switch (Element)
		{
		case EEvsElement::Fire: return Stat.ResistFire;
		case EEvsElement::Ice: return Stat.ResistIce;
		case EEvsElement::Water: return Stat.ResistWater;
		// 雷・属性なしは耐性の欄が無く、常に 1。
		default: return 1.f;
		}
	}

	const double TargetSearchIntervalSec = 0.5;
	// 届く距離がこれ以上の人を「遠距離」とみなし、近づかれすぎたら下がる（仮の値）。
	const float RangedMinRangeCm = 500.f;
	const double AllyCheckRadiusCm = 2000.0;
	const double GoldenAngleRad = 2.39996322972865332;
	// 号令の輪の行き先に着いたと見なす距離【仮】（DEC-293）。
	const double PersonGoalArriveCm = 80.0;

	UEvsUnitSubsystem* GetUnits(FMassExecutionContext& Context)
	{
		UWorld* World = Context.GetWorld();
		return World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	}
}

// ---------------- 1 UEvsActorSyncProcessor ----------------

UEvsActorSyncProcessor::UEvsActorSyncProcessor()
	: EntityQuery(*this)
{
	bAutoRegisterWithProcessingPhases = true;
	ExecutionFlags = static_cast<uint8>(EProcessorExecutionFlags::AllNetModes);
	ProcessingPhase = EMassProcessingPhase::PrePhysics;
	bRequiresGameThreadExecution = true;
}

void UEvsActorSyncProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FEvsUnitFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddTagRequirement<FEvsActorDrivenTag>(EMassFragmentPresence::All);
	EntityQuery.AddSubsystemRequirement<UEvsUnitSubsystem>(EMassFragmentAccess::ReadWrite);
}

void UEvsActorSyncProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	UEvsUnitSubsystem* Units = GetUnits(Context);
	if (!Units)
	{
		return;
	}
	FEvsScopedProcessorTimer Timer(Units->Stats, EEvsProcessorId::ActorSync);
	const AActor* Leader = Units->GetLeaderActor();
	Units->SetLeaderSpeedCm(Leader ? Leader->GetVelocity().Size2D() : 0.f);
	if (!Leader)
	{
		return;
	}
	const FVector Feet = Leader->GetActorLocation() - FVector(0.0, 0.0, Units->GetLeaderFeetOffsetCm());
	Units->SetLeaderLocation(Feet);
	Units->SetLeaderForward(FVector2D(Leader->GetActorForwardVector()));
	const int32 LeaderUnitId = Units->GetLeaderUnitId();

	EntityQuery.ForEachEntityChunk(Context, [&Feet, LeaderUnitId](FMassExecutionContext& ChunkContext)
	{
		const TArrayView<FTransformFragment> Transforms = ChunkContext.GetMutableFragmentView<FTransformFragment>();
		const TConstArrayView<FEvsUnitFragment> UnitList = ChunkContext.GetFragmentView<FEvsUnitFragment>();
		for (FMassExecutionContext::FEntityIterator It = ChunkContext.CreateEntityIterator(); It; ++It)
		{
			if (UnitList[It].UnitId == LeaderUnitId)
			{
				Transforms[It].GetMutableTransform().SetLocation(Feet);
			}
		}
	});
}

// ---------------- 2 UEvsSpatialHashProcessor ----------------

UEvsSpatialHashProcessor::UEvsSpatialHashProcessor()
	: EntityQuery(*this)
{
	bAutoRegisterWithProcessingPhases = true;
	ExecutionFlags = static_cast<uint8>(EProcessorExecutionFlags::AllNetModes);
	ProcessingPhase = EMassProcessingPhase::PrePhysics;
	ExecutionOrder.ExecuteAfter.Add(NameActorSync);
}

void UEvsSpatialHashProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FEvsUnitFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FEvsHealthFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FEvsCombatStatsFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FEvsStatusFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FEvsTraitFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FEvsAttackStateFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddSubsystemRequirement<UEvsUnitSubsystem>(EMassFragmentAccess::ReadWrite);
}

void UEvsSpatialHashProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	UEvsUnitSubsystem* Units = GetUnits(Context);
	if (!Units)
	{
		return;
	}
	FEvsScopedProcessorTimer Timer(Units->Stats, EEvsProcessorId::SpatialHash);
	FEvsSpatialHash& Hash = Units->SpatialHash;
	Hash.Reset();
	Units->SpatialHashFrame = GFrameCounter;
	const double Now = Context.GetWorld()->GetTimeSeconds();
	const float DeltaTime = Context.GetDeltaTimeSeconds();

	EntityQuery.ForEachEntityChunk(Context, [&Hash, Now, DeltaTime](FMassExecutionContext& ChunkContext)
	{
		const TConstArrayView<FTransformFragment> Transforms = ChunkContext.GetFragmentView<FTransformFragment>();
		const TConstArrayView<FEvsUnitFragment> UnitList = ChunkContext.GetFragmentView<FEvsUnitFragment>();
		const TConstArrayView<FEvsHealthFragment> HealthList = ChunkContext.GetFragmentView<FEvsHealthFragment>();
		const TConstArrayView<FEvsCombatStatsFragment> StatList = ChunkContext.GetFragmentView<FEvsCombatStatsFragment>();
		const TConstArrayView<FEvsStatusFragment> StatusList = ChunkContext.GetFragmentView<FEvsStatusFragment>();
		const TArrayView<FEvsTraitFragment> TraitList = ChunkContext.GetMutableFragmentView<FEvsTraitFragment>();
		const TConstArrayView<FEvsAttackStateFragment> AttackList = ChunkContext.GetFragmentView<FEvsAttackStateFragment>();
		for (FMassExecutionContext::FEntityIterator It = ChunkContext.CreateEntityIterator(); It; ++It)
		{
			// 動いているかを、位置の変わり方で決める（止まっている相手に気づきにくい敵のため。仕様書 05.07.04）。
			FEvsTraitFragment& Trait = TraitList[It];
			const FVector Here = Transforms[It].GetTransform().GetLocation();
			if (Trait.bHasLastLocation && DeltaTime > 0.f
				&& FVector::Dist2D(Here, Trait.LastLocation) / DeltaTime > EvsTrait::MovingSpeedCm)
			{
				Trait.MovingUntil = Now + EvsTrait::MovingHoldSec;
			}
			Trait.LastLocation = Here;
			Trait.bHasLastLocation = true;
			if (HealthList[It].Hp <= 0.f || AttackList[It].MistUntil > Now)
			{
				continue;	// 倒れている（主人公の復帰待ち）人物と、霧になっている人物（DEC-365）は、探す対象にしない
			}
			if (!Trait.bRevealed)
			{
				continue;	// 隠れている（サンドマン・サンドワーム）人物は、見えず、狙われず、攻撃も受けない
			}
			FEvsSpatialEntry Entry;
			Entry.Entity = ChunkContext.GetEntity(It);
			Entry.Location = Here;
			Entry.bMoving = Now < Trait.MovingUntil;
			Entry.bUnaware = Trait.UnawareAggroCm > 0.f;
			Entry.RadiusCm = StatList[It].RadiusCm;
			Entry.Defense = StatList[It].Defense;
			Entry.HpPct = HealthList[It].Hp / HealthList[It].MaxHp * 100.f;
			Entry.UnitId = UnitList[It].UnitId;
			Entry.TypeIndex = UnitList[It].TypeIndex;
			Entry.Team = UnitList[It].Team;
			Entry.bStopped = StatusList[It].bStopped;
			for (const FEvsStatusEffect& Effect : StatusList[It].Effects)
			{
				if (Effect.RemainingSec > 0.f)
				{
					Entry.bStopped |= Effect.Kind == EEvsStatusKind::Stop;
					Entry.bAfflicted |= EvsSupport::IsHarmful(Effect.Kind);
					Entry.bBuffed |= Effect.Kind == EEvsStatusKind::AttackUp;
				}
			}
			Hash.Add(Entry);
		}
	});
	// 倒れた敵を狙う指図・号令に合わなくなった指図を捨てる（号令の輪。DEC-293）。
	Units->PrunePersonCommands();
}

// ---------------- 3 UEvsTargetingProcessor ----------------

UEvsTargetingProcessor::UEvsTargetingProcessor()
	: EntityQuery(*this)
{
	bAutoRegisterWithProcessingPhases = true;
	ExecutionFlags = static_cast<uint8>(EProcessorExecutionFlags::AllNetModes);
	ProcessingPhase = EMassProcessingPhase::PrePhysics;
	ExecutionOrder.ExecuteAfter.Add(NameSpatialHash);
}

void UEvsTargetingProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FEvsUnitFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FEvsHealthFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FEvsCombatStatsFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FEvsTargetFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FEvsPerceptionFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FEvsBehaviorFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FEvsSpellFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FEvsTraitFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FEvsAttackStateFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddSubsystemRequirement<UEvsUnitSubsystem>(EMassFragmentAccess::ReadOnly);
}

void UEvsTargetingProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	UEvsUnitSubsystem* Units = GetUnits(Context);
	if (!Units)
	{
		return;
	}
	FEvsScopedProcessorTimer Timer(Units->Stats, EEvsProcessorId::Targeting);
	const FEvsSpatialHash& Hash = Units->SpatialHash;
	const double Now = Context.GetWorld()->GetTimeSeconds();
	const float NoticeScale = Units->GetEnemyNoticeScale();	// しおかぜのふえ（ボスには掛けない。DEC-417(1)）
	const TMap<int32, FMassEntityHandle>& Focus = Units->GetPersonFocus();	// 人ごとの狙う敵（号令の輪。DEC-293）

	EntityQuery.ForEachEntityChunk(Context, [Units, &Hash, Now, &Focus, NoticeScale](FMassExecutionContext& ChunkContext)
	{
		const TConstArrayView<FTransformFragment> Transforms = ChunkContext.GetFragmentView<FTransformFragment>();
		const TConstArrayView<FEvsUnitFragment> UnitList = ChunkContext.GetFragmentView<FEvsUnitFragment>();
		const TConstArrayView<FEvsHealthFragment> HealthList = ChunkContext.GetFragmentView<FEvsHealthFragment>();
		const TConstArrayView<FEvsCombatStatsFragment> StatList = ChunkContext.GetFragmentView<FEvsCombatStatsFragment>();
		const TArrayView<FEvsTargetFragment> TargetList = ChunkContext.GetMutableFragmentView<FEvsTargetFragment>();
		const TArrayView<FEvsPerceptionFragment> PerceptionList = ChunkContext.GetMutableFragmentView<FEvsPerceptionFragment>();
		const TConstArrayView<FEvsBehaviorFragment> BehaviorList = ChunkContext.GetFragmentView<FEvsBehaviorFragment>();
		const TConstArrayView<FEvsSpellFragment> SpellList = ChunkContext.GetFragmentView<FEvsSpellFragment>();
		const TArrayView<FEvsTraitFragment> TraitList = ChunkContext.GetMutableFragmentView<FEvsTraitFragment>();
		const TConstArrayView<FEvsAttackStateFragment> AttackList = ChunkContext.GetFragmentView<FEvsAttackStateFragment>();

		for (FMassExecutionContext::FEntityIterator It = ChunkContext.CreateEntityIterator(); It; ++It)
		{
			const FVector Location = Transforms[It].GetTransform().GetLocation();
			const FEvsUnitFragment& Unit = UnitList[It];
			const FEvsCombatStatsFragment& Stat = StatList[It];
			FEvsTargetFragment& Target = TargetList[It];
			FEvsPerceptionFragment& Perception = PerceptionList[It];
			FEvsTraitFragment& Trait = TraitList[It];
			const FVector2D Home2D(Trait.Home);
			const float AggroCm = Stat.AggroCm * ((Unit.Team == EEvsTeam::Enemy && !Stat.bBoss) ? NoticeScale : 1.f);

			if (AttackList[It].MistUntil > Now)
			{
				// 霧になっている人物（DEC-365）は、何も探さず、狙わない。攻撃もしない（攻撃の処理が確かめる）。
				Target.bHasTarget = false;
				Perception.bHasEnemy = false;
				Perception.NearestEnemy = FMassEntityHandle();
				Perception.NearestEnemyTypeIndex = INDEX_NONE;
				continue;
			}

			if (!Trait.bRevealed)
			{
				// 隠れている（サンドマン・サンドワーム）：相手が近づくまで何も探さない。近づいたら現れ、すぐ探し始める。
				bool bNear = false;
				Hash.ForEachInRadius(Location, Trait.HiddenRevealCm, [&](const FEvsSpatialEntry& Entry, double DistSq)
				{
					bNear |= Entry.Team != Unit.Team && EvsTrait::ShouldReveal(Trait.HiddenRevealCm, FMath::Sqrt(DistSq));
				});
				if (!bNear)
				{
					Target.bHasTarget = false;
					Perception.bHasEnemy = false;
					Perception.NearestEnemy = FMassEntityHandle();
					Perception.NearestEnemyTypeIndex = INDEX_NONE;
					continue;
				}
				Trait.bRevealed = true;
				Target.NextSearchTime = Now;
			}

			if (Trait.UnawareAggroCm > 0.f && HealthList[It].Hp < HealthList[It].MaxHp)
			{
				// 傷を負えば、相手が遠くても目を覚ます（遠くから矢だけで倒せないように）。
				Trait.UnawareAggroCm = 0.f;
				Target.NextSearchTime = Now;
			}

			if (Now >= Target.NextSearchTime)
			{
				Target.NextSearchTime = Now + TargetSearchIntervalSec;
				const FEvsSpatialEntry* Best = nullptr;
				double BestDistSq = TNumericLimits<double>::Max();
				const FEvsSpatialEntry* WeakestEnemy = nullptr;
				// ストップで止まっていない敵だけの、いちばん近い敵と、いちばん弱った敵（DEC-379(4)）。
				const FEvsSpatialEntry* NearestActive = nullptr;
				double NearestActiveDistSq = TNumericLimits<double>::Max();
				const FEvsSpatialEntry* WeakestActive = nullptr;
				auto IsNearer = [](double DistSq, const FEvsSpatialEntry& Entry, double BestSq, const FEvsSpatialEntry* Current)
				{
					return DistSq < BestSq || (DistSq == BestSq && Current && Entry.UnitId < Current->UnitId);
				};
				auto IsWeaker = [](const FEvsSpatialEntry& Entry, const FEvsSpatialEntry* Current)
				{
					return !Current || Entry.HpPct < Current->HpPct || (Entry.HpPct == Current->HpPct && Entry.UnitId < Current->UnitId);
				};
				int32 EnemiesNear = 0;
				float WeakestAlly = 100.f;
				const FEvsSpatialEntry* WeakEntry = nullptr;
				const FEvsSpatialEntry* Afflicted = nullptr;
				double AfflictedDistSq = TNumericLimits<double>::Max();
				// 強化のかかっていない自分も数える（自分も強める相手に入る）。
				int32 Unbuffed = (Hash.Find(ChunkContext.GetEntity(It)) && !Hash.Find(ChunkContext.GetEntity(It))->bBuffed) ? 1 : 0;
				const double SearchRadius = FMath::Max<double>(Stat.AggroCm, AllyCheckRadiusCm);
				Hash.ForEachInRadius(Location, SearchRadius, [&](const FEvsSpatialEntry& Entry, double DistSq)
				{
					if (Entry.UnitId == Unit.UnitId)
					{
						return;
					}
					if (Entry.Team != Unit.Team)
					{
						if (Unit.Team == EEvsTeam::Ally && Entry.bUnaware)
						{
							return;	// 戦わずに通れるように、味方からは手を出さない（主人公の攻撃と号令は別）
						}
						// 多階建てのダンジョンの、違う階の相手。仲間は気に取られない【仮】。敵は、同じ階の相手がいなければ階段を通って追う。
						const double FloorGap = Units->FloorGapCm(Entry.Location, Location);
						if (Unit.Team == EEvsTeam::Ally && FloorGap > 0.0)
						{
							return;
						}
						const double OrderSq = DistSq + FMath::Square(FloorGap);
						// 気づく距離：止まっている相手には近くでしか気づかない敵（ビッグマウス）がいる。持ち場から離れない敵（ガールデン）は、持ち場の外の相手を狙わない。
						const bool bNoticed = DistSq <= FMath::Square<double>(EvsTrait::NoticeCm(AggroCm, Trait.StillAggroScale, Entry.bMoving))
							&& EvsTrait::WithinLeash(Trait.LeashCm, Home2D, FVector2D(Entry.Location))
							&& (Trait.UnawareAggroCm <= 0.f || DistSq <= FMath::Square<double>(Trait.UnawareAggroCm));
						// 同じ距離なら単位ID の小さい方を選び、結果を一意にする。
						if (bNoticed && IsNearer(OrderSq, Entry, BestDistSq, Best))
						{
							Best = &Entry;
							BestDistSq = OrderSq;
						}
						// いちばん弱った敵（体力の割合がいちばん低い。同じなら単位ID の小さい方。DEC-196）。
						if (bNoticed && IsWeaker(Entry, WeakestEnemy))
						{
							WeakestEnemy = &Entry;
						}
						if (bNoticed && !Entry.bStopped && IsNearer(OrderSq, Entry, NearestActiveDistSq, NearestActive))
						{
							NearestActive = &Entry;
							NearestActiveDistSq = OrderSq;
						}
						if (bNoticed && !Entry.bStopped && IsWeaker(Entry, WeakestActive))
						{
							WeakestActive = &Entry;
						}
						EnemiesNear += DistSq <= FMath::Square<double>(EvsBehavior::EnemiesNearRadiusCm) ? 1 : 0;
					}
					else if (DistSq <= FMath::Square(AllyCheckRadiusCm))
					{
						WeakestAlly = FMath::Min(WeakestAlly, Entry.HpPct);
						// 満たんでない人のうち、体力の割合がいちばん低い人。同じなら単位ID の小さい方（結果を一意にする）。
						if (Entry.HpPct < 100.f && Entry.HpPct > 0.f &&
							(!WeakEntry || Entry.HpPct < WeakEntry->HpPct || (Entry.HpPct == WeakEntry->HpPct && Entry.UnitId < WeakEntry->UnitId)))
						{
							WeakEntry = &Entry;
						}
						// 状態異常にかかった、いちばん近い味方（同じ距離なら単位ID の小さい方。DEC-202）。
						if (Entry.bAfflicted && (DistSq < AfflictedDistSq || (DistSq == AfflictedDistSq && Afflicted && Entry.UnitId < Afflicted->UnitId)))
						{
							Afflicted = &Entry;
							AfflictedDistSq = DistSq;
						}
						Unbuffed += (!Entry.bBuffed && DistSq <= FMath::Square<double>(EvsSupport::BuffRadiusCm)) ? 1 : 0;
					}
				});
				// 一度気づいた相手は、気づく距離より遠くまで追う（アイスナイト。見失う距離は気づく距離の AggroKeepScale 倍）。
				if (!Best && Trait.AggroKeepScale > 1.f && Target.bHasTarget)
				{
					const FEvsSpatialEntry* Prev = Hash.Find(Target.Target);
					if (Prev && Prev->Team != Unit.Team
						&& FVector::DistSquaredXY(Prev->Location, Location) <= FMath::Square<double>(EvsTrait::KeepCm(AggroCm, Trait.AggroKeepScale))
						&& EvsTrait::WithinLeash(Trait.LeashCm, Home2D, FVector2D(Prev->Location)))
					{
						Best = Prev;
					}
				}
				if (Best)
				{
					Trait.UnawareAggroCm = 0.f;	// 気づいた。もう眠りへは戻らない【仮】
				}
				Perception.bHasAfflictedAlly = Afflicted != nullptr;
				if (Afflicted)
				{
					Perception.AfflictedAlly = Afflicted->Entity;
				}
				Perception.UnbuffedAlliesNear = Unbuffed;
				Perception.WeakestAllyHpPct = WeakestAlly;
				Perception.bHasWeakAlly = WeakEntry != nullptr;
				if (WeakEntry)
				{
					Perception.WeakestAlly = WeakEntry->Entity;
				}
				Perception.EnemiesNear = EnemiesNear;
				Perception.NearestEnemy = Best ? Best->Entity : FMassEntityHandle();
				Perception.NearestEnemyTypeIndex = Best ? Best->TypeIndex : INDEX_NONE;
				// 「いちばん弱った敵を攻撃」を選んでいる人は、弱った敵を狙う。それ以外は近い敵（DEC-196）。
				// 仲間は、ストップで止まった敵より、動いている敵を先に狙う。動いている敵がいなければ止まった敵を狙う（DEC-379(4)）。
				const bool bPreferActive = Unit.Team == EEvsTeam::Ally && NearestActive;
				const FEvsSpatialEntry* Nearest = bPreferActive ? NearestActive : Best;
				const FEvsSpatialEntry* Weakest = bPreferActive ? WeakestActive : WeakestEnemy;
				const FEvsSpatialEntry* Chosen = (BehaviorList[It].Action == EEvsAction::AttackWeakest && Weakest) ? Weakest : Nearest;
				// 号令の輪で「この敵を攻める」と指された人は、気づく距離に関わらずその敵を狙う（DEC-293）。
				// 近くに気づいた敵がいなければ、その敵を「見えている敵」にもする（行動ブロックが攻撃を選べるように）。
				if (Focus.Num() > 0 && Unit.PersonId != 0)
				{
					const FMassEntityHandle* FocusEntity = Focus.Find(Unit.PersonId);
					const FEvsSpatialEntry* FocusEntry = FocusEntity ? Hash.Find(*FocusEntity) : nullptr;
					if (FocusEntry && FocusEntry->Team != Unit.Team && FocusEntry->HpPct > 0.f)
					{
						Chosen = FocusEntry;
						if (!Best)
						{
							Perception.NearestEnemy = FocusEntry->Entity;
							Perception.NearestEnemyTypeIndex = FocusEntry->TypeIndex;
						}
					}
				}
				Target.bHasTarget = Chosen != nullptr;
				if (Chosen)
				{
					Target.Target = Chosen->Entity;
				}
			}

			// 探さないフレームも、狙っている相手の位置は追い直す。
			if (Target.bHasTarget)
			{
				const FEvsSpatialEntry* Entry = Hash.Find(Target.Target);
				if (Entry && !EvsTrait::WithinLeash(Trait.LeashCm, Home2D, FVector2D(Entry->Location)))
				{
					// 持ち場から離れた相手は追わない（ガールデン）。次のフレームで探し直し、持ち場へ戻る。
					Target.bHasTarget = false;
					Target.NextSearchTime = Now;
				}
				else if (Entry)
				{
					Target.TargetLocation = Entry->Location;
					Target.TargetDefense = Entry->Defense;
					Target.DistanceCm = FMath::Max(0.f, static_cast<float>(FVector::DistXY(Entry->Location, Location) + Units->FloorGapCm(Entry->Location, Location)) - Entry->RadiusCm - Stat.RadiusCm);
				}
				else
				{
					Target.bHasTarget = false;
					Target.NextSearchTime = Now;	// 相手が消えたので、次のフレームで探し直す
				}
			}

			// 回復する相手の位置も、毎フレーム追い直す。満たんになった・消えた相手は外す。
			if (Perception.bHasWeakAlly)
			{
				const FEvsSpatialEntry* Ally = Hash.Find(Perception.WeakestAlly);
				if (Ally && Ally->HpPct < 100.f && Ally->HpPct > 0.f)
				{
					Perception.WeakestAllyLocation = Ally->Location;
					Perception.WeakestAllyDistanceCm = FMath::Max(0.f, static_cast<float>(FVector::DistXY(Ally->Location, Location) + Units->FloorGapCm(Ally->Location, Location)) - Ally->RadiusCm - Stat.RadiusCm);
				}
				else
				{
					Perception.bHasWeakAlly = false;
				}
			}

			// 治療する相手の位置も、毎フレーム追い直す。治った・消えた相手は外す。
			if (Perception.bHasAfflictedAlly)
			{
				const FEvsSpatialEntry* Ally = Hash.Find(Perception.AfflictedAlly);
				if (Ally && Ally->bAfflicted)
				{
					Perception.AfflictedAllyLocation = Ally->Location;
					Perception.AfflictedAllyDistanceCm = FMath::Max(0.f, static_cast<float>(FVector::DistXY(Ally->Location, Location) + Units->FloorGapCm(Ally->Location, Location)) - Ally->RadiusCm - Stat.RadiusCm);
				}
				else
				{
					Perception.bHasAfflictedAlly = false;
				}
			}

			// いちばん近い敵の位置と距離も、毎フレーム追い直す（消えたら、次の探す時まで「いない」）。
			const FEvsSpatialEntry* Nearest = Perception.NearestEnemy.IsSet() ? Hash.Find(Perception.NearestEnemy) : nullptr;
			if (!Nearest)
			{
				if (Perception.NearestEnemy.IsSet())
				{
					Target.NextSearchTime = Now;	// 近い敵が消えたので、次のフレームで探し直す
				}
				Perception.NearestEnemy = FMassEntityHandle();
				Perception.NearestEnemyTypeIndex = INDEX_NONE;
			}
			Perception.bHasEnemy = Nearest != nullptr;
			Perception.NearestEnemyLocation = Nearest ? Nearest->Location : FVector::ZeroVector;
			// 行動を選ぶための距離には、階の差を足さない（足すと「近くに敵がいる」が成り立たず、階段で追わなくなる）。攻撃が届くかは Target.DistanceCm で見る。
			Perception.EnemyDistanceCm = Nearest ? FMath::Max(0.f, static_cast<float>(FVector::DistXY(Nearest->Location, Location)) - Nearest->RadiusCm - Stat.RadiusCm) : 0.f;
			Perception.SelfHpPct = HealthList[It].Hp / HealthList[It].MaxHp * 100.f;
			const FEvsSpellFragment& Spell = SpellList[It];
			Perception.SelfMpPct = Spell.MaxMp > 0.f ? Spell.Mp / Spell.MaxMp * 100.f : -1.f;
		}
	});
}

// ---------------- 4 UEvsBehaviorProcessor ----------------

UEvsBehaviorProcessor::UEvsBehaviorProcessor()
	: EntityQuery(*this)
{
	bAutoRegisterWithProcessingPhases = true;
	ExecutionFlags = static_cast<uint8>(EProcessorExecutionFlags::AllNetModes);
	ProcessingPhase = EMassProcessingPhase::PrePhysics;
	ExecutionOrder.ExecuteAfter.Add(NameTargeting);
}

void UEvsBehaviorProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddRequirement<FEvsPerceptionFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FEvsBehaviorFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FEvsSpellFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FEvsUnitFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddTagRequirement<FEvsActorDrivenTag>(EMassFragmentPresence::None);
	EntityQuery.AddSubsystemRequirement<UEvsUnitSubsystem>(EMassFragmentAccess::ReadOnly);
}

void UEvsBehaviorProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	UEvsUnitSubsystem* Units = GetUnits(Context);
	if (!Units)
	{
		return;
	}
	FEvsScopedProcessorTimer Timer(Units->Stats, EEvsProcessorId::Behavior);
	const TArray<FEvsCompiledProgram>& Programs = Units->GetPrograms();
	const EEvsPartyOrder Order = Units->GetPartyOrder();
	const TMap<int32, EEvsPartyOrder>& PersonOrders = Units->GetPersonOrders();	// 人ごとの上書き（DEC-171）
	const TSet<int32>& StandDown = Units->GetStandDownPersons();	// 下がっている人（戦闘のコマンド「ようへい」）
	const TArray<FName>& TypeIds = Units->GetTypeIds();
	const int32 LeaderUnitId = Units->GetLeaderUnitId();

	const double Now = Context.GetWorld()->GetTimeSeconds();
	EntityQuery.ForEachEntityChunk(Context, [&Programs, Order, &PersonOrders, &StandDown, &TypeIds, LeaderUnitId, Now](FMassExecutionContext& ChunkContext)
	{
		const TConstArrayView<FEvsPerceptionFragment> PerceptionList = ChunkContext.GetFragmentView<FEvsPerceptionFragment>();
		const TConstArrayView<FEvsUnitFragment> UnitList = ChunkContext.GetFragmentView<FEvsUnitFragment>();
		const TArrayView<FEvsBehaviorFragment> BehaviorList = ChunkContext.GetMutableFragmentView<FEvsBehaviorFragment>();
		const TArrayView<FEvsSpellFragment> SpellList = ChunkContext.GetMutableFragmentView<FEvsSpellFragment>();
		for (FMassExecutionContext::FEntityIterator It = ChunkContext.CreateEntityIterator(); It; ++It)
		{
			FEvsBehaviorFragment& Behavior = BehaviorList[It];
			if (!Programs.IsValidIndex(Behavior.ProgramIndex))
			{
				// 行動プログラムが無い人物は何もしない（勝手に既定の行動を当てはめない）。
				Behavior.Action = EEvsAction::None;
				Behavior.BlockId = -1;
				continue;
			}
			const FEvsPerceptionFragment& Perception = PerceptionList[It];
			FEvsBehaviorInput Input;
			Input.bHasEnemy = Perception.bHasEnemy;
			Input.EnemyDistanceCm = Perception.EnemyDistanceCm;
			Input.SelfHpPct = Perception.SelfHpPct;
			Input.WeakestAllyHpPct = Perception.WeakestAllyHpPct;
			Input.SelfMpPct = Perception.SelfMpPct;
			Input.EnemiesNear = Perception.EnemiesNear;
			Input.bAllyAfflicted = Perception.bHasAfflictedAlly;
			Input.NearestEnemyType = TypeIds.IsValidIndex(Perception.NearestEnemyTypeIndex) ? TypeIds[Perception.NearestEnemyTypeIndex] : NAME_None;
			const EEvsPartyOrder* Own = PersonOrders.Num() > 0 && UnitList[It].PersonId != 0 ? PersonOrders.Find(UnitList[It].PersonId) : nullptr;
			Input.Order = Own ? *Own : Order;
			FEvsBehaviorResult Result = EvsBehavior::Evaluate(Programs[Behavior.ProgramIndex], Input);
			const bool bStandingDown = StandDown.Num() > 0 && UnitList[It].PersonId != 0 && StandDown.Contains(UnitList[It].PersonId);
			if (bStandingDown)
			{
				const EEvsAction Kept = EvsBehavior::StandDownAction(Result.Action);
				if (Kept != Result.Action)
				{
					Result.Action = Kept;
					Result.BlockId = -1;	// プログラムのブロックではなく、下がっているための付いていく
					Result.Spell = NAME_None;
				}
			}
			// 号令「守れ」の仲間は、行動ブロックの結果に関わらず主人公のまわりの輪で守る（DEC-366）。
			// 行動の部品は増やさず、ここで上書きする。主人公（PersonId は 1 で仲間と同じ番号を持つ）と、下がっている人は除く。
			if (Input.Order == EEvsPartyOrder::Guard && UnitList[It].PersonId != 0 && UnitList[It].UnitId != LeaderUnitId && !bStandingDown)
			{
				Result.Action = EEvsAction::GuardLeader;
				Result.BlockId = -1;
				Result.Spell = NAME_None;
			}
			Behavior.Action = Result.Action;
			Behavior.BlockId = Result.BlockId;
			Behavior.Spell = Result.Spell;
			// 唱える魔法を選ぶ（ブロックで選んだ魔法か、自動。DEC-213）。
			FEvsSpellFragment& Spell = SpellList[It];
			if (Spell.SlotCount > 0)
			{
				// 下がっている間は魔法を唱えない（自動で選ぶ攻撃の魔法も止める）。
				EvsSpell::Activate(Spell, bStandingDown ? INDEX_NONE : EvsSpell::ChooseSlot(Spell, Result.Spell, Perception.EnemiesNear, Now));
			}
			if (Result.Action == EEvsAction::None)
			{
				// 何も選ばれなかった（DEC-208）。ブロックは選ばれていないので、BlockId は -1 のまま。
				const FEvsUnitFragment& Unit = UnitList[It];
				Behavior.Action = EvsBehavior::FallbackAction(Unit.Team, Unit.PersonId, Unit.UnitId == LeaderUnitId);
			}
		}
	});
}

// ---------------- 5 UEvsSteeringProcessor ----------------

UEvsSteeringProcessor::UEvsSteeringProcessor()
	: EntityQuery(*this)
{
	bAutoRegisterWithProcessingPhases = true;
	ExecutionFlags = static_cast<uint8>(EProcessorExecutionFlags::AllNetModes);
	ProcessingPhase = EMassProcessingPhase::PrePhysics;
	ExecutionOrder.ExecuteAfter.Add(NameBehavior);
}

void UEvsSteeringProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FEvsMoveFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FEvsUnitFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FEvsBehaviorFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FEvsTargetFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FEvsCombatStatsFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FEvsPerceptionFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FEvsStatusFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FEvsSpellFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FEvsAttackStateFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FEvsTraitFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddTagRequirement<FEvsActorDrivenTag>(EMassFragmentPresence::None);
	EntityQuery.AddSubsystemRequirement<UEvsUnitSubsystem>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddSubsystemRequirement<UEvsGroundSubsystem>(EMassFragmentAccess::ReadOnly);
}

void UEvsSteeringProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	UEvsUnitSubsystem* Units = GetUnits(Context);
	if (!Units)
	{
		return;
	}
	FEvsScopedProcessorTimer Timer(Units->Stats, EEvsProcessorId::Steering);
	const FEvsSpatialHash& Hash = Units->SpatialHash;
	const FVector LeaderLocation = Units->GetLeaderLocation();
	const FVector2D LeaderForward = Units->GetLeaderForward();
	const float LeaderSpeed = Units->GetLeaderSpeedCm();
	const UEvsGroundSubsystem* Ground = Context.GetWorld()->GetSubsystem<UEvsGroundSubsystem>();
	const bool bHasTerrain = Ground && Ground->HasTerrain();
	const float DeltaTime = Context.GetDeltaTimeSeconds();
	const double Now = Context.GetWorld()->GetTimeSeconds();

	const bool bAllySpells = Units->AreAllySpellsAllowed();
	const TArray<FEvsDungeonLayout>& Dungeons = Units->GetDungeons();
	const TArray<double>& DungeonBaseZ = Units->GetDungeonBaseZCm();
	const TMap<int32, FVector>& PersonGoals = Units->GetPersonGoals();	// 人ごとの行き先（号令の輪。DEC-293）
	EntityQuery.ForEachEntityChunk(Context, [Units, &Hash, &LeaderLocation, &LeaderForward, LeaderSpeed, Ground, bHasTerrain, DeltaTime, Now, bAllySpells, &Dungeons, &DungeonBaseZ, &PersonGoals](FMassExecutionContext& ChunkContext)
	{
		const TArrayView<FTransformFragment> Transforms = ChunkContext.GetMutableFragmentView<FTransformFragment>();
		const TArrayView<FEvsMoveFragment> MoveList = ChunkContext.GetMutableFragmentView<FEvsMoveFragment>();
		const TConstArrayView<FEvsUnitFragment> UnitList = ChunkContext.GetFragmentView<FEvsUnitFragment>();
		const TConstArrayView<FEvsBehaviorFragment> BehaviorList = ChunkContext.GetFragmentView<FEvsBehaviorFragment>();
		const TConstArrayView<FEvsTargetFragment> TargetList = ChunkContext.GetFragmentView<FEvsTargetFragment>();
		const TConstArrayView<FEvsCombatStatsFragment> StatList = ChunkContext.GetFragmentView<FEvsCombatStatsFragment>();
		const TConstArrayView<FEvsPerceptionFragment> PerceptionList = ChunkContext.GetFragmentView<FEvsPerceptionFragment>();
		const TConstArrayView<FEvsStatusFragment> StatusList = ChunkContext.GetFragmentView<FEvsStatusFragment>();
		const TConstArrayView<FEvsSpellFragment> SpellList = ChunkContext.GetFragmentView<FEvsSpellFragment>();
		const TConstArrayView<FEvsAttackStateFragment> AttackStateList = ChunkContext.GetFragmentView<FEvsAttackStateFragment>();
		const TConstArrayView<FEvsTraitFragment> TraitList = ChunkContext.GetFragmentView<FEvsTraitFragment>();

		for (FMassExecutionContext::FEntityIterator It = ChunkContext.CreateEntityIterator(); It; ++It)
		{
			FTransform& Transform = Transforms[It].GetMutableTransform();
			FVector Location = Transform.GetLocation();
			const FEvsUnitFragment& Unit = UnitList[It];
			const FEvsCombatStatsFragment& Stat = StatList[It];
			const FEvsTargetFragment& Target = TargetList[It];
			const FEvsTraitFragment& Trait = TraitList[It];
			if (Trait.bStationary || !Trait.bRevealed)
			{
				// 動かない敵（トリフィド）と、まだ隠れている敵（サンドマン・サンドワーム）は、その場から動かない。
				MoveList[It].Velocity = FVector::ZeroVector;
				MoveList[It].bGuarding = false;
				continue;
			}
			if (AttackStateList[It].BeamStartTime >= 0.0)
			{
				// 荷電粒子砲の溜め・照射・戻りの間は、その場で、決めた向きのまま動かない（DEC-421）。
				MoveList[It].Velocity = FVector::ZeroVector;
				MoveList[It].bGuarding = false;
				Transform.SetRotation(FRotator(0.0, FMath::RadiansToDegrees(FMath::Atan2(AttackStateList[It].BeamDir.Y, AttackStateList[It].BeamDir.X)), 0.0).Quaternion());
				continue;
			}
			if (AttackStateList[It].ChargeFireTime > 0.0)
			{
				// 溜めの間は動かない（ラゴンの影。手引き 01 の手順 3）。
				MoveList[It].Velocity = FVector::ZeroVector;
				MoveList[It].bGuarding = false;
				continue;
			}
			// 状態異常で速さが変わる（ストップの間は 0。仕様書 07.13）。
			// 足場の悪い所（ぬかるみ・岩場）では、さらに遅くなる（倍率は状態の処理が確かめている）。
			const float SpeedScale = StatusList[It].SpeedScale * StatusList[It].FootingScale;
			const float Speed = Stat.SpeedCm * SpeedScale;
			float MaxSpeed = Speed;
			const FEvsSpellFragment& Spell = SpellList[It];
			EEvsAction Action = BehaviorList[It].Action;
			if (Action == EEvsAction::CastSpell)
			{
				// 魔法が使えるなら、魔法の届く距離まで近づく。待ち時間の間は、近い敵を攻撃する動きになる。
				const bool bSpellReady = EvsSpell::HasSpell(Spell.Power, Spell.Status) && EvsSpell::IsActiveReady(Spell, Now) && (Spell.MaxMp <= 0.f || Spell.Mp >= Spell.MpCost)
					&& (UnitList[It].Team != EEvsTeam::Ally || bAllySpells);
				Action = bSpellReady ? EEvsAction::CastSpell : EEvsAction::AttackNearest;
			}
			else if (Action == EEvsAction::BuffAllies)
			{
				// 強める相手がいて待ち時間が明けていれば、その場で強める。そうでなければ近い敵を攻撃する（DEC-202）。
				const bool bBuffReady = Stat.HealPower > 0.f && PerceptionList[It].UnbuffedAlliesNear > 0 && Now >= AttackStateList[It].NextHealTime;
				Action = bBuffReady ? EEvsAction::HoldPosition : EEvsAction::AttackNearest;
			}

			// 行動から、向かう先と、止まる距離を決める。Goal は向かう点（離れる動きには無い）。洞窟の中の道に使う。
			FVector2D Desired = FVector2D::ZeroVector;
			FVector2D Goal = FVector2D(Location);
			// 目指す相手や主人公のいる所。多階建てのダンジョンで、向かう階を決める（並び位置の点は壁や吹き抜けに落ちることがあるので使わない）。
			FVector GoalAnchor = Location;
			bool bHasAnchor = false;
			const auto SetAnchor = [&GoalAnchor, &bHasAnchor](const FVector& At) { GoalAnchor = At; bHasAnchor = true; };
			bool bAtRing = false;	// 号令「守れ」の輪の位置から 100cm 以内（守りの構え。DEC-366）
			switch (Action)
			{
			case EEvsAction::CastSpell:
				if (Target.bHasTarget && Target.DistanceCm > EvsTrait::CastApproachCm(Spell.RangeCm, Trait.SpellStartCm))
				{
					SetAnchor(Target.TargetLocation);
					Goal = FVector2D(Target.TargetLocation);
					Desired = FVector2D(Target.TargetLocation - Location).GetSafeNormal() * Speed;
				}
				break;
			case EEvsAction::Retreat:
			{
				// いちばん近い敵から、まっすぐ離れる（道は探さない。DEC-196・198）。
				const FEvsPerceptionFragment& Perception = PerceptionList[It];
				if (Perception.bHasEnemy)
				{
					Desired = FVector2D(Location - Perception.NearestEnemyLocation).GetSafeNormal() * Speed;
				}
				break;
			}
			case EEvsAction::AttackNearest:
			case EEvsAction::AttackWeakest:
				if (Target.bHasTarget && Target.DistanceCm > Stat.RangeCm * 0.8f)
				{
					SetAnchor(Target.TargetLocation);
					Goal = FVector2D(Target.TargetLocation);
					Desired = FVector2D(Target.TargetLocation - Location).GetSafeNormal() * Speed;
				}
				else if (Target.bHasTarget && Stat.RangeCm >= RangedMinRangeCm && Stat.MeleeAttack <= 0.f && Target.DistanceCm < Stat.RangeCm * 0.4f && !Trait.bSonic)
				{
					// 剣も持つ人（MeleeAttack > 0）は下がらず、近くは剣で戦う（DEC-174）。
					// 遠距離の人は、相手に近づかれすぎたら下がる（仕様書 07.03）。
					Desired = FVector2D(Location - Target.TargetLocation).GetSafeNormal() * Speed;
				}
				break;
			case EEvsAction::HealWeakestAlly:
			{
				// 弱った味方の届く距離まで近づく（仕様書 07.07・08.05）。
				const FEvsPerceptionFragment& Perception = PerceptionList[It];
				if (Perception.bHasWeakAlly && Perception.WeakestAllyDistanceCm > Stat.RangeCm * 0.8f)
				{
					SetAnchor(Perception.WeakestAllyLocation);
					Goal = FVector2D(Perception.WeakestAllyLocation);
					Desired = FVector2D(Perception.WeakestAllyLocation - Location).GetSafeNormal() * Speed;
				}
				break;
			}
			case EEvsAction::CureAlly:
			{
				// 状態異常にかかった味方の届く距離まで近づく（DEC-202）。
				const FEvsPerceptionFragment& Perception = PerceptionList[It];
				if (Perception.bHasAfflictedAlly && Perception.AfflictedAllyDistanceCm > Stat.RangeCm * 0.8f)
				{
					SetAnchor(Perception.AfflictedAllyLocation);
					Goal = FVector2D(Perception.AfflictedAllyLocation);
					Desired = FVector2D(Perception.AfflictedAllyLocation - Location).GetSafeNormal() * Speed;
				}
				break;
			}
			case EEvsAction::FollowLeader:
			{
				// 主人公の斜め後ろの並び位置（V の字。DEC-193）へ向かう。
				SetAnchor(LeaderLocation);
				const FVector2D Slot = FVector2D(LeaderLocation) + EvsFormation::SlotOffset(Unit.FormationSlot, LeaderForward);
				const FVector2D From(Location);
				const FVector2D FollowGoal = Ground ? Units->GetFollowGoal(From, Slot, *Ground) : Slot;
				const FVector2D ToSlot = FollowGoal - From;
				const double Dist = ToSlot.Size();
				if (Dist > (FollowGoal == Slot ? 60.0 : 20.0))
				{
					Goal = FollowGoal;
					if (Unit.Team == EEvsTeam::Ally && LeaderSpeed >= EvsVisual::JogFromCm)
					{
						// 走る主人公に追いつく余裕を持たせ、隊列に近づいたら減速する。
						constexpr float CatchUpMarginCm = 80.f;
						MaxSpeed = FMath::Max(Speed, (LeaderSpeed + CatchUpMarginCm) * SpeedScale);
					}
					Desired = ToSlot / Dist * MaxSpeed * FMath::Min(1.0, Dist / 200.0);
				}
				break;
			}
			case EEvsAction::GuardLeader:
			{
				// 主人公のまわりの輪（号令「守れ」。DEC-366）。並びの番号 × 45° の向きに、輪の半径で立つ。
				// 輪は 8 人で 1 周し、9 人目からは 1.5m ずつ外へ広がる。道と止まり方は FollowLeader と同じ。
				SetAnchor(LeaderLocation);
				const int32 Slot = FMath::Max(Unit.FormationSlot, 0);
				const double Angle = FMath::DegreesToRadians(45.0 * Slot);
				const FVector2D Turned(LeaderForward.X * FMath::Cos(Angle) - LeaderForward.Y * FMath::Sin(Angle), LeaderForward.X * FMath::Sin(Angle) + LeaderForward.Y * FMath::Cos(Angle));
				const double RingRadius = EvsSeal::GuardRingCm + 150.0 * (Slot / 8);
				const FVector2D RingPoint = FVector2D(LeaderLocation) + Turned * RingRadius;
				bAtRing = (RingPoint - FVector2D(Location)).Size() <= 100.0;
				const FVector2D From(Location);
				const FVector2D RingGoal = Ground ? Units->GetFollowGoal(From, RingPoint, *Ground) : RingPoint;
				const FVector2D ToRing = RingGoal - From;
				const double Dist = ToRing.Size();
				if (Dist > (RingGoal == RingPoint ? 60.0 : 20.0))
				{
					Goal = RingGoal;
					Desired = ToRing / Dist * Speed * FMath::Min(1.0, Dist / 200.0);
				}
				break;
			}
			case EEvsAction::HoldPosition:
			case EEvsAction::None:
			default:
				break;
			}

			// 持ち場から離れない敵（ガールデン）は、狙う相手がいなければ持ち場へ戻る。
			if (Trait.LeashCm > 0.f && !Target.bHasTarget)
			{
				const FVector2D ToHome = FVector2D(Trait.Home - Location);
				if (ToHome.Size() > 100.0)
				{
					SetAnchor(Trait.Home);
					Goal = FVector2D(Trait.Home);
					Desired = ToHome.GetSafeNormal() * Speed;
				}
			}

			// 号令の輪で行き先を指された人（号令は待機）は、行動に関わらずその点へ歩き、着いたらそこで待つ（DEC-293）。
			if (PersonGoals.Num() > 0 && Unit.PersonId != 0)
			{
				if (const FVector* PersonGoal = PersonGoals.Find(Unit.PersonId))
				{
					MaxSpeed = Speed;
					SetAnchor(*PersonGoal);
					const FVector2D ToGoal = FVector2D(*PersonGoal - Location);
					const double GoalDist = ToGoal.Size();
					if (GoalDist > PersonGoalArriveCm)
					{
						Goal = FVector2D(*PersonGoal);
						Desired = ToGoal / GoalDist * Speed * FMath::Min(1.0, GoalDist / 200.0);
					}
					else if (Action == EEvsAction::FollowLeader)
					{
						Desired = FVector2D::ZeroVector;	// 着いた。主人公へは戻らない
					}
				}
			}

			// 洞窟の中と出入りでは、向かう点の代わりに、歩けるマスをたどる道の次の点へ向かう（壁を抜けない）。
			const bool bMoving = !Desired.IsNearlyZero() && !Goal.Equals(FVector2D(Location));
			if (Dungeons.Num() > 0 && (bMoving || bHasAnchor))
			{
				const FVector2D FromM = FVector2D(Location) * 0.01;
				const FVector2D GoalM = Goal * 0.01;
				for (int32 DungeonIndex = 0; DungeonIndex < Dungeons.Num(); ++DungeonIndex)
				{
					const FEvsDungeonLayout& Dungeon = Dungeons[DungeonIndex];
					if (EvsDungeon::ContainsM(Dungeon, FromM) || EvsDungeon::ContainsM(Dungeon, GoalM))
					{
						int32 FromFloor = 0;
						int32 GoalFloor = 0;
						if (bHasAnchor && EvsDungeon::FloorCount(Dungeon) > 1)
						{
							const FVector2D AnchorM = FVector2D(GoalAnchor) * 0.01;
							FromFloor = EvsDungeon::FloorAtHeightM(Dungeon, FromM, (Location.Z - DungeonBaseZ[DungeonIndex]) * 0.01);
							GoalFloor = EvsDungeon::FloorAtHeightM(Dungeon, AnchorM, (GoalAnchor.Z - DungeonBaseZ[DungeonIndex]) * 0.01);
							if (FromFloor != GoalFloor)
							{
								// 違う階：真下や真上に着いていても、階段へ向かう。
								const FVector2D StairWayM = EvsDungeon::NextWaypointM(Dungeon, FromM, FromFloor, AnchorM, GoalFloor);
								Desired = (StairWayM - FromM).GetSafeNormal() * MaxSpeed;
								break;
							}
						}
						if (!bMoving)
						{
							break;
						}
						const FVector2D WayM = EvsDungeon::NextWaypointM(Dungeon, FromM, FromFloor, GoalM, GoalFloor);
						if (!WayM.Equals(GoalM))
						{
							Desired = (WayM - FromM).GetSafeNormal() * Desired.Size();
						}
						break;
					}
				}
			}

			// 近い人から離れる。
			FVector2D Push = FVector2D::ZeroVector;
			Hash.ForEachInRadius(Location, Stat.RadiusCm + FMath::Max(150.0, Hash.GetMaxRadiusCm() + 20.0), [&](const FEvsSpatialEntry& Entry, double DistSq)
			{
				if (Entry.UnitId == Unit.UnitId || Units->FloorGapCm(Entry.Location, Location) > 0.0)
				{
					return;	// 違う階の人とは押し合わない
				}
				const double MinDist = Stat.RadiusCm + Entry.RadiusCm + 20.0;
				if (DistSq >= MinDist * MinDist)
				{
					return;
				}
				const double Dist = FMath::Sqrt(DistSq);
				FVector2D Away = FVector2D(Location - Entry.Location);
				if (Dist < 1.0)
				{
					// 完全に重なったときは、単位ID から決まる向きへ逃がす（毎回同じ向きになる）。
					const double Angle = Unit.UnitId * GoldenAngleRad;
					Away = FVector2D(FMath::Cos(Angle), FMath::Sin(Angle));
				}
				else
				{
					Away /= Dist;
				}
				Push += Away * ((MinDist - Dist) / MinDist);
			});
			Desired += Push * Speed * 1.5;
			Desired = Desired.GetClampedToMaxSize(MaxSpeed);

			FEvsMoveFragment& Move = MoveList[It];
			Move.bGuarding = bAtRing;
			const FVector DesiredVelocity(Desired.X, Desired.Y, 0.0);
			Move.Velocity = FMath::Lerp(Move.Velocity, DesiredVelocity, FMath::Min(1.f, DeltaTime * 8.f));
			FVector Next = Location + Move.Velocity * DeltaTime;
			// 洞窟の壁のマスへは入らない（壁に沿って滑る）。止めた分は速さからも除く（押し続けて壁に食い込まない）。
			for (int32 DungeonIndex = 0; DungeonIndex < Dungeons.Num(); ++DungeonIndex)
			{
				const FEvsDungeonLayout& Dungeon = Dungeons[DungeonIndex];
				const FVector2D FromM = FVector2D(Location) * 0.01;
				const FVector2D ToM = FVector2D(Next) * 0.01;
				if (EvsDungeon::ContainsM(Dungeon, FromM) || EvsDungeon::ContainsM(Dungeon, ToM))
				{
					const int32 Floor = EvsDungeon::FloorCount(Dungeon) > 1 ? EvsDungeon::FloorAtHeightM(Dungeon, FromM, (Location.Z - DungeonBaseZ[DungeonIndex]) * 0.01) : 0;
					const FVector2D ClampedM = EvsDungeon::ClampMoveM(Dungeon, FromM, ToM, Floor);
					if (!ClampedM.Equals(ToM))
					{
						Next.X = ClampedM.X * 100.0;
						Next.Y = ClampedM.Y * 100.0;
						if (DeltaTime > 0.f)
						{
							Move.Velocity.X = (Next.X - Location.X) / DeltaTime;
							Move.Velocity.Y = (Next.Y - Location.Y) / DeltaTime;
						}
					}
					break;
				}
			}
			// 海・湖の深い所へは入らない（岸に沿って動く。DEC-316）。
			if (bHasTerrain)
			{
				const FVector2D Kept = Ground->ClampMoveOutOfWater(FVector2D(Location), FVector2D(Next));
				if (Kept.X != Next.X || Kept.Y != Next.Y)
				{
					Next.X = Kept.X;
					Next.Y = Kept.Y;
					if (DeltaTime > 0.f)
					{
						Move.Velocity.X = (Next.X - Location.X) / DeltaTime;
						Move.Velocity.Y = (Next.Y - Location.Y) / DeltaTime;
					}
				}
			}
			Location = Next;
			double UpperZ = 0.0;
			if (Ground && Ground->GetUpperFloorZ(Location.X, Location.Y, Location.Z, UpperZ))
			{
				Location.Z = UpperZ;	// 多階建てのダンジョンの階段と 2 階以上の床
			}
			else if (bHasTerrain)
			{
				Location.Z = Ground->GetGroundZ(Location.X, Location.Y);
			}
			Transform.SetLocation(Location);
			if (Move.Velocity.SizeSquared2D() > 100.0)
			{
				Transform.SetRotation(FRotator(0.0, FMath::RadiansToDegrees(FMath::Atan2(Move.Velocity.Y, Move.Velocity.X)), 0.0).Quaternion());
			}
		}
	});
}

// ---------------- 6 UEvsAttackProcessor ----------------

UEvsAttackProcessor::UEvsAttackProcessor()
	: EntityQuery(*this)
{
	bAutoRegisterWithProcessingPhases = true;
	ExecutionFlags = static_cast<uint8>(EProcessorExecutionFlags::AllNetModes);
	ProcessingPhase = EMassProcessingPhase::PrePhysics;
	ExecutionOrder.ExecuteAfter.Add(NameSteering);
}

void UEvsAttackProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FEvsTargetFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FEvsAttackStateFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FEvsCombatStatsFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FEvsUnitFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FEvsBehaviorFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FEvsPerceptionFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FEvsSpellFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FEvsStatusFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FEvsTraitFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddTagRequirement<FEvsActorDrivenTag>(EMassFragmentPresence::None);
	EntityQuery.AddSubsystemRequirement<UEvsUnitSubsystem>(EMassFragmentAccess::ReadWrite);
}

void UEvsAttackProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	UEvsUnitSubsystem* Units = GetUnits(Context);
	if (!Units)
	{
		return;
	}
	FEvsScopedProcessorTimer Timer(Units->Stats, EEvsProcessorId::Attack);
	TArray<FEvsDamageRequest>& Requests = Units->DamageRequests;
	TArray<FEvsHealRequest>& Heals = Units->HealRequests;
	const double Now = Context.GetWorld()->GetTimeSeconds();

	const bool bAllySpells = Units->AreAllySpellsAllowed();
	// 同じフレームで、2 人の支援役が同じ人を治す・強めることを避ける（支援の重複を避ける。DEC-202）。
	TSet<FMassEntityHandle> CuredThisFrame;
	TSet<FMassEntityHandle> BuffedThisFrame;
	EntityQuery.ForEachEntityChunk(Context, [Units, &EntityManager, &Requests, &Heals, Now, bAllySpells, &CuredThisFrame, &BuffedThisFrame](FMassExecutionContext& ChunkContext)
	{
		const TConstArrayView<FEvsTargetFragment> TargetList = ChunkContext.GetFragmentView<FEvsTargetFragment>();
		const TArrayView<FEvsAttackStateFragment> AttackList = ChunkContext.GetMutableFragmentView<FEvsAttackStateFragment>();
		const TConstArrayView<FEvsCombatStatsFragment> StatList = ChunkContext.GetFragmentView<FEvsCombatStatsFragment>();
		const TConstArrayView<FEvsUnitFragment> UnitList = ChunkContext.GetFragmentView<FEvsUnitFragment>();
		const TConstArrayView<FEvsBehaviorFragment> BehaviorList = ChunkContext.GetFragmentView<FEvsBehaviorFragment>();
		const TConstArrayView<FEvsPerceptionFragment> PerceptionList = ChunkContext.GetFragmentView<FEvsPerceptionFragment>();
		const TArrayView<FEvsSpellFragment> SpellList = ChunkContext.GetMutableFragmentView<FEvsSpellFragment>();
		const TConstArrayView<FTransformFragment> Transforms = ChunkContext.GetFragmentView<FTransformFragment>();
		const TConstArrayView<FEvsStatusFragment> StatusList = ChunkContext.GetFragmentView<FEvsStatusFragment>();
		const TConstArrayView<FEvsTraitFragment> TraitList = ChunkContext.GetFragmentView<FEvsTraitFragment>();
		for (FMassExecutionContext::FEntityIterator It = ChunkContext.CreateEntityIterator(); It; ++It)
		{
			if (StatusList[It].bStopped)
			{
				AttackList[It].BeamStartTime = -1.0;	// 荷電粒子砲も、溜めや照射の途中で止められたら消える
				AttackList[It].GazeFireTime = 0.0;	// 目が光っている最中に止められたら、前ぶれは消える
				continue;	// ストップの間は、攻撃・魔法・回復・支援をしない（DEC-209）
			}
			const FEvsTraitFragment& Trait = TraitList[It];
			if (!Trait.bRevealed)
			{
				continue;	// まだ隠れている（サンドマン・サンドワーム）間は、攻撃しない
			}
			if (AttackList[It].MistUntil > Now)
			{
				continue;	// 霧になっている（倒せない人物が体力 0 になったあと。DEC-365）間は、攻撃しない
			}
			const FEvsTargetFragment& Target = TargetList[It];
			const float AttackScale = StatusList[It].AttackScale;	// 強化（DEC-202）
			const FVector Muzzle = Transforms[It].GetTransform().GetLocation() + FVector(0.0, 0.0, UEvsUnitSubsystem::ProjectileHeightCm);
			const FEvsCombatStatsFragment& Stat = StatList[It];
			if (Stat.ChargeSec > 0.f && AttackList[It].ChargeFireTime > 0.0)
			{
				// 溜めの間は、ふつうの攻撃をしない（ラゴンの影。手引き 01 の手順 3）。溜めが終わったら、そのときの狙いへ撃つ。
				if (Now < AttackList[It].ChargeFireTime)
				{
					continue;
				}
				AttackList[It].ChargeFireTime = 0.0;
				if (!Target.bHasTarget || Target.DistanceCm > EvsSeal::OrbRangeCm)
				{
					continue;	// 狙いがいない・遠すぎる：撃たずに溜めを捨てる（次の溜めの時刻は動かさない）
				}
				++Units->ChargeFireCount;	// 撃った数（祈りの掛け合いの合図。手引き 01 の手順 5）
				FEvsDamageRequest Hit;
				Hit.AttackerUnitId = UnitList[It].UnitId;
				Hit.MaxHpRatio = Stat.HitMaxHpRatio;	// 受けた者の最大体力の割合（守りの構えの半減は被害の処理で掛ける）
				if (Target.DistanceCm <= EvsSeal::SweepRangeCm)
				{
					// 薙ぎ：影から狙いへの向きを正面とした前方 180° の、相手陣営の全員へ。
					const FVector Self = Transforms[It].GetTransform().GetLocation();
					FVector2D Aim = FVector2D(Target.TargetLocation - Self);
					Aim = Aim.IsNearlyZero() ? FVector2D(1.0, 0.0) : Aim.GetSafeNormal();
					const double CosHalf = FMath::Cos(FMath::DegreesToRadians(EvsSeal::SweepHalfAngleDeg));
					const EEvsTeam Own = UnitList[It].Team;
					Units->SpatialHash.ForEachInRadius(Self, EvsSeal::SweepRangeCm, [&](const FEvsSpatialEntry& Entry, double)
					{
						const FVector2D To = FVector2D(Entry.Location - Self);
						const double Dist = To.Size();
						if (Entry.Team == Own || Units->FloorGapCm(Entry.Location, Self) > 0.0 || (Dist >= 1.0 && FVector2D::DotProduct(To / Dist, Aim) < CosHalf))
						{
							return;
						}
						FEvsDamageRequest Sweep = Hit;
						Sweep.Target = Entry.Entity;
						Requests.Add(Sweep);
					});
				}
				else
				{
					// 闇の玉：狙った 1 人へ。矢と同じ飛び方で、着いたときに被害を与える（DEC-197）。
					FEvsProjectile Orb;
					Orb.Location = Muzzle;
					Orb.Target = Target.Target;
					Orb.AimPoint = Target.TargetLocation;
					Orb.SpeedCm = UEvsUnitSubsystem::ArrowSpeedCm;
					Hit.Target = Target.Target;
					Orb.Hit = Hit;
					Units->Projectiles.Add(Orb);
				}
				continue;
			}
			if (Stat.bParticleBeam)
			{
				// 荷電粒子砲（DEC-421）：溜め（向きは始めに決める）→ 照射（Pulses 回当たる）→ 戻り。終わるまで、ほかの攻撃はしない。
				FEvsAttackStateFragment& Beam = AttackList[It];
				const FVector2D Self(Transforms[It].GetTransform().GetLocation());
				if (Beam.BeamStartTime >= 0.0)
				{
					const double Firing = Now - Beam.BeamStartTime - EvsCombat::ParticleBeam::ChargeSec;
					const double PulseGap = EvsCombat::ParticleBeam::FireSec / EvsCombat::ParticleBeam::Pulses;
					while (Beam.BeamPulsesDone < EvsCombat::ParticleBeam::Pulses && Firing >= Beam.BeamPulsesDone * PulseGap)
					{
						if (Beam.BeamPulsesDone == 0)
						{
							Units->NoteCombatEventAt(EEvsCombatEvent::Spell, Transforms[It].GetTransform().GetLocation());
						}
						++Beam.BeamPulsesDone;
						const EEvsTeam Own = UnitList[It].Team;
						const int32 OwnId = UnitList[It].UnitId;
						const FVector2D Dir = Beam.BeamDir;
						const float Attack = Stat.Attack * AttackScale;
						Units->SpatialHash.ForEachInRadius(Transforms[It].GetTransform().GetLocation(), EvsCombat::ParticleBeam::RangeCm, [&](const FEvsSpatialEntry& Entry, double)
						{
							if (Entry.Team == Own || !EvsCombat::ParticleBeam::IsInside(Self, Dir, FVector2D(Entry.Location))
								|| Units->FloorGapCm(Entry.Location, Transforms[It].GetTransform().GetLocation()) > 0.0)
							{
								return;
							}
							const FEvsCombatStatsFragment* Victim = EntityManager.GetFragmentDataPtr<FEvsCombatStatsFragment>(Entry.Entity);
							FEvsDamageRequest Burn;	// AttackerAgility は入れない（速さでは避けられない）
							Burn.Target = Entry.Entity;
							Burn.AttackerUnitId = OwnId;
							Burn.Input.Attack = Attack;
							Burn.Input.Defense = Victim ? Victim->Defense : 0.f;
							Burn.Input.PowerScale = EvsCombat::ParticleBeam::PulsePower;
							Requests.Add(Burn);
							++Units->BeamHitCount;
						});
					}
					if (Now >= Beam.BeamStartTime + EvsCombat::ParticleBeam::TotalSec)
					{
						Beam.BeamStartTime = -1.0;
						Beam.BeamNextTime = Now + EvsCombat::ParticleBeam::CooldownSec;
					}
					continue;
				}
				const FVector2D To = FVector2D(Target.TargetLocation) - Self;
				if (Target.bHasTarget && Now >= Beam.BeamNextTime && To.SizeSquared() > 1.0 && To.Size() <= EvsCombat::ParticleBeam::RangeCm)
				{
					Beam.BeamDir = To.GetSafeNormal();
					Beam.BeamStartTime = Now;
					Beam.BeamPulsesDone = 0;
					++Units->BeamStartCount;
					continue;
				}
			}
			if (Stat.bDeathGaze)
			{
				// デスアイの即死：前ぶれ（目が光る）→ WarnSec 秒後に、その時の正面にいる相手へ即死を試す。
				FEvsAttackStateFragment& Gaze = AttackList[It];
				const FVector Eye = Transforms[It].GetTransform().GetLocation();
				if (Gaze.GazeFireTime > 0.0)
				{
					if (Now >= Gaze.GazeFireTime)
					{
						Gaze.GazeFireTime = 0.0;
						const EEvsTeam Own = UnitList[It].Team;
						const int32 OwnId = UnitList[It].UnitId;
						const FVector2D Dir = Gaze.GazeDir;
						Units->SpatialHash.ForEachInRadius(Eye, EvsCombat::Gaze::RangeCm, [&](const FEvsSpatialEntry& Entry, double)
						{
							if (Entry.Team != Own && EvsCombat::Gaze::IsInFront(FVector2D(Eye), Dir, FVector2D(Entry.Location)) && Units->FloorGapCm(Entry.Location, Eye) <= 0.0)
							{
								FEvsDamageRequest Kill;
								Kill.Target = Entry.Entity;
								Kill.AttackerUnitId = OwnId;
								Kill.bInstantKill = true;
								Requests.Add(Kill);
							}
						});
					}
				}
				else if (Target.bHasTarget && Now >= Gaze.GazeNextTime && FVector::Dist2D(Eye, Target.TargetLocation) <= EvsCombat::Gaze::RangeCm)
				{
					const FVector2D To = FVector2D(Target.TargetLocation - Eye);
					if (To.SizeSquared() > 1.0)
					{
						Gaze.GazeDir = To.GetSafeNormal();
						Gaze.GazeFireTime = Now + EvsCombat::Gaze::WarnSec;
						Gaze.GazeNextTime = Gaze.GazeFireTime + EvsCombat::Gaze::CooldownSec;
						++Units->GazeStartCount;
					}
				}
			}
			if (BehaviorList[It].Action == EEvsAction::CastSpell)
			{
				FEvsSpellFragment& Spell = SpellList[It];
				const bool bCanPay = Spell.MaxMp <= 0.f || Spell.Mp >= Spell.MpCost;	// MP（DEC-177）
				const bool bAllowed = UnitList[It].Team != EEvsTeam::Ally || bAllySpells;	// 「まほう」のコマンド
				if (EvsSpell::HasSpell(Spell.Power, Spell.Status) && EvsSpell::IsActiveReady(Spell, Now) && bCanPay && bAllowed)
				{
					// 被害の無いストップは、狙う所の範囲の敵がすでに全員止まっていれば唱えない（MP と待ち時間を使わない）。
					bool bAllAlreadyStopped = false;
					if (Spell.Power <= 0.f && Spell.Status == EEvsStatusKind::Stop && Target.bHasTarget)
					{
						int32 InRange = 0;
						int32 NotStopped = 0;
						const EEvsTeam Caster = UnitList[It].Team;
						Units->SpatialHash.ForEachInRadius(Target.TargetLocation, Spell.RadiusCm, [&](const FEvsSpatialEntry& Entry, double)
						{
							if (Entry.Team != Caster)
							{
								++InRange;
								NotStopped += Entry.bStopped ? 0 : 1;
							}
						});
						bAllAlreadyStopped = InRange > 0 && NotStopped == 0;
					}
					if (!bAllAlreadyStopped && Target.bHasTarget && Target.DistanceCm <= Spell.RangeCm && EvsTrait::CanCast(Trait.SpellStartCm, Target.DistanceCm))	// 唱え始める距離がある敵（フレイヤ：6m）は、そこまで近づかないと唱えない
					{
						// 相手の足元を中心に、範囲の魔法を出す（仕様書 07.04）。
						Spell.Slots[Spell.ActiveSlot].NextTime = Now + Spell.CooldownSec;
						if (Spell.MaxMp > 0.f)
						{
							Spell.Mp -= Spell.MpCost;
						}
						FEvsAreaAttack Area;
						Area.Center = Target.TargetLocation;
						Area.RadiusCm = Spell.RadiusCm;
						Area.Attack = (Spell.SpellAttack > 0.f ? Spell.SpellAttack : Stat.Attack) * AttackScale;	// 魔法だけの強さを持つ敵（アグーラ）は、それを使う
						Area.AttackerUnitId = UnitList[It].UnitId;
						Area.AttackerTeam = UnitList[It].Team;
						Area.PowerScale = Spell.Power;
						Area.Element = Spell.Element;
						Area.bMagic = true;
						Area.Status = Spell.Status;
						Area.StatusSec = Spell.StatusSec;
						Area.StatusMagnitude = Spell.StatusMagnitude;
						// 魔法の玉を、狙った所（いまの相手の足元）へ飛ばす。着いた所で範囲の被害（DEC-197）。
						FEvsProjectile Orb;
						Orb.Location = Muzzle;
						Orb.AimPoint = Target.TargetLocation;
						Orb.SpeedCm = UEvsUnitSubsystem::SpellSpeedCm;
						Orb.bArea = true;
						Orb.Area = Area;
						if (Spell.Element == EEvsElement::Fire)
						{
							// ザン・メタザンは、上から落ちる火の玉に見せる（DEC-344）。
							Orb.Start = Muzzle;
							Orb.FallHeightCm = Units->FireFallHeightCm(Target.TargetLocation);
						}
						Units->Projectiles.Add(Orb);
						++Units->SpellCastCount;
						Units->NoteCombatEventAt(EEvsCombatEvent::Spell, Muzzle);
					}
					continue;
				}
				// 待ち時間の間は、近い敵を攻撃する（下へ進む）。
			}
			if (BehaviorList[It].Action == EEvsAction::HealWeakestAlly)
			{
				const FEvsPerceptionFragment& Perception = PerceptionList[It];
				if (Stat.HealPower > 0.f && Perception.bHasWeakAlly && Perception.WeakestAllyDistanceCm <= Stat.RangeCm && Now >= AttackList[It].NextHealTime)
				{
					AttackList[It].NextHealTime = Now + Stat.HealCooldownSec;
					FEvsHealRequest Heal;
					Heal.Target = Perception.WeakestAlly;
					Heal.Amount = Stat.HealPower;
					Heal.HealerUnitId = UnitList[It].UnitId;
					Heals.Add(Heal);
				}
				continue;
			}
			if (BehaviorList[It].Action == EEvsAction::CureAlly)
			{
				// 状態異常にかかった味方へ届けば、悪い状態異常を消す。待ち時間は回復と同じ（DEC-202）。
				const FEvsPerceptionFragment& Perception = PerceptionList[It];
				if (Stat.HealPower > 0.f && Perception.bHasAfflictedAlly && Perception.AfflictedAllyDistanceCm <= Stat.RangeCm
					&& Now >= AttackList[It].NextHealTime && !CuredThisFrame.Contains(Perception.AfflictedAlly))
				{
					AttackList[It].NextHealTime = Now + Stat.HealCooldownSec;
					CuredThisFrame.Add(Perception.AfflictedAlly);
					FEvsSupportRequest Cure;
					Cure.Target = Perception.AfflictedAlly;
					Cure.bCure = true;
					Cure.SupporterUnitId = UnitList[It].UnitId;
					Units->SupportRequests.Add(Cure);
				}
				continue;
			}
			bool bBuffing = false;
			if (BehaviorList[It].Action == EEvsAction::BuffAllies && Stat.HealPower > 0.f && PerceptionList[It].UnbuffedAlliesNear > 0 && Now >= AttackList[It].NextHealTime)
			{
				// 範囲の中の、強化のかかっていない味方（自分を含む）を強める。ほかの支援役が同じフレームで強めた人は除く（DEC-202）。
				const FVector Center = Transforms[It].GetTransform().GetLocation();
				const EEvsTeam Team = UnitList[It].Team;
				const int32 SupporterId = UnitList[It].UnitId;
				Units->SpatialHash.ForEachInRadius(Center, EvsSupport::BuffRadiusCm, [&](const FEvsSpatialEntry& Entry, double)
				{
					if (Entry.Team != Team || Entry.bBuffed || BuffedThisFrame.Contains(Entry.Entity) || Units->FloorGapCm(Entry.Location, Center) > 0.0)
					{
						return;
					}
					BuffedThisFrame.Add(Entry.Entity);
					FEvsSupportRequest Buff;
					Buff.Target = Entry.Entity;
					Buff.SupporterUnitId = SupporterId;
					Units->SupportRequests.Add(Buff);
					bBuffing = true;
				});
				if (bBuffing)
				{
					AttackList[It].NextHealTime = Now + Stat.HealCooldownSec;
					continue;
				}
			}
			const EEvsAction Action = BehaviorList[It].Action;
			// 強化を選んでいても、強める相手がいない・待ち時間の間は、近い敵を攻撃する。
			const bool bAttacks = Action == EEvsAction::AttackNearest || Action == EEvsAction::AttackWeakest || Action == EEvsAction::CastSpell || Action == EEvsAction::BuffAllies;
			// 溜める人（ラゴンの影）は、届く距離を闇の玉の届く距離にする（手引き 01 の手順 3）。
			const float ReachCm = Stat.ChargeSec > 0.f ? EvsSeal::OrbRangeCm : Stat.RangeCm;
			if (!bAttacks || !Target.bHasTarget || Target.DistanceCm > ReachCm || Now < AttackList[It].NextAttackTime)
			{
				continue;
			}
			if (Stat.bDeathGaze && AttackList[It].GazeFireTime > 0.0)
			{
				continue;	// 目が光っている前ぶれの間は、弾も体当たりも出さない（正面から離れる間を、前ぶれの知らせだけにする）
			}
			if (Stat.ChargeSec > 0.f)
			{
				// 溜めを始める。撃つのは溜めが終わったとき（上の溜めの処理）。次の溜めは、溜めの始まりから IntervalSec 後。
				AttackList[It].ChargeFireTime = Now + Stat.ChargeSec;
				AttackList[It].NextAttackTime = Now + Stat.IntervalSec;
				continue;
			}
			if (Stat.Attack <= 0.f && Stat.MeleeAttack <= 0.f)
			{
				continue;	// 攻撃の強さが無い人（アグーラ）は、体当たりも矢も出さない。攻撃の動きも、相手がよける動きも出ない（DEC-442）
			}
			AttackList[It].NextAttackTime = Now + Stat.IntervalSec;
			AttackList[It].LastAttackTime = Now;
			FEvsDamageRequest Request;
			Request.Target = Target.Target;
			// 弓と剣の両方を持つ人は、剣の届く所では剣で斬る（DEC-174）。
			// 離れた所へ届く音の攻撃（ボーンヘッド）は、弾を飛ばさず、その場で届く。
			const bool bMelee = Stat.RangeCm < RangedMinRangeCm || (Stat.MeleeAttack > 0.f && Target.DistanceCm <= Stat.MeleeRangeCm) || Trait.bSonic;
			if (bMelee && !Trait.bSonic)
			{
				AttackList[It].LastMeleeTime = Now;
				++AttackList[It].MeleeCount;
			}
			Request.Input.Attack = ((Stat.MeleeAttack > 0.f && Target.DistanceCm <= Stat.MeleeRangeCm) ? Stat.MeleeAttack : Stat.Attack) * AttackScale;
			// 相手の守りを一部しか効かせない攻撃（アイアンフィスト：守りの半分）。
			Request.Input.Defense = EvsTrait::EffectiveDefense(Target.TargetDefense, Trait.DefenseEffectScale);
			Request.bHasAttackerLocation = true;
			Request.AttackerLocation = Transforms[It].GetTransform().GetLocation();
			Request.AttackerUnitId = UnitList[It].UnitId;
			Request.AttackerAgility = Stat.Agility;	// 近接と矢は、受ける人の速さで外れることがある（DEC-213）
			if (Stat.HitPoisonLevel > 0)
			{
				// 原作の図鑑で毒を持つ敵は、当たると毒にする（DEC-209）。被害が通ったときだけ付く。
				Request.Status = EEvsStatusKind::Poison;
				Request.StatusSec = EvsPoison::PersistentSec;
				Request.StatusMagnitude = static_cast<float>(Stat.HitPoisonLevel);
			}
			if (bMelee)
			{
				Request.AquaticScale = Stat.AquaticScale;	// 矢には載せない（遠くの攻撃に武器の分は入れない。DEC-174）
				Requests.Add(Request);
				continue;
			}
			// 遠距離（届く距離 5m 以上）は矢を飛ばす。被害は撃った時の能力で決め、着いたら与える（DEC-197）。
			FEvsProjectile Arrow;
			Arrow.Location = Muzzle;
			Arrow.Target = Target.Target;
			Arrow.AimPoint = Target.TargetLocation;
			Arrow.SpeedCm = UEvsUnitSubsystem::ArrowSpeedCm;
			Arrow.bEyeShot = Stat.bDeathGaze;	// デスアイの遠距離の攻撃は、分裂した目の弾（白い玉）
			Arrow.Hit = Request;
			Units->Projectiles.Add(Arrow);
		}
	});
}

// ---------------- 7 UEvsDamageProcessor ----------------

UEvsDamageProcessor::UEvsDamageProcessor()
	: EntityQuery(*this)
{
	bAutoRegisterWithProcessingPhases = true;
	ExecutionFlags = static_cast<uint8>(EProcessorExecutionFlags::AllNetModes);
	ProcessingPhase = EMassProcessingPhase::PrePhysics;
	ExecutionOrder.ExecuteAfter.Add(NameAttack);
	bRequiresGameThreadExecution = true;
}

void UEvsDamageProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddRequirement<FEvsHealthFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FEvsUnitFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FEvsCombatStatsFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FEvsStatusFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FEvsTraitFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FEvsTargetFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FEvsAttackStateFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FEvsMoveFragment>(EMassFragmentAccess::ReadOnly);	// 守りの構えの印（重い 1 撃の半減。手順 3）
	EntityQuery.AddSubsystemRequirement<UEvsUnitSubsystem>(EMassFragmentAccess::ReadWrite);
}

void UEvsDamageProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	UEvsUnitSubsystem* Units = GetUnits(Context);
	if (!Units)
	{
		return;
	}
	FEvsScopedProcessorTimer Timer(Units->Stats, EEvsProcessorId::Damage);

	// 飛んでいる弾を進める（DEC-197）。着いた弾は、このフレームの被害の要求・範囲の攻撃に入れる。
	const float StepSec = Context.GetDeltaTimeSeconds();
	for (int32 Index = Units->Projectiles.Num() - 1; Index >= 0; --Index)
	{
		FEvsProjectile& Shot = Units->Projectiles[Index];
		if (!Shot.bArea)
		{
			const FEvsSpatialEntry* Entry = Units->SpatialHash.Find(Shot.Target);
			if (!Entry)
			{
				Units->Projectiles.RemoveAtSwap(Index);	// 相手が先に倒れた・消えた：矢は消える
				continue;
			}
			Shot.AimPoint = Entry->Location;	// 相手を追いかける
		}
		const FVector Aim = Shot.AimPoint + FVector(0.0, 0.0, Shot.bArea ? 0.0 : UEvsUnitSubsystem::ProjectileHeightCm);
		const FVector ToAim = Aim - Shot.Location;
		const double Dist = ToAim.Size();
		const double Step = Shot.SpeedCm * StepSec;
		if (Dist <= Step + 1.0)
		{
			if (Shot.bArea)
			{
				Shot.Area.Center = Shot.AimPoint;
				Units->AreaAttacks.Add(Shot.Area);
			}
			else
			{
				Units->DamageRequests.Add(Shot.Hit);
			}
			Units->Projectiles.RemoveAtSwap(Index);
			continue;
		}
		Shot.Direction = ToAim / Dist;
		Shot.Location += Shot.Direction * Step;
	}

	// 範囲への攻撃を、範囲内の相手陣営ひとりずつへの要求に直す。
	for (const FEvsAreaAttack& Area : Units->AreaAttacks)
	{
		Units->SpatialHash.ForEachInRadius(Area.Center, Area.RadiusCm + FMath::Max(100.0, static_cast<double>(Units->SpatialHash.GetMaxRadiusCm())), [&](const FEvsSpatialEntry& Entry, double DistSq)
		{
			if (Entry.Team == Area.AttackerTeam || Entry.UnitId == Area.AttackerUnitId || Units->FloorGapCm(Entry.Location, Area.Center) > 0.0)
			{
				return;	// 範囲の攻撃も、床は抜けない
			}
			const double Reach = Area.RadiusCm + Entry.RadiusCm;
			if (DistSq > Reach * Reach)
			{
				return;
			}
			FEvsDamageRequest Request;
			Request.Target = Entry.Entity;
			Request.Input.Attack = Area.Attack;
			Request.Input.Defense = Entry.Defense;
			Request.Input.PowerScale = Area.PowerScale;
			Request.AttackerUnitId = Area.AttackerUnitId;
			Request.Element = Area.Element;
			Request.AquaticScale = Area.AquaticScale;
			Request.bMagic = Area.bMagic;
			Request.Status = Area.Status;
			Request.StatusSec = Area.StatusSec;
			Request.StatusMagnitude = Area.StatusMagnitude;
			Request.AttackerAgility = Area.AttackerAgility;
			Request.bHasAttackerLocation = Area.bHasOrigin;
			Request.AttackerLocation = Area.Origin;
			Units->DamageRequests.Add(Request);
		});
	}
	Units->AreaAttacks.Reset();

	if (Units->DamageRequests.Num() == 0 && Units->HealRequests.Num() == 0 && Units->SupportRequests.Num() == 0)
	{
		return;
	}
	TMap<FMassEntityHandle, uint8> SupportByEntity;	// 1 = 治療、2 = 強化（両方なら 3）
	for (const FEvsSupportRequest& Support : Units->SupportRequests)
	{
		SupportByEntity.FindOrAdd(Support.Target) |= Support.bCure ? 1 : 2;
	}
	Units->SupportRequests.Reset();
	TMap<FMassEntityHandle, float> HealByEntity;
	for (const FEvsHealRequest& Heal : Units->HealRequests)
	{
		HealByEntity.FindOrAdd(Heal.Target) += FMath::RoundToFloat(Heal.Amount);	// 1 回ごとに四捨五入（DEC-344）
	}
	Units->HealRequests.Reset();

	// 受ける人ごとに要求をまとめる。被害は、受ける人の倍率（防御の構え・回避・属性の耐性）を掛けて、下で計算する。
	TMap<FMassEntityHandle, TArray<int32>> RequestsByEntity;
	RequestsByEntity.Reserve(Units->DamageRequests.Num());
	for (int32 Index = 0; Index < Units->DamageRequests.Num(); ++Index)
	{
		RequestsByEntity.FindOrAdd(Units->DamageRequests[Index].Target).Add(Index);
	}

	const double Now = Context.GetWorld()->GetTimeSeconds();
	EntityQuery.ForEachEntityChunk(Context, [Units, Now, &RequestsByEntity, &HealByEntity, &SupportByEntity](FMassExecutionContext& ChunkContext)
	{
		const TConstArrayView<FEvsCombatStatsFragment> StatList = ChunkContext.GetFragmentView<FEvsCombatStatsFragment>();
		const TArrayView<FEvsStatusFragment> StatusList = ChunkContext.GetMutableFragmentView<FEvsStatusFragment>();
		const TArrayView<FEvsHealthFragment> HealthList = ChunkContext.GetMutableFragmentView<FEvsHealthFragment>();
		const TConstArrayView<FEvsUnitFragment> UnitList = ChunkContext.GetFragmentView<FEvsUnitFragment>();
		const TConstArrayView<FTransformFragment> Transforms = ChunkContext.GetFragmentView<FTransformFragment>();
		const TConstArrayView<FEvsTraitFragment> TraitList = ChunkContext.GetFragmentView<FEvsTraitFragment>();
		const TConstArrayView<FEvsTargetFragment> TargetList = ChunkContext.GetFragmentView<FEvsTargetFragment>();
		const TArrayView<FEvsAttackStateFragment> AttackList = ChunkContext.GetMutableFragmentView<FEvsAttackStateFragment>();
		const TConstArrayView<FEvsMoveFragment> MoveList = ChunkContext.GetFragmentView<FEvsMoveFragment>();
		const bool bActorDriven = ChunkContext.DoesArchetypeHaveTag<FEvsActorDrivenTag>();
		for (FMassExecutionContext::FEntityIterator It = ChunkContext.CreateEntityIterator(); It; ++It)
		{
			const FMassEntityHandle Entity = ChunkContext.GetEntity(It);
			const TArray<int32>* RequestIndices = RequestsByEntity.Find(Entity);
			const float* Heal = HealByEntity.Find(Entity);
			const uint8* Support = SupportByEntity.Find(Entity);
			FEvsHealthFragment& Health = HealthList[It];
			if ((!RequestIndices && !Heal && !Support) || Health.Hp <= 0.f)
			{
				continue;
			}
			if (AttackList[It].MistUntil > Now)
			{
				continue;	// 霧の間（倒せない人物が体力 0 になったあと。DEC-365）は、被害も治療も受けない
			}
			if (Support && (*Support & 1))
			{
				// 治療：毒の重さを 1 段下げる（原作の「重い毒は何回か塗る」。DEC-209）。0 になったら消える。
				EvsPoison::Cure(StatusList[It], 1);
				++Units->CureCount;
			}
			if (Support && (*Support & 2) && ApplyStatus(StatusList[It], EEvsStatusKind::AttackUp, EvsSupport::BuffSec, EvsSupport::BuffMagnitude, 0))
			{
				++Units->BuffCount;
			}
			if (Heal)
			{
				// 回復を先に当て、最大の体力は超えない。倒れた人（体力 0）は上で除いている。
				const float Before = Health.Hp;
				Health.Hp = FMath::Min(Health.MaxHp, Health.Hp + *Heal);
				Units->TotalHealed += Health.Hp - Before;
				++Units->HealCount;
			}
			if (!RequestIndices)
			{
				continue;
			}
			const FEvsCombatStatsFragment& Stat = StatList[It];
			float Damage = 0.f;
			int32 LastAttackerUnitId = 0;
			bool bFlinch = false;
			for (const int32 Index : *RequestIndices)
			{
				const FEvsDamageRequest& Request = Units->DamageRequests[Index];
				// 速さで外れる（DEC-213）：近接・矢・体当たりだけ。外れたら被害も状態異常も無く、よける動きを見せる。
				if (Request.AttackerAgility >= 0.f)
				{
					const float Chance = EvsCombat::EvadeChance(Stat.Agility, Request.AttackerAgility);
					if (Chance > 0.f && Units->EvadeRandom.GetFraction() < Chance)
					{
						Units->NoteDodge(UnitList[It].UnitId, Now);
						continue;
					}
				}
				if (Request.bInstantKill)
				{
					// デスアイの即死：無敵（倍率 0）と、即死が効かない人物（ラゴンの影。DEC-365）には効かない。速さで防げる（防ぐ確率 = 速さ ÷ 400、上限 0.6）。防げなければ体力を 0 にする。
					if (Stat.DamageTakenScale <= 0.f || Stat.bStatusImmune)
					{
						continue;
					}
					// 即死よけ（せいなるマント）：乱数を引かずに必ず防ぐ（無敵の次、速さの乱数の前）。
					if (Stat.bGazeProof)
					{
						++Units->GazeProofCount;
						continue;
					}
					const float Roll = Units->GazeRollOverride >= 0.f ? Units->GazeRollOverride : Units->GazeRandom.GetFraction();
					if (Roll < EvsCombat::Gaze::ResistChance(Stat.Agility))
					{
						++Units->GazeResistCount;
						continue;
					}
					Damage += FMath::Max(1.f, Health.Hp);
					LastAttackerUnitId = Request.AttackerUnitId;
					++Units->GazeKillCount;
					continue;
				}
				EvsCombat::FDamageInput Input = Request.Input;
				Input.TakenScale *= (Request.bPierceInvulnerable ? 1.f : Stat.DamageTakenScale) * ResistFor(Stat, Request.Element) * (Request.bMagic ? Stat.ResistMagic : 1.f);
				if (Stat.bAquatic)
				{
					Input.TakenScale *= Request.AquaticScale;
				}
				// 後ろからの攻撃は被害が増える（ロックマン）。正面は、狙っている相手の向き（無ければ体の向き）。
				if (Request.bHasAttackerLocation && TraitList[It].BackDamageScale != 1.f)
				{
					const FVector Self = Transforms[It].GetTransform().GetLocation();
					FVector2D Facing(Transforms[It].GetTransform().GetRotation().GetForwardVector());
					if (TargetList[It].bHasTarget && FVector2D(TargetList[It].TargetLocation - Self).SizeSquared() > 1.0)
					{
						Facing = FVector2D(TargetList[It].TargetLocation - Self);
					}
					if (EvsTrait::IsBehind(FVector2D(Self), Facing.GetSafeNormal(), FVector2D(Request.AttackerLocation)))
					{
						Input.TakenScale *= TraitList[It].BackDamageScale;
					}
				}
				// 固定の被害（たま）：ゆらぎを使わず、被害の値そのまま（受ける側の倍率が 0 なら無し。最低 1）。
				// 重い 1 撃（ラゴンの影。手引き 01 の手順 3）：受けた者の最大体力の割合。守りの構えなら半分。守り・速さ・ゆらぎ・受ける側の倍率は通さない。
				const float One = Request.MaxHpRatio > 0.f
					? FMath::Max(1.f, FMath::RoundToFloat(Health.MaxHp * Request.MaxHpRatio * (MoveList[It].bGuarding ? EvsSeal::GuardHitScale : 1.f)))
					: (Request.bFixedDamage
						? (Input.TakenScale > 0.f ? FMath::Max(1.f, FMath::RoundToFloat(Input.Attack * Input.TakenScale)) : 0.f)
						: EvsCombat::ComputeDamage(Input, Units->DamageRandom.GetFraction()));
				Damage += One;
				bFlinch |= One > 0.f && !Request.bNoFlinch;
				LastAttackerUnitId = Request.AttackerUnitId;
				// 被害が通ったときだけ、状態異常を付ける（回避の無敵や完全な耐性では付かない）。
				// 被害の無い魔法（ストップ）は、無敵でなければ付く（DEC-209）。状態異常が効かない人物（ラゴンの影。DEC-365）には付かない。
				const bool bStatusOnly = Request.Input.PowerScale <= 0.f && Input.TakenScale > 0.f;
				if (!Stat.bStatusImmune && (One > 0.f || bStatusOnly) && ApplyStatus(StatusList[It], Request.Status, Request.StatusSec, Request.StatusMagnitude, Request.AttackerUnitId))
				{
					++Units->StatusAppliedCount;
				}
			}
			if (Damage <= 0.f)
			{
				continue;
			}
			Health.Hp -= Damage;
			if (bFlinch)
			{
				AttackList[It].LastHurtTime = Now;
			}
			Units->NoteCombatEventAt(UnitList[It].Team == EEvsTeam::Ally ? EEvsCombatEvent::AllyHurt : EEvsCombatEvent::EnemyHit, Transforms[It].GetTransform().GetLocation());
			if (Health.Hp > 0.f)
			{
				continue;
			}
			if (Stat.bUnkillable)
			{
				// 倒せない（ラゴンの影。DEC-365）：体力を最大に戻し、霧になって EvsSeal::MistSec 秒のあいだ、攻撃も被害も受けず、狙われず、見えない。
				// 倒れた記録は作らない（経験値・クエスト・倒した数は動かない。死んだ知らせも出さない）。
				Health.Hp = Health.MaxHp;
				AttackList[It].MistUntil = Now + EvsSeal::MistSec;
				AttackList[It].ChargeFireTime = 0.0;	// 霧に入ったら溜めを捨てる（霧のあと、溜めが残って動かなくなるのを防ぐ。手引き 01 の手順 3）
				continue;
			}
			Health.Hp = 0.f;
			const FEvsUnitFragment& Unit = UnitList[It];
			FEvsUnitDeath Death;
			Death.UnitId = Unit.UnitId;
			Death.PersonId = Unit.PersonId;
			Death.TypeIndex = Unit.TypeIndex;
			Death.Team = Unit.Team;
			Death.KillerUnitId = LastAttackerUnitId;
			Death.bActorDriven = bActorDriven;
			Death.Location = Transforms[It].GetTransform().GetLocation();
			Units->PendingDeaths.Add(Death);
			if (!bActorDriven)
			{
				// 主人公の Entity は残す（復帰はゲームの決まりごとの側が決める）。
				ChunkContext.Defer().DestroyEntity(Entity);
				Units->NotifyUnitRemoved(Unit.UnitId);
			}
		}
	});
	Units->DamageRequests.Reset();
}

// ---------------- 4.5 UEvsStatusProcessor ----------------

UEvsStatusProcessor::UEvsStatusProcessor()
	: EntityQuery(*this)
{
	bAutoRegisterWithProcessingPhases = true;
	ExecutionFlags = static_cast<uint8>(EProcessorExecutionFlags::AllNetModes);
	ProcessingPhase = EMassProcessingPhase::PrePhysics;
	ExecutionOrder.ExecuteAfter.Add(NameBehavior);
	ExecutionOrder.ExecuteBefore.Add(NameSteering);
	bRequiresGameThreadExecution = true;
}

void UEvsStatusProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddRequirement<FEvsStatusFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FEvsCombatStatsFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddSubsystemRequirement<UEvsUnitSubsystem>(EMassFragmentAccess::ReadWrite);
}

void UEvsStatusProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	UEvsUnitSubsystem* Units = GetUnits(Context);
	if (!Units)
	{
		return;
	}
	FEvsScopedProcessorTimer Timer(Units->Stats, EEvsProcessorId::Status);
	const float DeltaTime = Context.GetDeltaTimeSeconds();
	const double Now = Context.GetWorld()->GetTimeSeconds();
	const bool bHasFooting = Units->GetFootingAreas().Num() > 0;

	EntityQuery.ForEachEntityChunk(Context, [Units, DeltaTime, Now, bHasFooting](FMassExecutionContext& ChunkContext)
	{
		const TArrayView<FEvsStatusFragment> StatusList = ChunkContext.GetMutableFragmentView<FEvsStatusFragment>();
		const TConstArrayView<FTransformFragment> Transforms = ChunkContext.GetFragmentView<FTransformFragment>();
		for (FMassExecutionContext::FEntityIterator It = ChunkContext.CreateEntityIterator(); It; ++It)
		{
			FEvsStatusFragment& Status = StatusList[It];
			// このフレームに歩いた距離（毒の被害に使う）。大きな移し替えは歩いたとみなさない。
			const FVector Location = Transforms[It].GetTransform().GetLocation();
			float MovedCm = Status.bHasLastLocation ? static_cast<float>(FVector::Dist2D(Location, Status.LastLocation)) : 0.f;
			MovedCm = MovedCm > EvsPoison::TeleportCm ? 0.f : MovedCm;
			Status.LastLocation = Location;
			Status.bHasLastLocation = true;
			// 足場の悪い所：領域が無ければ 1。あれば EvsFooting::CheckIntervalSec ごとに、いる場所の倍率を確かめ直す（毎フレームは判定しない）。
			if (!bHasFooting)
			{
				Status.FootingScale = 1.f;
				Status.FootingNextCheckTime = 0.0;
			}
			else if (Now >= Status.FootingNextCheckTime)
			{
				Status.FootingScale = Units->GetFootingScaleAt(Location);
				Status.FootingNextCheckTime = Now + EvsFooting::CheckIntervalSec;
			}
			float SpeedScale = 1.f;
			float AttackScale = 1.f;
			bool bStopped = false;
			for (FEvsStatusEffect& Effect : Status.Effects)
			{
				if (Effect.Kind == EEvsStatusKind::None)
				{
					continue;
				}
				if (Effect.RemainingSec <= 0.f)
				{
					Effect.Kind = EEvsStatusKind::None;
					continue;
				}
				if (!EvsPoison::IsPersistent(Effect.Kind))
				{
					Effect.RemainingSec -= DeltaTime;
				}
				switch (Effect.Kind)
				{
				case EEvsStatusKind::Poison:
					// 毒は、歩いた距離が StepCm たまるごとに「重さ × DamagePerLevel」の被害を出す。防御は効かない（DEC-209）。
					// 止まっている間は減らない（原作の「歩くたびに体力が減る」）。TickTimer に歩いた距離（cm）をためる。
					Effect.TickTimer += MovedCm;
					while (Effect.TickTimer >= EvsPoison::StepCm)
					{
						Effect.TickTimer -= EvsPoison::StepCm;
						FEvsDamageRequest Request;
						Request.Target = ChunkContext.GetEntity(It);
						Request.Input.Attack = FMath::Max(1.f, FMath::RoundToFloat(Effect.Magnitude)) * EvsPoison::DamagePerLevel;
						Request.Input.Defense = 0.f;
						Request.AttackerUnitId = Effect.SourceUnitId;
						Request.bNoFlinch = true;
						Units->DamageRequests.Add(Request);
					}
					break;
				case EEvsStatusKind::AttackUp:
					AttackScale *= 1.f + FMath::Max(0.f, Effect.Magnitude);
					break;
				case EEvsStatusKind::Stop:
					// 残り時間が今のフレームで尽きても、このフレームまでは止まる。
					SpeedScale = 0.f;
					bStopped = true;
					break;
				default:
					break;
				}
				if (Effect.RemainingSec <= 0.f)
				{
					Effect.Kind = EEvsStatusKind::None;
				}
			}
			Status.SpeedScale = SpeedScale;
			Status.bStopped = bStopped;
			Status.AttackScale = AttackScale;
		}
	});
}

// ---------------- 8 UEvsVisualSyncProcessor ----------------

UEvsVisualSyncProcessor::UEvsVisualSyncProcessor()
	: EntityQuery(*this)
{
	bAutoRegisterWithProcessingPhases = true;
	ExecutionFlags = static_cast<uint8>(EProcessorExecutionFlags::AllNetModes);
	ProcessingPhase = EMassProcessingPhase::PrePhysics;
	ExecutionOrder.ExecuteAfter.Add(NameDamage);
	bRequiresGameThreadExecution = true;
}

void UEvsVisualSyncProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FEvsMoveFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FEvsUnitFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FEvsHealthFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FEvsTraitFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FEvsAttackStateFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddTagRequirement<FEvsActorDrivenTag>(EMassFragmentPresence::None);
	EntityQuery.AddSubsystemRequirement<UEvsUnitSubsystem>(EMassFragmentAccess::ReadWrite);
}

void UEvsVisualSyncProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	UEvsUnitSubsystem* Units = GetUnits(Context);
	if (!Units)
	{
		return;
	}
	FEvsScopedProcessorTimer Timer(Units->Stats, EEvsProcessorId::VisualSync);
	AllySamples.Reset();
	EnemySamples.Reset();
	TypedSamples.Reset();
	if (!UEvsUnitSubsystem::ShouldShowVisuals())
	{
		Units->UpdateVisuals(AllySamples, EnemySamples);
		return;
	}

	const double Now = Context.GetWorld()->GetTimeSeconds();
	// 号令「この敵を攻める」で指されている敵（DEC-348・370(2)）。
	TSet<FMassEntityHandle> Focused;
	for (const TPair<int32, FMassEntityHandle>& Pair : Units->GetPersonFocus())
	{
		Focused.Add(Pair.Value);
	}
	EntityQuery.ForEachEntityChunk(Context, [this, Units, Now, &Focused](FMassExecutionContext& ChunkContext)
	{
		const TConstArrayView<FTransformFragment> Transforms = ChunkContext.GetFragmentView<FTransformFragment>();
		const TConstArrayView<FEvsMoveFragment> Moves = ChunkContext.GetFragmentView<FEvsMoveFragment>();
		const TConstArrayView<FEvsUnitFragment> UnitList = ChunkContext.GetFragmentView<FEvsUnitFragment>();
		const TConstArrayView<FEvsHealthFragment> HealthList = ChunkContext.GetFragmentView<FEvsHealthFragment>();
		const TConstArrayView<FEvsTraitFragment> TraitList = ChunkContext.GetFragmentView<FEvsTraitFragment>();
		const TConstArrayView<FEvsAttackStateFragment> AttackList = ChunkContext.GetFragmentView<FEvsAttackStateFragment>();
		for (FMassExecutionContext::FEntityIterator It = ChunkContext.CreateEntityIterator(); It; ++It)
		{
			if (HealthList[It].Hp <= 0.f)
			{
				continue;	// このフレームに倒れた人物は描かない
			}
			if (!TraitList[It].bRevealed)
			{
				continue;	// まだ隠れている人物（サンドマン・サンドワーム）は描かない
			}
			if (AttackList[It].MistUntil > Now)
			{
				continue;	// 霧になっている人物（倒せない人物が体力 0 になったあと。DEC-365）は描かない
			}
			if (Units->HasTypeVisual(UnitList[It].TypeIndex))
			{
				TypedSamples.FindOrAdd(UnitList[It].TypeIndex).Add({ Transforms[It].GetTransform(), static_cast<float>(Moves[It].Velocity.Size2D()), UnitList[It].UnitId, AttackList[It].LastAttackTime, AttackList[It].LastHurtTime, AttackList[It].BeamStartTime });
				continue;
			}
			const bool bFocused = Focused.Num() > 0 && UnitList[It].Team == EEvsTeam::Enemy && Focused.Contains(ChunkContext.GetEntity(It));
			(UnitList[It].Team == EEvsTeam::Ally ? AllySamples : EnemySamples).Add(
				{ Transforms[It].GetTransform(), static_cast<float>(Moves[It].Velocity.Size2D()), UnitList[It].UnitId, AttackList[It].LastMeleeTime, AttackList[It].MeleeCount, bFocused });
		}
	});
	Units->UpdateVisuals(AllySamples, EnemySamples, TypedSamples);
}

// ---------------- 被害の計算 ----------------

float EvsCombat::ComputeDamage(const FDamageInput& In, float Roll)
{
	if (In.Attack <= 0.f || In.PowerScale <= 0.f || In.TakenScale <= 0.f)
	{
		return 0.f;
	}
	const float Defense = FMath::Max(0.f, In.Defense);
	const float Variance = FMath::Lerp(VarianceMin, VarianceMax, FMath::Clamp(Roll, 0.f, 1.f));
	float Raw = In.Attack * DefenseScale / (DefenseScale + Defense) * In.PowerScale * In.TakenScale * Variance;
	// 四捨五入の整数化は 10 億あまりを超えると桁あふれして負になり、「最低 1」に化ける。
	// 演算上の上限として、その手前で止める（ゲーム設計上の被害の最大値ではない。Evs.Mass.Combat.Acceptance.DamageTable）。
	constexpr float MaxRawDamage = 1.0e9f;
	if (Raw > MaxRawDamage)
	{
		Raw = MaxRawDamage;
	}
	return FMath::Max(1.f, static_cast<float>(FMath::RoundToInt(Raw)));
}
