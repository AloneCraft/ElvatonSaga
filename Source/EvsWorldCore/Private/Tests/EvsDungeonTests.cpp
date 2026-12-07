// ダンジョンの並びのデータ（EvsDungeon）の試験。並びを手で書いて確かめるだけで、ワールドやファイルに触れない。
#include "Misc/AutomationTest.h"
#include "EvsDungeon.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsDunTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	FEvsDungeonLayout EvsDunTestMake(const TArray<FString>& Rows)
	{
		FEvsDungeonLayout L;
		L.Id = TEXT("test");
		L.Height = Rows.Num();
		L.Width = Rows.Num() > 0 ? Rows[0].Len() : 0;
		L.Rows = Rows;
		return L;
	}
}

// 入口から出口へ届く並びは通り、局所ではつながっていても出口へ届かない並び・形の崩れた並びは理由つきで断る（仕様書 22.09.03）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDungeonCheckTest, "Evs.Core.Dungeon.Check", EvsDunTestFlags)
bool FEvsDungeonCheckTest::RunTest(const FString& Parameters)
{
	{
		const FEvsDungeonLayout L = EvsDunTestMake({
			TEXT("##E##"),
			TEXT("#...#"),
			TEXT("#.#+#"),
			TEXT("#..X#"),
			TEXT("#####") });
		const EvsDungeon::FCheck R = EvsDungeon::Check(L);
		TestTrue(TEXT("入口から出口へ届く並びは通る"), R.bOk);
		TestEqual(TEXT("届かない床は無い"), R.UnreachableWalkable, 0);
	}
	{
		// 部屋どうしは局所でつながって見えるが、壁の列で入口側と出口側が分かれている。
		const FEvsDungeonLayout L = EvsDunTestMake({
			TEXT("##E##"),
			TEXT("#...#"),
			TEXT("#####"),
			TEXT("#.+X#"),
			TEXT("#####") });
		const EvsDungeon::FCheck R = EvsDungeon::Check(L);
		TestFalse(TEXT("出口へ届かない並びは断る"), R.bOk);
		TestTrue(TEXT("理由に「届きません」が出る"), R.Errors.Num() == 1 && R.Errors[0].Contains(TEXT("届きません")));
		TestEqual(TEXT("届かない床の数"), R.UnreachableWalkable, 3);
	}
	{
		// 斜めだけでつながる床は、届いたことにしない（歩く向きは上下左右）。
		const FEvsDungeonLayout L = EvsDunTestMake({
			TEXT("E##"),
			TEXT("#X#"),
			TEXT("###") });
		TestFalse(TEXT("斜めだけのつながりは届かない"), EvsDungeon::Check(L).bOk);
	}
	{
		const EvsDungeon::FCheck R = EvsDungeon::Check(EvsDunTestMake({ TEXT("#.#"), TEXT("#X#"), TEXT("###") }));
		TestFalse(TEXT("入口が無い並びは断る"), R.bOk);
	}
	{
		const EvsDungeon::FCheck R = EvsDungeon::Check(EvsDunTestMake({ TEXT("#E#"), TEXT("#E#"), TEXT("#X#") }));
		TestFalse(TEXT("入口が 2 つの並びは断る"), R.bOk);
	}
	{
		const EvsDungeon::FCheck R = EvsDungeon::Check(EvsDunTestMake({ TEXT("#####"), TEXT("#.E.#"), TEXT("#.X.#"), TEXT("#####") }));
		TestFalse(TEXT("入口が外の縁に無い並びは断る"), R.bOk);
	}
	{
		const EvsDungeon::FCheck R = EvsDungeon::Check(EvsDunTestMake({ TEXT("#E#"), TEXT("#.#"), TEXT("###") }));
		TestFalse(TEXT("出口が無い並びは断る"), R.bOk);
	}
	{
		FEvsDungeonLayout L = EvsDunTestMake({ TEXT("#E#"), TEXT("#X"), TEXT("###") });
		TestFalse(TEXT("行の長さがそろわない並びは断る"), EvsDungeon::Check(L).bOk);
		L = EvsDunTestMake({ TEXT("#E#"), TEXT("#?#"), TEXT("#X#") });
		TestFalse(TEXT("使えない文字がある並びは断る"), EvsDungeon::Check(L).bOk);
		L = EvsDunTestMake({ TEXT("#E#"), TEXT("#X#") });
		L.Height = 3;
		TestFalse(TEXT("行の数が高さと合わない並びは断る"), EvsDungeon::Check(L).bOk);
	}
	{
		const FEvsDungeonLayout L = EvsDunTestMake({ TEXT("E.") });
		TestTrue(TEXT("範囲の外は壁"), EvsDungeon::CellAt(L, 5, 0) == EvsDungeon::Wall);
		TestEqual(TEXT("壁から始めると何も届かない"), EvsDungeon::Reachable(L, FIntPoint(-1, 0)).Num(), 0);
	}
	return true;
}

// 作り直しの上限：通らない種は飛ばして次の種で作り、上限で止めて最後の理由を返す（仕様書 22.09.03 の再試行の停止条件）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDungeonRetryTest, "Evs.Core.Dungeon.Retry", EvsDunTestFlags)
bool FEvsDungeonRetryTest::RunTest(const FString& Parameters)
{
	const TArray<FString> Good = { TEXT("#E#"), TEXT("#.#"), TEXT("#X#") };
	const TArray<FString> Cut = { TEXT("#E#"), TEXT("###"), TEXT("#X#") };
	TArray<int32> Called;
	auto Generate = [&](int32 Seed, FEvsDungeonLayout& Out) -> bool
	{
		Called.Add(Seed);
		if (Seed == 10)
		{
			return false;	// 矛盾で止まった
		}
		Out = EvsDunTestMake(Seed >= 12 ? Good : Cut);
		return true;
	};
	FEvsDungeonLayout L;
	int32 Tries = 0;
	TArray<FString> Errors;
	TestTrue(TEXT("3 回目の種で通る"), EvsDungeon::GenerateChecked(Generate, 10, 5, L, Tries, Errors));
	TestEqual(TEXT("作った回数"), Tries, 3);
	TestEqual(TEXT("通った並びの種"), L.Seed, 12);
	TestTrue(TEXT("呼んだ種の順"), Called == TArray<int32>({ 10, 11, 12 }));
	TestEqual(TEXT("通ったら理由は空"), Errors.Num(), 0);

	Called.Reset();
	TestFalse(TEXT("上限までに通らなければ失敗"), EvsDungeon::GenerateChecked(Generate, 10, 2, L, Tries, Errors));
	TestEqual(TEXT("上限の回数で止まる"), Tries, 2);
	TestTrue(TEXT("最後の理由を返す"), Errors.Num() == 1 && Errors[0].Contains(TEXT("届きません")));
	return true;
}

// 保存して読み込むと同じ並び（指紋が同じ）。種や行が違えば指紋が変わる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDungeonJsonTest, "Evs.Core.Dungeon.Json", EvsDunTestFlags)
bool FEvsDungeonJsonTest::RunTest(const FString& Parameters)
{
	FEvsDungeonLayout L = EvsDunTestMake({ TEXT("##E##"), TEXT("#..+#"), TEXT("##X##") });
	L.OriginM = FVector2D(1200.0, -340.5);
	L.Seed = 7;
	FString Json;
	TestTrue(TEXT("JSON に書ける"), EvsDungeon::ToJson(L, Json));
	FEvsDungeonLayout Back;
	FString Error;
	TestTrue(TEXT("JSON から読める"), EvsDungeon::FromJson(Json, Back, Error));
	TestEqual(TEXT("読み戻しても指紋が同じ"), EvsDungeon::Hash(Back), EvsDungeon::Hash(L));
	TestTrue(TEXT("行も同じ"), Back.Rows == L.Rows);

	FEvsDungeonLayout Other = L;
	Other.Seed = 8;
	TestNotEqual(TEXT("種が違えば指紋が変わる"), EvsDungeon::Hash(Other), EvsDungeon::Hash(L));
	Other = L;
	Other.Rows[1] = TEXT("#.#+#");
	TestNotEqual(TEXT("行が違えば指紋が変わる"), EvsDungeon::Hash(Other), EvsDungeon::Hash(L));
	TestFalse(TEXT("壊れた JSON は読めない"), EvsDungeon::FromJson(TEXT("{ not json"), Back, Error));
	return true;
}

#endif
