// 無作為な編集の列の試験（受入 P5「種を固定した 200 操作。合格・不合格が混ざる」。DEC-156）。ワールドに触れない。
// 正本の T1 を読んで写しに当てる（T1 へは保存しない。保存は Work/TestTmp の下へ書き、最後に消す）。
// 毎回確かめること：
//   ・断られた操作の後、文書が操作の前と完全に同じ。
//   ・成り立った操作の後、最終の地面の高さが変わった点（64m おき）はすべて汚れ範囲のタイルに入り、
//     変わった・増えた・消えた生成物（街路・街道・建物・橋・川）はすべて作り直す一覧に入る（増分の結果＝全生成の結果の、生成コアでの裏付け）。
//   ・補完が冪等（もう一度補完しても文書が変わらない）。
//   ・25 回ごとに、保存して読み直した文書の計画ハッシュが保存前と同じ。
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "Math/RandomStream.h"
#include "EvsWorldDoc.h"
#include "EvsWorldEdit.h"
#include "EvsWorldComplete.h"
#include "EvsWorldGen.h"
#include "EvsWorldDirty.h"
#include "EvsVegetation.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsRandomEditTest
{
	const EAutomationTestFlags Flags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	bool SameDoc(const FEvsWorldDoc& A, const FEvsWorldDoc& B)
	{
		return FEvsWorldDoc::StaticStruct()->CompareScriptStruct(&A, &B, PPF_None);
	}

	// 比べる許す幅は、汚れ範囲と同じ（これより小さい差は、作り直しても見た目が変わらない）。
	constexpr double Tol = EvsWorldDirty::CompareToleranceM;
	bool Near(double A, double B) { return FMath::Abs(A - B) <= Tol; }
	bool NearV(const FVector2D& A, const FVector2D& B) { return Near(A.X, B.X) && Near(A.Y, B.Y); }
	bool NearPoints(const TArray<FVector2D>& A, const TArray<FVector2D>& B)
	{
		if (A.Num() != B.Num()) { return false; }
		for (int32 I = 0; I < A.Num(); ++I) { if (!NearV(A[I], B[I])) { return false; } }
		return true;
	}
	bool NearValues(const TArray<double>& A, const TArray<double>& B)
	{
		if (A.Num() != B.Num()) { return false; }
		for (int32 I = 0; I < A.Num(); ++I) { if (!Near(A[I], B[I])) { return false; } }
		return true;
	}

	bool SameStrip(const FEvsGenStrip& A, const FEvsGenStrip& B)
	{
		return NearPoints(A.PointsM, B.PointsM) && Near(A.WidthM, B.WidthM) && NearValues(A.ProfileM, B.ProfileM) && A.Kind == B.Kind;
	}

	bool SameBuilding(const FEvsGenBuilding& A, const FEvsGenBuilding& B)
	{
		return NearV(A.WorldPosM, B.WorldPosM) && Near(A.WorldYawDeg, B.WorldYawDeg) && Near(A.SizeM.X, B.SizeM.X) && Near(A.SizeM.Y, B.SizeM.Y) && Near(A.SizeM.Z, B.SizeM.Z)
			&& A.Type == B.Type && A.bHasPad == B.bHasPad && Near(A.PadHeightM, B.PadHeightM);
	}

	bool SameBridge(const FEvsGenBridge& A, const FEvsGenBridge& B)
	{
		return NearV(A.StartM, B.StartM) && NearV(A.EndM, B.EndM) && Near(A.DeckHeightM, B.DeckHeightM) && Near(A.WidthM, B.WidthM);
	}

	bool SameRiver(const FEvsGenRiver& A, const FEvsGenRiver& B)
	{
		return NearPoints(A.PointsM, B.PointsM) && NearValues(A.SurfaceM, B.SurfaceM) && Near(A.WidthM, B.WidthM) && Near(A.DepthM, B.DepthM);
	}

	// 変わった・増えた・消えた要素の ID を集める。
	template <typename T, typename TKey, typename TSame>
	void ChangedIds(const TArray<T>& Before, const TArray<T>& After, TKey Key, TSame Same, TArray<FString>& Out)
	{
		TMap<FString, const T*> Old;
		for (const T& Item : Before) { Old.Add(Key(Item), &Item); }
		TSet<FString> Seen;
		for (const T& Item : After)
		{
			const FString Id = Key(Item);
			Seen.Add(Id);
			const T* const* Prev = Old.Find(Id);
			if (!Prev || !Same(**Prev, Item)) { Out.Add(Id); }
		}
		for (const T& Item : Before)
		{
			if (!Seen.Contains(Key(Item))) { Out.Add(Key(Item)); }
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldRandomEditTest, "Evs.Core.WorldEdit.RandomEdits", EvsRandomEditTest::Flags)
bool FEvsWorldRandomEditTest::RunTest(const FString& Parameters)
{
	using namespace EvsRandomEditTest;
	FEvsWorldDoc Doc;
	TArray<FString> Errors;
	if (!TestTrue(TEXT("試験世界 T1 を読める"), EvsWorldDocIO::Load(FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData") / TEXT("T1")), Doc, Errors)))
	{
		return false;
	}
	EvsWorldComplete::Complete(Doc);
	FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
	const FString TmpRoot = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Work") / TEXT("TestTmp") / TEXT("RANDOMEDIT"));
	FRandomStream Rng(20261130);
	const double Half = Doc.World.SizeM * 0.5;
	int32 Accepted = 0, Refused = 0, Problems = 0;
	TMap<FString, int32> OpCounts;

	for (int32 Step = 0; Step < 200 && Problems < 10; ++Step)
	{
		const FEvsWorldDoc Before = Doc;
		const FEvsGenPlan PlanBefore = Plan;
		FString Error, Ignored;
		bool bOk = false;
		FString Op;
		const int32 Kind = Rng.RandRange(0, 12);
		auto RandomTown = [&]() -> const FEvsTownDef* { return Doc.Towns.Num() > 0 ? &Doc.Towns[Rng.RandRange(0, Doc.Towns.Num() - 1)] : nullptr; };
		auto Offset = [&](double R) { return FVector2D(Rng.FRandRange(-R, R), Rng.FRandRange(-R, R)); };
		switch (Kind)
		{
		case 0:
			if (const FEvsTownDef* T = RandomTown()) { Op = TEXT("町を動かす"); bOk = EvsWorldEdit::MoveTown(Doc, T->Id, T->Center + Offset(60.0), Error); }
			break;
		case 1:
			if (const FEvsTownDef* T = RandomTown()) { Op = TEXT("町を回す"); bOk = EvsWorldEdit::RotateTown(Doc, T->Id, T->YawDeg + Rng.FRandRange(-30.0, 30.0), Error); }
			break;
		case 2:
			if (const FEvsTownDef* T = RandomTown())
			{
				Op = TEXT("建物を足す");
				bOk = EvsWorldEdit::AddBuilding(Doc, T->Id, static_cast<EEvsBuildingType>(Rng.RandRange(0, 4)), Offset(T->RadiusM), Rng.FRandRange(0.0, 360.0), Ignored, Error);
			}
			break;
		case 3:
		case 4:
		{
			TArray<FString> Manual;
			for (const FEvsTownDef& T : Doc.Towns) { for (const FEvsBuildingDef& B : T.Buildings) { if (B.Placement != EEvsPlacement::Auto) { Manual.Add(B.Id); } } }
			if (Manual.Num() > 0)
			{
				const FString Id = Manual[Rng.RandRange(0, Manual.Num() - 1)];
				const FEvsBuildingDef* B = Doc.FindBuilding(Id);
				if (Kind == 3) { Op = TEXT("建物を動かす"); bOk = EvsWorldEdit::MoveBuilding(Doc, Id, B->LocalPos + Offset(12.0), B->LocalYawDeg + Rng.FRandRange(-45.0, 45.0), Error); }
				else { Op = TEXT("建物を消す"); bOk = EvsWorldEdit::RemoveBuilding(Doc, Id, Error); }
			}
			break;
		}
		case 5:
			if (const FEvsTownDef* T = RandomTown())
			{
				Op = TEXT("町の半径を変える");
				EvsWorldEdit::FTownSettings S;
				S.RadiusM = T->RadiusM + Rng.FRandRange(-20.0, 20.0);
				bOk = EvsWorldEdit::SetTown(Doc, T->Id, S, Error);
			}
			break;
		case 6:
			if (Doc.Sketch.Mountains.Num() > 0)
			{
				const FEvsMountainDef& M = Doc.Sketch.Mountains[Rng.RandRange(0, Doc.Sketch.Mountains.Num() - 1)];
				Op = TEXT("山地を動かす");
				bOk = EvsWorldEdit::MoveMountain(Doc, M.Id, M.Center + Offset(250.0), M.YawDeg, Error);
			}
			break;
		case 7:
			if (Doc.Sketch.Forests.Num() > 0)
			{
				const FEvsForestDef& F = Doc.Sketch.Forests[Rng.RandRange(0, Doc.Sketch.Forests.Num() - 1)];
				Op = TEXT("森を動かす");
				bOk = EvsWorldEdit::MoveForest(Doc, F.Id, F.Center + Offset(250.0), F.YawDeg + Rng.FRandRange(-20.0, 20.0), Error);
			}
			break;
		case 8:
			if (Doc.Sketch.Rivers.Num() > 0 && Doc.Sketch.Rivers[0].Points.Num() > 0)
			{
				const FEvsRiverDef& R = Doc.Sketch.Rivers[Rng.RandRange(0, Doc.Sketch.Rivers.Num() - 1)];
				const int32 I = Rng.RandRange(0, R.Points.Num() - 1);
				Op = TEXT("川の点を動かす");
				bOk = EvsWorldEdit::MoveRiverPoint(Doc, R.Id, I, R.Points[I] + Offset(40.0), Error);
			}
			break;
		case 9:
			if (Doc.Sketch.Rivers.Num() > 0)
			{
				Op = TEXT("川の幅を変える");
				bOk = EvsWorldEdit::SetRiver(Doc, Doc.Sketch.Rivers[0].Id, Rng.FRandRange(4.0, 70.0), TOptional<double>(), Error);	// 6〜60 の外も混ぜる
			}
			break;
		case 10:
		{
			const FVector2D C(Rng.FRandRange(-Half + 100.0, Half - 100.0), Rng.FRandRange(-Half + 100.0, Half - 100.0));
			Op = TEXT("保護範囲を足す");
			bOk = EvsWorldEdit::AddProtectArea(Doc, { C + FVector2D(-15, -15), C + FVector2D(15, -15), C + FVector2D(15, 15), C + FVector2D(-15, 15) }, Ignored, Error);
			break;
		}
		case 12:
			if (const FEvsTownDef* T = RandomTown()) { Op = TEXT("町を世界の外へ動かす"); bOk = EvsWorldEdit::MoveTown(Doc, T->Id, FVector2D(Half + 500.0, 0.0), Error); }	// 必ず断られる
			break;
		default:
			if (Doc.Protect.Areas.Num() > 0)
			{
				const FEvsProtectArea& A = Doc.Protect.Areas[Rng.RandRange(0, Doc.Protect.Areas.Num() - 1)];
				const int32 I = Rng.RandRange(0, A.Polygon.Num() - 1);
				Op = TEXT("保護範囲の頂点を動かす");
				bOk = EvsWorldEdit::MoveProtectVertex(Doc, A.Id, I, A.Polygon[I] + Offset(20.0), Error);
			}
			break;
		}
		if (Op.IsEmpty())
		{
			continue;	// その種類の対象が無い
		}
		OpCounts.FindOrAdd(Op + (bOk ? TEXT("（成立）") : TEXT("（断り）")))++;
		const FString Where = FString::Printf(TEXT("%d 回目「%s」"), Step, *Op);
		if (!bOk)
		{
			++Refused;
			if (!SameDoc(Doc, Before))
			{
				AddError(Where + TEXT("：断られたのに文書が変わった"));
				++Problems;
				Doc = Before;
			}
			continue;
		}
		++Accepted;
		// 補完の冪等。
		{
			FEvsWorldDoc Once = Doc;
			EvsWorldComplete::Complete(Once);
			FEvsWorldDoc Twice = Once;
			EvsWorldComplete::Complete(Twice);
			if (!SameDoc(Once, Twice))
			{
				// 調べるための記録：どの町の何が変わるか（DEC-156 の調査）。
				FString Detail;
				for (int32 TI = 0; TI < Once.Towns.Num() && TI < Twice.Towns.Num(); ++TI)
				{
					const FEvsTownDef& A = Once.Towns[TI];
					const FEvsTownDef& B = Twice.Towns[TI];
					if (FEvsTownDef::StaticStruct()->CompareScriptStruct(&A, &B, PPF_None))
					{
						continue;
					}
					Detail += FString::Printf(TEXT(" 町 %s：門 %d→%d・街路 %d→%d・建物 %d→%d"), *A.Id, A.Gates.Num(), B.Gates.Num(), A.Streets.Num(), B.Streets.Num(), A.Buildings.Num(), B.Buildings.Num());
					for (int32 K = 0; K < A.Gates.Num() && K < B.Gates.Num(); ++K)
					{
						if (A.Gates[K].AngleDeg != B.Gates[K].AngleDeg || A.Gates[K].Id != B.Gates[K].Id) { Detail += FString::Printf(TEXT("・門 %s %.3f→%s %.3f"), *A.Gates[K].Id, A.Gates[K].AngleDeg, *B.Gates[K].Id, B.Gates[K].AngleDeg); }
					}
					for (int32 K = 0; K < A.Streets.Num() && K < B.Streets.Num(); ++K)
					{
						if (!FEvsStreetDef::StaticStruct()->CompareScriptStruct(&A.Streets[K], &B.Streets[K], PPF_None)) { Detail += FString::Printf(TEXT("・街路 %s（%s・%d 点）→%s（%s・%d 点）"), *A.Streets[K].Id, *A.Streets[K].Kind, A.Streets[K].Points.Num(), *B.Streets[K].Id, *B.Streets[K].Kind, B.Streets[K].Points.Num()); break; }
					}
					{
						int32 AccA = 0, AccB = 0;
						for (const FEvsStreetDef& X : A.Streets) { AccA += X.Kind == TEXT("access") ? 1 : 0; }
						for (const FEvsStreetDef& X : B.Streets) { AccB += X.Kind == TEXT("access") ? 1 : 0; }
						bool bAccSame = AccA == AccB;
						for (int32 K = 0; bAccSame && K < A.Streets.Num(); ++K) { if (A.Streets[K].Kind == TEXT("access")) { bAccSame = A.Streets[K].Points == B.Streets[K].Points; } }
						Detail += FString::Printf(TEXT("・支道 %d→%d（形は%s）"), AccA, AccB, bAccSame ? TEXT("同じ") : TEXT("違う"));
					}
					for (int32 K = 0; K < A.Buildings.Num() && K < B.Buildings.Num(); ++K)
					{
						if (!FEvsBuildingDef::StaticStruct()->CompareScriptStruct(&A.Buildings[K], &B.Buildings[K], PPF_None))
						{
							Detail += FString::Printf(TEXT("・建物 %s (%.2f,%.2f) %d→%s (%.2f,%.2f) %d"), *A.Buildings[K].Id, A.Buildings[K].LocalPos.X, A.Buildings[K].LocalPos.Y, (int32)A.Buildings[K].Placement, *B.Buildings[K].Id, B.Buildings[K].LocalPos.X, B.Buildings[K].LocalPos.Y, (int32)B.Buildings[K].Placement);
							break;
						}
					}
				}
				if (!FEvsWorldSettings::StaticStruct()->CompareScriptStruct(&Once.World, &Twice.World, PPF_None)) { Detail += FString::Printf(TEXT(" 発番 %d→%d"), Once.World.NextSerial, Twice.World.NextSerial); }
				if (!FEvsRoads::StaticStruct()->CompareScriptStruct(&Once.Roads, &Twice.Roads, PPF_None)) { Detail += TEXT(" 街道の一覧が変わる"); }
				AddError(Where + TEXT("：補完が冪等でない") + Detail);
				++Problems;
			}
		}
		Plan = EvsWorldGen::BuildPlan(Doc);
		const FEvsDirtyArea Dirty = EvsWorldDirty::Compute(Before, PlanBefore, Doc, Plan);
		if (Dirty.bFull)
		{
			continue;	// 全再生成：範囲の確かめは要らない
		}
		// 変わった生成物は、作り直す一覧に入る。
		TArray<FString> Changed;
		EvsRandomEditTest::ChangedIds(PlanBefore.Streets, Plan.Streets, [](const FEvsGenStrip& X) { return X.OwnerId; }, EvsRandomEditTest::SameStrip, Changed);
		EvsRandomEditTest::ChangedIds(PlanBefore.Highways, Plan.Highways, [](const FEvsGenStrip& X) { return X.OwnerId; }, EvsRandomEditTest::SameStrip, Changed);
		EvsRandomEditTest::ChangedIds(PlanBefore.Buildings, Plan.Buildings, [](const FEvsGenBuilding& X) { return X.Id; }, EvsRandomEditTest::SameBuilding, Changed);
		EvsRandomEditTest::ChangedIds(PlanBefore.Bridges, Plan.Bridges, [](const FEvsGenBridge& X) { return X.Id; }, EvsRandomEditTest::SameBridge, Changed);
		EvsRandomEditTest::ChangedIds(PlanBefore.Rivers, Plan.Rivers, [](const FEvsGenRiver& X) { return X.RiverId; }, EvsRandomEditTest::SameRiver, Changed);
		for (const FString& Id : Changed)
		{
			if (!Dirty.ActorIds.Contains(Id))
			{
				FString Detail;
				const FEvsGenBuilding* NB = Plan.Buildings.FindByPredicate([&Id](const FEvsGenBuilding& B) { return B.Id == Id; });
				const FEvsGenBuilding* OB = PlanBefore.Buildings.FindByPredicate([&Id](const FEvsGenBuilding& B) { return B.Id == Id; });
				if (NB && OB)
				{
					Detail = FString::Printf(TEXT("（位置の差 %.6f m・向きの差 %.6f・段の高さの差 %.6f m・大きさの差 %.6f）"), FVector2D::Distance(NB->WorldPosM, OB->WorldPosM), NB->WorldYawDeg - OB->WorldYawDeg, NB->PadHeightM - OB->PadHeightM, (NB->SizeM - OB->SizeM).Size());
				}
				AddError(FString::Printf(TEXT("%s：変わった生成物 %s が、作り直す一覧に無い%s"), *Where, *Id, *Detail));
				++Problems;
			}
		}
		// 最終の地面の高さが変わった点は、汚れ範囲のタイルに入る。
		const FEvsTerrainSampler SB = Before.MakeTerrainSampler();
		const FEvsTerrainSampler SA = Doc.MakeTerrainSampler();
		const FEvsGenTerrain GB(SB, PlanBefore);
		const FEvsGenTerrain GA(SA, Plan);
		int32 Missed = 0;
		FVector2D FirstMiss = FVector2D::ZeroVector;
		for (double Y = -Half + 32.0; Y < Half; Y += 64.0)
		{
			for (double X = -Half + 32.0; X < Half; X += 64.0)
			{
				if (FMath::Abs(GB.HeightM(X, Y) - GA.HeightM(X, Y)) > 1e-3)
				{
					const FIntPoint Tile(FMath::FloorToInt(X / EvsVegetation::TileM), FMath::FloorToInt(Y / EvsVegetation::TileM));
					if (!Dirty.Tiles.Contains(Tile))
					{
						FirstMiss = Missed == 0 ? FVector2D(X, Y) : FirstMiss;
						++Missed;
					}
				}
			}
		}
		if (Missed > 0)
		{
			AddError(FString::Printf(TEXT("%s：地面の高さが変わった点 %d 個が、汚れ範囲のタイルの外（最初は %.0f, %.0f）"), *Where, Missed, FirstMiss.X, FirstMiss.Y));
			++Problems;
		}
		// 25 回ごとに、保存して読み直す。
		if (Accepted % 25 == 0)
		{
			IFileManager::Get().DeleteDirectory(*TmpRoot, false, true);
			TArray<FString> IoErrors;
			FEvsWorldDoc Saved = Doc;
			Saved.World.WorldId = TEXT("RANDOMEDIT");
			FEvsWorldDoc Loaded;
			if (!EvsWorldDocIO::Save(TmpRoot, Saved, IoErrors) || !EvsWorldDocIO::Load(TmpRoot, Loaded, IoErrors))
			{
				AddError(Where + TEXT("：保存か読み直しができない：") + FString::Join(IoErrors, TEXT(" / ")));
				++Problems;
			}
			else if (EvsWorldGen::PlanHash(EvsWorldGen::BuildPlan(Loaded)) != EvsWorldGen::PlanHash(EvsWorldGen::BuildPlan(Saved)))
			{
				AddError(Where + TEXT("：保存して読み直すと計画ハッシュが変わる"));
				++Problems;
			}
		}
	}
	IFileManager::Get().DeleteDirectory(*TmpRoot, false, true);
	FString Counts;
	for (const TPair<FString, int32>& Pair : OpCounts) { Counts += FString::Printf(TEXT(" %s %d"), *Pair.Key, Pair.Value); }
	AddInfo(FString::Printf(TEXT("成立 %d・断り %d：%s"), Accepted, Refused, *Counts));
	TestTrue(TEXT("成立する操作と断られる操作が両方ある"), Accepted > 20 && Refused > 0);
	return true;
}

#endif
