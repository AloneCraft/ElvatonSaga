#include "Misc/AutomationTest.h"
#include "EvsMouseInput.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsMouseTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMouseInputTest, "Evs.Game.Rules.MouseInput", EvsMouseTestFlags)
bool FEvsMouseInputTest::RunTest(const FString& Parameters)
{
	using namespace EvsMouseInput;

	// 押し方の見分け。
	{
		FButtonTracker B;
		B.Press(FVector2D(100, 100), 0.0);
		TestEqual(TEXT("少し動いただけではドラッグにならない"), (int32)B.Move(FVector2D(104, 100)), (int32)EGesture::None);
		TestEqual(TEXT("ほとんど動かさずに離すとクリック"), (int32)B.Release(FVector2D(104, 100)), (int32)EGesture::Click);
		TestFalse(TEXT("離したら押していない"), B.IsDown());

		B.Press(FVector2D(100, 100), 1.0);
		TestEqual(TEXT("DragPx より動くとドラッグの始まり"), (int32)B.Move(FVector2D(110, 100)), (int32)EGesture::DragStart);
		TestTrue(TEXT("ドラッグの途中"), B.IsDragging());
		TestEqual(TEXT("ドラッグの始まりは 1 回だけ"), (int32)B.Move(FVector2D(150, 100)), (int32)EGesture::None);
		TestEqual(TEXT("ドラッグのあとで離すと DragEnd（クリックにならない）"), (int32)B.Release(FVector2D(150, 100)), (int32)EGesture::DragEnd);

		B.Press(FVector2D(0, 0), 2.0);
		TestEqual(TEXT("押して素早く動かして離しても、ドラッグ"), (int32)B.Release(FVector2D(40, 0)), (int32)EGesture::DragEnd);

		B.Press(FVector2D(0, 0), 3.0);
		TestFalse(TEXT("押してすぐは、長押しではない"), B.IsHeldLong(3.0 + HoldWalkSec * 0.5));
		TestTrue(TEXT("動かさずに HoldWalkSec 押すと長押し"), B.IsHeldLong(3.0 + HoldWalkSec));
		B.Move(FVector2D(30, 0));
		TestFalse(TEXT("ドラッグになったら長押しではない"), B.IsHeldLong(10.0));
		TestEqual(TEXT("ドラッグの途中で取り消すと DragEnd"), (int32)B.Cancel(), (int32)EGesture::DragEnd);
		TestEqual(TEXT("押していないときの取り消しは何もない"), (int32)B.Cancel(), (int32)EGesture::None);
		TestEqual(TEXT("押していないときに離しても何もない"), (int32)B.Release(FVector2D(0, 0)), (int32)EGesture::None);
	}

	// 左クリックの読み替え。
	TestEqual(TEXT("地面は歩く"), (int32)ResolveLeftClick(EPick::Ground, false, true), (int32)EMouseAct::WalkTo);
	TestEqual(TEXT("敵は、たまが無ければ歩いて体当たり"), (int32)ResolveLeftClick(EPick::Enemy, false, true), (int32)EMouseAct::ApproachEnemy);
	TestEqual(TEXT("敵は、たまがあれば投げる"), (int32)ResolveLeftClick(EPick::Enemy, true, true), (int32)EMouseAct::ThrowAtEnemy);
	TestEqual(TEXT("仲間は選ぶ"), (int32)ResolveLeftClick(EPick::Ally, true, true), (int32)EMouseAct::SelectAlly);
	TestEqual(TEXT("話す相手は、歩いて話す"), (int32)ResolveLeftClick(EPick::Talkable, false, true), (int32)EMouseAct::ApproachTalk);
	TestEqual(TEXT("空は何もしない"), (int32)ResolveLeftClick(EPick::Nothing, false, true), (int32)EMouseAct::None);
	TestEqual(TEXT("画面や窓の間は、遊びの左クリックにしない"), (int32)ResolveLeftClick(EPick::Ground, false, false), (int32)EMouseAct::None);

	// 右ボタン。
	TestEqual(TEXT("遊んでいる間の右クリックはメニュー（DEC-222）"), (int32)ResolveRightRelease(EGesture::Click, true), (int32)EMouseAct::OpenMenu);
	TestEqual(TEXT("画面の中の右クリックは戻る（DEC-191）"), (int32)ResolveRightRelease(EGesture::Click, false), (int32)EMouseAct::Back);
	TestEqual(TEXT("右ドラッグのあとで離しても、メニューは開かない"), (int32)ResolveRightRelease(EGesture::DragEnd, true), (int32)EMouseAct::None);
	{
		FButtonTracker R;
		TestFalse(TEXT("押していなければカメラは回らない"), ShouldRotateCamera(R, true));
		R.Press(FVector2D(0, 0), 0.0);
		TestFalse(TEXT("押しただけでは回らない"), ShouldRotateCamera(R, true));
		R.Move(FVector2D(20, 0));
		TestTrue(TEXT("右ドラッグの間はカメラが回る"), ShouldRotateCamera(R, true));
		TestFalse(TEXT("画面の間は右ドラッグでも回らない"), ShouldRotateCamera(R, false));
	}

	// 囲み。
	const FBox2D Box = MakeBox(FVector2D(200, 50), FVector2D(100, 150));
	TestTrue(TEXT("逆向きにドラッグしても四角になる"), Box.Min == FVector2D(100, 50) && Box.Max == FVector2D(200, 150));
	TestTrue(TEXT("中の点は入る"), InBox(Box, FVector2D(150, 100)));
	TestTrue(TEXT("縁の点も入る"), InBox(Box, FVector2D(100, 150)));
	TestFalse(TEXT("外の点は入らない"), InBox(Box, FVector2D(99, 100)));

	// 歩く向き。
	FVector2D Dir;
	TestTrue(TEXT("離れていれば歩く"), WalkDirection(FVector2D(0, 0), FVector2D(300, 400), Dir));
	TestTrue(TEXT("向きは長さ 1 で先を向く"), Dir.Equals(FVector2D(0.6, 0.8), 1e-6));
	TestFalse(TEXT("ArriveCm 以内なら着いた"), WalkDirection(FVector2D(0, 0), FVector2D(ArriveCm, 0), Dir));

	// 選び。
	TArray<int32> Sel;
	ApplyClickSelect(Sel, 5, false);
	ApplyClickSelect(Sel, 7, false);
	TestTrue(TEXT("クリックは選び直し"), Sel == TArray<int32>({ 7 }));
	ApplyClickSelect(Sel, 5, true);
	TestTrue(TEXT("Shift のクリックは足す"), Sel == TArray<int32>({ 7, 5 }));
	ApplyClickSelect(Sel, 7, true);
	TestTrue(TEXT("Shift のクリックで、選んでいる人は外す"), Sel == TArray<int32>({ 5 }));
	ApplyBoxSelect(Sel, { 1, 2, 5 }, true);
	TestTrue(TEXT("Shift の囲みは足す（重ならない）"), Sel == TArray<int32>({ 5, 1, 2 }));
	ApplyBoxSelect(Sel, { 3 }, false);
	TestTrue(TEXT("囲みは選び直し"), Sel == TArray<int32>({ 3 }));
	ApplyBoxSelect(Sel, {}, false);
	TestEqual(TEXT("何も囲まなければ選びが空になる"), Sel.Num(), 0);
	return true;
}

// 号令の輪（DEC-293）：ダブルクリックの見分け、輪の項目の位置と指し方、指し方に合うもの、行き先の散らし方。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMouseRingTest, "Evs.Game.Rules.MouseRing", EvsMouseTestFlags)
bool FEvsMouseRingTest::RunTest(const FString& Parameters)
{
	using namespace EvsMouseInput;

	// ダブルクリック。
	{
		FAllyClickMemo Memo;
		TArray<int32> Sel;
		TestEqual(TEXT("選んでいない仲間の 1 回目は選ぶ"), (int32)ResolveAllyClick(Memo, Sel, 7, FVector2D(100, 100), 0.0, false), (int32)EAllyClick::Select);
		Sel = { 7 };
		TestEqual(TEXT("すぐ同じ所をもう一度で輪が開く"), (int32)ResolveAllyClick(Memo, Sel, 7, FVector2D(103, 100), 0.2, false), (int32)EAllyClick::OpenRing);
		TestEqual(TEXT("輪を開いたら覚えを消す（3 回目は 1 回目と同じ）"), (int32)ResolveAllyClick(Memo, Sel, 7, FVector2D(103, 100), 0.3, false), (int32)EAllyClick::Select);
		TestEqual(TEXT("遅い 2 回目は輪を開かない"), (int32)ResolveAllyClick(Memo, Sel, 7, FVector2D(103, 100), 0.3 + DoubleClickSec + 0.01, false), (int32)EAllyClick::Select);
		Memo = FAllyClickMemo();
		ResolveAllyClick(Memo, Sel, 7, FVector2D(100, 100), 1.0, false);
		TestEqual(TEXT("離れた所の 2 回目は輪を開かない"), (int32)ResolveAllyClick(Memo, Sel, 7, FVector2D(100 + DoubleClickPx + 2, 100), 1.1, false), (int32)EAllyClick::Select);
		Memo = FAllyClickMemo();
		ResolveAllyClick(Memo, Sel, 7, FVector2D(100, 100), 2.0, false);
		TestEqual(TEXT("別の人の 2 回目は輪を開かない"), (int32)ResolveAllyClick(Memo, Sel, 8, FVector2D(100, 100), 2.1, false), (int32)EAllyClick::Select);
		// 何人も選んでいる中の 1 人：1 回目では選びを変えず、2 回目で輪。2 回目が来なければあとで選び直す。
		Sel = { 3, 7, 9 };
		Memo = FAllyClickMemo();
		TestEqual(TEXT("何人も選んでいる中の 1 人の 1 回目は、あとで選び直す"), (int32)ResolveAllyClick(Memo, Sel, 7, FVector2D(50, 50), 5.0, false), (int32)EAllyClick::NarrowLater);
		TestFalse(TEXT("時間内はまだ選び直さない"), ShouldNarrowNow(Memo, 5.0 + DoubleClickSec * 0.5));
		TestTrue(TEXT("時間が過ぎたら選び直す"), ShouldNarrowNow(Memo, 5.0 + DoubleClickSec + 0.01));
		TestEqual(TEXT("2 回目で、選びはそのまま輪が開く"), (int32)ResolveAllyClick(Memo, Sel, 7, FVector2D(50, 50), 5.1, false), (int32)EAllyClick::OpenRing);
		Memo = FAllyClickMemo();
		ResolveAllyClick(Memo, Sel, 7, FVector2D(50, 50), 5.5, false);
		TestEqual(TEXT("固まった仲間の上で、2 回目の下が選んでいる別の人でも輪が開く"), (int32)ResolveAllyClick(Memo, Sel, 9, FVector2D(51, 50), 5.6, false), (int32)EAllyClick::OpenRing);
		Memo = FAllyClickMemo();
		TestEqual(TEXT("Shift を押していれば、今までどおり足す・外す"), (int32)ResolveAllyClick(Memo, Sel, 7, FVector2D(50, 50), 6.0, true), (int32)EAllyClick::Select);
	}
	// 輪の項目。
	{
		const FVector2D C(640, 360);
		TestTrue(TEXT("最初の項目はいちばん上"), RingItemCenter(C, 0).Equals(FVector2D(640, 360 - RingRadiusPx), 0.01));
		TestTrue(TEXT("2 つ目は右寄り（時計回り）"), RingItemCenter(C, 1).X > 640.0);
		for (int32 I = 0; I < RingItemCount; ++I)
		{
			TestEqual(FString::Printf(TEXT("項目 %d の真ん中を指すとその項目"), I), RingItemAt(C, RingItemCenter(C, I)), I);
			TestTrue(FString::Printf(TEXT("項目 %d の名前がある"), I), FCString::Strlen(RingLabel(static_cast<ERingItem>(I))) > 0);
		}
		TestEqual(TEXT("輪の真ん中はどの項目でもない"), RingItemAt(C, C), (int32)INDEX_NONE);
		TestEqual(TEXT("遠い所はどの項目でもない"), RingItemAt(C, FVector2D(0, 0)), (int32)INDEX_NONE);
		const FVector2D View(1280, 720);
		const FVector2D Corner = ClampRingCenter(FVector2D(0, 0), View);
		for (int32 I = 0; I < RingItemCount; ++I)
		{
			const FVector2D P = RingItemCenter(Corner, I);
			TestTrue(FString::Printf(TEXT("画面の角に開いても項目 %d は画面の中"), I), P.X >= 0 && P.Y >= 0 && P.X <= View.X && P.Y <= View.Y);
		}
		TestTrue(TEXT("真ん中ならそのまま"), ClampRingCenter(C, View).Equals(C));
	}
	// 指し方。
	{
		TestEqual(TEXT("「ここへ行く」は地面を指す"), (int32)PointModeFor(ERingItem::GoHere), (int32)EPointMode::GoHere);
		TestEqual(TEXT("「この敵を攻める」は敵を指す"), (int32)PointModeFor(ERingItem::AttackThis), (int32)EPointMode::AttackThis);
		TestEqual(TEXT("ふつうの号令は指さない"), (int32)PointModeFor(ERingItem::Attack), (int32)EPointMode::None);
		TestTrue(TEXT("行き先に地面は合う"), PointAccepts(EPointMode::GoHere, EPick::Ground));
		TestFalse(TEXT("行き先に敵は合わない"), PointAccepts(EPointMode::GoHere, EPick::Enemy));
		TestTrue(TEXT("攻める相手に敵は合う"), PointAccepts(EPointMode::AttackThis, EPick::Enemy));
		TestFalse(TEXT("攻める相手に仲間は合わない"), PointAccepts(EPointMode::AttackThis, EPick::Ally));
		TestFalse(TEXT("指していなければ何も合わない"), PointAccepts(EPointMode::None, EPick::Ground));
	}
	// 行き先の散らし方：重ならず、近い順に外へ。
	{
		const FVector2D P(1000, 2000);
		TestTrue(TEXT("0 番は指した点"), GoalSpread(P, 0).Equals(P));
		double MinGap = TNumericLimits<double>::Max();
		for (int32 A = 0; A < 19; ++A)
		{
			for (int32 B = A + 1; B < 19; ++B)
			{
				MinGap = FMath::Min(MinGap, FVector2D::Distance(GoalSpread(P, A), GoalSpread(P, B)));
			}
		}
		TestTrue(FString::Printf(TEXT("19 人の行き先は互いに 1m 以上離れる（いちばん近い 2 人 %.0fcm）"), MinGap), MinGap >= 100.0);
		TestTrue(TEXT("1〜6 番は 1 周目"), FMath::IsNearlyEqual(FVector2D::Distance(GoalSpread(P, 6), P), GoalSpacingCm, 0.01));
		TestTrue(TEXT("7 番から 2 周目"), FMath::IsNearlyEqual(FVector2D::Distance(GoalSpread(P, 7), P), GoalSpacingCm * 2.0, 0.01));
	}
	return true;
}

#endif
