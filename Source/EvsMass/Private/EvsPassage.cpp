#include "EvsPassage.h"
#include "MassEntitySubsystem.h"
#include "MassEntityManager.h"
#include "MassExecutionContext.h"
#include "MassExecutor.h"
#include "MassProcessingContext.h"
#include "Mass/EntityFragments.h"
#include "NavigationSystem.h"
#include "NavigationData.h"
#include "Engine/World.h"

DEFINE_LOG_CATEGORY_STATIC(LogEvsPassage, Log, All);

namespace EvsPassageImpl
{
	FMassEntityManager* EntityManagerOf(const UWorld* World)
	{
		UMassEntitySubsystem* EntitySubsystem = World ? World->GetSubsystem<UMassEntitySubsystem>() : nullptr;
		return EntitySubsystem ? &EntitySubsystem->GetMutableEntityManager() : nullptr;
	}
}

// ---- 経路をたどる ----

UEvsPathFollowProcessor::UEvsPathFollowProcessor()
	: EntityQuery(*this)
{
	bAutoRegisterWithProcessingPhases = false;	// UEvsPathSubsystem::Step が呼ぶ
	ExecutionFlags = static_cast<uint8>(EProcessorExecutionFlags::AllNetModes);
}

void UEvsPathFollowProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FEvsPathFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FEvsPassageStatsFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddTagRequirement<FEvsWalkerTag>(EMassFragmentPresence::All);
	EntityQuery.AddSubsystemRequirement<UEvsPathSubsystem>(EMassFragmentAccess::ReadOnly);
}

void UEvsPathFollowProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	EntityQuery.ForEachEntityChunk(Context, [](FMassExecutionContext& Chunk)
	{
		const UEvsPathSubsystem* Paths = Chunk.GetSubsystem<UEvsPathSubsystem>();
		if (!Paths)
		{
			return;
		}
		const FEvsWalkerSettings& S = Paths->Settings;
		const float Dt = Paths->StepDt;
		const TConstArrayView<FTransformFragment> Transforms = Chunk.GetFragmentView<FTransformFragment>();
		const TArrayView<FEvsPathFragment> PathList = Chunk.GetMutableFragmentView<FEvsPathFragment>();
		const TArrayView<FEvsPassageStatsFragment> StatList = Chunk.GetMutableFragmentView<FEvsPassageStatsFragment>();
		for (FMassExecutionContext::FEntityIterator It = Chunk.CreateEntityIterator(); It; ++It)
		{
			FEvsPathFragment& Path = PathList[It];
			const FVector Location = Transforms[It].GetTransform().GetLocation();
			FVector Desired = FVector::ZeroVector;
			if (!Path.bArrived && Path.PathIndex >= 0 && Path.PathIndex < Paths->NumPaths())
			{
				const TArray<FVector>& Points = Paths->GetPath(Path.PathIndex);
				// 近い点は飛ばして次へ進む（最後の点だけは厳しく見る）。
				while (Path.NextPoint < Points.Num())
				{
					const bool bLast = Path.NextPoint == Points.Num() - 1;
					// 着いたとみなすのは、水平に近く、高さの差も 1.5m 以内のとき（橋の上の点の真下の地面で「着いた」として進み、
					// 橋の下を通って川の手前で止まる人がいた）。
					if (FVector::Dist2D(Location, Points[Path.NextPoint]) > (bLast ? S.FinalReachCm : S.ReachCm) || FMath::Abs(Location.Z - Points[Path.NextPoint].Z) > 150.0)
					{
						break;
					}
					if (bLast)
					{
						Path.bArrived = true;
						StatList[It].ArrivalSec = Paths->GetTime();
						break;
					}
					// 45 度より急に曲がる角の点は、角を回り込む側（次の区間の線の外側）へ出るまで飛ばさない。角の手前の内側で飛ばすと、
					// 次の点への直線が角の向こうの縁にかかり、縁に沿って滑る足が縁の上の 1 点でつりあって止まる（U17：人物 72 が毎回同じ点で 46 秒止まった）。
					if (Path.NextPoint >= 1)
					{
						const FVector P = Points[Path.NextPoint];
						const FVector In = ((P - Points[Path.NextPoint - 1]) * FVector(1.0, 1.0, 0.0)).GetSafeNormal();
						const FVector Out = ((Points[Path.NextPoint + 1] - P) * FVector(1.0, 1.0, 0.0)).GetSafeNormal();
						if (!In.IsNearlyZero() && !Out.IsNearlyZero() && FVector::DotProduct(In, Out) < UE_DOUBLE_HALF_SQRT_2)
						{
							const double Turn = In.X * Out.Y - In.Y * Out.X;				// 左へ曲がると正
							const FVector Rel = Location - P;
							const double Side = Out.X * Rel.Y - Out.Y * Rel.X;				// 次の区間の線より左にいると正
							if (FMath::Sign(Turn) * Side > S.CornerSideCm)
							{
								break;	// まだ角の内側：角の点へ向かい続ける
							}
						}
					}
					++Path.NextPoint;
				}
				if (!Path.bArrived && Path.NextPoint < Points.Num())
				{
					const FVector ToTarget = (Points[Path.NextPoint] - Location) * FVector(1.0, 1.0, 0.0);
					const double Dist = ToTarget.Size();
					const bool bLast = Path.NextPoint == Points.Num() - 1;
					// 最後の点の近くでは速さを落とす（行き過ぎて回り続けないように）。
					const double Speed = bLast ? FMath::Min<double>(S.MaxSpeedCm, Dist * 2.0) : S.MaxSpeedCm;
					Desired = ToTarget.GetSafeNormal() * Speed;
				}
			}
			// 近くの人から離れる（体が重ならないように。着いた人も場所を取る）。
			const FIntPoint Home = UEvsPathSubsystem::FNeighborGrid::Cell(Location);
			FVector Push = FVector::ZeroVector;
			const double Keep = S.RadiusCm * 2.0 + 10.0;
			for (int32 DY = -1; DY <= 1; ++DY)
			{
				for (int32 DX = -1; DX <= 1; ++DX)
				{
					const TArray<int32>* Cell = Paths->Grid.Cells.Find(Home + FIntPoint(DX, DY));
					if (!Cell)
					{
						continue;
					}
					for (const int32 Other : *Cell)
					{
						const FVector Away = (Location - Paths->Grid.Locations[Other]) * FVector(1.0, 1.0, 0.0);
						const double D = Away.Size();
						if (D > 1.0 && D < Keep)
						{
							Push += Away / D * ((Keep - D) / Keep);
						}
					}
				}
			}
			if (!Push.IsNearlyZero())
			{
				Desired += Push * S.MaxSpeedCm * (Path.bArrived ? 0.5 : 1.0);
				Desired = Desired.GetClampedToMaxSize(S.MaxSpeedCm);
			}
			// 加速度の上限で速度を変える。
			const FVector Change = (Desired - Path.Velocity).GetClampedToMaxSize(S.AccelCm * Dt);
			Path.Velocity += Change;
		}
	});
}

// ---- 動かして面に合わせる ----

UEvsGroundSnapProcessor::UEvsGroundSnapProcessor()
	: EntityQuery(*this)
{
	bAutoRegisterWithProcessingPhases = false;
	bRequiresGameThreadExecution = true;	// ナビメッシュへ問い合わせるため
	ExecutionFlags = static_cast<uint8>(EProcessorExecutionFlags::AllNetModes);
}

void UEvsGroundSnapProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FEvsPathFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FEvsPassageStatsFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddTagRequirement<FEvsWalkerTag>(EMassFragmentPresence::All);
	EntityQuery.AddSubsystemRequirement<UEvsPathSubsystem>(EMassFragmentAccess::ReadOnly);
}

void UEvsGroundSnapProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	check(IsInGameThread());
	UWorld* World = EntityManager.GetWorld();
	UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	const ANavigationData* NavData = Nav ? Nav->GetDefaultNavDataInstance() : nullptr;
	EntityQuery.ForEachEntityChunk(Context, [Nav, NavData](FMassExecutionContext& Chunk)
	{
		const UEvsPathSubsystem* Paths = Chunk.GetSubsystem<UEvsPathSubsystem>();
		const float Dt = Paths ? Paths->StepDt : 0.f;
		const TArrayView<FTransformFragment> Transforms = Chunk.GetMutableFragmentView<FTransformFragment>();
		const TArrayView<FEvsPathFragment> PathList = Chunk.GetMutableFragmentView<FEvsPathFragment>();
		const TArrayView<FEvsPassageStatsFragment> StatList = Chunk.GetMutableFragmentView<FEvsPassageStatsFragment>();
		for (FMassExecutionContext::FEntityIterator It = Chunk.CreateEntityIterator(); It; ++It)
		{
			FTransform& Transform = Transforms[It].GetMutableTransform();
			FEvsPathFragment& Path = PathList[It];
			const FVector From = Transform.GetLocation();
			FVector To = From + Path.Velocity * Dt;
			if (!NavData || !Nav || Path.Velocity.IsNearlyZero())
			{
				continue;
			}
			// 行き先を、近くのナビメッシュの面へ寄せる（縁に当たると縁に沿って滑る。壁・水際は越えない）。
			// 寄せる範囲は横 40cm：壁の両側の面は 1.1m（半径 0.4 + 壁 0.3 + 半径 0.4）離れていて、1 歩は最大 0.45m なので、向こう側へは寄らない。
			// （最初は縁で止めて速度を半分にしていたが、縁の上に立った人が毎歩すぐ当たり、動けなくなった。）
			FNavLocation Projected;
			const bool bProj = Nav->ProjectPointToNavigation(To, Projected, FVector(40.0, 40.0, 200.0));
			if (bProj)
			{
				// 横に 30cm を超えて寄せられるときは、壁の向こうの面へ飛び移らないよう、動かずに留まる（押し合いで 1 歩が大きくなったとき、
				// 升目の切り捨てで細くなった壁の隙間を越えて屋内へ入り、出られなくなる人がいた）。
				if (FVector::Dist2D(Projected.Location, To) > 30.0)
				{
					Path.Velocity *= 0.5;
					continue;
				}
				To = Projected.Location;
				Transform.SetLocation(To);
				if (!Path.Velocity.IsNearlyZero())
				{
					Transform.SetRotation(Path.Velocity.ToOrientationQuat());
				}
			}
			else
			{
				++StatList[It].SnapMisses;	// 面が見つからない：前の位置のまま
				Path.Velocity = FVector::ZeroVector;
			}
		}
	});
}

// ---- 集計 ----

UEvsPassageStatsProcessor::UEvsPassageStatsProcessor()
	: EntityQuery(*this)
{
	bAutoRegisterWithProcessingPhases = false;
	ExecutionFlags = static_cast<uint8>(EProcessorExecutionFlags::AllNetModes);
}

void UEvsPassageStatsProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FEvsPathFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FEvsPassageStatsFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddTagRequirement<FEvsWalkerTag>(EMassFragmentPresence::All);
	EntityQuery.AddSubsystemRequirement<UEvsPathSubsystem>(EMassFragmentAccess::ReadOnly);
}

void UEvsPassageStatsProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	EntityQuery.ForEachEntityChunk(Context, [](FMassExecutionContext& Chunk)
	{
		const UEvsPathSubsystem* Paths = Chunk.GetSubsystem<UEvsPathSubsystem>();
		const float Dt = Paths ? Paths->StepDt : 0.f;
		const float StillSpeed = Paths ? Paths->Settings.StillSpeedCm : 20.f;
		const TConstArrayView<FTransformFragment> Transforms = Chunk.GetFragmentView<FTransformFragment>();
		const TConstArrayView<FEvsPathFragment> PathList = Chunk.GetFragmentView<FEvsPathFragment>();
		const TArrayView<FEvsPassageStatsFragment> StatList = Chunk.GetMutableFragmentView<FEvsPassageStatsFragment>();
		for (FMassExecutionContext::FEntityIterator It = Chunk.CreateEntityIterator(); It; ++It)
		{
			FEvsPassageStatsFragment& Stats = StatList[It];
			const FVector Location = Transforms[It].GetTransform().GetLocation();
			const double Moved = FVector::Dist2D(Location, Stats.LastLocation);
			Stats.DistanceCm += Moved;
			Stats.LastLocation = Location;
			if (PathList[It].bArrived || Dt <= 0.f)
			{
				Stats.StillSec = 0.f;	// 着いた後は数えない（PAS-2）
				continue;
			}
			if (Moved / Dt < StillSpeed)
			{
				Stats.StillSec += Dt;
				if (Stats.StillSec > Stats.LongestStillSec)
				{
					Stats.LongestStillSec = Stats.StillSec;
					Stats.LongestStillAt = Location;
				}
			}
			else
			{
				Stats.StillSec = 0.f;
			}
		}
	});
}

// ---- 経路と人物の預かり ----

int32 UEvsPathSubsystem::AddPath(TArray<FVector>&& PointsCm)
{
	return Paths.Add(MoveTemp(PointsCm));
}

bool UEvsPathSubsystem::EnsureReady()
{
	FMassEntityManager* EntityManager = EvsPassageImpl::EntityManagerOf(GetWorld());
	if (!EntityManager)
	{
		UE_LOG(LogEvsPassage, Error, TEXT("通行検査の人物を作れません：MassEntity のサブシステムがありません"));
		return false;
	}
	if (!Archetype.IsValid())
	{
		const UScriptStruct* Types[] = {
			FTransformFragment::StaticStruct(),
			FEvsPersonIdFragment::StaticStruct(),
			FEvsPathFragment::StaticStruct(),
			FEvsPassageStatsFragment::StaticStruct(),
			FEvsWalkerTag::StaticStruct(),
		};
		Archetype = EntityManager->CreateArchetype(MakeArrayView(Types));
	}
	if (!FollowProcessor)
	{
		const TSharedRef<FMassEntityManager> Shared = EntityManager->AsShared();
		FollowProcessor = NewObject<UEvsPathFollowProcessor>(this);
		SnapProcessor = NewObject<UEvsGroundSnapProcessor>(this);
		StatsProcessor = NewObject<UEvsPassageStatsProcessor>(this);
		FollowProcessor->CallInitialize(this, Shared);
		SnapProcessor->CallInitialize(this, Shared);
		StatsProcessor->CallInitialize(this, Shared);
	}
	return true;
}

bool UEvsPathSubsystem::SpawnWalker(int32 PersonId, int32 PathIndex)
{
	if (!Paths.IsValidIndex(PathIndex) || Paths[PathIndex].Num() == 0 || !EnsureReady())
	{
		return false;
	}
	FMassEntityManager& EntityManager = *EvsPassageImpl::EntityManagerOf(GetWorld());
	const FMassEntityHandle Entity = EntityManager.CreateEntity(Archetype);
	const FVector Start = Paths[PathIndex][0];
	EntityManager.GetFragmentDataChecked<FTransformFragment>(Entity).GetMutableTransform().SetLocation(Start);
	EntityManager.GetFragmentDataChecked<FEvsPersonIdFragment>(Entity).PersonId = PersonId;
	FEvsPathFragment& Path = EntityManager.GetFragmentDataChecked<FEvsPathFragment>(Entity);
	Path.PathIndex = PathIndex;
	Path.NextPoint = Paths[PathIndex].Num() > 1 ? 1 : 0;
	EntityManager.GetFragmentDataChecked<FEvsPassageStatsFragment>(Entity).LastLocation = Start;
	Walkers.Add(Entity);
	return true;
}

bool UEvsPathSubsystem::ReplacePath(int32 PersonId, TArray<FVector>&& PointsCm)
{
	FMassEntityManager* EntityManager = EvsPassageImpl::EntityManagerOf(GetWorld());
	if (!EntityManager || PointsCm.Num() < 2 || EntityManager->IsProcessing())
	{
		return false;
	}
	for (const FMassEntityHandle& Entity : Walkers)
	{
		if (EntityManager->IsEntityValid(Entity) && EntityManager->GetFragmentDataChecked<FEvsPersonIdFragment>(Entity).PersonId == PersonId)
		{
			FEvsPathFragment& Path = EntityManager->GetFragmentDataChecked<FEvsPathFragment>(Entity);
			Path.PathIndex = Paths.Add(MoveTemp(PointsCm));
			Path.NextPoint = 1;
			return true;
		}
	}
	return false;
}

void UEvsPathSubsystem::Step(float Dt)
{
	FMassEntityManager* EntityManager = EvsPassageImpl::EntityManagerOf(GetWorld());
	if (!EntityManager || Walkers.Num() == 0 || !EnsureReady())
	{
		return;
	}
	StepDt = Dt;
	// 近くの人を探す升目を作る。
	Grid.Cells.Reset();
	Grid.Locations.Reset(Walkers.Num());
	for (const FMassEntityHandle& Entity : Walkers)
	{
		const FVector L = EntityManager->GetFragmentDataChecked<FTransformFragment>(Entity).GetTransform().GetLocation();
		Grid.Cells.FindOrAdd(FNeighborGrid::Cell(L)).Add(Grid.Locations.Add(L));
	}
	const TSharedRef<FMassEntityManager> Shared = EntityManager->AsShared();
	for (UMassProcessor* Processor : TArray<UMassProcessor*>{ FollowProcessor, SnapProcessor, StatsProcessor })
	{
		UE::Mass::FProcessingContext ProcessingContext(Shared, Dt);
		UE::Mass::Executor::Run(*Processor, ProcessingContext);
	}
	TimeSec += Dt;
}

TArray<FEvsWalkerState> UEvsPathSubsystem::GetWalkers() const
{
	TArray<FEvsWalkerState> Out;
	FMassEntityManager* EntityManager = EvsPassageImpl::EntityManagerOf(GetWorld());
	if (!EntityManager)
	{
		return Out;
	}
	for (const FMassEntityHandle& Entity : Walkers)
	{
		if (!EntityManager->IsEntityValid(Entity))
		{
			continue;
		}
		FEvsWalkerState State;
		State.PersonId = EntityManager->GetFragmentDataChecked<FEvsPersonIdFragment>(Entity).PersonId;
		const FEvsPathFragment& Path = EntityManager->GetFragmentDataChecked<FEvsPathFragment>(Entity);
		const FEvsPassageStatsFragment& Stats = EntityManager->GetFragmentDataChecked<FEvsPassageStatsFragment>(Entity);
		State.PathIndex = Path.PathIndex;
		State.bArrived = Path.bArrived;
		State.Location = EntityManager->GetFragmentDataChecked<FTransformFragment>(Entity).GetTransform().GetLocation();
		State.ArrivalSec = Stats.ArrivalSec;
		State.LongestStillSec = Stats.LongestStillSec;
		State.LongestStillAt = Stats.LongestStillAt;
		State.DistanceCm = Stats.DistanceCm;
		State.SnapMisses = Stats.SnapMisses;
		State.NextPoint = Path.NextPoint;
		State.Velocity = Path.Velocity;
		Out.Add(State);
	}
	return Out;
}

void UEvsPathSubsystem::Clear()
{
	if (FMassEntityManager* EntityManager = Walkers.Num() > 0 ? EvsPassageImpl::EntityManagerOf(GetWorld()) : nullptr)
	{
		for (const FMassEntityHandle& Entity : Walkers)
		{
			if (EntityManager->IsEntityValid(Entity))
			{
				EntityManager->DestroyEntity(Entity);
			}
		}
	}
	Walkers.Reset();
	Paths.Reset();
	Grid = FNeighborGrid();
	TimeSec = 0.f;
}

void UEvsPathSubsystem::Deinitialize()
{
	// 世界を片付けるときは、MassEntity のサブシステムが先に片付いていることがあるので、Entity には触らず一覧だけを空にする（Entity は世界と一緒に消える）。
	Walkers.Reset();
	Paths.Reset();
	Grid = FNeighborGrid();
	Super::Deinitialize();
}
