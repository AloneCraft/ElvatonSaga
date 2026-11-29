// 町どうしの自動の接続（EvsWorldAutoRoads）の試験。ワールドに触れない。
#include "Misc/AutomationTest.h"
#include "EvsWorldDoc.h"
#include "EvsWorldEdit.h"
#include "EvsWorldAutoRoads.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsAutoRdTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	// 分類の無い小さな世界に、町を置く（離れて 5 つ。遠い 1 つは別に足す）。
	FEvsWorldDoc EvsAutoRdMakeDoc(const TArray<FVector2D>& Centers, TArray<FString>& OutTownIds)
	{
		FEvsWorldDoc Doc;
		Doc.World.WorldId = TEXT("AUTORDTEST");
		Doc.World.Name = TEXT("自動の接続の試験");
		Doc.World.Seed = 4242;
		Doc.World.SizeM = 4032;
		Doc.World.NextSerial = 1;
		for (const FVector2D& Center : Centers)
		{
			FString TownId, Error;
			EvsWorldEdit::AddTown(Doc, Center, 100.0, TownId, Error);
			OutTownIds.Add(TownId);
		}
		return Doc;
	}

	// 接続を辺として、町 From から行き来できる町の数。
	int32 EvsAutoRdReachable(const FEvsWorldDoc& Doc, const FString& From)
	{
		TSet<FString> Seen;
		TArray<FString> Stack;
		Stack.Add(From);
		Seen.Add(From);
		while (Stack.Num() > 0)
		{
			const FString Here = Stack.Pop();
			for (const FEvsConnectionDef& C : Doc.Roads.Connections)
			{
				const FString* Next = (C.FromTown == Here) ? &C.ToTown : ((C.ToTown == Here) ? &C.FromTown : nullptr);
				if (Next && !Seen.Contains(*Next))
				{
					Seen.Add(*Next);
					Stack.Add(*Next);
				}
			}
		}
		return Seen.Num();
	}

	// 線分どうしが交わる（端を共有する場合は除く）。位置が一般的な試験用。
	bool EvsAutoRdCrosses(const FVector2D& A1, const FVector2D& A2, const FVector2D& B1, const FVector2D& B2)
	{
		auto Orient = [](const FVector2D& P, const FVector2D& Q, const FVector2D& R) { return (Q.X - P.X) * (R.Y - P.Y) - (Q.Y - P.Y) * (R.X - P.X); };
		const double D1 = Orient(B1, B2, A1);
		const double D2 = Orient(B1, B2, A2);
		const double D3 = Orient(A1, A2, B1);
		const double D4 = Orient(A1, A2, B2);
		return ((D1 > 0.0 && D2 < 0.0) || (D1 < 0.0 && D2 > 0.0)) && ((D3 > 0.0 && D4 < 0.0) || (D3 < 0.0 && D4 > 0.0));
	}

	// 接続 ID の並びと、(from,to) の並びが同じか。
	bool EvsAutoRdSameConnections(const FEvsWorldDoc& A, const FEvsWorldDoc& B)
	{
		if (A.Roads.Connections.Num() != B.Roads.Connections.Num())
		{
			return false;
		}
		for (int32 I = 0; I < A.Roads.Connections.Num(); ++I)
		{
			const FEvsConnectionDef& X = A.Roads.Connections[I];
			const FEvsConnectionDef& Y = B.Roads.Connections[I];
			if (X.Id != Y.Id || X.FromTown != Y.FromTown || X.ToTown != Y.ToTown)
			{
				return false;
			}
		}
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldAutoRoadsBasicTest, "Evs.Core.WorldAutoRoads.Basic", EvsAutoRdTestFlags)
bool FEvsWorldAutoRoadsBasicTest::RunTest(const FString& Parameters)
{
	// 離れた 5 つの町（隣どうしは 800〜1200m ほど）。
	const TArray<FVector2D> Five = { FVector2D(-1000.0, -1000.0), FVector2D(-1000.0, 0.0), FVector2D(0.0, -500.0), FVector2D(-200.0, 600.0), FVector2D(800.0, 100.0) };
	TArray<FString> Ids;
	const FEvsWorldDoc Original = EvsAutoRdMakeDoc(Five, Ids);
	if (!TestEqual(TEXT("町を 5 つ置けた"), Original.Towns.Num(), 5))
	{
		return false;
	}
	const EvsWorldAutoRoads::FSettings Settings;

	// (a) 5 つの町で、少なくとも 4 本ができ、すべての町が行き来できる。
	FEvsWorldDoc Doc = Original;
	TArray<FString> Added;
	FString Report;
	const int32 AddedCount = EvsWorldAutoRoads::Connect(Doc, Settings, Added, Report);
	TestEqual(TEXT("(a) 返り値と OutAdded の数が同じ"), AddedCount, Added.Num());
	TestTrue(TEXT("(a) 接続が 4 本以上できる"), AddedCount >= 4);
	TestEqual(TEXT("(a) 文書の接続の数は足した数と同じ"), Doc.Roads.Connections.Num(), AddedCount);
	TestEqual(TEXT("(a) すべての町が行き来できる"), EvsAutoRdReachable(Doc, Ids[0]), 5);
	TestFalse(TEXT("(a) 要約が入る"), Report.IsEmpty());

	// (b) 足した接続どうしが交わらない。
	{
		TMap<FString, FVector2D> CenterOf;
		for (const FEvsTownDef& Town : Doc.Towns)
		{
			CenterOf.Add(Town.Id, Town.Center);
		}
		bool bNoCross = true;
		for (int32 I = 0; I < Doc.Roads.Connections.Num(); ++I)
		{
			for (int32 J = I + 1; J < Doc.Roads.Connections.Num(); ++J)
			{
				const FEvsConnectionDef& X = Doc.Roads.Connections[I];
				const FEvsConnectionDef& Y = Doc.Roads.Connections[J];
				bNoCross &= !EvsAutoRdCrosses(CenterOf[X.FromTown], CenterOf[X.ToTown], CenterOf[Y.FromTown], CenterOf[Y.ToTown]);
			}
		}
		TestTrue(TEXT("(b) 接続どうしが交わらない"), bNoCross);
	}

	// (c) 足した後も Validate が通る。
	{
		TArray<FString> Errors;
		const bool bValid = EvsWorldDocOps::Validate(Doc, Errors);
		TestTrue(FString::Printf(TEXT("(c) Validate が通る %s"), *FString::Join(Errors, TEXT(" / "))), bValid);
	}

	// (d) 2 回目は何も足さない。
	{
		const FEvsWorldDoc Before = Doc;
		TArray<FString> Again;
		FString AgainReport;
		TestEqual(TEXT("(d) 2 回目は 0 本"), EvsWorldAutoRoads::Connect(Doc, Settings, Again, AgainReport), 0);
		TestEqual(TEXT("(d) 2 回目の OutAdded が空"), Again.Num(), 0);
		TestTrue(TEXT("(d) 2 回目で接続が変わらない"), EvsAutoRdSameConnections(Before, Doc));
	}

	// (e) 同じ入力から同じ ID の並び（文書を写して 2 回、別々に試す）。
	{
		FEvsWorldDoc CopyA = Original;
		FEvsWorldDoc CopyB = Original;
		TArray<FString> AddedA, AddedB;
		FString ReportA, ReportB;
		EvsWorldAutoRoads::Connect(CopyA, Settings, AddedA, ReportA);
		EvsWorldAutoRoads::Connect(CopyB, Settings, AddedB, ReportB);
		TestTrue(TEXT("(e) 同じ ID の並び"), AddedA == AddedB && AddedA == Added);
		TestTrue(TEXT("(e) 同じ接続の並び"), EvsAutoRdSameConnections(CopyA, CopyB) && EvsAutoRdSameConnections(CopyA, Doc));
		TestEqual(TEXT("(e) 同じ要約"), ReportA, ReportB);
	}

	// (f) MaxLengthM より遠い町はつながらず、要約にその町の ID が出る。
	{
		TArray<FVector2D> Six = Five;
		Six.Add(FVector2D(1700.0, 1700.0));	// 最も近い町（800,100）まで 2000m ほど
		TArray<FString> SixIds;
		FEvsWorldDoc Far = EvsAutoRdMakeDoc(Six, SixIds);
		TArray<FString> FarAdded;
		FString FarReport;
		EvsWorldAutoRoads::Connect(Far, Settings, FarAdded, FarReport);
		const FString& FarId = SixIds[5];
		bool bTouchesFar = false;
		for (const FEvsConnectionDef& C : Far.Roads.Connections)
		{
			bTouchesFar |= (C.FromTown == FarId || C.ToTown == FarId);
		}
		TestFalse(TEXT("(f) 遠い町には接続が付かない"), bTouchesFar);
		TestTrue(TEXT("(f) 要約に遠い町の ID が出る"), FarReport.Contains(FarId));
		TestEqual(TEXT("(f) ほかの 5 つは行き来できる"), EvsAutoRdReachable(Far, SixIds[0]), 5);
		TArray<FString> Errors;
		TestTrue(TEXT("(f) Validate が通る"), EvsWorldDocOps::Validate(Far, Errors));

		// 上限を広げれば、つながる。
		EvsWorldAutoRoads::FSettings Wide;
		Wide.MaxLengthM = 3000.0;
		TArray<FString> WideAdded;
		FString WideReport;
		EvsWorldAutoRoads::Connect(Far, Wide, WideAdded, WideReport);
		TestEqual(TEXT("(f) MaxLengthM を広げると 6 つとも行き来できる"), EvsAutoRdReachable(Far, SixIds[0]), 6);
	}

	// (g) すでにある接続は残り、同じ組は足さない。
	{
		FEvsWorldDoc Pre = Original;
		FString PreId, Error;
		TestTrue(TEXT("(g) 手で 1 本足せる"), EvsWorldEdit::AddConnection(Pre, Ids[0], Ids[1], PreId, Error));
		TArray<FString> PreAdded;
		FString PreReport;
		EvsWorldAutoRoads::Connect(Pre, Settings, PreAdded, PreReport);
		TestTrue(TEXT("(g) 手の接続が残っている"), Pre.Roads.Connections.ContainsByPredicate([&PreId](const FEvsConnectionDef& C) { return C.Id == PreId; }));
		int32 SamePair = 0;
		for (const FEvsConnectionDef& C : Pre.Roads.Connections)
		{
			SamePair += ((C.FromTown == Ids[0] && C.ToTown == Ids[1]) || (C.FromTown == Ids[1] && C.ToTown == Ids[0])) ? 1 : 0;
		}
		TestEqual(TEXT("(g) 同じ組は 1 本だけ"), SamePair, 1);
		TestEqual(TEXT("(g) すべての町が行き来できる"), EvsAutoRdReachable(Pre, Ids[0]), 5);
	}

	return true;
}

// 陸の判定：山の楕円で高さを作った sampler で、海面を変えて確かめる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldAutoRoadsLandTest, "Evs.Core.WorldAutoRoads.IsLandSegment", EvsAutoRdTestFlags)
bool FEvsWorldAutoRoadsLandTest::RunTest(const FString& Parameters)
{
	// 東西に山が 2 つ（中心は高く、あいだは平地 20m 前後）。
	TArray<FEvsMountainDef> Mountains;
	for (const double Y : { -600.0, 600.0 })
	{
		FEvsMountainDef M;
		M.Id = FString::Printf(TEXT("MT%d"), Mountains.Num());
		M.Center = FVector2D(0.0, Y);
		M.RadiusM = FVector2D(300.0, 300.0);
		M.PeakHeightM = 400.0;
		Mountains.Add(M);
	}
	FEvsTerrainSettings Settings;
	Settings.Seed = 7;
	const FEvsTerrainSampler Terrain(Settings, Mountains);

	const FVector2D PeakWest(0.0, -600.0);
	const FVector2D PeakEast(0.0, 600.0);
	const FVector2D FarPlain(0.0, 1500.0);
	TestTrue(TEXT("前提：山の頂上は 200m より高い"), Terrain.BaseHeight(PeakWest.X, PeakWest.Y) > 200.0 && Terrain.BaseHeight(PeakEast.X, PeakEast.Y) > 200.0);
	TestTrue(TEXT("前提：山のあいだの平地は 100m より低い"), Terrain.BaseHeight(0.0, 0.0) < 100.0);

	using EvsWorldAutoRoads::IsLandSegment;
	// 海面が平地より十分低ければ、どこも陸。
	TestTrue(TEXT("海面 -50m：山から山まで陸"), IsLandSegment(Terrain, -50.0, PeakWest, PeakEast, 20.0));
	TestTrue(TEXT("海面 -50m：平地の線分も陸"), IsLandSegment(Terrain, -50.0, FVector2D(0.0, 1000.0), FarPlain, 20.0));
	// 海面 100m：頂上どうしは陸でも、あいだの平地が海面より下なので陸ではない。
	TestFalse(TEXT("海面 100m：両端が山でも、途中が海面より下なら陸でない"), IsLandSegment(Terrain, 100.0, PeakWest, PeakEast, 20.0));
	TestFalse(TEXT("海面 100m：片方の端が海面より下なら陸でない"), IsLandSegment(Terrain, 100.0, PeakEast, FarPlain, 20.0));
	TestTrue(TEXT("海面 100m：山の内側だけの線分は陸"), IsLandSegment(Terrain, 100.0, PeakEast, PeakEast + FVector2D(0.0, 20.0), 20.0));
	// 点（長さ 0）でも動き、向きを入れ替えても同じ。
	TestTrue(TEXT("長さ 0 の線分も判定できる"), IsLandSegment(Terrain, 100.0, PeakWest, PeakWest, 20.0));
	TestEqual(TEXT("向きを入れ替えても同じ"), IsLandSegment(Terrain, 100.0, PeakWest, PeakEast, 20.0), IsLandSegment(Terrain, 100.0, PeakEast, PeakWest, 20.0));
	// 間隔が粗いと細い海を見落とす（刻みの意味の確認：刻みが線分より長ければ両端だけを見る）。
	TestTrue(TEXT("刻みが線分より長いと両端だけを見る"), IsLandSegment(Terrain, 100.0, PeakWest, PeakEast, 5000.0));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
