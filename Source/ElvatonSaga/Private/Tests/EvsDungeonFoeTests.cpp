// ダンジョンに 1 体だけ置く強敵（シープヘッダ。DEC-397(6)）の試験：表と場所、戦わずに通れること、宿で戻ること。
// 注意：まとめ読み込みで名前がぶつからないよう、補助の名前には Dfo の頭を付ける。
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "EvsBattleSubsystem.h"
#include "EvsDungeon.h"
#include "EvsDungeonFoeData.h"
#include "EvsGameFramework.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsGroundSubsystem.h"
#include "EvsUnitSubsystem.h"
#include "EvsWorldActors.h"
#include "EvsWorldDoc.h"

namespace
{
	const EAutomationTestFlags DfoFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
	const FName DfoSheep(TEXT("foe_unmei_sheep"));

	bool DfoLoad(FEvsMasterData& Data)
	{
		TArray<FString> Errors;
		return Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors);
	}

	// 世界 W1 の運命の塔。
	bool DfoTower(FEvsWorldDungeon& Out)
	{
		FEvsWorldDoc Doc;
		TArray<FString> Errors;
		if (!EvsWorldDocIO::Load(FPaths::ProjectDir() / TEXT("WorldData/W1"), Doc, Errors))
		{
			return false;
		}
		const FEvsWorldDungeon* Tower = Doc.Dungeons.Dungeons.FindByPredicate([](const FEvsWorldDungeon& D) { return D.Key == TEXT("tower_unmei"); });
		if (Tower)
		{
			Out = *Tower;
		}
		return Tower != nullptr;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDfoDataTest, "Evs.Game.DungeonFoe.Data", DfoFlags)
bool FEvsDfoDataTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	FEvsWorldDungeon Tower;
	if (!TestTrue(TEXT("実データを読める"), DfoLoad(Data)) || !TestTrue(TEXT("W1 に運命の塔がある"), DfoTower(Tower)) || !TestEqual(TEXT("強敵は 1 体"), Data.DungeonFoes.Foes.Num(), 1))
	{
		return false;
	}
	const FEvsDungeonFoeDef& Foe = Data.DungeonFoes.Foes[0];
	TestTrue(TEXT("宿で戻るシープヘッダ"), Foe.Id == DfoSheep && Foe.Unit == FName(TEXT("mon_013")) && Foe.NoticeM == 8.f && Foe.ReturnAtInn);
	TestTrue(TEXT("倒した印"), EvsDungeonFoe::DownFlag(Foe.Id) == FName(TEXT("foe.down.foe_unmei_sheep")));

	TArray<EvsDungeonFoe::FFoeSpot> Spots;
	TArray<FString> Skipped;
	EvsDungeonFoe::Resolve(Data.DungeonFoes, { Tower }, Spots, Skipped);
	if (TestEqual(FString::Printf(TEXT("塔に置ける：%s"), *FString::Join(Skipped, TEXT(" / "))), Spots.Num(), 1))
	{
		const FIntPoint Cell = EvsDungeon::CellAtM(Tower.Layout, Spots[0].PosM);
		TestTrue(FString::Printf(TEXT("列 9・行 9（いま 列 %d・行 %d）"), Cell.X, Cell.Y), Cell == FIntPoint(9, 9));
		for (const FEvsWorldGimmick& Gimmick : Tower.Gimmicks)
		{
			TestFalse(FString::Printf(TEXT("仕掛け %s と重ならない"), *Gimmick.Id), Cell == FIntPoint(Gimmick.Col, Gimmick.Row));
		}
		for (const FEvsWorldChest& Chest : Tower.Chests)
		{
			TestFalse(FString::Printf(TEXT("宝箱 %s と重ならない"), *Chest.Id), Cell == EvsDungeon::CellAtM(Tower.Layout, Chest.Center));
		}
	}
	FEvsDungeonFoeFile InWall = Data.DungeonFoes;
	InWall.Foes[0].Offset = FVector2D(-10000.0, 0.0);
	EvsDungeonFoe::Resolve(InWall, { Tower }, Spots, Skipped);
	TestTrue(TEXT("床でない所には出さず、理由を残す"), Spots.Num() == 0 && Skipped.Num() == 1);
	EvsDungeonFoe::Resolve(Data.DungeonFoes, {}, Spots, Skipped);
	TestTrue(TEXT("塔の無い世界では出さない"), Spots.Num() == 0 && Skipped.Num() == 1);

	const FEvsUnitTypeDef* Type = Data.FindUnitType(TEXT("mon_013"));
	if (TestNotNull(TEXT("シープヘッダの種類がある"), Type))
	{
		TestTrue(TEXT("体力・攻撃・守りは、決めの値のまま"), Type->MaxHp == 1900.f && Type->Attack == 115.f && Type->Defense == 135.f);
		TestTrue(TEXT("経験値・お金・気づく距離も、決めの値のまま"), Type->ExpReward == 100 && Type->GoldReward == 3000 && Type->AggroM == 35.f);
	}

	auto Refuses = [&](const TCHAR* What, TFunctionRef<void(FEvsDungeonFoeFile&)> Break)
	{
		FEvsDungeonFoeFile File = Data.DungeonFoes;
		Break(File);
		TArray<FString> Errors;
		TestFalse(What, EvsDungeonFoe::Validate(File, Data.UnitTypes, Data.DungeonPlanKeys, Errors));
	};
	TArray<FString> Errors;
	TestTrue(TEXT("本物の表は通る"), EvsDungeonFoe::Validate(Data.DungeonFoes, Data.UnitTypes, Data.DungeonPlanKeys, Errors));
	Refuses(TEXT("空の ID を断る"), [](FEvsDungeonFoeFile& F) { F.Foes[0].Id = NAME_None; });
	Refuses(TEXT("ID の重なりを断る"), [](FEvsDungeonFoeFile& F) { const FEvsDungeonFoeDef Copy = F.Foes[0]; F.Foes.Add(Copy); });
	Refuses(TEXT("無いダンジョンを断る"), [](FEvsDungeonFoeFile& F) { F.Foes[0].Dungeon = TEXT("nowhere"); });
	Refuses(TEXT("無い種類を断る"), [](FEvsDungeonFoeFile& F) { F.Foes[0].Unit = TEXT("mon_none"); });
	Refuses(TEXT("知らない部屋を断る"), [](FEvsDungeonFoeFile& F) { F.Foes[0].Spot = TEXT("entrance"); });
	Refuses(TEXT("気づく距離 0 を断る"), [](FEvsDungeonFoeFile& F) { F.Foes[0].NoticeM = 0.f; });
	Refuses(TEXT("種類より遠い気づく距離を断る"), [](FEvsDungeonFoeFile& F) { F.Foes[0].NoticeM = 36.f; });
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDfoNoticeTest, "Evs.Game.DungeonFoe.Notice", DfoFlags)
bool FEvsDfoNoticeTest::RunTest(const FString& Parameters)
{
	FEvsWorldDungeon Tower;
	if (!TestTrue(TEXT("W1 に運命の塔がある"), DfoTower(Tower)))
	{
		return false;
	}
	Tower.EnemyGroups.Reset();	// シープヘッダだけを見る
	Tower.Chests.Reset();
	FTestWorldWrapper Wrapper;
	if (!TestTrue(TEXT("試験の世界を作れる"), Wrapper.CreateTestWorld(EWorldType::Game)))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	UWorld* World = Wrapper.GetTestWorld();
	const UEvsMasterDataSubsystem* Master = World->GetGameInstance()->GetSubsystem<UEvsMasterDataSubsystem>();
	AEvsWorldInfo* Info = World->SpawnActor<AEvsWorldInfo>();
	if (!TestTrue(TEXT("世界情報を置ける"), Info && Master))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	Info->WorldId = Master->Get().Scenario.WorldId;
	FEvsTownAnchor Anchor;
	Anchor.TownId = TEXT("DFO-TOWN");
	Anchor.Name = TEXT("試験の町");
	Anchor.RadiusM = 40.0;
	Info->Towns.Add(Anchor);
	Info->StartTownId = Anchor.TownId;
	Info->Dungeons.Add(Tower);
	const bool bStarted = EvsTestParty::BeginPlayWithPair(Wrapper);
	AEvsGameMode* GameMode = World->GetAuthGameMode<AEvsGameMode>();
	UEvsUnitSubsystem* Units = World->GetSubsystem<UEvsUnitSubsystem>();
	const UEvsBattleSubsystem* Battle = World->GetSubsystem<UEvsBattleSubsystem>();
	const UEvsGroundSubsystem* Ground = World->GetSubsystem<UEvsGroundSubsystem>();
	if (!TestTrue(TEXT("要る仕組みがそろう"), bStarted && GameMode && Units && Battle && Ground))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	const TArray<int32> Companions = { GameMode->FindCompanionUnitId(10), GameMode->FindCompanionUnitId(11) };
	TestTrue(TEXT("仲間が 2 人いる"), Companions[0] != 0 && Companions[1] != 0);

	// 主人公と仲間を、まとめて M（m）へ動かす。
	auto MoveTo = [&](const FVector2D& M)
	{
		const FVector Cm(M.X * 100.0, M.Y * 100.0, 0.0);
		const double Z = Ground->HasTerrain() ? Ground->GetGroundZ(Cm.X, Cm.Y, 0.0) : 0.0;
		Units->SetLeaderLocation(FVector(Cm.X, Cm.Y, Z));
		for (int32 Index = 0; Index < Companions.Num(); ++Index)
		{
			Units->SetUnitLocation(Companions[Index], FVector(Cm.X + (Index == 0 ? 100.0 : -100.0), Cm.Y, Z));
		}
	};
	TArray<FVector2D> Path;
	for (const FIntPoint Cell : { FIntPoint(10, 16), FIntPoint(10, 12), FIntPoint(10, 11), FIntPoint(11, 11), FIntPoint(11, 10), FIntPoint(14, 10) })
	{
		TestTrue(FString::Printf(TEXT("道のマス（列 %d・行 %d）は歩ける"), Cell.X, Cell.Y), EvsDungeon::IsWalkable(EvsDungeon::CellAt(Tower.Layout, Cell.X, Cell.Y)));
		Path.Add(EvsDungeon::CellCenterM(Tower.Layout, Cell));
	}
	MoveTo(Path[0]);
	GameMode->UpdateDungeonFoes();
	const int32 Sheep = GameMode->GetDungeonFoeUnit(DfoSheep);
	FVector SheepAt = FVector::ZeroVector;
	if (!TestTrue(TEXT("シープヘッダが 1 体いる"), Sheep != 0 && Units->GetUnitLocation(Sheep, SheepAt)))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	bool bFought = false;
	for (int32 Index = 0; Index + 1 < Path.Num(); ++Index)
	{
		const int32 Count = FMath::CeilToInt(FVector2D::Distance(Path[Index], Path[Index + 1]) / 0.45);
		for (int32 Walk = 1; Walk <= Count; ++Walk)
		{
			MoveTo(FMath::Lerp(Path[Index], Path[Index + 1], static_cast<double>(Walk) / Count));
			Wrapper.TickTestWorld(0.1f);
			bFought |= Battle->IsInBattle();
		}
	}
	float Hp = 0.f, MaxHp = 0.f;
	FVector Now = FVector::ZeroVector;
	TestFalse(TEXT("通り道だけを歩けば、戦いにならない"), bFought);
	TestTrue(TEXT("仲間も殴りに行かない"), Units->GetUnitHealth(Sheep, Hp, MaxHp) && Hp == MaxHp);
	TestTrue(TEXT("シープヘッダは動かない"), Units->GetUnitLocation(Sheep, Now) && FVector::Dist2D(Now, SheepAt) < 10.0);

	const FVector2D SheepM = FVector2D(SheepAt) * 0.01;
	for (int32 Frame = 0; Frame < 20 && !Battle->IsInBattle(); ++Frame)
	{
		MoveTo(SheepM + FVector2D(6.0, 0.0));
		Wrapper.TickTestWorld(0.1f);
	}
	TestTrue(TEXT("8m より近づくと、戦いになる"), Battle->IsInBattle());
	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDfoInnReturnTest, "Evs.Game.DungeonFoe.InnReturn", DfoFlags)
bool FEvsDfoInnReturnTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper Wrapper;
	if (!TestTrue(TEXT("試験の世界を始められる"), Wrapper.CreateTestWorld(EWorldType::Game) && EvsTestParty::BeginPlayWithPair(Wrapper)))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	UWorld* World = Wrapper.GetTestWorld();
	UGameInstance* GameInstance = World->GetGameInstance();
	AEvsGameMode* GameMode = World->GetAuthGameMode<AEvsGameMode>();
	UEvsUnitSubsystem* Units = World->GetSubsystem<UEvsUnitSubsystem>();
	const UEvsMasterDataSubsystem* Master = GameInstance->GetSubsystem<UEvsMasterDataSubsystem>();
	UEvsProgressSubsystem* Progress = GameInstance->GetSubsystem<UEvsProgressSubsystem>();
	UEvsInventorySubsystem* Inventory = GameInstance->GetSubsystem<UEvsInventorySubsystem>();
	if (!TestTrue(TEXT("要る仕組みがそろう"), GameMode && Units && Master && Progress && Inventory) || !TestTrue(TEXT("自動試験の枠"), UEvsSaveSubsystem::SlotName(0).StartsWith(TEXT("autotest_")))
		|| !TestEqual(TEXT("強敵の表がある"), Master->Get().DungeonFoes.Foes.Num(), 1))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	EvsDungeonFoe::FFoeSpot Spot;
	Spot.Def = Master->Get().DungeonFoes.Foes[0];
	Spot.PosM = FVector2D(0.0, 3000.0);
	GameMode->SetDungeonFoeSpots({ Spot });
	Progress->SetFlags({});
	const FName Down = EvsDungeonFoe::DownFlag(DfoSheep);
	const int32 TypeIndex = Master->Get().UnitTypes.IndexOfByPredicate([](const FEvsUnitTypeDef& T) { return T.Id == FName(TEXT("mon_013")); });

	auto Alive = [&]()
	{
		float Hp = 0.f, MaxHp = 0.f;
		const int32 Unit = GameMode->GetDungeonFoeUnit(DfoSheep);
		return Unit != 0 && Units->GetUnitHealth(Unit, Hp, MaxHp) && Hp == MaxHp;
	};
	// 強敵の表を通して出したか、ほかの道で出たかに関わらず、いま立っているシープヘッダの数。
	auto CountSheep = [&]()
	{
		int32 Count = 0;
		for (int32 Id = 1; Id <= 100000 && Count < 2; ++Id)
		{
			float Hp = 0.f, MaxHp = 0.f;
			Count += Units->GetUnitTypeIndex(Id) == TypeIndex && Units->GetUnitHealth(Id, Hp, MaxHp) ? 1 : 0;
		}
		return Count;
	};
	auto Wait = [&](double Seconds)
	{
		for (double Passed = 0.0; Passed < Seconds; Passed += 0.1)
		{
			Wrapper.TickTestWorld(0.1f);
			GameMode->UpdateDungeonFoes();
		}
	};
	// 倒す。bLate なら、消えたのを先に見つけてから、倒れた知らせが届く。
	auto Kill = [&](bool bLate)
	{
		FEvsUnitDeath Death;
		Death.UnitId = GameMode->GetDungeonFoeUnit(DfoSheep);
		Units->DespawnUnit(Death.UnitId);
		if (bLate)
		{
			GameMode->UpdateDungeonFoes();
			TestFalse(TEXT("知らせを待つ間は、出し直さない"), Alive());
		}
		Units->OnUnitDied.Broadcast(Death);
		GameMode->UpdateDungeonFoes();
	};
	auto SetGold = [Inventory](int32 Gold)
	{
		FEvsInventoryState State;
		State.Gold = Gold;
		Inventory->SetState(State);
	};

	FString Message;
	GameMode->UpdateDungeonFoes();
	TestTrue(TEXT("はじめは 1 体いる"), Alive() && CountSheep() == 1);
	Kill(false);
	TestTrue(TEXT("倒すと消えて、印が立つ"), !Alive() && Progress->HasFlag(Down));
	TestTrue(FString::Printf(TEXT("保存できる：%s"), *Message), GameMode->SaveToSlotIndex(0, Message));
	TestTrue(FString::Printf(TEXT("読める：%s"), *Message), GameMode->LoadFromSlotIndex(0, Message));
	Wait(1.5);
	TestTrue(TEXT("読み直しても出ない"), !Alive() && Progress->HasFlag(Down));

	SetGold(0);
	TestFalse(TEXT("お金が無いと泊まれない"), GameMode->UseService(TEXT("inn_a"), Message));
	Wait(1.5);
	TestTrue(TEXT("泊まれなければ、出ない"), !Alive() && Progress->HasFlag(Down));

	SetGold(1000000);
	TestTrue(FString::Printf(TEXT("宿に泊まれる：%s"), *Message), GameMode->UseService(TEXT("inn_a"), Message));
	Wait(1.5);
	TestTrue(TEXT("泊まると、1 体だけ戻る"), Alive() && !Progress->HasFlag(Down) && CountSheep() == 1);

	Kill(true);
	TestTrue(TEXT("知らせが遅れても、印が立つ"), !Alive() && Progress->HasFlag(Down));
	TestTrue(FString::Printf(TEXT("泊まったときの自動の記録を読める：%s"), *Message), GameMode->LoadFromSlotIndex(EvsSave::AutoSlotIndex, Message));
	Wait(1.5);
	TestTrue(TEXT("自動の記録には、倒した印が無い"), Alive() && !Progress->HasFlag(Down));

	Kill(false);
	GameMode->ResetForNewGame();
	Wait(1.5);
	TestTrue(TEXT("はじめからでは、出ている"), Alive() && !Progress->HasFlag(Down));

	IFileManager::Get().Delete(*UEvsSaveSubsystem::GetSlotPath(UEvsSaveSubsystem::SlotName(0)), false, true, true);
	IFileManager::Get().Delete(*UEvsSaveSubsystem::GetSlotPath(UEvsSaveSubsystem::SlotName(EvsSave::AutoSlotIndex)), false, true, true);
	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

#endif
