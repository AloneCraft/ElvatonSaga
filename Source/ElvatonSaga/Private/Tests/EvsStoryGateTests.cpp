// 印が立つまで次の章を始めない（startFlag）・全部の印で済む手順（allFlags）の試験（DEC-400・401）。
// 試しの第 9 章は、試験の世界のマスターデータだけに足す（GameData には、場所ができるまで入れない）。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HAL/FileManager.h"
#include "EvsBattleSubsystem.h"
#include "EvsChapters.h"
#include "EvsGameFramework.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsUnitSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsStoryGate
{
	const EAutomationTestFlags Flags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
	const FName Ch08(TEXT("ch08"));
	const FName Ch09(TEXT("ch09"));

	FEvsChapterStepDef Step(const TCHAR* Goal, const TArray<FName>& Raised)
	{
		FEvsChapterStepDef S;
		S.Goal = Goal;
		S.Flags = Raised;
		return S;
	}

	// 封じた印で始まり、最初の手順もその印で済む章。
	FEvsChapterDef Nine()
	{
		FEvsChapterDef C;
		C.Id = Ch09;
		C.Number = 9;
		C.Title = TEXT("試しの章");
		C.StartFlag = EvsSeal::SealedFlag;
		C.Steps = { Step(TEXT("夜が明けるのを待つ"), { EvsSeal::SealedFlag }), Step(TEXT("渡し場へ"), { FName(TEXT("story.ch09_test")) }) };
		return C;
	}

	struct FRig
	{
		FTestWorldWrapper Wrapper;
		UWorld* World = nullptr;
		AEvsGameMode* GameMode = nullptr;
		UEvsUnitSubsystem* Units = nullptr;
		UEvsBattleSubsystem* Battle = nullptr;
		UEvsMasterDataSubsystem* Master = nullptr;
		UEvsProgressSubsystem* Progress = nullptr;
		UEvsPartySubsystem* Party = nullptr;
		UEvsInventorySubsystem* Inventory = nullptr;
		FVector2D CenterM = FVector2D(0.0, 3000.0);	// 封印の間の代わりの円
		FVector2D TownM = FVector2D(600.0, 3000.0);	// 第 8 章の町の代わり

		bool Open(FAutomationTestBase& Test)
		{
			if (!Test.TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)))
			{
				Close(Test);
				return false;
			}
			World = Wrapper.GetTestWorld();
			UGameInstance* Instance = World->GetGameInstance();
			Master = Instance ? Instance->GetSubsystem<UEvsMasterDataSubsystem>() : nullptr;
			if (!Test.TestNotNull(TEXT("マスターデータ"), Master))
			{
				Close(Test);
				return false;
			}
			// 本物のデータに第 9 章が入ったあとも、この試験は試しの章で確かめる。
			TArray<FEvsChapterDef>& Chapters = const_cast<FEvsMasterData&>(Master->Get()).Chapters.Chapters;
			Chapters.RemoveAll([](const FEvsChapterDef& C) { return C.Number >= 9; });
			Chapters.Add(Nine());
			const bool bBegun = EvsTestParty::BeginPlayWithPair(Wrapper);
			GameMode = World->GetAuthGameMode<AEvsGameMode>();
			Units = World->GetSubsystem<UEvsUnitSubsystem>();
			Battle = World->GetSubsystem<UEvsBattleSubsystem>();
			Progress = Instance->GetSubsystem<UEvsProgressSubsystem>();
			Party = Instance->GetSubsystem<UEvsPartySubsystem>();
			Inventory = Instance->GetSubsystem<UEvsInventorySubsystem>();
			if (!Test.TestTrue(TEXT("ゲームが始まり、仕組みがそろう"), bBegun && GameMode && Units && Battle && Progress && Party && Inventory))
			{
				Close(Test);
				return false;
			}
			GameMode->SetTravelDungeons({ { TEXT("d_seal"), CenterM, 30.0 } });
			GameMode->SetSealRoom(TEXT("d_seal"), CenterM);
			EvsTravel::FTownSite Town;
			Town.Id = TEXT("TWN-000008");
			Town.Name = TEXT("試験の町");
			Town.Center = TownM;
			Town.RadiusM = 60.0;
			GameMode->SetTravelTowns({ Town });
			// 祈りには、主人公の体（体力）が要る。
			const FVector Here(CenterM.X * 100.0, CenterM.Y * 100.0, 5000.0);
			FActorSpawnParameters SpawnParams;
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			AEvsPlayerCharacter* Hero = World->SpawnActor<AEvsPlayerCharacter>(AEvsPlayerCharacter::StaticClass(), Here, FRotator::ZeroRotator, SpawnParams);
			AEvsPlayerController* Controller = World->SpawnActor<AEvsPlayerController>(AEvsPlayerController::StaticClass(), Here, FRotator::ZeroRotator, SpawnParams);
			if (!Test.TestTrue(TEXT("主人公と操作役"), Hero && Controller))
			{
				Close(Test);
				return false;
			}
			Controller->Possess(Hero);
			Hero->GetCharacterMovement()->SetMovementMode(MOVE_Flying);
			Hero->GetCharacterMovement()->GravityScale = 0.f;
			SetProgress(3, false);
			return true;
		}
		void Close(FAutomationTestBase& Test)
		{
			Wrapper.ForwardErrorMessages(&Test);
			Wrapper.DestroyTestWorld(true);
		}
		void SetProgress(int32 StepIndex, bool bSealed)
		{
			Progress->SetFlags({});
			if (bSealed)
			{
				Progress->SetFlag(EvsSeal::SealedFlag);
			}
			Progress->ChapterId = Ch08;
			Progress->ChapterStep = StepIndex;
		}
		bool At(FName Chapter, int32 StepIndex) const { return Progress->ChapterId == Chapter && Progress->ChapterStep == StepIndex; }
		// 封印の間で、章を 1 度更新する。
		bool Update() { return GameMode->UpdateChapter(FVector(CenterM.X * 100.0, CenterM.Y * 100.0, 0.0)); }
		int32 Shadows()
		{
			Units->SetLeaderLocation(FVector(CenterM.X * 100.0, CenterM.Y * 100.0, Units->GetLeaderLocation().Z));
			GameMode->UpdateSealRoom();
			return GameMode->GetSealShadowCount();
		}
		// 祈りを終える所まで進める（封じたあとの場面は、まだ出ていない）。
		bool Pray()
		{
			FEvsPartyRoster Roster = Party->GetRoster();
			for (const int32 PersonId : { 10, 11 })
			{
				FEvsPartyMember* Member = EvsParty::Find(Roster, PersonId);
				if (!Member)
				{
					FEvsPartyMember Added;
					Added.PersonId = PersonId;
					Added.Name = PersonId == 10 ? TEXT("ルーナ") : TEXT("ゼナ");
					Roster.Members.Add(Added);
					Member = EvsParty::Find(Roster, PersonId);
				}
				Member->State = EEvsMemberState::Active;
			}
			Party->SetRoster(Roster);
			FEvsInventoryState Bag;
			Bag.Items.Add(TEXT("key_hikari_no_shirushi"), 1);
			Bag.Items.Add(TEXT("key_ankoku_no_sho"), 1);
			Inventory->SetState(Bag);
			FString Message;
			if (Shadows() != 2 || !GameMode->TryStartSealPrayer(Message))
			{
				return false;
			}
			for (int32 Index = 0; Index < 400 && GameMode->IsSealPraying(); ++Index)
			{
				GameMode->UpdateSealPrayer(0.1f);
			}
			return !GameMode->IsSealPraying() && Progress->HasFlag(EvsSeal::SealedFlag) && !GameMode->IsDialogueOpen();
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsStoryGateRulesTest, "Evs.Game.StoryStartFlag.Rules", EvsStoryGate::Flags)
bool FEvsStoryGateRulesTest::RunTest(const FString& Parameters)
{
	using namespace EvsStoryGate;
	FEvsChapterDef Eight;
	Eight.Id = Ch08;
	Eight.Number = 8;
	Eight.Title = TEXT("前の章");
	Eight.Steps = { Step(TEXT("進む"), { FName(TEXT("story.a")) }) };
	FEvsChapterFile File;
	File.Chapters = { Eight, Nine() };
	TSet<FName> Raised;
	auto HasFlag = [&Raised](FName Flag) { return Raised.Contains(Flag); };
	TestNull(TEXT("始まる印が無ければ、次の章は始まらない"), EvsChapter::NextReady(File, Ch08, HasFlag));
	TestTrue(TEXT("順番だけなら、次の章はある"), EvsChapter::Next(File, Ch08) == &File.Chapters[1]);
	Raised.Add(EvsSeal::SealedFlag);
	TestTrue(TEXT("印が立てば始まる"), EvsChapter::NextReady(File, Ch08, HasFlag) == &File.Chapters[1]);
	TestNull(TEXT("最後の章の次は無い"), EvsChapter::NextReady(File, Ch09, HasFlag));
	Raised.Reset();
	FEvsChapterFile Plain = File;
	Plain.Chapters[1].StartFlag = NAME_None;
	TestTrue(TEXT("始まる印の無い章は、今までどおり続けて始まる"), EvsChapter::NextReady(Plain, Ch08, HasFlag) == &Plain.Chapters[1]);

	TSet<FName> Known = { FName(TEXT("story.a")), FName(TEXT("story.ch09_test")) };
	EvsChapter::CollectCodeFlags(Known);
	auto Count = [&Known](const FEvsChapterFile& F)
	{
		TArray<FString> Errors;
		EvsChapter::Validate(F, Known, Errors);
		return Errors.Num();
	};
	TestEqual(TEXT("封じた印は、始まる印にも手順の印にも書ける"), Count(File), 0);
	FEvsChapterFile First = File;
	First.Chapters.RemoveAt(0);
	TestEqual(TEXT("最初の章には書けない"), Count(First), 1);
	FEvsChapterFile Shape = File;
	Shape.Chapters[1].StartFlag = TEXT("ragon_sealed");
	TestEqual(TEXT("story. で始まらない印は断る"), Count(Shape), 1);
	FEvsChapterFile Never = File;
	Never.Chapters[1].StartFlag = TEXT("story.never");
	TestEqual(TEXT("立つことの無い印は断る"), Count(Never), 1);

	// 実データに足しても、読み込みの検査を通る。
	FEvsMasterData Data;
	TArray<FString> Errors;
	const FString Directory = UEvsMasterDataSubsystem::GetGameDataDirectory();
	if (TestTrue(TEXT("実データを読める"), Data.LoadFrom(Directory, Errors)))
	{
		FEvsChapterDef Only = Nine();
		Only.Steps.SetNum(1);
		Data.Chapters.Chapters.RemoveAll([](const FEvsChapterDef& C) { return C.Number >= 9; });
		Data.Chapters.Chapters.Add(Only);
		Data.LoadEvents(Directory);
		TestFalse(TEXT("封じた印を使う章に、誤りは出ない"), Data.EventErrors.ContainsByPredicate([](const FEvsEventError& E) { return E.File.Contains(TEXT("chapters.json")); }));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsStoryGateInGameTest, "Evs.Game.StoryStartFlag.InGame", EvsStoryGate::Flags)
bool FEvsStoryGateInGameTest::RunTest(const FString& Parameters)
{
	using namespace EvsStoryGate;
	FRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	// 第 8 章の最後の手順（町の井戸に着く）を済ませる。
	const FEvsChapterDef* Eight = EvsChapter::Find(Rig.Master->Get().Chapters, Ch08);
	if (!TestTrue(TEXT("第 8 章は 3 つの手順"), Eight && Eight->Steps.Num() == 3))
	{
		Rig.Close(*this);
		return false;
	}
	Rig.SetProgress(2, false);
	TestTrue(TEXT("最後の手順が済む"), Rig.GameMode->UpdateChapter(FVector((Rig.TownM + Eight->Steps[2].Place) * 100.0, 0.0)));
	TestTrue(TEXT("封じる前は、第 8 章のまま"), Rig.At(Ch08, 3));
	Rig.GameMode->CloseDialogue();
	TestFalse(TEXT("次の更新でも進まない"), Rig.Update());
	TestTrue(TEXT("第 8 章のまま、影が出る"), Rig.At(Ch08, 3) && Rig.Shadows() == 2);

	if (TestTrue(TEXT("祈りを終えて、封じる"), Rig.Pray()))
	{
		TestFalse(TEXT("封じたあとの場面を待つ間は、進まない"), Rig.Update());
		TestTrue(TEXT("まだ第 8 章"), Rig.At(Ch08, 3));
		Rig.GameMode->UpdateSealPrayer(0.1f);
		TestTrue(TEXT("封じたあとの場面が出る"), Rig.GameMode->IsDialogueOpen());
		TestFalse(TEXT("場面の間も、進まない"), Rig.Update());
		Rig.GameMode->CloseDialogue();
		TestTrue(TEXT("場面のあと、第 9 章へ進む"), Rig.Update() && Rig.At(Ch09, 0));
		TestTrue(TEXT("最初の手順は、封じた印ですぐに済む"), Rig.Update() && Rig.At(Ch09, 1));
		TestFalse(TEXT("次の手順は、その印を待つ"), Rig.Update());
	}
	Rig.Close(*this);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsStoryGateSaveTest, "Evs.Game.StoryStartFlag.Save", EvsStoryGate::Flags)
bool FEvsStoryGateSaveTest::RunTest(const FString& Parameters)
{
	using namespace EvsStoryGate;
	FRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	FString Message;
	auto SaveAndLoad = [&](int32 StepIndex, bool bSealed)
	{
		Rig.SetProgress(StepIndex, bSealed);
		return TestTrue(TEXT("記録して読める"), Rig.GameMode->SaveToSlotIndex(0, Message) && Rig.GameMode->LoadFromSlotIndex(0, Message));
	};
	SaveAndLoad(1, false);
	Rig.Update();
	TestTrue(TEXT("第 8 章の途中の記録は、変わらない"), Rig.At(Ch08, 1));
	SaveAndLoad(3, true);
	TestTrue(TEXT("封じた後の記録は、第 9 章の最初の手順へ進む"), Rig.Update() && Rig.At(Ch09, 0));
	SaveAndLoad(3, false);
	Rig.Update();
	TestTrue(TEXT("封じる前の記録は、第 8 章のまま影が出る"), Rig.At(Ch08, 3) && Rig.Shadows() == 2);

	// 場面を待つ間に、いまの記録（封じる前）を読む。
	if (TestTrue(TEXT("封じる"), Rig.Pray()))
	{
		TestTrue(TEXT("封じる前の記録を読む"), Rig.GameMode->LoadFromSlotIndex(0, Message));
		Rig.GameMode->UpdateSealPrayer(0.1f);
		TestFalse(TEXT("読んだ記録で、封じたあとの場面は出ない"), Rig.GameMode->IsDialogueOpen());
		TestTrue(TEXT("封じる前に戻っている"), Rig.At(Ch08, 3) && !Rig.Progress->HasFlag(EvsSeal::SealedFlag));
	}
	if (TestTrue(TEXT("もう一度封じる"), Rig.Pray()))
	{
		Rig.GameMode->ResetForNewGame();
		Rig.GameMode->UpdateSealPrayer(0.1f);
		TestFalse(TEXT("はじめからでも、場面は出ない"), Rig.GameMode->IsDialogueOpen());
	}
	IFileManager::Get().Delete(*UEvsSaveSubsystem::GetSlotPath(UEvsSaveSubsystem::SlotName(0)), false, true, true);
	Rig.Close(*this);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsStoryGateAllFlagsTest, "Evs.Game.StoryStartFlag.AllFlags", EvsStoryGate::Flags)
bool FEvsStoryGateAllFlagsTest::RunTest(const FString& Parameters)
{
	using namespace EvsStoryGate;
	const TArray<FName> Foes = { FName(TEXT("story.f1")), FName(TEXT("story.f2")), FName(TEXT("story.f3")) };
	FEvsChapterStepDef All = Step(TEXT("追い払う"), Foes);
	All.AllFlags = true;
	auto Done = [](const FEvsChapterStepDef& S, const TSet<FName>& Raised)
	{
		return EvsChapter::IsStepDone(S, [&Raised](FName Flag) { return Raised.Contains(Flag); }, FVector2D::ZeroVector, FVector2D::ZeroVector, false);
	};
	TestFalse(TEXT("1 つも無ければ済まない"), Done(All, {}));
	for (int32 Missing = 0; Missing < 3; ++Missing)
	{
		TSet<FName> Two(Foes);
		Two.Remove(Foes[Missing]);
		TestFalse(FString::Printf(TEXT("%d 番目が残っていれば済まない"), Missing + 1), Done(All, Two));
	}
	TestTrue(TEXT("全部で済む"), Done(All, TSet<FName>(Foes)));
	const FEvsChapterStepDef Any = Step(TEXT("どれか"), Foes);
	TestTrue(TEXT("allFlags の無い手順は、1 つで済む"), Done(Any, { Foes[1] }));

	// 筋の手順でも働く。
	FEvsChapterDef Chapter;
	Chapter.Id = TEXT("c");
	Chapter.Title = TEXT("章");
	FEvsChapterStrandDef Strand;
	Strand.Id = TEXT("s");
	Strand.Name = TEXT("筋");
	Strand.Steps = { All };
	Chapter.Strands = { Strand };
	FEvsChapterStepDef Wait;
	Wait.Goal = TEXT("用意をする");
	Wait.AllStrands = true;
	Chapter.Steps = { Wait };
	TSet<FName> Raised = { Foes[2], Foes[0] };
	int32 Current = 0;
	auto Advance = [&]()
	{
		return EvsChapter::Advance(Chapter, Current, [&Raised](FName Flag) { return Raised.Contains(Flag); }, [&Raised](FName Flag) { Raised.Add(Flag); }, FVector2D::ZeroVector, FVector2D::ZeroVector, false);
	};
	TestTrue(TEXT("筋：2 つでは済まない"), Advance().Step == nullptr);
	Raised.Add(Foes[1]);
	TestTrue(TEXT("筋：3 つ目で済む"), Advance().bStrandFinished);
	TestTrue(TEXT("筋が全部済むと、章の手順も済む"), Advance().Step != nullptr && Current == 1);

	FEvsChapterFile File;
	File.Chapters = { Chapter };
	TArray<FString> Errors;
	TestTrue(TEXT("正しい章は通る"), EvsChapter::Validate(File, {}, Errors));
	File.Chapters[0].Strands[0].Steps[0].Flags.SetNum(1);
	TestTrue(TEXT("印が 1 つの allFlags は断る"), !EvsChapter::Validate(File, {}, Errors) && Errors.Num() == 1 && Errors[0].Contains(TEXT("allFlags")));
	return true;
}

#endif
