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

#endif
