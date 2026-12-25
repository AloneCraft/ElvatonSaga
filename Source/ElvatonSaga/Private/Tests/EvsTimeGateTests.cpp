// 時の門の試験（手引き 24・41。DEC-460）。
// 確かめるのは外から見える結果：表の断り方、本物の 4 つの門が世界の町の空いた所に 2 組で立つこと、門を開けるまでの道のりに門が要らないこと、
// 閉じていれば動かず、開けば一行全員が移って、お金も時刻も変わらないこと。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Engine/GameInstance.h"
#include "EvsTimeGate.h"
#include "EvsTimeGateActor.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsGameFramework.h"
#include "EvsUnitSubsystem.h"
#include "EvsBattleSubsystem.h"
#include "EvsWorldDoc.h"
#include "EvsWorldGen.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsTimeGateTest
{
	const EAutomationTestFlags Flags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
	const TCHAR* const Lana = TEXT("story.lana_talked");

	FEvsTimeGateDef Gate(const TCHAR* Id, const TCHAR* Town, const TCHAR* Link, const FVector2D& At)
	{
		FEvsTimeGateDef Def;
		Def.Id = Id;
		Def.Town = Town;
		Def.Link = Link;
		Def.Flag = Lana;
		Def.At = At;
		return Def;
	}

	FEvsTimeGateFile Pair()
	{
		FEvsTimeGateFile File;
		File.Gates = { Gate(TEXT("ga"), TEXT("T_A"), TEXT("gb"), FVector2D(30.0, 0.0)), Gate(TEXT("gb"), TEXT("T_B"), TEXT("ga"), FVector2D(0.0, -40.0)) };
		return File;
	}

	bool LoadAll(FAutomationTestBase& Test, FEvsMasterData& Data, FEvsWorldDoc& Doc, const TCHAR* World)
	{
		TArray<FString> Errors;
		const bool bOk = Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors) && EvsWorldDocIO::Load(FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData") / World), Doc, Errors);
		for (const FString& Error : Errors) { Test.AddError(Error); }
		return Test.TestTrue(FString(World) + TEXT("：マスターデータと世界を読める"), bOk);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTimeGateValidateTest, "Evs.Game.TimeGate.Validate", EvsTimeGateTest::Flags)
bool FEvsTimeGateValidateTest::RunTest(const FString& Parameters)
{
	const TSet<FName> Towns = { TEXT("T_A"), TEXT("T_B") };
	TArray<FString> Errors;
	TestTrue(TEXT("正しい 2 つの門は通る"), EvsTimeGate::Validate(EvsTimeGateTest::Pair(), Towns, Errors) && Errors.Num() == 0);
	auto Refused = [&](const TCHAR* What, TFunctionRef<void(FEvsTimeGateFile&)> Change, const TCHAR* Text)
	{
		FEvsTimeGateFile File = EvsTimeGateTest::Pair();
		Change(File);
		Errors.Reset();
		TestTrue(FString::Printf(TEXT("%s は断る"), What), !EvsTimeGate::Validate(File, Towns, Errors) && Errors.ContainsByPredicate([Text](const FString& E) { return E.Contains(Text); }));
	};
	Refused(TEXT("重なった ID"), [](FEvsTimeGateFile& F) { const FEvsTimeGateDef Same = F.Gates[0]; F.Gates.Add(Same); }, TEXT("重複"));
	Refused(TEXT("相手が無い門"), [](FEvsTimeGateFile& F) { F.Gates[0].Link = TEXT("gx"); }, TEXT("gx"));
	Refused(TEXT("片道の門"), [](FEvsTimeGateFile& F) { F.Gates.Add(EvsTimeGateTest::Gate(TEXT("gc"), TEXT("T_A"), TEXT("gb"), FVector2D(1.0, 1.0))); }, TEXT("対になっていません"));
	Refused(TEXT("知らない町"), [](FEvsTimeGateFile& F) { F.Gates[1].Town = TEXT("T_X"); }, TEXT("T_X"));
	Refused(TEXT("同じ町の相手"), [](FEvsTimeGateFile& F) { F.Gates[1].Town = TEXT("T_A"); }, TEXT("同じ町"));
	Refused(TEXT("自分につながる門"), [](FEvsTimeGateFile& F) { F.Gates.SetNum(1); F.Gates[0].Link = F.Gates[0].Id; }, TEXT("同じ町"));
	Refused(TEXT("印が空の門"), [](FEvsTimeGateFile& F) { F.Gates[0].Flag = NAME_None; }, TEXT("flag"));
	FEvsTimeGateFile NoPlace = EvsTimeGateTest::Pair();
	NoPlace.Gates[0].At = FVector2D::ZeroVector;
	Errors.Reset();
	TestTrue(TEXT("場所の無い門は誤りでない"), EvsTimeGate::Validate(NoPlace, Towns, Errors) && !NoPlace.Gates[0].HasPlace());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTimeGateCanUseTest, "Evs.Game.TimeGate.CanUse", EvsTimeGateTest::Flags)
bool FEvsTimeGateCanUseTest::RunTest(const FString& Parameters)
{
	const FEvsTimeGateDef Gate = EvsTimeGateTest::Pair().Gates[0];
	FString Why;
	TestFalse(TEXT("印が無ければ閉じている"), EvsTimeGate::CanUse(Gate, [](FName) { return false; }, Why));
	TestTrue(TEXT("理由が出る"), Why.Contains(TEXT("閉ざされている")));
	TestTrue(TEXT("その門の印が立てば開く"), EvsTimeGate::CanUse(Gate, [](FName Flag) { return Flag == FName(EvsTimeGateTest::Lana); }, Why));
	TestTrue(TEXT("抜けた先で立つ所は、門から町の中心へ 4m"), EvsTimeGate::ArrivalOffsetM(Gate).Equals(FVector2D(26.0, 0.0), 0.001));
	return true;
}

// 本物の表：4 つの門が 2 組。W1・W2 の町にあり、門も抜けた先も、平らで、建物に重ならず、水の外。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTimeGateDataTest, "Evs.Game.TimeGate.Data", EvsTimeGateTest::Flags)
bool FEvsTimeGateDataTest::RunTest(const FString& Parameters)
{
	for (const TCHAR* World : { TEXT("W1"), TEXT("W2") })
	{
		FEvsMasterData Data;
		FEvsWorldDoc Doc;
		if (!EvsTimeGateTest::LoadAll(*this, Data, Doc, World))
		{
			return false;
		}
		TSet<FName> Towns;
		for (const FEvsTownDef& Town : Doc.Towns) { Towns.Add(FName(*Town.Id)); }
		TArray<FString> Errors;
		TestTrue(FString::Printf(TEXT("%s：門の表が、世界の町で正しい（%s）"), World, *FString::Join(Errors, TEXT(" / "))), EvsTimeGate::Validate(Data.TimeGates, Towns, Errors));
		TestFalse(TEXT("門を開ける台本がある"), Data.EventErrors.ContainsByPredicate([](const FEvsEventError& E) { return E.File.Contains(TEXT("time_gates.json")); }));
		TArray<FString> Pairs;
		const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
		const FEvsTerrainSampler Base = Doc.MakeTerrainSampler();
		const FEvsGenTerrain Terrain(Base, Plan);
		for (const FEvsTimeGateDef& Gate : Data.TimeGates.Gates)
		{
			const FEvsTownDef* Town = Doc.FindTown(Gate.Town.ToString());
			const FEvsTimeGateDef* Other = EvsTimeGate::Find(Data.TimeGates, Gate.Link);
			const FEvsTownDef* Far = Other ? Doc.FindTown(Other->Town.ToString()) : nullptr;
			if (!TestTrue(Gate.Id.ToString() + TEXT("：町と相手と場所がある"), Town && Far && Gate.HasPlace()))
			{
				continue;
			}
			Pairs.Add(Town->Name + TEXT("→") + Far->Name);
			const FString Name = FString(World) + TEXT(" ") + Town->Name;
			TestTrue(Name + TEXT("：門は町の中"), Gate.At.Size() < Town->RadiusM);
			const FVector2D GateM = Town->Center + Gate.At, OutM = Town->Center + EvsTimeGate::ArrivalOffsetM(Gate);
			const double Z = Terrain.HeightM(OutM.X, OutM.Y);
			TestTrue(Name + TEXT("：水の外"), Z > Doc.Terrain.SeaLevelM + 0.5);
			double Off = FMath::Abs(Terrain.HeightM(GateM.X, GateM.Y) - Z);
			for (int32 Dir = 0; Dir < 16; ++Dir)
			{
				const double Angle = UE_DOUBLE_PI * Dir / 8.0;
				Off = FMath::Max(Off, FMath::Abs(Terrain.HeightM(OutM.X + FMath::Cos(Angle) * 4.0, OutM.Y + FMath::Sin(Angle) * 4.0) - Z));
			}
			TestTrue(FString::Printf(TEXT("%s：門と抜けた先は平ら（差 %.2fm）"), *Name, Off), Off < 0.5);
			bool bClear = true;
			for (const FEvsGenBuilding& Building : Plan.Buildings)
			{
				const double Reach = FVector2D(Building.SizeM.X, Building.SizeM.Y).Size() * 0.5 + 4.0;
				bClear = bClear && FVector2D::Distance(Building.WorldPosM, GateM) > Reach && FVector2D::Distance(Building.WorldPosM, OutM) > Reach;
			}
			TestTrue(Name + TEXT("：建物から離れている"), bClear);
		}
		Pairs.Sort();
		TArray<FString> Want = { TEXT("ガレリア→ヘスカ"), TEXT("ヘスカ→ガレリア"), TEXT("ローラン→アーカサス城下"), TEXT("アーカサス城下→ローラン") };
		Want.Sort();
		TestEqual(*(FString(World) + TEXT("：つながり方")), FString::Join(Pairs, TEXT(" ")), FString::Join(Want, TEXT(" ")));
	}
	return true;
}

// ラナと話すまでに要る所が、どれも時の門を使わずに着ける（DEC-446。前の決まりでは、門を開ける人が門の先にいた）。
// 街道でつながる町を歩き、船は桟橋どうしをつなぐ。ユリア島の中の歩きは Evs.Game.World.Rainbow が見る。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTimeGateReachTest, "Evs.Game.TimeGate.Reach", EvsTimeGateTest::Flags)
bool FEvsTimeGateReachTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	FEvsWorldDoc Doc;
	if (!EvsTimeGateTest::LoadAll(*this, Data, Doc, TEXT("W1")))
	{
		return false;
	}
	auto TownOf = [&Doc](const TCHAR* Name) { const FEvsTownDef* T = Doc.Towns.FindByPredicate([Name](const FEvsTownDef& D) { return D.Name == Name; }); return T ? T->Id : FString(); };
	const FString Galeria = TownOf(TEXT("ガレリア"));
	auto Walk = [&Doc](const FString& From)
	{
		TSet<FString> Seen = { From };
		TArray<FString> Queue = { From };
		for (int32 Head = 0; Head < Queue.Num(); ++Head)
		{
			const FString Here = Queue[Head];
			for (const FEvsConnectionDef& Road : Doc.Roads.Connections)
			{
				const FString Next = Road.FromTown == Here ? Road.ToTown : Road.ToTown == Here ? Road.FromTown : FString();
				if (!Next.IsEmpty() && !Seen.Contains(Next))
				{
					Seen.Add(Next);
					Queue.Add(Next);
				}
			}
		}
		return Seen;
	};
	const TSet<FString> OnFoot = Walk(Galeria);
	TestFalse(TEXT("アーカサス城下へは、歩いては行けない"), OnFoot.Contains(TownOf(TEXT("アーカサス城下"))));

	// めがみぞうの箱と、島を呼ぶ神官は、歩いて行ける町にある。
	const FEvsChestDef* Statue = Data.Scenario.Chests.FindByPredicate([](const FEvsChestDef& C) { return C.Item == FName(TEXT("key_megamizou")); });
	const FEvsTalkerDef* Priest = Data.Scenario.Talkers.FindByPredicate([](const FEvsTalkerDef& T) { return T.Id == FName(TEXT("doros_priest")); });
	TestTrue(TEXT("めがみぞうの箱は、ガレリアにある"), Statue && Statue->Town == Galeria && Statue->OpenFlag.IsNone());
	TestTrue(TEXT("神官はドロス島にいて、歩いて行ける"), Priest && Priest->Town == TownOf(TEXT("ドロス島")) && OnFoot.Contains(Priest->Town) && Priest->From.IsEmpty());
	TArray<FName> Raised;
	if (const FEvsEventDef* Event = Data.FindEvent(TEXT("doros_priest"), TEXT("talk"))) { EvsEvent::CollectFlags(*Event, Raised); }
	const FEvsPierDef* Isle = Data.Towns.FarPiers.FindByPredicate([](const FEvsPierDef& P) { return P.World == TEXT("W1") && P.Name == TEXT("ユリア島"); });
	if (TestNotNull(TEXT("ユリア島の桟橋がある"), Isle))
	{
		TestTrue(TEXT("神官の台本が、桟橋の出る印を立てる"), Raised.Contains(Isle->Flag));
	}
	// 船をもらうドルフの神官と、歩いて行ける桟橋の町。
	const FEvsTownFacilityDef* Port = Data.Towns.Towns.FindByPredicate([&](const FEvsTownFacilityDef& T) { return T.Facilities.Contains(TEXT("Pier")) && OnFoot.Contains(TownOf(*T.Name)); });
	TestNotNull(TEXT("歩いて行ける町に、桟橋がある"), Port);
	// にじのたねは、同じ島の洞窟の中。
	const FEvsChestDef* Seed = Data.Scenario.Chests.FindByPredicate([](const FEvsChestDef& C) { return C.Item == FName(TEXT("key_niji_no_tane")); });
	const FEvsYuriaIslandDef* Island = EvsYuriaIsland::Find(Data.YuriaIsland, TEXT("W1"));
	const FEvsTalkerDef* Lana = Data.Scenario.Talkers.FindByPredicate([](const FEvsTalkerDef& T) { return T.Id == FName(TEXT("lana")); });
	TestTrue(TEXT("にじのたねは、ユリア島の洞窟の箱"), Seed && Seed->Dungeon == TEXT("yuria_cave") && Island && Island->Item == Seed->Item);
	TestTrue(TEXT("ラナは神殿に、はじめからいる"), Lana && Lana->Place == EvsYuriaIsland::TemplePlace() && Lana->From.IsEmpty() && Lana->Until.IsEmpty());
	Raised.Reset();
	if (const FEvsEventDef* Event = Data.FindEvent(TEXT("lana"), TEXT("talk"))) { EvsEvent::CollectFlags(*Event, Raised); }
	TestTrue(TEXT("ラナの台本が、門を開ける印を立てる"), Raised.Contains(FName(EvsTimeGateTest::Lana)));
	return true;
}

// 新しく置いた人と宝箱が、建物・ほかの人・水に入っていない（手引き 41 の 4 節）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTownFolkFreeTest, "Evs.Game.TownFolk.Free", EvsTimeGateTest::Flags)
bool FEvsTownFolkFreeTest::RunTest(const FString& Parameters)
{
	for (const TCHAR* World : { TEXT("W1"), TEXT("W2") })
	{
		FEvsMasterData Data;
		FEvsWorldDoc Doc;
		if (!EvsTimeGateTest::LoadAll(*this, Data, Doc, World))
		{
			return false;
		}
		const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
		const FEvsTerrainSampler Base = Doc.MakeTerrainSampler();
		const FEvsGenTerrain Terrain(Base, Plan);
		auto CheckSpot = [&](const FString& Name, const FEvsTownDef& Town, const FVector2D& Offset, bool bStreet)
		{
			const FVector2D At = Town.Center + Offset;
			const double Z = Terrain.HeightM(At.X, At.Y);
			TestTrue(Name + TEXT("：水の外"), Z > Doc.Terrain.SeaLevelM + 0.5);
			double Off = 0.0;
			for (int32 Dir = 0; Dir < 8; ++Dir)
			{
				const double Angle = UE_DOUBLE_PI * Dir / 4.0;
				Off = FMath::Max(Off, FMath::Abs(Terrain.HeightM(At.X + FMath::Cos(Angle) * 2.0, At.Y + FMath::Sin(Angle) * 2.0) - Z));
			}
			TestTrue(FString::Printf(TEXT("%s：足元は平ら（差 %.2fm）"), *Name, Off), Off < 0.5);
			double Nearest = 1.0e9;
			for (const FEvsGenBuilding& Building : Plan.Buildings)
			{
				// 建物の向きに合わせて、壁までの距離を測る。
				const double Yaw = FMath::DegreesToRadians(Building.WorldYawDeg);
				const FVector2D D = At - Building.WorldPosM;
				const double X = FMath::Abs(D.X * FMath::Cos(Yaw) + D.Y * FMath::Sin(Yaw)) - Building.SizeM.X * 0.5, Y = FMath::Abs(-D.X * FMath::Sin(Yaw) + D.Y * FMath::Cos(Yaw)) - Building.SizeM.Y * 0.5;
				Nearest = FMath::Min(Nearest, FMath::Max(X, Y));
			}
			TestTrue(FString::Printf(TEXT("%s：建物の壁まで %.1fm"), *Name, Nearest), Nearest > 1.5);
			double Street = 1.0e9;
			for (const FEvsGenStrip& Strip : Plan.Streets)
			{
				for (int32 I = 1; I < Strip.PointsM.Num(); ++I)
				{
					const FVector2D A = Strip.PointsM[I - 1], AB = Strip.PointsM[I] - A;
					const double T = AB.SizeSquared() > 0.0 ? FMath::Clamp(FVector2D::DotProduct(At - A, AB) / AB.SizeSquared(), 0.0, 1.0) : 0.0;
					Street = FMath::Min(Street, FVector2D::Distance(At, A + AB * T) - Strip.WidthM * 0.5);
				}
			}
			TestTrue(FString::Printf(TEXT("%s：道の端まで %.1fm"), *Name, Street), !bStreet || Street > 0.5);
		};
		for (const TCHAR* Id : { TEXT("doros_priest"), TEXT("gura"), TEXT("louida") })
		{
			const FEvsTalkerDef* Talker = Data.Scenario.Talkers.FindByPredicate([Id](const FEvsTalkerDef& T) { return T.Id == FName(Id); });
			const FEvsTownDef* Town = Talker ? Doc.FindTown(Talker->Town) : nullptr;
			if (!TestTrue(FString(Id) + TEXT("：町にいる"), Town != nullptr))
			{
				continue;
			}
			const FVector2D At(Talker->Location.X, Talker->Location.Y);
			CheckSpot(FString(World) + TEXT(" ") + Id, *Town, At, true);
			for (const FEvsTalkerDef& Other : Data.Scenario.Talkers)
			{
				TestTrue(FString::Printf(TEXT("%s は %s と重ならない"), Id, *Other.Id.ToString()), &Other == Talker || Other.Town != Talker->Town || FVector2D::Distance(At, FVector2D(Other.Location.X, Other.Location.Y)) > 3.0);
			}
			for (const FEvsTimeGateDef& Gate : Data.TimeGates.Gates)
			{
				TestTrue(FString::Printf(TEXT("%s は、門の前をふさがない"), Id), Gate.Town.ToString() != Talker->Town || FVector2D::Distance(At, EvsTimeGate::ArrivalOffsetM(Gate)) > 3.0);
			}
		}
		const FEvsChestDef* Statue = Data.Scenario.Chests.FindByPredicate([](const FEvsChestDef& C) { return C.Id == FName(TEXT("galeria_megamizou")); });
		const FEvsTownDef* Galeria = Statue ? Doc.FindTown(Statue->Town) : nullptr;
		if (TestTrue(TEXT("めがみぞうの箱の町がある"), Galeria != nullptr))
		{
			CheckSpot(FString(World) + TEXT(" めがみぞうの箱"), *Galeria, FVector2D(Statue->Location.X, Statue->Location.Y), true);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTimeGateAcceptanceTest, "Evs.Game.TimeGate.Acceptance", EvsTimeGateTest::Flags)
bool FEvsTimeGateAcceptanceTest::RunTest(const FString& Parameters)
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
	UEvsMasterDataSubsystem* Master = GameInstance ? GameInstance->GetSubsystem<UEvsMasterDataSubsystem>() : nullptr;
	UEvsInventorySubsystem* Inventory = GameInstance ? GameInstance->GetSubsystem<UEvsInventorySubsystem>() : nullptr;
	UEvsPartySubsystem* Party = GameInstance ? GameInstance->GetSubsystem<UEvsPartySubsystem>() : nullptr;
	UEvsProgressSubsystem* Progress = GameInstance ? GameInstance->GetSubsystem<UEvsProgressSubsystem>() : nullptr;
	if (!TestTrue(TEXT("仕組みがそろっている"), GameMode && Units && Master && Inventory && Party && Progress))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	GameMode->CloseDialogue();
	const FVector2D TownA(3000.0, 0.0), TownB(-3000.0, 500.0);
	EvsTravel::FTownSite SiteA, SiteB;
	SiteA.Id = TEXT("T_A");
	SiteA.Name = TEXT("町A");
	SiteA.Center = TownA;
	SiteA.RadiusM = 80.0;
	SiteB.Id = TEXT("T_B");
	SiteB.Name = TEXT("町B");
	SiteB.Center = TownB;
	SiteB.RadiusM = 80.0;
	GameMode->SpawnTimeGates();
	TestEqual(TEXT("町の無い世界では、門を出さない"), GameMode->GetTimeGates().Num(), 0);
	GameMode->SetTravelTowns({ SiteA, SiteB });
	Master->SetTimeGates(EvsTimeGateTest::Pair());
	Progress->SetFlags({});
	GameMode->SpawnTimeGates();
	GameMode->SpawnTimeGates();
	if (!TestEqual(TEXT("門が 2 つ出る。出し直しても増えない"), GameMode->GetTimeGates().Num(), 2))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	AEvsTimeGate* GateA = GameMode->GetTimeGates()[0];
	AEvsTimeGate* GateB = GameMode->GetTimeGates()[1];
	TestTrue(TEXT("門は、町の中心から決めた所に立つ"), FVector2D(GateA->GetActorLocation()).Equals((TownA + FVector2D(30.0, 0.0)) * 100.0, 1.0));
	FEvsInventoryState Bag;
	Bag.Gold = 321;
	Inventory->SetState(Bag);
	const FVector2D FrontA = TownA + FVector2D(26.0, 0.0), FrontB = TownB + FVector2D(0.0, -36.0);
	Units->SetLeaderLocation(FVector(FrontA.X * 100.0, FrontA.Y * 100.0, 0.0));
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

	// 閉じている。
	FString Message;
	const FVector Before = Units->GetLeaderLocation();
	TestTrue(TEXT("閉じた形をしている"), !GateA->IsOpen() && !GateB->IsOpen());
	TestFalse(TEXT("ラナと話すまでは通れない"), GateA->Interact(nullptr, Message));
	TestTrue(TEXT("理由が出て、位置は変わらない"), Message.Contains(TEXT("閉ざされている")) && Units->GetLeaderLocation().Equals(Before, 0.1));

	// 開く。2 回行き来する。
	Progress->SetFlags({ FName(EvsTimeGateTest::Lana) });
	GameMode->UpdateTalkerPresence();
	TestTrue(TEXT("2 つとも開いた形になる"), GateA->IsOpen() && GateB->IsOpen());
	const double HoursBefore = Progress->TimeOfDayHours;
	for (int32 Trip = 1; Trip <= 2; ++Trip)
	{
		TestTrue(FString::Printf(TEXT("%d 回目：町B へ、一行全員が移る（%s）"), Trip, *Message), GateA->Interact(nullptr, Message) && PartyNear(FrontB));
		TestTrue(TEXT("着いた町の名前が出る"), Message.Contains(TEXT("町B")) && Message.Contains(TEXT("ついた")));
		TestTrue(FString::Printf(TEXT("%d 回目：町A へ戻る"), Trip), GateB->Interact(nullptr, Message) && PartyNear(FrontA));
	}
	TestTrue(TEXT("お金も時刻も変わらない"), Inventory->GetState().Gold == 321 && FMath::IsNearlyEqual(Progress->TimeOfDayHours, HoursBefore, 0.001));
	FString Ignored;
	TestFalse(TEXT("無い門の ID では動かない"), GameMode->UseTimeGate(TEXT("no_gate"), Ignored));

	// 読み込みで印が消えれば、また閉じる。
	Progress->SetFlags({});
	GameMode->UpdateTalkerPresence();
	TestTrue(TEXT("印の無い記録では、閉じた形に戻る"), !GateA->IsOpen() && !GateA->Interact(nullptr, Message));
	Progress->SetFlags({ FName(EvsTimeGateTest::Lana) });

	// 戦闘中は通れない。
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
			TestFalse(TEXT("戦闘中は通れない"), GateA->Interact(nullptr, Message));
			TestTrue(TEXT("町A にいるまま"), PartyNear(FrontA));
		}
	}
	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

#endif
