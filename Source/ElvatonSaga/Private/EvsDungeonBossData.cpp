#include "EvsDungeonBossData.h"

#include "EvsChapters.h"
#include "EvsDungeon.h"
#include "EvsDungeonPlacement.h"
#include "EvsGameTypes.h"
#include "EvsWorldDoc.h"

namespace
{
	// ボスの立つマス。FarCell は、いちばん遠い部屋の人や宝箱の立つマス（出口のマスが部屋の真ん中なら、その隣）。
	// そのままでは宝箱と重なるので、真ん中の出口のマスに立つ。出口が外へ抜けるダンジョン（DEC-333）では、戦っている間に
	// 主人公が出口を踏まないよう、出口の斜め隣（部屋の角）に立つ。
	FIntPoint EvsDungeonBossCell(const FEvsWorldDungeon& Dungeon, const FIntPoint& FarCell)
	{
		for (const FIntPoint& Side : { FIntPoint(0, 1), FIntPoint(-1, 0), FIntPoint(0, -1), FIntPoint(1, 0) })
		{
			const FIntPoint Exit = FarCell + Side;
			if (EvsDungeon::CellAt(Dungeon.Layout, Exit.X, Exit.Y) != EvsDungeon::Exit)
			{
				continue;
			}
			if (!Dungeon.bHasExitTo)
			{
				return Exit;
			}
			for (const FIntPoint& Corner : { FIntPoint(-1, -1), FIntPoint(1, -1), FIntPoint(-1, 1), FIntPoint(1, 1) })
			{
				const FIntPoint Cell = Exit + Corner;
				if (EvsDungeon::CellAt(Dungeon.Layout, Cell.X, Cell.Y) == EvsDungeon::Room)
				{
					return Cell;
				}
			}
		}
		return FarCell;
	}
}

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
	while (Form + 1 < FormCount && HasFlag(FormFlag(Flag, Form + 1)))
	{
		++Form;
	}
	return Form;
}

void EvsDungeonBoss::CollectFlags(const FEvsDungeonBossFile& File, TSet<FName>& OutFlags)
{
	for (const FEvsDungeonBossDef& Boss : File.Bosses)
	{
		OutFlags.Add(Boss.Flag);
		for (int32 Form = 1; Form < Boss.FormCount(); ++Form)
		{
			OutFlags.Add(FormFlag(Boss.Flag, Form));
		}
	}
}

bool EvsDungeonBoss::Validate(const FEvsDungeonBossFile& File, const TArray<FEvsUnitTypeDef>& UnitTypes, const TArray<FEvsItemDef>& Items, const TSet<FString>& PlanKeys, const FEvsChapterFile& Chapters, TArray<FString>& OutErrors)
{
	const int32 Before = OutErrors.Num();
	TSet<FName> Ids, Used, Flags;
	TSet<FString> DungeonKeys;
	// ほかの仕組みが立てる印（倒したら二度と出ない敵・章の敵と筋）と重なると、倒していないのに出なくなる。
	EvsChapter::CollectAutoFlags(Chapters, Flags);
	for (const FEvsUnitTypeDef& Type : UnitTypes)
	{
		if (!Type.DefeatFlag.IsNone())
		{
			Flags.Add(Type.DefeatFlag);
		}
	}
	for (const FEvsDungeonBossDef& Boss : File.Bosses)
	{
		const FString Owner = Boss.Id.IsNone() ? FString(TEXT("ボス（ID なし）")) : TEXT("ボス ") + Boss.Id.ToString();
		bool bTwice = false;
		Ids.Add(Boss.Id, &bTwice);
		if (Boss.Id.IsNone() || bTwice)
		{
			OutErrors.Add(Owner + TEXT(" の id が空か重複しています"));
		}
		DungeonKeys.Add(Boss.Dungeon, &bTwice);
		if (bTwice || !PlanKeys.Contains(Boss.Dungeon))
		{
			OutErrors.Add(FString::Printf(TEXT("%s の dungeon「%s」は、world_dungeon_plan.json にあるダンジョンを、重ならないように書いてください"), *Owner, *Boss.Dungeon));
		}
		for (int32 Form = 0; Form < Boss.FormCount(); ++Form)
		{
			const FName Unit = Boss.UnitOf(Form);
			const FEvsUnitTypeDef* Type = UnitTypes.FindByPredicate([Unit](const FEvsUnitTypeDef& T) { return T.Id == Unit; });
			if (!Type || Type->Team != EEvsTeam::Enemy || !Type->DefeatFlag.IsNone())
			{
				OutErrors.Add(FString::Printf(TEXT("%s の姿 %d の種類「%s」が unit_types.json の敵にないか、倒すと立つ印（defeatFlag）を別に持っています"), *Owner, Form + 1, *Unit.ToString()));
			}
			Used.Add(Unit, &bTwice);
			if (bTwice)
			{
				OutErrors.Add(FString::Printf(TEXT("%s の姿 %d の種類「%s」は、ほかのボスか姿で使っています"), *Owner, Form + 1, *Unit.ToString()));
			}
		}
		if (!Boss.From.IsEmpty())
		{
			FName ChapterId;
			int32 Number = 0;
			const FEvsChapterDef* Chapter = EvsChapter::ParseCondition(Boss.From, ChapterId, Number) ? EvsChapter::Find(Chapters, ChapterId) : nullptr;
			if (!Chapter || Number > Chapter->Steps.Num() + 1)
			{
				OutErrors.Add(FString::Printf(TEXT("%s の from「%s」の章か手順の番号がありません（chapter:<章>.<1〜手順の数+1>）"), *Owner, *Boss.From));
			}
		}
		if (!Boss.Flag.ToString().StartsWith(TEXT("story.")))
		{
			OutErrors.Add(FString::Printf(TEXT("%s の flag「%s」は story. で始めてください"), *Owner, *Boss.Flag.ToString()));
		}
		for (int32 Form = 1; Form <= Boss.FormCount(); ++Form)
		{
			const FName Flag = Form == Boss.FormCount() ? Boss.Flag : FormFlag(Boss.Flag, Form);
			Flags.Add(Flag, &bTwice);
			if (bTwice)
			{
				OutErrors.Add(FString::Printf(TEXT("%s の印「%s」は、ほかで使っています"), *Owner, *Flag.ToString()));
			}
		}
		if (!Boss.RewardItem.IsNone() && !Items.ContainsByPredicate([&Boss](const FEvsItemDef& I) { return I.Id == Boss.RewardItem; }))
		{
			OutErrors.Add(FString::Printf(TEXT("%s の rewardItem「%s」が items.json にありません"), *Owner, *Boss.RewardItem.ToString()));
		}
		if (Boss.RewardForm < 0 || Boss.RewardForm > Boss.FormCount() || (Boss.RewardItem.IsNone() && Boss.RewardForm != 0))
		{
			OutErrors.Add(FString::Printf(TEXT("%s の rewardForm は、rewardItem があるときだけ、0〜%d にしてください（いまは %d）"), *Owner, Boss.FormCount(), Boss.RewardForm));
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
			OutSkipped.Add(FString::Printf(TEXT("ボス %s：ダンジョン %s が%s"), *Boss.Id.ToString(), *Boss.Dungeon, Dungeon ? TEXT("部屋を持っていません") : TEXT("この世界にありません")));
			continue;
		}
		Spot.CenterM = EvsDungeon::CellCenterM(Dungeon->Layout, EvsDungeonBossCell(*Dungeon, EvsDungeon::CellAtM(Dungeon->Layout, Spot.CenterM)));
		Spot.Def = Boss;
		Spot.DungeonId = Dungeon->Id;
		OutSpots.Add(MoveTemp(Spot));
	}
}
