#include "EvsDungeonFoeData.h"
#include "EvsDungeon.h"
#include "EvsDungeonPlacement.h"
#include "EvsGameTypes.h"

FName EvsDungeonFoe::DownFlag(FName Id)
{
	return FName(*FString::Printf(TEXT("foe.down.%s"), *Id.ToString()));
}

bool EvsDungeonFoe::Validate(const FEvsDungeonFoeFile& File, const TArray<FEvsUnitTypeDef>& UnitTypes, const TSet<FString>& PlanKeys, TArray<FString>& OutErrors)
{
	const int32 Before = OutErrors.Num();
	TSet<FName> FoeIds;
	for (const FEvsDungeonFoeDef& Foe : File.Foes)
	{
		const FString Owner = Foe.Id.IsNone() ? FString(TEXT("（ID なし）")) : Foe.Id.ToString();
		auto Error = [&](const FString& Text) { OutErrors.Add(FString::Printf(TEXT("%s の%s"), *Owner, *Text)); };
		bool bAlready = false;
		FoeIds.Add(Foe.Id, &bAlready);
		if (Foe.Id.IsNone() || bAlready)
		{
			Error(TEXT(" id が空か重複しています"));
		}
		if (!PlanKeys.Contains(Foe.Dungeon))
		{
			Error(FString::Printf(TEXT(" dungeon「%s」が world_dungeon_plan.json にありません"), *Foe.Dungeon));
		}
		if (Foe.Spot != TEXT("mid") && Foe.Spot != TEXT("far"))
		{
			Error(FString::Printf(TEXT(" spot「%s」は mid か far にしてください"), *Foe.Spot));
		}
		const FEvsUnitTypeDef* Type = UnitTypes.FindByPredicate([&Foe](const FEvsUnitTypeDef& D) { return D.Id == Foe.Unit; });
		if (!Type || Type->Team != EEvsTeam::Enemy)
		{
			Error(FString::Printf(TEXT("敵の種類「%s」が、unit_types.json の敵にありません"), *Foe.Unit.ToString()));
		}
		if (Foe.NoticeM <= 0.f || (Type && Foe.NoticeM > Type->AggroM))
		{
			Error(FString::Printf(TEXT(" noticeM（%.1f）は、0 より大きく、種類の aggroM 以下にしてください"), Foe.NoticeM));
		}
	}
	return OutErrors.Num() == Before;
}

void EvsDungeonFoe::Resolve(const FEvsDungeonFoeFile& File, const TArray<FEvsWorldDungeon>& Dungeons, TArray<FFoeSpot>& OutSpots, TArray<FString>& OutSkipped)
{
	OutSpots.Reset();
	OutSkipped.Reset();
	for (const FEvsDungeonFoeDef& Foe : File.Foes)
	{
		const FEvsWorldDungeon* Dungeon = Dungeons.FindByPredicate([&Foe](const FEvsWorldDungeon& D) { return D.Key == Foe.Dungeon; });
		FVector2D RoomM;
		if (!Dungeon || !EvsDungeonPlacement::TalkerSpot(Dungeon->Layout, Foe.Spot, RoomM))
		{
			OutSkipped.Add(FString::Printf(TEXT("%s：ダンジョン %s %s"), *Foe.Id.ToString(), *Foe.Dungeon, Dungeon ? TEXT("に部屋が無い") : TEXT("がこの世界に無い")));
			continue;
		}
		FFoeSpot Spot;
		Spot.Def = Foe;
		Spot.DungeonId = Dungeon->Id;
		Spot.PosM = RoomM + Foe.Offset;
		const FIntPoint Cell = EvsDungeon::CellAtM(Dungeon->Layout, Spot.PosM);
		if (EvsDungeon::CellAt(Dungeon->Layout, Cell.X, Cell.Y) != EvsDungeon::Room)
		{
			OutSkipped.Add(FString::Printf(TEXT("%s：列 %d・行 %d は部屋の床ではない"), *Foe.Id.ToString(), Cell.X, Cell.Y));
			continue;
		}
		OutSpots.Add(Spot);
	}
}
