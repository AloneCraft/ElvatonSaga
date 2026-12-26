// 運命の塔（DEC-397）の試験：章の手順、古い記録の読みかえ、町長の種火、火皿と壁画、オルファンの鋼。
// 注意：まとめ読み込みで名前がぶつからないよう、補助の名前には Fat の頭を付ける。
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "EvsChapters.h"
#include "EvsDungeon.h"
#include "EvsDungeonPlacement.h"
#include "EvsEvents.h"
#include "EvsGameFramework.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsTownData.h"
#include "EvsWorldActors.h"
#include "EvsWorldDoc.h"

namespace
{
	const EAutomationTestFlags FatFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
	const FName FatCh05(TEXT("ch05"));
	const FName FatSeed(TEXT("story.ch05_seed"));
	const FName FatLamp(TEXT("story.ch05_lamp"));
	const FName FatSealed(TEXT("story.ragon_sealed"));
	const FName FatWiped(TEXT("story.fate_wiped"));
	const FName FatSteel(TEXT("story.fate_steel"));
	const FName FatFire(TEXT("key_rora_no_hi"));
	const FName FatSword(TEXT("eq_hagane_tsurugi"));
	const FName FatShield(TEXT("eq_hagane_tate"));
	const FName FatMayor(TEXT("folk_mayor"));
	const FName FatBrazier(TEXT("fate_brazier"));
	const FName FatBrazierLit(TEXT("fate_brazier_lit"));
	const FName FatMural(TEXT("fate_mural"));
	const FName FatEnvoy(TEXT("ch05_loran_envoy"));
	const FName FatNoban(TEXT("ch05_loran_noban"));
	const FName FatTowerNoban(TEXT("ch05_tower_noban"));
	const FName FatShop(TEXT("town9_weapon"));
	const TCHAR* FatPanels[] = {
		TEXT("鐘は二度鳴り、橋が落ちる。"),
		TEXT("井戸の底に、星が落ちる。"),
		TEXT("光が、階段を閉じる。"),
		TEXT("ひとりが、門の内に残る。"),
		TEXT("ひとりの名が、石に残る。"),
	};

	constexpr int32 FatPanelCount = UE_ARRAY_COUNT(FatPanels);

	bool FatLoad(FAutomationTestBase& Test, FEvsMasterData& Data)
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

	struct FFatLine
	{
		FName Who;
		FString Text;
	};

	// 本物のイベントを終わりまで進め、出た台詞を返す。
	TArray<FFatLine> FatRun(const FEvsMasterData& Data, const EvsEvent::FContext& C, FName Who)
	{
		TArray<FFatLine> Lines;
		const FEvsEventDef* Event = Data.FindEvent(Who, TEXT("talk"));
		if (!Event)
		{
			return Lines;
		}
		EvsEvent::FRunner Runner;
		FName Speaker;
		FString Text;
		EvsEvent::FRunner::EStop Stop = Runner.Start(*Event, C, Speaker, Text);
		while (Stop == EvsEvent::FRunner::EStop::Line)
		{
			Lines.Add({ Speaker, Text });
			Stop = Runner.Continue(C, Speaker, Text);
		}
		return Lines;
	}

	bool FatSays(const TArray<FFatLine>& Lines, const TCHAR* Part)
	{
		return Lines.ContainsByPredicate([Part](const FFatLine& L) { return L.Text.Contains(Part); });
	}

	bool FatSpeaks(const TArray<FFatLine>& Lines, FName Who)
	{
		return Lines.ContainsByPredicate([Who](const FFatLine& L) { return L.Who == Who; });
	}

	// 5 つの文が、この順に全部出たか。
	bool FatPanelsInOrder(const TArray<FFatLine>& Lines)
	{
		int32 Next = 0;
		for (const FFatLine& L : Lines)
		{
			if (Next < FatPanelCount && L.Text == FatPanels[Next])
			{
				++Next;
			}
		}
		return Next == FatPanelCount;
	}

	void FatTexts(const TArray<FEvsEventCommand>& Block, TArray<FString>& Out)
	{
		for (const FEvsEventCommand& C : Block)
		{
			if (!C.Text.IsEmpty())
			{
				Out.Add(C.Text);
			}
			FatTexts(C.Then, Out);
			FatTexts(C.Else, Out);
			FatTexts(C.Cases, Out);
		}
	}

	// 印・章の進み・持ち物だけを持つ、ゲームの代わり。
	struct FFatGame
	{
		const FEvsMasterData* Data = nullptr;
		TSet<FName> Flags;
		TMap<FName, int32> Items;
		FName Chapter = FatCh05;
		int32 Step = 0;	// 0 が手順 1

		TArray<FFatLine> Talk(FName Who)
		{
			EvsEvent::FContext C;
			C.HasFlag = [this](FName F) { return Flags.Contains(F); };
			C.SetFlag = [this](FName F) { Flags.Add(F); };
			C.ClearFlag = [this](FName F) { Flags.Remove(F); };
			C.HasItem = [this](FName Item) { return Items.FindRef(Item) > 0; };
			C.HasRoom = [this](FName Item) { return Items.FindRef(Item) < EvsInventory::MaxStack; };
			C.AddItem = [this](FName Item, int32 Count) { Items.FindOrAdd(Item) += Count; };
			C.RemoveItem = [this](FName Item, int32 Count) { Items.FindOrAdd(Item) -= Count; };
			C.AtChapter = [this](FName Ch, int32 Number) { return EvsChapter::AtLeast(Data->Chapters, Chapter, Step, Ch, Number); };
			C.PlayCinematic = [](const FEvsEventCommand&) { return false; };	// 映像の資産が無いのと同じ
			return FatRun(*Data, C, Who);
		}

		bool Present(FName Who) const
		{
			const FEvsTalkerDef* T = Data->Scenario.Talkers.FindByPredicate([Who](const FEvsTalkerDef& D) { return D.Id == Who; });
			return T && EvsChapter::IsPresent(Data->Chapters, Chapter, Step, T->From, T->Until, [this](FName F) { return Flags.Contains(F); });
		}

		bool StepDone(int32 Index) const
		{
			const FEvsChapterDef* Def = EvsChapter::Find(Data->Chapters, Chapter);
			return Def && Def->Steps.IsValidIndex(Index)
				&& EvsChapter::IsStepDone(Def->Steps[Index], [this](FName F) { return Flags.Contains(F); }, FVector2D(-100000.0, -100000.0), FVector2D::ZeroVector, true);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsFatStepsTest, "Evs.Game.FateTower.Steps", FatFlags)
bool FEvsFatStepsTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!FatLoad(*this, Data))
	{
		return false;
	}
	const FEvsChapterDef* Five = EvsChapter::Find(Data.Chapters, FatCh05);
	if (!TestNotNull(TEXT("第 5 章がある"), Five) || !TestEqual(TEXT("手順は 6 つ"), Five->Steps.Num(), 6))
	{
		return false;
	}
	TestTrue(TEXT("町長 → 火皿 → 市門の順"), Five->Steps[0].Flags == TArray<FName>({ FatSeed }) && Five->Steps[1].Flags == TArray<FName>({ FatLamp }) && Five->Steps[2].RadiusM > 0.0);

	FFatGame Game;
	Game.Data = &Data;
	Game.Flags = { FatSeed };
	TestTrue(TEXT("種火をもらうと、手順 1 だけが済む"), Game.StepDone(0) && !Game.StepDone(1));
	Game.Flags = { FatLamp };
	TestFalse(TEXT("先に火皿の印があっても、手順 1 は飛ばない"), Game.StepDone(0));
	Game.Flags.Reset();

	const FName GalleriaEnvoy(TEXT("ch05_envoy"));
	for (int32 Step = 0; Step < 3; ++Step)
	{
		Game.Step = Step;
		TestTrue(FString::Printf(TEXT("ガレリアの使いは手順 3 から（手順 %d）"), Step + 1), Game.Present(GalleriaEnvoy) == (Step == 2));
		TestTrue(FString::Printf(TEXT("ローランの使いとノバンは手順 1 だけ（手順 %d）"), Step + 1), Game.Present(FatEnvoy) == (Step == 0) && Game.Present(FatNoban) == (Step == 0));
	}
	auto NoFlag = [](FName) { return false; };
	for (const FEvsDungeonBossDef& Boss : Data.DungeonBosses.Bosses)
	{
		TestTrue(FString::Printf(TEXT("ボス %s は手順 1 から出る"), *Boss.Id.ToString()), EvsChapter::IsPresent(Data.Chapters, FatCh05, 0, Boss.From, FString(), NoFlag));
	}

	FEvsChapterFile Bad = Data.Chapters;
	Bad.Chapters.FindByPredicate([](const FEvsChapterDef& C) { return C.Id == FatCh05; })->Steps[0].Town = TEXT("ローラン");
	TArray<FString> Errors;
	TestTrue(TEXT("行き先の町が ID でない章は断る"), !EvsChapter::Validate(Bad, {}, Errors) && Errors.ContainsByPredicate([](const FString& E) { return E.Contains(TEXT("TWN-")); }));

	// 占い師の行き先：世界の町が要るので、小さな世界で確かめる。
	FTestWorldWrapper Wrapper;
	if (TestTrue(TEXT("試験の世界を作れる"), Wrapper.CreateTestWorld(EWorldType::Game)))
	{
		UWorld* World = Wrapper.GetTestWorld();
		AEvsWorldInfo* Info = World->SpawnActor<AEvsWorldInfo>();
		if (TestNotNull(TEXT("世界情報を置ける"), Info))
		{
			Info->WorldId = Data.Scenario.WorldId;
			FEvsTownAnchor Loran;
			Loran.TownId = TEXT("TWN-000024");
			Loran.Name = TEXT("ローラン");
			Loran.RadiusM = 40.0;
			FEvsTownAnchor Galleria;
			Galleria.TownId = TEXT("TWN-000008");
			Galleria.Name = TEXT("ガレリア");
			Galleria.PlazaM = FVector2D(3000.0, 0.0);
			Galleria.RadiusM = 40.0;
			Info->Towns = { Loran, Galleria };
			Info->StartTownId = Loran.TownId;
			const AEvsGameMode* GameMode = EvsTestParty::BeginPlayWithPair(Wrapper) ? World->GetAuthGameMode<AEvsGameMode>() : nullptr;
			if (TestNotNull(TEXT("進行役"), GameMode))
			{
				TestEqual(TEXT("手順 1 の間、占い師はローランと言う"), GameMode->GetFortunePlaceTownName(*Five, 0), FString(TEXT("ローラン")));
				TestEqual(TEXT("手順 2 の間も、ローランと言う"), GameMode->GetFortunePlaceTownName(*Five, 1), FString(TEXT("ローラン")));
				TestEqual(TEXT("手順 3 からは、ガレリアと言う"), GameMode->GetFortunePlaceTownName(*Five, 2), FString(TEXT("ガレリア")));
			}
		}
	}
	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsFatOldSaveTest, "Evs.Game.FateTower.OldSave", FatFlags)
bool FEvsFatOldSaveTest::RunTest(const FString& Parameters)
{
	// 記録を JSON にして読み直す。bOld なら、版の欄を消して古い記録にする。
	auto Load = [this](const TCHAR* Chapter, int32 Step, bool bOld, FEvsSaveData& Out)
	{
		FEvsSaveData Data;
		FEvsPartyMember& Hero = Data.Roster.Members.AddDefaulted_GetRef();
		Hero.PersonId = 1;
		Hero.Protagonist = true;
		Data.ChapterId = Chapter;
		Data.ChapterStep = Step;
		Data.StoryRevision = EvsSave::CurrentStoryRevision;
		FString Json;
		TestTrue(TEXT("保存の文にできる"), EvsSave::ToJson(Data, Json));
		if (bOld)
		{
			TSharedPtr<FJsonObject> Root;
			const bool bParsed = FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) && Root.IsValid();
			if (!TestTrue(TEXT("保存の文に、版の欄がある"), bParsed && Root->HasField(TEXT("storyRevision"))))
			{
				return false;
			}
			Root->RemoveField(TEXT("storyRevision"));
			Json.Reset();
			FJsonSerializer::Serialize(Root.ToSharedRef(), TJsonWriterFactory<>::Create(&Json));
		}
		FString Error;
		const bool bRead = EvsSave::FromJson(Json, Out, Error);
		return TestTrue(FString::Printf(TEXT("読める：%s"), *Error), bRead);
	};
	const struct { const TCHAR* Chapter; int32 From; int32 To; } Cases[] = {
		{ TEXT("ch05"), 0, 0 }, { TEXT("ch05"), 1, 3 }, { TEXT("ch05"), 3, 5 }, { TEXT("ch05"), 4, 6 },
		{ TEXT("ch04"), 0, 0 }, { TEXT("ch04"), 2, 2 }, { TEXT("ch06"), 0, 0 }, { TEXT("ch06"), 1, 1 },
	};
	for (const auto& Case : Cases)
	{
		const FString Name = FString::Printf(TEXT("古い記録の %s の %d"), Case.Chapter, Case.From);
		FEvsSaveData Read;
		if (!Load(Case.Chapter, Case.From, true, Read))
		{
			continue;
		}
		TestEqual(Name + TEXT(" を読みかえる"), Read.ChapterStep, Case.To);
		TestTrue(Name + TEXT(" の章は変わらず、印も立たない"), Read.ChapterId == FName(Case.Chapter) && Read.Flags.Num() == 0 && Read.StoryRevision == EvsSave::CurrentStoryRevision);
		FString Json;
		FString Error;
		FEvsSaveData Again;
		TestTrue(Name + TEXT(" を保存し直して読める"), EvsSave::ToJson(Read, Json) && EvsSave::FromJson(Json, Again, Error));
		TestEqual(Name + TEXT(" は 2 度足されない"), Again.ChapterStep, Case.To);
		FEvsSaveData Fresh;
		if (Load(Case.Chapter, Case.From, false, Fresh))
		{
			TestEqual(Name + TEXT("：新しい記録なら変わらない"), Fresh.ChapterStep, Case.From);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsFatSeedTest, "Evs.Game.FateTower.Seed", FatFlags)
bool FEvsFatSeedTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!FatLoad(*this, Data))
	{
		return false;
	}
	FFatGame Game;
	Game.Data = &Data;
	Game.Chapter = TEXT("ch04");
	Game.Talk(FatMayor);
	Game.Talk(FatMayor);
	TestFalse(TEXT("第 5 章の前は、種火をもらえない"), Game.Flags.Contains(FatSeed));

	Game.Chapter = FatCh05;
	const TArray<FFatLine> Give = Game.Talk(FatMayor);
	TestTrue(TEXT("種火の会話は 5 つの台詞"), Give.Num() == 5 && Give[0].Who == FatEnvoy && Give[2].Who == FatNoban && Give[4].Text == TEXT("持っておいき。ローラの灯は、分けても減らない"));
	TestTrue(TEXT("種火の印が立つ"), Game.Flags.Contains(FatSeed) && Game.StepDone(0));
	const TArray<FFatLine> Why = Game.Talk(FatMayor);
	TestTrue(TEXT("もう一度話すと、火のいわれ"), Why.Num() == 2 && FatSays(Why, TEXT("ローラという人が")) && FatSays(Why, TEXT("火皿が空のまま")));

	FFatGame Old;
	Old.Data = &Data;
	Old.Chapter = TEXT("ch06");
	const TArray<FFatLine> Alone = Old.Talk(FatMayor);
	TestTrue(TEXT("章の先の記録では、町長だけが話す"), Alone.Num() == 2 && !FatSpeaks(Alone, FatEnvoy) && !FatSpeaks(Alone, FatNoban));
	TestTrue(TEXT("それでも種火をもらえる"), Old.Flags.Contains(FatSeed));

	TArray<FString> Texts;
	for (const FName Who : { FatMayor, FatEnvoy, FatNoban, FatBrazier, FatBrazierLit, FatMural, FatTowerNoban, FName(TEXT("folk_reort")) })
	{
		const FEvsEventDef* Event = Data.FindEvent(Who, TEXT("talk"));
		if (TestTrue(FString::Printf(TEXT("%s の会話がある"), *Who.ToString()), Event != nullptr))
		{
			FatTexts(Event->Do, Texts);
		}
	}
	for (const TCHAR* Secret : { TEXT("ラゴン"), TEXT("トマ"), TEXT("神殿の神官") })
	{
		TestFalse(FString::Printf(TEXT("台詞に「%s」は出ない"), Secret), Texts.ContainsByPredicate([Secret](const FString& S) { return S.Contains(Secret); }));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsFatLampTest, "Evs.Game.FateTower.Lamp", FatFlags)
bool FEvsFatLampTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!FatLoad(*this, Data))
	{
		return false;
	}
	FFatGame Game;
	Game.Data = &Data;
	Game.Step = 1;
	TestTrue(TEXT("はじめは空の火皿だけがある"), Game.Present(FatBrazier) && !Game.Present(FatBrazierLit) && !Game.Present(FatMural) && !Game.Present(FatTowerNoban));
	TestEqual(TEXT("種火が無いと、地の文 1 つだけ"), Game.Talk(FatBrazier).Num(), 1);
	TestTrue(TEXT("種火が無いと、何も起きない"), Game.Flags.Num() == 0 && Game.Items.Num() == 0);

	Game.Flags.Add(FatSeed);
	TestTrue(TEXT("種火をもらうと、塔にノバンがいる"), Game.Present(FatTowerNoban));
	const TArray<FFatLine> Lines = Game.Talk(FatBrazier);
	TestTrue(TEXT("5 つの文が、この順に出る"), FatPanelsInOrder(Lines));
	TestTrue(TEXT("ノバンと主人公が話す"), FatSpeaks(Lines, FatTowerNoban) && FatSays(Lines, TEXT("絵には、荷車を押す人が描いてない")));
	TestEqual(TEXT("ローラのひが 1 つ増える"), Game.Items.FindRef(FatFire), 1);
	TestTrue(TEXT("印が立ち、手順が済む"), Game.Flags.Contains(FatLamp) && Game.StepDone(1));
	TestTrue(TEXT("火皿が燃える姿に替わり、壁画を読める"), !Game.Present(FatBrazier) && Game.Present(FatBrazierLit) && Game.Present(FatMural));
	Game.Talk(FatBrazierLit);
	TestEqual(TEXT("2 つ目のローラのひは手に入らない"), Game.Items.FindRef(FatFire), 1);

	const TArray<FFatLine> Before = Game.Talk(FatMural);
	TestTrue(TEXT("封印の前は、5 つの文だけ"), Before.Num() == 5 && FatPanelsInOrder(Before) && !FatSays(Before, TEXT("王子")) && !Game.Flags.Contains(FatWiped));
	Game.Flags.Add(FatSealed);
	const TArray<FFatLine> Wipe = Game.Talk(FatMural);
	TestTrue(TEXT("封印のあとは、すすをぬぐえる"), FatSays(Wipe, TEXT("王子の顔が現れた")) && FatSays(Wipe, TEXT("おまえだったのか")) && Game.Flags.Contains(FatWiped));
	const TArray<FFatLine> After = Game.Talk(FatMural);
	TestTrue(TEXT("ぬぐうのは 1 度だけ"), FatPanelsInOrder(After) && FatSays(After, TEXT("あの王子の顔だ")) && !FatSays(After, TEXT("ぬぐった")));

	FFatGame Old;
	Old.Data = &Data;
	Old.Chapter = TEXT("ch06");
	Old.Flags = { FatSeed };
	TestFalse(TEXT("章の先の記録では、塔にノバンがいない"), Old.Present(FatTowerNoban));
	const TArray<FFatLine> Late = Old.Talk(FatBrazier);
	TestTrue(TEXT("章の先の記録でも、ともせる"), FatPanelsInOrder(Late) && Old.Items.FindRef(FatFire) == 1 && Old.Flags.Contains(FatLamp));
	TestFalse(TEXT("いないノバンは話さない"), FatSpeaks(Late, FatTowerNoban));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsFatPlaceTest, "Evs.Game.FateTower.Place", FatFlags)
bool FEvsFatPlaceTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	FEvsWorldDoc Doc;
	TArray<FString> Errors;
	if (!FatLoad(*this, Data) || !TestTrue(TEXT("世界 W1 を読める"), EvsWorldDocIO::Load(FPaths::ProjectDir() / TEXT("WorldData/W1"), Doc, Errors)))
	{
		return false;
	}
	const FEvsWorldDungeon* Tower = Doc.Dungeons.Dungeons.FindByPredicate([](const FEvsWorldDungeon& D) { return D.Key == TEXT("tower_unmei"); });
	FVector2D FarM;
	if (!TestNotNull(TEXT("運命の塔がある"), Tower) || !TestTrue(TEXT("奥の部屋がある"), EvsDungeonPlacement::TalkerSpot(Tower->Layout, TEXT("far"), FarM)))
	{
		return false;
	}
	TMap<FIntPoint, FString> Used;
	for (const FEvsWorldChest& Chest : Tower->Chests)
	{
		Used.Add(EvsDungeon::CellAtM(Tower->Layout, Chest.Center), Chest.Id);
	}
	for (const FEvsWorldGimmick& Gimmick : Tower->Gimmicks)
	{
		Used.Add(FIntPoint(Gimmick.Col, Gimmick.Row), Gimmick.Id);
	}
	for (const FName Who : { FatBrazier, FatMural, FatTowerNoban })
	{
		const FEvsTalkerDef* Talker = Data.Scenario.Talkers.FindByPredicate([Who](const FEvsTalkerDef& T) { return T.Id == Who; });
		if (!TestTrue(FString::Printf(TEXT("%s は塔の奥にいる"), *Who.ToString()), Talker && Talker->Dungeon == TEXT("tower_unmei") && Talker->Spot == TEXT("far")))
		{
			continue;
		}
		const FIntPoint Cell = EvsDungeon::CellAtM(Tower->Layout, FarM + Talker->Location);
		// 部屋の床（'.'）なら、壁・通路・入口・出口のどれでもない。
		TestTrue(FString::Printf(TEXT("%s のマス（列 %d・行 %d）は床"), *Talker->Name, Cell.X, Cell.Y), EvsDungeon::CellAt(Tower->Layout, Cell.X, Cell.Y) == EvsDungeon::Room);
		const FString* Other = Used.Find(Cell);
		TestTrue(FString::Printf(TEXT("%s は %s と重ならない"), *Talker->Name, Other ? **Other : TEXT("ほか")), Other == nullptr);
		Used.Add(Cell, Talker->Name);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsFatSteelTest, "Evs.Game.FateTower.Steel", FatFlags)
bool FEvsFatSteelTest::RunTest(const FString& Parameters)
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
	UEvsMasterDataSubsystem* Master = GameInstance->GetSubsystem<UEvsMasterDataSubsystem>();
	UEvsProgressSubsystem* Progress = GameInstance->GetSubsystem<UEvsProgressSubsystem>();
	UEvsInventorySubsystem* Inventory = GameInstance->GetSubsystem<UEvsInventorySubsystem>();
	const FString Slot = UEvsSaveSubsystem::SlotName(0);
	if (!TestTrue(TEXT("要る仕組みがそろう"), GameMode && Master && Progress && Inventory) || !TestTrue(TEXT("自動試験の枠"), Slot.StartsWith(TEXT("autotest_"))))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	const FEvsMasterData& Data = Master->Get();
	TArray<EvsTownData::FTownRef> Towns;
	for (const FEvsTownFacilityDef& Town : Data.Towns.Towns)
	{
		EvsTownData::FTownRef& Ref = Towns.AddDefaulted_GetRef();
		Ref.Id = FName(*FString::Printf(TEXT("FAT-%d"), Town.Tag));
		Ref.Name = Town.Name;
		Ref.PlazaM = FVector2D(Town.Tag * 1000.0, 0.0);
	}
	Master->SetActiveServices(EvsTownData::Build(Data.Towns, Towns, NAME_None, {}).Services);

	EvsEvent::FContext C;
	C.HasFlag = [Progress](FName F) { return Progress->HasFlag(F); };
	C.SetFlag = [Progress](FName F) { Progress->SetFlag(F); };
	C.ClearFlag = [Progress](FName F) { Progress->ClearFlag(F); };
	C.HasItem = [Inventory](FName Item) { return Inventory->GetCount(Item) > 0; };
	C.HasRoom = [Inventory](FName Item) { return Inventory->GetCount(Item) < EvsInventory::MaxStack; };
	C.AddItem = [Inventory](FName Item, int32 Count) { Inventory->AddItem(Item, Count); };
	C.RemoveItem = [Inventory](FName Item, int32 Count) { Inventory->RemoveItem(Item, Count); };
	C.AtChapter = [](FName, int32) { return false; };
	auto TalkReort = [&]() { return FatRun(Data, C, TEXT("folk_reort")); };
	auto Stock = [GameMode](FName ShopId)
	{
		TArray<FName> Ids;
		for (const FEvsItemDef* Item : GameMode->GetShopItems(ShopId))
		{
			Ids.Add(Item->Id);
		}
		return Ids;
	};
	auto SetItems = [Inventory](int32 Fire, int32 Swords)
	{
		FEvsInventoryState State;
		State.Gold = 100000;
		if (Fire > 0)
		{
			State.Items.Add(FatFire, Fire);
		}
		if (Swords > 0)
		{
			State.Items.Add(FatSword, Swords);
		}
		Inventory->SetState(State);
	};
	auto OtherShops = [&]()
	{
		TMap<FName, TArray<FName>> Result;
		for (const FEvsServiceDef& Service : Data.Scenario.Services)
		{
			if (Service.Kind == EEvsServiceKind::Shop && Service.Id != FatShop)
			{
				Result.Add(Service.Id, Stock(Service.Id));
			}
		}
		return Result;
	};

	Progress->SetFlags({});
	SetItems(0, 0);
	const TArray<FName> Before = Stock(FatShop);
	const TMap<FName, TArray<FName>> OthersBefore = OtherShops();
	TestTrue(TEXT("渡す前は、店に鋼が無い"), Before.Num() > 0 && !Before.Contains(FatSword) && !Before.Contains(FatShield));
	FString Message;
	TestFalse(TEXT("渡す前は、並びの後ろを指しても買えない"), GameMode->BuyFromShop(FatShop, Before.Num(), Message));
	TestTrue(TEXT("火が無いと、手がかりだけを話す"), FatSays(TalkReort(), TEXT("ローランの灯なら")) && !Progress->HasFlag(FatSteel));

	SetItems(1, EvsInventory::MaxStack);
	TestTrue(TEXT("剣が 99 本なら断る"), FatSays(TalkReort(), TEXT("荷を空けてから来い")));
	TestTrue(TEXT("断られても、火は減らず印も立たない"), Inventory->GetCount(FatFire) == 1 && Inventory->GetCount(FatSword) == EvsInventory::MaxStack && !Progress->HasFlag(FatSteel));

	SetItems(1, 0);
	TestTrue(TEXT("火を渡せる"), FatSays(TalkReort(), TEXT("これなら鋼が打てる")));
	TestTrue(TEXT("火が 1 つ減り、剣が 1 本増える"), Inventory->GetCount(FatFire) == 0 && Inventory->GetCount(FatSword) == 1 && Progress->HasFlag(FatSteel));
	TArray<FName> Expected = Before;
	Expected.Append({ FatSword, FatShield });
	TestTrue(TEXT("鋼の 2 品が、並びの後ろに出る"), Stock(FatShop) == Expected);
	TalkReort();
	TestEqual(TEXT("もう一度話しても、剣は増えない"), Inventory->GetCount(FatSword), 1);
	TestTrue(FString::Printf(TEXT("店でも買える：%s"), *Message), GameMode->BuyFromShop(FatShop, Before.Num(), Message) && Inventory->GetCount(FatSword) == 2);
	TestTrue(TEXT("ほかの店の品は変わらない"), OthersBefore.Num() > 0 && OthersBefore.OrderIndependentCompareEqual(OtherShops()));

	TestTrue(FString::Printf(TEXT("保存できる：%s"), *Message), GameMode->SaveToSlotIndex(0, Message));
	FString Json;
	TSharedPtr<FJsonObject> Root;
	int32 Revision = 0;
	TestTrue(TEXT("記録に、手順の並びの版が入る"), FFileHelper::LoadFileToString(Json, *UEvsSaveSubsystem::GetSlotPath(Slot))
		&& FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) && Root.IsValid()
		&& Root->TryGetNumberField(TEXT("storyRevision"), Revision) && Revision == EvsSave::CurrentStoryRevision);
	Progress->SetFlags({});
	TestTrue(TEXT("印が無ければ、並ばない"), Stock(FatShop) == Before);
	TestTrue(FString::Printf(TEXT("読める：%s"), *Message), GameMode->LoadFromSlotIndex(0, Message));
	TestTrue(TEXT("読んでも、並んだまま"), Stock(FatShop) == Expected);
	IFileManager::Get().Delete(*UEvsSaveSubsystem::GetSlotPath(Slot), false, true, true);
	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsFatStockRuleTest, "Evs.Game.FateTower.StockRule", FatFlags)
bool FEvsFatStockRuleTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!FatLoad(*this, Data))
	{
		return false;
	}
	const int32 Orphan = Data.Towns.Towns.IndexOfByPredicate([](const FEvsTownFacilityDef& T) { return T.Tag == 9; });
	const int32 NoShop = Data.Towns.Towns.IndexOfByPredicate([](const FEvsTownFacilityDef& T) { return T.WeaponShop.Num() == 0; });
	if (!TestTrue(TEXT("オルファンと、武器屋の無い町がある"), Orphan != INDEX_NONE && NoShop != INDEX_NONE))
	{
		return false;
	}
	auto Refuses = [&](const TCHAR* What, int32 Town, FName Flag, const TArray<FName>& Items)
	{
		FEvsTownFile File = Data.Towns;
		File.Towns[Town].WeaponShopAfter.Flag = Flag;
		File.Towns[Town].WeaponShopAfter.Items = Items;
		TArray<FString> Errors;
		TestFalse(What, EvsTownData::Validate(File, Data.Items, Data.People, Errors));
	};
	TArray<FString> Errors;
	TestTrue(TEXT("本物の表は通る"), EvsTownData::Validate(Data.Towns, Data.Items, Data.People, Errors));
	Refuses(TEXT("無い品を断る"), Orphan, FatSteel, { FName(TEXT("eq_no_such")) });
	Refuses(TEXT("はじめから並ぶ品との重なりを断る"), Orphan, FatSteel, { Data.Towns.Towns[Orphan].WeaponShop[0] });
	Refuses(TEXT("武器屋の無い町を断る"), NoShop, FatSteel, { FatSword });
	Refuses(TEXT("空の印を断る"), Orphan, NAME_None, { FatSword });
	Refuses(TEXT("story. で始まらない印を断る"), Orphan, TEXT("fate_steel"), { FatSword });
	Refuses(TEXT("品の無い印を断る"), Orphan, FatSteel, {});
	return true;
}

#endif
