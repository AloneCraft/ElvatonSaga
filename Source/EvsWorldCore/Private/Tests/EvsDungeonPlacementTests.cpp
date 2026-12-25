// 世界のダンジョン（dungeons.json。DEC-290）の試験：置き方の表、置く場所と中身、足す編集と読み書きの往復・形の確かめ、植生を立てない範囲。
// ワールドに触れない。試験の出力は Work/TestOut の下だけに書く（正本の WorldData は読むだけで、書き換えない）。
// 注意：まとめ読み込みで名前がぶつからないよう、補助の名前には Edp の頭を付ける。
#include "Misc/AutomationTest.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "EvsChestPlacement.h"
#include "EvsDungeon.h"
#include "EvsDungeonGimmick.h"
#include "EvsDungeonPlacement.h"
#include "EvsEnemyPlacement.h"
#include "EvsVegetation.h"
#include "EvsWorldCli.h"
#include "EvsWorldChestCheck.h"
#include "EvsWorldDoc.h"
#include "EvsWorldEdit.h"
#include "EvsWorldGen.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EdpFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	// 4 つの部屋（左上・右上・左下・右下）を通路でつないだ 7×7 の並び。入口は南の縁のまん中、出口は右上の部屋。
	FEvsDungeonLayout EdpLayout()
	{
		FEvsDungeonLayout Layout;
		Layout.Id = TEXT("edp_test");
		Layout.Width = 7;
		Layout.Height = 7;
		Layout.CellM = 8.0;
		Layout.Rows = {
			TEXT("#######"),
			TEXT("#..#..#"),
			TEXT("#..+.X#"),
			TEXT("#+###+#"),
			TEXT("#..#..#"),
			TEXT("#..+..#"),
			TEXT("###E###"),
		};
		return Layout;
	}

	FEvsTownDef EdpTown(const TCHAR* Id, double X, double Y)
	{
		FEvsTownDef Town;
		Town.Id = Id;
		Town.Name = Id;
		Town.Center = FVector2D(X, Y);
		Town.RadiusM = 30.0;
		return Town;
	}

	// 町 A (0,0) と、町 A から東（+Y）へ伸びる街道。世界は 4032m 四方。
	void EdpWorld(FEvsWorldDoc& OutDoc, FEvsGenPlan& OutPlan)
	{
		OutDoc = FEvsWorldDoc();
		OutDoc.World.WorldId = TEXT("EDPTEST");
		OutDoc.World.Name = TEXT("ダンジョンの試験");
		OutDoc.World.Seed = 4244;
		OutDoc.World.SizeM = 4032;
		OutDoc.World.NextSerial = 1;
		OutDoc.Towns.Add(EdpTown(TEXT("A"), 0.0, 0.0));
		OutPlan = FEvsGenPlan();
		FEvsGenStrip Road;
		Road.OwnerId = TEXT("C1");
		Road.Kind = TEXT("Highway");
		Road.WidthM = 6.0;
		Road.PointsM = { FVector2D(0.0, 0.0), FVector2D(0.0, 400.0) };
		OutPlan.Highways.Add(Road);
	}

	const TCHAR* EdpRulesJson = TEXT(R"({
  "searchRadiusM": 300, "searchStepM": 8, "townClearanceM": 40, "roadClearanceM": 12, "gapM": 32, "maxReliefM": 40, "seaMarginM": 2,
  "caveTypes": ["cave_bat"], "maxGroups": 2, "groupMaxCount": 4, "groupSpreadM": 6,
  "dungeons": [
    { "key": "one", "name": "一の洞窟", "kind": "cave", "tier": 1, "at": { "x": 0, "y": 0 }, "modules": 4,
      "equipment": [ [ { "item": "eq_sword", "count": 1 } ] ], "extraChests": 1 },
    { "key": "two", "name": "二の塔", "kind": "tower", "tier": 1, "at": { "x": 0, "y": 0 }, "modules": 4, "extraChests": 2 }
  ]
})");

	void EdpSideRules(FEvsEnemyPlacementRules& OutEnemy, FEvsChestPlacementRules& OutChest)
	{
		OutEnemy = FEvsEnemyPlacementRules();
		FEvsEnemyTier Tier;
		Tier.Tier = 1;
		Tier.Types = { TEXT("slime") };
		Tier.MinCount = 5;
		Tier.MaxCount = 6;
		OutEnemy.Tiers.Add(Tier);
		OutChest = FEvsChestPlacementRules();
		FEvsChestTier ChestTier;
		ChestTier.Tier = 1;
		FEvsChestCandidate Potion;
		Potion.Item = TEXT("potion");
		Potion.MinCount = 1;
		Potion.MaxCount = 3;
		ChestTier.Items.Add(Potion);
		OutChest.Tiers.Add(ChestTier);
	}

	FBox2D EdpBox(const FEvsDungeonLayout& Layout)
	{
		const FVector2D C = EvsDungeon::BoundsCenterM(Layout);
		const FVector2D H = EvsDungeon::BoundsHalfSizeM(Layout);
		return FBox2D(C - H, C + H);
	}
}

// 置き方の表：本物の表は 19 のダンジョンを持ち（原作の洞窟・塔 18 とラバン城の 2 階。DEC-306）、装備は items.json に、段は敵と宝箱の表にある。形の違う表は断る。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEdpRulesTest, "Evs.Core.DungeonPlacement.Rules", EdpFlags)
bool FEvsEdpRulesTest::RunTest(const FString& Parameters)
{
	FEvsDungeonPlacementRules Rules;
	FString Error;
	if (!TestTrue(TEXT("本物の表を読める：") + Error, EvsDungeonPlacement::ReadRules(EvsDungeonPlacement::DefaultRulesPath(), Rules, Error)))
	{
		return false;
	}
	TestEqual(TEXT("ダンジョンは 23（利用者の決定「原作の洞窟・塔も足す」の 18 と、ラバン城の 2 階と、第 6 章のガレリアの古い水路と、2026-12-16 に山の中へ足したエルダの塔・アグーラの塔と、ミレトからラゴン城へ抜ける坑道）"), Rules.Dungeons.Num(), 23);
	FEvsEnemyPlacementRules EnemyRules;
	FEvsChestPlacementRules ChestRules;
	TestTrue(TEXT("敵の表を読める"), EvsEnemyPlacement::ReadRules(EvsEnemyPlacement::DefaultRulesPath(), EnemyRules, Error));
	TestTrue(TEXT("宝箱の表を読める"), EvsChestPlacement::ReadRules(EvsChestPlacement::DefaultRulesPath(), ChestRules, Error));
	TSet<FString> ItemIds;
	TestTrue(TEXT("items.json を読める"), EvsWorldChestCheck::ReadItemIds(EvsWorldChestCheck::DefaultItemsPath(), ItemIds, Error));
	for (const FEvsDungeonPlanEntry& Entry : Rules.Dungeons)
	{
		TestNotNull(*FString::Printf(TEXT("%s の段 %d が敵の表にある"), *Entry.Key, Entry.Tier), EnemyRules.FindTier(Entry.Tier));
		TestNotNull(*FString::Printf(TEXT("%s の段 %d が宝箱の表にある"), *Entry.Key, Entry.Tier), ChestRules.FindTier(Entry.Tier));
		const int32 Chests = Entry.Equipment.Num() + Entry.ExtraChests;
		if (Entry.Key == TEXT("galeria_waterway"))
		{
			TestEqual(TEXT("物語の場所（第 6 章の古い水路）には宝箱を置かない（DEC-324）"), Chests, 0);
			continue;
		}
		TestTrue(FString::Printf(TEXT("%s の宝箱は 2〜4（DEC-286）：%d"), *Entry.Key, Chests), Chests >= 2 && Chests <= 4);
		TestTrue(FString::Printf(TEXT("%s の関門の鍵 %s が items.json にある"), *Entry.Key, *Entry.Gate), Entry.Gate.IsEmpty() || ItemIds.Contains(Entry.Gate));
		for (const FEvsDungeonGateSpot& Spot : Entry.ExtraGates)
		{
			TestTrue(FString::Printf(TEXT("%s の関門の鍵 %s が items.json にある"), *Entry.Key, *Spot.Item), ItemIds.Contains(Spot.Item));
		}
		for (const TArray<FEvsWorldChestItem>& Lines : Entry.Equipment)
		{
			for (const FEvsWorldChestItem& Line : Lines)
			{
				TestTrue(FString::Printf(TEXT("%s の装備 %s が items.json にある"), *Entry.Key, *Line.Item), ItemIds.Contains(Line.Item));
			}
		}
	}

	FEvsDungeonPlacementRules Bad;
	{
		FEvsDungeonPlacementRules WithExit;
		const bool bParsed = EvsDungeonPlacement::ParseRules(TEXT("{\"dungeons\": [{\"key\":\"a\",\"name\":\"A\",\"exitTo\":{\"x\":-10.5,\"y\":20}},{\"key\":\"b\",\"name\":\"B\"}]}"), WithExit, Error);
		TestTrue(TEXT("exitTo のある表を読める：") + Error, bParsed);
		if (bParsed && WithExit.Dungeons.Num() == 2)
		{
			TestTrue(TEXT("exitTo を読む（DEC-333）"), WithExit.Dungeons[0].bHasExitTo && WithExit.Dungeons[0].ExitToM.Equals(FVector2D(-10.5, 20.0), 1e-9));
			TestFalse(TEXT("exitTo が無ければ、持たない"), WithExit.Dungeons[1].bHasExitTo);
		}
	}
	TestFalse(TEXT("dungeons の無い表は断る"), EvsDungeonPlacement::ParseRules(TEXT("{\"dungeons\": []}"), Bad, Error));
	TestFalse(TEXT("kind が cave・tower 以外なら断る"), EvsDungeonPlacement::ParseRules(TEXT("{\"dungeons\": [{\"key\":\"a\",\"name\":\"A\",\"kind\":\"castle\"}]}"), Bad, Error));
	TestFalse(TEXT("同じ key が 2 度なら断る"), EvsDungeonPlacement::ParseRules(TEXT("{\"dungeons\": [{\"key\":\"a\",\"name\":\"A\"},{\"key\":\"a\",\"name\":\"B\"}]}"), Bad, Error));
	TestFalse(TEXT("装備の個数が 0 なら断る"), EvsDungeonPlacement::ParseRules(TEXT("{\"dungeons\": [{\"key\":\"a\",\"name\":\"A\",\"equipment\":[[{\"item\":\"x\",\"count\":0}]]}]}"), Bad, Error));
	return true;
}

// 置く場所と中身：町・街道・ほかのダンジョンから離れ、陸にのる所へ置き、宝箱と群れを部屋に入れる。同じ入力からは同じ結果。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEdpPlaceTest, "Evs.Core.DungeonPlacement.Place", EdpFlags)
bool FEvsEdpPlaceTest::RunTest(const FString& Parameters)
{
	FEvsDungeonPlacementRules Rules;
	FString Error;
	if (!TestTrue(TEXT("試験の表を読める：") + Error, EvsDungeonPlacement::ParseRules(EdpRulesJson, Rules, Error)))
	{
		return false;
	}
	FEvsEnemyPlacementRules EnemyRules;
	FEvsChestPlacementRules ChestRules;
	EdpSideRules(EnemyRules, ChestRules);
	FEvsWorldDoc Doc;
	FEvsGenPlan Plan;
	EdpWorld(Doc, Plan);
	TMap<FString, FEvsDungeonLayout> Layouts;
	Layouts.Add(TEXT("one"), EdpLayout());
	Layouts.Add(TEXT("two"), EdpLayout());
	const auto Flat = [](double, double) { return 20.0; };
	const FEvsDungeonPlacementResult R = EvsDungeonPlacement::Place(Doc, Plan, Flat, Rules, EnemyRules, ChestRules, Layouts);
	TestEqual(TEXT("2 つとも置ける"), R.Dungeons.Num(), 2);
	TestEqual(TEXT("飛ばしたものは無い"), R.Skipped.Num(), 0);
	if (R.Dungeons.Num() != 2) { return false; }

	for (const FEvsWorldDungeon& D : R.Dungeons)
	{
		TestTrue(D.Key + TEXT(" の並びは置いた後も成り立つ"), EvsDungeon::Check(D.Layout).bOk);
		const FBox2D Box = EdpBox(D.Layout);
		const FVector2D Near(FMath::Clamp(0.0, Box.Min.X, Box.Max.X), FMath::Clamp(0.0, Box.Min.Y, Box.Max.Y));
		TestTrue(D.Key + TEXT(" は町 A の円から 40m 以上離れる"), Near.Size() >= 30.0 + 40.0 - 0.01);
		const FVector2D Entrance = EvsDungeon::CellCenterM(D.Layout, EvsDungeon::FindCells(D.Layout, EvsDungeon::Entrance)[0]);
		TestTrue(D.Key + TEXT(" の入口は探す半径の内"), Entrance.Size() <= 300.0 + 0.01);
		TestTrue(D.Key + TEXT(" は街道から離れる（並びの長方形が街道の線と重ならない）"), !(Box.Min.X <= 0.0 && Box.Max.X >= 0.0 && Box.Max.Y >= 0.0 && Box.Min.Y <= 400.0));
		TestTrue(D.Key + TEXT(" の中身の名前は空のまま返す"), D.Id.IsEmpty() && !D.Chests.ContainsByPredicate([](const FEvsWorldChest& C) { return !C.Id.IsEmpty(); }));
		for (const FEvsWorldChest& C : D.Chests)
		{
			const FIntPoint Cell = EvsDungeon::CellAtM(D.Layout, C.Center);
			TestEqual(D.Key + TEXT(" の宝箱は部屋の床のマスにある"), EvsDungeon::CellAt(D.Layout, Cell.X, Cell.Y), EvsDungeon::Room);
		}
		TestTrue(D.Key + TEXT(" の群れは上限の 2 まで"), D.EnemyGroups.Num() <= 2);
		const TArray<EvsDungeon::FSpot> Spots = EvsDungeon::Spots(D.Layout);
		for (const FEvsWorldEnemyGroup& G : D.EnemyGroups)
		{
			TestTrue(D.Key + TEXT(" の群れの数は 1 群れの上限 4 まで（段は 5〜6 でも部屋が狭い）"), G.Count >= 1 && G.Count <= 4);
			const FIntPoint Cell = EvsDungeon::CellAtM(D.Layout, G.Center);
			TestFalse(D.Key + TEXT(" の群れは入口にいちばん近い部屋に置かない"), Spots.Num() > 0 && Cell == Spots[0].Center);
		}
	}
	const FEvsWorldDungeon& One = R.Dungeons[0];
	const FEvsWorldDungeon& Two = R.Dungeons[1];
	TestTrue(TEXT("2 つの並びは 32m のすき間をあける"), !EdpBox(One.Layout).ExpandBy(32.0 - 0.01).Intersect(EdpBox(Two.Layout)));
	TestEqual(TEXT("洞窟は装備 1 と消耗品 1 の宝箱"), One.Chests.Num(), 2);
	if (One.Chests.Num() == 2)
	{
		TestTrue(TEXT("決まった装備が先（入口から遠い部屋）"), One.Chests[0].Items.Num() == 1 && One.Chests[0].Items[0].Item == TEXT("eq_sword"));
		TestTrue(TEXT("消耗品は段 1 の候補から"), One.Chests[1].Items.Num() == 1 && One.Chests[1].Items[0].Item == TEXT("potion") && One.Chests[1].Items[0].Count >= 1 && One.Chests[1].Items[0].Count <= 3);
		const TArray<EvsDungeon::FSpot> Spots = EvsDungeon::Spots(One.Layout);
		int32 Far = 0;
		for (const EvsDungeon::FSpot& S : Spots) { Far = FMath::Max(Far, S.Distance); }
		const FIntPoint Cell = EvsDungeon::CellAtM(One.Layout, One.Chests[0].Center);
		const EvsDungeon::FSpot* Room = Spots.FindByPredicate([&](const EvsDungeon::FSpot& S) { return FMath::Abs(S.Center.X - Cell.X) + FMath::Abs(S.Center.Y - Cell.Y) <= 1; });
		TestTrue(TEXT("装備の宝箱は入口からいちばん遠い部屋"), Room != nullptr && Room->Distance == Far);
	}
	TestTrue(TEXT("洞窟の敵の種類は段の敵か洞窟の敵"), !One.EnemyGroups.ContainsByPredicate([](const FEvsWorldEnemyGroup& G) { return G.UnitType != TEXT("slime") && G.UnitType != TEXT("cave_bat"); }));
	TestTrue(TEXT("塔には洞窟の敵を出さない"), !Two.EnemyGroups.ContainsByPredicate([](const FEvsWorldEnemyGroup& G) { return G.UnitType != TEXT("slime"); }));

	// 同じ入力からは同じ結果。
	const FEvsDungeonPlacementResult Again = EvsDungeonPlacement::Place(Doc, Plan, Flat, Rules, EnemyRules, ChestRules, Layouts);
	bool bSame = Again.Dungeons.Num() == R.Dungeons.Num();
	for (int32 I = 0; bSame && I < R.Dungeons.Num(); ++I)
	{
		bSame = EvsDungeon::Hash(Again.Dungeons[I].Layout) == EvsDungeon::Hash(R.Dungeons[I].Layout)
			&& Again.Dungeons[I].Chests.Num() == R.Dungeons[I].Chests.Num() && Again.Dungeons[I].EnemyGroups.Num() == R.Dungeons[I].EnemyGroups.Num();
		for (int32 G = 0; bSame && G < R.Dungeons[I].EnemyGroups.Num(); ++G)
		{
			bSame = Again.Dungeons[I].EnemyGroups[G].UnitType == R.Dungeons[I].EnemyGroups[G].UnitType && Again.Dungeons[I].EnemyGroups[G].Count == R.Dungeons[I].EnemyGroups[G].Count;
		}
	}
	TestTrue(TEXT("同じ入力からは同じダンジョン"), bSame);

	// 海の上・急な地面・並びの無いものは置かず、理由を残す。
	const FEvsDungeonPlacementResult Sea = EvsDungeonPlacement::Place(Doc, Plan, [](double, double) { return -5.0; }, Rules, EnemyRules, ChestRules, Layouts);
	TestTrue(TEXT("海の上には置かない"), Sea.Dungeons.Num() == 0 && Sea.Skipped.Num() == 2 && Sea.Skipped[0].Reason.Contains(TEXT("海 ")));
	const FEvsDungeonPlacementResult Steep = EvsDungeonPlacement::Place(Doc, Plan, [](double X, double) { return 20.0 + X; }, Rules, EnemyRules, ChestRules, Layouts);
	TestEqual(TEXT("高さの差が 40m を超える急な地面には置かない（56m の並びで 1m/m の坂）"), Steep.Dungeons.Num(), 0);
	TMap<FString, FEvsDungeonLayout> OnlyOne;
	OnlyOne.Add(TEXT("one"), EdpLayout());
	const FEvsDungeonPlacementResult Missing = EvsDungeonPlacement::Place(Doc, Plan, Flat, Rules, EnemyRules, ChestRules, OnlyOne);
	TestTrue(TEXT("並びの無い案は飛ばす"), Missing.Dungeons.Num() == 1 && Missing.Skipped.ContainsByPredicate([](const FEvsEnemyPlacementSkip& S) { return S.Where == TEXT("two"); }));

	// 部屋より宝箱が多ければ、置けない分を理由つきで残す（部屋は 4）。
	FEvsDungeonPlacementRules Many = Rules;
	Many.Dungeons[0].ExtraChests = 5;
	const FEvsDungeonPlacementResult Crowd = EvsDungeonPlacement::Place(Doc, Plan, Flat, Many, EnemyRules, ChestRules, Layouts);
	TestTrue(TEXT("部屋の数（4）までしか宝箱を置かない"), Crowd.Dungeons.Num() >= 1 && Crowd.Dungeons[0].Chests.Num() == 4);
	TestTrue(TEXT("置けない宝箱の理由を残す"), Crowd.Skipped.ContainsByPredicate([](const FEvsEnemyPlacementSkip& S) { return S.Reason.Contains(TEXT("部屋が 4 しか無い")); }));
	return true;
}

// 足す編集と読み書きの往復：番号（DGN・CHS・ENM）が付き、書いて読むと同じ。形の悪い並び・重なる宝箱の名前は確かめで誤り。無ければ dungeons.json を消す。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEdpRoundTripTest, "Evs.Core.WorldDungeons.RoundTrip", EdpFlags)
bool FEvsEdpRoundTripTest::RunTest(const FString& Parameters)
{
	const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Work") / TEXT("TestOut") / TEXT("Edp") / TEXT("RoundTrip"));
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	FEvsWorldDoc Doc;
	FEvsGenPlan Plan;
	EdpWorld(Doc, Plan);
	Doc.Towns.Reset();	// 書いて読む文書は、町の無い世界にする（町の形の確かめと関係なく見る）
	FEvsWorldDungeon Dungeon;
	Dungeon.Key = TEXT("one");
	Dungeon.Name = TEXT("一の洞窟");
	Dungeon.Kind = TEXT("cave");
	Dungeon.Tier = 2;
	Dungeon.Layout = EdpLayout();
	Dungeon.bHasExitTo = true;	// 出口の先（DEC-333）
	Dungeon.ExitToX = -250.0;
	Dungeon.ExitToY = 125.5;
	Dungeon.bEnterFromExit = true;	// その口からも入れる（DEC-413(2)）
	EvsDungeon::PlaceEntranceAt(Dungeon.Layout, FVector2D(-300.0, 200.0));
	FEvsWorldChest Chest;
	FEvsWorldChestItem Line;
	Line.Item = TEXT("potion");
	Line.Count = 2;
	Chest.Items.Add(Line);
	Chest.Center = EvsDungeon::CellCenterM(Dungeon.Layout, FIntPoint(1, 1));
	Dungeon.Chests.Add(Chest);
	FEvsWorldEnemyGroup Group;
	Group.UnitType = TEXT("slime");
	Group.Count = 3;
	Group.Center = EvsDungeon::CellCenterM(Dungeon.Layout, FIntPoint(4, 4));
	Dungeon.EnemyGroups.Add(Group);
	FString Id, Error;
	if (!TestTrue(TEXT("ダンジョンを足せる：") + Error, EvsWorldEdit::AddDungeon(Doc, Dungeon, Id, Error)))
	{
		return false;
	}
	const FEvsWorldDungeon& Added = Doc.Dungeons.Dungeons[0];
	TestTrue(TEXT("番号が付く（DGN・CHS・ENM）"), Id.StartsWith(TEXT("DGN-")) && Added.Chests[0].Id.StartsWith(TEXT("CHS-")) && Added.EnemyGroups[0].Id.StartsWith(TEXT("ENM-")));
	{
		FEvsWorldDungeon Broken = Dungeon;
		Broken.Layout.Rows[6] = TEXT("#######");	// 入口が無い
		FString BrokenId;
		TestFalse(TEXT("成り立たない並びは足せない"), EvsWorldEdit::AddDungeon(Doc, Broken, BrokenId, Error));
	}

	TArray<FString> Errors;
	if (!TestTrue(TEXT("書ける"), EvsWorldDocIO::Save(Dir, Doc, Errors)))
	{
		return false;
	}
	TestTrue(TEXT("ダンジョンがあれば dungeons.json ができる"), FPaths::FileExists(Dir / TEXT("dungeons.json")));
	FEvsWorldDoc Loaded;
	Errors.Reset();
	if (!TestTrue(FString::Printf(TEXT("読み直せる %s"), *FString::Join(Errors, TEXT(" / "))), EvsWorldDocIO::Load(Dir, Loaded, Errors)))
	{
		return false;
	}
	TestEqual(TEXT("ダンジョンの数が同じ"), Loaded.Dungeons.Dungeons.Num(), 1);
	if (Loaded.Dungeons.Dungeons.Num() == 1)
	{
		const FEvsWorldDungeon& L = Loaded.Dungeons.Dungeons[0];
		TestTrue(TEXT("項目が往復で変わらない"), L.Id == Added.Id && L.Key == Added.Key && L.Name == Added.Name && L.Kind == Added.Kind && L.Tier == Added.Tier
			&& EvsDungeon::Hash(L.Layout) == EvsDungeon::Hash(Added.Layout) && L.Chests.Num() == 1 && L.Chests[0].Id == Added.Chests[0].Id
			&& L.Chests[0].Center.Equals(Added.Chests[0].Center, 1e-6) && L.EnemyGroups.Num() == 1 && L.EnemyGroups[0].Id == Added.EnemyGroups[0].Id);
		TestTrue(TEXT("出口の先が往復で変わらない"), L.bHasExitTo && FMath::IsNearlyEqual(L.ExitToX, -250.0) && FMath::IsNearlyEqual(L.ExitToY, 125.5));
		TestTrue(TEXT("口からも入れる印が往復で変わらない"), L.bEnterFromExit);
	}
	{
		// 印の無いダンジョンは、欄を書かない（いまある dungeons.json を 1 文字も変えない）。欄の無いファイルは、入れない口として読む。
		const FString OneWayDir = Dir / TEXT("OneWay");
		FEvsWorldDoc OneWay = Doc;
		OneWay.Dungeons.Dungeons[0].bEnterFromExit = false;
		TArray<FString> OneWayErrors;
		FString Text;
		FEvsWorldDoc OneWayLoaded;
		TestTrue(TEXT("一方通行のダンジョンを書いて読める"), EvsWorldDocIO::Save(OneWayDir, OneWay, OneWayErrors)
			&& FFileHelper::LoadFileToString(Text, *(OneWayDir / TEXT("dungeons.json"))) && EvsWorldDocIO::Load(OneWayDir, OneWayLoaded, OneWayErrors));
		TestFalse(TEXT("印の無いときは欄を書かない"), Text.Contains(TEXT("EnterFromExit")));
		TestTrue(TEXT("欄が無ければ一方通行"), OneWayLoaded.Dungeons.Dungeons.Num() == 1 && OneWayLoaded.Dungeons.Dungeons[0].bHasExitTo && !OneWayLoaded.Dungeons.Dungeons[0].bEnterFromExit);
	}

	// 形の確かめ：段 0、並びの入口が無い、野の宝箱と同じ名前は誤り。
	{
		FEvsWorldDoc Bad = Doc;
		Bad.Dungeons.Dungeons[0].Tier = 0;
		Bad.Dungeons.Dungeons[0].Layout.Rows[6] = TEXT("#######");
		FEvsWorldChest Field = Bad.Dungeons.Dungeons[0].Chests[0];
		Bad.Chests.Chests.Add(Field);
		TArray<FString> BadErrors;
		TestFalse(TEXT("形の悪いダンジョンは確かめで不合格"), EvsWorldDocOps::Validate(Bad, BadErrors));
		const FString All = FString::Join(BadErrors, TEXT("\n"));
		TestTrue(TEXT("段の誤りを言う"), All.Contains(TEXT("tier")));
		TestTrue(TEXT("並びの誤りを言う"), All.Contains(TEXT("の並び")));
		TestTrue(TEXT("宝箱の名前の重なりを言う"), All.Contains(TEXT("重複")));
		FEvsWorldDoc FarExit = Doc;
		FarExit.Dungeons.Dungeons[0].ExitToX = 1.0e9;
		TArray<FString> FarErrors;
		TestFalse(TEXT("出口の先が世界の外なら、確かめで不合格"), EvsWorldDocOps::Validate(FarExit, FarErrors));
		TestTrue(TEXT("出口の先の誤りを言う"), FString::Join(FarErrors, TEXT("\n")).Contains(TEXT("出口の先")));
		FEvsWorldDoc NoMouth = Doc;
		NoMouth.Dungeons.Dungeons[0].bHasExitTo = false;
		TArray<FString> MouthErrors;
		TestFalse(TEXT("出口の先が無いのに口から入れる印があれば、不合格"), EvsWorldDocOps::Validate(NoMouth, MouthErrors));
		TestTrue(TEXT("口の誤りを言う"), FString::Join(MouthErrors, TEXT("\n")).Contains(TEXT("口からは入れません")));
		FEvsWorldDoc InnerMouth = Doc;
		const FVector2D InsideM = EvsDungeon::BoundsCenterM(InnerMouth.Dungeons.Dungeons[0].Layout);
		InnerMouth.Dungeons.Dungeons[0].ExitToX = InsideM.X;
		InnerMouth.Dungeons.Dungeons[0].ExitToY = InsideM.Y;
		MouthErrors.Reset();
		TestFalse(TEXT("口が自分の並びの中なら、不合格"), EvsWorldDocOps::Validate(InnerMouth, MouthErrors));
		TestTrue(TEXT("口の場所の誤りを言う"), FString::Join(MouthErrors, TEXT("\n")).Contains(TEXT("自分の並びの中")));
	}

	// 植生：並び全体の長方形の内には立てない。
	{
		const FEvsGenPlan RealPlan = EvsWorldGen::BuildPlan(Doc);
		const FEvsGenTerrain Final(Doc.MakeTerrainSampler(), RealPlan);
		const EvsVegetation::FRules With(Doc, RealPlan, Final);
		const FVector2D Inside = EvsDungeon::BoundsCenterM(Added.Layout);
		FEvsWorldDoc Without = Doc;
		Without.Dungeons.Dungeons.Reset();
		const FEvsGenPlan WithoutPlan = EvsWorldGen::BuildPlan(Without);
		const EvsVegetation::FRules No(Without, WithoutPlan, Final);
		const FString Before = No.BlockReason(Inside);
		const FString After = With.BlockReason(Inside);
		TestTrue(TEXT("ダンジョンの内は植生を立てない：") + After, After.Contains(TEXT("ダンジョン")) || (!Before.IsEmpty() && After == Before));
		TestFalse(TEXT("ダンジョンが無ければ、その理由は出ない"), Before.Contains(TEXT("ダンジョン")));
	}

	Doc.Dungeons.Dungeons.Reset();
	Errors.Reset();
	TestTrue(TEXT("ダンジョンの無い文書を書ける"), EvsWorldDocIO::Save(Dir, Doc, Errors));
	TestFalse(TEXT("ダンジョンが無ければ、古い dungeons.json を消す"), FPaths::FileExists(Dir / TEXT("dungeons.json")));
	return true;
}

// ダンジョンの中のいずみ（DEC-298）：宝箱と群れのいない部屋のうち、入口からいちばん遠い部屋に置く。空いた部屋が無ければ置かない。
// 実際の表では、アイスパレスの洞窟とゴルゴンの迷宮の 2 つだけに付き、W1 のいまの並びで、どちらにも空いた部屋がある。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEdpSpringTest, "Evs.Core.DungeonPlacement.Spring", EdpFlags)
bool FEvsEdpSpringTest::RunTest(const FString& Parameters)
{
	FEvsWorldDungeon Dungeon;
	Dungeon.Layout = EdpLayout();
	const TArray<EvsDungeon::FSpot> Spots = EvsDungeon::Spots(Dungeon.Layout);
	if (!TestTrue(TEXT("試験の並びに部屋が 2 つ以上ある"), Spots.Num() >= 2))
	{
		return false;
	}
	FVector2D SpringM;
	TestTrue(TEXT("空の並びには置ける"), EvsDungeonPlacement::SpringSpot(Dungeon, SpringM));
	const FIntPoint Cell = EvsDungeon::CellAtM(Dungeon.Layout, SpringM);
	TestEqual(TEXT("いずみは部屋の床のマス"), EvsDungeon::CellAt(Dungeon.Layout, Cell.X, Cell.Y), EvsDungeon::Room);
	int32 Farthest = 0;
	for (const EvsDungeon::FSpot& Spot : Spots)
	{
		Farthest = FMath::Max(Farthest, Spot.Distance);
	}
	const EvsDungeon::FSpot* Chosen = Spots.FindByPredicate([&](const EvsDungeon::FSpot& S) { return FVector2D::Distance(EvsDungeon::CellCenterM(Dungeon.Layout, S.Center), SpringM) < 0.5; });
	TestTrue(TEXT("入口からいちばん遠い部屋を選ぶ"), Chosen && Chosen->Distance == Farthest);

	// その部屋に宝箱を置くと、別の部屋へ移る。全部の部屋がふさがれば置かない。
	FEvsWorldChest Chest;
	Chest.Center = SpringM;
	Dungeon.Chests.Add(Chest);
	FVector2D Moved;
	TestTrue(TEXT("宝箱があれば、別の空いた部屋に置く"), EvsDungeonPlacement::SpringSpot(Dungeon, Moved) && FVector2D::Distance(Moved, SpringM) > 0.5);
	for (const EvsDungeon::FSpot& Spot : Spots)
	{
		FEvsWorldEnemyGroup Group;
		Group.Center = EvsDungeon::CellCenterM(Dungeon.Layout, Spot.Center);
		Dungeon.EnemyGroups.Add(Group);
	}
	TestFalse(TEXT("空いた部屋が無ければ置かない"), EvsDungeonPlacement::SpringSpot(Dungeon, Moved));

	// 実際の表と W1。
	FEvsDungeonPlacementRules Rules;
	FString Error;
	if (!TestTrue(TEXT("実際の置き方の表を読める"), EvsDungeonPlacement::ReadRules(EvsDungeonPlacement::DefaultRulesPath(), Rules, Error)))
	{
		return false;
	}
	TArray<FString> Keys;
	for (const FEvsDungeonPlanEntry& Entry : Rules.Dungeons)
	{
		if (Entry.bSpring)
		{
			Keys.Add(Entry.Key);
		}
	}
	Keys.Sort();
	TestEqual(TEXT("いずみがあるのは 3 つ"), Keys.Num(), 3);
	TestTrue(TEXT("アイスパレスの洞窟・ゴルゴンの迷宮・ラバン城の 2 階"), Keys.Contains(TEXT("icepalace_cave")) && Keys.Contains(TEXT("gorgon_maze")) && Keys.Contains(TEXT("raban_2f")));
	const FEvsDungeonPlanEntry* RabanPlan = Rules.Find(TEXT("raban_2f"));
	TestTrue(TEXT("ラバン城の 2 階は平和（敵の群れを置かない）"), RabanPlan && RabanPlan->bPeaceful);
	FEvsWorldDoc Doc;
	TArray<FString> Errors;
	if (!TestTrue(TEXT("W1 を読める"), EvsWorldDocIO::Load(FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData") / TEXT("W1")), Doc, Errors)))
	{
		return false;
	}
	for (const FString& Key : Keys)
	{
		const FEvsWorldDungeon* Found = Doc.Dungeons.Dungeons.FindByPredicate([&Key](const FEvsWorldDungeon& D) { return D.Key == Key; });
		FVector2D AtM;
		TestTrue(Key + TEXT(" が W1 にあり、いずみを置く空いた部屋がある"), Found && EvsDungeonPlacement::SpringSpot(*Found, AtM));
	}
	return true;
}

// 第 6 章の古い水路（DEC-324）：ガレリアの町の外に置いた平和な洞窟。物語の人を入口・中ほど・奥の部屋に立たせられる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEdpWaterwayTest, "Evs.Core.DungeonPlacement.Waterway", EdpFlags)
bool FEvsEdpWaterwayTest::RunTest(const FString& Parameters)
{
	FEvsDungeonPlacementRules Rules;
	FString Error;
	if (!TestTrue(TEXT("表を読める：") + Error, EvsDungeonPlacement::ReadRules(EvsDungeonPlacement::DefaultRulesPath(), Rules, Error)))
	{
		return false;
	}
	const FEvsDungeonPlanEntry* Plan = Rules.Find(TEXT("galeria_waterway"));
	TestTrue(TEXT("古い水路は平和で、宝箱を足さない"), Plan && Plan->bPeaceful && Plan->ExtraChests == 0 && Plan->Equipment.Num() == 0);
	FEvsWorldDoc Doc;
	TArray<FString> Errors;
	if (!TestTrue(TEXT("W1 を読める"), EvsWorldDocIO::Load(FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData") / TEXT("W1")), Doc, Errors)))
	{
		return false;
	}
	const FEvsWorldDungeon* Water = Doc.Dungeons.Dungeons.FindByPredicate([](const FEvsWorldDungeon& D) { return D.Key == TEXT("galeria_waterway"); });
	if (!TestNotNull(TEXT("古い水路が W1 にある"), Water))
	{
		return false;
	}
	TestTrue(TEXT("敵の群れも宝箱も無い"), Water->EnemyGroups.Num() == 0 && Water->Chests.Num() == 0);
	FVector2D Entrance, Mid, Far;
	TestTrue(TEXT("入口・中ほど・奥の点が決まる"), EvsDungeonPlacement::TalkerSpot(Water->Layout, TEXT("entrance"), Entrance)
		&& EvsDungeonPlacement::TalkerSpot(Water->Layout, TEXT("mid"), Mid) && EvsDungeonPlacement::TalkerSpot(Water->Layout, TEXT("far"), Far));
	TestFalse(TEXT("知らない名前の点は決めない"), EvsDungeonPlacement::TalkerSpot(Water->Layout, TEXT("north"), Mid));
	EvsDungeonPlacement::TalkerSpot(Water->Layout, TEXT("mid"), Mid);
	TestTrue(TEXT("奥は中ほどより入口から遠い"), FVector2D::Distance(Entrance, Far) > 8.0 && Mid != Far);
	const TSet<FIntPoint> Reach = EvsDungeon::Reachable(Water->Layout, EvsDungeon::CellAtM(Water->Layout, Entrance));
	TestTrue(TEXT("入口から、中ほどと奥へ歩いて着ける"), Reach.Contains(EvsDungeon::CellAtM(Water->Layout, Mid)) && Reach.Contains(EvsDungeon::CellAtM(Water->Layout, Far)));
	const FEvsTownDef* Galeria = Doc.FindTown(TEXT("TWN-000008"));
	TestTrue(TEXT("ガレリアの町の外にある"), Galeria && FVector2D::Distance(EvsDungeon::BoundsCenterM(Water->Layout), Galeria->Center) > Galeria->RadiusM + 40.0);
	return true;
}

// ダンジョンを足すだけのときの置き方（DEC-306）：すでにあるダンジョンの長方形からもすき間をあけ、"peaceful" の案には敵の群れを置かない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEdpAppendTest, "Evs.Core.DungeonPlacement.Append", EdpFlags)
bool FEvsEdpAppendTest::RunTest(const FString& Parameters)
{
	FEvsDungeonPlacementRules Rules;
	FString Error;
	if (!TestTrue(TEXT("試験の表を読める：") + Error, EvsDungeonPlacement::ParseRules(EdpRulesJson, Rules, Error)))
	{
		return false;
	}
	FEvsEnemyPlacementRules EnemyRules;
	FEvsChestPlacementRules ChestRules;
	EdpSideRules(EnemyRules, ChestRules);
	FEvsWorldDoc Doc;
	FEvsGenPlan Plan;
	EdpWorld(Doc, Plan);
	TMap<FString, FEvsDungeonLayout> Layouts;
	Layouts.Add(TEXT("one"), EdpLayout());
	Layouts.Add(TEXT("two"), EdpLayout());
	const auto Flat = [](double, double) { return 20.0; };
	const FEvsDungeonPlacementResult Base = EvsDungeonPlacement::Place(Doc, Plan, Flat, Rules, EnemyRules, ChestRules, Layouts);
	if (!TestEqual(TEXT("ふつうに置くと 2 つとも置ける"), Base.Dungeons.Num(), 2))
	{
		return false;
	}
	TestTrue(TEXT("ふつうの洞窟には敵の群れがいる"), Base.Dungeons[0].EnemyGroups.Num() > 0);

	// 「two」だけを、「one」がすでに置いてあるものとして足す：one の長方形から 32m のすき間をあける。
	FEvsDungeonPlacementRules OnlyTwo = Rules;
	OnlyTwo.Dungeons.RemoveAll([](const FEvsDungeonPlanEntry& E) { return E.Key != TEXT("two"); });
	TArray<FBox2D> Existing;
	Existing.Add(EdpBox(Base.Dungeons[0].Layout));
	const FEvsDungeonPlacementResult Added = EvsDungeonPlacement::Place(Doc, Plan, Flat, OnlyTwo, EnemyRules, ChestRules, Layouts, Existing);
	if (!TestEqual(TEXT("足すものだけが置かれる"), Added.Dungeons.Num(), 1))
	{
		return false;
	}
	TestEqual(TEXT("足したのは two"), Added.Dungeons[0].Key, FString(TEXT("two")));
	TestTrue(TEXT("すでにあるダンジョンから 32m のすき間をあける"), !EdpBox(Added.Dungeons[0].Layout).ExpandBy(32.0 - 0.01).Intersect(Existing[0]));

	// peaceful：敵の群れを置かない。
	FEvsDungeonPlacementRules Peaceful = Rules;
	for (FEvsDungeonPlanEntry& E : Peaceful.Dungeons) { E.bPeaceful = true; }
	const FEvsDungeonPlacementResult Calm = EvsDungeonPlacement::Place(Doc, Plan, Flat, Peaceful, EnemyRules, ChestRules, Layouts);
	for (const FEvsWorldDungeon& D : Calm.Dungeons)
	{
		TestEqual(D.Key + TEXT(" は平和なので敵の群れが無い"), D.EnemyGroups.Num(), 0);
	}
	return true;
}

// 原作の色つきのたま（DEC-300）：みどりはユリア島の洞窟、あおはゴルゴンの迷宮の宝箱に入っている（あかはラバン城の王から。王を作るときに足す）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEdpColorOrbTest, "Evs.Core.DungeonPlacement.ColorOrbs", EdpFlags)
bool FEvsEdpColorOrbTest::RunTest(const FString& Parameters)
{
	FEvsWorldDoc Doc;
	TArray<FString> Errors;
	if (!TestTrue(TEXT("W1 を読める"), EvsWorldDocIO::Load(FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData") / TEXT("W1")), Doc, Errors)))
	{
		return false;
	}
	const TPair<const TCHAR*, const TCHAR*> Orbs[] = { { TEXT("yuria_cave"), TEXT("key_midori_no_tama") }, { TEXT("gorgon_maze"), TEXT("key_ao_no_tama") } };
	for (const TPair<const TCHAR*, const TCHAR*>& Orb : Orbs)
	{
		const FEvsWorldDungeon* Found = Doc.Dungeons.Dungeons.FindByPredicate([&Orb](const FEvsWorldDungeon& D) { return D.Key == Orb.Key; });
		int32 Count = 0;
		if (Found)
		{
			for (const FEvsWorldChest& Chest : Found->Chests)
			{
				for (const FEvsWorldChestItem& Line : Chest.Items)
				{
					Count += Line.Item == Orb.Value ? Line.Count : 0;
				}
			}
		}
		TestEqual(FString(Orb.Key) + TEXT(" の宝箱に ") + Orb.Value + TEXT(" が 1 個"), Count, 1);
	}
	return true;
}

// 説明書の地形のマス（DEC-327）：表の lava・underLake が読めること、置けないマスと歩けなくなる置き方を断ること、
// W1 の溶岩（ラゴンの神殿）は奥の部屋への道をふさぎ、地底湖（セレンの洞窟）は出口と宝箱への道をふさがないこと。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEdpSpecialCellsTest, "Evs.Core.DungeonPlacement.SpecialCells", EdpFlags)
bool FEvsEdpSpecialCellsTest::RunTest(const FString& Parameters)
{
	{
		FEvsDungeonPlacementRules Parsed;
		FString Error;
		const FString Text = TEXT("{\"dungeons\":[{\"key\":\"k\",\"name\":\"n\",\"at\":{\"x\":0,\"y\":0},\"lava\":[{\"col\":2,\"row\":3}],\"underLake\":[{\"col\":4,\"row\":1},{\"col\":5,\"row\":1}]}]}");
		if (TestTrue(TEXT("lava と underLake のある表を読める"), EvsDungeonPlacement::ParseRules(Text, Parsed, Error)) && TestEqual(TEXT("ダンジョンが 1 つ"), Parsed.Dungeons.Num(), 1))
		{
			TestTrue(TEXT("溶岩のマス"), Parsed.Dungeons[0].Lava == TArray<FIntPoint>({ FIntPoint(2, 3) }));
			TestTrue(TEXT("地底湖のマス"), Parsed.Dungeons[0].UnderLake == TArray<FIntPoint>({ FIntPoint(4, 1), FIntPoint(5, 1) }));
		}
		FEvsDungeonPlacementRules Bad;
		TestFalse(TEXT("マスに row が無いと断る"), EvsDungeonPlacement::ParseRules(TEXT("{\"dungeons\":[{\"key\":\"k\",\"name\":\"n\",\"at\":{\"x\":0,\"y\":0},\"lava\":[{\"col\":2}]}]}"), Bad, Error));
	}
	FEvsWorldDungeon Dungeon;
	Dungeon.Key = TEXT("edp");
	Dungeon.Layout = EdpLayout();
	auto Check = [&Dungeon](const TArray<FIntPoint>& Lava, const TArray<FIntPoint>& Lake, TArray<FString>& Errors)
	{
		FEvsDungeonPlanEntry Entry;
		Entry.Lava = Lava;
		Entry.UnderLake = Lake;
		return EvsDungeonPlacement::CheckSpecialCells(Dungeon, Entry, Errors);
	};
	TArray<FString> Errors;
	TestTrue(TEXT("床の溶岩と、回り道のある地底湖は通る"), Check({ FIntPoint(1, 1) }, { FIntPoint(5, 3) }, Errors));
	TestEqual(TEXT("誤りは無い"), Errors.Num(), 0);
	Errors.Reset();
	TestFalse(TEXT("壁のマスの溶岩は断る"), Check({ FIntPoint(0, 0) }, {}, Errors));
	Errors.Reset();
	TestFalse(TEXT("入口のマスの地底湖は断る"), Check({}, { FIntPoint(3, 6) }, Errors));
	Errors.Reset();
	TestFalse(TEXT("出口のマスの溶岩は断る"), Check({ FIntPoint(5, 2) }, {}, Errors));
	Errors.Reset();
	TestFalse(TEXT("溶岩と地底湖の重なりは断る"), Check({ FIntPoint(1, 1) }, { FIntPoint(1, 1) }, Errors));
	Errors.Reset();
	TestFalse(TEXT("入口の前をふさぐ地底湖は断る（出口へ歩いて着けない）"), Check({}, { FIntPoint(3, 5) }, Errors));
	TestTrue(TEXT("出口へ着けないことを示す"), Errors.ContainsByPredicate([](const FString& E) { return E.Contains(TEXT("出口")); }));
	FEvsWorldChest Chest;
	Chest.Id = TEXT("CHS-T");
	Chest.Center = EvsDungeon::CellCenterM(Dungeon.Layout, FIntPoint(1, 1));
	Dungeon.Chests.Add(Chest);
	Errors.Reset();
	TestFalse(TEXT("宝箱のマスの地底湖は断る"), Check({}, { FIntPoint(1, 1) }, Errors));
	const FEvsDungeonLayout Walled = EvsDungeonPlacement::WithLakeWalls(Dungeon.Layout, { FIntPoint(5, 3) });
	TestEqual(TEXT("地底湖のマスは歩くときは壁"), EvsDungeon::CellAt(Walled, 5, 3), EvsDungeon::Wall);
	TestEqual(TEXT("ほかのマスはそのまま"), EvsDungeon::CellAt(Walled, 1, 3), EvsDungeon::CellAt(Dungeon.Layout, 1, 3));

	// 実際の表と W1。
	FEvsDungeonPlacementRules Rules;
	FString Error;
	FEvsWorldDoc Doc;
	TArray<FString> LoadErrors;
	if (!TestTrue(TEXT("実際の置き方の表を読める"), EvsDungeonPlacement::ReadRules(EvsDungeonPlacement::DefaultRulesPath(), Rules, Error))
		|| !TestTrue(TEXT("W1 を読める"), EvsWorldDocIO::Load(FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData") / TEXT("W1")), Doc, LoadErrors)))
	{
		return false;
	}
	int32 WithSpecial = 0;
	for (const FEvsDungeonPlanEntry& Entry : Rules.Dungeons)
	{
		if (Entry.Lava.Num() == 0 && Entry.UnderLake.Num() == 0)
		{
			continue;
		}
		++WithSpecial;
		const FEvsWorldDungeon* Found = Doc.Dungeons.Dungeons.FindByPredicate([&Entry](const FEvsWorldDungeon& D) { return D.Key == Entry.Key; });
		TArray<FString> W1Errors;
		TestTrue(Entry.Key + TEXT(" が W1 にあり、溶岩と地底湖のマスが成り立つ"), Found && EvsDungeonPlacement::CheckSpecialCells(*Found, Entry, W1Errors));
		for (const FString& E : W1Errors)
		{
			AddError(E);
		}
	}
	TestEqual(TEXT("特別な地形のあるダンジョンは 2 つ"), WithSpecial, 2);
	const FEvsDungeonPlanEntry* Ragon = Rules.Find(TEXT("ragon_temple"));
	const FEvsWorldDungeon* RagonW1 = Doc.Dungeons.Dungeons.FindByPredicate([](const FEvsWorldDungeon& D) { return D.Key == TEXT("ragon_temple"); });
	if (TestTrue(TEXT("ラゴンの神殿に溶岩が 2 マス"), Ragon && RagonW1 && Ragon->Lava.Num() == 2))
	{
		// 溶岩を壁とみなすと、奥の部屋の宝箱と出口へ着けない（溶岩を通らずには奥へ行けない。利用者の答え「奥への道をふさぐ」）。
		const FEvsDungeonLayout Blocked = EvsDungeonPlacement::WithLakeWalls(RagonW1->Layout, Ragon->Lava);
		const TArray<FIntPoint> Entrances = EvsDungeon::FindCells(Blocked, EvsDungeon::Entrance);
		const TSet<FIntPoint> Reach = Entrances.Num() > 0 ? EvsDungeon::Reachable(Blocked, Entrances[0]) : TSet<FIntPoint>();
		const FEvsWorldChest* FarChest = RagonW1->Chests.FindByPredicate([](const FEvsWorldChest& C) { return C.Id == TEXT("CHS-001496"); });
		TestTrue(TEXT("溶岩を通らないと奥の宝箱 CHS-001496 へ着けない"), FarChest && !Reach.Contains(EvsDungeon::CellAtM(Blocked, FarChest->Center)));
		bool bExitReached = false;
		for (const FIntPoint& Exit : EvsDungeon::FindCells(Blocked, EvsDungeon::Exit))
		{
			bExitReached |= Reach.Contains(Exit);
		}
		TestFalse(TEXT("溶岩を通らないと出口へ着けない"), bExitReached);
	}
	const FEvsDungeonPlanEntry* Selen = Rules.Find(TEXT("selen_cave"));
	TestTrue(TEXT("セレンの洞窟に地底湖が 3 マス"), Selen && Selen->UnderLake.Num() == 3);
	return true;
}

// 階の数の欄（DEC-377）：表の "floors" と、命令の floors= を読む。書かなければ 1 階。書き間違いは断る。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEdpFloorsTest, "Evs.Core.DungeonPlacement.Floors", EdpFlags)
bool FEvsEdpFloorsTest::RunTest(const FString& Parameters)
{
	const auto Parse = [](const FString& Field, FEvsDungeonPlacementRules& Out)
	{
		FString Error;
		return EvsDungeonPlacement::ParseRules(TEXT("{\"dungeons\":[{\"key\":\"k\",\"name\":\"n\"") + Field + TEXT("}]}"), Out, Error);
	};
	FEvsDungeonPlacementRules Rules;
	TestTrue(TEXT("floors を書かなければ 1 階"), Parse(TEXT(""), Rules) && Rules.Dungeons[0].Floors == 1);
	TestTrue(TEXT("floors 3 を読む"), Parse(TEXT(",\"floors\":3"), Rules) && Rules.Dungeons[0].Floors == 3);
	for (const TCHAR* Bad : { TEXT("0"), TEXT("-1"), TEXT("2.5"), TEXT("\"2\""), TEXT("null"), TEXT("true"), TEXT("3000000000") })
	{
		FEvsDungeonPlacementRules Unused;
		TestFalse(FString::Printf(TEXT("floors %s は断る"), Bad), Parse(FString(TEXT(",\"floors\":")) + Bad, Unused));
	}
	int32 Floors = 7;
	TestTrue(TEXT("命令の値 2 を読む"), EvsDungeonPlacement::ParseFloors(TEXT("2"), Floors) && Floors == 2);
	for (const TCHAR* Bad : { TEXT(""), TEXT("0"), TEXT("-2"), TEXT("2.5"), TEXT("2f"), TEXT("二"), TEXT("99999999999999999999") })
	{
		TestFalse(FString::Printf(TEXT("命令の値「%s」は断る"), Bad), EvsDungeonPlacement::ParseFloors(Bad, Floors));
	}
	TestEqual(TEXT("断ったときは、前の値を変えない"), Floors, 2);
	return true;
}

namespace
{
	// 入口（西）→ 通路 (1,1) → 部屋 (2,1) → 通路 (3,1) → 部屋 (4,1) → 出口 (5,1)。部屋 (2,1) の南の通路 (2,2) の先に、行き止まりの奥の部屋。
	FEvsDungeonLayout EdpGateLayout()
	{
		FEvsDungeonLayout Layout;
		Layout.Id = TEXT("edp_gate");
		Layout.Width = 7;
		Layout.Height = 5;
		Layout.CellM = 8.0;
		Layout.Rows = { TEXT("#######"), TEXT("E+.+.X#"), TEXT("##+####"), TEXT("##..###"), TEXT("#######") };
		return Layout;
	}
}

// 2 つ目からの関門（DEC-358(8)）：決まったマスに、決まった鍵の鍵穴を足す。守る物の無い所には置かない。二度目は足さない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEdpExtraGatesTest, "Evs.Core.DungeonPlacement.ExtraGates", EdpFlags)
bool FEvsEdpExtraGatesTest::RunTest(const FString& Parameters)
{
	const FString Json = TEXT("{\"dungeons\":[{\"key\":\"g\",\"name\":\"奥の扉\",\"gate\":\"key_a\",\"extraGates\":[{\"item\":\"key_b\",\"col\":3,\"row\":1},{\"item\":\"key_c\",\"col\":2,\"row\":2}]}]}");
	FEvsDungeonPlacementRules Rules;
	FString Error;
	if (!TestTrue(TEXT("extraGates のある表を読める：") + Error, EvsDungeonPlacement::ParseRules(Json, Rules, Error)) || !TestEqual(TEXT("関門は 2 つ"), Rules.Dungeons[0].ExtraGates.Num(), 2))
	{
		return false;
	}
	const FEvsDungeonPlanEntry& Entry = Rules.Dungeons[0];
	TestTrue(TEXT("品とマスを読む"), Entry.ExtraGates[1].Item == TEXT("key_c") && Entry.ExtraGates[1].Cell == FIntPoint(2, 2));
	for (const TCHAR* Bad : { TEXT("null"), TEXT("{}"), TEXT("[1]"), TEXT("[{\"col\":1,\"row\":1}]"), TEXT("[{\"item\":\"\",\"col\":1,\"row\":1}]"), TEXT("[{\"item\":\"key_b\",\"col\":1}]") })
	{
		FEvsDungeonPlacementRules Unused;
		TestFalse(FString::Printf(TEXT("extraGates %s は断る"), Bad), EvsDungeonPlacement::ParseRules(FString(TEXT("{\"dungeons\":[{\"key\":\"g\",\"name\":\"n\",\"extraGates\":")) + Bad + TEXT("}]}"), Unused, Error));
	}

	const auto GateAt = [](const FEvsWorldDungeon& D, const TCHAR* Id) -> const FEvsWorldGimmick*
	{
		return D.Gimmicks.FindByPredicate([Id](const FEvsWorldGimmick& G) { return G.Id == Id; });
	};
	FEvsWorldDungeon Dungeon;
	Dungeon.Key = Entry.Key;
	Dungeon.Name = Entry.Name;
	Dungeon.Kind = TEXT("cave");
	Dungeon.Layout = EdpGateLayout();
	EvsDungeon::PlaceEntranceAt(Dungeon.Layout, FVector2D(-300.0, 200.0));
	const FEvsWorldDungeon Empty = Dungeon;
	TArray<FEvsEnemyPlacementSkip> Skipped;
	EvsDungeonPlacement::PlaceGimmick(Dungeon, Entry, Skipped);
	TestTrue(TEXT("入口の関門と、決まったマスの関門 2 つが付き、飛ばしたものは無い"), Dungeon.Gimmicks.Num() == 3 && Skipped.Num() == 0);
	const FEvsWorldGimmick* First = GateAt(Dungeon, TEXT("gate1"));
	const FEvsWorldGimmick* Second = GateAt(Dungeon, TEXT("gate2"));
	const FEvsWorldGimmick* Third = GateAt(Dungeon, TEXT("gate3"));
	if (!TestTrue(TEXT("Id は gate1・gate2・gate3"), First && Second && Third))
	{
		return false;
	}
	TestTrue(TEXT("それぞれの鍵が違う"), First->Item == TEXT("key_a") && Second->Item == TEXT("key_b") && Third->Item == TEXT("key_c"));
	TestTrue(TEXT("決まったマスに付く"), Second->Col == 3 && Second->Row == 1 && Third->Col == 2 && Third->Row == 2);
	TArray<FString> Errors;
	TestTrue(TEXT("形が正しい"), EvsDungeonGimmick::Validate(Dungeon.Layout, Dungeon.Gimmicks, Errors));
	TestTrue(TEXT("鍵がそろえば解ける"), EvsDungeonGimmick::Solvable(Dungeon.Layout, Dungeon.Gimmicks, { TEXT("key_a"), TEXT("key_b") }));
	TestFalse(TEXT("2 つ目の鍵が無ければ、出口へ着けない"), EvsDungeonGimmick::Solvable(Dungeon.Layout, Dungeon.Gimmicks, { TEXT("key_a"), TEXT("key_c") }));
	TestEqual(TEXT("二度目は足さない"), EvsDungeonPlacement::PlaceExtraGates(Dungeon, Entry, Skipped), 0);
	TestTrue(TEXT("二度目は、理由も残さず、いまの仕掛けのまま"), Skipped.Num() == 0 && Dungeon.Gimmicks.Num() == 3);

	// 置けないマス：理由を残し、後ろの関門の Id はずれない。
	const auto TryCell = [&Empty](const FEvsDungeonLayout& Layout, const FIntPoint& Cell, TArray<FEvsEnemyPlacementSkip>& Out)
	{
		FEvsDungeonPlanEntry One;
		One.Key = TEXT("g");
		One.ExtraGates.Add({ TEXT("key_b"), Cell });
		One.Lava.Add(FIntPoint(3, 1));
		FEvsWorldDungeon Work = Empty;
		Work.Layout = Layout;
		return EvsDungeonPlacement::PlaceExtraGates(Work, One, Out);
	};
	for (const FIntPoint& Cell : { FIntPoint(2, 1), FIntPoint(0, 0), FIntPoint(-1, 1), FIntPoint(99, 99), FIntPoint(0, 1), FIntPoint(5, 1) })
	{
		TArray<FEvsEnemyPlacementSkip> Out;
		TestTrue(FString::Printf(TEXT("通路でないマス（%d, %d）には置かず、理由を残す"), Cell.X, Cell.Y), TryCell(EdpGateLayout(), Cell, Out) == 0 && Out.Num() == 1 && Out[0].Reason.Contains(TEXT("通路")));
	}
	TArray<FEvsEnemyPlacementSkip> LavaOut;
	TestTrue(TEXT("溶岩と同じ通路には置かない"), TryCell(EdpGateLayout(), FIntPoint(3, 1), LavaOut) == 0 && LavaOut.Num() == 1 && LavaOut[0].Reason.Contains(TEXT("溶岩")));
	TArray<FEvsEnemyPlacementSkip> LoopOut;
	TestTrue(TEXT("回り道のある通路には置かない（守る物が無い）"), TryCell(EdpLayout(), FIntPoint(5, 3), LoopOut) == 0 && LoopOut.Num() == 1 && LoopOut[0].Reason.Contains(TEXT("別の道")));
	FEvsDungeonPlanEntry Mixed = Entry;
	Mixed.Gate.Reset();
	Mixed.ExtraGates[0].Cell = FIntPoint(2, 1);	// 部屋：置けない
	FEvsWorldDungeon MixedDungeon = Empty;
	TArray<FEvsEnemyPlacementSkip> MixedOut;
	EvsDungeonPlacement::PlaceGimmick(MixedDungeon, Mixed, MixedOut);
	TestTrue(TEXT("1 つ目が置けなくても、2 つ目の Id は gate3 のまま"), MixedDungeon.Gimmicks.Num() == 1 && GateAt(MixedDungeon, TEXT("gate3")) != nullptr && MixedOut.Num() == 1);

	// 命令 placeGimmicks：いまある世界のダンジョンに足す。もう付いている世界では何も足さない（dry：書かずに、置いた数だけを見る）。
	const FString Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Work") / TEXT("TestOut") / TEXT("Edp") / TEXT("ExtraGates"));
	IFileManager::Get().DeleteDirectory(*Root, false, true);
	const FString RulesPath = Root / TEXT("rules.json");
	TestTrue(TEXT("試験の表を書ける"), FFileHelper::SaveStringToFile(Json, *RulesPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));
	const auto PlacedBy = [&](const TCHAR* WorldId, const FEvsWorldDungeon& Start) -> int32
	{
		FEvsWorldDoc Doc;
		FEvsGenPlan Plan;
		EdpWorld(Doc, Plan);
		Doc.World.WorldId = WorldId;
		Doc.Towns.Reset();
		FString DungeonId, AddError;
		TArray<FString> SaveErrors;
		if (!TestTrue(FString(TEXT("試験の世界を書ける：")) + WorldId, EvsWorldEdit::AddDungeon(Doc, Start, DungeonId, AddError) && EvsWorldDocIO::Save(Root / WorldId, Doc, SaveErrors)))
		{
			return INDEX_NONE;
		}
		TMap<FString, FString> Args;
		Args.Add(TEXT("world"), WorldId);
		Args.Add(TEXT("op"), TEXT("placeGimmicks"));
		Args.Add(TEXT("rules"), RulesPath);
		Args.Add(TEXT("dry"), TEXT("1"));
		const FEvsCliResult Run = EvsWorldCli::Run(Root, Args);
		int32 Placed = INDEX_NONE;
		return Run.Report.IsValid() && Run.Report->TryGetNumberField(TEXT("placed"), Placed) ? Placed : INDEX_NONE;
	};
	TestEqual(TEXT("仕掛けの無い世界には、関門を 3 つ付ける"), PlacedBy(TEXT("EDPGATE1"), Empty), 3);
	TestEqual(TEXT("もう付いている世界には、何も足さない"), PlacedBy(TEXT("EDPGATE2"), Dungeon), 0);
	return true;
}

// 出口の先の口から入る印と、入った人が立つマス（DEC-413(2)）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEdpBackEntranceTest, "Evs.Core.DungeonPlacement.BackEntrance", EdpFlags)
bool FEvsEdpBackEntranceTest::RunTest(const FString& Parameters)
{
	FEvsDungeonPlacementRules Rules;
	FString Error;
	const FString Both = TEXT("{\"searchRadiusM\":300,\"searchStepM\":8,\"dungeons\":[{\"key\":\"a\",\"name\":\"A\",\"exitTo\":{\"x\":900,\"y\":-900},\"enterFromExit\":true},{\"key\":\"b\",\"name\":\"B\",\"exitTo\":{\"x\":-900,\"y\":-900}}]}");
	if (!TestTrue(TEXT("enterFromExit のある表を読める：") + Error, EvsDungeonPlacement::ParseRules(Both, Rules, Error)))
	{
		return false;
	}
	TestTrue(TEXT("書いたものだけが、口からも入れる"), Rules.Dungeons[0].bEnterFromExit && !Rules.Dungeons[1].bEnterFromExit);
	FEvsDungeonPlacementRules Unused;
	TestFalse(TEXT("出口の先が無いのに書いたら断る"), EvsDungeonPlacement::ParseRules(TEXT("{\"dungeons\":[{\"key\":\"a\",\"name\":\"A\",\"enterFromExit\":true}]}"), Unused, Error));
	FEvsEnemyPlacementRules EnemyRules;
	FEvsChestPlacementRules ChestRules;
	EdpSideRules(EnemyRules, ChestRules);
	FEvsWorldDoc Doc;
	FEvsGenPlan Plan;
	EdpWorld(Doc, Plan);
	TMap<FString, FEvsDungeonLayout> Layouts;
	Layouts.Add(TEXT("a"), EdpLayout());
	Layouts.Add(TEXT("b"), EdpLayout());
	const FEvsDungeonPlacementResult R = EvsDungeonPlacement::Place(Doc, Plan, [](double, double) { return 20.0; }, Rules, EnemyRules, ChestRules, Layouts);
	TestTrue(TEXT("印は、置いたダンジョンへ写る"), R.Dungeons.Num() == 2 && R.Dungeons[0].bEnterFromExit && !R.Dungeons[1].bEnterFromExit);

	// 出口は (5,2)。隣は、北 (5,1) と西 (4,2) が部屋、南 (5,3) が通路、東は壁。
	FEvsWorldDungeon Dungeon;
	Dungeon.Layout = EdpLayout();
	const auto Pick = [&Dungeon](const TArray<FIntPoint>& Lava, const TArray<FIntPoint>& Lake)
	{
		FIntVector Cell(-1, -1, -1);
		return EvsDungeonPlacement::BackEntranceCell(Dungeon, Lava, Lake, Cell) ? Cell : FIntVector(-1, -1, -1);
	};
	TestTrue(TEXT("何も無ければ、北の部屋の床"), Pick({}, {}) == FIntVector(5, 1, 0));
	TestTrue(TEXT("溶岩を避ける"), Pick({ FIntPoint(5, 1) }, {}) == FIntVector(4, 2, 0));
	FEvsWorldEnemyGroup Group;
	Group.Center = EvsDungeon::CellCenterM(Dungeon.Layout, FIntPoint(5, 1));
	Dungeon.EnemyGroups.Add(Group);
	TestTrue(TEXT("敵の群れを避ける"), Pick({}, {}) == FIntVector(4, 2, 0));
	TestTrue(TEXT("地底湖には立たせず、残る通路へ"), Pick({}, { FIntPoint(5, 1), FIntPoint(4, 2) }) == FIntVector(5, 3, 0));
	FEvsWorldGimmick Lock;
	Lock.Id = TEXT("lock1");
	Lock.Kind = EvsDungeonGimmick::Lock;
	Lock.Col = 5;
	Lock.Row = 3;
	Lock.Item = TEXT("tool_kagi");
	Dungeon.Gimmicks.Add(Lock);
	TestTrue(TEXT("残りが鍵穴だけなら、立てる所は無い"), Pick({}, { FIntPoint(5, 1), FIntPoint(4, 2) }) == FIntVector(-1, -1, -1));
	Dungeon.Layout.Rows[2][5] = EvsDungeon::Room;
	TestTrue(TEXT("出口の無い並びでは、立てる所は無い"), Pick({}, {}) == FIntVector(-1, -1, -1));
	return true;
}

#endif
