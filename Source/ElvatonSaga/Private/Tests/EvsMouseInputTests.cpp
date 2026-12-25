#include "Misc/AutomationTest.h"
#include "EvsMouseInput.h"
#include "EvsGameRules.h"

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

	// 倒れた・離れている・名簿にいない人は、選びから外れる（DEC-345）。
	{
		FEvsPartyRoster Roster;
		auto Add = [&Roster](int32 Id, EEvsMemberState State)
		{
			FEvsPartyMember& Member = Roster.Members.AddDefaulted_GetRef();
			Member.PersonId = Id;
			Member.State = State;
		};
		Add(2, EEvsMemberState::Active);
		Add(3, EEvsMemberState::Down);
		Add(4, EEvsMemberState::Active);
		Add(5, EEvsMemberState::Away);
		Sel = { 4, 3, 9, 5, 2 };
		DropUnavailable(Sel, Roster);
		TestTrue(TEXT("動ける人だけが、選んだ順のまま残る"), Sel == TArray<int32>({ 4, 2 }));
		DropUnavailable(Sel, Roster);
		TestTrue(TEXT("もう一度でも変わらない"), Sel == TArray<int32>({ 4, 2 }));
		Roster.Members.Reset();
		DropUnavailable(Sel, Roster);
		TestEqual(TEXT("名簿が空なら、選びも空"), Sel.Num(), 0);
		DropUnavailable(Sel, Roster);
		TestEqual(TEXT("空の選びでも落ちない"), Sel.Num(), 0);
	}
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
		TestTrue(TEXT("2 回目かどうかは、下に来た人や敵を見ずに決まる"), IsSecondAllyClick(Memo, Sel, FVector2D(100, 100), 2.1));
		TestEqual(TEXT("動いて別の人が下に来ても、選んだ仲間のダブルクリックで輪が開く"), (int32)ResolveAllyClick(Memo, Sel, 8, FVector2D(100, 100), 2.1, false), (int32)EAllyClick::OpenRing);
		Memo = FAllyClickMemo();
		ResolveAllyClick(Memo, Sel, 7, FVector2D(100, 100), 3.0, true);
		TestFalse(TEXT("1 回目で選びから外した仲間では、2 回目にならない"), IsSecondAllyClick(Memo, {}, FVector2D(100, 100), 3.1));
		TestFalse(TEXT("地面や敵を押しただけでは、2 回目にならない"), IsSecondAllyClick(FAllyClickMemo(), Sel, FVector2D(100, 100), 3.1));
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
		TestEqual(TEXT("輪の項目は 6 つ"), RingItemCount, 6);
		TestEqual(TEXT("6 つ目は「守れ」"), FString(RingLabel(ERingItem::Guard)), FString(TEXT("守れ")));
		TestTrue(TEXT("「守れ」は守れの号令を出す"), OrderForItem(ERingItem::Guard) == TOptional<EEvsPartyOrder>(EEvsPartyOrder::Guard));
		TestFalse(TEXT("「ここへ行く」はすぐには号令を出さない"), OrderForItem(ERingItem::GoHere).IsSet());
		TestEqual(TEXT("「守れ」は指さない"), (int32)PointModeFor(ERingItem::Guard), (int32)EPointMode::None);
		TestEqual(TEXT("ふつうの号令は指さない"), (int32)PointModeFor(ERingItem::Attack), (int32)EPointMode::None);
		TestTrue(TEXT("行き先に地面は合う"), PointAccepts(EPointMode::GoHere, EPick::Ground));
		TestFalse(TEXT("行き先に敵は合わない"), PointAccepts(EPointMode::GoHere, EPick::Enemy));
		TestTrue(TEXT("攻める相手に敵は合う"), PointAccepts(EPointMode::AttackThis, EPick::Enemy));
		TestFalse(TEXT("攻める相手に仲間は合わない"), PointAccepts(EPointMode::AttackThis, EPick::Ally));
		TestFalse(TEXT("指していなければ何も合わない"), PointAccepts(EPointMode::None, EPick::Ground));
		TestFalse(TEXT("攻める相手を指すときは、敵を囲む仲間を拾わない"), PointCanPick(EPointMode::AttackThis, EEvsTeam::Ally));
		TestTrue(TEXT("攻める相手を指すときは、敵を拾う"), PointCanPick(EPointMode::AttackThis, EEvsTeam::Enemy));
		TestTrue(TEXT("指していないときは、仲間も拾う"), PointCanPick(EPointMode::None, EEvsTeam::Ally));
	}
	// 高さ 3m のカメラから、17m 先の仲間の胴（高さ 90cm）を指す。線は仲間を通り過ぎて、5m より後ろの地面に当たる。それでも拾う。
	{
		const FVector Eye(0.0, 0.0, 300.0), Body(1700.0, 0.0, PickBodyCm);
		const FVector Dir = (Body - Eye).GetSafeNormal();
		const FVector Ground = Eye + Dir * (300.0 / -Dir.Z);
		TestTrue(TEXT("地面に当たる所は、仲間の足元から 5m より後ろ"), Ground.X - Body.X > PickSearchCm);
		TestTrue(TEXT("線の手前の仲間は拾う"), IsBeforeHit(Eye, Dir, Ground, Body));
		TestFalse(TEXT("手前の壁に当たれば、その向こうの仲間は拾わない"), IsBeforeHit(Eye, Dir, Eye + Dir * 1000.0, Body));
		TestFalse(TEXT("カメラの後ろの人は拾わない"), IsBeforeHit(Eye, Dir, Ground, FVector(-500.0, 0.0, PickBodyCm)));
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPadCommandTest, "Evs.Game.Rules.PadCommand", EvsMouseTestFlags)
bool FEvsPadCommandTest::RunTest(const FString& Parameters)
{
	using namespace EvsPadCommand;
	// 右スティックの向きと輪の項目：画面の輪の並び（上から時計回り）と同じ向き。
	{
		TestEqual(TEXT("倒していなければ選ばない"), RingItemFromStick(FVector2D(0.2, 0.2)), (int32)INDEX_NONE);
		TestEqual(TEXT("上は 0 番（追従）"), RingItemFromStick(FVector2D(0.0, 1.0)), 0);
		const FVector2D Center(640, 360);
		for (int32 I = 0; I < EvsMouseInput::RingItemCount; ++I)
		{
			// 画面の項目の向き（画面は下が +Y）をスティックの向き（上が +Y）へ直すと、その項目を指す。
			const FVector2D ScreenDir = (EvsMouseInput::RingItemCenter(Center, I) - Center).GetSafeNormal();
			TestEqual(FString::Printf(TEXT("%d 番の項目の向きへ倒すと %d 番"), I, I), RingItemFromStick(FVector2D(ScreenDir.X, -ScreenDir.Y)), I);
		}
		TestEqual(TEXT("項目の間の少し右寄りは右の項目"), RingItemFromStick(FVector2D(FMath::Sin(FMath::DegreesToRadians(40.0)), FMath::Cos(FMath::DegreesToRadians(40.0)))), 1);
	}
	// 候補を左右へ順に。
	{
		const TArray<int32> Ordered = { 5, 3, 8 };
		TestEqual(TEXT("候補が無ければ右は先頭"), StepCandidate(Ordered, 0, 1), 5);
		TestEqual(TEXT("候補が無ければ左は最後"), StepCandidate(Ordered, 0, -1), 8);
		TestEqual(TEXT("右へ 1 つ"), StepCandidate(Ordered, 5, 1), 3);
		TestEqual(TEXT("最後の右は先頭へ回る"), StepCandidate(Ordered, 8, 1), 5);
		TestEqual(TEXT("先頭の左は最後へ回る"), StepCandidate(Ordered, 5, -1), 8);
		TestEqual(TEXT("写っている仲間がいなければ 0"), StepCandidate({}, 5, 1), 0);
	}
	// 残す・足す・外す。
	{
		TArray<int32> Kept;
		int32 Candidate = 3;
		TestTrue(TEXT("残していなければ、選びは候補だけ"), ComposeSelection(Kept, Candidate) == TArray<int32>({ 3 }));
		ToggleKeep(Kept, Candidate);
		TestTrue(TEXT("上で候補を残す"), Kept == TArray<int32>({ 3 }));
		TestEqual(TEXT("残しても候補はそのまま（次の左右でその隣へ）"), Candidate, 3);
		TestEqual(TEXT("残した人の隣へ進む"), StepCandidate({ 5, 3, 8 }, Candidate, 1), 8);
		Candidate = 8;
		TestTrue(TEXT("残した人に次の候補を足す"), ComposeSelection(Kept, Candidate) == TArray<int32>({ 3, 8 }));
		Candidate = 3;
		TestTrue(TEXT("残した人が候補でも重ねない"), ComposeSelection(Kept, Candidate) == TArray<int32>({ 3 }));
		ToggleKeep(Kept, Candidate);
		TestEqual(TEXT("残した人の上で、もう一度上を押すと外す"), Kept.Num(), 0);
		TestEqual(TEXT("外すと候補も空になり、選びから抜ける"), ComposeSelection(Kept, Candidate).Num(), 0);
		ToggleKeep(Kept, Candidate);
		TestEqual(TEXT("候補が無ければ上は何もしない"), Kept.Num(), 0);
	}
	// 印の動き：カメラの向きを基準に、主人公から決まった距離の内。
	{
		const FVector Hero(0, 0, 100);
		const FVector Ahead = MoveMarker(FVector(600, 0, 100), Hero, FVector2D(0.0, 1.0), 0.0, 0.5);
		TestTrue(TEXT("前へ倒すと、カメラの前（向き 0 度なら +X）へ 1 秒で MarkerSpeedCmPerSec 進む"), Ahead.Equals(FVector(600 + MarkerSpeedCmPerSec * 0.5, 0, 100), 0.01));
		const FVector Side = MoveMarker(FVector::ZeroVector, Hero, FVector2D(1.0, 0.0), 90.0, 1.0);
		TestTrue(TEXT("カメラが 90 度を向いていれば、右へ倒すと -X"), Side.Equals(FVector(-MarkerSpeedCmPerSec, 0, 0), 0.01));
		const FVector Far = MoveMarker(FVector(MarkerMaxCm - 10.0, 0, 100), Hero, FVector2D(0.0, 1.0), 0.0, 1.0);
		TestTrue(TEXT("主人公から MarkerMaxCm より遠くへは行かない"), FMath::IsNearlyEqual(FVector2D(Far.X, Far.Y).Size(), MarkerMaxCm, 0.01));
		const FVector Still = MoveMarker(FVector(300, 200, 50), Hero, FVector2D::ZeroVector, 30.0, 1.0);
		TestTrue(TEXT("倒していなければ動かない"), Still.Equals(FVector(300, 200, 50)));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsKeyCommandTest, "Evs.Game.Rules.KeyCommand", EvsMouseTestFlags)
bool FEvsKeyCommandTest::RunTest(const FString& Parameters)
{
	using namespace EvsKeyCommand;
	const int32 Last = EvsMouseInput::RingItemCount - 1;
	// 矢印キーで輪を回す：端で回り込む。何も指していなければ → は先頭、← は最後。
	TestEqual(TEXT("→ で次へ"), StepRingItem(0, 1), 1);
	TestEqual(TEXT("最後から → で先頭へ"), StepRingItem(Last, 1), 0);
	TestEqual(TEXT("先頭から ← で最後へ"), StepRingItem(0, -1), Last);
	TestEqual(TEXT("指していないときの →"), StepRingItem(INDEX_NONE, 1), 0);
	TestEqual(TEXT("指していないときの ←"), StepRingItem(INDEX_NONE, -1), Last);
	// 項目の数だけ進めると元へ戻る。
	int32 Item = 2;
	for (int32 I = 0; I < EvsMouseInput::RingItemCount; ++I)
	{
		Item = StepRingItem(Item, 1);
	}
	TestEqual(TEXT("一回りで元へ"), Item, 2);
	// 数字キーは輪の並びと同じ。
	TestEqual(TEXT("1 は追従"), RingItemForNumber(1), static_cast<int32>(EvsMouseInput::ERingItem::Follow));
	TestEqual(TEXT("3 は待機"), RingItemForNumber(3), static_cast<int32>(EvsMouseInput::ERingItem::Hold));
	TestEqual(TEXT("4 はここへ行く"), RingItemForNumber(4), static_cast<int32>(EvsMouseInput::ERingItem::GoHere));
	TestEqual(TEXT("5 はこの敵を攻める"), RingItemForNumber(5), static_cast<int32>(EvsMouseInput::ERingItem::AttackThis));
	TestEqual(TEXT("0 は何も選ばない"), RingItemForNumber(0), INDEX_NONE);
	TestEqual(TEXT("6 は何も選ばない（「守れ」に数字の近道は無い）"), RingItemForNumber(6), INDEX_NONE);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsInputRepeatTest, "Evs.Game.Rules.InputRepeat", EvsMouseTestFlags)
bool FEvsInputRepeatTest::RunTest(const FString& Parameters)
{
	using namespace EvsInputRepeat;
	// 押し続けると 0.4 秒後から 0.08 秒ごと（DEC-378）。
	FState State;
	auto Hold = [&State](double Seconds)	// 0.01 秒ずつ押し続け、動いた回数を返す
	{
		int32 Count = 0;
		for (int32 Tick = FMath::RoundToInt32(Seconds / 0.01); Tick > 0; --Tick)
		{
			Count += Step(State, true, 0.01);
		}
		return Count;
	};
	TestEqual(TEXT("0.39 秒までは 0 回"), Hold(0.39), 0);
	TestEqual(TEXT("0.4 秒で 1 回"), Hold(0.01), 1);
	TestEqual(TEXT("0.47 秒ではまだ"), Hold(0.07), 0);
	TestEqual(TEXT("0.48 秒でもう 1 回"), Hold(0.01), 1);
	TestEqual(TEXT("1 秒までに、合わせて 8 回"), Hold(0.52), 6);
	TestEqual(TEXT("離すと 0 回"), Step(State, false, 0.5), 0);
	TestEqual(TEXT("押し直すと、また 0.4 秒待つ"), Hold(0.39), 0);
	TestEqual(TEXT("押し直してから 0.4 秒で 1 回"), Hold(0.01), 1);
	// 画面が引っかかった間に 1 回たたいただけなら、くり返しにしない（遊びの試験で、画像を撮った直後の↓が 2 つ進んだ）。
	FState Heavy;
	TestEqual(TEXT("重いコマに当たっても、1 回たたいた分だけ"), Step(Heavy, true, 1.0) + Step(Heavy, true, 1.0) + Step(Heavy, false, 0.02), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPickWidthTest, "Evs.Game.Rules.PickWidth", EvsMouseTestFlags)
bool FEvsPickWidthTest::RunTest(const FString& Parameters)
{
	using namespace EvsMouseInput;
	// 人物を拾う幅は、横 1280 の画面で PickScreenPx。広い画面では横幅に比例して広がり、狭い画面でも小さくしない（U21）。
	TestEqual(TEXT("基準の横幅"), PickScreenPxFor(PickReferenceWidthPx), PickScreenPx);
	TestEqual(TEXT("横 4096 では 3.2 倍"), PickScreenPxFor(4096.0), PickScreenPx * 3.2);
	TestEqual(TEXT("横 3840（4K）では 3 倍"), PickScreenPxFor(3840.0), PickScreenPx * 3.0);
	TestEqual(TEXT("狭い画面でも小さくしない"), PickScreenPxFor(640.0), PickScreenPx);
	TestEqual(TEXT("大きさが分からない（0）ときも小さくしない"), PickScreenPxFor(0.0), PickScreenPx);
	return true;
}

#endif
