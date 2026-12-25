// 画面表示（HUD。仕様書 14.02）の受入の試験。利用者の決定（2026-12-06）：お知らせは 5 秒で消え、一度に 3 行まで、続けて来た同じお知らせは「×N」にまとめる。
// 場面で表示を絞る：会話中は体力と台詞だけ、戦闘中は近くの敵と仲間の体力を目立たせて操作の案内を隠す、探索中は全部。
// 確かめるのは、画面が出す内容を決める関数（EvsHud）の結果。画面での見え方（重なり・薄くなる様子）は手での確認。
#include "Misc/AutomationTest.h"
#include "EvsGameRules.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsHudAcceptance
{
	const EAutomationTestFlags HudFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	EvsHud::FNoticeIn HudNotice(const TCHAR* Text, double PostedAt)
	{
		EvsHud::FNoticeIn Notice;
		Notice.Text = Text;
		Notice.PostedAt = PostedAt;
		return Notice;
	}

	EvsHud::FMemberHealth HudMember(const TCHAR* Name, float Hp, float MaxHp)
	{
		EvsHud::FMemberHealth Member;
		Member.Name = Name;
		Member.Hp = Hp;
		Member.MaxHp = MaxHp;
		return Member;
	}
}

// 選んだ仲間が 1 人のときの札（DEC-292・369）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsHudAcceptanceSelectedCardTest, "Evs.Game.Hud.Acceptance.SelectedCard", EvsHudAcceptance::HudFlags)
bool FEvsHudAcceptanceSelectedCardTest::RunTest(const FString& Parameters)
{
	EvsHud::FSelectedMember Card;
	Card.Name = TEXT("ジノー");
	Card.Level = 1;
	Card.Role = TEXT("前衛");
	Card.OrderName = TEXT("ついて来い");
	TestEqual(TEXT("体力も MP も取れない人"), EvsHud::SelectedMemberLine(Card), FString(TEXT("選んだ仲間：ジノー  Lv 1  前衛  号令：ついて来い")));
	Card.bHasHp = true;
	Card.Hp = 50.2f;
	Card.MaxHp = 100.f;
	TestEqual(TEXT("MP の無い人には、MP を出さない"), EvsHud::SelectedMemberLine(Card), FString(TEXT("選んだ仲間：ジノー  Lv 1  前衛  体力 51 / 100  号令：ついて来い")));
	Card.StatusNames = TEXT("▼どく");
	Card.bHasMp = true;
	Card.Mp = 3.f;
	Card.MaxMp = 8.f;
	TestEqual(TEXT("状態があれば、体力と MP の後ろに出す"), EvsHud::SelectedMemberLine(Card), FString(TEXT("選んだ仲間：ジノー  Lv 1  前衛  体力 51 / 100  MP 3 / 8（▼どく）  号令：ついて来い")));
	return true;
}

// 19.11.02（DEC-348）：開発用の、選んだ 1 人の文。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsHudAcceptanceDebugPersonTest, "Evs.Game.Hud.Acceptance.DebugPersonText", EvsHudAcceptance::HudFlags)
bool FEvsHudAcceptanceDebugPersonTest::RunTest(const FString& Parameters)
{
	EvsHud::FDebugPerson Person;
	Person.PersonId = 3;
	Person.Name = TEXT("ジノー");
	Person.Hp = 12.f;
	Person.ActionName = TEXT("近い敵を攻撃する");
	TestEqual(TEXT("世界にいなければ、体力や行動を出さない"), EvsHud::DebugPersonText(Person), FString(TEXT("【開発用】3 ジノー\n世界にいない")));
	Person.bInWorld = true;
	Person.MaxHp = 100.f;
	TestEqual(TEXT("ブロックもプログラムも無いとき"), EvsHud::DebugPersonText(Person), FString(TEXT("【開発用】3 ジノー\n体力 12.0 / 100.0\n行動 近い敵を攻撃する\nブロック なし（プログラム なし）")));
	Person.BlockId = 0;
	Person.ProgramName = TEXT("fighter");
	TestTrue(TEXT("0 番のブロックも、番号として出す"), EvsHud::DebugPersonText(Person).Contains(TEXT("ブロック 0（プログラム fighter）")));
	return true;
}

// 14.02.03：お知らせの数・時間・まとめ方。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsHudAcceptanceNoticesTest, "Evs.Game.Hud.Acceptance.Notices", EvsHudAcceptance::HudFlags)
bool FEvsHudAcceptanceNoticesTest::RunTest(const FString& Parameters)
{
	using namespace EvsHudAcceptance;
	const double Now = 100.0;
	// 4 つの違うお知らせ（新しい順）：新しい 3 つだけ。
	TArray<EvsHud::FNoticeLine> Lines = EvsHud::VisibleNotices({ HudNotice(TEXT("d"), 99.0), HudNotice(TEXT("c"), 98.5), HudNotice(TEXT("b"), 98.0), HudNotice(TEXT("a"), 97.0) }, Now);
	TestTrue(TEXT("4 つあっても、新しい 3 つだけ（新しい順）"), Lines.Num() == 3 && Lines[0].Text == TEXT("d") && Lines[2].Text == TEXT("b"));
	// 5 秒より古いものは出さない。ちょうど 5 秒は出す。
	Lines = EvsHud::VisibleNotices({ HudNotice(TEXT("new"), 99.0), HudNotice(TEXT("five"), 95.0), HudNotice(TEXT("old"), 94.9) }, Now);
	TestTrue(TEXT("5 秒より古いものは出さない"), Lines.Num() == 2 && Lines[1].Text == TEXT("five"));
	TestEqual(TEXT("何も無ければ 0 行"), EvsHud::VisibleNotices({}, Now).Num(), 0);
	TestEqual(TEXT("全部古ければ 0 行"), EvsHud::VisibleNotices({ HudNotice(TEXT("old"), 90.0) }, Now).Num(), 0);
	// 続けて来た同じお知らせは「×N」にまとめる（多数の回復や負傷が一度に来ても行を埋めない）。
	Lines = EvsHud::VisibleNotices({ HudNotice(TEXT("がんやくを使った"), 99.9), HudNotice(TEXT("がんやくを使った"), 99.8), HudNotice(TEXT("がんやくを使った"), 99.7),
		HudNotice(TEXT("クエストが進んだ"), 99.6), HudNotice(TEXT("お金を拾った"), 99.5) }, Now);
	TestTrue(TEXT("同じ 3 つは 1 行「（×3）」にまとまり、ほかの 2 つも残る"), Lines.Num() == 3 && Lines[0].Text == TEXT("がんやくを使った（×3）")
		&& Lines[1].Text == TEXT("クエストが進んだ") && Lines[2].Text == TEXT("お金を拾った"));
	// 間に別のお知らせがあれば、同じ文でもまとめない（並びが分かる）。
	Lines = EvsHud::VisibleNotices({ HudNotice(TEXT("x"), 99.0), HudNotice(TEXT("y"), 98.9), HudNotice(TEXT("x"), 98.8) }, Now);
	TestTrue(TEXT("続いていない同じ文はまとめない"), Lines.Num() == 3 && Lines[0].Text == TEXT("x") && Lines[2].Text == TEXT("x"));
	// 消える前の 1 秒で薄くなる：4 秒までは濃く、4.5 秒で半分。
	Lines = EvsHud::VisibleNotices({ HudNotice(TEXT("fresh"), 96.5), HudNotice(TEXT("fading"), 95.5) }, Now);
	TestTrue(TEXT("3.5 秒前は濃い"), Lines.Num() == 2 && FMath::IsNearlyEqual(Lines[0].Alpha, 1.f));
	TestTrue(FString::Printf(TEXT("4.5 秒前は半分の濃さ（%.2f）"), Lines.Num() == 2 ? Lines[1].Alpha : -1.f), Lines.Num() == 2 && FMath::IsNearlyEqual(Lines[1].Alpha, 0.5f, 0.01f));
	return true;
}

// 14.09.03：味方 10・50・100 × 敵 20・100・200 の戦いで、お知らせが 3 行に収まり、続けて来た同じ文がまとまる。
// 大勢が一度に倒れた、いちばん重なる場合（全員のお知らせが 5 秒の内に来る）で確かめる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsHudAcceptanceBattleNoticesTest, "Evs.Game.Hud.Acceptance.BattleNotices", EvsHudAcceptance::HudFlags)
bool FEvsHudAcceptanceBattleNoticesTest::RunTest(const FString& Parameters)
{
	using namespace EvsHudAcceptance;
	const double Now = 100.0;
	constexpr int32 ShownFromLog = 20;	// 画面が新しい順に取り出す件数（SEvsHudWidget::GetNoticeLines）
	// 古い順に並べたお知らせを、画面と同じように新しい順の 20 件にして、行にする。
	auto Show = [Now](const TArray<FString>& OldestFirst)
	{
		TArray<EvsHud::FNoticeIn> NewestFirst;
		for (int32 Index = OldestFirst.Num() - 1; Index >= 0 && NewestFirst.Num() < ShownFromLog; --Index)
		{
			NewestFirst.Add(HudNotice(*OldestFirst[Index], Now - 1.0));
		}
		return EvsHud::VisibleNotices(NewestFirst, Now);
	};
	for (const int32 Allies : { 10, 50, 100 })
	{
		for (const int32 Enemies : { 20, 100, 200 })
		{
			const FString Which = FString::Printf(TEXT("味方 %d・敵 %d"), Allies, Enemies);
			const FString Loot(TEXT("どくけし を手に入れた"));
			TArray<FString> AlliesDown;
			for (int32 Index = 0; Index < Allies; ++Index)
			{
				AlliesDown.Add(FString::Printf(TEXT("傭兵%d が戦闘不能になった"), Index + 1));
			}
			// 味方が全員倒れた後に、敵の数だけ同じ品を拾う：品の 1 行にまとまる。
			TArray<FString> Log = AlliesDown;
			for (int32 Index = 0; Index < Enemies; ++Index)
			{
				Log.Add(Loot);
			}
			TArray<EvsHud::FNoticeLine> Lines = Show(Log);
			TestTrue(Which + TEXT("：同じ品は 1 行にまとまる"), Lines.Num() == 1 && Lines[0].Text == Loot + FString::Printf(TEXT("（×%d）"), ShownFromLog));
			// 逆の順：違う人の名前はまとまらないので、新しい 3 人だけ。
			Log.Reset();
			for (int32 Index = 0; Index < Enemies; ++Index)
			{
				Log.Add(Loot);
			}
			Log.Append(AlliesDown);
			Lines = Show(Log);
			TestTrue(Which + TEXT("：3 行に収まり、最後に倒れた人がいちばん新しい"), Lines.Num() == EvsHud::NoticeLines && Lines[0].Text == AlliesDown.Last());
			// 最後の 2 人の間に品を拾っても、3 行に収まり、品はまとまる。
			Log = AlliesDown;
			for (int32 Index = 0; Index < 3; ++Index)
			{
				Log.Insert(Loot, Log.Num() - 1);
			}
			Lines = Show(Log);
			TestTrue(Which + TEXT("：混ざっても 3 行で、同じ品はまとまる"), Lines.Num() == EvsHud::NoticeLines && Lines[0].Text == AlliesDown.Last()
				&& Lines[1].Text == Loot + TEXT("（×3）") && Lines[2].Text == AlliesDown[AlliesDown.Num() - 2]);
		}
	}
	return true;
}

// 14.02.01・14.02.02：場面の決め方と、場面ごとに出すもの。仲間の体力の行。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsHudAcceptanceScenesTest, "Evs.Game.Hud.Acceptance.Scenes", EvsHudAcceptance::HudFlags)
bool FEvsHudAcceptanceScenesTest::RunTest(const FString& Parameters)
{
	using namespace EvsHudAcceptance;
	TestTrue(TEXT("戦闘も会話も無ければ探索"), EvsHud::SceneFor(false, false) == EvsHud::EScene::Explore);
	TestTrue(TEXT("戦闘中は戦闘"), EvsHud::SceneFor(true, false) == EvsHud::EScene::Battle);
	TestTrue(TEXT("会話は戦闘より先"), EvsHud::SceneFor(true, true) == EvsHud::EScene::Talk);
	const EvsHud::FShow Explore = EvsHud::ShowFor(EvsHud::EScene::Explore);
	TestTrue(TEXT("探索中は全部出す（仲間の体力の行は出さない）"), Explore.bFullStatus && Explore.bQuests && Explore.bNotices && !Explore.bPartyHealth);
	const EvsHud::FShow Battle = EvsHud::ShowFor(EvsHud::EScene::Battle);
	TestTrue(TEXT("戦闘中は仲間の体力を出し"), Battle.bFullStatus && Battle.bPartyHealth && Battle.bNotices);
	const EvsHud::FShow Talk = EvsHud::ShowFor(EvsHud::EScene::Talk);
	TestTrue(TEXT("会話中は体力だけ（クエスト・お知らせを隠す）"), !Talk.bFullStatus && !Talk.bQuests && !Talk.bNotices);
	// 会話が終われば（探索へ戻れば）、隠したものは戻る。
	TestTrue(TEXT("会話の後は全部戻る"), EvsHud::ShowFor(EvsHud::SceneFor(false, false)).bNotices);

	// 仲間の体力の行：合計と、いちばん低い人の割合。戦闘不能の人も数える。
	TestEqual(TEXT("仲間がいなければ空"), EvsHud::PartyHealthLine({}), FString());
	TestEqual(TEXT("合計といちばん低い人"), EvsHud::PartyHealthLine({ HudMember(TEXT("ジノー"), 50.f, 200.f), HudMember(TEXT("ミナ"), 180.f, 200.f) }),
		FString(TEXT("仲間の体力 230 / 400（いちばん低い ジノー 25%）")));
	TestEqual(TEXT("戦闘不能の人は 0%"), EvsHud::PartyHealthLine({ HudMember(TEXT("ジノー"), 0.f, 200.f), HudMember(TEXT("ミナ"), 10.f, 100.f) }),
		FString(TEXT("仲間の体力 10 / 300（いちばん低い ジノー 0%）")));
	return true;
}

#endif
