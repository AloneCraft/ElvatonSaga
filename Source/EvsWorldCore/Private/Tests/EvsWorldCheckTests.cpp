// 自動整合の検査（EvsWorldCheck）の試験。ワールドに触れない。
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "EvsWorldDoc.h"
#include "EvsWorldGen.h"
#include "EvsWorldCheck.h"
#include "EvsWorldEdit.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsWorldCheckTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	// 小さな試験用の世界。町も建物も、すべて町座標と世界座標が一致するよう、町は向き 0 度で置く。
	FEvsWorldDoc WcMakeDoc()
	{
		FEvsWorldDoc Doc;
		Doc.World.WorldId = TEXT("WCTEST");
		Doc.World.Name = TEXT("検査の試験");
		Doc.World.Seed = 777;
		Doc.World.SizeM = 4032;
		Doc.World.NextSerial = 1;
		return Doc;
	}

	FString WcAddTown(FEvsWorldDoc& Doc, double X, double Y, double Radius)
	{
		FEvsTownDef Town;
		Town.Id = EvsWorldDocOps::IssueId(Doc, TEXT("TWN"));
		Town.Name = Town.Id;
		Town.Center = FVector2D(X, Y);
		Town.RadiusM = Radius;
		Doc.Towns.Add(Town);
		return Town.Id;
	}

	void WcAddManualHouse(FEvsWorldDoc& Doc, const FString& TownId, double X, double Y, double YawDeg, EEvsPlacement Placement = EEvsPlacement::Manual)
	{
		FEvsBuildingDef Building;
		Building.Id = EvsWorldDocOps::IssueId(Doc, TEXT("BLD"));
		Building.Type = EEvsBuildingType::House;
		Building.Placement = Placement;
		if (Placement == EEvsPlacement::WorldFixed)
		{
			Building.WorldPos = FVector2D(X, Y);
			Building.WorldYawDeg = YawDeg;
		}
		else
		{
			Building.LocalPos = FVector2D(X, Y);
			Building.LocalYawDeg = YawDeg;
		}
		Doc.FindTown(TownId)->Buildings.Add(Building);
	}

	void WcAddConnection(FEvsWorldDoc& Doc, const FString& From, const FString& To, const TArray<FVector2D>& Waypoints = TArray<FVector2D>())
	{
		FEvsConnectionDef Connection;
		Connection.Id = EvsWorldDocOps::IssueId(Doc, TEXT("CON"));
		Connection.FromTown = From;
		Connection.ToTown = To;
		Connection.WidthM = 6.0;
		Connection.Waypoints = Waypoints;
		Doc.Roads.Connections.Add(Connection);
	}

	void WcAddRiver(FEvsWorldDoc& Doc, double WidthM, const TArray<FVector2D>& Points)
	{
		FEvsRiverDef River;
		River.Id = EvsWorldDocOps::IssueId(Doc, TEXT("RIV"));
		River.Name = River.Id;
		River.WidthM = WidthM;
		River.DepthM = 3.0;
		River.Points = Points;
		Doc.Sketch.Rivers.Add(River);
	}

	void WcAddMountain(FEvsWorldDoc& Doc, double X, double Y, double Radius, double Peak)
	{
		FEvsMountainDef Mountain;
		Mountain.Id = EvsWorldDocOps::IssueId(Doc, TEXT("MTN"));
		Mountain.Center = FVector2D(X, Y);
		Mountain.RadiusM = FVector2D(Radius, Radius);
		Mountain.PeakHeightM = Peak;
		Doc.Sketch.Mountains.Add(Mountain);
	}

	void WcAddArea(FEvsWorldDoc& Doc, const TArray<FVector2D>& Polygon, bool bKeepTerrain, bool bNoRoad, bool bNoBuilding)
	{
		FEvsProtectArea Area;
		Area.Id = EvsWorldDocOps::IssueId(Doc, TEXT("PRT"));
		Area.Name = Area.Id;
		Area.Polygon = Polygon;
		Area.KeepTerrain = bKeepTerrain;
		Area.NoRoad = bNoRoad;
		Area.NoVegetation = false;
		Area.NoBuilding = bNoBuilding;
		Doc.Protect.Areas.Add(Area);
	}

	FString WcDescribe(const TArray<FEvsCheckIssue>& Issues)
	{
		FString Text;
		for (const FEvsCheckIssue& Issue : Issues)
		{
			Text += TEXT("\n  ") + Issue.ToString();
		}
		return Text;
	}

	TSet<FString> WcErrorIds(const TArray<FEvsCheckIssue>& Issues)
	{
		TSet<FString> Ids;
		for (const FEvsCheckIssue& Issue : Issues)
		{
			if (Issue.Severity == EEvsCheckSeverity::Error)
			{
				Ids.Add(Issue.CheckId);
			}
		}
		return Ids;
	}

	// 誤りの検査番号が、Expected の1つだけ（Allowed の番号は、地形しだいで同時に出てもよい）であること。
	void WcExpectOnly(FAutomationTestBase& Test, const TCHAR* Label, const FEvsWorldDoc& Doc, const FEvsGenPlan& Plan, const FString& Expected, const TArray<FString>& Allowed = TArray<FString>())
	{
		const TArray<FEvsCheckIssue> Issues = EvsWorldCheck::Run(Doc, Plan);
		const TSet<FString> Ids = WcErrorIds(Issues);
		bool bOk = Ids.Contains(Expected);
		for (const FString& Id : Ids)
		{
			if (Id != Expected && !Allowed.Contains(Id))
			{
				bOk = false;
			}
		}
		if (!bOk)
		{
			Test.AddError(FString::Printf(TEXT("%s：誤りが %s だけになっていません。実際の結果：%s"), Label, *Expected, *WcDescribe(Issues)));
		}
	}

	void WcExpectOnly(FAutomationTestBase& Test, const TCHAR* Label, const FEvsWorldDoc& Doc, const FString& Expected, const TArray<FString>& Allowed = TArray<FString>())
	{
		WcExpectOnly(Test, Label, Doc, EvsWorldGen::BuildPlan(Doc), Expected, Allowed);
	}

	bool WcLoadT1(FAutomationTestBase& Test, FEvsWorldDoc& OutDoc)
	{
		TArray<FString> Errors;
		const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData") / TEXT("T1"));
		const bool bLoaded = EvsWorldDocIO::Load(Dir, OutDoc, Errors);
		for (const FString& Error : Errors)
		{
			Test.AddError(Error);
		}
		return bLoaded;
	}

	const FEvsCheckIssue* WcFind(const TArray<FEvsCheckIssue>& Issues, const TCHAR* CheckId, EEvsCheckSeverity Severity)
	{
		return Issues.FindByPredicate([CheckId, Severity](const FEvsCheckIssue& Issue) { return Issue.CheckId == CheckId && Issue.Severity == Severity; });
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldCheckRulesTest, "Evs.Core.WorldCheck.Rules", EvsWorldCheckTestFlags)
bool FEvsWorldCheckRulesTest::RunTest(const FString& Parameters)
{
	// ---- 土台：町が1つ。建物は規則どおりに並べる。誤りが出ない。 ----
	{
		FEvsWorldDoc Doc = WcMakeDoc();
		const FString A = WcAddTown(Doc, 0.0, 0.0, 100.0);
		FEvsTownDef* Town = Doc.FindTown(A);
		Town->BuildingQuota.Add(TEXT("House"), 8);
		Town->BuildingQuota.Add(TEXT("Shop"), 2);
		Town->BuildingQuota.Add(TEXT("Inn"), 1);
		Town->BuildingQuota.Add(TEXT("Temple"), 1);
		Town->BuildingQuota.Add(TEXT("Hall"), 1);
		const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
		const TArray<FEvsCheckIssue> Issues = EvsWorldCheck::Run(Doc, Plan);
		if (EvsWorldCheck::HasError(Issues))
		{
			AddError(FString::Printf(TEXT("土台の世界（町1つ）で誤りが出ました：%s"), *WcDescribe(Issues)));
		}
		TestEqual(TEXT("土台の世界に自動の建物が 13 棟並ぶ"), Plan.Buildings.Num(), 13);
	}

	// ---- CHK-03 町の立地 ----
	{
		FEvsWorldDoc Doc = WcMakeDoc();
		WcAddTown(Doc, 0.0, 0.0, 100.0);
		WcAddTown(Doc, 200.0, 0.0, 80.0);	// 中心間 200m < 100 + 80 + 100
		WcExpectOnly(*this, TEXT("CHK-03 町どうしが近い"), Doc, TEXT("CHK-03"));
	}
	{
		FEvsWorldDoc Doc = WcMakeDoc();
		WcAddTown(Doc, 1900.0, 0.0, 100.0);	// 1900 + 200 > 2016
		WcExpectOnly(*this, TEXT("CHK-03 世界の端に近い"), Doc, TEXT("CHK-03"));
	}
	{
		FEvsWorldDoc Doc = WcMakeDoc();
		WcAddTown(Doc, 0.0, 0.0, 100.0);
		WcAddArea(Doc, { FVector2D(120.0, -20.0), FVector2D(200.0, -20.0), FVector2D(200.0, 20.0), FVector2D(120.0, 20.0) }, true, false, false);
		WcExpectOnly(*this, TEXT("CHK-03 keepTerrain の保護範囲にかかる"), Doc, TEXT("CHK-03"));	// ならす範囲は 100 + 40 = 140
	}
	{
		FEvsWorldDoc Doc = WcMakeDoc();
		WcAddTown(Doc, 0.0, 0.0, 100.0);
		WcAddMountain(Doc, 250.0, 0.0, 300.0, 500.0);	// 町の東半分が急な山腹にかかる
		WcExpectOnly(*this, TEXT("CHK-03 急な斜面（平均勾配・切盛）"), Doc, TEXT("CHK-03"));
	}
	{
		FEvsWorldDoc Doc = WcMakeDoc();
		WcAddTown(Doc, 0.0, 0.0, 100.0);
		WcAddRiver(Doc, 20.0, { FVector2D(-2100.0, 125.0), FVector2D(2100.0, 125.0) });	// 必要な距離 100 + 10 + 20 = 130 > 125
		// 世界を貫く長い川なので、掘る深さ（CHK-12）は地形しだいで同時に出てよい。
		WcExpectOnly(*this, TEXT("CHK-03 川に近い"), Doc, TEXT("CHK-03"), { TEXT("CHK-12") });
	}

	// ---- CHK-04 区画 ----
	{
		FEvsWorldDoc Doc = WcMakeDoc();
		const FString A = WcAddTown(Doc, 0.0, 0.0, 100.0);
		Doc.FindTown(A)->BuildingQuota.Add(TEXT("House"), 400);	// 置ききれない
		const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
		TestTrue(TEXT("CHK-04 の準備：置けなかった建物がある"), Plan.Unplaced.FindRef(A) > 0);
		WcExpectOnly(*this, TEXT("CHK-04 建物が指定数だけ置けない"), Doc, Plan, TEXT("CHK-04"));
	}
	{
		FEvsWorldDoc Doc = WcMakeDoc();
		const FString A = WcAddTown(Doc, 0.0, 0.0, 100.0);
		WcAddManualHouse(Doc, A, 40.0, 40.0, 0.0);
		WcAddManualHouse(Doc, A, 40.0, 47.0, 0.0);	// 北東の建物と y 方向に 1m 重なる
		WcExpectOnly(*this, TEXT("CHK-04 建物どうしが重なる"), Doc, TEXT("CHK-04"));
	}
	{
		FEvsWorldDoc Doc = WcMakeDoc();
		const FString A = WcAddTown(Doc, 0.0, 0.0, 100.0);
		WcAddManualHouse(Doc, A, 600.0, 600.0, 0.0, EEvsPlacement::WorldFixed);	// 所属する町の半径の外
		WcExpectOnly(*this, TEXT("CHK-04 世界固定の建物が町の半径の外"), Doc, TEXT("CHK-04"));
	}
	{
		FEvsWorldDoc Doc = WcMakeDoc();
		const FString A = WcAddTown(Doc, 0.0, 0.0, 100.0);
		WcAddManualHouse(Doc, A, 50.0, 0.0, 0.0);	// 主街路（y = 0、幅 8m）の上
		WcExpectOnly(*this, TEXT("CHK-04 街路にかかる"), Doc, TEXT("CHK-04"));
	}
	{
		FEvsWorldDoc Doc = WcMakeDoc();
		const FString A = WcAddTown(Doc, 0.0, 0.0, 100.0);
		WcAddManualHouse(Doc, A, 40.0, 40.0, 0.0);
		WcAddArea(Doc, { FVector2D(30.0, 30.0), FVector2D(60.0, 30.0), FVector2D(60.0, 60.0), FVector2D(30.0, 60.0) }, false, false, true);
		WcExpectOnly(*this, TEXT("CHK-04 noBuilding の保護範囲にかかる"), Doc, TEXT("CHK-04"));
	}

	// ---- CHK-05 建物の接地（底面の重なり）：街道の帯を、建物の上へ通す ----
	{
		FEvsWorldDoc Doc = WcMakeDoc();
		const FString A = WcAddTown(Doc, 0.0, 0.0, 100.0);
		WcAddManualHouse(Doc, A, 40.0, 40.0, 0.0);
		FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
		FEvsGenStrip Strip;	// 町の中（ならした平地）に、仮の街道を通す。接続は文書に無い
		Strip.OwnerId = TEXT("CON-TEST");
		Strip.Kind = TEXT("Highway");
		Strip.WidthM = 12.0;
		Strip.PointsM = { FVector2D(40.0, 10.0), FVector2D(40.0, 70.0) };
		const FEvsGenTownPad& Pad = Plan.Pads[0];
		Strip.ProfileM = { Pad.HeightM, Pad.HeightM };	// 町の中なので、縦断は町の基準面
		Plan.Highways.Add(Strip);
		WcExpectOnly(*this, TEXT("CHK-05 底面が街道にかかる"), Doc, Plan, TEXT("CHK-05"));
	}

	// ---- CHK-06 入口の接続 ----
	{
		FEvsWorldDoc Doc = WcMakeDoc();
		const FString A = WcAddTown(Doc, 0.0, 0.0, 100.0);
		WcAddManualHouse(Doc, A, 40.0, 40.0, 0.0);	// 正面は +X 向き。入口の外側は (45, 40)
		WcAddManualHouse(Doc, A, 48.0, 40.0, 0.0);	// 底面は x 44.5〜51.5 で、入口の前をふさぐ（建物どうしは重ならない）
		WcExpectOnly(*this, TEXT("CHK-06 入口の前が建物でふさがれる"), Doc, TEXT("CHK-06"));
	}
	{
		FEvsWorldDoc Doc = WcMakeDoc();
		const FString A = WcAddTown(Doc, 0.0, 0.0, 100.0);
		WcAddManualHouse(Doc, A, 40.0, 8.0, -90.0);	// 正面を主街路（y = 0）へ向ける。入口の外側は (40, 3)
		FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
		for (FEvsGenStrip& Street : Plan.Streets)
		{
			Street.WidthM = 1.0;	// 町の街路と支道をすべて幅 2m 未満にする（入口がつながる先の街路も細くなる）
		}
		WcExpectOnly(*this, TEXT("CHK-06 つながる街路の幅が 2m 未満"), Doc, Plan, TEXT("CHK-06"));
	}

	// 地形を残す保護範囲（DEC-162）：町のならしを戻す帯の中に置いた範囲は、最終の高さが基本地形のまま。川が範囲を通ると CHK-12 の誤り。
	{
		FEvsWorldDoc Doc = WcMakeDoc();
		const FString A = WcAddTown(Doc, 0.0, 0.0, 100.0);
		FEvsMountainDef Hill;
		Hill.Id = EvsWorldDocOps::IssueId(Doc, TEXT("MTN"));
		Hill.Center = FVector2D(250.0, 0.0);
		Hill.RadiusM = FVector2D(300.0, 300.0);
		Hill.PeakHeightM = 60.0;
		Doc.Sketch.Mountains.Add(Hill);
		FEvsProtectArea Area;
		Area.Id = EvsWorldDocOps::IssueId(Doc, TEXT("PRT"));
		Area.Name = TEXT("古い石垣");
		Area.NoRoad = true;
		Area.Polygon = { FVector2D(115.0, -10.0), FVector2D(135.0, -10.0), FVector2D(135.0, 10.0), FVector2D(115.0, 10.0) };	// 町の外、ならしを戻す帯（半径 + 40m）の中
		Doc.Protect.Areas.Add(Area);
		const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
		const FEvsTerrainSampler Base = Doc.MakeTerrainSampler();
		const FEvsGenTerrain Final(Base, Plan);
		TestTrue(TEXT("地形を残す範囲の中は、最終の高さが基本地形のまま"), FMath::IsNearlyEqual(Final.HeightM(125.0, 0.0), Base.BaseHeight(125.0, 0.0), 1e-6));
		FEvsGenPlan NoKeep = Plan;
		NoKeep.KeepAreas.Reset();
		const FEvsGenTerrain Normal(Base, NoKeep);
		TestTrue(TEXT("（範囲が無ければ、そこは町のならしで高さが変わる所）"), !FMath::IsNearlyEqual(Normal.HeightM(125.0, 0.0), Base.BaseHeight(125.0, 0.0), 1e-3));
		TestTrue(TEXT("範囲から 10m より遠い所は、ふつうの高さ"), FMath::IsNearlyEqual(Final.HeightM(150.0, 0.0), Normal.HeightM(150.0, 0.0), 1e-6));

		FEvsWorldDoc WithRiver = Doc;
		FEvsRiverDef River;
		River.Id = EvsWorldDocOps::IssueId(WithRiver, TEXT("RIV"));
		River.WidthM = 12.0;
		River.Points = { FVector2D(125.0, -1500.0), FVector2D(125.0, 1500.0) };
		WithRiver.Sketch.Rivers.Add(River);
		const TArray<FEvsCheckIssue> Issues = EvsWorldCheck::Run(WithRiver, EvsWorldGen::BuildPlan(WithRiver));
		TestTrue(TEXT("CHK-12 川が地形を残す保護範囲を通ると誤り"), Issues.ContainsByPredicate([&](const FEvsCheckIssue& I) { return I.CheckId == TEXT("CHK-12") && I.Severity == EEvsCheckSeverity::Error && I.RelatedIds.Contains(Area.Id); }));
	}

	// CHK-07 の注意：街道を升目の折れ線へ戻したら、その街道を注意として出す（DEC-158）。誤りにはしない。
	{
		FEvsWorldDoc Doc = WcMakeDoc();
		const FString A = WcAddTown(Doc, -600.0, 0.0, 100.0);
		const FString B = WcAddTown(Doc, 600.0, 0.0, 100.0);
		FString ConId, Error;
		EvsWorldEdit::AddConnection(Doc, A, B, ConId, Error);
		FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
		Plan.RouteFallbacks.Add(ConId);
		const TArray<FEvsCheckIssue> Issues = EvsWorldCheck::Run(Doc, Plan);
		TestTrue(TEXT("CHK-07 升目の折れ線へ戻した街道は、注意として出る"), Issues.ContainsByPredicate([&ConId](const FEvsCheckIssue& I) { return I.CheckId == TEXT("CHK-07") && I.Severity == EEvsCheckSeverity::Warning && I.TargetId == ConId; }));
		TestFalse(TEXT("CHK-07 升目の折れ線へ戻しただけでは誤りにしない"), Issues.ContainsByPredicate([&ConId](const FEvsCheckIssue& I) { return I.Severity == EEvsCheckSeverity::Error && I.TargetId == ConId; }));
	}

	// CHK-06 の勾配の測り方（DEC-149）：平らなら 0、10m で 2m 上がる坂なら 20%、途中に 0.5m の段があれば、その 1m が 50%。
	{
		FVector2D At;
		TestTrue(TEXT("CHK-06 平らな地面の勾配は 0"), FMath::IsNearlyZero(EvsWorldCheck::MaxSlopeAlong([](double, double) { return 5.0; }, FVector2D(0, 0), FVector2D(10, 0), 1.0, At)));
		TestTrue(TEXT("CHK-06 10m で 2m 上がる坂は 20%"), FMath::IsNearlyEqual(EvsWorldCheck::MaxSlopeAlong([](double X, double) { return X * 0.2; }, FVector2D(0, 0), FVector2D(10, 0), 1.0, At), 0.2, 1e-6));
		const double Step = EvsWorldCheck::MaxSlopeAlong([](double X, double) { return X >= 4.5 ? 0.5 : 0.0; }, FVector2D(0, 0), FVector2D(10, 0), 1.0, At);
		TestTrue(TEXT("CHK-06 0.5m の段は、その 1m で 50%"), FMath::IsNearlyEqual(Step, 0.5, 1e-6) && FMath::IsNearlyEqual(At.X, 4.0, 1e-6));
	}

	// ---- CHK-07 街道 ----
	{
		FEvsWorldDoc Doc = WcMakeDoc();
		const FString A = WcAddTown(Doc, 0.0, 0.0, 100.0);
		const FString B = WcAddTown(Doc, 0.0, 500.0, 80.0);
		WcAddConnection(Doc, A, B);
		FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
		Plan.Highways.Reset();	// 経路が無い
		Plan.Unrouted.Reset();
		WcExpectOnly(*this, TEXT("CHK-07 接続に経路が無い"), Doc, Plan, TEXT("CHK-07"));
	}
	{
		// 急な山が街道の真上にあっても、経路探索が回り込めば、勾配の誤りは出ない。
		FEvsWorldDoc Doc = WcMakeDoc();
		const FString A = WcAddTown(Doc, 0.0, 0.0, 100.0);
		const FString B = WcAddTown(Doc, 0.0, 800.0, 80.0);
		WcAddConnection(Doc, A, B);
		WcAddMountain(Doc, 0.0, 400.0, 150.0, 600.0);
		const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
		TestEqual(TEXT("CHK-07 急な山：街道が作られる"), Plan.Highways.Num(), 1);
		TestEqual(TEXT("CHK-07 急な山：作れなかった接続は無い"), Plan.Unrouted.Num(), 0);
		const TArray<FEvsCheckIssue> Issues = EvsWorldCheck::Run(Doc, Plan);
		TestFalse(FString::Printf(TEXT("CHK-07 急な山：回り込むので誤りは出ない。実際の結果：%s"), *WcDescribe(Issues)), EvsWorldCheck::HasError(Issues));
	}
	{
		// 目的の町の周りがすべて急な斜面なら、経路が無い。計画に「作れなかった接続」が残り、CHK-07 が誤りにする。
		FEvsWorldDoc Doc = WcMakeDoc();
		const FString A = WcAddTown(Doc, 0.0, 0.0, 100.0);
		const FString B = WcAddTown(Doc, 0.0, 800.0, 80.0);
		WcAddConnection(Doc, A, B);
		WcAddMountain(Doc, 0.0, 800.0, 500.0, 600.0);	// 町 B が高い山の頂にあり、周りはすべて急な斜面
		const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
		TestEqual(TEXT("CHK-07 周りが急：街道が作られない"), Plan.Highways.Num(), 0);
		TestEqual(TEXT("CHK-07 周りが急：作れなかった接続が 1 つ"), Plan.Unrouted.Num(), 1);
		const TArray<FEvsCheckIssue> Issues = EvsWorldCheck::Run(Doc, Plan);
		const FEvsCheckIssue* Issue = Issues.FindByPredicate([](const FEvsCheckIssue& I)
			{ return I.CheckId == TEXT("CHK-07") && I.Severity == EEvsCheckSeverity::Error && I.Message.Contains(TEXT("経路がありません")); });
		TestNotNull(FString::Printf(TEXT("CHK-07 周りが急：「経路がありません」の誤りが出る。実際の結果：%s"), *WcDescribe(Issues)), Issue);
		if (Issue)
		{
			TestTrue(TEXT("CHK-07 周りが急：途切れた場所の位置が付く"), Issue->bHasLocation);
		}
	}
	{
		// noRoad の保護範囲が街道の真上にあっても、経路は避ける。
		FEvsWorldDoc Doc = WcMakeDoc();
		const FString A = WcAddTown(Doc, 0.0, 0.0, 100.0);
		const FString B = WcAddTown(Doc, 0.0, 500.0, 80.0);
		WcAddConnection(Doc, A, B);
		WcAddArea(Doc, { FVector2D(-50.0, 250.0), FVector2D(50.0, 250.0), FVector2D(50.0, 350.0), FVector2D(-50.0, 350.0) }, false, true, false);
		const TArray<FEvsCheckIssue> Issues = EvsWorldCheck::Run(Doc, EvsWorldGen::BuildPlan(Doc));
		TestFalse(FString::Printf(TEXT("CHK-07 noRoad：経路は保護範囲を避ける。実際の結果：%s"), *WcDescribe(Issues)), EvsWorldCheck::HasError(Issues));
	}
	{
		// 検査の規則そのもの：noRoad を通る街道（計画へ手で足す）を誤りにする。
		FEvsWorldDoc Doc = WcMakeDoc();
		const FString A = WcAddTown(Doc, 0.0, 0.0, 100.0);
		const FString B = WcAddTown(Doc, 0.0, 500.0, 80.0);
		WcAddConnection(Doc, A, B);
		WcAddArea(Doc, { FVector2D(-50.0, 250.0), FVector2D(50.0, 250.0), FVector2D(50.0, 350.0), FVector2D(-50.0, 350.0) }, false, true, false);
		FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
		FEvsGenStrip Strip;
		Strip.OwnerId = Doc.Roads.Connections[0].Id;
		Strip.Kind = TEXT("Highway");
		Strip.WidthM = 6.0;
		Strip.PointsM = { FVector2D(0.0, 100.0), FVector2D(0.0, 420.0) };
		Plan.Highways = { Strip };
		Plan.Unrouted.Reset();
		WcExpectOnly(*this, TEXT("CHK-07 noRoad の保護範囲を通る"), Doc, Plan, TEXT("CHK-07"));
	}
	{
		// 第三の町の近くは、経路が避ける。
		FEvsWorldDoc Doc = WcMakeDoc();
		const FString A = WcAddTown(Doc, 0.0, 0.0, 100.0);
		const FString B = WcAddTown(Doc, 0.0, 500.0, 80.0);
		WcAddTown(Doc, 90.0, 250.0, 50.0);	// ほかの町との間隔（CHK-03）は足りている
		WcAddConnection(Doc, A, B);
		const TArray<FEvsCheckIssue> Issues = EvsWorldCheck::Run(Doc, EvsWorldGen::BuildPlan(Doc));
		TestFalse(FString::Printf(TEXT("CHK-07 第三の町：経路は避ける。実際の結果：%s"), *WcDescribe(Issues)), EvsWorldCheck::HasError(Issues));
	}
	{
		// 検査の規則そのもの：第三の町に近すぎる街道（計画へ手で足す）を誤りにする。
		FEvsWorldDoc Doc = WcMakeDoc();
		const FString A = WcAddTown(Doc, 0.0, 0.0, 100.0);
		const FString B = WcAddTown(Doc, 0.0, 500.0, 80.0);
		WcAddTown(Doc, 90.0, 250.0, 50.0);	// 街道から 90m < 50 + 50
		WcAddConnection(Doc, A, B);
		FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
		FEvsGenStrip Strip;
		Strip.OwnerId = Doc.Roads.Connections[0].Id;
		Strip.Kind = TEXT("Highway");
		Strip.WidthM = 6.0;
		Strip.PointsM = { FVector2D(0.0, 100.0), FVector2D(0.0, 420.0) };
		Plan.Highways = { Strip };
		Plan.Unrouted.Reset();
		WcExpectOnly(*this, TEXT("CHK-07 第三の町に近い"), Doc, Plan, TEXT("CHK-07"));
	}
	{
		// 経由点が世界の端（16m 以内）にあると通れない升目なので、経路が無い。
		FEvsWorldDoc Doc = WcMakeDoc();
		const FString A = WcAddTown(Doc, 1800.0, 0.0, 80.0);
		const FString B = WcAddTown(Doc, 1800.0, 600.0, 80.0);
		WcAddConnection(Doc, A, B, { FVector2D(2010.0, 300.0) });
		const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
		TestEqual(TEXT("CHK-07 世界の端の経由点：作れなかった接続が 1 つ"), Plan.Unrouted.Num(), 1);
		WcExpectOnly(*this, TEXT("CHK-07 世界の端を通る"), Doc, Plan, TEXT("CHK-07"));
	}
	{
		// 検査の規則そのもの：世界の端から 16m 以内を通る街道（計画へ手で足す）を誤りにする。
		FEvsWorldDoc Doc = WcMakeDoc();
		const FString A = WcAddTown(Doc, 1800.0, 0.0, 80.0);
		const FString B = WcAddTown(Doc, 1800.0, 600.0, 80.0);
		WcAddConnection(Doc, A, B);
		FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
		FEvsGenStrip Strip;
		Strip.OwnerId = Doc.Roads.Connections[0].Id;
		Strip.Kind = TEXT("Highway");
		Strip.WidthM = 6.0;
		Strip.PointsM = { FVector2D(1880.0, 0.0), FVector2D(2010.0, 300.0), FVector2D(1880.0, 600.0) };
		Plan.Highways = { Strip };
		Plan.Unrouted.Reset();
		WcExpectOnly(*this, TEXT("CHK-07 世界の端から 16m 以内を通る"), Doc, Plan, TEXT("CHK-07"));
	}

	// ---- CHK-08 橋（DEC-127）：計画の橋ごとに、長さ・水面との間隔・川との角度・取り付け勾配を見る。川を渡るのに橋が無い所も誤り ----
	{
		FEvsWorldDoc Doc = WcMakeDoc();
		const FString A = WcAddTown(Doc, 0.0, 0.0, 100.0);
		const FString B = WcAddTown(Doc, 0.0, 700.0, 80.0);
		WcAddConnection(Doc, A, B);
		WcAddRiver(Doc, 20.0, { FVector2D(-2100.0, 350.0), FVector2D(2100.0, 350.0) });	// 街道と直角
		const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
		const TArray<FEvsCheckIssue> Issues = EvsWorldCheck::Run(Doc, Plan);
		TestNull(FString::Printf(TEXT("CHK-08 直角に渡る橋には何も出ない。実際の結果：%s"), *WcDescribe(Issues)), WcFind(Issues, TEXT("CHK-08"), EEvsCheckSeverity::Warning));
		TestFalse(FString::Printf(TEXT("CHK-08 川を渡る街道に誤りは出ない。実際の結果：%s"), *WcDescribe(Issues)), EvsWorldCheck::HasError(Issues));
		if (TestEqual(TEXT("CHK-08 橋が 1 つ"), Plan.Bridges.Num(), 1))
		{
			FEvsGenPlan Long = Plan;
			Long.Bridges[0].LengthM = 70.0;
			WcExpectOnly(*this, TEXT("CHK-08 橋が 60m を超える"), Doc, Long, TEXT("CHK-08"));
			FEvsGenPlan Low = Plan;
			Low.Bridges[0].DeckHeightM = Low.Bridges[0].WaterMaxM + 1.0;
			WcExpectOnly(*this, TEXT("CHK-08 水面との間隔が 3m 未満"), Doc, Low, TEXT("CHK-08"), { TEXT("CHK-05") });
			FEvsGenPlan Skew = Plan;
			const FVector2D Mid = (Skew.Bridges[0].StartM + Skew.Bridges[0].EndM) * 0.5;
			const double Half = Skew.Bridges[0].LengthM * 0.5;
			const FVector2D Dir = FVector2D(FMath::Cos(FMath::DegreesToRadians(30.0)), FMath::Sin(FMath::DegreesToRadians(30.0)));	// 川（X 方向）と 30 度
			Skew.Bridges[0].StartM = Mid - Dir * Half;
			Skew.Bridges[0].EndM = Mid + Dir * Half;
			const TArray<FEvsCheckIssue> SkewIssues = EvsWorldCheck::Run(Doc, Skew);
			const FEvsCheckIssue* Angle = SkewIssues.FindByPredicate([](const FEvsCheckIssue& I) { return I.CheckId == TEXT("CHK-08") && I.Message.Contains(TEXT("角度")); });
			TestNotNull(FString::Printf(TEXT("CHK-08 川と 30 度の橋は、角度の誤り。実際の結果：%s"), *WcDescribe(SkewIssues)), Angle);
			FEvsGenPlan Steep = Plan;
			FEvsGenStrip& Road = Steep.Highways[0];
			for (int32 I = 0; I < Road.PointsM.Num(); ++I)
			{
				const double ToEnd = FMath::Min(FVector2D::Distance(Road.PointsM[I], Steep.Bridges[0].StartM), FVector2D::Distance(Road.PointsM[I], Steep.Bridges[0].EndM));
				if (ToEnd > 5.0 && ToEnd < 25.0 && FVector2D::Distance(Road.PointsM[I], Mid) > Half)
				{
					Road.ProfileM[I] = Steep.Bridges[0].DeckHeightM - 0.3 * ToEnd;	// 30% で下る
				}
			}
			const TArray<FEvsCheckIssue> SteepIssues = EvsWorldCheck::Run(Doc, Steep);
			const FEvsCheckIssue* Approach = SteepIssues.FindByPredicate([](const FEvsCheckIssue& I) { return I.CheckId == TEXT("CHK-08") && I.Message.Contains(TEXT("取り付け勾配")); });
			TestNotNull(FString::Printf(TEXT("CHK-08 取り付け勾配が 12%% を超えると誤り。実際の結果：%s"), *WcDescribe(SteepIssues)), Approach);
			FEvsGenPlan NoBridge = Plan;
			NoBridge.Bridges.Reset();
			const TArray<FEvsCheckIssue> NoBridgeIssues = EvsWorldCheck::Run(Doc, NoBridge);
			const FEvsCheckIssue* Missing = NoBridgeIssues.FindByPredicate([](const FEvsCheckIssue& I) { return I.CheckId == TEXT("CHK-08") && I.Message.Contains(TEXT("橋がありません")); });
			TestNotNull(FString::Printf(TEXT("CHK-08 川を渡るのに橋が無いと誤り。実際の結果：%s"), *WcDescribe(NoBridgeIssues)), Missing);
		}
	}
	{
		// 街道と 30 度で交わる川でも、経路探索は川と 60〜120 度の移動で渡る。橋が 1 つ作られ、誤りは出ない。
		FEvsWorldDoc Doc = WcMakeDoc();
		const FString A = WcAddTown(Doc, 0.0, 0.0, 100.0);
		const FString B = WcAddTown(Doc, 0.0, 700.0, 80.0);
		WcAddConnection(Doc, A, B);
		WcAddRiver(Doc, 20.0, { FVector2D(-1500.0, -2248.0), FVector2D(1500.0, 2948.0) });
		const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
		const TArray<FEvsCheckIssue> Issues = EvsWorldCheck::Run(Doc, Plan);
		TestEqual(TEXT("CHK-08 斜めの川：橋が 1 つ"), Plan.Bridges.Num(), 1);
		TestNull(TEXT("CHK-08 斜めの川：誤りにしない"), WcFind(Issues, TEXT("CHK-08"), EEvsCheckSeverity::Error));
		TestFalse(FString::Printf(TEXT("CHK-07 斜めの川：誤りは出ない。実際の結果：%s"), *WcDescribe(Issues)), EvsWorldCheck::HasError(Issues));
		if (Plan.Bridges.Num() == 1)
		{
			const FVector2D BridgeDir = (Plan.Bridges[0].EndM - Plan.Bridges[0].StartM).GetSafeNormal();
			const FVector2D RiverDir = FVector2D(3000.0, 5196.0).GetSafeNormal();
			TestTrue(TEXT("CHK-08 斜めの川：橋が川と 60〜120 度で交わる"), FMath::Abs(FVector2D::DotProduct(BridgeDir, RiverDir)) <= FMath::Cos(FMath::DegreesToRadians(59.0)));
		}
	}

	// ---- CHK-12 川の成立 ----
	{
		FEvsWorldDoc Doc = WcMakeDoc();
		WcAddRiver(Doc, 20.0, { FVector2D(-1000.0, 0.0), FVector2D(1000.0, 0.0) });	// 両端が世界の内側
		WcExpectOnly(*this, TEXT("CHK-12 両端が世界の内側"), Doc, TEXT("CHK-12"));
	}
	{
		FEvsWorldDoc Doc = WcMakeDoc();
		WcAddRiver(Doc, 20.0, { FVector2D(-2100.0, 0.0), FVector2D(2100.0, 0.0) });
		WcAddMountain(Doc, 0.0, 0.0, 200.0, 800.0);	// 川が山を貫く
		WcExpectOnly(*this, TEXT("CHK-12 掘る深さが 30m 超"), Doc, TEXT("CHK-12"));
	}

	// ---- 未確認の一覧は、合格と読ませない ----
	{
		const TArray<FEvsCheckNotRun> NotRun = EvsWorldCheck::ListNotRun();
		for (const TCHAR* Id : { TEXT("CHK-10") })
		{
			TestTrue(FString::Printf(TEXT("%s は未確認の一覧に載る"), Id), NotRun.ContainsByPredicate([Id](const FEvsCheckNotRun& Item) { return Item.CheckId == Id && !Item.Reason.IsEmpty(); }));
		}
		TestFalse(TEXT("CHK-06 は勾配も検査するので、未確認の一覧に載らない（DEC-149）"), NotRun.ContainsByPredicate([](const FEvsCheckNotRun& Item) { return Item.CheckId == TEXT("CHK-06"); }));
	}
	return true;
}

// 正しい世界（T1 を読んで計画を作ったもの）では、誤りが出ない。注意は一覧にして情報として残す。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldCheckT1Test, "Evs.Core.WorldCheck.T1", EvsWorldCheckTestFlags)
bool FEvsWorldCheckT1Test::RunTest(const FString& Parameters)
{
	FEvsWorldDoc Doc;
	if (!TestTrue(TEXT("試験世界 T1 を読める"), WcLoadT1(*this, Doc)))
	{
		return false;
	}
	const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
	const TArray<FEvsCheckIssue> Issues = EvsWorldCheck::Run(Doc, Plan);
	for (const FEvsCheckIssue& Issue : Issues)
	{
		if (Issue.Severity == EEvsCheckSeverity::Error)
		{
			AddError(FString::Printf(TEXT("T1 に誤りが出ました：%s"), *Issue.ToString()));
		}
		else
		{
			AddInfo(FString::Printf(TEXT("T1 の注意：%s"), *Issue.ToString()));
		}
	}

	// 同じ入力からは、同じ並びの結果になる。
	const TArray<FEvsCheckIssue> Again = EvsWorldCheck::Run(Doc, Plan);
	bool bSame = Again.Num() == Issues.Num();
	for (int32 Index = 0; bSame && Index < Issues.Num(); ++Index)
	{
		bSame = Issues[Index].ToString() == Again[Index].ToString();
	}
	TestTrue(TEXT("同じ入力から、同じ結果が出る"), bSame);
	return true;
}

// ゲームで使う世界 W1 でも、検査の誤りが出ない（DEC-158：街道が端の町の中を通って自動の建物にかかっていたのを、この試験で守る）。
// 町の円とまわり 20m に、入れない水があれば CHK-03（DEC-342）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldCheckTownLakeTest, "Evs.Core.WorldCheck.TownLake", EvsWorldCheckTestFlags)
bool FEvsWorldCheckTownLakeTest::RunTest(const FString& Parameters)
{
	auto Wet = [this](double TownY, bool bLake)
	{
		FEvsWorldDoc Doc = WcMakeDoc();
		if (bLake)
		{
			// 西の端から 8 列（504m）が湖。湖の岸は Y = -2016 + 504 = -1512 のあたり。
			FEvsTerrainMask Mask;
			Mask.Init(64, 64, EEvsTerrainClass::Plain);
			for (int32 Row = 0; Row < 64; ++Row)
			{
				for (int32 Column = 0; Column < 8; ++Column)
				{
					Mask.Set(Column, Row, EEvsTerrainClass::Lake);
				}
			}
			Doc.Terrain.TerrainMask = TEXT("wc_mask.evsmask");
			Doc.TerrainMaskData = MakeShared<const FEvsTerrainMask>(MoveTemp(Mask));
		}
		WcAddTown(Doc, 0.0, TownY, 80.0);
		return EvsWorldCheck::Run(Doc, EvsWorldGen::BuildPlan(Doc)).ContainsByPredicate([](const FEvsCheckIssue& I)
		{
			return I.CheckId == TEXT("CHK-03") && I.Severity == EEvsCheckSeverity::Error && I.ToString().Contains(TEXT("入れない水の点"));
		});
	};
	TestTrue(TEXT("湖の真上の町は落ちる"), Wet(-1700.0, true));
	TestTrue(TEXT("町の端が湖にかかれば落ちる"), Wet(-1512.0 + 40.0, true));
	TestFalse(TEXT("湖から十分に離れれば通る"), Wet(-1200.0, true));
	TestFalse(TEXT("地図画像から作っていない世界では、水の検査をしない"), Wet(-1700.0, false));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldCheckW1Test, "Evs.Core.WorldCheck.W1", EvsWorldCheckTestFlags)
bool FEvsWorldCheckW1Test::RunTest(const FString& Parameters)
{
	FEvsWorldDoc Doc;
	TArray<FString> Errors;
	if (!TestTrue(TEXT("ゲームの世界 W1 を読める"), EvsWorldDocIO::Load(FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData") / TEXT("W1")), Doc, Errors)))
	{
		return false;
	}
	const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
	int32 Warnings = 0;
	// 湖にかかっていると分かっていて、W1 の置き直し（人間か Codex の作業。DEC-342(2)）を待っている町。直ったら、ここから消す。
	const TSet<FString> WaitingTowns = { TEXT("ラバン城"), TEXT("イシュ") };
	for (const FEvsCheckIssue& Issue : EvsWorldCheck::Run(Doc, Plan))
	{
		if (Issue.CheckId == TEXT("CHK-03") && Issue.ToString().Contains(TEXT("入れない水の点")))
		{
			if (const FEvsTownDef* Town = Doc.FindTown(Issue.TargetId); Town && WaitingTowns.Contains(Town->Name))
			{
				AddInfo(FString::Printf(TEXT("置き直しを待っている町：%s"), *Issue.ToString()));
				continue;
			}
		}
		if (Issue.Severity == EEvsCheckSeverity::Error)
		{
			AddError(FString::Printf(TEXT("W1 に誤りが出ました：%s"), *Issue.ToString()));
		}
		else
		{
			++Warnings;
		}
	}
	AddInfo(FString::Printf(TEXT("W1 の注意 %d 件"), Warnings));
	return true;
}

namespace
{
	// 試験用の 2 階建て（9×7）。1 階の (2, 3) から東へ上り、2 階の (4, 3) に降りる。(3〜5, 1) と (7, 3〜5) は両方の階に床がある。
	FEvsDungeonLayout WcTwoFloors()
	{
		FEvsDungeonLayout L;
		L.Id = TEXT("two_floors");
		L.Width = 9;
		L.Height = 7;
		L.CellM = 8.0;
		L.Rows = { TEXT("#########"), TEXT("#...X...#"), TEXT("#.#####.#"), TEXT("E+^^###.#"), TEXT("#######.#"), TEXT("#######.#"), TEXT("#########") };
		FEvsDungeonFloor Upper;
		Upper.Rows = { TEXT("#########"), TEXT("###...###"), TEXT("####+####"), TEXT("##vv+...#"), TEXT("#######.#"), TEXT("#######.#"), TEXT("#########") };
		L.UpperFloors.Add(Upper);
		FEvsDungeonStair Stair;
		Stair.Col = 2;
		Stair.Row = 3;
		Stair.Dir = 1;
		L.Stairs.Add(Stair);
		return L;
	}
}

// 多階建てのダンジョンの敷地は平らであること（DEC-377）。1 階だけのダンジョンは見ない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldCheckDungeonFloorsTest, "Evs.Core.DungeonFloors.WorldCheck", EvsWorldCheckTestFlags)
bool FEvsWorldCheckDungeonFloorsTest::RunTest(const FString& Parameters)
{
	auto CountD1 = [](bool bUpper, bool bMountain)
	{
		FEvsWorldDoc Doc = WcMakeDoc();
		FEvsWorldDungeon Dungeon;
		Dungeon.Id = TEXT("DGN-000001");
		Dungeon.Name = TEXT("試しの塔");
		Dungeon.Layout = WcTwoFloors();
		if (!bUpper)
		{
			Dungeon.Layout.UpperFloors.Reset();
			Dungeon.Layout.Stairs.Reset();
			Dungeon.Layout.Rows[3] = TEXT("E+#####.#");
		}
		// 町の敷地は、元の地面の傾きを残してならされる。いちばん傾きの小さい所に置く。
		FVector2D SiteM = FVector2D::ZeroVector;
		double BestSlope = TNumericLimits<double>::Max();
		for (int32 I = 0; !bMountain && I < 400; ++I)
		{
			FEvsTownDef Probe;
			Probe.Center = FVector2D(-1500.0 + 150.0 * (I % 20), -1500.0 + 150.0 * (I / 20));
			Probe.RadiusM = 200.0;
			const double Slope = EvsWorldGen::FitTownPad(Doc.MakeTerrainSampler(), Probe).MeanSlope;
			if (Slope < BestSlope)
			{
				BestSlope = Slope;
				SiteM = Probe.Center;
			}
		}
		EvsDungeon::PlaceEntranceAt(Dungeon.Layout, SiteM);
		Doc.Dungeons.Dungeons.Add(Dungeon);
		if (bMountain)
		{
			WcAddMountain(Doc, 0.0, 200.0, 400.0, 100.0);
		}
		else
		{
			WcAddTown(Doc, SiteM.X, SiteM.Y, 200.0);
		}
		const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
		int32 Count = 0;
		for (const FEvsCheckIssue& Issue : EvsWorldCheck::Run(Doc, Plan))
		{
			Count += Issue.CheckId == TEXT("CHK-D1") && Issue.TargetId == TEXT("DGN-000001") ? 1 : 0;
		}
		return Count;
	};
	TestEqual(TEXT("平らな敷地の 2 階建ては誤りにならない"), CountD1(true, false), 0);
	TestEqual(TEXT("山の斜面の 2 階建ては誤りになる"), CountD1(true, true), 1);
	TestEqual(TEXT("1 階だけなら、斜面でも誤りにならない"), CountD1(false, true), 0);
	return true;
}

#endif
