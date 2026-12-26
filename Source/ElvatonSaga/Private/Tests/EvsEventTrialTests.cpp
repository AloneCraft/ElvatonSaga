// イベントの編集画面の「流す」「ここから流す」（DEC-291(5)）の、ゲームの側の試験：途中から進める・試しの印・記録を書かない・イベントの読み直し。
// 注意：まとめ読み込みで名前がぶつからないよう、補助の名前には Etr の頭を付ける。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EvsEvents.h"
#include "EvsGameFramework.h"
#include "EvsGameSubsystems.h"
#include "EvsScreenFlowSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EtrFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	// 命令の並び：印 → もし（台詞 a1・a2／台詞 b1）→ 場合（when の中に c1）→ 台詞 d1。
	const TCHAR* EtrText = TEXT(
		"{\n"
		"  \"id\": \"ev_t\",\n"
		"  \"start\": { \"by\": [\"talk\"], \"who\": \"a\", \"once\": true },\n"
		"  \"do\": [\n"
		"    { \"flag\": \"story.x\" },\n"
		"    { \"if\": \"story.y\", \"then\": [\n"
		"      { \"say\": \"a1\", \"text\": \"a1\" },\n"
		"      { \"say\": \"a2\", \"text\": \"a2\" }\n"
		"    ], \"else\": [ { \"say\": \"b1\", \"text\": \"b1\" } ] },\n"
		"    { \"choose\": [ { \"when\": \"story.z\", \"do\": [ { \"say\": \"c1\", \"text\": \"c1\" } ] } ] },\n"
		"    { \"say\": \"d1\", \"text\": \"d1\" }\n"
		"  ]\n"
		"}\n");

	void EtrDeleteSlots()
	{
		for (int32 Index = 0; Index < EvsSave::SlotCount; ++Index)
		{
			IFileManager::Get().Delete(*UEvsSaveSubsystem::GetSlotPath(UEvsSaveSubsystem::SlotName(Index)), false, true, true);
		}
	}

	bool EtrAnySlot()
	{
		for (int32 Index = 0; Index < EvsSave::SlotCount; ++Index)
		{
			if (IFileManager::Get().FileExists(*UEvsSaveSubsystem::GetSlotPath(UEvsSaveSubsystem::SlotName(Index))))
			{
				return true;
			}
		}
		return false;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEventStartFromTest, "Evs.Game.Event.StartFrom", EtrFlags)
bool FEvsEventStartFromTest::RunTest(const FString& Parameters)
{
	using EStop = EvsEvent::FRunner::EStop;
	FEvsEventDef Event;
	TArray<FEvsEventError> Errors;
	if (!TestTrue(TEXT("試しのイベントを読める"), EvsEvent::Parse(EtrText, TEXT("GameData/events/ev_t.event.json"), Event, Errors) && Event.Do.Num() == 4 && Event.Do[1].Then.Num() == 2 && Event.Do[2].Cases.Num() == 1))
	{
		return false;
	}
	TSet<FName> Flags;
	TMap<FString, bool> Trial;
	EvsEvent::FContext Context;
	Context.HasFlag = [&Flags](FName F) { return Flags.Contains(F); };
	Context.SetFlag = [&Flags](FName F) { Flags.Add(F); };
	Context.TrialCondition = [&Trial](const FString& Cond, bool& bOut)
	{
		const bool* Found = Trial.Find(Cond);
		bOut = Found && *Found;
		return Found != nullptr;
	};
	// From から始めて、出た台詞をつなげる。From が無ければ始めから。
	auto Play = [&](const FEvsEventCommand* From)
	{
		EvsEvent::FRunner Runner;
		FName Who;
		FString Text, Out;
		EStop Stop = EStop::Finished;
		if (!From)
		{
			Stop = Runner.Start(Event, Context, Who, Text);
		}
		else if (!Runner.StartFrom(Event, From->Line, From->Column, Context, Stop, Who, Text))
		{
			return FString(TEXT("始まらない"));
		}
		for (int32 Guard = 0; Guard < 20 && Stop != EStop::Finished; ++Guard)
		{
			TestTrue(TEXT("いま出した命令は、窓に出した台詞の命令"), Runner.GetShown() && Runner.GetShown()->Text == Text);
			Out += Text + TEXT(" ");
			Stop = Runner.Continue(Context, Who, Text);
		}
		TestTrue(TEXT("終わると、いま出している命令は無い"), Runner.GetShown() == nullptr);
		return Out.TrimEnd();
	};
	TestEqual(TEXT("塊の途中から始めると、その塊の残りと、外の続きを流す"), Play(&Event.Do[1].Then[1]), FString(TEXT("a2 d1")));
	TestEqual(TEXT("手前の印も、一度だけの印も立てない"), Flags.Num(), 0);
	TestEqual(TEXT("そうでなければの塊の中から"), Play(&Event.Do[1].Else[0]), FString(TEXT("b1 d1")));
	TestEqual(TEXT("場合を選ぶと、条件によらずその場合の中身から"), Play(&Event.Do[2].Cases[0]), FString(TEXT("c1 d1")));
	TestEqual(TEXT("もしから始めると、条件を見る"), Play(&Event.Do[1]), FString(TEXT("b1 d1")));
	Trial.Add(TEXT("story.y"), true);
	TestEqual(TEXT("試しの印は、立っていない印より優先する"), Play(&Event.Do[1]), FString(TEXT("a1 a2 d1")));
	Flags.Add(TEXT("story.z"));
	Trial.Add(TEXT("story.z"), false);
	TestEqual(TEXT("試しの印で、立っている印を当てはまらないことにもできる"), Play(nullptr), FString(TEXT("a1 a2 d1")));
	TestTrue(TEXT("始めから流せば、印も一度だけの印も立つ"), Flags.Contains(TEXT("story.x")) && Flags.Contains(EvsEvent::OnceFlag(TEXT("ev_t"))));

	FEvsEventCommand Nowhere;
	Nowhere.Line = 99;
	TestEqual(TEXT("無い命令からは始まらない"), Play(&Nowhere), FString(TEXT("始まらない")));
	TestEqual(TEXT("映像の短い名前は、映像の置き場の資産"), EvsEvent::CinematicObjectPath(TEXT("A/SEQ_X")), FString(TEXT("/Game/Evs/Art/Ground/Sequences/A/SEQ_X.SEQ_X")));
	TestEqual(TEXT("映像の「/」で始まる名前は、その場所の資産"), EvsEvent::CinematicObjectPath(TEXT("/Game/B/SEQ_X")), FString(TEXT("/Game/B/SEQ_X.SEQ_X")));
	return true;
}

// 試しの場（ゲームの世界）：流す・途中から流す・相手がいない・記録を書かない・印が残らない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEventTrialSessionTest, "Evs.Game.EventTrial.Session", EtrFlags)
bool FEvsEventTrialSessionTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper Wrapper;
	if (!TestTrue(TEXT("ゲームの世界を始められる"), Wrapper.CreateTestWorld(EWorldType::Game) && EvsTestParty::BeginPlayWithPair(Wrapper)))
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
	UEvsQuestSubsystem* Quests = GameInstance ? GameInstance->GetSubsystem<UEvsQuestSubsystem>() : nullptr;
	UEvsInventorySubsystem* Inventory = GameInstance ? GameInstance->GetSubsystem<UEvsInventorySubsystem>() : nullptr;
	const FEvsEventDef* Villager = Master ? Master->Get().FindEvent(TEXT("talker_a"), TEXT("talk")) : nullptr;
	const FEvsEventCommand* Hunted = Villager ? EvsEvent::FindIf(*Villager, TEXT("quest.q_first_hunt")) : nullptr;
	if (TestTrue(TEXT("ゲームの仕組みと村人のイベントがある"), GameMode && Progress && Quests && Inventory && Hunted && Hunted->Then.Num() == 2))
	{
		EtrDeleteSlots();
		FString Error, Message, Speaker, Line;
		bool bPageDone = false;
		FEvsEventTrial Trial;
		Trial.Event = *Villager;
		TestFalse(TEXT("はじめは試しの場ではない"), GameMode->IsTrialSession() || GameMode->IsEventTrialRunning());

		// 相手がいない：理由を出す。
		FEvsEventTrial Nobody = Trial;
		Nobody.Event.Who = TEXT("nobody_here");
		TestTrue(TEXT("相手がいなければ、理由を出して流さない"), !GameMode->StartEventTrial(Nobody, Error) && Error.Contains(TEXT("nobody_here")) && !GameMode->IsEventTrialRunning());

		// 途中から：手前の印は立たず、会話の窓が開く。
		Trial.FromLine = Hunted->Then[1].Line;
		Trial.FromColumn = Hunted->Then[1].Column;
		const FName Met(TEXT("story.met_villager"));
		Progress->ClearFlag(Met);
		TestTrue(TEXT("途中から流せる"), GameMode->StartEventTrial(Trial, Error) && GameMode->IsEventTrialRunning());
		TestTrue(TEXT("選んだ台詞が窓に出る"), GameMode->GetDialogueHistory().Num() > 0 && GameMode->GetDialogueHistory().Last().Text == Hunted->Then[1].Text);
		TestTrue(TEXT("話している相手は村人"), GameMode->GetDialogueTalker() == TEXT("talker_a") && GameMode->GetDialogueView(Speaker, Line, bPageDone));
		TestFalse(TEXT("手前の印は立たない"), Progress->HasFlag(Met));
		GameMode->CloseDialogue();
		TestFalse(TEXT("窓を閉じると、流し終わり"), GameMode->IsEventTrialRunning());

		// 始めから、報告できることにして流す：報告が動き、自動の記録は書かれない。
		Trial.FromLine = 0;
		Trial.Conditions.Add(TEXT("can_report:q_first_hunt"), true);
		const int32 GoldBefore = Inventory->GetState().Gold;
		TestTrue(TEXT("始めから流せる"), GameMode->StartEventTrial(Trial, Error));
		TestTrue(TEXT("始めから流せば印が立つ"), Progress->HasFlag(Met));
		TestTrue(TEXT("試しの印で選んだ道の命令（報告）が、本当に行われる"), Inventory->GetState().Gold > GoldBefore);
		TestFalse(TEXT("報告したあとの自動の記録も書かない"), EtrAnySlot());
		TestTrue(TEXT("手の記録も断り、理由を出す"), !GameMode->SaveToSlotIndex(1, Message) && Message.Contains(TEXT("試しの場")));
		TestTrue(TEXT("自動の記録も断る"), !GameMode->AutoSave(TEXT("試験")) && !EtrAnySlot());
		TestFalse(TEXT("試しの印（条件）は、進行の印としては残らない"), Progress->HasFlag(TEXT("can_report:q_first_hunt")));
		GameMode->CloseDialogue();
		EtrDeleteSlots();
	}
	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

// 遊んでいる最中に JSON を直したとき：読み直すと、次に話しかけたときから新しい中身になる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEventReloadTest, "Evs.Game.EventTrial.Reload", EtrFlags)
bool FEvsEventReloadTest::RunTest(const FString& Parameters)
{
	const FString Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Work/Scratch/EventTrialTest"));
	const FString File = Root / TEXT("events/ev_talker_a.event.json");
	IPlatformFile& Platform = FPlatformFileManager::Get().GetPlatformFile();
	Platform.DeleteDirectoryRecursively(*Root);
	Platform.CreateDirectoryTree(*(Root / TEXT("events")));
	Platform.CopyDirectoryTree(*(Root / TEXT("events")), *(UEvsMasterDataSubsystem::GetGameDataDirectory() / TEXT("events")), true);
	FString Text;
	const TCHAR* Old = TEXT("{ \"offer\": \"q_first_hunt\" }");
	TestTrue(TEXT("写したイベントを直せる"), FFileHelper::LoadFileToString(Text, *File) && Text.Contains(Old)
		&& FFileHelper::SaveStringToFile(Text.Replace(Old, TEXT("{ \"offer\": \"q_first_hunt\", \"text\": \"直した依頼の文\" }")), *File, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));

	FTestWorldWrapper Wrapper;
	if (TestTrue(TEXT("ゲームの世界を始められる"), Wrapper.CreateTestWorld(EWorldType::Game) && EvsTestParty::BeginPlayWithPair(Wrapper)))
	{
		UWorld* World = Wrapper.GetTestWorld();
		AEvsGameMode* GameMode = World->GetAuthGameMode<AEvsGameMode>();
		UEvsMasterDataSubsystem* Master = World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<UEvsMasterDataSubsystem>() : nullptr;
		if (TestTrue(TEXT("ゲームの仕組みがある"), GameMode && Master))
		{
			const int32 Before = Master->Get().Events.Num();
			TestEqual(TEXT("読み直しに誤りは無い"), Master->ReloadEvents(Root), 0);
			TestEqual(TEXT("イベントの数は変わらない（二重に足さない）"), Master->Get().Events.Num(), Before);
			FString Speaker, Line;
			TestTrue(TEXT("次に話しかけると、直した文になる"), GameMode->Talk(TEXT("talker_a"), Speaker, Line) && Line == TEXT("直した依頼の文"));
			GameMode->CloseDialogue();
		}
	}
	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	Platform.DeleteDirectoryRecursively(*Root);
	return true;
}

#endif
