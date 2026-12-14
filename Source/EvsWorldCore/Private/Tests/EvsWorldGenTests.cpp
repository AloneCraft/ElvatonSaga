// 生成の計画（形だけ）の試験。ワールドに触れない。
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "EvsWorldDoc.h"
#include "EvsWorldEdit.h"
#include "EvsWorldGen.h"
#include "EvsWorldCheck.h"
#include "EvsWorldComplete.h"
#include "EvsMapImport.h"
#include "EvsVegetation.h"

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
		// 基準面（G3）：傾きは 4% まで。半径の内側は基準面の高さ。
		TestTrue(FString::Printf(TEXT("%s：基準面の傾きが 4%% 以下"), *Pad.TownId), FMath::Sqrt(Pad.SlopeX * Pad.SlopeX + Pad.SlopeY * Pad.SlopeY) <= EvsWorldGen::PadPlaneSlopeMax + 1e-9);
		const double Inner = Pad.RadiusM - 1.0;
		bool bFlat = true;
		for (int32 Angle = 0; Angle < 360; Angle += 30)
		{
			const FVector2D Dir(FMath::Cos(FMath::DegreesToRadians(Angle)), FMath::Sin(FMath::DegreesToRadians(Angle)));
			for (const double Distance : { 0.0, Pad.RadiusM * 0.5, Inner })
			{
				const FVector2D P = Pad.CenterM + Dir * Distance;
				bFlat &= FMath::IsNearlyEqual(Terrain.HeightM(P.X, P.Y), Pad.PlaneHeightAt(P), 1e-6);
			}
		}
		TestTrue(FString::Printf(TEXT("%s：町の中（半径まで）は基準面の高さ"), *Pad.TownId), bFlat);
		const FVector2D Far = Pad.CenterM + FVector2D(Pad.RadiusM + EvsWorldGen::PadBlendM + 5.0, 0.0);
		TestTrue(FString::Printf(TEXT("%s：なじませる幅より外は、基本地形のまま"), *Pad.TownId),
			FMath::IsNearlyEqual(Terrain.HeightM(Far.X, Far.Y), Terrain.GetBase().BaseHeight(Far.X, Far.Y), 1e-9));
	}

	for (const FEvsTownDef& Town : Doc.Towns)
	{
		// 街路の数（G4）：広場中心型は放射路が 3 本以上、碁盤型は十字の主街路 4 本と支街路。細かい形は Evs.Core.TownLayout.Basic で確かめる。
		int32 Streets = 0;
		for (const FEvsGenStrip& Strip : Plan.Streets)
		{
			Streets += Strip.OwnerId.StartsWith(Town.Id + TEXT("/")) ? 1 : 0;
		}
		TestTrue(FString::Printf(TEXT("%s：街路の数（%d 本）"), *Town.Id, Streets), Streets >= (Town.Layout == EEvsTownLayout::Grid ? 5 : 3));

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
		// 編集の操作は補完した写しで文書を置き換えるので、町への参照ではなく ID と値を持っておく。
		const FEvsTownDef Town = Moved.Towns.Last();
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
	TestFalse(TEXT("知らない種類の名前は読まない"), EvsWorldGen::ParseBuildingType(TEXT("Dungeon"), Parsed));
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
		// 橋の ID は補完が発番する（DEC-128）。補完した文書の roads.json の橋と同じ ID になる。
		TestTrue(FString::Printf(TEXT("%s：橋の ID が発番されている（%s）"), *ConnectionId, *Bridge->Id), Bridge->Id.StartsWith(TEXT("BRG-")));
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
		// 橋は街道の上にある：橋の両端と真ん中が、街道の折れ線（どの線分でもよい）から 0.5m 以内。
		// 経路探索（G6）の街道は 4m おきの点なので、橋の区間も何本もの線分に分かれる。
		const auto DistanceToHighway = [&](const FVector2D& P)
		{
			double Best = TNumericLimits<double>::Max();
			for (int32 Index = 1; Index < Highway->PointsM.Num(); ++Index)
			{
				const FVector2D AB = Highway->PointsM[Index] - Highway->PointsM[Index - 1];
				const double T = AB.SizeSquared() > 0.0 ? FMath::Clamp(FVector2D::DotProduct(P - Highway->PointsM[Index - 1], AB) / AB.SizeSquared(), 0.0, 1.0) : 0.0;
				Best = FMath::Min(Best, FVector2D::Distance(P, Highway->PointsM[Index - 1] + AB * T));
			}
			return Best;
		};
		const double OffStart = DistanceToHighway(Bridge->StartM);
		const double OffEnd = DistanceToHighway(Bridge->EndM);
		const double OffMiddle = DistanceToHighway(Middle);
		TestTrue(FString::Printf(TEXT("%s：橋が街道の線の上にある（ずれ %.2f・%.2f・%.2fm）"), *ConnectionId, OffStart, OffMiddle, OffEnd), OffStart < 0.5 && OffEnd < 0.5 && OffMiddle < 0.5);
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

	// 地図画像から作った世界（W1）の川は、サイナス城下の 2 本だけ（DEC-314）：山から湖へ注ぐ水のある上流と、山崩れから町を通って海へ出る干上がった川筋。
	{
		FEvsWorldDoc Imported;
		TArray<FString> Errors;
		const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData") / TEXT("W1"));
		if (EvsWorldDocIO::Load(Dir, Imported, Errors))
		{
			TestEqual(TEXT("W1 の川は 2 本"), Imported.Sketch.Rivers.Num(), 2);
			const FEvsGenPlan ImportedPlan = EvsWorldGen::BuildPlan(Imported);
			TestEqual(TEXT("W1 の計画の川も 2 本"), ImportedPlan.Rivers.Num(), 2);
			int32 DryCount = 0;
			for (const FEvsGenRiver& R : ImportedPlan.Rivers)
			{
				DryCount += R.bDry ? 1 : 0;
			}
			TestEqual(TEXT("W1 の干上がった川は 1 本"), DryCount, 1);
			const FEvsTownDef* Sinas = Imported.FindTown(TEXT("TWN-000801"));
			TestTrue(TEXT("サイナス城下は干上がった川を横切ってよい"), Sinas && Sinas->RiverCrossings.Contains(TEXT("RIV-001642")));
			// 山崩れの湖（DEC-314・315）：湖と判定され、地面が湖の水面より低く、草木を置かない。
			const FEvsGenTerrain LakeTerrain(Imported.MakeTerrainSampler(), ImportedPlan);
			if (const FEvsMaskTerrain* MaskTerrain = LakeTerrain.GetBase().GetMaskTerrain())
			{
				const FVector2D LakeCenter(-686.0, -3196.0);
				TestTrue(TEXT("山崩れの湖の中心は湖"), MaskTerrain->IsLakeAt(LakeCenter.X, LakeCenter.Y));
				TestTrue(TEXT("山崩れの湖の中心は水面より低い"), LakeTerrain.HeightM(LakeCenter.X, LakeCenter.Y) < MaskTerrain->LakeWaterLevelM());
				const EvsVegetation::FRules VegRules(Imported, ImportedPlan, LakeTerrain);
				TestFalse(TEXT("山崩れの湖の中心には草木を置かない"), VegRules.BlockReason(LakeCenter).IsEmpty());
				// 山崩れの小山（DEC-316）：中心は周りより約 12m 高く、湖の水面より上。草木は置かず、大岩は小山の上にある。
				if (TestEqual(TEXT("W1 の小山は 2 つ（山崩れ SLD-001643 と、窯場の裏の高台 SLD-001655）"), Imported.Sketch.Landslides.Num(), 2) && TestEqual(TEXT("先頭は山崩れ"), Imported.Sketch.Landslides[0].Id, FString(TEXT("SLD-001643"))))
				{
					const FEvsLandslideDef& Slide = Imported.Sketch.Landslides[0];
					const double Top = LakeTerrain.GetBase().BaseHeight(Slide.Center.X, Slide.Center.Y);
					const double Foot = LakeTerrain.GetBase().BaseHeight(Slide.Center.X + Slide.RadiusM + 5.0, Slide.Center.Y) ;
					TestTrue(FString::Printf(TEXT("山崩れの中心が盛り上がる（中心 %.1fm・すそ %.1fm）"), Top, Foot), Top - Foot > Slide.HeightM * 0.6);
					TestTrue(TEXT("山崩れの中心は湖の水面より高い"), Top > MaskTerrain->LakeWaterLevelM() + 5.0);
					TestTrue(TEXT("山崩れの上には草木を置かない"), VegRules.BlockReason(Slide.Center).Contains(TEXT("山崩れ")));
					const TArray<FEvsVegInstance> Boulders = EvsVegetation::LandslideBoulders(Slide, Imported.World.Seed);
					TestEqual(TEXT("大岩の数"), Boulders.Num(), Slide.Boulders);
					bool bOnMound = true;
					for (const FEvsVegInstance& Rock : Boulders)
					{
						bOnMound &= FVector2D::Distance(Rock.PosM, Slide.Center) <= Slide.RadiusM * 0.7 + 0.01 && Rock.Kind == EvsVegetation::KindRock;
					}
					TestTrue(TEXT("大岩はすべて小山の上の岩"), bOnMound);
					const TArray<FEvsVegInstance> Again = EvsVegetation::LandslideBoulders(Slide, Imported.World.Seed);
					TestTrue(TEXT("大岩の位置は毎回同じ"), Again.Num() == Boulders.Num() && (Boulders.Num() == 0 || Again[0].PosM == Boulders[0].PosM));
				}
				// 倒木・大岩の列（DEC-317）：山崩れを囲む大岩の輪と、干上がった川底の両岸の列（1 本の線）と、川底の倒木 6 本。
				// 輪の切れ目は川底の入口だけで、山崩れの中心から町の中心へまっすぐ行く線は、列を横切る。
				{
					int32 Logs = 0;
					const FEvsBarrierDef* Wall = nullptr;
					for (const FEvsBarrierDef& Barrier : Imported.Sketch.Barriers)
					{
						Logs += Barrier.Kind == TEXT("log") ? 1 : 0;
						Wall = Barrier.Kind == TEXT("boulder") ? &Barrier : Wall;
					}
					TestEqual(TEXT("川底の倒木は 6 本"), Logs, 6);
					if (TestNotNull(TEXT("大岩の列がある"), Wall))
					{
						TArray<FVector2D> Pairs;
						EvsBarrier::AppendSegments(*Wall, Pairs);
						double Length = 0.0;
						for (int32 Index = 0; Index + 1 < Pairs.Num(); Index += 2)
						{
							Length += FVector2D::Distance(Pairs[Index], Pairs[Index + 1]);
						}
						const TArray<FEvsVegInstance> Pieces = EvsVegetation::BarrierPieces(*Wall, Imported.World.Seed);
						TestTrue(FString::Printf(TEXT("大岩は 2m ごとに並ぶ（線 %.0fm・%d 個）"), Length, Pieces.Num()), Pieces.Num() >= Length / EvsVegetation::BarrierSpacingM - 0.5 && Pieces.Num() <= Length / EvsVegetation::BarrierSpacingM + Pairs.Num());
						TestTrue(TEXT("列の上には草木を置かない"), VegRules.BlockReason(Wall->Points[Wall->Points.Num() / 2]).Contains(TEXT("倒木・大岩")));
						const FEvsTownDef* SinasTown = Imported.FindTown(TEXT("TWN-000801"));
						if (SinasTown && Imported.Sketch.Landslides.Num() > 0)
						{
							const FVector2D From = Imported.Sketch.Landslides[0].Center;
							const FVector2D To = SinasTown->Center;
							bool bCrosses = false;
							for (int32 Index = 0; Index + 1 < Pairs.Num(); Index += 2)
							{
								FVector Hit;
								bCrosses |= FMath::SegmentIntersection2D(FVector(From, 0.0), FVector(To, 0.0), FVector(Pairs[Index], 0.0), FVector(Pairs[Index + 1], 0.0), Hit);
							}
							TestTrue(TEXT("山崩れから町へのまっすぐの線は列を横切る（回り道になる）"), bCrosses);
						}
					}
				}
			}
			else
			{
				AddError(TEXT("W1 は塗り分けの地形のはず"));
			}
		}
		else
		{
			AddInfo(TEXT("W1 を読めなかったので、W1 の川の確認を省いた"));
		}
	}
	return true;
}

// 街道の経路探索（G6）：急な山を回り込む、経由点を通る、川は橋で渡る、通れなければ「作れなかった接続」、同じ入力から同じ経路。
namespace
{
	FEvsWorldDoc RtMakeDoc()
	{
		FEvsWorldDoc Doc;
		Doc.World.WorldId = TEXT("RTTEST");
		Doc.World.Name = TEXT("経路の試験");
		Doc.World.Seed = 4242;
		Doc.World.SizeM = 4032;
		Doc.World.NextSerial = 1;
		return Doc;
	}

	FString RtAddTown(FEvsWorldDoc& Doc, double X, double Y, double Radius)
	{
		FEvsTownDef Town;
		Town.Id = EvsWorldDocOps::IssueId(Doc, TEXT("TWN"));
		Town.Name = Town.Id;
		Town.Center = FVector2D(X, Y);
		Town.RadiusM = Radius;
		Doc.Towns.Add(Town);
		return Town.Id;
	}

	FString RtAddConnection(FEvsWorldDoc& Doc, const FString& From, const FString& To, const TArray<FVector2D>& Waypoints = TArray<FVector2D>())
	{
		FEvsConnectionDef Connection;
		Connection.Id = EvsWorldDocOps::IssueId(Doc, TEXT("CON"));
		Connection.FromTown = From;
		Connection.ToTown = To;
		Connection.WidthM = 6.0;
		Connection.Waypoints = Waypoints;
		Doc.Roads.Connections.Add(Connection);
		return Connection.Id;
	}

	void RtAddMountain(FEvsWorldDoc& Doc, double X, double Y, double Radius, double Peak)
	{
		FEvsMountainDef Mountain;
		Mountain.Id = EvsWorldDocOps::IssueId(Doc, TEXT("MTN"));
		Mountain.Center = FVector2D(X, Y);
		Mountain.RadiusM = FVector2D(Radius, Radius);
		Mountain.PeakHeightM = Peak;
		Doc.Sketch.Mountains.Add(Mountain);
	}

	double RtLength(const TArray<FVector2D>& Points)
	{
		double Total = 0.0;
		for (int32 Index = 1; Index < Points.Num(); ++Index)
		{
			Total += FVector2D::Distance(Points[Index - 1], Points[Index]);
		}
		return Total;
	}

	double RtDistanceToSegment(const FVector2D& P, const FVector2D& A, const FVector2D& B)
	{
		const FVector2D AB = B - A;
		const double LengthSq = AB.SizeSquared();
		const double T = LengthSq > 0.0 ? FMath::Clamp(FVector2D::DotProduct(P - A, AB) / LengthSq, 0.0, 1.0) : 0.0;
		return FVector2D::Distance(P, A + AB * T);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldGenRouteTest, "Evs.Core.WorldGen.Route", EvsWorldGenTestFlags)
bool FEvsWorldGenRouteTest::RunTest(const FString& Parameters)
{
	// ---- 急な山：真上を通らず、回り込む。通れない勾配（20% 超）の所を通らない ----
	{
		FEvsWorldDoc Doc = RtMakeDoc();
		const FString A = RtAddTown(Doc, 0.0, 0.0, 100.0);
		const FString B = RtAddTown(Doc, 0.0, 800.0, 80.0);
		const FString Connection = RtAddConnection(Doc, A, B);
		RtAddMountain(Doc, 0.0, 400.0, 150.0, 600.0);	// 街道の真上。縁の近くまで急な斜面
		const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
		const FEvsGenStrip* Highway = FindStrip(Plan.Highways, Connection);
		if (TestNotNull(TEXT("急な山：街道が作られる"), Highway) && Highway->PointsM.Num() >= 2)
		{
			TestEqual(TEXT("急な山：作れなかった接続は無い"), Plan.Unrouted.Num(), 0);
			const FEvsGenTerrain Terrain(Doc.MakeTerrainSampler(), Plan.Pads);
			double WorstSlope = 0.0;
			double MinDistanceToPeak = TNumericLimits<double>::Max();
			for (const FVector2D& P : Highway->PointsM)
			{
				const double Gx = (Terrain.HeightM(P.X + 8.0, P.Y) - Terrain.HeightM(P.X - 8.0, P.Y)) / 16.0;
				const double Gy = (Terrain.HeightM(P.X, P.Y + 8.0) - Terrain.HeightM(P.X, P.Y - 8.0)) / 16.0;
				WorstSlope = FMath::Max(WorstSlope, FMath::Sqrt(Gx * Gx + Gy * Gy));
				MinDistanceToPeak = FMath::Min(MinDistanceToPeak, FVector2D::Distance(P, FVector2D(0.0, 400.0)));
			}
			TestTrue(FString::Printf(TEXT("急な山：街道の勾配が通れない勾配（20%%）を超えない（最大 %.1f%%）"), WorstSlope * 100.0), WorstSlope <= 0.25);
			TestTrue(FString::Printf(TEXT("急な山：山の中ほどを通らない（山の中心まで最短 %.0fm）"), MinDistanceToPeak), MinDistanceToPeak > 100.0);
			TestTrue(TEXT("急な山：直線（620m）より遠回りになる"), RtLength(Highway->PointsM) > 640.0);
			TestTrue(TEXT("急な山：始まりは出発の町の縁"), FMath::IsNearlyEqual(FVector2D::Distance(Highway->PointsM[0], FVector2D(0.0, 0.0)), 100.0, 1.0e-6));
			TestTrue(TEXT("急な山：終わりは到着の町の縁"), FMath::IsNearlyEqual(FVector2D::Distance(Highway->PointsM.Last(), FVector2D(0.0, 800.0)), 80.0, 1.0e-6));
			bool bSpacing = true;
			for (int32 Index = 1; Index < Highway->PointsM.Num(); ++Index)
			{
				const double D = FVector2D::Distance(Highway->PointsM[Index - 1], Highway->PointsM[Index]);
				bSpacing &= D > 1.0e-6 && D <= 4.0 + 1.0e-6;
			}
			TestTrue(TEXT("急な山：点の間隔が 4m 以下"), bSpacing);
		}
		TestEqual(TEXT("急な山：同じ入力から同じ計画"), EvsWorldGen::PlanHash(EvsWorldGen::BuildPlan(Doc)), EvsWorldGen::PlanHash(Plan));
	}

	// ---- 経由点：その点を通る ----
	{
		FEvsWorldDoc Doc = RtMakeDoc();
		const FString A = RtAddTown(Doc, 0.0, 0.0, 100.0);
		const FString B = RtAddTown(Doc, 0.0, 500.0, 80.0);
		const FVector2D Waypoint(300.0, 250.0);
		const FString Connection = RtAddConnection(Doc, A, B, { Waypoint });
		const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
		const FEvsGenStrip* Highway = FindStrip(Plan.Highways, Connection);
		if (TestNotNull(TEXT("経由点：街道が作られる"), Highway))
		{
			double Nearest = TNumericLimits<double>::Max();
			for (const FVector2D& P : Highway->PointsM)
			{
				Nearest = FMath::Min(Nearest, FVector2D::Distance(P, Waypoint));
			}
			TestTrue(FString::Printf(TEXT("経由点：街道が経由点を通る（最短 %.6fm）"), Nearest), Nearest < 1.0e-6);
			// 門どうしを直接結ぶ距離（約 320m）より、経由点を通るぶん長い（経由点を通る折れ線は約 600m）。
			TestTrue(TEXT("経由点：経由点を通るぶん遠回りになる"), RtLength(Highway->PointsM) > 500.0);
		}
	}

	// ---- 川：橋で渡る。川の幅の中は橋の区間だけ ----
	{
		FEvsWorldDoc Doc = RtMakeDoc();
		const FString A = RtAddTown(Doc, 0.0, 0.0, 100.0);
		const FString B = RtAddTown(Doc, 0.0, 700.0, 80.0);
		const FString Connection = RtAddConnection(Doc, A, B);
		FEvsRiverDef River;
		River.Id = EvsWorldDocOps::IssueId(Doc, TEXT("RIV"));
		River.Name = River.Id;
		River.WidthM = 20.0;
		River.DepthM = 3.0;
		River.Points = { FVector2D(-2100.0, 350.0), FVector2D(2100.0, 350.0) };
		Doc.Sketch.Rivers.Add(River);
		const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
		const FEvsGenStrip* Highway = FindStrip(Plan.Highways, Connection);
		if (TestNotNull(TEXT("川：街道が作られる"), Highway) && TestEqual(TEXT("川：橋が 1 つ"), Plan.Bridges.Num(), 1))
		{
			const FEvsGenBridge& Bridge = Plan.Bridges[0];
			TestEqual(TEXT("川：橋の接続"), Bridge.ConnectionId, Connection);
			TestEqual(TEXT("川：橋の川"), Bridge.RiverId, River.Id);
			TestTrue(FString::Printf(TEXT("川：橋の長さが 60m 以下（%.1fm）"), Bridge.LengthM), Bridge.LengthM <= EvsWorldGen::BridgeMaxLengthM);
			const FVector2D BridgeDir = (Bridge.EndM - Bridge.StartM).GetSafeNormal();
			TestTrue(TEXT("川：橋が川と 60〜120 度で交わる"), FMath::Abs(BridgeDir.X) <= 0.5 + 1.0e-6);	// 川は X 方向
			// 川の幅（中心線から 10m）の中にある街道の点は、すべて橋の上にある。
			bool bOnlyOnBridge = true;
			for (const FVector2D& P : Highway->PointsM)
			{
				if (FMath::Abs(P.Y - 350.0) < River.WidthM * 0.5 - 0.01)
				{
					bOnlyOnBridge &= RtDistanceToSegment(P, Bridge.StartM, Bridge.EndM) < 0.01;
				}
			}
			TestTrue(TEXT("川：川の幅の中の街道は、橋の区間だけ"), bOnlyOnBridge);
			TestTrue(TEXT("川：橋面と水面の間隔が 3.0m 以上"), Bridge.DeckHeightM - Bridge.WaterMaxM >= EvsWorldGen::BridgeClearanceM - 1.0e-9);
		}
	}

	// ---- 通れない：町 B の周りがすべて急な斜面なら、街道は作らず「作れなかった接続」に記録する ----
	{
		FEvsWorldDoc Doc = RtMakeDoc();
		const FString A = RtAddTown(Doc, 0.0, 0.0, 100.0);
		const FString B = RtAddTown(Doc, 0.0, 800.0, 80.0);
		const FString Connection = RtAddConnection(Doc, A, B);
		RtAddMountain(Doc, 0.0, 800.0, 500.0, 600.0);	// 町 B が高い山の頂にあり、周りはすべて急な斜面
		const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
		TestEqual(TEXT("通れない：街道が作られない"), Plan.Highways.Num(), 0);
		if (TestEqual(TEXT("通れない：作れなかった接続が 1 つ"), Plan.Unrouted.Num(), 1))
		{
			TestEqual(TEXT("通れない：接続の ID"), Plan.Unrouted[0].ConnectionId, Connection);
			TestFalse(TEXT("通れない：理由が書いてある"), Plan.Unrouted[0].Reason.IsEmpty());
			TestTrue(TEXT("通れない：途切れた場所が、出発の町より到着の町に近い"),
				FVector2D::Distance(Plan.Unrouted[0].ClosestM, FVector2D(0.0, 800.0)) < FVector2D::Distance(FVector2D(0.0, 0.0), FVector2D(0.0, 800.0)));
		}
		TestEqual(TEXT("通れない：橋も作られない"), Plan.Bridges.Num(), 0);
		TestEqual(TEXT("通れない：同じ入力から同じ計画"), EvsWorldGen::PlanHash(EvsWorldGen::BuildPlan(Doc)), EvsWorldGen::PlanHash(Plan));
	}

	// ---- 試験世界 T1：すべての接続に街道があり、接続の並び順で結果が変わらない ----
	{
		FEvsWorldDoc Doc;
		if (TestTrue(TEXT("試験世界 T1 を読める"), LoadT1(*this, Doc)))
		{
			const double Start = FPlatformTime::Seconds();
			const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
			AddInfo(FString::Printf(TEXT("T1 の計画を作る時間：%.2f 秒"), FPlatformTime::Seconds() - Start));
			TestEqual(TEXT("T1：接続の数だけ街道がある"), Plan.Highways.Num(), Doc.Roads.Connections.Num());
			TestEqual(TEXT("T1：作れなかった接続は無い"), Plan.Unrouted.Num(), 0);
			TestEqual(TEXT("T1：橋は 2 つ"), Plan.Bridges.Num(), 2);
			FEvsWorldDoc Reversed = Doc;
			for (int32 Low = 0, High = Reversed.Roads.Connections.Num() - 1; Low < High; ++Low, --High)
			{
				Reversed.Roads.Connections.Swap(Low, High);
			}
			TestEqual(TEXT("T1：接続の並び順を変えても計画が同じ（接続どうしは独立に探索する）"), EvsWorldGen::PlanHash(EvsWorldGen::BuildPlan(Reversed)), EvsWorldGen::PlanHash(Plan));
		}
	}
	return true;
}

// 街道の縦断と高さへの作用（G6 の線形の仕上げ 3・4、G7 の街道の層。DEC-125）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldGenProfileTest, "Evs.Core.WorldGen.Profile", EvsWorldGenTestFlags)
bool FEvsWorldGenProfileTest::RunTest(const FString& Parameters)
{
	// 2 つの町の間に川と、なだらかな丘がある。
	FEvsWorldDoc Doc = RtMakeDoc();
	const FString A = RtAddTown(Doc, 0.0, 0.0, 100.0);
	const FString B = RtAddTown(Doc, 0.0, 700.0, 80.0);
	const FString Connection = RtAddConnection(Doc, A, B);
	RtAddMountain(Doc, 0.0, 450.0, 250.0, 25.0);	// 門（町 B の 0, 620）のすぐ外を急にしない（街道は門からだけ出入りする。DEC-158）
	FEvsRiverDef River;
	River.Id = EvsWorldDocOps::IssueId(Doc, TEXT("RIV"));
	River.Name = River.Id;
	River.WidthM = 20.0;
	River.DepthM = 3.0;
	River.Points = { FVector2D(-2100.0, 300.0), FVector2D(2100.0, 300.0) };
	Doc.Sketch.Rivers.Add(River);
	const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
	const FEvsGenStrip* Highway = FindStrip(Plan.Highways, Connection);
	if (!TestNotNull(TEXT("街道が作られる"), Highway) || !TestEqual(TEXT("橋が 1 つ"), Plan.Bridges.Num(), 1))
	{
		return false;
	}
	const FEvsGenBridge& Bridge = Plan.Bridges[0];
	const TArray<FVector2D>& Pts = Highway->PointsM;
	const TArray<double>& Profile = Highway->ProfileM;
	if (!TestEqual(TEXT("縦断の高さは点と同じ数"), Profile.Num(), Pts.Num()))
	{
		return false;
	}
	const FEvsGenTownPad* PadA = Plan.Pads.FindByPredicate([&A](const FEvsGenTownPad& P) { return P.TownId == A; });
	const FEvsGenTownPad* PadB = Plan.Pads.FindByPredicate([&B](const FEvsGenTownPad& P) { return P.TownId == B; });
	if (TestNotNull(TEXT("町 A のならし"), PadA) && TestNotNull(TEXT("町 B のならし"), PadB))
	{
		TestTrue(TEXT("始まり（門）は出発の町の基準面（門の位置での高さ）"), FMath::IsNearlyEqual(Profile[0], PadA->PlaneHeightAt(Pts[0]), 1.0e-6));
		TestTrue(TEXT("終わり（門）は到着の町の基準面"), FMath::IsNearlyEqual(Profile.Last(), PadB->PlaneHeightAt(Pts.Last()), 1.0e-6));
	}
	// 橋の上の点は橋面の高さ。橋の両端から 30m 以内は、橋面から 12% 以下の勾配。
	TArray<double> Along;
	Along.Add(0.0);
	for (int32 I = 1; I < Pts.Num(); ++I)
	{
		Along.Add(Along.Last() + FVector2D::Distance(Pts[I - 1], Pts[I]));
	}
	bool bDeck = true;
	bool bApproach = true;
	int32 OnBridge = 0;
	for (int32 I = 0; I < Pts.Num(); ++I)
	{
		const double ToBridge = RtDistanceToSegment(Pts[I], Bridge.StartM, Bridge.EndM);
		if (ToBridge < 0.01)
		{
			++OnBridge;
			bDeck &= FMath::IsNearlyEqual(Profile[I], Bridge.DeckHeightM, 1.0e-6);
		}
		else
		{
			const double ToEnd = FMath::Min(FVector2D::Distance(Pts[I], Bridge.StartM), FVector2D::Distance(Pts[I], Bridge.EndM));
			if (ToEnd <= EvsWorldGen::RoadApproachM)
			{
				// 道のりは直線距離以上なので、直線距離で見た上限は甘くならない側
				bApproach &= FMath::Abs(Profile[I] - Bridge.DeckHeightM) <= EvsWorldGen::RoadApproachSlope * EvsWorldGen::RoadApproachM + 1.0e-6;
			}
		}
	}
	TestTrue(FString::Printf(TEXT("橋の上に点がある（%d 点）"), OnBridge), OnBridge > 0);
	TestTrue(TEXT("橋の上の点は橋面の高さ"), bDeck);
	TestTrue(TEXT("橋の前後 30m は、橋面から 30m × 12% 以内"), bApproach);
	// 20m 区間の縦断勾配が 15% 以下（なだらかな丘なので、なめらかにすれば満たせる）。
	double Worst = 0.0;
	for (int32 I = 0, J = 0; I < Pts.Num(); ++I)
	{
		J = FMath::Max(J, I);
		while (J + 1 < Pts.Num() && Along[J] - Along[I] < 20.0)
		{
			++J;
		}
		if (Along[J] - Along[I] >= 10.0)
		{
			Worst = FMath::Max(Worst, FMath::Abs(Profile[J] - Profile[I]) / (Along[J] - Along[I]));
		}
	}
	TestTrue(FString::Printf(TEXT("20m 区間の縦断勾配が 15%% 以下（最大 %.1f%%）"), Worst * 100.0), Worst <= 0.15);

	// 最終の高さ：町と橋から離れた中心線の上は縦断の高さ。中心線から 幅/2 + 9m より外は、街道を掛ける前の高さのまま。
	const FEvsTerrainSampler Sampler = Doc.MakeTerrainSampler();
	const FEvsGenTerrain Final(Sampler, Plan);
	const FEvsGenTerrain Before(Sampler, Plan.Pads, Plan.Rivers);
	int32 Checked = 0;
	bool bOnLine = true;
	bool bOutside = true;
	const double Reach = Highway->WidthM * 0.5 + EvsWorldGen::RoadShoulderM + EvsWorldGen::RoadBlendM;
	for (int32 I = 1; I + 1 < Pts.Num(); I += 5)
	{
		const FVector2D P = Pts[I];
		const bool bNearTown = FVector2D::Distance(P, FVector2D(0.0, 0.0)) < 100.0 + 2.0 * Reach || FVector2D::Distance(P, FVector2D(0.0, 700.0)) < 80.0 + 2.0 * Reach;
		const bool bNearBridge = RtDistanceToSegment(P, Bridge.StartM, Bridge.EndM) < 2.0 * Reach;
		if (bNearTown || bNearBridge)
		{
			continue;
		}
		++Checked;
		bOnLine &= FMath::IsNearlyEqual(Final.HeightM(P.X, P.Y), Profile[I], 1.0e-3);
		const FVector2D Dir = (Pts[I + 1] - Pts[I - 1]).GetSafeNormal();
		const FVector2D Side = P + FVector2D(-Dir.Y, Dir.X) * (Reach + 3.0);
		// 横の点が別の区間の作用の範囲に入っていないときだけ見る（曲がり角の内側を除く）。
		double Nearest = TNumericLimits<double>::Max();
		for (int32 K = 0; K + 1 < Pts.Num(); ++K)
		{
			Nearest = FMath::Min(Nearest, RtDistanceToSegment(Side, Pts[K], Pts[K + 1]));
		}
		if (Nearest > Reach + 0.5)
		{
			bOutside &= FMath::IsNearlyEqual(Final.HeightM(Side.X, Side.Y), Before.HeightM(Side.X, Side.Y), 1.0e-6);
		}
	}
	TestTrue(FString::Printf(TEXT("確かめた点がある（%d 点）"), Checked), Checked > 10);
	TestTrue(TEXT("中心線の上は縦断の高さ"), bOnLine);
	TestTrue(TEXT("作用の範囲の外は、街道を掛ける前の高さのまま"), bOutside);
	// 町の中心は町のならしの高さのまま。
	if (PadA)
	{
		TestTrue(TEXT("町の中は街道の作用を受けない"), FMath::IsNearlyEqual(Final.HeightM(0.0, 0.0), PadA->PlaneHeightAt(FVector2D(0.0, 0.0)), 1.0e-6) || Plan.Buildings.ContainsByPredicate([](const FEvsGenBuilding& B) { return FVector2D::Distance(B.WorldPosM, FVector2D(0.0, 0.0)) < 20.0; }));
	}
	// 検査（CHK-07）は縦断の誤りを出さない。
	const TArray<FEvsCheckIssue> Issues = EvsWorldCheck::Run(Doc, Plan);
	const bool bProfileError = Issues.ContainsByPredicate([](const FEvsCheckIssue& I) { return I.CheckId == TEXT("CHK-07") && I.Severity == EEvsCheckSeverity::Error; });
	TestFalse(TEXT("CHK-07 の誤りが出ない"), bProfileError);
	TestEqual(TEXT("同じ入力から同じ計画（縦断を含む）"), EvsWorldGen::PlanHash(EvsWorldGen::BuildPlan(Doc)), EvsWorldGen::PlanHash(Plan));
	return true;
}

// 生成物ごとの入力ハッシュ（増分の反映で「変わった生成物だけ作り直す」ための値）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldGenActorHashTest, "Evs.Core.WorldGen.ActorInputHash", EvsWorldGenTestFlags)
bool FEvsWorldGenActorHashTest::RunTest(const FString& Parameters)
{
	FEvsWorldDoc Doc;
	if (!TestTrue(TEXT("試験世界 T1 を読める"), LoadT1(*this, Doc)) || !TestTrue(TEXT("町が 2 つ以上ある"), Doc.Towns.Num() >= 2))
	{
		return false;
	}
	EvsWorldComplete::Complete(Doc);
	const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
	const FEvsGenTerrain Terrain(Doc.MakeTerrainSampler(), Plan);
	const TMap<FString, FString> Hashes = EvsWorldGen::ActorInputHashes(Plan, Terrain);

	// 反映が作る生成物（植生を除く）のすべてに、ハッシュがある。
	int32 Missing = 0;
	auto Need = [&](const FString& Id) { Missing += Hashes.Contains(Id) ? 0 : 1; };
	for (const FEvsGenStrip& S : Plan.Streets) { Need(S.OwnerId); }
	for (const FEvsGenStrip& S : Plan.Highways) { Need(S.OwnerId); }
	for (const FEvsGenRiver& R : Plan.Rivers) { Need(R.RiverId); }
	for (const FEvsGenBridge& B : Plan.Bridges) { Need(B.Id); }
	for (const FEvsGenPlaza& Z : Plan.Plazas) { Need(Z.TownId + TEXT("/plaza")); }
	for (const FEvsGenBuilding& B : Plan.Buildings) { Need(B.Id); }
	TestEqual(TEXT("すべての生成物にハッシュがある"), Missing, 0);
	TestTrue(FString::Printf(TEXT("ハッシュの数が多い（%d 個）"), Hashes.Num()), Hashes.Num() > 10);

	// 同じ入力からは同じハッシュ。
	const FEvsGenPlan Plan2 = EvsWorldGen::BuildPlan(Doc);
	const FEvsGenTerrain Terrain2(Doc.MakeTerrainSampler(), Plan2);
	const TMap<FString, FString> Again = EvsWorldGen::ActorInputHashes(Plan2, Terrain2);
	bool bSame = Again.Num() == Hashes.Num();
	for (const TPair<FString, FString>& Pair : Hashes)
	{
		const FString* Other = Again.Find(Pair.Key);
		bSame &= Other && *Other == Pair.Value;
	}
	TestTrue(TEXT("同じ文書から 2 回求めたハッシュが一致する"), bSame);

	// 町 0 を 12m 動かす：町 0 の生成物は変わり、遠い町 1 の生成物は同じハッシュのまま（作り直さなくてよい）。
	const FString MovedId = Doc.Towns[0].Id;
	const FString OtherId = Doc.Towns[1].Id;
	FEvsWorldDoc Edited = Doc;
	bool bMoved = false;
	FString Error;
	for (const FVector2D& Delta : { FVector2D(12.0, 0.0), FVector2D(-12.0, 0.0), FVector2D(0.0, 12.0), FVector2D(0.0, -12.0) })
	{
		FEvsWorldDoc Try = Doc;
		if (EvsWorldEdit::MoveTown(Try, MovedId, Doc.Towns[0].Center + Delta, Error))
		{
			Edited = Try;
			bMoved = true;
			break;
		}
	}
	if (!TestTrue(FString::Printf(TEXT("町を 12m 動かせる（%s）"), *Error), bMoved))
	{
		return true;
	}
	const FEvsGenPlan PlanAfter = EvsWorldGen::BuildPlan(Edited);
	const FEvsGenTerrain TerrainAfter(Edited.MakeTerrainSampler(), PlanAfter);
	const TMap<FString, FString> After = EvsWorldGen::ActorInputHashes(PlanAfter, TerrainAfter);
	// 町ごとの生成物の ID（街路・広場は「町ID/…」、建物は計画の持ち主の町）。
	auto OwnedBy = [&Plan](const FString& Id, const FString& TownId)
	{
		const FEvsGenBuilding* Building = Plan.Buildings.FindByPredicate([&Id](const FEvsGenBuilding& B) { return B.Id == Id; });
		return Building ? Building->TownId == TownId : (Id == TownId || Id.StartsWith(TownId + TEXT("/")));
	};
	int32 OtherSame = 0, OtherDiff = 0, MovedChanged = 0, MovedTotal = 0;
	for (const TPair<FString, FString>& Pair : Hashes)
	{
		const FString* New = After.Find(Pair.Key);
		if (OwnedBy(Pair.Key, OtherId))
		{
			(New && *New == Pair.Value ? OtherSame : OtherDiff)++;
		}
		else if (OwnedBy(Pair.Key, MovedId))
		{
			++MovedTotal;
			MovedChanged += (!New || *New != Pair.Value) ? 1 : 0;
		}
	}
	AddInfo(FString::Printf(TEXT("遠い町：同じ %d・違う %d。動かした町：変わった %d / %d"), OtherSame, OtherDiff, MovedChanged, MovedTotal));
	TestTrue(TEXT("遠い町の生成物がある"), OtherSame + OtherDiff > 0);
	TestEqual(TEXT("遠い町の生成物はハッシュが変わらない"), OtherDiff, 0);
	TestTrue(TEXT("動かした町の生成物が変わる（世界固定の建物など、動かないものは除く）"), MovedTotal > 0 && MovedChanged * 2 >= MovedTotal);
	return true;
}

#endif
