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
		TMap<FName, int32> Items;
		TArray<int32> Gold;		// 渡したお金（命令ごと）
		TArray<FString> People;	// 「加」「離」「戻」と人物 ID

		EvsEvent::FContext Context()
		{
			EvsEvent::FContext C;
			C.HasFlag = [this](FName F) { return Flags.Contains(F); };
			C.SetFlag = [this](FName F) { Flags.Add(F); };
			C.ClearFlag = [this](FName F) { Flags.Remove(F); };
			C.CanReport = [this](FName Q) { return Reportable.Contains(Q); };
			C.CanOffer = [this](FName Q) { return Offerable.Contains(Q); };
			C.Report = [this](FName Q, FString& Out) { Reported.Add(Q); Reportable.Remove(Q); Out = TEXT("100 G"); return true; };
			C.HasItem = [this](FName I) { return Items.FindRef(I) > 0; };
			C.AddItem = [this](FName I, int32 N) { Items.FindOrAdd(I) += N; };
			C.RemoveItem = [this](FName I, int32 N) { Items.FindOrAdd(I) -= N; };
			C.AddGold = [this](int32 N) { Gold.Add(N); };
			C.Join = [this](int32 P) { People.Add(FString::Printf(TEXT("加%d"), P)); };
			C.Away = [this](int32 P) { People.Add(FString::Printf(TEXT("離%d"), P)); };
			C.Return = [this](int32 P) { People.Add(FString::Printf(TEXT("戻%d"), P)); };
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

// 映像の命令（DEC-374(8)）：読む・書く・確かめる・待つ・飛ばす。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEventCinematicRunnerTest, "Evs.Game.EventCinematic.Runner", EvtFlags)
bool FEvsEventCinematicRunnerTest::RunTest(const FString& Parameters)
{
	using EStop = EvsEvent::FRunner::EStop;
	const FString Source = TEXT("{ \"id\": \"ev_t\", \"start\": { \"by\": [\"talk\"], \"who\": \"a\" }, \"do\": [ { \"playCinematic\": \"LS_A\" }, { \"say\": \"l1\", \"text\": \"l1\" }, { \"flag\": \"story.x\" } ] }");
	FEvsEventDef Event;
	TArray<FEvsEventError> Errors;
	if (!TestTrue(TEXT("読める"), EvtParse(Source, Event, Errors) && Event.Do.Num() == 3 && Event.Do[0].Kind == EEvsEventCommand::PlayCinematic && Event.Do[0].Name == TEXT("LS_A")))
	{
		return false;
	}
	FEvsEventDef Again;
	const FString Json = EvsEvent::ToJson(Event);
	TestTrue(TEXT("書いて読み直しても同じ"), EvtParse(Json, Again, Errors) && EvsEvent::ToJson(Again) == Json && Json.Contains(TEXT("\"playCinematic\": \"LS_A\"")));
	EvsEvent::FKnown Known;
	Known.Talkers = { TEXT("a") };
	TestTrue(TEXT("確かめに通る"), EvsEvent::Validate({ Event }, Known, Errors));
	FEvsEventDef Empty = Event;
	Empty.Do[0].Name = NAME_None;
	TestTrue(TEXT("名前が空なら誤り"), !EvsEvent::Validate({ Empty }, Known, Errors) && EvtFind(Errors, TEXT("映像の名前")) != nullptr);
	TestTrue(TEXT("映像を使う台本は飛ばせる"), EvsEvent::UsesCamera(Event));

	FName Who;
	FString Text;
	for (const bool bHasAsset : { true, false })
	{
		FEvtGame Game;
		TArray<FName> Played;
		EvsEvent::FContext C = Game.Context();
		C.PlayCinematic = [&Played, bHasAsset](const FEvsEventCommand& Movie) { Played.Add(Movie.Name); return bHasAsset; };
		EvsEvent::FRunner Runner;
		Text.Reset();
		const EStop First = Runner.Start(Event, C, Who, Text);
		TestEqual(TEXT("映像を 1 回始める"), Played.Num(), 1);
		if (!bHasAsset)
		{
			TestTrue(TEXT("資産が無ければ、止まらずに次の台詞へ進む"), First == EStop::Line && Text == TEXT("l1"));
			continue;
		}
		TestTrue(TEXT("映像を待つ"), First == EStop::WaitCinematic && Text.IsEmpty());
		TestTrue(TEXT("待つ間は、送っても進まない"), Runner.Continue(C, Who, Text) == EStop::WaitCinematic && Text.IsEmpty());
		TestTrue(TEXT("終わると次の台詞"), Runner.FinishCinematic(C, Who, Text) == EStop::Line && Text == TEXT("l1"));
		Text.Reset();
		Runner.FinishCinematic(C, Who, Text);
		TestTrue(TEXT("終わりの合図が二度来ても進まない"), Text.IsEmpty() && !Game.Flags.Contains(TEXT("story.x")));
		// 映像の途中で飛ばす。
		Runner.Start(Event, C, Who, Text);
		Text.Reset();
		TestTrue(TEXT("映像の途中で飛ばすと最後まで進む"), Runner.Skip(C, Who, Text) == EStop::Finished && Text.IsEmpty() && Game.Flags.Contains(TEXT("story.x")));
		TestTrue(TEXT("飛ばした後の終わりの合図は何もしない"), Runner.FinishCinematic(C, Who, Text) == EStop::Finished && Text.IsEmpty());
	}
	return true;
}

// 映像の役の当てはめと途中の台詞（DEC-291(7)。手引き 43）：読み書き・書き方の誤り・シーケンスとの食い違い・途中から流す。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEventCinematicLinesTest, "Evs.Game.EventCinematic.Lines", EvtFlags)
bool FEvsEventCinematicLinesTest::RunTest(const FString& Parameters)
{
	using EStop = EvsEvent::FRunner::EStop;
	// 映像の命令に続く項目だけを変えて、台本の文を作る。
	auto Source = [](const TCHAR* Rest)
	{
		return FString::Printf(TEXT("{ \"id\": \"ev_t\", \"start\": { \"by\": [\"talk\"], \"who\": \"a\" }, \"do\": [ { \"playCinematic\": \"LS_A\"%s }, { \"say\": \"z\", \"text\": \"あと\" } ] }"), Rest);
	};
	const TCHAR* Good = TEXT(", \"cast\": [{ \"role\": \"主人公\", \"who\": \"hero\" }, { \"role\": \"門衛\", \"who\": \"b\" }], \"lines\": [ { \"say\": \"l1\", \"who\": \"b\", \"text\": \"とまれ\" }, { \"say\": \"l2\", \"text\": \"よし\" } ]");
	FEvsEventDef Event;
	TArray<FEvsEventError> Errors;
	if (!TestTrue(TEXT("役と途中の台詞を読める"), EvtParse(Source(Good), Event, Errors) && Event.Do.Num() == 2 && Event.Do[0].Roles.Num() == 2 && Event.Do[0].Then.Num() == 2))
	{
		return false;
	}
	TestTrue(TEXT("役の名前と人"), Event.Do[0].Roles[0].Role == TEXT("主人公") && Event.Do[0].Roles[0].Who == EvsEvent::HeroSpeaker && Event.Do[0].Roles[1].Role == TEXT("門衛") && Event.Do[0].Roles[1].Who == TEXT("b"));
	const FString Json = EvsEvent::ToJson(Event);
	FEvsEventDef Again;
	TestTrue(TEXT("書いて読み直しても同じ"), EvtParse(Json, Again, Errors) && EvsEvent::ToJson(Again) == Json && Again.Do[0].Roles.Num() == 2 && Again.Do[0].Then.Num() == 2);
	FEvsEventDef Plain;
	EvtParse(Source(TEXT("")), Plain, Errors);
	const FString PlainJson = EvsEvent::ToJson(Plain);
	TestTrue(TEXT("書いていない項目は、書き出さない"), !PlainJson.Contains(TEXT("cast")) && !PlainJson.Contains(TEXT("lines")));

	// 書き方の誤り。
	auto Refuses = [&](const TCHAR* Rest, const TCHAR* Part, const TCHAR* What)
	{
		FEvsEventDef Bad;
		TArray<FEvsEventError> BadErrors;
		TestTrue(What, !EvtParse(Source(Rest), Bad, BadErrors) && EvtFind(BadErrors, Part) != nullptr);
	};
	Refuses(TEXT(", \"cast\": \"hero\""), TEXT("cast"), TEXT("cast が並びでなければ誤り"));
	Refuses(TEXT(", \"cast\": [{ \"role\": \"門衛\" }]"), TEXT("who"), TEXT("当てはめる人が無ければ誤り"));
	Refuses(TEXT(", \"cast\": [{ \"role\": \"門衛\", \"who\": \"b\", \"x\": 1 }]"), TEXT("書けません"), TEXT("知らない項目は誤り"));

	// 中身と、シーケンスとの食い違い。
	EvsEvent::FKnown Known;
	Known.Talkers = { TEXT("a"), TEXT("b") };
	EvsEvent::FCinematicNames Names;
	Names.Roles = { TEXT("主人公"), TEXT("門衛") };
	Names.Lines = { TEXT("l1"), TEXT("l2") };
	bool bHasAsset = true;
	Known.Cinematic = [&Names, &bHasAsset](FName Name, EvsEvent::FCinematicNames& Out) { Out = Names; return bHasAsset && Name == TEXT("LS_A"); };
	auto Finds = [&](const FEvsEventDef& Def, const TCHAR* Part)
	{
		TArray<FEvsEventError> Found;
		return !EvsEvent::Validate({ Def }, Known, Found) && EvtFind(Found, Part) != nullptr;
	};
	auto Passes = [&](const FEvsEventDef& Def) { TArray<FEvsEventError> Found; return EvsEvent::Validate({ Def }, Known, Found); };
	TestTrue(TEXT("シーケンスと合っていれば通る"), Passes(Event));
	FEvsEventDef Bad = Event;
	Bad.Do[0].Roles[1].Who = TEXT("nobody");
	TestTrue(TEXT("いない人は誤り"), Finds(Bad, TEXT("nobody")));
	Bad = Event;
	Bad.Do[0].Roles[1].Role = TEXT("主人公");
	TestTrue(TEXT("同じ役を 2 回当てはめると誤り"), Finds(Bad, TEXT("2 回")));
	Bad = Event;
	Bad.Do[0].Then[1].Kind = EEvsEventCommand::Flag;
	Bad.Do[0].Then[1].Name = TEXT("story.x");
	TestTrue(TEXT("映像の中に台詞でない命令があれば誤り"), Finds(Bad, TEXT("台詞（say）だけ")));
	Names.Roles = { TEXT("主人公") };
	TestTrue(TEXT("シーケンスに無い役は誤り"), Finds(Event, TEXT("役「門衛」がありません")));
	Names.Roles.Add(TEXT("門衛"));
	Names.Lines = { TEXT("l1"), TEXT("l2"), TEXT("l9") };
	TestTrue(TEXT("無い台詞を指す目印は誤り"), Finds(Event, TEXT("line:l9")));
	Names.Lines = { TEXT("l1") };
	TestTrue(TEXT("目印の無い台詞は誤り"), Finds(Event, TEXT("台詞「l2」の目印")));
	bHasAsset = false;
	TestTrue(TEXT("シーケンスがまだ無いことは誤りにしない"), Passes(Event));

	// 映像の中の台詞から流すと、その映像の始めから。命令ごと渡る。
	FEvtGame Game;
	EvsEvent::FContext C = Game.Context();
	int32 Played = 0, LineCount = 0;
	C.PlayCinematic = [&Played, &LineCount](const FEvsEventCommand& Movie) { ++Played; LineCount = Movie.Then.Num(); return true; };
	EvsEvent::FRunner Runner;
	EStop Stop = EStop::Finished;
	FName Who;
	FString Text;
	TestTrue(TEXT("映像の中の台詞から始められる"), Runner.StartFrom(Again, Again.Do[0].Then[1].Line, Again.Do[0].Then[1].Column, C, Stop, Who, Text) && Stop == EStop::WaitCinematic);
	TestTrue(TEXT("映像を 1 回だけ、台詞と一緒に始める"), Played == 1 && LineCount == 2);
	TestTrue(TEXT("終わると、映像の次の台詞へ進む"), Runner.FinishCinematic(C, Who, Text) == EStop::Line && Text == TEXT("あと"));
	return true;
}

// 台本を飛ばす（DEC-349(12)）：台詞とカメラだけ省き、印・報告・場所の移し・品は全部行う。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEventSkipTest, "Evs.Game.Event.SkipRunner", EvtFlags)
bool FEvsEventSkipTest::RunTest(const FString& Parameters)
{
	using EStop = EvsEvent::FRunner::EStop;
	auto Load = [&](const FString& Do)
	{
		FEvsEventDef D;
		TArray<FEvsEventError> E;
		EvsEvent::Parse(FString::Printf(TEXT("{ \"id\": \"ev_t\", \"start\": { \"by\": [\"talk\"], \"who\": \"a\" }, \"do\": [ %s ] }"), *Do), EvtFile, D, E);
		TestEqual(TEXT("試しの JSON は読める"), E.Num(), 0);
		return D;
	};
	auto Say = [](const TCHAR* Id) { return FString::Printf(TEXT("{ \"say\": \"%s\", \"text\": \"%s\" }"), Id, Id); };
	FName Who;
	FString Text;
	{
		FEvtGame Game;
		TArray<FName> Warps, Added;
		TArray<FString> Cameras;
		EvsEvent::FContext C = Game.Context();
		C.Warp = [&Warps](FName N) { Warps.Add(N); };
		C.AddItem = [&Added](FName N, int32) { Added.Add(N); };
		C.Camera = [&Cameras](const FString& S) { Cameras.Add(S); };
		const FEvsEventDef Event = Load(FString::Printf(TEXT("{ \"camera\": \"1,2\" }, %s, { \"camera\": \"3,4\" }, %s, { \"flag\": \"story.x\" }, %s, { \"additem\": \"potion\" }, { \"warp\": \"b\" }"), *Say(TEXT("l1")), *Say(TEXT("l2")), *Say(TEXT("l3"))));
		EvsEvent::FRunner Runner;
		TestTrue(TEXT("始めの台詞で止まる"), Runner.Start(Event, C, Who, Text) == EStop::Line && Text == TEXT("l1"));
		Text.Reset();
		TestTrue(TEXT("飛ばすと終わりまで進み、台詞は返らない"), Runner.Skip(C, Who, Text) == EStop::Finished && Text.IsEmpty() && !Runner.IsRunning());
		TestTrue(TEXT("印・品・場所の移しは行う"), Game.Flags.Contains(TEXT("story.x")) && Added.Num() == 1 && Warps.Num() == 1);
		TestTrue(TEXT("飛ばした後のカメラは動かさない"), Cameras.Num() == 1);
		Text.Reset();
		TestTrue(TEXT("次に始めたときは、また台詞が出る"), Runner.Start(Event, C, Who, Text) == EStop::Line && !Runner.IsSkipping());
	}
	{
		FEvtGame Game;
		EvsEvent::FRunner Runner;
		Runner.Start(Load(Say(TEXT("l1")) + TEXT(", { \"report\": \"q\" }, { \"flag\": \"story.x\" }")), Game.Context(), Who, Text);
		Text.Reset();
		TestTrue(TEXT("報告は行い、お礼の台詞は返さない"), Runner.Skip(Game.Context(), Who, Text) == EStop::Finished && Text.IsEmpty() && Game.Reported.Num() == 1 && Game.Flags.Contains(TEXT("story.x")));
	}
	{
		FEvtGame Game;
		EvsEvent::FRunner Runner;
		Runner.Start(Load(FString::Printf(TEXT("%s, { \"offer\": \"q\", \"accepted\": [ %s, { \"flag\": \"story.yes\" } ], \"declined\": [ { \"flag\": \"story.no\" } ] }"), *Say(TEXT("l1")), *Say(TEXT("l2")))), Game.Context(), Who, Text);
		TestTrue(TEXT("依頼では止まり、依頼の文を返す"), Runner.Skip(Game.Context(), Who, Text) == EStop::WaitOffer && Text.Contains(TEXT("依頼")));
		Text.Reset();
		TestTrue(TEXT("返事の前に、もう一度飛ばしても進まない"), Runner.Skip(Game.Context(), Who, Text) == EStop::WaitOffer && Text.IsEmpty());
		TestTrue(TEXT("返事のあとは残りを飛ばす"), Runner.Decide(true, Game.Context(), Who, Text) == EStop::Finished && Text.IsEmpty());
		TestTrue(TEXT("受けた側だけが行われる"), Game.Flags.Contains(TEXT("story.yes")) && !Game.Flags.Contains(TEXT("story.no")));
	}
	// 条件の枝は、飛ばしても飛ばさなくても同じ。
	const FEvsEventDef Branches = Load(FString::Printf(TEXT("%s, { \"if\": \"story.a\", \"then\": [ { \"flag\": \"story.x\" } ], \"else\": [ { \"flag\": \"story.y\" } ] },"
		" { \"choose\": [ { \"when\": \"story.x\", \"do\": [ { \"camera\": \"hero\" }, { \"flag\": \"story.z\" } ] }, { \"else\": [ { \"flag\": \"story.w\" } ] } ] }"), *Say(TEXT("l1"))));
	for (const bool bHasA : { false, true })
	{
		FEvtGame Played, Skipped;
		if (bHasA)
		{
			Played.Flags.Add(TEXT("story.a"));
			Skipped.Flags.Add(TEXT("story.a"));
		}
		EvtPlay(Branches, Played);
		EvsEvent::FRunner Runner;
		Runner.Start(Branches, Skipped.Context(), Who, Text);
		Runner.Skip(Skipped.Context(), Who, Text);
		TestTrue(TEXT("飛ばしても、立つ印は同じ"), Played.Flags.Num() == Skipped.Flags.Num() && Played.Flags.Includes(Skipped.Flags));
	}
	TestTrue(TEXT("入れ子の中のカメラも見つける"), EvsEvent::UsesCamera(Branches));
	TestFalse(TEXT("カメラの無い台本"), EvsEvent::UsesCamera(Load(Say(TEXT("l1")))));
	return true;
}

// カメラを使う台本では、状態を変える命令を最後に書く（DEC-370(4)。ふつうの会話は対象外）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEventStateAtEndTest, "Evs.Game.Event.StateAtEnd", EvtFlags)
bool FEvsEventStateAtEndTest::RunTest(const FString& Parameters)
{
	EvsEvent::FKnown Known;
	Known.Talkers = { TEXT("a") };
	Known.TownTalkers = { TEXT("a") };
	Known.QuestGivers = { { TEXT("q"), TEXT("a") } };
	// 命令を 1 行に 1 つ書き、順番の誤りの行（1 が最初の命令）を返す。
	auto Lines = [&](const TArray<FString>& Do)
	{
		FEvsEventDef D;
		TArray<FEvsEventError> E;
		EvsEvent::Parse(TEXT("{ \"id\": \"ev_t\", \"start\": { \"by\": [\"talk\"], \"who\": \"a\" }, \"do\": [\n") + FString::Join(Do, TEXT(",\n")) + TEXT("\n] }"), EvtFile, D, E);
		TestEqual(TEXT("試しの JSON は読める"), E.Num(), 0);
		EvsEvent::Validate({ D }, Known, E);
		TArray<int32> Found;
		for (const FEvsEventError& One : E)
		{
			if (One.Message.Contains(TEXT("最後にまとめて")))
			{
				Found.Add(One.Line - 1);
			}
		}
		return Found;
	};
	const FString Camera = TEXT("{ \"camera\": \"hero\" }");
	const FString Flag = TEXT("{ \"flag\": \"story.x\" }");
	auto Say = [](const TCHAR* Id) { return FString::Printf(TEXT("{ \"say\": \"%s\", \"text\": \"%s\" }"), Id, Id); };
	TestEqual(TEXT("最後に印なら誤り無し"), Lines({ Camera, Say(TEXT("l1")), Flag }).Num(), 0);
	TestTrue(TEXT("印のあとの台詞は、その行の誤り"), Lines({ Camera, Flag, Say(TEXT("l1")) }) == TArray<int32>({ 3 }));
	TestEqual(TEXT("カメラの無い会話は対象外"), Lines({ Flag, Say(TEXT("l1")) }).Num(), 0);
	TestTrue(TEXT("場合の枝は、ほかの枝を巻き込まない"), Lines({ Camera, FString::Printf(TEXT("{ \"choose\": [ { \"when\": \"story.x\", \"do\": [ %s,\n%s ] },\n{ \"else\": [ %s ] } ] }"), *Flag, *Say(TEXT("l1")), *Say(TEXT("l2"))) }) == TArray<int32>({ 3 }));
	const FString Offer = FString::Printf(TEXT("{ \"offer\": \"q\", \"accepted\": [ %s ], \"declined\": [] }"), *Say(TEXT("l1")));
	TestEqual(TEXT("依頼の返事の台詞は、誤りにしない"), Lines({ Camera, Offer }).Num(), 0);
	TestTrue(TEXT("依頼のあとの台詞は誤り"), Lines({ Camera, Offer, Say(TEXT("l2")) }) == TArray<int32>({ 3 }));
	return true;
}

// 保存の形（編集画面の保存）：読んで書き直しても変わらない。手で書いた形も、一度保存すれば決まった形にそろう。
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
		Context.AddItem = [&Added](FName Item, int32) { Added.Add(Item); };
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
	return true;
}

// 品を足す・減らす命令と条件 item:、お金を増やす命令 addgold、仲間の命令 join・away・return（DEC-344(15)・355・431・437）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEventItemPartyTest, "Evs.Game.Event.ItemPartyCommands", EvtFlags)
bool FEvsEventItemPartyTest::RunTest(const FString& Parameters)
{
	EvsEvent::FKnown Known;
	Known.Talkers = { TEXT("a") };
	Known.Items = { TEXT("herb") };
	Known.People = { 3 };
	auto Load = [](const FString& Do, TArray<FEvsEventError>& Errors)
	{
		FEvsEventDef D;
		EvsEvent::Parse(FString::Printf(TEXT("{ \"id\": \"ev_t\", \"start\": { \"by\": [\"talk\"], \"who\": \"a\" }, \"do\": [ %s, { \"say\": \"end\", \"text\": \"終\" } ] }"), *Do), EvtFile, D, Errors);
		return D;
	};
	const FString Good = TEXT("{ \"additem\": \"herb\", \"count\": 2 }, { \"if\": \"item:herb\", \"then\": [ { \"say\": \"l1\", \"text\": \"有\" } ], \"else\": [ { \"say\": \"l2\", \"text\": \"無\" } ] },"
		" { \"removeitem\": \"herb\", \"count\": 2 }, { \"if\": \"item:herb\", \"then\": [ { \"say\": \"l3\", \"text\": \"有\" } ], \"else\": [ { \"say\": \"l4\", \"text\": \"無\" } ] },"
		" { \"join\": \"3\" }, { \"away\": \"3\" }, { \"return\": \"3\" }, { \"additem\": \"herb\" }, { \"addgold\": \"10\" }, { \"addgold\": \"10000\" }");
	TArray<FEvsEventError> Errors;
	const FEvsEventDef Event = Load(Good, Errors);
	TestTrue(TEXT("正しい台本は通る"), Errors.Num() == 0 && EvsEvent::Validate({ Event }, Known, Errors));
	FEvtGame Game;
	TestEqual(TEXT("持っているときと、いないときで台詞が分かれる"), EvtPlay(Event, Game), FString(TEXT("有 | 無 | 終")));
	TestEqual(TEXT("個数を省くと 1 つ"), Game.Items.FindRef(TEXT("herb")), 1);
	TestTrue(TEXT("お金の命令は、書いた額を 1 度ずつ渡す"), Game.Gold == TArray<int32>({ 10, 10000 }));
	TestTrue(TEXT("仲間の命令は、人物 ID を渡して順に呼ぶ"), Game.People == TArray<FString>({ TEXT("加3"), TEXT("離3"), TEXT("戻3") }));
	const FString Json = EvsEvent::ToJson(Event);
	FEvsEventDef Again;
	TArray<FEvsEventError> AgainErrors;
	TestTrue(TEXT("書き出して読み直しても同じ文"), EvsEvent::Parse(Json, EvtFile, Again, AgainErrors) && EvsEvent::ToJson(Again) == Json && Json.Contains(TEXT("\"count\": 2")) && !Json.Contains(TEXT("\"count\": 1")));

	auto Bad = [&](const TCHAR* Do, const TCHAR* Part)
	{
		TArray<FEvsEventError> E;
		const FEvsEventDef D = Load(Do, E);
		EvsEvent::Validate({ D }, Known, E);
		TestNotNull(Do, EvtFind(E, Part));
	};
	Bad(TEXT("{ \"additem\": \"herb\", \"count\": 0 }"), TEXT("1 以上"));
	Bad(TEXT("{ \"flag\": \"story.x\", \"count\": 2 }"), TEXT("書けません"));
	Bad(TEXT("{ \"removeitem\": \"none\" }"), TEXT("減らす品"));
	Bad(TEXT("{ \"if\": \"item:none\", \"then\": [ { \"flag\": \"story.x\" } ] }"), TEXT("品がありません"));
	for (const TCHAR* Amount : { TEXT("0"), TEXT("-10"), TEXT("ten"), TEXT("010"), TEXT("1000000"), TEXT("") })
	{
		Bad(*FString::Printf(TEXT("{ \"addgold\": \"%s\" }"), Amount), TEXT("お金の額"));
	}
	Bad(TEXT("{ \"addgold\": 10 }"), TEXT("addgold"));
	Bad(TEXT("{ \"join\": \"jino\" }"), TEXT("人物 ID"));
	Bad(TEXT("{ \"away\": \"99\" }"), TEXT("人物 ID"));
	Bad(TEXT("{ \"return\": \"99\" }"), TEXT("人物 ID"));
	return true;
}

// カロンのつえをノバンに渡す（DEC-372(2)・376(3)）：どの時期のノバンにも渡せる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEventKaronStaffTest, "Evs.Game.Event.KaronStaff", EvtFlags)
bool FEvsEventKaronStaffTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	TArray<FString> Errors;
	if (!TestTrue(TEXT("実データを読める"), Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors)))
	{
		return false;
	}
	const FName Staff = TEXT("key_karon_no_tsue");
	int32 Nobans = 0;
	for (const FEvsTalkerDef& Talker : Data.Scenario.Talkers)
	{
		if (Talker.Name != TEXT("ノバン") || !Data.Events.ContainsByPredicate([&](const FEvsEventDef& E) { return E.Who == Talker.Id && EvsEvent::ToJson(E).Contains(Staff.ToString()); }))
		{
			continue;
		}
		++Nobans;
		const FEvsEventDef* Event = Data.Events.FindByPredicate([&Talker](const FEvsEventDef& E) { return E.Who == Talker.Id; });
		FEvtGame Game;
		Game.Items.Add(Staff, 1);
		const FString Shown = EvtPlay(*Event, Game);
		TestTrue(FString::Printf(TEXT("%s：2 行の会話のあと、つえが消え、印は立たない"), *Talker.Id.ToString()),
			Shown.Contains(TEXT("カロンのつえか")) && Shown.Contains(TEXT("神殿に納めて")) && Game.Items.FindRef(Staff) == 0 && Game.Flags.Num() == 0);
		TestFalse(FString::Printf(TEXT("%s：次は、ふだんの会話"), *Talker.Id.ToString()), EvtPlay(*Event, Game).Contains(TEXT("カロンのつえか")));
	}
	TestEqual(TEXT("渡せるノバンは 10 か所"), Nobans, 10);
	const FEvsTalkerDef* After = Data.Scenario.Talkers.FindByPredicate([](const FEvsTalkerDef& T) { return T.Id == TEXT("after_ch08_noban"); });
	TestTrue(TEXT("第 8 章のあとのノバンは、ずっといる"), After && After->From == TEXT("chapter:ch08.3") && After->Until.IsEmpty());
	return true;
}

// ふねのしんじゅを渡すと、せいなるふねをもらえる（DEC-355(5)）。ドルフの神官が世界に置かれるまで、イベントは試験の中に持つ。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEventShinjuTest, "Evs.Game.Event.ShinjuExchange", EvtFlags)
bool FEvsEventShinjuTest::RunTest(const FString& Parameters)
{
	const FName Pearl = TEXT("key_fune_no_shinju");
	const FName Ship = TEXT("key_seinaru_fune");
	FEvsEventDef Event;
	TArray<FEvsEventError> Errors;
	EvsEvent::Parse(TEXT("{ \"id\": \"ev_dolf_priest\", \"start\": { \"by\": [\"talk\"], \"who\": \"a\" }, \"do\": [ { \"choose\": [")
		TEXT("{ \"when\": \"item:key_fune_no_shinju\", \"do\": [ { \"say\": \"l1\", \"text\": \"船を授けよう\" }, { \"removeitem\": \"key_fune_no_shinju\" }, { \"additem\": \"key_seinaru_fune\" } ] },")
		TEXT("{ \"when\": \"item:key_seinaru_fune\", \"do\": [ { \"say\": \"l3\", \"text\": \"船は桟橋で\" } ] },")
		TEXT("{ \"else\": [ { \"say\": \"l4\", \"text\": \"珠を待っている\" } ] } ] } ] }"), TEXT("ev_dolf_priest.event.json"), Event, Errors);
	if (!TestEqual(TEXT("イベントを読める"), Errors.Num(), 0))
	{
		return false;
	}
	FEvtGame Game;
	TestTrue(TEXT("珠が無ければ、待っている話"), EvtPlay(Event, Game).Contains(TEXT("珠を待っている")) && Game.Items.FindRef(Ship) == 0);
	Game.Items.Add(Pearl, 1);
	TestTrue(TEXT("珠を渡すと、珠が消えて船が 1 つ増える"), EvtPlay(Event, Game).Contains(TEXT("船を授けよう")) && Game.Items.FindRef(Pearl) == 0 && Game.Items.FindRef(Ship) == 1);
	TestTrue(TEXT("船を持っていれば、桟橋の話だけ"), EvtPlay(Event, Game).Contains(TEXT("船は桟橋で")) && Game.Items.FindRef(Ship) == 1);
	return true;
}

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
