// WFC でダンジョンの並びを作る試験（EvsDungeonWfc）。エディターの WFC の仕組みを使うが、ワールドやファイルには触れない。
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "EvsDungeonWfc.h"
#include "Editor.h"
#include "WaveFunctionCollapseSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsDunWfcTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;
}

// 出来た並びは成り立ち（入口 1 つが南の縁・入口から出口へ届く・届かない床が無い）、部屋が 3 つ以上で 3×3 マス、
// 出口は入口からいちばん遠い部屋にあり、同じ種からは同じ並び、別の種からは別の並びになる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDungeonWfcGenerateTest, "Evs.Editor.DungeonWfc.Generate", EvsDunWfcTestFlags)
bool FEvsDungeonWfcGenerateTest::RunTest(const FString& Parameters)
{
	EvsDungeonWfc::FParams P;
	P.Id = TEXT("test_cave");
	FEvsDungeonLayout A;
	int32 Tries = 0;
	TArray<FString> Errors;
	if (!TestTrue(TEXT("上限 50 回までに通る並びができる"), EvsDungeonWfc::Generate(P, 1, 50, A, Tries, Errors)))
	{
		for (const FString& E : Errors)
		{
			AddError(E);
		}
		return false;
	}
	const EvsDungeon::FCheck Check = EvsDungeon::Check(A);
	const TArray<EvsDungeon::FSpot> Spots = EvsDungeon::Spots(A);
	AddInfo(FString::Printf(TEXT("種 %d（%d 回目）で通った。部屋 %d"), A.Seed, Tries, Spots.Num()));
	for (const FString& Row : A.Rows)
	{
		AddInfo(Row);
	}
	for (const EvsDungeon::FSpot& S : Spots)
	{
		AddInfo(FString::Printf(TEXT("部屋 %d：中心 (%d, %d)・%d マス・入口から %d・%s%s"), S.Number, S.Center.X, S.Center.Y, S.Size, S.Distance,
			S.bDeadEnd ? TEXT("行き止まり") : TEXT("通り抜け"), S.bBossCandidate ? TEXT("・ボスの候補") : TEXT("")));
	}
	TestTrue(TEXT("成り立つ"), Check.bOk);
	TestEqual(TEXT("入口から届かない床は残らない"), Check.UnreachableWalkable, 0);
	TestEqual(TEXT("作り方の版"), A.GeneratorVersion, EvsDungeonWfc::GeneratorVersion);
	TestEqual(TEXT("幅は 4×部品の数＋1"), A.Width, EvsDungeonWfc::ModuleCells * P.ModulesX + 1);
	TestEqual(TEXT("高さは 4×部品の数＋1"), A.Height, EvsDungeonWfc::ModuleCells * P.ModulesY + 1);
	const TArray<FIntPoint> In = EvsDungeon::FindCells(A, EvsDungeon::Entrance);
	TestTrue(TEXT("入口は決めた部品の南の縁"), In.Num() == 1 && In[0] == FIntPoint(1 + EvsDungeonWfc::ModuleCells * P.EntranceModuleX + 1, A.Height - 1));
	TestTrue(TEXT("部屋は 3 つ以上"), Spots.Num() >= P.MinRooms);
	TestTrue(TEXT("部屋はどれも 3×3 マス（24m 四方）"), !Spots.ContainsByPredicate([](const EvsDungeon::FSpot& S) { return S.Size != 9; }));
	const TArray<FIntPoint> Out = EvsDungeon::FindCells(A, EvsDungeon::Exit);
	int32 FarDistance = 0;
	for (const EvsDungeon::FSpot& S : Spots)
	{
		FarDistance = FMath::Max(FarDistance, S.Distance);
	}
	TestTrue(TEXT("出口は入口からいちばん遠い部屋のまん中"), Out.Num() == 1 && Spots.ContainsByPredicate([&](const EvsDungeon::FSpot& S)
	{
		return S.Center == Out[0] && S.Distance == FarDistance;
	}));
	TestTrue(TEXT("ボスの候補は出口のある部屋"), Spots.ContainsByPredicate([&](const EvsDungeon::FSpot& S)
	{
		return S.bBossCandidate && Out.Num() == 1 && S.Center == Out[0];
	}));

	FEvsDungeonLayout Again;
	FString Error;
	TestTrue(TEXT("同じ種でもう一度解ける"), EvsDungeonWfc::SolveOnce(P, A.Seed, Again, Error));
	TestEqual(TEXT("同じ種からは同じ並び"), EvsDungeon::Hash(Again), EvsDungeon::Hash(A));

	int32 Different = 0;
	for (int32 Seed = A.Seed + 1; Seed < A.Seed + 6; ++Seed)
	{
		FEvsDungeonLayout Other;
		if (EvsDungeonWfc::SolveOnce(P, Seed, Other, Error) && Other.Rows != A.Rows)
		{
			++Different;
		}
	}
	TestTrue(TEXT("別の種からは別の並びができる"), Different > 0);
	return true;
}

// 部品の数・入口の置き方が誤りなら解かずに断る。使ったあと WFC の設定は元へ戻る。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDungeonWfcParamsTest, "Evs.Editor.DungeonWfc.Params", EvsDunWfcTestFlags)
bool FEvsDungeonWfcParamsTest::RunTest(const FString& Parameters)
{
	UWaveFunctionCollapseSubsystem* Wfc = GEditor ? GEditor->GetEditorSubsystem<UWaveFunctionCollapseSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("WFC の仕組みがある"), Wfc))
	{
		return false;
	}
	const FIntVector ResolutionBefore = Wfc->Resolution;
	FEvsDungeonLayout L;
	FString Error;
	EvsDungeonWfc::FParams P;
	P.EntranceModuleX = P.ModulesX;
	TestFalse(TEXT("南の列の外の入口は断る"), EvsDungeonWfc::SolveOnce(P, 1, L, Error));
	P = EvsDungeonWfc::FParams();
	P.ModulesY = 1;
	TestFalse(TEXT("部品が 1 列だけの大きさは断る"), EvsDungeonWfc::SolveOnce(P, 1, L, Error));
	P = EvsDungeonWfc::FParams();
	EvsDungeonWfc::SolveOnce(P, 1, L, Error);
	TestEqual(TEXT("解いたあと WFC の大きさの設定が元に戻る"), Wfc->Resolution, ResolutionBefore);
	TestTrue(TEXT("解いたあと固定の部品が残らない"), Wfc->StarterOptions.IsEmpty());
	return true;
}

// 2 階建て（DEC-377）：形が成り立ち、階段があり、同じ種からは同じ並びになる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDungeonWfcFloorsTest, "Evs.Editor.DungeonWfc.Floors", EvsDunWfcTestFlags)
bool FEvsDungeonWfcFloorsTest::RunTest(const FString& Parameters)
{
	EvsDungeonWfc::FParams P;
	P.Id = TEXT("two_floors");
	P.Floors = 2;
	int32 StartSeed = 1;
	TSet<int32> Dirs;
	for (int32 Round = 0; Round < 3; ++Round)
	{
		FEvsDungeonLayout L;
		int32 Tries = 0;
		TArray<FString> Errors;
		if (!TestTrue(FString::Printf(TEXT("上限 200 回までに 2 階建てができる（%d つ目）"), Round + 1), EvsDungeonWfc::Generate(P, StartSeed, 200, L, Tries, Errors)))
		{
			for (const FString& Text : Errors) { AddError(Text); }
			return false;
		}
		AddInfo(FString::Printf(TEXT("種 %d（%d 回目）で通った。階段 %d"), L.Seed, Tries, L.Stairs.Num()));
		for (int32 F = 0; F < EvsDungeon::FloorCount(L); ++F)
		{
			for (const FString& Row : EvsDungeon::RowsOf(L, F)) { AddInfo(FString::Printf(TEXT("%d 階 %s"), F + 1, *Row)); }
		}
		const EvsDungeon::FCheck Check = EvsDungeon::Check(L);
		TestTrue(TEXT("成り立つ"), Check.bOk);
		TestEqual(TEXT("入口から届かない床は残らない"), Check.UnreachableWalkable, 0);
		TestEqual(TEXT("2 階ある"), EvsDungeon::FloorCount(L), 2);
		TestTrue(TEXT("階段がある"), L.Stairs.Num() > 0);
		TestEqual(TEXT("作り方の版は 2"), L.GeneratorVersion, EvsDungeonWfc::GeneratorVersion2);
		for (const FEvsDungeonStair& S : L.Stairs) { Dirs.Add(S.Dir); }
		FEvsDungeonLayout Again;
		FString Error;
		TestTrue(TEXT("同じ種でもう一度解ける"), EvsDungeonWfc::SolveOnce(P, L.Seed, Again, Error));
		TestEqual(TEXT("同じ種からは同じ並び"), EvsDungeon::Hash(Again), EvsDungeon::Hash(L));
		StartSeed = L.Seed + 1;
	}
	AddInfo(FString::Printf(TEXT("出てきた階段の向きは %d 通り"), Dirs.Num()));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDungeonWfcFloorsReachTest, "Evs.Editor.DungeonWfc.FloorsReach", EvsDunWfcTestFlags)
bool FEvsDungeonWfcFloorsReachTest::RunTest(const FString& Parameters)
{
	EvsDungeonWfc::FParams P;
	P.Id = TEXT("two_floors_reach");
	P.Floors = 2;
	FEvsDungeonLayout L;
	int32 Tries = 0;
	TArray<FString> Errors;
	if (!TestTrue(TEXT("2 階建てができる"), EvsDungeonWfc::Generate(P, 500, 200, L, Tries, Errors)))
	{
		return false;
	}
	const FIntPoint In = EvsDungeon::FindCells(L, EvsDungeon::Entrance)[0];
	const TSet<FIntVector> Seen = EvsDungeon::ReachableAll(L, FIntVector(In.X, In.Y, 0));
	const TArray<FIntPoint> Exits = EvsDungeon::FindCells(L, EvsDungeon::Exit);
	TestTrue(TEXT("出口は 1 階に 1 つで、入口から届く"), Exits.Num() == 1 && Seen.Contains(FIntVector(Exits[0].X, Exits[0].Y, 0)));
	bool bUpper = false;
	for (const FIntVector& Node : Seen) { bUpper |= Node.Z == 1; }
	TestTrue(TEXT("2 階へも歩いて行ける"), bUpper);
	return true;
}

// 1 階だけの作り方は、階を足す前と 1 文字も変わらない（仮の洞窟の並びは、足す前に種 1 で作ったもの）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDungeonWfcOneFloorTest, "Evs.Editor.DungeonWfc.OneFloorUnchanged", EvsDunWfcTestFlags)
bool FEvsDungeonWfcOneFloorTest::RunTest(const FString& Parameters)
{
	FString Json;
	FString Error;
	FEvsDungeonLayout Before;
	if (!TestTrue(TEXT("前に作った並びを読める"), FFileHelper::LoadFileToString(Json, *(FPaths::ProjectDir() / TEXT("GameData/dungeons/test_cave.json"))) && EvsDungeon::FromJson(Json, Before, Error)))
	{
		return false;
	}
	EvsDungeonWfc::FParams P;
	P.Id = Before.Id;
	FEvsDungeonLayout Now;
	TestTrue(TEXT("同じ種で解ける"), EvsDungeonWfc::SolveOnce(P, Before.Seed, Now, Error));
	TestEqual(TEXT("前と同じ並び"), EvsDungeon::Hash(Now), EvsDungeon::Hash(Before));
	return true;
}

#endif
