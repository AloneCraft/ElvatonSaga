// イベントと会話（DEC-291）の決まりの試験（ワールドなし）：JSON を読む・誤りを行に出す・確かめる・命令を進める。
// 注意：まとめ読み込みで名前がぶつからないよう、補助の名前には Evt の頭を付ける。
#include "Misc/AutomationTest.h"
#include "EvsEvents.h"
#include "EvsGameSubsystems.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvtFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
	const TCHAR* EvtFile = TEXT("GameData/events/ev_t.event.json");

	bool EvtParse(const FString& Text, FEvsEventDef& Out, TArray<FEvsEventError>& Errors)
	{
		return EvsEvent::Parse(Text, EvtFile, Out, Errors);
	}

	const FEvsEventError* EvtFind(const TArray<FEvsEventError>& Errors, const TCHAR* Part)
	{
		return Errors.FindByPredicate([Part](const FEvsEventError& E) { return E.Message.Contains(Part); });
	}

	// 試しの印と依頼・報告を持つ、ゲームの代わり。
	struct FEvtGame
	{
		TSet<FName> Flags;
		TSet<FName> Reportable;
		TSet<FName> Offerable;
		TArray<FName> Opened;
		TArray<FName> Reported;

		EvsEvent::FContext Context()
		{
			EvsEvent::FContext C;
			C.HasFlag = [this](FName F) { return Flags.Contains(F); };
			C.SetFlag = [this](FName F) { Flags.Add(F); };
			C.ClearFlag = [this](FName F) { Flags.Remove(F); };
			C.CanReport = [this](FName Q) { return Reportable.Contains(Q); };
			C.CanOffer = [this](FName Q) { return Offerable.Contains(Q); };
			C.Report = [this](FName Q, FString& Out) { Reported.Add(Q); Reportable.Remove(Q); Out = TEXT("100 G"); return true; };
			C.Offer = [this](FName Q, FString& Out) { Opened.Add(Q); Out = TEXT("【依頼】") + Q.ToString(); return true; };
			return C;
		}
	};

	// 起きたことを 1 本の文に並べる（「台詞の本文 | …」）。最後まで送る。依頼は bAccept で答える。
	FString EvtPlay(const FEvsEventDef& Event, FEvtGame& Game, bool bAccept = true)
	{
		EvsEvent::FRunner Runner;
		FName Who;
		FString Text;
		TArray<FString> Shown;
		EvsEvent::FRunner::EStop Stop = Runner.Start(Event, Game.Context(), Who, Text);
		for (int32 Guard = 0; Guard < 50 && Stop != EvsEvent::FRunner::EStop::Finished; ++Guard)
		{
			Shown.Add(Text);
			Text.Reset();
			Stop = Stop == EvsEvent::FRunner::EStop::WaitOffer ? Runner.Decide(bAccept, Game.Context(), Who, Text) : Runner.Continue(Game.Context(), Who, Text);
		}
		return FString::Join(Shown, TEXT(" | "));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEventParseTest, "Evs.Game.Event.Parse", EvtFlags)
bool FEvsEventParseTest::RunTest(const FString& Parameters)
{
	FEvsEventDef Event;
	TArray<FEvsEventError> Errors;
	const FString Good = TEXT(
		"{\n"
		"  \"id\": \"ev_t\",\n"
		"  \"start\": { \"by\": [\"talk\", \"bump\"], \"who\": \"a\", \"once\": true },\n"
		"  \"do\": [\n"
		"    { \"flag\": \"story.x\" },\n"
		"    { \"if\": \"quest.q\", \"then\": [ { \"say\": \"l1\", \"text\": \"後\" } ],\n"
		"      \"else\": [ { \"say\": \"l2\", \"who\": \"b\", \"text\": \"前\" } ] },\n"
		"    { \"offer\": \"q\", \"accepted\": [ { \"say\": \"l3\", \"text\": \"頼んだ\" } ], \"declined\": [] }\n"
		"  ]\n"
		"}\n");
	TestTrue(TEXT("正しい形は誤りなく読める"), EvtParse(Good, Event, Errors) && Errors.Num() == 0);
	TestEqual(TEXT("ID"), Event.Id, FName(TEXT("ev_t")));
	TestTrue(TEXT("きっかけ・相手・一度だけ"), Event.By.Num() == 2 && Event.Who == TEXT("a") && Event.bOnce);
	TestEqual(TEXT("上の段の命令は 3 つ"), Event.Do.Num(), 3);
	if (Event.Do.Num() == 3)
	{
		TestTrue(TEXT("if の then と else を読む"), Event.Do[1].Kind == EEvsEventCommand::If && Event.Do[1].Then.Num() == 1 && Event.Do[1].Else.Num() == 1);
		TestEqual(TEXT("else の台詞の話す人"), Event.Do[1].Else.Num() == 1 ? Event.Do[1].Else[0].Who : NAME_None, FName(TEXT("b")));
		TestTrue(TEXT("依頼の受けた塊"), Event.Do[2].Kind == EEvsEventCommand::Offer && Event.Do[2].Then.Num() == 1 && Event.Do[2].Else.Num() == 0);
		TestEqual(TEXT("命令の行（flag は 5 行目）"), Event.Do[0].Line, 5);
		TestEqual(TEXT("入れ子の台詞の行（l2 は 7 行目）"), Event.Do[1].Else.Num() == 1 ? Event.Do[1].Else[0].Line : -1, 7);
		TestEqual(TEXT("依頼の受けた塊の台詞の行（l3 は 8 行目）"), Event.Do[2].Then.Num() == 1 ? Event.Do[2].Then[0].Line : -1, 8);
	}

	// JSON として読めない：その行を出す。
	Errors.Reset();
	TestFalse(TEXT("閉じ括弧の無い JSON は読めない"), EvtParse(TEXT("{\n  \"id\": \"ev_t\",\n  \"do\": [\n"), Event, Errors));
	TestTrue(TEXT("読めない誤りは 1 行目より後の行を指す"), Errors.Num() == 1 && Errors[0].Line >= 3 && Errors[0].Message.Contains(TEXT("JSON")));

	// 知らない項目・種類の無い命令・種類が二つ：その命令の行に出す。
	auto ErrorLine = [&](const FString& Text, const TCHAR* Part)
	{
		TArray<FEvsEventError> E;
		FEvsEventDef D;
		EvtParse(Text, D, E);
		const FEvsEventError* Found = EvtFind(E, Part);
		return Found ? Found->Line : -1;
	};
	const FString Head = TEXT("{\n  \"id\": \"ev_t\",\n  \"start\": { \"by\": [\"talk\"], \"who\": \"a\" },\n  \"do\": [\n");
	TestEqual(TEXT("知らない項目は、その命令の行（6 行目）"), ErrorLine(Head + TEXT("    { \"say\": \"l1\", \"text\": \"a\" },\n    { \"say\": \"l2\", \"txt\": \"b\" }\n  ]\n}\n"), TEXT("「txt」")), 6);
	TestEqual(TEXT("種類の無い命令"), ErrorLine(Head + TEXT("    { \"text\": \"a\" }\n  ]\n}\n"), TEXT("種類")), 5);
	TestEqual(TEXT("種類が二つの命令"), ErrorLine(Head + TEXT("    { \"say\": \"l1\", \"flag\": \"story.x\" }\n  ]\n}\n"), TEXT("2 つ以上")), 5);
	TestEqual(TEXT("文字列でない台詞の ID"), ErrorLine(Head + TEXT("    { \"say\": 3, \"text\": \"a\" }\n  ]\n}\n"), TEXT("文字列")), 5);
	TestEqual(TEXT("使えないきっかけ"), ErrorLine(TEXT("{\n  \"id\": \"ev_t\",\n  \"start\": { \"by\": [\"place\"], \"who\": \"a\" },\n  \"do\": []\n}\n"), TEXT("place")), 3);
	TestEqual(TEXT("ファイルの名前と違う id"), ErrorLine(TEXT("{\n  \"id\": \"ev_other\",\n  \"start\": { \"by\": [\"talk\"], \"who\": \"a\" },\n  \"do\": []\n}\n"), TEXT("ファイルの名前")), 2);
	// 台詞の本文の中の「"say":」は項目と取り違えない（位置がずれない）。
	TestEqual(TEXT("本文の中の項目名のような文字に引きずられない"),
		ErrorLine(Head + TEXT("    { \"say\": \"l1\", \"text\": \"\\\"say\\\": と言った\" },\n    { \"say\": \"l2\", \"txt\": \"b\" }\n  ]\n}\n"), TEXT("「txt」")), 6);
	// choose：場合の並びを読む。場合の行は when の行。else は最後に 1 つだけ。
	{
		FEvsEventDef Choose;
		TArray<FEvsEventError> E;
		const bool bRead = EvtParse(Head + TEXT(
			"    { \"choose\": [\n"
			"      { \"when\": \"quest.q\", \"do\": [ { \"say\": \"l1\", \"text\": \"後\" } ] },\n"
			"      { \"when\": \"story.x\", \"do\": [] },\n"
			"      { \"else\": [ { \"say\": \"l2\", \"text\": \"前\" } ] }\n"
			"    ] }\n  ]\n}\n"), Choose, E);
		TestTrue(TEXT("choose を誤りなく読める"), bRead && E.Num() == 0);
		const FEvsEventCommand* C = Choose.Do.Num() == 1 ? &Choose.Do[0] : nullptr;
		TestTrue(TEXT("場合が 2 つと else"), C && C->Kind == EEvsEventCommand::Choose && C->Cases.Num() == 2 && C->Else.Num() == 1);
		if (C && C->Cases.Num() == 2)
		{
			TestTrue(TEXT("場合は条件と塊を持つ"), C->Cases[0].bCase && C->Cases[0].Cond == TEXT("quest.q") && C->Cases[0].Then.Num() == 1 && C->Cases[1].Then.Num() == 0);
			TestEqual(TEXT("2 つ目の場合の行（7 行目）"), C->Cases[1].Line, 7);
		}
	}
	const FString CaseHead = Head + TEXT("    { \"choose\": [\n");
	const FString CaseTail = TEXT("    ] }\n  ]\n}\n");
	TestEqual(TEXT("else の後ろの場合"), ErrorLine(CaseHead + TEXT("      { \"else\": [] },\n      { \"when\": \"quest.q\", \"do\": [] }\n") + CaseTail, TEXT("最後に 1 つ")), 7);
	TestEqual(TEXT("do の無い場合"), ErrorLine(CaseHead + TEXT("      { \"when\": \"quest.q\" }\n") + CaseTail, TEXT("が要ります")), 6);
	TestEqual(TEXT("場合の知らない項目"), ErrorLine(CaseHead + TEXT("      { \"when\": \"quest.q\", \"then\": [] }\n") + CaseTail, TEXT("「then」")), 6);
	TestEqual(TEXT("場合の並びでない choose"), ErrorLine(Head + TEXT("    { \"choose\": \"quest.q\" }\n  ]\n}\n"), TEXT("場合の並び")), 5);

	FEvsEventError Shape;
	Shape.File = EvtFile;
	Shape.Line = 12;
	Shape.Column = 7;
	Shape.Message = TEXT("中身");
	TestEqual(TEXT("誤りの書き方は「ファイル(行,列): error: 中身」"), Shape.ToString(), FString(TEXT("GameData/events/ev_t.event.json(12,7): error: 中身")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEventValidateTest, "Evs.Game.Event.Validate", EvtFlags)
bool FEvsEventValidateTest::RunTest(const FString& Parameters)
{
	EvsEvent::FKnown Known;
	Known.Talkers = { TEXT("a"), TEXT("b") };
	Known.QuestGivers = { { TEXT("q"), TEXT("a") }, { TEXT("qb"), TEXT("b") }, { TEXT("qt"), TEXT("b") } };
	Known.QuestTargets = { { TEXT("qt"), TEXT("a") } };
	auto Load = [&](const FString& Do, const TCHAR* Id = TEXT("ev_t"), const TCHAR* Who = TEXT("a"))
	{
		FEvsEventDef D;
		TArray<FEvsEventError> E;
		const FString File = FString::Printf(TEXT("GameData/events/%s.event.json"), Id);
		EvsEvent::Parse(FString::Printf(TEXT("{ \"id\": \"%s\", \"start\": { \"by\": [\"talk\"], \"who\": \"%s\" }, \"do\": [ %s ] }"), Id, Who, *Do), File, D, E);
		TestEqual(*FString::Printf(TEXT("試しの JSON は読める：%s"), *Do), E.Num(), 0);
		return D;
	};
	auto Check = [&](const TArray<FEvsEventDef>& Events, const TCHAR* Expect, const TCHAR* What)
	{
		TArray<FEvsEventError> Errors;
		const bool bOk = EvsEvent::Validate(Events, Known, Errors);
		if (Expect)
		{
			TestFalse(What, bOk);
			TestNotNull(*FString::Printf(TEXT("%s（理由に「%s」）"), What, Expect), EvtFind(Errors, Expect));
		}
		else
		{
			TestTrue(What, bOk);
			for (const FEvsEventError& E : Errors)
			{
				AddInfo(E.ToString());
			}
		}
	};
	const FString Say = TEXT("{ \"say\": \"l1\", \"text\": \"やあ\" }");
	Check({ Load(Say) }, nullptr, TEXT("台詞が 1 つのイベントは通る"));
	Check({ Load(Say), Load(Say) }, TEXT("重なって"), TEXT("同じ ID のイベントが二つ"));
	Check({ Load(Say), Load(Say, TEXT("ev_u")) }, TEXT("二つあります"), TEXT("同じ人に話しかけのイベントが二つ"));
	Check({ Load(Say, TEXT("ev_t"), TEXT("nobody")) }, TEXT("話せる人はいません"), TEXT("いない相手"));
	Check({ Load(TEXT("{ \"flag\": \"story.x\" }")) }, TEXT("台詞"), TEXT("窓に出すものが無い"));
	Check({ Load(Say + TEXT(", { \"say\": \"l1\", \"text\": \"また\" }")) }, TEXT("重なっています"), TEXT("台詞の ID の重なり"));
	Check({ Load(TEXT("{ \"say\": \"l1\", \"text\": \"  \" }")) }, TEXT("空です"), TEXT("空白だけの本文"));
	Check({ Load(TEXT("{ \"say\": \"l1\", \"who\": \"zz\", \"text\": \"a\" }")) }, TEXT("話す人"), TEXT("いない話す人"));
	Check({ Load(Say + TEXT(", { \"if\": \"quest.q\" }")) }, TEXT("塊"), TEXT("塊の無い if"));
	Check({ Load(Say + TEXT(", { \"if\": \"quest.none\", \"then\": [] , \"else\": [ { \"flag\": \"story.y\" } ] }")) }, TEXT("立たない"), TEXT("無いクエストの印"));
	Check({ Load(Say + TEXT(", { \"if\": \"story.never\", \"then\": [ { \"flag\": \"story.y\" } ] }")) }, TEXT("立てるイベントがありません"), TEXT("誰も立てない物語の印"));
	Check({ Load(Say + TEXT(", { \"flag\": \"story.y\" }, { \"if\": \"story.y\", \"then\": [ { \"unflag\": \"story.y\" } ] }")) }, nullptr, TEXT("どこかで立てる物語の印なら通る"));
	Check({ Load(Say + TEXT(", { \"if\": \"weather.rain\", \"then\": [ { \"flag\": \"story.y\" } ] }")) }, TEXT("分かりません"), TEXT("知らない条件"));
	Check({ Load(Say + TEXT(", { \"flag\": \"quest.q\" }")) }, TEXT("story."), TEXT("クエストの印を命令で立てる"));
	Check({ Load(TEXT("{ \"offer\": \"q\" }")) }, nullptr, TEXT("依頼人の依頼は通る"));
	Check({ Load(Say + TEXT(", { \"choose\": [ { \"when\": \"quest.q\", \"do\": [] }, { \"else\": [] } ] }")) }, nullptr, TEXT("空の塊の場合も choose なら通る"));
	Check({ Load(Say + TEXT(", { \"choose\": [ { \"else\": [] } ] }")) }, TEXT("when の場合がありません"), TEXT("else だけの choose"));
	Check({ Load(Say + TEXT(", { \"choose\": [ { \"when\": \"weather.x\", \"do\": [] } ] }")) }, TEXT("分かりません"), TEXT("choose の場合の知らない条件"));
	Check({ Load(Say + TEXT(", { \"choose\": [ { \"when\": \"quest.q\", \"do\": [ { \"say\": \"l1\", \"text\": \"b\" } ] } ] }")) }, TEXT("重なっています"), TEXT("場合の中の台詞の ID も重ならない"));
	Check({ Load(TEXT("{ \"offer\": \"none\" }")) }, TEXT("ありません"), TEXT("無いクエストの依頼"));
	Check({ Load(TEXT("{ \"report\": \"qb\" }")) }, TEXT("依頼人"), TEXT("ほかの人のクエストの報告"));
	Check({ Load(Say + TEXT(", { \"if\": \"can_offer:qb\", \"then\": [ { \"say\": \"l2\", \"text\": \"a\" } ] }")) }, TEXT("依頼人"), TEXT("ほかの人のクエストを条件にする"));
	Check({ Load(Say + TEXT(", { \"if\": \"can_report:qt\", \"then\": [ { \"say\": \"l2\", \"text\": \"a\" } ] }")) }, nullptr, TEXT("話すクエストの相手は、果たしたかを条件にできる"));
	Check({ Load(Say + TEXT(", { \"if\": \"can_offer:qt\", \"then\": [ { \"say\": \"l2\", \"text\": \"a\" } ] }")) }, TEXT("依頼人"), TEXT("相手でも、依頼できるかは条件にできない"));
	Check({ Load(TEXT("{ \"report\": \"qt\" }")) }, TEXT("依頼人"), TEXT("相手でも、報告は受けられない"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEventRunnerTest, "Evs.Game.Event.Runner", EvtFlags)
bool FEvsEventRunnerTest::RunTest(const FString& Parameters)
{
	auto Load = [&](const FString& Do, bool bOnce = false)
	{
		FEvsEventDef D;
		TArray<FEvsEventError> E;
		EvsEvent::Parse(FString::Printf(TEXT("{ \"id\": \"ev_t\", \"start\": { \"by\": [\"talk\"], \"who\": \"a\", \"once\": %s }, \"do\": [ %s ] }"), bOnce ? TEXT("true") : TEXT("false"), *Do), EvtFile, D, E);
		TestEqual(TEXT("試しの JSON は読める"), E.Num(), 0);
		return D;
	};
	// 状況の台詞（DEC-185）を if で組む：上から順に見て、最初に当てはまる塊。印を立てた順に関わらず同じ。
	const FEvsEventDef Variants = Load(TEXT(
		"{ \"if\": \"story.b\", \"then\": [ { \"say\": \"l1\", \"text\": \"B の後\" } ], \"else\": ["
		"  { \"if\": \"quest.a\", \"then\": [ { \"say\": \"l2\", \"text\": \"A の後\" } ], \"else\": ["
		"    { \"say\": \"l3\", \"text\": \"ふだん1\" }, { \"say\": \"l4\", \"text\": \"ふだん2\" } ] } ] }"));
	FEvtGame None;
	TestEqual(TEXT("印がなければ、ふだんの台詞を順に"), EvtPlay(Variants, None), FString(TEXT("ふだん1 | ふだん2")));
	FEvtGame OnlyA;
	OnlyA.Flags = { TEXT("quest.a") };
	TestEqual(TEXT("A の印で A の後"), EvtPlay(Variants, OnlyA), FString(TEXT("A の後")));
	FEvtGame AB;
	AB.Flags.Add(TEXT("quest.a"));
	AB.Flags.Add(TEXT("story.b"));
	FEvtGame BA;
	BA.Flags.Add(TEXT("story.b"));
	BA.Flags.Add(TEXT("quest.a"));
	TestEqual(TEXT("両方なら上の条件（B の後）"), EvtPlay(Variants, AB), FString(TEXT("B の後")));
	TestEqual(TEXT("印を立てた順が逆でも同じ"), EvtPlay(Variants, BA), EvtPlay(Variants, AB));

	// choose（DEC-294）：同じ順の場合を平らに並べても、入れ子の if と同じ結果。
	const FEvsEventDef Flat = Load(TEXT(
		"{ \"choose\": ["
		"  { \"when\": \"story.b\", \"do\": [ { \"say\": \"l1\", \"text\": \"B の後\" } ] },"
		"  { \"when\": \"quest.a\", \"do\": [ { \"say\": \"l2\", \"text\": \"A の後\" } ] },"
		"  { \"else\": [ { \"say\": \"l3\", \"text\": \"ふだん1\" }, { \"say\": \"l4\", \"text\": \"ふだん2\" } ] } ] }"));
	for (FEvtGame* Game : { &None, &OnlyA, &AB, &BA })
	{
		FEvtGame Copy = *Game;
		FEvtGame Copy2 = *Game;
		TestEqual(TEXT("choose と入れ子の if は同じ台詞"), EvtPlay(Flat, Copy), EvtPlay(Variants, Copy2));
	}
	FEvtGame NoElse;
	TestEqual(TEXT("当てはまる場合も else も無ければ、何もせず続く"),
		EvtPlay(Load(TEXT("{ \"choose\": [ { \"when\": \"quest.a\", \"do\": [ { \"say\": \"l1\", \"text\": \"x\" } ] } ] }, { \"say\": \"l2\", \"text\": \"続き\" }")), NoElse),
		FString(TEXT("続き")));

	// 依頼人の順（DEC-183）：報告できれば報告、次に依頼、どれも無ければふだんの台詞。
	const FEvsEventDef Giver = Load(TEXT(
		"{ \"flag\": \"story.met\" },"
		"{ \"if\": \"can_report:q\", \"then\": [ { \"report\": \"q\" } ], \"else\": ["
		"  { \"if\": \"can_offer:q\", \"then\": [ { \"offer\": \"q\", \"accepted\": [ { \"say\": \"l1\", \"text\": \"頼んだ\" } ],"
		"    \"declined\": [ { \"say\": \"l2\", \"text\": \"また来て\" } ] } ],"
		"    \"else\": [ { \"say\": \"l3\", \"text\": \"ふだん\" } ] } ] }"));
	FEvtGame Offer;
	Offer.Offerable = { TEXT("q") };
	TestEqual(TEXT("依頼できれば依頼の文、受けると accepted の台詞"), EvtPlay(Giver, Offer, true), FString(TEXT("【依頼】q | 頼んだ")));
	TestTrue(TEXT("依頼の画面を 1 回開いた"), Offer.Opened.Num() == 1);
	TestTrue(TEXT("始めに物語の印が立つ"), Offer.Flags.Contains(TEXT("story.met")));
	FEvtGame Decline;
	Decline.Offerable = { TEXT("q") };
	TestEqual(TEXT("断ると declined の台詞"), EvtPlay(Giver, Decline, false), FString(TEXT("【依頼】q | また来て")));
	FEvtGame Report;
	Report.Reportable = { TEXT("q") };
	Report.Offerable = { TEXT("q") };
	TestEqual(TEXT("報告できれば、依頼より先に報告（お礼と報酬）"), EvtPlay(Giver, Report), FString(TEXT("【仮】ありがとう。お礼です。（100 G）")));
	TestTrue(TEXT("報告した"), Report.Reported.Num() == 1 && Report.Opened.Num() == 0);
	FEvtGame Plain;
	TestEqual(TEXT("どれも無ければ、ふだんの台詞"), EvtPlay(Giver, Plain), FString(TEXT("ふだん")));

	// 依頼の画面を開けなければ（もう受けたなど）、依頼を飛ばして続ける。
	FEvtGame Closed;
	Closed.Offerable = { TEXT("q") };
	FEvsEventDef Skip = Load(TEXT("{ \"offer\": \"q\" }, { \"say\": \"l1\", \"text\": \"続き\" }"));
	EvsEvent::FRunner Runner;
	EvsEvent::FContext NoOffer = Closed.Context();
	NoOffer.Offer = [](FName, FString&) { return false; };
	FName Who;
	FString Text;
	TestTrue(TEXT("開けない依頼は飛ばす"), Runner.Start(Skip, NoOffer, Who, Text) == EvsEvent::FRunner::EStop::Line && Text == TEXT("続き"));
	TestEqual(TEXT("話す人を省けばイベントの相手"), Who, FName(TEXT("a")));
	TestTrue(TEXT("最後まで送ると終わる"), Runner.Continue(NoOffer, Who, Text) == EvsEvent::FRunner::EStop::Finished && !Runner.IsRunning());

	// 依頼の返事を待っている間は、送っても進まない。
	FEvtGame Wait;
	Wait.Offerable = { TEXT("q") };
	EvsEvent::FContext WaitContext = Wait.Context();
	TestTrue(TEXT("依頼で止まる"), Runner.Start(Giver, WaitContext, Who, Text) == EvsEvent::FRunner::EStop::WaitOffer && Runner.GetWaitingOffer() == TEXT("q"));
	TestTrue(TEXT("返事の前に送っても進まない"), Runner.Continue(WaitContext, Who, Text) == EvsEvent::FRunner::EStop::WaitOffer);
	Runner.Stop();
	TestFalse(TEXT("止めると動いていない"), Runner.IsRunning());

	// 一度だけのイベント：始めると「event.<ID>」の印が立つ（二度目を始めないのはゲームの側）。
	FEvtGame Once;
	EvtPlay(Load(TEXT("{ \"say\": \"l1\", \"text\": \"一度\" }"), true), Once);
	TestTrue(TEXT("一度だけのイベントは済んだ印を立てる"), Once.Flags.Contains(EvsEvent::OnceFlag(TEXT("ev_t"))));
	// 印を消す。
	FEvtGame Unflag;
	Unflag.Flags = { TEXT("story.y") };
	EvtPlay(Load(TEXT("{ \"unflag\": \"story.y\" }, { \"say\": \"l1\", \"text\": \"消した\" }")), Unflag);
	TestFalse(TEXT("unflag で印が消える"), Unflag.Flags.Contains(TEXT("story.y")));
	return true;
}

// 品を渡す命令（additem）と、持てるかの条件（room:）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEventAddItemTest, "Evs.Game.Event.AddItem", EvtFlags)
bool FEvsEventAddItemTest::RunTest(const FString& Parameters)
{
	auto Load = [this](const TCHAR* Item)
	{
		FEvsEventDef Event;
		TArray<FEvsEventError> Errors;
		EvsEvent::Parse(FString::Printf(TEXT("{ \"id\": \"ev_i\", \"start\": { \"by\": [\"talk\"], \"who\": \"a\" }, \"do\": [ { \"if\": \"room:%s\", \"then\": [ { \"additem\": \"%s\" }, { \"say\": \"l1\", \"text\": \"渡した\" } ], \"else\": [ { \"say\": \"l2\", \"text\": \"持てない\" } ] } ] }"), Item, Item),
			TEXT("ev_i.event.json"), Event, Errors);
		TestEqual(TEXT("読める"), Errors.Num(), 0);
		return Event;
	};
	const FEvsEventDef Good = Load(TEXT("herb"));
	EvsEvent::FKnown Known;
	Known.Talkers = { TEXT("a") };
	Known.Items = { TEXT("herb") };
	TArray<FEvsEventError> Errors;
	TestTrue(TEXT("ある品なら通る"), EvsEvent::Validate({ Good }, Known, Errors));
	TestFalse(TEXT("無い品は、命令も条件も誤り"), EvsEvent::Validate({ Load(TEXT("no_such")) }, Known, Errors));
	TestEqual(TEXT("誤りは 2 つ"), Errors.Num(), 2);
	for (const bool bRoom : { true, false })
	{
		TArray<FName> Added;
		EvsEvent::FContext Context;
		Context.HasRoom = [bRoom](FName) { return bRoom; };
		Context.AddItem = [&Added](FName Item) { Added.Add(Item); };
		EvsEvent::FRunner Runner;
		FName Who;
		FString Text;
		Runner.Start(Good, Context, Who, Text);
		TestTrue(TEXT("持てるときだけ、品を 1 度渡す"), bRoom ? Added.Num() == 1 && Added[0] == FName(TEXT("herb")) && Text == TEXT("渡した") : Added.Num() == 0 && Text == TEXT("持てない"));
	}
	FEvsEventDef Again;
	Errors.Reset();
	const FString Json = EvsEvent::ToJson(Good);
	TestTrue(TEXT("書き出して読み直しても同じ文"), EvsEvent::Parse(Json, TEXT("ev_i.event.json"), Again, Errors) && EvsEvent::ToJson(Again) == Json);

	// 持っているかの条件（item:<品>。DEC-443）。
	auto LoadHave = [this](const TCHAR* Item)
	{
		FEvsEventDef Event;
		TArray<FEvsEventError> ParseErrors;
		EvsEvent::Parse(FString::Printf(TEXT("{ \"id\": \"ev_i\", \"start\": { \"by\": [\"talk\"], \"who\": \"a\" }, \"do\": [ { \"if\": \"item:%s\", \"then\": [ { \"say\": \"l1\", \"text\": \"持っている\" } ], \"else\": [ { \"say\": \"l2\", \"text\": \"持っていない\" } ] } ] }"), Item),
			TEXT("ev_i.event.json"), Event, ParseErrors);
		TestEqual(TEXT("item: の条件を読める"), ParseErrors.Num(), 0);
		return Event;
	};
	Errors.Reset();
	TestTrue(TEXT("item: の品があれば通る"), EvsEvent::Validate({ LoadHave(TEXT("herb")) }, Known, Errors));
	TestFalse(TEXT("item: の品が無ければ誤り"), EvsEvent::Validate({ LoadHave(TEXT("no_such")) }, Known, Errors));
	for (const bool bHave : { true, false })
	{
		EvsEvent::FContext Context;
		Context.HasItem = [bHave](FName Item) { return bHave && Item == FName(TEXT("herb")); };
		EvsEvent::FRunner Runner;
		FName Who;
		FString Text;
		Runner.Start(LoadHave(TEXT("herb")), Context, Who, Text);
		TestEqual(TEXT("持っているかで台詞が分かれる"), Text, FString(bHave ? TEXT("持っている") : TEXT("持っていない")));
	}
	return true;
}

// 人に品を渡す命令（removeitem。DEC-459）と、ドルフの神官（本物の台本）：ふねのしんじゅを受け取り、せいなるふねをくれる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEventShinjuExchangeTest, "Evs.Game.Event.ShinjuExchange", EvtFlags)
bool FEvsEventShinjuExchangeTest::RunTest(const FString& Parameters)
{
	const FString Label = TEXT("GameData/events/ev_dolf_priest.event.json");
	const FString File = UEvsMasterDataSubsystem::GetGameDataDirectory() / TEXT("events") / TEXT("ev_dolf_priest.event.json");
	FString Text;
	FEvsEventDef Event;
	TArray<FEvsEventError> Errors;
	if (!TestTrue(TEXT("神官の台本を読める"), FFileHelper::LoadFileToString(Text, *File) && EvsEvent::Parse(Text, Label, Event, Errors) && Errors.Num() == 0))
	{
		return false;
	}
	const FName Pearl(TEXT("key_fune_no_shinju"));
	const FName Ship(TEXT("key_seinaru_fune"));
	EvsEvent::FKnown Known;
	Known.Talkers = { TEXT("dolf_priest") };
	Known.Items = { Pearl, Ship };
	TestTrue(TEXT("品があれば検査を通る"), EvsEvent::Validate({ Event }, Known, Errors) && Errors.Num() == 0);
	Known.Items = { Ship };
	TestFalse(TEXT("取り上げる品が無ければ誤り"), EvsEvent::Validate({ Event }, Known, Errors));
	TestNotNull(TEXT("命令の誤りとして、取り上げる品を示す"), EvtFind(Errors, TEXT("取り上げる品「key_fune_no_shinju」")));

	// 台詞の本文を並べ、持ち物の変わり方を記す。
	TSet<FName> Bag;
	int32 LinesBefore = -1;	// 品が動いたときまでに出ていた台詞の数
	auto Play = [&]()
	{
		EvsEvent::FContext Context;
		TArray<FString> Shown;
		Context.HasItem = [&Bag](FName Item) { return Bag.Contains(Item); };
		Context.AddItem = [&](FName Item) { Bag.Add(Item); LinesBefore = Shown.Num(); };
		Context.RemoveItem = [&Bag](FName Item) { Bag.Remove(Item); };
		EvsEvent::FRunner Runner;
		FName Who;
		FString Line;
		EvsEvent::FRunner::EStop Stop = Runner.Start(Event, Context, Who, Line);
		for (int32 Guard = 0; Guard < 20 && Stop != EvsEvent::FRunner::EStop::Finished; ++Guard)
		{
			Shown.Add(Line);
			Line.Reset();
			Stop = Runner.Continue(Context, Who, Line);
		}
		return FString::Join(Shown, TEXT(" | "));
	};
	TestTrue(TEXT("何も持っていなければ、珠を待っていると言うだけ"), Play().Contains(TEXT("珠をもつ者を待っている")) && Bag.Num() == 0);
	Bag = { Pearl };
	TestTrue(TEXT("しんじゅを渡すと、船を授ける"), Play().Contains(TEXT("せいなるふねを　受け取った")));
	TestTrue(TEXT("しんじゅは消え、船が 1 つ増える"), Bag.Num() == 1 && Bag.Contains(Ship));
	TestEqual(TEXT("品が動くのは、台詞を最後まで読んでから"), LinesBefore, 3);
	const FString Again = Play();
	TestTrue(TEXT("船を持っていれば、使い方を言うだけ"), Again.Contains(TEXT("桟橋で使うといい")) && !Again.Contains(TEXT("授けよう")) && Bag.Num() == 1 && Bag.Contains(Ship));

	FEvsEventDef Reread;
	const FString Json = EvsEvent::ToJson(Event);
	TestTrue(TEXT("書き出して読み直しても同じ文"), EvsEvent::Parse(Json, Label, Reread, Errors) && EvsEvent::ToJson(Reread) == Json && Json.Contains(TEXT("\"removeitem\": \"key_fune_no_shinju\"")));
	return true;
}

// 仲間の命令（join・away・return。DEC-461）と、ルーナ・ゼナの本物の台本。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEventPartyCommandsTest, "Evs.Game.Event.PartyCommands", EvtFlags)
bool FEvsEventPartyCommandsTest::RunTest(const FString& Parameters)
{
	const FString Good = TEXT("{\n  \"id\": \"ev_t\",\n  \"start\": {\n    \"by\": [\"talk\"],\n    \"who\": \"a\"\n  },\n  \"do\": [\n"
		"    { \"say\": \"l1\", \"text\": \"行こう。\" },\n    { \"join\": \"10\" },\n    { \"away\": \"3\" },\n    { \"return\": \"4\" }\n  ]\n}\n");
	EvsEvent::FKnown Known;
	Known.Talkers = { TEXT("a"), TEXT("luna"), TEXT("zena") };
	Known.Items = { TEXT("key_suishou_dama") };
	Known.People = { 3, 4, 10, 11 };
	TArray<FEvsEventError> Errors;
	FEvsEventDef Event;
	const bool bGood = EvtParse(Good, Event, Errors) && EvsEvent::Validate({ Event }, Known, Errors) && Errors.Num() == 0;
	TestTrue(FString::Printf(TEXT("3 つの命令を読めて、検査を通る（%s）"), Errors.Num() > 0 ? *Errors[0].ToString() : TEXT("")), bGood);
	TestEqual(TEXT("書き出しても同じ文"), EvsEvent::ToJson(Event), Good);

	// 台詞の本文と、仲間の動きを、起きた順に並べる。
	TSet<FName> Bag;
	auto Play = [&Bag](const FEvsEventDef& Def)
	{
		TArray<FString> Log;
		EvsEvent::FContext Context;
		Context.HasItem = [&Bag](FName Item) { return Bag.Contains(Item); };
		Context.AddItem = [&Bag](FName Item) { Bag.Add(Item); };
		Context.RemoveItem = [&Bag](FName Item) { Bag.Remove(Item); };
		Context.Join = [&Log](int32 Id) { Log.Add(FString::Printf(TEXT("join %d"), Id)); };
		Context.Away = [&Log](int32 Id) { Log.Add(FString::Printf(TEXT("away %d"), Id)); };
		Context.Return = [&Log](int32 Id) { Log.Add(FString::Printf(TEXT("return %d"), Id)); };
		EvsEvent::FRunner Runner;
		FName Who;
		FString Line;
		EvsEvent::FRunner::EStop Stop = Runner.Start(Def, Context, Who, Line);
		for (int32 Guard = 0; Guard < 20 && Stop != EvsEvent::FRunner::EStop::Finished; ++Guard)
		{
			Log.Add(Line);
			Line.Reset();
			Stop = Runner.Continue(Context, Who, Line);
		}
		return Log;
	};
	TestEqual(TEXT("人物 ID つきで、書いた順に呼ぶ"), FString::Join(Play(Event), TEXT(" | ")), FString(TEXT("行こう。 | join 10 | away 3 | return 4")));

	// 数字でない値・知らない人・主人公は、その行の誤り。
	for (const TCHAR* Bad : { TEXT("luna"), TEXT("99"), TEXT("1"), TEXT("010") })
	{
		FEvsEventDef Broken;
		TArray<FEvsEventError> Found;
		const FString Text = Good.Replace(TEXT("\"join\": \"10\""), *FString::Printf(TEXT("\"join\": \"%s\""), Bad));
		TestTrue(FString::Printf(TEXT("join の「%s」は誤り"), Bad), EvtParse(Text, Broken, Found) && !EvsEvent::Validate({ Broken }, Known, Found) && EvtFind(Found, TEXT("仲間の人物 ID")));
	}

	// 本物の台本：加わるのは、台詞を全部読んだ後（先に加わると、話の途中でその場の人が消える）。
	auto Load = [&](const TCHAR* Name, FEvsEventDef& Out)
	{
		const FString Label = FString(TEXT("GameData/events/")) + Name;
		FString Text;
		TArray<FEvsEventError> Found;
		return FFileHelper::LoadFileToString(Text, *(UEvsMasterDataSubsystem::GetGameDataDirectory() / TEXT("events") / Name)) && EvsEvent::Parse(Text, Label, Out, Found)
			&& EvsEvent::Validate({ Out }, Known, Found) && Found.Num() == 0 && EvsEvent::ToJson(Out) == Text.Replace(TEXT("\r\n"), TEXT("\n"));
	};
	FEvsEventDef Luna, Zena;
	if (!TestTrue(TEXT("ルーナの台本を読める（書き出しても同じ文）"), Load(TEXT("ev_luna.event.json"), Luna)) || !TestTrue(TEXT("ゼナの台本を読める（書き出しても同じ文）"), Load(TEXT("ev_zena.event.json"), Zena)))
	{
		return false;
	}
	auto JoinsLast = [](const TArray<FString>& Log, const TCHAR* Join)
	{
		return Log.Num() > 1 && Log.Last() == Join && Log.FilterByPredicate([](const FString& L) { return L.StartsWith(TEXT("join")); }).Num() == 1;
	};
	TestTrue(TEXT("ルーナは、台詞の最後に加わる"), JoinsLast(Play(Luna), TEXT("join 10")));
	const TArray<FString> Empty = Play(Zena);
	TestTrue(TEXT("すいしょうだまが無ければ、ゼナは加わらず、玉のある所を教える"), Empty.Num() > 1 && Empty.Last().Contains(TEXT("すいしょうだま")) && Empty.Last().Contains(TEXT("エルダの塔")));
	Bag = { FName(TEXT("key_suishou_dama")) };
	TestTrue(TEXT("すいしょうだまがあれば、ゼナは台詞の最後に加わる"), JoinsLast(Play(Zena), TEXT("join 11")));
	TestTrue(TEXT("すいしょうだまは取り上げない"), Bag.Num() == 1);
	return true;
}

// 保存の形（編集画面の保存）：読んで書き直しても変わらない。手で書いた形も、一度保存すれば決まった形にそろう。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEventToJsonTest, "Evs.Game.Event.ToJson", EvtFlags)
bool FEvsEventToJsonTest::RunTest(const FString& Parameters)
{
	// GameData のイベントは決まった形で書いてある：読んで書くと 1 字も変わらない。
	TArray<FString> Files;
	const FString Dir = UEvsMasterDataSubsystem::GetGameDataDirectory() / TEXT("events");
	IFileManager::Get().FindFiles(Files, *(Dir / TEXT("*.event.json")), true, false);
	TestTrue(TEXT("GameData にイベントがある"), Files.Num() > 0);
	for (const FString& Name : Files)
	{
		FString Text;
		FFileHelper::LoadFileToString(Text, *(Dir / Name));
		Text.ReplaceInline(TEXT("\r\n"), TEXT("\n"));
		FEvsEventDef Event;
		TArray<FEvsEventError> Errors;
		EvsEvent::Parse(Text, TEXT("GameData/events/") + Name, Event, Errors);
		TestEqual(*FString::Printf(TEXT("%s を読める"), *Name), Errors.Num(), 0);
		TestEqual(*FString::Printf(TEXT("%s は読んで書いても同じ文"), *Name), EvsEvent::ToJson(Event), Text);
	}

	// 本文に " と \ と改行があっても、書いて読むと同じ中身。全部の種類と塊を通す。
	FEvsEventDef Event;
	TArray<FEvsEventError> Errors;
	const FString Hand = TEXT(
		"{\"id\":\"ev_t\",\"start\":{\"who\":\"a\",\"by\":[\"bump\"],\"once\":true},\"do\":["
		"{\"say\":\"l1\",\"who\":\"b\",\"text\":\"「\\\"引用\\\"」と\\\\と\\n改行\"},"
		"{\"if\":\"story.x\",\"else\":[{\"unflag\":\"story.x\"}],\"then\":[]},"
		"{\"offer\":\"q\",\"text\":\"頼む\",\"declined\":[{\"flag\":\"story.x\"}]},"
		"{\"report\":\"q\"},"
		"{\"choose\":[{\"when\":\"quest.q\",\"do\":[]},{\"else\":[{\"say\":\"l2\",\"text\":\"他\"}]}]}"
		"]}");
	TestTrue(TEXT("手で書いた 1 行の JSON を読める"), EvsEvent::Parse(Hand, EvtFile, Event, Errors) && Errors.Num() == 0);
	const FString Saved = EvsEvent::ToJson(Event);
	FEvsEventDef Again;
	TestTrue(TEXT("書いた文を読み直せる"), EvsEvent::Parse(Saved, EvtFile, Again, Errors) && Errors.Num() == 0);
	TestEqual(TEXT("読み直して書いても同じ文"), EvsEvent::ToJson(Again), Saved);
	TestTrue(TEXT("始まりの項目が残る"), Again.bOnce && Again.Who == TEXT("a") && Again.By.Num() == 1 && Again.By[0] == TEXT("bump"));
	TestEqual(TEXT("本文の \" と \\ と改行が残る"), Again.Do.Num() > 0 ? Again.Do[0].Text : FString(), FString(TEXT("「\"引用\"」と\\と\n改行")));
	TestTrue(TEXT("塊と項目が残る"), Again.Do.Num() == 5 && Again.Do[1].Else.Num() == 1 && Again.Do[2].Text == TEXT("頼む") && Again.Do[2].Else.Num() == 1
		&& Again.Do[4].Cases.Num() == 1 && Again.Do[4].Else.Num() == 1);
	TestTrue(TEXT("項目は決まった並び（種類・話す人・本文）"), Saved.Contains(TEXT("{ \"say\": \"l1\", \"who\": \"b\", \"text\":")));
	TestFalse(TEXT("中身の無い塊は書かない（offer の accepted）"), Saved.Contains(TEXT("accepted")));
	return true;
}

#endif
