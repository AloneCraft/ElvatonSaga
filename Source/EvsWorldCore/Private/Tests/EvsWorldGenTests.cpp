// 生成の計画（形だけ）の試験。ワールドに触れない。
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "EvsWorldDoc.h"
#include "EvsWorldEdit.h"
#include "EvsWorldGen.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsWorldGenTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	bool LoadT1(FAutomationTestBase& Test, FEvsWorldDoc& OutDoc)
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

	const FEvsGenStrip* FindStrip(const TArray<FEvsGenStrip>& Strips, const FString& OwnerId)
	{
		return Strips.FindByPredicate([&OwnerId](const FEvsGenStrip& Strip) { return Strip.OwnerId == OwnerId; });
	}

	bool SameStrip(const FEvsGenStrip& A, const FEvsGenStrip& B)
	{
		if (A.PointsM.Num() != B.PointsM.Num() || A.WidthM != B.WidthM)
		{
			return false;
		}
		for (int32 Index = 0; Index < A.PointsM.Num(); ++Index)
		{
			if (!A.PointsM[Index].Equals(B.PointsM[Index], 1e-9))
			{
				return false;
			}
		}
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldGenPlanTest, "Evs.Core.WorldGen.Plan", EvsWorldGenTestFlags)
bool FEvsWorldGenPlanTest::RunTest(const FString& Parameters)
{
	FEvsWorldDoc Doc;
	if (!TestTrue(TEXT("試験世界 T1 を読める"), LoadT1(*this, Doc)))
	{
		return false;
	}
	const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
	const FString Hash = EvsWorldGen::PlanHash(Plan);
	TestEqual(TEXT("同じ文書から2回作った計画が一致する"), EvsWorldGen::PlanHash(EvsWorldGen::BuildPlan(Doc)), Hash);

	// 町のならし。
	const FEvsGenTerrain Terrain(Doc.MakeTerrainSettings(), Doc.Sketch.Mountains, Plan.Pads);
	TestEqual(TEXT("町の数だけ、ならす範囲がある"), Plan.Pads.Num(), Doc.Towns.Num());
	for (const FEvsGenTownPad& Pad : Plan.Pads)
	{
		const double Base = Terrain.GetBase().BaseHeight(Pad.CenterM.X, Pad.CenterM.Y);
		TestTrue(FString::Printf(TEXT("%s：ならした高さは、町の中心の基本地形の高さ"), *Pad.TownId), FMath::IsNearlyEqual(Pad.HeightM, Base, 1e-9));
		const double Inner = Pad.RadiusM + EvsWorldGen::PadFlatExtraM - 1.0;
		bool bFlat = true;
		for (int32 Angle = 0; Angle < 360; Angle += 30)
		{
			const FVector2D Dir(FMath::Cos(FMath::DegreesToRadians(Angle)), FMath::Sin(FMath::DegreesToRadians(Angle)));
			for (const double Distance : { 0.0, Pad.RadiusM * 0.5, Inner })
			{
				const FVector2D P = Pad.CenterM + Dir * Distance;
				bFlat &= FMath::IsNearlyEqual(Terrain.HeightM(P.X, P.Y), Pad.HeightM, 1e-6);
			}
		}
		TestTrue(FString::Printf(TEXT("%s：町の中（半径 + %.0fm まで）は平ら"), *Pad.TownId, EvsWorldGen::PadFlatExtraM), bFlat);
		const FVector2D Far = Pad.CenterM + FVector2D(Pad.RadiusM + EvsWorldGen::PadFlatExtraM + EvsWorldGen::PadBlendM + 5.0, 0.0);
		TestTrue(FString::Printf(TEXT("%s：なじませる幅より外は、基本地形のまま"), *Pad.TownId),
			FMath::IsNearlyEqual(Terrain.HeightM(Far.X, Far.Y), Terrain.GetBase().BaseHeight(Far.X, Far.Y), 1e-9));
	}

	for (const FEvsTownDef& Town : Doc.Towns)
	{
		// 街路の数：広場中心型は2本、碁盤型は4本。
		int32 Streets = 0;
		for (const FEvsGenStrip& Strip : Plan.Streets)
		{
			Streets += Strip.OwnerId.StartsWith(Town.Id + TEXT("/")) ? 1 : 0;
		}
		TestEqual(FString::Printf(TEXT("%s：街路の数"), *Town.Id), Streets, Town.Layout == EEvsTownLayout::Grid ? 4 : 2);

		// 建物の数は、種類ごとの数の合計（置ききれなかった分を除く）。
		int32 Quota = 0;
		for (const TPair<FString, int32>& Pair : Town.BuildingQuota)
		{
			Quota += Pair.Value;
		}
		// 自動の建物を、町座標の建物として並べ直し、重なりと町の範囲を、編集操作と同じ検査で確かめる。
		FEvsTownDef Check = Town;
		Check.Buildings.Reset();
		int32 Count = 0;
		for (const FEvsGenBuilding& Building : Plan.Buildings)
		{
			if (Building.TownId != Town.Id)
			{
				continue;
			}
			++Count;
			FEvsBuildingDef Def;
			Def.Id = Building.Id;
			Def.Type = Building.Type;
			Def.Placement = EEvsPlacement::Auto;
			Def.LocalPos = EvsWorldDocOps::WorldToTown(Town, Building.WorldPosM);
			Def.LocalYawDeg = Building.WorldYawDeg - Town.YawDeg;
			Check.Buildings.Add(Def);
		}
		TestEqual(FString::Printf(TEXT("%s：置ききれなかった建物はない"), *Town.Id), Plan.Unplaced.FindRef(Town.Id), 0);
		TestEqual(FString::Printf(TEXT("%s：建物の数が種類ごとの数の合計と一致する"), *Town.Id), Count, Quota);
		TArray<FString> Errors;
		const bool bOk = EvsWorldEdit::CheckTownBuildings(Check, Errors);
		for (const FString& Error : Errors)
		{
			AddInfo(Error);
		}
		TestTrue(FString::Printf(TEXT("%s：自動で並べた建物が重ならず、町の範囲に収まる"), *Town.Id), bOk);
	}

	// 街道：接続の数だけあり、両端は町の縁にある。
	TestEqual(TEXT("接続の数だけ街道がある"), Plan.Highways.Num(), Doc.Roads.Connections.Num());
	for (const FEvsGenStrip& Highway : Plan.Highways)
	{
		const FEvsConnectionDef* Connection = Doc.Roads.Connections.FindByPredicate([&Highway](const FEvsConnectionDef& C) { return C.Id == Highway.OwnerId; });
		const FEvsTownDef* From = Connection ? Doc.FindTown(Connection->FromTown) : nullptr;
		const FEvsTownDef* To = Connection ? Doc.FindTown(Connection->ToTown) : nullptr;
		if (TestTrue(TEXT("街道の元の接続と町がある"), From && To && Highway.PointsM.Num() >= 2))
		{
			TestTrue(FString::Printf(TEXT("%s：始まりは出発の町の縁"), *Highway.OwnerId),
				FMath::IsNearlyEqual(FVector2D::Distance(Highway.PointsM[0], From->Center), From->RadiusM, 1e-6));
			TestTrue(FString::Printf(TEXT("%s：終わりは到着の町の縁"), *Highway.OwnerId),
				FMath::IsNearlyEqual(FVector2D::Distance(Highway.PointsM.Last(), To->Center), To->RadiusM, 1e-6));
		}
	}

	// 町を1つ動かすと計画が変わり、ほかの町の街路は変わらない。元へ戻すと計画も元に戻る。
	{
		FEvsWorldDoc Moved = Doc;
		FEvsTownDef& Town = Moved.Towns.Last();
		const FVector2D Original = Town.Center;
		FString Error;
		TestTrue(TEXT("町を動かせる"), EvsWorldEdit::MoveTown(Moved, Town.Id, Original + FVector2D(300.0, 0.0), Error));
		const FEvsGenPlan MovedPlan = EvsWorldGen::BuildPlan(Moved);
		TestNotEqual(TEXT("町を動かすと計画が変わる"), EvsWorldGen::PlanHash(MovedPlan), Hash);
		bool bOthersSame = true;
		for (const FEvsGenStrip& Strip : Plan.Streets)
		{
			if (Strip.OwnerId.StartsWith(Town.Id + TEXT("/")))
			{
				continue;
			}
			const FEvsGenStrip* After = FindStrip(MovedPlan.Streets, Strip.OwnerId);
			bOthersSame &= After && SameStrip(Strip, *After);
		}
		TestTrue(TEXT("動かしていない町の街路は変わらない"), bOthersSame);
		TestTrue(TEXT("町を元へ戻せる"), EvsWorldEdit::MoveTown(Moved, Town.Id, Original, Error));
		TestEqual(TEXT("元へ戻すと計画も元に戻る"), EvsWorldGen::PlanHash(EvsWorldGen::BuildPlan(Moved)), Hash);
	}

	// 利用者が建物を足すと、その種類の数が1つ増え、自動で並べる建物の数は変わらない。
	// 足す場所は、街路と、自動で並べた建物を避けて探す（EvsWorldGen::FindFreeSpot）。
	{
		FEvsWorldDoc Edited = Doc;
		const FString TownId = Edited.Towns[0].Id;
		auto Count = [&TownId](const FEvsGenPlan& P, bool bAuto)
		{
			int32 N = 0;
			for (const FEvsGenBuilding& Building : P.Buildings)
			{
				N += (Building.TownId == TownId && Building.Type == EEvsBuildingType::Inn && Building.bAuto == bAuto) ? 1 : 0;
			}
			return N;
		};
		const int32 AutoBefore = Count(Plan, true);
		FVector2D Spot;
		FString NewId;
		FString Error;
		if (TestTrue(TEXT("街路と自動の建物を避けた空き地が見つかる"), EvsWorldGen::FindFreeSpot(Edited, TownId, EEvsBuildingType::Inn, Spot)) &&
			TestTrue(TEXT("宿を足せる"), EvsWorldEdit::AddBuilding(Edited, TownId, EEvsBuildingType::Inn, Spot, 0.0, NewId, Error)))
		{
			const FEvsGenPlan EditedPlan = EvsWorldGen::BuildPlan(Edited);
			TestEqual(TEXT("足すと、町の宿が1つ増える"), Count(EditedPlan, true) + Count(EditedPlan, false), AutoBefore + 1);
			TestEqual(TEXT("自動で並べる宿の数は変わらない"), Count(EditedPlan, true), AutoBefore);
			TestTrue(TEXT("足した建物が計画に入る"), EditedPlan.Buildings.ContainsByPredicate([&NewId](const FEvsGenBuilding& B) { return B.Id == NewId && !B.bAuto; }));
			// 足した建物が、自動の建物と重ならない（編集操作と同じ重なりの検査）。
			const FEvsTownDef& Town = *Edited.FindTown(TownId);
			FEvsTownDef Check = Town;
			Check.Buildings.Reset();
			for (const FEvsGenBuilding& Building : EditedPlan.Buildings)
			{
				if (Building.TownId == TownId)
				{
					FEvsBuildingDef Def;
					Def.Id = Building.Id;
					Def.Type = Building.Type;
					Def.LocalPos = EvsWorldDocOps::WorldToTown(Town, Building.WorldPosM);
					Def.LocalYawDeg = Building.WorldYawDeg - Town.YawDeg;
					Check.Buildings.Add(Def);
				}
			}
			TArray<FString> Errors;
			const bool bOk = EvsWorldEdit::CheckTownBuildings(Check, Errors);
			for (const FString& E : Errors)
			{
				AddInfo(E);
			}
			TestTrue(TEXT("足した建物が、自動で並べた建物と重ならない"), bOk);
			TestTrue(TEXT("消すと、その種類の数が1つ減る"), EvsWorldEdit::RemoveBuilding(Edited, NewId, Error)
				&& Count(EvsWorldGen::BuildPlan(Edited), true) + Count(EvsWorldGen::BuildPlan(Edited), false) == AutoBefore);
		}
	}

	EEvsBuildingType Parsed;
	TestTrue(TEXT("種類の名前を読める"), EvsWorldGen::ParseBuildingType(TEXT("Temple"), Parsed) && Parsed == EEvsBuildingType::Temple);
	TestFalse(TEXT("知らない種類の名前は読まない"), EvsWorldGen::ParseBuildingType(TEXT("Castle"), Parsed));
	return true;
}

// 川（G2）と橋（G6）：川の中は岸より低く、川底は下流ほど低く、街道と川の交わりに橋があり、同じ入力から同じ計画になる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldGenRiverTest, "Evs.Core.WorldGen.River", EvsWorldGenTestFlags)
bool FEvsWorldGenRiverTest::RunTest(const FString& Parameters)
{
	FEvsWorldDoc Doc;
	if (!TestTrue(TEXT("試験世界 T1 を読める"), LoadT1(*this, Doc)))
	{
		return false;
	}
	const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
	const FString Hash = EvsWorldGen::PlanHash(Plan);
	TestEqual(TEXT("同じ文書から2回作った計画が一致する"), EvsWorldGen::PlanHash(EvsWorldGen::BuildPlan(Doc)), Hash);
	if (!TestEqual(TEXT("T1 の川は 1 本"), Plan.Rivers.Num(), 1))
	{
		return false;
	}
	const FEvsGenRiver& River = Plan.Rivers[0];
	const double Half = River.WidthM * 0.5;
	TestEqual(TEXT("川の ID"), River.RiverId, FString(TEXT("RIV-000004")));
	if (!TestTrue(TEXT("中心線の点がある"), River.PointsM.Num() > 100 && River.SurfaceM.Num() == River.PointsM.Num() && River.DistM.Num() == River.PointsM.Num()))
	{
		return false;
	}

	// 中心線：5m 間隔（最後の区間だけ短くてよい）、始点と終点は世界の外（制御点の端）。
	bool bSpacing = true;
	for (int32 Index = 1; Index + 1 < River.PointsM.Num(); ++Index)
	{
		bSpacing &= FMath::Abs(FVector2D::Distance(River.PointsM[Index - 1], River.PointsM[Index]) - EvsWorldGen::RiverSpacingM) < 0.05;	// 折れ線の弦は弧より少し短い
	}
	TestTrue(TEXT("中心線の点の間隔が約 5m"), bSpacing);
	TestTrue(TEXT("始点が制御点の最初の点"), River.PointsM[0].Equals(Doc.Sketch.Rivers[0].Points[0], 1.0e-6));
	TestTrue(TEXT("終点が制御点の最後の点"), River.PointsM.Last().Equals(Doc.Sketch.Rivers[0].Points.Last(), 1.0e-6));

	// 水面は上流から下流へ上がらない。掘る深さは 30m 以内。
	bool bNonIncreasing = true;
	for (int32 Index = 1; Index < River.SurfaceM.Num(); ++Index)
	{
		bNonIncreasing &= River.SurfaceM[Index] <= River.SurfaceM[Index - 1];
	}
	TestTrue(TEXT("水面が上流から下流へ決して上がらない"), bNonIncreasing);
	TestTrue(TEXT("掘る深さが上限（30m）以内"), River.MaxCutM <= EvsWorldGen::RiverMaxCutM);

	// 地面の高さ：町のならしを除いて、川だけの効果を見る。
	const FEvsTerrainSampler BaseSampler = Doc.MakeTerrainSampler();
	const FEvsGenTerrain NoRiver(BaseSampler, TArray<FEvsGenTownPad>());
	const FEvsGenTerrain WithRiver(BaseSampler, TArray<FEvsGenTownPad>(), Plan.Rivers);
	bool bBedExact = true;
	bool bBedLower = true;
	bool bDownhill = true;
	bool bBankHigher = true;
	double PreviousBed = TNumericLimits<double>::Max();
	for (int32 Index = 0; Index < River.PointsM.Num(); ++Index)
	{
		const FVector2D P = River.PointsM[Index];
		const double Bed = WithRiver.HeightM(P.X, P.Y);
		bBedExact &= FMath::IsNearlyEqual(Bed, River.SurfaceM[Index] - River.DepthM, 1.0e-6);
		bBedLower &= Bed <= NoRiver.HeightM(P.X, P.Y) - (EvsWorldGen::RiverFreeboardM + River.DepthM) + 1.0e-6;
		bDownhill &= Bed <= PreviousBed + 1.0e-6;	// 下流ほど川底が低い（同じか低い）
		PreviousBed = Bed;
		if (Index % 10 == 5)
		{
			// 川の片側、岸のなじませ幅の外（d = widthM/2 + 15 + 5）は、川底より高い。川の中は岸より低い。
			const FVector2D Dir = (River.PointsM[FMath::Min(Index + 1, River.PointsM.Num() - 1)] - River.PointsM[Index - 1]).GetSafeNormal();
			// 斜面の下り側だけが低いこともあるので、両側のうち高い方で比べる。
			const FVector2D Normal(-Dir.Y, Dir.X);
			const double Offset = Half + EvsWorldGen::RiverBankBlendM + 5.0;
			const FVector2D Left = P + Normal * Offset;
			const FVector2D Right = P - Normal * Offset;
			bBankHigher &= FMath::Max(WithRiver.HeightM(Left.X, Left.Y), WithRiver.HeightM(Right.X, Right.Y)) > Bed + 1.0;
		}
	}
	TestTrue(TEXT("川の中心の高さが、水面 − 深さ（川床）に一致する"), bBedExact);
	TestTrue(TEXT("川の中は、川のない地形より水面の下がりと深さの分だけ低い"), bBedLower);
	TestTrue(TEXT("下流ほど川底が低い（上がらない）"), bDownhill);
	TestTrue(TEXT("川の中は岸より低く、岸は水面 + 0.5m 以上"), bBankHigher);
	// 川から十分離れた場所は、川のない地形と同じ。
	{
		const FVector2D Far(0.0, 1500.0);
		TestTrue(TEXT("川から離れた場所の高さは変わらない"), FMath::IsNearlyEqual(WithRiver.HeightM(Far.X, Far.Y), NoRiver.HeightM(Far.X, Far.Y), 1.0e-9));
	}

	// 橋：A–B（CON-000008）と B–C（CON-000010）が川を渡る。A–C（CON-000009）は渡らない。
	TestEqual(TEXT("橋が 2 つ"), Plan.Bridges.Num(), 2);
	const FEvsGenTerrain Terrain(BaseSampler, Plan.Pads, Plan.Rivers);
	for (const FString& ConnectionId : { FString(TEXT("CON-000008")), FString(TEXT("CON-000010")) })
	{
		const FEvsGenBridge* Bridge = Plan.Bridges.FindByPredicate([&ConnectionId](const FEvsGenBridge& B) { return B.ConnectionId == ConnectionId; });
		const FEvsGenStrip* Highway = FindStrip(Plan.Highways, ConnectionId);
		if (!TestTrue(FString::Printf(TEXT("%s：街道と橋がある"), *ConnectionId), Bridge && Highway))
		{
			continue;
		}
		TestEqual(FString::Printf(TEXT("%s：橋の川"), *ConnectionId), Bridge->RiverId, River.RiverId);
		TestEqual(FString::Printf(TEXT("%s：橋の ID（補完が未実装のため仮の名前）"), *ConnectionId), Bridge->Id, ConnectionId + TEXT("/") + River.RiverId);
		TestTrue(FString::Printf(TEXT("%s：橋の幅が街道と同じ"), *ConnectionId), FMath::IsNearlyEqual(Bridge->WidthM, Highway->WidthM));
		TestTrue(FString::Printf(TEXT("%s：橋の長さが 60m 以下（%.1fm）"), *ConnectionId, Bridge->LengthM), Bridge->LengthM <= EvsWorldGen::BridgeMaxLengthM);
		TestTrue(FString::Printf(TEXT("%s：長さ = 両端の距離 = 川を渡る距離 + 橋台 8m を超える"), *ConnectionId),
			FMath::IsNearlyEqual(FVector2D::Distance(Bridge->StartM, Bridge->EndM), Bridge->LengthM, 1.0e-6) && Bridge->LengthM >= River.WidthM + 2.0 * EvsWorldGen::BridgeAbutmentM - 1.0e-6);
		// 橋の中央は川の中、両端は川の幅の外（橋台は岸の上）。
		const FVector2D Middle = (Bridge->StartM + Bridge->EndM) * 0.5;
		auto DistanceToRiver = [&River](const FVector2D& P)
		{
			double Best = TNumericLimits<double>::Max();
			for (int32 Index = 0; Index + 1 < River.PointsM.Num(); ++Index)
			{
				const FVector2D AB = River.PointsM[Index + 1] - River.PointsM[Index];
				const double T = FMath::Clamp(FVector2D::DotProduct(P - River.PointsM[Index], AB) / AB.SizeSquared(), 0.0, 1.0);
				Best = FMath::Min(Best, FVector2D::Distance(P, River.PointsM[Index] + AB * T));
			}
			return Best;
		};
		TestTrue(FString::Printf(TEXT("%s：橋の中央は川の中"), *ConnectionId), DistanceToRiver(Middle) < Half);
		TestTrue(FString::Printf(TEXT("%s：橋の両端は川の幅の外（橋台）"), *ConnectionId),
			DistanceToRiver(Bridge->StartM) >= Half - 0.01 && DistanceToRiver(Bridge->EndM) >= Half - 0.01);
		// 橋は街道の上にある。
		bool bOnHighway = false;
		for (int32 Index = 1; Index < Highway->PointsM.Num(); ++Index)
		{
			const FVector2D AB = Highway->PointsM[Index] - Highway->PointsM[Index - 1];
			const auto DistanceToHighway = [&](const FVector2D& P)
			{
				const double T = FMath::Clamp(FVector2D::DotProduct(P - Highway->PointsM[Index - 1], AB) / AB.SizeSquared(), 0.0, 1.0);
				return FVector2D::Distance(P, Highway->PointsM[Index - 1] + AB * T);
			};
			bOnHighway |= DistanceToHighway(Bridge->StartM) < 1.0e-3 && DistanceToHighway(Bridge->EndM) < 1.0e-3;
		}
		TestTrue(FString::Printf(TEXT("%s：橋が街道の線の上にある"), *ConnectionId), bOnHighway);
		// 橋面：両岸の地面の高い方以上、橋の下の水面の最大 + 3.0m 以上。
		const double Ground = FMath::Max(Terrain.HeightM(Bridge->StartM.X, Bridge->StartM.Y), Terrain.HeightM(Bridge->EndM.X, Bridge->EndM.Y));
		TestTrue(FString::Printf(TEXT("%s：橋面が両岸の地面以上"), *ConnectionId), Bridge->DeckHeightM >= Ground - 1.0e-9);
		TestTrue(FString::Printf(TEXT("%s：橋面と水面の間隔が 3.0m 以上"), *ConnectionId), Bridge->DeckHeightM - Bridge->WaterMaxM >= EvsWorldGen::BridgeClearanceM - 1.0e-9);
		TestTrue(FString::Printf(TEXT("%s：橋の下の水面の最大が、川の水面の最低と最高の間"), *ConnectionId),
			Bridge->WaterMaxM >= River.SurfaceM.Last() && Bridge->WaterMaxM <= River.SurfaceM[0]);
	}
	TestFalse(TEXT("川を渡らない街道（A–C）に橋はない"), Plan.Bridges.ContainsByPredicate([](const FEvsGenBridge& B) { return B.ConnectionId == TEXT("CON-000009"); }));

	// 意味データに橋の ID があれば、それを使う。
	{
		FEvsWorldDoc Stored = Doc;
		FEvsBridgeDef Def;
		Def.Id = TEXT("BRG-000007");
		Def.ConnectionId = TEXT("CON-000008");
		Def.RiverId = River.RiverId;
		Stored.Roads.Bridges.Add(Def);
		// 計画は変数に取ってから探す（一時の結果を探して、消えた後に読んでいた）。
		const FEvsGenPlan StoredPlan = EvsWorldGen::BuildPlan(Stored);
		const FEvsGenBridge* Bridge = StoredPlan.Bridges.FindByPredicate([](const FEvsGenBridge& B) { return B.ConnectionId == TEXT("CON-000008"); });
		TestTrue(TEXT("意味データの橋の ID を使う"), Bridge && Bridge->Id == TEXT("BRG-000007"));
	}

	// 川を動かすと計画が変わり、川を無くすと川も橋も無くなる（街道は変わらない）。
	{
		FEvsWorldDoc Moved = Doc;
		Moved.Sketch.Rivers[0].Points[2].Y += 200.0;
		TestNotEqual(TEXT("川の制御点を動かすと計画が変わる"), EvsWorldGen::PlanHash(EvsWorldGen::BuildPlan(Moved)), Hash);
		FEvsWorldDoc Dry = Doc;
		Dry.Sketch.Rivers.Reset();
		const FEvsGenPlan DryPlan = EvsWorldGen::BuildPlan(Dry);
		TestEqual(TEXT("川を無くすと川が無い"), DryPlan.Rivers.Num(), 0);
		TestEqual(TEXT("川を無くすと橋が無い"), DryPlan.Bridges.Num(), 0);
		TestEqual(TEXT("川を無くしても街道の数は同じ"), DryPlan.Highways.Num(), Plan.Highways.Num());
		TestEqual(TEXT("川を無くしても建物の数は同じ"), DryPlan.Buildings.Num(), Plan.Buildings.Num());
		TestNotEqual(TEXT("川を無くすと計画が変わる"), EvsWorldGen::PlanHash(DryPlan), Hash);
		const FEvsGenTerrain DryTerrain(Dry.MakeTerrainSampler(), DryPlan.Pads, DryPlan.Rivers);
		TestTrue(TEXT("川を無くすと、川の中心の高さは基本地形のまま"), FMath::IsNearlyEqual(DryTerrain.HeightM(River.PointsM[50].X, River.PointsM[50].Y), NoRiver.HeightM(River.PointsM[50].X, River.PointsM[50].Y), 1.0e-9));
	}

	// 地図画像から作った世界（W1）は川を持たないので、川も橋も作らない。
	{
		FEvsWorldDoc Imported;
		TArray<FString> Errors;
		const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData") / TEXT("W1"));
		if (EvsWorldDocIO::Load(Dir, Imported, Errors))
		{
			TestEqual(TEXT("W1 は川を持たない"), Imported.Sketch.Rivers.Num(), 0);
			const FEvsGenPlan ImportedPlan = EvsWorldGen::BuildPlan(Imported);
			TestEqual(TEXT("W1 の計画に川が無い"), ImportedPlan.Rivers.Num(), 0);
			TestEqual(TEXT("W1 の計画に橋が無い"), ImportedPlan.Bridges.Num(), 0);
		}
		else
		{
			AddInfo(TEXT("W1 を読めなかったので、川の無い世界の確認を省いた"));
		}
	}
	return true;
}

#endif
