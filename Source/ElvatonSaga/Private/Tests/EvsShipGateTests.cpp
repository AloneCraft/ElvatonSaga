// せいなるふね（DEC-372(3)・376(5)(6)）と、時の門（DEC-358・373(2)）の試験。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "EngineUtils.h"
#include "EvsBattleSubsystem.h"
#include "EvsGameFramework.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsScreenFlowSubsystem.h"
#include "EvsTestTiming.h"
#include "EvsTimeGate.h"
#include "EvsUnitSubsystem.h"
#include "EvsWorldTimeSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsShipGate
{
	const EAutomationTestFlags Flags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	FEvsServiceDef Pier(const TCHAR* Id, const TCHAR* Town, const FVector2D& AtM)
	{
		FEvsServiceDef Def;
		Def.Id = Id;
		Def.Name = FString(Town) + TEXT("の桟橋");
		Def.Kind = EEvsServiceKind::Pier;
		Def.Town = Town;
		Def.AtTown = true;
		Def.Location = AtM;
		return Def;
	}

	EvsTravel::FTownSite Site(const TCHAR* Id, const TCHAR* Name, const FVector2D& CenterM)
	{
		EvsTravel::FTownSite Town;
		Town.Id = Id;
		Town.Name = Name;
		Town.Center = CenterM;
		Town.RadiusM = 60.0;
		return Town;
	}

	struct FRig
	{
		FTestWorldWrapper Wrapper;
		UWorld* World = nullptr;
		AEvsGameMode* GameMode = nullptr;
		UEvsUnitSubsystem* Units = nullptr;
		UEvsBattleSubsystem* Battle = nullptr;
		UEvsScreenFlowSubsystem* Flow = nullptr;
		UEvsMasterDataSubsystem* Master = nullptr;
		UEvsInventorySubsystem* Inventory = nullptr;
		UEvsPartySubsystem* Party = nullptr;
		UEvsProgressSubsystem* Progress = nullptr;

		bool Open(FAutomationTestBase& Test)
		{
			if (Test.TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)) && Test.TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithPair(Wrapper)))
			{
				World = Wrapper.GetTestWorld();
				UGameInstance* Instance = World->GetGameInstance();
				GameMode = World->GetAuthGameMode<AEvsGameMode>();
				Units = World->GetSubsystem<UEvsUnitSubsystem>();
				Battle = World->GetSubsystem<UEvsBattleSubsystem>();
				Flow = World->GetSubsystem<UEvsScreenFlowSubsystem>();
				Master = Instance->GetSubsystem<UEvsMasterDataSubsystem>();
				Inventory = Instance->GetSubsystem<UEvsInventorySubsystem>();
				Party = Instance->GetSubsystem<UEvsPartySubsystem>();
				Progress = Instance->GetSubsystem<UEvsProgressSubsystem>();
				if (Test.TestTrue(TEXT("仕組みがそろう"), GameMode && Units && Battle && Flow && Master && Inventory && Party && Progress))
				{
					// 場面のデータの敵から遠い 2 つの町。
					GameMode->SetTravelTowns({ Site(TEXT("TWN-A"), TEXT("ガレリア"), FVector2D(3000.0, 0.0)), Site(TEXT("TWN-B"), TEXT("ヘスカ"), FVector2D(5000.0, 0.0)) });
					Units->SetLeaderLocation(FVector(300000.0, 0.0, 0.0));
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
		double LeaderFromM(const FVector2D& AtM) const { return FVector2D::Distance(FVector2D(Units->GetLeaderLocation()) / 100.0, AtM); }
		// ワールドにいる仲間が、全員主人公のそば（5m）にいるか。1 人もいなければ偽。
		bool CompanionsNear() const
		{
			int32 Count = 0;
			for (const FEvsPartyMember& Member : Party->GetRoster().Members)
			{
				const int32 UnitId = Member.Protagonist ? 0 : GameMode->FindCompanionUnitId(Member.PersonId);
				FVector At;
				if (UnitId != 0 && Units->GetUnitLocation(UnitId, At))
				{
					++Count;
					if (FVector::Dist2D(At, Units->GetLeaderLocation()) > 500.0)
					{
						return false;
					}
				}
			}
			return Count > 0;
		}
		// 目の前に動かない敵を出して、戦闘にする。
		bool StartBattle()
		{
			FEvsUnitSpawnParams Params;
			Params.Team = EEvsTeam::Enemy;
			Master->Get().FindUnitType(TEXT("enemy_grunt"), &Params.TypeIndex);
			Params.Location = Units->GetLeaderLocation() + FVector(200.0, 0.0, 0.0);
			Params.MaxHp = 1000000.f;
			Params.Attack = 0.f;
			Params.SpeedCm = 0.f;
			Units->SpawnUnit(Params);
			for (int32 Frame = 0; Frame < 60 && !Battle->IsInBattle(); ++Frame)
			{
				Wrapper.TickTestWorld(EvsTestTiming::FrameSec);
			}
			return Battle->IsInBattle();
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsShipRulesTest, "Evs.Game.Ship.Rules", EvsShipGate::Flags)
bool FEvsShipRulesTest::RunTest(const FString& Parameters)
{
	using namespace EvsShipGate;
	FEvsInventoryState Bag;
	FString Error;
	TestTrue(TEXT("船が無ければ乗れず、理由が出る"), !EvsShip::CanBoard(Bag, Error) && !Error.IsEmpty());
	EvsInventory::Add(Bag, EvsShip::ShipItem, 1);
	TestTrue(TEXT("船があれば乗れる。船は減らない"), EvsShip::CanBoard(Bag, Error) && EvsInventory::GetCount(Bag, EvsShip::ShipItem) == 1);

	FEvsServiceDef Inn;
	Inn.Id = TEXT("inn");
	Inn.Kind = EEvsServiceKind::Inn;
	Inn.Town = TEXT("D");
	const FVector2D At = FVector2D::ZeroVector;
	const TArray<FEvsServiceDef> All = { Pier(TEXT("a"), TEXT("A"), At), Inn, Pier(TEXT("b"), TEXT("B"), At), Pier(TEXT("c"), TEXT("C"), At), Pier(TEXT("c2"), TEXT("C"), At) };
	const TArray<FEvsServiceDef> To = EvsShip::Destinations(All, TEXT("b"));
	TestTrue(TEXT("行き先は、いまの町を除いた桟橋のある町。1 つの町は 1 度だけ"), To.Num() == 2 && To[0].Id == FName(TEXT("a")) && To[1].Id == FName(TEXT("c")));
	TestEqual(TEXT("桟橋のある町が 1 つなら、行き先は無い"), EvsShip::Destinations({ All[0], Inn }, TEXT("a")).Num(), 0);
	TestEqual(TEXT("桟橋でない施設からは、行き先は無い"), EvsShip::Destinations(All, TEXT("inn")).Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsShipBoardTest, "Evs.Game.Ship.Board", EvsShipGate::Flags)
bool FEvsShipBoardTest::RunTest(const FString& Parameters)
{
	using namespace EvsShipGate;
	FRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	const FEvsServiceDef A = Pier(TEXT("pier_a"), TEXT("TWN-A"), FVector2D(10.0, 0.0));
	const FEvsServiceDef B = Pier(TEXT("pier_b"), TEXT("TWN-B"), FVector2D(0.0, 20.0));
	Rig.Master->SetActiveServices({ A, B });
	FString Message;
	auto Playing = [&Rig]() { return Rig.Flow->GetState().Screen == EEvsScreen::Playing; };
	TestTrue(TEXT("船が無ければ断られ、画面は変わらない"), !Rig.GameMode->UseService(A.Id, Message) && Playing() && Message.Contains(TEXT("せいなるふね")));

	FEvsInventoryState Bag = Rig.Inventory->GetState();
	EvsInventory::Add(Bag, EvsShip::ShipItem, 1);
	Rig.Inventory->SetState(Bag);
	const int32 Gold = Bag.Gold;
	Rig.Master->SetActiveServices({ A });
	TestTrue(TEXT("桟橋が 1 つだけなら、行ける港が無い"), !Rig.GameMode->UseService(A.Id, Message) && Playing() && Message.Contains(TEXT("行ける港が無い")));
	Rig.Master->SetActiveServices({ A, B });

	TestTrue(TEXT("船があれば、行き先の一覧が出る"), Rig.GameMode->UseService(A.Id, Message) && Rig.Flow->GetState().GuildPane == EEvsGuildPane::ShipPort);
	TestEqual(TEXT("行き先は、もう一方の町だけ"), FString::Join(Rig.GameMode->DescribeShipDestinations(), TEXT(",")), FString(TEXT("ヘスカ")));
	TestTrue(TEXT("閉じると遊びに戻り、移らない"), Rig.Flow->CloseGuildMenu() && Playing() && Rig.LeaderFromM(FVector2D(3000.0, 0.0)) < 1.0);
	TestTrue(TEXT("もう一度開ける"), Rig.GameMode->UseService(A.Id, Message));
	TestTrue(TEXT("決めると着く"), Rig.GameMode->ConfirmGuildMenu(Message) && Message.Contains(TEXT("ヘスカ")) && Playing());
	TestTrue(TEXT("主人公が、相手の桟橋のそばにいる"), Rig.LeaderFromM(FVector2D(5000.0, 20.0)) < 3.0);
	TestTrue(TEXT("仲間も全員そばにいる"), Rig.CompanionsNear());
	TestTrue(TEXT("船もお金も減らない"), Rig.Inventory->GetCount(EvsShip::ShipItem) == 1 && Rig.Inventory->GetState().Gold == Gold);

	if (TestTrue(TEXT("戦闘になる"), Rig.StartBattle()))
	{
		TestTrue(TEXT("戦闘中は断られる"), !Rig.GameMode->UseService(B.Id, Message) && Playing());
	}
	Rig.Close(*this);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTimeGateValidateTest, "Evs.Game.TimeGate.Validate", EvsShipGate::Flags)
bool FEvsTimeGateValidateTest::RunTest(const FString& Parameters)
{
	FEvsTimeGateFile Good;
	Good.Gates.SetNum(2);
	Good.Gates[0].Id = TEXT("a");
	Good.Gates[0].Town = TEXT("A");
	Good.Gates[0].Link = TEXT("b");
	Good.Gates[0].Flag = TEXT("story.x");
	Good.Gates[1] = Good.Gates[0];
	Good.Gates[1].Id = TEXT("b");
	Good.Gates[1].Town = TEXT("B");
	Good.Gates[1].Link = TEXT("a");
	const TSet<FString> Towns = { TEXT("A"), TEXT("B") };
	TArray<FString> Errors;
	TestTrue(TEXT("正しい表は通る"), EvsTimeGate::Validate(Good, Towns, Errors));
	auto Bad = [&](const TCHAR* What, TFunctionRef<void(FEvsTimeGateFile&)> Break)
	{
		FEvsTimeGateFile File = Good;
		Break(File);
		TArray<FString> BadErrors;
		TestFalse(What, EvsTimeGate::Validate(File, Towns, BadErrors));
	};
	Bad(TEXT("同じ id は断る"), [](FEvsTimeGateFile& F) { F.Gates[1].Id = TEXT("a"); });
	Bad(TEXT("相手のいない門は断る"), [](FEvsTimeGateFile& F) { F.Gates[0].Link = TEXT("c"); });
	Bad(TEXT("対になっていない門は断る"), [](FEvsTimeGateFile& F) { F.Gates[1].Link = TEXT("b"); });
	Bad(TEXT("知らない町は断る"), [](FEvsTimeGateFile& F) { F.Gates[0].Town = TEXT("C"); });
	Bad(TEXT("同じ町の中の対は断る"), [](FEvsTimeGateFile& F) { F.Gates[1].Town = TEXT("A"); });
	Bad(TEXT("印が空なら断る"), [](FEvsTimeGateFile& F) { F.Gates[0].Flag = NAME_None; });
	Bad(TEXT("置き場所の数が 1 つなら断る"), [](FEvsTimeGateFile& F) { F.Gates[0].At = { 1.0 }; });

	FString Reason;
	TestTrue(TEXT("印が無ければ閉じている"), !EvsTimeGate::CanUse(Good.Gates[0], [](FName) { return false; }, Reason) && !Reason.IsEmpty());
	TestTrue(TEXT("印があれば開く"), EvsTimeGate::CanUse(Good.Gates[0], [](FName Flag) { return Flag == FName(TEXT("story.x")); }, Reason));

	// 実際の表。
	FEvsMasterData Data;
	if (TestTrue(TEXT("実データを読める"), Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors)) && TestEqual(TEXT("門は 4 つ"), Data.TimeGates.Gates.Num(), 4))
	{
		auto Pair = [&Data](const TCHAR* A, const TCHAR* B)
		{
			const FEvsTimeGateDef* Gate = Data.TimeGates.Gates.FindByPredicate([A](const FEvsTimeGateDef& G) { return G.Town == A; });
			const FEvsTimeGateDef* Link = Gate ? EvsTimeGate::Find(Data.TimeGates, Gate->Link) : nullptr;
			return Link && Link->Town == B && Gate->Flag == FName(TEXT("story.lana_talked")) && Link->Flag == Gate->Flag;
		};
		TestTrue(TEXT("ガレリアとヘスカ、ローランとアーカサス城下が対"), Pair(TEXT("ガレリア"), TEXT("ヘスカ")) && Pair(TEXT("ローラン"), TEXT("アーカサス城下")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTimeGateAcceptanceTest, "Evs.Game.TimeGate.Acceptance", EvsShipGate::Flags)
bool FEvsTimeGateAcceptanceTest::RunTest(const FString& Parameters)
{
	using namespace EvsShipGate;
	FRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	auto CountGates = [&Rig]()
	{
		int32 Count = 0;
		for (TActorIterator<AEvsTimeGatePoint> It(Rig.World); It; ++It)
		{
			++Count;
		}
		return Count;
	};
	FEvsTimeGateFile Gates = Rig.Master->Get().TimeGates;
	for (FEvsTimeGateDef& Gate : Gates.Gates)
	{
		Gate.At.Reset();	// 本物の表には置き場所がある（DEC-488）ので、いったん消す
	}
	Rig.Master->SetTimeGates(Gates);
	Rig.GameMode->SpawnTimeGates();
	TestEqual(TEXT("置き場所の無い門は、世界に出ない"), CountGates(), 0);
	for (FEvsTimeGateDef& Gate : Gates.Gates)
	{
		Gate.At = { 15.0, 0.0 };
	}
	Rig.Master->SetTimeGates(Gates);
	Rig.GameMode->SpawnTimeGates();
	TestEqual(TEXT("この世界にある 2 つの町の門だけが出る"), CountGates(), 2);

	const FVector2D HereM(3015.0, 0.0);
	const FVector2D ThereM(5015.0, 0.0);
	Rig.Units->SetLeaderLocation(FVector(HereM * 100.0, 0.0));
	const int32 Gold = Rig.Inventory->GetState().Gold;
	FString Message;
	TestTrue(TEXT("ラナと話す前は閉じていて、移らない"), !Rig.GameMode->UseTimeGate(TEXT("gate_galeria"), Message) && Message.Contains(TEXT("閉ざされている")) && Rig.LeaderFromM(HereM) < 1.0);
	Rig.Progress->SetFlag(TEXT("story.lana_talked"));
	for (int32 Round = 0; Round < 2; ++Round)
	{
		TestTrue(TEXT("くぐると、相手の門のそばへ"), Rig.GameMode->UseTimeGate(TEXT("gate_galeria"), Message) && Rig.LeaderFromM(ThereM) < 3.0 && Rig.CompanionsNear());
		TestTrue(TEXT("戻れる"), Rig.GameMode->UseTimeGate(TEXT("gate_hesuka"), Message) && Rig.LeaderFromM(HereM) < 3.0 && Rig.CompanionsNear());
	}
	TestEqual(TEXT("お金は減らない"), Rig.Inventory->GetState().Gold, Gold);
	if (TestTrue(TEXT("戦闘になる"), Rig.StartBattle()))
	{
		TestFalse(TEXT("戦闘中は断られる"), Rig.GameMode->UseTimeGate(TEXT("gate_galeria"), Message));
	}
	Rig.Close(*this);
	return true;
}

#endif
