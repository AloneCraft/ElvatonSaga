// WFC でダンジョンの並びを作る試験（EvsDungeonWfc）。エディターの WFC の仕組みを使うが、ワールドやファイルには触れない。
#include "Misc/AutomationTest.h"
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

#endif
