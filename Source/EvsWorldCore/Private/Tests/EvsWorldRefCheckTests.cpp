// 文書の参照の整合（参照の切れ・参照の循環。EvsWorldCheck::CheckReferences）の試験。ワールドに触れない。
#include "Misc/AutomationTest.h"
#include "EvsWorldDoc.h"
#include "EvsWorldCheck.h"
#include "EvsWorldComplete.h"
#include "EvsWorldEdit.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsWrcTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	// 町を 3 つ、環状の街道（A-B、B-C、C-A）でつないだ、補完済みの世界。
	struct FWrcWorld
	{
		FEvsWorldDoc Doc;
		FString TownA, TownB, TownC;
		FString ConAB, ConBC, ConCA;
	};

	bool WrcMakeWorld(FAutomationTestBase& Test, FWrcWorld& Out)
	{
		Out.Doc.World.WorldId = TEXT("WRCTEST");
		Out.Doc.World.Name = TEXT("参照の整合の試験");
		Out.Doc.World.Seed = 2468;
		Out.Doc.World.SizeM = 4032;
		Out.Doc.World.NextSerial = 1;
		FString Error;
		bool bOk = EvsWorldEdit::AddTown(Out.Doc, FVector2D(-800.0, 0.0), 100.0, Out.TownA, Error);
		bOk &= EvsWorldEdit::AddTown(Out.Doc, FVector2D(800.0, 0.0), 100.0, Out.TownB, Error);
		bOk &= EvsWorldEdit::AddTown(Out.Doc, FVector2D(0.0, 1200.0), 100.0, Out.TownC, Error);
		bOk &= EvsWorldEdit::AddConnection(Out.Doc, Out.TownA, Out.TownB, Out.ConAB, Error);
		bOk &= EvsWorldEdit::AddConnection(Out.Doc, Out.TownB, Out.TownC, Out.ConBC, Error);
		bOk &= EvsWorldEdit::AddConnection(Out.Doc, Out.TownC, Out.TownA, Out.ConCA, Error);
		Test.TestTrue(FString::Printf(TEXT("試験の世界を作れる %s"), *Error), bOk);
		EvsWorldComplete::Complete(Out.Doc);
		return bOk;
	}

	FString WrcJoin(const TArray<FEvsCheckIssue>& Issues)
	{
		TArray<FString> Lines;
		for (const FEvsCheckIssue& Issue : Issues)
		{
			Lines.Add(Issue.Message);
		}
		return FString::Join(Lines, TEXT(" / "));
	}

	// 指している物が Owner で、指されている ID が Target の誤りが 1 件あり、文に項目の名前と ID が入っているか。
	int32 WrcCount(const TArray<FEvsCheckIssue>& Issues, const FString& Owner, const FString& Field, const FString& Target)
	{
		int32 Count = 0;
		for (const FEvsCheckIssue& Issue : Issues)
		{
			if (Issue.CheckId == TEXT("CHK-01") && Issue.Severity == EEvsCheckSeverity::Error && Issue.TargetId == Owner
				&& Issue.RelatedIds.Contains(Target) && Issue.Message.Contains(Field) && Issue.Message.Contains(Target) && Issue.Message.Contains(Owner))
			{
				++Count;
			}
		}
		return Count;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldRefCheckDanglingTest, "Evs.Core.WorldCheck.References", EvsWrcTestFlags)
bool FEvsWorldRefCheckDanglingTest::RunTest(const FString& Parameters)
{
	FWrcWorld World;
	if (!WrcMakeWorld(*this, World))
	{
		return false;
	}

	// (a) 補完した正しい世界には、参照の切れも循環も出ない。町をつなぐ街道が輪になっても、参照の循環ではない。
	{
		const TArray<FEvsCheckIssue> Issues = EvsWorldCheck::CheckReferences(World.Doc);
		TestEqual(FString::Printf(TEXT("(a) 正しい世界は 0 件 %s"), *WrcJoin(Issues)), Issues.Num(), 0);
		TestTrue(TEXT("(a) 参照が集まっている（接続 3 本の両端だけで 6 本以上）"), EvsWorldCheck::CollectReferences(World.Doc).Num() >= 6);
	}

	// (b) 接続の端の町が存在しない。
	{
		FEvsWorldDoc Doc = World.Doc;
		Doc.Roads.Connections[0].ToTown = TEXT("TWN-999999");
		const TArray<FEvsCheckIssue> Issues = EvsWorldCheck::CheckReferences(Doc);
		TestEqual(FString::Printf(TEXT("(b) 接続 %s の toTown が存在しない町を指す %s"), *World.ConAB, *WrcJoin(Issues)),
			WrcCount(Issues, World.ConAB, TEXT("toTown"), TEXT("TWN-999999")), 1);
		TestEqual(TEXT("(b) ほかには出ない"), Issues.Num(), 1);
	}

	// (c) 橋が、存在しない接続と川を指す。1 つの橋の 2 つの項目が別々の誤りになる。
	{
		FEvsWorldDoc Doc = World.Doc;
		FEvsBridgeDef Bridge;
		Bridge.Id = EvsWorldDocOps::IssueId(Doc, TEXT("BRG"));
		Bridge.ConnectionId = TEXT("CON-999998");
		Bridge.RiverId = TEXT("RIV-999999");
		Doc.Roads.Bridges.Add(Bridge);
		const TArray<FEvsCheckIssue> Issues = EvsWorldCheck::CheckReferences(Doc);
		TestEqual(TEXT("(c) 橋の connectionId の切れ"), WrcCount(Issues, Bridge.Id, TEXT("connectionId"), TEXT("CON-999998")), 1);
		TestEqual(TEXT("(c) 橋の riverId の切れ"), WrcCount(Issues, Bridge.Id, TEXT("riverId"), TEXT("RIV-999999")), 1);
		TestEqual(TEXT("(c) 2 件だけ"), Issues.Num(), 2);
	}

	// (d) 門の connectionId が、接続ではなく町の ID を指す（ID はあるが種類が違う）。
	{
		FEvsWorldDoc Doc = World.Doc;
		FEvsTownDef* Town = Doc.FindTown(World.TownA);
		if (TestTrue(TEXT("(d) 町 A に門がある"), Town && Town->Gates.Num() > 0))
		{
			const FString GateId = Town->Gates[0].Id;
			Town->Gates[0].ConnectionId = World.TownB;
			const TArray<FEvsCheckIssue> Issues = EvsWorldCheck::CheckReferences(Doc);
			TestEqual(FString::Printf(TEXT("(d) 種類違いの参照 %s"), *WrcJoin(Issues)), WrcCount(Issues, GateId, TEXT("connectionId"), World.TownB), 1);
		}
	}

	// (e) 街路の gateId が、別の町の門を指す（同じ町の門でなければならない）。
	{
		FEvsWorldDoc Doc = World.Doc;
		FEvsTownDef* TownA = Doc.FindTown(World.TownA);
		const FEvsTownDef* TownB = Doc.FindTown(World.TownB);
		if (TestTrue(TEXT("(e) 町 B に門がある"), TownB && TownB->Gates.Num() > 0) && TestTrue(TEXT("(e) 町 A がある"), TownA != nullptr))
		{
			const FString ForeignGate = TownB->Gates[0].Id;
			if (TownA->Streets.Num() == 0)
			{
				FEvsStreetDef Street;
				Street.Id = EvsWorldDocOps::IssueId(Doc, TEXT("STR"));
				TownA->Streets.Add(Street);
			}
			const FString StreetId = TownA->Streets[0].Id;
			TownA->Streets[0].GateId = ForeignGate;
			const TArray<FEvsCheckIssue> Issues = EvsWorldCheck::CheckReferences(Doc);
			const int32 Count = WrcCount(Issues, StreetId, TEXT("gateId"), ForeignGate);
			TestEqual(FString::Printf(TEXT("(e) 別の町の門を指す %s"), *WrcJoin(Issues)), Count, 1);
			TestTrue(TEXT("(e) 文に、持ち主の町 A と相手の町 B が入る"), Issues.Num() > 0 && Issues[0].Message.Contains(World.TownA) && Issues[0].Message.Contains(World.TownB));
		}
	}

	// (f) 建物の streetId が存在しない街路を指す。門の connectionId が空なのは参照なしで、誤りにならない。
	{
		FEvsWorldDoc Doc = World.Doc;
		FEvsTownDef* Town = Doc.FindTown(World.TownA);
		FEvsBuildingDef Building;
		Building.Id = EvsWorldDocOps::IssueId(Doc, TEXT("BLD"));
		Building.StreetId = TEXT("STR-999999");
		Town->Buildings.Add(Building);
		Town->Gates[0].ConnectionId.Reset();
		const TArray<FEvsCheckIssue> Issues = EvsWorldCheck::CheckReferences(Doc);
		TestEqual(FString::Printf(TEXT("(f) 建物の streetId の切れ %s"), *WrcJoin(Issues)), WrcCount(Issues, Building.Id, TEXT("streetId"), TEXT("STR-999999")), 1);
		TestEqual(TEXT("(f) 空の参照は数えず、この 1 件だけ"), Issues.Num(), 1);
	}

	// (g) 同じ入力からは、いつも同じ並びを返す。
	{
		FEvsWorldDoc Doc = World.Doc;
		Doc.Roads.Connections[0].FromTown = TEXT("TWN-999990");
		Doc.Roads.Connections[1].ToTown = TEXT("TWN-999991");
		const TArray<FEvsCheckIssue> First = EvsWorldCheck::CheckReferences(Doc);
		const TArray<FEvsCheckIssue> Second = EvsWorldCheck::CheckReferences(Doc);
		TestEqual(TEXT("(g) 2 件"), First.Num(), 2);
		bool bSame = First.Num() == Second.Num();
		for (int32 I = 0; bSame && I < First.Num(); ++I)
		{
			bSame = First[I].Message == Second[I].Message && First[I].TargetId == Second[I].TargetId;
		}
		TestTrue(TEXT("(g) 並びと文が同じ"), bSame);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldRefCheckCycleTest, "Evs.Core.WorldCheck.ReferenceCycles", EvsWrcTestFlags)
bool FEvsWorldRefCheckCycleTest::RunTest(const FString& Parameters)
{
	// 今の文書の形では、指す先の種類が町←接続←門←街路←建物（橋は接続と川）の一方向だけなので、文書そのものからは循環が作れない。
	// 将来の項目の追加に備え、参照の一覧（FEvsRefEdge）から輪を探す部分を、作った一覧で確かめる。
	auto Edge = [](const TCHAR* Owner, const TCHAR* Field, const TCHAR* Target) { FEvsRefEdge E; E.OwnerId = Owner; E.Field = Field; E.TargetId = Target; return E; };

	// (a) 輪が無い（途中で合流する形も輪ではない）。
	{
		const TArray<FEvsRefEdge> Edges = { Edge(TEXT("A"), TEXT("x"), TEXT("B")), Edge(TEXT("A"), TEXT("y"), TEXT("C")), Edge(TEXT("B"), TEXT("x"), TEXT("D")), Edge(TEXT("C"), TEXT("x"), TEXT("D")) };
		TestEqual(TEXT("(a) 合流しても 0 件"), EvsWorldCheck::FindReferenceCycles(Edges).Num(), 0);
		TestEqual(TEXT("(a) 参照が無くても 0 件"), EvsWorldCheck::FindReferenceCycles(TArray<FEvsRefEdge>()).Num(), 0);
	}

	// (b) 3 つの輪 A→B→C→A。どこから見ても 1 件で、いちばん小さい ID（A）を持ち主にし、各項目の名前が文に入る。
	for (int32 Start = 0; Start < 3; ++Start)
	{
		TArray<FEvsRefEdge> Edges = { Edge(TEXT("A"), TEXT("toB"), TEXT("B")), Edge(TEXT("B"), TEXT("toC"), TEXT("C")), Edge(TEXT("C"), TEXT("toA"), TEXT("A")) };
		for (int32 I = 0; I < Start; ++I)
		{
			// 一覧の並びを回して、見つけ始める物を変える（配列自身の要素をそのまま Add すると、広げるときに元の場所が消えるので先に写す）
			const FEvsRefEdge First = Edges[0];
			Edges.RemoveAt(0);
			Edges.Add(First);
		}
		const TArray<FEvsCheckIssue> Issues = EvsWorldCheck::FindReferenceCycles(Edges);
		if (TestEqual(FString::Printf(TEXT("(b) 開始 %d：輪は 1 件"), Start), Issues.Num(), 1))
		{
			TestEqual(TEXT("(b) 持ち主は A"), Issues[0].TargetId, FString(TEXT("A")));
			TestEqual(TEXT("(b) 輪の中のほかの物は B・C"), FString::Join(Issues[0].RelatedIds, TEXT(",")), FString(TEXT("B,C")));
			TestEqual(TEXT("(b) 誤りで、CHK-01"), Issues[0].CheckId, FString(TEXT("CHK-01")));
			TestTrue(TEXT("(b) 文に、輪をたどる順と項目の名前が入る"), Issues[0].Message.Contains(TEXT("A の toB → B の toC → C の toA → A")));
		}
	}

	// (c) 自分を指す参照、輪を 2 つ、輪の外から輪へ入る参照。
	{
		const TArray<FEvsRefEdge> Edges = {
			Edge(TEXT("S"), TEXT("self"), TEXT("S")),
			Edge(TEXT("P"), TEXT("a"), TEXT("Q")), Edge(TEXT("Q"), TEXT("a"), TEXT("P")),
			Edge(TEXT("Z"), TEXT("enter"), TEXT("P")),
		};
		const TArray<FEvsCheckIssue> Issues = EvsWorldCheck::FindReferenceCycles(Edges);
		TestEqual(TEXT("(c) 輪は 2 件（自分へ 1、P と Q で 1）。輪へ入るだけの Z は数えない"), Issues.Num(), 2);
		bool bSelf = false, bPair = false;
		for (const FEvsCheckIssue& Issue : Issues)
		{
			bSelf |= Issue.TargetId == TEXT("S") && Issue.RelatedIds.Num() == 0;
			bPair |= Issue.TargetId == TEXT("P") && Issue.RelatedIds.Num() == 1 && Issue.RelatedIds[0] == TEXT("Q");
		}
		TestTrue(TEXT("(c) 自分を指す輪"), bSelf);
		TestTrue(TEXT("(c) P と Q の輪"), bPair);
	}

	// (d) 指す先が存在しない参照（行き止まり）があっても、輪の判定は壊れない。
	{
		const TArray<FEvsRefEdge> Edges = { Edge(TEXT("A"), TEXT("x"), TEXT("GONE")), Edge(TEXT("B"), TEXT("x"), TEXT("A")) };
		TestEqual(TEXT("(d) 行き止まりは輪ではない"), EvsWorldCheck::FindReferenceCycles(Edges).Num(), 0);
	}
	return true;
}

#endif
