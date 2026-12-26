#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "EvsGameTypes.h"
#include "EvsBehavior.h"
#include "EvsGameRules.h"
#include "EvsAudioTypes.h"
#include "EvsBookData.h"
#include "EvsTownData.h"
#include "EvsFootingData.h"
#include "EvsDungeonBossData.h"
#include "EvsDungeonChestData.h"
#include "EvsDungeonFoeData.h"
#include "EvsDungeon.h"
#include "EvsEvents.h"
#include "EvsChapters.h"
#include "EvsSpecialTerrain.h"
#include "EvsYuriaIsland.h"
#include "EvsTimeGate.h"
#include "EvsMountainBreak.h"
#include "EvsRumor.h"
#include "EvsGameSubsystems.generated.h"

class UAudioComponent;
class USoundWave;

// ゲームを通して1つずつある仕組み（レベルをまたいで残る）。
// 決まりごとは EvsGameRules の関数にあり、ここは状態を持って知らせるだけにする。

DECLARE_MULTICAST_DELEGATE(FEvsOnChanged);

// 読み込んだマスターデータ（GameData/*.json）の中身。
struct ELVATONSAGA_API FEvsMasterData
{
	TArray<FEvsItemDef> Items;
	TArray<FEvsUnitTypeDef> UnitTypes;
	TArray<FEvsPersonDef> People;
	TArray<FEvsQuestDef> Quests;
	TArray<FEvsBehaviorProgram> Behaviors;
	FEvsScenarioDef Scenario;
	FEvsBattleTalkFile BattleTalk;
	TArray<FEvsSpellDef> Spells;	// 魔法の定義（DEC-213）
	FEvsGrowthTable Growth;			// 主人公の必要経験値と傭兵の階級の表（hero_level.json・mercenary_ranks.json。原作の値）
	FEvsAudioFile Audio;			// 出来事 → 音、場面 → 曲、音 → ファミコン風の譜（audio.json。仕様書 17）
	TArray<FEvsDungeonLayout> Dungeons;	// 仮の場面のダンジョンの並び（Scenario.Dungeons と同じ順。GameData/dungeons/ から読む）
	FEvsFootingFile Footing;		// 足場の悪い所（ぬかるみ・岩場。footing_areas.json。無くてもよい。場面を組み立てるとき、いまの世界のものを人物の仕組みへ渡す）
	FEvsSpecialTerrainFile SpecialTerrain;	// 説明書の地形（流砂・霧の海。special_terrain.json。DEC-327）
	// ダンジョンの溶岩と地底湖のマス（world_dungeon_plan.json の lava・underLake。名前（key）ごと。DEC-327）。
	// 世界のダンジョンは置いた後に表を読み直さないので、ゲームはここから名前で引く。
	TMap<FString, TArray<FIntPoint>> DungeonLava;
	TMap<FString, TArray<FIntPoint>> DungeonLake;
	FEvsTimeGateFile TimeGates;				// 時の門（time_gates.json。DEC-358）
	FEvsMountainBreakFile MountainBreaks;	// 塞ぐ山（mountain_breaks.json。DEC-406〜408）
	FEvsYuriaIslandFile YuriaIsland;		// ユリア島の霧・虹の橋・神殿（yuria_island.json。DEC-488）
	FEvsDungeonBossFile DungeonBosses;		// ダンジョンの奥のボス（dungeon_bosses.json。DEC-355(3)）
	FEvsDungeonChestFile DungeonChests;		// ダンジョンに足す宝箱（dungeon_chests.json。DEC-398・399）
	FEvsBookFile Books;						// 読む品の本文（books.json）
	FEvsRumorFile Rumors;					// うわさが町へ伝わる日数（rumors.json。DEC-433）
	FEvsDungeonFoeFile DungeonFoes;			// ダンジョンに 1 体だけ置く強敵（dungeon_foes.json。DEC-397(6)）
	TSet<FString> DungeonPlanKeys;			// world_dungeon_plan.json の名前（key）すべて。ボスの表の検査に使う
	FEvsTownFile Towns;				// 町ごとの施設と品ぞろえ（towns.json。無くてもよい。世界のレベルで始めるとき、町の名前で世界の町と照合して施設を出す）
	// イベントと会話（GameData/events/*.event.json。DEC-291）。誤りのあるイベントは入れず、誤りは EventErrors に残す
	// （ほかのデータと違い、読み込み全体は断らない。そのイベントだけ動かさない）。
	TArray<FEvsEventDef> Events;
	TArray<FEvsEventError> EventErrors;
	// 物語の章（chapters.json。DEC-318）。手順の印をイベントが立てるかは、イベントを読んだあとに確かめ、誤りは EventErrors に足す。
	FEvsChapterFile Chapters;

	// フォルダーから読む。読めない・参照が切れている場合は理由を OutErrors へ入れて false を返す。
	bool LoadFrom(const FString& Directory, TArray<FString>& OutErrors);

	const FEvsItemDef* FindItem(FName Id) const;
	const FEvsUnitTypeDef* FindUnitType(FName Id, int32* OutIndex = nullptr) const;
	const FEvsQuestDef* FindQuest(FName Id) const;
	const FEvsSpellDef* FindSpell(FName Id) const;
	// 話せる人に、そのきっかけ（talk・bump・use）で始まるイベント。
	const FEvsEventDef* FindEvent(FName Who, FName By) const { return EvsEvent::FindFor(Events, Who, By); }
	// イベントを読み直す（GameData/events だけ）。話せる人とクエストは読んである前提。
	void LoadEvents(const FString& Directory);
	// イベントを確かめるときに要る、話せる人とクエスト（依頼人）の名前（イベントの編集画面も使う）。
	EvsEvent::FKnown MakeEventKnown() const;
	// 物語で仲間になる人（章の手順の joinPeople と、話せる人の person）の人物 ID。小さい順（DEC-489）。
	TArray<int32> GetStoryPeople() const;
};

// マスターデータ（仕様書 18.05）。起動時に GameData/ を読む。
UCLASS()
class ELVATONSAGA_API UEvsMasterDataSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	// 指定したフォルダーから読み直す。起動時は GameData/ を読む（ほかのフォルダーを渡すのは、読めないときを確かめる試験だけ）。
	bool LoadFromDirectory(const FString& Directory);

	bool IsLoaded() const { return bLoaded; }
	const TArray<FString>& GetLoadErrors() const { return LoadErrors; }
	const FEvsMasterData& Get() const { return Data; }

	// 場面の施設（Get().Scenario.Services）を、世界のレベルの町のデータから作った施設に差し替える／読み込んだままの仮の場面の施設に戻す。
	// 場面を組み立てるたびに（AEvsGameMode::BuildScene）、先に戻してから、町のデータを使う世界のときだけ差し替える。
	void SetActiveServices(const TArray<FEvsServiceDef>& Services) { Data.Scenario.Services = Services; }
	void SetTimeGates(const FEvsTimeGateFile& Gates) { Data.TimeGates = Gates; }	// 試験で、置き場所を付けて差し替える
	void SetMountainBreaks(const FEvsMountainBreakFile& Breaks) { Data.MountainBreaks = Breaks; }	// 試験で、場所を付けて差し替える
	void SetYuriaIsland(const FEvsYuriaIslandFile& File) { Data.YuriaIsland = File; }	// 試験で差し替える（そのあと AEvsGameMode::SpawnYuriaIsland を呼ぶ）
	void RestoreLoadedServices() { Data.Scenario.Services = LoadedServices; }
	const TArray<FEvsServiceDef>& GetLoadedServices() const { return LoadedServices; }

	// イベントだけを読み直す（遊んでいる最中に JSON を直したとき。DEC-291。次に話しかけたときから新しい中身になる）。誤りの数を返す。
	// 動いている最中のイベントは、始めたときの中身のまま終わりまで進む（EvsEvent::FRunner が写しを持つ）。
	int32 ReloadEvents(const FString& Directory);

	static FString GetGameDataDirectory();

private:
	FEvsMasterData Data;
	TArray<FEvsServiceDef> LoadedServices;	// scenario_minimal.json の services を読んだまま
	TArray<FString> LoadErrors;
	bool bLoaded = false;
};

// お知らせ（画面の隅に出す短い文。仕様書 14.02）。
UCLASS()
class ELVATONSAGA_API UEvsNoticeSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	void Post(const FString& Message);
	// 新しい順に最大 MaxCount 件。
	void GetRecent(int32 MaxCount, TArray<FString>& OutMessages) const;
	// 新しい順に最大 MaxCount 件を、出した時刻（FPlatformTime::Seconds）と一緒に。画面の表示（EvsHud::VisibleNotices）に渡す。
	void GetRecentTimed(int32 MaxCount, TArray<EvsHud::FNoticeIn>& OutNotices) const;

private:
	struct FNotice
	{
		FString Message;
		double Time = 0.0;
	};
	TArray<FNotice> Notices;
};

// 設定（仕様書 18.04・14.12。DEC-188）。記録の枠とは別のファイル（Saved/EvsSettings.json）に、変えるたびに書く。
// 遊びの試験・自動試験は、記録の枠と同じく名前の前に playtest_・autotest_ を付け、利用者の設定を上書きしない。
UCLASS()
class ELVATONSAGA_API UEvsSettingsSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	static FString GetSettingsPath();
	const FEvsSettings& Get() const { return Settings; }
	// 範囲に収めてから入れ、ファイルへ書く。
	void Set(const FEvsSettings& InSettings);
	void ResetToDefaults() { Set(FEvsSettings()); }
	FEvsOnChanged OnChanged;

	// 設定の画面を開いている間の「編集の区切り」。開いたときの値を控え、取り消すとその値へ戻す（ファイルも書き直す）。
	// 値は変えるたびにすぐ効いてファイルへ書く（従来どおり）。画面を閉じる（決める）と控えを捨てる。
	// 開始は何度呼んでも、最初に控えた値を残す。
	void BeginEditSession();
	bool IsEditSessionOpen() const { return OpenedSettings.IsSet(); }
	// 開いたときと値が違うか（取り消す意味があるか）。区切りが無ければ false。
	bool HasUncommittedChanges() const;
	// 開いたときの値へ戻す。戻したら true（区切りは閉じる）。区切りが無い・値が同じなら false。
	bool CancelEditSession();
	void CommitEditSession() { OpenedSettings.Reset(); }

private:
	FEvsSettings Settings;
	TOptional<FEvsSettings> OpenedSettings;
};

// 進行の印（開けた宝箱など。仕様書 18.06）。
UCLASS()
class ELVATONSAGA_API UEvsProgressSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	bool HasFlag(FName Flag) const { return Flags.Contains(Flag); }
	void SetFlag(FName Flag) { Flags.Add(Flag); }
	void ClearFlag(FName Flag) { Flags.Remove(Flag); }
	void GetFlags(TArray<FName>& OutFlags) const;
	void SetFlags(const TArray<FName>& InFlags);

	double PlayTimeSec = 0.0;
	// 物語の章といまの手順（0 から数える。手順の数と同じなら章を終えた。DEC-318。保存の対象）。
	FName ChapterId = EvsChapter::FirstChapter;
	int32 ChapterStep = 0;
	// ゲームの中の時刻と日（UEvsWorldTimeSubsystem が進める。保存の対象）。
	double TimeOfDayHours = 8.0;
	int32 DayIndex = 0;
	// 紙の地図に書いた丸（DEC-205。保存の対象）。
	TArray<FEvsPaperMark> PaperMarks;

private:
	TSet<FName> Flags;
};

// パーティーの名簿と成長（仕様書 06・09）。
UCLASS()
class ELVATONSAGA_API UEvsPartySubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	const FEvsPartyRoster& GetRoster() const { return Roster; }
	void SetRoster(const FEvsPartyRoster& InRoster);
	// 主人公に名を付ける（第 4 章の鎧の預かり札。DEC-216・321）。名は保存に残る。
	bool SetProtagonistName(const FString& Name) { return EvsParty::SetProtagonistName(Roster, Name); }
	// 最初の名簿（マスターデータの people）へ戻す。
	void ResetToInitial();

	// 経験値を配る（DEC-172・174）：倒したのが傭兵ならその傭兵、ほかは主人公。
	EvsGrowth::FExpResult AwardExp(int32 Exp, int32 KillerPersonId = 0);
	bool SetMemberState(int32 PersonId, EEvsMemberState State);
	// 戦闘で倒れた（DEC-174）：傭兵なら名簿から外し（雇い直せる）、ほかの人は戦闘不能にする。外したら true。
	bool MarkFallen(int32 PersonId, bool& bOutRemoved);

	// ---- 管理画面の一覧の状態（仕様書 14.04、DEC-171）。選択は人物ID で持ち、並べ替え・絞り込みの後も同じ人を選ぶ ----
	EEvsPartySort GetSort() const { return Sort; }
	int32 GetFilter() const { return Filter; }
	TArray<int32> GetRows() const;
	// 選んでいる人。一覧に無ければ一覧の先頭、一覧が空なら 0。
	int32 GetSelectedPersonId() const;
	void CycleSort();
	void CycleFilter();
	void MoveSelection(int32 Direction);
	bool SelectPerson(int32 PersonId);
	// 選びを空にする（読み込み・はじめから。前の遊びで選んでいた人を、新しい名簿で探して知らせないため）。
	void ClearSelection() { SelectedPersonId = 0; }
	// 号令の相手：偽なら選んだ 1 人、真なら選んだ人の組。
	bool IsOrderToSquad() const { return bOrderToSquad; }
	void ToggleOrderTarget() { bOrderToSquad = !bOrderToSquad; }
	// 装備の画面で選んでいる欄と、持ち物の画面で選んでいる品物の番号（持っている品物の並びの中。DEC-173）。
	int32 GetEquipSlot() const { return EquipSlot; }
	void CycleEquipSlot(int32 Direction);
	int32 GetItemCursor() const { return ItemCursor; }
	void MoveItemCursor(int32 Direction, int32 ItemCount);
	// マウスで品物の行を直接選ぶ（DEC-191）。範囲の外は何もしない。
	void SetItemCursor(int32 Index, int32 ItemCount) { if (Index >= 0 && Index < ItemCount) { ItemCursor = Index; } }

	// 巻物を使うとき、覚えさせる人を選んでいる間の巻物（DEC-224）。None なら選んでいない。選んでいる間、持ち物の画面は人の一覧になり、
	// ↑↓・行に乗せる・クリックで人を選び、Enter・クリックで覚えさせ、Esc・右クリックでやめる。
	FName GetScrollTarget() const { return ScrollTarget; }
	void BeginScrollTarget(FName ItemId) { ScrollTarget = ItemId; }
	void EndScrollTarget() { ScrollTarget = NAME_None; }

	// 雇い場で雇うときの値段の段（階級 1〜5。原作どおり、雇うときに段を選ぶ）。遊んでいる間に ←→ で変える【仮】。保存はしない。
	int32 GetRecruitTier() const { return RecruitTier; }
	void CycleRecruitTier(int32 Direction, const TArray<int32>& HireRanks);

	FEvsOnChanged OnChanged;

private:
	// 選んでいる人の名前（名簿に無ければ空）。
	FString SelectedName() const;
	// 名簿・絞り込み・状態が変わった後に呼ぶ。選んでいた人が一覧から消えたら、お知らせを出して先頭の人へ移す（14.03.02.01）。
	void SettleSelection(const FString& NameBefore);
	int32 RecruitTier = 1;
	FName ScrollTarget;
	FEvsPartyRoster Roster;
	EEvsPartySort Sort = EEvsPartySort::Roster;
	int32 Filter = 0;
	int32 SelectedPersonId = 0;
	bool bOrderToSquad = false;
	int32 EquipSlot = 0;
	int32 ItemCursor = 0;
};

// 持ち物と所持金（仕様書 10・12.01）。
UCLASS()
class ELVATONSAGA_API UEvsInventorySubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	const FEvsInventoryState& GetState() const { return State; }
	void SetState(const FEvsInventoryState& InState);

	int32 GetCount(FName ItemId) const;
	// マスターデータに無い品物は受け取らない。
	bool AddItem(FName ItemId, int32 Count);
	bool RemoveItem(FName ItemId, int32 Count);
	bool AddGold(int32 Amount);
	bool SpendGold(int32 Amount);

	FEvsOnChanged OnChanged;

private:
	FEvsInventoryState State;
};

// クエスト（仕様書 13）。
UCLASS()
class ELVATONSAGA_API UEvsQuestSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	const FEvsQuestLog& GetLog() const { return Log; }
	void SetLog(const FEvsQuestLog& InLog);
	void ResetToInitial();

	bool Accept(FName QuestId);
	// 敵を倒したことを知らせる。目標に届いたクエストは報告待ちになる（報酬は依頼人へ報告して受け取る。DEC-183）。
	void NotifyKill(FName KilledUnitType);
	// 人に話しかけたことを知らせる（「話す」の目標）。
	void NotifyTalk(FName TalkerId);
	// 場所と持ち物の目標を確かめる。HeroM は主人公の位置（m。場面の中心から）。
	// TalkerLocationM は、話せる人の位置（m。場面の中心から）を返す関数（護衛の目標に使う）。
	void UpdateGoals(const FVector2D& HeroM, TFunctionRef<bool(FName, FVector2D&)> TalkerLocationM);
	// 依頼人ごとの問い合わせ：いま出せる依頼・報告待ち・進行中のクエスト（並びの先頭）。無ければ nullptr。
	const FEvsQuestDef* FindOfferFor(FName GiverId) const;
	const FEvsQuestDef* FindReportFor(FName GiverId) const;
	const FEvsQuestDef* FindActiveFor(FName GiverId) const;
	// 報告待ちのクエストを報告して、報酬を受け取る。集めるクエストは、ここで品物を渡す。
	bool Report(FName QuestId, FString& OutMessage);
	// 進行中の護衛のクエストで、連れている人か。
	bool IsEscorting(FName TalkerId) const;

	FEvsOnChanged OnChanged;

private:
	void GrantReward(const FEvsQuestDef& Def);
	void PostGoalReached(const FEvsQuestDef& Def);
	const FEvsQuestDef* FindFor(FName GiverId, EEvsQuestState State) const;

	FEvsQuestLog Log;
};

// 保存と読み込み（仕様書 18.01・18.02）。
UCLASS()
class ELVATONSAGA_API UEvsSaveSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	static FString GetSlotPath(const FString& Slot);
	// 枠の番号からファイルの名前（DEC-186）。遊びの試験は「playtest_」、自動試験は「autotest_」を前に付け、利用者の記録を上書きしない。
	static FString SlotName(int32 Index);
	static FString GetSlotPrefix();
	// 枠の要約。無い・読めない枠も、そうと分かる要約を返す。
	FEvsSaveSummary ReadSummary(const FString& Slot) const;
	// どれかの枠（自動を含む）に記録がある。
	bool AnySlotExists() const;

	// いまの状態を集めて書く。一時ファイルへ書いてから置き換える。
	bool SaveToSlot(const FString& Slot, const FVector& PlayerLocation, FString& OutError);
	// 読んで各サブシステムへ入れる。失敗したら何も変えない。
	bool LoadFromSlot(const FString& Slot, FVector& OutPlayerLocation, FString& OutError);
	bool DoesSlotExist(const FString& Slot) const;
};

// 行動プログラムの編集（仕様書 14.07）。始めは GameData/behaviors.json の写し。保存の対象。
// 色付きの一覧で、選んだブロックを足す・消す・上下へ動かす・「もし」の中へ入れる／外へ出す・1段変える。
// メニューは世界を止めるので、戦闘中でも編集は止まった間に行う（DEC-037・175）。
// どの操作も、成り立たなければ元のまま断る（理由にブロックの番号が出る。DEC-110）。
// 「仲間」の欄で選んだ人を引き継ぎ（FollowPerson）、その人だけのプログラムを作る・やめる（DEC-106・111）。
UCLASS()
class ELVATONSAGA_API UEvsBehaviorEditSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	const TArray<FEvsBehaviorProgram>& GetPrograms() const { return Programs; }
	// 編集で使う種類の名前（マスターデータから作る。DEC-196）。
	FEvsBehaviorEditTypes GetEditTypes() const;
	// 読み込みのとき。空ならマスターデータへ戻す。成り立たない保存のプログラムは使わず、理由を GetLoadErrors に残す（仕様書 08.09.03）。
	void SetPrograms(const TArray<FEvsBehaviorProgram>& InPrograms);
	void ResetToMaster();
	// いまの編集を丸ごと入れ替える（反映に失敗したときの巻き戻し用）。選びは範囲に収める。
	void RestorePrograms(const TArray<FEvsBehaviorProgram>& InPrograms);
	// 直近の読み込みで使わなかった保存のプログラムの理由（ブロックの番号つき）。読み込むたびに作り直す。
	const TArray<FString>& GetLoadErrors() const { return LoadErrors; }

	int32 GetSelectedProgram() const { return SelectedProgram; }
	int32 GetSelectedLine() const { return SelectedLine; }
	void CycleProgram(int32 Direction);
	void MoveCursor(int32 Direction);
	// 選んでいる行のブロックを変える。変えたら、そのプログラムを OutChanged へ入れて true。
	bool ChangeSelected(FEvsBehaviorProgram& OutChanged, FString& OutMessage);
	// 選んでいる行の後ろへ足す・消す・上下へ動かす・条件の種類を変える。変えたら、そのプログラムを OutChanged へ入れて true。
	bool AddAfterSelected(EEvsBlockKind Kind, FEvsBehaviorProgram& OutChanged, FString& OutMessage);
	bool RemoveSelected(FEvsBehaviorProgram& OutChanged, FString& OutMessage);
	bool MoveSelected(int32 Direction, FEvsBehaviorProgram& OutChanged, FString& OutMessage);
	bool CycleSelectedCondition(FEvsBehaviorProgram& OutChanged, FString& OutMessage);
	// 選んでいるブロックを、すぐ上の「もし」の中へ入れる／入っている「もし」の外へ出す（14.07.02）。
	bool IndentSelected(FEvsBehaviorProgram& OutChanged, FString& OutMessage);
	bool OutdentSelected(FEvsBehaviorProgram& OutChanged, FString& OutMessage);
	// 直近の編集（成功したもの）を取り消し、その編集の前の中身へ戻す。動いている人物へ反映できなかったときに使う。戻せたら true。
	bool RevertLastEdit();
	// 同じことをして、戻した後のプログラムを OutRestored へ入れる（動いている人物へ反映し直すため）。
	bool RevertLastEdit(FEvsBehaviorProgram& OutRestored);
	// 「初めに戻す」の行（DEC-370）：マスターデータに同じ名前があるプログラムの、一覧のいちばん下にある。この人だけのプログラムには無い。
	bool HasResetRow() const { return MasterOfSelected() != nullptr; }
	bool IsResetRowSelected() const;
	// 選んでいるプログラム 1 つを、マスターデータの中身へ戻す。もう同じ中身なら何もせず false。戻した分は RevertLastEdit で取り消せる。
	bool ResetSelectedToMaster(FEvsBehaviorProgram& OutChanged);

	// ---- 「仲間」の欄で選んだ人の引き継ぎと、この人だけのプログラム（仕様書 08.09・14.07、DEC-106・111）----
	// その人が使っているプログラムの名前（名簿の上書き、なければ種類の行動）。主人公・名簿にいない人・プログラムの無い人は空。
	FString ProgramNameOfPerson(int32 PersonId) const;
	// その人が使っているプログラムを選ぶ。選べたら true。選べなくても、引き継いだ人（GetFollowedPerson）は覚える。
	bool FollowPerson(int32 PersonId);
	int32 GetFollowedPerson() const { return FollowedPersonId; }
	const FString& GetFollowedProgram() const { return FollowedProgram; }
	// メニューの「行動」を離れたとき。次に開いたとき、選んでいる人のプログラムを選び直す。
	void ForgetFollowed() { FollowedPersonId = -1; FollowedProgram.Reset(); }
	// その人だけのプログラムを作る・やめる。名簿の上書きの欄も書き換えるので、名簿の写しを渡し、成功したら呼ぶ側が名簿へ書き戻す。
	// 作ったプログラムに、その人が使えない行動のブロックがあっても作る（直せるように）。理由には、そのブロックの番号を添える。
	bool MakePersonalProgram(FEvsPartyRoster& InOutRoster, int32 PersonId, FString& OutMessage);
	bool ClearPersonalProgram(FEvsPartyRoster& InOutRoster, int32 PersonId, FString& OutMessage);
	// 選んでいるプログラムの、その人が使えない行動のブロック（番号・場所つきの文）。この人だけのプログラム、または引き継いだ人がいま使っているプログラムのとき。
	TArray<FString> DescribeViewedIssues() const;
	// 選んでいるプログラムの名前を指して選ぶ。あれば true。
	bool SelectProgramNamed(const FString& Name);

private:
	// 選んでいる行のブロックの ID（「そうでなければ」の行や、行が無ければ -1）。
	int32 SelectedBlockId() const;
	const FEvsBehaviorProgram* MasterOfSelected() const;
	// 編集した後に、選ぶ行をそのブロックへ合わせ、メッセージを整える。
	bool FinishEdit(bool bChanged, int32 FocusBlockId, FEvsBehaviorProgram& OutChanged, FString& OutMessage);
	// プログラムの持ち主：この人だけのプログラム（person_<ID>）はその人。bIncludeFollowed なら、引き継いだ人がいま使っているプログラムもその人。
	bool ResolveOwner(const FEvsBehaviorProgram& Program, bool bIncludeFollowed, const FEvsPartyMember*& OutMember, const FEvsUnitTypeDef*& OutType) const;
	// 持ち主がいれば、選べる魔法をその人の魔法に絞った種類の一覧。
	FEvsBehaviorEditTypes MakeEditTypesFor(const FEvsPartyMember* Member, const FEvsUnitTypeDef* Type) const;
	// 選んでいるプログラムへ編集を 1 つ行う。持ち主のいるプログラムでは、使えない行動が増える編集は断って元へ戻す。成功したら取り消し用の写しを残す。
	using FEditOp = TFunctionRef<bool(FEvsBehaviorProgram&, FString&, int32&, const FEvsBehaviorEditTypes&, const FEvsPartyMember*, const FEvsUnitTypeDef*)>;
	bool RunEdit(FEditOp Op, FEvsBehaviorProgram& OutChanged, FString& OutMessage);

	TArray<FEvsBehaviorProgram> Programs;
	int32 SelectedProgram = 0;
	int32 SelectedLine = 0;
	int32 FollowedPersonId = -1;
	FString FollowedProgram;
	TArray<FString> LoadErrors;
	FEvsBehaviorProgram UndoProgram;
	bool bHasUndo = false;
};

// 鳴らしている効果音 1 つ（終わる時刻は、手続き型の音が自分では終わらないのを防ぐ見張りに使う）。
USTRUCT()
struct FEvsActiveSfx
{
	GENERATED_BODY()
	UPROPERTY() TObjectPtr<UAudioComponent> Component = nullptr;
	double EndTime = 0.0;
	FName CueId;				// 調停（EvsAudio::ArbitrateSfx）に使う
	int32 Priority = 3;
	double StartTime = 0.0;
};

// 音（仕様書 17）。ゲームの出来事の名前（PlayerAttack・BattleStart など。EvsAudio::RequiredEvents）から、
// audio.json の表で音の名前を引き、ファミコン風の合成音（EvsChiptune）を手続き型の音（USoundWaveProcedural）へ流して鳴らす。
// 曲は場面（地上・町・戦闘）で切り替え、最後まで鳴ったら繰り返す。音量は設定の全体・曲・効果音が効く。
// 【仮】曲と効果音の譜は、素材が決まるまでの控えめな仮の譜（audio.json の status が provisional のもの）。
// 音を出す装置が無い環境（-nosound・画面なしの試験）では、鳴らせなかったことを false で返す。選んだ曲の名前などの状態は、装置が無くても変わる。
UCLASS()
class ELVATONSAGA_API UEvsAudioSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// 出来事の音を鳴らす。実際に鳴らせたら true。知らない出来事・音量 0・音を出す装置が無いときは false（鳴ったことにしない）。
	// BattleStart・BattleEnd は、鳴らせるかにかかわらず場面（戦闘かどうか）を切り替え、曲を替える。
	bool RequestCue(FName Event) { return RequestCueInternal(Event, nullptr); }
	// 起きた場所から鳴らす（DEC-345(15)）。位置を持たない出来事なら RequestCue と同じ。40m 以上離れていれば鳴らさない（false）。
	bool RequestCueAt(FName Event, const FVector& Location) { return RequestCueInternal(Event, EvsAudio::IsSpatialEvent(Event) ? &Location : nullptr); }
	// 直近の依頼が場所つきだったか（試験用）。
	bool GetLastRequestLocation(FVector& OutLocation) const { OutLocation = LastRequestLocation.Get(FVector::ZeroVector); return LastRequestLocation.IsSet(); }
	FName GetLastRequestEvent() const { return LastRequestEvent; }
	// いまの場面の曲を、始めから流し直す（記録の儀式。DEC-343(1)）。
	void RestartMusic();
	// 映像のあいだ曲を止める・戻す（DEC-377(7)）。止めている間も場面の曲の名前は替わり、戻すとその曲が始めから鳴る。効果音は止めない。
	void SetMusicSuspended(bool bSuspended);
	bool IsMusicSuspended() const { return bMusicSuspended; }
	int32 GetMusicRestartCount() const { return MusicRestartCount; }
	int32 GetRequestCount() const { return RequestCount; }

	// 町の中にいるか（場面を地上と町で切り替える）。
	void SetPlace(bool bInTown);
	// 題名の画面か、そのうちゲームオーバーの後か（題名とゲームオーバーの曲に切り替える）。ゲームの側が、画面の状態を読んで知らせる。
	void SetScreen(bool bOnTitle, bool bAfterGameOver);
	// 戦っている相手の格（ボス・最後の敵なら、戦闘の曲を替える。DEC-345）。戦闘の仕組みが、戦闘の間に知らせる。
	void SetBattleFoe(EvsAudio::EFoe NewFoe);
	// いまの場面（Field・Town・Battle・Boss・FinalBoss・Title・GameOver）と、その場面の曲の名前（装置が無くても決まる）。
	FName GetScene() const { return EvsAudio::SceneOf(bInBattle, bInTown, bOnTitle, bGameOver, BattleFoe); }
	FName GetCurrentMusic() const { return CurrentMusic; }
	// 曲が装置で実際に鳴っているか。
	bool IsMusicPlaying() const;
	// 設定の音量を、鳴っている曲へ反映する（設定が変わるたびに呼ばれる）。音量 0 の間は曲を止め、上げると頭から鳴らし直す。
	void RefreshVolumes();
	// 音を出す装置があるか。
	static bool HasOutputDevice();

	// 音の出どころ。素材（Quartz など）が取り込み済みで読めれば Asset、無い・読めなければ譜の合成 Chip（素材が無いことは、読めなかった最初の 1 回だけ記録に出す）。
	// 知らない音の名前は None。装置が無くても答える。
	EvsAudio::ESource GetSourceFor(FName CueId);
	// 最後に実際に鳴らした効果音・いま鳴っている曲の出どころ（鳴らしていなければ None）。
	EvsAudio::ESource GetLastSfxSource() const { return LastSfxSource; }
	EvsAudio::ESource GetMusicSource() const { return MusicSource; }

	// 同時に鳴る数の上限で省いた効果音の記録（重要度の低い音から省く。EvsAudio::ArbitrateSfx）。省いた回数の合計・最後に省いた音の名前・音ごとの回数。
	int32 GetDroppedSfxCount() const { return DroppedSfxCount; }
	FName GetLastDroppedSfx() const { return LastDroppedSfx; }
	const TMap<FName, int32>& GetDroppedSfxByCue() const { return DroppedSfxByCue; }

private:
	using FPcmPtr = TSharedPtr<const TArray<int16>, ESPMode::ThreadSafe>;

	const FEvsAudioFile* GetAudioData() const;
	// 譜から作った波形（音量 1）。同じ音は作り直さない。作れなければ null。
	FPcmPtr GetPcm(const FEvsAudioCueDef& Cue);
	// 音の素材を読む（読めなければ null。結果は覚える）。
	USoundWave* LoadAsset(const FEvsAudioCueDef& Cue);
	bool RequestCueInternal(FName Event, const FVector* Location);
	bool PlaySfx(const FEvsAudioCueDef& Cue, const FVector* Location);
	UAudioComponent* SpawnSfx(UWorld* World, USoundBase* Sound, float Gain, const FVector* Location);
	void UpdateMusic();
	void StartMusic();
	void StopMusic();
	void PruneSfx(double Now);
	// 上限に達していれば重要度の低い音を止めて空ける。新しい音の方が低ければ false（新しい音を省く）。省いた音は記録する。
	bool MakeRoomForSfx(const FEvsAudioCueDef& Cue, double Now);

	TMap<FName, FPcmPtr> PcmCache;
	UPROPERTY() TArray<FEvsActiveSfx> ActiveSfx;	// 鳴らしている効果音（音の部品が片付けられないよう、持っておく）
	TSet<FName> LoggedProblems;
	UPROPERTY() TObjectPtr<UAudioComponent> MusicComponent;
	UPROPERTY() TMap<FName, TObjectPtr<USoundWave>> AssetCache;	// 読んだ素材（読めなかった音は null で覚える）
	TMap<FName, double> LastSfxTime;	// 同じ効果音を立て続けに鳴らさないための時刻
	TMap<FName, int32> DroppedSfxByCue;
	FName LastDroppedSfx;
	int32 DroppedSfxCount = 0;
	EvsAudio::ESource LastSfxSource = EvsAudio::ESource::None;
	EvsAudio::ESource MusicSource = EvsAudio::ESource::None;
	FDelegateHandle SettingsChangedHandle;
	FName CurrentMusic;
	int32 RequestCount = 0;
	int32 MusicRestartCount = 0;
	FName LastRequestEvent;
	TOptional<FVector> LastRequestLocation;
	UPROPERTY() TObjectPtr<USoundAttenuation> SfxAttenuation;	// 位置付きの音の減り方（コードで作る）
	bool bInBattle = false;
	bool bInTown = false;
	bool bOnTitle = false;
	bool bGameOver = false;
	EvsAudio::EFoe BattleFoe = EvsAudio::EFoe::Normal;
	bool bMusicSuspended = false;
};
