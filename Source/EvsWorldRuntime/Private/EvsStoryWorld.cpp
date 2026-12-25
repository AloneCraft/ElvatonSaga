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

	// 同じ印の物を全部、出す（見せて当たりを付ける）か隠す。見つけた数を返す。
	int32 SetAllGeneratedShown(UWorld* World, const FString& SemanticId, bool bShown)
	{
		int32 Count = 0;
		for (TActorIterator<AEvsGeneratedActor> It(World); It; ++It)
		{
			if (It->SemanticId == SemanticId)
			{
				It->SetActorHiddenInGame(!bShown);
				It->SetActorEnableCollision(bShown);
				++Count;
			}
		}
		return Count;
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

bool EvsStoryWorld::SetMountainBroken(UWorld* World, const FString& Id, bool bBroken)
{
	UEvsGroundSubsystem* Ground = World ? World->GetSubsystem<UEvsGroundSubsystem>() : nullptr;
	if (!Ground || !Ground->SetMountainBroken(Id, bBroken))
	{
		return false;
	}
	const int32 Before = SetAllGeneratedShown(World, Id + TEXT("/mountain_before"), !bBroken);
	const int32 After = SetAllGeneratedShown(World, Id + TEXT("/mountain_after"), bBroken);
	if (Before == 0 || After == 0)
	{
		UE_LOG(LogTemp, Display, TEXT("塞ぐ山 %s の部品がそろっていません（崩れる前 %d・後 %d）。通れる・通れないだけを切り替えます"), *Id, Before, After);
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
