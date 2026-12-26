#include "EvsGameSubsystems.h"
#include "EvsBenchPlan.h"
#include "EvsCinematic.h"
#include "EvsGridSubsystem.h"
#include "EvsMenuGrid.h"
#include "EvsDungeonPlacement.h"
#include "EvsUnitSubsystem.h"
#include "EvsGameRules.h"
#include "EvsGameFramework.h"
#include "EvsReviewChecks.h"
#include "Engine/World.h"
#include "JsonObjectConverter.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "HAL/FileManager.h"
#include "Engine/GameInstance.h"
#include "Engine/Engine.h"
#include "Components/AudioComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundWaveProcedural.h"
#include "Sound/SoundWave.h"
#include "Misc/PackageName.h"

namespace
{
	template <typename StructType>
	bool ReadJsonFile(const FString& Path, StructType& Out, TArray<FString>& OutErrors)
	{
		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *Path))
		{
			OutErrors.Add(FString::Printf(TEXT("読めません: %s"), *Path));
			return false;
		}
		if (!FJsonObjectConverter::JsonObjectStringToUStruct(Text, &Out, 0, 0))
		{
			OutErrors.Add(FString::Printf(TEXT("JSON として解釈できません: %s"), *Path));
			return false;
		}
		return true;
	}
}

// ---------------- FEvsMasterData ----------------

bool FEvsMasterData::LoadFrom(const FString& Directory, TArray<FString>& OutErrors)
{
	const int32 ErrorsBefore = OutErrors.Num();
	FEvsItemFile ItemFile;
	FEvsUnitTypeFile TypeFile;
	FEvsPeopleFile PeopleFile;
	FEvsQuestFile QuestFile;
	FEvsBehaviorFile BehaviorFile;
	FEvsScenarioDef ScenarioDef;
	FEvsBattleTalkFile TalkFile;
	FEvsSpellFile SpellFile;
	FEvsHeroLevelFile HeroLevelFile;
	FEvsMercRankFile MercRankFile;
	FEvsAudioFile AudioFile;
	ReadJsonFile(Directory / TEXT("hero_level.json"), HeroLevelFile, OutErrors);
	ReadJsonFile(Directory / TEXT("mercenary_ranks.json"), MercRankFile, OutErrors);
	ReadJsonFile(Directory / TEXT("items.json"), ItemFile, OutErrors);
	ReadJsonFile(Directory / TEXT("audio.json"), AudioFile, OutErrors);
	ReadJsonFile(Directory / TEXT("spells.json"), SpellFile, OutErrors);
	ReadJsonFile(Directory / TEXT("battle_talk.json"), TalkFile, OutErrors);
	ReadJsonFile(Directory / TEXT("unit_types.json"), TypeFile, OutErrors);
	ReadJsonFile(Directory / TEXT("people.json"), PeopleFile, OutErrors);
	ReadJsonFile(Directory / TEXT("quests.json"), QuestFile, OutErrors);
	ReadJsonFile(Directory / TEXT("behaviors.json"), BehaviorFile, OutErrors);
	ReadJsonFile(Directory / TEXT("scenario_minimal.json"), ScenarioDef, OutErrors);
	FEvsChapterFile ChapterFile;
	if (ReadJsonFile(Directory / TEXT("chapters.json"), ChapterFile, OutErrors))
	{
		EvsChapter::Validate(ChapterFile, {}, OutErrors);
	}
	// 町ごとの施設と品ぞろえ。無くてもよい（無ければ、世界のレベルでも仮の場面の施設のまま）。あるのに読めないときは断る。
	FEvsTownFile TownFile;
	if (FPaths::FileExists(Directory / TEXT("towns.json")))
	{
		ReadJsonFile(Directory / TEXT("towns.json"), TownFile, OutErrors);
	}
	// 足場の悪い所（ぬかるみ・岩場）。無くてもよい（無ければ、どこも足場は悪くない）。あるのに読めない・形が誤っているときは断る。
	FEvsFootingFile FootingFile;
	if (FPaths::FileExists(Directory / TEXT("footing_areas.json")))
	{
		ReadJsonFile(Directory / TEXT("footing_areas.json"), FootingFile, OutErrors);
	}
	// 説明書の地形（流砂・霧の海。DEC-327）。無くてもよい。あるのに読めない・形が誤っているときは断る。
	FEvsSpecialTerrainFile SpecialFile;
	if (FPaths::FileExists(Directory / TEXT("special_terrain.json")))
	{
		ReadJsonFile(Directory / TEXT("special_terrain.json"), SpecialFile, OutErrors);
	}
	// 時の門（DEC-358）。表が無ければ門は無い。
	FEvsTimeGateFile GateFile;
	if (FPaths::FileExists(Directory / TEXT("time_gates.json")))
	{
		ReadJsonFile(Directory / TEXT("time_gates.json"), GateFile, OutErrors);
	}
	// 塞ぐ山（DEC-406〜408）。表が無ければ塞ぐ山は無い。
	FEvsMountainBreakFile MountainFile;
	if (FPaths::FileExists(Directory / TEXT("mountain_breaks.json")))
	{
		ReadJsonFile(Directory / TEXT("mountain_breaks.json"), MountainFile, OutErrors);
	}
	// ユリア島（DEC-488）。表が無ければ島の仕掛けは無い。
	FEvsYuriaIslandFile IslandFile;
	if (FPaths::FileExists(Directory / TEXT("yuria_island.json")))
	{
		ReadJsonFile(Directory / TEXT("yuria_island.json"), IslandFile, OutErrors);
	}
	// ダンジョンの奥のボス（DEC-355(3)）。表が無ければボスはいない。
	FEvsDungeonBossFile BossFile;
	if (FPaths::FileExists(Directory / TEXT("dungeon_bosses.json")))
	{
		ReadJsonFile(Directory / TEXT("dungeon_bosses.json"), BossFile, OutErrors);
	}
	// ダンジョンに 1 体だけ置く強敵（DEC-397(6)）。表が無ければいない。
	FEvsDungeonFoeFile DungeonFoeFile;
	if (FPaths::FileExists(Directory / TEXT("dungeon_foes.json")))
	{
		ReadJsonFile(Directory / TEXT("dungeon_foes.json"), DungeonFoeFile, OutErrors);
	}
	// ダンジョンに足す宝箱（DEC-398・399）。表が無ければ足さない。
	FEvsDungeonChestFile DungeonChestFile;
	if (FPaths::FileExists(Directory / TEXT("dungeon_chests.json")))
	{
		ReadJsonFile(Directory / TEXT("dungeon_chests.json"), DungeonChestFile, OutErrors);
	}
	// 読む品の本文。表が無ければ、読める品は無い。
	FEvsBookFile BookFile;
	if (FPaths::FileExists(Directory / TEXT("books.json")))
	{
		ReadJsonFile(Directory / TEXT("books.json"), BookFile, OutErrors);
	}
	// うわさが町へ伝わる日数（DEC-433）。表が無ければ、うわさは無い。
	FEvsRumorFile RumorFile;
	if (FPaths::FileExists(Directory / TEXT("rumors.json")))
	{
		ReadJsonFile(Directory / TEXT("rumors.json"), RumorFile, OutErrors);
	}
	TSet<FString> PlanKeys;
	// ダンジョンの溶岩と地底湖（DEC-327）。置き方の表が無ければ無し。読めないときは断る。
	TMap<FString, TArray<FIntPoint>> LavaCells;
	TMap<FString, TArray<FIntPoint>> LakeCells;
	if (FPaths::FileExists(Directory / TEXT("world_dungeon_plan.json")))
	{
		FEvsDungeonPlacementRules PlanRules;
		FString PlanError;
		if (!EvsDungeonPlacement::ReadRules(Directory / TEXT("world_dungeon_plan.json"), PlanRules, PlanError))
		{
			OutErrors.Add(FString::Printf(TEXT("world_dungeon_plan.json: %s"), *PlanError));
		}
		for (const FEvsDungeonPlanEntry& Entry : PlanRules.Dungeons)
		{
			PlanKeys.Add(Entry.Key);
			if (Entry.Lava.Num() > 0)
			{
				LavaCells.Add(Entry.Key, Entry.Lava);
			}
			if (Entry.UnderLake.Num() > 0)
			{
				LakeCells.Add(Entry.Key, Entry.UnderLake);
			}
		}
	}
	// 仮の場面のダンジョンの並び。読めない・成り立たない（入口から出口へ届かないなど）・ID が合わないものは断る。
	TArray<FEvsDungeonLayout> DungeonLayouts;
	for (const FEvsScenarioDungeonDef& Def : ScenarioDef.Dungeons)
	{
		FEvsDungeonLayout& Layout = DungeonLayouts.AddDefaulted_GetRef();
		const FString Path = Directory / TEXT("dungeons") / Def.File;
		if (Def.Id.IsNone() || Def.File.IsEmpty())
		{
			OutErrors.Add(TEXT("scenario_minimal.json: ダンジョンに id と file が要ります"));
			continue;
		}
		if (!ReadJsonFile(Path, Layout, OutErrors))
		{
			continue;
		}
		if (Layout.Id != Def.Id.ToString())
		{
			OutErrors.Add(FString::Printf(TEXT("dungeons/%s: id「%s」が scenario_minimal.json の「%s」と合いません"), *Def.File, *Layout.Id, *Def.Id.ToString()));
		}
		for (const FString& Error : EvsDungeon::Check(Layout).Errors)
		{
			OutErrors.Add(FString::Printf(TEXT("dungeons/%s: %s"), *Def.File, *Error));
		}
	}
	if (OutErrors.Num() != ErrorsBefore)
	{
		return false;
	}

	Items = MoveTemp(ItemFile.Items);
	UnitTypes = MoveTemp(TypeFile.Types);
	People = MoveTemp(PeopleFile.People);
	Quests = MoveTemp(QuestFile.Quests);
	Behaviors = MoveTemp(BehaviorFile.Programs);
	Scenario = MoveTemp(ScenarioDef);
	Chapters = MoveTemp(ChapterFile);
	Dungeons = MoveTemp(DungeonLayouts);
	Towns = MoveTemp(TownFile);
	Footing = MoveTemp(FootingFile);
	SpecialTerrain = MoveTemp(SpecialFile);
	DungeonLava = MoveTemp(LavaCells);
	DungeonLake = MoveTemp(LakeCells);
	TimeGates = MoveTemp(GateFile);
	MountainBreaks = MoveTemp(MountainFile);
	YuriaIsland = MoveTemp(IslandFile);
	DungeonBosses = MoveTemp(BossFile);
	DungeonChests = MoveTemp(DungeonChestFile);
	DungeonFoes = MoveTemp(DungeonFoeFile);
	Books = MoveTemp(BookFile);
	Rumors = MoveTemp(RumorFile);
	DungeonPlanKeys = MoveTemp(PlanKeys);
	BattleTalk = MoveTemp(TalkFile);
	Spells = MoveTemp(SpellFile.Spells);
	Audio = MoveTemp(AudioFile);
	EvsAudio::Validate(Audio, OutErrors);
	Growth.HeroLevelFirstExp = MoveTemp(HeroLevelFile.LevelFirstExp);
	Growth.MercExpCap = MercRankFile.ExpCap;
	Growth.MercRanks = MoveTemp(MercRankFile.Ranks);
	// 成長の表の検査：足りないものを黙って補わない。
	if (Growth.HeroLevelFirstExp.Num() != EvsGrowth::MaxLevel)
	{
		OutErrors.Add(FString::Printf(TEXT("hero_level.json: levelFirstExp は %d 個（レベル 1〜%d）にしてください（いまは %d 個）"), EvsGrowth::MaxLevel, EvsGrowth::MaxLevel, Growth.HeroLevelFirstExp.Num()));
	}
	for (int32 Index = 0; Index < Growth.HeroLevelFirstExp.Num(); ++Index)
	{
		if (Growth.HeroLevelFirstExp[Index] <= (Index == 0 ? 0 : Growth.HeroLevelFirstExp[Index - 1]) || Growth.HeroLevelFirstExp[Index] > EvsGrowth::MaxExp)
		{
			OutErrors.Add(FString::Printf(TEXT("hero_level.json: levelFirstExp[%d] は、前より大きく %d 以下の値にしてください"), Index, EvsGrowth::MaxExp));
			break;
		}
	}
	if (Growth.MercRanks.Num() != EvsGrowth::MaxRank)
	{
		OutErrors.Add(FString::Printf(TEXT("mercenary_ranks.json: ranks は %d 個にしてください（いまは %d 個）"), EvsGrowth::MaxRank, Growth.MercRanks.Num()));
	}
	for (int32 Index = 0; Index < Growth.MercRanks.Num(); ++Index)
	{
		const FEvsMercRankDef& Rank = Growth.MercRanks[Index];
		const bool bBadOrder = Rank.Rank != Index + 1 || (Index == 0 ? Rank.MinExp != 0 : Rank.MinExp <= Growth.MercRanks[Index - 1].MinExp);
		const bool bBadHire = Rank.HirePrice < 0 || (Rank.HirePrice > 0 && (Rank.HireStartExp < Rank.MinExp || (Index + 1 < Growth.MercRanks.Num() && Rank.HireStartExp >= Growth.MercRanks[Index + 1].MinExp)));
		if (bBadOrder || bBadHire || Rank.Hp <= 0.f || Rank.Name.IsEmpty())
		{
			OutErrors.Add(FString::Printf(TEXT("mercenary_ranks.json: 階級 %d の値が正しくありません（階級は 1 から順に、経験値の下限は増える一方、雇える階級の始めの経験値はその階級の内）"), Index + 1));
			break;
		}
	}
	if (Growth.MercRanks.Num() > 0 && Growth.MercExpCap < Growth.MercRanks.Last().MinExp)
	{
		OutErrors.Add(TEXT("mercenary_ranks.json: expCap は、最上の階級の下限以上にしてください"));
	}
	TSet<FName> SpellIds;
	for (const FEvsSpellDef& Spell : Spells)
	{
		bool bAlready = false;
		SpellIds.Add(Spell.Id, &bAlready);
		if (Spell.Id.IsNone() || bAlready || (Spell.Power <= 0.f && Spell.Status == EEvsStatusKind::None && Spell.Travel.IsNone()))
		{
			OutErrors.Add(FString::Printf(TEXT("spells.json: %s の ID が空か重複しているか、威力も状態異常も移動もありません"), *Spell.Id.ToString()));
		}
		if (!Spell.Travel.IsNone() && Spell.Travel != FName(TEXT("Fly")) && Spell.Travel != FName(TEXT("Step")) && Spell.Travel != FName(TEXT("Through")))
		{
			OutErrors.Add(FString::Printf(TEXT("spells.json: %s の移動（travel）は Fly・Step・Through だけ使えます（いまは「%s」）"), *Spell.Id.ToString(), *Spell.Travel.ToString()));
		}
	}
	for (const FEvsUnitTypeDef& Type : UnitTypes)
	{
		if (Type.Spells.Num() > FEvsSpellFragment::MaxSlots)
		{
			OutErrors.Add(FString::Printf(TEXT("unit_types.json: %s の魔法は %d つまでです"), *Type.Id.ToString(), FEvsSpellFragment::MaxSlots));
		}
		for (const FName SpellId : Type.Spells)
		{
			if (!SpellIds.Contains(SpellId))
			{
				OutErrors.Add(FString::Printf(TEXT("unit_types.json: %s の魔法「%s」が spells.json にありません"), *Type.Id.ToString(), *SpellId.ToString()));
			}
		}
	}
	for (const FEvsBehaviorProgram& Program : Behaviors)
	{
		for (const FEvsBehaviorBlock& Block : Program.Blocks)
		{
			if (!Block.Spell.IsNone() && !SpellIds.Contains(Block.Spell))
			{
				OutErrors.Add(FString::Printf(TEXT("behaviors.json: %s の魔法「%s」が spells.json にありません"), *Program.Name, *Block.Spell.ToString()));
			}
		}
	}
	for (const FEvsUnitTypeDef& Type : UnitTypes)
	{
		if (!Type.VisualShape.IsEmpty() && Type.VisualShape != TEXT("Cube") && Type.VisualShape != TEXT("Sphere") && Type.VisualShape != TEXT("Cylinder") && Type.VisualShape != TEXT("Cone"))
		{
			OutErrors.Add(FString::Printf(TEXT("unit_types.json: %s の見た目の形「%s」は Cube・Sphere・Cylinder・Cone のどれかにしてください"), *Type.Id.ToString(), *Type.VisualShape));
		}
		if (!Type.VisualModel.IsEmpty() && (Type.VisualShape.IsEmpty() || Type.VisualModelHeightM <= 0.f || !FPackageName::DoesPackageExist(Type.VisualModel)))
		{
			OutErrors.Add(FString::Printf(TEXT("unit_types.json: %s の専用のモデル「%s」は、素材が無いか、代わりの形（visualShape）か高さ（visualModelHeightM）が決まっていません"), *Type.Id.ToString(), *Type.VisualModel));
		}
	}
	if (BattleTalk.Common.Num() == 0)
	{
		OutErrors.Add(TEXT("battle_talk.json: 誰に話しても出る台詞（common）が 1 つもありません"));
	}

	// 参照の整合を確かめる。足りないものを黙って補わない。
	TSet<FName> ItemIds;
	for (const FEvsItemDef& Item : Items)
	{
		bool bAlready = false;
		ItemIds.Add(Item.Id, &bAlready);
		if (Item.Id.IsNone() || bAlready)
		{
			OutErrors.Add(FString::Printf(TEXT("items.json: ID が空か重複しています: %s"), *Item.Id.ToString()));
		}
		if (Item.Kind == EEvsItemKind::Ball && Item.BallDamage <= 0.f)
		{
			OutErrors.Add(FString::Printf(TEXT("items.json: たま %s の被害（ballDamage）が 0 以下です"), *Item.Id.ToString()));
		}
		EvsItemCheck::Effects(Item, OutErrors);
		if (Item.CharmDamage < 0.f || Item.CharmRadiusM < 0.f || (Item.CharmDamage > 0.f && Item.CharmRadiusM <= 0.f))
		{
			OutErrors.Add(FString::Printf(TEXT("items.json: %s の大技の被害（charmDamage）と半径（charmRadiusM）が正しくありません（被害があるなら半径も 0 より大きく）"), *Item.Id.ToString()));
		}
		if (!Item.GrantsTravel.IsNone() && !Spells.ContainsByPredicate([&Item](const FEvsSpellDef& S) { return S.Travel == Item.GrantsTravel; }))
		{
			OutErrors.Add(FString::Printf(TEXT("items.json: %s の移動の魔法（grantsTravel）「%s」に当たる魔法が spells.json にありません"), *Item.Id.ToString(), *Item.GrantsTravel.ToString()));
		}
		if (!Item.LearnSpell.IsNone() && !SpellIds.Contains(Item.LearnSpell))
		{
			OutErrors.Add(FString::Printf(TEXT("items.json: %s の覚える魔法「%s」が spells.json にありません"), *Item.Id.ToString(), *Item.LearnSpell.ToString()));
		}
	}
	TSet<FString> BehaviorNames;
	for (const FEvsBehaviorProgram& Program : Behaviors)
	{
		bool bAlready = false;
		BehaviorNames.Add(Program.Name, &bAlready);
		if (Program.Name.IsEmpty() || bAlready)
		{
			// 名前が重なると、人物の側（名前で置き換える）と編集画面の側（並びのまま）で数がずれる。
			OutErrors.Add(FString::Printf(TEXT("behaviors.json: 行動プログラムの名前「%s」が空か重複しています"), *Program.Name));
		}
		FEvsCompiledProgram Compiled;
		TArray<FString> CompileErrors;
		EvsBehavior::Compile(Program, Compiled, CompileErrors);
		for (const FString& CompileError : CompileErrors)
		{
			OutErrors.Add(TEXT("behaviors.json: ") + CompileError);
		}
	}
	TSet<FName> TypeIds;
	TSet<FName> DefeatFlags;
	for (const FEvsUnitTypeDef& Type : UnitTypes)
	{
		if (!Type.DefeatFlag.IsNone())
		{
			bool bSameFlag = false;
			DefeatFlags.Add(Type.DefeatFlag, &bSameFlag);
			if (bSameFlag || Type.Team != EEvsTeam::Enemy || !Type.DefeatFlag.ToString().StartsWith(TEXT("story.")))
			{
				OutErrors.Add(FString::Printf(TEXT("unit_types.json: %s の倒すと立つ印（defeatFlag）「%s」は、敵だけに、story. で始まる重ならない名前で書いてください"), *Type.Id.ToString(), *Type.DefeatFlag.ToString()));
			}
		}
		bool bAlready = false;
		TypeIds.Add(Type.Id, &bAlready);
		if (Type.Id.IsNone() || bAlready)
		{
			OutErrors.Add(FString::Printf(TEXT("unit_types.json: ID が空か重複しています: %s"), *Type.Id.ToString()));
		}
		if (!Type.Behavior.IsEmpty() && !BehaviorNames.Contains(Type.Behavior))
		{
			OutErrors.Add(FString::Printf(TEXT("unit_types.json: %s の行動プログラム「%s」がありません"), *Type.Id.ToString(), *Type.Behavior));
		}
		if (Type.MaxHp <= 0.f || Type.SpeedM < 0.f || Type.RadiusM <= 0.f || Type.IntervalSec <= 0.f)
		{
			OutErrors.Add(FString::Printf(TEXT("unit_types.json: %s の数値が正しくありません"), *Type.Id.ToString()));
		}
		if (Type.ResistMagic < 0.f)
		{
			OutErrors.Add(FString::Printf(TEXT("unit_types.json: %s の魔法の耐性（resistMagic）は 0 以上にしてください"), *Type.Id.ToString()));
		}
		// 説明書にある敵の性質（仕様書 05.07.04）の値の検査。
		if (Type.WalkSpeedScale <= 0.f || Type.IntervalScale <= 0.f || Type.DealtDamageScale <= 0.f || Type.AggroKeepScale < 1.f
			|| Type.StillAggroScale < 0.f || Type.StillAggroScale > 1.f || Type.DefenseEffectScale < 0.f || Type.DefenseEffectScale > 1.f
			|| Type.BackDamageScale < 0.f || Type.LeashM < 0.f || Type.HiddenRevealM < 0.f || Type.SoundRangeM < 0.f || Type.SpellStartM < 0.f
			|| Type.SpellAttack < 0.f || Type.SpellIntervalSec < 0.f
			|| Type.EyeShotRangeM < 0.f || Type.EyeShotDamageScale <= 0.f)
		{
			OutErrors.Add(FString::Printf(TEXT("unit_types.json: %s の敵の性質の値が正しくありません（倍率は 0 より大きく、見失う距離の倍率は 1 以上、止まっている相手に気づく倍率・守りを効かせる割合は 0〜1）"), *Type.Id.ToString()));
		}
		if (Type.PackMax < 0 || Type.PackMin < 0 || (Type.PackMax > 0 && Type.PackMin > Type.PackMax))
		{
			OutErrors.Add(FString::Printf(TEXT("unit_types.json: %s の群れの数が正しくありません（packMin は packMax 以下）"), *Type.Id.ToString()));
		}
	}
	TSet<int32> PersonIds;
	int32 Protagonists = 0;
	for (const FEvsPersonDef& Person : People)
	{
		bool bAlready = false;
		PersonIds.Add(Person.PersonId, &bAlready);
		if (Person.PersonId <= 0 || bAlready)
		{
			OutErrors.Add(FString::Printf(TEXT("people.json: 人物ID が正しくないか重複しています: %d"), Person.PersonId));
		}
		if (!TypeIds.Contains(Person.UnitType))
		{
			OutErrors.Add(FString::Printf(TEXT("people.json: %s の単位の種類「%s」がありません"), *Person.Name, *Person.UnitType.ToString()));
		}
		Protagonists += Person.Protagonist ? 1 : 0;
		// 初期装備：品があり、その欄に付けられる種類か（DEC-220）
		const TPair<FName, EEvsEquipSlot> Starts[] = {
			{ Person.Weapon, EEvsEquipSlot::Weapon }, { Person.Bow, EEvsEquipSlot::Bow }, { Person.Shield, EEvsEquipSlot::Shield },
			{ Person.Armor, EEvsEquipSlot::Armor }, { Person.Helmet, EEvsEquipSlot::Helmet } };
		for (const TPair<FName, EEvsEquipSlot>& Start : Starts)
		{
			if (Start.Key.IsNone())
			{
				continue;
			}
			const FEvsItemDef* StartItem = Items.FindByPredicate([&Start](const FEvsItemDef& Item) { return Item.Id == Start.Key; });
			EEvsEquipSlot ItemSlot = EEvsEquipSlot::Weapon;
			if (!StartItem)
			{
				OutErrors.Add(FString::Printf(TEXT("people.json: %s の初期装備「%s」が items.json にありません"), *Person.Name, *Start.Key.ToString()));
			}
			else if (!EvsEquipment::SlotForKind(StartItem->Kind, ItemSlot) || ItemSlot != Start.Value)
			{
				OutErrors.Add(FString::Printf(TEXT("people.json: %s の初期装備「%s」は、その欄に付けられない種類です"), *Person.Name, *Start.Key.ToString()));
			}
		}
	}
	if (Protagonists != 1)
	{
		OutErrors.Add(FString::Printf(TEXT("people.json: 主人公はちょうど1人にしてください（いまは %d 人）"), Protagonists));
	}
	for (const FEvsQuestDef& Quest : Quests)
	{
		if (!Quest.TargetUnitType.IsNone() && !TypeIds.Contains(Quest.TargetUnitType))
		{
			OutErrors.Add(FString::Printf(TEXT("quests.json: %s の対象「%s」がありません"), *Quest.Id.ToString(), *Quest.TargetUnitType.ToString()));
		}
		if (!Quest.RewardItem.IsNone() && !ItemIds.Contains(Quest.RewardItem))
		{
			OutErrors.Add(FString::Printf(TEXT("quests.json: %s の報酬の品物「%s」がありません"), *Quest.Id.ToString(), *Quest.RewardItem.ToString()));
		}
		if (Quest.TargetCount <= 0)
		{
			OutErrors.Add(FString::Printf(TEXT("quests.json: %s の目標の数が正しくありません"), *Quest.Id.ToString()));
		}
	}
	for (const FEvsEnemyGroupDef& Group : Scenario.EnemyGroups)
	{
		if (!TypeIds.Contains(Group.UnitType))
		{
			OutErrors.Add(FString::Printf(TEXT("scenario_minimal.json: 敵の種類「%s」がありません"), *Group.UnitType.ToString()));
		}
	}
	EvsChest::Validate(Scenario.Chests, ItemIds, OutErrors);
	EvsDrop::Validate(UnitTypes, ItemIds, OutErrors);
	for (const FEvsServiceDef& Service : Scenario.Services)
	{
		for (const FName Item : Service.Items)
		{
			if (!ItemIds.Contains(Item))
			{
				OutErrors.Add(FString::Printf(TEXT("scenario_minimal.json: 施設 %s の品物「%s」がありません"), *Service.Id.ToString(), *Item.ToString()));
			}
		}
		for (const int32 PersonId : Service.People)
		{
			if (!People.ContainsByPredicate([PersonId](const FEvsPersonDef& Person) { return Person.PersonId == PersonId; }))
			{
				OutErrors.Add(FString::Printf(TEXT("scenario_minimal.json: 施設 %s の人物 %d がいません"), *Service.Id.ToString(), PersonId));
			}
		}
	}
	// クエスト・会話・店の定義の整合（13・03.05・12。参照の抜け、渡せない報酬、ただで買える品など）。
	TSet<FName> TalkerIds;
	for (const FEvsTalkerDef& Talker : Scenario.Talkers)
	{
		TalkerIds.Add(Talker.Id);
	}
	// 決まりごと側の検査は、どのファイルの話かを持たない文を返す。ここで、ファイル名を頭に付けて出す（どのファイルのどの項目かを示す。18.05.03）。
	auto AddWithFile = [&OutErrors](const TCHAR* File, const TArray<FString>& Found)
	{
		for (const FString& Message : Found)
		{
			OutErrors.Add(FString::Printf(TEXT("%s: %s"), File, *Message));
		}
	};
	TArray<FString> QuestLinkErrors, DialogueErrors, ServiceErrors, QuestChainErrors;
	EvsDialogue::ValidateTalkers(Scenario.Talkers, DialogueErrors);
	EvsDialogue::ValidateTalkerPeople(Scenario.Talkers, People, DialogueErrors);
	AddWithFile(TEXT("scenario_minimal.json"), DialogueErrors);
	TSet<FName> UntilTalkerIds;
	for (const FEvsTalkerDef& Talker : Scenario.Talkers)
	{
		if (!Talker.Until.IsEmpty())
		{
			UntilTalkerIds.Add(Talker.Id);
		}
	}
	EvsQuest::ValidateLinks(Quests, TalkerIds, ItemIds, QuestLinkErrors, UntilTalkerIds);
	EvsServices::ValidateStock(Scenario.Services, Items, People, ServiceErrors);
	TArray<FString> TownErrors;
	EvsTownData::Validate(Towns, Items, People, TownErrors);
	// 物語で加わる人は、傭兵として雇えない（DEC-489）。
	{
		const TArray<int32> StoryPeople = GetStoryPeople();
		for (const FEvsTownFacilityDef& Town : Towns.Towns)
		{
			for (const int32 PersonId : Town.Recruits)
			{
				if (StoryPeople.Contains(PersonId))
				{
					TownErrors.Add(FString::Printf(TEXT("町「%s」の雇える人 %d は、物語で仲間になる人です"), *Town.Name, PersonId));
				}
			}
		}
	}
	// クエストのつながり（前提の抜けや輪・目標の抜け。13.07）。ここで断る（読み込んだ後に黙って使わせない）。
	EvsQuest::Validate(Quests, QuestChainErrors);
	AddWithFile(TEXT("quests.json"), QuestLinkErrors);
	AddWithFile(TEXT("scenario_minimal.json"), ServiceErrors);
	AddWithFile(TEXT("towns.json"), TownErrors);
	TArray<FString> FootingErrors;
	EvsFootingData::Validate(Footing, FootingErrors);
	AddWithFile(TEXT("footing_areas.json"), FootingErrors);
	TSet<FString> TownNames;
	for (const FEvsTownFacilityDef& Town : Towns.Towns)
	{
		TownNames.Add(EvsTownData::ShownName(Town));	// 門は、町を画面に出す名前で引く（AEvsGameMode::GetTimeGatePositionM）
	}
	TArray<FString> GateErrors;
	EvsTimeGate::Validate(TimeGates, TownNames, GateErrors);
	AddWithFile(TEXT("time_gates.json"), GateErrors);
	TArray<FString> MountainErrors;
	EvsMountainBreak::Validate(MountainBreaks, People, MountainErrors);
	AddWithFile(TEXT("mountain_breaks.json"), MountainErrors);
	TArray<FString> BossErrors;
	EvsDungeonBoss::Validate(DungeonBosses, UnitTypes, Items, DungeonPlanKeys, Chapters, BossErrors);
	AddWithFile(TEXT("dungeon_bosses.json"), BossErrors);
	TArray<FString> DungeonChestErrors;
	EvsDungeonChest::Validate(DungeonChests, Items, DungeonPlanKeys, DungeonBosses, DungeonChestErrors);
	AddWithFile(TEXT("dungeon_chests.json"), DungeonChestErrors);
	TArray<FString> DungeonFoeErrors;
	EvsDungeonFoe::Validate(DungeonFoes, UnitTypes, DungeonPlanKeys, DungeonFoeErrors);
	AddWithFile(TEXT("dungeon_foes.json"), DungeonFoeErrors);
	TArray<FString> BookErrors;
	EvsBook::Validate(Books, Items, BookErrors);
	AddWithFile(TEXT("books.json"), BookErrors);
	TArray<FString> RumorErrors;
	EvsRumor::Validate(Rumors, Towns.Towns, RumorErrors);
	AddWithFile(TEXT("rumors.json"), RumorErrors);
	TArray<FString> IslandErrors;
	EvsYuriaIsland::Validate(YuriaIsland, ItemIds, IslandErrors);
	AddWithFile(TEXT("yuria_island.json"), IslandErrors);
	TArray<FString> SpecialErrors;
	EvsSpecialTerrain::Validate(SpecialTerrain, SpecialErrors);
	AddWithFile(TEXT("special_terrain.json"), SpecialErrors);
	AddWithFile(TEXT("quests.json"), QuestChainErrors);

	// 数値の範囲（仕様書 18.05.03）。負の値段・負の量・0 以下の個数など、遊びで意味を成さない値を、ファイルと項目を示して断る。
	auto RangeError = [&OutErrors](const TCHAR* File, const FString& Owner, const TCHAR* Field, const TCHAR* Rule)
	{
		OutErrors.Add(FString::Printf(TEXT("%s: %s の %s は %s にしてください"), File, *Owner, Field, Rule));
	};
	for (const FEvsItemDef& Item : Items)
	{
		const FString Owner = Item.Id.ToString();
		if (Item.Name.IsEmpty()) { RangeError(TEXT("items.json"), Owner, TEXT("name"), TEXT("空でない文字列")); }
		if (Item.Price < 0) { RangeError(TEXT("items.json"), Owner, TEXT("price"), TEXT("0 以上")); }
		if (Item.HealAmount < 0.f) { RangeError(TEXT("items.json"), Owner, TEXT("healAmount"), TEXT("0 以上")); }
		if (Item.MpRestore < 0.f) { RangeError(TEXT("items.json"), Owner, TEXT("mpRestore"), TEXT("0 以上")); }
		if (Item.CurePoison < 0) { RangeError(TEXT("items.json"), Owner, TEXT("curePoison"), TEXT("0 以上")); }
		if (Item.RangeM < 0.f) { RangeError(TEXT("items.json"), Owner, TEXT("rangeM"), TEXT("0 以上")); }
	}
	for (const FEvsSpellDef& Spell : Spells)
	{
		const FString Owner = Spell.Id.ToString();
		if (Spell.Name.IsEmpty()) { RangeError(TEXT("spells.json"), Owner, TEXT("name"), TEXT("空でない文字列")); }
		if (Spell.MpCost < 0.f) { RangeError(TEXT("spells.json"), Owner, TEXT("mpCost"), TEXT("0 以上")); }
		if (Spell.Power < 0.f) { RangeError(TEXT("spells.json"), Owner, TEXT("power"), TEXT("0 以上")); }
		if (Spell.RadiusM < 0.f) { RangeError(TEXT("spells.json"), Owner, TEXT("radiusM"), TEXT("0 以上")); }
		if (Spell.RangeM < 0.f) { RangeError(TEXT("spells.json"), Owner, TEXT("rangeM"), TEXT("0 以上")); }
		if (Spell.CooldownSec < 0.f) { RangeError(TEXT("spells.json"), Owner, TEXT("cooldownSec"), TEXT("0 以上")); }
	}
	for (const FEvsUnitTypeDef& Type : UnitTypes)
	{
		const FString Owner = Type.Id.ToString();
		if (Type.Name.IsEmpty()) { RangeError(TEXT("unit_types.json"), Owner, TEXT("name"), TEXT("空でない文字列")); }
		if (Type.ExpReward < 0) { RangeError(TEXT("unit_types.json"), Owner, TEXT("expReward"), TEXT("0 以上")); }
		if (Type.GoldReward < 0) { RangeError(TEXT("unit_types.json"), Owner, TEXT("goldReward"), TEXT("0 以上")); }
		if (Type.MaxMp < 0.f) { RangeError(TEXT("unit_types.json"), Owner, TEXT("maxMp"), TEXT("0 以上")); }
	}
	for (const FEvsPersonDef& Person : People)
	{
		if (Person.Name.IsEmpty()) { RangeError(TEXT("people.json"), FString::FromInt(Person.PersonId), TEXT("name"), TEXT("空でない文字列")); }
		if (Person.Level < 0) { RangeError(TEXT("people.json"), Person.Name, TEXT("level"), TEXT("0 以上")); }
	}
	for (const FEvsQuestDef& Quest : Quests)
	{
		if (Quest.Id.IsNone())
		{
			OutErrors.Add(FString::Printf(TEXT("quests.json: クエストの ID が空です（題名「%s」）"), *Quest.Title));
		}
	}
	for (const FEvsEnemyGroupDef& Group : Scenario.EnemyGroups)
	{
		if (Group.Count <= 0) { RangeError(TEXT("scenario_minimal.json"), Group.UnitType.ToString(), TEXT("敵の群れの count"), TEXT("1 以上")); }
		if (Group.SpreadM < 0.f) { RangeError(TEXT("scenario_minimal.json"), Group.UnitType.ToString(), TEXT("敵の群れの spreadM"), TEXT("0 以上")); }
	}
	if (Scenario.TerrainSizeM <= 0.f) { RangeError(TEXT("scenario_minimal.json"), Scenario.Name, TEXT("terrainSizeM"), TEXT("0 より大きい値")); }
	if (Scenario.TerrainCellM <= 0.f) { RangeError(TEXT("scenario_minimal.json"), Scenario.Name, TEXT("terrainCellM"), TEXT("0 より大きい値")); }
	for (const FEvsServiceDef& Service : Scenario.Services)
	{
		if (Service.Price < 0) { RangeError(TEXT("scenario_minimal.json"), Service.Id.ToString(), TEXT("施設の price"), TEXT("0 以上")); }
	}
	if (OutErrors.Num() != ErrorsBefore)
	{
		// 断ったデータは、半端なまま残さない（呼び出し側が IsLoaded を見落としても、空のデータしか見えない）。
		*this = FEvsMasterData();
		return false;
	}
	LoadEvents(Directory);
	return true;
}

TArray<int32> FEvsMasterData::GetStoryPeople() const
{
	TArray<int32> Out;
	auto Add = [&Out](const TArray<FEvsChapterStepDef>& Steps)
	{
		for (const FEvsChapterStepDef& Step : Steps)
		{
			Out.Append(Step.JoinPeople);
		}
	};
	for (const FEvsChapterDef& Chapter : Chapters.Chapters)
	{
		Add(Chapter.Steps);
		for (const FEvsChapterStrandDef& Strand : Chapter.Strands)
		{
			Add(Strand.Steps);
		}
	}
	for (const FEvsTalkerDef& Talker : Scenario.Talkers)
	{
		if (Talker.Person != 0)
		{
			Out.Add(Talker.Person);
		}
	}
	Out.Sort();
	return Out;
}

EvsEvent::FKnown FEvsMasterData::MakeEventKnown() const
{
	EvsEvent::FKnown Known;
	for (const FEvsTalkerDef& Talker : Scenario.Talkers)
	{
		Known.Talkers.Add(Talker.Id);
		if (!Talker.Town.IsEmpty())
		{
			Known.TownTalkers.Add(Talker.Id);
		}
	}
	for (const FEvsQuestDef& Quest : Quests)
	{
		Known.QuestGivers.Add(Quest.Id, Quest.Giver);
		if (Quest.Kind == EEvsQuestKind::Talk)
		{
			Known.QuestTargets.Add(Quest.Id, Quest.TargetTalker);
		}
	}
	for (const FEvsItemDef& Item : Items)
	{
		Known.Items.Add(Item.Id);
	}
	for (const FEvsPersonDef& Person : People)
	{
		Known.People.Add(Person.PersonId);
	}
	for (const FEvsChapterDef& Chapter : Chapters.Chapters)
	{
		Known.Chapters.Add(Chapter.Id, Chapter.Steps.Num());
	}
	EvsChapter::CollectAutoFlags(Chapters, Known.StoryFlags);
	EvsChapter::CollectCodeFlags(Known.StoryFlags);
	EvsRumor::CollectTownFlags(Rumors, Known.StoryFlags);	// うわさが町に伝わった印（日を数えて決まる）
	for (const FEvsDungeonBossDef& Boss : DungeonBosses.Bosses)
	{
		Known.StoryFlags.Add(Boss.Flag);	// ダンジョンのボスを倒すと立つ印（灯台の火皿。DEC-431）
	}
	for (const FEvsYuriaIslandDef& Def : YuriaIsland.Islands)
	{
		Known.StoryFlags.Add(Def.BridgeFlag);	// 虹の橋が架かると立つ印（DEC-488）
	}
	for (const FEvsUnitTypeDef& Type : UnitTypes)
	{
		if (!Type.DefeatFlag.IsNone())
		{
			Known.StoryFlags.Add(Type.DefeatFlag);	// 倒したら二度と出ない敵の印（DEC-485）
		}
	}
#if WITH_EDITOR
	// シーケンスの中（役と目印）は、作っている間だけ確かめる。配布物では、起動のたびに映像を全部読むことになるので見ない。
	Known.Cinematic = [](FName Name, EvsEvent::FCinematicNames& Out) { return EvsCinematic::ReadNames(Name, Out); };
#endif
	return Known;
}

void FEvsMasterData::LoadEvents(const FString& Directory)
{
	const EvsEvent::FKnown Known = MakeEventKnown();
	EventErrors.Reset();
	EvsEvent::LoadDirectory(Directory, Known, Events, EventErrors);
	// 話せる人は、話しかけて始まるイベントを持つ（無ければ話しかけても何も起きない）。
	for (const FEvsTalkerDef& Talker : Scenario.Talkers)
	{
		if (!FindEvent(Talker.Id, TEXT("talk")))
		{
			FEvsEventError E;
			E.File = TEXT("GameData/scenario_minimal.json");
			E.Message = FString::Printf(TEXT("話せる人 %s に、話しかけて始まるイベント（start.by に talk）がありません（誤りのあるイベントは動かさない）"), *Talker.Id.ToString());
			EventErrors.Add(E);
		}
	}
	// 章の手順の印は、どれかのイベントが立てる（立たなければ、その手順は済まない）。
	TSet<FName> StoryFlags;
	for (const FEvsEventDef& Event : Events)
	{
		TArray<FName> Flags;
		EvsEvent::CollectFlags(Event, Flags);
		StoryFlags.Append(Flags);
	}
	EvsChapter::CollectFoeFlags(Chapters, StoryFlags);	// 章の敵を倒すと立つ印（DEC-325）
	EvsChapter::CollectCodeFlags(StoryFlags);
	StoryFlags.Add(NAME_None);	// 空でない印の集まりにして、確かめを必ず行う
	// 人の from・until に書ける印：イベントが立てる印と、筋の手順が済むと立つ印 story.<章>_<筋>_<番号>（DEC-320・324）。
	TSet<FName> PresenceFlags = StoryFlags;
	for (const FEvsChapterDef& Chapter : Chapters.Chapters)
	{
		for (const FEvsChapterStrandDef& Strand : Chapter.Strands)
		{
			for (int32 Number = 1; Number <= Strand.Steps.Num(); ++Number)
			{
				PresenceFlags.Add(EvsChapter::StrandFlag(Chapter.Id, Strand.Id, Number));
			}
		}
	}
	for (const FEvsMountainBreakDef& Def : MountainBreaks.Breaks)
	{
		PresenceFlags.Add(Def.Flag);	// 山を崩すと立つ印
	}
	for (const FEvsYuriaIslandDef& Def : YuriaIsland.Islands)
	{
		PresenceFlags.Add(Def.BridgeFlag);
		// 島が現れる印は、どれかのイベントが立てる（立たなければ、ずっと霧の中のまま。DEC-488）。
		if (!StoryFlags.Contains(Def.RisenFlag))
		{
			FEvsEventError E;
			E.File = TEXT("GameData/yuria_island.json");
			E.Message = FString::Printf(TEXT("ユリア島 %s の印「%s」を立てるイベントがありません"), *Def.World, *Def.RisenFlag.ToString());
			EventErrors.Add(E);
		}
	}
	// 章の間だけいる人の from・until は、章の条件の形で、ある章と手順を指す。
	for (const FEvsTalkerDef& Talker : Scenario.Talkers)
	{
		for (const FString& Cond : { Talker.From, Talker.Until })
		{
			FName Chapter;
			int32 Number = 0;
			if (Cond.StartsWith(TEXT("story.")))
			{
				// 印の条件（DEC-324）：どれかのイベントが立てる印でなければ、ずっと偽のまま。
				if (!PresenceFlags.Contains(FName(*Cond)))
				{
					FEvsEventError E;
					E.File = TEXT("GameData/scenario_minimal.json");
					E.Message = FString::Printf(TEXT("話せる人 %s の from・until の印「%s」を立てるイベントがありません"), *Talker.Id.ToString(), *Cond);
					EventErrors.Add(E);
				}
				continue;
			}
			const FEvsChapterDef* Def = EvsChapter::ParseCondition(Cond, Chapter, Number) ? EvsChapter::Find(Chapters, Chapter) : nullptr;
			if (!Cond.IsEmpty() && (!Def || Number > Def->Steps.Num() + 1))
			{
				FEvsEventError E;
				E.File = TEXT("GameData/scenario_minimal.json");
				E.Message = FString::Printf(TEXT("話せる人 %s の from・until「%s」の章か手順の番号がありません（chapter:<章>.<1〜手順の数+1>）"), *Talker.Id.ToString(), *Cond);
				EventErrors.Add(E);
			}
		}
	}
	TArray<FString> MountainErrors;
	EvsMountainBreak::ValidateLinks(MountainBreaks, Scenario.Talkers, Events, Chapters, MountainErrors);
	for (const FString& Message : MountainErrors)
	{
		FEvsEventError E;
		E.File = TEXT("GameData/mountain_breaks.json");
		E.Message = Message;
		EventErrors.Add(E);
	}
	TArray<FString> RumorErrors;
	EvsRumor::ValidateLinks(Rumors, StoryFlags, RumorErrors);
	for (const FString& Message : RumorErrors)
	{
		FEvsEventError E;
		E.File = TEXT("GameData/rumors.json");
		E.Message = Message;
		EventErrors.Add(E);
	}
	TArray<FString> ChapterErrors;
	EvsChapter::Validate(Chapters, StoryFlags, ChapterErrors);
	// 店にあとから並ぶ品の印も、どれかのイベントが立てる（立たなければ、ずっと並ばない）。
	for (const FEvsTownFacilityDef& Town : Towns.Towns)
	{
		if (!Town.WeaponShopAfter.Flag.IsNone() && !StoryFlags.Contains(Town.WeaponShopAfter.Flag))
		{
			FEvsEventError E;
			E.File = TEXT("GameData/towns.json");
			E.Message = FString::Printf(TEXT("町「%s」の weaponShopAfter の印「%s」を立てるイベントがありません"), *Town.Name, *Town.WeaponShopAfter.Flag.ToString());
			EventErrors.Add(E);
		}
	}
	EvsChapter::ValidateJoiners(Chapters, People, ChapterErrors);
	EvsChapter::ValidateGifts(Chapters, Items, ChapterErrors);
	for (const FEvsChapterDef& Chapter : Chapters.Chapters)
	{
		for (const FEvsChapterFoeDef& Foe : Chapter.Foes)
		{
			if (!Foe.Dungeon.IsEmpty() && !DungeonPlanKeys.Contains(Foe.Dungeon))
			{
				ChapterErrors.Add(FString::Printf(TEXT("chapters.json: 章 %s の敵「%s」のダンジョン「%s」が world_dungeon_plan.json にありません"), *Chapter.Id.ToString(), *Foe.Id.ToString(), *Foe.Dungeon));
			}
			const FEvsUnitTypeDef* Type = FindUnitType(Foe.Unit);
			if (!Type || Type->Team != EEvsTeam::Enemy)
			{
				ChapterErrors.Add(FString::Printf(TEXT("chapters.json: 章 %s の敵「%s」の種類「%s」が unit_types.json の敵にありません"), *Chapter.Id.ToString(), *Foe.Id.ToString(), *Foe.Unit.ToString()));
			}
		}
	}
	for (const FString& Message : ChapterErrors)
	{
		FEvsEventError E;
		E.File = TEXT("GameData/chapters.json");
		E.Message = Message;
		EventErrors.Add(E);
	}
}

const FEvsItemDef* FEvsMasterData::FindItem(FName Id) const
{
	return Items.FindByPredicate([Id](const FEvsItemDef& Item) { return Item.Id == Id; });
}

const FEvsUnitTypeDef* FEvsMasterData::FindUnitType(FName Id, int32* OutIndex) const
{
	const int32 Index = UnitTypes.IndexOfByPredicate([Id](const FEvsUnitTypeDef& Type) { return Type.Id == Id; });
	if (OutIndex)
	{
		*OutIndex = Index;
	}
	return UnitTypes.IsValidIndex(Index) ? &UnitTypes[Index] : nullptr;
}

const FEvsQuestDef* FEvsMasterData::FindQuest(FName Id) const
{
	return Quests.FindByPredicate([Id](const FEvsQuestDef& Quest) { return Quest.Id == Id; });
}

const FEvsSpellDef* FEvsMasterData::FindSpell(FName Id) const
{
	return Spells.FindByPredicate([Id](const FEvsSpellDef& Spell) { return Spell.Id == Id; });
}

// ---------------- UEvsMasterDataSubsystem ----------------

FString UEvsMasterDataSubsystem::GetGameDataDirectory()
{
	return FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("GameData"));
}

void UEvsMasterDataSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	LoadFromDirectory(GetGameDataDirectory());
}

bool UEvsMasterDataSubsystem::LoadFromDirectory(const FString& Directory)
{
	LoadErrors.Reset();
	Data = FEvsMasterData();	// 読み直しで、前の中身を残さない
	bLoaded = Data.LoadFrom(Directory, LoadErrors);
	LoadedServices = Data.Scenario.Services;
	for (const FString& Error : LoadErrors)
	{
		UE_LOG(LogEvsGame, Error, TEXT("マスターデータ: %s"), *Error);
	}
	for (const FEvsEventError& Error : Data.EventErrors)
	{
		UE_LOG(LogEvsGame, Error, TEXT("イベント: %s"), *Error.ToString());
	}
	if (bLoaded)
	{
		UE_LOG(LogEvsGame, Log, TEXT("マスターデータを読みました：品物 %d、単位の種類 %d、人物 %d、クエスト %d、行動プログラム %d"),
			Data.Items.Num(), Data.UnitTypes.Num(), Data.People.Num(), Data.Quests.Num(), Data.Behaviors.Num());
	}
	return bLoaded;
}

int32 UEvsMasterDataSubsystem::ReloadEvents(const FString& Directory)
{
	if (!bLoaded)
	{
		return 0;
	}
	Data.LoadEvents(Directory);
	for (const FEvsEventError& Error : Data.EventErrors)
	{
		UE_LOG(LogEvsGame, Warning, TEXT("イベント: %s"), *Error.ToString());	// 直している途中の誤りなので、警告にする
	}
	UE_LOG(LogEvsGame, Display, TEXT("イベントを読み直しました：%d（誤り %d）"), Data.Events.Num(), Data.EventErrors.Num());
	return Data.EventErrors.Num();
}

// ---------------- UEvsSettingsSubsystem ----------------

FString UEvsSettingsSubsystem::GetSettingsPath()
{
	return FPaths::ProjectSavedDir() / (UEvsSaveSubsystem::GetSlotPrefix() + TEXT("EvsSettings.json"));
}

void UEvsSettingsSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	FString Json;
	if (FFileHelper::LoadFileToString(Json, *GetSettingsPath()) && !EvsSettings::FromJson(Json, Settings))
	{
		// 壊れた設定は使わず既定で始める（ファイルは、次に変えたときに書き直す）。
		UE_LOG(LogEvsGame, Warning, TEXT("設定のファイルを読めなかったので、既定の設定で始めます: %s"), *GetSettingsPath());
		Settings = FEvsSettings();
	}
}

void UEvsSettingsSubsystem::Set(const FEvsSettings& InSettings)
{
	Settings = InSettings;
	EvsSettings::Clamp(Settings);
	FString Json;
	if (EvsSettings::ToJson(Settings, Json) && !FFileHelper::SaveStringToFile(Json, *GetSettingsPath(), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		UE_LOG(LogEvsGame, Warning, TEXT("設定のファイルを書けませんでした: %s"), *GetSettingsPath());
	}
	OnChanged.Broadcast();
}

void UEvsSettingsSubsystem::BeginEditSession()
{
	if (!OpenedSettings.IsSet())
	{
		OpenedSettings = Settings;
	}
}

bool UEvsSettingsSubsystem::HasUncommittedChanges() const
{
	return OpenedSettings.IsSet() && !EvsSettings::Same(Settings, *OpenedSettings);
}

bool UEvsSettingsSubsystem::CancelEditSession()
{
	const bool bChanged = HasUncommittedChanges();
	if (bChanged)
	{
		Set(*OpenedSettings);
	}
	OpenedSettings.Reset();
	return bChanged;
}

// ---------------- UEvsNoticeSubsystem ----------------

void UEvsNoticeSubsystem::Post(const FString& Message)
{
	FNotice Notice;
	Notice.Message = Message;
	Notice.Time = FPlatformTime::Seconds();
	Notices.Add(Notice);
	if (Notices.Num() > 50)
	{
		Notices.RemoveAt(0, Notices.Num() - 50);
	}
	UE_LOG(LogEvsGame, Log, TEXT("お知らせ: %s"), *Message);
}

void UEvsNoticeSubsystem::GetRecent(int32 MaxCount, TArray<FString>& OutMessages) const
{
	OutMessages.Reset();
	for (int32 Index = Notices.Num() - 1; Index >= 0 && OutMessages.Num() < MaxCount; --Index)
	{
		OutMessages.Add(Notices[Index].Message);
	}
}

void UEvsNoticeSubsystem::GetRecentTimed(int32 MaxCount, TArray<EvsHud::FNoticeIn>& OutNotices) const
{
	OutNotices.Reset();
	for (int32 Index = Notices.Num() - 1; Index >= 0 && OutNotices.Num() < MaxCount; --Index)
	{
		EvsHud::FNoticeIn Notice;
		Notice.Text = Notices[Index].Message;
		Notice.PostedAt = Notices[Index].Time;
		OutNotices.Add(Notice);
	}
}

// ---------------- UEvsProgressSubsystem ----------------

void UEvsProgressSubsystem::GetFlags(TArray<FName>& OutFlags) const
{
	OutFlags = Flags.Array();
	OutFlags.Sort([](const FName& A, const FName& B) { return A.LexicalLess(B); });
}

void UEvsProgressSubsystem::SetFlags(const TArray<FName>& InFlags)
{
	Flags.Reset();
	Flags.Append(InFlags);
}

// ---------------- UEvsPartySubsystem ----------------

void UEvsBehaviorEditSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Collection.InitializeDependency<UEvsMasterDataSubsystem>();
	Super::Initialize(Collection);
	ResetToMaster();
}

void UEvsBehaviorEditSubsystem::ResetToMaster()
{
	const UEvsMasterDataSubsystem* Master = GetGameInstance()->GetSubsystem<UEvsMasterDataSubsystem>();
	Programs = Master ? Master->Get().Behaviors : TArray<FEvsBehaviorProgram>();
	bHasUndo = false;	// 「はじめから」の後に、前の遊びの編集を戻さない
	SelectedProgram = 0;
	SelectedLine = 0;
}

void UEvsBehaviorEditSubsystem::SetPrograms(const TArray<FEvsBehaviorProgram>& InPrograms)
{
	LoadErrors.Reset();
	bHasUndo = false;
	if (InPrograms.Num() == 0)
	{
		ResetToMaster();
		return;
	}
	// マスターデータへ保存の中身を重ねる（古い保存を読んでも、新しく足した役割のプログラムは残る）。
	// 成り立たない保存のプログラムは使わず、理由を残す（読み込み後の再評価。仕様書 08.09.03）。
	const UEvsMasterDataSubsystem* Master = GetGameInstance()->GetSubsystem<UEvsMasterDataSubsystem>();
	Programs = EvsBehaviorEdit::MergeValidPrograms(Master ? Master->Get().Behaviors : TArray<FEvsBehaviorProgram>(), InPrograms, LoadErrors);
	for (const FString& Error : LoadErrors)
	{
		UE_LOG(LogTemp, Warning, TEXT("行動プログラムの読み込み: %s"), *Error);
	}
	SelectedProgram = FMath::Clamp(SelectedProgram, 0, FMath::Max(0, Programs.Num() - 1));
	SelectedLine = 0;
}

void UEvsBehaviorEditSubsystem::RestorePrograms(const TArray<FEvsBehaviorProgram>& InPrograms)
{
	Programs = InPrograms;
	bHasUndo = false;
	SelectedProgram = FMath::Clamp(SelectedProgram, 0, FMath::Max(0, Programs.Num() - 1));
	SelectedLine = 0;
}

void UEvsBehaviorEditSubsystem::CycleProgram(int32 Direction)
{
	if (Programs.Num() == 0 || Direction == 0)
	{
		return;
	}
	SelectedProgram = ((SelectedProgram + (Direction > 0 ? 1 : -1)) % Programs.Num() + Programs.Num()) % Programs.Num();
	SelectedLine = 0;
}

void UEvsBehaviorEditSubsystem::MoveCursor(int32 Direction)
{
	if (!Programs.IsValidIndex(SelectedProgram))
	{
		return;
	}
	const int32 Count = EvsBehaviorEdit::Flatten(Programs[SelectedProgram]).Num() + (HasResetRow() ? 1 : 0);
	SelectedLine = Count > 0 ? FMath::Clamp(SelectedLine + Direction, 0, Count - 1) : 0;
}

FEvsBehaviorEditTypes UEvsBehaviorEditSubsystem::GetEditTypes() const
{
	const UEvsMasterDataSubsystem* Master = GetGameInstance()->GetSubsystem<UEvsMasterDataSubsystem>();
	return Master ? EvsBehaviorEdit::MakeTypes(Master->Get().UnitTypes, &Master->Get().Spells) : FEvsBehaviorEditTypes();
}

bool UEvsBehaviorEditSubsystem::ResolveOwner(const FEvsBehaviorProgram& Program, bool bIncludeFollowed, const FEvsPartyMember*& OutMember, const FEvsUnitTypeDef*& OutType) const
{
	OutMember = nullptr;
	OutType = nullptr;
	const UEvsPartySubsystem* Party = GetGameInstance()->GetSubsystem<UEvsPartySubsystem>();
	const UEvsMasterDataSubsystem* Master = GetGameInstance()->GetSubsystem<UEvsMasterDataSubsystem>();
	if (!Party || !Master)
	{
		return false;
	}
	int32 PersonId = -1;
	if (!EvsBehaviorEdit::PersonIdOfProgram(Program.Name, PersonId))
	{
		if (!bIncludeFollowed || FollowedPersonId < 0 || ProgramNameOfPerson(FollowedPersonId) != Program.Name)
		{
			return false;
		}
		PersonId = FollowedPersonId;
	}
	const FEvsPartyMember* Member = EvsParty::Find(Party->GetRoster(), PersonId);
	const FEvsUnitTypeDef* Type = Member ? Master->Get().FindUnitType(Member->UnitType) : nullptr;
	if (!Member || !Type)
	{
		return false;
	}
	OutMember = Member;
	OutType = Type;
	return true;
}

FEvsBehaviorEditTypes UEvsBehaviorEditSubsystem::MakeEditTypesFor(const FEvsPartyMember* Member, const FEvsUnitTypeDef* Type) const
{
	FEvsBehaviorEditTypes Types = GetEditTypes();
	if (Member && Type)
	{
		// 唱える魔法は、その人が持っている魔法だけから選ぶ。
		const TArray<FName> Own = EvsScroll::SpellsOf(*Member, Type);
		Types.Spells.RemoveAll([&Own](const FName& Id) { return !Own.Contains(Id); });
	}
	return Types;
}

int32 UEvsBehaviorEditSubsystem::SelectedBlockId() const
{
	if (!Programs.IsValidIndex(SelectedProgram))
	{
		return -1;
	}
	const TArray<FEvsBlockLine> Lines = EvsBehaviorEdit::Flatten(Programs[SelectedProgram]);
	return Lines.IsValidIndex(SelectedLine) ? Lines[SelectedLine].BlockId : -1;
}

bool UEvsBehaviorEditSubsystem::FinishEdit(bool bChanged, int32 FocusBlockId, FEvsBehaviorProgram& OutChanged, FString& OutMessage)
{
	if (!Programs.IsValidIndex(SelectedProgram))
	{
		return false;
	}
	const FEvsBehaviorProgram& Program = Programs[SelectedProgram];
	const TArray<FEvsBlockLine> Lines = EvsBehaviorEdit::Flatten(Program);
	const int32 Found = Lines.IndexOfByPredicate([FocusBlockId](const FEvsBlockLine& Line) { return Line.BlockId == FocusBlockId; });
	SelectedLine = Found != INDEX_NONE ? Found : FMath::Clamp(SelectedLine, 0, FMath::Max(0, Lines.Num() - 1));
	if (!bChanged)
	{
		return false;
	}
	OutChanged = Program;
	OutMessage = FString::Printf(TEXT("%s：%s（記録すると残る）"), *Program.Name, *OutMessage);
	return true;
}

bool UEvsBehaviorEditSubsystem::RunEdit(FEditOp Op, FEvsBehaviorProgram& OutChanged, FString& OutMessage)
{
	if (!Programs.IsValidIndex(SelectedProgram))
	{
		OutMessage = TEXT("行動プログラムがありません");
		return false;
	}
	FEvsBehaviorProgram& Program = Programs[SelectedProgram];
	if (Program.Blocks.Num() > 0 && IsResetRowSelected())
	{
		return false;	// 「初めに戻す」の行には、足す・消す・動かす相手のブロックが無い
	}
	const FEvsBehaviorProgram Before = Program;
	const FEvsPartyMember* Member = nullptr;
	const FEvsUnitTypeDef* Type = nullptr;
	ResolveOwner(Program, false, Member, Type);	// 断るのは、この人だけのプログラムだけ（共有のプログラムは、使う人ごとに能力が違う）
	const FEvsBehaviorEditTypes Types = MakeEditTypesFor(Member, Type);
	int32 Focus = SelectedBlockId();
	bool bChanged = Op(Program, OutMessage, Focus, Types, Member, Type);
	if (bChanged && Member && Type && !EvsBehaviorEdit::KeepIfUsable(Program, Before, *Member, *Type, OutMessage))
	{
		bChanged = false;
	}
	if (bChanged)
	{
		UndoProgram = Before;
		bHasUndo = true;
	}
	return FinishEdit(bChanged, Focus, OutChanged, OutMessage);
}

const FEvsBehaviorProgram* UEvsBehaviorEditSubsystem::MasterOfSelected() const
{
	const UEvsMasterDataSubsystem* Master = GetGameInstance()->GetSubsystem<UEvsMasterDataSubsystem>();
	if (!Master || !Programs.IsValidIndex(SelectedProgram))
	{
		return nullptr;
	}
	const FString& Name = Programs[SelectedProgram].Name;
	return Master->Get().Behaviors.FindByPredicate([&Name](const FEvsBehaviorProgram& P) { return P.Name == Name; });
}

bool UEvsBehaviorEditSubsystem::IsResetRowSelected() const
{
	return HasResetRow() && SelectedLine >= EvsBehaviorEdit::Flatten(Programs[SelectedProgram]).Num();
}

bool UEvsBehaviorEditSubsystem::ResetSelectedToMaster(FEvsBehaviorProgram& OutChanged)
{
	const FEvsBehaviorProgram* Master = MasterOfSelected();
	if (!Master || FEvsBehaviorProgram::StaticStruct()->CompareScriptStruct(Master, &Programs[SelectedProgram], PPF_None))
	{
		return false;
	}
	UndoProgram = Programs[SelectedProgram];
	bHasUndo = true;
	Programs[SelectedProgram] = *Master;
	SelectedLine = EvsBehaviorEdit::Flatten(*Master).Num();	// 同じ行を選んだまま
	OutChanged = *Master;
	return true;
}

bool UEvsBehaviorEditSubsystem::RevertLastEdit()
{
	FEvsBehaviorProgram Ignored;
	return RevertLastEdit(Ignored);
}

bool UEvsBehaviorEditSubsystem::RevertLastEdit(FEvsBehaviorProgram& OutRestored)
{
	if (!bHasUndo)
	{
		return false;
	}
	bHasUndo = false;
	FEvsBehaviorProgram* Current = Programs.FindByPredicate([this](const FEvsBehaviorProgram& P) { return P.Name == UndoProgram.Name; });
	if (!Current)
	{
		return false;
	}
	*Current = UndoProgram;
	OutRestored = UndoProgram;
	const int32 Lines = EvsBehaviorEdit::Flatten(*Current).Num();
	SelectedLine = FMath::Clamp(SelectedLine, 0, FMath::Max(0, Lines - 1));
	return true;
}

bool UEvsBehaviorEditSubsystem::ChangeSelected(FEvsBehaviorProgram& OutChanged, FString& OutMessage)
{
	return RunEdit([](FEvsBehaviorProgram& Program, FString& Message, int32& Focus, const FEvsBehaviorEditTypes& Types, const FEvsPartyMember* Member, const FEvsUnitTypeDef* Type)
	{
		if (Focus < 0)
		{
			Message = TEXT("この行は変えられません");
			return false;
		}
		// この人だけのプログラムでは、その人が使えない行動は飛ばして次へ回す。
		return (Member && Type) ? EvsBehaviorEdit::ChangeBlockFor(Program, Focus, Message, &Types, *Member, *Type) : EvsBehaviorEdit::ChangeBlock(Program, Focus, Message, &Types);
	}, OutChanged, OutMessage);
}

bool UEvsBehaviorEditSubsystem::AddAfterSelected(EEvsBlockKind Kind, FEvsBehaviorProgram& OutChanged, FString& OutMessage)
{
	return RunEdit([Kind](FEvsBehaviorProgram& Program, FString& Message, int32& Focus, const FEvsBehaviorEditTypes&, const FEvsPartyMember*, const FEvsUnitTypeDef*)
	{
		int32 NewId = -1;
		const bool bChanged = EvsBehaviorEdit::AddBlockAfter(Program, Focus, Kind, NewId, Message);
		Focus = NewId;
		return bChanged;
	}, OutChanged, OutMessage);
}

bool UEvsBehaviorEditSubsystem::RemoveSelected(FEvsBehaviorProgram& OutChanged, FString& OutMessage)
{
	return RunEdit([](FEvsBehaviorProgram& Program, FString& Message, int32& Focus, const FEvsBehaviorEditTypes&, const FEvsPartyMember*, const FEvsUnitTypeDef*)
	{
		const bool bChanged = EvsBehaviorEdit::RemoveBlock(Program, Focus, Message);
		Focus = -1;
		return bChanged;
	}, OutChanged, OutMessage);
}

bool UEvsBehaviorEditSubsystem::MoveSelected(int32 Direction, FEvsBehaviorProgram& OutChanged, FString& OutMessage)
{
	return RunEdit([Direction](FEvsBehaviorProgram& Program, FString& Message, int32& Focus, const FEvsBehaviorEditTypes&, const FEvsPartyMember*, const FEvsUnitTypeDef*)
	{
		return EvsBehaviorEdit::MoveBlock(Program, Focus, Direction, Message);
	}, OutChanged, OutMessage);
}

bool UEvsBehaviorEditSubsystem::CycleSelectedCondition(FEvsBehaviorProgram& OutChanged, FString& OutMessage)
{
	return RunEdit([](FEvsBehaviorProgram& Program, FString& Message, int32& Focus, const FEvsBehaviorEditTypes& Types, const FEvsPartyMember*, const FEvsUnitTypeDef*)
	{
		return EvsBehaviorEdit::CycleCondition(Program, Focus, Message, &Types);
	}, OutChanged, OutMessage);
}

bool UEvsBehaviorEditSubsystem::IndentSelected(FEvsBehaviorProgram& OutChanged, FString& OutMessage)
{
	return RunEdit([](FEvsBehaviorProgram& Program, FString& Message, int32& Focus, const FEvsBehaviorEditTypes&, const FEvsPartyMember*, const FEvsUnitTypeDef*)
	{
		if (Focus < 0)
		{
			Message = TEXT("中へ入れるブロックを選んでください（「そうでなければ」の行は動かせません）");
			return false;
		}
		return EvsBehaviorEdit::IndentBlock(Program, Focus, Message);
	}, OutChanged, OutMessage);
}

bool UEvsBehaviorEditSubsystem::OutdentSelected(FEvsBehaviorProgram& OutChanged, FString& OutMessage)
{
	return RunEdit([](FEvsBehaviorProgram& Program, FString& Message, int32& Focus, const FEvsBehaviorEditTypes&, const FEvsPartyMember*, const FEvsUnitTypeDef*)
	{
		if (Focus < 0)
		{
			Message = TEXT("外へ出すブロックを選んでください（「そうでなければ」の行は動かせません）");
			return false;
		}
		return EvsBehaviorEdit::OutdentBlock(Program, Focus, Message);
	}, OutChanged, OutMessage);
}

FString UEvsBehaviorEditSubsystem::ProgramNameOfPerson(int32 PersonId) const
{
	const UEvsPartySubsystem* Party = GetGameInstance()->GetSubsystem<UEvsPartySubsystem>();
	const UEvsMasterDataSubsystem* Master = GetGameInstance()->GetSubsystem<UEvsMasterDataSubsystem>();
	const FEvsPartyMember* Member = Party ? EvsParty::Find(Party->GetRoster(), PersonId) : nullptr;
	const FEvsUnitTypeDef* Type = (Member && Master) ? Master->Get().FindUnitType(Member->UnitType) : nullptr;
	if (!Member || !Type || Member->Protagonist)
	{
		return FString();
	}
	const FString Name = EvsParty::BehaviorNameFor(*Member, *Type);
	return GetPrograms().ContainsByPredicate([&Name](const FEvsBehaviorProgram& P) { return P.Name == Name; }) ? Name : Type->Behavior;
}

bool UEvsBehaviorEditSubsystem::SelectProgramNamed(const FString& Name)
{
	const int32 Index = Programs.IndexOfByPredicate([&Name](const FEvsBehaviorProgram& P) { return P.Name == Name; });
	if (Index == INDEX_NONE)
	{
		return false;
	}
	if (Index != SelectedProgram)
	{
		SelectedProgram = Index;
		SelectedLine = 0;
	}
	return true;
}

bool UEvsBehaviorEditSubsystem::FollowPerson(int32 PersonId)
{
	const FString Name = ProgramNameOfPerson(PersonId);
	FollowedPersonId = PersonId;
	FollowedProgram = Name;
	return !Name.IsEmpty() && SelectProgramNamed(Name);
}

bool UEvsBehaviorEditSubsystem::MakePersonalProgram(FEvsPartyRoster& InOutRoster, int32 PersonId, FString& OutMessage)
{
	const UEvsMasterDataSubsystem* Master = GetGameInstance()->GetSubsystem<UEvsMasterDataSubsystem>();
	FEvsPartyMember* Member = EvsParty::Find(InOutRoster, PersonId);
	if (!Member)
	{
		OutMessage = TEXT("この人だけのプログラムを作れません：その人は名簿にいません");
		return false;
	}
	if (Member->Protagonist)
	{
		OutMessage = TEXT("この人だけのプログラムを作れません：主人公は行動プログラムでは動きません（仲間を選んでください）");
		return false;
	}
	const FEvsUnitTypeDef* Type = Master ? Master->Get().FindUnitType(Member->UnitType) : nullptr;
	if (!Type)
	{
		OutMessage = FString::Printf(TEXT("この人だけのプログラムを作れません：%s の種類が分かりません"), *Member->Name);
		return false;
	}
	const FString PersonalName = EvsParty::PersonalProgramName(PersonId);
	const bool bAlready = Member->BehaviorOverride == PersonalName && Programs.ContainsByPredicate([&PersonalName](const FEvsBehaviorProgram& P) { return P.Name == PersonalName; });
	const FString BaseName = EvsParty::BehaviorNameFor(*Member, *Type);
	FString Name;
	FString Error;
	if (!EvsBehaviorEdit::MakePersonalProgram(Programs, *Member, *Type, Name, Error))
	{
		OutMessage = TEXT("この人だけのプログラムを作れません：") + Error;
		return false;
	}
	bHasUndo = false;
	SelectProgramNamed(Name);
	FollowedPersonId = PersonId;
	FollowedProgram = Name;
	if (bAlready)
	{
		OutMessage = FString::Printf(TEXT("%s は、もうこの人だけのプログラム「%s」を使っています"), *Member->Name, *Name);
		return true;
	}
	OutMessage = FString::Printf(TEXT("%s だけのプログラム「%s」を作りました（元は「%s」の写し。記録すると残る）"), *Member->Name, *Name, *BaseName);
	const FEvsBehaviorProgram* Made = Programs.FindByPredicate([&Name](const FEvsBehaviorProgram& P) { return P.Name == Name; });
	if (Made)
	{
		TArray<FString> Texts;
		for (const EvsBehaviorEdit::FEvsBlockIssue& Issue : EvsBehaviorEdit::FindUnusableBlocks(*Made, *Member, *Type))
		{
			Texts.Add(Issue.Text);
		}
		if (Texts.Num() > 0)
		{
			OutMessage += TEXT("　使えない行動があります：") + FString::Join(Texts, TEXT(" / "));
		}
	}
	return true;
}

bool UEvsBehaviorEditSubsystem::ClearPersonalProgram(FEvsPartyRoster& InOutRoster, int32 PersonId, FString& OutMessage)
{
	const UEvsMasterDataSubsystem* Master = GetGameInstance()->GetSubsystem<UEvsMasterDataSubsystem>();
	FEvsPartyMember* Member = EvsParty::Find(InOutRoster, PersonId);
	if (!Member)
	{
		OutMessage = TEXT("この人だけのプログラムをやめられません：その人は名簿にいません");
		return false;
	}
	if (Member->BehaviorOverride != EvsParty::PersonalProgramName(PersonId))
	{
		OutMessage = FString::Printf(TEXT("%s は、この人だけのプログラムを使っていません"), *Member->Name);
		return false;
	}
	FString Error;
	if (!EvsBehaviorEdit::ClearPersonalProgram(Programs, *Member, Error))
	{
		OutMessage = Error;
		return false;
	}
	bHasUndo = false;
	const FEvsUnitTypeDef* Type = Master ? Master->Get().FindUnitType(Member->UnitType) : nullptr;
	const FString RoleName = Type ? EvsParty::BehaviorNameFor(*Member, *Type) : FString();
	FollowedPersonId = PersonId;
	FollowedProgram = RoleName;
	if (!SelectProgramNamed(RoleName))
	{
		SelectedProgram = FMath::Clamp(SelectedProgram, 0, FMath::Max(0, Programs.Num() - 1));
		SelectedLine = 0;
	}
	OutMessage = FString::Printf(TEXT("%s は、この人だけのプログラムをやめて、役割のプログラム「%s」へ戻りました"), *Member->Name, *RoleName);
	return true;
}

TArray<FString> UEvsBehaviorEditSubsystem::DescribeViewedIssues() const
{
	TArray<FString> Out;
	if (!Programs.IsValidIndex(SelectedProgram))
	{
		return Out;
	}
	const FEvsPartyMember* Member = nullptr;
	const FEvsUnitTypeDef* Type = nullptr;
	if (ResolveOwner(Programs[SelectedProgram], true, Member, Type))
	{
		for (const EvsBehaviorEdit::FEvsBlockIssue& Issue : EvsBehaviorEdit::FindUnusableBlocks(Programs[SelectedProgram], *Member, *Type))
		{
			Out.Add(Issue.Text);
		}
	}
	return Out;
}

void UEvsPartySubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Collection.InitializeDependency<UEvsMasterDataSubsystem>();
	Super::Initialize(Collection);
	ResetToInitial();
}

void UEvsPartySubsystem::ResetToInitial()
{
	Roster = FEvsPartyRoster();
	SelectedPersonId = 0;	// はじめから：前の選びは持ち越さない
	if (const UEvsMasterDataSubsystem* Master = GetGameInstance()->GetSubsystem<UEvsMasterDataSubsystem>())
	{
		for (const FEvsPersonDef& Person : Master->Get().People)
		{
			if (!Person.InitiallyJoined)
			{
				continue;	// 雇い場で雇うまでは仲間でない
			}
			FString Error;
			if (!EvsParty::AddMember(Roster, Person, Error))
			{
				UE_LOG(LogEvsGame, Error, TEXT("名簿へ加えられません: %s"), *Error);
			}
		}
	}
	OnChanged.Broadcast();
}

void UEvsPartySubsystem::SetRoster(const FEvsPartyRoster& InRoster)
{
	const FString Before = SelectedName();
	Roster = InRoster;
	SettleSelection(Before);
	OnChanged.Broadcast();
}

FString UEvsPartySubsystem::SelectedName() const
{
	const FEvsPartyMember* Member = SelectedPersonId != 0 ? EvsParty::Find(Roster, SelectedPersonId) : nullptr;
	return Member ? Member->Name : FString();
}

void UEvsPartySubsystem::SettleSelection(const FString& NameBefore)
{
	bool bLost = false;
	SelectedPersonId = EvsPartyView::SettleSelection(GetRows(), SelectedPersonId, bLost);
	if (bLost)
	{
		if (UEvsNoticeSubsystem* Notice = GetGameInstance() ? GetGameInstance()->GetSubsystem<UEvsNoticeSubsystem>() : nullptr)
		{
			Notice->Post(EvsPartyView::LostSelectionNotice(NameBefore));
		}
	}
}

TArray<int32> UEvsPartySubsystem::GetRows() const
{
	// 表の見出しで並べ替え・絞り込みをしていれば、その順（DEC-428）。
	return EvsMenuGrid::ApplyPersonView(GetGameInstance(), EvsPartyView::Rows(Roster, Sort, Filter));
}

int32 UEvsPartySubsystem::GetSelectedPersonId() const
{
	return EvsPartyView::KeepSelection(GetRows(), SelectedPersonId);
}

void UEvsPartySubsystem::CycleSort()
{
	SelectedPersonId = GetSelectedPersonId();
	// キーの並べ替えは、見出しで選んだ並べ替えより後から来た指示なので、見出しの方をやめる。
	if (UEvsGridSubsystem* Grid = GetGameInstance() ? GetGameInstance()->GetSubsystem<UEvsGridSubsystem>() : nullptr)
	{
		Grid->View(EvsMenuGrid::Party).SortColumn = NAME_None;
	}
	Sort = static_cast<EEvsPartySort>((static_cast<int32>(Sort) + 1) % static_cast<int32>(EEvsPartySort::Count));
	SelectedPersonId = GetSelectedPersonId();
}

void UEvsPartySubsystem::CycleFilter()
{
	SelectedPersonId = GetSelectedPersonId();
	const FString Before = SelectedName();
	Filter = (Filter + 1) % EvsPartyView::FilterCount;
	SettleSelection(Before);
}

void UEvsPartySubsystem::MoveSelection(int32 Direction)
{
	const TArray<int32> Rows = GetRows();
	if (Rows.Num() == 0)
	{
		SelectedPersonId = 0;
		return;
	}
	const int32 At = Rows.Find(GetSelectedPersonId());
	SelectedPersonId = Rows[FMath::Clamp((At == INDEX_NONE ? 0 : At) + Direction, 0, Rows.Num() - 1)];
}

void UEvsPartySubsystem::CycleEquipSlot(int32 Direction)
{
	const int32 Count = static_cast<int32>(EEvsEquipSlot::Count);
	EquipSlot = ((EquipSlot + Direction) % Count + Count) % Count;
}

void UEvsPartySubsystem::MoveItemCursor(int32 Direction, int32 ItemCount)
{
	ItemCursor = ItemCount > 0 ? FMath::Clamp(ItemCursor + Direction, 0, ItemCount - 1) : 0;
}

bool UEvsPartySubsystem::SelectPerson(int32 PersonId)
{
	if (!GetRows().Contains(PersonId))
	{
		return false;
	}
	SelectedPersonId = PersonId;
	return true;
}

void UEvsPartySubsystem::CycleRecruitTier(int32 Direction, const TArray<int32>& HireRanks)
{
	if (HireRanks.Num() == 0)
	{
		return;
	}
	const int32 At = HireRanks.IndexOfByKey(RecruitTier);
	const int32 Next = ((At == INDEX_NONE ? 0 : At) + (Direction >= 0 ? 1 : -1) + HireRanks.Num()) % HireRanks.Num();	// 端では反対の端へ回る
	RecruitTier = HireRanks[Next];
}

EvsGrowth::FExpResult UEvsPartySubsystem::AwardExp(int32 Exp, int32 KillerPersonId)
{
	const UEvsMasterDataSubsystem* Master = GetGameInstance()->GetSubsystem<UEvsMasterDataSubsystem>();
	if (!Master)
	{
		return EvsGrowth::FExpResult();	// 表が無ければ配らない（成長の表はマスターデータ）
	}
	const EvsGrowth::FExpResult Result = EvsGrowth::AwardExp(Roster, Exp, KillerPersonId, Master->Get().Growth);
	if (Exp > 0)
	{
		OnChanged.Broadcast();
	}
	return Result;
}

bool UEvsPartySubsystem::MarkFallen(int32 PersonId, bool& bOutRemoved)
{
	bOutRemoved = false;
	const FEvsPartyMember* Member = EvsParty::Find(Roster, PersonId);
	if (!Member)
	{
		return false;
	}
	if (Member->bMercenary)
	{
		FString Error;
		const FString Before = SelectedName();
		bOutRemoved = EvsParty::RemoveMember(Roster, PersonId, Error);
		SettleSelection(Before);
		OnChanged.Broadcast();
		return bOutRemoved;
	}
	return SetMemberState(PersonId, EEvsMemberState::Down);
}

bool UEvsPartySubsystem::SetMemberState(int32 PersonId, EEvsMemberState State)
{
	FEvsPartyMember* Member = EvsParty::Find(Roster, PersonId);
	if (!Member)
	{
		return false;
	}
	if (Member->State != State)
	{
		const FString Before = SelectedName();
		Member->State = State;
		SettleSelection(Before);	// 絞り込みによっては、状態が変わると一覧から消える
		OnChanged.Broadcast();
	}
	return true;
}

// ---------------- UEvsInventorySubsystem ----------------

void UEvsInventorySubsystem::SetState(const FEvsInventoryState& InState)
{
	State = InState;
	OnChanged.Broadcast();
}

int32 UEvsInventorySubsystem::GetCount(FName ItemId) const
{
	return EvsInventory::GetCount(State, ItemId);
}

bool UEvsInventorySubsystem::AddItem(FName ItemId, int32 Count)
{
	const UEvsMasterDataSubsystem* Master = GetGameInstance()->GetSubsystem<UEvsMasterDataSubsystem>();
	if (!Master || !Master->Get().FindItem(ItemId))
	{
		UE_LOG(LogEvsGame, Error, TEXT("マスターデータに無い品物は受け取れません: %s"), *ItemId.ToString());
		return false;
	}
	if (!EvsInventory::Add(State, ItemId, Count))
	{
		return false;
	}
	OnChanged.Broadcast();
	return true;
}

bool UEvsInventorySubsystem::RemoveItem(FName ItemId, int32 Count)
{
	if (!EvsInventory::Remove(State, ItemId, Count))
	{
		return false;
	}
	OnChanged.Broadcast();
	return true;
}

bool UEvsInventorySubsystem::AddGold(int32 Amount)
{
	if (!EvsInventory::AddGold(State, Amount))
	{
		return false;
	}
	OnChanged.Broadcast();
	return true;
}

bool UEvsInventorySubsystem::SpendGold(int32 Amount)
{
	if (!EvsInventory::SpendGold(State, Amount))
	{
		return false;
	}
	OnChanged.Broadcast();
	return true;
}

// ---------------- UEvsQuestSubsystem ----------------

void UEvsQuestSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Collection.InitializeDependency<UEvsMasterDataSubsystem>();
	Collection.InitializeDependency<UEvsPartySubsystem>();
	Collection.InitializeDependency<UEvsInventorySubsystem>();
	Collection.InitializeDependency<UEvsNoticeSubsystem>();
	Collection.InitializeDependency<UEvsProgressSubsystem>();
	Super::Initialize(Collection);
	ResetToInitial();
}

void UEvsQuestSubsystem::ResetToInitial()
{
	Log = FEvsQuestLog();
	if (const UEvsMasterDataSubsystem* Master = GetGameInstance()->GetSubsystem<UEvsMasterDataSubsystem>())
	{
		for (const FEvsQuestDef& Def : Master->Get().Quests)
		{
			if (Def.AutoAccept)
			{
				EvsQuest::Accept(Log, Def);
			}
		}
	}
	OnChanged.Broadcast();
}

void UEvsQuestSubsystem::SetLog(const FEvsQuestLog& InLog)
{
	Log = InLog;
	OnChanged.Broadcast();
}

bool UEvsQuestSubsystem::Accept(FName QuestId)
{
	const UEvsMasterDataSubsystem* Master = GetGameInstance()->GetSubsystem<UEvsMasterDataSubsystem>();
	const FEvsQuestDef* Def = Master ? Master->Get().FindQuest(QuestId) : nullptr;
	if (!Def || !EvsQuest::Accept(Log, *Def))
	{
		return false;
	}
	OnChanged.Broadcast();
	return true;
}

void UEvsQuestSubsystem::NotifyKill(FName KilledUnitType)
{
	const UEvsMasterDataSubsystem* Master = GetGameInstance()->GetSubsystem<UEvsMasterDataSubsystem>();
	if (!Master)
	{
		return;
	}
	bool bChanged = false;
	for (const FEvsQuestDef& Def : Master->Get().Quests)
	{
		if (!EvsQuest::NotifyKill(Log, Def, KilledUnitType))
		{
			continue;
		}
		bChanged = true;
		const FEvsQuestProgress* Progress = EvsQuest::Find(Log, Def.Id);
		if (Progress && Progress->State == EEvsQuestState::Completed)
		{
			PostGoalReached(Def);
		}
	}
	if (bChanged)
	{
		OnChanged.Broadcast();
	}
}

void UEvsQuestSubsystem::NotifyTalk(FName TalkerId)
{
	const UEvsMasterDataSubsystem* Master = GetGameInstance()->GetSubsystem<UEvsMasterDataSubsystem>();
	if (!Master)
	{
		return;
	}
	bool bChanged = false;
	for (const FEvsQuestDef& Def : Master->Get().Quests)
	{
		if (EvsQuest::NotifyTalk(Log, Def, TalkerId))
		{
			bChanged = true;
			PostGoalReached(Def);
		}
	}
	if (bChanged)
	{
		OnChanged.Broadcast();
	}
}

void UEvsQuestSubsystem::UpdateGoals(const FVector2D& HeroM, TFunctionRef<bool(FName, FVector2D&)> TalkerLocationM)
{
	const UEvsMasterDataSubsystem* Master = GetGameInstance()->GetSubsystem<UEvsMasterDataSubsystem>();
	const UEvsInventorySubsystem* Inventory = GetGameInstance()->GetSubsystem<UEvsInventorySubsystem>();
	if (!Master)
	{
		return;
	}
	bool bChanged = false;
	for (const FEvsQuestDef& Def : Master->Get().Quests)
	{
		const FEvsQuestProgress* Before = EvsQuest::Find(Log, Def.Id);
		if (!Before || (Before->State != EEvsQuestState::Active && Before->State != EEvsQuestState::Completed))
		{
			continue;
		}
		const EEvsQuestState OldState = Before->State;
		bool bThis = false;
		switch (Def.Kind)
		{
		case EEvsQuestKind::Collect:
			bThis = Inventory && EvsQuest::UpdateCollect(Log, Def, Inventory->GetCount(Def.TargetItem));
			break;
		case EEvsQuestKind::Reach:
			bThis = EvsQuest::NotifyLocation(Log, Def, HeroM);
			break;
		case EEvsQuestKind::Escort:
		{
			FVector2D EscortM;
			bThis = TalkerLocationM(Def.TargetTalker, EscortM) && EvsQuest::NotifyLocation(Log, Def, EscortM);
			break;
		}
		default:
			break;
		}
		if (!bThis)
		{
			continue;
		}
		bChanged = true;
		const FEvsQuestProgress* After = EvsQuest::Find(Log, Def.Id);
		if (After && After->State == EEvsQuestState::Completed && OldState != EEvsQuestState::Completed)
		{
			PostGoalReached(Def);
		}
	}
	if (bChanged)
	{
		OnChanged.Broadcast();
	}
}

const FEvsQuestDef* UEvsQuestSubsystem::FindFor(FName GiverId, EEvsQuestState State) const
{
	const UEvsMasterDataSubsystem* Master = GetGameInstance()->GetSubsystem<UEvsMasterDataSubsystem>();
	if (!Master || GiverId.IsNone())
	{
		return nullptr;
	}
	for (const FEvsQuestDef& Def : Master->Get().Quests)
	{
		if (Def.Giver != GiverId)
		{
			continue;
		}
		if (State == EEvsQuestState::Inactive)
		{
			if (EvsQuest::IsOffered(Log, Def))
			{
				return &Def;
			}
			continue;
		}
		const FEvsQuestProgress* Progress = EvsQuest::Find(Log, Def.Id);
		if (Progress && Progress->State == State)
		{
			return &Def;
		}
	}
	return nullptr;
}

const FEvsQuestDef* UEvsQuestSubsystem::FindOfferFor(FName GiverId) const { return FindFor(GiverId, EEvsQuestState::Inactive); }
const FEvsQuestDef* UEvsQuestSubsystem::FindReportFor(FName GiverId) const { return FindFor(GiverId, EEvsQuestState::Completed); }
const FEvsQuestDef* UEvsQuestSubsystem::FindActiveFor(FName GiverId) const { return FindFor(GiverId, EEvsQuestState::Active); }

bool UEvsQuestSubsystem::Report(FName QuestId, FString& OutMessage)
{
	const UEvsMasterDataSubsystem* Master = GetGameInstance()->GetSubsystem<UEvsMasterDataSubsystem>();
	UEvsInventorySubsystem* Inventory = GetGameInstance()->GetSubsystem<UEvsInventorySubsystem>();
	const FEvsQuestDef* Def = Master ? Master->Get().FindQuest(QuestId) : nullptr;
	const FEvsQuestProgress* Progress = Def ? EvsQuest::Find(Log, QuestId) : nullptr;
	if (!Def || !Progress || Progress->State != EEvsQuestState::Completed)
	{
		OutMessage = TEXT("報告できるクエストがありません");
		return false;
	}
	// 集める：渡す品物がそろっているかを、報告のときにもう一度確かめる（持ち物が減っていれば進行中へ戻す）。
	if (Def->Kind == EEvsQuestKind::Collect)
	{
		const int32 Need = FMath::Max(1, Def->TargetCount);
		if (!Inventory || Inventory->GetCount(Def->TargetItem) < Need)
		{
			EvsQuest::UpdateCollect(Log, *Def, Inventory ? Inventory->GetCount(Def->TargetItem) : 0);
			OnChanged.Broadcast();
			OutMessage = FString::Printf(TEXT("%s：品物が足りません"), *Def->Title);
			return false;
		}
	}
	// 報酬の品が持ち物に入らないとき（同じ品は 99 個まで。DEC-174）は、報告を受けない。受けると、品だけが消えてクエストが済みになる（仕様書 10.10.02）。
	// 報酬を失わないよう、報告待ちのまま残す。集める品と報酬の品が同じなら、渡した後の数で数える（EvsQuest::RewardFits）。
	if (Inventory && !EvsQuest::RewardFits(Inventory->GetState(), *Def))
	{
		OutMessage = FString::Printf(TEXT("%s：持ち物がいっぱいで、報酬の品を受け取れません（同じ品は %d 個まで）"), *Def->Title, EvsInventory::MaxStack);
		return false;
	}
	if (Def->Kind == EEvsQuestKind::Collect)
	{
		Inventory->RemoveItem(Def->TargetItem, Def->TargetCount > 0 ? Def->TargetCount : 1);
	}
	// 報酬は「受け取った」に変えられたときだけ渡す（二重に渡さない）。
	if (!EvsQuest::ClaimReward(Log, *Def))
	{
		OutMessage = TEXT("報告できるクエストがありません");
		return false;
	}
	GrantReward(*Def);
	OnChanged.Broadcast();
	OutMessage = EvsQuest::HasReward(*Def) ? FString::Printf(TEXT("クエスト報告：%s（報酬 %d ゴールド）"), *Def->Title, Def->RewardGold)
		: FString::Printf(TEXT("クエスト報告：%s"), *Def->Title);
	return true;
}

bool UEvsQuestSubsystem::IsEscorting(FName TalkerId) const
{
	const UEvsMasterDataSubsystem* Master = GetGameInstance()->GetSubsystem<UEvsMasterDataSubsystem>();
	if (!Master || TalkerId.IsNone())
	{
		return false;
	}
	for (const FEvsQuestDef& Def : Master->Get().Quests)
	{
		const FEvsQuestProgress* Progress = Def.Kind == EEvsQuestKind::Escort && Def.TargetTalker == TalkerId ? EvsQuest::Find(Log, Def.Id) : nullptr;
		if (Progress && Progress->State == EEvsQuestState::Active)
		{
			return true;
		}
	}
	return false;
}

void UEvsQuestSubsystem::PostGoalReached(const FEvsQuestDef& Def)
{
	const UEvsMasterDataSubsystem* Master = GetGameInstance()->GetSubsystem<UEvsMasterDataSubsystem>();
	const FEvsTalkerDef* Giver = Master ? Master->Get().Scenario.Talkers.FindByPredicate([&Def](const FEvsTalkerDef& T) { return T.Id == Def.Giver; }) : nullptr;
	if (UEvsNoticeSubsystem* Notice = GetGameInstance()->GetSubsystem<UEvsNoticeSubsystem>())
	{
		Notice->Post(Giver ? FString::Printf(TEXT("クエスト「%s」の目標を果たした（%s へ報告する）"), *Def.Title, *Giver->Name)
			: FString::Printf(TEXT("クエスト「%s」の目標を果たした"), *Def.Title));
	}
}

void UEvsQuestSubsystem::GrantReward(const FEvsQuestDef& Def)
{
	UGameInstance* GameInstance = GetGameInstance();
	if (UEvsInventorySubsystem* Inventory = GameInstance->GetSubsystem<UEvsInventorySubsystem>())
	{
		Inventory->AddGold(Def.RewardGold);
		if (!Def.RewardItem.IsNone() && Def.RewardItemCount > 0)
		{
			Inventory->AddItem(Def.RewardItem, Def.RewardItemCount);
		}
	}
	if (UEvsPartySubsystem* Party = GameInstance->GetSubsystem<UEvsPartySubsystem>())
	{
		const EvsGrowth::FExpResult Exp = Party->AwardExp(Def.RewardExp);
		if (Exp.HeroLevelUps > 0)
		{
			// 敵を倒したときと同じく、上がった強さをすぐ反映する（DEC-213。クエストの経験値では反映されていなかった）。
			if (UEvsNoticeSubsystem* LevelNotice = GameInstance->GetSubsystem<UEvsNoticeSubsystem>())
			{
				LevelNotice->Post(TEXT("主人公のレベルが上がった"));
			}
			const FEvsPartyMember* Hero = EvsParty::FindProtagonist(Party->GetRoster());
			const UWorld* World = GameInstance->GetWorld();
			AEvsGameMode* GameMode = World ? World->GetAuthGameMode<AEvsGameMode>() : nullptr;
			if (Hero && GameMode)
			{
				GameMode->RefreshMemberStats(Hero->PersonId);
			}
		}
	}
	// 町の人の台詞を、クエストを終えた後のものへ変えられるように印を立てる（DEC-185）。
	if (UEvsProgressSubsystem* Progress = GameInstance->GetSubsystem<UEvsProgressSubsystem>())
	{
		Progress->SetFlag(EvsQuest::DoneFlagName(Def.Id));
	}
	if (UEvsNoticeSubsystem* Notice = GameInstance->GetSubsystem<UEvsNoticeSubsystem>())
	{
		Notice->Post(EvsQuest::HasReward(Def) ? FString::Printf(TEXT("クエスト達成：%s（報酬 %d ゴールド）"), *Def.Title, Def.RewardGold)
			: FString::Printf(TEXT("クエスト達成：%s"), *Def.Title));
	}
}

// ---------------- UEvsSaveSubsystem ----------------

FString UEvsSaveSubsystem::GetSlotPath(const FString& Slot)
{
	return FPaths::ProjectSavedDir() / TEXT("SaveGames") / (Slot + TEXT(".json"));
}

FString UEvsSaveSubsystem::GetSlotPrefix()
{
#if !UE_BUILD_SHIPPING
	if (FParse::Param(FCommandLine::Get(), TEXT("EvsPlayTest")))
	{
		return TEXT("playtest_");
	}
	if (EvsBenchPlan::UsesOwnSlots(FCommandLine::Get()))
	{
		return TEXT("bench_");	// 計測の起動。利用者の記録と設定に触らない
	}
#endif
	return GIsAutomationTesting ? TEXT("autotest_") : TEXT("");
}

FString UEvsSaveSubsystem::SlotName(int32 Index)
{
	const FString Base = EvsSave::SlotBaseName(Index);
	return Base.IsEmpty() ? Base : GetSlotPrefix() + Base;
}

FEvsSaveSummary UEvsSaveSubsystem::ReadSummary(const FString& Slot) const
{
	FEvsSaveSummary Summary;
	FString Json;
	if (Slot.IsEmpty() || !FFileHelper::LoadFileToString(Json, *GetSlotPath(Slot)))
	{
		return Summary;
	}
	FEvsSaveData Data;
	FString Error;
	if (!EvsSave::FromJson(Json, Data, Error))
	{
		Summary.bExists = true;	// あるが読めない（壊れている・新しすぎる）。消さずに残す
		return Summary;
	}
	return EvsSave::Summarize(Data);
}

bool UEvsSaveSubsystem::AnySlotExists() const
{
	for (int32 Index = 0; Index < EvsSave::SlotCount; ++Index)
	{
		if (DoesSlotExist(SlotName(Index)))
		{
			return true;
		}
	}
	return false;
}

bool UEvsSaveSubsystem::DoesSlotExist(const FString& Slot) const
{
	return FPaths::FileExists(GetSlotPath(Slot));
}

bool UEvsSaveSubsystem::SaveToSlot(const FString& Slot, const FVector& PlayerLocation, FString& OutError)
{
	UGameInstance* GameInstance = GetGameInstance();
	FEvsSaveData Data;
	Data.FormatVersion = EvsSave::CurrentFormatVersion;
	Data.StoryRevision = EvsSave::CurrentStoryRevision;
	Data.SavedAt = FDateTime::Now().ToIso8601();
	Data.PlayerLocation = PlayerLocation;
	Data.Roster = GameInstance->GetSubsystem<UEvsPartySubsystem>()->GetRoster();
	Data.Inventory = GameInstance->GetSubsystem<UEvsInventorySubsystem>()->GetState();
	Data.QuestLog = GameInstance->GetSubsystem<UEvsQuestSubsystem>()->GetLog();
	if (const UEvsUnitSubsystem* Units = GetWorld() ? GetWorld()->GetSubsystem<UEvsUnitSubsystem>() : nullptr)
	{
		Data.PartyOrder = Units->GetPartyOrder();
	}
	UEvsProgressSubsystem* Progress = GameInstance->GetSubsystem<UEvsProgressSubsystem>();
	Progress->GetFlags(Data.Flags);
	Data.Behaviors = GameInstance->GetSubsystem<UEvsBehaviorEditSubsystem>()->GetPrograms();
	Data.PlayTimeSec = Progress->PlayTimeSec;
	Data.TimeOfDayHours = Progress->TimeOfDayHours;
	Data.ChapterId = Progress->ChapterId;
	Data.ChapterStep = Progress->ChapterStep;
	Data.PaperMarks = Progress->PaperMarks;
	Data.DayIndex = Progress->DayIndex;

	FString Json;
	if (!EvsSave::ToJson(Data, Json))
	{
		OutError = TEXT("保存データを作れません");
		return false;
	}
	const FString Path = GetSlotPath(Slot);
	const FString TempPath = Path + TEXT(".tmp");
	if (!FFileHelper::SaveStringToFile(Json, *TempPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		OutError = FString::Printf(TEXT("保存先へ書けません: %s"), *TempPath);
		return false;
	}
	// 書いたものが読めることを確かめてから、前の保存を置き換える。
	FString CheckJson;
	FEvsSaveData Check;
	FString CheckError;
	if (!FFileHelper::LoadFileToString(CheckJson, *TempPath) || !EvsSave::FromJson(CheckJson, Check, CheckError))
	{
		IFileManager::Get().Delete(*TempPath);
		OutError = FString::Printf(TEXT("書いた保存データを読み直せません: %s"), *CheckError);
		return false;
	}
	if (!IFileManager::Get().Move(*Path, *TempPath, true, true))
	{
		OutError = FString::Printf(TEXT("保存データを置き換えられません: %s"), *Path);
		return false;
	}
	return true;
}

bool UEvsSaveSubsystem::LoadFromSlot(const FString& Slot, FVector& OutPlayerLocation, FString& OutError)
{
	const FString Path = GetSlotPath(Slot);
	FString Json;
	if (!FFileHelper::LoadFileToString(Json, *Path))
	{
		OutError = FString::Printf(TEXT("保存データがありません: %s"), *Path);
		return false;
	}
	FEvsSaveData Data;
	if (!EvsSave::FromJson(Json, Data, OutError))
	{
		return false;
	}
	UGameInstance* GameInstance = GetGameInstance();
	EvsEquipment::MigrateLegacyAccessory(Data.Roster, Data.Inventory);	// 装飾品の欄は無くなった（DEC-174）
	// いまのデータに無い人物と品を外す。人物の種類が無ければ、ここで断る（まだ何も変えていない。DEC-344・348）。
	const UEvsMasterDataSubsystem* Master = GameInstance->GetSubsystem<UEvsMasterDataSubsystem>();
	if (Master && Master->IsLoaded())
	{
		EvsSave::FDataFix Fix;
		if (!EvsSave::FitToData(Data, Master->Get().People, Master->Get().UnitTypes, Master->Get().Items, Fix, OutError))
		{
			return false;
		}
		if (Fix.RemovedPeople.Num() > 0)
		{
			UE_LOG(LogEvsGame, Warning, TEXT("記録の人物がデータに無いので、名簿から外しました（%d 人）：%s"), Fix.RemovedPeople.Num(), *FString::Join(Fix.RemovedPeople, TEXT("、")));
		}
		if (Fix.RemovedItemCount > 0)
		{
			UE_LOG(LogEvsGame, Warning, TEXT("記録の品がデータに無いので、外しました（%d 個）：%s"), Fix.RemovedItemCount,
				*FString::JoinBy(Fix.UnknownItems, TEXT("、"), [](const FName& Id) { return Id.ToString(); }));
		}
		if (Fix.LostGearCount > 0)
		{
			UE_LOG(LogEvsGame, Warning, TEXT("外した人の装備のうち、持ち物がいっぱいで戻せない分を失いました（%d 個）"), Fix.LostGearCount);
		}
	}
	GameInstance->GetSubsystem<UEvsPartySubsystem>()->ClearSelection();	// 前の遊びの選びは、読み込んだ名簿で探さない
	GameInstance->GetSubsystem<UEvsPartySubsystem>()->SetRoster(Data.Roster);
	GameInstance->GetSubsystem<UEvsInventorySubsystem>()->SetState(Data.Inventory);
	GameInstance->GetSubsystem<UEvsQuestSubsystem>()->SetLog(Data.QuestLog);
	UEvsProgressSubsystem* Progress = GameInstance->GetSubsystem<UEvsProgressSubsystem>();
	Progress->SetFlags(Data.Flags);
	GameInstance->GetSubsystem<UEvsBehaviorEditSubsystem>()->SetPrograms(Data.Behaviors);
	Progress->PlayTimeSec = Data.PlayTimeSec;
	Progress->TimeOfDayHours = FMath::Clamp(Data.TimeOfDayHours, 0.0, 23.999);
	Progress->DayIndex = FMath::Max(0, Data.DayIndex);
	// 章の ID が無い・一覧に無い記録は、第 1 章に戻す（DEC-369(8)）。手順と印は変えない。章の一覧が読めていないときは、確かめずに使う。
	const bool bUnknownChapter = !Data.ChapterId.IsNone() && Master && Master->IsLoaded() && Master->Get().Chapters.Chapters.Num() > 0
		&& !EvsChapter::Find(Master->Get().Chapters, Data.ChapterId);
	if (bUnknownChapter)
	{
		UE_LOG(LogEvsGame, Warning, TEXT("記録の章「%s」が一覧にありません。第 1 章に戻します"), *Data.ChapterId.ToString());
	}
	Progress->ChapterId = Data.ChapterId.IsNone() || bUnknownChapter ? EvsChapter::FirstChapter : Data.ChapterId;
	Progress->ChapterStep = FMath::Max(0, Data.ChapterStep);
	Progress->PaperMarks = Data.PaperMarks;
	if (UEvsUnitSubsystem* Units = GetWorld() ? GetWorld()->GetSubsystem<UEvsUnitSubsystem>() : nullptr)
	{
		Units->SetPartyOrder(Data.PartyOrder);
		Units->SetPersonOrders(EvsParty::PersonOrders(Data.Roster));	// 組・1 人への号令（DEC-171）
	}
	OutPlayerLocation = Data.PlayerLocation;
	return true;
}

// ---------------- UEvsAudioSubsystem ----------------

namespace
{
	// 手続き型の音へ、PCM（16 ビット・モノラル）を 1 回ぶん流し込む。
	void QueuePcm(USoundWaveProcedural* Wave, const TArray<int16>& Pcm)
	{
		if (Wave && Pcm.Num() > 0)
		{
			Wave->QueueAudio(reinterpret_cast<const uint8*>(Pcm.GetData()), Pcm.Num() * static_cast<int32>(sizeof(int16)));
		}
	}

	constexpr double MinSfxIntervalSec = 0.06;	// 同じ効果音を、これより短い間隔では鳴らし直さない（戦闘で毎コマ当たっても鳴りっぱなしにならない）
}

void UEvsAudioSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UEvsMasterDataSubsystem>();
	Collection.InitializeDependency<UEvsSettingsSubsystem>();
	if (UEvsSettingsSubsystem* Settings = GetGameInstance() ? GetGameInstance()->GetSubsystem<UEvsSettingsSubsystem>() : nullptr)
	{
		SettingsChangedHandle = Settings->OnChanged.AddUObject(this, &UEvsAudioSubsystem::RefreshVolumes);
	}
	UpdateMusic();	// 始めの場面（地上）の曲を決める。装置があれば鳴らす
}

void UEvsAudioSubsystem::Deinitialize()
{
	if (SettingsChangedHandle.IsValid())
	{
		if (UEvsSettingsSubsystem* Settings = GetGameInstance() ? GetGameInstance()->GetSubsystem<UEvsSettingsSubsystem>() : nullptr)
		{
			Settings->OnChanged.Remove(SettingsChangedHandle);
		}
		SettingsChangedHandle.Reset();
	}
	StopMusic();
	for (const FEvsActiveSfx& Sfx : ActiveSfx)
	{
		if (IsValid(Sfx.Component))
		{
			Sfx.Component->Stop();
		}
	}
	ActiveSfx.Reset();
	Super::Deinitialize();
}

const FEvsAudioFile* UEvsAudioSubsystem::GetAudioData() const
{
	const UEvsMasterDataSubsystem* Master = GetGameInstance() ? GetGameInstance()->GetSubsystem<UEvsMasterDataSubsystem>() : nullptr;
	return (Master && Master->IsLoaded()) ? &Master->Get().Audio : nullptr;
}

bool UEvsAudioSubsystem::HasOutputDevice()
{
	return GEngine && GEngine->UseSound() && GEngine->GetMainAudioDeviceRaw() != nullptr;
}

UEvsAudioSubsystem::FPcmPtr UEvsAudioSubsystem::GetPcm(const FEvsAudioCueDef& Cue)
{
	if (const FPcmPtr* Found = PcmCache.Find(Cue.Id))
	{
		return *Found;
	}
	EvsChiptune::FScore Score;
	FString Error;
	if (!EvsAudio::BuildScore(Cue, Score, Error))
	{
		bool bAlready = false;
		LoggedProblems.Add(Cue.Id, &bAlready);
		if (!bAlready)
		{
			UE_LOG(LogEvsGame, Warning, TEXT("音を作れません: %s"), *Error);
		}
		return nullptr;
	}
	TSharedRef<TArray<int16>, ESPMode::ThreadSafe> Pcm = MakeShared<TArray<int16>, ESPMode::ThreadSafe>();
	EvsChiptune::Render(Score, 1.f, *Pcm);
	const FPcmPtr Result = Pcm;
	PcmCache.Add(Cue.Id, Result);
	return Result;
}

USoundWave* UEvsAudioSubsystem::LoadAsset(const FEvsAudioCueDef& Cue)
{
	if (Cue.Asset.IsEmpty())
	{
		return nullptr;
	}
	if (const TObjectPtr<USoundWave>* Found = AssetCache.Find(Cue.Id))
	{
		return IsValid(*Found) ? Found->Get() : nullptr;
	}
	USoundWave* Wave = nullptr;
	const FString Package = EvsAudio::AssetPackageOf(Cue.Asset);
	if (!Package.IsEmpty() && FPackageName::DoesPackageExist(Package))
	{
		Wave = LoadObject<USoundWave>(nullptr, *Cue.Asset, nullptr, LOAD_NoWarn | LOAD_Quiet);
	}
	AssetCache.Add(Cue.Id, Wave);
	if (!Wave)
	{
		UE_LOG(LogEvsGame, Log, TEXT("【譜に戻る】音「%s」の素材 %s がまだ無い（取り込み前）ので、合成の音で鳴らします"), *Cue.Id.ToString(), *Cue.Asset);
	}
	return Wave;
}

EvsAudio::ESource UEvsAudioSubsystem::GetSourceFor(FName CueId)
{
	const FEvsAudioFile* Data = GetAudioData();
	const FEvsAudioCueDef* Cue = Data ? EvsAudio::FindCue(*Data, CueId) : nullptr;
	if (!Cue)
	{
		return EvsAudio::ESource::None;
	}
	return LoadAsset(*Cue) ? EvsAudio::ESource::Asset : EvsAudio::ESource::Chip;
}

void UEvsAudioSubsystem::RestartMusic()
{
	++MusicRestartCount;
	StartMusic();
}

bool UEvsAudioSubsystem::RequestCueInternal(FName Event, const FVector* Location)
{
	++RequestCount;
	LastRequestEvent = Event;
	LastRequestLocation = Location ? TOptional<FVector>(*Location) : TOptional<FVector>();
	// 戦闘の出入りは、鳴らせるかにかかわらず場面を替える。
	if (Event == TEXT("BattleStart") || Event == TEXT("BattleEnd"))
	{
		const bool bNewBattle = Event == TEXT("BattleStart");
		if (bNewBattle != bInBattle)
		{
			bInBattle = bNewBattle;
			UpdateMusic();
		}
	}
	// 字幕（設定）：音が鳴らせたか・音量が 0 かにかかわらず、出来事を文字でお知らせの行へ出す。
	if (const UEvsSettingsSubsystem* CaptionSettings = GetGameInstance() ? GetGameInstance()->GetSubsystem<UEvsSettingsSubsystem>() : nullptr)
	{
		const FString Caption = EvsAudio::CaptionFor(CaptionSettings->Get(), Event);
		if (!Caption.IsEmpty())
		{
			if (UEvsNoticeSubsystem* CaptionNotice = GetGameInstance()->GetSubsystem<UEvsNoticeSubsystem>())
			{
				CaptionNotice->Post(Caption);
			}
		}
	}
	const FEvsAudioFile* Data = GetAudioData();
	const FEvsAudioCueDef* Cue = Data ? EvsAudio::FindCue(*Data, EvsAudio::CueForEvent(*Data, Event)) : nullptr;
	if (!Cue)
	{
		bool bAlready = false;
		LoggedProblems.Add(Event, &bAlready);
		if (!bAlready)
		{
			UE_LOG(LogEvsGame, Warning, TEXT("出来事「%s」に当てた音がありません（audio.json）。鳴らしません"), *Event.ToString());
		}
		return false;
	}
	if (Location)
	{
		// 聞き手は主人公（DEC-345）。
		const UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
		const UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
		if (Units && !EvsAudio::IsAudible(Units->GetLeaderLocation(), *Location))
		{
			return false;
		}
	}
	return PlaySfx(*Cue, Location);
}

UAudioComponent* UEvsAudioSubsystem::SpawnSfx(UWorld* World, USoundBase* Sound, float Gain, const FVector* Location)
{
	if (!Location)
	{
		return UGameplayStatics::SpawnSound2D(World, Sound, Gain, 1.f, 0.f, nullptr, true, true);
	}
	if (!SfxAttenuation)
	{
		SfxAttenuation = NewObject<USoundAttenuation>(this);
		SfxAttenuation->Attenuation = EvsAudio::MakeSfxAttenuation();
	}
	return UGameplayStatics::SpawnSoundAtLocation(World, Sound, *Location, FRotator::ZeroRotator, Gain, 1.f, 0.f, SfxAttenuation, nullptr, true);
}

bool UEvsAudioSubsystem::PlaySfx(const FEvsAudioCueDef& Cue, const FVector* Location)
{
	const UEvsSettingsSubsystem* Settings = GetGameInstance() ? GetGameInstance()->GetSubsystem<UEvsSettingsSubsystem>() : nullptr;
	UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	if (!Settings || !World || !HasOutputDevice())
	{
		return false;
	}
	const float Gain = EvsAudio::Gain(Settings->Get(), false);
	if (Gain <= 0.f)
	{
		return false;
	}
	const double Now = FPlatformTime::Seconds();
	if (const double* Last = LastSfxTime.Find(Cue.Id); Last && Now - *Last < MinSfxIntervalSec)
	{
		return false;	// 立て続けの同じ音は 1 つにまとめる
	}
	PruneSfx(Now);
	if (!MakeRoomForSfx(Cue, Now))
	{
		return false;	// 同時に鳴る数の上限で、重要度の高い音を残して、この音を省いた
	}
	// 素材があればそれを鳴らす。無ければ譜の合成へ戻る。
	if (USoundWave* Asset = LoadAsset(Cue))
	{
		if (UAudioComponent* AssetComponent = SpawnSfx(World, Asset, Gain, Location))
		{
			FEvsActiveSfx AssetActive;
			AssetActive.Component = AssetComponent;
			AssetActive.EndTime = Now + (Asset->Duration > 0.f && Asset->Duration < 60.f ? Asset->Duration : 5.0);
			AssetActive.CueId = Cue.Id;
			AssetActive.Priority = EvsAudio::ClampSfxPriority(Cue.Priority);
			AssetActive.StartTime = Now;
			ActiveSfx.Add(AssetActive);
			LastSfxTime.Add(Cue.Id, Now);
			LastSfxSource = EvsAudio::ESource::Asset;
			return true;
		}
		return false;
	}
	const FPcmPtr Pcm = GetPcm(Cue);
	if (!Pcm.IsValid() || Pcm->Num() == 0)
	{
		return false;
	}
	LastSfxTime.Add(Cue.Id, Now);
	LastSfxSource = EvsAudio::ESource::Chip;
	USoundWaveProcedural* Wave = NewObject<USoundWaveProcedural>(this);
	Wave->SetSampleRate(EvsChiptune::SampleRate);
	Wave->NumChannels = 1;
	const float LengthSec = static_cast<float>(Pcm->Num()) / EvsChiptune::SampleRate;
	Wave->Duration = LengthSec;	// 手続き型の音は既定で終わらないので、長さを決めて終わらせる
	Wave->bLooping = false;
	QueuePcm(Wave, *Pcm);
	UAudioComponent* Component = SpawnSfx(World, Wave, Gain, Location);
	if (!Component)
	{
		return false;
	}
	FEvsActiveSfx Active;
	Active.Component = Component;
	Active.EndTime = Now + LengthSec;
	Active.CueId = Cue.Id;
	Active.Priority = EvsAudio::ClampSfxPriority(Cue.Priority);
	Active.StartTime = Now;
	ActiveSfx.Add(Active);
	return true;
}

void UEvsAudioSubsystem::PruneSfx(double Now)
{
	// 終わったはずの音を止めて数から外す（終わりを自分で見張る。手続き型の音が終わらないままになるのを防ぐ）。
	for (int32 Index = ActiveSfx.Num() - 1; Index >= 0; --Index)
	{
		if (!IsValid(ActiveSfx[Index].Component))
		{
			ActiveSfx.RemoveAt(Index);
		}
		else if (Now > ActiveSfx[Index].EndTime + 0.25)
		{
			ActiveSfx[Index].Component->Stop();
			ActiveSfx.RemoveAt(Index);
		}
	}
}

bool UEvsAudioSubsystem::MakeRoomForSfx(const FEvsAudioCueDef& Cue, double Now)
{
	const int32 NewPriority = EvsAudio::ClampSfxPriority(Cue.Priority);
	for (;;)
	{
		TArray<EvsAudio::FSfxSlot> Slots;
		Slots.Reserve(ActiveSfx.Num());
		for (const FEvsActiveSfx& Sfx : ActiveSfx)
		{
			Slots.Add({ Sfx.CueId, Sfx.Priority, Sfx.StartTime });
		}
		const EvsAudio::FSfxArbitration Result = EvsAudio::ArbitrateSfx(Slots, Cue.Id, NewPriority, EvsAudio::MaxActiveSfx);
		if (!Result.DroppedCue.IsNone())
		{
			++DroppedSfxCount;
			LastDroppedSfx = Result.DroppedCue;
			++DroppedSfxByCue.FindOrAdd(Result.DroppedCue);
			UE_LOG(LogEvsGame, Verbose, TEXT("効果音の上限（%d）で省きました：%s（重要度 %d の音を鳴らすため。%s）"), EvsAudio::MaxActiveSfx, *Result.DroppedCue.ToString(), NewPriority, Result.bPlay ? TEXT("鳴っている中で最も低い音を止めた") : TEXT("新しい音の方が低いので鳴らさない"));
		}
		if (!Result.bPlay)
		{
			return false;
		}
		if (Result.DropIndex == INDEX_NONE)
		{
			return true;
		}
		if (IsValid(ActiveSfx[Result.DropIndex].Component))
		{
			ActiveSfx[Result.DropIndex].Component->Stop();
		}
		ActiveSfx.RemoveAt(Result.DropIndex);
	}
}

void UEvsAudioSubsystem::SetPlace(bool bNewInTown)
{
	if (bNewInTown != bInTown)
	{
		bInTown = bNewInTown;
		UpdateMusic();
	}
}

void UEvsAudioSubsystem::SetScreen(bool bNewOnTitle, bool bNewGameOver)
{
	if (bNewOnTitle != bOnTitle || bNewGameOver != bGameOver)
	{
		bOnTitle = bNewOnTitle;
		bGameOver = bNewGameOver;
		UpdateMusic();
	}
}

void UEvsAudioSubsystem::SetBattleFoe(EvsAudio::EFoe NewFoe)
{
	if (NewFoe != BattleFoe)
	{
		BattleFoe = NewFoe;
		if (bInBattle)
		{
			UpdateMusic();
		}
	}
}

void UEvsAudioSubsystem::UpdateMusic()
{
	const FEvsAudioFile* Data = GetAudioData();
	const FName NewMusic = Data ? EvsAudio::MusicForScene(*Data, GetScene()) : NAME_None;
	if (NewMusic == CurrentMusic && (IsValid(MusicComponent) || !HasOutputDevice()))
	{
		return;
	}
	// 確認モード（-EvsReview）のときだけ、曲の切り替えをログへ書く（重なりの調べ用）。
	if (EvsReviewChecks::IsEnabled())
	{
		UE_LOG(LogTemp, Display, TEXT("EvsMusic: 場面=%s 曲 %s → %s（切り替え前の曲の部品は %s）"),
			*GetScene().ToString(), *CurrentMusic.ToString(), *NewMusic.ToString(),
			IsValid(MusicComponent) ? TEXT("まだ残っている") : TEXT("無い"));
	}
	CurrentMusic = NewMusic;
	StartMusic();
}

bool UEvsAudioSubsystem::IsMusicPlaying() const
{
	return IsValid(MusicComponent) && MusicComponent->IsPlaying();
}

void UEvsAudioSubsystem::StopMusic()
{
	if (UAudioComponent* Component = MusicComponent)
	{
		if (USoundWaveProcedural* Wave = Cast<USoundWaveProcedural>(Component->Sound))
		{
			Wave->OnSoundWaveProceduralUnderflow.Unbind();
		}
		Component->Stop();
	}
	MusicComponent = nullptr;
	MusicSource = EvsAudio::ESource::None;
}

void UEvsAudioSubsystem::SetMusicSuspended(bool bSuspended)
{
	if (bSuspended == bMusicSuspended)
	{
		return;
	}
	bMusicSuspended = bSuspended;
	if (bSuspended)
	{
		StopMusic();
	}
	else
	{
		UpdateMusic();
	}
}

void UEvsAudioSubsystem::StartMusic()
{
	StopMusic();
	if (bMusicSuspended)
	{
		return;	// 映像の間は鳴らさない（曲の名前だけ替わる。音量の変更で呼ばれたときも同じ）
	}
	const FEvsAudioFile* Data = GetAudioData();
	const FEvsAudioCueDef* Cue = (Data && !CurrentMusic.IsNone()) ? EvsAudio::FindCue(*Data, CurrentMusic) : nullptr;
	const UEvsSettingsSubsystem* Settings = GetGameInstance() ? GetGameInstance()->GetSubsystem<UEvsSettingsSubsystem>() : nullptr;
	UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	if (!Cue || !Settings || !World || !HasOutputDevice())
	{
		return;
	}
	const float Gain = EvsAudio::Gain(Settings->Get(), true);
	if (Gain <= 0.f)
	{
		return;	// 音量 0 の間は鳴らさない（上がったら RefreshVolumes が頭から鳴らす）
	}
	if (USoundWave* Asset = LoadAsset(*Cue))
	{
		Asset->bLooping = true;	// 曲は繰り返す
		MusicComponent = UGameplayStatics::SpawnSound2D(World, Asset, Gain, 1.f, 0.f, nullptr, true, true);
		MusicSource = IsValid(MusicComponent) ? EvsAudio::ESource::Asset : EvsAudio::ESource::None;
		return;
	}
	const FPcmPtr Pcm = GetPcm(*Cue);
	if (!Pcm.IsValid() || Pcm->Num() == 0)
	{
		return;
	}
	USoundWaveProcedural* Wave = NewObject<USoundWaveProcedural>(this);
	Wave->SetSampleRate(EvsChiptune::SampleRate);
	Wave->NumChannels = 1;
	Wave->bLooping = false;
	// 足りなくなったら、同じ波形をもう 1 回ぶん流す（繰り返し）。音の処理の側から呼ばれるので、共有の波形だけを使う。
	Wave->OnSoundWaveProceduralUnderflow.BindLambda([Pcm](USoundWaveProcedural* InWave, int32)
	{
		QueuePcm(InWave, *Pcm);
	});
	QueuePcm(Wave, *Pcm);
	QueuePcm(Wave, *Pcm);
	MusicComponent = UGameplayStatics::SpawnSound2D(World, Wave, Gain, 1.f, 0.f, nullptr, true, true);
	MusicSource = IsValid(MusicComponent) ? EvsAudio::ESource::Chip : EvsAudio::ESource::None;
}

void UEvsAudioSubsystem::RefreshVolumes()
{
	const UEvsSettingsSubsystem* Settings = GetGameInstance() ? GetGameInstance()->GetSubsystem<UEvsSettingsSubsystem>() : nullptr;
	if (!Settings)
	{
		return;
	}
	const float Gain = EvsAudio::Gain(Settings->Get(), true);
	if (Gain <= 0.f)
	{
		StopMusic();
	}
	else if (UAudioComponent* Component = IsValid(MusicComponent) ? MusicComponent.Get() : nullptr)
	{
		Component->SetVolumeMultiplier(Gain);
	}
	else if (!CurrentMusic.IsNone())
	{
		StartMusic();
	}
}
