// 雇い場のそばに立つ傭兵（DEC-447）の試験：立つ人・話して雇う・いなくなる・また立つ・記録の読み直し。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "EvsBattleSubsystem.h"
#include "EvsGameFramework.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsScreenFlowSubsystem.h"
#include "EvsTestTiming.h"
#include "EvsTownData.h"
#include "EvsUnitSubsystem.h"
#include "EvsWorldActors.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsHireTalkerTest
{
	const EAutomationTestFlags HtkFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
	const TCHAR* const HtkHalls[] = { TEXT("town30_recruit"), TEXT("town20_recruit"), TEXT("town3_recruit") };
	constexpr int32 HtkBarbaros = 44;	// 酒場で雇う人。雇い場には立たない

	FName HtkId(int32 PersonId)
	{
		return FName(*FString::Printf(TEXT("hire_%d"), PersonId));
	}

	// 雇い場のある 3 つの町と、オケアノスだけの世界。
	struct FHtkRig
	{
		FTestWorldWrapper Wrapper;
		UWorld* World = nullptr;
		AEvsGameMode* GameMode = nullptr;
		UEvsUnitSubsystem* Units = nullptr;
		UEvsScreenFlowSubsystem* Flow = nullptr;
		UEvsMasterDataSubsystem* Master = nullptr;
		UEvsInventorySubsystem* Inventory = nullptr;
		UEvsPartySubsystem* Party = nullptr;

		bool Open(FAutomationTestBase& Test)
		{
			if (Test.TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)))
			{
				World = Wrapper.GetTestWorld();
				UGameInstance* Instance = World->GetGameInstance();
				Master = Instance ? Instance->GetSubsystem<UEvsMasterDataSubsystem>() : nullptr;
				AEvsWorldInfo* Info = World->SpawnActor<AEvsWorldInfo>();
				if (Test.TestTrue(TEXT("世界情報とマスターデータ"), Info && Master))
				{
					Info->WorldId = Master->Get().Scenario.WorldId;
					for (const int32 Tag : { 30, 20, 3, 56 })
					{
						const FEvsTownFacilityDef* Town = Master->Get().Towns.Towns.FindByPredicate([Tag](const FEvsTownFacilityDef& T) { return T.Tag == Tag; });
						if (Test.TestNotNull(TEXT("町のデータがある"), Town))
						{
							FEvsTownAnchor Anchor;
							Anchor.TownId = FString::Printf(TEXT("HTK-%d"), Tag);
							Anchor.Name = Town->Name;
							Anchor.PlazaM = FVector2D(Info->Towns.Num() * 1000.0, 0.0);
							Anchor.RadiusM = 40.0;
							Info->Towns.Add(Anchor);
						}
					}
					Info->StartTownId = TEXT("HTK-30");
					const bool bBegun = Wrapper.BeginPlayInTestWorld();
					GameMode = World->GetAuthGameMode<AEvsGameMode>();
					Units = World->GetSubsystem<UEvsUnitSubsystem>();
					Flow = World->GetSubsystem<UEvsScreenFlowSubsystem>();
					Inventory = Instance->GetSubsystem<UEvsInventorySubsystem>();
					Party = Instance->GetSubsystem<UEvsPartySubsystem>();
					if (Test.TestTrue(TEXT("ゲームが始まり、仕組みがそろう"), bBegun && GameMode && Units && Flow && Inventory && Party))
					{
						Units->SetLeaderLocation(FVector(-300000.0, 0.0, 0.0));	// 場面のデータの敵から遠い所
						GameMode->UpdateTalkerPresence();
						return true;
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
		const FEvsServiceDef* Hall(const TCHAR* Id) const
		{
			return Master->Get().Scenario.Services.FindByPredicate([Id](const FEvsServiceDef& S) { return S.Id == FName(Id); });
		}
		bool Stands(int32 PersonId) const
		{
			GameMode->UpdateTalkerPresence();
			const AEvsTalker* Talker = GameMode->FindTalker(HtkId(PersonId));
			return Talker && Talker->IsPresent() && !Talker->IsHidden();
		}
		bool InRoster(int32 PersonId) const { return EvsParty::Find(Party->GetRoster(), PersonId) != nullptr; }
		void SetGold(int32 Gold)
		{
			FEvsInventoryState Bag = Inventory->GetState();
			Bag.Gold = Gold;
			Inventory->SetState(Bag);
		}
		int32 Gold() const { return Inventory->GetState().Gold; }
		bool Playing() const { return Flow->GetState().Screen == EEvsScreen::Playing; }
		bool WindowOpen() const { return Flow->GetState().Screen == EEvsScreen::GuildMenu && Flow->GetState().GuildPane == EEvsGuildPane::TavernHire; }
		// その傭兵を E で調べる。
		bool Speak(int32 PersonId, FString& Message)
		{
			AEvsTalker* Talker = GameMode->FindTalker(HtkId(PersonId));
			return Talker && Talker->Interact(nullptr, Message);
		}
	};
}

// 立つ人の決まり（ワールドなし）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsHireTalkerDataTest, "Evs.Game.HireTalker.Data", EvsHireTalkerTest::HtkFlags)
bool FEvsHireTalkerDataTest::RunTest(const FString& Parameters)
{
	using namespace EvsHireTalkerTest;
	FEvsMasterData Data;
	TArray<FString> LoadErrors;
	if (!TestTrue(TEXT("実データを読める"), Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), LoadErrors)))
	{
		return false;
	}
	TArray<EvsTownData::FTownRef> Refs;
	for (const FEvsTownFacilityDef& Town : Data.Towns.Towns)
	{
		EvsTownData::FTownRef& Ref = Refs.AddDefaulted_GetRef();
		Ref.Id = FName(*FString::Printf(TEXT("HTK-%d"), Town.Tag));
		Ref.Name = Town.Name;
	}
	const TArray<FEvsServiceDef> Services = EvsTownData::Build(Data.Towns, Refs, NAME_None, {}).Services;
	const TArray<FEvsTalkerDef> Standing = EvsServices::HireTalkers(Services, Data.People);
	TSet<FName> Ids;
	for (const FEvsTalkerDef& Talker : Data.Scenario.Talkers)
	{
		Ids.Add(Talker.Id);
	}
	for (const FEvsTalkerDef& Talker : Standing)
	{
		bool bTwice = false;
		Ids.Add(Talker.Id, &bTwice);
		TestFalse(FString::Printf(TEXT("%s の ID は、町の人とも傭兵どうしとも重ならない"), *Talker.Name), bTwice);
		const FEvsServiceDef* Hall = Services.FindByPredicate([&Talker](const FEvsServiceDef& S) { return S.Id == Talker.NearService; });
		TestTrue(FString::Printf(TEXT("%s は、自分を雇える雇い場のそばに立つ"), *Talker.Name), Hall && Hall->Kind == EEvsServiceKind::Recruiter && Hall->People.Contains(Talker.HirePerson));
		TestTrue(FString::Printf(TEXT("%s にぶつかっても、会話は始まらない"), *Talker.Name), Data.FindEvent(Talker.Id, TEXT("bump")) == nullptr);
		// 向き：立つ所から雇い場への向きと同じ。
		const double Yaw = FMath::DegreesToRadians(static_cast<double>(Talker.YawDeg));
		TestTrue(FString::Printf(TEXT("%s は雇い場の方を向く"), *Talker.Name), FVector2D::DotProduct(FVector2D(FMath::Cos(Yaw), FMath::Sin(Yaw)), -Talker.Location.GetSafeNormal()) > 0.999);
	}
	for (const TCHAR* HallId : HtkHalls)
	{
		const FEvsServiceDef* Hall = Services.FindByPredicate([HallId](const FEvsServiceDef& S) { return S.Id == FName(HallId); });
		const TArray<FEvsTalkerDef> Here = Standing.FilterByPredicate([HallId](const FEvsTalkerDef& T) { return T.NearService == FName(HallId); });
		if (TestTrue(FString::Printf(TEXT("%s に、上限までの傭兵が立つ"), HallId), Hall && Here.Num() == EvsServices::MaxHireStand))
		{
			for (int32 Index = 0; Index < Here.Num(); ++Index)
			{
				TestEqual(TEXT("雇える人の先頭から順に立つ"), Here[Index].HirePerson, Hall->People[Index]);
			}
		}
	}
	TestFalse(TEXT("酒場で雇うバルバロスは、雇い場に立たない"), Standing.ContainsByPredicate([](const FEvsTalkerDef& T) { return T.HirePerson == HtkBarbaros; }));
	TestEqual(TEXT("町のデータを使わない世界の仮の雇い場には、だれも立たない"), EvsServices::HireTalkers(Data.Scenario.Services, Data.People).Num(), 0);

	const int32 HallTown = Data.Towns.Towns.IndexOfByPredicate([](const FEvsTownFacilityDef& T) { return T.Recruits.Num() > EvsServices::MaxHireStand; });
	const int32 PlainTown = Data.Towns.Towns.IndexOfByPredicate([](const FEvsTownFacilityDef& T) { return T.Recruits.Num() == 0; });
	if (!TestTrue(TEXT("試験に使う町がある"), HallTown != INDEX_NONE && PlainTown != INDEX_NONE))
	{
		return false;
	}
	auto Passes = [&](TFunctionRef<void(FEvsTownFile&)> Change)
	{
		FEvsTownFile File = Data.Towns;
		Change(File);
		TArray<FString> Errors;
		return EvsTownData::Validate(File, Data.Items, Data.People, Errors);
	};
	TestTrue(TEXT("いまの表は通る"), Passes([](FEvsTownFile&) {}));
	TestTrue(TEXT("立つ所が無い雇い場も通る"), Passes([&](FEvsTownFile& F) { F.Towns[HallTown].RecruitSpots.Reset(); }));
	TestFalse(TEXT("雇い場の無い町に、立つ所は書けない"), Passes([&](FEvsTownFile& F) { F.Towns[PlainTown].RecruitSpots = { FVector2D(6.0, 0.0) }; }));
	TestFalse(TEXT("上限より多い立つ所は断る"), Passes([&](FEvsTownFile& F) { F.Towns[HallTown].RecruitSpots.SetNum(EvsServices::MaxHireStand + 1); }));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsHireTalkerWorldTest, "Evs.Game.HireTalker.World", EvsHireTalkerTest::HtkFlags)
bool FEvsHireTalkerWorldTest::RunTest(const FString& Parameters)
{
	using namespace EvsHireTalkerTest;
	FHtkRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	for (const TCHAR* HallId : HtkHalls)
	{
		const FEvsServiceDef* Hall = Rig.Hall(HallId);
		if (!TestNotNull(TEXT("雇い場がある"), Hall))
		{
			continue;
		}
		for (int32 Index = 0; Index < Hall->People.Num(); ++Index)
		{
			const int32 PersonId = Hall->People[Index];
			TestEqual(FString::Printf(TEXT("%s の %d 人目が立っているか"), *Hall->Name, Index + 1), Rig.Stands(PersonId), Index < Hall->HireSpots.Num());
			if (const AEvsTalker* Talker = Rig.GameMode->FindTalker(HtkId(PersonId)); Talker && Hall->HireSpots.IsValidIndex(Index))
			{
				const FVector2D AtCm = (Rig.GameMode->GetServicePositionM(*Hall) + Hall->HireSpots[Index]) * 100.0;
				TestTrue(TEXT("雇い場から決めたずれの所にいる"), FVector2D::Distance(FVector2D(Talker->GetActorLocation()), AtCm) < 1.0);
			}
		}
	}
	TestNull(TEXT("バルバロスは、どこにも立っていない"), Rig.GameMode->FindTalker(HtkId(HtkBarbaros)));

	const FEvsServiceDef* Sinas = Rig.Hall(HtkHalls[0]);
	if (!TestTrue(TEXT("サイナス城下の雇い場に 3 人以上いる"), Sinas && Sinas->HireSpots.Num() >= 3))
	{
		Rig.Close(*this);
		return false;
	}
	// 先頭でない人に話して、その人だけを雇う。
	const int32 First = Sinas->People[0];
	const int32 Chosen = Sinas->People[2];
	const FString HallName = Sinas->Name;
	const FString ChosenName = Rig.GameMode->FindTalker(HtkId(Chosen))->GetDef().Name;
	FString Message, Header;
	TArray<FString> Rows;
	TestTrue(TEXT("名札は「話す」"), Rig.GameMode->FindTalker(HtkId(Chosen))->GetLabel().Contains(ChosenName) && Rig.GameMode->FindTalker(HtkId(Chosen))->GetLabel().Contains(TEXT("話す")));
	Rig.SetGold(99);
	TestTrue(TEXT("話すと、雇う窓が開く"), Rig.Speak(Chosen, Message) && Rig.WindowOpen());
	Rig.GameMode->DescribeTavernHire(Header, Rows);
	TestTrue(TEXT("窓には、話した人の名前と 5 つの段が出る"), Header.StartsWith(ChosenName) && Rows.Num() == 5);
	TestFalse(TEXT("お金が足りなければ雇えない"), Rig.GameMode->ConfirmGuildMenu(Message));
	TestTrue(TEXT("何も減らず、だれも加わらず、立ったまま"), Rig.Gold() == 99 && !Rig.InRoster(Chosen) && Rig.Stands(Chosen) && Rig.WindowOpen());
	TestTrue(TEXT("やめると遊びへ戻る"), Rig.Flow->CloseGuildMenu() && Rig.Playing() && Rig.Stands(Chosen));

	Rig.SetGold(1000);
	const int32 AlliesBefore = Rig.Units->GetAliveCount(EEvsTeam::Ally);
	TestTrue(TEXT("もう一度話せる"), Rig.Speak(Chosen, Message));
	TestTrue(FString::Printf(TEXT("兵士の段で雇える（%s）"), *Message), Rig.GameMode->ConfirmGuildMenu(Message));
	const FEvsPartyMember* Hired = EvsParty::Find(Rig.Party->GetRoster(), Chosen);
	TestTrue(TEXT("話した人が、傭兵の兵士として加わる"), Hired && Hired->bMercenary && Hired->Rank == 1 && !Rig.InRoster(First));
	TestTrue(TEXT("100 払い、窓が閉じ、お知らせに名前が出る"), Rig.Gold() == 900 && Rig.Playing() && Message.Contains(HallName) && Message.Contains(ChosenName));
	TestEqual(TEXT("味方が 1 人増える"), Rig.Units->GetAliveCount(EEvsTeam::Ally), AlliesBefore + 1);
	TestTrue(TEXT("雇った人はその場から消え、ほかの人は残る"), !Rig.Stands(Chosen) && Rig.Stands(First) && Rig.Stands(Sinas->People[1]));
	TestTrue(TEXT("消えた人の名札は出ず、残った人の名札は出る"), Rig.GameMode->FindTalker(HtkId(Chosen))->GetLabel().IsEmpty() && !Rig.GameMode->FindTalker(HtkId(First))->GetLabel().IsEmpty());
	TestTrue(TEXT("消えた人には話せず、お金も減らない"), !Rig.Speak(Chosen, Message) && Rig.Playing() && Rig.Gold() == 900);

	// 雇い場を調べる今の雇い方もそのままで、立っている人の見た目も合う。
	TestTrue(FString::Printf(TEXT("雇い場でも雇える（%s）"), *Message), Rig.GameMode->UseService(FName(HtkHalls[0]), Message));
	TestTrue(TEXT("先頭の人が加わり、立っている所から消える"), Rig.InRoster(First) && !Rig.Stands(First));

	// 記録したときの名簿に、読み直したあとの見た目が合う。
	const FString SlotPath = UEvsSaveSubsystem::GetSlotPath(UEvsSaveSubsystem::SlotName(0));
	TestTrue(TEXT("記録できる"), Rig.GameMode->SaveToSlotIndex(0, Message));
	TestTrue(TEXT("わかれると、また立つ"), Rig.GameMode->DismissMercenary(Chosen, Message) && Rig.Stands(Chosen) && !Rig.Stands(First));
	TestTrue(TEXT("読める"), Rig.GameMode->LoadFromSlotIndex(0, Message));
	TestTrue(TEXT("読み直すと、雇っていた 2 人は立っていない"), Rig.InRoster(Chosen) && Rig.InRoster(First) && !Rig.Stands(Chosen) && !Rig.Stands(First) && Rig.Stands(Sinas->People[1]));
	IFileManager::Get().Delete(*SlotPath, false, true, true);

	// 戦って倒れたときと同じ知らせを流す（名簿から外れる）。
	FEvsUnitDeath Death;
	Death.UnitId = Rig.GameMode->FindCompanionUnitId(Chosen);
	Death.PersonId = Chosen;
	Death.Team = EEvsTeam::Ally;
	Rig.Units->DespawnUnit(Death.UnitId);
	Rig.Units->OnUnitDied.Broadcast(Death);
	TestTrue(TEXT("倒れると、また立つ"), !Rig.InRoster(Chosen) && Rig.Stands(Chosen));
	TestFalse(TEXT("また立てば、名札も戻る"), Rig.GameMode->FindTalker(HtkId(Chosen))->GetLabel().IsEmpty());
	Rig.SetGold(200);
	TestTrue(TEXT("もう一度、話して雇える"), Rig.Speak(Chosen, Message) && Rig.GameMode->ConfirmGuildMenu(Message) && Rig.InRoster(Chosen) && !Rig.Stands(Chosen));

	// E で調べる相手：立っていれば選び、いなくなった人は選ばない。
	AEvsTalker* Gone = Rig.GameMode->FindTalker(HtkId(Chosen));
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const FVector HeroAt = Gone->GetActorLocation() - FVector(150.0, 0.0, 0.0);
	const AEvsPlayerCharacter* Hero = Rig.World->SpawnActor<AEvsPlayerCharacter>(AEvsPlayerCharacter::StaticClass(), HeroAt, FRotator::ZeroRotator, Params);
	if (TestNotNull(TEXT("主人公"), Hero))
	{
		TestTrue(TEXT("雇ったあとの場所には、調べる相手がいない"), Hero->FindInteractTarget() != Gone);
		TestTrue(TEXT("わかれる"), Rig.GameMode->DismissMercenary(Chosen, Message) && Rig.Stands(Chosen));
		TestTrue(TEXT("また立てば、正面の傭兵を選ぶ"), Hero->FindInteractTarget() == Gone);
	}
	Rig.Close(*this);
	return true;
}

// 戦闘の間は、話しても雇う窓が開かない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsHireTalkerBattleTest, "Evs.Game.HireTalker.Battle", EvsHireTalkerTest::HtkFlags)
bool FEvsHireTalkerBattleTest::RunTest(const FString& Parameters)
{
	using namespace EvsHireTalkerTest;
	FHtkRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	const UEvsBattleSubsystem* Battle = Rig.World->GetSubsystem<UEvsBattleSubsystem>();
	const FEvsServiceDef* Hall = Rig.Hall(HtkHalls[0]);
	FEvsUnitSpawnParams Params;
	Params.Team = EEvsTeam::Enemy;
	Rig.Master->Get().FindUnitType(TEXT("enemy_grunt"), &Params.TypeIndex);
	Params.Location = Rig.Units->GetLeaderLocation() + FVector(200.0, 0.0, 0.0);
	Params.MaxHp = 1000000.f;
	Params.Attack = 0.f;
	Params.SpeedCm = 0.f;
	Rig.Units->SpawnUnit(Params);
	for (int32 Frame = 0; Frame < 60 && Battle && !Battle->IsInBattle(); ++Frame)
	{
		Rig.Wrapper.TickTestWorld(EvsTestTiming::FrameSec);
	}
	if (TestTrue(TEXT("戦闘になる"), Battle && Hall && Battle->IsInBattle()))
	{
		FString Message;
		Rig.SetGold(1000);
		TestTrue(TEXT("戦闘中は窓が開かず、だれも減らない"), !Rig.Speak(Hall->People[0], Message) && Rig.Playing() && Rig.Stands(Hall->People[0]));
	}
	Rig.Close(*this);
	return true;
}

#endif
