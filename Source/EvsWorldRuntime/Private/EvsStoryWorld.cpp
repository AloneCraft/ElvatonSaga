#include "EvsStoryWorld.h"
#include "EvsGroundSubsystem.h"
#include "EvsWorldGen.h"
#include "Components/DynamicMeshComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"

namespace
{
	AEvsGeneratedActor* FindGenerated(UWorld* World, const FString& SemanticId)
	{
		for (TActorIterator<AEvsGeneratedActor> It(World); It; ++It)
		{
			if (It->SemanticId == SemanticId)
			{
				return *It;
			}
		}
		return nullptr;
	}

	// 同じ SemanticId の生成物を全部、見せて当たりを戻すか、隠して当たりを切る。
	void ShowGenerated(UWorld* World, const FString& SemanticId, bool bShow)
	{
		for (TActorIterator<AEvsGeneratedActor> It(World); It; ++It)
		{
			if (It->SemanticId == SemanticId)
			{
				It->SetActorHiddenInGame(!bShow);
				It->SetActorEnableCollision(bShow);
			}
		}
	}
}

void EvsStoryWorld::CollectFromPlan(const FEvsGenPlan& Plan, TArray<FEvsStoryRiver>& OutRivers, TArray<FEvsStoryBridge>& OutBridges)
{
	OutRivers.Reset();
	OutBridges.Reset();
	TSet<FString> RefillableIds;
	for (const FEvsGenRiver& River : Plan.Rivers)
	{
		if (!River.bRefillable)
		{
			continue;
		}
		FEvsStoryRiver Story;
		Story.RiverId = River.RiverId;
		Story.PointsM = River.PointsM;
		Story.HalfWidthM = River.WidthM * 0.5;
		OutRivers.Add(MoveTemp(Story));
		RefillableIds.Add(River.RiverId);
	}
	for (const FEvsGenBridge& Bridge : Plan.Bridges)
	{
		if (Bridge.RemovableSpanM <= 0.0 && !RefillableIds.Contains(Bridge.RiverId))
		{
			continue;
		}
		FEvsStoryBridge Story;
		Story.BridgeId = Bridge.Id;
		Story.RiverId = Bridge.RiverId;
		Story.StartM = Bridge.StartM;
		Story.EndM = Bridge.EndM;
		Story.WidthM = Bridge.WidthM;
		if (Bridge.RemovableSpanM > 0.0)
		{
			// 真ん中は、橋（橋台を含む）の中央。両端の橋台（4m ずつ）より外へは広げない。
			const FVector2D Center = (Bridge.StartM + Bridge.EndM) * 0.5;
			const FVector2D Dir = (Bridge.EndM - Bridge.StartM).GetSafeNormal();
			const double Half = FMath::Min(Bridge.RemovableSpanM, FMath::Max(0.0, Bridge.LengthM - 2.0 * EvsWorldGen::BridgeAbutmentM)) * 0.5;
			Story.SpanM = Half * 2.0;
			Story.SpanStartM = Center - Dir * Half;
			Story.SpanEndM = Center + Dir * Half;
		}
		OutBridges.Add(MoveTemp(Story));
	}
}

bool EvsStoryWorld::SetBridgeSpanRemoved(UWorld* World, const FString& BridgeId, bool bRemoved)
{
	UEvsGroundSubsystem* Ground = World ? World->GetSubsystem<UEvsGroundSubsystem>() : nullptr;
	if (!Ground || !Ground->SetBridgeSpanRemoved(BridgeId, bRemoved))
	{
		return false;
	}
	// 生成物（無ければ、地面の問い合わせだけが切り替わる）。外すと隠して当たりを切り、戻すと見せて当たりを戻す。
	if (AEvsGeneratedActor* Span = FindGenerated(World, BridgeId + TEXT("/span")))
	{
		Span->SetActorHiddenInGame(bRemoved);
		Span->SetActorEnableCollision(!bRemoved);
	}
	return true;
}

bool EvsStoryWorld::SetRiverRefilled(UWorld* World, const FString& RiverId, bool bRefilled)
{
	UEvsGroundSubsystem* Ground = World ? World->GetSubsystem<UEvsGroundSubsystem>() : nullptr;
	if (!Ground || !Ground->SetRiverRefilled(RiverId, bRefilled))
	{
		return false;
	}
	// 水面は当たりを持たない（人は地面の問い合わせで止める）。見せる・隠すだけ。
	if (AEvsGeneratedActor* Water = FindGenerated(World, RiverId + TEXT("/refill")))
	{
		Water->SetActorHiddenInGame(!bRefilled);
		Water->SetActorEnableCollision(false);
	}
	return true;
}

bool EvsStoryWorld::SetMountainBroken(UWorld* World, const FString& MountainId, bool bBroken)
{
	UEvsGroundSubsystem* Ground = World ? World->GetSubsystem<UEvsGroundSubsystem>() : nullptr;
	if (!Ground || !Ground->SetMountainBroken(MountainId, bBroken))
	{
		return false;
	}
	ShowGenerated(World, MountainId + TEXT("/mountain_before"), !bBroken);
	ShowGenerated(World, MountainId + TEXT("/mountain_after"), bBroken);
	return true;
}
