// 酒場「人魚のなみだ」で傭兵バルバロスを雇う（DEC-415）の試験。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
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

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsTavernTest
{
	const EAutomationTestFlags TavFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
	constexpr int32 Barbaros = 44;
	const TCHAR* const TavServiceId = TEXT("town56_tavern");

	bool TavLoad(FEvsMasterData& Data)
	{
		TArray<FString> Errors;
		return Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors);
	}

	FEvsServiceDef TavService()
	{
		FEvsServiceDef Def;
		Def.Id = TavServiceId;
		Def.Name = TEXT("人魚のなみだ");
		Def.Kind = EEvsServiceKind::TavernHire;
		Def.People = { Barbaros };
		return Def;
	}

	struct FTavRig
	{
		FTestWorldWrapper Wrapper;
		AEvsGameMode* GameMode = nullptr;
		UEvsUnitSubsystem* Units = nullptr;
		UEvsBattleSubsystem* Battle = nullptr;
		UEvsScreenFlowSubsystem* Flow = nullptr;
		UEvsMasterDataSubsystem* Master = nullptr;
		UEvsInventorySubsystem* Inventory = nullptr;
		UEvsPartySubsystem* Party = nullptr;

		bool Open(FAutomationTestBase& Test)
		{
			if (Test.TestTrue(TEXT("試験の世界を始められる"), Wrapper.CreateTestWorld(EWorldType::Game) && EvsTestParty::BeginPlayWithPair(Wrapper)))
			{
				UWorld* World = Wrapper.GetTestWorld();
				UGameInstance* Instance = World->GetGameInstance();
				GameMode = World->GetAuthGameMode<AEvsGameMode>();
				Units = World->GetSubsystem<UEvsUnitSubsystem>();
				Battle = World->GetSubsystem<UEvsBattleSubsystem>();
				Flow = World->GetSubsystem<UEvsScreenFlowSubsystem>();
				Master = Instance->GetSubsystem<UEvsMasterDataSubsystem>();
				Inventory = Instance->GetSubsystem<UEvsInventorySubsystem>();
				Party = Instance->GetSubsystem<UEvsPartySubsystem>();
				if (Test.TestTrue(TEXT("仕組みがそろう"), GameMode && Units && Battle && Flow && Master && Inventory && Party))
				{
					Master->SetActiveServices({ TavService() });
					Units->SetLeaderLocation(FVector(300000.0, 0.0, 0.0));	// 場面のデータの敵から遠い所
					return true;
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
		void SetGold(int32 Gold)
		{
			FEvsInventoryState Bag = Inventory->GetState();
			Bag.Gold = Gold;
			Inventory->SetState(Bag);
		}
		const FEvsPartyMember* Member() const { return EvsParty::Find(Party->GetRoster(), Barbaros); }
		bool Playing() const { return Flow->GetState().Screen == EEvsScreen::Playing; }
		bool WindowOpen() const { return Flow->GetState().Screen == EEvsScreen::GuildMenu && Flow->GetState().GuildPane == EEvsGuildPane::TavernHire; }
		// 窓を開き、段を選んで決める。
		bool Hire(int32 Row, FString& Message)
		{
			if (!WindowOpen() && !GameMode->UseService(TavServiceId, Message))
			{
				return false;
			}
			Flow->SetGuildCursor(Row);
			return GameMode->ConfirmGuildMenu(Message);
		}
		// 戦って倒れたときと同じ知らせを流す（名簿からは MarkFallen が外す）。
		void Fall()
		{
			FEvsUnitDeath Death;
			Death.UnitId = GameMode->FindCompanionUnitId(Barbaros);
			Death.PersonId = Barbaros;
			Death.Team = EEvsTeam::Ally;
			Units->DespawnUnit(Death.UnitId);
			Units->OnUnitDied.Broadcast(Death);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTavernDataTest, "Evs.Game.Tavern.Data", EvsTavernTest::TavFlags)
bool FEvsTavernDataTest::RunTest(const FString& Parameters)
{
	using namespace EvsTavernTest;
	FEvsMasterData Data;
	if (!TestTrue(TEXT("実データを読める"), TavLoad(Data)))
	{
		return false;
	}
	const FEvsPersonDef* Person = Data.People.FindByPredicate([](const FEvsPersonDef& P) { return P.PersonId == Barbaros; });
	if (TestNotNull(TEXT("人物 44 がいる"), Person))
	{
		TestTrue(TEXT("バルバロスは、始めは仲間でない傭兵"), Person->Name == TEXT("バルバロス") && Person->UnitType == TEXT("merc_soldier") && !Person->Protagonist && !Person->InitiallyJoined);
		TestTrue(TEXT("台詞は決定の文のまま"), Person->HireLine.Equals(TEXT("おれの ふねは うみの まものに しずめられた。りくの けんしで よければ やとってくれ。"), ESearchCase::CaseSensitive));
	}

	TArray<EvsTownData::FTownRef> Refs;
	int32 TavernTowns = 0;
	bool bAtRecruiter = false;
	for (const FEvsTownFacilityDef& Town : Data.Towns.Towns)
	{
		EvsTownData::FTownRef& Ref = Refs.AddDefaulted_GetRef();
		Ref.Id = FName(*FString::Printf(TEXT("TWN-%06d"), Town.Tag));
		Ref.Name = Town.Name;
		TavernTowns += Town.Facilities.Contains(TEXT("Tavern")) ? 1 : 0;
		bAtRecruiter |= Town.Recruits.Contains(Barbaros);
	}
	TestFalse(TEXT("どの雇い場にもバルバロスはいない"), bAtRecruiter);
	const TArray<FEvsServiceDef> Services = EvsTownData::Build(Data.Towns, Refs, Refs[0].Id, Data.Scenario.Services).Services;
	const TArray<FEvsServiceDef> Taverns = Services.FilterByPredicate([](const FEvsServiceDef& S) { return S.Kind == EEvsServiceKind::TavernHire; });
	TestTrue(TEXT("酒場のある町は 7 つで、雇える酒場は 1 つだけ"), TavernTowns == 7 && Taverns.Num() == 1);
	if (Taverns.Num() == 1)
	{
		TestTrue(TEXT("人魚のなみだはオケアノスにあり、雇えるのはバルバロスだけ"), Taverns[0].Id == TavServiceId && Taverns[0].Name == TEXT("人魚のなみだ") && Taverns[0].People == TArray<int32>({ Barbaros }));
	}
	TestTrue(TEXT("占い師も残る"), Services.ContainsByPredicate([](const FEvsServiceDef& S) { return S.Id == TEXT("town56_fortune") && S.Kind == EEvsServiceKind::Fortune; }));

	const int32 Okeanos = Data.Towns.Towns.IndexOfByPredicate([](const FEvsTownFacilityDef& T) { return T.Tag == 56; });
	const int32 OtherTavern = Data.Towns.Towns.IndexOfByPredicate([](const FEvsTownFacilityDef& T) { return T.Tag != 56 && T.Facilities.Contains(TEXT("Tavern")); });
	const FEvsTownFacilityDef* RecruitTown = Data.Towns.Towns.FindByPredicate([](const FEvsTownFacilityDef& T) { return T.Recruits.Num() > 0; });
	if (!TestTrue(TEXT("試験に使う町がある"), Okeanos != INDEX_NONE && OtherTavern != INDEX_NONE && RecruitTown))
	{
		return false;
	}
	const int32 AlreadyRecruited = RecruitTown->Recruits[0];
	auto Passes = [&](TFunctionRef<void(FEvsTownFile&)> Change)
	{
		FEvsTownFile File = Data.Towns;
		Change(File);
		TArray<FString> Errors;
		return EvsTownData::Validate(File, Data.Items, Data.People, Errors);
	};
	TestTrue(TEXT("いまの表は通る"), Passes([](FEvsTownFile&) {}));
	TestTrue(TEXT("名前だけの酒場は通る"), Passes([&](FEvsTownFile& F) { F.Towns[Okeanos].TavernRecruits.Reset(); }));
	TestFalse(TEXT("酒場の無い町は断る"), Passes([&](FEvsTownFile& F) { F.Towns[Okeanos].Facilities.Remove(TEXT("Tavern")); }));
	TestFalse(TEXT("名前の無い酒場は断る"), Passes([&](FEvsTownFile& F) { F.Towns[Okeanos].TavernName.Reset(); }));
	TestFalse(TEXT("いない人物は断る"), Passes([&](FEvsTownFile& F) { F.Towns[Okeanos].TavernRecruits = { 99999 }; }));
	TestFalse(TEXT("主人公は断る"), Passes([&](FEvsTownFile& F) { F.Towns[Okeanos].TavernRecruits = { 1 }; }));
	TestFalse(TEXT("雇い場の人との重なりは断る"), Passes([&](FEvsTownFile& F) { F.Towns[Okeanos].TavernRecruits = { AlreadyRecruited }; }));
	TestFalse(TEXT("酒場どうしの重なりは断る"), Passes([&](FEvsTownFile& F) { F.Towns[OtherTavern].TavernName = TEXT("試験の酒場"); F.Towns[OtherTavern].TavernRecruits = { Barbaros }; }));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTavernMenuTest, "Evs.Game.Tavern.Menu", EvsTavernTest::TavFlags)
bool FEvsTavernMenuTest::RunTest(const FString& Parameters)
{
	using namespace EvsTavernTest;
	FEvsScreenFlowState State;
	TestFalse(TEXT("題名の画面では開けない"), EvsScreenFlow::OpenTavernHire(State, 5));
	State.Screen = EEvsScreen::Menu;
	TestFalse(TEXT("メニューの間は開けない"), EvsScreenFlow::OpenTavernHire(State, 5));
	State.Screen = EEvsScreen::Playing;
	TestFalse(TEXT("段が無ければ開けない"), EvsScreenFlow::OpenTavernHire(State, 0));
	TestTrue(TEXT("開くと 5 行で、先頭を選んでいる"), EvsScreenFlow::OpenTavernHire(State, 5) && State.Screen == EEvsScreen::GuildMenu && State.GuildPane == EEvsGuildPane::TavernHire
		&& EvsScreenFlow::GuildRowCount(State) == 5 && State.GuildCursor == 0);
	TestTrue(TEXT("上へ動かすと、反対の端へ回る"), EvsScreenFlow::MoveGuildCursor(State, -1) && State.GuildCursor == 4);
	TestTrue(TEXT("下へ動かすと、先頭へ回る"), EvsScreenFlow::MoveGuildCursor(State, 1) && State.GuildCursor == 0);
	TestTrue(TEXT("閉じると遊びへ戻る"), EvsScreenFlow::CloseGuildMenu(State) && State.Screen == EEvsScreen::Playing && State.GuildPane == EEvsGuildPane::Root);

	FTavRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	Rig.SetGold(1200);
	FString Message, Header;
	TArray<FString> Rows;
	Rig.GameMode->DescribeTavernHire(Header, Rows);
	TestTrue(TEXT("開く前は、文が無い"), Header.IsEmpty() && Rows.Num() == 0);
	TestTrue(TEXT("調べると窓が開く"), Rig.GameMode->UseService(TavServiceId, Message) && Rig.WindowOpen());
	Rig.GameMode->DescribeTavernHire(Header, Rows);
	TestEqual(TEXT("名前・「。」で改行した台詞・所持金"), Header,
		FString(TEXT("バルバロス\n「おれの ふねは うみの まものに しずめられた。\nりくの けんしで よければ やとってくれ。」\nしょじきん 1200 G")));
	TestEqual(TEXT("段ごとの、名前・値段・維持費"), FString::Join(Rows, TEXT("|")),
		FString(TEXT("兵士\t100\tG\t1 日\t10\tG|剣士\t200\tG\t1 日\t15\tG|戦士\t400\tG\t1 日\t20\tG|重戦士\t800\tG\t1 日\t25\tG|闘士\t1600\tG\t1 日\t30\tG")));
	TestTrue(TEXT("やめると、何も減らず、だれも加わらない"), Rig.Flow->CloseGuildMenu() && Rig.Playing() && Rig.Inventory->GetState().Gold == 1200 && !Rig.Member());
	Rig.Close(*this);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTavernHireTest, "Evs.Game.Tavern.Hire", EvsTavernTest::TavFlags)
bool FEvsTavernHireTest::RunTest(const FString& Parameters)
{
	using namespace EvsTavernTest;
	FTavRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	const FEvsGrowthTable& Growth = Rig.Master->Get().Growth;
	const TArray<int32> Ranks = EvsGrowth::HireRanks(Growth);
	const int32 RecruitTier = Rig.Party->GetRecruitTier();
	FString Message;
	TestEqual(TEXT("段は 5 つ"), Ranks.Num(), 5);
	for (int32 Row = 0; Row < Ranks.Num(); ++Row)
	{
		const FEvsMercRankDef* Tier = EvsGrowth::RankDef(Growth, Ranks[Row]);
		if (!TestNotNull(TEXT("段が表にある"), Tier))
		{
			break;
		}
		const int32 RosterBefore = Rig.Party->GetRoster().Members.Num();
		const int32 AlliesBefore = Rig.Units->GetAliveCount(EEvsTeam::Ally);
		Rig.SetGold(Tier->HirePrice - 1);
		TestFalse(FString::Printf(TEXT("%s：1 足りないと雇えない"), *Tier->Name), Rig.Hire(Row, Message));
		TestTrue(TEXT("理由が出て、お金も名簿も窓も変わらない"), !Message.IsEmpty() && Rig.Inventory->GetState().Gold == Tier->HirePrice - 1
			&& Rig.Party->GetRoster().Members.Num() == RosterBefore && Rig.WindowOpen() && Rig.Flow->GetState().GuildCursor == Row);
		Rig.SetGold(Tier->HirePrice);
		TestTrue(FString::Printf(TEXT("%s：ちょうどなら雇える（%s）"), *Tier->Name, *Message), Rig.Hire(Row, Message));
		const FEvsPartyMember* Hired = Rig.Member();
		TestTrue(TEXT("その階級・始めの経験値・傭兵の印で加わる"), Hired && Hired->bMercenary && Hired->Rank == Tier->Rank && Hired->RankExp == Tier->HireStartExp);
		TestTrue(TEXT("お金を払い、窓が閉じる"), Rig.Inventory->GetState().Gold == 0 && Rig.Playing());
		TestEqual(TEXT("味方が 1 人増える"), Rig.Units->GetAliveCount(EEvsTeam::Ally), AlliesBefore + 1);
		TestEqual(TEXT("お知らせの文"), Message, FString::Printf(TEXT("人魚のなみだ：バルバロス を %s の段（%d）で雇った"), *Tier->Name, Tier->HirePrice));
		TestTrue(TEXT("もう一度調べても、雇える人はいない"), !Rig.GameMode->UseService(TavServiceId, Message) && Rig.Playing() && Message.Contains(TEXT("いま雇える人はいません")));
		// 倒れたあとも、わかれたあとも、次の段で雇い直せる。最後の段は記録に使う。
		if (Row + 1 < Ranks.Num())
		{
			if (Row % 2 == 0)
			{
				Rig.Fall();
			}
			else
			{
				TestTrue(TEXT("わかれられる"), Rig.GameMode->DismissMercenary(Barbaros, Message));
			}
			TestTrue(TEXT("名簿と世界からいなくなる"), !Rig.Member() && Rig.GameMode->FindCompanionUnitId(Barbaros) == 0);
		}
	}
	TestEqual(TEXT("雇い場の段の控えは変わらない"), Rig.Party->GetRecruitTier(), RecruitTier);

	const FString SlotPath = UEvsSaveSubsystem::GetSlotPath(UEvsSaveSubsystem::SlotName(0));
	TestTrue(TEXT("記録できる"), Rig.GameMode->SaveToSlotIndex(0, Message));
	TestTrue(TEXT("記録のあとで別れる"), Rig.GameMode->DismissMercenary(Barbaros, Message) && !Rig.Member());
	TestTrue(TEXT("読める"), Rig.GameMode->LoadFromSlotIndex(0, Message));
	const FEvsPartyMember* Loaded = Rig.Member();
	TestTrue(TEXT("バルバロスと階級が戻る"), Loaded && Loaded->bMercenary && Loaded->Rank == Ranks.Last() && Rig.GameMode->FindCompanionUnitId(Barbaros) != 0);
	IFileManager::Get().Delete(*SlotPath, false, true, true);

	TestTrue(TEXT("戦闘の前に別れておく"), Rig.GameMode->DismissMercenary(Barbaros, Message));
	FEvsUnitSpawnParams Params;
	Params.Team = EEvsTeam::Enemy;
	Rig.Master->Get().FindUnitType(TEXT("enemy_grunt"), &Params.TypeIndex);
	Params.Location = Rig.Units->GetLeaderLocation() + FVector(200.0, 0.0, 0.0);
	Params.MaxHp = 1000000.f;
	Params.Attack = 0.f;
	Params.SpeedCm = 0.f;
	Rig.Units->SpawnUnit(Params);
	for (int32 Frame = 0; Frame < 60 && !Rig.Battle->IsInBattle(); ++Frame)
	{
		Rig.Wrapper.TickTestWorld(EvsTestTiming::FrameSec);
	}
	if (TestTrue(TEXT("戦闘になる"), Rig.Battle->IsInBattle()))
	{
		TestTrue(TEXT("戦闘中は窓が開かない"), !Rig.GameMode->UseService(TavServiceId, Message) && Rig.Playing());
	}
	Rig.Close(*this);
	return true;
}

#endif
