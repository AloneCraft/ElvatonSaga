// アルデラ（世界の文書では「ラゴン城」）の試験：画面に出す名前（DEC-364）、店の品（DEC-363(3)）、時期ごとの台詞（DEC-360(4)）。
// 注意：まとめ読み込みで名前がぶつからないよう、補助の名前には Ald の頭を付ける。
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Tests/AutomationCommon.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "EvsChapters.h"
#include "EvsEvents.h"
#include "EvsGameFramework.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsTownData.h"
#include "EvsWorldActors.h"

namespace
{
	const EAutomationTestFlags AldFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
	const FName AldTown(TEXT("TWN-001602"));
	const FName AldKing(TEXT("lagon_king"));
	const FName AldPermit(TEXT("q_lagon_permit"));
	const FName AldSealed(TEXT("story.ragon_sealed"));
	const TCHAR* const AldWorldName = TEXT("ラゴン城");
	const TCHAR* const AldShownName = TEXT("アルデラ");

	bool AldLoad(FAutomationTestBase& Test, FEvsMasterData& Data)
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

	const FEvsTownFacilityDef* AldFind(const FEvsTownFile& File)
	{
		return File.Towns.FindByPredicate([](const FEvsTownFacilityDef& T) { return T.Tag == 60; });
	}

	// アルデラだけがある世界の施設。
	TArray<FEvsServiceDef> AldServices(const FEvsTownFile& File, const TCHAR* WorldName, const FVector2D& PlazaM, const TArray<FVector2D>& InnDoorsM)
	{
		EvsTownData::FTownRef Ref;
		Ref.Id = AldTown;
		Ref.Name = WorldName;
		Ref.PlazaM = PlazaM;
		Ref.InnDoorsM = InnDoorsM;
		return EvsTownData::Build(File, { Ref }, AldTown, {}).Services;
	}

	const FEvsServiceDef* AldService(const TArray<FEvsServiceDef>& Services, const TCHAR* Id)
	{
		const FName Wanted(Id);
		return Services.FindByPredicate([Wanted](const FEvsServiceDef& S) { return S.Id == Wanted; });
	}

	// 印・章の進み・頼み事の進みだけを持つ、ゲームの代わり。台本は本物の GameData/events を使う。
	struct FAldGame
	{
		enum class EPermit : uint8 { None, Accepted, Ready, Done };
		const FEvsMasterData* Data = nullptr;
		TSet<FName> Flags;
		FName Chapter = TEXT("ch08");
		int32 Step = 0;	// 0 が手順 1
		EPermit Permit = EPermit::None;

		FString Talk(FName Who)
		{
			const FEvsEventDef* Event = Data->FindEvent(Who, TEXT("talk"));
			if (!Event)
			{
				return FString();
			}
			EvsEvent::FContext C;
			C.HasFlag = [this](FName F) { return Flags.Contains(F); };
			C.SetFlag = [this](FName F) { Flags.Add(F); };
			C.ClearFlag = [this](FName F) { Flags.Remove(F); };
			C.AtChapter = [this](FName Ch, int32 Number) { return EvsChapter::AtLeast(Data->Chapters, Chapter, Step, Ch, Number); };
			C.CanOffer = [this](FName Quest) { return Quest == AldPermit && Permit == EPermit::None; };
			C.CanReport = [this](FName Quest) { return Quest == AldPermit && Permit == EPermit::Ready; };
			C.Offer = [](FName, FString& Out) { Out = TEXT("（頼み事）"); return true; };
			C.Report = [this](FName Quest, FString& Out)
			{
				Permit = EPermit::Done;
				Flags.Add(EvsQuest::DoneFlagName(Quest));
				Out = TEXT("（お礼）");
				return true;
			};
			TArray<FString> Lines;
			EvsEvent::FRunner Runner;
			FName Speaker;
			FString Text;
			EvsEvent::FRunner::EStop Stop = Runner.Start(*Event, C, Speaker, Text);
			while (Stop == EvsEvent::FRunner::EStop::Line || Stop == EvsEvent::FRunner::EStop::WaitOffer)
			{
				Lines.Add(Text);
				if (Stop == EvsEvent::FRunner::EStop::WaitOffer)
				{
					Permit = EPermit::Accepted;
					Stop = Runner.Decide(true, C, Speaker, Text);
				}
				else
				{
					Stop = Runner.Continue(C, Speaker, Text);
				}
			}
			return FString::Join(Lines, TEXT("\n"));
		}
	};

	// 3 つの時期：0 = 第 8 章の途中まで、1 = 第 8 章のあと、2 = 影を封じたあと。
	FAldGame AldAt(const FEvsMasterData& Data, int32 Period)
	{
		FAldGame Game;
		Game.Data = &Data;
		const FEvsChapterDef* Eight = EvsChapter::Find(Data.Chapters, TEXT("ch08"));
		const int32 Steps = Eight ? Eight->Steps.Num() : 0;
		Game.Step = Period == 0 ? Steps - 1 : Steps;	// 最後の手順の途中／章を終えた
		if (Period == 2)
		{
			Game.Flags.Add(AldSealed);
		}
		return Game;
	}

	TArray<FName> AldPeople(const FEvsMasterData& Data)
	{
		TArray<FName> People;
		for (const FEvsTalkerDef& Talker : Data.Scenario.Talkers)
		{
			if (Talker.NearService == FName(TEXT("town60_inn")))
			{
				People.Add(Talker.Id);
			}
		}
		return People;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsAldNameTest, "Evs.Game.Aldera.Name", AldFlags)
bool FEvsAldNameTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!AldLoad(*this, Data))
	{
		return false;
	}
	const FEvsTownFacilityDef* Town = AldFind(Data.Towns);
	if (!TestNotNull(TEXT("札 60 の町がある"), Town))
	{
		return false;
	}
	TestEqual(TEXT("画面に出す名前"), EvsTownData::ShownName(*Town), FString(AldShownName));
	TestTrue(TEXT("いまの世界の名前で照合できる"), EvsTownData::NameMatches(*Town, AldWorldName));
	TestTrue(TEXT("世界の名前があとでアルデラに変わっても照合できる"), EvsTownData::NameMatches(*Town, AldShownName));
	TestFalse(TEXT("空の名前は合わない"), EvsTownData::NameMatches(*Town, FString()));
	TestEqual(TEXT("世界の名前から引く"), EvsTownData::ShownTownName(Data.Towns, AldWorldName), FString(AldShownName));
	TestEqual(TEXT("データに無い町は、世界の名前のまま"), EvsTownData::ShownTownName(Data.Towns, TEXT("どこかの町")), FString(TEXT("どこかの町")));
	TestEqual(TEXT("町のデータが空なら、世界の名前のまま"), EvsTownData::ShownTownName(FEvsTownFile(), AldWorldName), FString(AldWorldName));
	for (const FEvsTownFacilityDef& Other : Data.Towns.Towns)
	{
		if (Other.Tag != 60)
		{
			TestEqual(TEXT("ほかの町の名前は変わらない"), EvsTownData::ShownTownName(Data.Towns, Other.Name), Other.Name);
		}
	}

	for (const TCHAR* WorldName : { AldWorldName, AldShownName })
	{
		const TArray<FEvsServiceDef> Services = AldServices(Data.Towns, WorldName, FVector2D::ZeroVector, {});
		TestEqual(FString::Printf(TEXT("世界の名前が%sでも、施設は 4 つ"), WorldName), Services.Num(), 4);
		for (const FEvsServiceDef& Service : Services)
		{
			TestTrue(FString::Printf(TEXT("施設「%s」の名前はアルデラで始まる"), *Service.Name), Service.Name.StartsWith(AldShownName));
		}
	}

	// 人・頼み事・章・台本の文に、もとの名前が出ない。
	const FEvsTalkerDef* King = Data.Scenario.Talkers.FindByPredicate([](const FEvsTalkerDef& T) { return T.Id == AldKing; });
	TestTrue(TEXT("老王の名前"), King && King->Name == TEXT("アルデラの老王"));
	for (const TCHAR* File : { TEXT("scenario_minimal.json"), TEXT("quests.json"), TEXT("chapters.json"), TEXT("battle_talk.json"), TEXT("items.json"), TEXT("people.json") })
	{
		FString Text;
		TestTrue(FString::Printf(TEXT("%s を読める"), File), FFileHelper::LoadFileToString(Text, *(UEvsMasterDataSubsystem::GetGameDataDirectory() / File)));
		TestFalse(FString::Printf(TEXT("%s に「ラゴン城」が無い"), File), Text.Contains(AldWorldName));
	}
	for (const FEvsEventDef& Event : Data.Events)
	{
		TestFalse(FString::Printf(TEXT("%s に「ラゴン城」が無い"), *Event.File), EvsEvent::ToJson(Event).Contains(AldWorldName));
	}

	// 検査：画面の名前が、ほかの町と重なる・空白だけなら断る。
	auto Check = [&Data](int32 Tag, const TCHAR* Shown)
	{
		FEvsTownFile File = Data.Towns;
		File.Towns.FindByPredicate([Tag](const FEvsTownFacilityDef& T) { return T.Tag == Tag; })->DisplayName = Shown;
		TArray<FString> Errors;
		return EvsTownData::Validate(File, Data.Items, Data.People, Errors);
	};
	TestFalse(TEXT("ほかの町の名前と重なれば断る"), Check(60, TEXT("ミレト")));
	TestFalse(TEXT("ほかの町の画面の名前と重なっても断る"), Check(39, AldShownName));
	TestFalse(TEXT("空白だけなら断る"), Check(60, TEXT(" ")));
	TestTrue(TEXT("空なら、もとの名前を使う"), Check(60, TEXT("")));
	TestTrue(TEXT("もとの名前と同じでもよい"), Check(60, AldWorldName));
	return true;
}

// 世界のレベルで始めたとき：町の名前・笛とフライの行き先（古い記録の町の ID も）・店。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsAldInGameTest, "Evs.Game.Aldera.InGame", AldFlags)
bool FEvsAldInGameTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper Wrapper;
	if (TestTrue(TEXT("試験の世界を作れる"), Wrapper.CreateTestWorld(EWorldType::Game)))
	{
		UWorld* World = Wrapper.GetTestWorld();
		UEvsMasterDataSubsystem* Master = World->GetGameInstance()->GetSubsystem<UEvsMasterDataSubsystem>();
		UEvsProgressSubsystem* Progress = World->GetGameInstance()->GetSubsystem<UEvsProgressSubsystem>();
		AEvsWorldInfo* Info = World->SpawnActor<AEvsWorldInfo>();
		if (TestTrue(TEXT("要る仕組みがそろう"), Info && Master && Progress))
		{
			Info->WorldId = Master->Get().Scenario.WorldId;
			FEvsTownAnchor Start;
			Start.TownId = TEXT("TWN-000801");
			Start.Name = TEXT("サイナス城下");
			Start.RadiusM = 40.0;
			FEvsTownAnchor Aldera;
			Aldera.TownId = AldTown.ToString();
			Aldera.Name = AldWorldName;
			Aldera.PlazaM = FVector2D(3000.0, 0.0);
			Aldera.RadiusM = 60.0;
			Info->Towns = { Start, Aldera };
			Info->StartTownId = Start.TownId;
			const AEvsGameMode* GameMode = Wrapper.BeginPlayInTestWorld() ? World->GetAuthGameMode<AEvsGameMode>() : nullptr;
			if (TestNotNull(TEXT("進行役"), GameMode))
			{
				TestEqual(TEXT("町の名前"), GameMode->GetTownName(AldTown), FString(AldShownName));
				TestEqual(TEXT("ほかの町の名前は変わらない"), GameMode->GetTownName(TEXT("TWN-000801")), FString(TEXT("サイナス城下")));
				Progress->SetFlag(TEXT("town.flute.TWN-001602"));
				Progress->SetFlag(TEXT("town.fly.TWN-001602"));
				TestEqual(TEXT("笛の行き先"), GameMode->DescribeFluteTown(), FString(AldShownName));
				const TArray<FString> Fly = GameMode->DescribeFlyTowns();
				TestTrue(TEXT("フライの行き先"), Fly.Num() == 1 && Fly[0] == AldShownName);
				TestTrue(TEXT("道具屋に、けむりだまが並ぶ"), GameMode->GetShopItems(TEXT("town60_item")).ContainsByPredicate([](const FEvsItemDef* Item) { return Item && Item->Id == FName(TEXT("ball_kemuri")); }));
				TestEqual(TEXT("武器屋に、7 つ並ぶ"), GameMode->GetShopItems(TEXT("town60_weapon")).Num(), 7);
			}
		}
	}
	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsAldShopTest, "Evs.Game.Aldera.Shops", AldFlags)
bool FEvsAldShopTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!AldLoad(*this, Data))
	{
		return false;
	}
	// 広場と宿の扉：W1 のいまの形（段々の町の中心から m。広場はいちばん上の段、宿は下の段）と、扉が無い世界。
	const FVector2D PlazaM(-27.43, 35.66);
	const TArray<FVector2D> DoorsM = { FVector2D(14.85, 19.63) };
	for (const bool bDoor : { true, false })
	{
		const FString Label = bDoor ? TEXT("W1 の形") : TEXT("宿の扉が無い世界");
		const TArray<FEvsServiceDef> Services = AldServices(Data.Towns, AldWorldName, PlazaM, bDoor ? DoorsM : TArray<FVector2D>());
		const FEvsServiceDef* Inn = AldService(Services, TEXT("town60_inn"));
		const FEvsServiceDef* Item = AldService(Services, TEXT("town60_item"));
		const FEvsServiceDef* Weapon = AldService(Services, TEXT("town60_weapon"));
		const FEvsServiceDef* Vault = AldService(Services, TEXT("town60_vault"));
		if (!TestTrue(Label + TEXT("：宿・道具屋・武器屋・保管所がある"), Inn && Item && Weapon && Vault))
		{
			continue;
		}
		TestTrue(Label + TEXT("：施設の種類"), Inn->Kind == EEvsServiceKind::Inn && Item->Kind == EEvsServiceKind::Shop && Weapon->Kind == EEvsServiceKind::Shop && Vault->Kind == EEvsServiceKind::SoulVault);
		TestEqual(Label + TEXT("：宿代はサーラと同じ"), Inn->Price, Data.Towns.Towns.FindByPredicate([](const FEvsTownFacilityDef& T) { return T.Tag == 6; })->InnPrice);
		TestTrue(Label + TEXT("：道具屋の品"), Item->Items == TArray<FName>{ TEXT("potion"), TEXT("antidote"), TEXT("ball_adan"), TEXT("ball_kemuri"), TEXT("ball_boa"), TEXT("tool_kagi") });
		TestTrue(Label + TEXT("：武器屋の品"), Weapon->Items == TArray<FName>{ TEXT("eq_sword"), TEXT("eq_katana"), TEXT("eq_ruby_tsue"), TEXT("eq_uroko_yoroi"), TEXT("eq_mahou_tate"), TEXT("eq_mahou_fuudo"), TEXT("eq_seinaru_manto") });
		TArray<FString> Errors;
		TestTrue(Label + TEXT("：品は全部あり、値段が付いている"), EvsServices::ValidateStock(Services, Data.Items, Data.People, Errors) && Errors.Num() == 0);

		// 宿の場所は、店を足す前と同じ（王と 14 人は宿からのずれで立つ）。
		FEvsTownFile InnOnly = Data.Towns;
		FEvsTownFacilityDef* Town = InnOnly.Towns.FindByPredicate([](const FEvsTownFacilityDef& T) { return T.Tag == 60; });
		Town->Facilities = { TEXT("Inn") };
		const TArray<FEvsServiceDef> Before = AldServices(InnOnly, AldWorldName, PlazaM, bDoor ? DoorsM : TArray<FVector2D>());
		TestTrue(Label + TEXT("：宿は動かない"), Before.Num() == 1 && Before[0].Location.Equals(Inn->Location, 0.01));

		int32 People = 0;
		for (const FEvsTalkerDef& Talker : Data.Scenario.Talkers)
		{
			if (Talker.NearService != Inn->Id)
			{
				continue;
			}
			++People;
			for (const FEvsServiceDef* Shop : { Item, Weapon, Vault })
			{
				TestTrue(FString::Printf(TEXT("%s：%s は %s から 1.8m より離れている"), *Label, *Talker.Id.ToString(), *Shop->Name), FVector2D::Distance(Inn->Location + Talker.Location, Shop->Location) > 1.8);
			}
		}
		TestEqual(Label + TEXT("：宿のそばに王と 14 人"), People, 15);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsAldKingTest, "Evs.Game.Aldera.King", AldFlags)
bool FEvsAldKingTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!AldLoad(*this, Data))
	{
		return false;
	}
	const FString Truth = TEXT("王子は自ら闇とともに眠った。父の名で呼ばれる日が来ても、われらは真を守る");
	TSet<FString> Seen;
	for (int32 Period = 0; Period < 3; ++Period)
	{
		const FString Label = FString::Printf(TEXT("時期 %d"), Period);
		FAldGame Game = AldAt(Data, Period);
		TestEqual(Label + TEXT("：初めは頼み事"), Game.Talk(AldKing), FString(TEXT("（頼み事）")));
		TestTrue(Label + TEXT("：頼み事を受けられる"), Game.Permit == FAldGame::EPermit::Accepted);
		const FString Waiting = Game.Talk(AldKing);
		TestTrue(Label + TEXT("：途中は、身を清める話を聞ける"), Waiting.Contains(TEXT("身を きよめ")));
		Game.Permit = FAldGame::EPermit::Ready;
		TestTrue(Label + TEXT("：報告できる"), Game.Talk(AldKing).Contains(TEXT("（お礼）")) && Game.Permit == FAldGame::EPermit::Done);
		const FString After = Game.Talk(AldKing);
		for (const FString& Text : { Waiting, After })
		{
			bool bTwice = false;
			Seen.Add(Text, &bTwice);
			TestTrue(Label + TEXT("：台詞があり、ほかの時期と違う"), !Text.IsEmpty() && !bTwice);
			TestEqual(Label + TEXT("：王子の話は、第 8 章のあとだけ"), Text.Contains(TEXT("王子")) || Text.Contains(TEXT("ラゴン")), Period > 0);
			TestEqual(Label + TEXT("：後の世へ真を守る話"), Text.Contains(Truth), Period == 1);
			TestEqual(Label + TEXT("：影をしずめた礼"), Text.Contains(TEXT("礼を 言うぞ")) && Text.Contains(TEXT("澄みわたって")), Period == 2);
		}
		TestEqual(Label + TEXT("：もう 1 度話しても同じ"), Game.Talk(AldKing), After);
	}
	// 初めの章でも、第 8 章の途中と同じ台詞。
	FAldGame First = AldAt(Data, 0);
	First.Chapter = TEXT("ch01");
	First.Step = 0;
	First.Permit = FAldGame::EPermit::Accepted;
	FAldGame Eight = AldAt(Data, 0);
	Eight.Permit = FAldGame::EPermit::Accepted;
	TestEqual(TEXT("第 1 章でも同じ"), First.Talk(AldKing), Eight.Talk(AldKing));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsAldPeopleTest, "Evs.Game.Aldera.People", AldFlags)
bool FEvsAldPeopleTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!AldLoad(*this, Data))
	{
		return false;
	}
	const TArray<FName> People = AldPeople(Data);
	TestEqual(TEXT("王と町の人は 15 人"), People.Num(), 15);
	const TSet<FName> Changing = { FName(TEXT("lagon_01")), FName(TEXT("lagon_05")), FName(TEXT("lagon_07")) };
	for (const FName Who : People)
	{
		if (Who == AldKing)
		{
			continue;
		}
		TSet<FString> Lines;
		for (int32 Period = 0; Period < 3; ++Period)
		{
			FAldGame Game = AldAt(Data, Period);
			const FString Text = Game.Talk(Who);
			TestFalse(FString::Printf(TEXT("%s：時期 %d に台詞がある"), *Who.ToString(), Period), Text.IsEmpty());
			if (Period == 0)
			{
				TestFalse(FString::Printf(TEXT("%s：第 8 章の前は、王子の眠りを話さない"), *Who.ToString()), Text.Contains(TEXT("ラゴン")));
			}
			Lines.Add(Text);
		}
		TestEqual(FString::Printf(TEXT("%s：台詞の数"), *Who.ToString()), Lines.Num(), Changing.Contains(Who) ? 3 : 1);
	}
	FAldGame Gate = AldAt(Data, 0);
	TestTrue(TEXT("門番は、町の名前を言う"), Gate.Talk(TEXT("lagon_14")).Contains(AldShownName));
	return true;
}

#endif
