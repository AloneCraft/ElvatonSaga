// 世界のダンジョン（DEC-290）をゲームで出す試験：世界情報のダンジョンを組み立て、中の宝箱と敵の群れを野のものと一緒に出し、
// 範囲を「ダンジョンの中」（いのりの輪・ステップの決まり）に加える。仮の場面のダンジョンも残る。
// 注意：まとめ読み込みで名前がぶつからないよう、補助の名前には Ewd の頭を付ける。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "EvsDungeon.h"
#include "EvsDungeonGimmick.h"
#include "EvsDungeonActor.h"
#include "EvsGameFramework.h"
#include "EvsGameSubsystems.h"
#include "EvsWorldActors.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EwdFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	// 部屋 2 つの 7×5 の並び。入口は南の縁、出口は北の部屋。
	FEvsWorldDungeon EwdDungeon()
	{
		FEvsWorldDungeon Dungeon;
		Dungeon.Id = TEXT("DGN-000001");
		Dungeon.Key = TEXT("ewd");
		Dungeon.Name = TEXT("試験の洞窟");
		Dungeon.Kind = TEXT("cave");
		Dungeon.Tier = 1;
		Dungeon.Layout.Id = TEXT("ewd");
		Dungeon.Layout.Width = 7;
		Dungeon.Layout.Height = 5;
		Dungeon.Layout.CellM = 8.0;
		Dungeon.Layout.Rows = {
			TEXT("#######"),
			TEXT("#..X..#"),
			TEXT("###+###"),
			TEXT("#.....#"),
			TEXT("###E###"),
		};
		EvsDungeon::PlaceEntranceAt(Dungeon.Layout, FVector2D(-300.0, 300.0));
		FEvsWorldChest Chest;
		Chest.Id = TEXT("CHS-000002");
		Chest.Center = EvsDungeon::CellCenterM(Dungeon.Layout, FIntPoint(1, 1));
		FEvsWorldChestItem Line;
		Line.Item = TEXT("potion");
		Line.Count = 1;
		Chest.Items.Add(Line);
		Dungeon.Chests.Add(Chest);
		FEvsWorldEnemyGroup Group;
		Group.Id = TEXT("ENM-000003");
		Group.UnitType = TEXT("mon_001");
		Group.Count = 2;
		Group.Center = EvsDungeon::CellCenterM(Dungeon.Layout, FIntPoint(3, 3));
		Group.SpreadM = 4.0;
		Dungeon.EnemyGroups.Add(Group);
		return Dungeon;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEwdInGameTest, "Evs.Game.WorldDungeons.InGame", EwdFlags)
bool FEvsEwdInGameTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper Wrapper;
	if (!TestTrue(TEXT("ゲーム用のワールドを作れる（世界情報つき）"), Wrapper.CreateTestWorld(EWorldType::Game)))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	UWorld* World = Wrapper.GetTestWorld();
	UEvsMasterDataSubsystem* Master = World->GetGameInstance()->GetSubsystem<UEvsMasterDataSubsystem>();
	AEvsWorldInfo* Info = World->SpawnActor<AEvsWorldInfo>();
	if (!TestNotNull(TEXT("世界情報を置ける"), Info) || !TestNotNull(TEXT("マスターデータ"), Master))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	Info->WorldId = Master->Get().Scenario.WorldId;
	FEvsTownAnchor Anchor;
	Anchor.TownId = TEXT("EWD-TOWN");
	Anchor.Name = TEXT("試験の町");
	Anchor.RadiusM = 40.0;
	Info->Towns.Add(Anchor);
	Info->StartTownId = Anchor.TownId;
	const FEvsWorldDungeon Dungeon = EwdDungeon();
	Info->Dungeons.Add(Dungeon);
	if (TestTrue(TEXT("ゲームを開始できる"), Wrapper.BeginPlayInTestWorld()))
	{
		int32 Actors = 0;
		for (TActorIterator<AEvsDungeonActor> It(World); It; ++It)
		{
			++Actors;
		}
		TestEqual(TEXT("ダンジョンの組み立ては、世界のダンジョン 1 と場面のダンジョンの数の和"), Actors, 1 + Master->Get().Scenario.Dungeons.Num());
		bool bChest = false;
		for (TActorIterator<AEvsChest> It(World); It; ++It)
		{
			const FVector L = It->GetActorLocation();
			bChest |= FVector2D(L.X, L.Y).Equals(Dungeon.Chests[0].Center * 100.0, 1.0);
		}
		TestTrue(TEXT("ダンジョンの中の宝箱が、その部屋に出る"), bChest);
		AEvsGameMode* GameMode = World->GetAuthGameMode<AEvsGameMode>();
		if (TestNotNull(TEXT("進行役"), GameMode))
		{
			TestEqual(TEXT("出した群れは、ダンジョンの群れ 1 と場面の群れの数の和"), GameMode->GetEnemyGroupCount(), 1 + Master->Get().Scenario.EnemyGroups.Num());
			const bool bSite = GameMode->GetTravelDungeons().ContainsByPredicate([](const EvsTravel::FDungeonSite& S) { return S.Id == FName(TEXT("DGN-000001")); });
			TestTrue(TEXT("ダンジョンの範囲が「ダンジョンの中」に加わる"), bSite);
		}
	}
	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

// 出口の先（DEC-333。坑道）：先を持つダンジョンの出口のマスに立つと、先へ出る。先を持たないダンジョンの出口は、何も起きない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEwdExitToTest, "Evs.Game.WorldDungeons.ExitTo", EwdFlags)
bool FEvsEwdExitToTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper Wrapper;
	if (!TestTrue(TEXT("ゲーム用のワールドを作れる（世界情報つき）"), Wrapper.CreateTestWorld(EWorldType::Game)))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	UWorld* World = Wrapper.GetTestWorld();
	UEvsMasterDataSubsystem* Master = World->GetGameInstance()->GetSubsystem<UEvsMasterDataSubsystem>();
	AEvsWorldInfo* Info = World->SpawnActor<AEvsWorldInfo>();
	if (!TestNotNull(TEXT("世界情報を置ける"), Info) || !TestNotNull(TEXT("マスターデータ"), Master))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	Info->WorldId = Master->Get().Scenario.WorldId;
	FEvsTownAnchor Anchor;
	Anchor.TownId = TEXT("EWD-TOWN");
	Anchor.Name = TEXT("試験の町");
	Anchor.RadiusM = 40.0;
	Info->Towns.Add(Anchor);
	Info->StartTownId = Anchor.TownId;
	FEvsWorldDungeon WithExit = EwdDungeon();	// 先を持つ
	WithExit.Id = TEXT("DGN-000001");
	const FVector2D ExitTo(-900.0, 900.0);
	WithExit.bHasExitTo = true;
	WithExit.ExitToX = ExitTo.X;
	WithExit.ExitToY = ExitTo.Y;
	FEvsWorldDungeon Plain = EwdDungeon();	// 先を持たない（遠くへ置き直す）
	Plain.Id = TEXT("DGN-000010");
	Plain.Key = TEXT("ewd2");
	Plain.Layout.Id = TEXT("ewd2");
	Plain.Chests.Reset();
	Plain.EnemyGroups.Reset();
	EvsDungeon::PlaceEntranceAt(Plain.Layout, FVector2D(-300.0, -600.0));
	Info->Dungeons.Add(WithExit);
	Info->Dungeons.Add(Plain);
	if (TestTrue(TEXT("ゲームを開始できる"), Wrapper.BeginPlayInTestWorld()))
	{
		AEvsGameMode* GameMode = World->GetAuthGameMode<AEvsGameMode>();
		UEvsUnitSubsystem* Units = World->GetSubsystem<UEvsUnitSubsystem>();
		if (TestNotNull(TEXT("進行役"), GameMode) && TestNotNull(TEXT("単位の台帳"), Units))
		{
			auto PutLeader = [Units](const FVector2D& M) { Units->SetLeaderLocation(FVector(M.X * 100.0, M.Y * 100.0, 0.0)); };
			const FVector2D WithExitCell = EvsDungeon::CellCenterM(WithExit.Layout, EvsDungeon::FindCells(WithExit.Layout, EvsDungeon::Exit)[0]);
			const FVector2D PlainCell = EvsDungeon::CellCenterM(Plain.Layout, EvsDungeon::FindCells(Plain.Layout, EvsDungeon::Exit)[0]);

			// 入口のマスでは何も起きない（出口のマスだけが働く）。
			PutLeader(EvsDungeon::CellCenterM(WithExit.Layout, EvsDungeon::FindCells(WithExit.Layout, EvsDungeon::Entrance)[0]));
			TestFalse(TEXT("入口のマスに立っても、先へは出ない"), GameMode->UpdateDungeonExitTo());

			// 先を持たないダンジョンの出口に立っても、動かさない。
			PutLeader(PlainCell);
			TestFalse(TEXT("先を持たないダンジョンの出口では、何も起きない"), GameMode->UpdateDungeonExitTo());
			TestTrue(TEXT("位置も変わらない"), FVector2D(Units->GetLeaderLocation().X, Units->GetLeaderLocation().Y).Equals(PlainCell * 100.0, 1.0));

			// 出口のマスの少し外（隣のマス）では働かない。
			PutLeader(WithExitCell + FVector2D(WithExit.Layout.CellM, 0.0));
			TestFalse(TEXT("出口のマスの外では、先へは出ない"), GameMode->UpdateDungeonExitTo());

			// 先を持つダンジョンの出口のマスに立つと、先へ出る。
			PutLeader(WithExitCell);
			TestTrue(TEXT("出口のマスに立つと、先へ出る"), GameMode->UpdateDungeonExitTo());
			const FVector After = Units->GetLeaderLocation();
			TestTrue(TEXT("先頭の人は、出る先の点にいる"), FVector2D(After.X, After.Y).Equals(ExitTo * 100.0, 1.0));
			TestTrue(TEXT("出る先はダンジョンの外（ここは地上）"), GameMode->GetCurrentPlaceKind() == EEvsPlaceKind::Overworld);
			TestFalse(TEXT("出た直後に、もう一度出ることはない"), GameMode->UpdateDungeonExitTo());
		}
	}
	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

// 両口の外の口の見張りの規則（DEC-437）：離れているのを一度見てからでないと入らない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEwdMouthRulesTest, "Evs.Game.WorldDungeons.MouthRules", EwdFlags)
bool FEvsEwdMouthRulesTest::RunTest(const FString& Parameters)
{
	TArray<EvsTravel::FDungeonSite> Sites;
	Sites.SetNum(2);
	Sites[0].Id = FName(TEXT("DGN-000001"));	// 一方通行（坑道）
	Sites[0].bHasExitTo = true;
	Sites[0].ExitToM = FVector2D(-100.0, 0.0);
	Sites[1].Id = FName(TEXT("DGN-000002"));	// 両口
	Sites[1].bHasExitTo = true;
	Sites[1].bTwoWay = true;
	Sites[1].ExitToM = FVector2D(100.0, 0.0);
	const FVector2D Mouth = Sites[1].ExitToM;
	const FVector2D Far = Mouth + FVector2D(EvsTravel::MouthLeaveM + 1.0, 0.0);
	const FVector2D Between = Mouth + FVector2D((EvsTravel::MouthEnterM + EvsTravel::MouthLeaveM) * 0.5, 0.0);

	EvsTravel::FMouthWatch Watch;
	TestEqual(TEXT("始めから口のそばにいても、入らない（読み込んだ直後）"), Watch.Observe(Mouth, Sites), static_cast<int32>(INDEX_NONE));
	TestEqual(TEXT("少し離れただけでは、まだ入れる状態にならない"), Watch.Observe(Between, Sites), static_cast<int32>(INDEX_NONE));
	TestEqual(TEXT("だから、そのまま口へ戻っても入らない"), Watch.Observe(Mouth, Sites), static_cast<int32>(INDEX_NONE));
	TestEqual(TEXT("離れたときは、まだ入らない"), Watch.Observe(Far, Sites), static_cast<int32>(INDEX_NONE));
	TestEqual(TEXT("離れてから口へ近づくと、両口の洞窟へ入る"), Watch.Observe(Mouth, Sites), 1);
	TestEqual(TEXT("続けて 2 度は入らない"), Watch.Observe(Mouth, Sites), static_cast<int32>(INDEX_NONE));
	Watch.Observe(Far, Sites);
	Watch.Settle(Mouth, Sites);
	TestEqual(TEXT("口のそばへ移された直後は、入らない"), Watch.Observe(Mouth, Sites), static_cast<int32>(INDEX_NONE));
	Watch.Observe(Far, Sites);
	TestEqual(TEXT("一方通行の洞窟の出る先へ近づいても、入らない"), Watch.Observe(Sites[0].ExitToM, Sites), static_cast<int32>(INDEX_NONE));
	return true;
}

// 両口の洞窟を通しで：中から出る → 出た直後は入らない → 離れて戻ると、出口の隣のマスへ入る → 入った直後は出ない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEwdTwoWayTest, "Evs.Game.WorldDungeons.TwoWay", EwdFlags)
bool FEvsEwdTwoWayTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper Wrapper;
	if (!TestTrue(TEXT("ゲーム用のワールドを作れる（両口）"), Wrapper.CreateTestWorld(EWorldType::Game)))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	UWorld* World = Wrapper.GetTestWorld();
	UEvsMasterDataSubsystem* Master = World->GetGameInstance()->GetSubsystem<UEvsMasterDataSubsystem>();
	AEvsWorldInfo* Info = World->SpawnActor<AEvsWorldInfo>();
	if (!TestNotNull(TEXT("世界情報を置ける"), Info) || !TestNotNull(TEXT("マスターデータ"), Master))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	Info->WorldId = Master->Get().Scenario.WorldId;
	FEvsTownAnchor Anchor;
	Anchor.TownId = TEXT("EWD-TOWN");
	Anchor.Name = TEXT("試験の町");
	Anchor.RadiusM = 40.0;
	Info->Towns.Add(Anchor);
	Info->StartTownId = Anchor.TownId;
	FEvsWorldDungeon TwoWay = EwdDungeon();
	const FVector2D Mouth(-900.0, 900.0);
	TwoWay.bHasExitTo = true;
	TwoWay.bExitTwoWay = true;
	TwoWay.ExitToX = Mouth.X;
	TwoWay.ExitToY = Mouth.Y;
	Info->Dungeons.Add(TwoWay);
	if (TestTrue(TEXT("ゲームを開始できる"), Wrapper.BeginPlayInTestWorld()))
	{
		AEvsGameMode* GameMode = World->GetAuthGameMode<AEvsGameMode>();
		UEvsUnitSubsystem* Units = World->GetSubsystem<UEvsUnitSubsystem>();
		FIntPoint Cell;
		if (TestNotNull(TEXT("進行役"), GameMode) && TestNotNull(TEXT("単位の台帳"), Units) && TestTrue(TEXT("出口の隣に立つマスがある"), EvsDungeon::FindMouthCell(TwoWay.Layout, Cell)))
		{
			auto PutLeader = [Units](const FVector2D& M) { Units->SetLeaderLocation(FVector(M.X * 100.0, M.Y * 100.0, 0.0)); };
			auto LeaderAt = [Units](const FVector2D& M) { const FVector L = Units->GetLeaderLocation(); return FVector2D(L.X, L.Y).Equals(M * 100.0, 1.0); };
			PutLeader(EvsDungeon::CellCenterM(TwoWay.Layout, EvsDungeon::FindCells(TwoWay.Layout, EvsDungeon::Exit)[0]));
			TestTrue(TEXT("出口のマスから、外の口へ出る"), GameMode->UpdateDungeonExitTo() && LeaderAt(Mouth));
			TestFalse(TEXT("出た直後に、中へ戻されない"), GameMode->UpdateDungeonMouth());
			PutLeader(Mouth + FVector2D(EvsTravel::MouthLeaveM + 5.0, 0.0));
			TestFalse(TEXT("離れている間は入らない"), GameMode->UpdateDungeonMouth());
			PutLeader(Mouth);
			TestTrue(TEXT("口へ近づくと、中へ入る"), GameMode->UpdateDungeonMouth());
			TestTrue(TEXT("出口の隣のマスに立つ"), LeaderAt(EvsDungeon::CellCenterM(TwoWay.Layout, Cell)));
			TestTrue(TEXT("ダンジョンの中にいる"), GameMode->GetCurrentPlaceKind() == EEvsPlaceKind::Dungeon);
			TestFalse(TEXT("入った直後に、また外へ出ない"), GameMode->UpdateDungeonExitTo());
		}
	}
	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

namespace
{
	FEvsWorldGimmick EwdGimmick(const TCHAR* Id, const TCHAR* Kind, int32 Col, int32 Row, const TCHAR* Target = TEXT(""), const TCHAR* Item = TEXT(""))
	{
		FEvsWorldGimmick G;
		G.Id = Id; G.Kind = Kind; G.Col = Col; G.Row = Row; G.Target = Target; G.Item = Item;
		return G;
	}
}

// 仕掛け（DEC-310）：閉じた扉は壁として組み立てられ、スイッチを踏むと開き、鍵穴は隣で鍵を持つときだけ開いて鍵が 1 つ減る。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEwdGimmickTest, "Evs.Game.WorldDungeons.Gimmicks", EwdFlags)
bool FEvsEwdGimmickTest::RunTest(const FString& Parameters)
{
	for (int32 Variant = 0; Variant < 3; ++Variant)
	{
		const bool bLock = Variant == 1;
		const bool bRock = Variant == 2;
		FTestWorldWrapper Wrapper;
		if (!TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)))
		{
			Wrapper.DestroyTestWorld(true);
			return false;
		}
		UWorld* World = Wrapper.GetTestWorld();
		UEvsMasterDataSubsystem* Master = World->GetGameInstance()->GetSubsystem<UEvsMasterDataSubsystem>();
		UEvsInventorySubsystem* Inventory = World->GetGameInstance()->GetSubsystem<UEvsInventorySubsystem>();
		UEvsProgressSubsystem* Progress = World->GetGameInstance()->GetSubsystem<UEvsProgressSubsystem>();
		if (Progress) { Progress->SetFlags(TArray<FName>()); }	// 前の回で開けた印を持ち越さない
		AEvsWorldInfo* Info = World->SpawnActor<AEvsWorldInfo>();
		if (!TestNotNull(TEXT("世界情報"), Info) || !TestNotNull(TEXT("マスターデータ"), Master) || !TestNotNull(TEXT("持ち物"), Inventory))
		{
			Wrapper.DestroyTestWorld(true);
			return false;
		}
		Info->WorldId = Master->Get().Scenario.WorldId;
		FEvsTownAnchor Anchor;
		Anchor.TownId = TEXT("EWD-TOWN");
		Anchor.Name = TEXT("試験の町");
		Anchor.RadiusM = 40.0;
		Info->Towns.Add(Anchor);
		Info->StartTownId = Anchor.TownId;
		FEvsWorldDungeon Dungeon = EwdDungeon();
		Dungeon.Chests.Reset();
		Dungeon.EnemyGroups.Reset();
		if (bRock)
		{
			// 行 3 の部屋：(1,3) に立って東を向き、(2,3) の岩を押して、(3,3) の板へのせる。板は (3,2) の扉につなぐ。
			Dungeon.Gimmicks = { EwdGimmick(TEXT("door1"), TEXT("door"), 3, 2), EwdGimmick(TEXT("rock1"), TEXT("rock"), 2, 3), EwdGimmick(TEXT("plate1"), TEXT("plate"), 3, 3, TEXT("door1")) };
		}
		else if (bLock)
		{
			Dungeon.Gimmicks = { EwdGimmick(TEXT("lock1"), TEXT("lock"), 3, 2, TEXT(""), TEXT("tool_kagi")) };
		}
		else
		{
			Dungeon.Gimmicks = { EwdGimmick(TEXT("door1"), TEXT("door"), 3, 2), EwdGimmick(TEXT("switch1"), TEXT("switch"), 1, 3, TEXT("door1")) };
		}
		Info->Dungeons.Add(Dungeon);
		if (!TestTrue(TEXT("ゲームを開始できる"), Wrapper.BeginPlayInTestWorld()))
		{
			Wrapper.DestroyTestWorld(true);
			continue;
		}
		AEvsGameMode* GameMode = World->GetAuthGameMode<AEvsGameMode>();
		UEvsUnitSubsystem* Units = World->GetSubsystem<UEvsUnitSubsystem>();
		if (!TestNotNull(TEXT("進行役"), GameMode) || !TestNotNull(TEXT("ユニット"), Units))
		{
			Wrapper.DestroyTestWorld(true);
			continue;
		}
		const auto WallCount = [GameMode]()
		{
			int32 Total = 0;
			for (const TObjectPtr<AEvsDungeonActor>& A : GameMode->GetDungeonActors()) { Total += A ? A->GetWallCount() : 0; }
			return Total;	// 仮の場面のダンジョンの壁は変わらないので、合計の差が扉の分
		};
		const auto StandAt = [&](int32 Col, int32 Row)
		{
			const FVector2D M = EvsDungeon::CellCenterM(Dungeon.Layout, FIntPoint(Col, Row));
			Units->SetLeaderLocation(FVector(M.X * 100.0, M.Y * 100.0, 0.0));
			GameMode->UpdateDungeonGimmicks();
		};
		const FString Who = bRock ? TEXT("岩と板") : (bLock ? TEXT("鍵穴") : TEXT("スイッチ"));
		const int32 ClosedWalls = WallCount();
		TestEqual(Who + TEXT("：始めは何も開いていない"), GameMode->GetOpenGimmicks(Dungeon.Id).Num(), 0);
		if (bRock)
		{
			const auto RockCell = [&]() { return GameMode->GetRockPositions(Dungeon.Id).FindRef(TEXT("rock1")); };
			TestEqual(TEXT("岩は始めのマスにいる"), RockCell(), FIntPoint(2, 3));
			Units->SetLeaderForward(FVector2D(0.0, 1.0));	// 東（列が増える向き）
			StandAt(0 + 1, 3);
			TestEqual(TEXT("1 回向いただけでは押せない"), RockCell(), FIntPoint(2, 3));
			GameMode->UpdateDungeonGimmicks();
			TestEqual(TEXT("続けて向くと 1 マス押せる（板のマスへ）"), RockCell(), FIntPoint(3, 3));
			TestTrue(TEXT("板に岩がのると扉が開く"), GameMode->GetOpenGimmicks(Dungeon.Id).Contains(TEXT("door1")));
			TestTrue(TEXT("開いた扉は進行の印に残る（保存される）"), Progress && Progress->HasFlag(FName(TEXT("gimmick_open:DGN-000001:door1"))));
			TestEqual(TEXT("岩を出したので、岩の見た目は 1 つ"), GameMode->GetDungeonActors().Num() > 0 ? GameMode->GetDungeonActors().Last()->GetRockCount() : -1, 1);
			Units->SetLeaderLocation(FVector(1.0e7, 1.0e7, 0.0));	// ダンジョンの外へ
			GameMode->UpdateDungeonGimmicks();
			TestEqual(TEXT("ダンジョンを出ると岩は始めへ戻る"), RockCell(), FIntPoint(2, 3));
			TestTrue(TEXT("岩が戻っても扉は開いたまま"), GameMode->GetOpenGimmicks(Dungeon.Id).Contains(TEXT("door1")));
			// 動かせない向き：壁（行 3 の左の端 (0,3) へは押せない）。(2,3) の岩を西から押す人は (3,3) に立つ。
			Units->SetLeaderForward(FVector2D(0.0, -1.0));
			StandAt(3, 3);
			GameMode->UpdateDungeonGimmicks();
			TestEqual(TEXT("押した先が空いていれば動く（西へ 1 マス）"), RockCell(), FIntPoint(1, 3));
			StandAt(2, 3);
			GameMode->UpdateDungeonGimmicks();
			TestEqual(TEXT("壁の手前（行 3 の端 (0,3) は壁）では、これ以上押せない"), RockCell(), FIntPoint(1, 3));
		}
		else if (bLock)
		{
			FEvsInventoryState State;
			Inventory->SetState(State);
			StandAt(3, 3);
			TestEqual(TEXT("鍵が無ければ隣に立っても開かない"), GameMode->GetOpenGimmicks(Dungeon.Id).Num(), 0);
			State.Items.Add(TEXT("tool_kagi"), 2);
			Inventory->SetState(State);
			StandAt(2, 3);
			TestEqual(TEXT("鍵穴の隣でないと開かない"), GameMode->GetOpenGimmicks(Dungeon.Id).Num(), 0);
			StandAt(3, 3);
			TestTrue(TEXT("鍵を持って隣に立つと開く"), GameMode->GetOpenGimmicks(Dungeon.Id).Contains(TEXT("lock1")));
			TestEqual(TEXT("鍵が 1 つ減る"), Inventory->GetState().Items.FindRef(TEXT("tool_kagi")), 1);
		}
		else
		{
			StandAt(2, 3);
			TestEqual(TEXT("スイッチでないマスを踏んでも開かない"), GameMode->GetOpenGimmicks(Dungeon.Id).Num(), 0);
			StandAt(1, 3);
			TestTrue(TEXT("スイッチを踏むと扉が開く"), GameMode->GetOpenGimmicks(Dungeon.Id).Contains(TEXT("door1")));
		}
		TestTrue(Who + TEXT("：開くと扉のマスの壁が無くなる"), WallCount() < ClosedWalls);
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
	}
	return true;
}

#endif
