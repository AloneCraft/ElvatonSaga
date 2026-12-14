#include "EvsChapters.h"

bool EvsChapter::Validate(const FEvsChapterFile& File, const TSet<FName>& StoryFlags, TArray<FString>& OutErrors)
{
	const int32 Before = OutErrors.Num();
	TSet<FName> Ids;
	for (const FEvsChapterDef& Chapter : File.Chapters)
	{
		const FString Name = Chapter.Id.ToString();
		bool bTwice = false;
		Ids.Add(Chapter.Id, &bTwice);
		if (Chapter.Id.IsNone() || bTwice)
		{
			OutErrors.Add(FString::Printf(TEXT("chapters.json: 章の ID「%s」が空か、重なっています"), *Name));
		}
		if (Chapter.Title.TrimStartAndEnd().IsEmpty() || Chapter.Number < 1)
		{
			OutErrors.Add(FString::Printf(TEXT("chapters.json: 章 %s の名前（title）が空か、番号（number）が 1 より小さい"), *Name));
		}
		if (Chapter.Steps.Num() == 0)
		{
			OutErrors.Add(FString::Printf(TEXT("chapters.json: 章 %s に手順（steps）がありません"), *Name));
		}
		for (int32 Index = 0; Index < Chapter.Steps.Num(); ++Index)
		{
			const FEvsChapterStepDef& Step = Chapter.Steps[Index];
			const FString Where = FString::Printf(TEXT("chapters.json: 章 %s の手順 %d"), *Name, Index + 1);
			if (Step.Goal.TrimStartAndEnd().IsEmpty())
			{
				OutErrors.Add(Where + TEXT(" の目的（goal）が空です"));
			}
			const bool bPlace = Step.RadiusM > 0.0;
			if (bPlace == (Step.Flags.Num() > 0))
			{
				OutErrors.Add(Where + TEXT(" は、印（flags）か場所（place と radiusM）のどちらか一方で済むようにしてください"));
			}
			if (Step.SetHours >= 24.0 || (Step.SetHours < 0.0 && Step.SetHours != -1.0))
			{
				OutErrors.Add(Where + TEXT(" の時刻（setHours）は 0 以上 24 未満にしてください（送らないなら書かない）"));
			}
			if (Step.RadiusM < 0.0)
			{
				OutErrors.Add(Where + TEXT(" の半径（radiusM）が負です"));
			}
			if (bPlace && !Step.World && Chapter.Town.IsEmpty())
			{
				OutErrors.Add(Where + TEXT(" の場所は町の中心からのずれですが、章の町（town）がありません"));
			}
			for (const FName Flag : Step.Flags)
			{
				if (!Flag.ToString().StartsWith(TEXT("story.")))
				{
					OutErrors.Add(FString::Printf(TEXT("%s の印「%s」は story. で始めてください"), *Where, *Flag.ToString()));
				}
				else if (StoryFlags.Num() > 0 && !StoryFlags.Contains(Flag))
				{
					OutErrors.Add(FString::Printf(TEXT("%s の印「%s」を立てるイベントがありません（済まない手順）"), *Where, *Flag.ToString()));
				}
			}
			for (const FEvsChapterLineDef& Line : Step.Scene)
			{
				if (Line.Text.TrimStartAndEnd().IsEmpty())
				{
					OutErrors.Add(Where + TEXT(" の場面に、本文（text）の空の台詞があります"));
				}
			}
		}
	}
	return OutErrors.Num() == Before;
}

const FEvsChapterDef* EvsChapter::Find(const FEvsChapterFile& File, FName ChapterId)
{
	return File.Chapters.FindByPredicate([ChapterId](const FEvsChapterDef& Chapter) { return Chapter.Id == ChapterId; });
}

const FEvsChapterDef* EvsChapter::Next(const FEvsChapterFile& File, FName ChapterId)
{
	const int32 Index = File.Chapters.IndexOfByPredicate([ChapterId](const FEvsChapterDef& Chapter) { return Chapter.Id == ChapterId; });
	return Index != INDEX_NONE && File.Chapters.IsValidIndex(Index + 1) ? &File.Chapters[Index + 1] : nullptr;
}

bool EvsChapter::PlaceWorldM(const FEvsChapterStepDef& Step, const FVector2D& TownCenterM, bool bHasTown, FVector2D& OutM)
{
	if (Step.World)
	{
		OutM = Step.Place;
		return true;
	}
	if (!bHasTown)
	{
		return false;
	}
	OutM = TownCenterM + Step.Place;	// 町の向きは見ない（東西南北のままのずれ）
	return true;
}

bool EvsChapter::IsStepDone(const FEvsChapterStepDef& Step, TFunctionRef<bool(FName)> HasFlag, const FVector2D& HeroM, const FVector2D& TownCenterM, bool bHasTown)
{
	for (const FName Flag : Step.Flags)
	{
		if (HasFlag(Flag))
		{
			return true;
		}
	}
	FVector2D PlaceM;
	return Step.RadiusM > 0.0 && PlaceWorldM(Step, TownCenterM, bHasTown, PlaceM) && FVector2D::Distance(HeroM, PlaceM) <= Step.RadiusM;
}

bool EvsChapter::ParseCondition(const FString& Cond, FName& OutChapter, int32& OutStepNumber)
{
	if (!Cond.StartsWith(ConditionPrefix))
	{
		return false;
	}
	FString Chapter;
	FString Number;
	if (!Cond.RightChop(FCString::Strlen(ConditionPrefix)).Split(TEXT("."), &Chapter, &Number) || Chapter.IsEmpty() || Number.IsEmpty() || !Number.IsNumeric())
	{
		return false;
	}
	OutChapter = FName(*Chapter);
	OutStepNumber = FCString::Atoi(*Number);
	return OutStepNumber >= 1;
}

bool EvsChapter::AtLeast(const FEvsChapterFile& File, FName CurrentChapter, int32 CurrentStep, FName Chapter, int32 StepNumber)
{
	const int32 Current = File.Chapters.IndexOfByPredicate([CurrentChapter](const FEvsChapterDef& C) { return C.Id == CurrentChapter; });
	const int32 Wanted = File.Chapters.IndexOfByPredicate([Chapter](const FEvsChapterDef& C) { return C.Id == Chapter; });
	if (Current == INDEX_NONE || Wanted == INDEX_NONE)
	{
		return false;
	}
	if (Current != Wanted)
	{
		return Current > Wanted;
	}
	return CurrentStep >= File.Chapters[Wanted].Steps.Num() || CurrentStep + 1 >= StepNumber;
}

FString EvsChapter::HudLine(const FEvsChapterDef& Chapter, int32 Step)
{
	const FString Head = FString::Printf(TEXT("第 %d 章　%s"), Chapter.Number, *Chapter.Title);
	if (Chapter.Steps.IsValidIndex(Step))
	{
		return Head + TEXT("｜") + Chapter.Steps[Step].Goal;
	}
	return Head + TEXT("｜") + (Chapter.EndText.IsEmpty() ? FString(TEXT("おわり")) : Chapter.EndText);
}
