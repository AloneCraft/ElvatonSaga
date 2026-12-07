// WFC でダンジョンの並びを作る試験（EvsDungeonWfc）。エディターの WFC の仕組みを使うが、ワールドやファイルには触れない。
#include "Misc/AutomationTest.h"
#include "EvsDungeonWfc.h"
#include "Editor.h"
#include "WaveFunctionCollapseSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsDunWfcTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	// 向き合う辺の決まりを、出来た文字の並びの上で確かめる代わりに、歩けるマスの数と届き方を見る。
	int32 CountWalkable(const FEvsDungeonLayout& L)
	{
		int32 N = 0;
		for (const FString& Row : L.Rows)
		{
			for (const TCHAR C : Row)
			{
				N += EvsDungeon::IsWalkable(C) ? 1 : 0;
			}
		}
		return N;
	}
}

// 出来た並びは成り立ち（入口 1 つ・外周は壁・入口から出口へ届く）、同じ種からは同じ並び、別の種からは別の並びになる。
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
	AddInfo(FString::Printf(TEXT("種 %d（%d 回目）で通った。歩けるマス %d、入口から届かない床 %d"), A.Seed, Tries, CountWalkable(A), EvsDungeon::Check(A).UnreachableWalkable));
	for (const FString& Row : A.Rows)
	{
		AddInfo(Row);
	}
	TestTrue(TEXT("成り立つ"), EvsDungeon::Check(A).bOk);
	TestEqual(TEXT("作り方の版"), A.GeneratorVersion, EvsDungeonWfc::GeneratorVersion);
	TestTrue(TEXT("入口は決めたマス"), EvsDungeon::CellAt(A, P.Entrance.X, P.Entrance.Y) == EvsDungeon::Entrance);
	TestTrue(TEXT("出口は決めたマス"), EvsDungeon::CellAt(A, P.Exit.X, P.Exit.Y) == EvsDungeon::Exit);
	bool bRingIsWall = true;
	for (int32 Y = 0; Y < A.Height; ++Y)
	{
		for (int32 X = 0; X < A.Width; ++X)
		{
			const bool bBorder = X == 0 || Y == 0 || X == A.Width - 1 || Y == A.Height - 1;
			if (bBorder && FIntPoint(X, Y) != P.Entrance && EvsDungeon::CellAt(A, X, Y) != EvsDungeon::Wall)
			{
				bRingIsWall = false;
			}
		}
	}
	TestTrue(TEXT("外周は入口のほか壁"), bRingIsWall);
	TestTrue(TEXT("部屋の床がある（大きい部屋）"), EvsDungeon::FindCells(A, EvsDungeon::Room).Num() > 0);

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

// 入口・出口の置き方が誤りなら解かずに断る。使ったあと WFC の設定は元へ戻る。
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
	P.Entrance = FIntPoint(6, 6);
	TestFalse(TEXT("内側の入口は断る"), EvsDungeonWfc::SolveOnce(P, 1, L, Error));
	P = EvsDungeonWfc::FParams();
	P.Entrance = FIntPoint(0, 0);
	TestFalse(TEXT("角の入口は断る"), EvsDungeonWfc::SolveOnce(P, 1, L, Error));
	P = EvsDungeonWfc::FParams();
	P.Exit = FIntPoint(0, 6);
	TestFalse(TEXT("外周の出口は断る"), EvsDungeonWfc::SolveOnce(P, 1, L, Error));
	P = EvsDungeonWfc::FParams();
	EvsDungeonWfc::SolveOnce(P, 1, L, Error);
	TestEqual(TEXT("解いたあと WFC の大きさの設定が元に戻る"), Wfc->Resolution, ResolutionBefore);
	TestTrue(TEXT("解いたあと固定のマスが残らない"), Wfc->StarterOptions.IsEmpty());
	return true;
}

#endif
