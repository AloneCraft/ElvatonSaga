#include "EvsChestPlacement.h"
#include "Dom/JsonObject.h"
#include "Misc/Crc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

const FEvsChestTier* FEvsChestPlacementRules::FindTier(int32 Tier) const
{
	return Tiers.FindByPredicate([Tier](const FEvsChestTier& T) { return T.Tier == Tier; });
}

FString EvsChestPlacement::DefaultRulesPath()
{
	return FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("GameData") / TEXT("world_chest_plan.json"));
}

bool EvsChestPlacement::ReadRules(const FString& Path, FEvsChestPlacementRules& OutRules, FString& OutError)
{
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *Path))
	{
		OutError = FString::Printf(TEXT("宝箱の置き方の表を読めません: %s"), *Path);
		return false;
	}
	return ParseRules(Text, OutRules, OutError);
}

bool EvsChestPlacement::ParseRules(const FString& JsonText, FEvsChestPlacementRules& OutRules, FString& OutError)
{
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(JsonText), Root) || !Root.IsValid())
	{
		OutError = TEXT("宝箱の置き方の表が JSON として読めません");
		return false;
	}
	FEvsChestPlacementRules Rules;
	const TArray<TSharedPtr<FJsonValue>>* TierValues = nullptr;
	if (!Root->TryGetArrayField(TEXT("tiers"), TierValues) || TierValues->Num() == 0)
	{
		OutError = TEXT("宝箱の置き方の表に tiers がありません");
		return false;
	}
	for (const TSharedPtr<FJsonValue>& V : *TierValues)
	{
		const TSharedPtr<FJsonObject> Obj = V->AsObject();
		if (!Obj.IsValid()) { continue; }
		FEvsChestTier Tier;
		Tier.Tier = static_cast<int32>(Obj->GetNumberField(TEXT("tier")));
		const TArray<TSharedPtr<FJsonValue>>* ItemValues = nullptr;
		if (Obj->TryGetArrayField(TEXT("items"), ItemValues))
		{
			for (const TSharedPtr<FJsonValue>& IV : *ItemValues)
			{
				const TSharedPtr<FJsonObject> IObj = IV->AsObject();
				if (!IObj.IsValid()) { continue; }
				FEvsChestCandidate C;
				C.Item = IObj->GetStringField(TEXT("item"));
				double N = 0.0;
				if (IObj->TryGetNumberField(TEXT("min"), N)) { C.MinCount = static_cast<int32>(N); }
				if (IObj->TryGetNumberField(TEXT("max"), N)) { C.MaxCount = static_cast<int32>(N); }
				if (C.Item.IsEmpty() || C.MinCount < 1 || C.MaxCount < C.MinCount || C.MaxCount > 99)
				{
					OutError = FString::Printf(TEXT("段 %d の品「%s」の個数の範囲が正しくありません（%d〜%d。1〜99）"), Tier.Tier, *C.Item, C.MinCount, C.MaxCount);
					return false;
				}
				Tier.Items.Add(MoveTemp(C));
			}
		}
		if (Rules.FindTier(Tier.Tier) != nullptr)
		{
			OutError = FString::Printf(TEXT("段 %d が 2 度書かれています"), Tier.Tier);
			return false;
		}
		Rules.Tiers.Add(MoveTemp(Tier));
	}
	bool bFlag = true;
	if (Root->TryGetBoolField(TEXT("townChests"), bFlag)) { Rules.bTownChests = bFlag; }
	double N = 0.0;
	if (Root->TryGetNumberField(TEXT("townDistanceM"), N)) { Rules.TownDistanceM = N; }
	if (Root->TryGetNumberField(TEXT("townClearanceM"), N)) { Rules.TownClearanceM = N; }
	const TArray<TSharedPtr<FJsonValue>>* FractionValues = nullptr;
	if (Root->TryGetArrayField(TEXT("roadFractions"), FractionValues))
	{
		Rules.RoadFractions.Reset();
		for (const TSharedPtr<FJsonValue>& V : *FractionValues)
		{
			const double F = V->AsNumber();
			if (F <= 0.0 || F >= 1.0)
			{
				OutError = FString::Printf(TEXT("roadFractions は 0 と 1 のあいだの数にしてください（%g）"), F);
				return false;
			}
			Rules.RoadFractions.Add(F);
		}
	}
	OutRules = MoveTemp(Rules);
	return true;
}

FEvsChestPlacementResult EvsChestPlacement::Place(const FEvsWorldDoc& Doc, const FEvsGenPlan& Plan, const FEvsWalkGrid& Grid, const FEvsChestPlacementRules& Rules, const TMap<FString, int32>& TownTiers)
{
	FEvsChestPlacementResult Result;
	auto Skip = [&Result](const FString& Where, const FString& Reason) { Result.Skipped.Add({ Where, Reason }); };

	auto TryPlace = [&](const FString& Where, const FEvsTownDef& Town, const FVector2D& Want)
	{
		const int32* TierNo = TownTiers.Find(Town.Name);
		if (TierNo == nullptr) { Skip(Where, FString::Printf(TEXT("町「%s」の段が表にありません"), *Town.Name)); return; }
		const FEvsChestTier* Tier = Rules.FindTier(*TierNo);
		if (Tier == nullptr || Tier->Items.Num() == 0) { Skip(Where, FString::Printf(TEXT("段 %d に宝箱の中身がありません"), *TierNo)); return; }
		FVector2D At;
		if (!Grid.FindNearestWalkable(Want, Rules.SnapRadiusCells, At)) { Skip(Where, TEXT("近くに歩ける所がありません")); return; }
		if (!EvsEnemyPlacement::ClearOfTowns(Doc, At, Rules.TownClearanceM)) { Skip(Where, TEXT("町に近すぎます")); return; }
		if (!Grid.Reachable(At, EvsEnemyPlacement::TownAnchor(Grid, Town))) { Skip(Where, FString::Printf(TEXT("町「%s」から歩いて行けません"), *Town.Name)); return; }
		// 品と個数は場所の鍵から決める。「chest:」を前に付け、敵の群れの選び方と重ならないようにする。
		const uint32 Hash = FCrc::StrCrc32(*(TEXT("chest:") + Where));
		const FEvsChestCandidate& Pick = Tier->Items[Hash % static_cast<uint32>(Tier->Items.Num())];
		FEvsWorldChestItem Line;
		Line.Item = Pick.Item;
		Line.Count = Pick.MinCount + static_cast<int32>((Hash / 7u) % static_cast<uint32>(Pick.MaxCount - Pick.MinCount + 1));
		FEvsWorldChest Chest;
		Chest.Center = At;
		Chest.Items.Add(Line);
		Result.Chests.Add(MoveTemp(Chest));
	};

	auto FindTown = [&Doc](const FString& Id) { return Doc.Towns.FindByPredicate([&Id](const FEvsTownDef& T) { return T.Id == Id; }); };

	TArray<const FEvsGenStrip*> Roads;
	for (const FEvsGenStrip& Strip : Plan.Highways) { Roads.Add(&Strip); }
	Roads.Sort([](const FEvsGenStrip& A, const FEvsGenStrip& B) { return A.OwnerId < B.OwnerId; });
	for (const FEvsGenStrip* Strip : Roads)
	{
		const FEvsConnectionDef* Conn = Doc.Roads.Connections.FindByPredicate([Strip](const FEvsConnectionDef& C) { return C.Id == Strip->OwnerId; });
		const FEvsTownDef* From = Conn ? FindTown(Conn->FromTown) : nullptr;
		const FEvsTownDef* To = Conn ? (Conn->HasToPoint ? From : FindTown(Conn->ToTown)) : nullptr;	// 点で終わる道（DEC-437）は、出発の町の段で置く
		if (From == nullptr || To == nullptr || Strip->PointsM.Num() < 2) { Skip(Strip->OwnerId, TEXT("街道の両端の町が見つかりません")); continue; }
		for (int32 I = 0; I < Rules.RoadFractions.Num(); ++I)
		{
			const double T = Rules.RoadFractions[I];
			TryPlace(FString::Printf(TEXT("%s#%d"), *Strip->OwnerId, I), T <= 0.5 ? *From : *To, EvsEnemyPlacement::PointAlong(Strip->PointsM, T));
		}
	}

	if (Rules.bTownChests)
	{
		TArray<const FEvsTownDef*> Towns;
		for (const FEvsTownDef& Town : Doc.Towns) { Towns.Add(&Town); }
		Towns.Sort([](const FEvsTownDef& A, const FEvsTownDef& B) { return A.Id < B.Id; });
		for (const FEvsTownDef* Town : Towns)
		{
			if (!TownTiers.Contains(Town->Name)) { continue; }	// 段の無い町（物語の場所など）は置かない
			FVector2D Dir = Town->Center.GetSafeNormal();
			if (Dir.IsNearlyZero()) { Dir = FVector2D(1.0, 0.0); }
			TryPlace(Town->Id, *Town, Town->Center + Dir * (Town->RadiusM + Rules.TownDistanceM));
		}
	}
	return Result;
}
