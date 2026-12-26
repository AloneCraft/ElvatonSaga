// 汚れ範囲（増分の反映のための影響範囲）の試験。ワールドに触れない。
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "EvsWorldDoc.h"
#include "EvsWorldEdit.h"
#include "EvsWorldComplete.h"
#include "EvsWorldGen.h"
#include "EvsWorldDirty.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsDirtyTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	// 試験世界 T1 を読み、補完して計画を作る（変更前の文書と計画）。
	bool EvsDirtyLoadBefore(FAutomationTestBase& Test, FEvsWorldDoc& OutDoc, FEvsGenPlan& OutPlan)
	{
		TArray<FString> Errors;
		const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData") / TEXT("T1"));
		if (!EvsWorldDocIO::Load(Dir, OutDoc, Errors))
		{
			for (const FString& Error : Errors)
			{
				Test.AddError(Error);
			}
			return false;
		}
		EvsWorldComplete::CompleteAndPlan(OutDoc, OutPlan);
		return true;
	}

	// 入力ハッシュ（EvsWorldGen::ActorInputHashes）が変更の前と後で違う生成物のうち、作り直す一覧に入っていない ID の数。
	// 反映は「ハッシュが同じなら残す」ので、ハッシュの変わった生成物が一覧から漏れると、増分の後に古い形とハッシュが残る（増分＝全再生成の不変条件）。
	int32 EvsDirtyMissedHashChanges(FAutomationTestBase& Test, const FEvsWorldDoc& Before, const FEvsGenPlan& PlanBefore, const FEvsWorldDoc& After, const FEvsGenPlan& PlanAfter, const FEvsDirtyArea& Dirty)
	{
		const FEvsTerrainSampler SamplerBefore = Before.MakeTerrainSampler();
		const FEvsTerrainSampler SamplerAfter = After.MakeTerrainSampler();
		const TMap<FString, FString> HashesBefore = EvsWorldGen::ActorInputHashes(PlanBefore, FEvsGenTerrain(SamplerBefore, PlanBefore));
		const TMap<FString, FString> HashesAfter = EvsWorldGen::ActorInputHashes(PlanAfter, FEvsGenTerrain(SamplerAfter, PlanAfter));
		int32 Missed = 0;
		for (const TPair<FString, FString>& Pair : HashesAfter)
		{
			const FString* Old = HashesBefore.Find(Pair.Key);
			if ((!Old || *Old != Pair.Value) && !Dirty.ActorIds.Contains(Pair.Key) && Missed++ < 3)
			{
				Test.AddInfo(FString::Printf(TEXT("入力ハッシュが変わったのに作り直さない生成物：%s"), *Pair.Key));
			}
		}
		return Missed;
	}

	// 点の周りの正方形（半幅 HalfM）の四隅と中心が、汚れ範囲に入るか。
	bool EvsDirtyContainsAround(const FEvsDirtyArea& Dirty, const FVector2D& Center, double HalfM)
	{
		return EvsWorldDirty::Contains(Dirty, Center)
			&& EvsWorldDirty::Contains(Dirty, Center + FVector2D(HalfM, HalfM))
			&& EvsWorldDirty::Contains(Dirty, Center + FVector2D(HalfM, -HalfM))
			&& EvsWorldDirty::Contains(Dirty, Center + FVector2D(-HalfM, HalfM))
			&& EvsWorldDirty::Contains(Dirty, Center + FVector2D(-HalfM, -HalfM));
	}

	// どの矩形に重なるタイルも Tiles にあり、植生の ID も入っているか。
	bool EvsDirtyTilesCoverRects(const FEvsDirtyArea& Dirty)
	{
		const double TileM = 256.0;
		for (const FBox2D& Rect : Dirty.Rects)
		{
			const int32 X0 = FMath::FloorToInt(Rect.Min.X / TileM);
			const int32 Y0 = FMath::FloorToInt(Rect.Min.Y / TileM);
			const int32 X1 = FMath::Max(X0, FMath::FloorToInt((Rect.Max.X - 1e-6) / TileM));
			const int32 Y1 = FMath::Max(Y0, FMath::FloorToInt((Rect.Max.Y - 1e-6) / TileM));
			for (int32 X = X0; X <= X1; ++X)
			{
				for (int32 Y = Y0; Y <= Y1; ++Y)
				{
					if (!Dirty.Tiles.Contains(FIntPoint(X, Y)) || !Dirty.ActorIds.Contains(FString::Printf(TEXT("VEG_%d_%d"), X, Y)))
					{
						return false;
					}
				}
			}
		}
		return true;
	}

	bool EvsDirtyEqual(const FEvsDirtyArea& A, const FEvsDirtyArea& B)
	{
		if (A.bFull != B.bFull || A.Rects.Num() != B.Rects.Num() || A.Tiles.Num() != B.Tiles.Num()
			|| A.ActorIds.Num() != B.ActorIds.Num() || A.AreaFraction != B.AreaFraction)
		{
			return false;
		}
		for (int32 Index = 0; Index < A.Rects.Num(); ++Index)
		{
			if (A.Rects[Index].Min != B.Rects[Index].Min || A.Rects[Index].Max != B.Rects[Index].Max)
			{
				return false;
			}
		}
		for (const FIntPoint& Tile : A.Tiles)
		{
			if (!B.Tiles.Contains(Tile))
			{
				return false;
			}
		}
		for (const FString& Id : A.ActorIds)
		{
			if (!B.ActorIds.Contains(Id))
			{
				return false;
			}
		}
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldDirtyBasicTest, "Evs.Core.WorldDirty.Basic", EvsDirtyTestFlags)
bool FEvsWorldDirtyBasicTest::RunTest(const FString& Parameters)
{
	FEvsWorldDoc Before;
	FEvsGenPlan PlanBefore;
	if (!TestTrue(TEXT("試験世界 T1 を読める"), EvsDirtyLoadBefore(*this, Before, PlanBefore)) || !TestTrue(TEXT("町が 3 つある"), Before.Towns.Num() >= 3))
	{
		return false;
	}
	const FString TownAId = Before.Towns[0].Id;
	const FString TownCId = Before.Towns[2].Id;

	// (a) 同じ文書どうし → 何も汚れない。
	{
		const FEvsDirtyArea Dirty = EvsWorldDirty::Compute(Before, PlanBefore, Before, PlanBefore);
		TestFalse(TEXT("(a) 同じなら全再生成にならない"), Dirty.bFull);
		TestEqual(TEXT("(a) 同じなら矩形が無い"), Dirty.Rects.Num(), 0);
		TestEqual(TEXT("(a) 同じならタイルが無い"), Dirty.Tiles.Num(), 0);
		TestEqual(TEXT("(a) 同じなら ID が無い"), Dirty.ActorIds.Num(), 0);
		TestEqual(TEXT("(a) 同じなら面積が 0"), Dirty.AreaFraction, 0.0);
	}

	// (b) 町 C を 30m 動かす。
	{
		FEvsWorldDoc After = Before;
		FString Error;
		const FVector2D OldCenter = Before.Towns[2].Center;
		const FVector2D NewCenter = OldCenter + FVector2D(30.0, 0.0);
		if (TestTrue(TEXT("(b) 町 C を動かせる"), EvsWorldEdit::MoveTown(After, TownCId, NewCenter, Error)))
		{
			FEvsGenPlan PlanAfter;
			EvsWorldComplete::CompleteAndPlan(After, PlanAfter);
			const FEvsDirtyArea Dirty = EvsWorldDirty::Compute(Before, PlanBefore, After, PlanAfter);
			TestFalse(TEXT("(b) 町 1 つの移動では全再生成にならない"), Dirty.bFull);
			const double Half = Before.Towns[2].RadiusM + 59.0;	// 町の影響範囲（半径 + 60m）のすぐ内側
			TestTrue(TEXT("(b) 動かす前の町 C の範囲が入る"), EvsDirtyContainsAround(Dirty, OldCenter, Half));
			TestTrue(TEXT("(b) 動かした後の町 C の範囲が入る"), EvsDirtyContainsAround(Dirty, NewCenter, Half));

			int32 CBuildings = 0;
			int32 CStreets = 0;
			for (const FEvsGenBuilding& Building : PlanAfter.Buildings)
			{
				if (Building.TownId == TownCId)
				{
					++CBuildings;
					TestTrue(FString::Printf(TEXT("(b) 町 C の建物 %s の ID が入る"), *Building.Id), Dirty.ActorIds.Contains(Building.Id));
				}
				else if (Building.TownId == TownAId)
				{
					TestFalse(FString::Printf(TEXT("(b) 町 A の建物 %s は入らない"), *Building.Id), Dirty.ActorIds.Contains(Building.Id));
				}
			}
			for (const FEvsGenStrip& Street : PlanAfter.Streets)
			{
				if (Street.OwnerId.StartsWith(TownCId + TEXT("/")))
				{
					++CStreets;
					TestTrue(FString::Printf(TEXT("(b) 町 C の街路 %s の ID が入る"), *Street.OwnerId), Dirty.ActorIds.Contains(Street.OwnerId));
				}
				else if (Street.OwnerId.StartsWith(TownAId + TEXT("/")))
				{
					TestFalse(FString::Printf(TEXT("(b) 町 A の街路 %s は入らない"), *Street.OwnerId), Dirty.ActorIds.Contains(Street.OwnerId));
				}
			}
			TestTrue(TEXT("(b) 町 C に建物がある"), CBuildings > 0);
			TestTrue(TEXT("(b) 町 C に街路がある"), CStreets > 0);
			TestEqual(TEXT("(b) 入力ハッシュが変わった生成物は、すべて作り直す一覧に入る"), EvsDirtyMissedHashChanges(*this, Before, PlanBefore, After, PlanAfter, Dirty), 0);
			TestTrue(TEXT("(g) (b) のタイルが矩形を覆う"), EvsDirtyTilesCoverRects(Dirty));
			TestTrue(TEXT("(g) 2 回計算して一致する"), EvsDirtyEqual(Dirty, EvsWorldDirty::Compute(Before, PlanBefore, After, PlanAfter)));
		}
	}

	// (c) 手置きの建物を動かす。変更前の文書に手置きの建物を 1 つ足しておく。
	{
		FEvsWorldDoc BeforeB = Before;
		FVector2D FreeLocal;
		FString Error;
		FString BuildingId;
		if (TestTrue(TEXT("(c) 町 C に空き地がある"), EvsWorldEdit::FindFreeSpot(BeforeB, TownCId, EEvsBuildingType::House, FreeLocal))
			&& TestTrue(TEXT("(c) 手置きの建物を足せる"), EvsWorldEdit::AddBuilding(BeforeB, TownCId, EEvsBuildingType::House, FreeLocal, 0.0, BuildingId, Error)))
		{
			FEvsGenPlan PlanBeforeB;
			EvsWorldComplete::CompleteAndPlan(BeforeB, PlanBeforeB);

			// 近くの空きへ動かす（重なりなどで断られたら、次の向きを試す）。
			FEvsWorldDoc After;
			bool bMoved = false;
			const FVector2D Offsets[] = { FVector2D(0.0, 4.0), FVector2D(0.0, -4.0), FVector2D(4.0, 0.0), FVector2D(-4.0, 0.0), FVector2D(8.0, 8.0), FVector2D(-8.0, -8.0) };
			for (const FVector2D& Offset : Offsets)
			{
				After = BeforeB;
				if (EvsWorldEdit::MoveBuilding(After, BuildingId, FreeLocal + Offset, 0.0, Error))
				{
					bMoved = true;
					break;
				}
			}
			if (TestTrue(TEXT("(c) 建物を動かせる"), bMoved))
			{
				FEvsGenPlan PlanAfter;
				EvsWorldComplete::CompleteAndPlan(After, PlanAfter);
				const FEvsDirtyArea Dirty = EvsWorldDirty::Compute(BeforeB, PlanBeforeB, After, PlanAfter);
				TestFalse(TEXT("(c) 建物 1 つの移動では全再生成にならない"), Dirty.bFull);
				TestTrue(TEXT("(c) 動かした建物の ID が入る"), Dirty.ActorIds.Contains(BuildingId));

				const FEvsGenBuilding* OldBuilding = PlanBeforeB.Buildings.FindByPredicate([&BuildingId](const FEvsGenBuilding& B) { return B.Id == BuildingId; });
				const FEvsGenBuilding* NewBuilding = PlanAfter.Buildings.FindByPredicate([&BuildingId](const FEvsGenBuilding& B) { return B.Id == BuildingId; });
				if (TestNotNull(TEXT("(c) 変更前の計画に建物がある"), OldBuilding) && TestNotNull(TEXT("(c) 変更後の計画に建物がある"), NewBuilding))
				{
					// 底面（の短い方の半分）+ 12m のすぐ内側。
					const double OldHalf = FMath::Min(OldBuilding->SizeM.X, OldBuilding->SizeM.Y) * 0.5 + 11.0;
					const double NewHalf = FMath::Min(NewBuilding->SizeM.X, NewBuilding->SizeM.Y) * 0.5 + 11.0;
					TestTrue(TEXT("(c) 動かす前の建物の範囲が入る"), EvsDirtyContainsAround(Dirty, OldBuilding->WorldPosM, OldHalf));
					TestTrue(TEXT("(c) 動かした後の建物の範囲が入る"), EvsDirtyContainsAround(Dirty, NewBuilding->WorldPosM, NewHalf));
				}
				TestTrue(TEXT("(g) (c) のタイルが矩形を覆う"), EvsDirtyTilesCoverRects(Dirty));
			}
		}
	}

	// (d) 川の制御点を動かす。
	{
		FEvsWorldDoc After = Before;
		FString Error;
		if (TestTrue(TEXT("(d) T1 に川がある"), Before.Sketch.Rivers.Num() > 0 && Before.Sketch.Rivers[0].Points.Num() > 2))
		{
			const FEvsRiverDef& River = Before.Sketch.Rivers[0];
			const FVector2D OldPoint = River.Points[2];
			const FVector2D NewPoint = OldPoint + FVector2D(0.0, 50.0);
			if (TestTrue(TEXT("(d) 川の点を動かせる"), EvsWorldEdit::MoveRiverPoint(After, River.Id, 2, NewPoint, Error)))
			{
				FEvsGenPlan PlanAfter;
				EvsWorldComplete::CompleteAndPlan(After, PlanAfter);
				const FEvsDirtyArea Dirty = EvsWorldDirty::Compute(Before, PlanBefore, After, PlanAfter);
				TestFalse(TEXT("(d) 川の点 1 つの移動では全再生成にならない"), Dirty.bFull);
				TestTrue(TEXT("(d) 川の ID が入る"), Dirty.ActorIds.Contains(River.Id));
				TestTrue(TEXT("(d) 動かす前の川の点が入る"), EvsWorldDirty::Contains(Dirty, OldPoint));
				TestTrue(TEXT("(d) 動かした後の川の点が入る"), EvsWorldDirty::Contains(Dirty, NewPoint));
				TestTrue(TEXT("(g) (d) のタイルが矩形を覆う"), EvsDirtyTilesCoverRects(Dirty));
				TestTrue(TEXT("(g) (d) を 2 回計算して一致する"), EvsDirtyEqual(Dirty, EvsWorldDirty::Compute(Before, PlanBefore, After, PlanAfter)));
			}
		}
	}

	// (e) 世界の種を変える → 全再生成。
	{
		FEvsWorldDoc After = Before;
		After.World.Seed = Before.World.Seed + 1;
		const FEvsDirtyArea Dirty = EvsWorldDirty::Compute(Before, PlanBefore, After, PlanBefore);
		TestTrue(TEXT("(e) 世界の種が変わると全再生成"), Dirty.bFull);
		TestTrue(TEXT("(e) 全再生成なら、どの点も汚れ範囲に入る"), EvsWorldDirty::Contains(Dirty, FVector2D(123.0, -456.0)));
	}

	// (f) すべての町を遠くへ動かす → 面積が 60% を超えるときに限って全再生成。
	{
		FEvsWorldDoc After = Before;
		FString Error;
		const FVector2D Targets[] = { FVector2D(-1700.0, 1700.0), FVector2D(1700.0, -1700.0), FVector2D(1700.0, 1700.0) };
		bool bAllMoved = true;
		for (int32 Index = 0; Index < 3; ++Index)
		{
			bAllMoved &= EvsWorldEdit::MoveTown(After, Before.Towns[Index].Id, Targets[Index], Error);
		}
		if (TestTrue(TEXT("(f) 町をすべて動かせる"), bAllMoved))
		{
			FEvsGenPlan PlanAfter;
			EvsWorldComplete::CompleteAndPlan(After, PlanAfter);
			const FEvsDirtyArea Dirty = EvsWorldDirty::Compute(Before, PlanBefore, After, PlanAfter);
			AddInfo(FString::Printf(TEXT("(f) 面積 %.3f・街道 %d→%d・作れなかった接続 %d"), Dirty.AreaFraction, PlanBefore.Highways.Num(), PlanAfter.Highways.Num(), PlanAfter.Unrouted.Num()));
			for (const FEvsGenUnrouted& U : PlanAfter.Unrouted)
			{
				AddInfo(FString::Printf(TEXT("(f) 作れなかった接続 %s：%s（%.0f, %.0f）"), *U.ConnectionId, *U.Reason, U.ClosestM.X, U.ClosestM.Y));
			}
			// 町を隅へ動かすと、門のまわりが急で街道が作れないことがある（街道は門からだけ出入りする。DEC-158）ので、面積は動かし方で変わる。
			// 確かめるのは決まりそのもの：面積が 60% を超えるときに限って、全再生成になる。
			TestEqual(TEXT("(f) 面積が 60% を超えるときに限って全再生成になる"), Dirty.bFull, Dirty.AreaFraction > EvsWorldDirty::FullRegenFraction);
		}
	}

	return true;
}

// 地面の高さだけが変わった所の生成物も作り直す（DEC-153）：町の近くに山を足して町のならしの高さが変わると、
// 点の並びが同じ街路・広場も、その上の高さで描き直す必要がある（描くときに最終の地面の高さに沿わせるため）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldDirtyGroundOnlyTest, "Evs.Core.WorldDirty.GroundOnly", EvsDirtyTestFlags)
bool FEvsWorldDirtyGroundOnlyTest::RunTest(const FString& Parameters)
{
	FEvsWorldDoc Before;
	FEvsGenPlan PlanBefore;
	if (!EvsDirtyLoadBefore(*this, Before, PlanBefore) || Before.Towns.Num() == 0)
	{
		return false;
	}
	const FEvsTownDef& Town = Before.Towns[0];
	FEvsWorldDoc After = Before;
	FEvsMountainDef Hill;
	Hill.Id = TEXT("MTN-099990");
	Hill.Center = Town.Center + FVector2D(Town.RadiusM + 120.0, 0.0);
	Hill.RadiusM = FVector2D(260.0, 260.0);
	Hill.PeakHeightM = 120.0;
	After.Sketch.Mountains.Add(Hill);
	FEvsGenPlan PlanAfter;
	EvsWorldComplete::CompleteAndPlan(After, PlanAfter);
	const FEvsGenTownPad* PadB = PlanBefore.Pads.FindByPredicate([&Town](const FEvsGenTownPad& P) { return P.TownId == Town.Id; });
	const FEvsGenTownPad* PadA = PlanAfter.Pads.FindByPredicate([&Town](const FEvsGenTownPad& P) { return P.TownId == Town.Id; });
	if (!TestTrue(TEXT("準備：町のならしの高さか傾きが変わる"), PadB && PadA && (!FMath::IsNearlyEqual(PadB->HeightM, PadA->HeightM, 1e-3) || !FMath::IsNearlyEqual(PadB->SlopeX, PadA->SlopeX, 1e-6) || !FMath::IsNearlyEqual(PadB->SlopeY, PadA->SlopeY, 1e-6))))
	{
		return false;
	}
	const FEvsDirtyArea Dirty = EvsWorldDirty::Compute(Before, PlanBefore, After, PlanAfter);
	int32 SameStreets = 0;
	int32 Rebuilt = 0;
	for (const FEvsGenStrip& Street : PlanAfter.Streets)
	{
		if (!Street.OwnerId.StartsWith(Town.Id + TEXT("/")))
		{
			continue;
		}
		const FEvsGenStrip* Old = PlanBefore.Streets.FindByPredicate([&Street](const FEvsGenStrip& S) { return S.OwnerId == Street.OwnerId; });
		if (Old && Old->PointsM == Street.PointsM)
		{
			++SameStreets;
			Rebuilt += Dirty.ActorIds.Contains(Street.OwnerId) ? 1 : 0;
		}
	}
	TestTrue(TEXT("準備：点の並びが同じ街路がある"), SameStreets > 0);
	TestEqual(TEXT("点の並びが同じでも、地面の変わった町の街路は作り直す"), Rebuilt, SameStreets);
	TestTrue(TEXT("地面の変わった町の広場も作り直す"), Dirty.ActorIds.Contains(Town.Id + TEXT("/plaza")));
	TestEqual(TEXT("入力ハッシュが変わった生成物は、すべて作り直す一覧に入る"), EvsDirtyMissedHashChanges(*this, Before, PlanBefore, After, PlanAfter, Dirty), 0);
	return true;
}

// 地形の分類が狭い範囲だけ変わったら、その周りだけを作り直す。範囲の外の高さは 1 点も変わらない（DEC-494）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldDirtyMaskTest, "Evs.Core.WorldDirty.Mask", EvsDirtyTestFlags)
bool FEvsWorldDirtyMaskTest::RunTest(const FString& Parameters)
{
	FEvsWorldDoc Before;
	TArray<FString> Errors;
	if (!TestTrue(TEXT("南の世界 W1 を読める"), EvsWorldDocIO::Load(FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData") / TEXT("W1")), Before, Errors))
		|| !TestTrue(TEXT("W1 に地形の分類がある"), Before.TerrainMaskData.IsValid()))
	{
		return false;
	}
	FEvsGenPlan PlanBefore;
	EvsWorldComplete::CompleteAndPlan(Before, PlanBefore);
	const FEvsTerrainMask& Mask = *Before.TerrainMaskData;
	// 平地が 9×9 画素つづく所を探し、高い山に変える。
	int32 Corner = INDEX_NONE;
	for (int32 Y = 0; Y + 9 <= Mask.Height && Corner == INDEX_NONE; ++Y)
	{
		for (int32 X = 0; X + 9 <= Mask.Width && Corner == INDEX_NONE; ++X)
		{
			bool bPlain = true;
			for (int32 I = 0; I < 81 && bPlain; ++I)
			{
				bPlain = Mask.Classes[(Y + I / 9) * Mask.Width + X + I % 9] == static_cast<uint8>(EEvsTerrainClass::Plain);
			}
			Corner = bPlain ? Y * Mask.Width + X : INDEX_NONE;
		}
	}
	if (!TestTrue(TEXT("平地が見つかる"), Corner != INDEX_NONE))
	{
		return false;
	}
	auto Changed = [&](EEvsTerrainClass Class)
	{
		FEvsWorldDoc After = Before;
		FEvsTerrainMask New = Mask;
		for (int32 I = 0; I < 81; ++I)
		{
			New.Classes[Corner + (I / 9) * Mask.Width + I % 9] = static_cast<uint8>(Class);
		}
		After.TerrainMaskData = MakeShared<const FEvsTerrainMask>(MoveTemp(New));
		return After;
	};
	{
		const FEvsWorldDoc After = Changed(EEvsTerrainClass::HighMountain);
		const FEvsGenPlan PlanAfter = EvsWorldGen::BuildPlan(After);
		const FEvsDirtyArea Dirty = EvsWorldDirty::Compute(Before, PlanBefore, After, PlanAfter);
		TestFalse(TEXT("平地を山に変えただけなら、全再生成にならない"), Dirty.bFull);
		TestTrue(TEXT("作り直す範囲がある"), Dirty.Rects.Num() > 0);
		TestEqual(TEXT("形の変わった生成物は、全部が作り直す一覧に入る"), EvsDirtyMissedHashChanges(*this, Before, PlanBefore, After, PlanAfter, Dirty), 0);
		const FEvsTerrainSampler SamplerBefore = Before.MakeTerrainSampler();
		const FEvsTerrainSampler SamplerAfter = After.MakeTerrainSampler();
		const FEvsGenTerrain GroundBefore(SamplerBefore, PlanBefore);
		const FEvsGenTerrain GroundAfter(SamplerAfter, PlanAfter);
		const double Half = Before.World.SizeM * 0.5;
		int32 Inside = 0;
		int32 Outside = 0;
		for (double X = -Half; X <= Half; X += 16.0)
		{
			for (double Y = -Half; Y <= Half; Y += 16.0)
			{
				if (FMath::Abs(GroundBefore.HeightM(X, Y) - GroundAfter.HeightM(X, Y)) > 1.0e-4)
				{
					++(EvsWorldDirty::Contains(Dirty, FVector2D(X, Y)) ? Inside : Outside);
				}
			}
		}
		TestTrue(TEXT("範囲の中の高さが変わっている（試験が空振りしていない）"), Inside > 0);
		TestEqual(TEXT("範囲の外で高さの変わった点の数"), Outside, 0);
	}
	// ダンジョンを動かしたら、前と後の並びの範囲を作り直す（植生が立たない範囲が変わる。DEC-290）。
	if (TestTrue(TEXT("W1 にダンジョンがある"), Before.Dungeons.Dungeons.Num() > 0))
	{
		FEvsWorldDoc After = Before;
		FEvsDungeonLayout& Layout = After.Dungeons.Dungeons[0].Layout;
		const FVector2D OldCenter = EvsDungeon::BoundsCenterM(Layout);
		Layout.OriginM += FVector2D(0.0, 600.0);
		const FEvsDirtyArea Dirty = EvsWorldDirty::Compute(Before, PlanBefore, After, PlanBefore);
		TestFalse(TEXT("ダンジョン 1 つの移動では全再生成にならない"), Dirty.bFull);
		TestTrue(TEXT("動かす前の並びの範囲が入る"), EvsWorldDirty::Contains(Dirty, OldCenter));
		TestTrue(TEXT("動かした後の並びの範囲が入る"), EvsWorldDirty::Contains(Dirty, EvsDungeon::BoundsCenterM(Layout)));
	}
	{
		const FEvsWorldDoc After = Changed(EEvsTerrainClass::Sea);
		TestTrue(TEXT("海が変わったら全再生成（海岸までの距離が遠くまで変わる）"), EvsWorldDirty::Compute(Before, PlanBefore, After, PlanBefore).bFull);
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
