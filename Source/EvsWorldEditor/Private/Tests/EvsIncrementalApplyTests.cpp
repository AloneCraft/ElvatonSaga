// 増分の反映（DEC-130）：受入 P6「増分の反映を 10 回続けた後の状態と、全再生成した状態で、Landscape の高さと生成物の一覧が一致する」。
// Landscape の合成に GPU が要るので、名前を「EvsGpu.」で始め、Tools/test_gpu.bat で実行する。
#include "Misc/AutomationTest.h"
#include "Editor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FileHelpers.h"
#include "Landscape.h"
#include "RHIGlobals.h"
#include "EvsWorldActors.h"
#include "EvsWorldApplier.h"
#include "EvsWorldEditorSubsystem.h"
#include "EvsWorldGen.h"
#include "EvsWorldDirty.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsIncrementalApplyTest
{
	const EAutomationTestFlags TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	// 生成物の一覧（SemanticId と種類と位置を cm に丸めたもの）。並べて返す。
	TArray<FString> ListActors(UWorld* World)
	{
		TArray<FString> Out;
		for (TActorIterator<AEvsGeneratedActor> It(World); It; ++It)
		{
			const FVector L = It->GetActorLocation();
			Out.Add(FString::Printf(TEXT("%s|%s|%lld,%lld,%lld"), *It->SemanticId, *It->Kind.ToString(), FMath::RoundToInt64(L.X), FMath::RoundToInt64(L.Y), FMath::RoundToInt64(L.Z)));
		}
		Out.Sort();
		return Out;
	}

	// 生成物の入力ハッシュの一覧（植生のタイルと海は除く。増分で作り直さず残した生成物も、全再生成と同じハッシュを持つはず）。
	TArray<FString> ListInputHashes(UWorld* World)
	{
		TArray<FString> Out;
		for (TActorIterator<AEvsGeneratedActor> It(World); It; ++It)
		{
			if (It->SemanticId.StartsWith(TEXT("VEG_")) || It->SemanticId == TEXT("SEA"))
			{
				continue;
			}
			Out.Add(FString::Printf(TEXT("%s|%s"), *It->SemanticId, *It->InputHash));
		}
		Out.Sort();
		return Out;
	}

	// 世界の 32m 格子のうち最大 400 点の Landscape の高さ［m］。
	TArray<double> SampleHeights(ALandscape* Landscape, int32 SizeM)
	{
		TArray<double> Out;
		const double Half = SizeM * 0.5;
		TArray<FVector2D> Points;
		for (double X = -Half + 16.0; X < Half; X += 32.0)
		{
			for (double Y = -Half + 16.0; Y < Half; Y += 32.0)
			{
				Points.Add(FVector2D(X, Y));
			}
		}
		const int32 Stride = FMath::Max(1, FMath::DivideAndRoundUp(Points.Num(), 400));
		for (int32 I = 0; I < Points.Num(); I += Stride)
		{
			const TOptional<float> H = Landscape ? Landscape->GetHeightAtLocation(FVector(Points[I].X * 100.0, Points[I].Y * 100.0, 500000.0), EHeightfieldSource::Editor) : TOptional<float>();
			Out.Add(H.IsSet() ? H.GetValue() * 0.01 : -1.0e9);
		}
		return Out;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsIncrementalApplyTest, "EvsGpu.Editor.WorldGen.Incremental", EvsIncrementalApplyTest::TestFlags)
bool FEvsIncrementalApplyTest::RunTest(const FString& Parameters)
{
	using namespace EvsIncrementalApplyTest;
	if (GUsingNullRHI)
	{
		AddError(TEXT("この試験は GPU が要る。-nullrhi ではなく -RenderOffscreen で実行する（Tools/test_gpu.bat）"));
		return false;
	}
	UEvsWorldEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UEvsWorldEditorSubsystem>() : nullptr;
	UWorld* World = UEditorLoadingAndSavingUtils::NewBlankMap(false);
	TArray<FString> Errors;
	if (!TestNotNull(TEXT("サブシステム"), Subsystem) || !TestNotNull(TEXT("空のマップ"), World) || !TestTrue(TEXT("T1 を開ける"), Subsystem->OpenWorld(TEXT("T1"), Errors)))
	{
		return false;
	}
	const FEvsApplyResult First = Subsystem->ApplyToLevel();
	TestTrue(TEXT("最初の反映は全部（増分ではない）"), First.bOk && !First.bIncremental);
	TestEqual(FString::Printf(TEXT("最初の反映の後の検査（CHK-U2・U3）に誤りが無い（%s）"), First.PostIssues.Num() > 0 ? *First.PostIssues[0].ToString() : TEXT("")), First.PostIssues.Num(), 0);

	// 10 回の編集：町 C を少しずつ動かす・建物を足す・動かす。毎回増分で反映し、反映の後の検査に通る。
	const FString TownA = Subsystem->GetDoc().Towns[0].Id;
	const FString TownC = Subsystem->GetDoc().Towns.Last().Id;
	FString NewId;
	int32 Incremental = 0;
	for (int32 Step = 0; Step < 10; ++Step)
	{
		FString Error;
		bool bEdited = false;
		if (Step % 3 == 0)
		{
			const FVector2D Center = Subsystem->GetDoc().FindTown(TownC)->Center;
			bEdited = Subsystem->MoveTown(TownC, Center + FVector2D(10.0, -10.0), Error);
		}
		else if (Step % 3 == 1)
		{
			bEdited = Subsystem->AddBuildingAtFreeSpot(TownA, EEvsBuildingType::House, NewId, Error);
		}
		else if (!NewId.IsEmpty())
		{
			const FEvsBuildingDef* B = Subsystem->GetDoc().FindBuilding(NewId);
			FVector2D Spot;
			bEdited = B && EvsWorldGen::FindFreeSpot(Subsystem->GetDoc(), TownA, B->Type, Spot) && Subsystem->MoveBuilding(NewId, Spot, 90.0, Error);
		}
		AddInfo(FString::Printf(TEXT("%d 回目の編集：%s"), Step + 1, bEdited ? TEXT("成立") : *Error));
		const FEvsApplyResult R = Subsystem->ApplyToLevel();
		TestTrue(FString::Printf(TEXT("%d 回目：反映できる（%s）"), Step + 1, *R.Error), R.bOk);
		Incremental += R.bIncremental ? 1 : 0;
		AddInfo(FString::Printf(TEXT("%d 回目：%s、世界の %.1f%%、%.2f 秒"), Step + 1, R.bIncremental ? TEXT("増分") : TEXT("全部"), R.DirtyFraction * 100.0, R.HeightSeconds + R.MergeSeconds + R.ActorSeconds));
		TestEqual(FString::Printf(TEXT("%d 回目：反映の後の検査に誤りが無い（%s）"), Step + 1, R.PostIssues.Num() > 0 ? *R.PostIssues[0].ToString() : TEXT("")), R.PostIssues.Num(), 0);
	}
	TestTrue(FString::Printf(TEXT("編集の後の反映は増分になる（%d / 10 回）"), Incremental), Incremental >= 8);
	TestEqual(TEXT("反映済みの計画ハッシュが記録される"), EvsWorldApplier::AppliedPlanHash(World), EvsWorldGen::PlanHash(EvsWorldGen::BuildPlan(Subsystem->GetDoc())));

	// 増分で反映した状態と、全再生成した状態を比べる。
	const TArray<FString> ActorsInc = ListActors(World);
	const TArray<FString> HashesInc = ListInputHashes(World);
	const TArray<double> HeightsInc = SampleHeights(EvsWorldApplier::FindLandscape(World), Subsystem->GetDoc().World.SizeM);
	const FEvsApplyResult Full = Subsystem->RegenerateAll();
	TestTrue(TEXT("全再生成できる"), Full.bOk && !Full.bIncremental);
	const TArray<FString> ActorsFull = ListActors(World);
	const TArray<FString> HashesFull = ListInputHashes(World);
	const TArray<double> HeightsFull = SampleHeights(EvsWorldApplier::FindLandscape(World), Subsystem->GetDoc().World.SizeM);
	TestEqual(TEXT("生成物の数が同じ"), ActorsInc.Num(), ActorsFull.Num());
	int32 DiffActors = 0;
	for (int32 I = 0; I < FMath::Min(ActorsInc.Num(), ActorsFull.Num()); ++I)
	{
		if (ActorsInc[I] != ActorsFull[I])
		{
			if (DiffActors++ < 3)
			{
				AddInfo(FString::Printf(TEXT("違う生成物：増分 %s／全再生成 %s"), *ActorsInc[I], *ActorsFull[I]));
			}
		}
	}
	TestEqual(TEXT("生成物の一覧（ID・種類・位置）が同じ"), DiffActors, 0);
	int32 DiffHashes = 0;
	for (const FString& Line : HashesInc)
	{
		if (!HashesFull.Contains(Line) && DiffHashes++ < 5)
		{
			AddInfo(FString::Printf(TEXT("増分だけの入力ハッシュ：%s"), *Line));
		}
	}
	TestTrue(FString::Printf(TEXT("生成物の入力ハッシュが、増分と全再生成で同じ（%d 個、違い %d）"), HashesInc.Num(), DiffHashes), HashesInc.Num() > 0 && HashesInc == HashesFull);
	TestFalse(TEXT("入力ハッシュが空の生成物が無い"), HashesFull.ContainsByPredicate([](const FString& Line) { return Line.EndsWith(TEXT("|")); }));
	double Worst = 0.0;
	for (int32 I = 0; I < FMath::Min(HeightsInc.Num(), HeightsFull.Num()); ++I)
	{
		Worst = FMath::Max(Worst, FMath::Abs(HeightsInc[I] - HeightsFull[I]));
	}
	TestTrue(FString::Printf(TEXT("Landscape の高さが同じ（最大の差 %.3fm、標本 %d 点）"), Worst, HeightsInc.Num()), HeightsInc.Num() > 100 && Worst <= 0.02);

	// CHK-10（増分の境界の連続）が、汚れ範囲が狭すぎる反映を見つけられること。上の 10 回の増分では誤りが出ていない（反映の後の検査に含む）。
	// 町を動かし、町を含む汚れ範囲の矩形を、動かした町の中心の線でわざと切って反映すると、切った線の外（町の段の半分）に古い高さが残り、
	// 継ぎ目で高さが途切れるので CHK-10 が誤りになる。（矩形を中心の 4 分の 1 へ縮めたときは、古い高さが縁から離れた所に残り、継ぎ目は続いていた。）
	{
		const FEvsWorldDoc DocBefore = Subsystem->GetDoc();
		const FString TownId = DocBefore.Towns[0].Id;
		FString Error;
		TestTrue(FString::Printf(TEXT("CHK-10 の対照：町を 60m 動かせる（%s）"), *Error), Subsystem->MoveTown(TownId, DocBefore.FindTown(TownId)->Center + FVector2D(60.0, 0.0), Error));
		const FEvsWorldDoc& DocAfter = Subsystem->GetDoc();
		FEvsDirtyArea Dirty = EvsWorldDirty::Compute(DocBefore, EvsWorldGen::BuildPlan(DocBefore), DocAfter, EvsWorldGen::BuildPlan(DocAfter));
		TestFalse(TEXT("CHK-10 の対照：町を動かすと、増分の汚れ範囲になる"), Dirty.bFull || Dirty.Rects.Num() == 0);
		const FVector2D Moved = DocAfter.FindTown(TownId)->Center;
		int32 Cut = 0;
		for (FBox2D& Rect : Dirty.Rects)
		{
			if (Rect.IsInside(Moved))
			{
				Rect.Max.X = Moved.X;
				++Cut;
			}
		}
		TestTrue(TEXT("CHK-10 の対照：動かした町を含む矩形を切った"), Cut > 0);
		TestTrue(TEXT("CHK-10 の対照：縮めた汚れ範囲で反映できる"), EvsWorldApplier::ApplyIncremental(World, DocAfter, Dirty).bOk);
		const TArray<FEvsCheckIssue> Narrow = EvsWorldApplier::CheckApplied(World, DocAfter, &Dirty);
		const FEvsCheckIssue* Seam = Narrow.FindByPredicate([](const FEvsCheckIssue& I) { return I.CheckId == TEXT("CHK-10"); });
		TestNotNull(TEXT("汚れ範囲が狭すぎると、CHK-10 が誤りを出す"), Seam);
		if (Seam)
		{
			AddInfo(Seam->ToString());
		}
		const FEvsApplyResult Fixed = Subsystem->RegenerateAll();
		TestFalse(TEXT("全再生成すると、CHK-10 の誤りは消える"), Fixed.PostIssues.ContainsByPredicate([](const FEvsCheckIssue& I) { return I.CheckId == TEXT("CHK-10"); }));
	}
	Subsystem->CloseWorld();
	return true;
}

#endif
