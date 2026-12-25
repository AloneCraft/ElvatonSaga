#include "EvsRumor.h"
#include "EvsTownData.h"

namespace
{
	const TCHAR* const EvsRumorFlagPrefix = TEXT("story.rumor_");
	const TCHAR* const EvsRumorTownMark = TEXT("_town");

	FString EvsRumorDayPrefix(FName RumorId)
	{
		return FString::Printf(TEXT("rumor.day.%s."), *RumorId.ToString());
	}

	const FEvsRumorDef* EvsRumorFindBySource(const FEvsRumorFile& File, FName SourceFlag)
	{
		return SourceFlag.IsNone() ? nullptr : File.Rumors.FindByPredicate([SourceFlag](const FEvsRumorDef& R) { return R.Flag == SourceFlag; });
	}

	bool EvsRumorHasReachedTown(const FEvsRumorDef& Rumor, int32 TownTag, const TArray<FName>& Marks, int32 Today)
	{
		const FEvsRumorTownDef* Town = Rumor.Towns.FindByPredicate([TownTag](const FEvsRumorTownDef& T) { return T.Tag == TownTag; });
		if (!Town || !Marks.Contains(Rumor.Flag))
		{
			return false;
		}
		const FString Prefix = EvsRumorDayPrefix(Rumor.Id);
		int32 Happened = INDEX_NONE;
		for (const FName Mark : Marks)
		{
			const FString Text = Mark.ToString();
			if (Text.StartsWith(Prefix))
			{
				Happened = FMath::Max(Happened, FCString::Atoi(*Text.RightChop(Prefix.Len())));
			}
		}
		return Happened == INDEX_NONE || Today - Happened >= Town->Days;
	}
}

FName EvsRumor::TownFlag(FName RumorId, int32 TownTag)
{
	return FName(*FString::Printf(TEXT("%s%s%s%d"), EvsRumorFlagPrefix, *RumorId.ToString(), EvsRumorTownMark, TownTag));
}

bool EvsRumor::IsTownFlag(FName Flag)
{
	return Flag.ToString().StartsWith(EvsRumorFlagPrefix);
}

void EvsRumor::CollectTownFlags(const FEvsRumorFile& File, TSet<FName>& OutFlags)
{
	for (const FEvsRumorDef& Rumor : File.Rumors)
	{
		for (const FEvsRumorTownDef& Town : Rumor.Towns)
		{
			OutFlags.Add(TownFlag(Rumor.Id, Town.Tag));
		}
	}
}

FName EvsRumor::DayMark(const FEvsRumorFile& File, FName SourceFlag, int32 Day)
{
	const FEvsRumorDef* Rumor = EvsRumorFindBySource(File, SourceFlag);
	return Rumor ? FName(*(EvsRumorDayPrefix(Rumor->Id) + FString::FromInt(Day))) : FName(NAME_None);
}

bool EvsRumor::HasReached(const FEvsRumorFile& File, FName Flag, const TArray<FName>& Marks, int32 Today)
{
	FString Text = Flag.ToString();
	FString RumorId, TagText;
	if (!Text.RemoveFromStart(EvsRumorFlagPrefix) || !Text.Split(EvsRumorTownMark, &RumorId, &TagText) || !TagText.IsNumeric())
	{
		return false;
	}
	const FName Id(*RumorId);
	const FEvsRumorDef* Rumor = File.Rumors.FindByPredicate([Id](const FEvsRumorDef& R) { return R.Id == Id; });
	return Rumor && EvsRumorHasReachedTown(*Rumor, FCString::Atoi(*TagText), Marks, Today);
}

bool EvsRumor::HasReachedService(const FEvsRumorFile& File, FName SourceFlag, FName ServiceId, const TArray<FName>& Marks, int32 Today)
{
	const FEvsRumorDef* Rumor = EvsRumorFindBySource(File, SourceFlag);
	FString Text = ServiceId.ToString();
	const int32 TownTag = Text.RemoveFromStart(TEXT("town")) ? FCString::Atoi(*Text) : 0;	// 「30_inn」の頭の数
	return Rumor && TownTag > 0 ? EvsRumorHasReachedTown(*Rumor, TownTag, Marks, Today) : Marks.Contains(SourceFlag);
}

bool EvsRumor::Validate(const FEvsRumorFile& File, const TArray<FEvsTownFacilityDef>& Towns, TArray<FString>& OutErrors)
{
	const int32 Before = OutErrors.Num();
	TSet<FName> Ids;
	TSet<FName> Sources;
	for (const FEvsRumorDef& Rumor : File.Rumors)
	{
		auto Error = [&OutErrors, &Rumor](const FString& Text) { OutErrors.Add(FString::Printf(TEXT("うわさ「%s」%s"), *Rumor.Id.ToString(), *Text)); };
		const FString IdText = Rumor.Id.IsNone() ? FString() : Rumor.Id.ToString();
		bool bPlain = !IdText.IsEmpty();
		for (const TCHAR C : IdText)
		{
			const TCHAR Lower = FChar::ToLower(C);	// FName は、はじめに使われた大文字・小文字で返すことがある
			bPlain &= Lower >= TEXT('a') && Lower <= TEXT('z');
		}
		if (!bPlain)
		{
			Error(TEXT("の id は、半角の英字だけにしてください"));
		}
		bool bTwice = false;
		Ids.Add(Rumor.Id, &bTwice);
		if (bTwice)
		{
			Error(TEXT("が 2 つあります"));
		}
		if (!Rumor.Flag.ToString().StartsWith(TEXT("story.")) || IsTownFlag(Rumor.Flag))
		{
			Error(TEXT("の flag は、出来事が立てる story. の印にしてください"));
		}
		Sources.Add(Rumor.Flag, &bTwice);
		if (bTwice)
		{
			Error(TEXT("の flag は、ほかのうわさと同じです"));
		}
		if (Rumor.Towns.Num() == 0)
		{
			Error(TEXT("に、伝わる町がありません"));
		}
		TSet<int32> Tags;
		for (const FEvsRumorTownDef& Town : Rumor.Towns)
		{
			if (!Towns.ContainsByPredicate([&Town](const FEvsTownFacilityDef& T) { return T.Tag == Town.Tag && T.Name == Town.Name; }))
			{
				Error(FString::Printf(TEXT("の町「%s」（札 %d）が、towns.json の町と合いません"), *Town.Name, Town.Tag));
			}
			Tags.Add(Town.Tag, &bTwice);
			if (bTwice)
			{
				Error(FString::Printf(TEXT("の町「%s」が 2 つあります"), *Town.Name));
			}
			if (Town.Days < 1 || Town.Days > MaxDays)
			{
				Error(FString::Printf(TEXT("の町「%s」の days は 1〜%d にしてください（いまは %d）"), *Town.Name, MaxDays, Town.Days));
			}
		}
	}
	return OutErrors.Num() == Before;
}

bool EvsRumor::ValidateLinks(const FEvsRumorFile& File, const TSet<FName>& EventFlags, TArray<FString>& OutErrors)
{
	const int32 Before = OutErrors.Num();
	for (const FEvsRumorDef& Rumor : File.Rumors)
	{
		if (!EventFlags.Contains(Rumor.Flag))
		{
			OutErrors.Add(FString::Printf(TEXT("うわさ「%s」の印「%s」を立てるイベントがありません"), *Rumor.Id.ToString(), *Rumor.Flag.ToString()));
		}
	}
	for (const FName Flag : EventFlags)
	{
		if (IsTownFlag(Flag))
		{
			OutErrors.Add(FString::Printf(TEXT("印「%s」は、日を数えて決まるので、イベントで立てられません"), *Flag.ToString()));
		}
	}
	return OutErrors.Num() == Before;
}
