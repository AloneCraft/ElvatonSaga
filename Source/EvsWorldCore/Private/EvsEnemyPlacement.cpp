#include "EvsEnemyPlacement.h"
#include "Dom/JsonObject.h"
#include "Misc/Crc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

const FEvsEnemyTier* FEvsEnemyPlacementRules::FindTier(int32 Tier) const
{
	return Tiers.FindByPredicate([Tier](const FEvsEnemyTier& T) { return T.Tier == Tier; });
}

FString EvsEnemyPlacement::DefaultRulesPath()
{
	return FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("GameData") / TEXT("world_enemy_plan.json"));
}

bool EvsEnemyPlacement::ReadRules(const FString& Path, FEvsEnemyPlacementRules& OutRules, FString& OutError)
{
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *Path))
	{
		OutError = FString::Printf(TEXT("敵の置き方の表を読めません: %s"), *Path);
		return false;
	}
	return ParseRules(Text, OutRules, OutError);
}

namespace
{
	void EvsEnemyReadStrings(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Field, TArray<FString>& Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (Obj->TryGetArrayField(Field, Values))
		{
			for (const TSharedPtr<FJsonValue>& V : *Values)
			{
				Out.Add(V->AsString());
			}
		}
	}
}

bool EvsEnemyPlacement::ParseRules(const FString& JsonText, FEvsEnemyPlacementRules& OutRules, FString& OutError)
{
	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonText);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		OutError = TEXT("敵の置き方の表が JSON として読めません");
		return false;
	}
	FEvsEnemyPlacementRules Rules;
	const TArray<TSharedPtr<FJsonValue>>* TierValues = nullptr;
	if (!Root->TryGetArrayField(TEXT("tiers"), TierValues) || TierValues->Num() == 0)
	{
		OutError = TEXT("敵の置き方の表に tiers がありません");
		return false;
	}
	for (const TSharedPtr<FJsonValue>& V : *TierValues)
	{
		const TSharedPtr<FJsonObject> Obj = V->AsObject();
		if (!Obj.IsValid()) { continue; }
		FEvsEnemyTier Tier;
		Tier.Tier = static_cast<int32>(Obj->GetNumberField(TEXT("tier")));
		EvsEnemyReadStrings(Obj, TEXT("types"), Tier.Types);
		EvsEnemyReadStrings(Obj, TEXT("coastTypes"), Tier.CoastTypes);
		double N = 0.0;
		if (Obj->TryGetNumberField(TEXT("minCount"), N)) { Tier.MinCount = static_cast<int32>(N); }
		if (Obj->TryGetNumberField(TEXT("maxCount"), N)) { Tier.MaxCount = static_cast<int32>(N); }
		if (Obj->TryGetNumberField(TEXT("spreadM"), N)) { Tier.SpreadM = N; }
		if (Tier.MinCount < 1 || Tier.MaxCount < Tier.MinCount)
		{
			OutError = FString::Printf(TEXT("段 %d の数の範囲が正しくありません（%d〜%d）"), Tier.Tier, Tier.MinCount, Tier.MaxCount);
			return false;
		}
		if (Rules.FindTier(Tier.Tier) != nullptr)
		{
			OutError = FString::Printf(TEXT("段 %d が 2 度書かれています"), Tier.Tier);
			return false;
		}
		Rules.Tiers.Add(MoveTemp(Tier));
	}
	const TSharedPtr<FJsonObject>* Towns = nullptr;
	if (Root->TryGetObjectField(TEXT("townTiers"), Towns))
	{
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : (*Towns)->Values)
		{
			const int32 Tier = static_cast<int32>(Pair.Value->AsNumber());
			if (Rules.FindTier(Tier) == nullptr)
			{
				OutError = FString::Printf(TEXT("町「%s」の段 %d が tiers にありません"), *Pair.Key, Tier);
				return false;
			}
			Rules.TownTiers.Add(Pair.Key, Tier);
		}
	}
	TArray<FString> Coast;
	EvsEnemyReadStrings(Root, TEXT("coastTowns"), Coast);
	Rules.CoastTowns.Append(Coast);
	double N = 0.0;
	if (Root->TryGetNumberField(TEXT("townClearanceM"), N)) { Rules.TownClearanceM = N; }
	if (Root->TryGetNumberField(TEXT("loneTownDistanceM"), N)) { Rules.LoneTownDistanceM = N; }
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

namespace
{
	// 折れ線の長さの割合 T（0〜1）の点。
	FVector2D EvsEnemyPointAlong(const TArray<FVector2D>& Points, double T)
	{
		double Total = 0.0;
		for (int32 I = 1; I < Points.Num(); ++I) { Total += FVector2D::Distance(Points[I - 1], Points[I]); }
		double Want = Total * T;
		for (int32 I = 1; I < Points.Num(); ++I)
		{
			const double Len = FVector2D::Distance(Points[I - 1], Points[I]);
			if (Want <= Len && Len > 0.0)
			{
				return FMath::Lerp(Points[I - 1], Points[I], Want / Len);
			}
			Want -= Len;
		}
		return Points.Last();
	}

	const FEvsTownDef* EvsEnemyFindTown(const FEvsWorldDoc& Doc, const FString& Id)
	{
		return Doc.Towns.FindByPredicate([&Id](const FEvsTownDef& T) { return T.Id == Id; });
	}

	// 町から歩いて行けるかを確かめる点（計画の広場の中心。無ければ町の中心）。
	FVector2D EvsEnemyTownAnchor(const FEvsWalkGrid& Grid, const FEvsTownDef& Town)
	{
		const FVector2D* Plaza = Grid.PlazaCenters.Find(Town.Id);
		return Plaza ? *Plaza : Town.Center;
	}

	// どの町の円からも Clearance 以上離れているか。
	bool EvsEnemyClearOfTowns(const FEvsWorldDoc& Doc, const FVector2D& P, double ClearanceM)
	{
		for (const FEvsTownDef& Town : Doc.Towns)
		{
			if (FVector2D::Distance(P, Town.Center) < Town.RadiusM + ClearanceM) { return false; }
		}
		return true;
	}

	// 種類と数を、場所の鍵から決める（くじを使わない）。
	bool EvsEnemyPick(const FEvsEnemyTier& Tier, bool bCoast, const FString& Key, FString& OutType, int32& OutCount)
	{
		TArray<FString> Pool = Tier.Types;
		if (bCoast) { Pool.Append(Tier.CoastTypes); }
		if (Pool.Num() == 0) { return false; }
		const uint32 Hash = FCrc::StrCrc32(*Key);
		OutType = Pool[Hash % static_cast<uint32>(Pool.Num())];
		OutCount = Tier.MinCount + static_cast<int32>((Hash / 7u) % static_cast<uint32>(Tier.MaxCount - Tier.MinCount + 1));
		return true;
	}
}

FVector2D EvsEnemyPlacement::PointAlong(const TArray<FVector2D>& Points, double T) { return EvsEnemyPointAlong(Points, T); }
bool EvsEnemyPlacement::ClearOfTowns(const FEvsWorldDoc& Doc, const FVector2D& P, double ClearanceM) { return EvsEnemyClearOfTowns(Doc, P, ClearanceM); }
FVector2D EvsEnemyPlacement::TownAnchor(const FEvsWalkGrid& Grid, const FEvsTownDef& Town) { return EvsEnemyTownAnchor(Grid, Town); }

FEvsEnemyPlacementResult EvsEnemyPlacement::Place(const FEvsWorldDoc& Doc, const FEvsGenPlan& Plan, const FEvsWalkGrid& Grid, const FEvsEnemyPlacementRules& Rules)
{
	FEvsEnemyPlacementResult Result;
	auto Skip = [&Result](const FString& Where, const FString& Reason) { Result.Skipped.Add({ Where, Reason }); };

	// 置く点を試す。歩ける升目へ寄せ、町から離れていて、町から歩いて行ける所だけを通す。
	auto TryPlace = [&](const FString& Where, const FString& Key, const FEvsTownDef& Town, const FVector2D& Want, bool bCoast)
	{
		const int32* TierNo = Rules.TownTiers.Find(Town.Name);
		if (TierNo == nullptr) { Skip(Where, FString::Printf(TEXT("町「%s」の段が表にありません"), *Town.Name)); return; }
		const FEvsEnemyTier* Tier = Rules.FindTier(*TierNo);
		FString Type;
		int32 Count = 0;
		if (Tier == nullptr || !EvsEnemyPick(*Tier, bCoast, Key, Type, Count)) { Skip(Where, FString::Printf(TEXT("段 %d に敵がありません"), *TierNo)); return; }
		FVector2D At;
		if (!Grid.FindNearestWalkable(Want, Rules.SnapRadiusCells, At)) { Skip(Where, TEXT("近くに歩ける所がありません")); return; }
		if (!EvsEnemyClearOfTowns(Doc, At, Rules.TownClearanceM)) { Skip(Where, TEXT("町に近すぎます")); return; }
		if (!Grid.Reachable(At, EvsEnemyTownAnchor(Grid, Town))) { Skip(Where, FString::Printf(TEXT("町「%s」から歩いて行けません"), *Town.Name)); return; }
		FEvsWorldEnemyGroup Group;
		Group.UnitType = Type;
		Group.Count = Count;
		Group.Center = At;
		Group.SpreadM = Tier->SpreadM;
		Result.Groups.Add(Group);
	};

	TSet<FString> TownsWithRoad;
	TArray<const FEvsGenStrip*> Roads;
	for (const FEvsGenStrip& Strip : Plan.Highways) { Roads.Add(&Strip); }
	Roads.Sort([](const FEvsGenStrip& A, const FEvsGenStrip& B) { return A.OwnerId < B.OwnerId; });
	for (const FEvsGenStrip* Strip : Roads)
	{
		const FEvsConnectionDef* Conn = Doc.Roads.Connections.FindByPredicate([Strip](const FEvsConnectionDef& C) { return C.Id == Strip->OwnerId; });
		const FEvsTownDef* From = Conn ? EvsEnemyFindTown(Doc, Conn->FromTown) : nullptr;
		const FEvsTownDef* To = Conn ? (Conn->HasToPoint ? From : EvsEnemyFindTown(Doc, Conn->ToTown)) : nullptr;	// 点で終わる道（DEC-465）は、出発の町の段で置く
		if (From == nullptr || To == nullptr || Strip->PointsM.Num() < 2) { Skip(Strip->OwnerId, TEXT("街道の両端の町が見つかりません")); continue; }
		TownsWithRoad.Add(From->Id);
		TownsWithRoad.Add(To->Id);
		const bool bCoast = Rules.CoastTowns.Contains(From->Name) || Rules.CoastTowns.Contains(To->Name);
		for (int32 I = 0; I < Rules.RoadFractions.Num(); ++I)
		{
			const double T = Rules.RoadFractions[I];
			const FVector2D Want = EvsEnemyPointAlong(Strip->PointsM, T);
			// 近い方の町（道のりの割合で決める）。
			const FEvsTownDef& Near = T <= 0.5 ? *From : *To;
			TryPlace(FString::Printf(TEXT("%s#%d"), *Strip->OwnerId, I), FString::Printf(TEXT("%s#%d"), *Strip->OwnerId, I), Near, Want, bCoast);
		}
	}

	// 街道の無い町。町の中心から世界の中心（原点）の向きへ、円の縁から LoneTownDistanceM の所。
	TArray<const FEvsTownDef*> Lone;
	for (const FEvsTownDef& Town : Doc.Towns)
	{
		if (!TownsWithRoad.Contains(Town.Id)) { Lone.Add(&Town); }
	}
	Lone.Sort([](const FEvsTownDef& A, const FEvsTownDef& B) { return A.Id < B.Id; });
	for (const FEvsTownDef* Town : Lone)
	{
		if (!Rules.TownTiers.Contains(Town->Name)) { continue; }	// 段の無い町（物語の場所など）は置かない
		FVector2D Dir = -Town->Center.GetSafeNormal();
		if (Dir.IsNearlyZero()) { Dir = FVector2D(1.0, 0.0); }
		const FVector2D Want = Town->Center + Dir * (Town->RadiusM + Rules.LoneTownDistanceM);
		TryPlace(Town->Id, Town->Id, *Town, Want, Rules.CoastTowns.Contains(Town->Name));
	}
	return Result;
}
