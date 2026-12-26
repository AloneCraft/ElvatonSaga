// 塞ぐ山と、石碑を調べてゼンが自分の「まもりふだ」で崩す流れ（DEC-406〜408・439）の試験。
// 石碑・台本・山の場所は、まだ世界に無いので、試験の中だけで足す。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HAL/FileManager.h"
#include "UObject/Package.h"
#include "Async/ParallelFor.h"
#include "EvsBattleSubsystem.h"
#include "EvsGameFramework.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsGroundSubsystem.h"
#include "EvsMountainBreak.h"
#include "EvsScreenFlowSubsystem.h"
#include "EvsStoryWorld.h"
#include "EvsTestTiming.h"
#include "EvsUnitSubsystem.h"
#include "EvsWorldActors.h"
#include "EvsWorldDoc.h"
#include "EvsWorldGen.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsMtn
{
	const EAutomationTestFlags Flags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
	const FName Stone(TEXT("mtn_stone"));
	const FName Charm(TEXT("key_mamorifuda"));	// 主人公の札。山崩しでは減らない
	constexpr int32 Zen = 7;
	const FName Broken(TEXT("story.mtn_broken"));
	const FVector2D StoneM(3000.0, 0.0);		// 場面のデータの敵から遠い所
	const FVector2D InsideCm(301500.0, 0.0);	// 山の中
	const TCHAR* const Clue = TEXT("石碑の手掛かり");
	const TCHAR* const TalkJson = TEXT(R"json({ "id": "ev_mtn_talk", "start": { "by": ["talk"], "who": "mtn_stone" },
  "do": [ { "say": "l1", "text": "石碑の手掛かり" } ] })json");
	const TCHAR* const StoneJson = TEXT(R"json({ "id": "ev_mtn_use", "start": { "by": ["use"], "who": "mtn_stone" },
  "do": [ { "playCinematic": "LS_Mtn_None" }, { "flag": "story.mtn_broken" } ] })json");

	FEvsFootingPoint Point(double X, double Y)
	{
		FEvsFootingPoint P;
		P.X = X;
		P.Y = Y;
		return P;
	}

	TArray<FEvsChapterLineDef> One(const TCHAR* Who, const TCHAR* Text)
	{
		FEvsChapterLineDef Line;
		Line.Who = Who;
		Line.Text = Text;
		return { Line };
	}

	// 石碑の 5m 先から 20m 四方の山。試験の世界の ID は minimal。
	FEvsMountainBreakDef Def()
	{
		FEvsMountainBreakDef D;
		D.Id = TEXT("mtn");
		D.World = TEXT("minimal");
		D.Talker = Stone;
		D.From = TEXT("chapter:ch05.1");
		D.NeedFlags = { TEXT("story.mtn_down_1"), TEXT("story.mtn_down_2"), TEXT("story.mtn_down_3") };
		D.Person = Zen;
		D.AskText = TEXT("くずしますか？");
		D.Flag = Broken;
		D.Polygon = { Point(3005.0, -10.0), Point(3025.0, -10.0), Point(3025.0, 10.0), Point(3005.0, 10.0) };
		D.AbsentScene = One(TEXT("hero"), TEXT("崩す人が動けない"));
		D.NeedScene = One(TEXT("ゼン"), TEXT("まだ人がいる"));
		D.Scene = One(TEXT("ゼン"), TEXT("割れたあとの台詞"));
		return D;
	}

	FEvsMountainBreakFile FileOf(const FEvsMountainBreakDef& D)
	{
		FEvsMountainBreakFile File;
		File.Breaks = { D };
		return File;
	}

	bool ParseStone(FAutomationTestBase& Test, FEvsEventDef& Out)
	{
		TArray<FEvsEventError> Errors;
		const bool bOk = EvsEvent::Parse(StoneJson, TEXT("ev_mtn_use.event.json"), Out, Errors) && Errors.Num() == 0;
		return Test.TestTrue(TEXT("石碑の台本を読める"), bOk);
	}

	bool ParseClue(FAutomationTestBase& Test, FEvsEventDef& Out)
	{
		TArray<FEvsEventError> Errors;
		const bool bOk = EvsEvent::Parse(TalkJson, TEXT("ev_mtn_talk.event.json"), Out, Errors) && Errors.Num() == 0;
		return Test.TestTrue(TEXT("石碑の手掛かりの台本を読める"), bOk);
	}

	struct FRig
	{
		FTestWorldWrapper Wrapper;
		UWorld* World = nullptr;
		AEvsGameMode* GameMode = nullptr;
		UEvsUnitSubsystem* Units = nullptr;
		UEvsBattleSubsystem* Battle = nullptr;
		UEvsScreenFlowSubsystem* Flow = nullptr;
		UEvsGroundSubsystem* Ground = nullptr;
		UEvsMasterDataSubsystem* Master = nullptr;
		UEvsInventorySubsystem* Inventory = nullptr;
		UEvsPartySubsystem* Party = nullptr;
		UEvsProgressSubsystem* Progress = nullptr;
		UEvsNoticeSubsystem* Notice = nullptr;
		FString Message;

		bool Open(FAutomationTestBase& Test)
		{
			if (Test.TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)))
			{
				World = Wrapper.GetTestWorld();
				UGameInstance* Instance = World->GetGameInstance();
				Master = Instance ? Instance->GetSubsystem<UEvsMasterDataSubsystem>() : nullptr;
				FEvsEventDef Event;
				FEvsEventDef Talk;
				if (Test.TestNotNull(TEXT("マスターデータ"), Master) && ParseStone(Test, Event) && ParseClue(Test, Talk))
				{
					// 人と山は、場面を組み立てる時（ゲームの開始）に出るので、その前に差し替える。
					FEvsMasterData& Data = const_cast<FEvsMasterData&>(Master->Get());
					FEvsTalkerDef Talker;
					Talker.Id = Stone;
					Talker.Name = TEXT("星の石碑");
					Talker.Location = StoneM;
					Data.Scenario.Talkers.Add(Talker);
					Data.Events.Add(Event);
					Data.Events.Add(Talk);
					Master->SetMountainBreaks(FileOf(Def()));
					if (Test.TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithPair(Wrapper)))
					{
						GameMode = World->GetAuthGameMode<AEvsGameMode>();
						Units = World->GetSubsystem<UEvsUnitSubsystem>();
						Battle = World->GetSubsystem<UEvsBattleSubsystem>();
						Flow = World->GetSubsystem<UEvsScreenFlowSubsystem>();
						Ground = World->GetSubsystem<UEvsGroundSubsystem>();
						Inventory = Instance->GetSubsystem<UEvsInventorySubsystem>();
						Party = Instance->GetSubsystem<UEvsPartySubsystem>();
						Progress = Instance->GetSubsystem<UEvsProgressSubsystem>();
						Notice = Instance->GetSubsystem<UEvsNoticeSubsystem>();
						if (Test.TestTrue(TEXT("仕組みがそろう"), GameMode && Units && Battle && Flow && Ground && Inventory && Party && Progress && Notice))
						{
							Ready();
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
		void SetCharms(int32 Count)
		{
			FEvsInventoryState Bag;
			if (Count > 0)
			{
				Bag.Items.Add(Charm, Count);
			}
			Inventory->SetState(Bag);
		}
		int32 Charms() const { return Inventory->GetCount(Charm); }
		void PutLeader(const FVector2D& AtM) { Units->SetLeaderLocation(FVector(AtM.X * 100.0, AtM.Y * 100.0, Units->GetLeaderLocation().Z)); }
		// 崩せる形：第 5 章、3 人とも下りた、ゼンが同行中、石碑のそば。主人公の札は 1 枚。
		void Ready()
		{
			Progress->SetFlags(Def().NeedFlags);
			Progress->ChapterId = TEXT("ch05");
			Progress->ChapterStep = 0;
			SetCharms(1);
			GameMode->AddPeopleToRoster({ Zen });
			Party->SetMemberState(Zen, EEvsMemberState::Active);
			PutLeader(StoneM + FVector2D(0.0, 2.0));
			GameMode->UpdateTalkerPresence();
		}
		// 石碑を調べる。
		bool Examine()
		{
			FString Speaker;
			return GameMode->Talk(Stone, Speaker, Message);
		}
		bool Asking() const { return Flow->GetState().Screen == EEvsScreen::GuildMenu && Flow->GetState().GuildPane == EEvsGuildPane::MountainAsk; }
		bool Answer(int32 Row)
		{
			Flow->SetGuildCursor(Row);
			return GameMode->ConfirmGuildMenu(Message);
		}
		// 石碑を調べて「はい」を選ぶ。
		bool BreakIt() { return Examine() && Asking() && Answer(EvsScreenFlow::MountainYesRow); }
		// 持ち物の画面で、主人公の札を選んで使う。
		bool UseCharm()
		{
			const TArray<const FEvsItemDef*> Owned = EvsInventoryView::Owned(Inventory->GetState(), Master->Get().Items);
			const int32 Index = Owned.IndexOfByPredicate([](const FEvsItemDef* Item) { return Item->Id == Charm; });
			Party->SetItemCursor(Index, Owned.Num());
			Message.Reset();
			return Index != INDEX_NONE && GameMode->UseSelectedItem(Message);
		}
		bool Closed() const { return Ground->IsMountainBlockedAt(InsideCm.X, InsideCm.Y); }
		bool Shows(const FString& Text) const
		{
			return GameMode->IsDialogueOpen() && GameMode->GetDialogueHistory().Num() > 0 && GameMode->GetDialogueHistory().Last().Text == Text;
		}
		// 目の前に動かない敵を出して、戦闘にする。
		bool StartBattle()
		{
			FEvsUnitSpawnParams Params;
			Params.Team = EEvsTeam::Enemy;
			Master->Get().FindUnitType(TEXT("enemy_grunt"), &Params.TypeIndex);
			Params.Location = Units->GetLeaderLocation() + FVector(0.0, 200.0, 0.0);
			Params.MaxHp = 1000000.f;
			Params.Attack = 0.f;
			Params.SpeedCm = 0.f;
			Units->SpawnUnit(Params);
			for (int32 Frame = 0; Frame < 60 && !Battle->IsInBattle(); ++Frame)
			{
				Wrapper.TickTestWorld(EvsTestTiming::FrameSec);
			}
			return Battle->IsInBattle();
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMtnValidateTest, "Evs.Game.MountainBreak.Validate", EvsMtn::Flags)
bool FEvsMtnValidateTest::RunTest(const FString& Parameters)
{
	using namespace EvsMtn;
	FEvsPersonDef Breaker;
	Breaker.PersonId = Zen;
	FEvsPersonDef Hero;
	Hero.PersonId = 1;
	Hero.Protagonist = true;
	const TArray<FEvsPersonDef> People = { Hero, Breaker };
	auto Count = [&People](const FEvsMountainBreakFile& File)
	{
		TArray<FString> Errors;
		EvsMountainBreak::Validate(File, People, Errors);
		return Errors.Num();
	};
	TestEqual(TEXT("正しい行は通る"), Count(FileOf(Def())), 0);
	FEvsMountainBreakDef NoPlace = Def();
	NoPlace.Talker = NAME_None;
	NoPlace.Polygon.Reset();
	NoPlace.From.Reset();
	TestEqual(TEXT("場所と時期の無い行も通る"), Count(FileOf(NoPlace)), 0);
	TestFalse(TEXT("場所の無い行は、場所が無いと答える"), NoPlace.HasPlace());
	FEvsMountainBreakFile Twice = FileOf(Def());
	Twice.Breaks.Add(Def());
	TestEqual(TEXT("同じ id は断る"), Count(Twice), 1);
	auto Bad = [&](const TCHAR* What, TFunctionRef<void(FEvsMountainBreakDef&)> Break)
	{
		FEvsMountainBreakDef D = Def();
		Break(D);
		TestEqual(FString::Printf(TEXT("断る：%s"), What), Count(FileOf(D)), 1);
	};
	Bad(TEXT("id が空"), [](FEvsMountainBreakDef& D) { D.Id = NAME_None; });
	Bad(TEXT("world が空"), [](FEvsMountainBreakDef& D) { D.World.Reset(); });
	Bad(TEXT("askText が空"), [](FEvsMountainBreakDef& D) { D.AskText.Reset(); });
	Bad(TEXT("flag が空"), [](FEvsMountainBreakDef& D) { D.Flag = NAME_None; });
	Bad(TEXT("flag の形"), [](FEvsMountainBreakDef& D) { D.Flag = TEXT("broken"); });
	Bad(TEXT("needFlags の形"), [](FEvsMountainBreakDef& D) { D.NeedFlags.Add(TEXT("down")); });
	Bad(TEXT("flag が needFlags にもある"), [](FEvsMountainBreakDef& D) { D.NeedFlags.Add(D.Flag); });
	Bad(TEXT("知らない人"), [](FEvsMountainBreakDef& D) { D.Person = 99999; });
	Bad(TEXT("主人公"), [](FEvsMountainBreakDef& D) { D.Person = 1; });
	Bad(TEXT("時期の形"), [](FEvsMountainBreakDef& D) { D.From = TEXT("ch05"); });
	Bad(TEXT("石碑だけある"), [](FEvsMountainBreakDef& D) { D.Polygon.Reset(); });
	Bad(TEXT("範囲だけある"), [](FEvsMountainBreakDef& D) { D.Talker = NAME_None; });
	Bad(TEXT("点が 2 つ"), [](FEvsMountainBreakDef& D) { D.Polygon.SetNum(2); });
	Bad(TEXT("動けない時の台詞が無い"), [](FEvsMountainBreakDef& D) { D.AbsentScene.Reset(); });
	Bad(TEXT("人が残っている時の台詞が無い"), [](FEvsMountainBreakDef& D) { D.NeedScene.Reset(); });
	Bad(TEXT("断る台詞の本文が空"), [](FEvsMountainBreakDef& D) { D.NeedScene[0].Text.Reset(); });
	Bad(TEXT("台詞が空"), [](FEvsMountainBreakDef& D) { D.Scene[0].Text.Reset(); });
	Bad(TEXT("台詞にカメラ"), [](FEvsMountainBreakDef& D) { D.Scene[0].Camera = TEXT("hero"); });
	Bad(TEXT("台詞に光る線"), [](FEvsMountainBreakDef& D) { D.Scene[0].Mark = TEXT("on"); });

	// 指す先：石碑・台本・章・印。
	FEvsTalkerDef Talker;
	Talker.Id = Stone;
	FEvsEventDef Event;
	if (!ParseStone(*this, Event))
	{
		return false;
	}
	FEvsEventCommand Down;
	Down.Kind = EEvsEventCommand::Flag;
	FEvsEventDef DownEvent;
	DownEvent.Id = TEXT("ev_mtn_down");
	for (const FName Flag : Def().NeedFlags)
	{
		Down.Name = Flag;
		DownEvent.Do.Add(Down);
	}
	FEvsChapterFile Chapters;
	Chapters.Chapters.SetNum(1);
	Chapters.Chapters[0].Id = TEXT("ch05");
	Chapters.Chapters[0].Steps.SetNum(2);
	auto Links = [&](const FEvsMountainBreakDef& D, const TArray<FEvsTalkerDef>& Talkers, const TArray<FEvsEventDef>& Events)
	{
		TArray<FString> Errors;
		EvsMountainBreak::ValidateLinks(FileOf(D), Talkers, Events, Chapters, Errors);
		return Errors.Num();
	};
	TestEqual(TEXT("指す先がそろえば通る"), Links(Def(), { Talker }, { Event, DownEvent }), 0);
	TestEqual(TEXT("石碑が話せる人にいない"), Links(Def(), {}, { Event, DownEvent }), 1);
	TestEqual(TEXT("台本が無ければ、きっかけと崩した印の 2 つ"), Links(Def(), { Talker }, { DownEvent }), 2);
	TestEqual(TEXT("下ろした印を立てる台本が無い"), Links(Def(), { Talker }, { Event }), 3);
	FEvsMountainBreakDef Late = Def();
	Late.From = TEXT("chapter:ch99.1");
	TestEqual(TEXT("時期の章が無い"), Links(Late, { Talker }, { Event, DownEvent }), 1);
	TestEqual(TEXT("場所の無い行は、指す先を見ない"), Links(NoPlace, {}, {}), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMtnDataTest, "Evs.Game.MountainBreak.Data", EvsMtn::Flags)
bool FEvsMtnDataTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	TArray<FString> Errors;
	if (!TestTrue(TEXT("実データを読める"), Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors)))
	{
		return false;
	}
	const FEvsMountainBreakDef* Dolf = EvsMountainBreak::Find(Data.MountainBreaks, TEXT("dolf"));
	if (TestNotNull(TEXT("ドルフの山がある"), Dolf))
	{
		const FEvsPersonDef* Breaker = Data.People.FindByPredicate([Dolf](const FEvsPersonDef& P) { return P.PersonId == Dolf->Person; });
		TestTrue(TEXT("先に下ろすのは 3 人、崩すのはゼン"), Dolf->NeedFlags.Num() == 3 && Breaker && Breaker->Name == TEXT("ゼン"));
		TestTrue(TEXT("割れたあと、ゼンが話す"), Dolf->Scene.ContainsByPredicate([](const FEvsChapterLineDef& Line) { return Line.Who == TEXT("ゼン"); }));
		TestTrue(TEXT("第 8 章を終えてから（DEC-491）"), Dolf->From == TEXT("chapter:ch08.4"));
		// 場所ができて石碑の台本を入れた時に、主人公の札を減らす命令を書かないため。
		const FEvsEventDef* Script = EvsEvent::FindFor(Data.Events, Dolf->Talker, EvsMountainBreak::UseTrigger);
		TestFalse(TEXT("石碑の台本は、持ち物を減らさない"), Script && Script->Do.ContainsByPredicate([](const FEvsEventCommand& C) { return C.Kind == EEvsEventCommand::RemoveItem; }));
	}
	TestFalse(TEXT("塞ぐ山の表に、指す先の誤りは無い"), Data.EventErrors.ContainsByPredicate([](const FEvsEventError& E) { return E.File.Contains(TEXT("mountain_breaks")); }));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMtnGroundTest, "Evs.Game.MountainBreak.Ground", EvsMtn::Flags)
bool FEvsMtnGroundTest::RunTest(const FString& Parameters)
{
	UEvsGroundSubsystem* Ground = NewObject<UEvsGroundSubsystem>(GetTransientPackage());
	TestFalse(TEXT("山の無い世界では、通れない所の決まりは無いまま"), Ground->HasWaterRule());
	TestFalse(TEXT("登録に無い山は崩せない"), Ground->SetMountainBroken(TEXT("m"), true));
	// 20m 四方の山（0〜20m）。位置は cm。
	FEvsMountainRegion Region;
	Region.Id = TEXT("m");
	Region.PolygonM = { FVector2D(0.0, 0.0), FVector2D(20.0, 0.0), FVector2D(20.0, 20.0), FVector2D(0.0, 20.0) };
	Ground->SetMountainRegions({ Region });
	TestTrue(TEXT("閉じた山があれば、決まりが効く"), Ground->HasWaterRule());
	TestTrue(TEXT("山の中は通れない"), Ground->IsMountainBlockedAt(1000.0, 1000.0) && Ground->IsBlockedAt(1000.0, 1000.0));
	TestFalse(TEXT("山は水ではない"), Ground->IsDeepWaterAt(1000.0, 1000.0));
	TestFalse(TEXT("山の外は通れる"), Ground->IsBlockedAt(-100.0, 1000.0));

	const FVector2D West(-50.0, 1000.0);
	const FVector2D In(100.0, 1000.0);
	TestTrue(TEXT("山へ歩くと、手前で止まる"), Ground->ClampMoveOutOfWater(West, In).Equals(West, 0.01));
	TestTrue(TEXT("斜めに当たると、辺に沿って動く"), Ground->ClampMoveOutOfWater(West, FVector2D(50.0, 1080.0)).Equals(FVector2D(-50.0, 1080.0), 0.01));
	const FVector2D CornerFrom(-50.0, 80.0);
	const FVector2D CornerTo(80.0, -50.0);
	TestTrue(TEXT("角を越える動きは、山へ入る動き"), Ground->EntersMountain(CornerFrom, CornerTo) && !Ground->IsBlockedAt(CornerTo.X, CornerTo.Y));
	const FVector2D Turned = Ground->ClampMoveOutOfWater(CornerFrom, CornerTo);
	TestTrue(TEXT("1 回の動きで角を越えない"), !Turned.Equals(CornerTo, 0.01) && !Ground->IsBlockedAt(Turned.X, Turned.Y));
	TestTrue(TEXT("仲間は、山ごしの道を選ばない"), Ground->IsBarrierObstructing(FVector2D(-500.0, 1000.0), FVector2D(2500.0, 1000.0)));
	TestTrue(TEXT("中にいる人は、外へ出られる"), Ground->ClampMoveOutOfWater(In, West).Equals(West, 0.01));

	// 倒木のそば・戻った水の中に立つ人も、山へは入れない（山でない向きへは動ける）。
	Ground->SetBarrierSegments({ FVector2D(-1.2, 5.0), FVector2D(-1.2, 15.0) });
	TestTrue(TEXT("倒木のそばにいる"), Ground->IsNearBarrier(West.X, West.Y));
	TestTrue(TEXT("倒木のそばから山へ入れない"), Ground->ClampMoveOutOfWater(West, In).Equals(West, 0.01));
	TestTrue(TEXT("倒木のそばから離れられる"), Ground->ClampMoveOutOfWater(West, FVector2D(-50.0, 1100.0)).Equals(FVector2D(-50.0, 1100.0), 0.01));
	Ground->SetBarrierSegments({});
	FEvsStoryRiver River;
	River.RiverId = TEXT("r");
	River.PointsM = { FVector2D(-2.0, -50.0), FVector2D(-2.0, 50.0) };
	River.HalfWidthM = 1.9;
	Ground->SetStoryGeometry({ River }, {});
	Ground->SetRiverRefilled(TEXT("r"), true);
	TestTrue(TEXT("水の中にいる"), Ground->IsDeepWaterAt(West.X, West.Y));
	TestTrue(TEXT("水ぎわから山へ入れない"), Ground->ClampMoveOutOfWater(West, In).Equals(West, 0.01));
	Ground->SetStoryGeometry({}, {});

	TestTrue(TEXT("崩せる"), Ground->SetMountainBroken(TEXT("m"), true) && Ground->IsMountainBroken(TEXT("m")));
	TestTrue(TEXT("崩すと通れる"), Ground->ClampMoveOutOfWater(West, In).Equals(In, 0.01) && !Ground->IsBlockedAt(In.X, In.Y));
	TestFalse(TEXT("崩した山は、道選びのじゃまをしない"), Ground->IsBarrierObstructing(FVector2D(-500.0, 1000.0), FVector2D(2500.0, 1000.0)));
	TestFalse(TEXT("崩した山だけなら、決まりは無い"), Ground->HasWaterRule());
	Ground->SetMountainRegions({ Region });
	TestTrue(TEXT("登録し直しても、崩れたまま"), Ground->IsMountainBroken(TEXT("m")));
	Ground->SetMountainRegions({});
	Ground->SetMountainRegions({ Region });
	TestTrue(TEXT("登録から消えた山の印は消える"), Ground->IsMountainBlockedAt(In.X, In.Y));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMtnSwapTest, "Evs.Game.MountainBreak.Swap", EvsMtn::Flags)
bool FEvsMtnSwapTest::RunTest(const FString& Parameters)
{
	using namespace EvsMtn;
	FRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	TestTrue(TEXT("部品が無くても、山は閉じている"), Rig.Closed());
	TestFalse(TEXT("登録に無い山は切り替えない"), EvsStoryWorld::SetMountainBroken(Rig.World, TEXT("none"), true));
	TArray<AEvsGeneratedActor*> Before;
	TArray<AEvsGeneratedActor*> After;
	for (int32 Index = 0; Index < 4; ++Index)
	{
		AEvsGeneratedActor* Part = Rig.World->SpawnActor<AEvsGeneratedActor>();
		if (TestNotNull(TEXT("部品を置ける"), Part))
		{
			Part->SemanticId = Index < 2 ? TEXT("mtn/mountain_before") : TEXT("mtn/mountain_after");
			(Index < 2 ? Before : After).Add(Part);
		}
	}
	auto Shown = [](const TArray<AEvsGeneratedActor*>& Parts, bool bShown)
	{
		return Parts.Num() == 2 && !Parts.ContainsByPredicate([bShown](const AEvsGeneratedActor* Part) { return Part->IsHidden() == bShown || Part->GetActorEnableCollision() != bShown; });
	};
	TestTrue(TEXT("閉じた形にできる"), EvsStoryWorld::SetMountainBroken(Rig.World, TEXT("mtn"), false));
	TestTrue(TEXT("閉じている間は、前の部品だけが出る"), Shown(Before, true) && Shown(After, false));
	Rig.Progress->SetFlag(Broken);
	Rig.GameMode->UpdateTalkerPresence();
	TestTrue(TEXT("印が立つと、後の部品だけが出て、山が開く"), Shown(Before, false) && Shown(After, true) && !Rig.Closed());
	FString Reason;
	TestTrue(TEXT("開いた山の上には降りられる"), Rig.GameMode->IsLandingFree(InsideCm * 0.01, &Reason) || !Reason.Contains(TEXT("山")));
	Rig.GameMode->ResetForNewGame();
	Rig.GameMode->UpdateTalkerPresence();
	TestTrue(TEXT("はじめからで、元へ戻る"), Shown(Before, true) && Shown(After, false) && Rig.Closed());
	TestTrue(TEXT("閉じた山の上には降りられない"), !Rig.GameMode->IsLandingFree(InsideCm * 0.01, &Reason) && Reason == TEXT("崩れていない山"));

	// 章の手順には書けない（決める所を 1 つに保つ）。
	FEvsChapterFile File;
	File.Chapters.SetNum(1);
	FEvsChapterDef& Chapter = File.Chapters[0];
	Chapter.Id = TEXT("c");
	Chapter.Title = TEXT("章");
	Chapter.Steps.SetNum(1);
	Chapter.Steps[0].Goal = TEXT("目的");
	Chapter.Steps[0].Flags = { TEXT("story.x") };
	TArray<FString> Errors;
	TestTrue(TEXT("世界の変化の無い章は通る"), EvsChapter::Validate(File, {}, Errors));
	Chapter.Steps[0].WorldChanges = { TEXT("mountainBreak:mtn") };
	TestTrue(TEXT("章の手順に mountainBreak は書けない"), !EvsChapter::Validate(File, {}, Errors) && Errors.Num() == 1 && Errors[0].Contains(TEXT("mountain_breaks.json")));
	Rig.Close(*this);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMtnTriggerTest, "Evs.Game.MountainBreak.Trigger", EvsMtn::Flags)
bool FEvsMtnTriggerTest::RunTest(const FString& Parameters)
{
	using namespace EvsMtn;
	FEvsEventDef Event;
	if (!ParseStone(*this, Event))
	{
		return false;
	}
	EvsEvent::FKnown Known;
	Known.Talkers.Add(Stone);
	Known.Items.Add(Charm);
	auto Check = [&Known](const TArray<FEvsEventDef>& Events)
	{
		TArray<FEvsEventError> Errors;
		EvsEvent::Validate(Events, Known, Errors);
		return Errors;
	};
	TestEqual(TEXT("品を使う台本は、台詞が無くても通る"), Check({ Event }).Num(), 0);
	FEvsEventDef Back;
	TArray<FEvsEventError> Errors;
	TestTrue(TEXT("書き直しても同じ"), EvsEvent::Parse(EvsEvent::ToJson(Event), TEXT("ev_mtn_use.event.json"), Back, Errors)
		&& EvsEvent::ToJson(Back) == EvsEvent::ToJson(Event) && Back.By.Num() == 1 && Back.By[0] == EvsMountainBreak::UseTrigger);
	for (const TCHAR* By : { TEXT("talk"), TEXT("bump") })
	{
		FEvsEventDef Talk = Event;
		Talk.By = { FName(By) };
		TestTrue(FString::Printf(TEXT("台詞の無い %s の台本は、今までどおり誤り"), By), Check({ Talk }).ContainsByPredicate([](const FEvsEventError& E) { return E.Message.Contains(TEXT("台詞")); }));
	}
	FEvsEventDef Second = Event;
	Second.Id = TEXT("ev_mtn_use2");
	TestTrue(TEXT("同じ相手に、品を使う台本は 1 本だけ"), Check({ Event, Second }).ContainsByPredicate([](const FEvsEventError& E) { return E.Message.Contains(TEXT("二つあります")); }));
	FEvsEventDef Unknown;
	Errors.Reset();
	const FString UnknownJson = FString(StoneJson).Replace(TEXT("[\"use\"]"), TEXT("[\"touch\"]"));
	EvsEvent::Parse(UnknownJson, TEXT("ev_mtn_use.event.json"), Unknown, Errors);
	TestTrue(TEXT("知らないきっかけは、今までどおり誤り"), Errors.ContainsByPredicate([](const FEvsEventError& E) { return E.Message.Contains(TEXT("touch")); }));

	FRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	FString Speaker;
	FString Line;
	// 崩せる形のまま、話すより先に確かめる（一度話した相手とは、離れるまで、もともとぶつかっても始まらない）。
	const FVector Feet(StoneM.X * 100.0 - 60.0, StoneM.Y * 100.0, 0.0);
	TestTrue(TEXT("ぶつかっても、聞かれず、台詞も出ない"), !Rig.GameMode->UpdateDialogue(Feet, FVector2D(1.0, 0.0)) && !Rig.Asking() && !Rig.GameMode->IsDialogueOpen());
	Rig.Progress->ChapterId = TEXT("ch04");
	TestTrue(TEXT("第 5 章より前に調べると、手掛かりの台本だけが出る"), Rig.GameMode->Talk(Stone, Speaker, Line) && Line == Clue && !Rig.Asking());
	Rig.GameMode->CloseDialogue();
	TestTrue(TEXT("印は立たない"), !Rig.Progress->HasFlag(Broken));
	Rig.Close(*this);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMtnUseTest, "Evs.Game.MountainBreak.Use", EvsMtn::Flags)
bool FEvsMtnUseTest::RunTest(const FString& Parameters)
{
	using namespace EvsMtn;
	FRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	// 選びの画面の決まり：遊んでいる時だけ開け、2 行を回る。
	FEvsScreenFlowState State;
	TestFalse(TEXT("題名の画面では開けない"), EvsScreenFlow::OpenMountainAsk(State));
	State.Screen = EEvsScreen::Playing;
	TestTrue(TEXT("開くと 2 行で、「はい」を選んでいる"), EvsScreenFlow::OpenMountainAsk(State) && State.GuildPane == EEvsGuildPane::MountainAsk
		&& EvsScreenFlow::GuildRowCount(State) == 2 && State.GuildCursor == EvsScreenFlow::MountainYesRow);

	Rig.SetCharms(0);	// 主人公が札を使い切っていても崩せる（行き止まりにならない）
	TestTrue(TEXT("崩す前は閉じている"), Rig.Closed());
	TestTrue(TEXT("石碑を調べると、聞かれる"), Rig.Examine() && Rig.Asking() && Rig.GameMode->GetMountainAskText() == Def().AskText);
	TestTrue(TEXT("「いいえ」で遊びに戻り、何も変わらない"), Rig.Answer(1) && Rig.Flow->GetState().Screen == EEvsScreen::Playing && Rig.Message.IsEmpty()
		&& Rig.GameMode->GetMountainAskText().IsEmpty() && !Rig.GameMode->IsDialogueOpen() && Rig.Closed() && !Rig.Progress->HasFlag(Broken));
	TestTrue(TEXT("もう一度調べ、窓を閉じても、何も変わらない"), Rig.Examine() && Rig.Asking() && Rig.Flow->CloseGuildMenu() && !Rig.Progress->HasFlag(Broken));

	TestTrue(TEXT("また調べて「はい」を選べる"), Rig.BreakIt());
	TestTrue(TEXT("遊びに戻り、印が立つ。よけいな文は出さない"), Rig.Flow->GetState().Screen == EEvsScreen::Playing && Rig.Progress->HasFlag(Broken) && Rig.Message.IsEmpty());
	Rig.GameMode->UpdateTalkerPresence();
	TestFalse(TEXT("山が開く"), Rig.Closed());
	TestTrue(TEXT("割れたあとの台詞が出る"), Rig.Shows(Def().Scene[0].Text));
	TArray<FString> Lines;
	Rig.Notice->GetRecent(50, Lines);
	TestFalse(TEXT("「中身は未作成」のお知らせは出ない"), Lines.ContainsByPredicate([](const FString& L) { return L.Contains(TEXT("未作成")); }));

	Rig.GameMode->CloseDialogue();
	Rig.GameMode->UpdateTalkerPresence();
	TestFalse(TEXT("台詞は 1 度だけ"), Rig.GameMode->IsDialogueOpen());
	TestTrue(TEXT("2 度目は聞かれず、手掛かりの台本が出る"), Rig.Examine() && !Rig.Asking() && Rig.Message == Clue);
	Rig.Close(*this);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMtnRefuseTest, "Evs.Game.MountainBreak.Refuse", EvsMtn::Flags)
bool FEvsMtnRefuseTest::RunTest(const FString& Parameters)
{
	using namespace EvsMtn;
	FRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	// 調べても聞かれず、代わりの文が出る。
	auto Refused = [&](const TCHAR* Why, const FString& Text)
	{
		const bool bTalked = Rig.Examine();
		TestTrue(FString::Printf(TEXT("%s：聞かれずに、文が出る（%s）"), Why, *Rig.Message), bTalked && !Rig.Asking() && Rig.Message == Text);
		TestTrue(FString::Printf(TEXT("%s：札も印も変わらない"), Why), Rig.Charms() == 1 && !Rig.Progress->HasFlag(Broken) && Rig.Closed());
		Rig.GameMode->CloseDialogue();
	};
	Rig.Progress->SetFlags({ TEXT("story.mtn_down_1"), TEXT("story.mtn_down_3") });
	Refused(TEXT("2 人だけ下りた"), Def().NeedScene[0].Text);

	Rig.Ready();
	TestTrue(TEXT("ゼンを戦闘不能にする"), Rig.Party->SetMemberState(Zen, EEvsMemberState::Down));
	Refused(TEXT("ゼンが戦闘不能"), Def().AbsentScene[0].Text);
	Rig.Ready();
	TestTrue(TEXT("ゼンを離脱中にする"), Rig.GameMode->SetMemberAway(Zen));
	Refused(TEXT("ゼンが離脱中"), Def().AbsentScene[0].Text);
	TestTrue(TEXT("ゼンが戻れば、聞かれる"), Rig.GameMode->ReturnMember(Zen) && Rig.Examine() && Rig.Asking() && Rig.Flow->CloseGuildMenu());

	FEvsPartyRoster Without = Rig.Party->GetRoster();
	FString Error;
	TestTrue(TEXT("ゼンを名簿から外す"), EvsParty::RemoveMember(Without, Zen, Error));
	Rig.Party->SetRoster(Without);
	Refused(TEXT("ゼンが仲間になる前"), Clue);
	Rig.Ready();

	FEvsMountainBreakDef NoPlace = Def();
	NoPlace.Talker = NAME_None;
	NoPlace.Polygon.Reset();
	Rig.Master->SetMountainBreaks(FileOf(NoPlace));
	Refused(TEXT("場所の無い行"), Clue);
	Rig.Master->SetMountainBreaks(FileOf(Def()));

	TestTrue(TEXT("主人公の札は、石碑のそばで持ち物の画面から使っても、山を崩さず減らない"), !Rig.UseCharm() && Rig.Charms() == 1 && !Rig.Progress->HasFlag(Broken) && Rig.Closed());

	// 戦闘中：聞かれない。「たから」の大技だけが出る。主人公の体が要る。
	const double GroundZ = Rig.Ground->HasTerrain() ? Rig.Ground->GetGroundZ(StoneM.X * 100.0, StoneM.Y * 100.0 + 200.0) : 0.0;
	const FVector Here(StoneM.X * 100.0, StoneM.Y * 100.0 + 200.0, GroundZ + 100.0);
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AEvsPlayerCharacter* Hero = Rig.World->SpawnActor<AEvsPlayerCharacter>(AEvsPlayerCharacter::StaticClass(), Here, FRotator::ZeroRotator, SpawnParams);
	AEvsPlayerController* Controller = Rig.World->SpawnActor<AEvsPlayerController>(AEvsPlayerController::StaticClass(), Here, FRotator::ZeroRotator, SpawnParams);
	if (TestTrue(TEXT("主人公と操作役"), Hero && Controller))
	{
		Controller->Possess(Hero);
		Hero->GetCharacterMovement()->SetMovementMode(MOVE_Flying);
		Hero->GetCharacterMovement()->GravityScale = 0.f;
		Rig.Ready();
		if (TestTrue(TEXT("戦闘になる"), Rig.StartBattle()))
		{
			Refused(TEXT("戦闘中"), Clue);
			FString Message;
			TestTrue(FString::Printf(TEXT("「たから」の大技は出る（%s）"), *Message), Rig.GameMode->UseMamorifuda(Message));
			Rig.GameMode->UpdateTalkerPresence();
			TestTrue(TEXT("大技で札は減るが、山は崩れない"), Rig.Charms() == 0 && !Rig.Progress->HasFlag(Broken) && Rig.Closed());
		}
	}
	Rig.Close(*this);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMtnSaveTest, "Evs.Game.MountainBreak.Save", EvsMtn::Flags)
bool FEvsMtnSaveTest::RunTest(const FString& Parameters)
{
	using namespace EvsMtn;
	FRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	FString Message;
	// 崩す前の記録（印が無いので、この仕組みの前の記録と同じ形）。
	TestTrue(TEXT("崩す前を記録する"), Rig.GameMode->SaveToSlotIndex(0, Message));
	TestTrue(TEXT("崩す"), Rig.BreakIt());
	TestTrue(TEXT("台詞を待つ間に、崩す前の記録を読む"), Rig.GameMode->LoadFromSlotIndex(0, Message));
	Rig.GameMode->UpdateTalkerPresence();
	TestTrue(TEXT("閉じていて、台詞は出ず、印も無い"), Rig.Closed() && !Rig.GameMode->IsDialogueOpen() && !Rig.Progress->HasFlag(Broken));

	Rig.Ready();
	TestTrue(TEXT("もう一度、崩す"), Rig.BreakIt());
	Rig.GameMode->UpdateTalkerPresence();
	Rig.GameMode->CloseDialogue();
	// 山があった所で記録しても、別の所へ移されない。
	const FVector OnPath(InsideCm.X, InsideCm.Y, Rig.Ground->HasTerrain() ? Rig.Ground->GetGroundZ(InsideCm.X, InsideCm.Y) : 0.0);
	Rig.Units->SetLeaderLocation(OnPath);
	TestTrue(TEXT("崩したあとを記録する"), Rig.GameMode->SaveToSlotIndex(0, Message));
	Rig.GameMode->ResetForNewGame();
	Rig.GameMode->UpdateTalkerPresence();
	TestTrue(TEXT("はじめからでは、閉じている"), Rig.Closed());
	TestTrue(TEXT("崩した記録を読む"), Rig.GameMode->LoadFromSlotIndex(0, Message));
	Rig.GameMode->UpdateTalkerPresence();
	TestTrue(TEXT("開いたままで、台詞は出ない"), !Rig.Closed() && !Rig.GameMode->IsDialogueOpen());
	TestTrue(TEXT("山があった所から続けられる"), FVector::Dist2D(Rig.Units->GetLeaderLocation(), OnPath) < 100.0);
	IFileManager::Get().Delete(*UEvsSaveSubsystem::GetSlotPath(UEvsSaveSubsystem::SlotName(0)), false, true, true);
	Rig.Close(*this);
	return true;
}

// 世界のデータで：崩すまで、ネヴァからドルフへ歩いて行けない（60 度の坂を登れるとしても）。崩すと、30 度以下の坂だけで行ける。
// 山にいる人・石碑・老人には、崩す前に、30 度以下の坂だけで会いに行ける。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMountainBreakWorldRouteTest, "Evs.Game.MountainBreak.WorldRoute", EvsMtn::Flags)
bool FEvsMountainBreakWorldRouteTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	TArray<FString> Errors;
	FEvsWorldDoc Doc;
	if (!TestTrue(TEXT("実際のマスターデータが読める"), Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors)))
	{
		return false;
	}
	const FEvsMountainBreakDef* Dolf = Data.MountainBreaks.Breaks.FindByPredicate([](const FEvsMountainBreakDef& D) { return D.Id == FName(TEXT("dolf")); });
	if (!TestTrue(TEXT("ドルフの山に場所がある"), Dolf && Dolf->HasPlace()) ||
		!TestTrue(TEXT("世界を読める"), EvsWorldDocIO::Load(FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData") / Dolf->World), Doc, Errors)))
	{
		return false;
	}
	const FEvsTownDef* NevaTown = Doc.FindTown(TEXT("TWN-000037"));
	const FEvsTownDef* DolfTown = Doc.FindTown(TEXT("TWN-000805"));
	if (!TestTrue(TEXT("ネヴァとドルフがある"), NevaTown && DolfTown))
	{
		return false;
	}
	const FVector2D Neva = NevaTown->Center, Harbor = DolfTown->Center;
	FEvsMountainRegion Region;
	Region.Id = TEXT("dolf");
	for (const FEvsFootingPoint& Point : Dolf->Polygon)
	{
		Region.PolygonM.Add(FVector2D(Point.X, Point.Y));
	}
	UEvsGroundSubsystem* Ground = NewObject<UEvsGroundSubsystem>(GetTransientPackage());
	Ground->SetMountainRegions({ Region });

	// 2 つの町のまわりを 2m の升に分け、出来上がりの地面の高さをとる。
	const double CellM = 2.0, MinX = -2700.0, MinY = -3100.0;
	const int32 CountX = 600, CountY = 675;
	const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
	const FEvsTerrainSampler Base = Doc.MakeTerrainSampler();
	const FEvsGenTerrain Terrain(Base, Plan);
	auto At = [CountY](int32 X, int32 Y) { return X * CountY + Y; };
	auto CenterOf = [=](int32 X, int32 Y) { return FVector2D(MinX + (X + 0.5) * CellM, MinY + (Y + 0.5) * CellM); };
	auto CellOf = [=](const FVector2D& P) { return FIntPoint(static_cast<int32>((P.X - MinX) / CellM), static_cast<int32>((P.Y - MinY) / CellM)); };
	TArray<float> Height;
	Height.SetNumUninitialized(CountX * CountY);
	ParallelFor(CountX, [&](int32 X)
	{
		for (int32 Y = 0; Y < CountY; ++Y)
		{
			const FVector2D P = CenterOf(X, Y);
			Height[At(X, Y)] = static_cast<float>(Terrain.HeightM(P.X, P.Y));
		}
	});
	// Start から、足元の傾きが MaxDeg 以下で、海でなく、閉じた山でもない升だけを通って着ける範囲。
	const double WadeM = Doc.Terrain.SeaLevelM - 0.3;
	auto Reach = [&](const FVector2D& Start, double MaxDeg)
	{
		const double MaxGrade = FMath::Tan(FMath::DegreesToRadians(MaxDeg));
		TArray<bool> Seen;
		Seen.Init(false, CountX * CountY);
		auto CanStand = [&](int32 X, int32 Y)
		{
			const double GradeX = (Height[At(X + 1, Y)] - Height[At(X - 1, Y)]) / (2.0 * CellM);
			const double GradeY = (Height[At(X, Y + 1)] - Height[At(X, Y - 1)]) / (2.0 * CellM);
			const FVector2D P = CenterOf(X, Y);
			return Height[At(X, Y)] > WadeM && GradeX * GradeX + GradeY * GradeY <= MaxGrade * MaxGrade && !Ground->IsMountainBlockedAt(P.X * 100.0, P.Y * 100.0);
		};
		TArray<FIntPoint> Queue;
		Queue.Add(CellOf(Start));
		Seen[At(Queue[0].X, Queue[0].Y)] = true;
		for (int32 Head = 0; Head < Queue.Num(); ++Head)
		{
			const FIntPoint Cell = Queue[Head];
			for (int32 DX = -1; DX <= 1; ++DX)
			{
				for (int32 DY = -1; DY <= 1; ++DY)
				{
					const FIntPoint Next(Cell.X + DX, Cell.Y + DY);
					if (Next.X >= 1 && Next.Y >= 1 && Next.X < CountX - 1 && Next.Y < CountY - 1 && !Seen[At(Next.X, Next.Y)] && CanStand(Next.X, Next.Y))
					{
						Seen[At(Next.X, Next.Y)] = true;
						Queue.Add(Next);
					}
				}
			}
		}
		return Seen;
	};
	auto Has = [&](const TArray<bool>& Seen, const FVector2D& P) { const FIntPoint Cell = CellOf(P); return static_cast<bool>(Seen[At(Cell.X, Cell.Y)]); };

	const TArray<bool> FromHarbor = Reach(Harbor, 60.0);
	TestFalse(TEXT("崩す前は、60 度の坂を登れるとしても、ドルフとネヴァの間を歩けない"), Has(FromHarbor, Neva));
	bool bReachesEdge = false;	// 見ている範囲の外を回る道も無いこと
	for (int32 X = 1; X < CountX - 1; ++X) { bReachesEdge |= FromHarbor[At(X, 1)] || FromHarbor[At(X, CountY - 2)]; }
	for (int32 Y = 1; Y < CountY - 1; ++Y) { bReachesEdge |= FromHarbor[At(1, Y)] || FromHarbor[At(CountX - 2, Y)]; }
	TestFalse(TEXT("崩す前は、ドルフから遠回りしても出られない"), bReachesEdge);

	const TArray<bool> FromNeva = Reach(Neva, 30.0);
	int32 Visited = 0;
	for (const TCHAR* Id : { TEXT("dolf_stone"), TEXT("dolf_elder"), TEXT("dolf_worker_1"), TEXT("dolf_worker_2"), TEXT("dolf_worker_3"), TEXT("dolf_foot_1"), TEXT("dolf_foot_2"), TEXT("dolf_foot_3") })
	{
		const FName TalkerId(Id);
		const FEvsTalkerDef* Talker = Data.Scenario.Talkers.FindByPredicate([TalkerId](const FEvsTalkerDef& T) { return T.Id == TalkerId; });
		if (!TestTrue(FString(Id) + TEXT(" がネヴァの人として いる"), Talker && Talker->Town == NevaTown->Id))
		{
			continue;
		}
		const FVector2D P = Neva + FVector2D(Talker->Location.X, Talker->Location.Y);
		TestTrue(FString(Id) + TEXT(" へ、崩す前に歩いて行ける"), Has(FromNeva, P));
		++Visited;
	}
	TestEqual(TEXT("8 人とも確かめた"), Visited, 8);

	Ground->SetMountainBroken(TEXT("dolf"), true);
	TestTrue(TEXT("崩すと、30 度以下の坂だけでドルフへ行ける"), Has(Reach(Neva, 30.0), Harbor));
	return true;
}

// 仮の岩山の形（DEC-472）：ふもとが塞ぐ範囲の線に合い、範囲からはみ出さず、地面が突き抜けず、すき間なく閉じ、外を向く。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMountainBreakStandInTest, "Evs.Game.MountainBreak.StandIn", EvsMtn::Flags)
bool FEvsMountainBreakStandInTest::RunTest(const FString& Parameters)
{
	auto MakeRock = [](const TArray<FVector2D>& Corners, TFunctionRef<double(double, double)> GroundM)
	{
		TArray<FEvsFootingPoint> Polygon;
		for (const FVector2D& Corner : Corners)
		{
			FEvsFootingPoint& Point = Polygon.AddDefaulted_GetRef();
			Point.X = Corner.X;
			Point.Y = Corner.Y;
		}
		return EvsMountainBreak::StandInRock(Polygon, GroundM);
	};
	// 南北 100m・東西 120m の割れ目。真ん中が低く、南北の脇が高い。
	auto Valley = [](double X, double) { return 20.0 + FMath::Max(0.0, FMath::Abs(X) - 15.0) * 1.2; };
	const TArray<FVector2D> Range = { FVector2D(50.0, -60.0), FVector2D(50.0, 60.0), FVector2D(-50.0, 60.0), FVector2D(-50.0, -60.0) };
	TArray<FVector2D> Reversed = Range;
	Swap(Reversed[1], Reversed[3]);
	for (const TArray<FVector2D>& Corners : { Range, Reversed })
	{
		const TArray<FVector> Rock = MakeRock(Corners, Valley);
		if (!TestTrue(TEXT("三角形ができる"), Rock.Num() > 0 && Rock.Num() % 3 == 0))
		{
			continue;
		}
		double Highest = 0.0;
		bool bInside = true;
		bool bFootOnLine = true;
		bool bAboveGround = true;
		int32 FootPoints = 0;
		for (const FVector& P : Rock)
		{
			Highest = FMath::Max(Highest, P.Z);
			bInside &= FMath::Abs(P.X) <= 50.001 && FMath::Abs(P.Y) <= 60.001;
			const bool bOnLine = FMath::Abs(FMath::Abs(P.X) - 50.0) < 0.001 || FMath::Abs(FMath::Abs(P.Y) - 60.0) < 0.001;
			const double Above = P.Z - Valley(P.X, P.Y);
			if (FMath::Abs(Above) < 0.001)
			{
				++FootPoints;
				bFootOnLine &= bOnLine;
			}
			bAboveGround &= bOnLine ? FMath::Abs(Above) < 0.001 || FMath::Abs(Above + 10.0) < 0.001 : Above >= 0.999;
		}
		TestTrue(TEXT("塞ぐ範囲からはみ出さない"), bInside);
		TestTrue(TEXT("地面に付く点は、塞ぐ範囲の線の上にある"), FootPoints > 0 && bFootOnLine);
		TestTrue(TEXT("ふもとのほかは地面より上。すそは 10m 埋まる"), bAboveGround);
		TestTrue(TEXT("頂は、割れ目の底から 90m 以上"), Highest >= 110.0);

		// 向かい合う辺は、となりの面が逆向きに 1 度だけ使う（すき間と裏返しが無い）。1 度しか出ないのは、埋まったすその下の辺だけ。
		auto Key = [](const FVector& P) { return FString::Printf(TEXT("%.3f,%.3f,%.3f"), P.X, P.Y, P.Z); };
		TMap<FString, int32> Edges;
		for (int32 I = 0; I < Rock.Num(); I += 3)
		{
			for (int32 K = 0; K < 3; ++K)
			{
				++Edges.FindOrAdd(Key(Rock[I + K]) + TEXT(">") + Key(Rock[I + (K + 1) % 3]));
			}
		}
		bool bOnce = true;
		int32 Open = 0;
		int32 OpenAbove = 0;
		for (int32 I = 0; I < Rock.Num(); I += 3)
		{
			for (int32 K = 0; K < 3; ++K)
			{
				const FVector& A = Rock[I + K];
				const FVector& B = Rock[I + (K + 1) % 3];
				bOnce &= Edges.FindRef(Key(A) + TEXT(">") + Key(B)) == 1;
				if (!Edges.Contains(Key(B) + TEXT(">") + Key(A)))
				{
					++Open;
					OpenAbove += A.Z > Valley(A.X, A.Y) - 9.0 || B.Z > Valley(B.X, B.Y) - 9.0 ? 1 : 0;
				}
			}
		}
		TestTrue(TEXT("となりの面と向きがそろっている"), bOnce);
		TestTrue(TEXT("地面より上にすき間が無い"), Open > 0 && OpenAbove == 0);
		// 頂の面の表（左手系：(C - A) × (B - A)）が上を向く。面の向きはそろっているので、1 枚見れば全部が分かる。
		const int32 Last = Rock.Num() - 3;
		const FVector U = Rock[Last + 2] - Rock[Last];
		const FVector V = Rock[Last + 1] - Rock[Last];
		TestTrue(TEXT("表が外を向く"), U.X * V.Y - U.Y * V.X > 0.0);
		const TArray<FVector> Again = MakeRock(Corners, Valley);
		bool bSame = Again.Num() == Rock.Num();
		for (int32 I = 0; bSame && I < Rock.Num(); ++I)
		{
			bSame = Again[I] == Rock[I];
		}
		TestTrue(TEXT("いつも同じ形"), bSame);
	}
	TestEqual(TEXT("2 点では作らない"), MakeRock({ FVector2D(0.0, 0.0), FVector2D(10.0, 0.0) }, Valley).Num(), 0);
	return true;
}

#endif
