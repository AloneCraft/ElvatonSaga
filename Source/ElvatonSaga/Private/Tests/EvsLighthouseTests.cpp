// オケアノスの灯台の出来事（DEC-431）と、第 1 章の魚屋の銅貨（DEC-437）の試験。手引き 44。
// 注意：まとめ読み込みで名前がぶつからないよう、補助の名前には Lht の頭を付ける。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "EvsChapters.h"
#include "EvsDungeonPlacement.h"
#include "EvsEvents.h"
#include "EvsGameFramework.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsUnitSubsystem.h"
#include "EvsWorldActors.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsLighthouseTest
{
	const EAutomationTestFlags LhtFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
	const TCHAR* const LhtDungeon = TEXT("okeanos_lighthouse");
	const FName LhtBoss = TEXT("boss_okeanos_lighthouse");
	const FName LhtBossFlag = TEXT("story.boss_okeanos_lighthouse");
	const FName LhtLitFlag = TEXT("story.folk_okeanos_light");
	const FName LhtThanksFlag = TEXT("story.folk_okeanos_thanks");
	const FName LhtBrazier = TEXT("okeanos_brazier");
	const FName LhtBrazierLit = TEXT("okeanos_brazier_lit");
	const FName LhtSailor = TEXT("okeanos_sailor");
	const FName LhtFire = TEXT("key_seinaru_tomoshibi");
	const FName LhtPearl = TEXT("key_fune_no_shinju");
	const FName LhtShield = TEXT("eq_mahou_tate");
	const FName LhtFishmonger = TEXT("ch01_fishmonger");

	bool LhtLoad(FAutomationTestBase& Test, FEvsMasterData& Data)
	{
		TArray<FString> Errors;
		const bool bLoaded = Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors);
		for (const FString& Error : Errors) { Test.AddError(Error); }
		for (const FEvsEventError& Error : Data.EventErrors) { Test.AddError(Error.ToString()); }
		return Test.TestTrue(TEXT("実際のデータを読める"), bLoaded);
	}

	const FEvsTalkerDef* LhtTalker(const FEvsMasterData& Data, FName Id)
	{
		return Data.Scenario.Talkers.FindByPredicate([Id](const FEvsTalkerDef& T) { return T.Id == Id; });
	}

	// 世界 W1 の灯台だけを置いた、小さな試験の世界。bDungeon が偽なら、ダンジョンも置かない。
	struct FLhtRig
	{
		FTestWorldWrapper Wrapper;
		UWorld* World = nullptr;
		AEvsGameMode* GameMode = nullptr;
		UEvsUnitSubsystem* Units = nullptr;
		UEvsProgressSubsystem* Progress = nullptr;
		UEvsInventorySubsystem* Inventory = nullptr;
		double Clock = 0.0;

		bool Open(FAutomationTestBase& Test, bool bDungeon)
		{
			FEvsWorldDoc Doc;
			TArray<FString> Errors;
			const FEvsWorldDungeon* Tower = nullptr;
			if (bDungeon)
			{
				if (!Test.TestTrue(TEXT("世界 W1 を読める"), EvsWorldDocIO::Load(FPaths::ProjectDir() / TEXT("WorldData/W1"), Doc, Errors)))
				{
					return false;
				}
				Tower = Doc.Dungeons.Dungeons.FindByPredicate([](const FEvsWorldDungeon& D) { return D.Key == LhtDungeon; });
				if (!Test.TestNotNull(TEXT("W1 に灯台がある"), Tower))
				{
					return false;
				}
			}
			if (!Test.TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)))
			{
				return false;
			}
			World = Wrapper.GetTestWorld();
			UGameInstance* Instance = World->GetGameInstance();
			const UEvsMasterDataSubsystem* Master = Instance->GetSubsystem<UEvsMasterDataSubsystem>();
			if (Tower && Master)
			{
				AEvsWorldInfo* Info = World->SpawnActor<AEvsWorldInfo>();
				if (Info)
				{
					Info->WorldId = Master->Get().Scenario.WorldId;
					FEvsTownAnchor Anchor;
					Anchor.TownId = TEXT("LHT-TOWN");
					Anchor.Name = TEXT("試験の町");
					Anchor.RadiusM = 40.0;
					Info->Towns.Add(Anchor);
					Info->StartTownId = Anchor.TownId;
					Info->Dungeons.Add(*Tower);
					Info->Dungeons[0].EnemyGroups.Reset();
				}
			}
			if (Test.TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithPair(Wrapper)))
			{
				GameMode = World->GetAuthGameMode<AEvsGameMode>();
				Units = World->GetSubsystem<UEvsUnitSubsystem>();
				Progress = Instance->GetSubsystem<UEvsProgressSubsystem>();
				Inventory = Instance->GetSubsystem<UEvsInventorySubsystem>();
				if (Test.TestTrue(TEXT("要る仕組みがそろう"), GameMode && Units && Progress && Inventory))
				{
					GameMode->ResetForNewGame();
					Clock = FPlatformTime::Seconds() + 10.0;
					return true;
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
		void Refresh()
		{
			GameMode->UpdateDungeonBosses();
			GameMode->UpdateTalkerPresence();
		}
		void SetChapter(FName Chapter, int32 Step)
		{
			Progress->ChapterId = Chapter;
			Progress->ChapterStep = Step;
			Refresh();
		}
		int32 Gold() const { return Inventory->GetState().Gold; }
		int32 Has(FName Item) const { return Inventory->GetCount(Item); }
		bool Present(FName Who) const
		{
			const AEvsTalker* Talker = GameMode->FindTalker(Who);
			return Talker && Talker->IsPresent();
		}
		// 最後まで話す。出た台詞の数を返す（話せなければ 0）。
		int32 TalkAll(FName Who)
		{
			FString Speaker, Line;
			if (!GameMode->Talk(Who, Speaker, Line))
			{
				return 0;
			}
			int32 Lines = 1;
			for (int32 Guard = 0; Guard < 60; ++Guard)
			{
				Clock += 10.0;
				const EvsTalkWindow::EStep Step = GameMode->AdvanceDialogue(Clock);
				Lines += Step == EvsTalkWindow::EStep::NextLine ? 1 : 0;
				if (Step == EvsTalkWindow::EStep::Closed)
				{
					Refresh();
					return Lines;
				}
			}
			return -1;
		}
		// 話しかけて、最初の台詞で窓を閉じる。
		void TalkAndLeave(FName Who)
		{
			FString Speaker, Line;
			GameMode->Talk(Who, Speaker, Line);
			GameMode->CloseDialogue();
			Refresh();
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
		bool KillBoss()
		{
			FEvsUnitDeath Death;
			Death.UnitId = GameMode->GetDungeonBossUnit(LhtBoss);
			if (Death.UnitId == 0)
			{
				return false;
			}
			Units->DespawnUnit(Death.UnitId);
			Units->OnUnitDied.Broadcast(Death);
			Refresh();
			return true;
		}
		bool Reload()
		{
			FString Message;
			const bool bOk = GameMode->SaveToSlotIndex(0, Message) && GameMode->LoadFromSlotIndex(0, Message);
			IFileManager::Get().Delete(*UEvsSaveSubsystem::GetSlotPath(UEvsSaveSubsystem::SlotName(0)), false, true, true);
			Refresh();
			return bOk;
		}
	};
}

// 置く場所：ボス・火皿・足す箱・世界の箱・仕掛けが重ならず、火皿は入口側の戸をふさがない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsLhtPlaceTest, "Evs.Game.Lighthouse.Place", EvsLighthouseTest::LhtFlags)
bool FEvsLhtPlaceTest::RunTest(const FString& Parameters)
{
	using namespace EvsLighthouseTest;
	FEvsMasterData Data;
	if (!LhtLoad(*this, Data))
	{
		return false;
	}
	const FEvsDungeonBossDef* Boss = Data.DungeonBosses.Bosses.FindByPredicate([](const FEvsDungeonBossDef& B) { return B.Dungeon == LhtDungeon; });
	TestTrue(TEXT("灯台のボスはシーサーペント。第 5 章から出て、品は落とさない"), Boss && Boss->Id == LhtBoss && Boss->Unit == TEXT("mon_boss_sea_serpent") && Boss->From == TEXT("chapter:ch05.1")
		&& Boss->Flag == LhtBossFlag && Boss->RewardItem.IsNone());
	const FEvsTalkerDef* Unlit = LhtTalker(Data, LhtBrazier);
	const FEvsTalkerDef* Lit = LhtTalker(Data, LhtBrazierLit);
	if (!TestTrue(TEXT("火皿が 2 つの姿で同じ場所にある"), Unlit && Lit && Unlit->Location == Lit->Location && Unlit->Spot == Lit->Spot && Unlit->Dungeon == LhtDungeon && Lit->Dungeon == LhtDungeon))
	{
		return false;
	}
	TestTrue(TEXT("火をともすと、入れ替わる"), Unlit->Until == LhtLitFlag.ToString() && Lit->From == LhtLitFlag.ToString() && Unlit->Look == TEXT("brazier") && Lit->Look == TEXT("brazierlit"));

	for (const TCHAR* WorldId : { TEXT("W1"), TEXT("W2") })
	{
		FEvsWorldDoc Doc;
		TArray<FString> Errors;
		if (!TestTrue(FString::Printf(TEXT("世界 %s を読める"), WorldId), EvsWorldDocIO::Load(FPaths::ProjectDir() / TEXT("WorldData") / WorldId, Doc, Errors)))
		{
			continue;
		}
		const FEvsWorldDungeon* Tower = Doc.Dungeons.Dungeons.FindByPredicate([](const FEvsWorldDungeon& D) { return D.Key == LhtDungeon; });
		FVector2D FarM;
		if (!TestTrue(FString::Printf(TEXT("%s：灯台に奥の部屋がある"), WorldId), Tower && EvsDungeonPlacement::TalkerSpot(Tower->Layout, TEXT("far"), FarM)))
		{
			continue;
		}
		TMap<FIntPoint, FString> Used;
		Used.Add(EvsDungeon::CellAtM(Tower->Layout, FarM), TEXT("ボス"));
		for (const FEvsWorldChest& Chest : Tower->Chests)
		{
			Used.Add(EvsDungeon::CellAtM(Tower->Layout, Chest.Center), Chest.Id);
		}
		for (const FEvsWorldGimmick& Gimmick : Tower->Gimmicks)
		{
			Used.Add(FIntPoint(Gimmick.Col, Gimmick.Row), Gimmick.Id);
		}
		for (const FEvsDungeonChestDef& Chest : Data.DungeonChests.Chests)
		{
			if (Chest.Dungeon == LhtDungeon)
			{
				Used.Add(EvsDungeon::CellAtM(Tower->Layout, FarM + Chest.Offset), Chest.Id.ToString());
			}
		}
		const FIntPoint Cell = EvsDungeon::CellAtM(Tower->Layout, FarM + Unlit->Location);
		const FString* Other = Used.Find(Cell);
		TestTrue(FString::Printf(TEXT("%s：火皿のマス（列 %d・行 %d）は部屋の床"), WorldId, Cell.X, Cell.Y), EvsDungeon::CellAt(Tower->Layout, Cell.X, Cell.Y) == EvsDungeon::Room);
		TestTrue(FString::Printf(TEXT("%s：火皿は %s と重ならない"), WorldId, Other ? **Other : TEXT("ほか")), Other == nullptr);
		for (const FEvsWorldGimmick& Gimmick : Tower->Gimmicks)
		{
			TestTrue(FString::Printf(TEXT("%s：火皿は %s の隣に無い"), WorldId, *Gimmick.Id), FMath::Abs(Gimmick.Col - Cell.X) + FMath::Abs(Gimmick.Row - Cell.Y) > 1);
		}
	}

	const FEvsTalkerDef* Sailor = LhtTalker(Data, LhtSailor);
	if (TestTrue(TEXT("船乗りは、火をともしたあと、オケアノスの桟橋のそばに立つ"), Sailor && Sailor->NearService == TEXT("town56_pier") && Sailor->From == LhtLitFlag.ToString() && Sailor->Until.IsEmpty()))
	{
		TestTrue(TEXT("施設の箱と重ならない（1.8m 以上）"), Sailor->Location.Size() >= 1.8);
		for (const FEvsTalkerDef& Folk : Data.Scenario.Talkers)
		{
			if (Folk.Id != LhtSailor && Folk.NearService == Sailor->NearService)
			{
				TestTrue(FString::Printf(TEXT("%s と 2m 以上離れている"), *Folk.Name), FVector2D::Distance(Sailor->Location, Folk.Location) >= 2.0);
			}
		}
	}
	return true;
}

// 出来事の通し：第 5 章 → ともしび → ボス → 火 → 霧が晴れる → お礼 → しんじゅ → せいなるふね。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsLhtFlowTest, "Evs.Game.Lighthouse.Flow", EvsLighthouseTest::LhtFlags)
bool FEvsLhtFlowTest::RunTest(const FString& Parameters)
{
	using namespace EvsLighthouseTest;
	FLhtRig Rig;
	if (!Rig.Open(*this, true))
	{
		return false;
	}
	AEvsChest* Fire = Rig.Chest(TEXT("dch_okeanos_light"));
	AEvsChest* Pearl = Rig.Chest(TEXT("dch_okeanos_pearl"));
	if (!TestTrue(TEXT("灯台に、足した 2 箱が出る"), Fire && Pearl))
	{
		Rig.Close(*this);
		return false;
	}
	FString Message;
	Rig.SetChapter(TEXT("ch04"), 1);
	TestTrue(TEXT("第 5 章より前は、ボスがいない"), Rig.GameMode->GetDungeonBossUnit(LhtBoss) == 0);
	TestTrue(TEXT("しんじゅの箱は閉じている"), Pearl->IsLocked() && !Pearl->Interact(nullptr, Message) && Rig.Has(LhtPearl) == 0);
	TestTrue(TEXT("火の無い火皿だけがある"), Rig.Present(LhtBrazier) && !Rig.Present(LhtBrazierLit));

	Rig.SetChapter(TEXT("ch05"), 0);
	TestTrue(TEXT("第 5 章から、シーサーペントがいる"), Rig.GameMode->GetDungeonBossUnit(LhtBoss) != 0);
	TestTrue(TEXT("せいなるともしびの箱は、ボスを倒さなくても開く"), !Fire->IsLocked() && Fire->Interact(nullptr, Message) && Rig.Has(LhtFire) == 1);
	TestEqual(TEXT("ボスがいる間は、火皿は一言だけ"), Rig.TalkAll(LhtBrazier), 1);
	TestTrue(TEXT("ボスがいる間は、ともしびを持っていても火をともせない"), Rig.Has(LhtFire) == 1 && !Rig.Progress->HasFlag(LhtLitFlag));

	TestTrue(TEXT("シーサーペントを倒す"), Rig.KillBoss() && Rig.Progress->HasFlag(LhtBossFlag));
	TestTrue(TEXT("しんじゅの箱が開き、1 つ手に入る"), !Pearl->IsLocked() && Pearl->Interact(nullptr, Message) && Rig.Has(LhtPearl) == 1);
	Rig.TalkAndLeave(LhtBrazier);
	TestTrue(TEXT("途中でやめると、ともしびは残り、火はともらない"), Rig.Has(LhtFire) == 1 && !Rig.Progress->HasFlag(LhtLitFlag));
	TestTrue(TEXT("倒した記録を読んでも、続きからともせる"), Rig.Reload() && Rig.GameMode->GetDungeonBossUnit(LhtBoss) == 0 && Rig.Has(LhtFire) == 1);
	TestTrue(TEXT("ともしびで火をともす"), Rig.TalkAll(LhtBrazier) > 1 && Rig.Progress->HasFlag(LhtLitFlag) && Rig.Has(LhtFire) == 0);
	TestTrue(TEXT("火皿が、燃える姿に替わる"), !Rig.Present(LhtBrazier) && Rig.Present(LhtBrazierLit));
	TestEqual(TEXT("燃える火皿は一言だけ"), Rig.TalkAll(LhtBrazierLit), 1);

	// お礼：まほうのたてと 10000 G。持てないときは渡さず、あとで受け取れる。もらえるのは 1 回だけ。
	const int32 GoldBefore = Rig.Gold();
	FEvsInventoryState Full = Rig.Inventory->GetState();
	Full.Items.Add(LhtShield, EvsInventory::MaxStack);
	Rig.Inventory->SetState(Full);
	Rig.TalkAll(LhtSailor);
	TestTrue(TEXT("たてを持てないときは、お金も渡さず、もらった印も立たない"), Rig.Gold() == GoldBefore && !Rig.Progress->HasFlag(LhtThanksFlag));
	Rig.Inventory->RemoveItem(LhtShield, EvsInventory::MaxStack);
	Rig.TalkAndLeave(LhtSailor);
	TestTrue(TEXT("途中でやめると、何ももらわない"), Rig.Gold() == GoldBefore && Rig.Has(LhtShield) == 0 && !Rig.Progress->HasFlag(LhtThanksFlag));
	Rig.TalkAll(LhtSailor);
	TestTrue(TEXT("最後まで聞くと、まほうのたて 1 つと 10000 G"), Rig.Gold() == GoldBefore + 10000 && Rig.Has(LhtShield) == 1 && Rig.Progress->HasFlag(LhtThanksFlag));
	TestTrue(TEXT("もう一度話しても増えない"), Rig.TalkAll(LhtSailor) == 1 && Rig.Gold() == GoldBefore + 10000 && Rig.Has(LhtShield) == 1);
	TestTrue(TEXT("記録して読む"), Rig.Reload());
	TestTrue(TEXT("読んだあとも、火はともったまま、ボスは出ず、箱は空"), Rig.Present(LhtBrazierLit) && !Rig.Present(LhtBrazier) && Rig.GameMode->GetDungeonBossUnit(LhtBoss) == 0 && Fire->IsEmpty() && Pearl->IsEmpty());
	Rig.TalkAll(LhtSailor);
	TestTrue(TEXT("読んだあとに話しても増えない"), Rig.Gold() == GoldBefore + 10000 && Rig.Has(LhtShield) == 1);

	// 船のもらい方の終わりまで。ドルフの神官が世界に置かれるまで、神官の台本は試験の中に持つ（手引き 22 の手順 4 と同じ命令）。
	FEvsEventDef Priest;
	TArray<FEvsEventError> Errors;
	EvsEvent::Parse(TEXT("{ \"id\": \"ev_dolf_priest\", \"start\": { \"by\": [\"talk\"], \"who\": \"a\" }, \"do\": [ { \"if\": \"item:key_fune_no_shinju\", \"then\": [")
		TEXT("{ \"say\": \"l1\", \"text\": \"船を授けよう\" }, { \"removeitem\": \"key_fune_no_shinju\" }, { \"additem\": \"key_seinaru_fune\" } ],")
		TEXT("\"else\": [ { \"say\": \"l2\", \"text\": \"珠を待っている\" } ] } ] }"), TEXT("ev_dolf_priest.event.json"), Priest, Errors);
	TestEqual(TEXT("神官の台本を読める"), Errors.Num(), 0);
	TestFalse(TEXT("しんじゅを渡す前は、船に乗れない"), EvsShip::CanBoard(Rig.Inventory->GetState(), Message));
	EvsEvent::FContext Context;
	UEvsInventorySubsystem* Bag = Rig.Inventory;
	Context.HasItem = [Bag](FName Item) { return Bag->GetCount(Item) > 0; };
	Context.AddItem = [Bag](FName Item, int32 Count) { Bag->AddItem(Item, Count); };
	Context.RemoveItem = [Bag](FName Item, int32 Count) { Bag->RemoveItem(Item, Count); };
	EvsEvent::FRunner Runner;
	FName Who;
	FString Text;
	Runner.Start(Priest, Context, Who, Text);
	Runner.Continue(Context, Who, Text);
	TestTrue(TEXT("灯台のしんじゅを渡すと、せいなるふねをもらい、船に乗れる"), Rig.Has(LhtPearl) == 0 && Rig.Has(EvsShip::ShipItem) == 1 && EvsShip::CanBoard(Rig.Inventory->GetState(), Message));

	Rig.GameMode->ResetForNewGame();
	Rig.Refresh();
	TestTrue(TEXT("はじめからにすると、火は消え、しんじゅの箱も閉じる"), Rig.Present(LhtBrazier) && !Rig.Present(LhtBrazierLit) && Pearl->IsLocked() && !Fire->IsEmpty());
	Rig.Close(*this);
	return true;
}

// 順番を変えても行き詰まらない：ともしびより先にボスを倒す。霧が晴れたことは、町の 3 人の台詞で分かる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsLhtOrderTest, "Evs.Game.Lighthouse.Order", EvsLighthouseTest::LhtFlags)
bool FEvsLhtOrderTest::RunTest(const FString& Parameters)
{
	using namespace EvsLighthouseTest;
	FLhtRig Rig;
	if (!Rig.Open(*this, true))
	{
		return false;
	}
	FString Speaker, Message;
	const FName Folks[] = { TEXT("folk_okeanos_1"), TEXT("folk_okeanos_2"), TEXT("folk_okeanos_3") };
	TArray<FString> Before;
	for (const FName Folk : Folks)
	{
		FString Line;
		Rig.GameMode->Talk(Folk, Speaker, Line);
		Before.Add(Line);
	}
	Rig.GameMode->CloseDialogue();

	Rig.SetChapter(TEXT("ch06"), 0);	// 第 5 章で来なくても、あとの章で行ける
	TestTrue(TEXT("先にボスを倒す"), Rig.KillBoss());
	TestTrue(TEXT("ともしびが無ければ、一言だけで、火はともらない"), Rig.TalkAll(LhtBrazier) == 1 && !Rig.Progress->HasFlag(LhtLitFlag));
	FString Plain;
	Rig.GameMode->Talk(Folks[0], Speaker, Plain);
	TestEqual(TEXT("ボスを倒しただけでは、町の台詞は変わらない"), Plain, Before[0]);
	Rig.GameMode->CloseDialogue();
	AEvsChest* Fire = Rig.Chest(TEXT("dch_okeanos_light"));
	TestTrue(TEXT("あとから箱を開けて、火をともせる"), Fire && Fire->Interact(nullptr, Message) && Rig.TalkAll(LhtBrazier) > 1 && Rig.Progress->HasFlag(LhtLitFlag));
	for (int32 Index = 0; Index < static_cast<int32>(UE_ARRAY_COUNT(Folks)); ++Index)
	{
		FString Line;
		TestTrue(FString::Printf(TEXT("%s の台詞が、霧の晴れた話に変わる"), *Folks[Index].ToString()), Rig.GameMode->Talk(Folks[Index], Speaker, Line) && Line != Before[Index]);
	}
	Rig.GameMode->CloseDialogue();
	TestEqual(TEXT("「うみのたま」は、もらえない"), Rig.Has(TEXT("key_umi_no_tama")), 0);
	Rig.Close(*this);
	return true;
}

// 魚屋の銅貨（DEC-437）：10 G が 1 回だけ。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsLhtFishCoinTest, "Evs.Game.Chapter.FishCoin", EvsLighthouseTest::LhtFlags)
bool FEvsLhtFishCoinTest::RunTest(const FString& Parameters)
{
	using namespace EvsLighthouseTest;
	FLhtRig Rig;
	if (!Rig.Open(*this, false))
	{
		return false;
	}
	const FName Paid = TEXT("story.ch01_fish");
	const int32 Start = Rig.Gold();
	Rig.TalkAndLeave(LhtFishmonger);
	TestTrue(TEXT("途中でやめると、お金も印も変わらない"), Rig.Gold() == Start && !Rig.Progress->HasFlag(Paid));
	Rig.TalkAll(LhtFishmonger);
	TestTrue(TEXT("最後まで聞くと 10 G 増え、印が立つ"), Rig.Gold() == Start + 10 && Rig.Progress->HasFlag(Paid));
	TestTrue(TEXT("章が進む前に話しても増えない"), Rig.TalkAll(LhtFishmonger) == 1 && Rig.Gold() == Start + 10);
	TestTrue(TEXT("記録して読む"), Rig.Reload());
	Rig.TalkAll(LhtFishmonger);
	TestEqual(TEXT("読んだあとに話しても増えない"), Rig.Gold(), Start + 10);
	Rig.SetChapter(TEXT("ch01"), 1);
	Rig.TalkAll(LhtFishmonger);
	TestEqual(TEXT("手順 2 に進んだあとも増えない"), Rig.Gold(), Start + 10);
	Rig.GameMode->ResetForNewGame();
	Rig.TalkAll(LhtFishmonger);
	TestEqual(TEXT("はじめからなら、また 1 回もらえる"), Rig.Gold(), Start + 10);
	Rig.Close(*this);
	return true;
}

#endif
