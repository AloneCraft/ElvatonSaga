// 紙の地図の丸とひとこと・拡大とずらし（仕様書 14.08.02・14.08.04、DEC-205・345・374(5)・376(7)）の試験。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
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

	// 開ききった、南の地図と世界地図。W1 は W2 の右下にある。
	TArray<FEvsPaperProjector> BothMaps()
	{
		TArray<FEvsPaperProjector> Out;
		Out.SetNum(2);
		for (FEvsPaperProjector& Each : Out)
		{
			Each.Pose = OpenPose(Each.Settings);
			Each.Size = FVector2D(1600.0, 900.0);
			Each.MapRect = FVector4(0.08, 0.1, 0.92, 0.88);
		}
		Out[0].Shape.FoldsV = { 0.25, 0.5, 0.75 };
		Out[0].Shape.FoldsH = { 0.5 };
		Out[1].Shape.FoldsV = { 0.3333, 0.6667 };
		Out[1].Shape.FoldsH = { 0.3333, 0.6667 };
		Out[1].WorldSizeM = 16128.0;
		Out[1].WorldOffsetM = FVector2D(-4032.0, 4032.0);
		return Out;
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
	// 折れた面でも、画面と紙・画面と世界を往復して同じ所へ戻る（端・折り目の上・折り目のすぐ近く・拡大中）。
	const TArray<FEvsPaperProjector> Maps = EvsPaperMarkTests::BothMaps();
	for (int32 Index = 0; Index < Maps.Num(); ++Index)
	{
		FEvsPaperProjector Each = Maps[Index];
		const FString Name = Index == 0 ? TEXT("南の地図") : TEXT("世界地図");
		TArray<double> Across = { 0.0, 0.1, 0.9, 1.0 };
		for (const double Fold : Each.Shape.FoldsV)
		{
			Across.Append({ Fold - 0.0001, Fold, Fold + 0.0001 });
		}
		TArray<double> Down = { 0.0, 0.1, 0.9, 1.0 };
		for (const double Fold : Each.Shape.FoldsH)
		{
			Down.Append({ Fold - 0.0001, Fold, Fold + 0.0001 });
		}
		for (const double Zoom : { 1.0, 3.0 })
		{
			Each.View.Zoom = Zoom;
			Each.View.Center = Zoom > 1.0 ? FVector2D(0.4, 0.6) : FVector2D(0.5, 0.5);
			double WorstUv = 0.0;
			for (const double U : Across)
			{
				for (const double V : Down)
				{
					FVector2D Back;
					WorstUv = FMath::Max(WorstUv, Each.ScreenToUv(Each.UvToScreen(FVector2D(U, V)), Back) ? FVector2D::Distance(Back, FVector2D(U, V)) : 1.0);
				}
			}
			TestTrue(FString::Printf(TEXT("%s・拡大 %.0f：紙 → 画面 → 紙で戻る"), *Name, Zoom), WorstUv < 1.0e-6);
			double WorstM = 0.0;
			for (const FVector2D& AtM : { FVector2D(0.0, 0.0), FVector2D(4032.0, 4032.0), FVector2D(-4032.0, 4032.0), FVector2D(4032.0, -4032.0), FVector2D(-4032.0, -4032.0), FVector2D(12.5, -3000.0) })
			{
				FVector2D Back;
				WorstM = FMath::Max(WorstM, Each.ScreenToWorld(Each.WorldToScreen(AtM), Back) ? FVector2D::Distance(Back, AtM) : 1.0e6);
			}
			TestTrue(FString::Printf(TEXT("%s・拡大 %.0f：世界 → 画面 → 世界で戻る（世界の端も）"), *Name, Zoom), WorstM < 0.05);
		}
	}

	// 世界の点と紙の点：北が上・東が右。世界地図では、W1 は右下の 4 分の 1 に入る。
	const FVector4 Rect = Maps[0].MapRect;
	TestTrue(TEXT("南の地図：北西の端は、絵の四角の左上"), Maps[0].WorldToUv(FVector2D(4032.0, -4032.0)).Equals(FVector2D(Rect.X, Rect.Y), 1.0e-9));
	TestTrue(TEXT("南の地図：南東の端は、絵の四角の右下"), Maps[0].WorldToUv(FVector2D(-4032.0, 4032.0)).Equals(FVector2D(Rect.Z, Rect.W), 1.0e-9));
	TestTrue(TEXT("世界地図：W1 の北西の端は、絵の四角のまん中"), Maps[1].WorldToUv(FVector2D(4032.0, -4032.0)).Equals(FVector2D((Rect.X + Rect.Z) * 0.5, (Rect.Y + Rect.W) * 0.5), 1.0e-9));
	TestTrue(TEXT("世界地図：W1 の南東の端は、絵の四角の右下"), Maps[1].WorldToUv(FVector2D(-4032.0, 4032.0)).Equals(FVector2D(Rect.Z, Rect.W), 1.0e-9));

	FEvsPaperProjector P = Maps[0];
	FVector2D OutM;
	TestFalse(TEXT("紙の外は、書けない所"), P.ScreenToWorld(P.UvToScreen(FVector2D(1.05, 0.5)), OutM));
	TestFalse(TEXT("紙の中でも、世界の絵の四角の外（飾りの枠）は、書けない所"), P.ScreenToWorld(P.UvToScreen(FVector2D(0.04, 0.5)), OutM));
	FEvsPaperProjector Gone = P;
	Gone.Pose.Scale = 0.f;
	TestFalse(TEXT("出ていない紙の上には書けない"), Gone.ScreenToWorld(P.Size * 0.5, OutM));

	// どの画面の比でも、開ききった紙の四すみが画面に入る。
	for (const FVector2D& Screen : { FVector2D(1280.0, 720.0), FVector2D(1024.0, 768.0), FVector2D(3440.0, 1440.0), FVector2D(720.0, 1280.0) })
	{
		for (FEvsPaperProjector Each : Maps)
		{
			Each.Size = Screen;
			bool bInside = true;
			for (const FVector2D& Uv : { FVector2D(0.0, 0.0), FVector2D(1.0, 0.0), FVector2D(0.0, 1.0), FVector2D(1.0, 1.0) })
			{
				const FVector2D At = Each.UvToScreen(Uv);
				bInside = bInside && At.X >= 0.0 && At.Y >= 0.0 && At.X <= Screen.X && At.Y <= Screen.Y;
			}
			TestTrue(FString::Printf(TEXT("%.0f×%.0f の画面に、紙が収まる"), Screen.X, Screen.Y), bInside);
		}
	}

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

	// その地図の外にある丸は、当たらない。広い世界地図では当たる。
	Marks.Reset();
	EvsPaperMarks::Add(Marks, FVector2D(5000.0, 0.0));
	FEvsPaperProjector South = Maps[0];
	TestTrue(TEXT("南の地図の外の丸は、出ない・当たらない"), !South.IsOnMap(Marks[0].At) && South.MarkAt(Marks, South.WorldToScreen(Marks[0].At)) == INDEX_NONE);
	TestTrue(TEXT("世界地図では、同じ丸が出て当たる"), Maps[1].IsOnMap(Marks[0].At) && Maps[1].MarkAt(Marks, Maps[1].WorldToScreen(Marks[0].At)) == 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPaperMarkSheetTest, "Evs.Game.PaperMark.Sheet", EvsPaperMarkTests::Flags)
bool FEvsPaperMarkSheetTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper Wrapper;
	if (!TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)) || !TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithPair(Wrapper)))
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
