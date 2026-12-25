// 船（せいなるふね）の試験（手引き 22。DEC-372(3)・459）：乗れる条件・行き先の一覧・桟橋の仮の形・桟橋を調べて一行で移ること。
// 注意：まとめ読み込みで名前がぶつからないよう、補助の名前には Shp の頭を付ける。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsGameFramework.h"
#include "EvsScreenFlowSubsystem.h"
#include "EvsBattleSubsystem.h"
#include "EvsShip.h"
#include "EvsTownData.h"
#include "EvsUnitSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags ShpFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	FEvsServiceDef ShpPier(const TCHAR* Id, const TCHAR* Town, const FVector2D& PlaceM, FName Flag = NAME_None)
	{
		FEvsServiceDef Def;
		Def.Id = Id;
		Def.Name = FString(Id) + TEXT("の桟橋");
		Def.Kind = EEvsServiceKind::Pier;
		Def.Town = Town;
		Def.AtTown = !Def.Town.IsNone();
		Def.AtWorld = !Def.AtTown;
		Def.Location = PlaceM;
		Def.Pier.Name = Id;
		Def.Pier.Flag = Flag;
		return Def;
	}

	FString ShpIds(const TArray<const FEvsServiceDef*>& Piers)
	{
		TArray<FString> Ids;
		for (const FEvsServiceDef* Pier : Piers)
		{
			Ids.Add(Pier->Id.ToString());
		}
		return FString::Join(Ids, TEXT(","));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsShipRulesTest, "Evs.Game.Ship.Rules", ShpFlags)
bool FEvsShipRulesTest::RunTest(const FString& Parameters)
{
	FEvsInventoryState Bag;
	FString Reason;
	TestFalse(TEXT("せいなるふねが無ければ乗れない"), EvsShip::CanBoard(Bag, Reason));
	TestTrue(TEXT("理由が出る"), Reason.Contains(TEXT("せいなるふね")));
	Bag.Items.Add(EvsShip::ShipItem, 1);
	TestTrue(TEXT("持っていれば乗れる"), EvsShip::CanBoard(Bag, Reason));
	TestEqual(TEXT("確かめても減らない"), EvsInventory::GetCount(Bag, EvsShip::ShipItem), 1);

	const FName Risen(TEXT("story.yuria_risen"));
	TArray<FEvsServiceDef> Services = { ShpPier(TEXT("a"), TEXT("T_A"), FVector2D(1.0, 0.0)), ShpPier(TEXT("b"), TEXT("T_B"), FVector2D(2.0, 0.0)), ShpPier(TEXT("isle"), nullptr, FVector2D(3.0, 0.0), Risen), ShpPier(TEXT("c"), TEXT("T_C"), FVector2D(4.0, 0.0)) };
	FEvsServiceDef Inn;
	Inn.Id = TEXT("inn");
	Inn.Kind = EEvsServiceKind::Inn;
	Services.Insert(Inn, 1);
	auto None = [](FName) { return false; };
	TestEqual(TEXT("いまの桟橋と、宿と、印の立っていない島を除く"), ShpIds(EvsShip::Destinations(Services, TEXT("b"), None)), FString(TEXT("a,c")));
	TestEqual(TEXT("印が立つと、島が施設の並び順で入る"), ShpIds(EvsShip::Destinations(Services, TEXT("b"), [Risen](FName Flag) { return Flag == Risen; })), FString(TEXT("a,isle,c")));
	TestEqual(TEXT("島からも乗れて、島は一覧に出ない"), ShpIds(EvsShip::Destinations(Services, TEXT("isle"), [Risen](FName Flag) { return Flag == Risen; })), FString(TEXT("a,b,c")));
	TestEqual(TEXT("桟橋が 1 つだけなら行き先は無い"), EvsShip::Destinations({ Services[0] }, TEXT("a"), None).Num(), 0);

	TestTrue(TEXT("沖の霧が晴れるまでは、見出しに添える"), EvsShip::ChoiceHeader(true).Contains(TEXT("沖は　きりで　でられない")));
	TestFalse(TEXT("晴れたら添えない"), EvsShip::ChoiceHeader(false).Contains(TEXT("きり")));

	// 行き先の画面：遊んでいるときだけ開き、行の数だけ選べる。
	FEvsScreenFlowState State;
	State.Screen = EEvsScreen::Playing;
	TestFalse(TEXT("行き先が無ければ開かない"), EvsScreenFlow::OpenShipChoice(State, 0));
	TestTrue(TEXT("開くと船の行き先の画面"), EvsScreenFlow::OpenShipChoice(State, 2) && State.Screen == EEvsScreen::GuildMenu && State.GuildPane == EEvsGuildPane::ShipPort && EvsScreenFlow::GuildRowCount(State) == 2);
	TestTrue(TEXT("上へ押すと最後の行へ回る"), EvsScreenFlow::MoveGuildCursor(State, -1) && State.GuildCursor == 1);
	TestFalse(TEXT("開いている間は、重ねて開かない"), EvsScreenFlow::OpenShipChoice(State, 2));
	return true;
}

// ユリア島と輪の島々（DEC-446・405・441）：本物のデータで、印が立つまで行き先に出ない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsShipYuriaTest, "Evs.Game.Ship.Yuria", ShpFlags)
bool FEvsShipYuriaTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	TArray<FString> Errors;
	if (!TestTrue(TEXT("実際のマスターデータが読める"), Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors)))
	{
		return false;
	}
	const TArray<FEvsServiceDef> Far = EvsTownData::FarPierServices(Data.Towns, TEXT("W2"));
	const FName Risen(TEXT("story.yuria_risen"));
	TestEqual(TEXT("はじめは、どちらも出ない"), EvsShip::Destinations(Far, NAME_None, [](FName) { return false; }).Num(), 0);
	TestEqual(TEXT("めがみぞうを見せるとユリア島が出る"), ShpIds(EvsShip::Destinations(Far, NAME_None, [Risen](FName Flag) { return Flag == Risen; })), FString(TEXT("pier_yuria")));
	TestEqual(TEXT("沖の霧が晴れると輪の島々が出る"), ShpIds(EvsShip::Destinations(Far, NAME_None, [](FName Flag) { return Flag == EvsShip::SeaFogFlag; })), FString(TEXT("pier_ring_isles")));

	// 神官は、ドルフの桟橋のそばに立つ（手引き 41 の 4 節）。
	const FEvsTalkerDef* Priest = Data.Scenario.Talkers.FindByPredicate([](const FEvsTalkerDef& T) { return T.Id == TEXT("dolf_priest"); });
	TestTrue(TEXT("ドルフの神官がドルフの桟橋のそばにいる"), Priest && Priest->NearService == TEXT("town48_pier") && Priest->Location.Equals(FVector2D(-3.0, 2.0)));
	TestNotNull(TEXT("神官に話しかけると始まる台本がある"), Data.FindEvent(TEXT("dolf_priest"), TEXT("talk")));
	TestTrue(TEXT("せいなるふねと、ふねのしんじゅがある"), Data.FindItem(EvsShip::ShipItem) && Data.FindItem(TEXT("key_fune_no_shinju")));
	return true;
}

// 桟橋の仮の形：岸を下りる石段が水ぎわまで続き、その先に板が出る。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsShipShapeTest, "Evs.Game.Ship.Shape", ShpFlags)
bool FEvsShipShapeTest::RunTest(const FString& Parameters)
{
	// 5m 平らで、そこから 1m 進むごとに 1m 下がる岸。高さ 20m、海は 0m。途中に小さなこぶがある。
	auto Slope = [](double Along) { return 20.0 - FMath::Max(0.0, Along - 5.0) + (Along > 12.0 && Along < 12.5 ? 1.5 : 0.0); };
	const EvsShip::FPierShape Shape = EvsShip::MakePierShape(0.0, Slope);
	if (!TestTrue(TEXT("水ぎわまで届く"), Shape.bReachesWater && Shape.Steps.Num() > 2 && Shape.Planks.Num() > 0))
	{
		return false;
	}
	TestTrue(TEXT("水ぎわは 25m のあたり"), FMath::IsNearlyEqual(Shape.ShoreM, 25.0, 1.0));
	bool bDown = true;
	for (int32 Index = 1; Index < Shape.Steps.Num(); ++Index)
	{
		bDown = bDown && Shape.Steps[Index].Z <= Shape.Steps[Index - 1].Z && Shape.Steps[Index].Z >= Shape.Steps[Index - 1].Z - 1.5;
	}
	TestTrue(TEXT("石段は上り直さず、少しずつ下りる"), bDown);
	TestTrue(TEXT("石段は調べる所のそばから、水ぎわまで"), Shape.Steps[0].X < 2.0 && Shape.ShoreM - Shape.Steps.Last().X < 1.0);
	bool bOver = true;
	for (const FVector& Plank : Shape.Planks)
	{
		bOver = bOver && Plank.X >= Shape.ShoreM - 0.01 && Plank.Z > 0.3 && Plank.Z < 1.5;
	}
	TestTrue(TEXT("板は水ぎわから先、水面の少し上"), bOver && Shape.Planks.Last().X > Shape.ShoreM + 6.0);
	TestTrue(TEXT("舟は板の横の水の上"), FMath::Abs(Shape.Boat.Y) > EvsShip::WidthM * 0.5 && FMath::Abs(Shape.Boat.Z) < 0.5);
	const EvsShip::FPierShape Dry = EvsShip::MakePierShape(0.0, [](double) { return 20.0; });
	TestTrue(TEXT("水が無ければ何も出さない"), !Dry.bReachesWater && Dry.Steps.Num() == 0 && Dry.Planks.Num() == 0);
	return true;
}

// 桟橋を調べ、行き先を選び、一行全員で移る（ワールドあり）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsShipBoardTest, "Evs.Game.Ship.Board", ShpFlags)
bool FEvsShipBoardTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper Wrapper;
	if (!TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)) ||
		!TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithEveryone(Wrapper)))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	UWorld* World = Wrapper.GetTestWorld();
	UGameInstance* GameInstance = World->GetGameInstance();
	AEvsGameMode* GameMode = World->GetAuthGameMode<AEvsGameMode>();
	UEvsUnitSubsystem* Units = World->GetSubsystem<UEvsUnitSubsystem>();
	UEvsScreenFlowSubsystem* Flow = World->GetSubsystem<UEvsScreenFlowSubsystem>();
	UEvsMasterDataSubsystem* Master = GameInstance ? GameInstance->GetSubsystem<UEvsMasterDataSubsystem>() : nullptr;
	UEvsInventorySubsystem* Inventory = GameInstance ? GameInstance->GetSubsystem<UEvsInventorySubsystem>() : nullptr;
	UEvsPartySubsystem* Party = GameInstance ? GameInstance->GetSubsystem<UEvsPartySubsystem>() : nullptr;
	UEvsProgressSubsystem* Progress = GameInstance ? GameInstance->GetSubsystem<UEvsProgressSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("進行役"), GameMode) || !TestNotNull(TEXT("人物の表"), Units) || !TestNotNull(TEXT("画面の流れ"), Flow) || !TestNotNull(TEXT("マスターデータ"), Master)
		|| !TestNotNull(TEXT("持ち物"), Inventory) || !TestNotNull(TEXT("名簿"), Party) || !TestNotNull(TEXT("進行"), Progress))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	const FName Risen(TEXT("story.yuria_risen"));
	const FVector2D TownA(3000.0, 0.0), TownB(-3000.0, 500.0), PierB(120.0, -30.0), IsleM(0.0, 5000.0);
	EvsTravel::FTownSite SiteA, SiteB;
	SiteA.Id = TEXT("T_A");
	SiteA.Name = TEXT("町A");
	SiteA.Center = TownA;
	SiteA.RadiusM = 50.0;
	SiteB.Id = TEXT("T_B");
	SiteB.Name = TEXT("町B");
	SiteB.Center = TownB;
	SiteB.RadiusM = 50.0;
	GameMode->SetTravelTowns({ SiteA, SiteB });
	const TArray<FEvsServiceDef> Two = { ShpPier(TEXT("a"), TEXT("T_A"), FVector2D(100.0, 0.0)), ShpPier(TEXT("b"), TEXT("T_B"), PierB), ShpPier(TEXT("ユリア島"), nullptr, IsleM, Risen) };
	Progress->SetFlags({});
	Units->SetLeaderLocation(FVector((TownA.X + 100.0) * 100.0, TownA.Y * 100.0, 0.0));
	FString Message;
	auto SetShip = [Inventory](int32 Num)
	{
		FEvsInventoryState Bag;
		Bag.Gold = 321;
		if (Num > 0)
		{
			Bag.Items.Add(EvsShip::ShipItem, Num);
		}
		Inventory->SetState(Bag);
	};
	auto PartyNear = [&](const FVector2D& PlaceM)
	{
		const FVector Leader = Units->GetLeaderLocation();
		bool bNear = FVector2D::Distance(FVector2D(Leader.X, Leader.Y), PlaceM * 100.0) <= EvsSceneCamera::WarpBesideCm * 2.0;
		int32 Companions = 0;
		for (const FEvsPartyMember& Member : Party->GetRoster().Members)
		{
			const int32 UnitId = Member.Protagonist ? 0 : GameMode->FindCompanionUnitId(Member.PersonId);
			FVector Where;
			if (UnitId != 0)
			{
				++Companions;
				bNear = bNear && Units->GetUnitLocation(UnitId, Where) && FVector2D::Distance(FVector2D(Where.X, Where.Y), PlaceM * 100.0) <= EvsSceneCamera::WarpBesideCm * 3.0;
			}
		}
		return bNear && Companions > 0;
	};

	// 船が無い。
	Master->SetActiveServices(Two);
	SetShip(0);
	TestFalse(TEXT("せいなるふねが無ければ乗れない"), GameMode->UseService(TEXT("a"), Message));
	TestTrue(TEXT("理由が出て、画面は遊びのまま"), Message.Contains(TEXT("せいなるふねを")) && Flow->GetState().Screen == EEvsScreen::Playing);

	// 桟橋が 1 つだけ。
	SetShip(1);
	Master->SetActiveServices({ Two[0] });
	TestFalse(TEXT("ほかに桟橋が無ければ、行けない"), GameMode->UseService(TEXT("a"), Message));
	TestTrue(TEXT("行ける港が無いと出て、画面は開かない"), Message.Contains(TEXT("行ける港が無い")) && Flow->GetState().Screen == EEvsScreen::Playing);

	// 乗る。
	Master->SetActiveServices(Two);
	const double HoursBefore = Progress->TimeOfDayHours;
	TestTrue(FString::Printf(TEXT("船を持って調べると、行き先の画面が開く（%s）"), *Message), GameMode->UseService(TEXT("a"), Message) && Flow->GetState().Screen == EEvsScreen::GuildMenu && Flow->GetState().GuildPane == EEvsGuildPane::ShipPort);
	TestEqual(TEXT("行き先は町B だけ（印の無い島は出ない）"), FString::Join(GameMode->DescribeShipDestinations(), TEXT(",")), FString(TEXT("町B")));
	TestTrue(TEXT("沖の霧はまだ晴れていない"), GameMode->IsSeaFogged());
	TestTrue(TEXT("決めると移る"), GameMode->ConfirmGuildMenu(Message));
	TestTrue(TEXT("着いたと出る"), Message.Contains(TEXT("町B")) && Message.Contains(TEXT("ついた")));
	TestTrue(TEXT("主人公と仲間の全員が、町B の桟橋のそばにいる"), PartyNear(TownB + PierB));
	TestTrue(TEXT("画面が遊びへ戻る"), Flow->GetState().Screen == EEvsScreen::Playing);
	TestTrue(TEXT("船も、お金も、時刻も減らない"), Inventory->GetCount(EvsShip::ShipItem) == 1 && Inventory->GetState().Gold == 321 && FMath::IsNearlyEqual(Progress->TimeOfDayHours, HoursBefore, 0.001));

	// 島の印が立つと、島へも行ける。島からも帰れる。
	Progress->SetFlags({ Risen });
	TestTrue(TEXT("町B の桟橋から、もう一度乗れる"), GameMode->UseService(TEXT("b"), Message));
	TestEqual(TEXT("島が一覧に出る"), FString::Join(GameMode->DescribeShipDestinations(), TEXT(",")), FString(TEXT("町A,ユリア島")));
	Flow->MoveGuildCursor(1);
	TestTrue(TEXT("島へ移る"), GameMode->ConfirmGuildMenu(Message) && PartyNear(IsleM));
	TestTrue(TEXT("島からも乗れる"), GameMode->UseService(TEXT("ユリア島"), Message));
	TestEqual(TEXT("島からは、2 つの町へ行ける"), FString::Join(GameMode->DescribeShipDestinations(), TEXT(",")), FString(TEXT("町A,町B")));

	// 画面を開いたまま船が無くなったら、移らない。閉じれば遊びへ戻る。
	SetShip(0);
	TestFalse(TEXT("船が無くなっていたら移らない"), GameMode->ConfirmGuildMenu(Message));
	TestTrue(TEXT("その場にいる"), PartyNear(IsleM));
	Flow->CloseGuildMenu();
	TestTrue(TEXT("閉じると遊びへ戻る"), Flow->GetState().Screen == EEvsScreen::Playing);

	// 戦闘中は乗れない。
	SetShip(1);
	UEvsBattleSubsystem* Battle = World->GetSubsystem<UEvsBattleSubsystem>();
	int32 GruntIndex = INDEX_NONE;
	const FEvsUnitTypeDef* Grunt = Master->Get().FindUnitType(TEXT("enemy_grunt"), &GruntIndex);
	if (TestNotNull(TEXT("戦闘の進行"), Battle) && TestNotNull(TEXT("敵の種類 enemy_grunt がある"), Grunt))
	{
		FEvsUnitSpawnParams Params;
		Params.TypeIndex = GruntIndex;
		Params.Team = EEvsTeam::Enemy;
		Params.Location = Units->GetLeaderLocation() + FVector(2000.0, 0.0, 0.0);
		Params.MaxHp = 1000000.f;
		Params.Attack = 0.f;
		Params.SpeedCm = 0.f;
		Params.AggroCm = Grunt->AggroM * 100.f;
		Params.AggroKeepScale = Grunt->AggroKeepScale;
		Units->SpawnUnit(Params);
		for (int32 Frame = 0; Frame < 30; ++Frame)
		{
			Wrapper.TickTestWorld(1.f / 60.f);
		}
		if (TestTrue(TEXT("敵が近くにいて、戦闘中"), Battle->IsInBattle()))
		{
			TestFalse(TEXT("戦闘中は乗れない"), GameMode->UseService(TEXT("ユリア島"), Message));
			TestTrue(TEXT("画面は遊びのまま"), Flow->GetState().Screen == EEvsScreen::Playing);
		}
	}
	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

#endif
