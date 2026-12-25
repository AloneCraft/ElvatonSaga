// 修正候補（EvsWorldFix）の試験。ワールドに触れない。受入条件 P5「修正候補が、実際に適用すると合格する」。
#include "Misc/AutomationTest.h"
#include "EvsWorldDoc.h"
#include "EvsWorldGen.h"
#include "EvsWorldCheck.h"
#include "EvsWorldFix.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsFixTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	FEvsWorldDoc EvsFixMakeDoc()
	{
		FEvsWorldDoc Doc;
		Doc.World.WorldId = TEXT("FIXTEST");
		Doc.World.Name = TEXT("修正候補の試験");
		Doc.World.Seed = 777;
		Doc.World.SizeM = 4032;
		Doc.World.NextSerial = 1;
		return Doc;
	}

	FString EvsFixAddTown(FEvsWorldDoc& Doc, double X, double Y, double Radius)
	{
		FEvsTownDef Town;
		Town.Id = EvsWorldDocOps::IssueId(Doc, TEXT("TWN"));
		Town.Name = Town.Id;
		Town.Center = FVector2D(X, Y);
		Town.RadiusM = Radius;
		Doc.Towns.Add(Town);
		return Town.Id;
	}

	FString EvsFixAddHouse(FEvsWorldDoc& Doc, const FString& TownId, double X, double Y, double YawDeg, EEvsPlacement Placement = EEvsPlacement::Manual)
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
		return Building.Id;
	}

	void EvsFixAddMountain(FEvsWorldDoc& Doc, double X, double Y, double Radius, double Peak)
	{
		FEvsMountainDef Mountain;
		Mountain.Id = EvsWorldDocOps::IssueId(Doc, TEXT("MTN"));
		Mountain.Center = FVector2D(X, Y);
		Mountain.RadiusM = FVector2D(Radius, Radius);
		Mountain.PeakHeightM = Peak;
		Doc.Sketch.Mountains.Add(Mountain);
	}

	TArray<FEvsCheckIssue> EvsFixRun(const FEvsWorldDoc& Doc)
	{
		return EvsWorldCheck::Run(Doc, EvsWorldGen::BuildPlan(Doc));
	}

	FString EvsFixDescribe(const TArray<FEvsCheckIssue>& Issues)
	{
		FString Text;
		for (const FEvsCheckIssue& Issue : Issues)
		{
			Text += TEXT("\n  ") + Issue.ToString();
		}
		return Text;
	}

	// 誤り（Error）のうち、CheckIds のどれかで、対象か関係する ID が Id のものがあるか。
	bool EvsFixHasError(const TArray<FEvsCheckIssue>& Issues, const TArray<FString>& CheckIds, const FString& Id)
	{
		for (const FEvsCheckIssue& Issue : Issues)
		{
			if (Issue.Severity == EEvsCheckSeverity::Error && CheckIds.Contains(Issue.CheckId) && (Issue.TargetId == Id || Issue.RelatedIds.Contains(Id)))
			{
				return true;
			}
		}
		return false;
	}

	const FEvsFixSuggestion* EvsFixFind(const TArray<FEvsFixSuggestion>& Fixes, const TCHAR* Kind, const FString& TargetId)
	{
		return Fixes.FindByPredicate([Kind, &TargetId](const FEvsFixSuggestion& F) { return F.Kind == Kind && F.TargetId == TargetId; });
	}

	bool EvsFixSame(const FEvsFixSuggestion& A, const FEvsFixSuggestion& B)
	{
		return A.CheckId == B.CheckId && A.TargetId == B.TargetId && A.Kind == B.Kind && A.Position == B.Position
			&& A.YawDeg == B.YawDeg && A.RadiusM == B.RadiusM && A.BuildingIds == B.BuildingIds && A.Label == B.Label && A.Description == B.Description;
	}

	bool EvsFixSameList(const TArray<FEvsFixSuggestion>& A, const TArray<FEvsFixSuggestion>& B)
	{
		if (A.Num() != B.Num())
		{
			return false;
		}
		for (int32 I = 0; I < A.Num(); ++I)
		{
			if (!EvsFixSame(A[I], B[I]))
			{
				return false;
			}
		}
		return true;
	}
}

// 湖にかかる町は、湖の外の候補へ動かせる（DEC-342(2)）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldFixTownLakeTest, "Evs.Core.WorldFix.TownLake", EvsFixTestFlags)
bool FEvsWorldFixTownLakeTest::RunTest(const FString& Parameters)
{
	FEvsWorldDoc Doc = EvsFixMakeDoc();
	FEvsTerrainMask Mask;
	Mask.Init(64, 64, EEvsTerrainClass::Plain);
	for (int32 Row = 0; Row < 64; ++Row)
	{
		for (int32 Column = 0; Column < 8; ++Column)
		{
			Mask.Set(Column, Row, EEvsTerrainClass::Lake);
		}
	}
	Doc.Terrain.TerrainMask = TEXT("fix_mask.evsmask");
	Doc.TerrainMaskData = MakeShared<const FEvsTerrainMask>(MoveTemp(Mask));
	const FString Town = EvsFixAddTown(Doc, 0.0, -Doc.World.SizeM * 0.375, 80.0);	// 湖の岸の上
	const TArray<FEvsCheckIssue> Issues = EvsFixRun(Doc);
	if (!TestTrue(TEXT("湖の岸の上の町は CHK-03 で落ちる"), EvsFixHasError(Issues, { TEXT("CHK-03") }, Town)))
	{
		return false;
	}
	const TArray<FEvsFixSuggestion> Fixes = EvsWorldFix::Suggest(Doc, Issues);
	const FEvsFixSuggestion* Fix = EvsFixFind(Fixes, TEXT("MoveTown"), Town);
	if (TestNotNull(TEXT("動かす候補が出る"), Fix))
	{
		FEvsWorldDoc Work = Doc;
		FString Error;
		TestTrue(TEXT("候補へ動かすと CHK-03 が消える"), EvsWorldFix::Apply(Work, *Fix, Error) && !EvsFixHasError(EvsFixRun(Work), { TEXT("CHK-03") }, Town));
		TestTrue(TEXT("候補は湖から離れる向き"), Fix->Position.Y > Doc.FindTown(Town)->Center.Y);
	}
	TestTrue(TEXT("同じ入力からは同じ候補"), EvsFixSameList(Fixes, EvsWorldFix::Suggest(Doc, Issues)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldFixBasicTest, "Evs.Core.WorldFix.Basic", EvsFixTestFlags)
bool FEvsWorldFixBasicTest::RunTest(const FString& Parameters)
{
	// ---- (a) 急な山腹の町（CHK-03）：候補へ動かすと、その町の CHK-03 が消える。同じ入力からは同じ候補 ----
	{
		FEvsWorldDoc Doc = EvsFixMakeDoc();
		const FString A = EvsFixAddTown(Doc, 0.0, 0.0, 100.0);
		EvsFixAddMountain(Doc, 250.0, 0.0, 300.0, 500.0);
		const TArray<FEvsCheckIssue> Issues = EvsFixRun(Doc);
		TestTrue(TEXT("(a) の準備：町に CHK-03 の誤りがある"), EvsFixHasError(Issues, { TEXT("CHK-03") }, A));

		const TArray<FEvsFixSuggestion> Fixes = EvsWorldFix::Suggest(Doc, Issues);
		const FEvsFixSuggestion* Fix = EvsFixFind(Fixes, TEXT("MoveTown"), A);
		if (TestNotNull(TEXT("(a) 町を動かす候補が出る"), Fix))
		{
			const double Moved = FVector2D::Distance(Fix->Position, Doc.FindTown(A)->Center);
			TestTrue(TEXT("(a) 候補は 400m 以内で、いまの位置とは違う"), Moved > 0.0 && Moved <= 400.0 + 1.0e-6);
			TestEqual(TEXT("(a) 検査番号"), Fix->CheckId, FString(TEXT("CHK-03")));
			TestFalse(TEXT("(a) ボタンの文がある"), Fix->Label.IsEmpty());

			FEvsWorldDoc Work = Doc;
			FString Error;
			const bool bApplied = EvsWorldFix::Apply(Work, *Fix, Error);
			if (TestTrue(FString::Printf(TEXT("(a) 候補を適用できる。%s"), *Error), bApplied))
			{
				const TArray<FEvsCheckIssue> After = EvsFixRun(Work);
				TestFalse(FString::Printf(TEXT("(a) 適用後は、その町の CHK-03 が消える。実際の結果：%s"), *EvsFixDescribe(After)), EvsFixHasError(After, { TEXT("CHK-03") }, A));
			}
		}
		TestTrue(TEXT("(f) 町の候補は、同じ入力からいつも同じ"), EvsFixSameList(Fixes, EvsWorldFix::Suggest(Doc, Issues)));
	}

	// ---- (b) 建物が多すぎる町（CHK-04 区画不足）：半径を広げると、置けない建物が無くなる ----
	{
		FEvsWorldDoc Doc = EvsFixMakeDoc();
		const FString A = EvsFixAddTown(Doc, 0.0, 0.0, 100.0);
		Doc.FindTown(A)->BuildingQuota.Add(TEXT("House"), 400);
		const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
		TestTrue(TEXT("(b) の準備：置けなかった建物がある"), Plan.Unplaced.FindRef(A) > 0);
		const TArray<FEvsCheckIssue> Issues = EvsWorldCheck::Run(Doc, Plan);

		const TArray<FEvsFixSuggestion> Fixes = EvsWorldFix::Suggest(Doc, Issues);
		const FEvsFixSuggestion* Fix = EvsFixFind(Fixes, TEXT("SetRadius"), A);
		if (TestNotNull(TEXT("(b) 半径を広げる候補が出る"), Fix))
		{
			TestTrue(TEXT("(b) 候補の半径は、いまより大きい"), Fix->RadiusM > 100.0);
			FEvsWorldDoc Work = Doc;
			FString Error;
			if (TestTrue(TEXT("(b) 候補を適用できる"), EvsWorldFix::Apply(Work, *Fix, Error)))
			{
				TestEqual(TEXT("(b) 町の半径が候補になる"), Work.FindTown(A)->RadiusM, Fix->RadiusM);
				TestEqual(TEXT("(b) 適用後は、置けない建物が無い"), EvsWorldGen::BuildPlan(Work).Unplaced.FindRef(A), 0);
			}
		}
		TestTrue(TEXT("(f) 半径の候補は、同じ入力からいつも同じ"), EvsFixSameList(Fixes, EvsWorldFix::Suggest(Doc, Issues)));
	}

	// ---- (c) 入口の前を別の建物がふさぐ手置きの建物（CHK-06）：動かす候補を適用すると、その建物の CHK-04・05・06 が消える ----
	{
		FEvsWorldDoc Doc = EvsFixMakeDoc();
		const FString A = EvsFixAddTown(Doc, 0.0, 0.0, 100.0);
		EvsFixAddHouse(Doc, A, 40.0, 40.0, 0.0);	// 正面は +X 向き
		EvsFixAddHouse(Doc, A, 48.0, 40.0, 0.0);	// 入口の前をふさぐ（建物どうしは重ならない）
		const TArray<FEvsCheckIssue> Issues = EvsFixRun(Doc);
		const FEvsCheckIssue* Blocked = Issues.FindByPredicate([](const FEvsCheckIssue& I) { return I.CheckId == TEXT("CHK-06") && I.Severity == EEvsCheckSeverity::Error; });
		if (TestNotNull(FString::Printf(TEXT("(c) の準備：CHK-06 の誤りがある。実際の結果：%s"), *EvsFixDescribe(Issues)), Blocked))
		{
			const TArray<FEvsFixSuggestion> Fixes = EvsWorldFix::Suggest(Doc, Issues);
			const FEvsFixSuggestion* Fix = EvsFixFind(Fixes, TEXT("MoveBuilding"), Blocked->TargetId);
			if (TestNotNull(TEXT("(c) 建物を動かす候補が出る"), Fix))
			{
				TestTrue(TEXT("(c) 候補は 20m 以内"), FVector2D::Distance(Fix->Position, Doc.FindBuilding(Blocked->TargetId)->LocalPos) <= 20.0 + 1.0e-6);
				FEvsWorldDoc Work = Doc;
				FString Error;
				if (TestTrue(TEXT("(c) 候補を適用できる"), EvsWorldFix::Apply(Work, *Fix, Error)))
				{
					const TArray<FEvsCheckIssue> After = EvsFixRun(Work);
					TestFalse(FString::Printf(TEXT("(c) 適用後は、その建物の CHK-04・05・06 が消える。実際の結果：%s"), *EvsFixDescribe(After)),
						EvsFixHasError(After, { TEXT("CHK-04"), TEXT("CHK-05"), TEXT("CHK-06") }, Blocked->TargetId));
				}
			}
			TestTrue(TEXT("(f) 建物の候補は、同じ入力からいつも同じ"), EvsFixSameList(Fixes, EvsWorldFix::Suggest(Doc, Issues)));
		}
	}

	// ---- (d) 半径の外の世界固定の建物（CHK-04）：manual に変える候補。位置は動かさないので、半径の外のままである（その先は利用者が動かす） ----
	{
		FEvsWorldDoc Doc = EvsFixMakeDoc();
		const FString A = EvsFixAddTown(Doc, 0.0, 0.0, 100.0);
		const FString B = EvsFixAddHouse(Doc, A, 600.0, 600.0, 30.0, EEvsPlacement::WorldFixed);
		const TArray<FEvsCheckIssue> Issues = EvsFixRun(Doc);
		TestTrue(TEXT("(d) の準備：建物に CHK-04 の誤りがある"), EvsFixHasError(Issues, { TEXT("CHK-04") }, B));

		const TArray<FEvsFixSuggestion> Fixes = EvsWorldFix::Suggest(Doc, Issues);
		const FEvsFixSuggestion* Fix = EvsFixFind(Fixes, TEXT("MakeManual"), A);
		if (TestNotNull(TEXT("(d) manual に変える候補が出る（対象は町）"), Fix))
		{
			TestTrue(TEXT("(d) 建物の一覧に入っている"), Fix->BuildingIds.Contains(B));
			FEvsWorldDoc Work = Doc;
			FString Error;
			if (TestTrue(TEXT("(d) 候補を適用できる"), EvsWorldFix::Apply(Work, *Fix, Error)))
			{
				const FEvsBuildingDef* Def = Work.FindBuilding(B);
				if (TestNotNull(TEXT("(d) 建物が残る"), Def))
				{
					TestTrue(TEXT("(d) 手置き（manual）になる"), Def->Placement == EEvsPlacement::Manual);
					const FVector2D World = EvsWorldDocOps::TownToWorld(*Work.FindTown(A), Def->LocalPos);
					TestTrue(TEXT("(d) 世界の位置は動かない"), FVector2D::Distance(World, FVector2D(600.0, 600.0)) < 0.01);
				}
			}
		}
		TestTrue(TEXT("(f) 固定建物の候補は、同じ入力からいつも同じ"), EvsFixSameList(Fixes, EvsWorldFix::Suggest(Doc, Issues)));

		// 知らない建物の一覧は断る（文書を変えない）。
		FEvsFixSuggestion Bad;
		Bad.Kind = TEXT("MakeManual");
		Bad.TargetId = A;
		Bad.BuildingIds = { TEXT("BLD-NONE") };
		FEvsWorldDoc Work = Doc;
		FString Error;
		TestFalse(TEXT("(d) 知らない建物の一覧は断る"), EvsWorldFix::Apply(Work, Bad, Error));
		TestFalse(TEXT("(d) 断ったときは理由が入る"), Error.IsEmpty());
		TestTrue(TEXT("(d) 断ったときは世界固定のまま"), Work.FindBuilding(B)->Placement == EEvsPlacement::WorldFixed);
	}

	// ---- (e) 誤りが無ければ、候補は出ない。候補の対象外（CHK-07）や注意（Warning）にも出さない ----
	{
		FEvsWorldDoc Doc = EvsFixMakeDoc();
		const FString A = EvsFixAddTown(Doc, 0.0, 0.0, 100.0);
		Doc.FindTown(A)->BuildingQuota.Add(TEXT("House"), 8);
		const TArray<FEvsCheckIssue> Issues = EvsFixRun(Doc);
		TestFalse(FString::Printf(TEXT("(e) の準備：誤りが無い。実際の結果：%s"), *EvsFixDescribe(Issues)), EvsWorldCheck::HasError(Issues));
		TestEqual(TEXT("(e) 誤りが無ければ候補は無い"), EvsWorldFix::Suggest(Doc, Issues).Num(), 0);
		TestEqual(TEXT("(e) 空の一覧には候補が無い"), EvsWorldFix::Suggest(Doc, TArray<FEvsCheckIssue>()).Num(), 0);

		FEvsCheckIssue Route;
		Route.CheckId = TEXT("CHK-07");
		Route.Severity = EEvsCheckSeverity::Error;
		Route.TargetId = TEXT("CON-0001");
		TestEqual(TEXT("(e) CHK-07 には候補を出さない"), EvsWorldFix::Suggest(Doc, { Route }).Num(), 0);

		FEvsCheckIssue Warn;
		Warn.CheckId = TEXT("CHK-03");
		Warn.Severity = EEvsCheckSeverity::Warning;
		Warn.TargetId = A;
		TestEqual(TEXT("(e) 注意（Warning）には候補を出さない"), EvsWorldFix::Suggest(Doc, { Warn }).Num(), 0);
	}

	// ---- 橋（CHK-08）：川の途中で向きが変わる川。いまの渡河点は街道と平行（不合格）。角度の合う最も近い点が候補になる ----
	{
		FEvsWorldDoc Doc = EvsFixMakeDoc();
		const FString A = EvsFixAddTown(Doc, 0.0, 0.0, 100.0);
		const FString B = EvsFixAddTown(Doc, 0.0, 700.0, 80.0);	// 経路の向きは +Y
		FEvsConnectionDef Connection;
		Connection.Id = EvsWorldDocOps::IssueId(Doc, TEXT("CON"));
		Connection.FromTown = A;
		Connection.ToTown = B;
		Doc.Roads.Connections.Add(Connection);
		FEvsRiverDef River;
		River.Id = EvsWorldDocOps::IssueId(Doc, TEXT("RIV"));
		River.Name = River.Id;
		River.WidthM = 20.0;
		River.DepthM = 3.0;
		River.Points = { FVector2D(100.0, -100.0), FVector2D(100.0, 150.0), FVector2D(400.0, 150.0) };	// 前半は街道と平行、後半は直角
		Doc.Sketch.Rivers.Add(River);

		FEvsCheckIssue Issue;	// 検査が出す形を、手で作る（川に橋がかかる所は、街道の経路しだいで変わるため）
		Issue.CheckId = TEXT("CHK-08");
		Issue.Severity = EEvsCheckSeverity::Error;
		Issue.TargetId = Connection.Id;
		Issue.RelatedIds = { River.Id };
		Issue.LocationM = FVector2D(100.0, 0.0);
		Issue.bHasLocation = true;

		const TArray<FEvsFixSuggestion> Fixes = EvsWorldFix::Suggest(Doc, { Issue });
		const FEvsFixSuggestion* Fix = EvsFixFind(Fixes, TEXT("FixBridgeAt"), Connection.Id);
		if (TestNotNull(TEXT("橋：渡河点を固定する候補が出る"), Fix))
		{
			TestTrue(TEXT("橋：候補は川の曲がり角より先（後半の、街道と直角になる区間）にある"),
				Fix->Position.Y > 100.0 && Fix->Position.Y < 200.0 && Fix->Position.X >= 95.0);	// 曲がり角はなめらかに丸められるので、幅を持たせる
			FEvsWorldDoc Work = Doc;
			FString Error;
			if (TestTrue(TEXT("橋：候補を適用できる"), EvsWorldFix::Apply(Work, *Fix, Error)))
			{
				TestTrue(TEXT("橋：接続が渡河点を持つ"), Work.Roads.Connections[0].HasBridgeAt);
				TestTrue(TEXT("橋：渡河点が候補になる"), FVector2D::Distance(Work.Roads.Connections[0].BridgeAt, Fix->Position) < 0.01);
				// 候補は、固定すると本当に CHK-08（この川）に合格する位置だけ（DEC-169）。
				const TArray<FEvsCheckIssue> After = EvsWorldCheck::Run(Work, EvsWorldGen::BuildPlan(Work));
				TestFalse(TEXT("橋：候補へ固定すると、この川の CHK-08 の誤りが出ない"), After.ContainsByPredicate([&](const FEvsCheckIssue& I)
				{
					return I.Severity == EEvsCheckSeverity::Error && I.CheckId == TEXT("CHK-08") && I.TargetId == Connection.Id && I.RelatedIds.Contains(River.Id);
				}));
			}
		}
		TestTrue(TEXT("(f) 橋の候補は、同じ入力からいつも同じ"), EvsFixSameList(Fixes, EvsWorldFix::Suggest(Doc, { Issue })));

		// 川が無い接続には候補を出さない（成功を装わない）。
		FEvsCheckIssue NoRiver = Issue;
		NoRiver.RelatedIds = { TEXT("RIV-NONE") };
		TestEqual(TEXT("橋：川が分からなければ候補は無い"), EvsWorldFix::Suggest(Doc, { NoRiver }).Num(), 0);
	}

	// ---- 適用の拒否：知らない種類・知らない対象は文書を変えずに断る ----
	{
		FEvsWorldDoc Doc = EvsFixMakeDoc();
		const FString A = EvsFixAddTown(Doc, 0.0, 0.0, 100.0);
		FEvsFixSuggestion Unknown;
		Unknown.Kind = TEXT("Nothing");
		FString Error;
		TestFalse(TEXT("知らない種類は断る"), EvsWorldFix::Apply(Doc, Unknown, Error));
		FEvsFixSuggestion NoTown;
		NoTown.Kind = TEXT("SetRadius");
		NoTown.TargetId = TEXT("TWN-NONE");
		NoTown.RadiusM = 150.0;
		TestFalse(TEXT("知らない町の半径は断る"), EvsWorldFix::Apply(Doc, NoTown, Error));
		TestEqual(TEXT("断ったときは半径が変わらない"), Doc.FindTown(A)->RadiusM, 100.0);
	}

	return true;
}

// 保護範囲との競合（DEC-154）：町のならす範囲が「地形を残す」保護範囲にかかると、その決まりだけを外す候補が出る。当てると競合が消え、範囲は残る。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldFixClearProtectTest, "Evs.Core.WorldFix.ClearProtect", EvsFixTestFlags)
bool FEvsWorldFixClearProtectTest::RunTest(const FString& Parameters)
{
	FEvsWorldDoc Doc = EvsFixMakeDoc();
	const FString Town = EvsFixAddTown(Doc, 0.0, 0.0, 100.0);
	FEvsProtectArea Area;
	Area.Id = EvsWorldDocOps::IssueId(Doc, TEXT("PRT"));
	Area.Name = TEXT("庭園");
	Area.Polygon = { FVector2D(110.0, -20.0), FVector2D(150.0, -20.0), FVector2D(150.0, 20.0), FVector2D(110.0, 20.0) };	// 半径 + 40m の内側
	Doc.Protect.Areas.Add(Area);
	const TArray<FEvsCheckIssue> Issues = EvsFixRun(Doc);
	if (!TestTrue(FString::Printf(TEXT("準備：町が保護範囲と競合する誤りがある。実際の結果：%s"), *EvsFixDescribe(Issues)), EvsFixHasError(Issues, { TEXT("CHK-03") }, Area.Id)))
	{
		return false;
	}
	const TArray<FEvsFixSuggestion> Fixes = EvsWorldFix::Suggest(Doc, Issues);
	const FEvsFixSuggestion* Fix = EvsFixFind(Fixes, TEXT("ClearProtect"), Area.Id);
	if (!TestNotNull(TEXT("「この保護を外す」の候補が出る"), Fix))
	{
		return false;
	}
	TestEqual(TEXT("外すのは「地形を残す」"), Fix->ProtectFlag, FString(TEXT("KeepTerrain")));
	TestTrue(TEXT("ボタンの文に「この保護を外す」と範囲の名前が入る"), Fix->Label.Contains(TEXT("この保護を外す")) && Fix->Label.Contains(TEXT("庭園")));
	FString Error;
	TestTrue(TEXT("候補を当てられる"), EvsWorldFix::Apply(Doc, *Fix, Error));
	const FEvsProtectArea* After = Doc.Protect.Areas.FindByPredicate([&Area](const FEvsProtectArea& A) { return A.Id == Area.Id; });
	TestTrue(TEXT("範囲は残り、「地形を残す」だけが外れる"), After && !After->KeepTerrain && After->NoBuilding && After->NoRoad);
	TestFalse(TEXT("当てると、保護範囲との競合が消える"), EvsFixHasError(EvsFixRun(Doc), { TEXT("CHK-03") }, Area.Id));
	return true;
}

// 近く（400m 以内）に合格する位置が無い町（大きな山の斜面）：広い範囲から探した候補へ動かすと、CHK-03 が消える。好みを渡しても同じ。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldFixWideSiteTest, "Evs.Core.WorldFix.WideSite", EvsFixTestFlags)
bool FEvsWorldFixWideSiteTest::RunTest(const FString& Parameters)
{
	FEvsWorldDoc Doc = EvsFixMakeDoc();
	const FString A = EvsFixAddTown(Doc, 350.0, 0.0, 100.0);
	EvsFixAddMountain(Doc, 0.0, 0.0, 700.0, 800.0);
	const TArray<FEvsCheckIssue> Issues = EvsFixRun(Doc);
	if (!TestTrue(TEXT("準備：山の斜面の町に CHK-03 の誤りがある"), EvsFixHasError(Issues, { TEXT("CHK-03") }, A)))
	{
		return false;
	}
	const TArray<EEvsTownSitePref> Prefs = { EEvsTownSitePref::None, EEvsTownSitePref::Coast, EEvsTownSitePref::High };
	for (const EEvsTownSitePref Pref : Prefs)
	{
		TMap<FString, EEvsTownSitePref> PrefMap;
		PrefMap.Add(A, Pref);
		const TArray<FEvsFixSuggestion> Fixes = EvsWorldFix::Suggest(Doc, Issues, PrefMap);
		const FEvsFixSuggestion* Fix = EvsFixFind(Fixes, TEXT("MoveTown"), A);
		if (!TestNotNull(*FString::Printf(TEXT("好み %d：町を動かす候補が出る"), static_cast<int32>(Pref)), Fix))
		{
			continue;
		}
		const double Moved = FVector2D::Distance(Fix->Position, Doc.FindTown(A)->Center);
		TestTrue(TEXT("候補はいまの位置と違い、2000m 以内"), Moved > 0.0 && Moved <= 2000.0 + 1.0e-6);
		FEvsWorldDoc Work = Doc;
		FString Error;
		if (TestTrue(FString::Printf(TEXT("候補を適用できる。%s"), *Error), EvsWorldFix::Apply(Work, *Fix, Error)))
		{
			const TArray<FEvsCheckIssue> After = EvsFixRun(Work);
			TestFalse(FString::Printf(TEXT("適用後は、その町の CHK-03 が消える。実際の結果：%s"), *EvsFixDescribe(After)), EvsFixHasError(After, { TEXT("CHK-03") }, A));
		}
		TestTrue(TEXT("候補は、同じ入力からいつも同じ"), EvsFixSameList(Fixes, EvsWorldFix::Suggest(Doc, Issues, PrefMap)));
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
