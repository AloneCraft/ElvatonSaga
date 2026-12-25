// 紙の地図の丸とひとこと・拡大とずらし（仕様書 14.08.02・14.08.04、DEC-205・345・374(5)・376(7)）の試験。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsPaperMap.h"
#include "EvsPaperMapSubsystem.h"
#include "EvsPaperMarks.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsPaperMarkTests
{
	const EAutomationTestFlags Flags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	// 広がりきった紙。
	FEvsPaperPose OpenPose(const FEvsPaperUnfoldSettings& Settings)
	{
		FEvsPaperUnfoldState State;
		State.Phase = EEvsPaperUnfoldPhase::Open;
		State.Progress = 1.f;
		State.Clock = 1.3f;	// 息づかいで少し傾いているとき
		return EvsPaperUnfold::MakePose(State, Settings);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPaperMarkRulesTest, "Evs.Game.PaperMark.Rules", EvsPaperMarkTests::Flags)
bool FEvsPaperMarkRulesTest::RunTest(const FString& Parameters)
{
	TArray<FEvsPaperMark> Marks;
	int32 Added = 0;
	for (int32 Index = 0; Index < 101; ++Index)
	{
		Added += EvsPaperMarks::Add(Marks, FVector2D(Index, 0.0)) ? 1 : 0;
	}
	TestTrue(TEXT("丸は 100 個まで。101 個目は断る"), Added == 100 && Marks.Num() == 100);
	TestEqual(TEXT("ひとことは 40 文字で切る"), EvsPaperMarks::CleanNote(FString::ChrN(41, TEXT('あ'))).Len(), 40);
	TestEqual(TEXT("改行は除く"), EvsPaperMarks::CleanNote(TEXT("左\r\n右")), FString(TEXT("左右")));

	// 記録：書いて読むと同じ。古い記録は 0 個。壊れた記録は決まりに合わせる。
	FEvsSaveData Data;
	Data.Roster.Members.AddDefaulted_GetRef().Protagonist = true;	// 主人公のいない記録は読めない
	EvsPaperMarks::Add(Data.PaperMarks, FVector2D(12.5, -340.0), TEXT("宝箱"));
	EvsPaperMarks::Add(Data.PaperMarks, FVector2D(-1000.0, 1000.0));
	FString Json;
	FString Error;
	FEvsSaveData Read;
	TestTrue(TEXT("書いて読める"), EvsSave::ToJson(Data, Json) && EvsSave::FromJson(Json, Read, Error));
	TestTrue(TEXT("位置とひとことが戻る"), Read.PaperMarks.Num() == 2 && Read.PaperMarks[0].At.Equals(FVector2D(12.5, -340.0), 0.001)
		&& Read.PaperMarks[0].Note == TEXT("宝箱") && Read.PaperMarks[1].Note.IsEmpty());
	FEvsSaveData Broken;
	Broken.PaperMarks.SetNum(101);
	Broken.PaperMarks[0].Note = FString::ChrN(50, TEXT('a'));
	TestTrue(TEXT("多すぎる丸と長すぎる字は直る"), EvsSave::ClampValues(Broken) >= 2 && Broken.PaperMarks.Num() == 100 && Broken.PaperMarks[0].Note.Len() == 40);
	FEvsSaveData Old;
	const int32 At = Json.Find(TEXT("\"paperMarks\""));
	if (TestTrue(TEXT("記録に丸の欄がある"), At != INDEX_NONE))
	{
		// 欄の名前を知らない名前に変えると、欄の無い古い記録と同じになる。
		TestTrue(TEXT("丸の欄が無い古い記録は、0 個で読める"), EvsSave::FromJson(Json.Replace(TEXT("\"paperMarks\""), TEXT("\"unknownField\"")), Old, Error) && Old.PaperMarks.Num() == 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPaperMarkProjectTest, "Evs.Game.PaperMark.Project", EvsPaperMarkTests::Flags)
bool FEvsPaperMarkProjectTest::RunTest(const FString& Parameters)
{
	const FEvsPaperMapSettings Map;
	for (const FVector2D& AtM : { FVector2D(0.0, 0.0), FVector2D(2016.0, 2016.0), FVector2D(-2016.0, 2016.0), FVector2D(2016.0, -2016.0), FVector2D(-2016.0, -2016.0) })
	{
		TestTrue(TEXT("世界 → 絵の画素 → 世界で戻る"), EvsPaperMap::PixelToWorld(Map, 4032.0, EvsPaperMap::WorldToPixel(Map, 4032.0, AtM)).Equals(AtM, 0.01));
	}
	FEvsPaperProjector P;
	P.Pose = EvsPaperMarkTests::OpenPose(P.Settings);
	for (const double Zoom : { 1.0, 3.0 })
	{
		P.View.Zoom = Zoom;
		P.View.Center = Zoom > 1.0 ? FVector2D(0.4, 0.6) : FVector2D(0.5, 0.5);
		for (const FVector2D& Uv : { FVector2D(0.0, 0.0), FVector2D(1.0, 0.0), FVector2D(0.5, 0.5), FVector2D(0.2, 0.9), FVector2D(1.0, 1.0) })
		{
			FVector2D Back;
			TestTrue(FString::Printf(TEXT("拡大 %.0f：紙 → 画面 → 紙で戻る"), Zoom), P.ScreenToUv(P.UvToScreen(Uv), Back) && Back.Equals(Uv, 0.0005));
		}
	}
	FVector2D OutM;
	P.View = FEvsPaperView();
	TestFalse(TEXT("紙の外は、書けない所"), P.ScreenToWorld(P.UvToScreen(FVector2D(1.05, 0.5)), OutM));
	FEvsPaperProjector Folded = P;
	Folded.Pose.HeightScale = 0.f;
	TestFalse(TEXT("たたんだ紙の上には書けない"), Folded.ScreenToWorld(P.Size * 0.5, OutM));

	// 拡大しても、矢印の下の紙の点は動かない。1〜3 倍に収まる。
	const FVector2D Anchor(0.55, 0.45);
	const FVector2D Before = P.UvToScreen(Anchor);
	P.View = EvsPaperUnfold::ZoomAt(P.View, Anchor, 4.0);
	TestTrue(TEXT("拡大の中心は動かない"), P.View.Zoom > 1.5 && FVector2D::Distance(P.UvToScreen(Anchor), Before) < 6.0);
	TestEqual(TEXT("拡大は 3 倍まで"), EvsPaperUnfold::ZoomAt(P.View, Anchor, 100.0).Zoom, 3.0);
	const FEvsPaperView Small = EvsPaperUnfold::ZoomAt(P.View, Anchor, -100.0);
	TestTrue(TEXT("縮小は 1 倍までで、紙はまん中に戻る"), Small.Zoom == 1.0 && Small.Center.Equals(FVector2D(0.5, 0.5)));

	// 丸の当たりは、拡大しても画面の上で同じ大きさ。
	TArray<FEvsPaperMark> Marks;
	EvsPaperMarks::Add(Marks, FVector2D(100.0, 200.0), TEXT("下"));
	EvsPaperMarks::Add(Marks, FVector2D(100.0, 200.0), TEXT("上"));
	for (const double Zoom : { 1.0, 3.0 })
	{
		P.View.Zoom = Zoom;
		const FVector2D At = P.WorldToScreen(Marks[0].At);
		TestTrue(FString::Printf(TEXT("拡大 %.0f：半径 12 の中だけ当たり、重なりは上の丸"), Zoom), P.MarkAt(Marks, At + FVector2D(11.0, 0.0)) == 1 && P.MarkAt(Marks, At + FVector2D(13.0, 0.0)) == INDEX_NONE);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPaperMarkSheetTest, "Evs.Game.PaperMark.Sheet", EvsPaperMarkTests::Flags)
bool FEvsPaperMarkSheetTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper Wrapper;
	if (!TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)) || !TestTrue(TEXT("ゲームを開始できる"), Wrapper.BeginPlayInTestWorld()))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	UGameInstance* Instance = Wrapper.GetTestWorld()->GetGameInstance();
	UEvsPaperMapSubsystem* Map = Instance->GetSubsystem<UEvsPaperMapSubsystem>();
	UEvsProgressSubsystem* Progress = Instance->GetSubsystem<UEvsProgressSubsystem>();
	if (TestTrue(TEXT("紙の地図と進行の仕組み"), Map && Progress))
	{
		Progress->PaperMarks.Reset();
		const FEvsPaperUnfoldSettings Settings;
		const FVector2D Size(1280.0, 720.0);
		Map->SetSheetPose(EvsPaperMarkTests::OpenPose(Settings), Settings, Size);
		const FVector2D At(700.0, 300.0);
		TestTrue(TEXT("広がりきる前は、丸をつけられない"), !Map->Click(At) && Map->GetMarks().Num() == 0);
		Map->SetSheetOpen(true);
		TestTrue(TEXT("クリックで丸が増え、ひとことの入力が始まる"), Map->Click(At) && Map->GetMarks().Num() == 1 && Map->GetEditingMark() == 0);
		Map->SetPendingNote(TEXT("ここに泉"));
		TestTrue(TEXT("書いている間のクリックは、書き終えるだけ"), Map->Click(FVector2D(500.0, 300.0)) && Map->GetMarks().Num() == 1 && Map->GetEditingMark() == INDEX_NONE);
		TestEqual(TEXT("丸に重ねると、ひとことが出る"), Map->GetNoteAt(At), FString(TEXT("ここに泉")));
		TestEqual(TEXT("離れていれば出ない"), Map->GetNoteAt(At + FVector2D(40.0, 0.0)), FString());
		TestTrue(TEXT("丸の上のクリックは、増やさずに書き直し"), Map->Click(At) && Map->GetMarks().Num() == 1 && Map->GetEditingMark() == 0);
		Map->SetPendingNote(TEXT("消える字"));
		Map->EndNote(false);
		TestEqual(TEXT("取り消すと、前のひとことのまま"), Map->GetMarks()[0].Note, FString(TEXT("ここに泉")));

		// 拡大してずらしても、丸は世界の同じ所を指す。
		const FVector2D MarkM = Map->GetMarks()[0].At;
		Map->ZoomAt(At, 5.0);
		Map->Drag(At, At + FVector2D(-80.0, 30.0));
		const FVector2D Moved = Map->GetProjector().WorldToScreen(MarkM);
		TestTrue(TEXT("ずらした分だけ、画面の丸も動く"), FVector2D::Distance(Moved, At + FVector2D(-80.0, 30.0)) < 12.0 && Map->GetNoteAt(Moved) == TEXT("ここに泉"));
		TestTrue(TEXT("ずらしても丸は増えない"), Map->GetMarks().Num() == 1);
		TestTrue(TEXT("丸の無い所の右クリックは、何も消さず「戻る」へ渡す"), !Map->RemoveAt(Moved + FVector2D(60.0, 0.0)) && Map->GetMarks().Num() == 1);
		TestTrue(TEXT("丸の上の右クリックで消える"), Map->RemoveAt(Moved) && Map->GetMarks().Num() == 0);

		// 100 個あるときは、知らせを出して断る。
		for (int32 Index = 0; Index < 100; ++Index)
		{
			EvsPaperMarks::Add(Progress->PaperMarks, FVector2D(-1900.0, -1900.0));
		}
		TestTrue(TEXT("101 個目は断り、短く知らせる"), !Map->Click(At) && Map->GetMarks().Num() == 100 && !Map->GetNotice(FPlatformTime::Seconds()).IsEmpty());
		Progress->PaperMarks.Reset();

		// コントローラー。
		Map->SetSheetOpen(false);
		Map->SetSheetOpen(true);
		TestTrue(TEXT("閉じると、拡大は元に戻る"), Map->GetProjector().View.Zoom == 1.0 && !Map->IsPadCursorShown());
		Map->PadClick();
		TestTrue(TEXT("最初の A は、矢印を出すだけ"), Map->IsPadCursorShown() && Map->GetMarks().Num() == 0);
		Map->MovePadCursor(FVector2D(100.0, 50.0));
		Map->PadClick();
		TestTrue(TEXT("A で丸がつく"), Map->GetMarks().Num() == 1 && Map->GetEditingMark() == 0);
		Map->PadClick();
		TestTrue(TEXT("もう一度 A で、ひとことの入力を終える"), Map->GetMarks().Num() == 1 && Map->GetEditingMark() == INDEX_NONE);
		Map->PadRemove();
		TestEqual(TEXT("X で消える"), Map->GetMarks().Num(), 0);
		Map->MovePadCursor(FVector2D(-5000.0, 0.0));
		Map->PadClick();
		TestEqual(TEXT("紙の外には、つかない"), Map->GetMarks().Num(), 0);
	}
	Wrapper.DestroyTestWorld(true);
	return true;
}

#endif
