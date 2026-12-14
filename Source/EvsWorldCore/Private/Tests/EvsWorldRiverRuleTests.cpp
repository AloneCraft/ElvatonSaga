// 川の決まりを広げた分（決定記録 DEC-314）の試験。
// 川の端が海・湖・山で終わってよい（CHK-12）、干上がった川（dry）、町を横切る川（riverCrossings。CHK-03 を出さず、自動の建物が岸を避け、橋を架ける）。
// ワールドに触れない。小さな世界をコードで作り、外から見える振る舞いだけを確かめる。
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "EvsMapImport.h"
#include "EvsWalkGrid.h"
#include "EvsWorldCheck.h"
#include "EvsWorldDoc.h"
#include "EvsWorldEdit.h"
#include "EvsWorldGen.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsRiverRuleTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	FEvsWorldDoc RrMakeDoc()
	{
		FEvsWorldDoc Doc;
		Doc.World.WorldId = TEXT("RRTEST");
		Doc.World.Name = TEXT("川の決まりの試験");
		Doc.World.Seed = 4242;
		Doc.World.SizeM = 4032;
		Doc.World.NextSerial = 1;
		return Doc;
	}

	FString RrAddTown(FEvsWorldDoc& Doc, double X, double Y, double Radius)
	{
		FEvsTownDef Town;
		Town.Id = EvsWorldDocOps::IssueId(Doc, TEXT("TWN"));
		Town.Name = Town.Id;
		Town.Center = FVector2D(X, Y);
		Town.RadiusM = Radius;
		Town.BuildingQuota.Add(TEXT("House"), 8);
		Town.BuildingQuota.Add(TEXT("Shop"), 2);
		Town.BuildingQuota.Add(TEXT("Inn"), 1);
		Doc.Towns.Add(Town);
		return Town.Id;
	}

	FString RrAddRiver(FEvsWorldDoc& Doc, double WidthM, const TArray<FVector2D>& Points, bool bDry = false)
	{
		FEvsRiverDef River;
		River.Id = EvsWorldDocOps::IssueId(Doc, TEXT("RIV"));
		River.Name = River.Id;
		River.WidthM = WidthM;
		River.DepthM = 3.0;
		River.Points = Points;
		River.Dry = bDry;
		Doc.Sketch.Rivers.Add(River);
		return River.Id;
	}

	// 64 x 64 の塗り分け（1 画素 63m）。行 0 が北（+X）、列 0 が西（-Y）。西の端（列 0〜7）に WestClass、東の端（列 56〜63）に海。ほかは平地。
	void RrSetMask(FEvsWorldDoc& Doc, EEvsTerrainClass WestClass)
	{
		FEvsTerrainMask Mask;
		Mask.Init(64, 64, EEvsTerrainClass::Plain);
		for (int32 Row = 0; Row < 64; ++Row)
		{
			for (int32 Column = 0; Column < 8; ++Column)
			{
				Mask.Set(Column, Row, WestClass);
			}
			for (int32 Column = 56; Column < 64; ++Column)
			{
				Mask.Set(Column, Row, EEvsTerrainClass::Sea);
			}
		}
		Doc.Terrain.SeaLevelM = 0.0;
		Doc.Terrain.TerrainMask = TEXT("rr_mask.evsmask");
		Doc.TerrainMaskData = MakeShared<const FEvsTerrainMask>(MoveTemp(Mask));
	}

	// 「端が世界の内側」の誤りの数（上流・下流の別に数える）。
	int32 RrCountEndIssues(const TArray<FEvsCheckIssue>& Issues, const TCHAR* Which)
	{
		int32 Count = 0;
		for (const FEvsCheckIssue& Issue : Issues)
		{
			if (Issue.CheckId == TEXT("CHK-12") && Issue.Message.Contains(TEXT("端が世界の内側")) && Issue.Message.Contains(Which))
			{
				++Count;
			}
		}
		return Count;
	}

	int32 RrCountId(const TArray<FEvsCheckIssue>& Issues, const TCHAR* CheckId)
	{
		int32 Count = 0;
		for (const FEvsCheckIssue& Issue : Issues)
		{
			Count += Issue.CheckId == CheckId ? 1 : 0;
		}
		return Count;
	}

	FString RrDescribe(const TArray<FEvsCheckIssue>& Issues)
	{
		FString Text;
		for (const FEvsCheckIssue& Issue : Issues)
		{
			Text += TEXT("\n  ") + Issue.ToString();
		}
		return Text;
	}
}

// (a)(b) 川の端：塗り分けのある世界では、海で終わる川・湖や山から始まる川を認める。塗り分けの無い世界（T1 と同じ）は従来どおり。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsRiverEndsTest, "Evs.Core.WorldCheck.RiverEnds", EvsRiverRuleTestFlags)
bool FEvsRiverEndsTest::RunTest(const FString& Parameters)
{
	const TArray<FVector2D> InnerLine = { FVector2D(0.0, -1700.0), FVector2D(0.0, 1700.0) };	// 西（山・湖の上）から東（海の上）へ。どちらも世界の内側

	// 山から始まり海で終わる川は、端の誤りにならない。
	{
		FEvsWorldDoc Doc = RrMakeDoc();
		RrSetMask(Doc, EEvsTerrainClass::Mountain);
		RrAddRiver(Doc, 14.0, InnerLine);
		const TArray<FEvsCheckIssue> Issues = EvsWorldCheck::Run(Doc, EvsWorldGen::BuildPlan(Doc));
		TestEqual(TEXT("山から始まる川の上流の端は誤りにならない"), RrCountEndIssues(Issues, TEXT("上流")), 0);
		TestEqual(TEXT("海で終わる川の下流の端は誤りにならない"), RrCountEndIssues(Issues, TEXT("下流")), 0);
	}
	{
		FEvsWorldDoc Doc = RrMakeDoc();
		RrSetMask(Doc, EEvsTerrainClass::HighMountain);
		RrAddRiver(Doc, 14.0, InnerLine);
		TestEqual(TEXT("高い山から始まる川の上流の端は誤りにならない"), RrCountEndIssues(EvsWorldCheck::Run(Doc, EvsWorldGen::BuildPlan(Doc)), TEXT("上流")), 0);
	}
	// 湖から始まる川。
	{
		FEvsWorldDoc Doc = RrMakeDoc();
		RrSetMask(Doc, EEvsTerrainClass::Lake);
		RrAddRiver(Doc, 14.0, InnerLine);
		TestEqual(TEXT("湖から始まる川の上流の端は誤りにならない"), RrCountEndIssues(EvsWorldCheck::Run(Doc, EvsWorldGen::BuildPlan(Doc)), TEXT("上流")), 0);
	}
	// 山から始まり、湖（西の端）へ流れ込んで終わる川：下流の端が湖なら誤りにならない（上流の川が山崩れの湖へ注ぐ形。DEC-314）。
	{
		FEvsWorldDoc Doc = RrMakeDoc();
		RrSetMask(Doc, EEvsTerrainClass::Lake);
		RrAddRiver(Doc, 14.0, { FVector2D(0.0, 800.0), FVector2D(0.0, -1700.0) });	// 平地から西の湖へ
		TestEqual(TEXT("湖で終わる川の下流の端は誤りにならない"), RrCountEndIssues(EvsWorldCheck::Run(Doc, EvsWorldGen::BuildPlan(Doc)), TEXT("下流")), 0);
	}
	// 塗り分けがあっても、平地で始まる・平地で終わる川は誤り。
	{
		FEvsWorldDoc Doc = RrMakeDoc();
		RrSetMask(Doc, EEvsTerrainClass::Mountain);
		RrAddRiver(Doc, 14.0, { FVector2D(0.0, -800.0), FVector2D(0.0, 800.0) });
		const TArray<FEvsCheckIssue> Issues = EvsWorldCheck::Run(Doc, EvsWorldGen::BuildPlan(Doc));
		TestEqual(TEXT("塗り分けがあっても、平地の上で始まる川の上流の端は誤り"), RrCountEndIssues(Issues, TEXT("上流")), 1);
		TestEqual(TEXT("塗り分けがあっても、平地の上で終わる川の下流の端は誤り"), RrCountEndIssues(Issues, TEXT("下流")), 1);
	}
	// 塗り分けの無い世界（T1 と同じ）：両端が世界の内側なら、従来どおり上流・下流の両方が誤り。
	{
		FEvsWorldDoc Doc = RrMakeDoc();
		RrAddRiver(Doc, 14.0, InnerLine);
		const TArray<FEvsCheckIssue> Issues = EvsWorldCheck::Run(Doc, EvsWorldGen::BuildPlan(Doc));
		TestEqual(TEXT("塗り分けの無い世界では上流の端が従来どおり誤り"), RrCountEndIssues(Issues, TEXT("上流")), 1);
		TestEqual(TEXT("塗り分けの無い世界では下流の端が従来どおり誤り"), RrCountEndIssues(Issues, TEXT("下流")), 1);
	}
	// 世界の外から外へ出る川は、どちらの世界でも誤りにならない（従来どおり）。
	{
		FEvsWorldDoc Doc = RrMakeDoc();
		RrAddRiver(Doc, 14.0, { FVector2D(0.0, -2100.0), FVector2D(0.0, 2100.0) });
		const TArray<FEvsCheckIssue> Issues = EvsWorldCheck::Run(Doc, EvsWorldGen::BuildPlan(Doc));
		TestEqual(TEXT("世界の外から外へ出る川に端の誤りは出ない"), RrCountEndIssues(Issues, TEXT("端")), 0);
	}
	return true;
}

// (c) 干上がった川：川床は同じに掘り、水面の印（dry）が計画に付き、歩ける。JSON の読み書きで保たれ、false のときは書かない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsRiverDryTest, "Evs.Core.WorldGen.RiverDry", EvsRiverRuleTestFlags)
bool FEvsRiverDryTest::RunTest(const FString& Parameters)
{
	const TArray<FVector2D> Line = { FVector2D(-100.0, -2100.0), FVector2D(-100.0, 0.0), FVector2D(-100.0, 2100.0) };
	FEvsWorldDoc Wet = RrMakeDoc();
	RrAddRiver(Wet, 14.0, Line, false);
	FEvsWorldDoc Dry = RrMakeDoc();
	RrAddRiver(Dry, 14.0, Line, true);

	const FEvsGenPlan WetPlan = EvsWorldGen::BuildPlan(Wet);
	const FEvsGenPlan DryPlan = EvsWorldGen::BuildPlan(Dry);
	if (!TestEqual(TEXT("干上がった川も計画に川がある"), DryPlan.Rivers.Num(), 1) || !TestEqual(TEXT("普通の川も計画に川がある"), WetPlan.Rivers.Num(), 1))
	{
		return false;
	}
	TestTrue(TEXT("干上がった川の計画に dry の印が付く"), DryPlan.Rivers[0].bDry);
	TestFalse(TEXT("普通の川の計画に dry の印は付かない"), WetPlan.Rivers[0].bDry);
	TestTrue(TEXT("干上がった川にも川床（中心線と水面の高さ）がある"), DryPlan.Rivers[0].PointsM.Num() > 2 && DryPlan.Rivers[0].SurfaceM.Num() == DryPlan.Rivers[0].PointsM.Num());
	TestTrue(TEXT("川床の中心線は普通の川と同じ"), DryPlan.Rivers[0].PointsM == WetPlan.Rivers[0].PointsM && DryPlan.Rivers[0].SurfaceM == WetPlan.Rivers[0].SurfaceM);

	const FEvsTerrainSampler WetBase = Wet.MakeTerrainSampler();
	const FEvsTerrainSampler DryBase = Dry.MakeTerrainSampler();
	const FEvsGenTerrain WetTerrain(WetBase, WetPlan);
	const FEvsGenTerrain DryTerrain(DryBase, DryPlan);
	bool bSameBed = true;
	for (double Y = -1000.0; Y <= 1000.0; Y += 97.0)
	{
		bSameBed &= FMath::IsNearlyEqual(WetTerrain.HeightM(-100.0, Y), DryTerrain.HeightM(-100.0, Y), 1.0e-9);
		bSameBed &= FMath::IsNearlyEqual(WetTerrain.HeightM(-95.0, Y), DryTerrain.HeightM(-95.0, Y), 1.0e-9);
	}
	TestTrue(TEXT("干上がった川の川床（掘り下げた地形）は普通の川と同じ"), bSameBed);
	TestTrue(TEXT("川床は基本地形より低い"), DryTerrain.HeightM(-100.0, 0.0) < DryBase.BaseHeight(-100.0, 0.0) - 1.0);
	TestTrue(TEXT("干上がった川は計画の変更検出（ハッシュ）が普通の川と変わる"), EvsWorldGen::PlanHash(DryPlan) != EvsWorldGen::PlanHash(WetPlan));

	// 歩ける地面：普通の川の水面下は歩けないが、干上がった川床は歩ける。
	{
		FEvsWorldDoc Doc;
		FEvsTownDef Town;
		Town.Id = TEXT("T");
		Town.RadiusM = 30.0;
		Doc.Towns.Add(Town);
		FEvsGenPlan Plan;
		FEvsGenRiver River;
		River.RiverId = TEXT("R");
		River.WidthM = 10.0;
		River.PointsM = { FVector2D(0, -100), FVector2D(0, -50), FVector2D(0, 0), FVector2D(0, 50), FVector2D(0, 100) };
		Plan.Rivers.Add(River);
		const auto Flat = [](double, double) { return 0.0; };
		const FEvsWalkGrid WetGrid = EvsWalkGrid::BuildWalkGridWithHeight(Doc, Plan, Flat);
		TestFalse(TEXT("普通の川の水面下は歩けない"), WetGrid.IsWalkable(FVector2D(0, 20)));
		TestFalse(TEXT("橋が無ければ普通の川の向こうへ行けない"), WetGrid.Reachable(FVector2D(-30, 0), FVector2D(30, 0)));
		Plan.Rivers[0].bDry = true;
		const FEvsWalkGrid DryGrid = EvsWalkGrid::BuildWalkGridWithHeight(Doc, Plan, Flat);
		TestTrue(TEXT("干上がった川床は歩ける"), DryGrid.IsWalkable(FVector2D(0, 20)));
		TestTrue(TEXT("干上がった川は橋が無くても向こうへ行ける"), DryGrid.Reachable(FVector2D(-30, 0), FVector2D(30, 0)));
	}

	// JSON：dry の川は書いて読み戻せる。普通の川には "dry" を書かない（既存の世界のファイルを変えない）。
	{
		const FString Dir = FPaths::ProjectSavedDir() / TEXT("EvsTests") / TEXT("RiverDry");
		IFileManager::Get().DeleteDirectory(*Dir, false, true);
		TArray<FString> Errors;
		if (TestTrue(TEXT("干上がった川の世界を保存できる"), EvsWorldDocIO::Save(Dir, Dry, Errors)))
		{
			FString Text;
			FFileHelper::LoadFileToString(Text, *(Dir / TEXT("sketch.json")));
			TestTrue(TEXT("dry の川の sketch.json に \"dry\" が書かれる"), Text.Contains(TEXT("\"dry\": true")));
			FEvsWorldDoc Loaded;
			TestTrue(TEXT("読み戻せる"), EvsWorldDocIO::Load(Dir, Loaded, Errors));
			if (TestEqual(TEXT("川が読み戻せる"), Loaded.Sketch.Rivers.Num(), 1))
			{
				TestTrue(TEXT("dry が往復で保たれる"), Loaded.Sketch.Rivers[0].Dry);
			}
		}
		const FString WetDir = FPaths::ProjectSavedDir() / TEXT("EvsTests") / TEXT("RiverWet");
		IFileManager::Get().DeleteDirectory(*WetDir, false, true);
		if (TestTrue(TEXT("普通の川の世界を保存できる"), EvsWorldDocIO::Save(WetDir, Wet, Errors)))
		{
			FString Text;
			FFileHelper::LoadFileToString(Text, *(WetDir / TEXT("sketch.json")));
			TestTrue(TEXT("sketch.json は読める"), !Text.IsEmpty());
			TestFalse(TEXT("普通の川の sketch.json に \"dry\" は書かれない"), Text.Contains(TEXT("dry")));
			FEvsWorldDoc Loaded;
			TestTrue(TEXT("読み戻せる"), EvsWorldDocIO::Load(WetDir, Loaded, Errors));
			if (TestEqual(TEXT("川が読み戻せる"), Loaded.Sketch.Rivers.Num(), 1))
			{
				TestFalse(TEXT("dry の無い川は dry でない"), Loaded.Sketch.Rivers[0].Dry);
			}
		}
		for (const FString& Error : Errors)
		{
			AddError(Error);
		}
	}
	return true;
}

// (d) 町を横切る川：riverCrossings に入れた川は CHK-03 を出さず、自動の建物が岸（川幅の半分 + 4m）を避け、橋が架かる。入れていない川は従来どおり。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsRiverCrossingTest, "Evs.Core.WorldCheck.RiverCrossing", EvsRiverRuleTestFlags)
bool FEvsRiverCrossingTest::RunTest(const FString& Parameters)
{
	const double RiverWidthM = 20.0;
	const double RiverY = 40.0;	// 川の中心線は y = 40m。町（中心 (0, 0)・半径 100m）の中を、広場（半径 14m）を避けて東西に通る
	const TArray<FVector2D> Through = { FVector2D(-2100.0, RiverY), FVector2D(2100.0, RiverY) };	// 世界の外から外へ出る

	// 入れていない川：従来どおり町と川が近すぎる（CHK-03）。
	{
		FEvsWorldDoc Doc = RrMakeDoc();
		RrAddTown(Doc, 0.0, 0.0, 100.0);
		RrAddRiver(Doc, RiverWidthM, Through);
		const TArray<FEvsCheckIssue> Issues = EvsWorldCheck::Run(Doc, EvsWorldGen::BuildPlan(Doc));
		TestTrue(TEXT("riverCrossings に入れていない川は CHK-03 になる"), RrCountId(Issues, TEXT("CHK-03")) > 0);
	}

	// 入れた川でも、広場にかかる（町の中心を通る）なら CHK-03（施設が川床や橋に乗るのを防ぐ。DEC-314）。
	{
		FEvsWorldDoc Doc = RrMakeDoc();
		const FString TownId = RrAddTown(Doc, 0.0, 0.0, 100.0);
		const FString RiverId = RrAddRiver(Doc, RiverWidthM, { FVector2D(-2100.0, 0.0), FVector2D(2100.0, 0.0) });
		Doc.FindTown(TownId)->RiverCrossings.Add(RiverId);
		int32 PlazaIssues = 0;
		for (const FEvsCheckIssue& Issue : EvsWorldCheck::Run(Doc, EvsWorldGen::BuildPlan(Doc)))
		{
			PlazaIssues += Issue.CheckId == TEXT("CHK-03") && Issue.Message.Contains(TEXT("広場にかかります")) ? 1 : 0;
		}
		TestEqual(TEXT("町の中心を通る横切りの川は「広場にかかる」誤りになる"), PlazaIssues, 1);
	}

	// 入れた川。
	FEvsWorldDoc Doc = RrMakeDoc();
	const FString TownId = RrAddTown(Doc, 0.0, 0.0, 100.0);
	const FString RiverId = RrAddRiver(Doc, RiverWidthM, Through);
	Doc.FindTown(TownId)->RiverCrossings.Add(RiverId);
	// 家を増やす：11 軒だと広場の南側だけに収まり、川（広場の北 40m）の向こう岸まで建たない。
	Doc.FindTown(TownId)->BuildingQuota.Add(TEXT("House"), 40);
	const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
	const TArray<FEvsCheckIssue> Issues = EvsWorldCheck::Run(Doc, Plan);
	TestEqual(TEXT("riverCrossings に入れた川は CHK-03 を出さない"), RrCountId(Issues, TEXT("CHK-03")), 0);
	TestEqual(TEXT("自動の建物が川にかからない（CHK-05 が出ない）"), RrCountId(Issues, TEXT("CHK-05")), 0);
	if (RrCountId(Issues, TEXT("CHK-03")) + RrCountId(Issues, TEXT("CHK-05")) > 0)
	{
		AddError(FString::Printf(TEXT("実際の結果：%s"), *RrDescribe(Issues)));
	}

	// 自動の建物は、川の中心線（y = RiverY）から 川幅の半分 + 4m 以上離れ、川の片側におさまる。
	const double KeepoutM = RiverWidthM * 0.5 + EvsWorldGen::RiverCrossingKeepoutM;
	int32 AutoCount = 0;
	int32 NorthCount = 0;
	int32 SouthCount = 0;
	bool bAllClear = true;
	for (const FEvsGenBuilding& Building : Plan.Buildings)
	{
		if (!Building.bAuto)
		{
			continue;
		}
		++AutoCount;
		const double Yaw = FMath::DegreesToRadians(Building.WorldYawDeg);
		const FVector2D U(FMath::Cos(Yaw), FMath::Sin(Yaw));
		const FVector2D V(-U.Y, U.X);
		double MinY = TNumericLimits<double>::Max();
		double MaxY = TNumericLimits<double>::Lowest();
		for (int32 SX = -1; SX <= 1; SX += 2)
		{
			for (int32 SY = -1; SY <= 1; SY += 2)
			{
				const FVector2D Corner = Building.WorldPosM + U * (Building.SizeM.X * 0.5 * SX) + V * (Building.SizeM.Y * 0.5 * SY);
				MinY = FMath::Min(MinY, Corner.Y);
				MaxY = FMath::Max(MaxY, Corner.Y);
			}
		}
		const bool bNorth = MinY >= RiverY + KeepoutM - 0.05;
		const bool bSouth = MaxY <= RiverY - KeepoutM + 0.05;
		bAllClear &= bNorth || bSouth;
		NorthCount += bNorth ? 1 : 0;
		SouthCount += bSouth ? 1 : 0;
	}
	TestTrue(TEXT("自動の建物が置かれている"), AutoCount > 0);
	TestTrue(TEXT("すべての自動の建物が、川の中心線から（川幅の半分 + 4m）以上離れている"), bAllClear);
	TestTrue(TEXT("町が川の両岸に分かれて建つ"), NorthCount > 0 && SouthCount > 0);

	// 橋：町の中心にいちばん近い川の点（0, RiverY）に、川と直交する橋が 1 本。街道の橋の一覧（roads.json）には入らない。
	int32 TownBridges = 0;
	for (const FEvsGenBridge& Bridge : Plan.Bridges)
	{
		if (!Bridge.bTownStreet)
		{
			continue;
		}
		++TownBridges;
		TestEqual(TEXT("町の橋の川"), Bridge.RiverId, RiverId);
		TestEqual(TEXT("町の橋の名前は「町ID/川ID」"), Bridge.Id, TownId + TEXT("/") + RiverId);
		const FVector2D Dir = (Bridge.EndM - Bridge.StartM).GetSafeNormal();
		TestTrue(TEXT("橋は川と直交する（川は東西、橋は南北）"), FMath::Abs(Dir.Y) > 0.99);
		TestTrue(TEXT("橋は川を渡りきる（長さが川幅 + 橋台）"), Bridge.LengthM >= RiverWidthM + 2.0 * EvsWorldGen::BridgeAbutmentM - 1.0e-6);
		TestTrue(TEXT("橋は町の中心にいちばん近い川の点にある"), FVector2D::Distance((Bridge.StartM + Bridge.EndM) * 0.5, FVector2D(0.0, RiverY)) < 6.0);
	}
	TestEqual(TEXT("町の橋が 1 本"), TownBridges, 1);
	TestEqual(TEXT("橋の検査（CHK-08）に誤りが出ない"), RrCountId(Issues, TEXT("CHK-08")), 0);

	// JSON：riverCrossings は書いて読み戻せる。空なら書かない。
	{
		const FString Dir = FPaths::ProjectSavedDir() / TEXT("EvsTests") / TEXT("RiverCrossing");
		IFileManager::Get().DeleteDirectory(*Dir, false, true);
		TArray<FString> Errors;
		if (TestTrue(TEXT("保存できる"), EvsWorldDocIO::Save(Dir, Doc, Errors)))
		{
			FString Text;
			FFileHelper::LoadFileToString(Text, *(Dir / TEXT("towns") / (TownId + TEXT(".json"))));
			TestTrue(TEXT("町のファイルに riverCrossings が書かれる"), Text.Contains(TEXT("riverCrossings")) && Text.Contains(RiverId));
			FEvsWorldDoc Loaded;
			TestTrue(TEXT("読み戻せる"), EvsWorldDocIO::Load(Dir, Loaded, Errors));
			const FEvsTownDef* Town = Loaded.FindTown(TownId);
			if (TestNotNull(TEXT("町が読み戻せる"), Town))
			{
				TestTrue(TEXT("riverCrossings が往復で保たれる"), Town->RiverCrossings == TArray<FString>({ RiverId }));
			}
		}
		FEvsWorldDoc Plain = Doc;
		Plain.FindTown(TownId)->RiverCrossings.Reset();
		const FString PlainDir = FPaths::ProjectSavedDir() / TEXT("EvsTests") / TEXT("RiverCrossingPlain");
		IFileManager::Get().DeleteDirectory(*PlainDir, false, true);
		if (TestTrue(TEXT("riverCrossings の無い世界を保存できる"), EvsWorldDocIO::Save(PlainDir, Plain, Errors)))
		{
			FString Text;
			FFileHelper::LoadFileToString(Text, *(PlainDir / TEXT("towns") / (TownId + TEXT(".json"))));
			TestTrue(TEXT("町のファイルは読める"), !Text.IsEmpty());
			TestFalse(TEXT("空の riverCrossings は書かない"), Text.Contains(TEXT("riverCrossings")));
		}
		for (const FString& Error : Errors)
		{
			AddError(Error);
		}
	}
	return true;
}

#endif
