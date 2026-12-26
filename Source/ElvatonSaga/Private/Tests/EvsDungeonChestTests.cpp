// 倒すまで開かない宝箱と、ダンジョンに足す宝箱（DEC-398・399）の試験。
// 注意：まとめ読み込みで名前がぶつからないよう、補助の名前には Dch の頭を付ける。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "EvsDungeonChestData.h"
#include "EvsDungeonGimmick.h"
#include "EvsDungeonPlacement.h"
#include "EvsGameFramework.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsUnitSubsystem.h"
#include "EvsWorldActors.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsDungeonChestTest
{
	const EAutomationTestFlags DchFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
	const FName DchBook = TEXT("key_ankoku_no_sho");
	const FName DchBookChest = TEXT("dch_evil_forest_book");
	const FName DchBoaChest = TEXT("dch_aranas_boa");
	const FName DchForestFlag = TEXT("story.boss_evil_forest_cave");
	const TCHAR* const DchForest = TEXT("evil_forest_cave");
	const TCHAR* const DchTower = TEXT("aranas_tower");

	bool DchLoad(FEvsMasterData& Data)
	{
		TArray<FString> Errors;
		return Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors);
	}

	bool DchLoadWorld(const TCHAR* WorldId, FEvsWorldDoc& Doc)
	{
		TArray<FString> Errors;
		const bool bLoaded = EvsWorldDocIO::Load(FPaths::ProjectDir() / TEXT("WorldData") / WorldId, Doc, Errors);
		for (const FString& Error : Errors) { UE_LOG(LogTemp, Display, TEXT("世界 %s：%s"), WorldId, *Error); }
		return bLoaded;
	}

	const FEvsWorldDungeon* DchFind(const TArray<FEvsWorldDungeon>& Dungeons, const FString& Key)
	{
		return Dungeons.FindByPredicate([&Key](const FEvsWorldDungeon& D) { return D.Key == Key; });
	}

	bool DchGives(const TArray<FEvsEventCommand>& Block, FName Item)
	{
		return Block.ContainsByPredicate([Item](const FEvsEventCommand& C)
		{
			return (C.Kind == EEvsEventCommand::AddItem && C.Name == Item) || DchGives(C.Then, Item) || DchGives(C.Else, Item) || DchGives(C.Cases, Item);
		});
	}

	// その品が手に入る所（箱・ボス・敵・店・依頼・章・台本）の名前を、すべて集める。
	TArray<FString> DchWhere(const FEvsMasterData& Data, const TArray<FEvsWorldDoc>& Worlds, FName Item)
	{
		TArray<FString> Where;
		auto InEntries = [Item](const TArray<FEvsChestEntry>& Entries) { return Entries.ContainsByPredicate([Item](const FEvsChestEntry& E) { return E.Item == Item; }); };
		for (const FEvsDungeonChestDef& Chest : Data.DungeonChests.Chests)
		{
			if (InEntries(Chest.Items)) { Where.Add(Chest.Id.ToString()); }
		}
		for (const FEvsWorldDoc& Doc : Worlds)
		{
			TArray<FEvsWorldChest> All = Doc.Chests.Chests;
			for (const FEvsWorldDungeon& Dungeon : Doc.Dungeons.Dungeons) { All.Append(Dungeon.Chests); }
			for (const FEvsWorldChest& Chest : All)
			{
				if (Chest.Items.ContainsByPredicate([Item](const FEvsWorldChestItem& I) { return FName(*I.Item) == Item; })) { Where.Add(Chest.Id); }
			}
		}
		for (const FEvsChestDef& Chest : Data.Scenario.Chests)
		{
			if (InEntries(EvsChest::Contents(Chest))) { Where.Add(Chest.Id.ToString()); }
		}
		for (const FEvsDungeonBossDef& Boss : Data.DungeonBosses.Bosses)
		{
			if (Boss.RewardItem == Item) { Where.Add(Boss.Id.ToString()); }
		}
		for (const FEvsUnitTypeDef& Type : Data.UnitTypes)
		{
			if (Type.DropItemId == Item) { Where.Add(Type.Id.ToString()); }
		}
		for (const FEvsServiceDef& Service : Data.Scenario.Services)
		{
			if (Service.Items.Contains(Item)) { Where.Add(Service.Id.ToString()); }
		}
		for (const FEvsTownFacilityDef& Town : Data.Towns.Towns)
		{
			if (Town.ItemShop.Contains(Item) || Town.WeaponShop.Contains(Item) || Town.GuildShop.Contains(Item)) { Where.Add(Town.Name); }
		}
		for (const FEvsQuestDef& Quest : Data.Quests)
		{
			if (Quest.RewardItem == Item) { Where.Add(Quest.Id.ToString()); }
		}
		for (const FEvsChapterDef& Chapter : Data.Chapters.Chapters)
		{
			TArray<FEvsChapterStepDef> Steps = Chapter.Steps;
			for (const FEvsChapterStrandDef& Strand : Chapter.Strands) { Steps.Append(Strand.Steps); }
			if (Steps.ContainsByPredicate([Item](const FEvsChapterStepDef& S) { return S.GiveItems.Contains(Item); })) { Where.Add(Chapter.Id.ToString()); }
		}
		for (const FEvsEventDef& Event : Data.Events)
		{
			if (DchGives(Event.Do, Item)) { Where.Add(Event.Id.ToString()); }
		}
		return Where;
	}

	// W1 の、箱を足すダンジョンのうち 5 つだけを置いた、小さな試験の世界。
	struct FDchRig
	{
		FTestWorldWrapper Wrapper;
		UWorld* World = nullptr;
		AEvsGameMode* GameMode = nullptr;
		UEvsUnitSubsystem* Units = nullptr;
		UEvsProgressSubsystem* Progress = nullptr;
		UEvsInventorySubsystem* Inventory = nullptr;
		UEvsNoticeSubsystem* Notice = nullptr;

		bool Open(FAutomationTestBase& Test)
		{
			FEvsWorldDoc Doc;
			if (!Test.TestTrue(TEXT("世界 W1 を読める"), DchLoadWorld(TEXT("W1"), Doc)))
			{
				return false;
			}
			TArray<FEvsWorldDungeon> Placed;
			for (const TCHAR* Key : { DchForest, DchTower, TEXT("selen_cave"), TEXT("elda_tower"), TEXT("yuria_cave") })
			{
				const FEvsWorldDungeon* Dungeon = DchFind(Doc.Dungeons.Dungeons, Key);
				if (!Test.TestNotNull(FString::Printf(TEXT("ダンジョン %s がある"), Key), Dungeon))
				{
					return false;
				}
				Placed.Add(*Dungeon);
			}
			if (Test.TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)))
			{
				World = Wrapper.GetTestWorld();
				UGameInstance* Instance = World->GetGameInstance();
				const UEvsMasterDataSubsystem* Master = Instance->GetSubsystem<UEvsMasterDataSubsystem>();
				AEvsWorldInfo* Info = World->SpawnActor<AEvsWorldInfo>();
				if (Test.TestTrue(TEXT("世界情報とマスターデータがある"), Info && Master))
				{
					Info->WorldId = Master->Get().Scenario.WorldId;
					FEvsTownAnchor Anchor;
					Anchor.TownId = TEXT("DCH-TOWN");
					Anchor.Name = TEXT("試験の町");
					Anchor.RadiusM = 40.0;
					Info->Towns.Add(Anchor);
					Info->StartTownId = Anchor.TownId;
					Info->Dungeons = Placed;
					for (FEvsWorldDungeon& Dungeon : Info->Dungeons)
					{
						Dungeon.EnemyGroups.Reset();
					}
					if (Test.TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithPair(Wrapper)))
					{
						GameMode = World->GetAuthGameMode<AEvsGameMode>();
						Units = World->GetSubsystem<UEvsUnitSubsystem>();
						Progress = Instance->GetSubsystem<UEvsProgressSubsystem>();
						Inventory = Instance->GetSubsystem<UEvsInventorySubsystem>();
						Notice = Instance->GetSubsystem<UEvsNoticeSubsystem>();
						if (Test.TestTrue(TEXT("要る仕組みがそろう"), GameMode && Units && Progress && Inventory && Notice))
						{
							Progress->SetFlags({});
							Inventory->SetState(FEvsInventoryState());
							SetChapter(TEXT("ch04"), 1);
							return true;
						}
					}
				}
			}
			Close(Test);
			return false;
		}
		void Close(FAutomationTestBase& Test)
		{
			Wrapper.ForwardErrorMessages(&Test);
			Wrapper.DestroyTestWorld(true);
		}
		void SetChapter(FName Chapter, int32 Step)
		{
			Progress->ChapterId = Chapter;
			Progress->ChapterStep = Step;
			GameMode->UpdateDungeonBosses();
		}
		AEvsChest* Chest(FName Id) const
		{
			for (TActorIterator<AEvsChest> It(World); It; ++It)
			{
				if (It->GetFlagName() == EvsChest::EmptyFlag(Id))
				{
					return *It;
				}
			}
			return nullptr;
		}
		// 倒す。出ていなければ false。
		bool Kill(FName BossId)
		{
			FEvsUnitDeath Death;
			Death.UnitId = GameMode->GetDungeonBossUnit(BossId);
			if (Death.UnitId == 0)
			{
				return false;
			}
			Units->DespawnUnit(Death.UnitId);
			Units->OnUnitDied.Broadcast(Death);
			GameMode->UpdateDungeonBosses();
			return true;
		}
		bool Reload()
		{
			FString Message;
			const bool bOk = GameMode->SaveToSlotIndex(0, Message) && GameMode->LoadFromSlotIndex(0, Message);
			IFileManager::Get().Delete(*UEvsSaveSubsystem::GetSlotPath(UEvsSaveSubsystem::SlotName(0)), false, true, true);
			GameMode->UpdateDungeonBosses();
			return bOk;
		}
		int32 LidNotices() const
		{
			TArray<FString> Lines;
			Notice->GetRecent(50, Lines);
			return Lines.FilterByPredicate([](const FString& L) { return L.Contains(TEXT("宝箱のふたが動いた")); }).Num();
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDchDataTest, "Evs.Game.DungeonChest.Data", EvsDungeonChestTest::DchFlags)
bool FEvsDchDataTest::RunTest(const FString& Parameters)
{
	using namespace EvsDungeonChestTest;
	FEvsMasterData Data;
	TArray<FString> Errors;
	if (!TestTrue(TEXT("実データを誤りなく読める"), Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors) && Errors.Num() == 0))
	{
		return false;
	}
	TestEqual(TEXT("足す箱は 9 つ"), Data.DungeonChests.Chests.Num(), 9);
	const FEvsDungeonBossDef* Ido = Data.DungeonBosses.Bosses.FindByPredicate([](const FEvsDungeonBossDef& B) { return B.Dungeon == DchForest; });
	TMap<FName, int32> TowerItems;
	for (const FEvsDungeonChestDef& Chest : Data.DungeonChests.Chests)
	{
		if (Chest.Dungeon == DchForest)
		{
			TestTrue(TEXT("悪霊の森の箱は、あんこくのしょ 1 で、イドを倒すと開く"), Chest.Id == DchBookChest && Chest.Items.Num() == 1 && Chest.Items[0].Item == DchBook && Chest.Items[0].Count == 1
				&& Ido && Chest.OpenFlag == Ido->Flag);
		}
		else if (Chest.Dungeon == DchTower)
		{
			TestTrue(TEXT("塔の箱には、開く条件が無い"), Chest.OpenFlag.IsNone());
			for (const FEvsChestEntry& Entry : Chest.Items)
			{
				TowerItems.FindOrAdd(Entry.Item) += Entry.Count;
			}
		}
	}
	TestTrue(TEXT("塔の中身は、スウォード 1・ボアのたね 20・けむりだま 3"), TowerItems.Num() == 3 && TowerItems.FindRef(TEXT("eq_sword")) == 1 && TowerItems.FindRef(TEXT("ball_boa")) == 20 && TowerItems.FindRef(TEXT("ball_kemuri")) == 3);

	// 物語の品を入れた 4 箱は、中身が 1 つずつで、初めから開く。
	struct FStoryChest { const TCHAR* Id; const TCHAR* Dungeon; const TCHAR* Item; };
	const FStoryChest StoryChests[] = {
		{ TEXT("dch_selen_jumon"), TEXT("selen_cave"), TEXT("key_jumon_no_sho") },
		{ TEXT("dch_elda_suishou"), TEXT("elda_tower"), TEXT("key_suishou_dama") },
		{ TEXT("dch_yuria_niji"), TEXT("yuria_cave"), TEXT("key_niji_no_tane") },
		{ TEXT("dch_okeanos_light"), TEXT("okeanos_lighthouse"), TEXT("key_seinaru_tomoshibi") },
	};
	for (const FStoryChest& Want : StoryChests)
	{
		const FEvsDungeonChestDef* Chest = Data.DungeonChests.Chests.FindByPredicate([&Want](const FEvsDungeonChestDef& C) { return C.Id == Want.Id; });
		TestTrue(FString::Printf(TEXT("%s は、%s に %s が 1 つで、開く条件が無い"), Want.Id, Want.Dungeon, Want.Item), Chest && Chest->Dungeon == Want.Dungeon
			&& Chest->Items.Num() == 1 && Chest->Items[0].Item == Want.Item && Chest->Items[0].Count == 1 && Chest->OpenFlag.IsNone());
	}

	// 1 か所でしか手に入らない品は、手に入る所をすべて探す。
	TArray<FEvsWorldDoc> Worlds;
	for (const TCHAR* WorldId : { TEXT("W1"), TEXT("W2") })
	{
		TestTrue(FString::Printf(TEXT("世界 %s を読める"), WorldId), DchLoadWorld(WorldId, Worlds.AddDefaulted_GetRef()));
	}
	auto TestOnlyIn = [&](FName Item, const TCHAR* ChestId)
	{
		const TArray<FString> Where = DchWhere(Data, Worlds, Item);
		TestTrue(FString::Printf(TEXT("%s が手に入るのは、%s だけ（%s）"), *Item.ToString(), ChestId, *FString::Join(Where, TEXT("・"))), Where.Num() == 1 && Where[0] == ChestId);
	};
	TestOnlyIn(DchBook, *DchBookChest.ToString());
	TestOnlyIn(TEXT("key_fune_no_shinju"), TEXT("dch_okeanos_pearl"));
	for (const FStoryChest& Want : StoryChests)
	{
		TestOnlyIn(Want.Item, Want.Id);
	}
	TestOnlyIn(TEXT("key_megamizou"), TEXT("chest_galeria_megamizou"));	// ガレリアの町の西側の宝箱（DEC-453）
	TestOnlyIn(TEXT("key_fuuin_no_sho"), TEXT("ev_folk_lena"));	// 氷の宮殿のレーナがくれる（DEC-454）
	TestOnlyIn(TEXT("key_world_map"), TEXT("ev_folk_memol_innkeeper"));	// メモルの宿の主人がくれる（DEC-452）
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDchValidateTest, "Evs.Game.DungeonChest.Validate", EvsDungeonChestTest::DchFlags)
bool FEvsDchValidateTest::RunTest(const FString& Parameters)
{
	using namespace EvsDungeonChestTest;
	FEvsMasterData Data;
	if (!TestTrue(TEXT("実データを読める"), DchLoad(Data)) || !TestTrue(TEXT("表に箱がある"), Data.DungeonChests.Chests.Num() > 1))
	{
		return false;
	}
	auto Passes = [&Data](TFunctionRef<void(FEvsDungeonChestFile&)> Change)
	{
		FEvsDungeonChestFile File = Data.DungeonChests;
		Change(File);
		TArray<FString> Errors;
		return EvsDungeonChest::Validate(File, Data.Items, Data.DungeonPlanKeys, Data.DungeonBosses, Errors) && Errors.Num() == 0;
	};
	TestTrue(TEXT("いまの表は通る"), Passes([](FEvsDungeonChestFile&) {}));
	auto Bad = [&](const TCHAR* What, TFunctionRef<void(FEvsDungeonChestDef&)> Break)
	{
		TestFalse(FString::Printf(TEXT("断る：%s"), What), Passes([&Break](FEvsDungeonChestFile& F) { Break(F.Chests[0]); }));
	};
	Bad(TEXT("ID が空"), [](FEvsDungeonChestDef& C) { C.Id = NAME_None; });
	Bad(TEXT("ID の重なり"), [&Data](FEvsDungeonChestDef& C) { C.Id = Data.DungeonChests.Chests[1].Id; });
	Bad(TEXT("世界の宝箱の名前"), [](FEvsDungeonChestDef& C) { C.Id = TEXT("CHS-000001"); });
	Bad(TEXT("知らないダンジョン"), [](FEvsDungeonChestDef& C) { C.Dungeon = TEXT("nowhere"); C.OpenFlag = NAME_None; });
	Bad(TEXT("知らない点"), [](FEvsDungeonChestDef& C) { C.Spot = TEXT("middle"); });
	Bad(TEXT("中身が無い"), [](FEvsDungeonChestDef& C) { C.Items.Reset(); });
	Bad(TEXT("知らない品"), [](FEvsDungeonChestDef& C) { C.Items[0].Item = TEXT("no_such_item"); });
	Bad(TEXT("個数が 0"), [](FEvsDungeonChestDef& C) { C.Items[0].Count = 0; });
	Bad(TEXT("個数が 100"), [](FEvsDungeonChestDef& C) { C.Items[0].Count = 100; });
	Bad(TEXT("ボスの印でない印"), [](FEvsDungeonChestDef& C) { C.OpenFlag = TEXT("story.boss_evil_forest"); });
	Bad(TEXT("ほかのダンジョンのボスの印"), [](FEvsDungeonChestDef& C) { C.OpenFlag = TEXT("story.boss_aranas_tower"); });
	Bad(TEXT("途中の姿の印"), [](FEvsDungeonChestDef& C) { C.Dungeon = TEXT("yuria_cave"); C.OpenFlag = TEXT("story.boss_yuria_cave_f1"); });
	TestFalse(TEXT("断る：隠す行の知らないダンジョン"), Passes([](FEvsDungeonChestFile& F) { F.Hide.AddDefaulted_GetRef().Dungeon = TEXT("nowhere"); }));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDchResolveTest, "Evs.Game.DungeonChest.Resolve", EvsDungeonChestTest::DchFlags)
bool FEvsDchResolveTest::RunTest(const FString& Parameters)
{
	using namespace EvsDungeonChestTest;
	FEvsMasterData Data;
	if (!TestTrue(TEXT("実データを読める"), DchLoad(Data)))
	{
		return false;
	}
	// 手引きの表の、W1 での位置とマス（列・行）。W2 の並びは W1 と同じなので、マスも同じ。
	struct FWant { const TCHAR* Id; FVector2D W1M; FIntPoint Cell; };
	const FWant Wants[] = {
		{ TEXT("dch_evil_forest_book"), FVector2D(-1974.0, -2139.0), FIntPoint(1, 2) },
		{ TEXT("dch_aranas_sword"), FVector2D(3410.0, -3650.0), FIntPoint(1, 10) },
		{ TEXT("dch_aranas_boa"), FVector2D(3410.0, -3610.0), FIntPoint(6, 10) },
		{ TEXT("dch_aranas_kemuri"), FVector2D(3402.0, -3618.0), FIntPoint(5, 11) },
		{ TEXT("dch_selen_jumon"), FVector2D(1624.0, -2209.0), FIntPoint(9, 7) },
		{ TEXT("dch_elda_suishou"), FVector2D(1312.0, 1084.0), FIntPoint(1, 11) },
		{ TEXT("dch_yuria_niji"), FVector2D(-1614.0, 94.0), FIntPoint(5, 11) },
		{ TEXT("dch_okeanos_light"), FVector2D(-2774.0, -2738.0), FIntPoint(11, 7) },
		{ TEXT("dch_okeanos_pearl"), FVector2D(-2774.0, -2722.0), FIntPoint(13, 7) },
	};
	const FVector2D Origin(100.0, -50.0);
	TArray<FEvsChestDef> Chests;
	TArray<FString> Hidden, Warnings;
	for (const TCHAR* WorldId : { TEXT("W1"), TEXT("W2") })
	{
		FEvsWorldDoc Doc;
		if (!TestTrue(FString::Printf(TEXT("世界 %s を読める"), WorldId), DchLoadWorld(WorldId, Doc)))
		{
			continue;
		}
		EvsDungeonChest::Resolve(Data.DungeonChests, Doc.Dungeons.Dungeons, Origin, Chests, Hidden, Warnings);
		TestEqual(FString::Printf(TEXT("%s：9 箱"), WorldId), Chests.Num(), 9);
		TestEqual(FString::Printf(TEXT("%s：警告は無い（%s）"), WorldId, *FString::Join(Warnings, TEXT(" / "))), Warnings.Num(), 0);
		TestTrue(FString::Printf(TEXT("%s：隠すのは 2 箱だけで、カギの箱は残る"), WorldId), Hidden.Num() == 2 && Hidden.Contains(TEXT("CHS-001700")) && Hidden.Contains(TEXT("CHS-001701")));
		TSet<FVector2D> Used;
		for (const FWant& Want : Wants)
		{
			const FEvsChestDef* Chest = Chests.FindByPredicate([&Want](const FEvsChestDef& C) { return C.Id == Want.Id; });
			const FEvsDungeonChestDef* Def = Data.DungeonChests.Chests.FindByPredicate([&Want](const FEvsDungeonChestDef& C) { return C.Id == Want.Id; });
			const FEvsWorldDungeon* Dungeon = Def ? DchFind(Doc.Dungeons.Dungeons, Def->Dungeon) : nullptr;
			if (!TestTrue(FString::Printf(TEXT("%s：%s が出る"), WorldId, Want.Id), Chest && Dungeon))
			{
				continue;
			}
			const FVector2D AtM = Chest->Location + Origin;
			const FIntPoint Cell = EvsDungeon::CellAtM(Dungeon->Layout, AtM);
			TestTrue(FString::Printf(TEXT("%s：%s は決めたマスの床"), WorldId, Want.Id), Cell == Want.Cell && EvsDungeon::CellAt(Dungeon->Layout, Cell.X, Cell.Y) == EvsDungeon::Room);
			if (FCString::Strcmp(WorldId, TEXT("W1")) == 0)
			{
				TestTrue(FString::Printf(TEXT("%s の位置"), Want.Id), AtM.Equals(Want.W1M, 0.01));
			}
			FVector2D BossM;
			TestTrue(TEXT("ボスのマスと重ならない"), EvsDungeonPlacement::TalkerSpot(Dungeon->Layout, TEXT("far"), BossM) && EvsDungeon::CellAtM(Dungeon->Layout, BossM) != Cell);
			TestFalse(TEXT("残る宝箱と重ならない"), Dungeon->Chests.ContainsByPredicate([&](const FEvsWorldChest& C) { return !Hidden.Contains(C.Id) && EvsDungeon::CellAtM(Dungeon->Layout, C.Center) == Cell; }));
			// 岩があると、押した岩が箱に重なる（岩は世界の文書の箱しか避けない）。
			TestFalse(TEXT("仕掛けと重ならず、岩の無いダンジョン"), Dungeon->Gimmicks.ContainsByPredicate([&](const FEvsWorldGimmick& G) { return G.Kind == EvsDungeonGimmick::Rock || FIntPoint(G.Col, G.Row) == Cell; }));
			bool bTwice = false;
			Used.Add(AtM, &bTwice);
			TestFalse(TEXT("足す箱どうしも重ならない"), bTwice);
		}

		// 部屋の形が変わって床でなくなっても、箱は部屋の点に出る。
		FEvsDungeonChestFile Moved = Data.DungeonChests;
		Moved.Chests.SetNum(1);
		Moved.Chests[0].Offset = FVector2D(1000.0, 0.0);
		Moved.Hide[0].Chests = { TEXT("CHS-001702"), TEXT("CHS-999999") };
		EvsDungeonChest::Resolve(Moved, Doc.Dungeons.Dungeons, Origin, Chests, Hidden, Warnings);
		const FEvsWorldDungeon* Forest = DchFind(Doc.Dungeons.Dungeons, DchForest);
		FVector2D FarM;
		TestTrue(TEXT("床でないずれなら、部屋の点に出る"), Chests.Num() == 1 && Forest && EvsDungeonPlacement::TalkerSpot(Forest->Layout, TEXT("far"), FarM) && Chests[0].Location.Equals(FarM - Origin));
		TestTrue(TEXT("カギの箱と、無い箱は隠さない。3 つとも警告する"), Hidden.Num() == 0 && Warnings.Num() == 3);
	}
	EvsDungeonChest::Resolve(Data.DungeonChests, {}, Origin, Chests, Hidden, Warnings);
	TestTrue(TEXT("ダンジョンの無い世界では、何も出さず、警告もしない"), Chests.Num() == 0 && Hidden.Num() == 0 && Warnings.Num() == 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDchLockedTest, "Evs.Game.DungeonChest.Locked", EvsDungeonChestTest::DchFlags)
bool FEvsDchLockedTest::RunTest(const FString& Parameters)
{
	using namespace EvsDungeonChestTest;
	FDchRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	TestTrue(TEXT("塔の古い 2 箱は出ず、カギの箱と森の古い箱は残る"), !Rig.Chest(TEXT("CHS-001700")) && !Rig.Chest(TEXT("CHS-001701")) && Rig.Chest(TEXT("CHS-001702")) && Rig.Chest(TEXT("CHS-001473")));
	AEvsChest* Book = Rig.Chest(DchBookChest);
	AEvsChest* Boa = Rig.Chest(DchBoaChest);
	if (!TestTrue(TEXT("足した箱が出る"), Book && Boa))
	{
		Rig.Close(*this);
		return false;
	}
	FString Message;
	TestTrue(TEXT("第 5 章より前は、イドがいないまま閉じている"), Rig.GameMode->GetDungeonBossUnit(TEXT("boss_evil_forest_cave")) == 0 && Book->IsLocked());
	Rig.SetChapter(TEXT("ch05"), 1);
	const FLinearColor LockedColor = Book->GetShownColor();
	TestTrue(TEXT("倒す前は開かず、理由が出る"), !Book->Interact(nullptr, Message) && Message.Contains(TEXT("ふたが動かない")));
	TestEqual(TEXT("名札で閉じていると分かる"), Book->GetLabel(), FString(TEXT("宝箱（閉じている）")));
	TestTrue(TEXT("品も印も増えない"), Rig.Inventory->GetCount(DchBook) == 0 && !Rig.Progress->HasFlag(Book->GetFlagName()));
	TestTrue(TEXT("塔の箱は、アラナスを倒さなくても開く"), !Boa->IsLocked() && Boa->Interact(nullptr, Message) && Rig.Inventory->GetCount(TEXT("ball_boa")) == 20);

	TestTrue(TEXT("アラナスを倒しても、お知らせは出ず、森の箱は閉じたまま"), Rig.Kill(TEXT("boss_aranas_tower")) && Rig.LidNotices() == 0 && Book->IsLocked());
	TestTrue(TEXT("イドを倒す"), Rig.Kill(TEXT("boss_evil_forest_cave")) && Rig.Progress->HasFlag(DchForestFlag));
	TestTrue(TEXT("その場で開けられるようになり、見た目が変わり、お知らせが 1 度出る"), !Book->IsLocked() && Book->GetShownColor() != LockedColor && Rig.LidNotices() == 1);
	TestEqual(TEXT("イドは、あんこくのしょを落とさない"), Rig.Inventory->GetCount(DchBook), 0);
	TestTrue(TEXT("開けると 1 つ手に入る"), Book->Interact(nullptr, Message) && Rig.Inventory->GetCount(DchBook) == 1);
	TestTrue(TEXT("もう一度調べても空で、2 つ目は無い"), !Book->Interact(nullptr, Message) && Book->IsEmpty() && Rig.Inventory->GetCount(DchBook) == 1);

	Rig.GameMode->ResetForNewGame();
	TestTrue(TEXT("はじめからにすると、また閉じて、見た目も戻る"), Book->IsLocked() && Book->GetShownColor() == LockedColor);
	Rig.Close(*this);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDchSaveTest, "Evs.Game.DungeonChest.Save", EvsDungeonChestTest::DchFlags)
bool FEvsDchSaveTest::RunTest(const FString& Parameters)
{
	using namespace EvsDungeonChestTest;
	FDchRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	AEvsChest* Book = Rig.Chest(DchBookChest);
	AEvsChest* Boa = Rig.Chest(DchBoaChest);
	if (!TestTrue(TEXT("足した箱が出る"), Book && Boa))
	{
		Rig.Close(*this);
		return false;
	}
	const FName IdoId = TEXT("boss_evil_forest_cave");
	FString Message;
	Rig.SetChapter(TEXT("ch05"), 1);
	const FLinearColor LockedColor = Book->GetShownColor();
	TestTrue(TEXT("倒す前の記録を読むと、閉じたまま"), Rig.Reload() && Book->IsLocked() && Rig.GameMode->GetDungeonBossUnit(IdoId) != 0);

	TestTrue(TEXT("イドを倒す"), Rig.Kill(IdoId));
	TestTrue(TEXT("倒して開けずに記録して読むと、開けられて、イドは出ない"), Rig.Reload() && !Book->IsLocked() && Book->GetShownColor() != LockedColor && Rig.GameMode->GetDungeonBossUnit(IdoId) == 0);
	TestTrue(TEXT("開けて取れる"), Book->Interact(nullptr, Message) && Rig.Inventory->GetCount(DchBook) == 1);
	TestTrue(TEXT("取った記録を読むと、空のまま"), Rig.Reload() && Book->IsEmpty() && Rig.Inventory->GetCount(DchBook) == 1);

	// この表ができる前の記録：イドを倒していて、同じ部屋の古い箱も開け終えている。
	Rig.Progress->SetFlags({ DchForestFlag, EvsChest::EmptyFlag(TEXT("CHS-001473")) });
	Rig.Inventory->SetState(FEvsInventoryState());
	TestTrue(TEXT("古い記録でも、あんこくのしょが取れる"), Rig.Reload() && !Book->IsEmpty() && Book->Interact(nullptr, Message) && Rig.Inventory->GetCount(DchBook) == 1);

	FEvsInventoryState Bag;
	Bag.Items.Add(TEXT("ball_boa"), 90);
	Rig.Inventory->SetState(Bag);
	auto Left = [&Boa]() { const TArray<int32> Taken = Boa->GetTaken(); return Taken.Num() == 1 ? 20 - Taken[0] : -1; };
	TestTrue(TEXT("90 個持っていると、9 個だけ入り、11 個が残る"), Boa->Interact(nullptr, Message) && Rig.Inventory->GetCount(TEXT("ball_boa")) == 99 && Left() == 11);
	TestTrue(TEXT("記録して読んでも、11 個が残る"), Rig.Reload() && Left() == 11);
	Rig.Inventory->SetState(FEvsInventoryState());
	TestTrue(TEXT("残りを受け取ると、空になる"), Boa->Interact(nullptr, Message) && Rig.Inventory->GetCount(TEXT("ball_boa")) == 11 && Boa->IsEmpty());
	Rig.Close(*this);
	return true;
}

// 物語の品の 3 箱：1 度だけ取れて、記録して読んでも増えない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDchStoryItemsTest, "Evs.Game.DungeonChest.StoryItems", EvsDungeonChestTest::DchFlags)
bool FEvsDchStoryItemsTest::RunTest(const FString& Parameters)
{
	using namespace EvsDungeonChestTest;
	FDchRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	const TPair<FName, FName> Wants[] = {
		{ FName(TEXT("dch_selen_jumon")), FName(TEXT("key_jumon_no_sho")) },
		{ FName(TEXT("dch_elda_suishou")), FName(TEXT("key_suishou_dama")) },
		{ FName(TEXT("dch_yuria_niji")), FName(TEXT("key_niji_no_tane")) },
	};
	FString Message;
	for (const TPair<FName, FName>& Want : Wants)
	{
		AEvsChest* Chest = Rig.Chest(Want.Key);
		if (TestNotNull(FString::Printf(TEXT("%s が出る"), *Want.Key.ToString()), Chest))
		{
			TestTrue(FString::Printf(TEXT("%s は初めから開き、品が 1 つ手に入る"), *Want.Key.ToString()), !Chest->IsLocked() && Chest->Interact(nullptr, Message) && Rig.Inventory->GetCount(Want.Value) == 1);
			TestTrue(TEXT("もう一度調べても空"), !Chest->Interact(nullptr, Message) && Chest->IsEmpty() && Rig.Inventory->GetCount(Want.Value) == 1);
		}
	}
	TestTrue(TEXT("記録して読む"), Rig.Reload());
	for (const TPair<FName, FName>& Want : Wants)
	{
		AEvsChest* Chest = Rig.Chest(Want.Key);
		TestTrue(FString::Printf(TEXT("読んだあとも %s は空で、品は 1 つのまま"), *Want.Key.ToString()), Chest && Chest->IsEmpty() && Rig.Inventory->GetCount(Want.Value) == 1);
	}
	Rig.Close(*this);
	return true;
}

#endif
