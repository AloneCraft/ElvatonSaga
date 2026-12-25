#include "EvsMountainBreak.h"

bool EvsMountainBreak::Validate(const FEvsMountainBreakFile& File, const TSet<FName>& ItemIds, TArray<FString>& OutErrors)
{
	const int32 Before = OutErrors.Num();
	TSet<FName> Ids;
	TSet<FName> UsedFlags;
	for (const FEvsMountainBreakDef& Def : File.Breaks)
	{
		const FString Owner = FString::Printf(TEXT("塞ぐ山 %s"), Def.Id.IsNone() ? TEXT("（ID なし）") : *Def.Id.ToString());
		bool bIdTwice = false;
		Ids.Add(Def.Id, &bIdTwice);
		if (Def.Id.IsNone() || bIdTwice)
		{
			OutErrors.Add(Owner + TEXT(" の id が空か重複しています"));
		}
		if (Def.World.IsEmpty())
		{
			OutErrors.Add(Owner + TEXT(" の world（世界の ID）を書いてください"));
		}
		bool bFlagTwice = false;
		UsedFlags.Add(Def.Flag, &bFlagTwice);
		if (!Def.Flag.ToString().StartsWith(TEXT("story.")) || bFlagTwice)
		{
			OutErrors.Add(Owner + TEXT(" の flag（崩した印）は story. で始め、ほかの山と重ならないようにしてください"));
		}
		for (const FName Need : Def.NeedFlags)
		{
			if (!Need.ToString().StartsWith(TEXT("story.")) || Need == Def.Flag)
			{
				OutErrors.Add(FString::Printf(TEXT("%s の needFlags「%s」は story. で始め、flag と違う印にしてください"), *Owner, *Need.ToString()));
			}
		}
		if (Def.NeedFlags.Num() > 0 && Def.NeedText.TrimStartAndEnd().IsEmpty())
		{
			OutErrors.Add(Owner + TEXT(" は needFlags があるので、needText（断りの文）を書いてください"));
		}
		if (!(Def.UseRadiusM > 0.0))
		{
			OutErrors.Add(Owner + TEXT(" の useRadiusM は 0 より大きくしてください"));
		}
		if (!ItemIds.Contains(Def.Item))
		{
			OutErrors.Add(FString::Printf(TEXT("%s の item「%s」が items.json にありません"), *Owner, *Def.Item.ToString()));
		}
		FName Chapter;
		int32 Number = 0;
		if (!Def.From.IsEmpty() && !Def.From.StartsWith(TEXT("story.")) && !EvsChapter::ParseCondition(Def.From, Chapter, Number))
		{
			OutErrors.Add(FString::Printf(TEXT("%s の from「%s」は chapter:<章>.<手順> か story.<印> にしてください"), *Owner, *Def.From));
		}
		// 場所は、目印と範囲の両方があるか、両方とも無いか。
		if (Def.HasPlace() != (!Def.Talker.IsNone() || Def.Polygon.Num() > 0))
		{
			OutErrors.Add(Owner + TEXT(" の場所は、talker と、3 点以上の polygon を両方書いてください（決まっていなければ両方とも書かない）"));
		}
		for (const FEvsChapterLineDef& Line : Def.Scene)
		{
			if (Line.Text.TrimStartAndEnd().IsEmpty())
			{
				OutErrors.Add(Owner + TEXT(" の scene に、本文（text）の無い行があります"));
			}
			if (!Line.Camera.IsEmpty() || !Line.Mark.IsEmpty())
			{
				OutErrors.Add(Owner + TEXT(" の scene では、camera と mark を使えません（章の町を基準にするため）"));
			}
		}
	}
	return OutErrors.Num() == Before;
}

TArray<const FEvsMountainBreakDef*> EvsMountainBreak::Select(const FEvsMountainBreakFile& File, const FString& WorldId)
{
	TArray<const FEvsMountainBreakDef*> Out;
	for (const FEvsMountainBreakDef& Def : File.Breaks)
	{
		if (Def.World == WorldId && Def.HasPlace())
		{
			Out.Add(&Def);
		}
	}
	return Out;
}

bool EvsMountainBreak::UsesItem(const FEvsMountainBreakFile& File, FName ItemId)
{
	return !ItemId.IsNone() && File.Breaks.ContainsByPredicate([ItemId](const FEvsMountainBreakDef& Def) { return Def.Item == ItemId; });
}

EvsMountainBreak::EUse EvsMountainBreak::CheckUse(const FEvsMountainBreakDef& Def, double DistanceM, bool bInTime, TFunctionRef<bool(FName)> HasFlag)
{
	if (!Def.HasPlace() || DistanceM > Def.UseRadiusM || !bInTime || HasFlag(Def.Flag))
	{
		return EUse::Nothing;
	}
	for (const FName Need : Def.NeedFlags)
	{
		if (!HasFlag(Need))
		{
			return EUse::NeedPeople;
		}
	}
	return EUse::Ready;
}
