// 点で終わる道と、両口のダンジョン（DEC-437）の試験。ワールドに触れない。
#include "Misc/AutomationTest.h"
#include "EvsWorldDoc.h"
#include "EvsWorldEdit.h"
#include "EvsWorldGen.h"
#include "EvsWorldCheck.h"
#include "EvsWorldScale.h"
#include "EvsWorldAutoRoads.h"
#include "EvsTownLayout.h"
#include "EvsWalkGrid.h"
#include "EvsPaperMap.h"
#include "EvsDungeon.h"
#include "EvsDungeonPlacement.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsPrtFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
	const FVector2D EvsPrtPoint(600.0, 500.0);

	// 分類の無い小さな世界に、町を 1 つと、点 EvsPrtPoint で終わる道を 1 本置く。
	FEvsWorldDoc EvsPrtMakeDoc()
	{
		FEvsWorldDoc Doc;
		Doc.World.WorldId = TEXT("POINTROADTEST");
		Doc.World.Name = TEXT("点で終わる道の試験");
		Doc.World.Seed = 4242;
		Doc.World.SizeM = 4032;
		Doc.World.NextSerial = 1;
		FString TownId, Error;
		EvsWorldEdit::AddTown(Doc, FVector2D::ZeroVector, 100.0, TownId, Error);
		FEvsConnectionDef Road;
		Road.Id = TEXT("CON-000900");
		Road.FromTown = TownId;
		Road.WidthM = 6.0;
		Road.HasToPoint = true;
		Road.ToPoint = EvsPrtPoint;
		Doc.Roads.Connections.Add(Road);
		Doc.World.NextSerial = 1000;
		return Doc;
	}

	// 出口が北の端、入口が南の端の、まっすぐな洞窟。
	FEvsWorldDungeon EvsPrtDungeon()
	{
		FEvsWorldDungeon Dungeon;
		Dungeon.Id = TEXT("DGN-000901");
		Dungeon.Key = TEXT("prt");
		Dungeon.Name = TEXT("両口の洞窟");
		Dungeon.Kind = TEXT("cave");
		Dungeon.Tier = 1;
		Dungeon.Layout.Id = TEXT("prt");
		Dungeon.Layout.Rows = { TEXT("#####"), TEXT("#.X.#"), TEXT("#...#"), TEXT("##+##"), TEXT("##E##") };
		Dungeon.Layout.Width = 5;
		Dungeon.Layout.Height = 5;
		EvsDungeon::PlaceEntranceAt(Dungeon.Layout, FVector2D(-600.0, -600.0));
		Dungeon.bHasExitTo = true;
		Dungeon.ExitToX = -300.0;
		Dungeon.ExitToY = -600.0;
		Dungeon.bExitTwoWay = true;
		return Dungeon;
	}

	FString EvsPrtErrors(const FEvsWorldDoc& Doc)
	{
		TArray<FString> Errors;
		EvsWorldDocOps::Validate(Doc, Errors);
		return FString::Join(Errors, TEXT(" / "));
	}

	FString EvsPrtDir(const TCHAR* Name)
	{
		const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Work") / TEXT("TestOut") / TEXT("PointRoad") / Name);
		IFileManager::Get().DeleteDirectory(*Dir, false, true);
		return Dir;
	}
}

// 文書の確かめ：正しい形は通り、間違った形はそれぞれ理由を言う。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPrtValidateTest, "Evs.Core.PointRoad.Validate", EvsPrtFlags)
bool FEvsPrtValidateTest::RunTest(const FString& Parameters)
{
	const FEvsWorldDoc Good = EvsPrtMakeDoc();
	TestEqual(TEXT("点で終わる道の文書は合格"), EvsPrtErrors(Good), FString());

	auto Broken = [&Good](TFunctionRef<void(FEvsWorldDoc&)> Change)
	{
		FEvsWorldDoc Doc = Good;
		Change(Doc);
		return EvsPrtErrors(Doc);
	};
	TestTrue(TEXT("終わりの町も書いてあれば誤り"), Broken([](FEvsWorldDoc& D) { D.Roads.Connections[0].ToTown = D.Towns[0].Id; }).Contains(TEXT("toTown は空")));
	TestTrue(TEXT("出発の町が無ければ誤り"), Broken([](FEvsWorldDoc& D) { D.Roads.Connections[0].FromTown = TEXT("TWN-999999"); }).Contains(TEXT("端の町が存在しません")));
	TestTrue(TEXT("世界の外の点は誤り"), Broken([](FEvsWorldDoc& D) { D.Roads.Connections[0].ToPoint.X = 2100.0; }).Contains(TEXT("toPoint.x")));
	TestTrue(TEXT("町の円の中の点は誤り"), Broken([](FEvsWorldDoc& D) { D.Roads.Connections[0].ToPoint = FVector2D(50.0, 50.0); }).Contains(TEXT("円の中")));
	TestTrue(TEXT("点の印が無く、終わりの町も無ければ誤り"), !Broken([](FEvsWorldDoc& D) { D.Roads.Connections[0].HasToPoint = false; }).IsEmpty());
	auto AddSecond = [](FEvsWorldDoc& D, const FVector2D& Point)
	{
		FEvsConnectionDef Copy = D.Roads.Connections[0];
		Copy.Id = TEXT("CON-000902");
		Copy.ToPoint = Point;
		D.Roads.Connections.Add(Copy);
	};
	TestTrue(TEXT("同じ町から同じ点への道が 2 本なら誤り"), !Broken([&AddSecond](FEvsWorldDoc& D) { AddSecond(D, EvsPrtPoint); }).IsEmpty());
	TestEqual(TEXT("同じ町から別の点への道は 2 本あってよい"), Broken([&AddSecond](FEvsWorldDoc& D) { AddSecond(D, FVector2D(-600.0, 500.0)); }), FString());
	return true;
}

// 保存の往復。印が偽の道と洞窟には、新しいキーを書かない（今までの世界のファイルを変えない）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPrtRoundTripTest, "Evs.Core.PointRoad.RoundTrip", EvsPrtFlags)
bool FEvsPrtRoundTripTest::RunTest(const FString& Parameters)
{
	FEvsWorldDoc Doc = EvsPrtMakeDoc();
	Doc.Dungeons.Dungeons.Add(EvsPrtDungeon());
	TArray<FString> Errors;
	const FString Dir = EvsPrtDir(TEXT("On"));
	const bool bSaved = EvsWorldDocIO::Save(Dir, Doc, Errors);
	FEvsWorldDoc Loaded;
	const bool bLoaded = bSaved && EvsWorldDocIO::Load(Dir, Loaded, Errors);
	if (!TestTrue(TEXT("書いて読み直せる：") + FString::Join(Errors, TEXT(" / ")), bLoaded) || !TestEqual(TEXT("道の数"), Loaded.Roads.Connections.Num(), 1)
		|| !TestEqual(TEXT("洞窟の数"), Loaded.Dungeons.Dungeons.Num(), 1))
	{
		return false;
	}
	TestTrue(TEXT("終わりの点が往復で変わらない"), Loaded.Roads.Connections[0].HasToPoint && Loaded.Roads.Connections[0].ToPoint.Equals(EvsPrtPoint, 1e-9));
	TestTrue(TEXT("両口の印が往復で変わらない"), Loaded.Dungeons.Dungeons[0].bExitTwoWay);

	Doc.Roads.Connections.Reset();
	FString TownB, ConnectionId, Error;
	EvsWorldEdit::AddTown(Doc, FVector2D(0.0, 900.0), 100.0, TownB, Error);
	TestTrue(TEXT("町どうしの道を足せる：") + Error, EvsWorldEdit::AddConnection(Doc, Doc.Towns[0].Id, TownB, ConnectionId, Error));
	Doc.Dungeons.Dungeons[0].bExitTwoWay = false;
	const FString PlainDir = EvsPrtDir(TEXT("Off"));
	Errors.Reset();
	const bool bPlain = EvsWorldDocIO::Save(PlainDir, Doc, Errors);
	FString Roads, Dungeons;
	if (TestTrue(TEXT("印の無い文書を書ける：") + FString::Join(Errors, TEXT(" / ")), bPlain)
		&& TestTrue(TEXT("書いたファイルを読める"), FFileHelper::LoadFileToString(Roads, *(PlainDir / TEXT("roads.json"))) && FFileHelper::LoadFileToString(Dungeons, *(PlainDir / TEXT("dungeons.json")))))
	{
		TestFalse(TEXT("町どうしの道には toPoint を書かない"), Roads.Contains(TEXT("toPoint")));
		TestFalse(TEXT("一方通行の洞窟には bExitTwoWay を書かない"), Dungeons.Contains(TEXT("bExitTwoWay")));
	}
	return true;
}

// 街道：門は出発の町に 1 つ、道は点で終わり、歩いて行ける。検査に誤りが出ない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPrtRouteTest, "Evs.Core.PointRoad.Route", EvsPrtFlags)
bool FEvsPrtRouteTest::RunTest(const FString& Parameters)
{
	const FEvsWorldDoc Doc = EvsPrtMakeDoc();
	const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
	const TArray<FEvsLayoutGate> Gates = EvsTownLayout::ResolveGates(Doc, Doc.Towns[0]);
	if (TestEqual(TEXT("門は 1 つ"), Gates.Num(), 1))
	{
		const double Want = FMath::RadiansToDegrees(FMath::Atan2(EvsPrtPoint.Y, EvsPrtPoint.X));
		TestTrue(TEXT("門は点の向き"), FMath::Abs(FMath::FindDeltaAngleDegrees(Gates[0].AngleDeg, Want)) < 1.0);
	}
	TestEqual(TEXT("経路の無い道は無い"), Plan.Unrouted.Num(), 0);
	const FEvsGenStrip* Strip = Plan.Highways.FindByPredicate([](const FEvsGenStrip& S) { return S.OwnerId == TEXT("CON-000900"); });
	if (!TestNotNull(TEXT("街道ができる"), Strip) || !TestTrue(TEXT("街道に点がある"), Strip->PointsM.Num() >= 2))
	{
		return false;
	}
	TestTrue(TEXT("道は町の円の縁で始まる"), FMath::Abs(Strip->PointsM[0].Size() - 100.0) < 1.0);
	TestTrue(TEXT("道は終わりの点で終わる"), Strip->PointsM.Last().Equals(EvsPrtPoint, 0.01));
	const TArray<FEvsCheckIssue> Issues = EvsWorldCheck::Run(Doc, Plan);
	for (const FEvsCheckIssue& Issue : Issues)
	{
		TestFalse(TEXT("道の検査に誤りが無い：") + Issue.Message, Issue.Severity == EEvsCheckSeverity::Error && Issue.TargetId == TEXT("CON-000900"));
	}

	const FEvsTerrainSampler Base = Doc.MakeTerrainSampler();
	const FEvsGenTerrain Terrain(Base, Plan);
	TestEqual(TEXT("点まで歩いて行ける"), EvsWalkGrid::FindUnreachableConnections(Doc, EvsWalkGrid::BuildWalkGrid(Doc, Plan, Terrain)).Num(), 0);
	// 点の西を南北の崖で切ると、行けない。
	const FEvsWalkGrid Cut = EvsWalkGrid::BuildWalkGridWithHeight(Doc, Plan, [](double X, double Y) { return X > 300.0 ? 80.0 : 20.0; });
	TestTrue(TEXT("崖で切れば、行けない道として出る"), EvsWalkGrid::FindUnreachableConnections(Doc, Cut).Contains(FString(TEXT("CON-000900"))));
	return true;
}

// ほかの道具：世界を広げると点も動く。紙の地図の線は点まで。町どうしの自動の道では、町のつながりに数えない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPrtToolsTest, "Evs.Core.PointRoad.Tools", EvsPrtFlags)
bool FEvsPrtToolsTest::RunTest(const FString& Parameters)
{
	{
		FEvsWorldDoc Doc = EvsPrtMakeDoc();
		FString Error;
		if (TestTrue(TEXT("間隔を 2 倍に広げられる：") + Error, EvsWorldScale::ExpandSpacing(Doc, 2, Error)))
		{
			TestTrue(TEXT("終わりの点も 2 倍の所へ動く"), Doc.Roads.Connections[0].ToPoint.Equals(EvsPrtPoint * 2.0, 0.01));
		}
	}
	{
		const FEvsPaperMapInput Input = EvsPaperMap::MakeInput(EvsPrtMakeDoc(), 32);
		if (TestEqual(TEXT("紙の地図の道は 1 本"), Input.Roads.Num(), 1))
		{
			TestTrue(TEXT("紙の地図の道は点まで"), Input.Roads[0].Points.Last().Equals(EvsPrtPoint, 1e-6));
		}
	}
	{
		FEvsWorldDoc Doc = EvsPrtMakeDoc();
		FString TownB, Error, Report;
		EvsWorldEdit::AddTown(Doc, FVector2D(0.0, 900.0), 100.0, TownB, Error);
		TArray<FString> Added;
		EvsWorldAutoRoads::Connect(Doc, EvsWorldAutoRoads::FSettings(), Added, Report);
		TestEqual(TEXT("点の道があっても、町どうしは自動でつながる"), Added.Num(), 1);
		TestEqual(TEXT("足したあとの文書も合格"), EvsPrtErrors(Doc), FString());
	}
	return true;
}

// 両口のダンジョン：中へ入ったときに立つマス、文書の確かめ、置き方の表。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPrtTwoWayTest, "Evs.Core.WorldDungeons.TwoWay", EvsPrtFlags)
bool FEvsPrtTwoWayTest::RunTest(const FString& Parameters)
{
	FEvsWorldDoc Good = EvsPrtMakeDoc();
	Good.Dungeons.Dungeons.Add(EvsPrtDungeon());
	FIntPoint Cell(0, 0);
	TestTrue(TEXT("出口の隣に立つマスがある"), EvsDungeon::FindMouthCell(Good.Dungeons.Dungeons[0].Layout, Cell));
	TestTrue(TEXT("立つマスは出口の南"), Cell == FIntPoint(2, 2));
	TestEqual(TEXT("両口の文書は合格"), EvsPrtErrors(Good), FString());

	auto Broken = [&Good](TFunctionRef<void(FEvsWorldDungeon&)> Change)
	{
		FEvsWorldDoc Doc = Good;
		Change(Doc.Dungeons.Dungeons[0]);
		return EvsPrtErrors(Doc);
	};
	TestTrue(TEXT("出口の先が無ければ誤り"), Broken([](FEvsWorldDungeon& D) { D.bHasExitTo = false; }).Contains(TEXT("bHasExitTo")));
	TestTrue(TEXT("外の口が自分の並びの中なら誤り"), Broken([](FEvsWorldDungeon& D) { D.ExitToX = -600.0; }).Contains(TEXT("自分の並びの中")));
	TestTrue(TEXT("立つマスが仕掛けでふさがれば誤り"), Broken([](FEvsWorldDungeon& D)
	{
		FEvsWorldGimmick Door;
		Door.Id = TEXT("GMK-1");
		Door.Kind = TEXT("door");
		Door.Col = 2;
		Door.Row = 2;
		D.Gimmicks.Add(Door);
	}).Contains(TEXT("出口の隣にありません")));

	FEvsDungeonPlacementRules Rules;
	FString Error;
	const bool bParsed = EvsDungeonPlacement::ParseRules(TEXT("{\"dungeons\": [{\"key\":\"a\",\"name\":\"A\",\"exitTo\":{\"x\":1,\"y\":2,\"twoWay\":true}},{\"key\":\"b\",\"name\":\"B\",\"exitTo\":{\"x\":1,\"y\":2}}]}"), Rules, Error);
	if (TestTrue(TEXT("twoWay のある表を読める：") + Error, bParsed) && TestEqual(TEXT("表の洞窟の数"), Rules.Dungeons.Num(), 2))
	{
		TestTrue(TEXT("twoWay を読む"), Rules.Dungeons[0].bExitTwoWay);
		TestFalse(TEXT("twoWay が無ければ一方通行"), Rules.Dungeons[1].bExitTwoWay);
	}
	return true;
}

#endif
