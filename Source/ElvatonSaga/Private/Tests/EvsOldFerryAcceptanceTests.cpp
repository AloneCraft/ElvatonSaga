// 古い舟（第 4 章の 2 隻目の渡し舟。DEC-409）の受入の試験。画面なし。
// 注意：まとめ読み込みで名前がぶつからないよう、補助の名前には Ofy の頭を付ける。
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "JsonObjectConverter.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EvsChapters.h"
#include "EvsEvents.h"
#include "EvsGameFramework.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsScreenFlowSubsystem.h"

namespace
{
	const EAutomationTestFlags OfyFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
	const FName OfyQuest(TEXT("q_ch04_boat"));
	const FName OfyMessenger(TEXT("ch04_boat_messenger"));
	const FName OfyHull(TEXT("ch04_boat_hull"));
	const FName OfyBoy(TEXT("ch04_boat_boy"));
	const FName OfyHelper(TEXT("ch04_boat_helper"));
	const FName OfyNorth(TEXT("ch04_boat_north"));
	const FName OfyPost(TEXT("ch04_boat_post"));
	const FName OfySouth(TEXT("ch04_boat_south"));
	const FName OfyScribe(TEXT("ch02_scribe"));
	const FName OfyEna(TEXT("ch04_ena"));
	// 第 5 章で、ガレリアの市門に着いたあとの手順。使いの会話の条件と同じ番号にする。
	constexpr int32 OfyArrivedStep = 4;

	bool OfyLoad(FAutomationTestBase& Test, FEvsMasterData& Data)
	{
		TArray<FString> Errors;
		const bool bLoaded = Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors);
		for (const FString& Error : Errors)
		{
			Test.AddError(Error);
		}
		for (const FEvsEventError& Error : Data.EventErrors)
		{
			Test.AddError(Error.ToString());
		}
		return Test.TestTrue(TEXT("実際のデータを読める"), bLoaded);
	}

	const FEvsTalkerDef* OfyTalker(const FEvsMasterData& Data, FName Id)
	{
		return Data.Scenario.Talkers.FindByPredicate([Id](const FEvsTalkerDef& T) { return T.Id == Id; });
	}

	// 塊の中の文を、入れ子の中まで全部集める。
	void OfyCollectTexts(const TArray<FEvsEventCommand>& Block, TArray<FString>& Out)
	{
		for (const FEvsEventCommand& C : Block)
		{
			if (!C.Text.IsEmpty())
			{
				Out.Add(C.Text);
			}
			OfyCollectTexts(C.Then, Out);
			OfyCollectTexts(C.Else, Out);
			OfyCollectTexts(C.Cases, Out);
		}
	}

	bool OfyHas(const TArray<FString>& Lines, const TCHAR* Part)
	{
		return Lines.ContainsByPredicate([Part](const FString& L) { return L.Contains(Part); });
	}

	// 印・章の進み・クエストの記録だけを持つ、ゲームの代わり。イベントは本物の GameData/events を使う。
	struct FOfyGame
	{
		const FEvsMasterData* Data = nullptr;
		TSet<FName> Flags;
		FEvsQuestLog Log;
		FName LastWarp;
		FName Chapter = TEXT("ch05");
		int32 Step = 0;	// 0 が手順 1
		bool bAccept = true;	// 頼まれたときの返事
		int32 Offers = 0;	// 頼まれた回数

		EEvsQuestState State() const
		{
			const FEvsQuestProgress* P = EvsQuest::Find(Log, OfyQuest);
			return P ? P->State : EEvsQuestState::Inactive;
		}

		EvsEvent::FContext Context()
		{
			EvsEvent::FContext C;
			C.HasFlag = [this](FName F) { return Flags.Contains(F); };
			C.SetFlag = [this](FName F) { Flags.Add(F); };
			C.ClearFlag = [this](FName F) { Flags.Remove(F); };
			C.AtChapter = [this](FName Ch, int32 Number) { return EvsChapter::AtLeast(Data->Chapters, Chapter, Step, Ch, Number); };
			C.Warp = [this](FName To) { LastWarp = To; };
			C.CanOffer = [this](FName Id)
			{
				const FEvsQuestDef* Def = Data->FindQuest(Id);
				return Def && EvsQuest::IsOffered(Log, *Def);
			};
			C.CanReport = [this](FName Id)
			{
				const FEvsQuestProgress* P = EvsQuest::Find(Log, Id);
				return P && P->State == EEvsQuestState::Completed;
			};
			C.Offer = [this](FName Id, FString& OutText)
			{
				const FEvsQuestDef* Def = Data->FindQuest(Id);
				OutText = Def ? Def->Title : FString();
				return Def && EvsQuest::IsOffered(Log, *Def);
			};
			C.Report = [this](FName Id, FString& OutText)
			{
				const FEvsQuestDef* Def = Data->FindQuest(Id);
				if (!Def || !EvsQuest::ClaimReward(Log, *Def))
				{
					return false;
				}
				OutText = Def->Title;
				Flags.Add(EvsQuest::DoneFlagName(Id));
				return true;
			};
			return C;
		}

		// 話しかけて、最後まで送る。頼まれたら bAccept のとおりに返事をする。出た文を返す。
		TArray<FString> Talk(FName Who)
		{
			TArray<FString> Lines;
			const FEvsEventDef* Event = Data->FindEvent(Who, TEXT("talk"));
			if (!Event)
			{
				return Lines;
			}
			for (const FEvsQuestDef& Def : Data->Quests)
			{
				EvsQuest::NotifyTalk(Log, Def, Who);
			}
			const EvsEvent::FContext C = Context();
			EvsEvent::FRunner Runner;
			FName Speaker;
			FString Text;
			EvsEvent::FRunner::EStop Stop = Runner.Start(*Event, C, Speaker, Text);
			while (Stop == EvsEvent::FRunner::EStop::Line || Stop == EvsEvent::FRunner::EStop::WaitOffer)
			{
				Lines.Add(Text);
				if (Stop == EvsEvent::FRunner::EStop::WaitOffer)
				{
					++Offers;
					const FEvsQuestDef* Def = Data->FindQuest(Runner.GetWaitingOffer());
					const bool bTaken = bAccept && Def && EvsQuest::Accept(Log, *Def);
					Stop = Runner.Decide(bTaken, C, Speaker, Text);
				}
				else
				{
					Stop = Runner.Continue(C, Speaker, Text);
				}
			}
			return Lines;
		}

		bool Present(FName Who) const
		{
			const FEvsTalkerDef* T = OfyTalker(*Data, Who);
			return T && EvsChapter::IsPresent(Data->Chapters, Chapter, Step, T->From, T->Until, [this](FName F) { return Flags.Contains(F); });
		}

		// 立っている、古い舟の印（「story.ch04_boat_」の後ろ）を名前の順につなぐ。
		FString BoatFlags() const
		{
			const FString Head = TEXT("story.ch04_boat_");
			TArray<FString> Names;
			for (const FName Flag : Flags)
			{
				const FString Name = Flag.ToString();
				if (Name.StartsWith(Head))
				{
					Names.Add(Name.RightChop(Head.Len()));
				}
			}
			Names.Sort();
			return FString::Join(Names, TEXT(" "));
		}
	};

	void OfyDeleteTestSlots()
	{
		for (int32 Index = 0; Index < EvsSave::SlotCount; ++Index)
		{
			IFileManager::Get().Delete(*UEvsSaveSubsystem::GetSlotPath(UEvsSaveSubsystem::SlotName(Index)), false, true, true);
		}
	}

	// 試験用のゲーム世界。町も人の姿も無いので、会話とクエストだけを確かめる。
	struct FOfyRig
	{
		FTestWorldWrapper Wrapper;
		UWorld* World = nullptr;
		AEvsGameMode* GameMode = nullptr;
		UEvsScreenFlowSubsystem* Flow = nullptr;
		UEvsQuestSubsystem* Quest = nullptr;
		UEvsProgressSubsystem* Progress = nullptr;
		UEvsNoticeSubsystem* Notice = nullptr;
		double Time = 0.0;

		bool Open(FAutomationTestBase& Test)
		{
			if (!Test.TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)) ||
				!Test.TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithPair(Wrapper)))
			{
				Wrapper.ForwardErrorMessages(&Test);
				Wrapper.DestroyTestWorld(true);
				return false;
			}
			World = Wrapper.GetTestWorld();
			UGameInstance* GameInstance = World->GetGameInstance();
			GameMode = World->GetAuthGameMode<AEvsGameMode>();
			Flow = World->GetSubsystem<UEvsScreenFlowSubsystem>();
			Quest = GameInstance ? GameInstance->GetSubsystem<UEvsQuestSubsystem>() : nullptr;
			Progress = GameInstance ? GameInstance->GetSubsystem<UEvsProgressSubsystem>() : nullptr;
			Notice = GameInstance ? GameInstance->GetSubsystem<UEvsNoticeSubsystem>() : nullptr;
			Time = FPlatformTime::Seconds() + 10.0;
			OfyDeleteTestSlots();
			if (!Test.TestTrue(TEXT("ゲームの仕組みがそろう"), GameMode && Flow && Quest && Progress && Notice))
			{
				Close(Test);
				return false;
			}
			return true;
		}

		void Close(FAutomationTestBase& Test)
		{
			OfyDeleteTestSlots();
			Wrapper.ForwardErrorMessages(&Test);
			Wrapper.DestroyTestWorld(true);
		}

		EEvsQuestState State(FName Id) const
		{
			const FEvsQuestProgress* P = EvsQuest::Find(Quest->GetLog(), Id);
			return P ? P->State : EEvsQuestState::Inactive;
		}

		// 話しかけて、窓が閉じるか依頼の画面が開くまで送る。出た文をつなげて返す。
		FString TalkAll(FName Who)
		{
			FString Speaker, Line;
			if (!GameMode->Talk(Who, Speaker, Line))
			{
				return FString();
			}
			return Line + ReadOn();
		}

		FString ReadOn()
		{
			FString All;
			for (int32 Guard = 0; Guard < 60 && Flow->GetState().Screen != EEvsScreen::QuestOffer; ++Guard)
			{
				Time += 10.0;
				const EvsTalkWindow::EStep Step = GameMode->AdvanceDialogue(Time);
				if (Step == EvsTalkWindow::EStep::Closed)
				{
					break;
				}
				FString Speaker, Shown;
				bool bDone = false;
				if (Step == EvsTalkWindow::EStep::NextLine && GameMode->GetDialogueView(Speaker, Shown, bDone, Time + 5.0))
				{
					All += TEXT("|") + Shown.Replace(TEXT("\n"), TEXT(""));
				}
			}
			return All;
		}

		TArray<FString> Notices() const
		{
			TArray<FString> Out;
			Notice->GetRecent(50, Out);
			return Out;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsOfyLookTest, "Evs.Game.OldFerry.Look", OfyFlags)
bool FEvsOfyLookTest::RunTest(const FString& Parameters)
{
	TArray<FEvsTalkerDef> Talkers;
	FEvsTalkerDef& Boat = Talkers.AddDefaulted_GetRef();
	Boat.Id = TEXT("boat");
	Boat.Name = TEXT("渡し舟");
	TArray<FString> Errors;
	for (const TCHAR* Look : { TEXT("ferryboat"), TEXT("ferryboatfloat") })
	{
		Boat.Look = Look;
		TestTrue(FString::Printf(TEXT("見た目 %s は通る"), Look), EvsDialogue::ValidateTalkers(Talkers, Errors));
	}
	Boat.Look = TEXT("boat");
	TestFalse(TEXT("見た目 boat は、今までどおり断る"), EvsDialogue::ValidateTalkers(Talkers, Errors));

	FEvsTalkerDef Plain, Turned;
	TestTrue(TEXT("向きの無い人を読める"), FJsonObjectConverter::JsonObjectStringToUStruct(TEXT("{ \"id\": \"a\" }"), &Plain, 0, 0));
	TestTrue(TEXT("向きのある人を読める"), FJsonObjectConverter::JsonObjectStringToUStruct(TEXT("{ \"id\": \"b\", \"yawDeg\": 106 }"), &Turned, 0, 0));
	TestTrue(TEXT("向きを書かなければ 0、書けばその値"), Plain.YawDeg == 0.f && Turned.YawDeg == 106.f);

	FOfyRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	UStaticMesh* Shape = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Evs/Art/Morning/MorningFerry.MorningFerry"));
	TestNotNull(TEXT("渡し舟の形がある"), Shape);
	for (const TCHAR* Look : { TEXT("ferryboat"), TEXT("ferryboatfloat") })
	{
		Boat.Look = Look;
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AEvsTalker* Talker = Rig.World->SpawnActor<AEvsTalker>(FVector(5000.0, 5000.0, 90.0), FRotator(0.0, 106.0, 0.0), Params);
		if (!TestNotNull(TEXT("舟を置ける"), Talker))
		{
			continue;
		}
		Talker->Setup(Boat);
		const UStaticMeshComponent* Mesh = Talker->FindComponentByClass<UStaticMeshComponent>();
		const USkeletalMeshComponent* Avatar = Talker->FindComponentByClass<USkeletalMeshComponent>();
		if (TestTrue(TEXT("形の部品がある"), Mesh && Avatar))
		{
			TestTrue(FString::Printf(TEXT("%s：人形は隠れ、舟が見える"), Look), !Avatar->GetVisibleFlag() && Mesh->GetVisibleFlag());
			TestTrue(FString::Printf(TEXT("%s：渡し舟の形"), Look), Shape && Mesh->GetStaticMesh() == Shape);
			TestTrue(FString::Printf(TEXT("%s：大きさは元のまま"), Look), Mesh->GetComponentScale().Equals(FVector::OneVector, 0.001));
			TestEqual(FString::Printf(TEXT("%s：材質を上書きしていない"), Look), Mesh->GetNumOverrideMaterials(), 0);
			TestTrue(FString::Printf(TEXT("%s：舟の元の材質"), Look), Shape && Mesh->GetMaterial(0) == Shape->GetMaterial(0));
			const bool bFloating = FName(Look) == FName(TEXT("ferryboatfloat"));
			TestTrue(FString::Printf(TEXT("%s：当たりは、地面の舟だけにある"), Look), (Mesh->GetCollisionEnabled() == ECollisionEnabled::NoCollision) == bFloating);
		}
		TestTrue(FString::Printf(TEXT("%s：舟の底が、置く所の高さに合い、向きが残る"), Look),
			FMath::IsNearlyZero(Talker->GetActorLocation().Z, 0.1) && FMath::IsNearlyEqual(Talker->GetActorRotation().Yaw, 106.0, 0.1));
		TestEqual(FString::Printf(TEXT("%s：名札は、名前だけ"), Look), Talker->GetLabel(), Talker->GetDef().Name);
		Talker->Destroy();
	}
	Rig.Close(*this);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsOfyDataTest, "Evs.Game.OldFerry.Data", OfyFlags)
bool FEvsOfyDataTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!OfyLoad(*this, Data))
	{
		return false;
	}
	const FEvsQuestDef* Quest = Data.FindQuest(OfyQuest);
	if (!TestNotNull(TEXT("クエストがある"), Quest))
	{
		return false;
	}
	TestTrue(TEXT("報酬はすべて無い"), Quest->RewardGold == 0 && Quest->RewardExp == 0 && Quest->RewardItem.IsNone() && Quest->RewardItemCount == 0 && !EvsQuest::HasReward(*Quest));
	TestTrue(TEXT("依頼人は王の使い、相手は杭"), Quest->Giver == OfyMessenger && Quest->TargetTalker == OfyPost);
	const FEvsTalkerDef* Giver = OfyTalker(Data, OfyMessenger);
	const FEvsTalkerDef* Post = OfyTalker(Data, OfyPost);
	TestTrue(TEXT("依頼人は消えない"), Giver && Giver->Until.IsEmpty());
	// 話しかけた瞬間に報告待ちになるので、相手は最後の場面まで出さない。
	TestTrue(TEXT("杭は、綱を継いでから現れて、消えない"), Post && Post->From == TEXT("story.ch04_boat_rope") && Post->Until.IsEmpty());
	TestFalse(TEXT("「海舟」という品は無い"), Data.Items.ContainsByPredicate([](const FEvsItemDef& Item) { return Item.Name.Contains(TEXT("海舟")); }));

	TArray<FString> Texts = { Quest->Title, Quest->Description };
	for (const FName Who : { OfyMessenger, OfyHull, OfyBoy, OfyHelper, OfyNorth, OfyPost, OfySouth })
	{
		const FEvsEventDef* Event = Data.FindEvent(Who, TEXT("talk"));
		if (TestNotNull(*FString::Printf(TEXT("%s の会話がある"), *Who.ToString()), Event))
		{
			OfyCollectTexts(Event->Do, Texts);
		}
	}
	const FEvsEventDef* Scribe = Data.FindEvent(OfyScribe, TEXT("talk"));
	const FEvsEventDef* Ena = Data.FindEvent(OfyEna, TEXT("talk"));
	const FEvsEventCommand* AskScribe = Scribe ? EvsEvent::FindIf(*Scribe, TEXT("story.ch04_boat_ask_scribe")) : nullptr;
	const FEvsEventCommand* AskEna = Ena ? EvsEvent::FindIf(*Ena, TEXT("story.ch04_boat_ask_ena")) : nullptr;
	if (TestTrue(TEXT("書記とエナに、足した会話がある"), AskScribe && AskEna))
	{
		OfyCollectTexts(AskScribe->Then, Texts);
		OfyCollectTexts(AskEna->Then, Texts);
	}
	for (const TCHAR* Word : { TEXT("トマ"), TEXT("海舟"), TEXT("無事"), TEXT("きっと") })
	{
		TestFalse(FString::Printf(TEXT("足した会話に「%s」が無い"), Word), OfyHas(Texts, Word));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsOfyFlowTest, "Evs.Game.OldFerry.Flow", OfyFlags)
bool FEvsOfyFlowTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!OfyLoad(*this, Data))
	{
		return false;
	}
	FOfyGame Game;
	Game.Data = &Data;
	// 第 4 章を終えたときに立っている印。
	Game.Flags = { FName(TEXT("story.ch02_king")), FName(TEXT("story.ch04_king")), FName(TEXT("story.ch04_ena")), FName(TEXT("story.ch04_armor")) };
	const TArray<FString> ScribeBefore = Game.Talk(OfyScribe);
	const TArray<FString> EnaBefore = Game.Talk(OfyEna);
	Game.Chapter = TEXT("ch04");
	Game.Step = 6;
	TestFalse(TEXT("第 4 章の手順 7 では、使いはいない"), Game.Present(OfyMessenger));
	Game.Chapter = TEXT("ch05");
	Game.Step = 0;
	TestTrue(TEXT("第 5 章の手順 1 で、使いが現れる"), Game.Present(OfyMessenger));
	auto Nobody = [&Game](std::initializer_list<FName> People)
	{
		for (const FName Who : People)
		{
			if (Game.Present(Who))
			{
				return false;
			}
		}
		return true;
	};
	TestTrue(TEXT("初めは、舟・少年・手伝い・杭はいない"), Nobody({ OfyHull, OfyBoy, OfyHelper, OfyNorth, OfyPost, OfySouth }));

	Game.bAccept = false;
	TestTrue(TEXT("ことわると、気遣いの台詞だけ"), OfyHas(Game.Talk(OfyMessenger), TEXT("お気をつけて")));
	TestTrue(TEXT("ことわると印は立たない"), Game.BoatFlags().IsEmpty() && Game.State() == EEvsQuestState::Inactive);
	Game.bAccept = true;
	Game.Talk(OfyMessenger);
	TestEqual(TEXT("ことわっても、また頼まれる"), Game.Offers, 2);
	TestEqual(TEXT("うけると、書記に聞く番"), Game.BoatFlags(), FString(TEXT("accept ask_scribe")));
	TestTrue(TEXT("うけると進行中"), Game.State() == EEvsQuestState::Active);
	TestTrue(TEXT("うけたあとの使い"), OfyHas(Game.Talk(OfyMessenger), TEXT("倉を見ています")));

	TestTrue(TEXT("書記が、奥の古い舟を教える"), OfyHas(Game.Talk(OfyScribe), TEXT("古い渡し舟が一隻")));
	TestEqual(TEXT("舟が見つかり、エナに頼む番"), Game.BoatFlags(), FString(TEXT("accept ask_ena found")));
	TestTrue(TEXT("書記は元の会話に戻る"), Game.Talk(OfyScribe) == ScribeBefore);
	TestTrue(TEXT("窯場に、舟と少年が現れる"), Game.Present(OfyHull) && Game.Present(OfyBoy) && Nobody({ OfyHelper, OfyNorth, OfyPost, OfySouth }));

	TestTrue(TEXT("粘土をもらう前の舟"), OfyHas(Game.Talk(OfyHull), TEXT("板はしっかり")));
	TestEqual(TEXT("粘土をもらう前に調べても直らない"), Game.BoatFlags(), FString(TEXT("accept ask_ena found")));
	TestTrue(TEXT("少年"), OfyHas(Game.Talk(OfyBoy), TEXT("また浮くの")));

	TestTrue(TEXT("エナが粘土をくれる"), OfyHas(Game.Talk(OfyEna), TEXT("うちの土が持つ")));
	TestEqual(TEXT("粘土がある"), Game.BoatFlags(), FString(TEXT("accept clay found")));
	TestTrue(TEXT("エナは元の会話に戻る"), Game.Talk(OfyEna) == EnaBefore);

	Game.Talk(OfyHull);
	TestEqual(TEXT("継ぎ目を直した"), Game.BoatFlags(), FString(TEXT("accept clay found mended")));
	TestTrue(TEXT("直した舟をもう一度調べる"), OfyHas(Game.Talk(OfyHull), TEXT("土でふさがっている")));
	TestTrue(TEXT("手伝いが来る"), Game.Present(OfyHelper) && Game.Present(OfyHull) && Game.Present(OfyBoy) && Nobody({ OfyNorth, OfyPost, OfySouth }));

	TestTrue(TEXT("エナが綱を渡す"), OfyHas(Game.Talk(OfyHelper), TEXT("綱は、舟につなぐもの")));
	TestEqual(TEXT("綱を継いだ"), Game.BoatFlags(), FString(TEXT("accept clay found mended rope")));
	TestTrue(TEXT("北岸に舟が浮き、杭が出る"), Game.Present(OfyNorth) && Game.Present(OfyPost) && Nobody({ OfyHull, OfyBoy, OfyHelper, OfySouth }));
	TestTrue(TEXT("杭に触れるまでは、報告待ちにならない"), Game.State() == EEvsQuestState::Active);

	TestTrue(TEXT("杭を調べると、南岸へ渡る"), OfyHas(Game.Talk(OfyPost), TEXT("最初の客")));
	TestEqual(TEXT("渡した"), Game.BoatFlags(), FString(TEXT("accept clay done found mended rope")));
	TestEqual(TEXT("南の渡し守のそばへ移る"), Game.LastWarp, FName(TEXT("ch04_ferry_s")));
	TestTrue(TEXT("舟は南岸へ移り、杭は残る"), Game.Present(OfySouth) && Game.Present(OfyPost) && Nobody({ OfyHull, OfyBoy, OfyHelper, OfyNorth }));
	Game.LastWarp = NAME_None;
	const TArray<FString> PostAgain = { FString(TEXT("舟をつなぐ杭だ。")) };
	TestTrue(TEXT("杭をもう一度調べても、移らない"), Game.Talk(OfyPost) == PostAgain && Game.LastWarp.IsNone());

	TestTrue(TEXT("使いに報告できる"), OfyHas(Game.Talk(OfyMessenger), TEXT("両岸に一隻ずつ")) && Game.State() == EEvsQuestState::Rewarded);
	TestTrue(TEXT("報告したあとの使い"), OfyHas(Game.Talk(OfyMessenger), TEXT("待つ人が減りました")));
	TestEqual(TEXT("終わったあとは、もう頼まれない"), Game.Offers, 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsOfyLaterTest, "Evs.Game.OldFerry.Later", OfyFlags)
bool FEvsOfyLaterTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!OfyLoad(*this, Data))
	{
		return false;
	}
	FOfyGame Late;
	Late.Data = &Data;
	Late.Step = OfyArrivedStep - 1;
	TestTrue(TEXT("ガレリアに着いたあとは頼まれない"), OfyHas(Late.Talk(OfyMessenger), TEXT("いまの一隻で回して")) && Late.Offers == 0 && Late.BoatFlags().IsEmpty());

	FOfyGame Going;
	Going.Data = &Data;
	Going.Talk(OfyMessenger);
	Going.Step = OfyArrivedStep - 1;
	for (const FName Who : { OfyScribe, OfyEna, OfyHull, OfyHelper, OfyPost, OfyMessenger })
	{
		TestTrue(*FString::Printf(TEXT("ガレリアに着いたあとも、%s がいて話せる"), *Who.ToString()), Going.Present(Who) && Going.Talk(Who).Num() > 0);
	}
	TestTrue(TEXT("うけてから進んでも、最後まで続けられる"), Going.State() == EEvsQuestState::Rewarded);

	FOfyGame Old;	// 印の無い古い記録
	Old.Data = &Data;
	Old.Chapter = TEXT("ch06");
	for (const FName Who : { OfyHull, OfyBoy, OfyHelper, OfyNorth, OfyPost, OfySouth })
	{
		TestFalse(*FString::Printf(TEXT("古い記録では、%s は見えない"), *Who.ToString()), Old.Present(Who));
	}
	TestTrue(TEXT("古い記録では、頼まれない"), Old.Present(OfyMessenger) && Old.Talk(OfyMessenger).Num() == 1 && Old.Offers == 0 && Old.BoatFlags().IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsOfyInterruptedTest, "Evs.Game.OldFerry.Interrupted", OfyFlags)
bool FEvsOfyInterruptedTest::RunTest(const FString& Parameters)
{
	FOfyRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	Rig.Progress->ChapterId = TEXT("ch05");
	Rig.Progress->ChapterStep = 0;
	const FName Done(TEXT("story.ch04_boat_done"));
	FString Message;
	Rig.TalkAll(OfyMessenger);
	TestTrue(TEXT("話すと頼まれ、うけられる"), Rig.Flow->GetState().OfferQuestId == OfyQuest && Rig.GameMode->AcceptQuestOffer(Message));
	// うけた直後に離れても、書記へ進める。
	Rig.GameMode->CloseDialogue();
	for (const FName Who : { OfyScribe, OfyEna, OfyHull, OfyHelper })
	{
		TestFalse(*FString::Printf(TEXT("%s と話せる"), *Who.ToString()), Rig.TalkAll(Who).IsEmpty());
	}
	TestTrue(TEXT("綱を継いだ"), Rig.Progress->HasFlag(TEXT("story.ch04_boat_rope")) && Rig.State(OfyQuest) == EEvsQuestState::Active);

	FString Speaker, Line;
	TestTrue(TEXT("杭を調べ始める"), Rig.GameMode->Talk(OfyPost, Speaker, Line));
	Rig.GameMode->CloseDialogue();
	TestTrue(TEXT("途中で離れると、報告待ちになるが、渡した印は立たない"), Rig.State(OfyQuest) == EEvsQuestState::Completed && !Rig.Progress->HasFlag(Done));
	TestTrue(TEXT("使いは報告を受けない"), Rig.TalkAll(OfyMessenger).Contains(TEXT("まだ北の岸")) && Rig.State(OfyQuest) == EEvsQuestState::Completed);
	TestTrue(TEXT("杭をもう一度調べて、最後まで進める"), Rig.TalkAll(OfyPost).Contains(TEXT("最初の客")) && Rig.Progress->HasFlag(Done));
	const FString Report = Rig.TalkAll(OfyMessenger);
	TestTrue(TEXT("報告できる"), Report.Contains(TEXT("両岸に一隻ずつ")) && Rig.State(OfyQuest) == EEvsQuestState::Rewarded);
	TestFalse(TEXT("報告の文に「報酬」が出ない"), Report.Contains(TEXT("報酬")));
	TestFalse(TEXT("「物語が進んだ」のお知らせが出ない"), OfyHas(Rig.Notices(), TEXT("物語が進んだ")));
	Rig.Close(*this);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsOfyNoRewardTest, "Evs.Game.OldFerry.NoReward", OfyFlags)
bool FEvsOfyNoRewardTest::RunTest(const FString& Parameters)
{
	FEvsQuestDef Def;
	TestFalse(TEXT("どれも無ければ、報酬は無い"), EvsQuest::HasReward(Def));
	Def.RewardGold = 1;
	TestTrue(TEXT("お金だけでも報酬"), EvsQuest::HasReward(Def));
	Def.RewardGold = 0;
	Def.RewardExp = 1;
	TestTrue(TEXT("経験値だけでも報酬"), EvsQuest::HasReward(Def));
	Def.RewardExp = 0;
	Def.RewardItem = TEXT("potion");
	Def.RewardItemCount = 1;
	TestTrue(TEXT("品だけでも報酬"), EvsQuest::HasReward(Def));

	FOfyRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	FString Message;
	TestTrue(TEXT("うける"), Rig.Quest->Accept(OfyQuest));
	Rig.Quest->NotifyTalk(OfyPost);
	TestTrue(TEXT("報告できる"), Rig.Quest->Report(OfyQuest, Message));
	TestEqual(TEXT("報酬の無い報告の文"), Message, FString(TEXT("クエスト報告：両岸の渡し舟")));
	TestTrue(TEXT("報酬の無いお知らせ"), Rig.Notices().Contains(FString(TEXT("クエスト達成：両岸の渡し舟"))));
	TestFalse(TEXT("お知らせに「報酬」が出ない"), OfyHas(Rig.Notices(), TEXT("報酬")));

	const FName Post(TEXT("q_ch01_post"));
	TestTrue(TEXT("報酬のある依頼をうける"), Rig.Quest->Accept(Post));
	Rig.Quest->NotifyTalk(TEXT("ch01_post"));
	TestTrue(TEXT("報酬のある依頼を報告できる"), Rig.Quest->Report(Post, Message));
	TestEqual(TEXT("報酬のある報告の文は、今までどおり"), Message, FString(TEXT("クエスト報告：杭のしるし（報酬 0 ゴールド）")));
	TestTrue(TEXT("報酬のあるお知らせも、今までどおり"), Rig.Notices().Contains(FString(TEXT("クエスト達成：杭のしるし（報酬 0 ゴールド）"))));
	Rig.Close(*this);
	return true;
}

#endif
