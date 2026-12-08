// 世界の宝箱（chests.json。DEC-289）の試験：読み書きの往復、形の確かめ、足す編集、品の検査、街道ぞいへ置く道具。ワールドに触れない。
// 試験の出力は Work/TestOut の下だけに書く（正本の WorldData は読むだけで、書き換えない）。
// 注意：まとめ読み込みで名前がぶつからないよう、補助の名前には Ewc の頭を付ける。
#include "Misc/AutomationTest.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "EvsChestPlacement.h"
#include "EvsWalkGrid.h"
#include "EvsWorldChestCheck.h"
#include "EvsWorldDoc.h"
#include "EvsWorldEdit.h"
#include "EvsWorldGen.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EwcFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	FEvsWorldDoc EwcMakeDoc()
	{
		FEvsWorldDoc Doc;
		Doc.World.WorldId = TEXT("EWCTEST");
		Doc.World.Name = TEXT("宝箱の試験");
		Doc.World.Seed = 4243;
		Doc.World.SizeM = 4032;
		Doc.World.NextSerial = 1;
		return Doc;
	}

	FString EwcOutDir(const TCHAR* Name)
	{
		return FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Work") / TEXT("TestOut") / TEXT("Ewc") / Name);
	}

	FEvsWorldChestItem EwcLine(const TCHAR* Item, int32 Count)
	{
		FEvsWorldChestItem Line;
		Line.Item = Item;
		Line.Count = Count;
		return Line;
	}

	const TCHAR* EwcRulesJson = TEXT(R"({
  "roadFractions": [0.5],
  "townChests": true,
  "townDistanceM": 25,
  "townClearanceM": 15,
  "tiers": [
    { "tier": 1, "items": [ { "item": "potion", "min": 1, "max": 3 }, { "item": "antidote", "min": 2, "max": 2 } ] },
    { "tier": 2, "items": [ { "item": "ball_boa", "min": 1, "max": 1 } ] }
  ]
})");

	FEvsTownDef EwcTown(const TCHAR* Id, const TCHAR* Name, double X, double Y)
	{
		FEvsTownDef Town;
		Town.Id = Id;
		Town.Name = Name;
		Town.Center = FVector2D(X, Y);
		Town.RadiusM = 30.0;
		return Town;
	}

	// 町 A「始まり」(0,0) と町 B「港」(300,0) を街道 C1 で結び、町 L「離れ」(0,500) は街道なし。
	void EwcWorld(FEvsWorldDoc& OutDoc, FEvsGenPlan& OutPlan)
	{
		OutDoc = FEvsWorldDoc();
		OutDoc.Towns.Add(EwcTown(TEXT("A"), TEXT("始まり"), 0.0, 0.0));
		OutDoc.Towns.Add(EwcTown(TEXT("B"), TEXT("港"), 300.0, 0.0));
		OutDoc.Towns.Add(EwcTown(TEXT("L"), TEXT("離れ"), 0.0, 500.0));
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

	double EwcFlat(double, double)
	{
		return 0.0;
	}
}

// 読み書きの往復：宝箱を書くと chests.json ができ、読み直すと同じ。宝箱が無ければファイルを書かず、古いものは消す。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEwcRoundTripTest, "Evs.Core.WorldChests.RoundTrip", EwcFlags)
bool FEvsEwcRoundTripTest::RunTest(const FString& Parameters)
{
	const FString Dir = EwcOutDir(TEXT("RoundTrip"));
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	FEvsWorldDoc Doc = EwcMakeDoc();
	FString A, B, Error;
	TestTrue(TEXT("宝箱 A を足せる"), EvsWorldEdit::AddChest(Doc, { EwcLine(TEXT("potion"), 3) }, FVector2D(120.0, 40.0), A, Error));
	TestTrue(TEXT("宝箱 B を足せる（2 行）"), EvsWorldEdit::AddChest(Doc, { EwcLine(TEXT("antidote"), 1), EwcLine(TEXT("ball_boa"), 2) }, FVector2D(-60.5, 180.25), B, Error));
	TestTrue(TEXT("ID が付く（頭 CHS-）"), A.StartsWith(TEXT("CHS-")) && B.StartsWith(TEXT("CHS-")) && A != B);

	TArray<FString> Errors;
	if (!TestTrue(FString::Printf(TEXT("書ける %s"), *FString::Join(Errors, TEXT(" / "))), EvsWorldDocIO::Save(Dir, Doc, Errors)))
	{
		return false;
	}
	TestTrue(TEXT("宝箱があれば chests.json ができる"), FPaths::FileExists(Dir / TEXT("chests.json")));
	FEvsWorldDoc Loaded;
	Errors.Reset();
	if (!TestTrue(FString::Printf(TEXT("読み直せる %s"), *FString::Join(Errors, TEXT(" / "))), EvsWorldDocIO::Load(Dir, Loaded, Errors)))
	{
		return false;
	}
	TestEqual(TEXT("宝箱の数が同じ"), Loaded.Chests.Chests.Num(), 2);
	if (Loaded.Chests.Chests.Num() == 2)
	{
		for (int32 Index = 0; Index < 2; ++Index)
		{
			const FEvsWorldChest& X = Doc.Chests.Chests[Index];
			const FEvsWorldChest& Y = Loaded.Chests.Chests[Index];
			bool bSame = X.Id == Y.Id && X.Center.Equals(Y.Center, 1e-6) && X.Items.Num() == Y.Items.Num();
			for (int32 L = 0; bSame && L < X.Items.Num(); ++L)
			{
				bSame = X.Items[L].Item == Y.Items[L].Item && X.Items[L].Count == Y.Items[L].Count;
			}
			TestTrue(FString::Printf(TEXT("宝箱 %d の項目が往復で変わらない"), Index), bSame);
		}
	}

	Doc.Chests.Chests.Reset();
	Errors.Reset();
	TestTrue(TEXT("宝箱の無い文書を書ける"), EvsWorldDocIO::Save(Dir, Doc, Errors));
	TestFalse(TEXT("宝箱が無ければ、古い chests.json を消す"), FPaths::FileExists(Dir / TEXT("chests.json")));
	FEvsWorldDoc Empty;
	Errors.Reset();
	TestTrue(TEXT("読み直せる（宝箱なし）"), EvsWorldDocIO::Load(Dir, Empty, Errors));
	TestEqual(TEXT("宝箱が無い"), Empty.Chests.Chests.Num(), 0);
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	return true;
}

// 形の確かめと足す編集：正しくない宝箱は、足すのも読み書きも断る。品が items.json に無いことは検査（CHK-C1）が誤りにする。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEwcValidateTest, "Evs.Core.WorldChests.Validate", EwcFlags)
bool FEvsEwcValidateTest::RunTest(const FString& Parameters)
{
	FEvsWorldDoc Good = EwcMakeDoc();
	FString Id, Error;
	TestTrue(TEXT("正しい宝箱は足せる"), EvsWorldEdit::AddChest(Good, { EwcLine(TEXT("potion"), 2) }, FVector2D(10.0, 10.0), Id, Error));
	TArray<FString> Errors;
	TestTrue(TEXT("正しい宝箱は通る"), EvsWorldDocOps::Validate(Good, Errors));

	// 足す編集は、中身が空・個数が範囲外・品が空・世界の外を断り、文書を変えない。
	{
		FEvsWorldDoc Doc = Good;
		const int32 Before = Doc.Chests.Chests.Num();
		FString NewId;
		TestFalse(TEXT("中身が空の宝箱は足さない"), EvsWorldEdit::AddChest(Doc, {}, FVector2D(0.0, 0.0), NewId, Error));
		TestFalse(TEXT("個数 0 は足さない"), EvsWorldEdit::AddChest(Doc, { EwcLine(TEXT("potion"), 0) }, FVector2D(0.0, 0.0), NewId, Error));
		TestFalse(TEXT("個数 100 は足さない"), EvsWorldEdit::AddChest(Doc, { EwcLine(TEXT("potion"), 100) }, FVector2D(0.0, 0.0), NewId, Error));
		TestFalse(TEXT("品の空は足さない"), EvsWorldEdit::AddChest(Doc, { EwcLine(TEXT(""), 1) }, FVector2D(0.0, 0.0), NewId, Error));
		TestFalse(TEXT("世界の外は足さない"), EvsWorldEdit::AddChest(Doc, { EwcLine(TEXT("potion"), 1) }, FVector2D(2100.0, 0.0), NewId, Error));
		TestEqual(TEXT("断ったときは文書が変わらない"), Doc.Chests.Chests.Num(), Before);
	}

	auto Rejects = [&](const TCHAR* What, TFunctionRef<void(FEvsWorldChest&)> Break, const TCHAR* Needle)
	{
		FEvsWorldDoc Bad = Good;
		Break(Bad.Chests.Chests[0]);
		TArray<FString> BadErrors;
		TestFalse(FString::Printf(TEXT("%s：断る"), What), EvsWorldDocOps::Validate(Bad, BadErrors));
		TestTrue(FString::Printf(TEXT("%s：理由に %s が出る（%s）"), What, Needle, *FString::Join(BadErrors, TEXT(" / "))), FString::Join(BadErrors, TEXT(" / ")).Contains(Needle));
	};
	Rejects(TEXT("中身が空"), [](FEvsWorldChest& C) { C.Items.Reset(); }, TEXT("items"));
	Rejects(TEXT("個数が 0"), [](FEvsWorldChest& C) { C.Items[0].Count = 0; }, TEXT("count"));
	Rejects(TEXT("個数が 100"), [](FEvsWorldChest& C) { C.Items[0].Count = 100; }, TEXT("count"));
	Rejects(TEXT("品が空"), [](FEvsWorldChest& C) { C.Items[0].Item.Reset(); }, TEXT("品の id"));
	Rejects(TEXT("世界の外"), [](FEvsWorldChest& C) { C.Center = FVector2D(2100.0, 0.0); }, TEXT("世界の範囲の外"));
	Rejects(TEXT("名前が空"), [](FEvsWorldChest& C) { C.Id.Reset(); }, TEXT("ID が空"));
	FEvsWorldDoc Dup = Good;
	const FEvsWorldChest Copy = Dup.Chests.Chests[0];
	Dup.Chests.Chests.Add(Copy);
	Errors.Reset();
	TestFalse(TEXT("名前の重複は断る"), EvsWorldDocOps::Validate(Dup, Errors));

	// 品の検査：品の表に無い品は誤り（CHK-C1）。表を読めなければ「確かめていない」注意を 1 件。宝箱が無ければ何も出さない。
	FEvsWorldDoc Unknown = Good;
	Unknown.Chests.Chests[0].Items.Add(EwcLine(TEXT("no_such_item"), 1));
	const TSet<FString> Known = { TEXT("potion") };
	const TArray<FEvsCheckIssue> Issues = EvsWorldChestCheck::Check(Unknown, &Known);
	TestEqual(TEXT("無い品は 1 件の誤り"), Issues.Num(), 1);
	TestTrue(TEXT("誤りは CHK-C1 で、その宝箱を指す"), Issues.Num() == 1 && Issues[0].CheckId == TEXT("CHK-C1") && Issues[0].Severity == EEvsCheckSeverity::Error && Issues[0].TargetId == Id);
	TestEqual(TEXT("表にある品だけなら何も出さない"), EvsWorldChestCheck::Check(Good, &Known).Num(), 0);
	const TArray<FEvsCheckIssue> Unread = EvsWorldChestCheck::Check(Good, nullptr);
	TestTrue(TEXT("表を読めなければ注意を 1 件"), Unread.Num() == 1 && Unread[0].Severity == EEvsCheckSeverity::Warning);
	TestEqual(TEXT("宝箱が無ければ何も出さない"), EvsWorldChestCheck::Check(EwcMakeDoc(), nullptr).Num(), 0);
	TSet<FString> RealIds;
	TestTrue(TEXT("本物の items.json を読める：") + Error, EvsWorldChestCheck::ReadItemIds(EvsWorldChestCheck::DefaultItemsPath(), RealIds, Error));
	TestTrue(TEXT("本物の品の表に がんやく（potion）がある"), RealIds.Contains(TEXT("potion")));
	return true;
}

// 置き方の表：読めることと、正しくない表を断ること。本物の表（GameData/world_chest_plan.json）も読めて、品は items.json にある。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEwcRulesTest, "Evs.Core.ChestPlacement.Rules", EwcFlags)
bool FEvsEwcRulesTest::RunTest(const FString& Parameters)
{
	FEvsChestPlacementRules Rules;
	FString Error;
	TestTrue(TEXT("試験の表が読める：") + Error, EvsChestPlacement::ParseRules(EwcRulesJson, Rules, Error));
	TestEqual(TEXT("段は 2 つ"), Rules.Tiers.Num(), 2);
	TestEqual(TEXT("街道の点は 1 つ"), Rules.RoadFractions.Num(), 1);

	struct FBad { const TCHAR* Json; const TCHAR* Why; };
	const FBad Bad[] = {
		{ TEXT("{ }"), TEXT("tiers が無い") },
		{ TEXT(R"({ "tiers": [ { "tier": 1, "items": [] }, { "tier": 1, "items": [] } ] })"), TEXT("同じ段が 2 度ある") },
		{ TEXT(R"({ "tiers": [ { "tier": 1, "items": [ { "item": "potion", "min": 3, "max": 1 } ] } ] })"), TEXT("個数の範囲が逆") },
		{ TEXT(R"({ "tiers": [ { "tier": 1, "items": [ { "item": "potion", "min": 1, "max": 100 } ] } ] })"), TEXT("個数が 99 を超える") },
		{ TEXT(R"({ "tiers": [ { "tier": 1, "items": [ { "item": "", "min": 1, "max": 1 } ] } ] })"), TEXT("品が空") },
		{ TEXT(R"({ "tiers": [ { "tier": 1, "items": [] } ], "roadFractions": [0] })"), TEXT("街道の割合が 0〜1 の外") },
	};
	for (const FBad& B : Bad)
	{
		FEvsChestPlacementRules Out;
		FString BadError;
		TestFalse(FString::Printf(TEXT("%s表は断る"), B.Why), EvsChestPlacement::ParseRules(B.Json, Out, BadError));
		TestFalse(FString::Printf(TEXT("%s：断る理由がある"), B.Why), BadError.IsEmpty());
	}

	FEvsChestPlacementRules Real;
	TSet<FString> ItemIds;
	if (TestTrue(TEXT("本物の表が読める：") + Error, EvsChestPlacement::ReadRules(EvsChestPlacement::DefaultRulesPath(), Real, Error))
		&& TestTrue(TEXT("本物の items.json を読める"), EvsWorldChestCheck::ReadItemIds(EvsWorldChestCheck::DefaultItemsPath(), ItemIds, Error)))
	{
		for (const FEvsChestTier& Tier : Real.Tiers)
		{
			TestTrue(FString::Printf(TEXT("段 %d に中身の候補がある"), Tier.Tier), Tier.Items.Num() > 0);
			for (const FEvsChestCandidate& C : Tier.Items)
			{
				TestTrue(FString::Printf(TEXT("段 %d の品 %s は items.json にある"), Tier.Tier, *C.Item), ItemIds.Contains(C.Item));
				TestFalse(FString::Printf(TEXT("段 %d の品 %s は貴重品でない（2 つ手に入らないように）"), Tier.Tier, *C.Item), C.Item.StartsWith(TEXT("key_")));
			}
		}
	}
	return true;
}

// 置く道具：街道の真ん中に 1 つ、町ごとに町の外へ 1 つ。中身は近い町の段の候補から。同じ入力なら同じ結果。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEwcPlaceTest, "Evs.Core.ChestPlacement.Place", EwcFlags)
bool FEvsEwcPlaceTest::RunTest(const FString& Parameters)
{
	FEvsChestPlacementRules Rules;
	FString Error;
	EvsChestPlacement::ParseRules(EwcRulesJson, Rules, Error);
	const TMap<FString, int32> TownTiers = { { TEXT("始まり"), 1 }, { TEXT("港"), 2 }, { TEXT("離れ"), 2 } };
	FEvsWorldDoc Doc;
	FEvsGenPlan Plan;
	EwcWorld(Doc, Plan);
	const FEvsWalkGrid Grid = EvsWalkGrid::BuildWalkGridWithHeight(Doc, Plan, EwcFlat);
	const FEvsChestPlacementResult R = EvsChestPlacement::Place(Doc, Plan, Grid, Rules, TownTiers);

	TestEqual(TEXT("宝箱は 4（街道 1・町 3）"), R.Chests.Num(), 4);
	TestEqual(TEXT("飛ばした所は無い"), R.Skipped.Num(), 0);
	if (R.Chests.Num() != 4) { return false; }

	// 街道の真ん中（x≈150）。近い町は出発の町 A「始まり」なので段 1 の候補。
	const FEvsWorldChest& Road = R.Chests[0];
	TestTrue(TEXT("1 つ目は街道の真ん中の近く"), FVector2D::Distance(Road.Center, FVector2D(150.0, 0.0)) <= 2.0);
	TestTrue(TEXT("中身は 1 行"), Road.Items.Num() == 1);
	if (Road.Items.Num() == 1)
	{
		const FEvsWorldChestItem& L = Road.Items[0];
		TestTrue(TEXT("段 1 の品と個数：") + L.Item, (L.Item == TEXT("potion") && L.Count >= 1 && L.Count <= 3) || (L.Item == TEXT("antidote") && L.Count == 2));
	}
	// 町の宝箱（町の ID の順：A・B・L）。世界の中心と反対の向きへ、町の円の縁から 25m。中心にある町 A は +x の向き。
	TestTrue(TEXT("町 A の宝箱は (55,0) の近く"), FVector2D::Distance(R.Chests[1].Center, FVector2D(55.0, 0.0)) <= 2.0);
	TestTrue(TEXT("町 B の宝箱は (355,0) の近く"), FVector2D::Distance(R.Chests[2].Center, FVector2D(355.0, 0.0)) <= 2.0);
	TestTrue(TEXT("町 L の宝箱は (0,555) の近く"), FVector2D::Distance(R.Chests[3].Center, FVector2D(0.0, 555.0)) <= 2.0);
	TestTrue(TEXT("段 2 の町 L の宝箱は ボアのたね 1 つ"), R.Chests[3].Items.Num() == 1 && R.Chests[3].Items[0].Item == TEXT("ball_boa") && R.Chests[3].Items[0].Count == 1);
	for (const FEvsWorldChest& C : R.Chests)
	{
		TestTrue(TEXT("名前は空のまま返す"), C.Id.IsEmpty());
		for (const FEvsTownDef& Town : Doc.Towns)
		{
			TestTrue(FString::Printf(TEXT("宝箱は町 %s の円から 15m 以上離れる"), *Town.Id), FVector2D::Distance(C.Center, Town.Center) >= Town.RadiusM + 15.0 - 0.01);
		}
	}

	// 同じ入力からは同じ結果。
	const FEvsChestPlacementResult Again = EvsChestPlacement::Place(Doc, Plan, Grid, Rules, TownTiers);
	bool bSame = Again.Chests.Num() == R.Chests.Num();
	for (int32 I = 0; bSame && I < R.Chests.Num(); ++I)
	{
		bSame = Again.Chests[I].Center.Equals(R.Chests[I].Center) && Again.Chests[I].Items[0].Item == R.Chests[I].Items[0].Item && Again.Chests[I].Items[0].Count == R.Chests[I].Items[0].Count;
	}
	TestTrue(TEXT("同じ入力からは同じ宝箱"), bSame);

	// 段の無い町は置かず、町の宝箱を切ると街道の 1 つだけ。
	{
		const TMap<FString, int32> OnlyStart = { { TEXT("始まり"), 1 } };
		const FEvsChestPlacementResult S = EvsChestPlacement::Place(Doc, Plan, Grid, Rules, OnlyStart);
		TestEqual(TEXT("段のある町は A だけ：街道 1 と町 A の 2"), S.Chests.Num(), 2);
		FEvsChestPlacementRules NoTown = Rules;
		NoTown.bTownChests = false;
		TestEqual(TEXT("町の宝箱を切ると街道の 1 つだけ"), EvsChestPlacement::Place(Doc, Plan, Grid, NoTown, TownTiers).Chests.Num(), 1);
		FEvsChestPlacementRules Empty = Rules;
		Empty.Tiers[0].Items.Reset();
		const FEvsChestPlacementResult E = EvsChestPlacement::Place(Doc, Plan, Grid, Empty, TownTiers);
		TestTrue(TEXT("中身の無い段の所は飛ばし、理由を残す"), E.Skipped.ContainsByPredicate([](const FEvsEnemyPlacementSkip& X) { return X.Reason.Contains(TEXT("中身がありません")); }));
	}
	return true;
}

#endif
