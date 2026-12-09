// 世界のダンジョン（DEC-290）をゲームで出す試験：世界情報のダンジョンを組み立て、中の宝箱と敵の群れを野のものと一緒に出し、
// 範囲を「ダンジョンの中」（いのりの輪・ステップの決まり）に加える。仮の場面のダンジョンも残る。
// 注意：まとめ読み込みで名前がぶつからないよう、補助の名前には Ewd の頭を付ける。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "EvsDungeon.h"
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

#endif
