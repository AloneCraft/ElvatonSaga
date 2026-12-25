#include "EvsDungeonChestData.h"
#include "EvsDungeonBossData.h"
#include "EvsDungeonPlacement.h"
#include "EvsGameRules.h"

bool EvsDungeonChest::Validate(const FEvsDungeonChestFile& File, const TArray<FEvsItemDef>& Items, const TSet<FString>& PlanKeys, const FEvsDungeonBossFile& Bosses, TArray<FString>& OutErrors)
{
	const int32 Before = OutErrors.Num();
	TArray<FEvsChestDef> Plain;
	for (const FEvsDungeonChestDef& Chest : File.Chests)
	{
		auto Error = [&](const FString& Text) { OutErrors.Add(FString::Printf(TEXT("宝箱 %s の%s"), *Chest.Id.ToString(), *Text)); };
		if (Chest.Id.ToString().StartsWith(TEXT("CHS-")))
		{
			Error(TEXT(" id は CHS- で始められません（世界の文書の宝箱の名前）"));
		}
		if (!PlanKeys.Contains(Chest.Dungeon))
		{
			Error(FString::Printf(TEXT(" dungeon「%s」が world_dungeon_plan.json にありません"), *Chest.Dungeon));
		}
		if (Chest.Spot != TEXT("entrance") && Chest.Spot != TEXT("mid") && Chest.Spot != TEXT("far"))
		{
			Error(FString::Printf(TEXT(" spot「%s」は entrance・mid・far のどれかにしてください"), *Chest.Spot));
		}
		// 書き間違えた印は立つことが無く、箱が永遠に開かない。
		if (!Chest.OpenFlag.IsNone() && !Bosses.Bosses.ContainsByPredicate([&Chest](const FEvsDungeonBossDef& B) { return B.Flag == Chest.OpenFlag && B.Dungeon == Chest.Dungeon; }))
		{
			Error(FString::Printf(TEXT(" openFlag「%s」は、同じダンジョンのボスを倒した印ではありません"), *Chest.OpenFlag.ToString()));
		}
		FEvsChestDef Def;
		Def.Id = Chest.Id;
		Def.Items = Chest.Items;
		Plain.Add(Def);
	}
	TSet<FName> ItemIds;
	for (const FEvsItemDef& Item : Items)
	{
		ItemIds.Add(Item.Id);
	}
	TArray<FString> ChestErrors;
	EvsChest::Validate(Plain, ItemIds, ChestErrors);
	for (const FString& Text : ChestErrors)
	{
		OutErrors.Add(Text.Replace(TEXT("scenario_minimal.json: "), TEXT("")));	// 仮の場面の箱と同じ検査なので、頭のファイル名を外す
	}
	for (const FEvsDungeonChestHideDef& Hide : File.Hide)
	{
		if (!PlanKeys.Contains(Hide.Dungeon))
		{
			OutErrors.Add(FString::Printf(TEXT("hide の dungeon「%s」が world_dungeon_plan.json にありません"), *Hide.Dungeon));
		}
	}
	return OutErrors.Num() == Before;
}

void EvsDungeonChest::Resolve(const FEvsDungeonChestFile& File, const TArray<FEvsWorldDungeon>& Dungeons, const FVector2D& ScenarioOrigin,
	TArray<FEvsChestDef>& OutChests, TArray<FString>& OutHidden, TArray<FString>& OutWarnings)
{
	OutChests.Reset();
	OutHidden.Reset();
	OutWarnings.Reset();
	auto FindDungeon = [&Dungeons](const FString& Key) { return Dungeons.FindByPredicate([&Key](const FEvsWorldDungeon& D) { return D.Key == Key; }); };
	for (const FEvsDungeonChestDef& Chest : File.Chests)
	{
		const FEvsWorldDungeon* Dungeon = FindDungeon(Chest.Dungeon);
		if (!Dungeon)
		{
			// ダンジョンの無い世界はふつうにあるので、警告にしない（ボスと同じ）。
			UE_LOG(LogEvsGame, Display, TEXT("宝箱 %s を置きません：ダンジョン %s がこの世界に無い"), *Chest.Id.ToString(), *Chest.Dungeon);
			continue;
		}
		FVector2D RoomM;
		if (!EvsDungeonPlacement::TalkerSpot(Dungeon->Layout, Chest.Spot, RoomM))
		{
			OutWarnings.Add(FString::Printf(TEXT("宝箱 %s を出しません：ダンジョン %s に点「%s」がありません"), *Chest.Id.ToString(), *Chest.Dungeon, *Chest.Spot));
			continue;
		}
		FVector2D AtM = RoomM + Chest.Offset;
		const FIntPoint Cell = EvsDungeon::CellAtM(Dungeon->Layout, AtM);
		if (EvsDungeon::CellAt(Dungeon->Layout, Cell.X, Cell.Y) != EvsDungeon::Room)
		{
			OutWarnings.Add(FString::Printf(TEXT("宝箱 %s の置き先が床ではないので、部屋の点に出します（ダンジョン %s）"), *Chest.Id.ToString(), *Chest.Dungeon));
			AtM = RoomM;
		}
		FEvsChestDef Def;
		Def.Id = Chest.Id;
		Def.Location = AtM - ScenarioOrigin;
		Def.Items = Chest.Items;
		Def.OpenFlag = Chest.OpenFlag;
		OutChests.Add(Def);
	}
	for (const FEvsDungeonChestHideDef& Hide : File.Hide)
	{
		const FEvsWorldDungeon* Dungeon = FindDungeon(Hide.Dungeon);
		if (!Dungeon)
		{
			continue;
		}
		for (const FString& Id : Hide.Chests)
		{
			const FEvsWorldChest* Old = Dungeon->Chests.FindByPredicate([&Id](const FEvsWorldChest& C) { return C.Id == Id; });
			if (!Old)
			{
				OutWarnings.Add(FString::Printf(TEXT("隠す宝箱 %s がダンジョン %s にありません（作り直しで名前が変わったかもしれません）"), *Id, *Hide.Dungeon));
			}
			else if (Old->Items.ContainsByPredicate([](const FEvsWorldChestItem& I) { return I.Item == TEXT("tool_kagi"); }))
			{
				OutWarnings.Add(FString::Printf(TEXT("宝箱 %s は鍵が入っているので隠しません（隠すと奥へ行けなくなる）"), *Id));
			}
			else
			{
				OutHidden.Add(Id);
			}
		}
	}
}
