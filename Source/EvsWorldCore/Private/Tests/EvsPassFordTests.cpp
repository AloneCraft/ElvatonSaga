// 峠（sketch.json の passes）と、川の浅瀬（fords）の試験（DEC-468）。ワールドに触れない。
#include "Misc/AutomationTest.h"
#include "EvsWorldDoc.h"
#include "EvsWorldGen.h"
#include "EvsWorldCheck.h"
#include "EvsWorldDirty.h"
#include "EvsWorldScale.h"
#include "EvsWalkGrid.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsPfFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	// 東西に長い尾根が、南北の行き来をふさぐ小さな世界。起伏は小さくする。
	FEvsWorldDoc EvsPfMakeDoc()
	{
		FEvsWorldDoc Doc;
		Doc.World.WorldId = TEXT("PASSFORDTEST");
		Doc.World.Name = TEXT("峠と浅瀬の試験");
		Doc.World.Seed = 4242;
		Doc.World.SizeM = 4032;
		Doc.World.NextSerial = 1000;
		FEvsMountainDef Ridge;
		Ridge.Id = TEXT("MTN-000001");
		Ridge.Name = TEXT("尾根");
		Ridge.Center = FVector2D(-800.0, 0.0);
		Ridge.RadiusM = FVector2D(140.0, 900.0);
		Ridge.PeakHeightM = 110.0;
		Doc.Sketch.Mountains.Add(Ridge);
		return Doc;
	}

	void EvsPfAddPass(FEvsWorldDoc& Doc)
	{
		FEvsPassDef Pass;
		Pass.Id = TEXT("PAS-000002");
		Pass.Name = TEXT("尾根の切れ目");
		Pass.Points = { FVector2D(-980.0, 10.0), FVector2D(-800.0, 0.0), FVector2D(-620.0, 20.0) };
		Doc.Sketch.Passes.Add(Pass);
	}

	void EvsPfAddRiver(FEvsWorldDoc& Doc, bool bFord)
	{
		FEvsRiverDef River;
		River.Id = TEXT("RIV-000003");
		River.Name = TEXT("試験の川");
		River.WidthM = 16.0;
		River.DepthM = 2.0;
		River.Points = { FVector2D(600.0, -2100.0), FVector2D(560.0, 0.0), FVector2D(600.0, 2100.0) };
		if (bFord)
		{
			FEvsFordDef Ford;
			Ford.Name = TEXT("試験の浅瀬");
			Ford.At = FVector2D(562.0, 0.0);
			River.Fords.Add(Ford);
		}
		Doc.Sketch.Rivers.Add(River);
	}

	FEvsGenPlan EvsPfPlan(const FEvsWorldDoc& Doc) { return EvsWorldGen::BuildPlan(Doc); }

	int32 EvsPfErrors(const TArray<FEvsCheckIssue>& Issues, const TCHAR* CheckId, FString& OutText)
	{
		int32 Count = 0;
		for (const FEvsCheckIssue& Issue : Issues)
		{
			if (Issue.CheckId == CheckId && Issue.Severity == EEvsCheckSeverity::Error)
			{
				++Count;
				OutText += TEXT("\n  ") + Issue.ToString();
			}
		}
		return Count;
	}
}

// 峠：通り道の坂は 22% 以下で歩ける。もとは越えられない。遠い所の地面は変わらない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPassTerrainTest, "Evs.Core.PassFord.Pass", EvsPfFlags)
bool FEvsPassTerrainTest::RunTest(const FString& Parameters)
{
	const FEvsWorldDoc Before = EvsPfMakeDoc();
	FEvsWorldDoc After = Before;
	EvsPfAddPass(After);
	TArray<FString> Errors;
	TestTrue(TEXT("峠のある文書は読み込みの検査に通る"), EvsWorldDocOps::Validate(After, Errors));

	const FEvsTerrainSampler Old = Before.MakeTerrainSampler();
	const FEvsTerrainSampler New = After.MakeTerrainSampler();
	if (!TestEqual(TEXT("峠の形が 1 つできる"), New.GetPasses().Num(), 1))
	{
		return false;
	}
	const FEvsPassShape& Pass = New.GetPasses()[0];
	double OldWorst = 0.0;
	double Worst = 0.0;
	double Deepest = 0.0;
	for (int32 I = 0; I < Pass.PointsM.Num(); ++I)
	{
		const FVector2D P = Pass.PointsM[I];
		const double H = New.BaseHeight(P.X, P.Y);
		TestTrue(TEXT("中心線の地面は、通り道の高さと同じ"), FMath::IsNearlyEqual(H, Pass.ProfileM[I], 1.0e-6));
		Deepest = FMath::Max(Deepest, Old.BaseHeight(P.X, P.Y) - H);
		if (I > 0)
		{
			const FVector2D Q = Pass.PointsM[I - 1];
			const double Length = FVector2D::Distance(P, Q);
			Worst = FMath::Max(Worst, FMath::Abs(H - New.BaseHeight(Q.X, Q.Y)) / Length);
			OldWorst = FMath::Max(OldWorst, FMath::Abs(Old.BaseHeight(P.X, P.Y) - Old.BaseHeight(Q.X, Q.Y)) / Length);
		}
	}
	TestTrue(FString::Printf(TEXT("もとの尾根は歩いて越えられない急さ（%.0f%%）"), OldWorst * 100.0), OldWorst > EvsWalkGrid::MaxSlope);
	TestTrue(FString::Printf(TEXT("峠の坂は 22%% 以下（%.1f%%）"), Worst * 100.0), Worst <= 0.22);
	TestTrue(FString::Printf(TEXT("尾根を深く削っている（%.0fm）"), Deepest), Deepest > 20.0);
	for (const FVector2D& End : { Pass.PointsM[0], Pass.PointsM.Last() })
	{
		TestTrue(TEXT("両端は、もとの地面とほぼ同じ高さ"), FMath::Abs(New.BaseHeight(End.X, End.Y) - Old.BaseHeight(End.X, End.Y)) < 1.0);
	}
	// 段ができていないか：峠を横切る線で、1cm 動いたときの高さの差が小さい。
	for (double Y = -120.0; Y <= 120.0; Y += 0.5)
	{
		TestTrue(TEXT("脇の斜面に段が無い"), FMath::Abs(New.BaseHeight(-800.0, Y + 0.01) - New.BaseHeight(-800.0, Y)) < 0.2);
	}
	// 強く曲がる峠でも、曲がりの内側の斜面に段ができない（いちばん近い線分が切り替わる所）。
	FEvsWorldDoc Bent = After;
	Bent.Sketch.Passes[0].Points = { FVector2D(-990.0, -90.0), FVector2D(-790.0, 0.0), FVector2D(-600.0, -140.0) };
	const FEvsTerrainSampler BentTerrain = Bent.MakeTerrainSampler();
	double Step = 0.0;
	for (double X = -900.0; X <= -700.0; X += 1.0)
	{
		for (double Y = -120.0; Y <= 60.0; Y += 1.0)
		{
			Step = FMath::Max(Step, FMath::Abs(BentTerrain.BaseHeight(X + 0.02, Y) - BentTerrain.BaseHeight(X, Y)));
		}
	}
	TestTrue(FString::Printf(TEXT("曲がりの内側に段が無い（2cm で最大 %.2fm）"), Step), Step < 0.2);
	int32 Changed = 0;
	for (double X = -2000.0; X <= 2000.0; X += 50.0)
	{
		for (double Y = -2000.0; Y <= 2000.0; Y += 50.0)
		{
			Changed += !Pass.Box.IsInside(FVector2D(X, Y)) && New.BaseHeight(X, Y) != Old.BaseHeight(X, Y) ? 1 : 0;
		}
	}
	TestEqual(TEXT("峠の範囲の外は、1 点も変わらない"), Changed, 0);

	const FEvsGenPlan Plan = EvsPfPlan(After);
	FString Text;
	TestEqual(FString::Printf(TEXT("CHK-13 の誤りは無い%s"), *Text), EvsPfErrors(EvsWorldCheck::Run(After, Plan), TEXT("CHK-13"), Text), 0);
	const FEvsWalkGrid Grid = EvsWalkGrid::BuildWalkGrid(After, Plan, FEvsGenTerrain(New, Plan));
	TestTrue(TEXT("峠の端から端まで歩ける"), Grid.Reachable(Pass.PointsM[0], Pass.PointsM.Last()));

	// 急な斜面の途中で終わる峠は、誤りにする。
	FEvsWorldDoc Short = After;
	Short.Sketch.Passes[0].Points = { FVector2D(-875.0, 0.0), FVector2D(-800.0, 0.0) };
	Text.Reset();
	TestTrue(TEXT("急な斜面の途中で終わる峠は CHK-13 の誤り"), EvsPfErrors(EvsWorldCheck::Run(Short, EvsPfPlan(Short)), TEXT("CHK-13"), Text) > 0);
	return true;
}

// 浅瀬：水の深さは指定どおりで、歩いて渡れる。離れた所の川床と水面は変わらない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsFordTest, "Evs.Core.PassFord.Ford", EvsPfFlags)
bool FEvsFordTest::RunTest(const FString& Parameters)
{
	FEvsWorldDoc Plain = EvsPfMakeDoc();
	EvsPfAddRiver(Plain, false);
	FEvsWorldDoc Doc = EvsPfMakeDoc();
	EvsPfAddRiver(Doc, true);
	const FEvsGenPlan PlainPlan = EvsPfPlan(Plain);
	const FEvsGenPlan Plan = EvsPfPlan(Doc);
	const FEvsGenTerrain Old(Plain.MakeTerrainSampler(), PlainPlan);
	const FEvsGenTerrain New(Doc.MakeTerrainSampler(), Plan);
	if (!TestEqual(TEXT("川が 1 本"), Plan.Rivers.Num(), 1) || !TestEqual(TEXT("浅瀬が 1 つ"), Plan.Rivers[0].Fords.Num(), 1))
	{
		return false;
	}
	const FEvsGenRiver& River = Plan.Rivers[0];
	const FEvsGenFord& Ford = River.Fords[0];
	TestTrue(TEXT("水面は変わらない"), River.SurfaceM == PlainPlan.Rivers[0].SurfaceM);
	int32 Inside = 0;
	for (int32 I = 0; I < River.PointsM.Num(); ++I)
	{
		const FVector2D P = River.PointsM[I];
		const double Depth = River.SurfaceM[I] - New.HeightM(P.X, P.Y);
		const double Off = FMath::Abs(River.DistM[I] - Ford.AtS);
		if (Off <= Ford.HalfLengthM)
		{
			++Inside;
			TestTrue(FString::Printf(TEXT("浅瀬の水の深さは 0.2m（%.3f）"), Depth), FMath::IsNearlyEqual(Depth, 0.2, 1.0e-6));
		}
		else if (Off >= Ford.HalfLengthM + EvsWorldGen::FordBlendM)
		{
			TestTrue(TEXT("浅瀬から離れた川床は変わらない"), New.HeightM(P.X, P.Y) == Old.HeightM(P.X, P.Y));
		}
	}
	TestTrue(TEXT("浅瀬の中の点を調べた"), Inside >= 2);

	FString Text;
	const TArray<FEvsCheckIssue> Issues = EvsWorldCheck::Run(Doc, Plan);
	TestEqual(TEXT("CHK-13 の誤りは無い"), EvsPfErrors(Issues, TEXT("CHK-13"), Text), 0);
	TestEqual(FString::Printf(TEXT("CHK-12 の誤りは無い%s"), *Text), EvsPfErrors(Issues, TEXT("CHK-12"), Text), 0);
	const FEvsWalkGrid Grid = EvsWalkGrid::BuildWalkGrid(Doc, Plan, New);
	const FVector2D North = Ford.AtM + FVector2D(25.0, 0.0);
	const FVector2D South = Ford.AtM - FVector2D(25.0, 0.0);
	TestTrue(TEXT("浅瀬を歩いて渡れる"), Grid.Reachable(North, South));
	TestFalse(TEXT("浅瀬から 20m 離れた川の中は歩けない"), Grid.IsWalkable(Ford.AtM + FVector2D(0.0, 20.0)));

	// ナビメッシュから外す区間：浅瀬の中を含まず、浅瀬の無い川では前と同じ分け方。
	const TArray<FEvsGenWaterSpan> OldSpans = EvsWorldGen::RiverWaterSpans(PlainPlan.Rivers[0], 50.0);
	const TArray<FEvsGenWaterSpan> Spans = EvsWorldGen::RiverWaterSpans(River, 50.0);
	double Total = 0.0;
	double OldTotal = 0.0;
	for (const FEvsGenWaterSpan& Span : OldSpans)
	{
		OldTotal += FVector2D::Distance(Span.A, Span.B);
		TestTrue(TEXT("浅瀬の無い川の区間は、点から点までで、前後へ川幅の半分ずつ延ばす"), Span.A == River.PointsM[Span.First] && Span.B == River.PointsM[Span.Last] && Span.ExtraA == 8.0 && Span.ExtraB == 8.0);
	}
	for (const FEvsGenWaterSpan& Span : Spans)
	{
		Total += FVector2D::Distance(Span.A, Span.B);
		const FVector2D D = (Span.B - Span.A).GetSafeNormal();
		const FVector2D A = Span.A - D * Span.ExtraA;
		const FVector2D B = Span.B + D * Span.ExtraB;
		TestTrue(TEXT("延ばした先も浅瀬に入らない"), FMath::PointDistToSegment(FVector(Ford.AtM, 0.0), FVector(A, 0.0), FVector(B, 0.0)) >= Ford.HalfLengthM - 0.05);
	}
	TestTrue(FString::Printf(TEXT("除いた長さは浅瀬の長さ（%.2f）"), OldTotal - Total), FMath::IsNearlyEqual(OldTotal - Total, 14.0, 0.1));

	// 川から離れた点は誤り。干上がった川には書けない。
	FEvsWorldDoc Far = Doc;
	Far.Sketch.Rivers[0].Fords[0].At = FVector2D(620.0, 0.0);
	Text.Reset();
	TestEqual(TEXT("川から離れた浅瀬は CHK-12 の誤り"), EvsPfErrors(EvsWorldCheck::Run(Far, EvsPfPlan(Far)), TEXT("CHK-12"), Text), 1);
	FEvsWorldDoc Dry = Doc;
	Dry.Sketch.Rivers[0].Dry = true;
	TArray<FString> Errors;
	TestFalse(TEXT("干上がった川の浅瀬は読み込みの誤り"), EvsWorldDocOps::Validate(Dry, Errors));
	return true;
}

// 読み書きの往復、使わない世界のファイルとハッシュが変わらないこと、差分、間隔を広げる操作。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPassFordDocTest, "Evs.Core.PassFord.Doc", EvsPfFlags)
bool FEvsPassFordDocTest::RunTest(const FString& Parameters)
{
	const FString Dir = FPaths::ProjectSavedDir() / TEXT("EvsPassFordTest");
	auto SketchText = [&](const FEvsWorldDoc& Doc, FEvsWorldDoc& OutBack)
	{
		IFileManager::Get().DeleteDirectory(*Dir, false, true);
		TArray<FString> Errors;
		TestTrue(TEXT("書ける"), EvsWorldDocIO::Save(Dir, Doc, Errors));
		TestTrue(TEXT("読める"), EvsWorldDocIO::Load(Dir, OutBack, Errors));
		FString Text;
		FFileHelper::LoadFileToString(Text, *(Dir / TEXT("sketch.json")));
		return Text;
	};
	FEvsWorldDoc Plain = EvsPfMakeDoc();
	EvsPfAddRiver(Plain, false);
	FEvsWorldDoc Doc = EvsPfMakeDoc();
	EvsPfAddRiver(Doc, true);
	EvsPfAddPass(Doc);
	FEvsWorldDoc Back;
	const FString Empty = SketchText(Plain, Back);
	TestFalse(TEXT("使わない世界には passes も fords も書かない"), Empty.Contains(TEXT("passes")) || Empty.Contains(TEXT("fords")));
	FEvsWorldDoc Back2;
	const FString Full = SketchText(Doc, Back2);
	TestTrue(TEXT("使う世界には書く"), Full.Contains(TEXT("\"passes\"")) && Full.Contains(TEXT("\"fords\"")) && Full.Contains(TEXT("\"waterDepthM\"")));
	const FEvsGenPlan PlainPlan = EvsPfPlan(Plain);
	const FEvsGenPlan Plan = EvsPfPlan(Doc);
	TestEqual(TEXT("読み直しても同じ計画"), EvsWorldGen::PlanHash(EvsPfPlan(Back2)), EvsWorldGen::PlanHash(Plan));
	TestNotEqual(TEXT("峠と浅瀬を足すと計画ハッシュが変わる"), EvsWorldGen::PlanHash(Plan), EvsWorldGen::PlanHash(PlainPlan));
	IFileManager::Get().DeleteDirectory(*Dir, false, true);

	// 浅瀬だけ・峠だけの違いが、作り直す範囲に入る。
	FEvsWorldDoc Moved = Doc;
	Moved.Sketch.Rivers[0].Fords.Reset();
	Moved.Sketch.Passes.Reset();
	const FEvsDirtyArea Dirty = EvsWorldDirty::Compute(Moved, EvsPfPlan(Moved), Doc, Plan);
	auto Covers = [&Dirty](const FVector2D& P) { return Dirty.Rects.ContainsByPredicate([&P](const FBox2D& Rect) { return Rect.IsInside(P); }); };
	TestTrue(TEXT("峠の範囲を作り直す"), Covers(FVector2D(-800.0, 0.0)));
	TestTrue(TEXT("浅瀬の範囲を作り直す"), Covers(Plan.Rivers[0].Fords[0].AtM));

	FEvsWorldDoc Wide = Doc;
	FString Error;
	if (TestTrue(TEXT("間隔を広げられる"), EvsWorldScale::ExpandSpacing(Wide, 2, Error)))
	{
		TestTrue(TEXT("峠の点も動く"), Wide.Sketch.Passes[0].Points[0].Equals(FVector2D(-1960.0, 20.0), 0.01));
		TestTrue(TEXT("浅瀬の点も動く"), Wide.Sketch.Rivers[0].Fords[0].At.Equals(FVector2D(1124.0, 0.0), 0.01));
	}
	return true;
}

#endif
