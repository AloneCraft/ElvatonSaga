// 倒した敵の落とし物（利用者の決定 2026-12-06「落とす（確率は仮で一律）」）の受入の試験。画面なし。
// 確かめるのは外から見える結果だけ：落とすかどうか・持ち物に入るか・データの検査の文。
// 倒したときの流れ（お知らせ・お金・持ち物）は EvsBattleAcceptanceTests.cpp の Evs.Game.Drop.Acceptance.Kill で確かめる。
#include "Misc/AutomationTest.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsDropAcceptance
{
	const EAutomationTestFlags DrpFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	int32 DrpCountDrops(int64 Seed, int32 Count, float Chance)
	{
		int32 Dropped = 0;
		for (int32 Index = 1; Index <= Count; ++Index)
		{
			Dropped += EvsDrop::Rolls(Seed, Index, Chance) ? 1 : 0;
		}
		return Dropped;
	}

	FEvsUnitTypeDef DrpType(const TCHAR* Id, const TCHAR* DropName, const TCHAR* DropId)
	{
		FEvsUnitTypeDef Type;
		Type.Id = Id;
		Type.DropItem = DropName;
		Type.DropItemId = DropId;
		return Type;
	}
}

// 確率どおりに落ちる：多数回で 1/8 付近、種を固定すれば決まった回数、同じ種なら同じ結果。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDropChanceAcceptanceTest, "Evs.Game.Drop.Acceptance.Chance", EvsDropAcceptance::DrpFlags)
bool FEvsDropChanceAcceptanceTest::RunTest(const FString& Parameters)
{
	using namespace EvsDropAcceptance;
	TestEqual(TEXT("既定の確率は 1/8【仮】"), EvsDrop::Chance, 0.125f);

	// 種 20261206 で 8000 人倒すと、決まった 1032 回落ちる（12.9%。1/8 = 1000 回の近く）。
	const int32 Fixed = DrpCountDrops(20261206, 8000, EvsDrop::Chance);
	TestEqual(TEXT("種 20261206・8000 人で、落ちる回数は決まっている"), Fixed, 1032);
	TestTrue(TEXT("多数回では 1/8 の付近（11〜14%）"), Fixed > 880 && Fixed < 1120);
	TestEqual(TEXT("別の種でも 1/8 の付近（種 1 では 1068 回）"), DrpCountDrops(1, 8000, EvsDrop::Chance), 1068);

	// 同じ種・同じ番号なら同じ結果。種が違えば並びが変わる。
	bool bSame = true;
	bool bDiffer = false;
	for (int32 Index = 1; Index <= 200; ++Index)
	{
		bSame = bSame && EvsDrop::Rolls(20261206, Index, EvsDrop::Chance) == EvsDrop::Rolls(20261206, Index, EvsDrop::Chance);
		bDiffer = bDiffer || EvsDrop::Rolls(20261206, Index, 0.5f) != EvsDrop::Rolls(7, Index, 0.5f);
	}
	TestTrue(TEXT("同じ種・同じ番号なら、何度引いても同じ結果"), bSame);
	TestTrue(TEXT("種が違えば、落ちる並びが変わる"), bDiffer);
	TestTrue(TEXT("乱数は 0 以上 1 未満"), EvsDrop::Roll01(20261206, 1) >= 0.0 && EvsDrop::Roll01(20261206, 1) < 1.0);

	// 端の値。
	TestEqual(TEXT("確率 0 では決して落とさない"), DrpCountDrops(20261206, 2000, 0.f), 0);
	TestEqual(TEXT("確率 1 では必ず落とす"), DrpCountDrops(20261206, 2000, 1.f), 2000);
	TestEqual(TEXT("負の確率でも落とさない"), DrpCountDrops(20261206, 2000, -0.5f), 0);
	return true;
}

// 結果の決め方：落とす品が無い敵は落とさない・持ち物がいっぱいなら受け取れない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDropDecideAcceptanceTest, "Evs.Game.Drop.Acceptance.Decide", EvsDropAcceptance::DrpFlags)
bool FEvsDropDecideAcceptanceTest::RunTest(const FString& Parameters)
{
	using EvsDrop::EOutcome;
	const FName Potion(TEXT("potion"));
	FEvsInventoryState Inventory;

	TestTrue(TEXT("落とす品が無い敵は、確率 1 でも落とさない"), EvsDrop::Decide(NAME_None, 1, 1, 1.f, Inventory) == EOutcome::NoItem);
	TestTrue(TEXT("落とす品があっても、確率 0 なら落とさない"), EvsDrop::Decide(Potion, 1, 1, 0.f, Inventory) == EOutcome::Missed);
	TestTrue(TEXT("落ちれば受け取れる"), EvsDrop::Decide(Potion, 1, 1, 1.f, Inventory) == EOutcome::Received);

	// 同じ品が 98 個ならあと 1 個は入る。99 個ならいっぱいで受け取れない。ほかの品の数は関係しない。
	EvsInventory::Add(Inventory, Potion, 98);
	TestTrue(TEXT("98 個持っていても、もう 1 個は受け取れる"), EvsDrop::Decide(Potion, 1, 1, 1.f, Inventory) == EOutcome::Received);
	EvsInventory::Add(Inventory, Potion, 1);
	TestTrue(TEXT("99 個持っていると、受け取れない（いっぱい）"), EvsDrop::Decide(Potion, 1, 1, 1.f, Inventory) == EOutcome::Full);
	TestTrue(TEXT("いっぱいでも、落ちなかったときは「落ちなかった」のまま"), EvsDrop::Decide(Potion, 1, 1, 0.f, Inventory) == EOutcome::Missed);
	TestTrue(TEXT("ほかの品なら、がんやくがいっぱいでも受け取れる"), EvsDrop::Decide(FName(TEXT("antidote")), 1, 1, 1.f, Inventory) == EOutcome::Received);
	// 大事な品（貴重品）は 1 個まで：持っていれば落とさず（乱数も見ない）、持っていなければ普通に落ちる。
	const FName Skin(TEXT("key_salamander_no_kawa"));
	FEvsInventoryState KeyInventory;
	TestTrue(TEXT("大事な品を持っていなければ、落ちれば受け取れる"), EvsDrop::Decide(Skin, 1, 1, 1.f, KeyInventory, true) == EOutcome::Received);
	TestTrue(TEXT("大事な品を持っていなければ、落ちないときは落ちない"), EvsDrop::Decide(Skin, 1, 1, 0.f, KeyInventory, true) == EOutcome::Missed);
	EvsInventory::Add(KeyInventory, Skin, 1);
	TestTrue(TEXT("大事な品を持っていれば、確率 1 でも落とさない（お知らせの出る結果にならない）"), EvsDrop::Decide(Skin, 1, 1, 1.f, KeyInventory, true) == EOutcome::Owned);
	TestTrue(TEXT("大事な品でない品は、持っていても落ちれば受け取れる"), EvsDrop::Decide(Skin, 1, 1, 1.f, KeyInventory, false) == EOutcome::Received);
	TestEqual(TEXT("決めるだけでは持ち物は変わらない"), EvsInventory::GetCount(Inventory, Potion), 99);

	// 同じ入力なら同じ結果（落ちる回だけ Received になる）。
	int32 Received = 0;
	FEvsInventoryState Empty;
	for (int32 Index = 1; Index <= 8000; ++Index)
	{
		Received += EvsDrop::Decide(Potion, 20261206, Index, EvsDrop::Chance, Empty) == EOutcome::Received ? 1 : 0;
	}
	TestEqual(TEXT("種 20261206・8000 人で受け取る回数は、落ちる回数と同じ"), Received, 1032);
	return true;
}

// マスターデータの検査：落とす品の ID が品の表に無ければ、ファイル・敵・ID を示して断る。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDropValidateAcceptanceTest, "Evs.Game.Drop.Acceptance.Validate", EvsDropAcceptance::DrpFlags)
bool FEvsDropValidateAcceptanceTest::RunTest(const FString& Parameters)
{
	using namespace EvsDropAcceptance;
	TSet<FName> ItemIds;
	ItemIds.Add(TEXT("potion"));

	{
		TArray<FEvsUnitTypeDef> Types;
		Types.Add(DrpType(TEXT("mon_a"), TEXT("丸薬"), TEXT("potion")));
		Types.Add(DrpType(TEXT("mon_b"), TEXT(""), TEXT("")));
		TArray<FString> Errors;
		TestTrue(TEXT("正しい ID と、落とさない敵（空）は通る"), EvsDrop::Validate(Types, ItemIds, Errors));
		TestEqual(TEXT("誤りは出ない"), Errors.Num(), 0);
	}
	{
		TArray<FEvsUnitTypeDef> Types;
		Types.Add(DrpType(TEXT("mon_a"), TEXT("丸薬"), TEXT("potion")));
		Types.Add(DrpType(TEXT("mon_bad"), TEXT("まぼろしの剣"), TEXT("eq_no_such_item")));
		TArray<FString> Errors;
		TestFalse(TEXT("品の表に無い ID は断る"), EvsDrop::Validate(Types, ItemIds, Errors));
		if (TestEqual(TEXT("誤りは 1 件だけ（正しい敵は巻き込まない）"), Errors.Num(), 1))
		{
			TestTrue(TEXT("ファイル名（unit_types.json）を示す"), Errors[0].Contains(TEXT("unit_types.json")));
			TestTrue(TEXT("敵の ID（mon_bad）を示す"), Errors[0].Contains(TEXT("mon_bad")));
			TestTrue(TEXT("誤った品の ID（eq_no_such_item）を示す"), Errors[0].Contains(TEXT("eq_no_such_item")));
		}
	}
	{
		TArray<FEvsUnitTypeDef> Types;
		Types.Add(DrpType(TEXT("mon_noid"), TEXT("丸薬"), TEXT("")));
		TArray<FString> Errors;
		TestFalse(TEXT("落とす品の名前があるのに ID が無いものは断る（黙って落とさなくしない）"), EvsDrop::Validate(Types, ItemIds, Errors));
		if (TestEqual(TEXT("誤りは 1 件"), Errors.Num(), 1))
		{
			TestTrue(TEXT("敵の ID と名前を示す"), Errors[0].Contains(TEXT("mon_noid")) && Errors[0].Contains(TEXT("丸薬")));
		}
	}

	// 実際のデータ：図鑑の敵 32 種が落とす品を持ち、どれも品の表にある（値は ROM・図鑑のまま変えていない）。
	FEvsMasterData Data;
	TArray<FString> LoadErrors;
	TestTrue(TEXT("実際のマスターデータが読める（落とす品の検査も通る）"), Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), LoadErrors));
	TestEqual(TEXT("読み込みの誤りは無い"), LoadErrors.Num(), 0);
	int32 WithName = 0;
	int32 WithId = 0;
	bool bAllInTable = true;
	for (const FEvsUnitTypeDef& Type : Data.UnitTypes)
	{
		WithName += Type.DropItem.IsEmpty() ? 0 : 1;
		WithId += Type.DropItemId.IsNone() ? 0 : 1;
		bAllInTable = bAllInTable && (Type.DropItemId.IsNone() || Data.FindItem(Type.DropItemId) != nullptr);
	}
	TestEqual(TEXT("落とす品の名前を持つ敵は 32 種"), WithName, 32);
	TestEqual(TEXT("32 種すべてに品の ID がある"), WithId, 32);
	TestTrue(TEXT("品の ID はすべて品の表にある"), bAllInTable);
	return true;
}

#endif
