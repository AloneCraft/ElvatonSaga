// 歩行格子（G8）の試験。小さな世界をコードで作り、外から見える振る舞いだけを確かめる。
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "EvsWorldCheck.h"
#include "EvsWorldEdit.h"
#include "EvsWorldDoc.h"
#include "EvsWorldGen.h"
#include "EvsWalkGrid.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsWalkGridTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	// 町 "T"（中心 (0,0)、半径 30m）が 1 つだけの世界。歩行格子の範囲は半径 90m の円になる。
	FEvsWorldDoc EvsWalkMakeDoc()
	{
		FEvsWorldDoc Doc;
		FEvsTownDef Town;
		Town.Id = TEXT("T");
		Town.Center = FVector2D::ZeroVector;
		Town.RadiusM = 30.0;
		Doc.Towns.Add(Town);
		return Doc;
	}

	void EvsWalkAddBuilding(FEvsGenPlan& Plan, const TCHAR* Id, double X, double Y, double YawDeg, double Depth, double Width)
	{
		FEvsGenBuilding Building;
		Building.Id = Id;
		Building.TownId = TEXT("T");
		Building.WorldPosM = FVector2D(X, Y);
		Building.WorldYawDeg = YawDeg;
		Building.SizeM = FVector(Depth, Width, 5.0);
		Plan.Buildings.Add(Building);
	}

	double EvsWalkFlat(double, double)
	{
		return 0.0;
	}

	FEvsWalkGrid EvsWalkBuild(const FEvsWorldDoc& Doc, const FEvsGenPlan& Plan, TFunctionRef<double(double, double)> Height)
	{
		return EvsWalkGrid::BuildWalkGridWithHeight(Doc, Plan, Height);
	}

	// x 方向に伸びる 2 つの壁（x が -5〜5、y 方向に 100m）の間に、y が E0〜E1 の隙間がある世界。歩行格子の範囲より長いので、隙間以外は通れない。
	FEvsGenPlan EvsWalkGapPlan(double E0, double E1)
	{
		FEvsGenPlan Plan;
		EvsWalkAddBuilding(Plan, TEXT("A"), 0.0, E0 - 50.0, 0.0, 10.0, 100.0);
		EvsWalkAddBuilding(Plan, TEXT("B"), 0.0, E1 + 50.0, 0.0, 10.0, 100.0);
		return Plan;
	}

	FEvsGenRiver EvsWalkMakeRiver()
	{
		FEvsGenRiver River;
		River.RiverId = TEXT("R");
		River.WidthM = 10.0;
		River.PointsM = { FVector2D(0, -100), FVector2D(0, -50), FVector2D(0, 0), FVector2D(0, 50), FVector2D(0, 100) };
		return River;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWalkGridBasicTest, "Evs.Core.WalkGrid.Basic", EvsWalkGridTestFlags)
bool FEvsWalkGridBasicTest::RunTest(const FString& Parameters)
{
	const FEvsWorldDoc Doc = EvsWalkMakeDoc();

	// 平らな地面：歩ける。範囲の外は歩けない。
	{
		const FEvsWalkGrid Grid = EvsWalkBuild(Doc, FEvsGenPlan(), EvsWalkFlat);
		TestTrue(TEXT("平らな地面は歩ける"), Grid.IsWalkable(FVector2D(0, 0)) && Grid.IsWalkable(FVector2D(20, 20)));
		TestTrue(TEXT("平らな地面の 2 点は行き来できる"), Grid.Reachable(FVector2D(-30, -30), FVector2D(30, 30)));
		TestFalse(TEXT("町の半径 + 60m より外は歩行格子の範囲外で歩けない"), Grid.IsWalkable(FVector2D(200, 0)));
		TestFalse(TEXT("範囲外の点には行けない"), Grid.Reachable(FVector2D(0, 0), FVector2D(200, 0)));
		TestTrue(TEXT("範囲内に板が作られ、歩ける升目がある"), Grid.WalkableCellCount > 0 && Grid.WalkableCellCount <= Grid.CoveredCellCount);
	}

	// 急な壁：勾配 100% の帯が行く手を完全にふさぐ。緩い坂（40%）は歩ける。
	{
		const FEvsWalkGrid Wall = EvsWalkBuild(Doc, FEvsGenPlan(), [](double X, double) { return X < 10.0 ? 0.0 : (X < 15.0 ? (X - 10.0) : 5.0); });
		TestFalse(TEXT("勾配が 58% を超える升目は歩けない"), Wall.IsWalkable(FVector2D(12.5, 0)));
		TestFalse(TEXT("急な壁の向こうへは行けない"), Wall.Reachable(FVector2D(0, 0), FVector2D(30, 0)));
		TestTrue(TEXT("壁の手前どうしは行き来できる"), Wall.Reachable(FVector2D(-30, 0), FVector2D(0, 0)));
		const FEvsWalkGrid Slope = EvsWalkBuild(Doc, FEvsGenPlan(), [](double X, double) { return 0.4 * X; });
		TestTrue(TEXT("勾配 40% の坂は歩ける"), Slope.IsWalkable(FVector2D(12.5, 0)));
		TestTrue(TEXT("勾配 40% の坂の向こうへ行ける"), Slope.Reachable(FVector2D(0, 0), FVector2D(30, 0)));
	}

	// 建物の隙間：2 つの壁の隙間を、y = 0.5 の線で東西に渡れるか。
	{
		const FVector2D West(-30, 0.5);
		const FVector2D East(30, 0.5);
		const FEvsWalkGrid Narrow = EvsWalkBuild(Doc, EvsWalkGapPlan(-0.75, 0.75), EvsWalkFlat);
		TestFalse(TEXT("1.5m の隙間は通れない"), Narrow.Reachable(West, East));
		const FEvsWalkGrid Two = EvsWalkBuild(Doc, EvsWalkGapPlan(-1.0, 1.0), EvsWalkFlat);
		TestFalse(TEXT("2m の隙間（升目に合う置き方）は、縮めると消えるので通れない"), Two.Reachable(West, East));
		const FEvsWalkGrid Wide = EvsWalkBuild(Doc, EvsWalkGapPlan(-1.0, 2.0), EvsWalkFlat);
		TestTrue(TEXT("3m の隙間（升目に合う置き方）は通れる"), Wide.Reachable(West, East));
		const FEvsWalkGrid Wider = EvsWalkBuild(Doc, EvsWalkGapPlan(-1.5, 2.5), EvsWalkFlat);
		TestTrue(TEXT("4m の隙間（升目にずれた置き方）も通れる"), Wider.Reachable(West, East));
	}

	// 建物の屋内：底面は歩けず、扉の外側の基準点を通じてだけ行き来できる。
	{
		FEvsGenPlan Plan;
		EvsWalkAddBuilding(Plan, TEXT("OK"), 20.0, 0.0, 0.0, 8.0, 8.0);		// 扉は +X 側（外側の基準点 (25, 0)）
		EvsWalkAddBuilding(Plan, TEXT("ROT"), -20.0, 0.0, 90.0, 8.0, 12.0);	// 向き 90 度：奥行 8m が y 方向、幅 12m が x 方向。外側の基準点 (-20, 5)
		EvsWalkAddBuilding(Plan, TEXT("WALLED"), 0.0, -35.0, 0.0, 8.0, 8.0);	// 扉の外側 (5, -35) は、隣の建物との 2m の隙間（通れない）
		EvsWalkAddBuilding(Plan, TEXT("WALL"), 11.0, -35.0, 0.0, 10.0, 20.0);
		const FEvsWalkGrid Grid = EvsWalkBuild(Doc, Plan, EvsWalkFlat);
		TestFalse(TEXT("建物の底面は歩けない"), Grid.IsWalkable(FVector2D(20, 0)));
		TestFalse(TEXT("向きを変えた建物は、幅の方向（x）にも底面がある"), Grid.IsWalkable(FVector2D(-25, 0)));
		TestTrue(TEXT("向きを変えた建物の、奥行の方向（y）の外は歩ける"), Grid.IsWalkable(FVector2D(-20, 9)));
		TestFalse(TEXT("屋内の升目から外の升目へは、升目の隣接では行けない"), Grid.Reachable(FVector2D(20, 0), FVector2D(30, 0)));
		TestTrue(TEXT("扉から外へ出られる（部屋 → 外）"), Grid.RoomReachable(TEXT("OK"), FVector2D(30, 0)));
		TestTrue(TEXT("向きを変えた建物も、扉から外へ出られる"), Grid.RoomReachable(TEXT("ROT"), FVector2D(0, 0)));
		TestFalse(TEXT("扉の外がふさがれた部屋は、外へ出られない"), Grid.RoomReachable(TEXT("WALLED"), FVector2D(0, 0)));
		TestFalse(TEXT("無い建物は到達できない"), Grid.RoomReachable(TEXT("NONE"), FVector2D(0, 0)));
		TestTrue(TEXT("広場へ行けない建物は、扉の外がふさがれたものだけ"), EvsWalkGrid::FindUnreachableRooms(Doc, Grid) == TArray<FString>({ FString(TEXT("WALLED")) }));
	}

	// 川：中心線から幅の半分以内は歩けない。橋の辺だけが両岸をつなぐ。
	{
		FEvsGenPlan Plan;
		Plan.Rivers.Add(EvsWalkMakeRiver());
		const FEvsWalkGrid NoBridge = EvsWalkBuild(Doc, Plan, EvsWalkFlat);
		TestFalse(TEXT("川の水面下は歩けない"), NoBridge.IsWalkable(FVector2D(0, 20)));
		TestTrue(TEXT("川の岸は歩ける"), NoBridge.IsWalkable(FVector2D(-10, 20)));
		TestFalse(TEXT("橋が無ければ川の向こうへ行けない"), NoBridge.Reachable(FVector2D(-30, 0), FVector2D(30, 0)));

		FEvsGenBridge Bridge;
		Bridge.Id = TEXT("B1");
		Bridge.RiverId = TEXT("R");
		Bridge.StartM = FVector2D(-8, 20);
		Bridge.EndM = FVector2D(8, 20);
		Plan.Bridges.Add(Bridge);
		const FEvsWalkGrid WithBridge = EvsWalkBuild(Doc, Plan, EvsWalkFlat);
		TestTrue(TEXT("橋の辺で川の向こうへ行ける"), WithBridge.Reachable(FVector2D(-30, 0), FVector2D(30, 0)));
		TestFalse(TEXT("橋の下の川の升目は歩けないまま"), WithBridge.IsWalkable(FVector2D(0, 20)));
		TestEqual(TEXT("両端を結べなかった橋は無い"), WithBridge.UnlinkedBridgeIds.Num(), 0);

		// 取り付け点が歩けない場所（範囲外）にある橋は、辺を作らず記録する。
		FEvsGenPlan Far = Plan;
		Far.Bridges[0].StartM = FVector2D(-500, 20);
		const FEvsWalkGrid Unlinked = EvsWalkBuild(Doc, Far, EvsWalkFlat);
		TestTrue(TEXT("端が範囲外の橋は結べない橋として記録される"), Unlinked.UnlinkedBridgeIds == TArray<FString>({ FString(TEXT("B1")) }));
		TestFalse(TEXT("結べなかった橋では川を渡れない"), Unlinked.Reachable(FVector2D(-30, 0), FVector2D(30, 0)));
	}

	// 町どうしの接続：街道の帯が無ければ広場どうしは離れ、あればつながる。
	{
		FEvsWorldDoc Two;
		for (const TCHAR* Id : { TEXT("A"), TEXT("B") })
		{
			FEvsTownDef Town;
			Town.Id = Id;
			Town.Center = FVector2D(Id[0] == TEXT('A') ? -200.0 : 200.0, 0.0);	// 範囲（半径 + 60m）どうしが重ならない間隔
			Town.RadiusM = 20.0;
			Two.Towns.Add(Town);
		}
		FEvsConnectionDef Connection;
		Connection.Id = TEXT("C1");
		Connection.FromTown = TEXT("A");
		Connection.ToTown = TEXT("B");
		Two.Roads.Connections.Add(Connection);

		const FEvsWalkGrid Apart = EvsWalkBuild(Two, FEvsGenPlan(), EvsWalkFlat);
		TestTrue(TEXT("街道が無ければ接続は到達できない"), EvsWalkGrid::FindUnreachableConnections(Two, Apart) == TArray<FString>({ FString(TEXT("C1")) }));
		TestEqual(TEXT("街道が無ければ町は 2 組に分かれる"), EvsWalkGrid::GroupTownsByReachability(Two, Apart).Num(), 2);

		FEvsGenPlan Plan;
		FEvsGenStrip Highway;
		Highway.OwnerId = TEXT("C1");
		Highway.Kind = TEXT("Highway");
		Highway.WidthM = 6.0;
		Highway.PointsM = { FVector2D(-200, 0), FVector2D(0, 0), FVector2D(200, 0) };
		Plan.Highways.Add(Highway);
		const FEvsWalkGrid Joined = EvsWalkBuild(Two, Plan, EvsWalkFlat);
		TestEqual(TEXT("街道があれば接続は到達できる"), EvsWalkGrid::FindUnreachableConnections(Two, Joined).Num(), 0);
		const TArray<TArray<FString>> Groups = EvsWalkGrid::GroupTownsByReachability(Two, Joined);
		TestTrue(TEXT("街道があれば町は 1 組にまとまる"), Groups.Num() == 1 && Groups[0].Num() == 2);
	}

	// 決定性：同じ入力から同じ格子ができる。
	{
		FEvsGenPlan Plan;
		EvsWalkAddBuilding(Plan, TEXT("OK"), 20.0, 0.0, 30.0, 8.0, 8.0);
		Plan.Rivers.Add(EvsWalkMakeRiver());
		auto Height = [](double X, double Y) { return 0.1 * FMath::Sin(X * 0.3) + 0.2 * FMath::Cos(Y * 0.2); };
		const FEvsWalkGrid A = EvsWalkBuild(Doc, Plan, Height);
		const FEvsWalkGrid B = EvsWalkBuild(Doc, Plan, Height);
		bool bSame = A.WalkableCellCount == B.WalkableCellCount && A.CoveredCellCount == B.CoveredCellCount && A.Tiles.Num() == B.Tiles.Num();
		for (double Y = -80.0; Y <= 80.0 && bSame; Y += 3.0)
		{
			for (double X = -80.0; X <= 80.0; X += 3.0)
			{
				bSame &= A.IsWalkable(FVector2D(X, Y)) == B.IsWalkable(FVector2D(X, Y)) && A.ComponentAt(FVector2D(X, Y)) == B.ComponentAt(FVector2D(X, Y));
			}
		}
		TestTrue(TEXT("同じ入力から同じ歩行格子ができる"), bSame);
	}
	return true;
}

// 試験世界 T1 で、町 C を川へ向けて 100m ずつ動かしても、ほかの町どうしは歩いて行き来できる（CHK-09 が誤りを出さない）。
// 専用タブの試験（EvsGpu.Editor.Panel.UndoAndCheck）と同じ動かし方。誤りが出たら、歩行格子の様子を記録に出す。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWalkGridMoveTownT1Test, "Evs.Core.WalkGrid.MoveTownT1", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FEvsWalkGridMoveTownT1Test::RunTest(const FString& Parameters)
{
	FEvsWorldDoc Doc;
	TArray<FString> LoadErrors;
	if (!TestTrue(TEXT("T1 を読める"), EvsWorldDocIO::Load(FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData") / TEXT("T1")), Doc, LoadErrors)))
	{
		return false;
	}
	const FString TownC = TEXT("TWN-000007");
	if (!TestNotNull(TEXT("町 C がある"), Doc.FindTown(TownC)) || !TestTrue(TEXT("川がある"), Doc.Sketch.Rivers.Num() > 0))
	{
		return false;
	}
	const FVector2D Start = Doc.FindTown(TownC)->Center;
	FVector2D Nearest = Doc.Sketch.Rivers[0].Points[0];
	for (const FVector2D& P : Doc.Sketch.Rivers[0].Points)
	{
		if (FVector2D::Distance(P, Start) < FVector2D::Distance(Nearest, Start)) { Nearest = P; }
	}
	const FVector2D Step = (Nearest - Start).GetSafeNormal() * 100.0;
	for (int32 I = 0; I < 30; ++I)
	{
		FEvsWorldDoc Next = Doc;
		FString Error;
		if (!EvsWorldEdit::MoveTown(Next, TownC, Next.FindTown(TownC)->Center + Step, Error))
		{
			AddInfo(FString::Printf(TEXT("%d 回目：動かす操作が断った（%s）"), I + 1, *Error));
			break;
		}
		const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Next);
		const TArray<FEvsCheckIssue> Issues = EvsWorldCheck::Run(Next, Plan);
		const bool bWalkError = Issues.ContainsByPredicate([](const FEvsCheckIssue& X) { return X.CheckId == TEXT("CHK-09") && X.Severity == EEvsCheckSeverity::Error; });
		if (bWalkError)
		{
			const FEvsGenTerrain Final(Next.MakeTerrainSampler(), Plan);
			const FEvsWalkGrid Grid = EvsWalkGrid::BuildWalkGrid(Next, Plan, Final);
			for (const FEvsCheckIssue& X : Issues)
			{
				if (X.Severity == EEvsCheckSeverity::Error) { AddError(FString::Printf(TEXT("%d 回目：%s"), I + 1, *X.ToString())); }
			}
			for (const FEvsTownDef& Town : Next.Towns)
			{
				FVector2D Snapped;
				const bool bSnap = Grid.FindNearestWalkable(Town.Center, EvsWalkGrid::PlazaSnapCells, Snapped);
				int32 Walkable = 0;
				for (int32 DX = -20; DX <= 20; ++DX)
				{
					for (int32 DY = -20; DY <= 20; ++DY)
					{
						Walkable += Grid.IsWalkable(Town.Center + FVector2D(DX, DY)) ? 1 : 0;
					}
				}
				AddInfo(FString::Printf(TEXT("町 %s：中心の成分 %d、寄せた先 %s (%.1f, %.1f) の成分 %d、中心から 20m 四方の歩ける升目 %d / 1681"),
					*Town.Id, Grid.ComponentAt(Town.Center), bSnap ? TEXT("あり") : TEXT("なし"), Snapped.X, Snapped.Y, bSnap ? Grid.ComponentAt(Snapped) : -1, Walkable));
			}
			for (const FEvsGenStrip& H : Plan.Highways)
			{
				const int32 C0 = Grid.ComponentAt(H.PointsM[0]);
				const int32 C1 = Grid.ComponentAt(H.PointsM.Last());
				int32 Breaks = 0;
				FVector2D FirstBreak = FVector2D::ZeroVector;
				for (const FVector2D& P : H.PointsM)
				{
					if (!Grid.IsWalkable(P)) { if (Breaks++ == 0) { FirstBreak = P; } }
				}
				AddInfo(FString::Printf(TEXT("街道 %s：始まりの成分 %d、終わりの成分 %d、歩けない点 %d（最初 %.0f, %.0f）"), *H.OwnerId, C0, C1, Breaks, FirstBreak.X, FirstBreak.Y));
			}
			for (const FEvsGenBridge& B : Plan.Bridges)
			{
				FVector2D S0, S1;
				const bool b0 = Grid.FindNearestWalkable(B.StartM, EvsWalkGrid::BridgeSnapCells, S0);
				const bool b1 = Grid.FindNearestWalkable(B.EndM, EvsWalkGrid::BridgeSnapCells, S1);
				AddInfo(FString::Printf(TEXT("橋 %s（%s）：(%.1f, %.1f)〜(%.1f, %.1f)、長さ %.1f、結べない一覧に %s、始まりの寄せ先 %s 成分 %d、終わりの寄せ先 %s 成分 %d、始まりの高さ %.2f・終わりの高さ %.2f・橋面 %.2f"),
					*B.Id, *B.ConnectionId, B.StartM.X, B.StartM.Y, B.EndM.X, B.EndM.Y, B.LengthM, Grid.UnlinkedBridgeIds.Contains(B.Id) ? TEXT("ある") : TEXT("ない"),
					b0 ? TEXT("あり") : TEXT("なし"), b0 ? Grid.ComponentAt(S0) : -1, b1 ? TEXT("あり") : TEXT("なし"), b1 ? Grid.ComponentAt(S1) : -1,
					Final.HeightM(B.StartM.X, B.StartM.Y), Final.HeightM(B.EndM.X, B.EndM.Y), B.DeckHeightM));
			}
			return false;
		}
		Doc = MoveTemp(Next);
		if (EvsWorldCheck::HasError(Issues))
		{
			AddInfo(FString::Printf(TEXT("%d 回目：別の検査の誤りで止まる（CHK-09 は出ない）"), I + 1));
			break;
		}
	}
	return true;
}

#endif
