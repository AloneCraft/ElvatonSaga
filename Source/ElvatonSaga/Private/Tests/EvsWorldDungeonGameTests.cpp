// 世界のダンジョン（DEC-290）をゲームで出す試験：世界情報のダンジョンを組み立て、中の宝箱と敵の群れを野のものと一緒に出し、
// 範囲を「ダンジョンの中」（いのりの輪・ステップの決まり）に加える。仮の場面のダンジョンも残る。
// 注意：まとめ読み込みで名前がぶつからないよう、補助の名前には Ewd の頭を付ける。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "HAL/FileManager.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "EvsDungeon.h"
#include "EvsDungeonGimmick.h"
#include "EvsDungeonPlacement.h"
#include "EvsEvents.h"
#include "EvsIceBridge.h"
#include "EvsDungeonActor.h"
#include "EvsThroughWall.h"
#include "EvsGameFramework.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsScreenFlowSubsystem.h"
#include "EvsUnitSubsystem.h"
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
	if (TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithPair(Wrapper)))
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
	if (TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithPair(Wrapper)))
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
// 隠し扉（DEC-346(14)・347(11)）：調べる点から開ける。スルーの間は、仲間の道も通れる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEwdSecretTest, "Evs.Game.WorldDungeons.Secret", EwdFlags)
bool FEvsEwdSecretTest::RunTest(const FString& Parameters)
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
	Progress->SetFlags(TArray<FName>());
	AEvsWorldInfo* Info = World->SpawnActor<AEvsWorldInfo>();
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
	Dungeon.Gimmicks = { EwdGimmick(TEXT("hide1"), TEXT("secret"), 3, 2, TEXT(""), TEXT("key_fuuin_no_sho")) };
	Info->Dungeons.Add(Dungeon);
	if (!TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithPair(Wrapper)))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	AEvsGameMode* GameMode = World->GetAuthGameMode<AEvsGameMode>();
	UEvsUnitSubsystem* Units = World->GetSubsystem<UEvsUnitSubsystem>();
	const auto Count = [World](UClass* Class)
	{
		int32 Found = 0;
		for (TActorIterator<AActor> It(World, Class); It; ++It) { Found += IsValid(*It) ? 1 : 0; }
		return Found;
	};
	const auto PlacedCell = [&]() -> TCHAR
	{
		for (const FEvsDungeonLayout& Layout : Units->GetDungeons())
		{
			if (Layout.Id == Dungeon.Layout.Id) { return EvsDungeon::CellAt(Layout, 3, 2); }
		}
		return TEXT('?');
	};
	const int32 Walls = GameMode->GetDungeonActors().Last()->GetWallCount();
	TestEqual(TEXT("隠し扉の壁は 1 つ"), Count(AEvsThroughWall::StaticClass()), 1);
	TestEqual(TEXT("調べる点は、壁の両側に 1 つずつ"), Count(AEvsSecretDoorPoint::StaticClass()), 2);
	TestEqual(TEXT("仲間の道でも壁"), PlacedCell(), EvsDungeon::Wall);
	GameMode->SetThroughUntilSec(World->GetTimeSeconds() + 15.0);
	GameMode->UpdateDungeonGimmicks();
	TestEqual(TEXT("スルーの間は、仲間の道が通じる"), PlacedCell(), EvsDungeon::Corridor);
	TestEqual(TEXT("壁は開いていない（印も立たない）"), GameMode->GetOpenGimmicks(Dungeon.Id).Num(), 0);
	GameMode->SetThroughUntilSec(0.0);
	GameMode->UpdateDungeonGimmicks();
	TestEqual(TEXT("切れると、また壁"), PlacedCell(), EvsDungeon::Wall);

	const auto Examine = [&](FString& Message)
	{
		for (TActorIterator<AEvsSecretDoorPoint> It(World); It; ++It)
		{
			if (IsValid(*It)) { return It->Interact(nullptr, Message); }
		}
		return false;
	};
	FString Message;
	Inventory->SetState(FEvsInventoryState());
	TestTrue(TEXT("本が無ければ開かず、手がかりの文が出る"), !Examine(Message) && Message.Contains(TEXT("かぜを")) && GameMode->GetOpenGimmicks(Dungeon.Id).Num() == 0);
	FEvsInventoryState State;
	State.Items.Add(TEXT("key_fuuin_no_sho"), 1);
	Inventory->SetState(State);
	TestTrue(TEXT("本を持って調べると開く"), Examine(Message) && GameMode->GetOpenGimmicks(Dungeon.Id).Contains(TEXT("hide1")));
	TestEqual(TEXT("本は減らない"), Inventory->GetCount(TEXT("key_fuuin_no_sho")), 1);
	TestTrue(TEXT("開いた印が残る（保存される）"), Progress->HasFlag(TEXT("gimmick_open:DGN-000001:hide1")));
	TestTrue(TEXT("壁と、調べる点が消え、仲間の道も通じる"), Count(AEvsThroughWall::StaticClass()) == 0 && Count(AEvsSecretDoorPoint::StaticClass()) == 0 && PlacedCell() == EvsDungeon::Corridor);
	TestEqual(TEXT("ふつうの壁の数は変わらない"), GameMode->GetDungeonActors().Last()->GetWallCount(), Walls);
	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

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
		if (!TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithPair(Wrapper)))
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

namespace
{
	// 世界のダンジョンを置いて、ゲームを始めた世界。
	struct FEwdRig
	{
		FTestWorldWrapper Wrapper;
		AEvsGameMode* GameMode = nullptr;
		UEvsUnitSubsystem* Units = nullptr;
		UEvsScreenFlowSubsystem* Flow = nullptr;
		UEvsInventorySubsystem* Inventory = nullptr;
		UEvsProgressSubsystem* Progress = nullptr;
		UEvsPartySubsystem* Party = nullptr;

		bool Open(FAutomationTestBase& Test, const TArray<FEvsWorldDungeon>& Dungeons)
		{
			if (!Test.TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)))
			{
				Close(Test);
				return false;
			}
			UWorld* World = Wrapper.GetTestWorld();
			UGameInstance* Instance = World->GetGameInstance();
			const UEvsMasterDataSubsystem* Master = Instance->GetSubsystem<UEvsMasterDataSubsystem>();
			Inventory = Instance->GetSubsystem<UEvsInventorySubsystem>();
			Progress = Instance->GetSubsystem<UEvsProgressSubsystem>();
			Party = Instance->GetSubsystem<UEvsPartySubsystem>();
			AEvsWorldInfo* Info = World->SpawnActor<AEvsWorldInfo>();
			if (!Test.TestTrue(TEXT("世界情報と、記録の仕組みがある"), Info && Master && Inventory && Progress && Party))
			{
				Close(Test);
				return false;
			}
			Progress->SetFlags(TArray<FName>());
			Info->WorldId = Master->Get().Scenario.WorldId;
			FEvsTownAnchor Anchor;
			Anchor.TownId = TEXT("EWD-TOWN");
			Anchor.Name = TEXT("試験の町");
			Anchor.RadiusM = 40.0;
			Info->Towns.Add(Anchor);
			Info->StartTownId = Anchor.TownId;
			Info->Dungeons = Dungeons;
			const bool bBegan = Test.TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithPair(Wrapper));
			GameMode = World->GetAuthGameMode<AEvsGameMode>();
			Units = World->GetSubsystem<UEvsUnitSubsystem>();
			Flow = World->GetSubsystem<UEvsScreenFlowSubsystem>();
			if (!bBegan || !Test.TestTrue(TEXT("進行役・人物の表・画面の流れがある"), GameMode && Units && Flow))
			{
				Close(Test);
				return false;
			}
			return true;
		}
		void Close(FAutomationTestBase& Test)
		{
			Wrapper.ForwardErrorMessages(&Test);
			Wrapper.DestroyTestWorld(true);
		}
		void Put(const FVector2D& M) { Units->SetLeaderLocation(FVector(M.X * 100.0, M.Y * 100.0, 0.0)); }
		// 先頭の人を置き、0.25 秒ごとの確かめを 1 回する。
		void Step(const FVector2D& M)
		{
			Put(M);
			GameMode->UpdateQuestGoals();
		}
		bool IsAt(const FVector2D& M) const { return FVector2D(Units->GetLeaderLocation()).Equals(M * 100.0, 1.0); }
		bool EntranceIs(const FVector2D& M) const
		{
			TArray<FName> Flags;
			Progress->GetFlags(Flags);
			FVector2D Cm;
			return EvsTravel::EntranceOf(Flags, Cm) && Cm.Equals(M * 100.0, 1.0);
		}
	};
}

// 減らない鍵（DEC-358(8)・371(4)）：あんこくのしょは扉を開けても残る。おうごんのカギは 1 つ減る。どちらも、開いた印が残る。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEwdKeepKeyTest, "Evs.Game.WorldDungeons.KeepKey", EwdFlags)
bool FEvsEwdKeepKeyTest::RunTest(const FString& Parameters)
{
	const FName Book(TEXT("key_ankoku_no_sho"));
	for (const FName KeyId : { Book, FName(TEXT("key_ougon_no_kagi")) })
	{
		const bool bKeep = KeyId == Book;
		const FString Who = KeyId.ToString();
		FEvsWorldDungeon Dungeon = EwdDungeon();
		Dungeon.Chests.Reset();
		Dungeon.EnemyGroups.Reset();
		Dungeon.Gimmicks = { EwdGimmick(TEXT("gate2"), TEXT("lock"), 3, 2, TEXT(""), *Who) };
		FEwdRig Rig;
		if (!Rig.Open(*this, { Dungeon }))
		{
			return false;
		}
		const FVector2D BesideM = EvsDungeon::CellCenterM(Dungeon.Layout, FIntPoint(3, 3));
		FEvsInventoryState Bag;
		Rig.Inventory->SetState(Bag);
		Rig.Put(BesideM);
		Rig.GameMode->UpdateDungeonGimmicks();
		TestEqual(Who + TEXT("：持っていなければ開かない"), Rig.GameMode->GetOpenGimmicks(Dungeon.Id).Num(), 0);
		Bag.Items.Add(KeyId, 1);
		Rig.Inventory->SetState(Bag);
		Rig.GameMode->UpdateDungeonGimmicks();
		TestTrue(Who + TEXT("：持って隣に立つと開く"), Rig.GameMode->GetOpenGimmicks(Dungeon.Id).Contains(TEXT("gate2")));
		TestEqual(Who + TEXT("：残りの数"), Rig.Inventory->GetCount(KeyId), bKeep ? 1 : 0);
		TestTrue(Who + TEXT("：開いた印が残る（保存される）"), Rig.Progress->HasFlag(TEXT("gimmick_open:DGN-000001:gate2")));
		if (bKeep)
		{
			const UEvsMasterDataSubsystem* Master = Rig.Wrapper.GetTestWorld()->GetGameInstance()->GetSubsystem<UEvsMasterDataSubsystem>();
			for (const FEvsItemDef& Item : Master->Get().Items)
			{
				TestTrue(Item.Id.ToString() + TEXT("：減らない鍵の印は、あんこくのしょだけ"), Item.KeepWhenOpening == (Item.Id == Book));
			}
			if (const FEvsItemDef* Def = Master->Get().FindItem(Book); TestNotNull(TEXT("あんこくのしょの定義"), Def))
			{
				TArray<FString> Errors;
				EvsItemCheck::Effects(*Def, Errors);
				TestEqual(TEXT("検査：貴重品の印は通る"), Errors.Num(), 0);
				FEvsItemDef Bad = *Def;
				Bad.Kind = EEvsItemKind::Consumable;
				EvsItemCheck::Effects(Bad, Errors);
				TestTrue(TEXT("検査：貴重品でない品の印は断る"), Errors.ContainsByPredicate([](const FString& E) { return E.Contains(TEXT("keepWhenOpening")); }));
			}
		}
		Rig.Close(*this);
	}
	return true;
}

// 両方の口から入れる洞窟（DEC-413(2)。旅立ちの洞窟）：出口の先の口へ歩いて入ると、出口の隣に着く。印の無い坑道は、いままでどおり一方通行。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEwdBackEntranceTest, "Evs.Game.WorldDungeons.BackEntrance", EwdFlags)
bool FEvsEwdBackEntranceTest::RunTest(const FString& Parameters)
{
	// 口の判定（ワールドなし）。
	{
		EvsTravel::FDungeonSite Site;
		Site.bHasExitTo = true;
		Site.bEnterFromExit = true;
		Site.ExitToM = FVector2D(100.0, 0.0);
		const FVector2D In(100.0, 0.0), Out(100.0, 5.0), Far(100.0, 200.0);
		TestEqual(TEXT("ダンジョンが無ければ、口も無い"), EvsTravel::FindMouthEntered(Out, In, {}), static_cast<int32>(INDEX_NONE));
		TestEqual(TEXT("外から中へ"), EvsTravel::FindMouthEntered(Out, In, { Site }), 0);
		TestEqual(TEXT("中に立ち続けている"), EvsTravel::FindMouthEntered(In, In, { Site }), static_cast<int32>(INDEX_NONE));
		TestEqual(TEXT("中から外へ"), EvsTravel::FindMouthEntered(In, Out, { Site }), static_cast<int32>(INDEX_NONE));
		TestEqual(TEXT("遠くから移された"), EvsTravel::FindMouthEntered(Far, In, { Site }), static_cast<int32>(INDEX_NONE));
		Site.bEnterFromExit = false;
		TestEqual(TEXT("一方通行の口"), EvsTravel::FindMouthEntered(Out, In, { Site }), static_cast<int32>(INDEX_NONE));
	}

	const FVector2D MouthM(-900.0, 900.0);
	const FVector2D OneWayMouthM(-900.0, -900.0);
	const FVector2D Aside(10.0, 0.0);
	FEvsWorldDungeon Both = EwdDungeon();
	Both.Chests.Reset();
	Both.EnemyGroups.Reset();
	Both.bHasExitTo = true;
	Both.ExitToX = MouthM.X;
	Both.ExitToY = MouthM.Y;
	FEvsWorldDungeon OneWay = Both;
	OneWay.Id = TEXT("DGN-000010");
	OneWay.Key = TEXT("ewd2");
	OneWay.Layout.Id = TEXT("ewd2");
	OneWay.ExitToX = OneWayMouthM.X;
	OneWay.ExitToY = OneWayMouthM.Y;
	EvsDungeon::PlaceEntranceAt(OneWay.Layout, FVector2D(-300.0, -600.0));
	Both.bEnterFromExit = true;
	FEwdRig Rig;
	if (!Rig.Open(*this, { Both, OneWay }))
	{
		return false;
	}
	Rig.GameMode->SetTravelTowns({});
	TestFalse(TEXT("始めに、会話の窓は開いていない（開いていると口から入れない）"), Rig.GameMode->IsDialogueOpen());
	const FVector2D ExitM = EvsDungeon::CellCenterM(Both.Layout, FIntPoint(3, 1));
	const FVector2D InsideM = EvsDungeon::CellCenterM(Both.Layout, FIntPoint(4, 1));	// 出口の北は壁なので、東の床
	const auto Kind = [&Rig]() { return Rig.GameMode->GetCurrentPlaceKind(); };

	Rig.Step(MouthM + Aside);
	TestTrue(TEXT("口の外では何も起きない"), Rig.IsAt(MouthM + Aside) && Kind() == EEvsPlaceKind::Overworld);
	const FVector2D EdgeM = MouthM + FVector2D(1.0, 0.0);
	Rig.Step(EdgeM);
	TestTrue(TEXT("口へ歩いて入ると、出口の隣のマスに着く"), Rig.IsAt(InsideM) && Kind() == EEvsPlaceKind::Dungeon);
	TestTrue(TEXT("入口の記憶は、入った側の口"), Rig.EntranceIs(EdgeM));
	int32 Companions = 0;
	for (const FEvsPartyMember& Member : Rig.Party->GetRoster().Members)
	{
		const int32 UnitId = Member.Protagonist ? 0 : Rig.GameMode->FindCompanionUnitId(Member.PersonId);
		FVector Where;
		if (UnitId != 0 && Rig.Units->GetUnitLocation(UnitId, Where))
		{
			++Companions;
			TestTrue(Member.Name + TEXT(" も一緒に、同じマスに着く"), EvsDungeon::CellAtM(Both.Layout, FVector2D(Where) * 0.01) == FIntPoint(4, 1));
		}
	}
	TestTrue(TEXT("同行中の仲間がいる"), Companions > 0);
	Rig.GameMode->UpdateQuestGoals();
	TestTrue(TEXT("着いた直後に、また外へ出ない"), Rig.IsAt(InsideM));

	Rig.Step(ExitM);
	TestTrue(TEXT("出口のマスへ歩くと、口へ出る"), Rig.IsAt(MouthM) && Kind() == EEvsPlaceKind::Overworld);
	Rig.GameMode->UpdateQuestGoals();
	Rig.Step(EdgeM);
	TestTrue(TEXT("口の中に立っている間は、入り直さない"), Rig.IsAt(EdgeM));
	Rig.Step(MouthM + Aside);
	Rig.Step(MouthM);
	TestTrue(TEXT("一度離れて歩いて戻れば、また入れる"), Rig.IsAt(InsideM));

	// いのりのわ：入った側の口へ戻り、そのまま入り直さない。
	FEvsInventoryState Bag;
	Bag.Items.Add(TEXT("tool_inori_no_wa"), 1);
	Rig.Inventory->SetState(Bag);
	FString Message;
	TestTrue(TEXT("中で輪を使える"), Rig.GameMode->UseTravelItem(TEXT("tool_inori_no_wa"), Message));
	Rig.GameMode->UpdateQuestGoals();
	TestTrue(TEXT("輪で、入った側の口へ戻る"), Rig.IsAt(MouthM) && Kind() == EEvsPlaceKind::Overworld);

	// もう一方の口（南の入口）から歩いて入ると、そちらを覚える。
	const FVector2D FrontM = EvsDungeon::CellCenterM(Both.Layout, FIntPoint(3, 4));
	const FVector2D FrontOutsideM = FrontM - FVector2D(8.0, 0.0);
	Rig.Step(FrontOutsideM);
	Rig.Step(FrontM);
	TestTrue(TEXT("南の入口からも、いままでどおり入れる"), Rig.IsAt(FrontM) && Rig.EntranceIs(FrontOutsideM));

	// 遠くから移されて口に着いたときは、入らない。
	Rig.Step(MouthM + FVector2D(500.0, 0.0));
	Rig.Step(MouthM);
	TestTrue(TEXT("遠くから移されて着いても、入らない"), Rig.IsAt(MouthM));

	// メニューを開いている間は入らない。閉じると、そこで入る。
	Rig.Step(MouthM + Aside);
	TestTrue(TEXT("メニューを開ける"), Rig.Flow->OpenMenu(EEvsMenuTab::Items));
	Rig.Step(MouthM);
	TestTrue(TEXT("メニューの間は入らない"), Rig.IsAt(MouthM));
	Rig.Flow->CloseMenu();
	Rig.GameMode->UpdateQuestGoals();
	TestTrue(TEXT("閉じると、そこで入る"), Rig.IsAt(InsideM));

	// 画面があるとき：まっ暗になってから移す。暗くなる途中では二度始めない。
	Rig.Step(MouthM + Aside);
	Rig.Put(MouthM);
	Rig.Flow->SetFadeForcedOnForTest(true);
	TestTrue(TEXT("暗転を始める"), Rig.GameMode->UpdateDungeonBackEntrance() && Rig.Flow->IsFading());
	TestTrue(TEXT("暗くなるまでは動かさない"), Rig.IsAt(MouthM));
	TestFalse(TEXT("暗転の間は、二度始めない"), Rig.GameMode->UpdateDungeonBackEntrance());
	for (int32 Frame = 0; Frame < 600 && Rig.Flow->IsFading(); ++Frame)
	{
		Rig.Flow->AdvanceFade(1.f / 60.f);
	}
	Rig.Flow->SetFadeForcedOnForTest(false);
	TestTrue(TEXT("明けると、中にいる"), !Rig.Flow->IsFading() && Rig.IsAt(InsideM) && Rig.EntranceIs(MouthM));

	// 印の無い坑道の口は、出るだけ。
	Rig.Step(OneWayMouthM + Aside);
	Rig.Step(OneWayMouthM);
	TestTrue(TEXT("一方通行の坑道の口からは入れない"), Rig.IsAt(OneWayMouthM));

	// 記録：口の中で残して読み込んでも、勝手に入らない。利用者の記録に触れない（自動試験の枠の名前を確かめてから使う）。
	const FString Slot = UEvsSaveSubsystem::SlotName(0);
	if (TestTrue(TEXT("自動試験の枠"), Slot.StartsWith(TEXT("autotest_"))))
	{
		Rig.Step(MouthM + FVector2D(500.0, 0.0));
		Rig.Step(MouthM);
		TestTrue(TEXT("口の中で記録できる"), Rig.GameMode->SaveToSlotIndex(0, Message));
		Rig.Step(MouthM + Aside);
		TestTrue(TEXT("読み込める"), Rig.GameMode->LoadFromSlotIndex(0, Message));
		const FVector2D LoadedM = FVector2D(Rig.Units->GetLeaderLocation()) * 0.01;
		Rig.GameMode->UpdateQuestGoals();
		TestTrue(TEXT("読み込んだ場所から動かない"), Rig.IsAt(LoadedM) && Kind() == EEvsPlaceKind::Overworld);
		IFileManager::Get().Delete(*UEvsSaveSubsystem::GetSlotPath(Slot), false, true, true);
	}
	Rig.Close(*this);
	return true;
}

// 氷の橋（手引き 53 の 5 節。DEC-484）：品が無いと渡れない・使うと 1 つ減る・渡り終えると閉じる・スイッチで横の扉が開く・箱へ戻る条件。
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

	Units->DespawnAllUnits();	// 仮の場面の敵と戦いになると、戦いの間は組み始めない決まりで止まる。戦いは、ここでは見ない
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

// 倒したら二度と出ない敵と、倒すまで開かない宝箱（DEC-412・485。星の落ちた穴の星の巨人）。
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

// 西と北西の洞窟の奥で調べる物（DEC-485。手引き 56 の 3 節）：W2 の洞窟の奥の部屋の床に立ち、宝箱・敵の群れと重ならず、決めた文が出る。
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
