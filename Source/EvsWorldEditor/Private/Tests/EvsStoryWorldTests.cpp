// 物語で変わる世界（DEC-321）の地面の問い合わせの試験：戻る水と、外した橋の真ん中。
// 世界情報やレベルを使わずに、UEvsGroundSubsystem へ川と橋の登録（FEvsStoryRiver・FEvsStoryBridge）を直接渡し、外から見える答えだけを確かめる：
// 水が戻る前は川床が通れ、戻したあとは通れず、橋の両端の上は通れ、真ん中を外す前は通れて外したあとは通れないこと。何度呼んでも同じ状態になり、false で元に戻ること。
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"
#include "EvsGroundSubsystem.h"
#include "EvsStoryWorld.h"
#include "EvsWorldDoc.h"
#include "EvsWorldGen.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsStoryWorldTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	FVector2D Cm(double XM, double YM) { return FVector2D(XM * 100.0, YM * 100.0); }
}

// 小さな合成の川と橋：川は X 軸に沿う（幅 14m。半幅 7m）。橋は Y 軸に沿って川を渡る（橋台を含め長さ 22m・幅 5m・中央の 6m が外せる）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsStoryWorldGroundTest, "Evs.Editor.StoryWorld.Ground", EvsStoryWorldTestFlags)
bool FEvsStoryWorldGroundTest::RunTest(const FString& Parameters)
{
	FEvsStoryRiver River;
	River.RiverId = TEXT("RIV-T");
	River.PointsM = { FVector2D(-100.0, 0.0), FVector2D(0.0, 0.0), FVector2D(100.0, 0.0) };
	River.HalfWidthM = 7.0;
	FEvsStoryBridge Bridge;
	Bridge.BridgeId = TEXT("BRG-T");
	Bridge.RiverId = River.RiverId;
	Bridge.StartM = FVector2D(0.0, -11.0);
	Bridge.EndM = FVector2D(0.0, 11.0);
	Bridge.WidthM = 5.0;
	Bridge.SpanM = 6.0;
	Bridge.SpanStartM = FVector2D(0.0, -3.0);
	Bridge.SpanEndM = FVector2D(0.0, 3.0);

	UEvsGroundSubsystem* Ground = NewObject<UEvsGroundSubsystem>(GetTransientPackage());
	TestFalse(TEXT("登録の前は決まりが無い"), Ground->HasWaterRule());
	TestFalse(TEXT("登録の前は川の水を戻せない"), Ground->SetRiverRefilled(TEXT("RIV-T"), true));
	Ground->SetStoryGeometry({ River }, { Bridge });
	TestFalse(TEXT("登録しただけでは決まりは効かない（水は戻っていない）"), Ground->HasWaterRule());

	const FVector2D Bed = Cm(50.0, 0.0);			// 橋から離れた川床の真ん中
	const FVector2D BedEdge = Cm(50.0, 6.0);		// 川床の端（半幅 7m の内側）
	const FVector2D Bank = Cm(50.0, 9.0);			// 川の外の岸
	const FVector2D DeckMiddle = Cm(0.0, 0.0);		// 橋の真ん中（外せる範囲）
	const FVector2D DeckEndA = Cm(0.0, 5.0);		// 橋の両端の上（真ん中の外）
	const FVector2D DeckEndB = Cm(0.0, -5.0);
	const FVector2D BesideDeck = Cm(4.0, 0.0);		// 橋のすぐ脇の川床（橋の上ではない）

	auto Water = [Ground](const FVector2D& P) { return Ground->IsDeepWaterAt(P.X, P.Y); };

	// 水が戻る前：川床も橋も、岸も通れる。
	TestFalse(TEXT("水が戻る前は川床の中ほどが通れる"), Water(Bed));
	TestFalse(TEXT("水が戻る前は川床の端が通れる"), Water(BedEdge));
	TestFalse(TEXT("水が戻る前は橋の真ん中が通れる"), Ground->IsBlockedAt(DeckMiddle.X, DeckMiddle.Y));
	TestTrue(TEXT("水が戻る前は川床への動きを止めない"), Ground->ClampMoveOutOfWater(Cm(50.0, 9.0), Cm(50.0, 8.5)).Equals(Cm(50.0, 8.5)));

	// 水を戻す：川床は通れなくなる。岸と、外していない橋の上（真ん中も）は通れる。
	TestTrue(TEXT("水を戻せる"), Ground->SetRiverRefilled(TEXT("RIV-T"), true));
	TestTrue(TEXT("水が戻る決まりが効く"), Ground->HasWaterRule());
	TestTrue(TEXT("水が戻ると川床の中ほどは入れない水"), Water(Bed));
	TestTrue(TEXT("水が戻ると川床の端も入れない水"), Water(BedEdge));
	TestTrue(TEXT("水が戻ると橋のすぐ脇の川床は入れない水"), Water(BesideDeck));
	TestTrue(TEXT("水が戻ると IsBlockedAt も止める"), Ground->IsBlockedAt(Bed.X, Bed.Y));
	TestFalse(TEXT("川の外の岸は通れる"), Water(Bank));
	TestFalse(TEXT("水が戻っても橋の真ん中（外す前）は通れる"), Water(DeckMiddle));
	TestFalse(TEXT("水が戻っても橋の片端の上は通れる"), Water(DeckEndA));
	TestFalse(TEXT("水が戻っても橋のもう一方の端の上は通れる"), Water(DeckEndB));
	// 岸から川床へ入る動きは止まり、橋の上をたどる動きは進む。
	TestTrue(TEXT("岸から水へまっすぐ入る動きは止まる"), Ground->ClampMoveOutOfWater(Bank, Cm(50.0, 5.6)).Equals(Bank));
	const FVector2D FromEnd = Cm(0.0, 8.0);
	TestTrue(TEXT("橋の端から橋の上へ進む動きはそのまま"), Ground->ClampMoveOutOfWater(FromEnd, Cm(0.0, 7.0)).Equals(Cm(0.0, 7.0)));
	TestTrue(TEXT("橋の上から橋の脇の水へ出る動きは止まる"), Ground->ClampMoveOutOfWater(DeckEndA, DeckEndA + FVector2D(400.0, 0.0)).Equals(DeckEndA));

	// 何度呼んでも同じ状態。
	TestTrue(TEXT("もう一度水を戻しても同じ"), Ground->SetRiverRefilled(TEXT("RIV-T"), true));
	TestTrue(TEXT("二度目も川床は入れない水"), Water(Bed));

	// 真ん中を外す：真ん中は通れなくなり、両端の上は通れたまま。
	TestTrue(TEXT("真ん中を外せる"), Ground->SetBridgeSpanRemoved(TEXT("BRG-T"), true));
	TestTrue(TEXT("外した真ん中は通れない"), Water(DeckMiddle));
	TestTrue(TEXT("外した真ん中の端の近く（2.9m）も通れない"), Water(Cm(0.0, 2.9)));
	TestTrue(TEXT("外した真ん中の反対の端の近く（-2.9m）も通れない"), Water(Cm(0.0, -2.9)));
	TestFalse(TEXT("橋の片端の上は外したあとも通れる"), Water(DeckEndA));
	TestFalse(TEXT("橋のもう一方の端の上も通れる"), Water(DeckEndB));
	TestTrue(TEXT("外した真ん中へ進む動きは止まる"), Ground->ClampMoveOutOfWater(DeckEndA, Cm(0.0, 2.0)).Equals(DeckEndA));
	TestTrue(TEXT("もう一度外しても同じ"), Ground->SetBridgeSpanRemoved(TEXT("BRG-T"), true) && Water(DeckMiddle) && !Water(DeckEndA));

	// 真ん中を戻す。外す前の状態に戻る。
	TestTrue(TEXT("真ん中を戻せる"), Ground->SetBridgeSpanRemoved(TEXT("BRG-T"), false));
	TestFalse(TEXT("戻した真ん中は通れる"), Water(DeckMiddle));
	TestTrue(TEXT("水はそのまま"), Water(Bed));

	// 水を戻さないまま真ん中だけ外しても、真ん中は通れない（川床はまだ通れる）。
	TestTrue(TEXT("水を引かせる"), Ground->SetRiverRefilled(TEXT("RIV-T"), false));
	TestFalse(TEXT("水を引かせると川床が通れる"), Water(Bed));
	TestTrue(TEXT("真ん中だけ外せる"), Ground->SetBridgeSpanRemoved(TEXT("BRG-T"), true));
	TestTrue(TEXT("水が無くても外した真ん中は通れない"), Water(DeckMiddle));
	TestFalse(TEXT("水が無ければ川床は通れる"), Water(Bed));
	TestTrue(TEXT("決まりが効いている"), Ground->HasWaterRule());
	TestTrue(TEXT("元に戻す"), Ground->SetBridgeSpanRemoved(TEXT("BRG-T"), false));
	TestFalse(TEXT("全部戻すと決まりが無くなる"), Ground->HasWaterRule());

	// 該当が無いときは何もせず false。
	TestFalse(TEXT("無い川は false"), Ground->SetRiverRefilled(TEXT("RIV-NONE"), true));
	TestFalse(TEXT("無い橋は false"), Ground->SetBridgeSpanRemoved(TEXT("BRG-NONE"), true));
	TestFalse(TEXT("無い川を指しても水の決まりは増えない"), Ground->HasWaterRule());
	FEvsStoryBridge Fixed = Bridge;
	Fixed.BridgeId = TEXT("BRG-FIXED");
	Fixed.SpanM = 0.0;
	Ground->SetStoryGeometry({ River }, { Bridge, Fixed });
	TestFalse(TEXT("外せる真ん中の無い橋は false"), Ground->SetBridgeSpanRemoved(TEXT("BRG-FIXED"), true));
	TestFalse(TEXT("世界が無ければ false（橋）"), EvsStoryWorld::SetBridgeSpanRemoved(nullptr, TEXT("BRG-T"), true));
	TestFalse(TEXT("世界が無ければ false（川）"), EvsStoryWorld::SetRiverRefilled(nullptr, TEXT("RIV-T"), true));

	// 登録し直しても、同じ ID の印は保たれる。無くなった ID の印は消える。
	Ground->SetStoryGeometry({ River }, { Bridge });
	Ground->SetRiverRefilled(TEXT("RIV-T"), true);
	Ground->SetStoryGeometry({ River }, { Bridge });
	TestTrue(TEXT("登録し直しても戻した水は保たれる"), Ground->IsRiverRefilled(TEXT("RIV-T")) && Water(Bed));
	Ground->SetStoryGeometry({}, {});
	TestFalse(TEXT("川が無くなれば印も消える"), Ground->IsRiverRefilled(TEXT("RIV-T")) || Ground->HasWaterRule());
	return true;
}

// W1 の計画から作った登録（EvsStoryWorld::CollectFromPlan。反映が世界情報へ書く値）で、古い橋と干上がった川が期待どおりに振る舞う。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsStoryWorldW1Test, "Evs.Editor.StoryWorld.W1", EvsStoryWorldTestFlags)
bool FEvsStoryWorldW1Test::RunTest(const FString& Parameters)
{
	FEvsWorldDoc Doc;
	TArray<FString> Errors;
	const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData") / TEXT("W1"));
	if (!TestTrue(TEXT("W1 を読める"), EvsWorldDocIO::Load(Dir, Doc, Errors)))
	{
		return false;
	}
	const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
	TArray<FEvsStoryRiver> Rivers;
	TArray<FEvsStoryBridge> Bridges;
	EvsStoryWorld::CollectFromPlan(Plan, Rivers, Bridges);
	if (!TestEqual(TEXT("水の戻る川は 1 本"), Rivers.Num(), 1))
	{
		return false;
	}
	TestEqual(TEXT("水の戻る川は RIV-001642"), Rivers[0].RiverId, FString(TEXT("RIV-001642")));
	TestEqual(TEXT("川の半幅は 7m"), Rivers[0].HalfWidthM, 7.0);
	const FEvsStoryBridge* Old = Bridges.FindByPredicate([](const FEvsStoryBridge& B) { return B.BridgeId == TEXT("TWN-000801/RIV-001642"); });
	if (!TestNotNull(TEXT("古い橋が登録される"), Old))
	{
		return false;
	}
	TestEqual(TEXT("外せる真ん中は 6m"), Old->SpanM, 6.0);
	TestTrue(TEXT("真ん中の両端の点の間は 6m"), FMath::IsNearlyEqual(FVector2D::Distance(Old->SpanStartM, Old->SpanEndM), 6.0, 1.0e-6));

	UEvsGroundSubsystem* Ground = NewObject<UEvsGroundSubsystem>(GetTransientPackage());
	Ground->SetStoryGeometry(Rivers, Bridges);
	const FVector2D Mid = (Old->StartM + Old->EndM) * 0.5;
	const FVector2D BridgeDir = (Old->EndM - Old->StartM).GetSafeNormal();
	const FVector2D Side(-BridgeDir.Y, BridgeDir.X);
	auto Water = [Ground](const FVector2D& PM) { return Ground->IsDeepWaterAt(PM.X * 100.0, PM.Y * 100.0); };
	const FVector2D BedFar = Mid + Side * 15.0;		// 橋から川に沿って離れた川床（川は橋の近くでほぼまっすぐ）
	const FVector2D BedBeside = Mid + Side * 6.0;	// 橋のすぐ脇の川床（橋の幅 5m の外）
	TestFalse(TEXT("水が戻る前は川床の点が通れる"), Water(BedBeside));
	TestFalse(TEXT("水が戻る前は橋の真ん中が通れる"), Water(Mid));

	TestTrue(TEXT("水を戻せる"), Ground->SetRiverRefilled(TEXT("RIV-001642"), true));
	TestTrue(TEXT("戻したあとは橋から離れた川床の点が通れない"), Water(BedFar));
	TestTrue(TEXT("戻したあとは橋のすぐ脇の川床の点が通れない"), Water(BedBeside));
	TestFalse(TEXT("戻したあとも橋の真ん中（外す前）は通れる"), Water(Mid));
	TestFalse(TEXT("戻したあとも橋の両端の上は通れる"), Water(Mid + BridgeDir * 5.0) || Water(Mid - BridgeDir * 5.0));

	TestTrue(TEXT("真ん中を外せる"), Ground->SetBridgeSpanRemoved(TEXT("TWN-000801/RIV-001642"), true));
	TestTrue(TEXT("外したあとは橋の真ん中が通れない"), Water(Mid));
	TestFalse(TEXT("外したあとも橋の両端の上は通れる"), Water(Mid + BridgeDir * 5.0) || Water(Mid - BridgeDir * 5.0));

	// 元に戻す（はじめからで使う）。
	TestTrue(TEXT("真ん中を戻せる"), Ground->SetBridgeSpanRemoved(TEXT("TWN-000801/RIV-001642"), false));
	TestTrue(TEXT("水を引かせる"), Ground->SetRiverRefilled(TEXT("RIV-001642"), false));
	TestFalse(TEXT("元に戻すと川床が通れる"), Water(BedFar));
	TestFalse(TEXT("元に戻すと橋の真ん中が通れる"), Water(Mid));
	TestFalse(TEXT("元に戻すと決まりが無い"), Ground->HasWaterRule());
	return true;
}

#endif
