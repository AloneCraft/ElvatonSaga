// ゲームの決まり（世界に触れない計算。宣言は EvsGameRules.h）：会話の窓と会話。
#include "EvsGameRules.h"
#include "EvsYuriaIsland.h"
#include "Misc/ConfigCacheIni.h"
#include "Algo/StableSort.h"
#include "JsonObjectConverter.h"
#include "InputCoreTypes.h"

// ---------------- EvsTalkWindow ----------------

namespace
{
	// 行の頭に置かない字（句読点・閉じかっこ・のばす棒など）。
	bool TalkIsNoLineHead(TCHAR C)
	{
		static const TCHAR* Chars = TEXT("、。，．,.」』）)】〉》！？!?ー…‥・ぁぃぅぇぉっゃゅょァィゥェォッャュョ");
		for (const TCHAR* P = Chars; *P; ++P)
		{
			if (*P == C)
			{
				return true;
			}
		}
		return false;
	}

	int32 TalkCountShownChars(const FString& Page)
	{
		int32 Count = 0;
		for (const TCHAR C : Page)
		{
			Count += C == TEXT('\n') ? 0 : 1;
		}
		return Count;
	}
}

double EvsTalkWindow::CharsPerSecond(int32 TalkSpeed)
{
	return TalkSpeed >= 2 ? 0.0 : TalkSpeed == 0 ? 15.0 : 30.0;
}

TArray<FString> EvsTalkWindow::SplitPages(const FString& Text, int32 InCharsPerLine, int32 InLinesPerPage)
{
	const int32 PerLine = FMath::Max(1, InCharsPerLine);
	const int32 PerPage = FMath::Max(1, InLinesPerPage);
	// 改行と字数で行に分ける。
	TArray<FString> Rows;
	FString Row;
	bool bRowOpen = false;
	for (int32 Index = 0; Index < Text.Len(); ++Index)
	{
		const TCHAR C = Text[Index];
		if (C == TEXT('\r'))
		{
			continue;
		}
		if (C == TEXT('\n'))
		{
			Rows.Add(Row);
			Row.Reset();
			bRowOpen = false;
			continue;
		}
		// 字数を超えたら折る。ただし行の頭に置かない字は、いまの行の終わりに付ける。
		if (Row.Len() >= PerLine && !TalkIsNoLineHead(C))
		{
			Rows.Add(Row);
			Row.Reset();
		}
		Row.AppendChar(C);
		bRowOpen = true;
	}
	if (bRowOpen || Rows.Num() == 0 || !Row.IsEmpty())
	{
		Rows.Add(Row);
	}
	TArray<FString> Pages;
	for (int32 Start = 0; Start < Rows.Num(); Start += PerPage)
	{
		FString Page;
		for (int32 Index = Start; Index < FMath::Min(Start + PerPage, Rows.Num()); ++Index)
		{
			if (Index > Start)
			{
				Page.AppendChar(TEXT('\n'));
			}
			Page += Rows[Index];
		}
		Pages.Add(Page);
	}
	return Pages;
}

namespace
{
	void TalkShowLine(EvsTalkWindow::FState& State, int32 Line, double Now)
	{
		State.Line = Line;
		State.Pages = EvsTalkWindow::SplitPages(State.Lines[Line].Text);
		State.Page = 0;
		State.PageShownAt = Now;
		State.bRevealAll = false;
	}
}

bool EvsTalkWindow::Open(FState& State, const TArray<FLine>& Lines, double Now, double CharsPerSec)
{
	if (Lines.Num() == 0)
	{
		return false;
	}
	State = FState();
	State.Lines = Lines;
	State.CharsPerSec = CharsPerSec;
	TalkShowLine(State, 0, Now);
	return true;
}

void EvsTalkWindow::Close(FState& State)
{
	State = FState();
}

int32 EvsTalkWindow::VisibleChars(const FState& State, double Now)
{
	if (!State.IsOpen() || !State.Pages.IsValidIndex(State.Page))
	{
		return 0;
	}
	const int32 Total = TalkCountShownChars(State.Pages[State.Page]);
	if (State.bRevealAll || State.CharsPerSec <= 0.0)
	{
		return Total;
	}
	const double Elapsed = FMath::Max(0.0, Now - State.PageShownAt);
	// 小さな余裕を足す：0.3 秒 × 毎秒 10 字が小数の誤差で 2.999… になり、1 字足りなくならないように。
	return static_cast<int32>(FMath::Min<double>(Total, FMath::FloorToDouble(Elapsed * State.CharsPerSec + 1e-6)));
}

FString EvsTalkWindow::VisibleText(const FState& State, double Now)
{
	const int32 Shown = VisibleChars(State, Now);
	if (Shown <= 0)
	{
		return FString();
	}
	const FString& Page = State.Pages[State.Page];
	FString Out;
	int32 Count = 0;
	for (const TCHAR C : Page)
	{
		if (C == TEXT('\n'))
		{
			Out.AppendChar(C);
			continue;
		}
		if (Count >= Shown)
		{
			break;
		}
		Out.AppendChar(C);
		++Count;
	}
	return Out;
}

bool EvsTalkWindow::IsPageDone(const FState& State, double Now)
{
	return State.IsOpen() && State.Pages.IsValidIndex(State.Page) && VisibleChars(State, Now) >= TalkCountShownChars(State.Pages[State.Page]);
}

EvsTalkWindow::EStep EvsTalkWindow::Advance(FState& State, double Now)
{
	if (!State.IsOpen() || Now - State.PageShownAt < InputGuardSec)
	{
		return EStep::Ignored;
	}
	if (!IsPageDone(State, Now))
	{
		State.bRevealAll = true;
		return EStep::ShowAll;
	}
	if (State.Page + 1 < State.Pages.Num())
	{
		++State.Page;
		State.PageShownAt = Now;
		State.bRevealAll = false;
		return EStep::NextPage;
	}
	if (State.Line + 1 < State.Lines.Num())
	{
		TalkShowLine(State, State.Line + 1, Now);
		return EStep::NextLine;
	}
	Close(State);
	return EStep::Closed;
}

void EvsTalkWindow::AddHistory(TArray<FLine>& History, const FLine& Line)
{
	History.Add(Line);
	if (History.Num() > HistoryMax)
	{
		History.RemoveAt(0, History.Num() - HistoryMax);
	}
}

bool EvsTalkWindow::ShouldBumpTalk(const FVector2D& HeroPos, const FVector2D& MoveDir, const FVector2D& TalkerPos, bool bArmed)
{
	if (!bArmed || MoveDir.IsNearlyZero())
	{
		return false;
	}
	const FVector2D ToTalker = TalkerPos - HeroPos;
	const double Distance = ToTalker.Size();
	if (Distance > BumpTalkCm)
	{
		return false;
	}
	// 重なるほど近ければ、向きは問わない。
	if (Distance < 1.0)
	{
		return true;
	}
	return FVector2D::DotProduct(MoveDir.GetSafeNormal(), ToTalker / Distance) >= BumpFacingCos;
}

// ---------------- EvsDialogue ----------------

int32 EvsDialogue::CountStoryFlags(const TArray<FName>& Flags)
{
	int32 Count = 0;
	for (const FName Flag : Flags)
	{
		Count += Flag.ToString().StartsWith(TEXT("story.")) ? 1 : 0;
	}
	return Count;
}

bool EvsDialogue::ValidateTalkerPeople(const TArray<FEvsTalkerDef>& Talkers, const TArray<FEvsPersonDef>& People, TArray<FString>& OutErrors)
{
	const int32 Before = OutErrors.Num();
	for (const FEvsTalkerDef& Talker : Talkers)
	{
		const FEvsPersonDef* Person = People.FindByPredicate([&Talker](const FEvsPersonDef& P) { return P.PersonId == Talker.Person; });
		if (Talker.Person != 0 && (!Person || Person->Protagonist || Person->InitiallyJoined))
		{
			OutErrors.Add(FString::Printf(TEXT("話せる人 %s の person %d は、people.json の、主人公でも始めから仲間でもない人にしてください"), *Talker.Id.ToString(), Talker.Person));
		}
	}
	return OutErrors.Num() == Before;
}

bool EvsDialogue::ValidateTalkers(const TArray<FEvsTalkerDef>& Talkers, TArray<FString>& OutErrors)
{
	const int32 Before = OutErrors.Num();
	TSet<FName> TalkerIds;
	for (const FEvsTalkerDef& Talker : Talkers)
	{
		const FString Id = Talker.Id.ToString();
		bool bAlready = false;
		TalkerIds.Add(Talker.Id, &bAlready);
		if (Talker.Id.IsNone() || bAlready)
		{
			OutErrors.Add(FString::Printf(TEXT("話せる人の ID が空か重複している: %s"), *Id));
		}
		if (Talker.Name.IsEmpty())
		{
			OutErrors.Add(FString::Printf(TEXT("話せる人 %s の名前（話者）が空"), *Id));
		}
		static const TSet<FName> Looks = { TEXT("pin"), TEXT("well"), TEXT("gate"), TEXT("light"), TEXT("stairs"), TEXT("stars"), TEXT("wellclear"), TEXT("ferryboat"), TEXT("ferryboatfloat"), TEXT("brazier"), TEXT("brazierlit"), TEXT("spot"), TEXT("slab"), TEXT("ship"), TEXT("bell"), TEXT("starstone") };
		if (!Talker.Look.IsNone() && !Looks.Contains(Talker.Look))
		{
			OutErrors.Add(FString::Printf(TEXT("話せる人 %s の見た目（look）「%s」は、空か pin・well・wellclear・ferryboat・ferryboatfloat・brazier・brazierlit・gate・light・stairs・stars・spot・slab・ship・bell・starstone にしてください"), *Id, *Talker.Look.ToString()));
		}
		if (!Talker.Dungeon.IsEmpty() && (!Talker.Town.IsEmpty() || (Talker.Spot != TEXT("entrance") && Talker.Spot != TEXT("mid") && Talker.Spot != TEXT("far") && Talker.Spot != TEXT("exit"))))
		{
			OutErrors.Add(FString::Printf(TEXT("話せる人 %s はダンジョンの中に立つので、town を書かず、spot を entrance・mid・far・exit のどれかにしてください"), *Id));
		}
		if (!Talker.Place.IsNone() && (Talker.Place != EvsYuriaIsland::TemplePlace() || !Talker.Town.IsEmpty() || !Talker.Dungeon.IsEmpty() || !Talker.NearService.IsNone()))
		{
			OutErrors.Add(FString::Printf(TEXT("話せる人 %s の place は yuria_temple だけです。town・dungeon・nearService とは一緒に書かないでください"), *Id));
		}
	}
	return OutErrors.Num() == Before;
}
