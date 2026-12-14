// ダンジョンの仕掛け（扉・スイッチ・鍵穴。DEC-309・310）の試験：閉じた扉は壁、踏むと開く、鍵穴は鍵を持つときだけ、詰む並びは断る。
// ワールドに触れない（小さい並びを手で組む）。
#include "Misc/AutomationTest.h"
#include "EvsDungeon.h"
#include "EvsDungeonGimmick.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EdgFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	// 入口 E（0 列）→ 通路 → 部屋(2) → 通路(3) → 部屋(4) → 通路(5) → 出口 X(6)。行 1 だけが道。
	FEvsDungeonLayout EdgLayout()
	{
		FEvsDungeonLayout Layout;
		Layout.Id = TEXT("edg_test");
		Layout.Width = 7;
		Layout.Height = 3;
		Layout.CellM = 8.0;
		Layout.Rows = { TEXT("#######"), TEXT("E+.+.+X"), TEXT("#######") };
		return Layout;
	}

	FEvsWorldGimmick EdgMake(const TCHAR* Id, const TCHAR* Kind, int32 Col, const TCHAR* Target = TEXT(""), const TCHAR* Item = TEXT(""))
	{
		FEvsWorldGimmick G;
		G.Id = Id; G.Kind = Kind; G.Col = Col; G.Row = 1; G.Target = Target; G.Item = Item;
		return G;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEdgDoorTest, "Evs.Core.DungeonGimmick.Door", EdgFlags)
bool FEvsEdgDoorTest::RunTest(const FString& Parameters)
{
	const FEvsDungeonLayout Layout = EdgLayout();
	const TArray<FEvsWorldGimmick> Gimmicks = { EdgMake(TEXT("d1"), TEXT("door"), 3), EdgMake(TEXT("s1"), TEXT("switch"), 2, TEXT("d1")) };
	TArray<FString> Errors;
	TestTrue(TEXT("形が正しい"), EvsDungeonGimmick::Validate(Layout, Gimmicks, Errors));

	// 閉じている間：扉のマスは壁。動きも壁として止まる。
	const FEvsDungeonLayout Closed = EvsDungeonGimmick::RuntimeLayout(Layout, Gimmicks, {});
	TestEqual(TEXT("閉じた扉のマスは壁"), EvsDungeon::CellAt(Closed, 3, 1), EvsDungeon::Wall);
	TestEqual(TEXT("元の並びは変わらない"), EvsDungeon::CellAt(Layout, 3, 1), EvsDungeon::Corridor);
	const FVector2D From = EvsDungeon::CellCenterM(Closed, FIntPoint(2, 1));
	const FVector2D To = EvsDungeon::CellCenterM(Closed, FIntPoint(3, 1));	// 扉のマスへ入る 1 歩
	const FVector2D Moved = EvsDungeon::ClampMoveM(Closed, From, To);
	TestTrue(TEXT("閉じた扉のマスへは入れない"), EvsDungeon::CellAtM(Closed, Moved).X <= 2);
	const FVector2D MovedOpen = EvsDungeon::ClampMoveM(EvsDungeonGimmick::RuntimeLayout(Layout, Gimmicks, { TEXT("d1") }), From, To);
	TestEqual(TEXT("開いた扉のマスへは入れる"), EvsDungeon::CellAtM(Closed, MovedOpen).X, 3);

	// 開いたあと：通路に戻り、通れる。
	const FEvsDungeonLayout Opened = EvsDungeonGimmick::RuntimeLayout(Layout, Gimmicks, { TEXT("d1") });
	TestEqual(TEXT("開いた扉のマスは通路"), EvsDungeon::CellAt(Opened, 3, 1), EvsDungeon::Corridor);
	TestTrue(TEXT("開いたら出口へ届く"), EvsDungeon::Reachable(Opened, FIntPoint(0, 1)).Contains(FIntPoint(6, 1)));
	TestFalse(TEXT("閉じている間は出口へ届かない"), EvsDungeon::Reachable(Closed, FIntPoint(0, 1)).Contains(FIntPoint(6, 1)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEdgSolvableTest, "Evs.Core.DungeonGimmick.Solvable", EdgFlags)
bool FEvsEdgSolvableTest::RunTest(const FString& Parameters)
{
	const FEvsDungeonLayout Layout = EdgLayout();
	// スイッチが扉の手前：解ける。
	TestTrue(TEXT("スイッチが扉の手前なら解ける"), EvsDungeonGimmick::Solvable(Layout, { EdgMake(TEXT("d1"), TEXT("door"), 3), EdgMake(TEXT("s1"), TEXT("switch"), 2, TEXT("d1")) }, {}));
	// スイッチが扉の向こう：詰む。
	TestFalse(TEXT("スイッチが自分の扉の向こうなら詰む"), EvsDungeonGimmick::Solvable(Layout, { EdgMake(TEXT("d1"), TEXT("door"), 3), EdgMake(TEXT("s1"), TEXT("switch"), 4, TEXT("d1")) }, {}));
	// 鍵穴：鍵を持つときだけ。
	const TArray<FEvsWorldGimmick> Lock = { EdgMake(TEXT("l1"), TEXT("lock"), 3, TEXT(""), TEXT("tool_kagi")) };
	TestFalse(TEXT("鍵が無ければ鍵穴は開かない"), EvsDungeonGimmick::Solvable(Layout, Lock, {}));
	TestTrue(TEXT("鍵を持てば鍵穴は開く"), EvsDungeonGimmick::Solvable(Layout, Lock, { TEXT("tool_kagi") }));
	// 仕掛けが無い並びは、そのまま解ける。
	TestTrue(TEXT("仕掛けが無ければ解ける"), EvsDungeonGimmick::Solvable(Layout, {}, {}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEdgValidateTest, "Evs.Core.DungeonGimmick.Validate", EdgFlags)
bool FEvsEdgValidateTest::RunTest(const FString& Parameters)
{
	const FEvsDungeonLayout Layout = EdgLayout();
	TArray<FString> Errors;
	TestFalse(TEXT("扉は通路のマスだけ（部屋はだめ）"), EvsDungeonGimmick::Validate(Layout, { EdgMake(TEXT("d1"), TEXT("door"), 2) }, Errors));
	Errors.Reset();
	TestFalse(TEXT("スイッチの target は扉"), EvsDungeonGimmick::Validate(Layout, { EdgMake(TEXT("s1"), TEXT("switch"), 2, TEXT("nothing")) }, Errors));
	Errors.Reset();
	TestFalse(TEXT("Id が重なれば断る"), EvsDungeonGimmick::Validate(Layout, { EdgMake(TEXT("a"), TEXT("door"), 1), EdgMake(TEXT("a"), TEXT("door"), 3) }, Errors));
	Errors.Reset();
	TestFalse(TEXT("鍵穴には item が要る"), EvsDungeonGimmick::Validate(Layout, { EdgMake(TEXT("l1"), TEXT("lock"), 3) }, Errors));
	Errors.Reset();
	TestFalse(TEXT("知らない種類は断る"), EvsDungeonGimmick::Validate(Layout, { EdgMake(TEXT("x"), TEXT("trap"), 3) }, Errors));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEdgAutoPlaceTest, "Evs.Core.DungeonGimmick.AutoPlace", EdgFlags)
bool FEvsEdgAutoPlaceTest::RunTest(const FString& Parameters)
{
	const FEvsDungeonLayout Layout = EdgLayout();
	TArray<FEvsWorldGimmick> Gimmicks;
	FIntPoint KeyCell;
	FString Why;
	TestTrue(TEXT("スイッチと扉が置ける"), EvsDungeonGimmick::AutoPlace(Layout, TEXT("switch"), TEXT("t"), {}, Gimmicks, KeyCell, Why));
	TArray<FString> Errors;
	TestTrue(TEXT("置いたものは形が正しい"), EvsDungeonGimmick::Validate(Layout, Gimmicks, Errors));
	TestTrue(TEXT("置いたものは解ける"), EvsDungeonGimmick::Solvable(Layout, Gimmicks, {}));
	TestEqual(TEXT("扉とスイッチの 2 つ"), Gimmicks.Num(), 2);
	// 同じ並びと種なら同じ結果。
	TArray<FEvsWorldGimmick> Again;
	EvsDungeonGimmick::AutoPlace(Layout, TEXT("switch"), TEXT("t"), {}, Again, KeyCell, Why);
	TestTrue(TEXT("同じ種なら同じ置き方"), Again.Num() == Gimmicks.Num() && Again[0].Col == Gimmicks[0].Col && Again[1].Col == Gimmicks[1].Col);

	// 鍵穴：鍵の宝箱のマスは扉の手前の部屋。鍵を持てば解ける。
	TArray<FEvsWorldGimmick> Lock;
	TestTrue(TEXT("鍵穴が置ける"), EvsDungeonGimmick::AutoPlace(Layout, TEXT("lock"), TEXT("t"), {}, Lock, KeyCell, Why));
	TestEqual(TEXT("鍵穴は 1 つ"), Lock.Num(), 1);
	TestEqual(TEXT("鍵の宝箱は部屋のマス"), EvsDungeon::CellAt(Layout, KeyCell.X, KeyCell.Y), EvsDungeon::Room);
	TestTrue(TEXT("鍵の宝箱は鍵穴より入口側"), KeyCell.X < Lock[0].Col);
	TestTrue(TEXT("鍵を持てば解ける"), EvsDungeonGimmick::Solvable(Layout, Lock, { TEXT("tool_kagi") }));

	// 置けない並び：避けるマスで部屋が全部ふさがる。
	TArray<FEvsWorldGimmick> None;
	TestFalse(TEXT("部屋が全部避けるマスなら置けない"), EvsDungeonGimmick::AutoPlace(Layout, TEXT("switch"), TEXT("t"), { FIntPoint(2, 1), FIntPoint(4, 1) }, None, KeyCell, Why));
	TestFalse(TEXT("知らない種類は断る"), EvsDungeonGimmick::AutoPlace(Layout, TEXT("trap"), TEXT("t"), {}, None, KeyCell, Why));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
