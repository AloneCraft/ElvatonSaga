// 町と街道の接続の編集操作（EvsWorldEdit::AddTown / RemoveTown / AddConnection / RemoveConnection）の試験。ワールドに触れない。
#include "Misc/AutomationTest.h"
#include "EvsWorldDoc.h"
#include "EvsWorldEdit.h"
#include "EvsWorldGen.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsTacTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	FEvsWorldDoc EvsTacMakeDoc()
	{
		FEvsWorldDoc Doc;
		Doc.World.WorldId = TEXT("TACTEST");
		Doc.World.Name = TEXT("町と接続の編集の試験");
		Doc.World.Seed = 31337;
		Doc.World.SizeM = 4032;
		Doc.World.NextSerial = 1;
		return Doc;
	}

	// 文書が変わっていないことを、外から見える項目で比べる。
	bool EvsTacSame(const FEvsWorldDoc& A, const FEvsWorldDoc& B)
	{
		if (A.World.NextSerial != B.World.NextSerial || A.Towns.Num() != B.Towns.Num() || A.Roads.Connections.Num() != B.Roads.Connections.Num())
		{
			return false;
		}
		for (int32 I = 0; I < A.Towns.Num(); ++I)
		{
			const FEvsTownDef& X = A.Towns[I];
			const FEvsTownDef& Y = B.Towns[I];
			if (X.Id != Y.Id || X.Center != Y.Center || X.RadiusM != Y.RadiusM || X.Buildings.Num() != Y.Buildings.Num() || X.Gates.Num() != Y.Gates.Num())
			{
				return false;
			}
		}
		return true;
	}

	bool EvsTacValid(FAutomationTestBase& Test, const TCHAR* What, const FEvsWorldDoc& Doc)
	{
		TArray<FString> Errors;
		const bool bOk = EvsWorldDocOps::Validate(Doc, Errors);
		Test.TestTrue(FString::Printf(TEXT("%s：Validate が通る %s"), What, *FString::Join(Errors, TEXT(" / "))), bOk);
		return bOk;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldEditTownsAndConnectionsTest, "Evs.Core.WorldEdit.TownsAndConnections", EvsTacTestFlags)
bool FEvsWorldEditTownsAndConnectionsTest::RunTest(const FString& Parameters)
{
	FEvsWorldDoc Doc = EvsTacMakeDoc();
	FString Error;

	// (a) 空の世界に町を 2 つ足し、接続でつなぐ。
	FString TownA, TownB;
	TestTrue(TEXT("(a) 町 A を足せる"), EvsWorldEdit::AddTown(Doc, FVector2D(-800.0, 0.0), 100.0, TownA, Error));
	TestTrue(TEXT("(a) 町 B を足せる"), EvsWorldEdit::AddTown(Doc, FVector2D(800.0, 0.0), 100.0, TownB, Error));
	TestEqual(TEXT("(a) 町が 2 つ"), Doc.Towns.Num(), 2);
	TestTrue(TEXT("(a) 2 つの町の ID が違う"), TownA != TownB && !TownA.IsEmpty() && !TownB.IsEmpty());
	if (Doc.Towns.Num() != 2)
	{
		return false;
	}
	int32 QuotaTotal = 0;
	for (const TPair<FString, int32>& Pair : Doc.Towns[0].BuildingQuota)
	{
		QuotaTotal += Pair.Value;
	}
	TestTrue(TEXT("(a) 建物の数の既定が 1〜120 に入っている"), QuotaTotal >= 1 && QuotaTotal <= 120);
	EvsTacValid(*this, TEXT("(a) 町だけ"), Doc);

	FString ConAB;
	TestTrue(TEXT("(a) 接続 A-B を足せる"), EvsWorldEdit::AddConnection(Doc, TownA, TownB, ConAB, Error));
	if (EvsTacValid(*this, TEXT("(a) 接続あり"), Doc))
	{
		const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
		TestEqual(TEXT("(a) 街道が 1 本できる"), Plan.Highways.Num(), 1);
	}

	// (b) 近すぎる位置・範囲の外・半径の誤りは断られ、文書が変わらない。
	{
		const FEvsWorldDoc Before = Doc;
		FString NewId;
		TestFalse(TEXT("(b) 近すぎる位置は断る"), EvsWorldEdit::AddTown(Doc, FVector2D(-750.0, 0.0), 100.0, NewId, Error));
		TestFalse(TEXT("(b) 断った理由が入る"), Error.IsEmpty());
		TestTrue(TEXT("(b) 近すぎで文書が変わらない"), EvsTacSame(Doc, Before));
		Error.Reset();
		TestFalse(TEXT("(b) 範囲の外は断る"), EvsWorldEdit::AddTown(Doc, FVector2D(2000.0, 0.0), 100.0, NewId, Error));
		TestFalse(TEXT("(b) 範囲の外の理由が入る"), Error.IsEmpty());
		TestTrue(TEXT("(b) 範囲の外で文書が変わらない"), EvsTacSame(Doc, Before));
		Error.Reset();
		TestFalse(TEXT("(b) 小さすぎる半径は断る"), EvsWorldEdit::AddTown(Doc, FVector2D(0.0, 1000.0), 10.0, NewId, Error));
		TestTrue(TEXT("(b) 半径の誤りで文書が変わらない"), EvsTacSame(Doc, Before));
	}

	// (c) 同じ組の接続は 2 回目が断られる（向きを問わない）。同じ町どうし・町なしも断る。
	{
		const FEvsWorldDoc Before = Doc;
		FString NewId;
		Error.Reset();
		TestFalse(TEXT("(c) 同じ向きの 2 回目は断る"), EvsWorldEdit::AddConnection(Doc, TownA, TownB, NewId, Error));
		TestFalse(TEXT("(c) 理由が入る"), Error.IsEmpty());
		TestFalse(TEXT("(c) 逆向きの 2 回目も断る"), EvsWorldEdit::AddConnection(Doc, TownB, TownA, NewId, Error));
		TestFalse(TEXT("(c) 同じ町どうしは断る"), EvsWorldEdit::AddConnection(Doc, TownA, TownA, NewId, Error));
		TestFalse(TEXT("(c) 町が無いなら断る"), EvsWorldEdit::AddConnection(Doc, TownA, TEXT("TWN-999999"), NewId, Error));
		TestTrue(TEXT("(c) 断って文書が変わらない"), EvsTacSame(Doc, Before));
	}

	// (d) 町を消す。建物・接続・相手の門が消え、ID が一覧に入る。
	FString TownC;
	TestTrue(TEXT("(d) 町 C を足せる"), EvsWorldEdit::AddTown(Doc, FVector2D(0.0, 1200.0), 100.0, TownC, Error));
	FString ConBC;
	TestTrue(TEXT("(d) 接続 B-C を足せる"), EvsWorldEdit::AddConnection(Doc, TownB, TownC, ConBC, Error));
	FString BuildingId;
	TestTrue(TEXT("(d) 町 A に建物を足せる"), EvsWorldEdit::AddBuilding(Doc, TownA, EEvsBuildingType::House, FVector2D(0.0, 0.0), 0.0, BuildingId, Error));
	// 町 B の門（補完が作る）。町 A につながる接続 A-B の門が、町 B にあるはず。
	const FEvsTownDef* B = Doc.FindTown(TownB);
	TestTrue(TEXT("(d) 消す前に、町 B に接続 A-B の門がある"), B && B->Gates.ContainsByPredicate([&ConAB](const FEvsGateDef& G) { return G.ConnectionId == ConAB; }));
	const int32 BuildingsOfA = Doc.FindTown(TownA) ? Doc.FindTown(TownA)->Buildings.Num() : 0;
	TArray<FString> Removed;
	TestTrue(TEXT("(d) 町 A を消せる"), EvsWorldEdit::RemoveTown(Doc, TownA, Removed, Error));
	TestTrue(TEXT("(d) 町 A が無い"), Doc.FindTown(TownA) == nullptr);
	TestTrue(TEXT("(d) 一覧に町 A"), Removed.Contains(TownA));
	TestTrue(TEXT("(d) 一覧に建物"), Removed.Contains(BuildingId));
	TestTrue(TEXT("(d) 一覧に接続 A-B"), Removed.Contains(ConAB));
	TestFalse(TEXT("(d) 一覧に残る接続 B-C は無い"), Removed.Contains(ConBC));
	TestTrue(TEXT("(d) 建物の数が一覧に反映される（町 + 建物 + 接続 + 門 以上）"), Removed.Num() >= 1 + BuildingsOfA + 1);
	TestFalse(TEXT("(d) 接続 A-B が消えた"), Doc.Roads.Connections.ContainsByPredicate([&ConAB](const FEvsConnectionDef& C) { return C.Id == ConAB; }));
	TestTrue(TEXT("(d) 接続 B-C は残る"), Doc.Roads.Connections.ContainsByPredicate([&ConBC](const FEvsConnectionDef& C) { return C.Id == ConBC; }));
	B = Doc.FindTown(TownB);
	if (TestNotNull(TEXT("(d) 町 B が残る"), B))
	{
		TestFalse(TEXT("(d) 町 B の門のうち接続 A-B のものが消えた"), B->Gates.ContainsByPredicate([&ConAB](const FEvsGateDef& G) { return G.ConnectionId == ConAB; }));
		TestTrue(TEXT("(d) 町 B の接続 B-C の門は残る"), B->Gates.ContainsByPredicate([&ConBC](const FEvsGateDef& G) { return G.ConnectionId == ConBC; }));
	}
	EvsTacValid(*this, TEXT("(d) 町を消した後"), Doc);

	// 存在しない町は断り、文書が変わらない。
	{
		const FEvsWorldDoc Before = Doc;
		TArray<FString> Ignored;
		TestFalse(TEXT("(d) 無い町を消すのは断る"), EvsWorldEdit::RemoveTown(Doc, TownA, Ignored, Error));
		TestTrue(TEXT("(d) 断って文書が変わらない"), EvsTacSame(Doc, Before));
	}

	// (e) 発番した番号は再利用されない。
	{
		FString Again;
		TestTrue(TEXT("(e) 消した場所へ足し直せる"), EvsWorldEdit::AddTown(Doc, FVector2D(-800.0, 0.0), 100.0, Again, Error));
		TestTrue(TEXT("(e) ID が消した町と違う"), Again != TownA);
		TestFalse(TEXT("(e) ID が消えた ID のどれとも違う"), Removed.Contains(Again));
		EvsTacValid(*this, TEXT("(e) 足し直した後"), Doc);
	}

	// (f) 接続を消すと、門と橋も消える。
	{
		TestTrue(TEXT("(f) 接続 B-C を消せる"), EvsWorldEdit::RemoveConnection(Doc, ConBC, Error));
		TestEqual(TEXT("(f) 接続が無い"), Doc.Roads.Connections.Num(), 0);
		for (const FEvsTownDef& Town : Doc.Towns)
		{
			TestFalse(TEXT("(f) 門に消えた接続が残らない"), Town.Gates.ContainsByPredicate([&ConBC](const FEvsGateDef& G) { return G.ConnectionId == ConBC; }));
		}
		EvsTacValid(*this, TEXT("(f) 接続を消した後"), Doc);
		const FEvsWorldDoc Before = Doc;
		TestFalse(TEXT("(f) 無い接続を消すのは断る"), EvsWorldEdit::RemoveConnection(Doc, ConBC, Error));
		TestTrue(TEXT("(f) 断って文書が変わらない"), EvsTacSame(Doc, Before));
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
