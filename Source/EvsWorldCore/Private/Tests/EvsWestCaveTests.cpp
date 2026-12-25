// 西の土地・北西の土地・輪の島々の洞窟 4 つ（DEC-403・412・451・457。手引き 43）の、世界のデータの試験。W2 だけにある。
// 確かめるのは、遊べるかどうか：仕掛けが決めた順に解ける、カギの箱に先に手が届く、奥の箱は星の巨人を倒すまで開かない、入口まで歩いて来られる。
#include "Misc/AutomationTest.h"
#include "Async/ParallelFor.h"
#include "EvsWorldDoc.h"
#include "EvsWorldGen.h"
#include "EvsMapImport.h"
#include "EvsDungeon.h"
#include "EvsDungeonGimmick.h"
#include "EvsDungeonPlacement.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsWestCaveTest
{
	const EAutomationTestFlags Flags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	bool LoadWorld(const TCHAR* Name, FEvsWorldDoc& OutDoc)
	{
		TArray<FString> Errors;
		return EvsWorldDocIO::Load(FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData") / Name), OutDoc, Errors);
	}

	const FEvsWorldDungeon* FindCave(const FEvsWorldDoc& Doc, const FString& Key)
	{
		return Doc.Dungeons.Dungeons.FindByPredicate([&Key](const FEvsWorldDungeon& D) { return D.Key == Key; });
	}

	FVector2D EntranceM(const FEvsWorldDungeon& Cave)
	{
		return EvsDungeon::CellCenterM(Cave.Layout, EvsDungeon::FindCells(Cave.Layout, EvsDungeon::Entrance)[0]);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWestCaveInsideTest, "Evs.Core.WorldDungeons.WestCaves", EvsWestCaveTest::Flags)
bool FEvsWestCaveInsideTest::RunTest(const FString& Parameters)
{
	using namespace EvsWestCaveTest;
	FEvsWorldDoc Doc, South;
	if (!TestTrue(TEXT("W2 を読める"), LoadWorld(TEXT("W2"), Doc)) || !TestTrue(TEXT("W1 を読める"), LoadWorld(TEXT("W1"), South)))
	{
		return false;
	}
	// 解く順：1 段ごとに、その前に届く所（届くカギの箱・スイッチ・板のどれか）で、次の扉か鍵穴を開ける。
	struct FStep { FIntPoint Use; const TCHAR* Opens; };
	struct FCave { const TCHAR* Key; const TCHAR* Name; FVector2D Entrance; TArray<FStep> Steps; TSet<FString> Items; };
	const TSet<FString> Kagi = { TEXT("tool_kagi") };
	const FCave Caves[] = {
		{ TEXT("tegata_cave"), TEXT("手形の洞窟"), FVector2D(-88.0, -3198.0), { { FIntPoint(5, 10), TEXT("door1") } }, {} },
		{ TEXT("fune_cave"), TEXT("帰らぬ船の洞窟"), FVector2D(-2536.0, -3288.0), { { FIntPoint(1, 5), TEXT("lock1") } }, Kagi },
		{ TEXT("kane_cave"), TEXT("凍った鐘の洞窟"), FVector2D(6191.0, -2663.0), { { FIntPoint(2, 14), TEXT("door1") } }, {} },
		{ TEXT("hoshi_cave"), TEXT("星の落ちた穴"), FVector2D(4192.0, -5254.0), { { FIntPoint(1, 9), TEXT("lock1") }, { FIntPoint(15, 10), TEXT("door1") }, { FIntPoint(5, 6), TEXT("door2") } }, Kagi },
	};
	for (const FCave& Row : Caves)
	{
		const FString Name(Row.Name);
		TestNull(Name + TEXT(" は W1 には無い（最初の配布に入らない）"), FindCave(South, Row.Key));
		const FEvsWorldDungeon* Cave = FindCave(Doc, Row.Key);
		if (!TestNotNull(Name + TEXT(" が W2 にある"), Cave))
		{
			continue;
		}
		TestTrue(Name + TEXT(" の名前・段・入口の位置"), Cave->Name == Name && Cave->Kind == TEXT("cave") && Cave->Tier == 6 && EntranceM(*Cave).Equals(Row.Entrance, 0.01));
		TArray<FString> Errors;
		TestTrue(Name + TEXT(" の仕掛けに誤りが無い"), EvsDungeonGimmick::Validate(Cave->Layout, Cave->Gimmicks, Errors));
		TestTrue(Name + TEXT(" は、奥まで解ける"), EvsDungeonGimmick::Solvable(Cave->Layout, Cave->Gimmicks, Row.Items));

		const FIntPoint Entrance = EvsDungeon::FindCells(Cave->Layout, EvsDungeon::Entrance)[0];
		TSet<FString> Open;
		for (const FStep& Step : Row.Steps)
		{
			const TSet<FIntPoint> Reach = EvsDungeon::Reachable(EvsDungeonGimmick::RuntimeLayout(Cave->Layout, Cave->Gimmicks, Open), Entrance);
			TestTrue(FString::Printf(TEXT("%s：%s を開ける所へ、開ける前に届く"), *Name, Step.Opens), Reach.Contains(Step.Use));
			const FEvsWorldGimmick* Shut = Cave->Gimmicks.FindByPredicate([&Step](const FEvsWorldGimmick& G) { return G.Id == Step.Opens; });
			TestTrue(FString::Printf(TEXT("%s：%s は、開けるまで通れない"), *Name, Step.Opens), Shut && !Reach.Contains(FIntPoint(Shut->Col, Shut->Row)));
			// 使う物が本当にそこにあるか：鍵穴ならカギの箱、扉ならつながったスイッチか板。
			const bool bLock = Shut && Shut->Kind == EvsDungeonGimmick::Lock;
			TestTrue(FString::Printf(TEXT("%s：%s を開ける物がある"), *Name, Step.Opens), bLock
				? Cave->Chests.ContainsByPredicate([&](const FEvsWorldChest& C) { return EvsDungeon::CellAtM(Cave->Layout, C.Center) == Step.Use && C.Items.Num() == 1 && C.Items[0].Item == Shut->Item && C.OpenFlag.IsEmpty(); })
				: Cave->Gimmicks.ContainsByPredicate([&](const FEvsWorldGimmick& G) { return FIntPoint(G.Col, G.Row) == Step.Use && G.Target == Step.Opens; }));
			Open.Add(Step.Opens);
		}
		const TSet<FIntPoint> All = EvsDungeon::Reachable(EvsDungeonGimmick::RuntimeLayout(Cave->Layout, Cave->Gimmicks, Open), Entrance);
		// 宝箱と群れは、全部開ければ届く床にあり、仕掛けのマスと重ならない。
		TSet<FIntPoint> Taken;
		for (const FEvsWorldGimmick& G : Cave->Gimmicks) { Taken.Add(FIntPoint(G.Col, G.Row)); }
		auto CheckSpot = [&](const FString& Id, const FVector2D& CenterM)
		{
			const FIntPoint Cell = EvsDungeon::CellAtM(Cave->Layout, CenterM);
			TestTrue(FString::Printf(TEXT("%s：%s は、届く床にあり、仕掛けやほかの物と重ならない"), *Name, *Id), All.Contains(Cell) && EvsDungeon::CellAt(Cave->Layout, Cell.X, Cell.Y) == EvsDungeon::Room && !Taken.Contains(Cell));
			Taken.Add(Cell);
		};
		for (const FEvsWorldChest& Chest : Cave->Chests) { CheckSpot(Chest.Id, Chest.Center); }
		for (const FEvsWorldEnemyGroup& Group : Cave->EnemyGroups) { CheckSpot(Group.Id, Group.Center); }
		// 奥で調べる物を置く点（出口のマス）。
		FVector2D ExitM;
		TestTrue(Name + TEXT(" の奥の点が決まる"), EvsDungeonPlacement::TalkerSpot(Cave->Layout, TEXT("exit"), ExitM)
			&& EvsDungeon::CellAtM(Cave->Layout, ExitM) == EvsDungeon::FindCells(Cave->Layout, EvsDungeon::Exit)[0]);
	}

	// 開く印：W2 では、星のまもりふだの箱だけが持つ。星の巨人は、その箱と同じ部屋に 1 体。
	const FEvsWorldDungeon* Hoshi = FindCave(Doc, TEXT("hoshi_cave"));
	if (!TestNotNull(TEXT("星の落ちた穴がある"), Hoshi))
	{
		return false;
	}
	auto CountFlags = [](const FEvsWorldDoc& In, FString& OutOwner)
	{
		int32 Flagged = 0;
		for (const FEvsWorldDungeon& D : In.Dungeons.Dungeons)
		{
			for (const FEvsWorldChest& C : D.Chests)
			{
				if (!C.OpenFlag.IsEmpty()) { ++Flagged; OutOwner = C.Items[0].Item + TEXT("/") + C.OpenFlag; }
			}
		}
		return Flagged;
	};
	FString Owner;
	TestEqual(TEXT("開く印を持つ箱は 1 つだけ"), CountFlags(Doc, Owner), 1);
	TestEqual(TEXT("それは星のまもりふだの箱で、星の巨人の印で開く"), Owner, FString(TEXT("key_hoshi_no_mamorifuda/story.boss_hoshi_cave")));
	const FEvsWorldEnemyGroup* Giant = Hoshi->EnemyGroups.FindByPredicate([](const FEvsWorldEnemyGroup& G) { return G.UnitType == TEXT("mon_boss_star_giant"); });
	const FEvsWorldChest* Charm = Hoshi->Chests.FindByPredicate([](const FEvsWorldChest& C) { return !C.OpenFlag.IsEmpty(); });
	TestTrue(TEXT("星の巨人は 1 体で、箱と同じ部屋にいる"), Giant && Charm && Giant->Count == 1 && FVector2D::Distance(Giant->Center, Charm->Center) < 24.0);

	// 書いて読んでも残り、持たない箱には書かない（W1 のファイルが変わらない）。
	const FString Dir = FPaths::ProjectSavedDir() / TEXT("Automation/WestCaves");
	FEvsWorldDoc Again;
	TArray<FString> Errors;
	FString Text;
	TestTrue(TEXT("書いて読み直せる"), EvsWorldDocIO::Save(Dir, Doc, Errors) && EvsWorldDocIO::Load(Dir, Again, Errors) && FFileHelper::LoadFileToString(Text, *(Dir / TEXT("dungeons.json"))));
	Owner.Reset();
	TestTrue(TEXT("開く印が残る"), CountFlags(Again, Owner) == 1 && Owner.EndsWith(TEXT("story.boss_hoshi_cave")));
	int32 Written = 0;
	for (int32 From = Text.Find(TEXT("\"openFlag\"")); From != INDEX_NONE; From = Text.Find(TEXT("\"openFlag\""), ESearchCase::CaseSensitive, ESearchDir::FromStart, From + 1)) { ++Written; }
	TestEqual(TEXT("ファイルに書くのは、持つ箱だけ"), Written, 1);
	IFileManager::Get().DeleteDirectory(*Dir, false, true);

	// story. で始まらない印は断る。
	for (FEvsWorldDungeon& D : Again.Dungeons.Dungeons)
	{
		if (D.Key == TEXT("hoshi_cave")) { D.Chests[0].OpenFlag = TEXT("boss_hoshi_cave"); }
	}
	Errors.Reset();
	TestTrue(TEXT("story. で始まらない開く印は、世界の検査が断る"), !EvsWorldDocOps::Validate(Again, Errors) && Errors.Num() == 1 && Errors[0].Contains(TEXT("openFlag")));
	return true;
}

// 入口：手形・船・鐘の 3 つは旅立ちの洞窟の北の口から、星の落ちた穴は輪の島々の桟橋の点から、歩いて来られる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWestCaveReachTest, "Evs.Core.WorldDungeons.WestCavesReach", EvsWestCaveTest::Flags)
bool FEvsWestCaveReachTest::RunTest(const FString& Parameters)
{
	using namespace EvsWestCaveTest;
	FEvsWorldDoc Doc;
	if (!TestTrue(TEXT("W2 を読める"), LoadWorld(TEXT("W2"), Doc)))
	{
		return false;
	}
	const FEvsWorldDungeon* North = FindCave(Doc, TEXT("tabidachi_cave"));
	const FEvsTerrainSampler Base = Doc.MakeTerrainSampler();
	const FEvsMaskTerrain* Mask = Base.GetMaskTerrain();
	if (!TestTrue(TEXT("旅立ちの洞窟と、分類つきの地形がある"), North && North->bHasExitTo && Mask))
	{
		return false;
	}
	const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
	const FEvsGenTerrain Terrain(Base, Plan);
	// 西側の範囲だけを 4m の升に分け（峠と浅瀬は狭いので、これより粗くしない）、出来上がりの地面で、立てる升（決めた傾きまで・深い水でない）を決める。
	const double CellM = 4.0;
	const FVector2D Min(-4500.0, -6200.0), Max(7800.0, 4300.0);
	const int32 CountX = static_cast<int32>((Max.X - Min.X) / CellM), CountY = static_cast<int32>((Max.Y - Min.Y) / CellM);
	auto At = [CountY](int32 X, int32 Y) { return X * CountY + Y; };
	auto CellOf = [=](const FVector2D& P) { return FIntPoint(FMath::Clamp(static_cast<int32>((P.X - Min.X) / CellM), 1, CountX - 2), FMath::Clamp(static_cast<int32>((P.Y - Min.Y) / CellM), 1, CountY - 2)); };
	TArray<float> Height;
	Height.SetNumUninitialized(CountX * CountY);
	ParallelFor(CountX, [&](int32 X)
	{
		for (int32 Y = 0; Y < CountY; ++Y)
		{
			Height[At(X, Y)] = static_cast<float>(Terrain.HeightM(Min.X + (X + 0.5) * CellM, Min.Y + (Y + 0.5) * CellM));
		}
	});
	auto CanStand = [&](int32 X, int32 Y, double MaxGrade)
	{
		const double GradeX = (Height[At(X + 1, Y)] - Height[At(X - 1, Y)]) / (2.0 * CellM);
		const double GradeY = (Height[At(X, Y + 1)] - Height[At(X, Y - 1)]) / (2.0 * CellM);
		const double H = Height[At(X, Y)], WX = Min.X + (X + 0.5) * CellM, WY = Min.Y + (Y + 0.5) * CellM;
		return GradeX * GradeX + GradeY * GradeY <= MaxGrade * MaxGrade && H > Doc.Terrain.SeaLevelM - 0.3 && !(Mask->IsLakeAt(WX, WY) && H <= Mask->LakeWaterLevelM() - 0.3);
	};
	auto Reach = [&](const FVector2D& Start, double MaxDegrees)
	{
		const double MaxGrade = FMath::Tan(FMath::DegreesToRadians(MaxDegrees));
		TArray<uint8> Seen;
		Seen.SetNumZeroed(CountX * CountY);
		TArray<FIntPoint> Queue;
		Queue.Add(CellOf(Start));
		Seen[At(Queue[0].X, Queue[0].Y)] = 1;
		for (int32 Head = 0; Head < Queue.Num(); ++Head)
		{
			const FIntPoint Cell = Queue[Head];
			for (const FIntPoint& Step : { FIntPoint(1, 0), FIntPoint(-1, 0), FIntPoint(0, 1), FIntPoint(0, -1) })
			{
				const int32 X = Cell.X + Step.X, Y = Cell.Y + Step.Y;
				if (X > 0 && Y > 0 && X < CountX - 1 && Y < CountY - 1 && !Seen[At(X, Y)] && CanStand(X, Y, MaxGrade))
				{
					Seen[At(X, Y)] = 1;
					Queue.Add(FIntPoint(X, Y));
				}
			}
		}
		return Seen;
	};
	auto Has = [&](const TArray<uint8>& Seen, const FVector2D& P) { const FIntPoint Cell = CellOf(P); return Seen[At(Cell.X, Cell.Y)] != 0; };

	const TArray<uint8> FromNorth = Reach(FVector2D(North->ExitToX, North->ExitToY), 30.0);	// 仲間の歩く道と同じ 30 度まで
	for (const TCHAR* Key : { TEXT("tegata_cave"), TEXT("fune_cave"), TEXT("kane_cave") })
	{
		const FEvsWorldDungeon* Cave = FindCave(Doc, Key);
		TestTrue(FString(Key) + TEXT(" の入口へ、旅立ちの洞窟の北の口から歩いて来られる"), Cave && Has(FromNorth, EntranceM(*Cave)));
	}
	const FEvsWorldDungeon* Hoshi = FindCave(Doc, TEXT("hoshi_cave"));
	const FVector2D Pier(4094.0, -5236.0);	// 輪の島々の桟橋を置く点（手引き 43）。桟橋そのものは、船（手引き 22）ができてから
	// 桟橋の上は約 37 度の岸。主人公（50 度まで登れる）は上がれるが、仲間の歩く道（30 度まで）は見つからない。桟橋を作るときに上がり坂を足す（手引き 43 の 7 節）。
	TestTrue(TEXT("星の落ちた穴の入口へ、桟橋の点から主人公が歩いて来られる"), Hoshi && Has(Reach(Pier, 50.0), EntranceM(*Hoshi)));
	TestTrue(TEXT("星の落ちた穴へは、船なしでは行けない（島の外から歩いて来られない）"), Hoshi && !Has(FromNorth, EntranceM(*Hoshi)));
	return true;
}

#endif
