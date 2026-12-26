// 章の手順で渡す品（giveItems）と、読む品（いいつたえのしょ。books.json）の試験。
// 注意：まとめ読み込みで名前がぶつからないよう、補助の名前には Bok の頭を付ける。
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "EvsBookData.h"
#include "EvsChapters.h"
#include "EvsGameFramework.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsScreenFlowSubsystem.h"
#include "EvsUnitSubsystem.h"

namespace
{
	const EAutomationTestFlags BokFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
	const FName BokOne(TEXT("key_iitsutae_1"));
	const FName BokTwo(TEXT("key_iitsutae_2"));
	const FName BokThree(TEXT("key_iitsutae_3"));

	bool BokLoad(FAutomationTestBase& Test, FEvsMasterData& Data)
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

	struct FBokRig
	{
		FTestWorldWrapper Wrapper;
		UWorld* World = nullptr;
		AEvsGameMode* GameMode = nullptr;
		UEvsUnitSubsystem* Units = nullptr;
		UEvsScreenFlowSubsystem* Flow = nullptr;
		UEvsMasterDataSubsystem* Master = nullptr;
		UEvsPartySubsystem* Party = nullptr;
		UEvsInventorySubsystem* Inventory = nullptr;
		UEvsProgressSubsystem* Progress = nullptr;
		UEvsNoticeSubsystem* Notice = nullptr;
		FString Message;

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
			UGameInstance* Instance = World->GetGameInstance();
			GameMode = World->GetAuthGameMode<AEvsGameMode>();
			Units = World->GetSubsystem<UEvsUnitSubsystem>();
			Flow = World->GetSubsystem<UEvsScreenFlowSubsystem>();
			Master = Instance ? Instance->GetSubsystem<UEvsMasterDataSubsystem>() : nullptr;
			Party = Instance ? Instance->GetSubsystem<UEvsPartySubsystem>() : nullptr;
			Inventory = Instance ? Instance->GetSubsystem<UEvsInventorySubsystem>() : nullptr;
			Progress = Instance ? Instance->GetSubsystem<UEvsProgressSubsystem>() : nullptr;
			Notice = Instance ? Instance->GetSubsystem<UEvsNoticeSubsystem>() : nullptr;
			if (!Test.TestTrue(TEXT("要る仕組みがそろう"), GameMode && Units && Flow && Master && Party && Inventory && Progress && Notice))
			{
				Close(Test);
				return false;
			}
			SetState(TEXT("ch01"), 0, {});
			Inventory->SetState(FEvsInventoryState());
			return true;
		}
		void Close(FAutomationTestBase& Test)
		{
			IFileManager::Get().Delete(*SlotPath(), false, true, true);
			Wrapper.ForwardErrorMessages(&Test);
			Wrapper.DestroyTestWorld(true);
		}
		static FString SlotPath() { return UEvsSaveSubsystem::GetSlotPath(UEvsSaveSubsystem::SlotName(0)); }
		void SetState(FName Chapter, int32 Step, const TArray<FName>& Flags)
		{
			Progress->ChapterId = Chapter;
			Progress->ChapterStep = Step;
			Progress->SetFlags(Flags);
		}
		bool Reload() { return GameMode->SaveToSlotIndex(0, Message) && GameMode->LoadFromSlotIndex(0, Message); }
		// 持っている 3 冊の数を「1,0,0」の形で返す。
		FString Books() const
		{
			return FString::Printf(TEXT("%d,%d,%d"), Inventory->GetCount(BokOne), Inventory->GetCount(BokTwo), Inventory->GetCount(BokThree));
		}
		int32 BookNotices() const
		{
			TArray<FString> Lines;
			Notice->GetRecent(50, Lines);
			return Lines.FilterByPredicate([](const FString& L) { return L.Contains(TEXT("いいつたえのしょ")); }).Num();
		}
		// 持ち物の画面でその品を選んで使う。
		bool Use(FName ItemId)
		{
			const TArray<const FEvsItemDef*> Owned = EvsInventoryView::Owned(Inventory->GetState(), Master->Get().Items);
			const int32 Index = Owned.IndexOfByPredicate([ItemId](const FEvsItemDef* Item) { return Item->Id == ItemId; });
			Party->SetItemCursor(Index, Owned.Num());
			Message = TEXT("前の文");
			return Index != INDEX_NONE && GameMode->UseSelectedItem(Message);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsBokGiftRulesTest, "Evs.Game.Chapter.Gifts", BokFlags)
bool FEvsBokGiftRulesTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!BokLoad(*this, Data))
	{
		return false;
	}
	TSet<FName> Flags;
	auto Given = [&](FName Chapter, int32 Step)
	{
		TArray<FName> Ids;
		EvsChapter::CollectGifts(Data.Chapters, Chapter, Step, [&Flags](FName F) { return Flags.Contains(F); }, Ids);
		return Ids;
	};
	using FIds = TArray<FName>;
	TestTrue(TEXT("始めは何も渡さない"), Given(TEXT("ch01"), 0) == FIds());
	TestTrue(TEXT("第 4 章の最後の手順の前は、まだ"), Given(TEXT("ch04"), 6) == FIds());
	TestTrue(TEXT("第 4 章を終えるとⅠ"), Given(TEXT("ch04"), 7) == FIds({ BokOne }) && Given(TEXT("ch05"), 0) == FIds({ BokOne }) && Given(TEXT("ch06"), 2) == FIds({ BokOne }));
	TestTrue(TEXT("第 6 章を終えるとⅡ"), Given(TEXT("ch06"), 3) == FIds({ BokOne, BokTwo }) && Given(TEXT("ch08"), 2) == FIds({ BokOne, BokTwo }));
	TestTrue(TEXT("第 8 章を終えるとⅢ"), Given(TEXT("ch08"), 3) == FIds({ BokOne, BokTwo, BokThree }));
	TestTrue(TEXT("知らない章では集めない"), Given(TEXT("ch99"), 5) == FIds());
	// 3 冊とも、章の最後の手順で、ノバンが渡す。
	for (const TCHAR* Id : { TEXT("ch04"), TEXT("ch06"), TEXT("ch08") })
	{
		const FEvsChapterDef* Chapter = EvsChapter::Find(Data.Chapters, Id);
		TestTrue(FString::Printf(TEXT("%s の最後の手順で、ノバンが 1 冊渡す"), Id), Chapter && Chapter->Steps.Num() > 0 && Chapter->Steps.Last().GiveItems.Num() == 1 && Chapter->Steps.Last().GiveFrom == TEXT("ノバン"));
	}

	TArray<FString> Errors;
	TestTrue(TEXT("実データの渡す品に誤りが無い"), EvsChapter::ValidateGifts(Data.Chapters, Data.Items, Errors) && Errors.Num() == 0);
	auto Bad = [&](FName Item, const TCHAR* Part)
	{
		FEvsChapterFile File = Data.Chapters;
		File.Chapters[0].Strands.AddDefaulted_GetRef().Steps.AddDefaulted_GetRef().GiveItems = { Item };
		TArray<FString> E;
		TestTrue(FString::Printf(TEXT("%s は誤り"), Part), !EvsChapter::ValidateGifts(File, Data.Items, E) && E.Num() == 1 && E[0].Contains(Part));
	};
	Bad(TEXT("no_such_item"), TEXT("items.json に無い品"));
	Bad(TEXT("potion"), TEXT("貴重品でない品"));
	Bad(BokOne, TEXT("ほかの手順でも渡す品"));
	FEvsChapterFile OnlyFrom = Data.Chapters;
	OnlyFrom.Chapters[0].Steps[0].GiveFrom = TEXT("ノバン");
	TestFalse(TEXT("品が無いのに giveFrom だけは誤り"), EvsChapter::ValidateGifts(OnlyFrom, Data.Items, Errors));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsBokDataTest, "Evs.Game.Book.Data", BokFlags)
bool FEvsBokDataTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!BokLoad(*this, Data))
	{
		return false;
	}
	for (const FName Id : { BokOne, BokTwo, BokThree })
	{
		const FEvsBookDef* Book = EvsBook::Find(Data.Books, Id);
		if (TestNotNull(FString::Printf(TEXT("%s を読める"), *Id.ToString()), Book))
		{
			TestFalse(TEXT("行方の分からない人のことは書かない"), Book->Pages.ContainsByPredicate([](const FString& P) { return P.Contains(TEXT("トマ")); }));
		}
	}
	TestNull(TEXT("ほかの品は、読む品ではない"), EvsBook::Find(Data.Books, TEXT("potion")));

	auto Passes = [&Data](TFunctionRef<void(FEvsBookFile&)> Change)
	{
		FEvsBookFile File = Data.Books;
		Change(File);
		TArray<FString> Errors;
		return EvsBook::Validate(File, Data.Items, Errors) && Errors.Num() == 0;
	};
	TestTrue(TEXT("いまの表は通る"), Passes([](FEvsBookFile&) {}));
	TestTrue(TEXT("空の表も通る"), Passes([](FEvsBookFile& F) { F.Books.Reset(); }));
	TestFalse(TEXT("断る：無い品"), Passes([](FEvsBookFile& F) { F.Books[0].Item = TEXT("no_such_item"); }));
	TestFalse(TEXT("断る：貴重品でない品"), Passes([](FEvsBookFile& F) { F.Books[0].Item = TEXT("potion"); }));
	TestFalse(TEXT("断る：同じ品が 2 つ"), Passes([](FEvsBookFile& F) { F.Books[0].Item = BokTwo; }));
	TestFalse(TEXT("断る：本文が無い"), Passes([](FEvsBookFile& F) { F.Books[0].Pages.Reset(); }));
	TestFalse(TEXT("断る：空の文"), Passes([](FEvsBookFile& F) { F.Books[0].Pages.Add(TEXT("　")); }));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsBokGiveTest, "Evs.Game.Book.Give", BokFlags)
bool FEvsBokGiveTest::RunTest(const FString& Parameters)
{
	FBokRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	Rig.SetState(TEXT("ch04"), 6, {});
	TestFalse(TEXT("使いの話を聞く前は、手順が済まない"), Rig.GameMode->UpdateChapter(Rig.Units->GetLeaderLocation()));
	TestEqual(TEXT("まだ持っていない"), Rig.Books(), FString(TEXT("0,0,0")));
	Rig.Progress->SetFlag(TEXT("story.ch04_envoy"));
	TestTrue(TEXT("第 4 章を終える"), Rig.GameMode->UpdateChapter(Rig.Units->GetLeaderLocation()));
	TestEqual(TEXT("Ⅰだけを受け取る"), Rig.Books(), FString(TEXT("1,0,0")));
	TArray<FString> Lines;
	Rig.Notice->GetRecent(50, Lines);
	TestTrue(TEXT("だれから何を受け取ったかを知らせる"), Lines.Contains(FString(TEXT("ノバン から いいつたえのしょ Ⅰ を受け取った"))));
	TestEqual(TEXT("同じ品は、もう渡さない"), Rig.GameMode->GiveChapterItems({ BokOne }, FString(), true), 0);
	Rig.GameMode->CloseDialogue();
	TestTrue(TEXT("記録して読んでも 1 冊で、お知らせも増えない"), Rig.Reload() && Rig.Books() == TEXT("1,0,0") && Rig.BookNotices() == 1);
	Rig.Inventory->RemoveItem(BokOne, 1);
	TestTrue(TEXT("渡したあとに無くなった品は、読み込みで戻らない"), Rig.Reload() && Rig.Books() == TEXT("0,0,0"));

	// この仕組みができる前の記録：渡した印が無い。
	Rig.SetState(TEXT("ch08"), 3, {});
	Rig.Inventory->SetState(FEvsInventoryState());
	TestTrue(TEXT("終えたあとの古い記録には、3 冊が入る"), Rig.Reload() && Rig.Books() == TEXT("1,1,1"));
	TestEqual(TEXT("読み込みで足した分は、知らせない"), Rig.BookNotices(), 1);
	Rig.SetState(TEXT("ch06"), 1, {});
	Rig.Inventory->SetState(FEvsInventoryState());
	Rig.Inventory->AddItem(BokOne, 1);
	TestTrue(TEXT("もう持っている品は増えず、先の品は入らない"), Rig.Reload() && Rig.Books() == TEXT("1,0,0") && Rig.Progress->HasFlag(EvsChapter::GiftFlag(BokOne)));
	Rig.SetState(TEXT("ch01"), 0, {});
	Rig.Inventory->SetState(FEvsInventoryState());
	TestTrue(TEXT("始めの記録には入らない"), Rig.Reload() && Rig.Books() == TEXT("0,0,0"));
	Rig.Close(*this);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsBokReadTest, "Evs.Game.Book.Read", BokFlags)
bool FEvsBokReadTest::RunTest(const FString& Parameters)
{
	FBokRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	const FEvsBookDef* Book = EvsBook::Find(Rig.Master->Get().Books, BokTwo);
	if (!TestNotNull(TEXT("本文がある"), Book))
	{
		Rig.Close(*this);
		return false;
	}
	TestFalse(TEXT("持っていない本は読めない"), Rig.GameMode->ReadBook(BokTwo, Rig.Message) || Rig.GameMode->IsDialogueOpen());
	Rig.Inventory->AddItem(BokOne, 1);
	Rig.Inventory->AddItem(BokTwo, 1);
	TestTrue(TEXT("持ち物の画面を開く"), Rig.Flow->OpenMenu(EEvsMenuTab::Items));
	TestTrue(TEXT("選ぶと読める"), Rig.Use(BokTwo));
	TestTrue(TEXT("お知らせの文は出さない"), Rig.Message.IsEmpty());
	TestTrue(TEXT("持ち物の画面が閉じて、会話の窓が開く"), Rig.Flow->GetState().Screen != EEvsScreen::Menu && Rig.GameMode->IsDialogueOpen());
	TArray<FString> Shown;
	for (const EvsTalkWindow::FLine& Line : Rig.GameMode->GetDialogueHistory())
	{
		if (Line.Speaker == TEXT("いいつたえのしょ Ⅱ"))
		{
			Shown.Add(Line.Text);
		}
	}
	TestTrue(TEXT("選んだ本の名前で、本文が順に出る"), Shown == Book->Pages);
	TestTrue(TEXT("読んでいる間は、ほかの本を開けない"), !Rig.GameMode->ReadBook(BokOne, Rig.Message) && !Rig.Message.IsEmpty());

	double Time = FPlatformTime::Seconds() + 10.0;
	int32 Guard = 0;
	while (Rig.GameMode->IsDialogueOpen() && Guard++ < 100)
	{
		Time += 10.0;
		Rig.GameMode->AdvanceDialogue(Time);
	}
	TestFalse(TEXT("最後まで送ると閉じる"), Rig.GameMode->IsDialogueOpen());
	TestEqual(TEXT("読んでも減らない"), Rig.Books(), FString(TEXT("1,1,0")));
	TestTrue(TEXT("何度でも読める"), Rig.Use(BokTwo) && Rig.GameMode->IsDialogueOpen());
	Rig.GameMode->CloseDialogue();
	Rig.Close(*this);
	return true;
}

#endif
