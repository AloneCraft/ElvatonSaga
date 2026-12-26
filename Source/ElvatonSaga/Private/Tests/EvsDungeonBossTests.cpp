// ダンジョンの奥のボス（DEC-355(3)(5)・372(1)・376(1)・398）の試験。表の検査、出る時期と場所、次の姿、倒した印、品、記録の往復。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "EvsDungeonPlacement.h"
#include "EvsEnemyPlacement.h"
#include "EvsGameFramework.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsUnitSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags BosFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
	const TCHAR* BosShoes = TEXT("key_mahou_no_kutsu");

	bool BosLoad(FEvsMasterData& Data)
	{
		TArray<FString> Errors;
		return Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors);
	}

	FEvsDungeonBossDef BosDef(bool bNext)
	{
		FEvsDungeonBossDef Def;
		Def.Id = TEXT("boss_test");
		Def.Dungeon = TEXT("yuria_cave");
		Def.Unit = TEXT("mon_r096");
		Def.From = TEXT("chapter:ch05.1");
		Def.Flag = TEXT("story.boss_test");
		if (bNext)
		{
			Def.NextUnits = { TEXT("mon_r097") };
			Def.RewardItem = BosShoes;
			Def.RewardForm = 1;
		}
		return Def;
	}

	struct FBosRig
	{
		FTestWorldWrapper Wrapper;
		UWorld* World = nullptr;
		AEvsGameMode* GameMode = nullptr;
		UEvsUnitSubsystem* Units = nullptr;
		UEvsProgressSubsystem* Progress = nullptr;
		UEvsInventorySubsystem* Inventory = nullptr;
		UEvsNoticeSubsystem* Notice = nullptr;
		FName Id = TEXT("boss_test");
		FVector2D CenterM = FVector2D(0.0, 3000.0);

		bool Open(FAutomationTestBase& Test, const FEvsDungeonBossDef& Def)
		{
			if (!Test.TestTrue(TEXT("試験の世界を始められる"), Wrapper.CreateTestWorld(EWorldType::Game) && EvsTestParty::BeginPlayWithPair(Wrapper)))
			{
				Wrapper.ForwardErrorMessages(&Test);
				Wrapper.DestroyTestWorld(true);
				return false;
			}
			World = Wrapper.GetTestWorld();
			UGameInstance* GameInstance = World->GetGameInstance();
			GameMode = World->GetAuthGameMode<AEvsGameMode>();
			Units = World->GetSubsystem<UEvsUnitSubsystem>();
			Progress = GameInstance->GetSubsystem<UEvsProgressSubsystem>();
			Inventory = GameInstance->GetSubsystem<UEvsInventorySubsystem>();
			Notice = GameInstance->GetSubsystem<UEvsNoticeSubsystem>();
			if (!Test.TestTrue(TEXT("要る仕組みがそろう"), GameMode && Units && Progress && Inventory && Notice))
			{
				Wrapper.DestroyTestWorld(true);
				return false;
			}
			EvsDungeonBoss::FBossSpot Spot;
			Spot.Def = Def;
			Spot.CenterM = CenterM;
			GameMode->SetDungeonBossSpots({ Spot });
			Progress->SetFlags({});
			SetChapter(TEXT("ch05"), 1);
			return true;
		}
		void SetChapter(FName Chapter, int32 Step)
		{
			Progress->ChapterId = Chapter;
			Progress->ChapterStep = Step;
			GameMode->UpdateDungeonBosses();
		}
		int32 Unit() const { return GameMode->GetDungeonBossUnit(Id); }
		bool Alive() const
		{
			float Hp = 0.f, MaxHp = 0.f;
			return Unit() != 0 && Units->GetUnitHealth(Unit(), Hp, MaxHp) && Hp == MaxHp;
		}
		void Wait(double Seconds)
		{
			for (double T = 0.0; T < Seconds; T += 0.1)
			{
				Wrapper.TickTestWorld(0.1f);
			}
			GameMode->UpdateDungeonBosses();
		}
		// 倒す。bLate なら、消えたのを先に見つけてから、倒れた知らせが届く。
		void Kill(bool bLate = false)
		{
			FEvsUnitDeath Death;
			Death.UnitId = Unit();
			Units->DespawnUnit(Death.UnitId);
			if (bLate)
			{
				GameMode->UpdateDungeonBosses();
			}
			Units->OnUnitDied.Broadcast(Death);
			GameMode->UpdateDungeonBosses();
		}
		int32 NoticeCount(const FString& Text) const
		{
			TArray<FString> Lines;
			Notice->GetRecent(50, Lines);
			return Lines.FilterByPredicate([&Text](const FString& L) { return L.Contains(Text); }).Num();
		}
		void Close(FAutomationTestBase& Test)
		{
			Wrapper.ForwardErrorMessages(&Test);
			Wrapper.DestroyTestWorld(true);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsBosFormTest, "Evs.Game.DungeonBoss.CurrentForm", BosFlags)
bool FEvsBosFormTest::RunTest(const FString& Parameters)
{
	const FName Flag = TEXT("story.boss_x");
	TSet<FName> Flags;
	auto Form = [&](int32 Count) { return EvsDungeonBoss::CurrentForm(Flag, Count, [&Flags](FName F) { return Flags.Contains(F); }); };
	TestEqual(TEXT("印が無ければ初めの姿"), Form(4), 0);
	Flags.Add(EvsDungeonBoss::FormFlag(Flag, 2));
	TestEqual(TEXT("飛んだ印だけなら、前から数えて初めの姿"), Form(4), 0);
	Flags.Add(EvsDungeonBoss::FormFlag(Flag, 1));
	TestEqual(TEXT("姿 2 まで倒した"), Form(4), 2);
	Flags.Add(EvsDungeonBoss::FormFlag(Flag, 3));
	TestEqual(TEXT("姿 3 まで倒した"), Form(4), 3);
	TestEqual(TEXT("姿が 1 つなら、姿の印は見ない"), Form(1), 0);
	Flags.Add(Flag);
	TestTrue(TEXT("最後の印が立てば、もう出ない"), Form(4) == -1 && Form(1) == -1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsBosValidateTest, "Evs.Game.DungeonBoss.Validate", BosFlags)
bool FEvsBosValidateTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!TestTrue(TEXT("実データを読める"), BosLoad(Data)))
	{
		return false;
	}
	auto Errors = [&Data](const TArray<FEvsDungeonBossDef>& Bosses)
	{
		FEvsDungeonBossFile File;
		File.Bosses = Bosses;
		TArray<FString> Out;
		EvsDungeonBoss::Validate(File, Data.UnitTypes, Data.Items, Data.DungeonPlanKeys, Data.Chapters, Out);
		return Out.Num();
	};
	const FEvsDungeonBossDef Good = BosDef(true);
	TestEqual(TEXT("正しい表は通る"), Errors({ Good }), 0);
	TestTrue(TEXT("同じ行が 2 つ"), Errors({ Good, Good }) > 0);
	auto Bad = [&](const TCHAR* Label, TFunctionRef<void(FEvsDungeonBossDef&)> Break)
	{
		FEvsDungeonBossDef Def = Good;
		Break(Def);
		TestEqual(FString::Printf(TEXT("断る：%s"), Label), Errors({ Def }), 1);
	};
	Bad(TEXT("id が空"), [](FEvsDungeonBossDef& D) { D.Id = NAME_None; });
	Bad(TEXT("ダンジョンが空"), [](FEvsDungeonBossDef& D) { D.Dungeon.Reset(); });
	Bad(TEXT("知らないダンジョン"), [](FEvsDungeonBossDef& D) { D.Dungeon = TEXT("nowhere"); });
	Bad(TEXT("知らない敵"), [](FEvsDungeonBossDef& D) { D.Unit = TEXT("mon_none"); });
	Bad(TEXT("次の姿が知らない敵"), [](FEvsDungeonBossDef& D) { D.NextUnits = { TEXT("mon_none") }; });
	Bad(TEXT("次の姿が同じ敵"), [](FEvsDungeonBossDef& D) { D.NextUnits = { D.Unit }; });
	Bad(TEXT("品を渡す姿が範囲の外"), [](FEvsDungeonBossDef& D) { D.RewardForm = 3; });
	Bad(TEXT("品が無いのに渡す姿がある"), [](FEvsDungeonBossDef& D) { D.RewardItem = NAME_None; });
	Bad(TEXT("知らない品"), [](FEvsDungeonBossDef& D) { D.RewardItem = TEXT("key_none"); });
	Bad(TEXT("読めない条件"), [](FEvsDungeonBossDef& D) { D.From = TEXT("ch05"); });
	Bad(TEXT("無い章"), [](FEvsDungeonBossDef& D) { D.From = TEXT("chapter:ch99.1"); });
	Bad(TEXT("印の形"), [](FEvsDungeonBossDef& D) { D.Flag = TEXT("boss"); });
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsBosDataTest, "Evs.Game.DungeonBoss.Data", BosFlags)
bool FEvsBosDataTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!TestTrue(TEXT("実データを読める"), BosLoad(Data)))
	{
		return false;
	}
	TestEqual(TEXT("ボスは 10 か所"), Data.DungeonBosses.Bosses.Num(), 10);
	int32 Forms = 0;
	TMap<FString, FName> Rewards;
	for (const FEvsDungeonBossDef& Boss : Data.DungeonBosses.Bosses)
	{
		Forms += 1 + Boss.NextUnits.Num();
		if (!Boss.RewardItem.IsNone())
		{
			Rewards.Add(Boss.Dungeon, Boss.RewardItem);
		}
		if (Boss.Dungeon == TEXT("yuria_cave"))
		{
			TestTrue(TEXT("デルランは 4 つの姿で、姿 1 が品を渡す"), Boss.NextUnits.Num() == 3 && Boss.RewardForm == 1);
		}
	}
	TestEqual(TEXT("敵の種類は 13"), Forms, 13);
	TestTrue(TEXT("品を渡すのは、決めにある 5 か所"), Rewards.Num() == 5 && Rewards.FindRef(TEXT("yuria_cave")) == BosShoes && Rewards.FindRef(TEXT("karyuon_tower")) == TEXT("key_oukan")
		&& Rewards.FindRef(TEXT("old_gate")) == TEXT("key_pendant") && Rewards.FindRef(TEXT("elda_tower")) == TEXT("key_majo_no_shirushi") && Rewards.FindRef(TEXT("gorgon_maze")) == TEXT("key_karon_no_tsue"));

	FEvsWorldDoc Doc;
	TArray<FString> Errors;
	if (TestTrue(TEXT("世界 W1 を読める"), EvsWorldDocIO::Load(FPaths::ProjectDir() / TEXT("WorldData/W1"), Doc, Errors)))
	{
		TArray<EvsDungeonBoss::FBossSpot> Spots;
		TArray<FString> Skipped;
		EvsDungeonBoss::Resolve(Data.DungeonBosses, Doc.Dungeons.Dungeons, Spots, Skipped);
		TestEqual(FString::Printf(TEXT("10 か所とも W1 に置ける：%s"), *FString::Join(Skipped, TEXT(" / "))), Spots.Num(), 10);
	}
	return true;
}

// ふつうの敵を置く表（world_enemy_plan.json）に、ボスを入れない（DEC-355(3)・444）。世界を置き直したとき、同じボスが野やほかのダンジョンに出ないように。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsBosPlanTest, "Evs.Game.DungeonBoss.NotInEnemyPlan", BosFlags)
bool FEvsBosPlanTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	FEvsEnemyPlacementRules Rules;
	FString Error;
	if (!TestTrue(TEXT("実データを読める"), BosLoad(Data)) || !TestTrue(TEXT("敵の表を読める：") + Error, EvsEnemyPlacement::ReadRules(EvsEnemyPlacement::DefaultRulesPath(), Rules, Error)))
	{
		return false;
	}
	TSet<FName> BossUnits;
	for (const FEvsDungeonBossDef& Boss : Data.DungeonBosses.Bosses)
	{
		BossUnits.Add(Boss.Unit);
		BossUnits.Append(Boss.NextUnits);
	}
	TestEqual(TEXT("段は 6 つ"), Rules.Tiers.Num(), 6);
	for (const FEvsEnemyTier& Tier : Rules.Tiers)
	{
		TestTrue(FString::Printf(TEXT("段 %d に敵がいる"), Tier.Tier), Tier.Types.Num() > 0);
		TArray<FString> Types = Tier.Types;
		Types.Append(Tier.CoastTypes);
		for (const FString& Type : Types)
		{
			const FEvsUnitTypeDef* Unit = Data.FindUnitType(FName(*Type));
			TestTrue(FString::Printf(TEXT("段 %d の %s は、図鑑にいる敵で、ボスではない"), Tier.Tier, *Type), Unit && !Unit->Boss && !BossUnits.Contains(FName(*Type)));
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsBosResolveTest, "Evs.Game.DungeonBoss.Resolve", BosFlags)
bool FEvsBosResolveTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!TestTrue(TEXT("実データを読める"), BosLoad(Data)) || !TestTrue(TEXT("仮の場面のダンジョンがある"), Data.Dungeons.Num() > 0))
	{
		return false;
	}
	FEvsWorldDungeon Dungeon;
	Dungeon.Id = TEXT("DGN-1");
	Dungeon.Key = TEXT("yuria_cave");
	Dungeon.Layout = Data.Dungeons[0];
	FVector2D Far;
	TestTrue(TEXT("奥の部屋がある"), EvsDungeonPlacement::TalkerSpot(Dungeon.Layout, TEXT("far"), Far));
	FEvsDungeonBossFile File;
	File.Bosses = { BosDef(false), BosDef(false) };
	File.Bosses[1].Id = TEXT("boss_none");
	File.Bosses[1].Dungeon = TEXT("nowhere");
	TArray<EvsDungeonBoss::FBossSpot> Spots;
	TArray<FString> Skipped;
	EvsDungeonBoss::Resolve(File, { Dungeon }, Spots, Skipped);
	TestTrue(TEXT("世界にあるダンジョンの分だけ置く"), Spots.Num() == 1 && Skipped.Num() == 1 && Skipped[0].Contains(TEXT("nowhere")));
	TestTrue(TEXT("場所は、入口からいちばん遠い部屋の中心"), Spots.Num() == 1 && Spots[0].CenterM.Equals(Far) && Spots[0].DungeonId == Dungeon.Id);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsBosSpawnTest, "Evs.Game.DungeonBoss.Spawn", BosFlags)
bool FEvsBosSpawnTest::RunTest(const FString& Parameters)
{
	FBosRig Rig;
	if (!Rig.Open(*this, BosDef(false)))
	{
		return false;
	}
	FVector At;
	TestTrue(TEXT("第 5 章で、部屋の中心に出る"), Rig.Alive() && Rig.Units->GetUnitLocation(Rig.Unit(), At) && FVector2D(At.X, At.Y).Equals(Rig.CenterM * 100.0, 1.0));
	const int32 First = Rig.Unit();
	Rig.SetChapter(TEXT("ch08"), 3);
	TestTrue(TEXT("第 8 章のあとも、同じ 1 体が残る"), Rig.Alive() && Rig.Unit() == First);
	Rig.SetChapter(TEXT("ch04"), 1);
	TestFalse(TEXT("第 4 章へ戻ると消える"), Rig.Alive());
	Rig.SetChapter(TEXT("ch05"), 1);
	TestTrue(TEXT("第 5 章で、また出る"), Rig.Alive());

	Rig.Kill(true);
	TestTrue(TEXT("消えたのが先に見つかっても、倒した印が立つ"), Rig.Progress->HasFlag(TEXT("story.boss_test")));
	Rig.Wait(2.5);
	TestFalse(TEXT("倒したあとは、二度と出ない"), Rig.Alive());
	Rig.Close(*this);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsBosNextFormTest, "Evs.Game.DungeonBoss.NextForm", BosFlags)
bool FEvsBosNextFormTest::RunTest(const FString& Parameters)
{
	FBosRig Rig;
	if (!Rig.Open(*this, BosDef(true)))
	{
		return false;
	}
	const FName Flag = TEXT("story.boss_test");
	TestTrue(TEXT("姿 1 が出る"), Rig.Alive());
	Rig.Kill();
	TestTrue(TEXT("姿 1 の印だけが立つ"), Rig.Progress->HasFlag(EvsDungeonBoss::FormFlag(Flag, 1)) && !Rig.Progress->HasFlag(Flag));
	TestFalse(TEXT("次の姿は、すぐには出ない"), Rig.Alive());
	TestEqual(TEXT("姿 1 で、まほうのくつが 1 つ手に入る"), Rig.Inventory->GetCount(BosShoes), 1);
	TestEqual(TEXT("お知らせが 1 度出る"), Rig.NoticeCount(TEXT("まほうのくつ を手に入れた")), 1);

	// 姿 2 が出る前に記録して読む。
	FString Message;
	const FString SlotPath = UEvsSaveSubsystem::GetSlotPath(UEvsSaveSubsystem::SlotName(0));
	TestTrue(TEXT("記録して読める"), Rig.GameMode->SaveToSlotIndex(0, Message) && Rig.GameMode->LoadFromSlotIndex(0, Message));
	Rig.Wait(1.5);
	FVector At;
	float Hp = 0.f, MaxHp = 0.f;
	TestTrue(TEXT("読んだあとは姿 2 が、同じ場所に最大の体力で出る"), Rig.Alive() && Rig.Units->GetUnitHealth(Rig.Unit(), Hp, MaxHp) && Rig.Units->GetUnitLocation(Rig.Unit(), At));
	const FEvsUnitTypeDef* Second = Rig.World->GetGameInstance()->GetSubsystem<UEvsMasterDataSubsystem>()->Get().FindUnitType(TEXT("mon_r097"));
	TestTrue(TEXT("出ているのは姿 2 の種類"), Second && FMath::IsNearlyEqual(MaxHp, Second->MaxHp, 0.5f));

	Rig.Kill();
	TestTrue(TEXT("最後の姿を倒すと、倒した印が立つ"), Rig.Progress->HasFlag(Flag));
	TestEqual(TEXT("姿 2 では、品は増えない"), Rig.Inventory->GetCount(BosShoes), 1);
	TestTrue(TEXT("もう一度記録して読める"), Rig.GameMode->SaveToSlotIndex(0, Message) && Rig.GameMode->LoadFromSlotIndex(0, Message));
	Rig.Wait(1.5);
	TestFalse(TEXT("倒した記録を読んでも、出ない"), Rig.Alive());
	IFileManager::Get().Delete(*SlotPath, false, true, true);
	Rig.Close(*this);
	return true;
}

#endif
