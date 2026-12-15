// 物語で変わる世界のデータ（DEC-321）の試験：外せる橋の真ん中（roads.json の removableSpanM）と、水が戻る川（sketch.json の refillable）。
// W1 のサイナス城下の古い橋に外せる真ん中があり、干上がった川 RIV-001642 が水の戻る川であること。
// 意味データの読み書きで値が残り、持たない世界のファイルには書かれないこと。計画・ハッシュ・補完・検査が値を扱うこと。
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "EvsWorldComplete.h"
#include "EvsWorldDoc.h"
#include "EvsWorldGen.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsStoryDataTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
	const TCHAR* const OldBridgeId = TEXT("TWN-000801/RIV-001642");	// サイナス城下の町を横切る川の橋（町の街路用）
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsStoryWorldW1DataTest, "Evs.Core.StoryWorld.W1Data", EvsStoryDataTestFlags)
bool FEvsStoryWorldW1DataTest::RunTest(const FString& Parameters)
{
	FEvsWorldDoc Doc;
	TArray<FString> Errors;
	const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData") / TEXT("W1"));
	if (!TestTrue(TEXT("W1 を読める"), EvsWorldDocIO::Load(Dir, Doc, Errors)))
	{
		for (const FString& Error : Errors) { AddError(Error); }
		return false;
	}

	// 意味データ：古い橋の定義に外せる真ん中 6m【仮】、RIV-001642 に水が戻る印。
	const FEvsBridgeDef* Def = Doc.Roads.Bridges.FindByPredicate([](const FEvsBridgeDef& B) { return B.Id == OldBridgeId; });
	if (TestNotNull(TEXT("roads.json に古い橋の定義がある"), Def))
	{
		TestEqual(TEXT("外せる真ん中は 6m"), Def->RemovableSpanM, 6.0);
		TestEqual(TEXT("橋は町 TWN-000801 の橋"), Def->ConnectionId, FString(TEXT("TWN-000801")));
		TestEqual(TEXT("橋は川 RIV-001642 を渡る"), Def->RiverId, FString(TEXT("RIV-001642")));
	}
	const FEvsRiverDef* RiverDef = Doc.Sketch.Rivers.FindByPredicate([](const FEvsRiverDef& R) { return R.Id == TEXT("RIV-001642"); });
	if (TestNotNull(TEXT("RIV-001642 がある"), RiverDef))
	{
		TestTrue(TEXT("RIV-001642 は干上がった川"), RiverDef->Dry);
		TestTrue(TEXT("RIV-001642 は水の戻る川"), RiverDef->Refillable);
	}
	for (const FEvsRiverDef& R : Doc.Sketch.Rivers)
	{
		TestTrue(FString::Printf(TEXT("%s：水の戻る印は干上がった川にだけ付く"), *R.Id), !R.Refillable || R.Dry);
	}

	// 計画：古い橋に外せる真ん中があり、中ほどは町の中心から (33, 14.3) の近く（ずれ 3m 以内）。川は水が戻る川。
	const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
	const FEvsGenBridge* Bridge = Plan.Bridges.FindByPredicate([](const FEvsGenBridge& B) { return B.Id == OldBridgeId; });
	if (TestNotNull(TEXT("計画に古い橋がある"), Bridge))
	{
		TestEqual(TEXT("計画の橋の外せる真ん中は 6m"), Bridge->RemovableSpanM, 6.0);
		TestTrue(TEXT("町の街路用の橋"), Bridge->bTownStreet);
		const FEvsTownDef* Town = Doc.FindTown(TEXT("TWN-000801"));
		if (TestNotNull(TEXT("サイナス城下がある"), Town))
		{
			const FVector2D Mid = (Bridge->StartM + Bridge->EndM) * 0.5 - Town->Center;
			TestTrue(FString::Printf(TEXT("橋の中ほどは町の中心から (33, 14.3) の近く（%.1f, %.1f）"), Mid.X, Mid.Y), FVector2D::Distance(Mid, FVector2D(33.0, 14.3)) < 3.0);
		}
		TestTrue(TEXT("真ん中は橋台の間に収まる"), Bridge->RemovableSpanM <= Bridge->LengthM - 2.0 * EvsWorldGen::BridgeAbutmentM);
	}
	const FEvsGenRiver* River = Plan.Rivers.FindByPredicate([](const FEvsGenRiver& R) { return R.RiverId == TEXT("RIV-001642"); });
	if (TestNotNull(TEXT("計画に RIV-001642 がある"), River))
	{
		TestTrue(TEXT("計画の川も干上がって水が戻る"), River->bDry && River->bRefillable);
	}
	int32 RefillableCount = 0;
	for (const FEvsGenRiver& R : Plan.Rivers) { RefillableCount += R.bRefillable ? 1 : 0; }
	TestEqual(TEXT("W1 の水の戻る川は 1 本"), RefillableCount, 1);
	int32 RemovableCount = 0;
	for (const FEvsGenBridge& B : Plan.Bridges) { RemovableCount += B.RemovableSpanM > 0.0 ? 1 : 0; }
	TestEqual(TEXT("W1 の外せる橋は 1 本"), RemovableCount, 1);

	// 補完（橋の一覧の書き直し）は、外せる真ん中の定義を消さない。
	FEvsWorldDoc Completed = Doc;
	EvsWorldComplete::Complete(Completed);
	const FEvsBridgeDef* Kept = Completed.Roads.Bridges.FindByPredicate([](const FEvsBridgeDef& B) { return B.Id == OldBridgeId; });
	TestTrue(TEXT("補完のあとも古い橋の外せる真ん中が残る"), Kept && Kept->RemovableSpanM == 6.0);

	// 計画ハッシュ・生成物ごとの入力ハッシュが、真ん中と水面を扱う。
	FEvsWorldDoc NoSpan = Doc;
	for (FEvsBridgeDef& B : NoSpan.Roads.Bridges) { B.RemovableSpanM = 0.0; }
	TestNotEqual(TEXT("外せる真ん中の有無で計画ハッシュが変わる"), EvsWorldGen::PlanHash(EvsWorldGen::BuildPlan(NoSpan)), EvsWorldGen::PlanHash(Plan));
	const FEvsGenTerrain Terrain(Doc.MakeTerrainSampler(), Plan);
	const TMap<FString, FString> Hashes = EvsWorldGen::ActorInputHashes(Plan, Terrain);
	TestTrue(TEXT("橋の入力ハッシュがある"), Hashes.Contains(OldBridgeId));
	TestTrue(TEXT("真ん中（橋ID/span）の入力ハッシュがある"), Hashes.Contains(FString(OldBridgeId) + TEXT("/span")));
	TestTrue(TEXT("水面（川ID/refill）の入力ハッシュがある"), Hashes.Contains(TEXT("RIV-001642/refill")));
	TestTrue(TEXT("真ん中のハッシュは橋本体のハッシュと別の値"), Hashes.FindRef(FString(OldBridgeId) + TEXT("/span")) != Hashes.FindRef(OldBridgeId));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsStoryWorldRoundTripTest, "Evs.Core.StoryWorld.RoundTrip", EvsStoryDataTestFlags)
bool FEvsStoryWorldRoundTripTest::RunTest(const FString& Parameters)
{
	FEvsWorldDoc Doc;
	Doc.World.WorldId = TEXT("STORYTEST");
	Doc.World.Name = TEXT("物語の世界の試験");
	Doc.World.Seed = 77;
	Doc.World.SizeM = 4032;
	Doc.World.NextSerial = 1;
	FEvsTownDef Town;
	Town.Id = EvsWorldDocOps::IssueId(Doc, TEXT("TWN"));
	Town.Name = Town.Id;
	Town.Center = FVector2D(0.0, 0.0);
	Town.RadiusM = 80.0;
	Town.BuildingQuota.Add(TEXT("House"), 4);
	Doc.Towns.Add(Town);
	FEvsRiverDef River;
	River.Id = EvsWorldDocOps::IssueId(Doc, TEXT("RIV"));
	River.Name = River.Id;
	River.WidthM = 14.0;
	River.DepthM = 2.0;
	River.Points = { FVector2D(-300.0, 0.0), FVector2D(300.0, 0.0) };
	River.Dry = true;
	River.Refillable = true;
	Doc.Sketch.Rivers.Add(River);
	FEvsBridgeDef Bridge;
	Bridge.Id = Town.Id + TEXT("/") + River.Id;
	Bridge.ConnectionId = Town.Id;
	Bridge.RiverId = River.Id;
	Bridge.RemovableSpanM = 6.0;
	Doc.Roads.Bridges.Add(Bridge);

	TArray<FString> Errors;
	TestTrue(TEXT("町の橋を外せる定義つきで検査を通る"), EvsWorldDocOps::Validate(Doc, Errors));

	const FString Dir = FPaths::ProjectSavedDir() / TEXT("EvsTests") / TEXT("StoryWorldRoundTrip");
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	if (TestTrue(TEXT("保存できる"), EvsWorldDocIO::Save(Dir, Doc, Errors)))
	{
		FString Sketch;
		FString Roads;
		FFileHelper::LoadFileToString(Sketch, *(Dir / TEXT("sketch.json")));
		FFileHelper::LoadFileToString(Roads, *(Dir / TEXT("roads.json")));
		TestTrue(TEXT("sketch.json に refillable が書かれる"), Sketch.Contains(TEXT("\"refillable\": true")));
		TestTrue(TEXT("roads.json に removableSpanM が書かれる"), Roads.Contains(TEXT("\"removableSpanM\"")));
		FEvsWorldDoc Loaded;
		if (TestTrue(TEXT("読み戻せる"), EvsWorldDocIO::Load(Dir, Loaded, Errors)) && TestEqual(TEXT("川が読み戻せる"), Loaded.Sketch.Rivers.Num(), 1) && TestEqual(TEXT("橋が読み戻せる"), Loaded.Roads.Bridges.Num(), 1))
		{
			TestTrue(TEXT("refillable が往復で保たれる"), Loaded.Sketch.Rivers[0].Refillable);
			TestEqual(TEXT("removableSpanM が往復で保たれる"), Loaded.Roads.Bridges[0].RemovableSpanM, 6.0);
		}
	}

	// 持たない世界のファイルには、新しい項目を書かない（既存の世界のファイルを変えない）。
	FEvsWorldDoc Plain = Doc;
	Plain.Sketch.Rivers[0].Refillable = false;
	Plain.Roads.Bridges[0].RemovableSpanM = 0.0;
	const FString PlainDir = FPaths::ProjectSavedDir() / TEXT("EvsTests") / TEXT("StoryWorldPlain");
	IFileManager::Get().DeleteDirectory(*PlainDir, false, true);
	if (TestTrue(TEXT("持たない世界も保存できる"), EvsWorldDocIO::Save(PlainDir, Plain, Errors)))
	{
		FString Sketch;
		FString Roads;
		FFileHelper::LoadFileToString(Sketch, *(PlainDir / TEXT("sketch.json")));
		FFileHelper::LoadFileToString(Roads, *(PlainDir / TEXT("roads.json")));
		TestFalse(TEXT("refillable が偽なら書かない"), Sketch.Contains(TEXT("refillable")));
		TestFalse(TEXT("removableSpanM が 0 なら書かない"), Roads.Contains(TEXT("removableSpanM")));
	}

	// 検査：水の戻る印は干上がった川にだけ付く。外せる長さは 0〜60。
	{
		FEvsWorldDoc Bad = Doc;
		Bad.Sketch.Rivers[0].Dry = false;
		TArray<FString> BadErrors;
		TestFalse(TEXT("干上がっていない川に refillable は付けられない"), EvsWorldDocOps::Validate(Bad, BadErrors));
		FEvsWorldDoc Negative = Doc;
		Negative.Roads.Bridges[0].RemovableSpanM = -1.0;
		BadErrors.Reset();
		TestFalse(TEXT("外せる長さが負の橋は検査に通らない"), EvsWorldDocOps::Validate(Negative, BadErrors));
	}
	for (const FString& Error : Errors)
	{
		AddError(Error);
	}
	return true;
}

#endif
