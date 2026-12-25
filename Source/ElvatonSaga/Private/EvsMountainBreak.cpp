#include "EvsMountainBreak.h"
#include "EvsEvents.h"
#include "EvsGameTypes.h"

const FEvsMountainBreakDef* EvsMountainBreak::Find(const FEvsMountainBreakFile& File, FName Id)
{
	return File.Breaks.FindByPredicate([Id](const FEvsMountainBreakDef& Break) { return Break.Id == Id; });
}

bool EvsMountainBreak::IsStoryFlag(const FEvsMountainBreakFile& File, FName Flag)
{
	return File.Breaks.ContainsByPredicate([Flag](const FEvsMountainBreakDef& Break) { return Break.Flag == Flag || Break.NeedFlags.Contains(Flag); });
}

bool EvsMountainBreak::Validate(const FEvsMountainBreakFile& File, const TArray<FEvsPersonDef>& People, TArray<FString>& OutErrors)
{
	const int32 Before = OutErrors.Num();
	const auto IsStory = [](FName Flag) { return Flag.ToString().StartsWith(TEXT("story.")) && Flag.ToString().Len() > 6; };
	TSet<FName> Ids;
	for (const FEvsMountainBreakDef& Break : File.Breaks)
	{
		auto Error = [&](const TCHAR* Text) { OutErrors.Add(FString::Printf(TEXT("塞ぐ山「%s」：%s"), *Break.Id.ToString(), Text)); };
		bool bAlready = false;
		Ids.Add(Break.Id, &bAlready);
		if (Break.Id.IsNone() || bAlready)
		{
			Error(TEXT("id が空か重複しています"));
		}
		if (Break.World.IsEmpty())
		{
			Error(TEXT("world（世界の ID）が空です"));
		}
		if (Break.AskText.TrimStartAndEnd().IsEmpty())
		{
			Error(TEXT("askText（はい・いいえで聞く文）が空です"));
		}
		if (!IsStory(Break.Flag))
		{
			Error(TEXT("flag（崩した印）は story. で始めてください"));
		}
		if (Break.NeedFlags.ContainsByPredicate([&IsStory](FName Flag) { return !IsStory(Flag); }))
		{
			Error(TEXT("needFlags（先に要る印）は story. で始めてください"));
		}
		if (!Break.Flag.IsNone() && Break.NeedFlags.Contains(Break.Flag))
		{
			Error(TEXT("flag が needFlags にもあります"));
		}
		if (!People.ContainsByPredicate([&Break](const FEvsPersonDef& Who) { return Who.PersonId == Break.Person && !Who.Protagonist; }))
		{
			Error(TEXT("person（崩す仲間）が people.json にいないか、主人公です"));
		}
		FName Chapter;
		int32 Number = 0;
		if (!Break.From.IsEmpty() && !IsStory(FName(*Break.From)) && !EvsChapter::ParseCondition(Break.From, Chapter, Number))
		{
			Error(TEXT("from は chapter:<章>.<手順> か story.<印> にしてください"));
		}
		if (Break.Polygon.Num() == 1 || Break.Polygon.Num() == 2)
		{
			Error(TEXT("polygon の点は 3 つ以上にしてください"));
		}
		else if (Break.Talker.IsNone() != (Break.Polygon.Num() == 0))
		{
			Error(TEXT("talker と polygon は、両方書くか、両方書かないかにしてください"));
		}
		// 断る台詞が無いと、石碑を調べても何も起きず、わけが分からない。
		if (Break.AbsentScene.Num() == 0 || Break.NeedScene.Num() == 0)
		{
			Error(TEXT("absentScene（仲間が動けない時）と needScene（人が残っている時）の台詞が要ります"));
		}
		for (const TArray<FEvsChapterLineDef>* Lines : { &Break.AbsentScene, &Break.NeedScene, &Break.Scene })
		{
			for (const FEvsChapterLineDef& Line : *Lines)
			{
				if (Line.Text.TrimStartAndEnd().IsEmpty())
				{
					Error(TEXT("本文（text）の空の台詞があります"));
				}
				// 章の町を持たない場面なので、町からのずれで書く物は使えない。
				if (!Line.Camera.IsEmpty() || !Line.Mark.IsEmpty())
				{
					Error(TEXT("台詞に camera と mark は書けません"));
				}
			}
		}
	}
	return OutErrors.Num() == Before;
}

bool EvsMountainBreak::ValidateLinks(const FEvsMountainBreakFile& File, const TArray<FEvsTalkerDef>& Talkers, const TArray<FEvsEventDef>& Events, const FEvsChapterFile& Chapters, TArray<FString>& OutErrors)
{
	const int32 Before = OutErrors.Num();
	TArray<FName> Raised;
	for (const FEvsEventDef& Event : Events)
	{
		TArray<FName> Flags;
		EvsEvent::CollectFlags(Event, Flags);
		Raised.Append(Flags);
	}
	for (const FEvsMountainBreakDef& Break : File.Breaks)
	{
		if (!Break.HasPlace())
		{
			continue;
		}
		auto Error = [&](const FString& Text) { OutErrors.Add(FString::Printf(TEXT("塞ぐ山「%s」：%s"), *Break.Id.ToString(), *Text)); };
		if (!Talkers.ContainsByPredicate([&Break](const FEvsTalkerDef& Talker) { return Talker.Id == Break.Talker; }))
		{
			Error(FString::Printf(TEXT("石碑「%s」が話せる人にいません"), *Break.Talker.ToString()));
		}
		if (!EvsEvent::FindFor(Events, Break.Talker, UseTrigger))
		{
			Error(FString::Printf(TEXT("石碑「%s」に、品を使って始まるイベント（start.by に use）がありません"), *Break.Talker.ToString()));
		}
		FName ChapterId;
		int32 Number = 0;
		if (EvsChapter::ParseCondition(Break.From, ChapterId, Number))
		{
			const FEvsChapterDef* Chapter = EvsChapter::Find(Chapters, ChapterId);
			if (!Chapter || Number > Chapter->Steps.Num() + 1)
			{
				Error(FString::Printf(TEXT("from「%s」の章か手順の番号がありません"), *Break.From));
			}
		}
		TArray<FName> Wanted = Break.NeedFlags;
		Wanted.Add(Break.Flag);
		for (const FName Flag : Wanted)
		{
			if (!Raised.Contains(Flag))
			{
				Error(FString::Printf(TEXT("印「%s」を立てるイベントがありません"), *Flag.ToString()));
			}
		}
	}
	return OutErrors.Num() == Before;
}
