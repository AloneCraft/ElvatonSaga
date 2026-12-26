// エナの椀を渡しで運ぶ挿話（第 4 章で鎧を預けたあと。任意）の受入の試験。画面なし。
// 注意：まとめ読み込みで名前がぶつからないよう、補助の名前には Bwl の頭を付ける。
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "EvsChapters.h"
#include "EvsEvents.h"
#include "EvsGameFramework.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsScreenFlowSubsystem.h"

namespace
{
	const EAutomationTestFlags BwlFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
	const FName BwlQuest(TEXT("q_ch04_bowls"));
	const FName BwlFerry(TEXT("ch04_ferry_s"));
	const FName BwlNorth(TEXT("ch04_ferry_n"));
	const FName BwlEna(TEXT("ch04_ena"));
	const FName BwlGiven(TEXT("story.folk_bowls_given"));
	const FName BwlAskEna(TEXT("story.ch04_boat_ask_ena"));	// 古い舟の手伝いで、エナに頼む番
	const TCHAR* const BwlOfferText = TEXT("持って帰れなかった椀が残ってる");
	const TCHAR* const BwlSceneText = TEXT("水を入れなきゃ、まだ使える");

	bool BwlLoad(FAutomationTestBase& Test, FEvsMasterData& Data)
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

	bool BwlHas(const TArray<FString>& Lines, const TCHAR* Part)
	{
		return Lines.ContainsByPredicate([Part](const FString& L) { return L.Contains(Part); });
	}

	void BwlCollectTexts(const TArray<FEvsEventCommand>& Block, TArray<FString>& Out)
	{
		for (const FEvsEventCommand& C : Block)
		{
			if (!C.Text.IsEmpty())
			{
				Out.Add(C.Text);
			}
			BwlCollectTexts(C.Then, Out);
			BwlCollectTexts(C.Else, Out);
			BwlCollectTexts(C.Cases, Out);
		}
	}

	// 印・章の進み・クエストの記録だけを持つ、ゲームの代わり。イベントは本物の GameData/events を使う。
	struct FBwlGame
	{
		const FEvsMasterData* Data = nullptr;
		TSet<FName> Flags = { FName(TEXT("story.ch04_king")), FName(TEXT("story.ch04_ena")), FName(TEXT("story.ch04_armor")) };	// 鎧を預けたあと
		FEvsQuestLog Log;
		FName LastWarp;
		FName Chapter = TEXT("ch04");
		int32 Step = 6;	// 0 から。6 が手順 7
		bool bAccept = true;
		int32 Offers = 0;

		EEvsQuestState State() const
		{
			const FEvsQuestProgress* P = EvsQuest::Find(Log, BwlQuest);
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
			LastWarp = NAME_None;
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
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsBwlDataTest, "Evs.Game.Bowls.Data", BwlFlags)
bool FEvsBwlDataTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!BwlLoad(*this, Data))
	{
		return false;
	}
	const FEvsQuestDef* Quest = Data.FindQuest(BwlQuest);
	if (!TestNotNull(TEXT("クエストがある"), Quest))
	{
		return false;
	}
	TestTrue(TEXT("南の渡し守が頼み、エナへ届ける。報酬は無い"), Quest->Giver == BwlFerry && Quest->TargetTalker == BwlEna && !EvsQuest::HasReward(*Quest));
	TestTrue(TEXT("届けた印は、お知らせを出さない"), EvsEvent::IsQuietFlag(BwlGiven));
	TArray<FString> Texts = { Quest->Title, Quest->Description };
	const FEvsEventDef* Ferry = Data.FindEvent(BwlFerry, TEXT("talk"));
	const FEvsEventDef* Ena = Data.FindEvent(BwlEna, TEXT("talk"));
	const FEvsEventCommand* Scene = Ena ? EvsEvent::FindIf(*Ena, TEXT("can_report:q_ch04_bowls")) : nullptr;
	const FEvsEventCommand* After = Ena ? EvsEvent::FindIf(*Ena, *BwlGiven.ToString()) : nullptr;
	if (!TestTrue(TEXT("渡し守とエナに会話がある"), Ferry && Scene && After))
	{
		return false;
	}
	BwlCollectTexts(Ferry->Do, Texts);
	BwlCollectTexts(Scene->Then, Texts);
	BwlCollectTexts(After->Then, Texts);
	// エナは礼を言わず、弟の行方も言わない。
	for (const TCHAR* Word : { TEXT("トマ"), TEXT("弟"), TEXT("ありがとう"), TEXT("無事"), TEXT("きっと"), TEXT("報酬") })
	{
		TestFalse(FString::Printf(TEXT("足した会話に「%s」が無い"), Word), BwlHas(Texts, Word));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsBwlFlowTest, "Evs.Game.Bowls.Flow", BwlFlags)
bool FEvsBwlFlowTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!BwlLoad(*this, Data))
	{
		return false;
	}
	const TArray<FString> PlainFerry = { FString(TEXT("北の岸へ渡すよ。乗りな。")) };
	FBwlGame Early;
	Early.Data = &Data;
	Early.Step = 5;
	TestTrue(TEXT("鎧を預けるまでは頼まれず、いつもどおり渡れる"), Early.Talk(BwlFerry) == PlainFerry && Early.Offers == 0 && Early.LastWarp == BwlNorth);

	FBwlGame Game;
	Game.Data = &Data;
	const TArray<FString> EnaBefore = Game.Talk(BwlEna);
	Game.bAccept = false;
	TestTrue(TEXT("鎧を預けると頼まれる"), BwlHas(Game.Talk(BwlFerry), BwlOfferText) && Game.Offers == 1);
	TestTrue(TEXT("ことわっても、北へ渡れる"), Game.State() == EEvsQuestState::Inactive && Game.LastWarp == BwlNorth);
	TestTrue(TEXT("ことわったあとのエナは、いつもどおり"), Game.Talk(BwlEna) == EnaBefore);
	Game.bAccept = true;
	Game.Talk(BwlFerry);
	TestTrue(TEXT("次に話すとまた頼まれ、うけると北へ渡る"), Game.Offers == 2 && Game.State() == EEvsQuestState::Active && Game.LastWarp == BwlNorth);
	TestTrue(TEXT("届ける前にまた話しても、二重に頼まれず渡れる"), Game.Talk(BwlFerry) == PlainFerry && Game.Offers == 2 && Game.LastWarp == BwlNorth);

	const TArray<FString> Scene = Game.Talk(BwlEna);
	TestTrue(TEXT("エナに椀を渡し、ひびの入った一つを受け取る"), BwlHas(Scene, BwlSceneText) && BwlHas(Scene, TEXT("ひびが入ってる")) && Game.Flags.Contains(BwlGiven));
	TestFalse(TEXT("もう一度話しても、受け渡しは繰り返さない"), BwlHas(Game.Talk(BwlEna), BwlSceneText));
	TestTrue(TEXT("渡し守に報告できて、そのまま渡れる"), BwlHas(Game.Talk(BwlFerry), TEXT("渡し賃を受けるのに")) && Game.State() == EEvsQuestState::Rewarded && Game.LastWarp == BwlNorth);
	TestTrue(TEXT("終わったあとは、器が使われていて、もう頼まれない"), BwlHas(Game.Talk(BwlFerry), TEXT("あの器に入れて")) && Game.Offers == 2 && Game.LastWarp == BwlNorth);

	// ガレリアへ行ったあと、決戦の前、物語を終えたあとでも、始めから最後まで遊べる。
	const TPair<const TCHAR*, int32> Later[] = { { TEXT("ch05"), 3 }, { TEXT("ch07"), 0 }, { TEXT("ch08"), 3 } };
	for (const TPair<const TCHAR*, int32>& At : Later)
	{
		FBwlGame Late;
		Late.Data = &Data;
		Late.Chapter = At.Key;
		Late.Step = At.Value;
		Late.Talk(BwlFerry);
		Late.Talk(BwlEna);
		Late.Talk(BwlFerry);
		TestTrue(FString::Printf(TEXT("%s でも遊べる"), At.Key), Late.State() == EEvsQuestState::Rewarded);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsBwlWithBoatTest, "Evs.Game.Bowls.WithBoat", BwlFlags)
bool FEvsBwlWithBoatTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!BwlLoad(*this, Data))
	{
		return false;
	}
	const TCHAR* const ClayText = TEXT("うちの土が持つ");
	const FName Clay(TEXT("story.ch04_boat_clay"));
	// 古い舟の頼みごとと重なっても、両方とも最後まで進む。
	FBwlGame BoatFirst;
	BoatFirst.Data = &Data;
	BoatFirst.Chapter = TEXT("ch05");
	BoatFirst.Step = 0;
	BoatFirst.Flags.Add(BwlAskEna);
	BoatFirst.Talk(BwlFerry);
	TestTrue(TEXT("粘土の話が先に出る"), BwlHas(BoatFirst.Talk(BwlEna), ClayText) && BoatFirst.Flags.Contains(Clay) && !BoatFirst.Flags.Contains(BwlGiven));
	TestTrue(TEXT("椀をまだ渡していないので、渡し守は報告を受けない"), BwlHas(BoatFirst.Talk(BwlFerry), TEXT("まだ窯に着いてない")) && BoatFirst.State() == EEvsQuestState::Completed && BoatFirst.LastWarp == BwlNorth);
	TestTrue(TEXT("次に話すと、椀を渡す"), BwlHas(BoatFirst.Talk(BwlEna), BwlSceneText));
	BoatFirst.Talk(BwlFerry);
	TestTrue(TEXT("報告できる"), BoatFirst.State() == EEvsQuestState::Rewarded);

	FBwlGame Between;
	Between.Data = &Data;
	Between.Chapter = TEXT("ch05");
	Between.Step = 0;
	Between.Talk(BwlFerry);
	Between.Talk(BwlEna);
	Between.Flags.Add(BwlAskEna);
	TestTrue(TEXT("椀を渡したあとに舟を頼まれても、粘土をもらえる"), BwlHas(Between.Talk(BwlEna), ClayText) && Between.Flags.Contains(Clay));
	Between.Talk(BwlFerry);
	TestTrue(TEXT("椀の報告もできる"), Between.State() == EEvsQuestState::Rewarded);

	FBwlGame BowlsFirst;
	BowlsFirst.Data = &Data;
	BowlsFirst.Talk(BwlFerry);
	BowlsFirst.Talk(BwlEna);
	BowlsFirst.Talk(BwlFerry);
	BowlsFirst.Flags.Add(BwlAskEna);
	TestTrue(TEXT("椀を終えたあとでも、粘土をもらえる"), BowlsFirst.State() == EEvsQuestState::Rewarded && BwlHas(BowlsFirst.Talk(BwlEna), ClayText) && BowlsFirst.Flags.Contains(Clay));
	return true;
}

// 本物の会話の窓とクエストで、頼まれてから報告するまで。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsBwlWorldTest, "Evs.Game.Bowls.World", BwlFlags)
bool FEvsBwlWorldTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper Wrapper;
	if (!TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)) || !TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithPair(Wrapper)))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	UWorld* World = Wrapper.GetTestWorld();
	UGameInstance* Instance = World->GetGameInstance();
	AEvsGameMode* GameMode = World->GetAuthGameMode<AEvsGameMode>();
	UEvsScreenFlowSubsystem* Flow = World->GetSubsystem<UEvsScreenFlowSubsystem>();
	UEvsQuestSubsystem* Quest = Instance ? Instance->GetSubsystem<UEvsQuestSubsystem>() : nullptr;
	UEvsProgressSubsystem* Progress = Instance ? Instance->GetSubsystem<UEvsProgressSubsystem>() : nullptr;
	UEvsNoticeSubsystem* Notice = Instance ? Instance->GetSubsystem<UEvsNoticeSubsystem>() : nullptr;
	if (TestTrue(TEXT("要る仕組みがそろう"), GameMode && Flow && Quest && Progress && Notice))
	{
		double Time = FPlatformTime::Seconds() + 10.0;
		// 窓が閉じるか、依頼の画面が開くまで送る。
		auto ReadOn = [&]()
		{
			for (int32 Guard = 0; Guard < 60 && GameMode->IsDialogueOpen() && Flow->GetState().Screen != EEvsScreen::QuestOffer; ++Guard)
			{
				Time += 10.0;
				GameMode->AdvanceDialogue(Time);
			}
		};
		auto TalkAll = [&](FName Who)
		{
			FString Speaker, Line;
			const bool bTalked = GameMode->Talk(Who, Speaker, Line);
			ReadOn();
			return bTalked;
		};
		auto State = [&]()
		{
			const FEvsQuestProgress* P = EvsQuest::Find(Quest->GetLog(), BwlQuest);
			return P ? P->State : EEvsQuestState::Inactive;
		};
		Progress->SetFlags({ FName(TEXT("story.ch04_king")), FName(TEXT("story.ch04_ena")), FName(TEXT("story.ch04_armor")) });
		Progress->ChapterId = TEXT("ch04");
		Progress->ChapterStep = 6;
		FString Message;
		TestTrue(TEXT("渡し守に話すと頼まれ、うけられる"), TalkAll(BwlFerry) && Flow->GetState().OfferQuestId == BwlQuest && GameMode->AcceptQuestOffer(Message));
		ReadOn();
		TestTrue(TEXT("進行中になる"), State() == EEvsQuestState::Active);
		TestTrue(TEXT("エナに渡す"), TalkAll(BwlEna) && Progress->HasFlag(BwlGiven));
		TestTrue(TEXT("報告すると終わる"), TalkAll(BwlFerry) && State() == EEvsQuestState::Rewarded);
		TArray<FString> Lines;
		Notice->GetRecent(50, Lines);
		TestTrue(TEXT("達成を知らせ、「報酬」も「物語が進んだ」も出ない"), Lines.Contains(FString(TEXT("クエスト達成：北へ帰る椀"))) && !BwlHas(Lines, TEXT("報酬")) && !BwlHas(Lines, TEXT("物語が進んだ")));
	}
	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

#endif
