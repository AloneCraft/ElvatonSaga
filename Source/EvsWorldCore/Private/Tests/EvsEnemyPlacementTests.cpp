// 図鑑の敵の群れを街道ぞいへ自動で置く（DEC-286）の試験。小さな世界をコードで作り、外から見える振る舞いだけを確かめる。
#include "Misc/AutomationTest.h"
#include "EvsEnemyPlacement.h"
#include "EvsWalkGrid.h"
#include "EvsWorldDoc.h"
#include "EvsWorldGen.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsEnemyPlaceTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	const TCHAR* EvsEnemyPlaceRulesJson = TEXT(R"({
  "roadFractions": [0.3333, 0.6667],
  "townClearanceM": 40,
  "loneTownDistanceM": 50,
  "coastTowns": ["港"],
  "townTiers": { "始まり": 1, "港": 2, "離れ": 2 },
  "tiers": [
    { "tier": 1, "types": ["mon_a1", "mon_a2"], "coastTypes": ["mon_sea1"], "minCount": 5, "maxCount": 8, "spreadM": 18 },
    { "tier": 2, "types": ["mon_b1"], "coastTypes": ["mon_sea2"], "minCount": 3, "maxCount": 3, "spreadM": 12 }
  ]
})");

	FEvsTownDef EvsEnemyPlaceTown(const TCHAR* Id, const TCHAR* Name, double X, double Y)
	{
		FEvsTownDef Town;
		Town.Id = Id;
		Town.Name = Name;
		Town.Center = FVector2D(X, Y);
		Town.RadiusM = 30.0;
		return Town;
	}

	// 町 A「始まり」(0,0) と町 B（名前は引数）(300,0) を街道 C1 で結び、町 L「離れ」(0,500) は街道なし。
	void EvsEnemyPlaceWorld(const TCHAR* NameB, FEvsWorldDoc& OutDoc, FEvsGenPlan& OutPlan)
	{
		OutDoc = FEvsWorldDoc();
		OutDoc.Towns.Add(EvsEnemyPlaceTown(TEXT("A"), TEXT("始まり"), 0.0, 0.0));
		OutDoc.Towns.Add(EvsEnemyPlaceTown(TEXT("B"), NameB, 300.0, 0.0));
		OutDoc.Towns.Add(EvsEnemyPlaceTown(TEXT("L"), TEXT("離れ"), 0.0, 500.0));
		FEvsConnectionDef Conn;
		Conn.Id = TEXT("C1");
		Conn.FromTown = TEXT("A");
		Conn.ToTown = TEXT("B");
		OutDoc.Roads.Connections.Add(Conn);
		OutPlan = FEvsGenPlan();
		FEvsGenStrip Road;
		Road.OwnerId = TEXT("C1");
		Road.Kind = TEXT("Highway");
		Road.WidthM = 6.0;
		Road.PointsM = { FVector2D(0.0, 0.0), FVector2D(150.0, 0.0), FVector2D(300.0, 0.0) };
		OutPlan.Highways.Add(Road);
	}

	double EvsEnemyPlaceFlat(double, double)
	{
		return 0.0;
	}

	FEvsEnemyPlacementRules EvsEnemyPlaceRules(FAutomationTestBase& Test)
	{
		FEvsEnemyPlacementRules Rules;
		FString Error;
		Test.TestTrue(TEXT("試験の表が読める：") + Error, EvsEnemyPlacement::ParseRules(EvsEnemyPlaceRulesJson, Rules, Error));
		return Rules;
	}

	bool EvsEnemyPlaceIn(const FString& Type, std::initializer_list<const TCHAR*> Types)
	{
		for (const TCHAR* T : Types)
		{
			if (Type == T) { return true; }
		}
		return false;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEnemyPlacementRulesTest, "Evs.Core.EnemyPlacement.Rules", EvsEnemyPlaceTestFlags)
bool FEvsEnemyPlacementRulesTest::RunTest(const FString& Parameters)
{
	const FEvsEnemyPlacementRules Rules = EvsEnemyPlaceRules(*this);
	TestEqual(TEXT("段は 2 つ"), Rules.Tiers.Num(), 2);
	TestEqual(TEXT("町の段：港は 2"), Rules.TownTiers.FindRef(TEXT("港")), 2);
	TestTrue(TEXT("海辺の町に港が入る"), Rules.CoastTowns.Contains(TEXT("港")));
	TestEqual(TEXT("街道の点は 2 つ"), Rules.RoadFractions.Num(), 2);

	struct FBad { const TCHAR* Json; const TCHAR* Why; };
	const FBad Bad[] = {
		{ TEXT("{ }"), TEXT("tiers が無い") },
		{ TEXT(R"({ "tiers": [ { "tier": 1, "types": ["x"] }, { "tier": 1, "types": ["y"] } ] })"), TEXT("同じ段が 2 度ある") },
		{ TEXT(R"({ "tiers": [ { "tier": 1, "types": ["x"], "minCount": 5, "maxCount": 2 } ] })"), TEXT("数の範囲が逆") },
		{ TEXT(R"({ "tiers": [ { "tier": 1, "types": ["x"] } ], "townTiers": { "町": 9 } })"), TEXT("町の段が表に無い") },
		{ TEXT(R"({ "tiers": [ { "tier": 1, "types": ["x"] } ], "roadFractions": [1.5] })"), TEXT("街道の割合が 0〜1 の外") },
	};
	for (const FBad& B : Bad)
	{
		FEvsEnemyPlacementRules Out;
		FString Error;
		TestFalse(FString::Printf(TEXT("%s表は断る"), B.Why), EvsEnemyPlacement::ParseRules(B.Json, Out, Error));
		TestFalse(FString::Printf(TEXT("%s：断る理由がある"), B.Why), Error.IsEmpty());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEnemyPlacementRoadTest, "Evs.Core.EnemyPlacement.Road", EvsEnemyPlaceTestFlags)
bool FEvsEnemyPlacementRoadTest::RunTest(const FString& Parameters)
{
	const FEvsEnemyPlacementRules Rules = EvsEnemyPlaceRules(*this);
	FEvsWorldDoc Doc;
	FEvsGenPlan Plan;
	EvsEnemyPlaceWorld(TEXT("港"), Doc, Plan);
	const FEvsWalkGrid Grid = EvsWalkGrid::BuildWalkGridWithHeight(Doc, Plan, EvsEnemyPlaceFlat);
	const FEvsEnemyPlacementResult R = EvsEnemyPlacement::Place(Doc, Plan, Grid, Rules);

	// 街道に 2 群れ、街道の無い町「離れ」に 1 群れ。
	TestEqual(TEXT("群れは 3"), R.Groups.Num(), 3);
	TestEqual(TEXT("飛ばした所は無い"), R.Skipped.Num(), 0);
	if (R.Groups.Num() != 3) { return false; }

	// 1 つ目は道の 3 分の 1（x≈100）で、近い町 A「始まり」の段 1。海辺の町につながる道なので海の敵も選べる。
	const FEvsWorldEnemyGroup& G0 = R.Groups[0];
	TestTrue(TEXT("1 つ目は道の 3 分の 1 の近く"), FVector2D::Distance(G0.Center, FVector2D(100.0, 0.0)) <= 2.0);
	TestTrue(TEXT("1 つ目は段 1 の敵：") + G0.UnitType, EvsEnemyPlaceIn(G0.UnitType, { TEXT("mon_a1"), TEXT("mon_a2"), TEXT("mon_sea1") }));
	TestTrue(TEXT("1 つ目の数は段 1 の範囲（5〜8）"), G0.Count >= 5 && G0.Count <= 8);
	TestEqual(TEXT("1 つ目の散らばりは段 1 の値"), G0.SpreadM, 18.0);

	// 2 つ目は道の 3 分の 2（x≈200）で、近い町 B「港」の段 2。
	const FEvsWorldEnemyGroup& G1 = R.Groups[1];
	TestTrue(TEXT("2 つ目は道の 3 分の 2 の近く"), FVector2D::Distance(G1.Center, FVector2D(200.0, 0.0)) <= 2.0);
	TestTrue(TEXT("2 つ目は段 2 の敵：") + G1.UnitType, EvsEnemyPlaceIn(G1.UnitType, { TEXT("mon_b1"), TEXT("mon_sea2") }));
	TestEqual(TEXT("2 つ目の数は段 2 の 3"), G1.Count, 3);

	// 街道の無い町「離れ」(0,500) は、世界の中心の向き（下）へ円の縁から 50m。
	const FEvsWorldEnemyGroup& G2 = R.Groups[2];
	TestTrue(TEXT("街道の無い町の群れは、町の縁から 50m の所"), FVector2D::Distance(G2.Center, FVector2D(0.0, 420.0)) <= 2.0);
	TestEqual(TEXT("街道の無い町の群れは、その町の段 2 の敵"), G2.UnitType, FString(TEXT("mon_b1")));

	// どの群れも町の円から 40m 以上離れていて、名前は空（足すときに振る）。
	for (const FEvsWorldEnemyGroup& G : R.Groups)
	{
		for (const FEvsTownDef& Town : Doc.Towns)
		{
			TestTrue(FString::Printf(TEXT("群れ %s は町 %s から 40m 以上離れる"), *G.UnitType, *Town.Id), FVector2D::Distance(G.Center, Town.Center) >= Town.RadiusM + 40.0);
		}
		TestTrue(TEXT("名前は空のまま返す"), G.Id.IsEmpty());
	}

	// 同じ入力からは、いつも同じ結果。
	const FEvsEnemyPlacementResult Again = EvsEnemyPlacement::Place(Doc, Plan, Grid, Rules);
	bool bSame = Again.Groups.Num() == R.Groups.Num();
	for (int32 I = 0; bSame && I < R.Groups.Num(); ++I)
	{
		bSame = Again.Groups[I].UnitType == R.Groups[I].UnitType && Again.Groups[I].Count == R.Groups[I].Count && Again.Groups[I].Center.Equals(R.Groups[I].Center);
	}
	TestTrue(TEXT("同じ入力からは同じ群れ"), bSame);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEnemyPlacementCoastTest, "Evs.Core.EnemyPlacement.Coast", EvsEnemyPlaceTestFlags)
bool FEvsEnemyPlacementCoastTest::RunTest(const FString& Parameters)
{
	// 海辺でない町どうしの道では、海の敵を選ばない。表の段 1 を海の敵だけにして確かめる（選べなければ飛ばす）。
	FEvsEnemyPlacementRules Rules = EvsEnemyPlaceRules(*this);
	Rules.TownTiers.Add(TEXT("山"), 1);
	Rules.Tiers[0].Types.Reset();
	FEvsWorldDoc Doc;
	FEvsGenPlan Plan;
	EvsEnemyPlaceWorld(TEXT("山"), Doc, Plan);
	const FEvsWalkGrid Grid = EvsWalkGrid::BuildWalkGridWithHeight(Doc, Plan, EvsEnemyPlaceFlat);
	const FEvsEnemyPlacementResult R = EvsEnemyPlacement::Place(Doc, Plan, Grid, Rules);
	for (const FEvsWorldEnemyGroup& G : R.Groups)
	{
		TestFalse(TEXT("海辺でない道に海の敵を置かない：") + G.UnitType, G.UnitType.StartsWith(TEXT("mon_sea")));
	}
	TestEqual(TEXT("敵の無い段の 2 か所は飛ばす"), R.Skipped.Num(), 2);
	for (const FEvsEnemyPlacementSkip& S : R.Skipped)
	{
		TestTrue(TEXT("理由は「敵がありません」：") + S.Reason, S.Reason.Contains(TEXT("敵がありません")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEnemyPlacementSkipTest, "Evs.Core.EnemyPlacement.Skip", EvsEnemyPlaceTestFlags)
bool FEvsEnemyPlacementSkipTest::RunTest(const FString& Parameters)
{
	const FEvsEnemyPlacementRules Rules = EvsEnemyPlaceRules(*this);

	// 段の無い町：B を表に無い名前にすると、B に近い点と、B が近い町になる点は飛ばす。
	{
		FEvsWorldDoc Doc;
		FEvsGenPlan Plan;
		EvsEnemyPlaceWorld(TEXT("表に無い町"), Doc, Plan);
		const FEvsWalkGrid Grid = EvsWalkGrid::BuildWalkGridWithHeight(Doc, Plan, EvsEnemyPlaceFlat);
		const FEvsEnemyPlacementResult R = EvsEnemyPlacement::Place(Doc, Plan, Grid, Rules);
		const FEvsEnemyPlacementSkip* S = R.Skipped.FindByPredicate([](const FEvsEnemyPlacementSkip& X) { return X.Where == TEXT("C1#1"); });
		TestTrue(TEXT("段の無い町に近い点は飛ばし、理由を残す"), S != nullptr && S->Reason.Contains(TEXT("段が表にありません")));
		TestEqual(TEXT("残りの 2 群れは置く"), R.Groups.Num(), 2);
	}

	// 町から歩いて行けない点：A と 1 つ目の点（x≈100）のあいだを、道を横切る建物（x が 55〜65、y 方向に 200m）でふさぐ。
	{
		FEvsWorldDoc Doc;
		FEvsGenPlan Plan;
		EvsEnemyPlaceWorld(TEXT("港"), Doc, Plan);
		FEvsGenBuilding Wall;
		Wall.Id = TEXT("WALL");
		Wall.TownId = TEXT("A");
		Wall.WorldPosM = FVector2D(60.0, 0.0);
		Wall.SizeM = FVector(10.0, 200.0, 5.0);
		Plan.Buildings.Add(Wall);
		const FEvsWalkGrid Grid = EvsWalkGrid::BuildWalkGridWithHeight(Doc, Plan, EvsEnemyPlaceFlat);
		TestFalse(TEXT("前提：壁の向こうへは歩いて行けない"), Grid.Reachable(FVector2D(0.0, 0.0), FVector2D(100.0, 0.0)));
		const FEvsEnemyPlacementResult R = EvsEnemyPlacement::Place(Doc, Plan, Grid, Rules);
		const FEvsEnemyPlacementSkip* S = R.Skipped.FindByPredicate([](const FEvsEnemyPlacementSkip& X) { return X.Where == TEXT("C1#0"); });
		TestTrue(TEXT("町から行けない点は飛ばし、理由を残す"), S != nullptr && S->Reason.Contains(TEXT("歩いて行けません")));
		TestTrue(TEXT("行ける点（B に近い方）は置く"), R.Groups.ContainsByPredicate([](const FEvsWorldEnemyGroup& G) { return FVector2D::Distance(G.Center, FVector2D(200.0, 0.0)) <= 2.0; }));
	}
	return true;
}

#endif
