// PCG で置いた植生（EvsPcgVegetation）が世界の決まり（G9 の立たない条件と森の濃さ）を守るかと、植生の干渉の規則（CHK-11）の試験。
// もとは前の決まり（G9 のマス目の抽選）の試験で、置き場所を PCG に任せた（利用者の決定 2026-12-08）ので、同じ確かめを PCG の結果にかける。
// エディターのワールドで PCG を動かす。ファイルとレベルには触れない。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EvsPcgVegetation.h"
#include "EvsWorldDoc.h"
#include "EvsWorldGen.h"
#include "EvsVegetation.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsVegTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	// PCG で世界全体を作る。作れなければ誤りを試験へ出して空を返す。
	FEvsVegetation EvsVegPcgBuild(FAutomationTestBase& Test, UWorld* World, const FEvsWorldDoc& Doc, const FEvsGenPlan& Plan, const FEvsGenTerrain& Terrain)
	{
		FEvsVegetation Out;
		FString Error;
		if (!EvsPcgVegetation::GenerateWorld(World, MakeShared<EvsVegetation::FRules>(Doc, Plan, Terrain), Doc.World.Seed, Out, Error))
		{
			Test.AddError(FString::Printf(TEXT("PCG で植生を作れません：%s"), *Error));
		}
		return Out;
	}

	bool EvsVegSameInstance(const FEvsVegInstance& A, const FEvsVegInstance& B)
	{
		return A.PosM == B.PosM && A.YawDeg == B.YawDeg && A.Scale == B.Scale && A.Kind == B.Kind;
	}

	bool EvsVegSameTiles(const FEvsVegetation& A, const FEvsVegetation& B)
	{
		if (A.Tiles.Num() != B.Tiles.Num() || A.TreeCount != B.TreeCount || A.ShrubCount != B.ShrubCount || A.PropCount != B.PropCount)
		{
			return false;
		}
		for (const TPair<FIntPoint, TArray<FEvsVegInstance>>& Pair : A.Tiles)
		{
			const TArray<FEvsVegInstance>* Other = B.Tiles.Find(Pair.Key);
			if (Other == nullptr || Other->Num() != Pair.Value.Num())
			{
				return false;
			}
			for (int32 Index = 0; Index < Pair.Value.Num(); ++Index)
			{
				if (!EvsVegSameInstance(Pair.Value[Index], (*Other)[Index]))
				{
					return false;
				}
			}
		}
		return true;
	}

	void EvsVegCollect(const FEvsVegetation& Veg, uint8 Kind, TArray<FEvsVegInstance>& Out)
	{
		for (const TPair<FIntPoint, TArray<FEvsVegInstance>>& Pair : Veg.Tiles)
		{
			for (const FEvsVegInstance& Instance : Pair.Value)
			{
				if (Instance.Kind == Kind)
				{
					Out.Add(Instance);
				}
			}
		}
	}

	double EvsVegDistToSegment(const FVector2D& P, const FVector2D& A, const FVector2D& B)
	{
		const FVector2D AB = B - A;
		const double Len2 = AB.SizeSquared();
		const double T = Len2 > 1e-12 ? FMath::Clamp(FVector2D::DotProduct(P - A, AB) / Len2, 0.0, 1.0) : 0.0;
		return FVector2D::Distance(P, A + AB * T);
	}

	// 回した長方形（正面の向きに奥行、直角に幅）までの距離。中なら 0。
	double EvsVegDistToBuilding(const FVector2D& P, const FEvsGenBuilding& Building)
	{
		const double Rad = FMath::DegreesToRadians(Building.WorldYawDeg);
		const FVector2D Axis(FMath::Cos(Rad), FMath::Sin(Rad));
		const FVector2D Perp(-Axis.Y, Axis.X);
		const FVector2D D = P - Building.WorldPosM;
		const double U = FMath::Max(0.0, FMath::Abs(FVector2D::DotProduct(D, Axis)) - Building.SizeM.X * 0.5);
		const double V = FMath::Max(0.0, FMath::Abs(FVector2D::DotProduct(D, Perp)) - Building.SizeM.Y * 0.5);
		return FMath::Sqrt(U * U + V * V);
	}

	FEvsWorldDoc EvsVegMakeDoc()
	{
		FEvsWorldDoc Doc;
		Doc.World.WorldId = TEXT("VEGTEST");
		Doc.World.Name = TEXT("植生の試験");
		Doc.World.Seed = 7777;
		Doc.World.SizeM = 2048;
		Doc.World.NextSerial = 1;

		FEvsTownDef TownA;
		TownA.Id = EvsWorldDocOps::IssueId(Doc, TEXT("TWN"));
		TownA.Name = TownA.Id;
		TownA.Center = FVector2D(0.0, 0.0);
		TownA.RadiusM = 80.0;
		TownA.BuildingQuota.Add(TEXT("House"), 6);
		Doc.Towns.Add(TownA);
		FEvsTownDef TownB;
		TownB.Id = EvsWorldDocOps::IssueId(Doc, TEXT("TWN"));
		TownB.Name = TownB.Id;
		TownB.Center = FVector2D(0.0, 700.0);
		TownB.RadiusM = 60.0;
		Doc.Towns.Add(TownB);

		FEvsConnectionDef Connection;
		Connection.Id = EvsWorldDocOps::IssueId(Doc, TEXT("CON"));
		Connection.FromTown = TownA.Id;
		Connection.ToTown = TownB.Id;
		Connection.WidthM = 6.0;
		Doc.Roads.Connections.Add(Connection);

		// 川：町 A と町 B の間を東西に流れる（街道は橋で渡る）。
		FEvsRiverDef River;
		River.Id = EvsWorldDocOps::IssueId(Doc, TEXT("RIV"));
		River.Name = River.Id;
		River.WidthM = 20.0;
		River.DepthM = 3.0;
		River.Points = { FVector2D(-1000.0, 350.0), FVector2D(1000.0, 350.0) };
		Doc.Sketch.Rivers.Add(River);

		// 高い山（頂上は 500m を超える）。
		FEvsMountainDef Mountain;
		Mountain.Id = EvsWorldDocOps::IssueId(Doc, TEXT("MTN"));
		Mountain.Center = FVector2D(500.0, 500.0);
		Mountain.RadiusM = FVector2D(300.0, 300.0);
		Mountain.PeakHeightM = 900.0;
		Doc.Sketch.Mountains.Add(Mountain);

		// 森 1：ほかの物から遠い所（密度の比べ用）。
		FEvsForestDef Forest;
		Forest.Id = EvsWorldDocOps::IssueId(Doc, TEXT("FOR"));
		Forest.Name = Forest.Id;
		Forest.Center = FVector2D(-500.0, -500.0);
		Forest.RadiusM = FVector2D(200.0, 200.0);
		Forest.Density = 0.6;
		Doc.Sketch.Forests.Add(Forest);
		// 森 2：町 A・街道・保護範囲・後で足す建物のまわりを濃い森で覆う。
		FEvsForestDef Dense;
		Dense.Id = EvsWorldDocOps::IssueId(Doc, TEXT("FOR"));
		Dense.Name = Dense.Id;
		Dense.Center = FVector2D(100.0, -100.0);
		Dense.RadiusM = FVector2D(450.0, 450.0);
		Dense.Density = 0.9;
		Doc.Sketch.Forests.Add(Dense);

		// 植生を禁じる保護範囲（濃い森の中）。
		FEvsProtectArea Area;
		Area.Id = EvsWorldDocOps::IssueId(Doc, TEXT("PRT"));
		Area.Name = Area.Id;
		Area.Polygon = { FVector2D(200.0, -200.0), FVector2D(280.0, -200.0), FVector2D(280.0, -120.0), FVector2D(200.0, -120.0) };
		Area.NoVegetation = true;
		Doc.Protect.Areas.Add(Area);
		return Doc;
	}

	bool EvsVegInProtect(const FVector2D& P)
	{
		return P.X >= 200.0 && P.X <= 280.0 && P.Y >= -200.0 && P.Y <= -120.0;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsVegetationBasicTest, "Evs.Editor.PcgVegetation.Basic", EvsVegTestFlags)
bool FEvsVegetationBasicTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper Wrapper;
	if (!TestTrue(TEXT("エディターのワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Editor)))
	{
		return false;
	}
	UWorld* World = Wrapper.GetTestWorld();
	const FEvsWorldDoc Doc = EvsVegMakeDoc();
	FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
	// 町の外に手で置いた建物（濃い森の中）を足す。建物の周り 3m に植生が立たないことを確かめるため。
	FEvsGenBuilding Outside;
	Outside.Id = TEXT("VEGTEST/OUTSIDE");
	Outside.TownId = TEXT("");
	Outside.bAuto = false;
	Outside.WorldPosM = FVector2D(150.0, -250.0);
	Outside.WorldYawDeg = 30.0;
	Outside.SizeM = FVector(12.0, 8.0, 4.0);	// （奥行, 幅, 高さ）
	Plan.Buildings.Add(Outside);

	TestTrue(TEXT("試験の前提：街道がある"), Plan.Highways.Num() > 0);
	TestTrue(TEXT("試験の前提：川がある"), Plan.Rivers.Num() > 0);
	TestTrue(TEXT("試験の前提：建物がある"), Plan.Buildings.Num() > 1);

	const FEvsGenTerrain Terrain(Doc.MakeTerrainSampler(), Plan);
	TestTrue(TEXT("試験の前提：山の頂上は 500m 以上"), Terrain.HeightM(500.0, 500.0) >= EvsVegetation::MaxHeightM);

	const FEvsVegetation Veg = EvsVegPcgBuild(*this, World, Doc, Plan, Terrain);
	TestTrue(TEXT("木が立つ"), Veg.TreeCount > 0);
	TestTrue(TEXT("低木が立つ"), Veg.ShrubCount > 0);
	TestTrue(TEXT("小物（岩・倒木・下草）が立つ"), Veg.PropCount > 0);

	// 同じ入力からは同じ結果。
	TestTrue(TEXT("2 回作った結果が一致する"), EvsVegSameTiles(Veg, EvsVegPcgBuild(*this, World, Doc, Plan, Terrain)));

	// 世界全体は、全タイルを 1 つずつ作ったものの合併と同じ（タイルだけを作り直しても周りと食い違わない）。
	{
		FEvsVegetation Union;
		bool bInTile = true;
		const TSharedRef<const EvsVegetation::FRules> Rules = MakeShared<EvsVegetation::FRules>(Doc, Plan, Terrain);
		const int32 Half = FMath::FloorToInt32(Doc.World.SizeM * 0.5 / EvsVegetation::TileM);
		for (int32 TX = -Half; TX <= Half; ++TX)
		{
			for (int32 TY = -Half; TY <= Half; ++TY)
			{
				TArray<FEvsVegInstance> Local;
				FString Error;
				EvsPcgVegetation::GenerateTile(World, Rules, Doc.World.Seed, FIntPoint(TX, TY), Local, Error);
				for (const FEvsVegInstance& Instance : Local)
				{
					bInTile &= FMath::FloorToInt32(Instance.PosM.X / EvsVegetation::TileM) == TX && FMath::FloorToInt32(Instance.PosM.Y / EvsVegetation::TileM) == TY;
					(Instance.Kind == EvsVegetation::KindTree ? Union.TreeCount : Instance.Kind == EvsVegetation::KindShrub ? Union.ShrubCount : Union.PropCount) += 1;
				}
				if (Local.Num() > 0)
				{
					Union.Tiles.Add(FIntPoint(TX, TY), MoveTemp(Local));
				}
			}
		}
		TestTrue(TEXT("タイルごとの植生は、そのタイルの中にある"), bInTile);
		TestTrue(TEXT("世界全体 == 全タイルの合併"), EvsVegSameTiles(Veg, Union));
	}

	TArray<FEvsVegInstance> Trees;
	TArray<FEvsVegInstance> Shrubs;
	EvsVegCollect(Veg, 0, Trees);
	EvsVegCollect(Veg, 1, Shrubs);
	TestEqual(TEXT("木の数の合計"), Trees.Num(), Veg.TreeCount);
	TestEqual(TEXT("低木の数の合計"), Shrubs.Num(), Veg.ShrubCount);

	// 大きさの範囲。
	{
		bool bTreeScale = true;
		bool bShrubScale = true;
		for (const FEvsVegInstance& Tree : Trees)
		{
			bTreeScale &= Tree.Scale >= 0.8 && Tree.Scale <= 1.3;
		}
		for (const FEvsVegInstance& Shrub : Shrubs)
		{
			bShrubScale &= Shrub.Scale >= 0.7 && Shrub.Scale <= 1.2;
		}
		TestTrue(TEXT("木の大きさは 0.8〜1.3 倍"), bTreeScale);
		TestTrue(TEXT("低木の大きさは 0.7〜1.2 倍"), bShrubScale);
	}

	// 森の内側が、外側よりずっと濃い（内側 ≒ density × S(1 − d)、外側 ≒ 0.03）。
	{
		int32 Inside = 0;
		int32 Outside2 = 0;
		for (const FEvsVegInstance& Tree : Trees)
		{
			// 森 1 の中心から 100m（d < 0.5）の円。
			if (FVector2D::Distance(Tree.PosM, FVector2D(-500.0, -500.0)) < 100.0)
			{
				++Inside;
			}
			// ほかの物から遠い、森の外の長方形（200m × 200m）。
			if (Tree.PosM.X >= -800.0 && Tree.PosM.X <= -600.0 && Tree.PosM.Y >= 500.0 && Tree.PosM.Y <= 700.0)
			{
				++Outside2;
			}
		}
		const double InsideDensity = Inside / (UE_DOUBLE_PI * 100.0 * 100.0);
		const double OutsideDensity = Outside2 / (200.0 * 200.0);
		TestTrue(FString::Printf(TEXT("森の内側（%d 本）は外側（%d 本）よりずっと濃い"), Inside, Outside2), InsideDensity > 8.0 * OutsideDensity);
		// 内側の期待値：6m 升目の数 × 平均確率（0.4〜0.6 の間のはず）。
		const double Cells = UE_DOUBLE_PI * 100.0 * 100.0 / (EvsVegetation::TreeCellM * EvsVegetation::TreeCellM);
		TestTrue(FString::Printf(TEXT("森の内側の確率が 0.3〜0.65 の間（%.2f）"), Inside / Cells), Inside / Cells > 0.3 && Inside / Cells < 0.65);
		// 外側の期待値 0.03（升目 1111 個）。
		const double OutsideCells = 200.0 * 200.0 / (EvsVegetation::TreeCellM * EvsVegetation::TreeCellM);
		TestTrue(FString::Printf(TEXT("森の外側の確率が 0.01〜0.06 の間（%.3f）"), Outside2 / OutsideCells), Outside2 / OutsideCells > 0.01 && Outside2 / OutsideCells < 0.06);
	}

	// 立たない条件。
	{
		int32 BadTown = 0;
		int32 BadHighway = 0;
		int32 BadRiver = 0;
		int32 BadBuilding = 0;
		int32 BadProtect = 0;
		int32 BadHeight = 0;
		int32 BadWorld = 0;
		const double Half = Doc.World.SizeM * 0.5;
		const auto Check = [&](const FEvsVegInstance& Instance)
		{
			const FVector2D& P = Instance.PosM;
			for (const FEvsTownDef& Town : Doc.Towns)
			{
				BadTown += FVector2D::Distance(P, Town.Center) <= Town.RadiusM + 10.0 ? 1 : 0;
			}
			for (const FEvsGenStrip& Highway : Plan.Highways)
			{
				for (int32 I = 0; I + 1 < Highway.PointsM.Num(); ++I)
				{
					BadHighway += EvsVegDistToSegment(P, Highway.PointsM[I], Highway.PointsM[I + 1]) <= Highway.WidthM * 0.5 + 4.0 ? 1 : 0;
				}
			}
			for (const FEvsGenRiver& River : Plan.Rivers)
			{
				for (int32 I = 0; I + 1 < River.PointsM.Num(); ++I)
				{
					BadRiver += EvsVegDistToSegment(P, River.PointsM[I], River.PointsM[I + 1]) <= River.WidthM * 0.5 + 2.0 ? 1 : 0;
				}
			}
			for (const FEvsGenBuilding& Building : Plan.Buildings)
			{
				BadBuilding += EvsVegDistToBuilding(P, Building) <= 3.0 ? 1 : 0;
			}
			BadProtect += EvsVegInProtect(P) ? 1 : 0;
			const double H = Terrain.HeightM(P.X, P.Y);
			BadHeight += (H >= EvsVegetation::MaxHeightM || H < Doc.Terrain.SeaLevelM) ? 1 : 0;
			BadWorld += (FMath::Abs(P.X) > Half || FMath::Abs(P.Y) > Half) ? 1 : 0;
		};
		for (const FEvsVegInstance& Tree : Trees)
		{
			Check(Tree);
		}
		for (const FEvsVegInstance& Shrub : Shrubs)
		{
			Check(Shrub);
		}
		for (uint8 Kind = EvsVegetation::KindRock; Kind < EvsVegetation::KindCount; ++Kind)
		{
			TArray<FEvsVegInstance> Props;
			EvsVegCollect(Veg, Kind, Props);
			for (const FEvsVegInstance& Prop : Props)
			{
				Check(Prop);
			}
		}
		TestEqual(TEXT("町の半径 + 10m 以内に立たない"), BadTown, 0);
		TestEqual(TEXT("街道の中心線から 幅/2 + 4m 以内に立たない"), BadHighway, 0);
		TestEqual(TEXT("川の中心線から 幅/2 + 2m 以内に立たない"), BadRiver, 0);
		TestEqual(TEXT("建物の底面から 3m 以内に立たない"), BadBuilding, 0);
		TestEqual(TEXT("noVegetation の保護範囲に立たない"), BadProtect, 0);
		TestEqual(TEXT("高さ 500m 以上・海に立たない"), BadHeight, 0);
		TestEqual(TEXT("世界の外に立たない"), BadWorld, 0);
	}

	// CHK-11：生成した結果には違反が無い。悪い 1 本を足すと見つかる。
	{
		TestEqual(TEXT("PCG の結果に違反は無い"), EvsVegetation::FindViolations(Doc, Plan, Terrain, Veg).Num(), 0);
		TestEqual(TEXT("Terrain を渡さない版も同じ"), EvsVegetation::FindViolations(Doc, Plan, Veg).Num(), 0);

		const auto Inject = [&](const FVector2D& P, uint8 Kind)
		{
			FEvsVegetation Bad = Veg;
			FEvsVegInstance Instance;
			Instance.PosM = P;
			Instance.Kind = Kind;
			Bad.Tiles.FindOrAdd(FIntPoint(FMath::FloorToInt32(P.X / EvsVegetation::TileM), FMath::FloorToInt32(P.Y / EvsVegetation::TileM))).Add(Instance);
			return EvsVegetation::FindViolations(Doc, Plan, Terrain, Bad);
		};
		TestEqual(TEXT("町の中の木を見つける"), Inject(Doc.Towns[0].Center + FVector2D(5.0, 5.0), 0).Num(), 1);
		TestEqual(TEXT("保護範囲の中の低木を見つける"), Inject(FVector2D(240.0, -160.0), 1).Num(), 1);
		TestEqual(TEXT("建物のすぐ脇の木を見つける"), Inject(Outside.WorldPosM + FVector2D(1.0, 1.0), 0).Num(), 1);
		TestEqual(TEXT("川の中の木を見つける"), Inject(FVector2D(-400.0, 350.0), 0).Num(), 1);
		TestEqual(TEXT("山の頂上（500m 以上）の木を見つける"), Inject(FVector2D(500.0, 500.0), 0).Num(), 1);
		const FEvsGenStrip& Highway = Plan.Highways[0];
		TestEqual(TEXT("街道の上の木を見つける"), Inject(Highway.PointsM[Highway.PointsM.Num() / 2], 0).Num(), 1);

		// 件数が多いときは MaxReports までと「ほか N 件」の 1 行。
		FEvsVegetation Many = Veg;
		for (int32 Index = 0; Index < 5; ++Index)
		{
			FEvsVegInstance Instance;
			Instance.PosM = Doc.Towns[0].Center + FVector2D(1.0 + Index, 1.0);
			Many.Tiles.FindOrAdd(FIntPoint(0, 0)).Add(Instance);
		}
		const TArray<FString> Reports = EvsVegetation::FindViolations(Doc, Plan, Terrain, Many, 2);
		TestEqual(TEXT("MaxReports を超える分は 1 行にまとめる"), Reports.Num(), 3);
	}

	// 海：水面より低い所には立たない（水面を平地の高さ 20m にして、半分ほどが海になる）。
	{
		FEvsWorldDoc Sea = Doc;
		Sea.Terrain.SeaLevelM = 20.0;
		const FEvsGenPlan SeaPlan = EvsWorldGen::BuildPlan(Sea);
		const FEvsGenTerrain SeaTerrain(Sea.MakeTerrainSampler(), SeaPlan);
		const FEvsVegetation SeaVeg = EvsVegPcgBuild(*this, World, Sea, SeaPlan, SeaTerrain);
		TestTrue(TEXT("海があると植生が減る"), SeaVeg.TotalCount() < Veg.TotalCount());
		TestTrue(TEXT("海があっても植生は残る"), SeaVeg.TotalCount() > 0);
		int32 InSea = 0;
		for (const TPair<FIntPoint, TArray<FEvsVegInstance>>& Pair : SeaVeg.Tiles)
		{
			for (const FEvsVegInstance& Instance : Pair.Value)
			{
				InSea += SeaTerrain.HeightM(Instance.PosM.X, Instance.PosM.Y) < 20.0 ? 1 : 0;
			}
		}
		TestEqual(TEXT("水面より低い所に立たない"), InSea, 0);
		TestEqual(TEXT("海の世界でも違反は無い"), EvsVegetation::FindViolations(Sea, SeaPlan, SeaTerrain, SeaVeg).Num(), 0);
	}

	Wrapper.DestroyTestWorld(true);
	return true;
}

// 地図画像から作った世界（森の楕円が無い）：分類が Forest の所が森、Sea・Lake には立たない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsVegetationMaskTest, "Evs.Editor.PcgVegetation.Mask", EvsVegTestFlags)
bool FEvsVegetationMaskTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper Wrapper;
	if (!TestTrue(TEXT("エディターのワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Editor)))
	{
		return false;
	}
	UWorld* World = Wrapper.GetTestWorld();
	using C = EEvsTerrainClass;
	const int32 Size = 64;	// 1024m の世界で 1 画素 16m
	TSharedPtr<FEvsTerrainMask> Mask = MakeShared<FEvsTerrainMask>();
	Mask->Init(Size, Size, C::Plain);
	for (int32 Y = 0; Y < Size; ++Y)
	{
		for (int32 X = 0; X < Size; ++X)
		{
			if (X < 8)
			{
				Mask->Set(X, Y, C::Sea);
			}
			else if (Y < 8 && X >= 24 && X < 40)
			{
				Mask->Set(X, Y, C::Lake);
			}
			else if (X >= 44 && Y >= 16 && Y < 40)
			{
				Mask->Set(X, Y, C::Forest);
			}
		}
	}
	FEvsWorldDoc Doc;
	Doc.World.WorldId = TEXT("VEGMASK");
	Doc.World.Seed = 99;
	Doc.World.SizeM = 1024;
	Doc.World.NextSerial = 1;
	Doc.Terrain.TerrainMask = TEXT("terrain_mask.evsmask");
	Doc.TerrainMaskData = Mask;

	const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
	const FEvsGenTerrain Terrain(Doc.MakeTerrainSampler(), Plan);
	const FEvsVegetation Veg = EvsVegPcgBuild(*this, World, Doc, Plan, Terrain);
	TestTrue(TEXT("植生が立つ"), Veg.TotalCount() > 0);
	TestTrue(TEXT("2 回作った結果が一致する"), EvsVegSameTiles(Veg, EvsVegPcgBuild(*this, World, Doc, Plan, Terrain)));

	const double Cell = Doc.World.SizeM / static_cast<double>(Size);
	const auto ClassAt = [&](const FVector2D& P)
	{
		return Mask->Get(FMath::FloorToInt32((P.Y + Doc.World.SizeM * 0.5) / Cell), FMath::FloorToInt32((Doc.World.SizeM * 0.5 - P.X) / Cell));
	};
	TArray<FEvsVegInstance> Trees;
	EvsVegCollect(Veg, 0, Trees);
	int32 InWater = 0;
	int32 InForest = 0;
	int32 InPlain = 0;
	for (const FEvsVegInstance& Tree : Trees)
	{
		const C Class = ClassAt(Tree.PosM);
		InWater += (Class == C::Sea || Class == C::Lake) ? 1 : 0;
		InForest += Class == C::Forest ? 1 : 0;
		InPlain += Class == C::Plain ? 1 : 0;
	}
	TestEqual(TEXT("海・湖の分類の上に立たない"), InWater, 0);
	// 面積あたりの数：森の画素は 20 × 24 個、平地の画素は（海・湖・森を除いて）残りのほとんど。
	int32 PlainPixels = 0;
	int32 ForestPixels = 0;
	for (int32 Y = 0; Y < Size; ++Y)
	{
		for (int32 X = 0; X < Size; ++X)
		{
			PlainPixels += Mask->Get(X, Y) == C::Plain ? 1 : 0;
			ForestPixels += Mask->Get(X, Y) == C::Forest ? 1 : 0;
		}
	}
	const double ForestDensity = static_cast<double>(InForest) / ForestPixels;
	const double PlainDensity = static_cast<double>(InPlain) / PlainPixels;
	TestTrue(FString::Printf(TEXT("分類が Forest の所は、平地よりずっと濃い（森 %.2f / 平地 %.3f 本/画素）"), ForestDensity, PlainDensity), ForestDensity > 5.0 * PlainDensity);
	TestEqual(TEXT("違反は無い"), EvsVegetation::FindViolations(Doc, Plan, Terrain, Veg).Num(), 0);
	Wrapper.DestroyTestWorld(true);
	return true;
}

#endif
