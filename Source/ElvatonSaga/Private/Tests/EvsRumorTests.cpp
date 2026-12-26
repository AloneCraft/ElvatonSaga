// うわさの広がり（DEC-349(13)・433。手引き 46）の試験：日数の数え方、データの検査、町の人の台詞、ゲームの中での日の残し方と宿の一言。
// 注意：まとめ読み込みで名前がぶつからないよう、補助の名前には Rum の頭を付ける。
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "EvsEvents.h"
#include "EvsGameFramework.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsRumor.h"
#include "EvsTownData.h"

namespace
{
	const EAutomationTestFlags RumFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
	const FName RumBridge(TEXT("story.ch04_pin"));				// 橋の夜（留め具を抜いた）
	const FName RumLatonia(TEXT("story.ch04_envoy"));			// ラトニアの陥落（第 4 章の終わり）
	const FName RumDecree(TEXT("story.folk_sinas_decree"));	// サイナス王のお触れ
	constexpr int32 RumOkeanos = 56;	// 霧で行き来が絶えた町の札

	bool RumLoad(FAutomationTestBase& Test, FEvsMasterData& Data)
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

	// 出来事を起こした日と今日だけを持つ、ゲームの代わり。
	struct FRumGame
	{
		const FEvsMasterData* Data = nullptr;
		TArray<FName> Marks;
		int32 Today = 0;

		void Happen(FName Flag)
		{
			Marks.AddUnique(Flag);
			if (const FName Mark = EvsRumor::DayMark(Data->Rumors, Flag, Today); !Mark.IsNone())
			{
				Marks.AddUnique(Mark);
			}
		}

		TArray<FString> Talk(const TCHAR* Who) const
		{
			TArray<FString> Lines;
			const FEvsEventDef* Event = Data->FindEvent(FName(Who), TEXT("talk"));
			if (!Event)
			{
				return Lines;
			}
			EvsEvent::FContext C;
			C.HasFlag = [this](FName F) { return EvsRumor::IsTownFlag(F) ? EvsRumor::HasReached(Data->Rumors, F, Marks, Today) : Marks.Contains(F); };
			C.SetFlag = [](FName) {};
			C.HasItem = [](FName) { return false; };
			C.AtChapter = [](FName, int32) { return false; };
			EvsEvent::FRunner Runner;
			FName Speaker;
			FString Text;
			for (EvsEvent::FRunner::EStop Stop = Runner.Start(*Event, C, Speaker, Text); Stop == EvsEvent::FRunner::EStop::Line; Stop = Runner.Continue(C, Speaker, Text))
			{
				Lines.Add(Text);
			}
			return Lines;
		}
	};

	void RumDeleteSlots()
	{
		for (int32 Index = 0; Index < EvsSave::SlotCount; ++Index)
		{
			IFileManager::Get().Delete(*UEvsSaveSubsystem::GetSlotPath(UEvsSaveSubsystem::SlotName(Index)), false, true, true);
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsRumRulesTest, "Evs.Game.Rumor.Rules", RumFlags)
bool FEvsRumRulesTest::RunTest(const FString& Parameters)
{
	FEvsRumorFile File;
	FEvsRumorDef& Rumor = File.Rumors.AddDefaulted_GetRef();
	Rumor.Id = TEXT("test");
	Rumor.Flag = TEXT("story.test_happened");
	FEvsRumorTownDef Near;
	Near.Tag = 3;
	Near.Name = TEXT("近い町");
	Near.Days = 1;
	FEvsRumorTownDef Far;
	Far.Tag = 30;
	Far.Name = TEXT("遠い町");
	Far.Days = 3;
	Rumor.Towns = { Near, Far };
	TArray<FEvsTownFacilityDef> Towns;
	Towns.AddDefaulted_GetRef().Tag = 3;
	Towns[0].Name = Near.Name;
	Towns.AddDefaulted_GetRef().Tag = 30;
	Towns[1].Name = Far.Name;

	const FName Source = Rumor.Flag;
	const FName NearFlag = EvsRumor::TownFlag(TEXT("test"), 3);
	const FName FarFlag = EvsRumor::TownFlag(TEXT("test"), 30);
	TestEqual(TEXT("町の印の形"), FarFlag, FName(TEXT("story.rumor_test_town30")));
	TestTrue(TEXT("町の印だけを、町の印と見る"), EvsRumor::IsTownFlag(NearFlag) && !EvsRumor::IsTownFlag(Source) && !EvsRumor::IsTownFlag(NAME_None));
	TestTrue(TEXT("うわさの元でない印には、日を残さない"), EvsRumor::DayMark(File, TEXT("story.other"), 5).IsNone() && EvsRumor::DayMark(File, NAME_None, 5).IsNone());

	const TArray<FName> Marks = { TEXT("rumor.day.other.1"), Source, EvsRumor::DayMark(File, Source, 12) };
	auto Reached = [&](FName Flag, int32 Today) { return EvsRumor::HasReached(File, Flag, Marks, Today); };
	TestFalse(TEXT("起きる前は、どの町も知らない"), EvsRumor::HasReached(File, NearFlag, {}, 100));
	TestTrue(TEXT("近い町は、その日は知らず、次の日に知る"), !Reached(NearFlag, 12) && Reached(NearFlag, 13) && Reached(NearFlag, 500));
	TestTrue(TEXT("遠い町は、2 日後は知らず、3 日後に知る"), !Reached(FarFlag, 14) && Reached(FarFlag, 15));
	TestTrue(TEXT("日の印の無い古い記録では、もう知っている"), EvsRumor::HasReached(File, NearFlag, { Source }, 0) && EvsRumor::HasReached(File, FarFlag, { Source }, 0));
	TestFalse(TEXT("表に無い町・無いうわさ・形の違う印は、伝わらない"), Reached(EvsRumor::TownFlag(TEXT("test"), 56), 500) || Reached(EvsRumor::TownFlag(TEXT("none"), 3), 500) || Reached(TEXT("story.rumor_test"), 500));

	auto Inn = [&](const TCHAR* Service, int32 Today) { return EvsRumor::HasReachedService(File, Source, Service, Marks, Today); };
	TestTrue(TEXT("施設の町の札で決める"), Inn(TEXT("town3_inn"), 13) && !Inn(TEXT("town30_inn"), 13) && Inn(TEXT("town30_inn"), 15) && !Inn(TEXT("town56_inn"), 500));
	TestTrue(TEXT("町の札の無い施設は、起きていれば知っている"), Inn(TEXT("inn_a"), 12) && !EvsRumor::HasReachedService(File, Source, TEXT("inn_a"), {}, 500));

	// 検査：正しい表は通り、1 か所ずつ壊すと断る。
	TArray<FString> Errors;
	TestTrue(TEXT("正しい表は通る"), EvsRumor::Validate(File, Towns, Errors) && EvsRumor::ValidateLinks(File, { Source }, Errors) && Errors.Num() == 0);
	auto Broken = [&](TFunctionRef<void(FEvsRumorFile&)> Break)
	{
		FEvsRumorFile Copy = File;
		Break(Copy);
		TArray<FString> Found;
		return !EvsRumor::Validate(Copy, Towns, Found) && Found.Num() > 0;
	};
	TestTrue(TEXT("0 日は断る"), Broken([](FEvsRumorFile& F) { F.Rumors[0].Towns[0].Days = 0; }));
	TestTrue(TEXT("4 日は断る"), Broken([](FEvsRumorFile& F) { F.Rumors[0].Towns[0].Days = 4; }));
	TestTrue(TEXT("無い札は断る"), Broken([](FEvsRumorFile& F) { F.Rumors[0].Towns[0].Tag = 4; }));
	TestTrue(TEXT("札と名前の食い違いは断る"), Broken([](FEvsRumorFile& F) { F.Rumors[0].Towns[0].Name = TEXT("遠い町"); }));
	TestTrue(TEXT("同じ町が 2 つなら断る"), Broken([](FEvsRumorFile& F) { const FEvsRumorTownDef Same = F.Rumors[0].Towns[0]; F.Rumors[0].Towns.Add(Same); }));
	TestTrue(TEXT("同じうわさが 2 つなら断る"), Broken([](FEvsRumorFile& F) { const FEvsRumorDef Same = F.Rumors[0]; F.Rumors.Add(Same); }));
	TestTrue(TEXT("町が無ければ断る"), Broken([](FEvsRumorFile& F) { F.Rumors[0].Towns.Reset(); }));
	TestTrue(TEXT("id の形が違えば断る"), Broken([](FEvsRumorFile& F) { F.Rumors[0].Id = TEXT("a_town3"); }));
	TestTrue(TEXT("元の印が story. で始まらなければ断る"), Broken([](FEvsRumorFile& F) { F.Rumors[0].Flag = TEXT("quest.x"); }));
	TestFalse(TEXT("元の印を立てるイベントが無ければ断る"), EvsRumor::ValidateLinks(File, {}, Errors));
	TestFalse(TEXT("町の印をイベントが立てていれば断る"), EvsRumor::ValidateLinks(File, { Source, NearFlag }, Errors));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsRumDataTest, "Evs.Game.Rumor.Data", RumFlags)
bool FEvsRumDataTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!RumLoad(*this, Data))
	{
		return false;
	}
	TestEqual(TEXT("うわさは 3 つ"), Data.Rumors.Rumors.Num(), 3);
	for (const FName Source : { RumBridge, RumLatonia, RumDecree })
	{
		const FEvsRumorDef* Rumor = Data.Rumors.Rumors.FindByPredicate([Source](const FEvsRumorDef& R) { return R.Flag == Source; });
		if (!TestNotNull(FString::Printf(TEXT("%s のうわさがある"), *Source.ToString()), Rumor))
		{
			continue;
		}
		bool bNear = false;
		bool bFar = false;
		for (const FEvsTownFacilityDef& Town : Data.Towns.Towns)
		{
			const FEvsRumorTownDef* Row = Rumor->Towns.FindByPredicate([&Town](const FEvsRumorTownDef& T) { return T.Tag == Town.Tag; });
			TestEqual(FString::Printf(TEXT("%s：%s は、霧の中の町のほかは伝わる"), *Rumor->Title, *Town.Name), Row != nullptr, Town.Tag != RumOkeanos);
			if (Row)
			{
				TestTrue(FString::Printf(TEXT("%s：%s は 1 日か 3 日"), *Rumor->Title, *Town.Name), Row->Days == 1 || Row->Days == 3);
				bNear |= Row->Days == 1;
				bFar |= Row->Days == 3;
			}
		}
		TestTrue(FString::Printf(TEXT("%s：近い町も遠い町もある"), *Rumor->Title), bNear && bFar);
	}
	return true;
}

// 町の人の台詞：起きた日は変わらず、近い町は次の日、遠い町は 3 日後に話す。話は町によって少し違う。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsRumSpreadTest, "Evs.Game.Rumor.Spread", RumFlags)
bool FEvsRumSpreadTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!RumLoad(*this, Data))
	{
		return false;
	}
	struct FTeller
	{
		FName Source;
		const TCHAR* Who;
		int32 Days;
		const TCHAR* Word;	// うわさの台詞にある言葉
	};
	const FTeller Tellers[] = {
		{ RumBridge, TEXT("folk_vesca"), 1, TEXT("サイナスの橋") },
		{ RumBridge, TEXT("folk_kald"), 3, TEXT("橋が丸ごと") },
		{ RumBridge, TEXT("folk_zora_4"), 3, TEXT("橋が真っ二つ") },
		{ RumLatonia, TEXT("folk_nevra"), 1, TEXT("ラトニアの都") },
		{ RumLatonia, TEXT("poet_ish"), 1, TEXT("ラトニアの 都") },
		{ RumLatonia, TEXT("folk_rovan"), 3, TEXT("ラトニアの都") },
		{ RumLatonia, TEXT("poet_arcasas"), 3, TEXT("東の 都") },
	};
	TSet<FString> Told;
	for (const FTeller& Teller : Tellers)
	{
		FRumGame Game;
		Game.Data = &Data;
		Game.Today = 20;
		const TArray<FString> Usual = Game.Talk(Teller.Who);
		TestTrue(FString::Printf(TEXT("%s は、起きる前はいつもの話だけ"), Teller.Who), Usual.Num() > 0 && !Usual.ContainsByPredicate([&Teller](const FString& L) { return L.Contains(Teller.Word); }));
		Game.Happen(Teller.Source);
		for (int32 Day = 0; Day < Teller.Days; ++Day)
		{
			Game.Today = 20 + Day;
			TestTrue(FString::Printf(TEXT("%s は、%d 日後はまだ知らない"), Teller.Who, Day), Game.Talk(Teller.Who) == Usual);
		}
		Game.Today = 20 + Teller.Days;
		TArray<FString> After = Game.Talk(Teller.Who);
		if (TestEqual(FString::Printf(TEXT("%s は、%d 日後に 1 つ多く話す"), Teller.Who, Teller.Days), After.Num(), Usual.Num() + 1))
		{
			TestTrue(FString::Printf(TEXT("%s は、先にうわさの話をする"), Teller.Who), After[0].Contains(Teller.Word));
			bool bSame = false;
			Told.Add(After[0], &bSame);
			TestFalse(FString::Printf(TEXT("%s の話は、ほかの町と違う"), Teller.Who), bSame);
			After.RemoveAt(0);
			TestTrue(FString::Printf(TEXT("%s の、いつもの話は消えない"), Teller.Who), After == Usual);
		}
		// 第 4 章で名が明かされる前の話なので、主人公の名を出さない。
		TestFalse(FString::Printf(TEXT("%s は、主人公の名を言わない"), Teller.Who), Game.Talk(Teller.Who).ContainsByPredicate([](const FString& L) { return L.Contains(TEXT("レオン")); }));
	}
	// 新しい話が伝わると、前の話はしない。伝わるまでは、前の話をする。
	FRumGame Kald;
	Kald.Data = &Data;
	Kald.Happen(RumBridge);
	Kald.Today = 10;
	const TArray<FString> Bridge = Kald.Talk(TEXT("folk_kald"));
	Kald.Happen(RumDecree);
	Kald.Today = 12;
	TestTrue(TEXT("お触れが伝わるまでは、橋の話"), Bridge.Num() == 2 && Kald.Talk(TEXT("folk_kald")) == Bridge);
	Kald.Today = 13;
	const TArray<FString> Decree = Kald.Talk(TEXT("folk_kald"));
	TestTrue(TEXT("お触れが伝わると、お触れの話だけ"), Decree.Num() == 2 && Decree[0].Contains(TEXT("お触れ")) && Decree[1] == Bridge[1]);
	return true;
}

// ゲームの中：イベントが印を立てた日が残り、日がたつと条件が変わり、保存した印から戻しても同じ。宿の一言も町ごと。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsRumWorldTest, "Evs.Game.Rumor.World", RumFlags)
bool FEvsRumWorldTest::RunTest(const FString& Parameters)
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
	UEvsMasterDataSubsystem* Master = GameInstance ? GameInstance->GetSubsystem<UEvsMasterDataSubsystem>() : nullptr;
	UEvsProgressSubsystem* Progress = GameInstance ? GameInstance->GetSubsystem<UEvsProgressSubsystem>() : nullptr;
	UEvsInventorySubsystem* Inventory = GameInstance ? GameInstance->GetSubsystem<UEvsInventorySubsystem>() : nullptr;
	FEvsEventTrial Trial;
	TArray<FEvsEventError> ParseErrors;
	const bool bParsed = EvsEvent::Parse(TEXT(
		"{ \"id\": \"ev_rum\", \"start\": { \"by\": [\"talk\"], \"who\": \"talker_a\" }, \"do\": [\n"
		"  { \"flag\": \"story.folk_sinas_decree\" },\n"
		"  { \"if\": \"story.rumor_decree_town39\", \"then\": [ { \"say\": \"a\", \"text\": \"聞いた\" } ], \"else\": [ { \"say\": \"b\", \"text\": \"知らない\" } ] }\n"
		"] }\n"), TEXT("ev_rum.event.json"), Trial.Event, ParseErrors);
	if (TestTrue(TEXT("ゲームの仕組みと試しのイベントがある"), GameMode && Master && Progress && Inventory && bParsed))
	{
		RumDeleteSlots();
		auto Say = [&]()
		{
			FString Error;
			const bool bStarted = GameMode->StartEventTrial(Trial, Error);
			TestTrue(FString::Printf(TEXT("イベントを流せる：%s"), *Error), bStarted);
			const FString Last = GameMode->GetDialogueHistory().Num() > 0 ? GameMode->GetDialogueHistory().Last().Text : FString();
			GameMode->CloseDialogue();
			return Last;
		};
		auto DayMarks = [&]()
		{
			TArray<FName> All;
			Progress->GetFlags(All);
			return All.FilterByPredicate([](const FName& Mark) { return Mark.ToString().StartsWith(TEXT("rumor.day.")); });
		};
		Say();	// 初めの 1 回は、題名の画面から遊びを始めることがある（日と印が初めに戻る）
		Progress->SetFlags({});
		Progress->DayIndex = 7;
		TestEqual(TEXT("起きた日は、遠い町は知らない"), Say(), FString(TEXT("知らない")));
		TestTrue(TEXT("起きた日が 1 つ残る"), DayMarks() == TArray<FName>({ FName(TEXT("rumor.day.decree.7")) }));
		Progress->DayIndex = 9;
		TestEqual(TEXT("2 日後も知らない"), Say(), FString(TEXT("知らない")));
		Progress->DayIndex = 10;
		TestEqual(TEXT("3 日後に知る"), Say(), FString(TEXT("聞いた")));
		TestTrue(TEXT("もう一度流しても、起きた日は変わらない"), DayMarks() == TArray<FName>({ FName(TEXT("rumor.day.decree.7")) }));
		TArray<FName> Saved;
		Progress->GetFlags(Saved);
		Progress->SetFlags({});
		Progress->SetFlags(Saved);
		Progress->DayIndex = 9;
		TestEqual(TEXT("保存する印から戻しても、日の数え方は同じ"), Say(), FString(TEXT("知らない")));
		TestTrue(TEXT("物語の進み具合には数えない"), EvsDialogue::CountStoryFlags(Saved) == 1);
		Progress->ClearFlag(TEXT("rumor.day.decree.7"));
		TestEqual(TEXT("日の無い古い記録では、もう知っている"), Say(), FString(TEXT("聞いた")));

		// 宿の一言：ローラン（札 25）は 1 日、ガレリア（札 8）は 3 日。
		TArray<EvsTownData::FTownRef> Towns;
		for (const FEvsTownFacilityDef& Town : Master->Get().Towns.Towns)
		{
			EvsTownData::FTownRef& Ref = Towns.AddDefaulted_GetRef();
			Ref.Id = FName(*FString::Printf(TEXT("RUM-%d"), Town.Tag));
			Ref.Name = Town.Name;
			Ref.PlazaM = FVector2D(Town.Tag * 1000.0, 0.0);
		}
		Master->SetActiveServices(EvsTownData::Build(Master->Get().Towns, Towns, NAME_None, {}).Services);
		Progress->SetFlag(TEXT("rumor.day.decree.7"));
		FEvsInventoryState Rich;
		Rich.Gold = 100000;
		Inventory->SetState(Rich);
		auto InnSays = [&](const TCHAR* Inn, int32 Day)
		{
			Progress->DayIndex = Day;
			FString Message;
			const bool bStayed = GameMode->UseService(FName(Inn), Message);
			TestTrue(FString::Printf(TEXT("%s に泊まれる：%s"), Inn, *Message), bStayed);
			return Message.Contains(TEXT("お触れの若者だね"));
		};
		TestFalse(TEXT("ローランの宿は、その日は何も言わない"), InnSays(TEXT("town25_inn"), 7));
		TestTrue(TEXT("ローランの宿は、次の日に声をかける"), InnSays(TEXT("town25_inn"), 8));
		TestFalse(TEXT("ガレリアの宿は、2 日後は何も言わない"), InnSays(TEXT("town8_inn"), 9));
		TestTrue(TEXT("ガレリアの宿は、3 日後に声をかける"), InnSays(TEXT("town8_inn"), 10));
		TestFalse(TEXT("霧の中のオケアノスの宿には、伝わらない"), InnSays(TEXT("town56_inn"), 300));
		RumDeleteSlots();
	}
	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

#endif
