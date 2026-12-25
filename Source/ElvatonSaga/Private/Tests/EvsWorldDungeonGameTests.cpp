// 世界のダンジョン（DEC-290）をゲームで出す試験：世界情報のダンジョンを組み立て、中の宝箱と敵の群れを野のものと一緒に出し、
// 範囲を「ダンジョンの中」（いのりの輪・ステップの決まり）に加える。仮の場面のダンジョンも残る。
// 注意：まとめ読み込みで名前がぶつからないよう、補助の名前には Ewd の頭を付ける。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "EvsDungeon.h"
#include "EvsDungeonGimmick.h"
#include "EvsDungeonPlacement.h"
#include "EvsEvents.h"
#include "EvsDungeonActor.h"
#include "EvsIceBridge.h"
#include "EvsUnitSubsystem.h"
#include "EvsGameFramework.h"
#include "EvsGameSubsystems.h"
#include "EvsWorldActors.h"
#include "EvsWorldDoc.h"
#include "Misc/Paths.h"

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
	if (TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithEveryone(Wrapper)))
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
	if (TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithEveryone(Wrapper)))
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
	if (TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithEveryone(Wrapper)))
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
		if (!TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithEveryone(Wrapper)))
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

// 氷の橋（手引き 40 の 5 節。DEC-456）：品が無いと渡れない・使うと 1 つ減る・渡り終えると閉じる・スイッチで横の扉が開く・箱へ戻る条件。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEwdIceBridgeTest, "Evs.Game.DungeonGimmick.IceBridge", EwdFlags)
bool FEvsEwdIceBridgeTest::RunTest(const FString& Parameters)
{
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
	AEvsWorldInfo* Info = World->SpawnActor<AEvsWorldInfo>();
	if (!TestNotNull(TEXT("世界情報"), Info) || !TestNotNull(TEXT("マスターデータ"), Master) || !TestNotNull(TEXT("持ち物"), Inventory) || !TestNotNull(TEXT("進行の印"), Progress))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	Progress->SetFlags(TArray<FName>());
	Inventory->SetState(FEvsInventoryState());
	Info->WorldId = Master->Get().Scenario.WorldId;
	FEvsTownAnchor Anchor;
	Anchor.TownId = TEXT("EWD-TOWN");
	Anchor.Name = TEXT("試験の町");
	Anchor.RadiusM = 40.0;
	Info->Towns.Add(Anchor);
	Info->StartTownId = Anchor.TownId;
	// 列 3 をまっすぐ北へ：入口 (3,6) → 橋 (3,4) → 渡った先 (3,2)。横道（列 1）は扉 (1,4) でふさがり、スイッチ (3,1) で開く。
	FEvsWorldDungeon Dungeon = EwdDungeon();
	Dungeon.EnemyGroups.Reset();
	Dungeon.Layout.Height = 7;
	Dungeon.Layout.Rows = {
		TEXT("#######"),
		TEXT("#+++X##"),
		TEXT("#+#+###"),
		TEXT("#+#+###"),
		TEXT("#+#+###"),
		TEXT("#++.###"),
		TEXT("###E###"),
	};
	EvsDungeon::PlaceEntranceAt(Dungeon.Layout, FVector2D(-300.0, 300.0));
	Dungeon.Chests.SetNum(1);
	Dungeon.Chests[0].Center = EvsDungeon::CellCenterM(Dungeon.Layout, FIntPoint(2, 5));
	Dungeon.Chests[0].Items[0].Item = EvsIceBridge::ItemId;
	FEvsWorldChestItem Extra;
	Extra.Item = TEXT("potion");
	Extra.Count = 1;
	Dungeon.Chests[0].Items.Add(Extra);
	Dungeon.Gimmicks = { EwdGimmick(TEXT("door1"), TEXT("door"), 1, 4), EwdGimmick(TEXT("switch1"), TEXT("switch"), 3, 1, TEXT("door1")),
		EwdGimmick(TEXT("bridge1"), TEXT("lock"), 3, 4, TEXT(""), EvsIceBridge::ItemId) };
	Info->Dungeons.Add(Dungeon);
	if (!TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithEveryone(Wrapper)))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	AEvsGameMode* GameMode = World->GetAuthGameMode<AEvsGameMode>();
	UEvsUnitSubsystem* Units = World->GetSubsystem<UEvsUnitSubsystem>();
	AEvsIceBridge* Bridge = GameMode ? GameMode->GetIceBridge(Dungeon.Id, TEXT("bridge1")) : nullptr;
	AEvsChest* Chest = nullptr;
	for (TActorIterator<AEvsChest> It(World); It; ++It)
	{
		if (It->GetChestId() == FName(*Dungeon.Chests[0].Id)) { Chest = *It; }
	}
	if (!TestNotNull(TEXT("ユニット"), Units) || !TestNotNull(TEXT("氷の橋が置かれる"), Bridge) || !TestNotNull(TEXT("宝箱"), Chest))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	const auto CellCm = [&](int32 Col, int32 Row)
	{
		const FVector2D M = EvsDungeon::CellCenterM(Dungeon.Layout, FIntPoint(Col, Row));
		return FVector(M.X * 100.0, M.Y * 100.0, 0.0);
	};
	const auto StandAt = [&](int32 Col, int32 Row)
	{
		Units->SetLeaderLocation(CellCm(Col, Row));
		GameMode->UpdateDungeonGimmicks();
	};
	const auto Leave = [&]()
	{
		Units->SetLeaderLocation(FVector(1.0e7, 1.0e7, 0.0));
		GameMode->UpdateDungeonGimmicks();
	};
	const auto Wait = [&](double Sec)
	{
		for (double T = 0.0; T < Sec; T += 0.05) { Wrapper.TickTestWorld(0.05f); }
	};
	const auto IsOpen = [&](const TCHAR* Id) { return GameMode->GetOpenGimmicks(Dungeon.Id).Contains(Id); };
	const FName Doll(EvsIceBridge::ItemId);
	const FName ChestId(*Dungeon.Chests[0].Id);
	const auto TakeDoll = [&]()	// 箱から人形だけを受け取った形（薬は残す）
	{
		FEvsInventoryState State;
		State.Items.Add(Doll, 1);
		Inventory->SetState(State);
		Progress->SetFlag(EvsChest::TakenFlag(ChestId, 0, 1));
	};
	const auto BuildAndOpen = [&]()
	{
		StandAt(3, 5);
		GameMode->CloseDialogue();
		Wait(EvsIceBridge::BuildSec + 0.2);
		StandAt(3, 5);
	};

	StandAt(3, 5);
	TestFalse(TEXT("アイスドールが無いと渡れない"), IsOpen(TEXT("bridge1")) || Bridge->IsPassable());
	Leave();
	TestEqual(TEXT("箱を開ける前は、戻す物が無い"), Chest->GetTaken()[0], 0);

	TakeDoll();
	StandAt(3, 5);
	TestEqual(TEXT("使うと 1 つ減る"), Inventory->GetCount(Doll), 0);
	TestFalse(TEXT("組んでいる間は、まだ渡れない"), IsOpen(TEXT("bridge1")) || Bridge->IsPassable());
	FString Speaker, Text;
	bool bPageDone = false;
	TestTrue(TEXT("小人の場面が出る"), GameMode->GetDialogueView(Speaker, Text, bPageDone));
	GameMode->CloseDialogue();
	Wait(EvsIceBridge::BuildSec + 0.2);
	StandAt(3, 5);
	TestTrue(TEXT("組み終わると渡れる"), IsOpen(TEXT("bridge1")) && Bridge->IsPassable());
	TestEqual(TEXT("氷の板が全部見える"), Bridge->GetShownRows(), EvsIceBridge::Rows);
	TestFalse(TEXT("開いた印は残さない"), Progress->HasFlag(FName(TEXT("gimmick_open:DGN-000001:bridge1"))));

	StandAt(3, 4);
	StandAt(3, 3);
	TestTrue(TEXT("すぐ先では、まだ崩れない"), IsOpen(TEXT("bridge1")));
	StandAt(3, 2);
	TestFalse(TEXT("渡り終えると閉じる"), IsOpen(TEXT("bridge1")) || Bridge->IsPassable());
	Wait(EvsIceBridge::FallSec + 0.2);
	TestEqual(TEXT("氷の板は消える"), Bridge->GetShownRows(), 0);
	TestEqual(TEXT("中にいる間は、箱へ戻さない"), Chest->GetTaken()[0], 1);

	Leave();
	TestEqual(TEXT("スイッチを踏まずに外へ出ると、箱へ戻る"), Chest->GetTaken()[0], 0);

	TakeDoll();
	Leave();
	TestEqual(TEXT("持っていれば、箱へ戻さない"), Chest->GetTaken()[0], 1);
	BuildAndOpen();
	TestTrue(TEXT("もう一度組める"), IsOpen(TEXT("bridge1")));
	Leave();
	TestFalse(TEXT("渡らずに外へ出ても、谷に戻る"), IsOpen(TEXT("bridge1")) || Bridge->IsPassable());
	TestEqual(TEXT("そのときも箱へ戻る"), Chest->GetTaken()[0], 0);

	TakeDoll();
	Progress->ClearFlag(EvsChest::TakenFlag(ChestId, 0, 1));
	Progress->SetFlag(EvsChest::EmptyFlag(ChestId));	// 薬も受け取った、空の箱
	BuildAndOpen();
	Leave();
	TestTrue(TEXT("空の箱でも、人形だけが戻る"), Chest->GetTaken()[0] == 0 && Chest->GetTaken()[1] == 1 && !Chest->IsEmpty());

	TakeDoll();
	BuildAndOpen();
	StandAt(3, 4);
	StandAt(3, 2);
	StandAt(3, 1);
	TestTrue(TEXT("渡った先のスイッチで、横の扉が開く"), IsOpen(TEXT("door1")));
	TestTrue(TEXT("横の扉は印に残る"), Progress->HasFlag(FName(TEXT("gimmick_open:DGN-000001:door1"))));
	Leave();
	TestEqual(TEXT("横の扉が開いたら、箱へ戻さない"), Chest->GetTaken()[0], 1);

	// 前の進みの扉は、印の無い状態を読み込むと閉じる。
	Progress->SetFlags(TArray<FName>());
	GameMode->RebuildUnitsFromState();
	GameMode->UpdateDungeonGimmicks();
	TestFalse(TEXT("印の無い状態を読み込むと、横の扉も閉じる"), IsOpen(TEXT("door1")));
	Inventory->SetState(FEvsInventoryState());
	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

// 倒したら二度と出ない敵と、倒すまで開かない宝箱（DEC-412・457。星の落ちた穴の星の巨人）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEwdStarGiantTest, "Evs.Game.WorldDungeons.StarGiant", EwdFlags)
bool FEvsEwdStarGiantTest::RunTest(const FString& Parameters)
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
	UEvsInventorySubsystem* Inventory = World->GetGameInstance()->GetSubsystem<UEvsInventorySubsystem>();
	UEvsProgressSubsystem* Progress = World->GetGameInstance()->GetSubsystem<UEvsProgressSubsystem>();
	AEvsWorldInfo* Info = World->SpawnActor<AEvsWorldInfo>();
	if (!TestTrue(TEXT("ゲームの部品がそろう"), Info && Master && Inventory && Progress))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	const FName Flag(TEXT("story.boss_hoshi_cave")), StarCharm(TEXT("key_hoshi_no_mamorifuda"));
	int32 GiantType = INDEX_NONE;
	const FEvsUnitTypeDef* Giant = Master->Get().FindUnitType(TEXT("mon_boss_star_giant"), &GiantType);
	if (!TestNotNull(TEXT("星の巨人がいる"), Giant))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	TestTrue(TEXT("星の巨人：体力 3000・攻撃 220・守り 220・経験値 255・お金 0（【仮】）"), Giant->Name == TEXT("星の巨人") && Giant->MaxHp == 3000.f && Giant->Attack == 220.f && Giant->Defense == 220.f
		&& Giant->ExpReward == 255 && Giant->GoldReward == 0 && Giant->DefeatFlag == Flag);
	Progress->SetFlags(TArray<FName>());
	Inventory->SetState(FEvsInventoryState());
	Info->WorldId = Master->Get().Scenario.WorldId;
	FEvsTownAnchor Anchor;
	Anchor.TownId = TEXT("EWD-TOWN");
	Anchor.Name = TEXT("試験の町");
	Anchor.RadiusM = 40.0;
	Info->Towns.Add(Anchor);
	Info->StartTownId = Anchor.TownId;
	FEvsWorldDungeon Dungeon = EwdDungeon();
	Dungeon.EnemyGroups[0].UnitType = TEXT("mon_boss_star_giant");
	Dungeon.EnemyGroups[0].Count = 1;
	Dungeon.Chests[0].Items[0].Item = StarCharm.ToString();
	Dungeon.Chests[0].OpenFlag = Flag.ToString();
	Info->Dungeons.Add(Dungeon);
	if (!TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithEveryone(Wrapper)))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	AEvsGameMode* GameMode = World->GetAuthGameMode<AEvsGameMode>();
	UEvsUnitSubsystem* Units = World->GetSubsystem<UEvsUnitSubsystem>();
	AEvsChest* Chest = nullptr;
	for (TActorIterator<AEvsChest> It(World); It; ++It)
	{
		if (It->GetChestId() == FName(*Dungeon.Chests[0].Id)) { Chest = *It; }
	}
	if (!TestTrue(TEXT("進行役・ユニット・宝箱がある"), GameMode && Units && Chest))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	FString Message;
	TestTrue(TEXT("倒す前の箱は閉じている"), Chest->IsLocked() && Chest->GetLabel() == TEXT("宝箱（閉じている）"));
	TestFalse(TEXT("倒す前の箱は開かない"), Chest->Interact(nullptr, Message));
	TestTrue(TEXT("何も手に入らず、開けた印も付かない"), Inventory->GetCount(StarCharm) == 0 && !Chest->IsEmpty() && !Message.IsEmpty());

	GameMode->RebuildUnitsFromState();
	const int32 WithGiant = Units->GetAliveCount(EEvsTeam::Enemy);
	GameMode->RebuildUnitsFromState();
	TestEqual(TEXT("倒さずに読み込むと、星の巨人はまた出る"), Units->GetAliveCount(EEvsTeam::Enemy), WithGiant);

	// ほかの敵を倒しても開かない。
	FEvsUnitDeath Death;
	Death.UnitId = 987654;
	Death.Team = EEvsTeam::Enemy;
	Master->Get().FindUnitType(TEXT("mon_001"), &Death.TypeIndex);
	Units->OnUnitDied.Broadcast(Death);
	TestTrue(TEXT("ほかの敵を倒しても、箱は閉じたまま"), Chest->IsLocked());
	Death.TypeIndex = GiantType;
	Units->OnUnitDied.Broadcast(Death);
	TestTrue(TEXT("星の巨人を倒すと、印が立って箱が開くようになる"), Progress->HasFlag(Flag) && !Chest->IsLocked());
	TestEqual(TEXT("倒しただけでは、札は手に入らない"), Inventory->GetCount(StarCharm), 0);
	GameMode->RebuildUnitsFromState();
	TestEqual(TEXT("倒したあとに読み込むと、星の巨人だけが出ない"), Units->GetAliveCount(EEvsTeam::Enemy), WithGiant - 1);
	TestTrue(TEXT("読み込んだあとも、箱は開く"), !Chest->IsLocked() && Chest->Interact(nullptr, Message));
	TestTrue(TEXT("星のまもりふだが 1 つ手に入り、箱は空になる"), Inventory->GetCount(StarCharm) == 1 && Chest->IsEmpty());

	// 印を立てる敵がいない箱は、初めから開く箱に直して知らせる（永遠に開かない箱を作らない）。
	FEvsChestDef Good, Dead;
	Good.Id = TEXT("good");
	Good.OpenFlag = Flag;
	Dead.Id = TEXT("dead");
	Dead.OpenFlag = TEXT("story.no_such_boss");
	TArray<FEvsChestDef> Defs = { Good, Dead };
	TArray<FString> Warnings;
	EvsChestSource::DropDeadOpenFlags(Defs, Master->Get().UnitTypes, Warnings);
	TestTrue(TEXT("立てる敵のいない開く印だけを外す"), Defs[0].OpenFlag == Flag && Defs[1].OpenFlag.IsNone() && Warnings.Num() == 1);

	Progress->SetFlags(TArray<FName>());
	Inventory->SetState(FEvsInventoryState());
	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

// 西と北西の洞窟の奥で調べる物（DEC-457。手引き 43 の 3 節）：W2 の洞窟の奥の部屋の床に立ち、宝箱・敵の群れと重ならず、決めた文が出る。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEwdWestCaveThingsTest, "Evs.Game.WorldDungeons.WestCaveThings", EwdFlags)
bool FEvsEwdWestCaveThingsTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	FEvsWorldDoc Doc;
	TArray<FString> Errors;
	if (!TestTrue(TEXT("GameData を読める"), Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors))
		|| !TestTrue(TEXT("W2 を読める"), EvsWorldDocIO::Load(FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData") / TEXT("W2")), Doc, Errors)))
	{
		return false;
	}
	struct FThing { const TCHAR* Id; const TCHAR* Cave; const TCHAR* Line; };
	const FThing Things[] = {
		{ TEXT("cave_tegata_wall"), TEXT("tegata_cave"), TEXT("たくさんの手形がある。大きい手も、小さい手も、同じ高さに届こうとしている。") },
		{ TEXT("cave_fune_side"), TEXT("fune_cave"), TEXT("刻み目が 23 ある。名前は、一つも無い。") },
		{ TEXT("cave_kane_bell"), TEXT("kane_cave"), TEXT("氷の奥に鐘がある。だれを呼ぶ鐘だったのだろう。") },
		{ TEXT("cave_hoshi_stone"), TEXT("hoshi_cave"), TEXT("まだ、かすかに温かい。") },
		{ TEXT("cave_hoshi_stele"), TEXT("hoshi_cave"), TEXT("落ちた星を割り、札にした。空へ帰りたがる星が、札を持つ者のもとへ、仲間を呼ぶ。") },
	};
	for (const FThing& Thing : Things)
	{
		const FEvsTalkerDef* Def = Data.Scenario.Talkers.FindByPredicate([&Thing](const FEvsTalkerDef& T) { return T.Id == FName(Thing.Id); });
		const FEvsWorldDungeon* Cave = Doc.Dungeons.Dungeons.FindByPredicate([&Thing](const FEvsWorldDungeon& D) { return D.Key == Thing.Cave; });
		const FEvsEventDef* Event = Data.FindEvent(FName(Thing.Id), TEXT("talk"));
		if (!TestTrue(FString(Thing.Id) + TEXT(" と、洞窟と、文がある"), Def && Cave && Event && Def->Dungeon == Thing.Cave && !Def->Look.IsNone()))
		{
			continue;
		}
		const TArray<FString> Lines = EvsEvent::SayTexts(Event->Do);
		TestTrue(FString(Thing.Id) + TEXT(" の文は、決めたとおり"), Lines.Num() > 0 && Lines[0] == Thing.Line);
		FVector2D BaseM;
		if (!TestTrue(FString(Thing.Id) + TEXT(" の点が決まる"), EvsDungeonPlacement::TalkerSpot(Cave->Layout, Def->Spot, BaseM)))
		{
			continue;
		}
		const FVector2D At = BaseM + Def->Location;
		const FIntPoint Cell = EvsDungeon::CellAtM(Cave->Layout, At);
		TestTrue(FString(Thing.Id) + TEXT(" は、部屋の床に立つ"), EvsDungeon::CellAt(Cave->Layout, Cell.X, Cell.Y) == EvsDungeon::Room);
		for (const FEvsWorldChest& Chest : Cave->Chests) { TestTrue(FString(Thing.Id) + TEXT(" は、宝箱と重ならない"), FVector2D::Distance(Chest.Center, At) >= 6.0); }
		for (const FEvsWorldEnemyGroup& Group : Cave->EnemyGroups) { TestTrue(FString(Thing.Id) + TEXT(" は、敵の群れと重ならない"), FVector2D::Distance(Group.Center, At) >= 6.0); }
	}
	return true;
}

#endif
