// 残りの編集操作（町を回す・山地／森／中継点／橋の固定点／保護範囲の頂点を動かす・山地／森／保護範囲を消す・建物を複製する）の試験。ワールドに触れない。
#include "Misc/AutomationTest.h"
#include "EvsWorldDoc.h"
#include "EvsWorldEdit.h"
#include "EvsWorldGen.h"
#include "EvsWorldComplete.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsMoreTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	// 町が2つ・接続1本（中継点2つと橋の固定点つき）・山地・森・保護範囲・建物1棟を持つ文書を作る。
	struct FEvsMoreFixture
	{
		FEvsWorldDoc Doc;
		FString TownA, TownB, Connection, Building;
	};

	bool EvsMoreMakeFixture(FAutomationTestBase& Test, FEvsMoreFixture& Out)
	{
		FEvsWorldDoc& Doc = Out.Doc;
		Doc.World.WorldId = TEXT("MORETEST");
		Doc.World.Name = TEXT("残りの編集操作の試験");
		Doc.World.Seed = 4242;
		Doc.World.SizeM = 4032;
		Doc.World.NextSerial = 1;
		FString Error;
		bool bOk = EvsWorldEdit::AddTown(Doc, FVector2D(-800.0, 0.0), 100.0, Out.TownA, Error);
		bOk &= EvsWorldEdit::AddTown(Doc, FVector2D(800.0, 0.0), 100.0, Out.TownB, Error);
		bOk &= EvsWorldEdit::AddConnection(Doc, Out.TownA, Out.TownB, Out.Connection, Error);
		bOk &= EvsWorldEdit::AddBuilding(Doc, Out.TownA, EEvsBuildingType::Shop, FVector2D(30.0, 10.0), 20.0, Out.Building, Error);
		Test.TestTrue(TEXT("試験の準備ができる"), bOk);
		if (!bOk)
		{
			return false;
		}

		FEvsMountainDef Mountain;
		Mountain.Id = TEXT("MTN-000090");
		Mountain.Center = FVector2D(0.0, -1000.0);
		Doc.Sketch.Mountains.Add(Mountain);
		FEvsForestDef Forest;
		Forest.Id = TEXT("FOR-000091");
		Forest.Center = FVector2D(500.0, 1000.0);
		Doc.Sketch.Forests.Add(Forest);

		FEvsProtectArea Area;
		Area.Id = TEXT("PRT-000092");
		Area.Polygon = { FVector2D(10.0, 10.0), FVector2D(60.0, 10.0), FVector2D(60.0, 50.0), FVector2D(10.0, 50.0) };
		Doc.Protect.Areas.Add(Area);

		FEvsConnectionDef* Con = Doc.Roads.Connections.FindByPredicate([&Out](const FEvsConnectionDef& C) { return C.Id == Out.Connection; });
		if (!Test.TestNotNull(TEXT("接続がある"), Con))
		{
			return false;
		}
		Con->Waypoints = { FVector2D(-400.0, 100.0), FVector2D(400.0, -100.0) };
		Con->HasBridgeAt = true;
		Con->BridgeAt = FVector2D(0.0, 0.0);
		Doc.World.NextSerial = FMath::Max(Doc.World.NextSerial, 100);
		return true;
	}

	// 外から見える項目で、2つの文書が同じかを比べる。
	bool EvsMoreSame(const FEvsWorldDoc& A, const FEvsWorldDoc& B)
	{
		if (A.World.NextSerial != B.World.NextSerial || A.Towns.Num() != B.Towns.Num()
			|| A.Sketch.Mountains.Num() != B.Sketch.Mountains.Num() || A.Sketch.Forests.Num() != B.Sketch.Forests.Num()
			|| A.Protect.Areas.Num() != B.Protect.Areas.Num() || A.Roads.Connections.Num() != B.Roads.Connections.Num())
		{
			return false;
		}
		for (int32 I = 0; I < A.Towns.Num(); ++I)
		{
			const FEvsTownDef& X = A.Towns[I];
			const FEvsTownDef& Y = B.Towns[I];
			if (X.Id != Y.Id || X.Center != Y.Center || X.YawDeg != Y.YawDeg || X.Buildings.Num() != Y.Buildings.Num() || X.Gates.Num() != Y.Gates.Num())
			{
				return false;
			}
			for (int32 K = 0; K < X.Buildings.Num(); ++K)
			{
				if (X.Buildings[K].Id != Y.Buildings[K].Id || X.Buildings[K].LocalPos != Y.Buildings[K].LocalPos || X.Buildings[K].LocalYawDeg != Y.Buildings[K].LocalYawDeg)
				{
					return false;
				}
			}
		}
		for (int32 I = 0; I < A.Sketch.Mountains.Num(); ++I)
		{
			if (A.Sketch.Mountains[I].Id != B.Sketch.Mountains[I].Id || A.Sketch.Mountains[I].Center != B.Sketch.Mountains[I].Center || A.Sketch.Mountains[I].YawDeg != B.Sketch.Mountains[I].YawDeg)
			{
				return false;
			}
		}
		for (int32 I = 0; I < A.Sketch.Forests.Num(); ++I)
		{
			if (A.Sketch.Forests[I].Id != B.Sketch.Forests[I].Id || A.Sketch.Forests[I].Center != B.Sketch.Forests[I].Center || A.Sketch.Forests[I].YawDeg != B.Sketch.Forests[I].YawDeg)
			{
				return false;
			}
		}
		for (int32 I = 0; I < A.Protect.Areas.Num(); ++I)
		{
			if (A.Protect.Areas[I].Id != B.Protect.Areas[I].Id || A.Protect.Areas[I].Polygon != B.Protect.Areas[I].Polygon)
			{
				return false;
			}
		}
		for (int32 I = 0; I < A.Roads.Connections.Num(); ++I)
		{
			const FEvsConnectionDef& X = A.Roads.Connections[I];
			const FEvsConnectionDef& Y = B.Roads.Connections[I];
			if (X.Id != Y.Id || X.Waypoints != Y.Waypoints || X.HasBridgeAt != Y.HasBridgeAt || X.BridgeAt != Y.BridgeAt)
			{
				return false;
			}
		}
		return true;
	}

	bool EvsMoreValid(FAutomationTestBase& Test, const TCHAR* What, const FEvsWorldDoc& Doc)
	{
		TArray<FString> Errors;
		const bool bOk = EvsWorldDocOps::Validate(Doc, Errors);
		Test.TestTrue(FString::Printf(TEXT("%s：Validate が通る %s"), What, *FString::Join(Errors, TEXT(" / "))), bOk);
		return bOk;
	}

	// 断る操作が、false を返し・理由を入れ・文書を変えないことを確かめる。
	void EvsMoreExpectRefused(FAutomationTestBase& Test, const TCHAR* What, bool bResult, const FString& Error, const FEvsWorldDoc& Doc, const FEvsWorldDoc& Before)
	{
		Test.TestFalse(FString::Printf(TEXT("%s：断る"), What), bResult);
		Test.TestFalse(FString::Printf(TEXT("%s：理由が入る"), What), Error.IsEmpty());
		Test.TestTrue(FString::Printf(TEXT("%s：文書が変わらない"), What), EvsMoreSame(Doc, Before));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldEditMoreOpsTest, "Evs.Core.WorldEdit.MoreOps", EvsMoreTestFlags)
bool FEvsWorldEditMoreOpsTest::RunTest(const FString& Parameters)
{
	FEvsMoreFixture Fx;
	if (!EvsMoreMakeFixture(*this, Fx))
	{
		return false;
	}
	FEvsWorldDoc& Doc = Fx.Doc;
	if (!EvsMoreValid(*this, TEXT("準備した文書"), Doc))
	{
		return false;
	}

	// (a) 町を回す：向きが変わり、角度は -180〜180 に直る。建物の町座標は変わらず、世界座標が回る。
	{
		const FEvsTownDef* Town = Doc.FindTown(Fx.TownA);
		const FEvsBuildingDef* Building = Doc.FindBuilding(Fx.Building);
		if (TestNotNull(TEXT("(a) 町と建物がある"), Town) && TestNotNull(TEXT("(a) 建物がある"), Building))
		{
			const FVector2D LocalBefore = Building->LocalPos;
			const FVector2D WorldBefore = EvsWorldDocOps::TownToWorld(*Town, LocalBefore);
			FString Error;
			TestTrue(TEXT("(a) 町を回せる"), EvsWorldEdit::RotateTown(Doc, Fx.TownA, 270.0, Error));
			Town = Doc.FindTown(Fx.TownA);
			Building = Doc.FindBuilding(Fx.Building);
			if (TestNotNull(TEXT("(a) 回した後も町がある"), Town) && TestNotNull(TEXT("(a) 回した後も建物がある"), Building))
			{
				TestTrue(TEXT("(a) 向きが -180〜180 に直る（270 → -90）"), FMath::IsNearlyEqual(Town->YawDeg, -90.0, 0.011));
				TestTrue(TEXT("(a) 建物の町座標が変わらない"), Building->LocalPos == LocalBefore);
				const FVector2D WorldAfter = EvsWorldDocOps::TownToWorld(*Town, Building->LocalPos);
				TestTrue(TEXT("(a) 建物の世界座標が回る"), FVector2D::Distance(WorldBefore, WorldAfter) > 1.0);
				// 中心まわりに回っただけなので、中心からの距離は変わらない。
				TestTrue(TEXT("(a) 町の中心からの距離は変わらない"),
					FMath::IsNearlyEqual(FVector2D::Distance(Town->Center, WorldBefore), FVector2D::Distance(Town->Center, WorldAfter), 0.01));
			}
			EvsMoreValid(*this, TEXT("(a) 町を回した後"), Doc);
		}
		const FEvsWorldDoc Before = Doc;
		FString Error;
		EvsMoreExpectRefused(*this, TEXT("(a) 無い町"), EvsWorldEdit::RotateTown(Doc, TEXT("TWN-999999"), 10.0, Error), Error, Doc, Before);
	}

	// (b) 山地・森を動かす。
	{
		FString Error;
		TestTrue(TEXT("(b) 山地を動かせる"), EvsWorldEdit::MoveMountain(Doc, TEXT("MTN-000090"), FVector2D(100.0, -1200.0), 45.0, Error));
		TestTrue(TEXT("(b) 山地の中心が変わる"), Doc.Sketch.Mountains[0].Center == FVector2D(100.0, -1200.0));
		TestTrue(TEXT("(b) 山地の向きが変わる"), FMath::IsNearlyEqual(Doc.Sketch.Mountains[0].YawDeg, 45.0, 0.011));
		TestTrue(TEXT("(b) 森を動かせる"), EvsWorldEdit::MoveForest(Doc, TEXT("FOR-000091"), FVector2D(-300.0, 900.0), -30.0, Error));
		TestTrue(TEXT("(b) 森の中心が変わる"), Doc.Sketch.Forests[0].Center == FVector2D(-300.0, 900.0));
		TestTrue(TEXT("(b) 森の向きが変わる"), FMath::IsNearlyEqual(Doc.Sketch.Forests[0].YawDeg, -30.0, 0.011));
		EvsMoreValid(*this, TEXT("(b) 山地と森を動かした後"), Doc);

		const FEvsWorldDoc Before = Doc;
		Error.Reset();
		EvsMoreExpectRefused(*this, TEXT("(b) 無い山地"), EvsWorldEdit::MoveMountain(Doc, TEXT("MTN-999999"), FVector2D::ZeroVector, 0.0, Error), Error, Doc, Before);
		Error.Reset();
		EvsMoreExpectRefused(*this, TEXT("(b) 世界の外の山地"), EvsWorldEdit::MoveMountain(Doc, TEXT("MTN-000090"), FVector2D(3000.0, 0.0), 0.0, Error), Error, Doc, Before);
		Error.Reset();
		EvsMoreExpectRefused(*this, TEXT("(b) 無い森"), EvsWorldEdit::MoveForest(Doc, TEXT("FOR-999999"), FVector2D::ZeroVector, 0.0, Error), Error, Doc, Before);
		Error.Reset();
		EvsMoreExpectRefused(*this, TEXT("(b) 世界の外の森"), EvsWorldEdit::MoveForest(Doc, TEXT("FOR-000091"), FVector2D(0.0, -2500.0), 0.0, Error), Error, Doc, Before);
	}

	// (c) 中継点と橋の固定点を動かす。
	{
		FString Error;
		TestTrue(TEXT("(c) 0 番目の中継点を動かせる"), EvsWorldEdit::MoveWaypoint(Doc, Fx.Connection, 0, FVector2D(-350.0, 150.0), Error));
		TestTrue(TEXT("(c) 橋の固定点（-2）を動かせる"), EvsWorldEdit::MoveWaypoint(Doc, Fx.Connection, -2, FVector2D(20.0, 30.0), Error));
		const FEvsConnectionDef* Con = Doc.Roads.Connections.FindByPredicate([&Fx](const FEvsConnectionDef& C) { return C.Id == Fx.Connection; });
		if (TestNotNull(TEXT("(c) 接続がある"), Con))
		{
			TestTrue(TEXT("(c) 中継点が変わる"), Con->Waypoints[0] == FVector2D(-350.0, 150.0));
			TestTrue(TEXT("(c) もう一方の中継点は変わらない"), Con->Waypoints[1] == FVector2D(400.0, -100.0));
			TestTrue(TEXT("(c) 橋の固定点が変わる"), Con->BridgeAt == FVector2D(20.0, 30.0));
		}
		EvsMoreValid(*this, TEXT("(c) 中継点を動かした後"), Doc);

		const FEvsWorldDoc Before = Doc;
		Error.Reset();
		EvsMoreExpectRefused(*this, TEXT("(c) 無い接続"), EvsWorldEdit::MoveWaypoint(Doc, TEXT("CON-999999"), 0, FVector2D::ZeroVector, Error), Error, Doc, Before);
		Error.Reset();
		EvsMoreExpectRefused(*this, TEXT("(c) 範囲外の添字（2）"), EvsWorldEdit::MoveWaypoint(Doc, Fx.Connection, 2, FVector2D::ZeroVector, Error), Error, Doc, Before);
		Error.Reset();
		EvsMoreExpectRefused(*this, TEXT("(c) 範囲外の添字（-1）"), EvsWorldEdit::MoveWaypoint(Doc, Fx.Connection, -1, FVector2D::ZeroVector, Error), Error, Doc, Before);
		Error.Reset();
		EvsMoreExpectRefused(*this, TEXT("(c) 世界の外の中継点"), EvsWorldEdit::MoveWaypoint(Doc, Fx.Connection, 1, FVector2D(5000.0, 0.0), Error), Error, Doc, Before);

		// 橋の固定点が無い接続では、-2 を断る。
		FEvsWorldDoc NoBridge = Doc;
		NoBridge.Roads.Connections[0].HasBridgeAt = false;
		const FEvsWorldDoc NoBridgeBefore = NoBridge;
		Error.Reset();
		EvsMoreExpectRefused(*this, TEXT("(c) 橋の固定点が無い接続の -2"), EvsWorldEdit::MoveWaypoint(NoBridge, Fx.Connection, -2, FVector2D::ZeroVector, Error), Error, NoBridge, NoBridgeBefore);
	}

	// (d) 保護範囲の頂点を動かす。自分と交わる動かし方は断る。
	{
		FString Error;
		TestTrue(TEXT("(d) 頂点を動かせる"), EvsWorldEdit::MoveProtectVertex(Doc, TEXT("PRT-000092"), 2, FVector2D(80.0, 70.0), Error));
		TestTrue(TEXT("(d) 頂点が変わる"), Doc.Protect.Areas[0].Polygon[2] == FVector2D(80.0, 70.0));
		TestTrue(TEXT("(d) ほかの頂点は変わらない"), Doc.Protect.Areas[0].Polygon[0] == FVector2D(10.0, 10.0));
		EvsMoreValid(*this, TEXT("(d) 頂点を動かした後"), Doc);

		const FEvsWorldDoc Before = Doc;
		Error.Reset();
		// 頂点 0 を、頂点 1-2 の辺の向こうへ出すと、辺 3-0 と辺 1-2 が交差する（蝶ネクタイ）。
		EvsMoreExpectRefused(*this, TEXT("(d) 自分と交わる"), EvsWorldEdit::MoveProtectVertex(Doc, TEXT("PRT-000092"), 0, FVector2D(100.0, 40.0), Error), Error, Doc, Before);
		Error.Reset();
		EvsMoreExpectRefused(*this, TEXT("(d) 無い保護範囲"), EvsWorldEdit::MoveProtectVertex(Doc, TEXT("PRT-999999"), 0, FVector2D::ZeroVector, Error), Error, Doc, Before);
		Error.Reset();
		EvsMoreExpectRefused(*this, TEXT("(d) 範囲外の添字"), EvsWorldEdit::MoveProtectVertex(Doc, TEXT("PRT-000092"), 4, FVector2D::ZeroVector, Error), Error, Doc, Before);
		Error.Reset();
		EvsMoreExpectRefused(*this, TEXT("(d) 世界の外"), EvsWorldEdit::MoveProtectVertex(Doc, TEXT("PRT-000092"), 0, FVector2D(0.0, 9000.0), Error), Error, Doc, Before);
	}

	// (e) 山地・森・保護範囲を消す。無い ID は断る。ID は再利用されない。
	{
		FString Error;
		TestTrue(TEXT("(e) 山地を消せる"), EvsWorldEdit::RemoveMountain(Doc, TEXT("MTN-000090"), Error));
		TestTrue(TEXT("(e) 森を消せる"), EvsWorldEdit::RemoveForest(Doc, TEXT("FOR-000091"), Error));
		TestTrue(TEXT("(e) 保護範囲を消せる"), EvsWorldEdit::RemoveProtectArea(Doc, TEXT("PRT-000092"), Error));
		TestEqual(TEXT("(e) 山地が無い"), Doc.Sketch.Mountains.Num(), 0);
		TestEqual(TEXT("(e) 森が無い"), Doc.Sketch.Forests.Num(), 0);
		TestEqual(TEXT("(e) 保護範囲が無い"), Doc.Protect.Areas.Num(), 0);
		EvsMoreValid(*this, TEXT("(e) 消した後"), Doc);

		const FEvsWorldDoc Before = Doc;
		Error.Reset();
		EvsMoreExpectRefused(*this, TEXT("(e) 消した山地をもう一度"), EvsWorldEdit::RemoveMountain(Doc, TEXT("MTN-000090"), Error), Error, Doc, Before);
		Error.Reset();
		EvsMoreExpectRefused(*this, TEXT("(e) 消した森をもう一度"), EvsWorldEdit::RemoveForest(Doc, TEXT("FOR-000091"), Error), Error, Doc, Before);
		Error.Reset();
		EvsMoreExpectRefused(*this, TEXT("(e) 消した保護範囲をもう一度"), EvsWorldEdit::RemoveProtectArea(Doc, TEXT("PRT-000092"), Error), Error, Doc, Before);
	}

	// (f) 建物を複製する：新しい ID・同じ種類・Manual・ずらした町座標。
	{
		const FEvsBuildingDef* Source = Doc.FindBuilding(Fx.Building);
		if (TestNotNull(TEXT("(f) 複製元がある"), Source))
		{
			const FEvsBuildingDef SourceCopy = *Source;
			FString NewId, Error;
			TestTrue(TEXT("(f) 複製できる"), EvsWorldEdit::DuplicateBuilding(Doc, Fx.Building, FVector2D(0.0, 30.0), NewId, Error));
			TestTrue(TEXT("(f) 新しい ID が付く"), !NewId.IsEmpty() && NewId != Fx.Building);
			const FEvsBuildingDef* Copy = Doc.FindBuilding(NewId);
			if (TestNotNull(TEXT("(f) 複製がある"), Copy))
			{
				TestTrue(TEXT("(f) 種類が同じ"), Copy->Type == SourceCopy.Type);
				TestTrue(TEXT("(f) 配置が Manual"), Copy->Placement == EEvsPlacement::Manual);
				TestTrue(TEXT("(f) 町座標がずれる"), Copy->LocalPos == EvsWorldDocOps::QuantizePoint(SourceCopy.LocalPos + FVector2D(0.0, 30.0)));
			}
			const FEvsBuildingDef* Original = Doc.FindBuilding(Fx.Building);
			if (TestNotNull(TEXT("(f) 複製元が残る"), Original))
			{
				TestTrue(TEXT("(f) 複製元の位置は変わらない"), Original->LocalPos == SourceCopy.LocalPos);
			}
			EvsMoreValid(*this, TEXT("(f) 複製した後"), Doc);

			const FEvsWorldDoc Before = Doc;
			FString Ignored;
			Error.Reset();
			EvsMoreExpectRefused(*this, TEXT("(f) 元の建物と重なる位置"), EvsWorldEdit::DuplicateBuilding(Doc, Fx.Building, FVector2D(0.0, 0.0), Ignored, Error), Error, Doc, Before);
			Error.Reset();
			EvsMoreExpectRefused(*this, TEXT("(f) 町の外へはみ出す位置"), EvsWorldEdit::DuplicateBuilding(Doc, Fx.Building, FVector2D(500.0, 0.0), Ignored, Error), Error, Doc, Before);
			Error.Reset();
			EvsMoreExpectRefused(*this, TEXT("(f) 無い建物"), EvsWorldEdit::DuplicateBuilding(Doc, TEXT("BLD-999999"), FVector2D(0.0, 30.0), Ignored, Error), Error, Doc, Before);
		}
	}
	return true;
}

// 世界固定にする・解除する、町を再レイアウトする（一覧の右クリックのメニュー。DEC-146）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldEditFixAndRelayoutTest, "Evs.Core.WorldEdit.FixAndRelayout", EvsMoreTestFlags)
bool FEvsWorldEditFixAndRelayoutTest::RunTest(const FString& Parameters)
{
	FEvsMoreFixture Fx;
	if (!EvsMoreMakeFixture(*this, Fx))
	{
		return false;
	}
	FEvsWorldDoc& Doc = Fx.Doc;
	FString Error;
	const FEvsBuildingDef Source = *Doc.FindBuilding(Fx.Building);

	// 世界固定にすると、世界座標が今の位置になる。町を動かしても世界の位置は変わらない。
	TestTrue(TEXT("世界固定にできる"), EvsWorldEdit::SetBuildingWorldFixed(Doc, Fx.Building, true, Error));
	const FEvsTownDef* Town = Doc.FindTown(Fx.TownA);
	const FEvsBuildingDef* Fixed = Doc.FindBuilding(Fx.Building);
	if (TestNotNull(TEXT("建物がある"), Fixed) && TestNotNull(TEXT("町がある"), Town))
	{
		TestTrue(TEXT("配置が世界固定"), Fixed->Placement == EEvsPlacement::WorldFixed);
		TestTrue(TEXT("世界座標が今の位置"), FVector2D::Distance(Fixed->WorldPos, EvsWorldDocOps::TownToWorld(*Town, Source.LocalPos)) < 0.2);
	}
	EvsMoreValid(*this, TEXT("世界固定にした後"), Doc);
	{
		const FEvsWorldDoc Before = Doc;
		Error.Reset();
		EvsMoreExpectRefused(*this, TEXT("もう世界固定の建物を固定する"), EvsWorldEdit::SetBuildingWorldFixed(Doc, Fx.Building, true, Error), Error, Doc, Before);
		Error.Reset();
		EvsMoreExpectRefused(*this, TEXT("無い建物"), EvsWorldEdit::SetBuildingWorldFixed(Doc, TEXT("BLD-999999"), true, Error), Error, Doc, Before);
	}
	// 解除すると、町座標が元の位置に戻り、手置きになる。
	TestTrue(TEXT("世界固定を解除できる"), EvsWorldEdit::SetBuildingWorldFixed(Doc, Fx.Building, false, Error));
	const FEvsBuildingDef* Back = Doc.FindBuilding(Fx.Building);
	if (TestNotNull(TEXT("解除した建物がある"), Back))
	{
		TestTrue(TEXT("配置が手置き"), Back->Placement == EEvsPlacement::Manual);
		TestTrue(TEXT("町座標が元の位置"), FVector2D::Distance(Back->LocalPos, Source.LocalPos) < 0.2);
		TestTrue(TEXT("向きが元の向き"), FMath::Abs(FMath::FindDeltaAngleDegrees(Back->LocalYawDeg, Source.LocalYawDeg)) < 0.2);
	}

	// 再レイアウト：補完すると自動の建物ができる。再レイアウトすると、手置きの建物だけが残る。
	EvsWorldComplete::Complete(Doc);
	const FEvsTownDef* Completed = Doc.FindTown(Fx.TownA);
	TestTrue(TEXT("補完すると自動の建物がある"), Completed && Completed->Buildings.ContainsByPredicate([](const FEvsBuildingDef& B) { return B.Placement == EEvsPlacement::Auto; }));
	TestTrue(TEXT("町を再レイアウトできる"), EvsWorldEdit::RelayoutTown(Doc, Fx.TownA, Error));
	const FEvsTownDef* Relaid = Doc.FindTown(Fx.TownA);
	if (TestNotNull(TEXT("再レイアウトした町がある"), Relaid))
	{
		TestTrue(TEXT("自動の建物と街路を捨てる"), Relaid->Streets.Num() == 0 && !Relaid->Buildings.ContainsByPredicate([](const FEvsBuildingDef& B) { return B.Placement == EEvsPlacement::Auto; }));
		TestTrue(TEXT("手置きの建物は残る"), Relaid->Buildings.ContainsByPredicate([&Fx](const FEvsBuildingDef& B) { return B.Id == Fx.Building; }));
	}
	EvsMoreValid(*this, TEXT("再レイアウトした後"), Doc);
	{
		const FEvsWorldDoc Before = Doc;
		Error.Reset();
		EvsMoreExpectRefused(*this, TEXT("無い町の再レイアウト"), EvsWorldEdit::RelayoutTown(Doc, TEXT("TWN-999999"), Error), Error, Doc, Before);
	}
	return true;
}

// 保護範囲を足す・決まりを変える、川の幅と深さを変える（DEC-147）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldEditProtectRiverTest, "Evs.Core.WorldEdit.ProtectAndRiver", EvsMoreTestFlags)
bool FEvsWorldEditProtectRiverTest::RunTest(const FString& Parameters)
{
	FEvsMoreFixture Fx;
	if (!EvsMoreMakeFixture(*this, Fx))
	{
		return false;
	}
	FEvsWorldDoc& Doc = Fx.Doc;
	FEvsRiverDef River;
	River.Id = TEXT("RIV-000093");
	River.Points = { FVector2D(0.0, -1800.0), FVector2D(0.0, 1800.0) };
	Doc.Sketch.Rivers.Add(River);
	FString Error, AreaId;

	const int32 AreasBefore = Doc.Protect.Areas.Num();
	TestTrue(TEXT("保護範囲を足せる"), EvsWorldEdit::AddProtectArea(Doc, { FVector2D(1200.0, 1200.0), FVector2D(1240.0, 1200.0), FVector2D(1240.0, 1240.0), FVector2D(1200.0, 1240.0) }, AreaId, Error));
	TestEqual(TEXT("保護範囲が 1 つ増える"), Doc.Protect.Areas.Num(), AreasBefore + 1);
	const FEvsProtectArea* Added = Doc.Protect.Areas.FindByPredicate([&AreaId](const FEvsProtectArea& A) { return A.Id == AreaId; });
	TestTrue(TEXT("足した保護範囲は、4 つの決まりがすべて真"), Added && Added->KeepTerrain && Added->NoRoad && Added->NoVegetation && Added->NoBuilding);
	EvsMoreValid(*this, TEXT("保護範囲を足した後"), Doc);
	{
		const FEvsWorldDoc Before = Doc;
		FString Ignored;
		Error.Reset();
		EvsMoreExpectRefused(*this, TEXT("頂点が 2 つ"), EvsWorldEdit::AddProtectArea(Doc, { FVector2D(0.0, 0.0), FVector2D(10.0, 0.0) }, Ignored, Error), Error, Doc, Before);
		Error.Reset();
		EvsMoreExpectRefused(*this, TEXT("自分と交わる多角形"), EvsWorldEdit::AddProtectArea(Doc, { FVector2D(1300.0, 1300.0), FVector2D(1340.0, 1340.0), FVector2D(1340.0, 1300.0), FVector2D(1300.0, 1340.0) }, Ignored, Error), Error, Doc, Before);
		Error.Reset();
		EvsMoreExpectRefused(*this, TEXT("世界の外"), EvsWorldEdit::AddProtectArea(Doc, { FVector2D(5000.0, 0.0), FVector2D(5040.0, 0.0), FVector2D(5040.0, 40.0) }, Ignored, Error), Error, Doc, Before);
	}
	EvsWorldEdit::FProtectSettings Settings;
	Settings.NoRoad = false;
	TestTrue(TEXT("保護範囲の決まりを変えられる"), EvsWorldEdit::SetProtectArea(Doc, AreaId, Settings, Error));
	Added = Doc.Protect.Areas.FindByPredicate([&AreaId](const FEvsProtectArea& A) { return A.Id == AreaId; });
	TestTrue(TEXT("変えた決まりだけ変わる"), Added && !Added->NoRoad && Added->KeepTerrain && Added->NoBuilding);

	TestTrue(TEXT("川の幅と深さを変えられる"), EvsWorldEdit::SetRiver(Doc, River.Id, 30.0, 4.0, Error));
	const FEvsRiverDef* Changed = Doc.Sketch.Rivers.FindByPredicate([](const FEvsRiverDef& R) { return R.Id == TEXT("RIV-000093"); });
	TestTrue(TEXT("川の幅と深さが変わる"), Changed && FMath::IsNearlyEqual(Changed->WidthM, 30.0) && FMath::IsNearlyEqual(Changed->DepthM, 4.0));
	{
		const FEvsWorldDoc Before = Doc;
		Error.Reset();
		EvsMoreExpectRefused(*this, TEXT("幅が 6m より狭い"), EvsWorldEdit::SetRiver(Doc, River.Id, 5.0, TOptional<double>(), Error), Error, Doc, Before);
		Error.Reset();
		EvsMoreExpectRefused(*this, TEXT("深さが 6m より深い"), EvsWorldEdit::SetRiver(Doc, River.Id, TOptional<double>(), 7.0, Error), Error, Doc, Before);
		Error.Reset();
		EvsMoreExpectRefused(*this, TEXT("無い川"), EvsWorldEdit::SetRiver(Doc, TEXT("RIV-999999"), 20.0, TOptional<double>(), Error), Error, Doc, Before);
		Error.Reset();
		EvsMoreExpectRefused(*this, TEXT("無い保護範囲"), EvsWorldEdit::SetProtectArea(Doc, TEXT("PRT-999999"), Settings, Error), Error, Doc, Before);
	}
	return true;
}

// 計画ハッシュは、町や道に届かない山地・森・保護範囲の変更でも変わる（「生成物が古い」を見落とさない。DEC-151）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPlanHashInputsTest, "Evs.Core.WorldGen.PlanHashInputs", EvsMoreTestFlags)
bool FEvsPlanHashInputsTest::RunTest(const FString& Parameters)
{
	FEvsMoreFixture Fx;
	if (!EvsMoreMakeFixture(*this, Fx))
	{
		return false;
	}
	FEvsWorldDoc& Doc = Fx.Doc;
	EvsWorldComplete::Complete(Doc);
	const FString Base = EvsWorldGen::PlanHash(EvsWorldGen::BuildPlan(Doc));
	TestEqual(TEXT("同じ文書なら、計画ハッシュは同じ"), EvsWorldGen::PlanHash(EvsWorldGen::BuildPlan(Doc)), Base);
	auto Changed = [&](const TCHAR* What, TFunctionRef<void(FEvsWorldDoc&)> Edit)
	{
		FEvsWorldDoc Copy = Doc;
		Edit(Copy);
		TestNotEqual(FString::Printf(TEXT("%s を変えると、計画ハッシュが変わる"), What), EvsWorldGen::PlanHash(EvsWorldGen::BuildPlan(Copy)), Base);
	};
	Changed(TEXT("町から遠い山地の高さ"), [](FEvsWorldDoc& D) { D.Sketch.Mountains[0].PeakHeightM += 50.0; });
	Changed(TEXT("森の密度"), [](FEvsWorldDoc& D) { D.Sketch.Forests[0].Density = 0.3; });
	Changed(TEXT("保護範囲の決まり"), [](FEvsWorldDoc& D) { D.Protect.Areas[0].NoVegetation = false; });
	Changed(TEXT("世界の種"), [](FEvsWorldDoc& D) { D.World.Seed += 1; });
	return true;
}

// 門を付け直す・世界の種を変える（DEC-152）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldEditGatesSeedTest, "Evs.Core.WorldEdit.GatesAndSeed", EvsMoreTestFlags)
bool FEvsWorldEditGatesSeedTest::RunTest(const FString& Parameters)
{
	FEvsMoreFixture Fx;
	if (!EvsMoreMakeFixture(*this, Fx))
	{
		return false;
	}
	FEvsWorldDoc& Doc = Fx.Doc;
	EvsWorldComplete::Complete(Doc);
	FEvsTownDef* Town = Doc.FindTown(Fx.TownA);
	if (!TestTrue(TEXT("町 A に門がある"), Town && Town->Gates.Num() == 1))
	{
		return false;
	}
	// 門を、方位から 40 度ずらして固定する（補完しても動かない）。
	Town->Gates[0].AngleDeg = 40.0;
	Town->Gates[0].AngleFixed = true;
	EvsWorldComplete::Complete(Doc);
	TestTrue(TEXT("固定の門は、補完しても動かない"), FMath::IsNearlyEqual(Doc.FindTown(Fx.TownA)->Gates[0].AngleDeg, 40.0, 0.01));
	FString Error;
	TestTrue(TEXT("門を付け直せる"), EvsWorldEdit::ResetGates(Doc, Fx.TownA, Error));
	EvsWorldComplete::Complete(Doc);
	const FEvsTownDef* After = Doc.FindTown(Fx.TownA);
	if (TestTrue(TEXT("付け直した後も門がある"), After && After->Gates.Num() == 1))
	{
		// 町 A (-800, 0) から町 B (800, 0) への方位は 0 度（町は回していない）。
		TestTrue(FString::Printf(TEXT("門が相手の町への方位に向く（%.1f 度）"), After->Gates[0].AngleDeg), FMath::Abs(FMath::FindDeltaAngleDegrees(After->Gates[0].AngleDeg, 0.0)) < 1.0);
		TestFalse(TEXT("付け直した門は固定ではない"), After->Gates[0].AngleFixed);
		TestTrue(TEXT("手置きの建物は残る"), After->Buildings.ContainsByPredicate([&Fx](const FEvsBuildingDef& B) { return B.Id == Fx.Building; }));
	}
	EvsMoreValid(*this, TEXT("門を付け直した後"), Doc);
	{
		const FEvsWorldDoc Before = Doc;
		Error.Reset();
		EvsMoreExpectRefused(*this, TEXT("無い町の門"), EvsWorldEdit::ResetGates(Doc, TEXT("TWN-999999"), Error), Error, Doc, Before);
	}

	const int64 OldSeed = Doc.World.Seed;
	const FString OldHash = EvsWorldGen::PlanHash(EvsWorldGen::BuildPlan(Doc));
	TestTrue(TEXT("世界の種を変えられる"), EvsWorldEdit::SetWorldSeed(Doc, OldSeed + 7, Error));
	TestEqual(TEXT("世界の種が変わる"), Doc.World.Seed, OldSeed + 7);
	TestNotEqual(TEXT("世界の種を変えると、計画ハッシュが変わる"), EvsWorldGen::PlanHash(EvsWorldGen::BuildPlan(Doc)), OldHash);
	{
		const FEvsWorldDoc Before = Doc;
		Error.Reset();
		EvsMoreExpectRefused(*this, TEXT("同じ種"), EvsWorldEdit::SetWorldSeed(Doc, Doc.World.Seed, Error), Error, Doc, Before);
		Error.Reset();
		EvsMoreExpectRefused(*this, TEXT("0 の種"), EvsWorldEdit::SetWorldSeed(Doc, 0, Error), Error, Doc, Before);
	}
	return true;
}

// 四角い範囲の部分ハッシュ（DEC-159）：範囲の外の山を動かしても変わらず、範囲の中に建物を足すと変わる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPlanHashRectTest, "Evs.Core.WorldGen.PlanHashRect", EvsMoreTestFlags)
bool FEvsPlanHashRectTest::RunTest(const FString& Parameters)
{
	FEvsMoreFixture Fx;
	if (!EvsMoreMakeFixture(*this, Fx))
	{
		return false;
	}
	FEvsWorldDoc& Doc = Fx.Doc;
	EvsWorldComplete::Complete(Doc);
	const FEvsTownDef* Town = Doc.FindTown(Fx.TownA);	// (-800, 0)・半径 100。山は (0, -1000)
	const FBox2D Rect = FBox2D(Town->Center, Town->Center).ExpandBy(Town->RadiusM + 20.0);
	const FString Base = EvsWorldGen::PlanHashInRect(Doc, EvsWorldGen::BuildPlan(Doc), Rect);
	TestEqual(TEXT("同じ文書なら、範囲の部分ハッシュは同じ"), EvsWorldGen::PlanHashInRect(Doc, EvsWorldGen::BuildPlan(Doc), Rect), Base);
	{
		FEvsWorldDoc Far = Doc;
		Far.Sketch.Mountains[0].Center += FVector2D(200.0, -300.0);	// 町 A から遠ざける向き
		TestEqual(TEXT("範囲の外の山を動かしても、範囲の部分ハッシュは変わらない"), EvsWorldGen::PlanHashInRect(Far, EvsWorldGen::BuildPlan(Far), Rect), Base);
		TestNotEqual(TEXT("（全体の計画ハッシュは変わる）"), EvsWorldGen::PlanHash(EvsWorldGen::BuildPlan(Far)), EvsWorldGen::PlanHash(EvsWorldGen::BuildPlan(Doc)));
	}
	{
		FEvsWorldDoc Near = Doc;
		FString NewId, Error;
		FVector2D Spot;
		const bool bFree = EvsWorldEdit::FindFreeSpot(Near, Fx.TownA, EEvsBuildingType::House, Spot);
		if (TestTrue(TEXT("町 A に空き地がある"), bFree) && TestTrue(TEXT("町 A に建物を足せる"), EvsWorldEdit::AddBuilding(Near, Fx.TownA, EEvsBuildingType::House, Spot, 0.0, NewId, Error)))
		{
			TestNotEqual(TEXT("範囲の中に建物を足すと、範囲の部分ハッシュが変わる"), EvsWorldGen::PlanHashInRect(Near, EvsWorldGen::BuildPlan(Near), Rect), Base);
		}
	}
	return true;
}

// 中継点を足す・消す、橋の位置を固定する・外す（DEC-165）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldEditWaypointsTest, "Evs.Core.WorldEdit.Waypoints", EvsMoreTestFlags)
bool FEvsWorldEditWaypointsTest::RunTest(const FString& Parameters)
{
	FEvsMoreFixture Fx;
	if (!EvsMoreMakeFixture(*this, Fx))
	{
		return false;
	}
	FEvsWorldDoc& Doc = Fx.Doc;
	FString Error;
	auto Con = [&]() { return Doc.Roads.Connections.FindByPredicate([&Fx](const FEvsConnectionDef& C) { return C.Id == Fx.Connection; }); };
	const int32 Before = Con()->Waypoints.Num();	// 準備で 2 点
	TestTrue(TEXT("中継点を真ん中へ足せる"), EvsWorldEdit::AddWaypoint(Doc, Fx.Connection, 1, FVector2D(0.0, 50.0), Error));
	TestTrue(TEXT("中継点が 1 つ増え、足した位置に入る"), Con()->Waypoints.Num() == Before + 1 && Con()->Waypoints[1] == FVector2D(0.0, 50.0));
	TestTrue(TEXT("中継点を消せる"), EvsWorldEdit::RemoveWaypoint(Doc, Fx.Connection, 1, Error));
	TestEqual(TEXT("中継点が元の数に戻る"), Con()->Waypoints.Num(), Before);
	{
		const FEvsWorldDoc Saved = Doc;
		Error.Reset();
		EvsMoreExpectRefused(*this, TEXT("範囲の外の位置へ足す"), EvsWorldEdit::AddWaypoint(Doc, Fx.Connection, 9, FVector2D(0.0, 0.0), Error), Error, Doc, Saved);
		Error.Reset();
		EvsMoreExpectRefused(*this, TEXT("世界の外へ足す"), EvsWorldEdit::AddWaypoint(Doc, Fx.Connection, 0, FVector2D(9000.0, 0.0), Error), Error, Doc, Saved);
		Error.Reset();
		EvsMoreExpectRefused(*this, TEXT("無い中継点を消す"), EvsWorldEdit::RemoveWaypoint(Doc, Fx.Connection, 7, Error), Error, Doc, Saved);
		Error.Reset();
		EvsMoreExpectRefused(*this, TEXT("無い接続"), EvsWorldEdit::AddWaypoint(Doc, TEXT("CON-999999"), 0, FVector2D(0.0, 0.0), Error), Error, Doc, Saved);
	}
	for (int32 I = Con()->Waypoints.Num(); I < 8; ++I)
	{
		EvsWorldEdit::AddWaypoint(Doc, Fx.Connection, I, FVector2D(-300.0 + I * 60.0, 120.0), Error);
	}
	{
		const FEvsWorldDoc Saved = Doc;
		Error.Reset();
		EvsMoreExpectRefused(*this, TEXT("9 点目の中継点"), EvsWorldEdit::AddWaypoint(Doc, Fx.Connection, 0, FVector2D(0.0, 0.0), Error), Error, Doc, Saved);
	}
	TestTrue(TEXT("橋の固定を外せる"), EvsWorldEdit::SetBridgeAt(Doc, Fx.Connection, TOptional<FVector2D>(), Error) && !Con()->HasBridgeAt);
	{
		const FEvsWorldDoc Saved = Doc;
		Error.Reset();
		EvsMoreExpectRefused(*this, TEXT("固定していない橋を外す"), EvsWorldEdit::SetBridgeAt(Doc, Fx.Connection, TOptional<FVector2D>(), Error), Error, Doc, Saved);
	}
	TestTrue(TEXT("橋の位置を固定できる"), EvsWorldEdit::SetBridgeAt(Doc, Fx.Connection, FVector2D(10.0, 0.0), Error) && Con()->HasBridgeAt && Con()->BridgeAt == FVector2D(10.0, 0.0));
	EvsMoreValid(*this, TEXT("中継点と橋の操作の後"), Doc);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
