#include "EvsDungeonBossData.h"
#include "EvsChapters.h"
#include "EvsDungeonPlacement.h"
#include "EvsGameTypes.h"

FName EvsDungeonBoss::FormFlag(FName Flag, int32 Form)
{
	return FName(*FString::Printf(TEXT("%s_f%d"), *Flag.ToString(), Form));
}

int32 EvsDungeonBoss::CurrentForm(FName Flag, int32 FormCount, TFunctionRef<bool(FName)> HasFlag)
{
	if (HasFlag(Flag))
	{
		return -1;
	}
	int32 Form = 0;
	while (Form < FormCount - 1 && HasFlag(FormFlag(Flag, Form + 1)))
	{
		++Form;
	}
	return Form;
}

bool EvsDungeonBoss::Validate(const FEvsDungeonBossFile& File, const TArray<FEvsUnitTypeDef>& UnitTypes, const TArray<FEvsItemDef>& Items,
	const TSet<FString>& PlanKeys, const FEvsChapterFile& Chapters, TArray<FString>& OutErrors)
{
	const int32 Before = OutErrors.Num();
	TSet<FName> Ids, Units, Flags;
	TSet<FString> DungeonKeys;
	for (const FEvsDungeonBossDef& Boss : File.Bosses)
	{
		const FString Owner = Boss.Id.IsNone() ? FString(TEXT("（ID なし）")) : Boss.Id.ToString();
		auto Error = [&](const FString& Text) { OutErrors.Add(FString::Printf(TEXT("%s の%s"), *Owner, *Text)); };
		bool bAlready = false;
		Ids.Add(Boss.Id, &bAlready);
		if (Boss.Id.IsNone() || bAlready)
		{
			Error(TEXT(" id が空か重複しています"));
		}
		DungeonKeys.Add(Boss.Dungeon, &bAlready);
		if (Boss.Dungeon.IsEmpty() || bAlready)
		{
			Error(TEXT(" dungeon が空か重複しています（1 つのダンジョンに 1 体）"));
		}
		else if (!PlanKeys.Contains(Boss.Dungeon))
		{
			Error(FString::Printf(TEXT(" dungeon「%s」が world_dungeon_plan.json にありません"), *Boss.Dungeon));
		}
		TArray<FName> Forms = { Boss.Unit };
		Forms.Append(Boss.NextUnits);
		for (const FName Form : Forms)
		{
			const FEvsUnitTypeDef* Type = UnitTypes.FindByPredicate([Form](const FEvsUnitTypeDef& T) { return T.Id == Form; });
			if (!Type || Type->Team != EEvsTeam::Enemy)
			{
				Error(FString::Printf(TEXT("敵の種類「%s」が、unit_types.json の敵にありません"), *Form.ToString()));
			}
			Units.Add(Form, &bAlready);
			if (bAlready)
			{
				Error(FString::Printf(TEXT("敵の種類「%s」を 2 か所で使っています"), *Form.ToString()));
			}
		}
		if (Boss.RewardForm < 0 || Boss.RewardForm > Forms.Num() || (Boss.RewardItem.IsNone() && Boss.RewardForm != 0))
		{
			Error(FString::Printf(TEXT(" rewardForm（%d）が、姿の数か rewardItem と合いません"), Boss.RewardForm));
		}
		if (!Boss.RewardItem.IsNone() && !Items.ContainsByPredicate([&Boss](const FEvsItemDef& I) { return I.Id == Boss.RewardItem; }))
		{
			Error(FString::Printf(TEXT(" rewardItem「%s」が items.json にありません"), *Boss.RewardItem.ToString()));
		}
		FName Chapter;
		int32 Step = 0;
		if (!Boss.From.IsEmpty() && (!EvsChapter::ParseCondition(Boss.From, Chapter, Step) || !EvsChapter::Find(Chapters, Chapter)))
		{
			Error(FString::Printf(TEXT(" from「%s」が読めないか、その章がありません"), *Boss.From));
		}
		if (!Boss.Flag.ToString().StartsWith(TEXT("story.")))
		{
			Error(TEXT(" flag は story. で始めてください"));
		}
		TArray<FName> Marks = { Boss.Flag };
		for (int32 Form = 1; Form < Forms.Num(); ++Form)
		{
			Marks.Add(FormFlag(Boss.Flag, Form));
		}
		for (const FName Mark : Marks)
		{
			Flags.Add(Mark, &bAlready);
			if (bAlready)
			{
				Error(FString::Printf(TEXT("印「%s」が重複しています"), *Mark.ToString()));
			}
		}
	}
	return OutErrors.Num() == Before;
}

void EvsDungeonBoss::Resolve(const FEvsDungeonBossFile& File, const TArray<FEvsWorldDungeon>& Dungeons, TArray<FBossSpot>& OutSpots, TArray<FString>& OutSkipped)
{
	OutSpots.Reset();
	OutSkipped.Reset();
	for (const FEvsDungeonBossDef& Boss : File.Bosses)
	{
		const FEvsWorldDungeon* Dungeon = Dungeons.FindByPredicate([&Boss](const FEvsWorldDungeon& D) { return D.Key == Boss.Dungeon; });
		FBossSpot Spot;
		if (!Dungeon || !EvsDungeonPlacement::TalkerSpot(Dungeon->Layout, TEXT("far"), Spot.CenterM))
		{
			OutSkipped.Add(FString::Printf(TEXT("%s：ダンジョン %s %s"), *Boss.Id.ToString(), *Boss.Dungeon, Dungeon ? TEXT("に部屋が無い") : TEXT("がこの世界に無い")));
			continue;
		}
		Spot.Def = Boss;
		Spot.DungeonId = Dungeon->Id;
		OutSpots.Add(Spot);
	}
}
