// 自動整合の検査（EvsWorldCheck）の試験。ワールドに触れない。
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "EvsWorldDoc.h"
#include "EvsWorldGen.h"
#include "EvsWorldCheck.h"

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
			if (Street.OwnerId.EndsWith(TEXT("/MAIN")))
			{
				Street.WidthM = 1.0;	// 幅 2m 未満の街路
			}
		}
		WcExpectOnly(*this, TEXT("CHK-06 つながる街路の幅が 2m 未満"), Doc, Plan, TEXT("CHK-06"));
	}

	// ---- CHK-07 街道 ----
	{
		FEvsWorldDoc Doc = WcMakeDoc();
		const FString A = WcAddTown(Doc, 0.0, 0.0, 100.0);
		const FString B = WcAddTown(Doc, 0.0, 500.0, 80.0);
		WcAddConnection(Doc, A, B);
		FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
		Plan.Highways.Reset();	// 経路が無い
		WcExpectOnly(*this, TEXT("CHK-07 接続に経路が無い"), Doc, Plan, TEXT("CHK-07"));
	}
	{
		FEvsWorldDoc Doc = WcMakeDoc();
		const FString A = WcAddTown(Doc, 0.0, 0.0, 100.0);
		const FString B = WcAddTown(Doc, 0.0, 800.0, 80.0);
		WcAddConnection(Doc, A, B);
		WcAddMountain(Doc, 0.0, 400.0, 150.0, 600.0);	// 真っすぐな街道が高い山を越える
		// 街道の経路探索（G6）が未実装で、仮の直線の街道の勾配は「注意」で出す（DEC-122）。誤りは出さない。
		const TArray<FEvsCheckIssue> Issues = EvsWorldCheck::Run(Doc, EvsWorldGen::BuildPlan(Doc));
		TestFalse(TEXT("CHK-07 急な勾配：誤りは出ない"), EvsWorldCheck::HasError(Issues));
		TestTrue(TEXT("CHK-07 急な勾配：通れない升目の注意が出る"), Issues.ContainsByPredicate([](const FEvsCheckIssue& I)
			{ return I.CheckId == TEXT("CHK-07") && I.Severity == EEvsCheckSeverity::Warning && I.Message.Contains(TEXT("通れない升目")); }));
	}
	{
		FEvsWorldDoc Doc = WcMakeDoc();
		const FString A = WcAddTown(Doc, 0.0, 0.0, 100.0);
		const FString B = WcAddTown(Doc, 0.0, 500.0, 80.0);
		WcAddConnection(Doc, A, B);
		WcAddArea(Doc, { FVector2D(-50.0, 250.0), FVector2D(50.0, 250.0), FVector2D(50.0, 350.0), FVector2D(-50.0, 350.0) }, false, true, false);
		WcExpectOnly(*this, TEXT("CHK-07 noRoad の保護範囲を通る"), Doc, TEXT("CHK-07"));
	}
	{
		FEvsWorldDoc Doc = WcMakeDoc();
		const FString A = WcAddTown(Doc, 0.0, 0.0, 100.0);
		const FString B = WcAddTown(Doc, 0.0, 500.0, 80.0);
		WcAddTown(Doc, 90.0, 250.0, 50.0);	// 街道から 90m < 50 + 50。ほかの町との間隔（CHK-03）は足りている
		WcAddConnection(Doc, A, B);
		WcExpectOnly(*this, TEXT("CHK-07 第三の町に近い"), Doc, TEXT("CHK-07"));
	}
	{
		FEvsWorldDoc Doc = WcMakeDoc();
		const FString A = WcAddTown(Doc, 1800.0, 0.0, 80.0);
		const FString B = WcAddTown(Doc, 1800.0, 600.0, 80.0);
		WcAddConnection(Doc, A, B, { FVector2D(2010.0, 300.0) });	// 世界の端（2016）から 16m 以内
		WcExpectOnly(*this, TEXT("CHK-07 世界の端を通る"), Doc, TEXT("CHK-07"));
	}

	// ---- CHK-08 橋：橋は未実装なので、仮の橋の評価はすべて「注意」で、誤りにならない ----
	{
		FEvsWorldDoc Doc = WcMakeDoc();
		const FString A = WcAddTown(Doc, 0.0, 0.0, 100.0);
		const FString B = WcAddTown(Doc, 0.0, 700.0, 80.0);
		WcAddConnection(Doc, A, B);
		WcAddRiver(Doc, 20.0, { FVector2D(-2100.0, 350.0), FVector2D(2100.0, 350.0) });	// 街道と直角
		const TArray<FEvsCheckIssue> Issues = EvsWorldCheck::Run(Doc, EvsWorldGen::BuildPlan(Doc));
		const FEvsCheckIssue* Warning = WcFind(Issues, TEXT("CHK-08"), EEvsCheckSeverity::Warning);
		TestNotNull(TEXT("CHK-08 川を渡る街道に、仮の橋の注意が出る"), Warning);
		TestNull(TEXT("CHK-08 橋の未実装を、誤りにしない"), WcFind(Issues, TEXT("CHK-08"), EEvsCheckSeverity::Error));
		if (Warning)
		{
			TestFalse(TEXT("CHK-08 直角に渡るなら、角度と長さの範囲外は言わない"), Warning->Message.Contains(TEXT("範囲外")) || Warning->Message.Contains(TEXT("を超えます")));
		}
	}
	{
		FEvsWorldDoc Doc = WcMakeDoc();
		const FString A = WcAddTown(Doc, 0.0, 0.0, 100.0);
		const FString B = WcAddTown(Doc, 0.0, 700.0, 80.0);
		WcAddConnection(Doc, A, B);
		WcAddRiver(Doc, 20.0, { FVector2D(-1500.0, -2248.0), FVector2D(1500.0, 2948.0) });	// 街道と 30 度で交わる
		const TArray<FEvsCheckIssue> Issues = EvsWorldCheck::Run(Doc, EvsWorldGen::BuildPlan(Doc));
		const FEvsCheckIssue* Warning = WcFind(Issues, TEXT("CHK-08"), EEvsCheckSeverity::Warning);
		TestNotNull(TEXT("CHK-08 斜めに渡る街道に注意が出る"), Warning);
		if (Warning)
		{
			TestTrue(TEXT("CHK-08 川との角度が範囲外だと言う"), Warning->Message.Contains(TEXT("範囲外")));
		}
		TestNull(TEXT("CHK-08 斜めでも誤りにしない"), WcFind(Issues, TEXT("CHK-08"), EEvsCheckSeverity::Error));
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
		for (const TCHAR* Id : { TEXT("CHK-09"), TEXT("CHK-10"), TEXT("CHK-11") })
		{
			TestTrue(FString::Printf(TEXT("%s は未確認の一覧に載る"), Id), NotRun.ContainsByPredicate([Id](const FEvsCheckNotRun& Item) { return Item.CheckId == Id && !Item.Reason.IsEmpty(); }));
		}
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

#endif
