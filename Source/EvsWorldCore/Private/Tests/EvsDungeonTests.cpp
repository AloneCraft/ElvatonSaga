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

// 置ける場所の一覧：入口から近い順の部屋の番号・中心・広さ・距離・行き止まり、出口に近い大きい部屋をボスの候補にする。毎回同じ結果。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDungeonSpotsTest, "Evs.Core.Dungeon.Spots", EvsDunTestFlags)
bool FEvsDungeonSpotsTest::RunTest(const FString& Parameters)
{
	const FEvsDungeonLayout L = EvsDunTestMake({
		TEXT("#######"),
		TEXT("#..#.X#"),
		TEXT("#..+..#"),
		TEXT("###+###"),
		TEXT("#.++###"),
		TEXT("###E###") });
	TestTrue(TEXT("試験の並びは成り立つ"), EvsDungeon::Check(L).bOk);
	const TArray<EvsDungeon::FSpot> S = EvsDungeon::Spots(L);
	if (!TestEqual(TEXT("部屋の数"), S.Num(), 3))
	{
		return false;
	}
	TestTrue(TEXT("1 番目は入口に近い小部屋"), S[0].Number == 1 && S[0].Center == FIntPoint(1, 4) && S[0].Size == 1 && S[0].Distance == 3 && S[0].bDeadEnd);
	TestTrue(TEXT("2 番目は距離が同じ部屋のうち西（中心の列が小さい方）"), S[1].Number == 2 && S[1].Center == FIntPoint(1, 1) && S[1].Size == 4 && S[1].Distance == 4);
	TestTrue(TEXT("3 番目は出口のある部屋"), S[2].Number == 3 && S[2].Center == FIntPoint(4, 1) && S[2].Size == 4 && S[2].Distance == 4);
	TestTrue(TEXT("口が 1 つの部屋は行き止まり"), S[1].bDeadEnd && S[2].bDeadEnd);
	TestTrue(TEXT("ボスの候補は出口にいちばん近い大きい部屋だけ"), !S[0].bBossCandidate && !S[1].bBossCandidate && S[2].bBossCandidate);

	const TArray<EvsDungeon::FSpot> Again = EvsDungeon::Spots(L);
	bool bSame = Again.Num() == S.Num();
	for (int32 i = 0; bSame && i < S.Num(); ++i)
	{
		bSame = Again[i].Number == S[i].Number && Again[i].Center == S[i].Center && Again[i].Size == S[i].Size
			&& Again[i].Distance == S[i].Distance && Again[i].bDeadEnd == S[i].bDeadEnd && Again[i].bBossCandidate == S[i].bBossCandidate;
	}
	TestTrue(TEXT("同じ並びからは同じ一覧"), bSame);

	// 入口から届かない部屋は一覧に入れない。2 つの口がある部屋は行き止まりでない。
	const FEvsDungeonLayout M = EvsDunTestMake({
		TEXT("#####"),
		TEXT("#.#.#"),
		TEXT("##.+#"),
		TEXT("#X++#"),
		TEXT("###E#") });
	const TArray<EvsDungeon::FSpot> T = EvsDungeon::Spots(M);
	TestEqual(TEXT("届かない部屋（左上）は入らない"), T.Num(), 3);
	bool bMiddleOpen = false;
	for (const EvsDungeon::FSpot& Spot : T)
	{
		bMiddleOpen |= Spot.Center == FIntPoint(2, 2) && !Spot.bDeadEnd;
	}
	TestTrue(TEXT("口が 2 つの部屋は行き止まりでない"), bMiddleOpen);
	TestTrue(TEXT("小さい部屋だけならボスの候補は無い"), !T.ContainsByPredicate([](const EvsDungeon::FSpot& Spot) { return Spot.bBossCandidate; }));
	return true;
}

// 世界の位置とマスの換算：+X が北・+Y が東、行 0 が北の端。入口を決めた位置に合わせられる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDungeonPlaceTest, "Evs.Core.Dungeon.Place", EvsDunTestFlags)
bool FEvsDungeonPlaceTest::RunTest(const FString& Parameters)
{
	FEvsDungeonLayout L = EvsDunTestMake({ TEXT("#X#"), TEXT("#.#"), TEXT("#E#") });
	L.CellM = 8.0;
	L.OriginM = FVector2D(100.0, 200.0);
	TestTrue(TEXT("北西の角のマスの中心"), EvsDungeon::CellCenterM(L, FIntPoint(0, 0)).Equals(FVector2D(96.0, 204.0)));
	TestTrue(TEXT("南へ 1 行は −X へ 8m"), EvsDungeon::CellCenterM(L, FIntPoint(0, 1)).Equals(FVector2D(88.0, 204.0)));
	TestTrue(TEXT("東へ 1 列は +Y へ 8m"), EvsDungeon::CellCenterM(L, FIntPoint(1, 0)).Equals(FVector2D(96.0, 212.0)));
	bool bRoundTrip = true;
	for (int32 Y = 0; Y < L.Height; ++Y)
	{
		for (int32 X = 0; X < L.Width; ++X)
		{
			bRoundTrip &= EvsDungeon::CellAtM(L, EvsDungeon::CellCenterM(L, FIntPoint(X, Y))) == FIntPoint(X, Y);
		}
	}
	TestTrue(TEXT("マスの中心からマスへ戻る"), bRoundTrip);
	TestTrue(TEXT("北の外は行 −1"), EvsDungeon::CellAtM(L, FVector2D(101.0, 205.0)).Y == -1);

	TestTrue(TEXT("入口を位置に合わせられる"), EvsDungeon::PlaceEntranceAt(L, FVector2D(-50.0, 30.0)));
	TestTrue(TEXT("入口のマスの中心が、決めた位置"), EvsDungeon::CellCenterM(L, FIntPoint(1, 2)).Equals(FVector2D(-50.0, 30.0)));
	TestTrue(TEXT("範囲の半分の大きさ（南北 12m・東西 12m）"), EvsDungeon::BoundsHalfSizeM(L).Equals(FVector2D(12.0, 12.0)));
	TestTrue(TEXT("範囲の中心は真ん中のマスの中心"), EvsDungeon::BoundsCenterM(L).Equals(EvsDungeon::CellCenterM(L, FIntPoint(1, 1))));
	FEvsDungeonLayout NoEntrance = EvsDunTestMake({ TEXT("#X#") });
	TestFalse(TEXT("入口の無い並びは合わせられない"), EvsDungeon::PlaceEntranceAt(NoEntrance, FVector2D::ZeroVector));
	return true;
}

// 洞窟の中の道：仲間と敵は壁を通り抜けず、歩けるマスをたどる。外とは入口を通って出入りする（利用者の決定「洞窟だけ道をたどる」）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDungeonPathTest, "Evs.Core.Dungeon.Path", EvsDunTestFlags)
bool FEvsDungeonPathTest::RunTest(const FString& Parameters)
{
	FEvsDungeonLayout L = EvsDunTestMake({
		TEXT("#######"),
		TEXT("#..#..#"),
		TEXT("#..#..#"),
		TEXT("#+###+#"),
		TEXT("#+++++#"),
		TEXT("###E###") });
	L.CellM = 8.0;
	auto C = [&L](int32 X, int32 Y) { return EvsDungeon::CellCenterM(L, FIntPoint(X, Y)); };
	auto Is = [](const FVector2D& A, const FVector2D& B) { return A.Equals(B, 1e-6); };

	TestTrue(TEXT("並びの中"), EvsDungeon::ContainsM(L, C(3, 3)));
	TestFalse(TEXT("入口の 1 マス外は並びの外"), EvsDungeon::ContainsM(L, C(3, 6)));
	TestTrue(TEXT("西の部屋から東の部屋へは、壁を抜けずに南の通路へ"), Is(EvsDungeon::NextWaypointM(L, C(1, 1), C(5, 1)), C(1, 2)));
	TestTrue(TEXT("通路の途中は、次の通路のマスへ"), Is(EvsDungeon::NextWaypointM(L, C(2, 4), C(5, 1)), C(3, 4)));
	const FVector2D Near = C(1, 1) + FVector2D(1.0, 1.0);
	TestTrue(TEXT("同じマスなら、目標へまっすぐ"), Is(EvsDungeon::NextWaypointM(L, C(1, 1), Near), Near));
	TestTrue(TEXT("目標が壁なら、いちばん近い床（同じ近さなら行・列の小さい方）へ"), Is(EvsDungeon::NextWaypointM(L, C(1, 1), C(3, 1)), C(2, 1)));
	const FVector2D FarSouth = C(3, 5) + FVector2D(-100.0, 30.0);
	TestTrue(TEXT("中から外へは、まず入口へ向かう"), Is(EvsDungeon::NextWaypointM(L, C(1, 1), FarSouth), C(1, 2)));
	TestTrue(TEXT("入口に着いたら、入口の 1 マス外へ"), Is(EvsDungeon::NextWaypointM(L, C(3, 5), FarSouth), C(3, 6)));
	TestTrue(TEXT("外から中へは、入口の 1 マス外へ寄る"), Is(EvsDungeon::NextWaypointM(L, FarSouth, C(5, 1)), C(3, 6)));
	TestTrue(TEXT("入口の 1 マス外に着いたら、入口へ"), Is(EvsDungeon::NextWaypointM(L, C(3, 6) + FVector2D(1.0, 0.0), C(5, 1)), C(3, 5)));
	const FVector2D Away = FarSouth + FVector2D(0.0, 200.0);
	TestTrue(TEXT("両方とも外なら、目標へまっすぐ"), Is(EvsDungeon::NextWaypointM(L, FarSouth, Away), Away));
	TestTrue(TEXT("壁の中にいたら、近い床へ出る"), Is(EvsDungeon::NextWaypointM(L, C(3, 2), C(1, 1)), C(2, 2)));

	// 壁で止まる：壁のマスへは入らない。斜めなら壁に沿って滑る。
	auto CellOf = [&L](const FVector2D& P) { return EvsDungeon::CellAtM(L, P); };
	TestTrue(TEXT("東の壁へまっすぐ進んでも、壁のマスへ入らない"), EvsDungeon::CellAt(L, CellOf(EvsDungeon::ClampMoveM(L, C(2, 1), C(3, 1))).X, CellOf(EvsDungeon::ClampMoveM(L, C(2, 1), C(3, 1))).Y) != EvsDungeon::Wall);
	const FVector2D Slide = EvsDungeon::ClampMoveM(L, C(2, 1), C(2, 1) + FVector2D(-4.0, 6.0));
	TestTrue(TEXT("南東へ進むと、東の壁に沿って南へ滑る"), Is(Slide, C(2, 1) + FVector2D(-4.0, 0.0)));
	TestTrue(TEXT("床から床へは、そのまま動く"), Is(EvsDungeon::ClampMoveM(L, C(1, 1), C(1, 2)), C(1, 2)));
	TestTrue(TEXT("外から壁のマスへは入らない"), Is(EvsDungeon::ClampMoveM(L, C(0, 6), C(0, 5)), C(0, 6)));
	TestTrue(TEXT("壁の中から出る動きは止めない"), Is(EvsDungeon::ClampMoveM(L, C(3, 2), C(2, 2)), C(2, 2)));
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
	AddExpectedMessage(TEXT("Unable to parse"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
	TestFalse(TEXT("壊れた JSON は読めない"), EvsDungeon::FromJson(TEXT("{ not json"), Back, Error));
	return true;
}

#endif
