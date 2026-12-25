// ダンジョンの奥のボスの試験（手引き 12。DEC-462）。
// 確かめるのは外から見える結果：表の断り方、いま出る姿の数え方、9 体が W1・W2 の世界の部屋に立てること、
// 出る条件・倒した印・次の姿・品の渡し方と、読み直しても進み具合どおりになること。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "EvsChapters.h"
#include "EvsDungeon.h"
#include "EvsDungeonBossData.h"
#include "EvsGameFramework.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsUnitSubsystem.h"
#include "EvsWorldActors.h"
#include "EvsWorldDoc.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsDungeonBossTest
{
	const EAutomationTestFlags Flags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
	const FName Boots(TEXT("key_mahou_no_kutsu"));

	FEvsDungeonBossDef Boss(const TCHAR* Id, const TCHAR* Dungeon, const TCHAR* Unit)
	{
		FEvsDungeonBossDef Def;
		Def.Id = Id;
		Def.Dungeon = Dungeon;
		Def.Unit = Unit;
		Def.From = TEXT("chapter:ch_a.2");
		Def.Flag = FName(*(FString(TEXT("story.")) + Id));
		return Def;
	}

	// 7×8 の並び。入口は南の縁、いちばん遠い部屋（北の 3×3）の真ん中は出口のマス。
	FEvsWorldDungeon Dungeon(const TCHAR* Key, const FVector2D& EntranceM = FVector2D(-300.0, 300.0))
	{
		FEvsWorldDungeon Out;
		Out.Id = FString(TEXT("DGN-")) + Key;
		Out.Key = Key;
		Out.Name = TEXT("試験の洞窟");
		Out.Kind = TEXT("cave");
		Out.Layout.Id = Key;
		Out.Layout.Width = 7;
		Out.Layout.Height = 8;
		Out.Layout.CellM = 8.0;
		Out.Layout.Rows = {
			TEXT("#######"),
			TEXT("##...##"),
			TEXT("##.X.##"),
			TEXT("##...##"),
			TEXT("###+###"),
			TEXT("##...##"),
			TEXT("##...##"),
			TEXT("###E###"),
		};
		EvsDungeon::PlaceEntranceAt(Out.Layout, EntranceM);
		return Out;
	}

	bool LoadAll(FAutomationTestBase& Test, FEvsMasterData& Data, FEvsWorldDoc& Doc, const TCHAR* World)
	{
		TArray<FString> Errors;
		const bool bOk = Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors) && EvsWorldDocIO::Load(FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData") / World), Doc, Errors);
		for (const FString& Error : Errors) { Test.AddError(Error); }
		return Test.TestTrue(FString(World) + TEXT("：マスターデータと世界を読める"), bOk);
	}

	// ゲームを始め、本物の表のボスを、決めた所に立たせて確かめる土台。
	struct FRig
	{
		FTestWorldWrapper Wrapper;
		UWorld* World = nullptr;
		UEvsMasterDataSubsystem* Master = nullptr;
		UEvsInventorySubsystem* Inventory = nullptr;
		UEvsProgressSubsystem* Progress = nullptr;
		UEvsUnitSubsystem* Units = nullptr;
		AEvsGameMode* GameMode = nullptr;

		bool Start(FAutomationTestBase& Test)
		{
			if (!Test.TestTrue(TEXT("ゲームを開始できる"), Wrapper.CreateTestWorld(EWorldType::Game) && EvsTestParty::BeginPlayWithEveryone(Wrapper)))
			{
				return false;
			}
			World = Wrapper.GetTestWorld();
			UGameInstance* Game = World->GetGameInstance();
			Master = Game->GetSubsystem<UEvsMasterDataSubsystem>();
			Inventory = Game->GetSubsystem<UEvsInventorySubsystem>();
			Progress = Game->GetSubsystem<UEvsProgressSubsystem>();
			Units = World->GetSubsystem<UEvsUnitSubsystem>();
			GameMode = World->GetAuthGameMode<AEvsGameMode>();
			if (!Test.TestTrue(TEXT("ゲームの部品がそろう"), Master && Inventory && Progress && Units && GameMode))
			{
				return false;
			}
			Progress->SetFlags(TArray<FName>());
			Inventory->SetState(FEvsInventoryState());
			TArray<EvsDungeonBoss::FBossSpot> Spots;
			for (const FEvsDungeonBossDef& Def : Master->Get().DungeonBosses.Bosses)
			{
				EvsDungeonBoss::FBossSpot& Spot = Spots.AddDefaulted_GetRef();
				Spot.Def = Def;
				Spot.CenterM = FVector2D(3000.0, 200.0 * Spots.Num());	// 仲間に倒されないよう、主人公から遠く
			}
			GameMode->SetDungeonBossSpots(Spots);
			SetChapter(TEXT("ch05"), 1);
			return true;
		}

		void SetChapter(const TCHAR* Chapter, int32 Step)
		{
			Progress->ChapterId = Chapter;
			Progress->ChapterStep = Step;
			GameMode->UpdateDungeonBosses();
		}

		int32 Unit(const TCHAR* Id) const { return GameMode->GetDungeonBossUnit(Id); }

		int32 CountAll() const
		{
			int32 Count = 0;
			for (const FEvsDungeonBossDef& Def : Master->Get().DungeonBosses.Bosses) { Count += GameMode->GetDungeonBossUnit(Def.Id) != 0 ? 1 : 0; }
			return Count;
		}

		// 倒す：単位が消えたあとに、倒れた知らせが届く（ゲームと同じ順）。bSeenGone なら、その間にゲームが 1 回動く。
		void Kill(const TCHAR* Id, bool bSeenGone)
		{
			FEvsUnitDeath Death;
			Death.UnitId = Unit(Id);
			Death.Team = EEvsTeam::Enemy;
			const FEvsDungeonBossDef* Def = Master->Get().DungeonBosses.Bosses.FindByPredicate([Id](const FEvsDungeonBossDef& B) { return B.Id == FName(Id); });
			Master->Get().FindUnitType(Def ? Def->Unit : FName(), &Death.TypeIndex);
			Units->DespawnUnit(Death.UnitId);
			if (bSeenGone) { GameMode->UpdateDungeonBosses(); }
			Units->OnUnitDied.Broadcast(Death);
			GameMode->UpdateDungeonBosses();
		}

		void Wait(double Sec)
		{
			for (double T = 0.0; T < Sec; T += 0.05) { Wrapper.TickTestWorld(0.05f); }
			GameMode->UpdateDungeonBosses();
		}

		FVector2D AtM(const TCHAR* Id) const
		{
			FVector At = FVector::ZeroVector;
			Units->GetUnitLocation(Unit(Id), At);
			return FVector2D(At) / 100.0;
		}

		bool Finish(FAutomationTestBase& Test)
		{
			if (Progress) { Progress->SetFlags(TArray<FName>()); }
			if (Inventory) { Inventory->SetState(FEvsInventoryState()); }
			Wrapper.ForwardErrorMessages(&Test);
			Wrapper.DestroyTestWorld(true);
			return true;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDungeonBossValidateTest, "Evs.Game.DungeonBoss.Validate", EvsDungeonBossTest::Flags)
bool FEvsDungeonBossValidateTest::RunTest(const FString& Parameters)
{
	using EvsDungeonBossTest::Boss;
	TArray<FEvsUnitTypeDef> Types;
	for (const TCHAR* Id : { TEXT("foe_a"), TEXT("foe_b"), TEXT("foe_c"), TEXT("foe_flag"), TEXT("ally"), TEXT("foe_chapter") })
	{
		FEvsUnitTypeDef& Type = Types.AddDefaulted_GetRef();
		Type.Id = Id;
		Type.Team = Type.Id == FName(TEXT("ally")) ? EEvsTeam::Ally : EEvsTeam::Enemy;
	}
	Types[3].DefeatFlag = TEXT("story.taken_by_unit");
	TArray<FEvsItemDef> Items;
	Items.AddDefaulted_GetRef().Id = TEXT("key_a");
	const TSet<FString> Keys = { TEXT("cave_a"), TEXT("cave_b") };
	FEvsChapterFile Chapters;
	FEvsChapterDef& Chapter = Chapters.Chapters.AddDefaulted_GetRef();
	Chapter.Id = TEXT("ch_a");
	Chapter.Steps.AddDefaulted();
	Chapter.Steps.AddDefaulted();
	FEvsChapterFoeDef& ChapterFoe = Chapter.Foes.AddDefaulted_GetRef();
	ChapterFoe.Id = TEXT("cf");
	ChapterFoe.Flag = TEXT("story.taken_by_chapter");

	auto Count = [&](TFunctionRef<void(FEvsDungeonBossFile&)> Break)
	{
		FEvsDungeonBossFile File;
		File.Bosses = { Boss(TEXT("a"), TEXT("cave_a"), TEXT("foe_a")), Boss(TEXT("b"), TEXT("cave_b"), TEXT("foe_b")) };
		File.Bosses[0].NextUnits = { FName(TEXT("foe_c")) };
		File.Bosses[0].RewardItem = TEXT("key_a");
		File.Bosses[0].RewardForm = 1;
		Break(File);
		TArray<FString> Errors;
		const bool bOk = EvsDungeonBoss::Validate(File, Types, Items, Keys, Chapters, Errors);
		TestTrue(TEXT("返り値と誤りの数が合う"), bOk == (Errors.Num() == 0));
		return Errors.Num();
	};
	TestEqual(TEXT("正しい表は通る"), Count([](FEvsDungeonBossFile&) {}), 0);
	TestEqual(TEXT("空の表は通る"), Count([](FEvsDungeonBossFile& F) { F.Bosses.Reset(); }), 0);
	TestEqual(TEXT("from が空なら、初めから出る"), Count([](FEvsDungeonBossFile& F) { F.Bosses[0].From.Reset(); }), 0);
	TestEqual(TEXT("章を終えたあと（手順の数 + 1）は書ける"), Count([](FEvsDungeonBossFile& F) { F.Bosses[0].From = TEXT("chapter:ch_a.3"); }), 0);
	TestEqual(TEXT("品を渡す姿を書かなければ、最後の姿"), Count([](FEvsDungeonBossFile& F) { F.Bosses[0].RewardForm = 0; }), 0);

	struct FCase { const TCHAR* Label; TFunction<void(FEvsDungeonBossFile&)> Break; };
	const FCase Cases[] = {
		{ TEXT("ID が空"), [](FEvsDungeonBossFile& F) { F.Bosses[0].Id = NAME_None; } },
		{ TEXT("ID が重複"), [](FEvsDungeonBossFile& F) { F.Bosses[1].Id = TEXT("a"); } },
		{ TEXT("計画に無いダンジョン"), [](FEvsDungeonBossFile& F) { F.Bosses[1].Dungeon = TEXT("cave_z"); } },
		{ TEXT("ダンジョンが空"), [](FEvsDungeonBossFile& F) { F.Bosses[1].Dungeon.Reset(); } },
		{ TEXT("ダンジョンが重複"), [](FEvsDungeonBossFile& F) { F.Bosses[1].Dungeon = TEXT("cave_a"); } },
		{ TEXT("無い種類"), [](FEvsDungeonBossFile& F) { F.Bosses[1].Unit = TEXT("foe_z"); } },
		{ TEXT("敵でない種類"), [](FEvsDungeonBossFile& F) { F.Bosses[1].Unit = TEXT("ally"); } },
		{ TEXT("倒すと立つ印を別に持つ種類"), [](FEvsDungeonBossFile& F) { F.Bosses[1].Unit = TEXT("foe_flag"); } },
		{ TEXT("次の姿が無い種類"), [](FEvsDungeonBossFile& F) { F.Bosses[0].NextUnits[0] = TEXT("foe_z"); } },
		{ TEXT("行の中で種類が重複"), [](FEvsDungeonBossFile& F) { F.Bosses[0].NextUnits[0] = TEXT("foe_a"); } },
		{ TEXT("ほかの行と種類が重複"), [](FEvsDungeonBossFile& F) { F.Bosses[1].Unit = TEXT("foe_c"); } },
		{ TEXT("品を渡す姿が負"), [](FEvsDungeonBossFile& F) { F.Bosses[0].RewardForm = -1; } },
		{ TEXT("品を渡す姿が多すぎる"), [](FEvsDungeonBossFile& F) { F.Bosses[0].RewardForm = 3; } },
		{ TEXT("品が無いのに、渡す姿がある"), [](FEvsDungeonBossFile& F) { F.Bosses[1].RewardForm = 1; } },
		{ TEXT("無い品"), [](FEvsDungeonBossFile& F) { F.Bosses[0].RewardItem = TEXT("key_z"); } },
		{ TEXT("from が読めない"), [](FEvsDungeonBossFile& F) { F.Bosses[1].From = TEXT("いつか"); } },
		{ TEXT("from の章が無い"), [](FEvsDungeonBossFile& F) { F.Bosses[1].From = TEXT("chapter:ch_z.1"); } },
		{ TEXT("from の手順が多すぎる"), [](FEvsDungeonBossFile& F) { F.Bosses[1].From = TEXT("chapter:ch_a.4"); } },
		{ TEXT("印が story. で始まらない"), [](FEvsDungeonBossFile& F) { F.Bosses[1].Flag = TEXT("boss.b"); } },
		{ TEXT("印が重複"), [](FEvsDungeonBossFile& F) { F.Bosses[1].Flag = TEXT("story.a"); } },
		{ TEXT("印が、途中の姿の印と重複"), [](FEvsDungeonBossFile& F) { F.Bosses[1].Flag = TEXT("story.a_f1"); } },
		{ TEXT("印が、敵の種類の印と重複"), [](FEvsDungeonBossFile& F) { F.Bosses[1].Flag = TEXT("story.taken_by_unit"); } },
		{ TEXT("印が、章の敵の印と重複"), [](FEvsDungeonBossFile& F) { F.Bosses[1].Flag = TEXT("story.taken_by_chapter"); } },
	};
	for (const FCase& Case : Cases)
	{
		TestEqual(FString(Case.Label) + TEXT("：1 つだけ断る"), Count(Case.Break), 1);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDungeonBossCurrentFormTest, "Evs.Game.DungeonBoss.CurrentForm", EvsDungeonBossTest::Flags)
bool FEvsDungeonBossCurrentFormTest::RunTest(const FString& Parameters)
{
	auto Form = [](int32 FormCount, TSet<FName> Has) { return EvsDungeonBoss::CurrentForm(TEXT("story.b"), FormCount, [&Has](FName Flag) { return Has.Contains(Flag); }); };
	TestEqual(TEXT("途中の姿の印の名前"), EvsDungeonBoss::FormFlag(TEXT("story.b"), 2), FName(TEXT("story.b_f2")));
	TestEqual(TEXT("1 つの姿：倒す前は 1 つ目"), Form(1, {}), 0);
	TestEqual(TEXT("1 つの姿：倒したら出ない"), Form(1, { FName(TEXT("story.b")) }), -1);
	TestEqual(TEXT("4 つの姿：倒す前は 1 つ目"), Form(4, {}), 0);
	TestEqual(TEXT("1 つ目を倒すと 2 つ目"), Form(4, { FName(TEXT("story.b_f1")) }), 1);
	TestEqual(TEXT("3 つ目まで倒すと 4 つ目"), Form(4, { FName(TEXT("story.b_f1")), FName(TEXT("story.b_f2")), FName(TEXT("story.b_f3")) }), 3);
	TestEqual(TEXT("最後の印が立てば出ない"), Form(4, { FName(TEXT("story.b_f1")), FName(TEXT("story.b_f2")), FName(TEXT("story.b_f3")), FName(TEXT("story.b")) }), -1);
	TestEqual(TEXT("途中が抜けていれば、抜けた所まで"), Form(4, { FName(TEXT("story.b_f2")) }), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDungeonBossDataTest, "Evs.Game.DungeonBoss.Data", EvsDungeonBossTest::Flags)
bool FEvsDungeonBossDataTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	FEvsWorldDoc Doc;
	if (!EvsDungeonBossTest::LoadAll(*this, Data, Doc, TEXT("W1")))
	{
		return false;
	}
	struct FWant { const TCHAR* Dungeon; const TCHAR* Unit; const TCHAR* Name; const TCHAR* Reward; };
	const FWant Wants[] = {
		{ TEXT("karyuon_tower"), TEXT("mon_r044"), TEXT("ザルマ"), TEXT("key_oukan") },
		{ TEXT("old_gate"), TEXT("mon_r102"), TEXT("アイラ"), TEXT("key_pendant") },
		{ TEXT("yuria_cave"), TEXT("mon_r096"), TEXT("デルラン"), TEXT("key_mahou_no_kutsu") },
		{ TEXT("ragon_tunnel"), TEXT("mon_r095"), TEXT("カロン"), TEXT("") },
		{ TEXT("elda_tower"), TEXT("mon_r092"), TEXT("エルダ"), TEXT("key_majo_no_shirushi") },
		{ TEXT("aranas_tower"), TEXT("mon_r094"), TEXT("アラナス"), TEXT("") },
		{ TEXT("gorgon_maze"), TEXT("mon_r101"), TEXT("カロン"), TEXT("key_karon_no_tsue") },
		{ TEXT("agura_tower"), TEXT("mon_r100"), TEXT("アグーラ"), TEXT("") },
		{ TEXT("evil_forest_cave"), TEXT("mon_r010"), TEXT("イド"), TEXT("") },
	};
	const TArray<FEvsDungeonBossDef>& Bosses = Data.DungeonBosses.Bosses;
	TestEqual(TEXT("ボスは 9 つの場所にいる"), Bosses.Num(), static_cast<int32>(UE_ARRAY_COUNT(Wants)));
	for (const FWant& Want : Wants)
	{
		const FEvsDungeonBossDef* Def = Bosses.FindByPredicate([&Want](const FEvsDungeonBossDef& B) { return B.Dungeon == Want.Dungeon; });
		const FEvsUnitTypeDef* Type = Def ? Data.FindUnitType(Def->Unit) : nullptr;
		TestTrue(FString(Want.Dungeon) + TEXT("：種類・名前・品・印・5 章から"), Def && Type && Def->Unit == FName(Want.Unit) && Type->Name.Contains(Want.Name)
			&& (Def->RewardItem.IsNone() ? FString() : Def->RewardItem.ToString()) == Want.Reward
			&& Def->Flag == FName(*(FString(TEXT("story.boss_")) + Want.Dungeon)) && Def->From == TEXT("chapter:ch05.1"));
		const bool bDelran = Def && Def->Dungeon == TEXT("yuria_cave");
		TestEqual(FString(Want.Dungeon) + TEXT("：姿の数"), Def ? Def->FormCount() : 0, bDelran ? 4 : 1);
		// 二度と出ない相手の品は必ず渡す。確率の落とし物と二重にしない。
		TestTrue(FString(Want.Dungeon) + TEXT("：確率の落とし物は持たない"), Type && Type->DropItem.IsEmpty());
	}
	const FEvsDungeonBossDef* Delran = Bosses.FindByPredicate([](const FEvsDungeonBossDef& B) { return B.FormCount() > 1; });
	TestTrue(TEXT("くつは 1 つ目の姿だけが渡す"), Delran && Delran->RewardsAt(0) && !Delran->RewardsAt(1) && !Delran->RewardsAt(2) && !Delran->RewardsAt(3));
	const TSet<FName> Known = Data.MakeEventKnown().StoryFlags;
	TestTrue(TEXT("倒した印と、途中の姿の印は、台本の条件に書ける"), Known.Contains(TEXT("story.boss_evil_forest_cave")) && Known.Contains(TEXT("story.boss_yuria_cave_f3")) && !Known.Contains(TEXT("story.boss_yuria_cave_f4")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDungeonBossResolveTest, "Evs.Game.DungeonBoss.Resolve", EvsDungeonBossTest::Flags)
bool FEvsDungeonBossResolveTest::RunTest(const FString& Parameters)
{
	using namespace EvsDungeonBossTest;
	FEvsDungeonBossFile File;
	File.Bosses = { Boss(TEXT("a"), TEXT("cave_a"), TEXT("foe_a")), Boss(TEXT("b"), TEXT("cave_b"), TEXT("foe_b")), Boss(TEXT("c"), TEXT("cave_c"), TEXT("foe_c")) };
	TArray<FEvsWorldDungeon> Dungeons = { Dungeon(TEXT("cave_b")), Dungeon(TEXT("cave_a")) };
	Dungeons[0].bHasExitTo = true;
	TArray<EvsDungeonBoss::FBossSpot> Spots;
	TArray<FString> Skipped;
	EvsDungeonBoss::Resolve(File, Dungeons, Spots, Skipped);
	TestTrue(TEXT("無いダンジョンのボスは、理由を付けて飛ばす"), Spots.Num() == 2 && Skipped.Num() == 1 && Skipped[0].Contains(TEXT("cave_c")));
	if (Spots.Num() == 2)
	{
		TestTrue(TEXT("いちばん遠い部屋の真ん中に立つ"), Spots[0].Def.Id == FName(TEXT("a")) && Spots[0].DungeonId == TEXT("DGN-cave_a") && Spots[0].CenterM.Equals(EvsDungeon::CellCenterM(Dungeons[1].Layout, FIntPoint(3, 2)), 0.01));
		TestTrue(TEXT("真ん中が外へ抜ける出口なら、その斜め隣の角に立つ"), Spots[1].Def.Id == FName(TEXT("b")) && Spots[1].CenterM.Equals(EvsDungeon::CellCenterM(Dungeons[0].Layout, FIntPoint(2, 1)), 0.01));
	}

	for (const TCHAR* World : { TEXT("W1"), TEXT("W2") })
	{
		FEvsMasterData Data;
		FEvsWorldDoc Doc;
		if (!LoadAll(*this, Data, Doc, World))
		{
			continue;
		}
		EvsDungeonBoss::Resolve(Data.DungeonBosses, Doc.Dungeons.Dungeons, Spots, Skipped);
		TestTrue(FString(World) + TEXT("：9 体すべてに立つ所がある"), Spots.Num() == 9 && Skipped.Num() == 0);
		for (const EvsDungeonBoss::FBossSpot& Spot : Spots)
		{
			const FEvsWorldDungeon* In = Doc.Dungeons.Dungeons.FindByPredicate([&Spot](const FEvsWorldDungeon& D) { return D.Id == Spot.DungeonId; });
			const FString Label = FString(World) + TEXT(" ") + Spot.Def.Dungeon;
			if (!TestTrue(Label + TEXT("：書いたとおりのダンジョンにいる"), In && In->Key == Spot.Def.Dungeon))
			{
				continue;
			}
			const FIntPoint Cell = EvsDungeon::CellAtM(In->Layout, Spot.CenterM);
			const TArray<FIntPoint> Entrances = EvsDungeon::FindCells(In->Layout, EvsDungeon::Entrance);
			TestTrue(Label + TEXT("：入口から歩いて行ける床に立つ"), Entrances.Num() == 1 && EvsDungeon::Reachable(In->Layout, Entrances[0]).Contains(Cell));
			TestTrue(Label + TEXT("：入口から 30m 以上奥"), Entrances.Num() == 1 && FVector2D::Distance(EvsDungeon::CellCenterM(In->Layout, Entrances[0]), Spot.CenterM) >= 30.0);
			const TArray<FIntPoint> Exits = EvsDungeon::FindCells(In->Layout, EvsDungeon::Exit);
			const FVector2D ExitM = Exits.Num() > 0 ? EvsDungeon::CellCenterM(In->Layout, Exits[0]) : FVector2D::ZeroVector;
			// 出口のマスの端から、体の半径（1.74m）と届く距離（1.4m）を足した分より遠い。
			TestTrue(Label + TEXT("：外へ抜ける出口があれば、そこを踏まずに戦える"), !In->bHasExitTo
				|| FMath::Max(FMath::Abs(Spot.CenterM.X - ExitM.X), FMath::Abs(Spot.CenterM.Y - ExitM.Y)) - In->Layout.CellM * 0.5 > 3.2);
			TestFalse(Label + TEXT("：宝箱と重ならない（7m 以内に無い）"), In->Chests.ContainsByPredicate([&Spot](const FEvsWorldChest& C) { return FVector2D::Distance(C.Center, Spot.CenterM) < 7.0; }));
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDungeonBossSpawnTest, "Evs.Game.DungeonBoss.Spawn", EvsDungeonBossTest::Flags)
bool FEvsDungeonBossSpawnTest::RunTest(const FString& Parameters)
{
	EvsDungeonBossTest::FRig Rig;
	if (!Rig.Start(*this))
	{
		return Rig.Finish(*this);
	}
	TestEqual(TEXT("5 章に入ると、9 体が出る"), Rig.CountAll(), 9);
	const TArray<EvsDungeonBoss::FBossSpot>& Spots = Rig.GameMode->GetDungeonBossSpots();
	TestTrue(TEXT("決めた所に立つ"), FVector2D::Distance(Rig.AtM(TEXT("boss_karyuon_tower")), Spots[0].CenterM) < 2.0);
	const int32 First = Rig.Unit(TEXT("boss_karyuon_tower"));
	const int32 Enemies = Rig.Units->GetAliveCount(EEvsTeam::Enemy);
	Rig.GameMode->UpdateDungeonBosses();
	TestTrue(TEXT("続けて動かしても、増えも入れ替わりもしない"), Rig.Unit(TEXT("boss_karyuon_tower")) == First && Rig.Units->GetAliveCount(EEvsTeam::Enemy) == Enemies);
	Rig.SetChapter(TEXT("ch04"), 1);
	TestTrue(TEXT("5 章より前に戻ると、消える"), Rig.CountAll() == 0 && Rig.Units->GetAliveCount(EEvsTeam::Enemy) == Enemies - 9);
	Rig.SetChapter(TEXT("ch06"), 1);
	TestEqual(TEXT("6 章でも、倒していなければいる"), Rig.CountAll(), 9);
	return Rig.Finish(*this);
}

// 世界の文書の群れ（DEC-462）：その世界に部屋のあるボスと同じ種類の群れは出さない。ボスの部屋が無い種類の群れは、これまでどおり出す。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDungeonBossWorldGroupsTest, "Evs.Game.DungeonBoss.WorldGroups", EvsDungeonBossTest::Flags)
bool FEvsDungeonBossWorldGroupsTest::RunTest(const FString& Parameters)
{
	int32 Enemies[2] = { 0, 0 };
	for (const bool bWithRoom : { false, true })
	{
		FTestWorldWrapper Wrapper;
		if (!TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)))
		{
			Wrapper.ForwardErrorMessages(this);
			Wrapper.DestroyTestWorld(true);
			return false;
		}
		UWorld* World = Wrapper.GetTestWorld();
		AEvsWorldInfo* Info = World->SpawnActor<AEvsWorldInfo>();
		Info->WorldId = World->GetGameInstance()->GetSubsystem<UEvsMasterDataSubsystem>()->Get().Scenario.WorldId;
		FEvsTownAnchor Anchor;
		Anchor.TownId = TEXT("EVB-TOWN");
		Anchor.Name = TEXT("試験の町");
		Anchor.RadiusM = 40.0;
		Info->Towns.Add(Anchor);
		Info->StartTownId = Anchor.TownId;
		// アグーラの塔があるか無いかだけが違う 2 つの世界。どちらも、別の洞窟にアグーラとアイラの群れがいる。
		FEvsWorldDungeon Other = EvsDungeonBossTest::Dungeon(TEXT("evb"));
		for (const TCHAR* Type : { TEXT("mon_r100"), TEXT("mon_r102") })
		{
			FEvsWorldEnemyGroup& Group = Other.EnemyGroups.AddDefaulted_GetRef();
			Group.Id = FString(TEXT("ENM-")) + Type;
			Group.UnitType = Type;
			Group.Count = 1;
			Group.Center = FVector2D(3000.0, 3000.0);
		}
		Info->Dungeons.Add(Other);
		if (bWithRoom)
		{
			Info->Dungeons.Add(EvsDungeonBossTest::Dungeon(TEXT("agura_tower"), FVector2D(-300.0, 500.0)));
		}
		if (TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithEveryone(Wrapper)))
		{
			UEvsUnitSubsystem* Units = World->GetSubsystem<UEvsUnitSubsystem>();
			AEvsGameMode* GameMode = World->GetAuthGameMode<AEvsGameMode>();
			UEvsProgressSubsystem* Progress = World->GetGameInstance()->GetSubsystem<UEvsProgressSubsystem>();
			TestEqual(TEXT("この世界に部屋のあるボスの数"), GameMode->GetDungeonBossSpots().Num(), bWithRoom ? 1 : 0);
			Progress->SetFlags(TArray<FName>());
			Progress->ChapterId = TEXT("ch04");
			Progress->ChapterStep = 1;
			GameMode->RebuildUnitsFromState();
			GameMode->UpdateDungeonBosses();
			Enemies[bWithRoom ? 1 : 0] = Units->GetAliveCount(EEvsTeam::Enemy);
			Progress->ChapterId = TEXT("ch05");
			GameMode->UpdateDungeonBosses();
			TestEqual(TEXT("5 章になると、部屋のあるボスだけが出る"), Units->GetAliveCount(EEvsTeam::Enemy) - Enemies[bWithRoom ? 1 : 0], bWithRoom ? 1 : 0);
			TestTrue(TEXT("アグーラは、塔のある世界だけに出る"), (GameMode->GetDungeonBossUnit(TEXT("boss_agura_tower")) != 0) == bWithRoom);
		}
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
	}
	TestEqual(TEXT("塔のある世界では、アグーラの群れだけが出ない（アイラの群れは出る）"), Enemies[1], Enemies[0] - 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDungeonBossDefeatTest, "Evs.Game.DungeonBoss.Defeat", EvsDungeonBossTest::Flags)
bool FEvsDungeonBossDefeatTest::RunTest(const FString& Parameters)
{
	EvsDungeonBossTest::FRig Rig;
	if (!Rig.Start(*this))
	{
		return Rig.Finish(*this);
	}
	for (const bool bSeenGone : { false, true })
	{
		const TCHAR* Id = bSeenGone ? TEXT("boss_agura_tower") : TEXT("boss_aranas_tower");
		const FName Flag(*(FString(TEXT("story.")) + Id));
		const FString When = bSeenGone ? TEXT("（消えたのを先に見つけても）") : TEXT("（知らせが先に届いても）");
		TestFalse(TEXT("倒す前は印が無い") + When, Rig.Progress->HasFlag(Flag));
		Rig.Kill(Id, bSeenGone);
		TestTrue(TEXT("倒すと印が立つ") + When, Rig.Progress->HasFlag(Flag));
		Rig.Wait(EvsDungeonBoss::NextFormDelaySec + 0.5);
		TestEqual(TEXT("待っても出ない") + When, Rig.Unit(Id), 0);
	}
	TestEqual(TEXT("ほかの 7 体はいるまま"), Rig.CountAll(), 7);
	TestTrue(TEXT("ほかのボスの印は立たない"), !Rig.Progress->HasFlag(TEXT("story.boss_elda_tower")) && !Rig.Progress->HasFlag(TEXT("story.boss_gorgon_maze")));

	// 同じ種類でも、ボスとして出した相手でなければ印は立たない（仮の場面の見本）。
	FEvsUnitDeath Other;
	Other.UnitId = 987654;
	Other.Team = EEvsTeam::Enemy;
	Rig.Master->Get().FindUnitType(TEXT("mon_r092"), &Other.TypeIndex);
	Rig.Units->OnUnitDied.Broadcast(Other);
	TestFalse(TEXT("見本のエルダを倒しても、塔のエルダの印は立たない"), Rig.Progress->HasFlag(TEXT("story.boss_elda_tower")));

	// 倒されずに消えたら（片付けなど）、印は立たず、また出る。
	Rig.Units->DespawnUnit(Rig.Unit(TEXT("boss_elda_tower")));
	Rig.GameMode->UpdateDungeonBosses();
	TestEqual(TEXT("消えた直後は、倒れた知らせを待つ"), Rig.Unit(TEXT("boss_elda_tower")), 0);
	Rig.Wait(1.5);
	TestTrue(TEXT("倒されたのでなければ、また出る"), Rig.Unit(TEXT("boss_elda_tower")) != 0 && !Rig.Progress->HasFlag(TEXT("story.boss_elda_tower")));
	return Rig.Finish(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDungeonBossNextFormTest, "Evs.Game.DungeonBoss.NextForm", EvsDungeonBossTest::Flags)
bool FEvsDungeonBossNextFormTest::RunTest(const FString& Parameters)
{
	EvsDungeonBossTest::FRig Rig;
	if (!Rig.Start(*this))
	{
		return Rig.Finish(*this);
	}
	const TCHAR* Id = TEXT("boss_yuria_cave");
	const FVector2D Home = Rig.GameMode->GetDungeonBossSpots()[2].CenterM;
	const FEvsDungeonBossDef Def = Rig.GameMode->GetDungeonBossSpots()[2].Def;
	for (int32 Form = 1; Form <= 4; ++Form)
	{
		const FString Label = FString::Printf(TEXT("%d つ目の姿"), Form);
		float Hp = 0.f, MaxHp = 0.f;
		const FEvsUnitTypeDef* Type = Rig.Master->Get().FindUnitType(Def.UnitOf(Form - 1));
		TestTrue(Label + TEXT("：その姿の体力で、決めた所に出る"), Type && Rig.Units->GetUnitHealth(Rig.Unit(Id), Hp, MaxHp) && MaxHp == Type->MaxHp && Hp == MaxHp
			&& FVector2D::Distance(Rig.AtM(Id), Home) < 2.0);
		TestFalse(Label + TEXT("：最後まで倒すまで、ボスの印は立たない"), Rig.Progress->HasFlag(Def.Flag));
		Rig.Kill(Id, Form % 2 == 0);
		TestEqual(Label + TEXT("：倒した直後は、次の姿はまだ出ない"), Rig.Unit(Id), 0);
		TestTrue(Label + TEXT("：倒した印が立つ"), Rig.Progress->HasFlag(Form < 4 ? EvsDungeonBoss::FormFlag(Def.Flag, Form) : Def.Flag));
		Rig.Wait(0.5);
		TestEqual(Label + TEXT("：0.5 秒では、まだ出ない"), Rig.Unit(Id), 0);
		Rig.Wait(1.0);
		TestTrue(Label + TEXT("：1.5 秒たつと、次の姿がいる（4 つ目の後はいない）"), (Rig.Unit(Id) != 0) == (Form < 4));
	}
	return Rig.Finish(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDungeonBossReloadTest, "Evs.Game.DungeonBoss.Reload", EvsDungeonBossTest::Flags)
bool FEvsDungeonBossReloadTest::RunTest(const FString& Parameters)
{
	EvsDungeonBossTest::FRig Rig;
	if (!Rig.Start(*this))
	{
		return Rig.Finish(*this);
	}
	const TCHAR* Delran = TEXT("boss_yuria_cave");
	const TCHAR* Ido = TEXT("boss_evil_forest_cave");
	auto MaxHpOf = [&Rig](int32 Unit)
	{
		float Hp = 0.f, MaxHp = 0.f;
		return Rig.Units->GetUnitHealth(Unit, Hp, MaxHp) ? MaxHp : 0.f;
	};
	const float SecondHp = Rig.Master->Get().FindUnitType(TEXT("mon_r097"))->MaxHp;
	const float FirstHp = Rig.Master->Get().FindUnitType(TEXT("mon_r096"))->MaxHp;
	const TArray<FName> Before = { FName(TEXT("story.boss_evil_forest_cave")), FName(TEXT("story.boss_yuria_cave_f1")) };

	// 1 つ目の姿とイドを倒した記録を読む。
	Rig.Progress->SetFlags(Before);
	Rig.GameMode->RebuildUnitsFromState();
	Rig.GameMode->UpdateDungeonBosses();
	TestEqual(TEXT("イドを倒した記録では、イドは出ない"), Rig.Unit(Ido), 0);
	TestTrue(TEXT("1 つ目の姿を倒した記録では、2 つ目の姿から"), Rig.Unit(Delran) != 0 && MaxHpOf(Rig.Unit(Delran)) == SecondHp);
	TestEqual(TEXT("ほかは 1 体ずつ"), Rig.CountAll(), 8);

	// 2 つ目を倒した直後に、その前の記録を読む：次の姿の待ち時間や、消えた単位の覚えを持ち越さない。
	Rig.Kill(Delran, true);
	Rig.Progress->SetFlags(TArray<FName>());
	Rig.GameMode->RebuildUnitsFromState();
	Rig.GameMode->UpdateDungeonBosses();
	TestTrue(TEXT("倒す前の記録を読むと、すぐに 1 つ目の姿から"), MaxHpOf(Rig.Unit(Delran)) == FirstHp);
	TestTrue(TEXT("イドも、また出る"), Rig.Unit(Ido) != 0 && Rig.CountAll() == 9);

	// 消えたのを見つけた直後（倒れた知らせを待つ 1 秒の間）に読み直しても、待たずに出る。
	Rig.Units->DespawnUnit(Rig.Unit(Ido));
	Rig.GameMode->UpdateDungeonBosses();
	TestEqual(TEXT("消えた直後は、イドは出ていない"), Rig.Unit(Ido), 0);
	Rig.GameMode->RebuildUnitsFromState();
	Rig.GameMode->UpdateDungeonBosses();
	TestTrue(TEXT("読み直すと、すぐに出る"), Rig.Unit(Ido) != 0 && Rig.CountAll() == 9);

	// 進み具合だけが変わっても（読み込みの組み立てを通らなくても）、前の姿は残らない。
	Rig.Progress->SetFlags(Before);
	Rig.GameMode->UpdateDungeonBosses();
	TestTrue(TEXT("印に合わせて姿が替わる"), MaxHpOf(Rig.Unit(Delran)) == SecondHp && Rig.Unit(Ido) == 0);
	return Rig.Finish(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDungeonBossRewardTest, "Evs.Game.DungeonBoss.Reward", EvsDungeonBossTest::Flags)
bool FEvsDungeonBossRewardTest::RunTest(const FString& Parameters)
{
	using EvsDungeonBossTest::Boots;
	EvsDungeonBossTest::FRig Rig;
	if (!Rig.Start(*this))
	{
		return Rig.Finish(*this);
	}
	const TCHAR* Delran = TEXT("boss_yuria_cave");
	TestEqual(TEXT("倒す前は、くつを持っていない"), Rig.Inventory->GetCount(Boots), 0);
	Rig.Kill(Delran, false);
	TestEqual(TEXT("デルランの 1 つ目の姿を倒すと、まほうのくつが必ず 1 つ"), Rig.Inventory->GetCount(Boots), 1);
	Rig.Inventory->RemoveItem(Boots, 1);	// 持っていないときにも、残りの姿が渡さないことを見る
	for (int32 Form = 2; Form <= 4; ++Form)
	{
		Rig.Wait(EvsDungeonBoss::NextFormDelaySec + 0.5);
		Rig.Kill(Delran, false);
	}
	TestTrue(TEXT("残りの姿は、くつを渡さない"), Rig.Progress->HasFlag(TEXT("story.boss_yuria_cave")) && Rig.Inventory->GetCount(Boots) == 0);

	const FName Crown(TEXT("key_oukan"));
	Rig.Kill(TEXT("boss_karyuon_tower"), true);
	TestEqual(TEXT("ザルマを倒すと、おうかんが 1 つ"), Rig.Inventory->GetCount(Crown), 1);
	const FName Staff(TEXT("key_karon_no_tsue"));
	Rig.Inventory->AddItem(Staff, 1);
	Rig.Kill(TEXT("boss_gorgon_maze"), false);
	TestEqual(TEXT("すでに持っている品は増えない"), Rig.Inventory->GetCount(Staff), 1);
	const int32 Kinds = Rig.Inventory->GetState().Items.Num();
	Rig.Kill(TEXT("boss_evil_forest_cave"), false);
	TestEqual(TEXT("品の無いボスを倒しても、持ち物は増えない"), Rig.Inventory->GetState().Items.Num(), Kinds);
	return Rig.Finish(*this);
}

#endif // WITH_DEV_AUTOMATION_TESTS
