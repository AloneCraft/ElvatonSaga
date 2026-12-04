// 町の街路と区画（G4）の試験。文書を作って EvsTownLayout を呼ぶだけで、ワールドやファイルに触れない。
#include "Misc/AutomationTest.h"
#include "HAL/PlatformTime.h"
#include "EvsWorldDoc.h"
#include "EvsTownLayout.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsLayTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	// ---- 試験用の幾何（EvsTownLayout.cpp とは別に書く） ----
	struct FEvsLayTestRect
	{
		FVector2D C;
		FVector2D F;	// 正面の向き
		FVector2D W;	// 幅の向き
		double HF = 0.0;
		double HW = 0.0;
	};

	FVector2D EvsLayTestDir(double Deg)
	{
		const double Rad = FMath::DegreesToRadians(Deg);
		return FVector2D(FMath::Cos(Rad), FMath::Sin(Rad));
	}

	FEvsLayTestRect EvsLayTestMakeRect(const FEvsLayoutBuilding& B, double Margin)
	{
		const FVector Size = EvsWorldDocOps::BuildingSizeM(B.Type);	// （幅, 奥行, 高さ）
		FEvsLayTestRect R;
		R.C = B.LocalPos;
		R.F = EvsLayTestDir(B.LocalYawDeg);
		R.W = FVector2D(-R.F.Y, R.F.X);
		R.HF = Size.Y * 0.5 + Margin;
		R.HW = Size.X * 0.5 + Margin;
		return R;
	}

	bool EvsLayTestOverlap(const FEvsLayTestRect& A, const FEvsLayTestRect& B)
	{
		const FVector2D Axes[4] = { A.F, A.W, B.F, B.W };
		for (const FVector2D& Axis : Axes)
		{
			const double Dist = FMath::Abs(FVector2D::DotProduct(B.C - A.C, Axis));
			const double RA = A.HF * FMath::Abs(FVector2D::DotProduct(A.F, Axis)) + A.HW * FMath::Abs(FVector2D::DotProduct(A.W, Axis));
			const double RB = B.HF * FMath::Abs(FVector2D::DotProduct(B.F, Axis)) + B.HW * FMath::Abs(FVector2D::DotProduct(B.W, Axis));
			if (Dist >= RA + RB - 1e-9)
			{
				return false;
			}
		}
		return true;
	}

	double EvsLayTestPointSeg(const FVector2D& P, const FVector2D& A, const FVector2D& B)
	{
		const FVector2D AB = B - A;
		const double L2 = AB.SizeSquared();
		const double T = L2 < 1e-18 ? 0.0 : FMath::Clamp(FVector2D::DotProduct(P - A, AB) / L2, 0.0, 1.0);
		return FVector2D::Distance(P, A + AB * T);
	}

	double EvsLayTestPolylineDist(const FVector2D& P, const TArray<FVector2D>& Pts)
	{
		double Best = TNumericLimits<double>::Max();
		for (int32 I = 0; I + 1 < Pts.Num(); ++I)
		{
			Best = FMath::Min(Best, EvsLayTestPointSeg(P, Pts[I], Pts[I + 1]));
		}
		return Best;
	}

	// 長方形の縁を 0.5m ごとに標本にとる。
	TArray<FVector2D> EvsLayTestBoundary(const FEvsLayTestRect& R)
	{
		const FVector2D Corners[4] = {
			R.C + R.F * R.HF + R.W * R.HW, R.C + R.F * R.HF - R.W * R.HW,
			R.C - R.F * R.HF - R.W * R.HW, R.C - R.F * R.HF + R.W * R.HW };
		TArray<FVector2D> Out;
		for (int32 E = 0; E < 4; ++E)
		{
			const FVector2D A = Corners[E];
			const FVector2D B = Corners[(E + 1) % 4];
			const int32 N = FMath::Max(1, FMath::CeilToInt(FVector2D::Distance(A, B) / 0.5));
			for (int32 K = 0; K < N; ++K)
			{
				Out.Add(A + (B - A) * (static_cast<double>(K) / N));
			}
		}
		return Out;
	}

	bool EvsLayTestInside(const FEvsLayTestRect& R, const FVector2D& P)
	{
		const FVector2D D = P - R.C;
		return FMath::Abs(FVector2D::DotProduct(D, R.F)) < R.HF - 1e-6 && FMath::Abs(FVector2D::DotProduct(D, R.W)) < R.HW - 1e-6;
	}

	// ---- 文書の作り ----
	// 町 A（原点）と、方位 BearingsDeg の向き 2000m 先にある相手の町、それぞれへの接続を作る。
	FEvsWorldDoc EvsLayTestMakeDoc(EEvsTownLayout Layout, double Radius, int32 House, int32 Shop, int32 Inn, int32 Temple, int32 Hall, const TArray<double>& BearingsDeg, double YawDeg = 0.0)
	{
		FEvsWorldDoc Doc;
		Doc.World.Seed = 1;
		FEvsTownDef A;
		A.Id = TEXT("TWN-000001");
		A.Center = FVector2D::ZeroVector;
		A.YawDeg = YawDeg;
		A.RadiusM = Radius;
		A.Layout = Layout;
		A.Seed = 1;
		A.BuildingQuota.Add(TEXT("House"), House);
		A.BuildingQuota.Add(TEXT("Shop"), Shop);
		A.BuildingQuota.Add(TEXT("Inn"), Inn);
		A.BuildingQuota.Add(TEXT("Temple"), Temple);
		A.BuildingQuota.Add(TEXT("Hall"), Hall);
		Doc.Towns.Add(A);
		for (int32 I = 0; I < BearingsDeg.Num(); ++I)
		{
			FEvsTownDef B;
			B.Id = FString::Printf(TEXT("TWN-%06d"), 100 + I);
			B.Center = EvsLayTestDir(BearingsDeg[I]) * 2000.0;
			Doc.Towns.Add(B);
			FEvsConnectionDef C;
			C.Id = FString::Printf(TEXT("CON-%06d"), I + 1);
			C.FromTown = A.Id;
			C.ToTown = B.Id;
			Doc.Roads.Connections.Add(C);
		}
		return Doc;
	}

	FEvsTownLayout EvsLayTestRun(const FEvsWorldDoc& Doc)
	{
		const FEvsTownDef& Town = Doc.Towns[0];
		return EvsTownLayout::Layout(Doc, Town, EvsTownLayout::ResolveGates(Doc, Town));
	}

	int32 EvsLayTestCount(const FEvsTownLayout& L, EEvsBuildingType Type, bool bManual)
	{
		int32 N = 0;
		for (const FEvsLayoutBuilding& B : L.Buildings)
		{
			N += (B.Type == Type && B.bManual == bManual) ? 1 : 0;
		}
		return N;
	}

	// 自動の建物の不変条件：重ならない・街路と広場に触れない・半径の内側・街路か広場に面する。
	// MaxFrontGapM：正面から街路・広場の縁までの上限。新しく置いた建物は 2m。補完で残した建物は、街路が付き直ると少し離れるので、入口の検査（CHK-06：扉の外 1.5m の点から縁まで 4m 以内）の上限 5.5m で見る。
	void EvsLayTestCheckBuildings(FAutomationTestBase& Test, const FString& Label, const FEvsTownLayout& L, double Radius, double MaxFrontGapM = 2.0)
	{
		const TArray<FEvsLayoutBuilding>& Bs = L.Buildings;
		for (int32 I = 0; I < Bs.Num(); ++I)
		{
			if (Bs[I].bManual)
			{
				continue;
			}
			const FEvsLayTestRect Own = EvsLayTestMakeRect(Bs[I], 0.0);
			const FEvsLayTestRect OwnMargin = EvsLayTestMakeRect(Bs[I], 1.5);
			const TArray<FVector2D> Boundary = EvsLayTestBoundary(Own);

			// 半径の内側。
			bool bInside = true;
			for (const FVector2D& P : Boundary)
			{
				bInside &= P.Size() <= Radius + 1e-6;
			}
			Test.TestTrue(FString::Printf(TEXT("%s：%s が半径の内側"), *Label, *Bs[I].Key), bInside);

			// 他の建物と、余白 1.5m を含めて重ならない。
			bool bFree = true;
			for (int32 J = 0; J < Bs.Num(); ++J)
			{
				if (J != I && EvsLayTestOverlap(OwnMargin, EvsLayTestMakeRect(Bs[J], 0.0)))
				{
					bFree = false;
				}
			}
			Test.TestTrue(FString::Printf(TEXT("%s：%s が他の建物と重ならない"), *Label, *Bs[I].Key), bFree);

			// 街路と広場に触れない。
			bool bClearOfStreets = true;
			double NearestEdge = TNumericLimits<double>::Max();
			for (const FEvsLayoutStreet& S : L.Streets)
			{
				for (const FVector2D& P : Boundary)
				{
					bClearOfStreets &= EvsLayTestPolylineDist(P, S.PointsLocal) >= S.WidthM * 0.5 - 1e-6;
				}
				// 街路の中心線が建物の中を通らない。
				for (int32 K = 0; K + 1 < S.PointsLocal.Num(); ++K)
				{
					const double Len = FVector2D::Distance(S.PointsLocal[K], S.PointsLocal[K + 1]);
					const int32 N = FMath::Max(1, FMath::CeilToInt(Len / 0.5));
					for (int32 M = 0; M <= N; ++M)
					{
						bClearOfStreets &= !EvsLayTestInside(Own, FMath::Lerp(S.PointsLocal[K], S.PointsLocal[K + 1], static_cast<double>(M) / N));
					}
				}
				// 正面の中央から街路の縁まで。
				const FVector2D Front = Own.C + Own.F * Own.HF;
				NearestEdge = FMath::Min(NearestEdge, EvsLayTestPolylineDist(Front, S.PointsLocal) - S.WidthM * 0.5);
			}
			Test.TestTrue(FString::Printf(TEXT("%s：%s が街路に触れない"), *Label, *Bs[I].Key), bClearOfStreets);

			bool bClearOfPlaza = true;
			double PlazaEdge;
			const FVector2D Front = Own.C + Own.F * Own.HF;
			if (L.Plaza.bCircle)
			{
				for (const FVector2D& P : Boundary)
				{
					bClearOfPlaza &= P.Size() >= L.Plaza.RadiusM - 1e-6;
				}
				PlazaEdge = Front.Size() - L.Plaza.RadiusM;
			}
			else
			{
				const FVector2D H = L.Plaza.HalfSizeM;
				for (const FVector2D& P : Boundary)
				{
					bClearOfPlaza &= !(FMath::Abs(P.X) < H.X - 1e-6 && FMath::Abs(P.Y) < H.Y - 1e-6);
				}
				const double DX = FMath::Max(FMath::Abs(Front.X) - H.X, 0.0);
				const double DY = FMath::Max(FMath::Abs(Front.Y) - H.Y, 0.0);
				PlazaEdge = FMath::Sqrt(DX * DX + DY * DY);
			}
			Test.TestTrue(FString::Printf(TEXT("%s：%s が広場に触れない"), *Label, *Bs[I].Key), bClearOfPlaza);

			// 正面が街路（または広場）の縁から 1.5〜2m にある（街路の縁から 2m 下げ、余白 1.5m は確保）。
			const double Edge = FMath::Min(NearestEdge, PlazaEdge);
			Test.TestTrue(FString::Printf(TEXT("%s：%s の正面が街路か広場に面する（%.2fm）"), *Label, *Bs[I].Key, Edge), Edge >= 1.5 - 1e-6 && Edge <= MaxFrontGapM + 1e-6);
		}
	}

	bool EvsLayTestSameLayout(const FEvsTownLayout& A, const FEvsTownLayout& B)
	{
		if (A.Streets.Num() != B.Streets.Num() || A.Buildings.Num() != B.Buildings.Num() || A.Gates.Num() != B.Gates.Num())
		{
			return false;
		}
		for (int32 I = 0; I < A.Streets.Num(); ++I)
		{
			if (A.Streets[I].Key != B.Streets[I].Key || A.Streets[I].PointsLocal != B.Streets[I].PointsLocal)
			{
				return false;
			}
		}
		for (int32 I = 0; I < A.Buildings.Num(); ++I)
		{
			if (A.Buildings[I].Key != B.Buildings[I].Key || A.Buildings[I].LocalPos != B.Buildings[I].LocalPos || A.Buildings[I].LocalYawDeg != B.Buildings[I].LocalYawDeg)
			{
				return false;
			}
		}
		return true;
	}

	int32 EvsLayTestCountKeyPrefix(const FEvsTownLayout& L, const TCHAR* Prefix)
	{
		int32 N = 0;
		for (const FEvsLayoutStreet& S : L.Streets)
		{
			N += S.Key.StartsWith(Prefix) ? 1 : 0;
		}
		return N;
	}

	const FEvsLayoutStreet* EvsLayTestFindStreet(const FEvsTownLayout& L, const FString& Key)
	{
		return L.Streets.FindByPredicate([&Key](const FEvsLayoutStreet& S) { return S.Key == Key; });
	}

	// 門の試験用：町 A（向き YawDeg）と、世界の方位 BearingWorldDeg にある相手の町 1 つ。保存された門を持たせられる。
	FEvsWorldDoc EvsLayTestGateDoc(double YawDeg, const TArray<double>& WorldBearings)
	{
		return EvsLayTestMakeDoc(EEvsTownLayout::Organic, 100.0, 4, 0, 0, 0, 0, WorldBearings, YawDeg);
	}

	void EvsLayTestStoreGate(FEvsWorldDoc& Doc, const TCHAR* GateId, const TCHAR* ConnectionId, double AngleDeg, bool bFixed)
	{
		FEvsGateDef G;
		G.Id = GateId;
		G.ConnectionId = ConnectionId;
		G.AngleDeg = AngleDeg;
		G.AngleFixed = bFixed;
		Doc.Towns[0].Gates.Add(G);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTownLayoutBasicTest, "Evs.Core.TownLayout.Basic", EvsLayTestFlags)
bool FEvsTownLayoutBasicTest::RunTest(const FString& Parameters)
{
	const TArray<double> TwoGates = { 30.0, 200.0 };

	// ---- 門 ----
	{
		// 新しい門：相手の町への方位（町座標）。町の向き 20 度なら、世界の方位 70 度は町座標で 50 度。
		FEvsWorldDoc Doc = EvsLayTestGateDoc(20.0, { 70.0 });
		TArray<FEvsLayoutGate> Gates = EvsTownLayout::ResolveGates(Doc, Doc.Towns[0]);
		if (TestEqual(TEXT("門：接続ごとに1つ"), Gates.Num(), 1))
		{
			TestEqual(TEXT("門：新しい門は方位（町座標）"), Gates[0].AngleDeg, 50.0, 1e-6);
			TestTrue(TEXT("門：新しい門の ID は空"), Gates[0].GateId.IsEmpty());
		}

		// 保存された角度が方位との差 45 度以内なら保持（20 度の差）。
		Doc = EvsLayTestGateDoc(0.0, { 70.0 });
		EvsLayTestStoreGate(Doc, TEXT("GAT-000010"), TEXT("CON-000001"), 50.0, false);
		Gates = EvsTownLayout::ResolveGates(Doc, Doc.Towns[0]);
		if (TestEqual(TEXT("門：保存あり"), Gates.Num(), 1))
		{
			TestEqual(TEXT("門：45度以内は保存角度のまま"), Gates[0].AngleDeg, 50.0, 1e-6);
			TestEqual(TEXT("門：保存された ID を引き継ぐ"), Gates[0].GateId, FString(TEXT("GAT-000010")));
		}

		// 45 度を超えたら方位へ付け直す（60 度の差）。
		Doc = EvsLayTestGateDoc(0.0, { 70.0 });
		EvsLayTestStoreGate(Doc, TEXT("GAT-000010"), TEXT("CON-000001"), 10.0, false);
		Gates = EvsTownLayout::ResolveGates(Doc, Doc.Towns[0]);
		if (TestEqual(TEXT("門：差が大きい"), Gates.Num(), 1))
		{
			TestEqual(TEXT("門：45度超は方位へ付け直す"), Gates[0].AngleDeg, 70.0, 1e-6);
		}

		// angleFixed は差が何度でも動かさない。
		Doc = EvsLayTestGateDoc(0.0, { 70.0 });
		EvsLayTestStoreGate(Doc, TEXT("GAT-000010"), TEXT("CON-000001"), 10.0, true);
		Gates = EvsTownLayout::ResolveGates(Doc, Doc.Towns[0]);
		if (TestEqual(TEXT("門：固定の門"), Gates.Num(), 1))
		{
			TestEqual(TEXT("門：angleFixed は動かさない"), Gates[0].AngleDeg, 10.0, 1e-6);
		}

		// 30 度未満に近い2つの門：接続IDの小さい方を動かさず、大きい方を 30 度まで離す。
		Doc = EvsLayTestGateDoc(0.0, { 100.0, 110.0 });
		Gates = EvsTownLayout::ResolveGates(Doc, Doc.Towns[0]);
		if (TestEqual(TEXT("門：2つ"), Gates.Num(), 2))
		{
			TestEqual(TEXT("門：並びは接続IDの昇順"), Gates[0].ConnectionId, FString(TEXT("CON-000001")));
			TestEqual(TEXT("門：小さい接続IDの門は動かない"), Gates[0].AngleDeg, 100.0, 1e-6);
			TestEqual(TEXT("門：大きい方は 30 度離れる"), Gates[1].AngleDeg, 130.0, 1e-6);
		}
	}

	// ---- 広場中心型 ----
	{
		for (const double Radius : { 60.0, 190.0, 300.0 })
		{
			const FEvsWorldDoc Doc = EvsLayTestMakeDoc(EEvsTownLayout::Organic, Radius, 0, 0, 0, 0, 0, TwoGates);
			const FEvsTownLayout L = EvsLayTestRun(Doc);
			TestTrue(TEXT("organic：円の広場"), L.Plaza.bCircle);
			TestEqual(FString::Printf(TEXT("organic R=%.0f：広場の半径 clamp(R×0.14,14,30)"), Radius), L.Plaza.RadiusM, FMath::Clamp(Radius * 0.14, 14.0, 30.0), 1e-9);
		}

		const FEvsWorldDoc Doc = EvsLayTestMakeDoc(EEvsTownLayout::Organic, 190.0, 20, 6, 2, 1, 1, TwoGates);
		const FEvsTownDef& Town = Doc.Towns[0];
		const TArray<FEvsLayoutGate> Gates = EvsTownLayout::ResolveGates(Doc, Town);
		const FEvsTownLayout L = EvsTownLayout::Layout(Doc, Town, Gates);

		// 各門に主街路が1本。広場の縁から円周の門まで。
		for (const FEvsLayoutGate& Gate : Gates)
		{
			const FEvsLayoutStreet* S = EvsLayTestFindStreet(L, FString(TEXT("MAIN/")) + Gate.ConnectionId);
			if (TestNotNull(TEXT("organic：門ごとに主街路"), S))
			{
				TestEqual(TEXT("organic：主街路の幅 8m"), S->WidthM, 8.0);
				TestEqual(TEXT("organic：主街路は2区間の折れ線"), S->PointsLocal.Num(), 3);
				TestEqual(TEXT("organic：主街路は広場の縁から"), S->PointsLocal[0].Size(), L.Plaza.RadiusM, 1e-6);
				const FVector2D End = S->PointsLocal.Last();
				TestEqual(TEXT("organic：主街路は円周の門で終わる（半径）"), End.Size(), Town.RadiusM, 1e-6);
				TestEqual(TEXT("organic：主街路は円周の門で終わる（角度）"), FMath::Abs(FRotator::NormalizeAxis(FMath::RadiansToDegrees(FMath::Atan2(End.Y, End.X)) - Gate.AngleDeg)), 0.0, 1e-6);
				const FVector2D World = EvsTownLayout::GateWorldPos(Town, Gate.AngleDeg);
				TestTrue(TEXT("organic：GateWorldPos が主街路の端（世界座標）に一致"), World.Equals(EvsWorldDocOps::TownToWorld(Town, End), 1e-6));
			}
		}
		// 放射路は合計 3 本（主街路 2 本 + 追加 1 本）。環状路は R ≥ 110 であり。
		TestEqual(TEXT("organic：主街路の数"), EvsLayTestCountKeyPrefix(L, TEXT("MAIN/")), 2);
		TestEqual(TEXT("organic：放射路の合計 3 本"), EvsLayTestCountKeyPrefix(L, TEXT("MAIN/")) + EvsLayTestCountKeyPrefix(L, TEXT("RADIAL-")), 3);
		const FEvsLayoutStreet* Ring = EvsLayTestFindStreet(L, TEXT("RING"));
		TestNotNull(TEXT("organic：R=190 は環状路あり"), Ring);
		if (Ring)
		{
			TestEqual(TEXT("organic：環状路は支街路の幅 5m"), Ring->WidthM, 5.0);
		}
		TestEqual(TEXT("organic：追加の放射路は支街路の幅 5m"), EvsLayTestFindStreet(L, TEXT("RADIAL-2")) ? EvsLayTestFindStreet(L, TEXT("RADIAL-2"))->WidthM : 0.0, 5.0);

		for (const double Radius : { 109.9, 110.0 })
		{
			const FEvsWorldDoc D2 = EvsLayTestMakeDoc(EEvsTownLayout::Organic, Radius, 3, 0, 0, 0, 0, TwoGates);
			const FEvsTownLayout L2 = EvsLayTestRun(D2);
			TestTrue(FString::Printf(TEXT("organic：環状路は R≥110 のときだけ（R=%.1f）"), Radius), (EvsLayTestFindStreet(L2, TEXT("RING")) != nullptr) == (Radius >= 110.0));
		}
		{
			// 門が 3 つ以上なら追加の放射路は作らない。
			const FEvsWorldDoc D3 = EvsLayTestMakeDoc(EEvsTownLayout::Organic, 120.0, 3, 0, 0, 0, 0, { 0.0, 120.0, 240.0, 300.0 });
			const FEvsTownLayout L3 = EvsLayTestRun(D3);
			TestEqual(TEXT("organic：門 4 つなら追加の放射路なし"), EvsLayTestCountKeyPrefix(L3, TEXT("RADIAL-")), 0);
		}

		// 区画：割り当てがすべて置かれる。
		TestEqual(TEXT("organic：民家 20"), EvsLayTestCount(L, EEvsBuildingType::House, false), 20);
		TestEqual(TEXT("organic：店 6"), EvsLayTestCount(L, EEvsBuildingType::Shop, false), 6);
		TestEqual(TEXT("organic：宿 2"), EvsLayTestCount(L, EEvsBuildingType::Inn, false), 2);
		TestEqual(TEXT("organic：神殿 1"), EvsLayTestCount(L, EEvsBuildingType::Temple, false), 1);
		TestEqual(TEXT("organic：館 1"), EvsLayTestCount(L, EEvsBuildingType::Hall, false), 1);
		TestEqual(TEXT("organic：置けない建物なし"), L.Unplaced.Num(), 0);
		TestEqual(TEXT("organic：置けない建物がなければ半径の提案なし"), L.SuggestedRadiusM, 0.0);
		EvsLayTestCheckBuildings(*this, TEXT("organic"), L, Town.RadiusM);

		// 神殿・館・宿は広場に面する。
		for (const FEvsLayoutBuilding& B : L.Buildings)
		{
			if (B.Type == EEvsBuildingType::Temple || B.Type == EEvsBuildingType::Hall || B.Type == EEvsBuildingType::Inn)
			{
				TestEqual(FString::Printf(TEXT("organic：%s は広場に面する"), *B.Key), B.StreetKey, FString(TEXT("PLAZA")));
			}
		}

		// 置いた順に AUTO-0, AUTO-1 ... の名前。
		int32 Serial = 0;
		bool bKeysOk = true;
		for (const FEvsLayoutBuilding& B : L.Buildings)
		{
			bKeysOk &= B.Key == FString::Printf(TEXT("AUTO-%d"), Serial++) && B.DocId.IsEmpty();
		}
		TestTrue(TEXT("organic：自動の建物の Key は AUTO-n（置いた順）で DocId は空"), bKeysOk);

		// 決定性。
		TestTrue(TEXT("organic：同じ入力から同じ結果"), EvsLayTestSameLayout(L, EvsTownLayout::Layout(Doc, Town, Gates)));

		// 速度（半径 190・30 棟）。仕様の目安は 100ms 未満。環境差を見込み、ここでは 500ms を上限にする。
		const double Start = FPlatformTime::Seconds();
		const FEvsTownLayout Timed = EvsTownLayout::Layout(Doc, Town, Gates);
		const double Elapsed = FPlatformTime::Seconds() - Start;
		TestTrue(FString::Printf(TEXT("organic：配置が速い（%.1f ms）"), Elapsed * 1000.0), Elapsed < 0.5 && Timed.Buildings.Num() == 30);
	}

	// ---- 碁盤の目型 ----
	{
		const FEvsWorldDoc Doc = EvsLayTestMakeDoc(EEvsTownLayout::Grid, 190.0, 20, 6, 2, 1, 1, TwoGates);
		const FEvsTownDef& Town = Doc.Towns[0];
		const TArray<FEvsLayoutGate> InGates = EvsTownLayout::ResolveGates(Doc, Town);
		const FEvsTownLayout L = EvsTownLayout::Layout(Doc, Town, InGates);

		TestFalse(TEXT("grid：広場は長方形"), L.Plaza.bCircle);
		TestTrue(TEXT("grid：広場は中心の街区（40m × 30m）"), L.Plaza.CenterLocal.IsNearlyZero() && L.Plaza.HalfSizeM.Equals(FVector2D(20.0, 15.0), 1e-9));

		// 街路は軸に平行で、半径の内側。十字の主街路 8m、街区の間は 6m。
		bool bAxisAligned = true;
		bool bInRadius = true;
		for (const FEvsLayoutStreet& S : L.Streets)
		{
			for (const FVector2D& P : S.PointsLocal)
			{
				bInRadius &= P.Size() <= Town.RadiusM + 1e-6;
			}
			if (S.Key.StartsWith(TEXT("GRID-")))
			{
				bAxisAligned &= FMath::IsNearlyEqual(S.PointsLocal[0].X, S.PointsLocal[1].X, 1e-9) || FMath::IsNearlyEqual(S.PointsLocal[0].Y, S.PointsLocal[1].Y, 1e-9);
				TestEqual(FString::Printf(TEXT("grid：%s の幅"), *S.Key), S.WidthM, S.Kind == TEXT("main") ? 8.0 : 6.0);
			}
		}
		TestTrue(TEXT("grid：街路が軸に平行"), bAxisAligned);
		TestTrue(TEXT("grid：街路が半径の内側（円周まで）"), bInRadius);
		TestEqual(TEXT("grid：中心の十字は主街路 4 本（広場の4辺から）"), EvsLayTestCountKeyPrefix(L, TEXT("GRID-X-0")) + EvsLayTestCountKeyPrefix(L, TEXT("GRID-Y-0")), 4);

		// 使う街区は、四隅がすべて半径内。街区の位置は街路の位置から求める：X 一定の線 x = X1(c)+3、Y 一定の線 y = Y1(r)+3 の内側が街区。
		// ここでは、最も外側の街区の外角（X1(c), Y1(r)）が半径内にあることを、街路の範囲から確かめる。
		for (const FEvsLayoutStreet& S : L.Streets)
		{
			if (S.Key.StartsWith(TEXT("GRID-X-P")) || S.Key.StartsWith(TEXT("GRID-Y-P")))
			{
				const FVector2D Mid = (S.PointsLocal[0] + S.PointsLocal[1]) * 0.5;
				TestTrue(FString::Printf(TEXT("grid：%s の端が円周内"), *S.Key), S.PointsLocal[0].Size() <= Town.RadiusM + 1e-6 && S.PointsLocal[1].Size() <= Town.RadiusM + 1e-6 && Mid.Size() <= Town.RadiusM);
			}
		}

		// 門：入力の門ごとに、円周へ達する街路の端がある。Layout.Gates の角度がその端の角度。
		if (TestEqual(TEXT("grid：門の数が変わらない"), L.Gates.Num(), InGates.Num()))
		{
			for (int32 I = 0; I < L.Gates.Num(); ++I)
			{
				bool bFound = false;
				for (const FEvsLayoutStreet& S : L.Streets)
				{
					for (const FVector2D& P : S.PointsLocal)
					{
						if (FMath::IsNearlyEqual(P.Size(), Town.RadiusM, 1e-6) && FMath::Abs(FRotator::NormalizeAxis(FMath::RadiansToDegrees(FMath::Atan2(P.Y, P.X)) - L.Gates[I].AngleDeg)) < 1e-6)
						{
							bFound = true;
						}
					}
				}
				TestTrue(FString::Printf(TEXT("grid：門 %d は円周へ達した街路の端"), I), bFound);
				// 最も近い端へ寄せるので、入力の方向からの差は、街区のおよそ半分（30 度）までに収まる【目安】。
				TestTrue(FString::Printf(TEXT("grid：門 %d の寄せが入力から 35 度以内"), I), FMath::Abs(FRotator::NormalizeAxis(L.Gates[I].AngleDeg - InGates[I].AngleDeg)) <= 35.0);
			}
		}

		TestEqual(TEXT("grid：民家 20"), EvsLayTestCount(L, EEvsBuildingType::House, false), 20);
		TestEqual(TEXT("grid：店 6"), EvsLayTestCount(L, EEvsBuildingType::Shop, false), 6);
		TestEqual(TEXT("grid：宿 2"), EvsLayTestCount(L, EEvsBuildingType::Inn, false), 2);
		TestEqual(TEXT("grid：神殿 1"), EvsLayTestCount(L, EEvsBuildingType::Temple, false), 1);
		TestEqual(TEXT("grid：館 1"), EvsLayTestCount(L, EEvsBuildingType::Hall, false), 1);
		TestEqual(TEXT("grid：置けない建物なし"), L.Unplaced.Num(), 0);
		EvsLayTestCheckBuildings(*this, TEXT("grid"), L, Town.RadiusM);

		for (const FEvsLayoutBuilding& B : L.Buildings)
		{
			// 神殿（奥行 22m）は、広場の縁から街区の間の街路まで（x 方向 24m、y 方向 19m）に、
			// 下がり 2m と余白 1.5m を足すと収まらない。したがって grid では神殿を除き、館と宿で確かめる。
			if (B.Type == EEvsBuildingType::Inn || B.Type == EEvsBuildingType::Hall)
			{
				TestEqual(FString::Printf(TEXT("grid：%s は広場に面する"), *B.Key), B.StreetKey, FString(TEXT("PLAZA")));
			}
		}

		TestTrue(TEXT("grid：同じ入力から同じ結果"), EvsLayTestSameLayout(L, EvsTownLayout::Layout(Doc, Town, InGates)));

		const double Start = FPlatformTime::Seconds();
		const FEvsTownLayout Timed = EvsTownLayout::Layout(Doc, Town, InGates);
		const double Elapsed = FPlatformTime::Seconds() - Start;
		TestTrue(FString::Printf(TEXT("grid：配置が速い（%.1f ms）"), Elapsed * 1000.0), Elapsed < 0.5 && Timed.Buildings.Num() == 30);
	}

	// ---- 置けない建物 ----
	for (const EEvsTownLayout Kind : { EEvsTownLayout::Organic, EEvsTownLayout::Grid })
	{
		const FEvsWorldDoc Doc = EvsLayTestMakeDoc(Kind, 60.0, 20, 6, 2, 1, 1, TwoGates);
		const FEvsTownLayout L = EvsLayTestRun(Doc);
		int32 UnplacedTotal = 0;
		for (const TPair<EEvsBuildingType, int32>& Pair : L.Unplaced)
		{
			UnplacedTotal += Pair.Value;
		}
		const FString Label = Kind == EEvsTownLayout::Organic ? TEXT("organic R=60") : TEXT("grid R=60");
		TestTrue(*(Label + TEXT("：置けない建物が記録される")), UnplacedTotal > 0);
		TestTrue(*(Label + TEXT("：半径の提案が現在より大きい")), L.SuggestedRadiusM > 60.0);
		TestEqual(*(Label + TEXT("：置いた数 + 置けない数 = 割り当て")), L.Buildings.Num() + UnplacedTotal, 30);
		EvsLayTestCheckBuildings(*this, Label, L, 60.0);
	}

	// ---- 支道 ----
	{
		FEvsWorldDoc Doc = EvsLayTestMakeDoc(EEvsTownLayout::Organic, 150.0, 3, 0, 0, 0, 0, { 0.0, 180.0 });
		FEvsBuildingDef Manual;
		Manual.Id = TEXT("BLD-000001");
		Manual.Type = EEvsBuildingType::House;
		Manual.Placement = EEvsPlacement::Manual;
		Manual.LocalPos = FVector2D(-90.0, -90.0);
		Manual.LocalYawDeg = 0.0;
		Doc.Towns[0].Buildings.Add(Manual);
		const FEvsTownLayout L = EvsLayTestRun(Doc);

		const FEvsLayoutStreet* Access = EvsLayTestFindStreet(L, TEXT("ACCESS/BLD-000001"));
		if (TestNotNull(TEXT("支道：街路から遠い手置きの建物に支道ができる"), Access))
		{
			TestEqual(TEXT("支道：種類 access"), Access->Kind, FString(TEXT("access")));
			TestEqual(TEXT("支道：幅 3m"), Access->WidthM, 3.0);
			const FVector Size = EvsWorldDocOps::BuildingSizeM(EEvsBuildingType::House);
			const FVector2D Door = Manual.LocalPos + FVector2D(1.0, 0.0) * (Size.Y * 0.5 + 1.5);
			TestTrue(TEXT("支道：扉の外の点から始まる"), Access->PointsLocal[0].Equals(Door, 1e-6));
			double Nearest = TNumericLimits<double>::Max();
			for (const FEvsLayoutStreet& S : L.Streets)
			{
				if (S.Kind != TEXT("access"))
				{
					Nearest = FMath::Min(Nearest, EvsLayTestPolylineDist(Access->PointsLocal.Last(), S.PointsLocal) - S.WidthM * 0.5);
				}
			}
			TestTrue(TEXT("支道：終点が街路の上"), Nearest <= 1e-6);
		}
		TestEqual(TEXT("支道：失敗なし"), L.AccessFailures.Num(), 0);
		TestEqual(TEXT("支道：手置きの建物は動かない"), EvsLayTestCount(L, EEvsBuildingType::House, true), 1);
		TestEqual(TEXT("支道：手置きの分を引いた数だけ自動で置く（民家 3 − 1）"), EvsLayTestCount(L, EEvsBuildingType::House, false), 2);
		EvsLayTestCheckBuildings(*this, TEXT("支道"), L, 150.0);
	}

	// ---- 建物を置かない保護範囲 ----
	{
		FEvsWorldDoc Doc = EvsLayTestMakeDoc(EEvsTownLayout::Organic, 190.0, 20, 6, 2, 1, 1, TwoGates);
		FEvsProtectArea Area;
		Area.Id = TEXT("PRT-000001");
		Area.NoBuilding = true;
		Area.Polygon = { FVector2D(40.0, -30.0), FVector2D(100.0, -30.0), FVector2D(100.0, 30.0), FVector2D(40.0, 30.0) };
		Doc.Protect.Areas.Add(Area);
		const FEvsTownLayout L = EvsLayTestRun(Doc);
		FEvsLayTestRect Zone;
		Zone.C = FVector2D(70.0, 0.0);
		Zone.F = FVector2D(1.0, 0.0);
		Zone.W = FVector2D(0.0, 1.0);
		Zone.HF = 30.0;
		Zone.HW = 30.0;
		bool bClear = true;
		for (const FEvsLayoutBuilding& B : L.Buildings)
		{
			bClear &= !EvsLayTestOverlap(EvsLayTestMakeRect(B, 0.0), Zone);
		}
		TestTrue(TEXT("保護範囲：noBuilding の範囲に建物を置かない"), bClear);
	}

	return true;
}

// ---------------- 補完（LayoutKeep） ----------------

namespace
{
	// Layout の結果を、文書へ保存した形（街路 STR-…、自動の建物 BLD-…。置いた順に番号）にして Town へ書く。手置きは元のまま残す。
	void EvsLayKeepStore(FEvsTownDef& Town, const FEvsTownLayout& L)
	{
		TArray<FEvsBuildingDef> Manuals;
		for (const FEvsBuildingDef& B : Town.Buildings)
		{
			if (B.Placement != EEvsPlacement::Auto)
			{
				Manuals.Add(B);
			}
		}
		Town.Streets.Reset();
		TMap<FString, FString> KeyToId;
		for (const FEvsLayoutStreet& S : L.Streets)
		{
			if (S.Kind == TEXT("access"))
			{
				continue;
			}
			FEvsStreetDef Def;
			Def.Id = FString::Printf(TEXT("STR-%06d"), Town.Streets.Num() + 1);
			Def.Kind = S.Kind;
			Def.WidthM = S.WidthM;
			Def.Points = S.PointsLocal;
			Def.GateId = S.GateId;
			KeyToId.Add(S.Key, Def.Id);
			Town.Streets.Add(Def);
		}
		Town.Buildings = Manuals;
		int32 Serial = 0;
		for (const FEvsLayoutBuilding& B : L.Buildings)
		{
			if (B.bManual)
			{
				continue;
			}
			FEvsBuildingDef Def;
			Def.Id = FString::Printf(TEXT("BLD-%06d"), 1000 + Serial++);
			Def.Type = B.Type;
			Def.Placement = EEvsPlacement::Auto;
			Def.LocalPos = B.LocalPos;
			Def.LocalYawDeg = B.LocalYawDeg;
			Def.StreetId = KeyToId.FindRef(B.StreetKey);
			Town.Buildings.Add(Def);
		}
	}

	const FEvsBuildingDef* EvsLayKeepFind(const FEvsTownDef& Town, const FString& Id)
	{
		return Town.Buildings.FindByPredicate([&Id](const FEvsBuildingDef& B) { return B.Id == Id; });
	}

	// 残った建物（DocId あり）が、保存の位置のままか。
	bool EvsLayKeepSamePos(const FEvsTownDef& Stored, const FEvsLayoutBuilding& B)
	{
		const FEvsBuildingDef* Def = EvsLayKeepFind(Stored, B.DocId);
		return Def && Def->LocalPos == B.LocalPos && Def->LocalYawDeg == B.LocalYawDeg && Def->Type == B.Type;
	}

	int32 EvsLayKeepCountKept(const FEvsTownLayout& L)
	{
		int32 N = 0;
		for (const FEvsLayoutBuilding& B : L.Buildings)
		{
			N += (!B.bManual && !B.DocId.IsEmpty()) ? 1 : 0;
		}
		return N;
	}

	int32 EvsLayKeepCountNew(const FEvsTownLayout& L)
	{
		int32 N = 0;
		for (const FEvsLayoutBuilding& B : L.Buildings)
		{
			N += (!B.bManual && B.DocId.IsEmpty()) ? 1 : 0;
		}
		return N;
	}

	bool EvsLayKeepHasDocId(const FEvsTownLayout& L, const FString& Id)
	{
		return L.Buildings.ContainsByPredicate([&Id](const FEvsLayoutBuilding& B) { return B.DocId == Id; });
	}

	bool EvsLayKeepAllKeptSame(const FEvsTownDef& Stored, const FEvsTownLayout& L)
	{
		for (const FEvsLayoutBuilding& B : L.Buildings)
		{
			if (!B.bManual && !B.DocId.IsEmpty() && !EvsLayKeepSamePos(Stored, B))
			{
				return false;
			}
		}
		return true;
	}

	// 町を縮めた後の街路：街路の点はすべて新しい円の内側。保存の ID を引き継いだ街路は、保存にある ID だけ（重複なし）で、1 本以上ある。
	// organic は、主街路が保存の ID で残り、最後の点が新しい円周の上、放射路が R×0.85 まで縮む。
	void EvsLayKeepCheckShrink(FAutomationTestBase& Test, const FString& Label, const FEvsTownDef& Stored, const FEvsTownLayout& L, double Radius, bool bOrganic)
	{
		TSet<FString> Seen;
		for (const FEvsLayoutStreet& F : L.Streets)
		{
			for (const FVector2D& P : F.PointsLocal)
			{
				if (F.Kind != TEXT("access"))
				{
					Test.TestTrue(FString::Printf(TEXT("%s：街路 %s の点が新しい円の内側にある"), *Label, *F.Key), P.Size() <= Radius + 0.02);
				}
			}
			if (F.DocId.IsEmpty())
			{
				continue;
			}
			Test.TestTrue(FString::Printf(TEXT("%s：引き継いだ ID %s は保存にある"), *Label, *F.DocId), Stored.Streets.ContainsByPredicate([&F](const FEvsStreetDef& S) { return S.Id == F.DocId; }));
			Test.TestFalse(FString::Printf(TEXT("%s：ID %s が重ならない"), *Label, *F.DocId), Seen.Contains(F.DocId));
			Seen.Add(F.DocId);
			if (bOrganic && F.Kind == TEXT("main") && F.PointsLocal.Num() >= 2)
			{
				Test.TestEqual(FString::Printf(TEXT("%s：主街路 %s の最後の点が新しい円周の上"), *Label, *F.Key), F.PointsLocal.Last().Size(), Radius, 1e-6);
			}
			else if (bOrganic && F.Key.StartsWith(TEXT("RADIAL-")))
			{
				Test.TestEqual(FString::Printf(TEXT("%s：放射路 %s が R×0.85 まで縮む"), *Label, *F.Key), F.PointsLocal.Last().Size(), Radius * 0.85, 1e-6);
			}
		}
		Test.TestTrue(FString::Printf(TEXT("%s：保存の ID を引き継ぐ街路が 1 本以上ある（%d 本）"), *Label, Seen.Num()), Seen.Num() >= 1);
		if (bOrganic)
		{
			for (const FEvsStreetDef& S : Stored.Streets)
			{
				if (S.Kind == TEXT("main"))
				{
					Test.TestTrue(FString::Printf(TEXT("%s：主街路 %s が同じ ID で残る"), *Label, *S.Id), Seen.Contains(S.Id));
				}
			}
		}
	}

	// 町だけ広げた後の街路：保存の街路がすべて同じ ID で残り、organic の主街路は新しい円周で終わり、追加の放射路は R×0.85 まで延びる。
	void EvsLayKeepCheckGrowth(FAutomationTestBase& Test, const FString& Label, const FEvsTownDef& Stored, const FEvsTownLayout& L, double Radius, bool bOrganic)
	{
		for (const FEvsStreetDef& S : Stored.Streets)
		{
			Test.TestTrue(FString::Printf(TEXT("%s：保存の街路 %s が同じ ID で残る"), *Label, *S.Id), L.Streets.ContainsByPredicate([&S](const FEvsLayoutStreet& F) { return F.DocId == S.Id; }));
		}
		if (!bOrganic)
		{
			return;
		}
		for (const FEvsLayoutStreet& F : L.Streets)
		{
			if (F.DocId.IsEmpty() || F.PointsLocal.Num() < 2)
			{
				continue;
			}
			if (F.Kind == TEXT("main"))
			{
				Test.TestEqual(FString::Printf(TEXT("%s：主街路 %s の最後の点が新しい円周の上"), *Label, *F.Key), F.PointsLocal.Last().Size(), Radius, 1e-6);
			}
			else if (F.Key.StartsWith(TEXT("RADIAL-")))
			{
				Test.TestEqual(FString::Printf(TEXT("%s：放射路 %s が R×0.85 まで延びる"), *Label, *F.Key), F.PointsLocal.Last().Size(), Radius * 0.85, 1e-6);
			}
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTownLayoutKeepTest, "Evs.Core.TownLayout.Keep", EvsLayTestFlags)
bool FEvsTownLayoutKeepTest::RunTest(const FString& Parameters)
{
	const TArray<double> TwoGates = { 30.0, 200.0 };
	FEvsWorldDoc Doc = EvsLayTestMakeDoc(EEvsTownLayout::Organic, 230.0, 20, 6, 2, 1, 1, TwoGates);
	const TArray<FEvsLayoutGate> Gates = EvsTownLayout::ResolveGates(Doc, Doc.Towns[0]);
	const FEvsTownLayout L0 = EvsTownLayout::Layout(Doc, Doc.Towns[0], Gates);
	TestEqual(TEXT("補完：もとの配置は 30 棟"), L0.Buildings.Num(), 30);
	EvsLayKeepStore(Doc.Towns[0], L0);
	const FEvsTownDef Stored = Doc.Towns[0];

	// (a) 入力が変わらなければ、すべてそのまま。
	{
		bool bRebuilt = true;
		const FEvsTownLayout L = EvsTownLayout::LayoutKeep(Doc, Stored, Gates, bRebuilt);
		TestFalse(TEXT("補完 (a)：街路は作り直さない"), bRebuilt);
		TestEqual(TEXT("補完 (a)：建物は 30"), L.Buildings.Num(), 30);
		TestEqual(TEXT("補完 (a)：30 棟とも保存の建物"), EvsLayKeepCountKept(L), 30);
		TestEqual(TEXT("補完 (a)：新しい建物なし"), EvsLayKeepCountNew(L), 0);
		TestTrue(TEXT("補完 (a)：位置と向きが同じ"), EvsLayKeepAllKeptSame(Stored, L));
		bool bStreetIds = L.Streets.Num() == Stored.Streets.Num();
		for (const FEvsLayoutStreet& S : L.Streets)
		{
			bStreetIds &= !S.DocId.IsEmpty() && Stored.Streets.ContainsByPredicate([&S](const FEvsStreetDef& D) { return D.Id == S.DocId; });
		}
		TestTrue(TEXT("補完 (a)：街路が保存の ID を引き継ぐ"), bStreetIds);
		TestEqual(TEXT("補完 (a)：置けない建物なし"), L.Unplaced.Num(), 0);
		EvsLayTestCheckBuildings(*this, TEXT("補完 (a)"), L, Stored.RadiusM);
	}

	// (b) 民家を 5 つ増やす：既存 30 棟は動かず、5 棟だけ足す。
	FEvsTownLayout LB;
	{
		FEvsTownDef Town = Stored;
		Town.BuildingQuota.Add(TEXT("House"), 25);
		bool bRebuilt = true;
		LB = EvsTownLayout::LayoutKeep(Doc, Town, Gates, bRebuilt);
		TestFalse(TEXT("補完 (b)：街路は作り直さない"), bRebuilt);
		TestEqual(TEXT("補完 (b)：建物は 35"), LB.Buildings.Num(), 35);
		TestEqual(TEXT("補完 (b)：既存 30 棟が残る"), EvsLayKeepCountKept(LB), 30);
		TestEqual(TEXT("補完 (b)：新しい建物 5 棟"), EvsLayKeepCountNew(LB), 5);
		TestTrue(TEXT("補完 (b)：残した建物の位置が同じ"), EvsLayKeepAllKeptSame(Stored, LB));
		TestEqual(TEXT("補完 (b)：民家 25"), EvsLayTestCount(LB, EEvsBuildingType::House, false), 25);
		TestEqual(TEXT("補完 (b)：置けない建物なし"), LB.Unplaced.Num(), 0);
		EvsLayTestCheckBuildings(*this, TEXT("補完 (b)"), LB, Stored.RadiusM);

		// (f) 決定性。
		bool bRebuilt2 = true;
		const FEvsTownLayout LB2 = EvsTownLayout::LayoutKeep(Doc, Town, Gates, bRebuilt2);
		TestTrue(TEXT("補完 (f)：同じ入力から同じ結果"), EvsLayTestSameLayout(LB, LB2) && bRebuilt == bRebuilt2);
	}

	// (g) 町だけ広げる（organic）：半径 230 → 260、民家 +15。街路は同じ ID のまま延び、既存 30 棟は動かず、15 棟が増える。
	FEvsTownDef Town260 = Stored;
	FEvsTownLayout LG;
	{
		Town260.RadiusM = 260.0;
		Town260.BuildingQuota.Add(TEXT("House"), 35);
		bool bRebuilt = true;
		LG = EvsTownLayout::LayoutKeep(Doc, Town260, Gates, bRebuilt);
		TestFalse(TEXT("補完 (g)：街路は作り直さず延ばす"), bRebuilt);
		TestEqual(TEXT("補完 (g)：建物は 45"), LG.Buildings.Num(), 45);
		TestEqual(TEXT("補完 (g)：既存 30 棟が残る"), EvsLayKeepCountKept(LG), 30);
		TestEqual(TEXT("補完 (g)：新しい建物 15 棟"), EvsLayKeepCountNew(LG), 15);
		TestTrue(TEXT("補完 (g)：残した建物の位置が同じ"), EvsLayKeepAllKeptSame(Stored, LG));
		TestEqual(TEXT("補完 (g)：置けない建物なし"), LG.Unplaced.Num(), 0);
		TestEqual(TEXT("補完 (g)：広場の半径は保存の街路から（30m）"), LG.Plaza.RadiusM, 30.0, 0.02);
		EvsLayKeepCheckGrowth(*this, TEXT("補完 (g)"), Stored, LG, 260.0, true);
		EvsLayTestCheckBuildings(*this, TEXT("補完 (g)"), LG, 260.0, 5.5);
		bool bRebuilt2 = true;
		TestTrue(TEXT("補完 (g)：同じ入力から同じ結果"), EvsLayTestSameLayout(LG, EvsTownLayout::LayoutKeep(Doc, Town260, Gates, bRebuilt2)));
	}

	// (d) 手置きの建物を、自動の建物 1 棟の場所に重ねる：その 1 棟だけが落ち、ほかは動かない。
	{
		const FEvsBuildingDef* Target = nullptr;
		for (const FEvsBuildingDef& B : Stored.Buildings)
		{
			if (B.Type == EEvsBuildingType::House)
			{
				Target = &B;
				break;
			}
		}
		if (TestNotNull(TEXT("補完 (d)：対象の民家がある"), Target))
		{
			FEvsTownDef Town = Stored;
			FEvsBuildingDef Manual;
			Manual.Id = TEXT("BLD-900001");
			Manual.Type = Target->Type;
			Manual.Placement = EEvsPlacement::Manual;
			Manual.LocalPos = Target->LocalPos;
			Manual.LocalYawDeg = Target->LocalYawDeg;
			Town.Buildings.Add(Manual);
			bool bRebuilt = true;
			const FEvsTownLayout L = EvsTownLayout::LayoutKeep(Doc, Town, Gates, bRebuilt);
			TestFalse(TEXT("補完 (d)：街路は作り直さない"), bRebuilt);
			TestFalse(TEXT("補完 (d)：重なった自動の建物は落ちる"), EvsLayKeepHasDocId(L, Target->Id));
			TestEqual(TEXT("補完 (d)：ほかの自動の建物 29 棟は残る"), EvsLayKeepCountKept(L), 29);
			TestTrue(TEXT("補完 (d)：残した建物の位置が同じ"), EvsLayKeepAllKeptSame(Stored, L));
			// 民家の割り当て 20 のうち 1 つが手置きになるので、自動の民家は 19。足す建物は無い。
			TestEqual(TEXT("補完 (d)：新しい建物なし（手置きが 1 棟分を担う）"), EvsLayKeepCountNew(L), 0);
			TestEqual(TEXT("補完 (d)：手置きは 1 棟"), EvsLayTestCount(L, EEvsBuildingType::House, true), 1);
			TestEqual(TEXT("補完 (d)：自動の民家 19"), EvsLayTestCount(L, EEvsBuildingType::House, false), 19);
		}
	}

	// (e) 民家を 3 つ減らす：ID の大きい民家 3 棟が消え、ほかは動かない。
	{
		TArray<FString> HouseIds;
		for (const FEvsBuildingDef& B : Stored.Buildings)
		{
			if (B.Type == EEvsBuildingType::House)
			{
				HouseIds.Add(B.Id);
			}
		}
		HouseIds.Sort();
		FEvsTownDef Town = Stored;
		Town.BuildingQuota.Add(TEXT("House"), 17);
		bool bRebuilt = true;
		const FEvsTownLayout L = EvsTownLayout::LayoutKeep(Doc, Town, Gates, bRebuilt);
		TestFalse(TEXT("補完 (e)：街路は作り直さない"), bRebuilt);
		TestEqual(TEXT("補完 (e)：建物は 27"), L.Buildings.Num(), 27);
		TestEqual(TEXT("補完 (e)：新しい建物なし"), EvsLayKeepCountNew(L), 0);
		TestTrue(TEXT("補完 (e)：残した建物の位置が同じ"), EvsLayKeepAllKeptSame(Stored, L));
		if (TestEqual(TEXT("補完 (e)：民家は 20"), HouseIds.Num(), 20))
		{
			for (int32 I = 0; I < 20; ++I)
			{
				TestTrue(FString::Printf(TEXT("補完 (e)：民家 %s は ID の小さい 17 棟だけ残る"), *HouseIds[I]), EvsLayKeepHasDocId(L, HouseIds[I]) == (I < 17));
			}
		}
	}

	// (i) 半径を縮める：260 → 200（(g) の 45 棟を保存した状態から）。街路は作り直さず、円の外へ出たぶんを切る（同じ ID のまま）。円の外の建物は無く、残せる建物は動かない。
	{
		FEvsTownDef Big = Town260;
		EvsLayKeepStore(Big, LG);
		FEvsTownDef Small = Big;
		Small.RadiusM = 200.0;
		bool bRebuilt = true;
		const FEvsTownLayout L = EvsTownLayout::LayoutKeep(Doc, Small, Gates, bRebuilt);
		TestFalse(TEXT("補完 (i)：街路は作り直さず切り詰める"), bRebuilt);
		int32 UnplacedTotal = 0;
		for (const TPair<EEvsBuildingType, int32>& Pair : L.Unplaced)
		{
			UnplacedTotal += Pair.Value;
		}
		TestEqual(TEXT("補完 (i)：置いた数 + 置けない数 = 割り当て 45"), L.Buildings.Num() + UnplacedTotal, 45);
		TestTrue(TEXT("補完 (i)：残した建物の位置が同じ"), EvsLayKeepAllKeptSame(Big, L));
		TestTrue(FString::Printf(TEXT("補完 (i)：円の内側に収まる既存の建物の一部は残る（%d 棟）"), EvsLayKeepCountKept(L)), EvsLayKeepCountKept(L) > 0);
		EvsLayKeepCheckShrink(*this, TEXT("補完 (i)"), Big, L, 200.0, true);
		EvsLayTestCheckBuildings(*this, TEXT("補完 (i)"), L, 200.0, 5.5);
		bool bRebuilt2 = true;
		TestTrue(TEXT("補完 (i)：同じ入力から同じ結果"), EvsLayTestSameLayout(L, EvsTownLayout::LayoutKeep(Doc, Small, Gates, bRebuilt2)));
	}

	// (k) 半径を縮める（grid）：190 → 150。街区が円に入らなくなった線は捨て、残る線は同じ ID のまま。
	{
		FEvsWorldDoc KDoc = EvsLayTestMakeDoc(EEvsTownLayout::Grid, 190.0, 20, 6, 2, 1, 1, TwoGates);
		const TArray<FEvsLayoutGate> KGates = EvsTownLayout::ResolveGates(KDoc, KDoc.Towns[0]);
		EvsLayKeepStore(KDoc.Towns[0], EvsTownLayout::Layout(KDoc, KDoc.Towns[0], KGates));
		const FEvsTownDef KStored = KDoc.Towns[0];
		FEvsTownDef Small = KStored;
		Small.RadiusM = 150.0;
		bool bRebuilt = true;
		const FEvsTownLayout L = EvsTownLayout::LayoutKeep(KDoc, Small, KGates, bRebuilt);
		TestFalse(TEXT("補完 (k)：grid は街路を作り直さず、残る線の ID を引き継ぐ"), bRebuilt);
		EvsLayKeepCheckShrink(*this, TEXT("補完 (k)"), KStored, L, 150.0, false);
		EvsLayTestCheckBuildings(*this, TEXT("補完 (k)"), L, 150.0, 5.5);
		bool bRebuilt2 = true;
		TestTrue(TEXT("補完 (k)：同じ入力から同じ結果"), EvsLayTestSameLayout(L, EvsTownLayout::LayoutKeep(KDoc, Small, KGates, bRebuilt2)));
	}

	// (h) 町だけ広げる（grid）：半径 190 → 260。既存の街路は同じ ID のまま、既存の建物はほぼ残る。
	{
		FEvsWorldDoc GDoc = EvsLayTestMakeDoc(EEvsTownLayout::Grid, 190.0, 20, 6, 2, 1, 1, TwoGates);
		const TArray<FEvsLayoutGate> GGates = EvsTownLayout::ResolveGates(GDoc, GDoc.Towns[0]);
		EvsLayKeepStore(GDoc.Towns[0], EvsTownLayout::Layout(GDoc, GDoc.Towns[0], GGates));
		const FEvsTownDef GStored = GDoc.Towns[0];
		FEvsTownDef Wide = GStored;
		Wide.RadiusM = 260.0;
		bool bRebuilt = true;
		const FEvsTownLayout L = EvsTownLayout::LayoutKeep(GDoc, Wide, GGates, bRebuilt);
		TestFalse(TEXT("補完 (h)：grid は街路を作り直さず、線を延ばして足す"), bRebuilt);
		TestEqual(TEXT("補完 (h)：建物は 30 棟のまま"), L.Buildings.Num(), 30);
		TestTrue(TEXT("補完 (h)：残した建物の位置が同じ"), EvsLayKeepAllKeptSame(GStored, L));
		// 門の寄せ先の街路が変わると、その延長部分の近くの建物は落ちうる。多くは残る。
		TestTrue(FString::Printf(TEXT("補完 (h)：既存の建物の多くが残る（%d 棟）"), EvsLayKeepCountKept(L)), EvsLayKeepCountKept(L) >= 24);
		EvsLayKeepCheckGrowth(*this, TEXT("補完 (h)"), GStored, L, 260.0, false);
		EvsLayTestCheckBuildings(*this, TEXT("補完 (h)"), L, 260.0, 5.5);
	}

	// (j) 町 A の例（受入 S6）：organic 半径 190 → 260（広場の半径は 26.6m → 30m になるはずだが、既存の配置では広げない）、民家 +15。既存 30 棟は不変。
	{
		FEvsWorldDoc JDoc = EvsLayTestMakeDoc(EEvsTownLayout::Organic, 190.0, 20, 6, 2, 1, 1, TwoGates);
		const TArray<FEvsLayoutGate> JGates = EvsTownLayout::ResolveGates(JDoc, JDoc.Towns[0]);
		EvsLayKeepStore(JDoc.Towns[0], EvsTownLayout::Layout(JDoc, JDoc.Towns[0], JGates));
		const FEvsTownDef JStored = JDoc.Towns[0];
		FEvsTownDef Wide = JStored;
		Wide.RadiusM = 260.0;
		Wide.BuildingQuota.Add(TEXT("House"), 35);
		bool bRebuilt = true;
		const FEvsTownLayout L = EvsTownLayout::LayoutKeep(JDoc, Wide, JGates, bRebuilt);
		TestFalse(TEXT("補完 (j)：街路は作り直さず延ばす"), bRebuilt);
		TestEqual(TEXT("補完 (j)：建物は 45"), L.Buildings.Num(), 45);
		TestEqual(TEXT("補完 (j)：既存 30 棟が残る"), EvsLayKeepCountKept(L), 30);
		TestEqual(TEXT("補完 (j)：新しい建物 15 棟"), EvsLayKeepCountNew(L), 15);
		TestTrue(TEXT("補完 (j)：既存 30 棟の位置が不変"), EvsLayKeepAllKeptSame(JStored, L));
		TestEqual(TEXT("補完 (j)：広場は古い半径（26.6m）のまま"), L.Plaza.RadiusM, 26.6, 0.02);
		EvsLayKeepCheckGrowth(*this, TEXT("補完 (j)"), JStored, L, 260.0, true);
		EvsLayTestCheckBuildings(*this, TEXT("補完 (j)"), L, 260.0, 5.5);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
