// 植生と小物を PCG で置く試験（EvsPcgVegetation。利用者の決定 2026-12-08「全部 PCG に任せる」）。
// エディターのワールドで PCG の組み立てを動かす。ファイルとレベルには触れない。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EvsPcgVegetation.h"
#include "EvsWorldDoc.h"
#include "EvsWorldGen.h"
#include "EvsVegetation.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsPcgVegTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	// 1024m の世界：西に濃い森（植生を禁じる保護範囲を含む）、原点に町、町から東へ街道。
	FEvsWorldDoc PcgVegMakeDoc(int64 Seed)
	{
		FEvsWorldDoc Doc;
		Doc.World.WorldId = TEXT("PCGVEG");
		Doc.World.Name = TEXT("PCG の植生の試験");
		Doc.World.Seed = Seed;
		Doc.World.SizeM = 1024;
		Doc.World.NextSerial = 1;
		FEvsTownDef Town;
		Town.Id = EvsWorldDocOps::IssueId(Doc, TEXT("TWN"));
		Town.Name = Town.Id;
		Town.Center = FVector2D(0.0, 0.0);
		Town.RadiusM = 60.0;
		Town.BuildingQuota.Add(TEXT("House"), 4);
		Doc.Towns.Add(Town);
		FEvsTownDef East;
		East.Id = EvsWorldDocOps::IssueId(Doc, TEXT("TWN"));
		East.Name = East.Id;
		East.Center = FVector2D(0.0, 400.0);
		East.RadiusM = 40.0;
		Doc.Towns.Add(East);
		FEvsConnectionDef Road;
		Road.Id = EvsWorldDocOps::IssueId(Doc, TEXT("CON"));
		Road.FromTown = Town.Id;
		Road.ToTown = East.Id;
		Road.WidthM = 6.0;
		Doc.Roads.Connections.Add(Road);
		FEvsForestDef Forest;
		Forest.Id = EvsWorldDocOps::IssueId(Doc, TEXT("FOR"));
		Forest.Name = Forest.Id;
		Forest.Center = FVector2D(0.0, -300.0);
		Forest.RadiusM = FVector2D(200.0, 200.0);
		Forest.Density = 0.9;
		Doc.Sketch.Forests.Add(Forest);
		FEvsProtectArea Area;
		Area.Id = EvsWorldDocOps::IssueId(Doc, TEXT("PRT"));
		Area.Name = Area.Id;
		Area.Polygon = { FVector2D(-60.0, -360.0), FVector2D(20.0, -360.0), FVector2D(20.0, -280.0), FVector2D(-60.0, -280.0) };
		Area.NoVegetation = true;
		Doc.Protect.Areas.Add(Area);
		return Doc;
	}

	bool PcgVegSame(const TArray<FEvsVegInstance>& A, const TArray<FEvsVegInstance>& B)
	{
		if (A.Num() != B.Num())
		{
			return false;
		}
		for (int32 I = 0; I < A.Num(); ++I)
		{
			if (!A[I].PosM.Equals(B[I].PosM, 1e-6) || A[I].Kind != B[I].Kind || !FMath::IsNearlyEqual(A[I].Scale, B[I].Scale, 1e-6))
			{
				return false;
			}
		}
		return true;
	}
}

// 1 タイル：PCG で木・低木・小物が立ち、世界の決まり（町・街道・保護範囲など）を破らず、同じ入力からは同じ並び、種が違えば別の並び。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPcgVegetationTileTest, "Evs.Editor.PcgVegetation.Tile", EvsPcgVegTestFlags)
bool FEvsPcgVegetationTileTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper Wrapper;
	if (!TestTrue(TEXT("エディターのワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Editor)))
	{
		return false;
	}
	UWorld* World = Wrapper.GetTestWorld();
	const FEvsWorldDoc Doc = PcgVegMakeDoc(4242);
	const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
	const FEvsGenTerrain Terrain(Doc.MakeTerrainSampler(), Plan);
	const TSharedRef<const EvsVegetation::FRules> Rules = MakeShared<EvsVegetation::FRules>(Doc, Plan, Terrain);

	// 森のタイル（-256..0, -512..-256）と、町と街道のタイル（0..256, 0..256）。
	const FIntPoint ForestTile(-1, -2);
	const FIntPoint TownTile(0, 0);
	TArray<FEvsVegInstance> Forest, Town, Again, OtherSeed;
	FString Error;
	if (!TestTrue(FString::Printf(TEXT("森のタイルを PCG で作れる（%s）"), *Error), EvsPcgVegetation::GenerateTile(World, Rules, Doc.World.Seed, ForestTile, Forest, Error))
		|| !TestTrue(FString::Printf(TEXT("町のタイルを PCG で作れる（%s）"), *Error), EvsPcgVegetation::GenerateTile(World, Rules, Doc.World.Seed, TownTile, Town, Error)))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	int32 Counts[EvsVegetation::KindCount] = {};
	for (const FEvsVegInstance& V : Forest)
	{
		++Counts[V.Kind];
	}
	int32 TownTrees = 0;
	for (const FEvsVegInstance& V : Town)
	{
		TownTrees += V.Kind == EvsVegetation::KindTree ? 1 : 0;
	}
	AddInfo(FString::Printf(TEXT("森のタイル：木 %d・低木 %d・岩 %d・倒木 %d・下草 %d。町のタイルの木 %d"),
		Counts[0], Counts[1], Counts[2], Counts[3], Counts[4], TownTrees));
	TestTrue(TEXT("森には木が多く立つ（150 本より多い）"), Counts[EvsVegetation::KindTree] > 150);
	TestTrue(TEXT("森には低木と小物（岩・倒木・下草）も立つ"), Counts[1] > 0 && Counts[2] > 0 && Counts[3] > 0 && Counts[4] > 0);
	// 比べ：同じタイルを前の決まり（G9 のマス目の抽選）で作った木の数。割合の決まりは同じなので、数は近くなるはず。
	int32 G9Forest = 0, G9Town = 0;
	{
		TArray<FEvsVegInstance> Old;
		EvsVegetation::BuildTile(Doc, Plan, Terrain, ForestTile, Old);
		for (const FEvsVegInstance& V : Old) { G9Forest += V.Kind == EvsVegetation::KindTree ? 1 : 0; }
		Old.Reset();
		EvsVegetation::BuildTile(Doc, Plan, Terrain, TownTile, Old);
		for (const FEvsVegInstance& V : Old) { G9Town += V.Kind == EvsVegetation::KindTree ? 1 : 0; }
	}
	AddInfo(FString::Printf(TEXT("前の決まり（G9）の木：森のタイル %d・町のタイル %d"), G9Forest, G9Town));
	TestTrue(TEXT("森の木の数は、前の決まりと 2 割以内で同じ"), FMath::Abs(Counts[EvsVegetation::KindTree] - G9Forest) <= G9Forest * 0.2);
	TestTrue(TEXT("森の外（町のタイル）の木は、森より少ない"), TownTrees * 3 < Counts[EvsVegetation::KindTree]);

	bool bInside = true;
	for (const FEvsVegInstance& V : Forest)
	{
		bInside &= V.PosM.X >= -256.0 && V.PosM.X < 0.0 && V.PosM.Y >= -512.0 && V.PosM.Y < -256.0;
	}
	TestTrue(TEXT("森のタイルの植生は、そのタイルの中だけ（隣と重ならない）"), bInside);

	FEvsVegetation Both;
	Both.Tiles.Add(ForestTile, Forest);
	Both.Tiles.Add(TownTile, Town);
	const TArray<FString> Violations = EvsVegetation::FindViolations(Doc, Plan, Terrain, Both);
	for (const FString& V : Violations)
	{
		AddError(V);
	}
	TestEqual(TEXT("町・街道・保護範囲などの立たない範囲に、植生が無い"), Violations.Num(), 0);

	TestTrue(TEXT("同じ入力からは、同じ並び"), EvsPcgVegetation::GenerateTile(World, Rules, Doc.World.Seed, ForestTile, Again, Error) && PcgVegSame(Again, Forest));
	TestTrue(TEXT("世界の種が違えば、別の並び"), EvsPcgVegetation::GenerateTile(World, Rules, Doc.World.Seed + 1, ForestTile, OtherSeed, Error) && !PcgVegSame(OtherSeed, Forest));
	TestNotEqual(TEXT("タイルの種は、タイルごとに違う"), EvsPcgVegetation::TileSeed(1, FIntPoint(0, 0)), EvsPcgVegetation::TileSeed(1, FIntPoint(0, 1)));

	Wrapper.DestroyTestWorld(true);
	return true;
}

#endif
