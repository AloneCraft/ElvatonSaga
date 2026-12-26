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

// 押す岩（DEC-312）：岩のマスは壁、板に岩がのると扉が開く道ができる。置いた岩は押して板へ届く形で、岩・板が行き来を切らない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEdgRockTest, "Evs.Core.DungeonGimmick.Rock", EdgFlags)
bool FEvsEdgRockTest::RunTest(const FString& Parameters)
{
	// 入口 E の先に広い部屋、その先に通路と出口。扉にできるのは、部屋の先の通路（列 7）。
	FEvsDungeonLayout Simple;
	Simple.Id = TEXT("edg_rock2");
	Simple.Width = 9;
	Simple.Height = 5;
	Simple.CellM = 8.0;
	Simple.Rows = { TEXT("#########"), TEXT("#.......#"), TEXT("E+.....+X"), TEXT("#.......#"), TEXT("#########") };
	TArray<FEvsWorldGimmick> Gimmicks;
	FIntPoint KeyCell;
	FString Why;
	const bool bPlaced = EvsDungeonGimmick::AutoPlace(Simple, TEXT("rock"), TEXT("t"), {}, Gimmicks, KeyCell, Why);
	TestTrue(TEXT("岩と板と扉が置ける：") + Why, bPlaced);
	if (bPlaced)
	{
		TestEqual(TEXT("扉・岩・板の 3 つ"), Gimmicks.Num(), 3);
		TArray<FString> Errors;
		TestTrue(TEXT("形が正しい"), EvsDungeonGimmick::Validate(Simple, Gimmicks, Errors));
		TestTrue(TEXT("解ける"), EvsDungeonGimmick::Solvable(Simple, Gimmicks, {}));
		const FEvsWorldGimmick* Rock = Gimmicks.FindByPredicate([](const FEvsWorldGimmick& G) { return G.Kind == TEXT("rock"); });
		const FEvsWorldGimmick* Plate = Gimmicks.FindByPredicate([](const FEvsWorldGimmick& G) { return G.Kind == TEXT("plate"); });
		if (Rock && Plate)
		{
			TestEqual(TEXT("岩は壁になる"), EvsDungeon::CellAt(EvsDungeonGimmick::RuntimeLayout(Simple, Gimmicks, {}), Rock->Col, Rock->Row), EvsDungeon::Wall);
			// 岩を 1 マス動かした先が壁になり、元のマスは通れる。
			TMap<FString, FIntPoint> Moved;
			Moved.Add(Rock->Id, FIntPoint(Plate->Col, Plate->Row));
			const FEvsDungeonLayout After = EvsDungeonGimmick::RuntimeLayout(Simple, Gimmicks, {}, &Moved);
			TestEqual(TEXT("動かした先が壁"), EvsDungeon::CellAt(After, Plate->Col, Plate->Row), EvsDungeon::Wall);
			TestEqual(TEXT("元のマスは通れる"), EvsDungeon::CellAt(After, Rock->Col, Rock->Row), EvsDungeon::Room);
			// 岩・板・押す人のマスは一列（岩は板の隣）。
			TestEqual(TEXT("岩と板は隣どうし"), FMath::Abs(Rock->Col - Plate->Col) + FMath::Abs(Rock->Row - Plate->Row), 1);
		}
	}
	TArray<FString> Errors;
	TestFalse(TEXT("岩は部屋のマスだけ（壁のマスは断る）"), EvsDungeonGimmick::Validate(Simple, { EdgMake(TEXT("r"), TEXT("rock"), 0) }, Errors));
	return true;
}

// 隠し扉（DEC-346(14)）：閉じていれば壁、開けば通路。出口への道には置けず、寄り道の枝にだけ置ける。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEdgSecretTest, "Evs.Core.DungeonGimmick.Secret", EdgFlags)
bool FEvsEdgSecretTest::RunTest(const FString& Parameters)
{
	const FEvsDungeonLayout Layout = EdgLayout();
	const TArray<FEvsWorldGimmick> OnPath = { EdgMake(TEXT("h"), TEXT("secret"), 3, TEXT(""), TEXT("key_fuuin_no_sho")) };
	TArray<FString> Errors;
	TestTrue(TEXT("通路に置ける"), EvsDungeonGimmick::Validate(Layout, OnPath, Errors));
	TestEqual(TEXT("閉じていれば壁"), EvsDungeon::CellAt(EvsDungeonGimmick::RuntimeLayout(Layout, OnPath, {}), 3, 1), EvsDungeon::Wall);
	TestEqual(TEXT("開けば通路"), EvsDungeon::CellAt(EvsDungeonGimmick::RuntimeLayout(Layout, OnPath, { TEXT("h") }), 3, 1), EvsDungeon::Corridor);
	TestFalse(TEXT("部屋には置けない"), EvsDungeonGimmick::Validate(Layout, { EdgMake(TEXT("h"), TEXT("secret"), 2, TEXT(""), TEXT("k")) }, Errors));
	TestFalse(TEXT("開ける品が要る"), EvsDungeonGimmick::Validate(Layout, { EdgMake(TEXT("h"), TEXT("secret"), 3) }, Errors));
	TestFalse(TEXT("出口への道に置くと、品を持っていても断る"), EvsDungeonGimmick::Solvable(Layout, OnPath, { TEXT("key_fuuin_no_sho") }));
	FEvsDungeonLayout Branch = Layout;
	Branch.Height = 5;
	Branch.Rows = { TEXT("#######"), TEXT("E+.+.+X"), TEXT("##+####"), TEXT("##..###"), TEXT("#######") };
	FEvsWorldGimmick Side = OnPath[0];
	Side.Col = 2;
	Side.Row = 2;
	TestTrue(TEXT("寄り道の枝なら置ける"), EvsDungeonGimmick::Validate(Branch, { Side }, Errors) && EvsDungeonGimmick::Solvable(Branch, { Side }, {}));
	return true;
}

// 関門（DEC-313）：入口にいちばん近い、塞ぐと出口へ届かなくなる通路に、王のゆるしの鍵で開く鍵穴を置く。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEdgGateTest, "Evs.Core.DungeonGimmick.Gate", EdgFlags)
bool FEvsEdgGateTest::RunTest(const FString& Parameters)
{
	const FEvsDungeonLayout Layout = EdgLayout();	// 通路は列 1・3・5
	FEvsWorldGimmick Gate;
	FString Why;
	TestTrue(TEXT("関門が置ける"), EvsDungeonGimmick::PlaceGate(Layout, {}, TEXT("key_ougon_no_kagi"), TEXT("t"), Gate, Why));
	TestEqual(TEXT("入口にいちばん近い通路（列 1）"), Gate.Col, 1);
	TestEqual(TEXT("鍵穴の種類"), Gate.Kind, FString(TEXT("lock")));
	TestEqual(TEXT("鍵の持ち物"), Gate.Item, FString(TEXT("key_ougon_no_kagi")));
	TestFalse(TEXT("鍵が無ければ入口から出られない"), EvsDungeonGimmick::Solvable(Layout, { Gate }, {}));
	TestTrue(TEXT("鍵を持てば解ける"), EvsDungeonGimmick::Solvable(Layout, { Gate }, { TEXT("key_ougon_no_kagi") }));
	// すでに仕掛けのあるマスは避ける。
	FEvsWorldGimmick Second;
	TestTrue(TEXT("列 1 が埋まっていれば次に近い通路へ"), EvsDungeonGimmick::PlaceGate(Layout, { EdgMake(TEXT("x"), TEXT("door"), 1) }, TEXT("k"), TEXT("t"), Second, Why));
	TestEqual(TEXT("次に近い通路（列 3）"), Second.Col, 3);
	return true;
}

// 氷の橋（DEC-484）：鍵穴のうちアイスドールを使うもの。隣で 1 つ使って組み、渡り終えたら崩れる。引き返しただけでは崩れない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEdgIceBridgeTest, "Evs.Core.DungeonGimmick.IceBridge", EdgFlags)
bool FEvsEdgIceBridgeTest::RunTest(const FString& Parameters)
{
	using namespace EvsIceBridge;
	const FEvsWorldGimmick Bridge = EdgMake(TEXT("b1"), TEXT("lock"), 3, TEXT(""), ItemId);
	TestTrue(TEXT("アイスドールの鍵穴は氷の橋"), IsBridge(Bridge));
	TestFalse(TEXT("ほかの鍵穴は氷の橋でない"), IsBridge(EdgMake(TEXT("l1"), TEXT("lock"), 3, TEXT(""), TEXT("tool_kagi"))));
	const auto At = [](int32 Col) { return FIntPoint(Col, 1); };

	FState S;
	TestTrue(TEXT("離れていれば何も起きない"), Step(S, Bridge, At(1), 1, 0.0) == EEvent::None);
	TestTrue(TEXT("品が無ければ、谷だと知らせる"), Step(S, Bridge, At(2), 0, 0.0) == EEvent::NeedItem);
	TestTrue(TEXT("知らせるのは 1 度だけ"), Step(S, Bridge, At(2), 0, 0.25) == EEvent::None);
	Step(S, Bridge, At(1), 0, 0.5);
	TestTrue(TEXT("離れて戻ると、また知らせる"), Step(S, Bridge, At(2), 0, 0.75) == EEvent::NeedItem);

	TestTrue(TEXT("品があれば使って組み始める"), Step(S, Bridge, At(2), 1, 10.0) == EEvent::UseItem);
	TestTrue(TEXT("組んでいる間は通れない"), Step(S, Bridge, At(2), 0, 10.0 + BuildSec - 0.1) == EEvent::None && S.Phase == EPhase::Building);
	TestTrue(TEXT("組み終わると通れる"), Step(S, Bridge, At(2), 0, 10.0 + BuildSec) == EEvent::Opened);
	TestTrue(TEXT("橋の上では崩れない"), Step(S, Bridge, At(3), 0, 20.0) == EEvent::None);
	TestTrue(TEXT("引き返しても崩れない"), Step(S, Bridge, At(2), 0, 20.0) == EEvent::None && Step(S, Bridge, At(1), 0, 20.0) == EEvent::None && S.Phase == EPhase::Whole);
	Step(S, Bridge, At(3), 0, 21.0);
	TestTrue(TEXT("すぐ隣では、まだ崩れない"), Step(S, Bridge, At(4), 0, 22.0) == EEvent::None);
	TestTrue(TEXT("2 マス先まで渡ると崩れる"), Step(S, Bridge, At(5), 0, 23.0) == EEvent::Collapsed && S.Phase == EPhase::Broken);

	FState Back;
	Step(Back, Bridge, At(4), 1, 0.0);
	Step(Back, Bridge, At(4), 0, BuildSec);
	Step(Back, Bridge, At(3), 0, 5.0);
	TestTrue(TEXT("奥から渡るときは、手前の 2 マス先で崩れる"), Step(Back, Bridge, At(2), 0, 6.0) == EEvent::None && Step(Back, Bridge, At(1), 0, 7.0) == EEvent::Collapsed);

	// 箱へ戻す：上の行に、扉 d1 の横道がある並び。
	FEvsDungeonLayout Layout = EdgLayout();
	Layout.Rows = { TEXT("##+++##"), TEXT("E+.+.+X"), TEXT("#######") };
	FEvsWorldGimmick Door = EdgMake(TEXT("d1"), TEXT("door"), 3);
	Door.Row = 0;
	const TArray<FEvsWorldGimmick> Both = { Bridge, Door };
	TestTrue(TEXT("横の扉が閉じていて、品を持っていなければ戻す"), ItemGoesBack(Layout, Both, {}, 0));
	TestTrue(TEXT("橋が開いたままの印があっても、谷として数える"), ItemGoesBack(Layout, Both, { TEXT("b1") }, 0));
	TestFalse(TEXT("持っていれば戻さない"), ItemGoesBack(Layout, Both, {}, 1));
	TestFalse(TEXT("横の扉が開いていれば戻さない"), ItemGoesBack(Layout, Both, { TEXT("d1") }, 0));
	TestFalse(TEXT("氷の橋が無ければ戻さない"), ItemGoesBack(Layout, { Door }, {}, 0));

	// 置き方の検査：まっすぐ渡れる通路のマスだけ。
	TArray<FString> Errors;
	TestTrue(TEXT("まっすぐな通路には置ける"), EvsDungeonGimmick::Validate(EdgLayout(), { Bridge }, Errors));
	FEvsDungeonLayout Corner = EdgLayout();
	Corner.Rows = { TEXT("###+###"), TEXT("E+.+###"), TEXT("#######") };
	Errors.Reset();
	EvsDungeonGimmick::Validate(Corner, { Bridge }, Errors);
	TestTrue(TEXT("曲がり角には置けない"), Errors.ContainsByPredicate([](const FString& E) { return E.Contains(TEXT("氷の橋")); }));

	// 見せ方：始めの列から順に組み、順に落ちる。谷の板は、坂に合わせて傾く。
	TestTrue(TEXT("始めは 1 列も無く、終わりは全部はまる"), RowPlaced(0.0, 0) == 0.0 && RowPlaced(1.0, Rows - 1) == 1.0);
	TestTrue(TEXT("手前の列から組む"), RowPlaced(0.5, 0) == 1.0 && RowPlaced(0.5, Rows - 1) == 0.0);
	TestTrue(TEXT("手前の列から落ちる"), RowDropCm(0.0, 0) == 0.0 && RowDropCm(0.6, 0) > RowDropCm(0.6, 3));
	TestTrue(TEXT("行が増える向きは南、列が増える向きは東"), WorldDir(FIntPoint(0, 1)) == FVector2D(-1.0, 0.0) && WorldDir(FIntPoint(1, 0)) == FVector2D(0.0, 1.0));
	const FPose Slope = MakePose(FVector2D(1000.0, 2000.0), FVector2D(-1.0, 0.0), 800.0, [](double X, double) { return X * -0.1; });
	TestTrue(TEXT("坂に合わせて傾き、中心は地面の高さ"), FMath::IsNearlyEqual(Slope.PitchDeg, FMath::RadiansToDegrees(FMath::Atan(0.1)), 0.01) && FMath::IsNearlyEqual(Slope.CenterCm.Z, -100.0, 0.01));
	const FPose Bump = MakePose(FVector2D(0.0, 0.0), FVector2D(1.0, 0.0), 800.0, [](double X, double Y) { return FMath::Abs(X) < 1.0 && FMath::Abs(Y) < 1.0 ? 30.0 : 0.0; });
	TestTrue(TEXT("途中の地面が高ければ、その分持ち上げる"), FMath::IsNearlyEqual(Bump.CenterCm.Z, 30.0, 0.01));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
