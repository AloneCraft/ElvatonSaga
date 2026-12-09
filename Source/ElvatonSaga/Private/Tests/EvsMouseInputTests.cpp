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

#endif
