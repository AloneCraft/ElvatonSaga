#pragma once

#include "CoreMinimal.h"
#include "EvsCombatMath.h"
#include "Subsystems/WorldSubsystem.h"
#include "Mass/EntityHandle.h"
#include "MassArchetypeTypes.h"
#include "Mass/ExternalSubsystemTraits.h"
#include "EvsMassTypes.h"
#include "EvsBehavior.h"
#include "EvsDungeon.h"
#include "EvsFooting.h"
#include <atomic>
#include "EvsUnitSubsystem.generated.h"

struct FMassEntityManager;
class AEvsUnitVisualizer;
class UEvsGroundSubsystem;

// 種類ごとの見た目（DEC-178）。専用のモデル（DEC-391）が無い種類は、見分けがつくだけの仮の形で描く。
enum class EEvsShape : uint8
{
	Cube,
	Sphere,
	Cylinder,
	Cone,
};

struct FEvsTypeVisual
{
	EEvsShape Shape = EEvsShape::Cylinder;
	FLinearColor Color = FLinearColor::White;
	float Scale = 1.f;	// 1 なら高さ 1m の形
	// 専用のモデル（骨付きモデルか Niagara の場所。DEC-391）。空か、読めなければ Shape の仮の形で描く。
	FString Model;
	float ModelHeightM = 1.f;	// 専用のモデルの、大きさ 1 での高さ
	float HeightCm() const { return 100.f * Scale * (Model.IsEmpty() ? 1.f : ModelHeightM); }
};

// 人物を1人生成するときの指定。
USTRUCT()
struct EVSMASS_API FEvsUnitSpawnParams
{
	GENERATED_BODY()

	int32 PersonId = 0;
	int32 TypeIndex = 0;
	EEvsTeam Team = EEvsTeam::Enemy;
	FVector Location = FVector::ZeroVector;	// cm
	float MaxHp = 100.f;
	float Hp = -1.f;			// 負なら MaxHp
	float Attack = 10.f;
	float Defense = 0.f;
	float RangeCm = 150.f;
	float MeleeAttack = 0.f;		// 近くの攻撃（剣。DEC-174）。0 なら持たない
	float MeleeRangeCm = 150.f;
	float IntervalSec = 1.f;
	float SpeedCm = 450.f;
	float RadiusCm = 40.f;
	float AggroCm = 4000.f;
	float HealPower = 0.f;
	float HealCooldownSec = 3.f;
	float ResistFire = 1.f;
	float ResistIce = 1.f;
	float ResistMagic = 1.f;
	float ResistWater = 1.f;
	float AquaticScale = 1.f;	// 水の魔物への近接と体当たりの被害の倍率（トライデント）
	bool bAquatic = false;		// 水の魔物か
	bool bBoss = false;			// ボスか（しおかぜのふえが効かない）
	float SpellPower = 0.f;
	float SpellRadiusCm = 300.f;
	float SpellRangeCm = 1500.f;
	float SpellCooldownSec = 6.f;
	float MaxMp = 0.f;			// MP（DEC-177）。0 なら MP を使わない
	float SpellMpCost = 0.f;
	EEvsElement SpellElement = EEvsElement::None;
	EEvsStatusKind SpellStatus = EEvsStatusKind::None;
	float SpellStatusSec = 0.f;
	float SpellStatusMagnitude = 0.f;
	int32 HitPoisonLevel = 0;	// 攻撃が当たると付ける毒の重さ（DEC-209）
	float Agility = 0.f;		// 速さ（すばやさ。DEC-213）
	bool bDeathGaze = false;	// デスゲイズの即死の目を持つ（EvsCombat::Gaze）
	bool bParticleBeam = false;	// エレメンタルの荷電粒子砲を持つ（EvsCombat::ParticleBeam。DEC-421）
	bool bGazeProof = false;	// デスアイの即死を必ず防ぐ（せいなるマント。無敵と同じく、乱数を引かずに防ぐ）
	// 説明書にある敵の性質（仕様書 05.07.04。FEvsTraitFragment の写し。既定はふつうの人物）
	float LeashCm = 0.f;
	float AggroKeepScale = 1.f;
	float UnawareAggroCm = 0.f;	// 0 より大きければ、まだ気づいていない敵として出す（FEvsTraitFragment の同じ名前）
	float StillAggroScale = 1.f;
	float HiddenRevealCm = 0.f;
	bool bStationary = false;
	float DefenseEffectScale = 1.f;
	float BackDamageScale = 1.f;
	bool bSonic = false;
	float SpellStartCm = 0.f;
	float SpellAttack = 0.f;	// 魔法だけに使う強さ（FEvsSpellFragment の同じ名前。0 なら Attack を使う。DEC-442）
	// 持っている魔法（8 つまで。DEC-213・218）。空で、上の Spell* の欄に魔法があれば、それを 1 つの魔法として持つ（前の書き方）。
	TArray<FEvsSpellSlot> Spells;
	int32 BehaviorIndex = 0;
	bool bActorDriven = false;	// 位置をアクターが決める（主人公）
};

// 倒れた記録。ゲームの決まりごと（報酬など）は受け取った側が決める。
struct FEvsUnitDeath
{
	int32 UnitId = 0;
	int32 PersonId = 0;
	int32 TypeIndex = 0;
	int32 KillerUnitId = 0;
	EEvsTeam Team = EEvsTeam::Enemy;
	bool bActorDriven = false;
	FVector Location = FVector::ZeroVector;
};

DECLARE_MULTICAST_DELEGATE_OneParam(FEvsOnUnitDied, const FEvsUnitDeath&);

// 戦闘の出来事（音などへ知らせる）。同じコマの同じ種類は 1 回にまとめて配る（毎コマ大量には出ない）。
enum class EEvsCombatEvent : uint8
{
	EnemyHit,	// 敵が被害を受けた（味方の攻撃が通った）
	AllyHurt,	// 味方（主人公をふくむ）が被害を受けた
	Spell,		// 魔法を唱えた（どちらの陣営でも）
	Count,
};

DECLARE_MULTICAST_DELEGATE_OneParam(FEvsOnCombatEvent, EEvsCombatEvent);

// 被害の要求。被害の値は、被害の処理（UEvsDamageProcessor）が EvsCombat::ComputeDamage で 1 か所だけで計算する。
struct FEvsDamageRequest
{
	FMassEntityHandle Target;
	EvsCombat::FDamageInput Input;
	int32 AttackerUnitId = 0;
	// 攻撃する人の速さ。0 以上なら、受ける人の速さで外れることがある（近接・矢・体当たり）。負なら外れない（毒・魔法。DEC-213）。
	float AttackerAgility = -1.f;
	// true なら、Input.Attack をそのまま被害にする（守り・ゆらぎを使わない。たま。DEC-223）。受ける側の倍率（0 なら無敵）だけは掛かり、最低 1。
	bool bFixedDamage = false;
	// true なら、受ける側の「受ける被害の倍率」（0 の無敵）を無視する（守りを引かないたま。けむりだま）。属性の耐性は掛かる。
	bool bPierceInvulnerable = false;
	// true なら即死の試し（デスアイ）。防ぐ確率（速さ）を引いて防げなければ体力を 0 にする。受ける側の倍率が 0 の無敵には効かない。
	bool bInstantKill = false;
	// 0 より大きければ、被害は受けた者の最大体力 × この値（重い 1 撃。手引き 01 の手順 3）。守り・速さ・ゆらぎ・受ける側の倍率は通さない（守りの構えだけ半分）。
	float MaxHpRatio = 0.f;
	// 攻撃した人の位置（近接・矢・体当たり・投げたたま。魔法は無し）。「後ろからの攻撃」（ロックマン）の判定に使う。
	bool bHasAttackerLocation = false;
	FVector AttackerLocation = FVector::ZeroVector;
	EEvsElement Element = EEvsElement::None;
	float AquaticScale = 1.f;	// 受ける側が水の魔物のときに掛ける倍率（近接と体当たりだけに載せる。矢・たま・魔法は 1 のまま）
	bool bMagic = false;	// 魔法の被害か（受ける側の魔法の倍率が掛かる。近接・矢・体当たり・たま・毒は偽）
	// 当たったときに付ける状態異常（被害が 0 なら付けない）。
	EEvsStatusKind Status = EEvsStatusKind::None;
	float StatusSec = 0.f;
	float StatusMagnitude = 0.f;
	// true なら、食らいの動きを出さない（毒。歩くたびにのけぞるのを防ぐ）。
	bool bNoFlinch = false;
};

// 回復の要求。被害の処理（UEvsDamageProcessor）がまとめて当てる。最大の体力は超えず、倒れた人は戻さない。
struct FEvsHealRequest
{
	FMassEntityHandle Target;
	float Amount = 0.f;
	int32 HealerUnitId = 0;
};

// 支援の要求（DEC-202）。被害の処理が、回復と同じところで当てる。倒れた人には当てない。
struct FEvsSupportRequest
{
	FMassEntityHandle Target;
	bool bCure = false;		// true なら治療（悪い状態異常を消す）、false なら強化
	int32 SupporterUnitId = 0;
};

struct FEvsAreaAttack
{
	FVector Center = FVector::ZeroVector;
	float RadiusCm = 0.f;
	float Attack = 0.f;
	int32 AttackerUnitId = 0;
	EEvsTeam AttackerTeam = EEvsTeam::Ally;
	float PowerScale = 1.f;
	EEvsElement Element = EEvsElement::None;
	bool bMagic = false;			// FEvsDamageRequest と同じ
	float AquaticScale = 1.f;		// FEvsDamageRequest と同じ
	EEvsStatusKind Status = EEvsStatusKind::None;
	float StatusSec = 0.f;
	float StatusMagnitude = 0.f;
	float AttackerAgility = -1.f;	// FEvsDamageRequest と同じ（主人公の体当たりは 0 以上、魔法は負）
	bool bHasOrigin = false;		// 攻撃した人の位置があるか（体当たり。魔法は無し）
	FVector Origin = FVector::ZeroVector;
};

struct FEvsSpatialEntry
{
	FMassEntityHandle Entity;
	FVector Location = FVector::ZeroVector;
	float RadiusCm = 0.f;
	float Defense = 0.f;
	float HpPct = 100.f;
	int32 UnitId = 0;
	int32 TypeIndex = 0;
	EEvsTeam Team = EEvsTeam::Ally;
	bool bAfflicted = false;	// 悪い状態異常（毒）にかかっている
	bool bBuffed = false;		// 強化がかかっている
	bool bUnaware = false;		// まだ気づいていない敵（味方は自分から狙わず、戦闘の始まりにも数えない。DEC-397(6)）
	bool bStopped = false;		// ストップで止まっている（すでに止まっている敵へ、ストップを重ねて唱えないため）
	bool bMoving = false;		// 動いている（止まっている相手に気づきにくい敵のため。EvsTrait::MovingSpeedCm）
};

// 飛んでいる弾（DEC-197）。矢は相手を追いかけ、着いたときに相手が残っていれば Hit を与える。
// 魔法の玉は撃った時の相手の位置（AimPoint）へまっすぐ飛び、着いた所で Area の範囲の被害を与える。壁・味方には遮られない。
struct FEvsProjectile
{
	FVector Location = FVector::ZeroVector;
	FVector Direction = FVector::ForwardVector;	// 見た目の向き（最後に進んだ向き）
	FVector AimPoint = FVector::ZeroVector;
	FVector Start = FVector::ZeroVector;	// 撃ち出した所（FallHeightCm を使う玉だけ）
	float FallHeightCm = 0.f;	// 0 より大きければ、狙った所の真上この高さから落ちて見える（ザン・メタザン。DEC-344）。位置と着く時刻は変えない
	FMassEntityHandle Target;
	float SpeedCm = 3000.f;
	bool bArea = false;
	bool bEyeShot = false;	// デスアイの分裂した目の弾（見た目だけ白い玉にする。動きと被害は矢と同じ）
	FEvsDamageRequest Hit;
	FEvsAreaAttack Area;
};

// 5m 升目の表。毎フレーム作り直す。作っている間は1つの処理だけが書き、ほかは読むだけ。
class EVSMASS_API FEvsSpatialHash
{
public:
	static constexpr double CellCm = 500.0;

	void Reset();
	void Add(const FEvsSpatialEntry& Entry);
	int32 Num() const { return Entries.Num(); }
	// 載っている人物の中で、いちばん大きい体の半径。相手の体の大きさを見込んで探す範囲を決めるときに使う（DEC-423）。
	float GetMaxRadiusCm() const { return MaxRadiusCm; }
	const FEvsSpatialEntry* Find(FMassEntityHandle Entity) const;

	// 中心から半径以内（水平距離）の全員について Fn(記録, 水平距離の2乗) を呼ぶ。
	template <typename FuncType>
	void ForEachInRadius(const FVector& Center, double RadiusCm, FuncType&& Fn) const
	{
		const int32 MinX = FMath::FloorToInt32((Center.X - RadiusCm) / CellCm);
		const int32 MaxX = FMath::FloorToInt32((Center.X + RadiusCm) / CellCm);
		const int32 MinY = FMath::FloorToInt32((Center.Y - RadiusCm) / CellCm);
		const int32 MaxY = FMath::FloorToInt32((Center.Y + RadiusCm) / CellCm);
		const double RadiusSq = RadiusCm * RadiusCm;
		// 半径が大きいと、誰もいない升目を大量に調べることになる。
		// 調べる升目の数が人数より多いときは、全員を直接調べるほうが速い（見つかる相手は同じ）。
		const int64 CellCount = static_cast<int64>(MaxX - MinX + 1) * static_cast<int64>(MaxY - MinY + 1);
		if (CellCount > Entries.Num())
		{
			for (const FEvsSpatialEntry& Entry : Entries)
			{
				const double DistSq = FVector::DistSquaredXY(Entry.Location, Center);
				if (DistSq <= RadiusSq)
				{
					Fn(Entry, DistSq);
				}
			}
			return;
		}
		for (int32 CY = MinY; CY <= MaxY; ++CY)
		{
			for (int32 CX = MinX; CX <= MaxX; ++CX)
			{
				if (const TArray<int32>* Cell = Cells.Find(FIntPoint(CX, CY)))
				{
					for (const int32 Index : *Cell)
					{
						const FEvsSpatialEntry& Entry = Entries[Index];
						const double DistSq = FVector::DistSquaredXY(Entry.Location, Center);
						if (DistSq <= RadiusSq)
						{
							Fn(Entry, DistSq);
						}
					}
				}
			}
		}
	}

private:
	TArray<FEvsSpatialEntry> Entries;
	float MaxRadiusCm = 0.f;
	TMap<FIntPoint, TArray<int32>> Cells;
	TMap<FMassEntityHandle, int32> IndexByEntity;
};

// 人物の処理の番号（時間の内訳を取るため）。並びは Processor の実行順。
enum class EEvsProcessorId : uint8
{
	ActorSync,
	SpatialHash,
	Targeting,
	Behavior,
	Steering,
	Attack,
	Damage,
	VisualSync,
	Status,
	Count,
};

// 人物の処理にかかった時間の記録（仕様書 20。先行検証 V1 で使う）。
struct EVSMASS_API FEvsFrameStats
{
	static constexpr int32 NumProcessors = static_cast<int32>(EEvsProcessorId::Count);

	std::atomic<uint64> CyclesThisFrame[NumProcessors] = {};
	double TotalMsByProcessor[NumProcessors] = {};
	double MaxMsByProcessor[NumProcessors] = {};
	int32 MaxFrameByProcessor[NumProcessors] = {};
	double TotalMs = 0.0;
	double MaxMs = 0.0;
	int32 Frames = 0;
	int32 MaxFrameIndex = -1;	// 最大だったのが何フレーム目か

	// 1 コマずつの時間の列（EvsPerfRecord.h の集計に渡す）。計測するときだけ bRecordSeries を true にする（ふだんは何も溜めない）。
	// 数えたコマごとに 1 つ入る（Frames と同じ番号）。MaxSeriesFrames を超えたら記録をやめ、bSeriesTruncated を立てる。
	static constexpr int32 MaxSeriesFrames = 36000;
	bool bRecordSeries = false;
	bool bSeriesTruncated = false;
	TArray<float> TotalSeries;
	TArray<float> ProcessorSeries[NumProcessors];

	void EndFrame();
	void Reset();
	double GetAverageMs() const { return Frames > 0 ? TotalMs / Frames : 0.0; }
	double GetAverageMs(EEvsProcessorId Id) const { return Frames > 0 ? TotalMsByProcessor[static_cast<int32>(Id)] / Frames : 0.0; }
	static const TCHAR* GetProcessorName(EEvsProcessorId Id);
};

struct FEvsScopedProcessorTimer
{
	FEvsScopedProcessorTimer(FEvsFrameStats& InStats, EEvsProcessorId InId) : Stats(InStats), Start(FPlatformTime::Cycles64()), Id(InId) {}
	~FEvsScopedProcessorTimer() { Stats.CyclesThisFrame[static_cast<int32>(Id)].fetch_add(FPlatformTime::Cycles64() - Start, std::memory_order_relaxed); }
	FEvsFrameStats& Stats;
	uint64 Start;
	EEvsProcessorId Id;
};

// 人物（仲間・敵・主人公）を MassEntity の Entity として生成・破棄し、処理どうしが共有する表を持つ。
// ゲームの決まりごと（経験値・報酬・クエスト）は知らない。
UCLASS()
class EVSMASS_API UEvsUnitSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	// ---- 生成と破棄（ゲームスレッドから、人物の処理が動いていないときに呼ぶ）----
	// 単位ID を返す。失敗したら 0。
	int32 SpawnUnit(const FEvsUnitSpawnParams& Params);
	void DespawnAllUnits();
	// 1 人だけ消す（傭兵が去るとき。DEC-177）。主人公・人物の処理の最中・無い単位なら false。
	bool DespawnUnit(int32 UnitId);

	// ---- 問い合わせ（ゲームスレッド）----
	int32 GetAliveCount(EEvsTeam Team) const;
	bool GetUnitHealth(int32 UnitId, float& OutHp, float& OutMaxHp) const;
	bool SetUnitHealth(int32 UnitId, float Hp);
	// 受ける被害の倍率（防御の構え・回避の無敵など。0 なら被害を受けない）。
	bool SetUnitDamageTakenScale(int32 UnitId, float Scale);
	// いまの受ける被害の倍率を読む。単位が無ければ false。
	bool GetUnitDamageTakenScale(int32 UnitId, float& OutScale) const;
	// いま狙っている相手の単位ID。狙っていなければ 0。
	int32 GetUnitTargetUnitId(int32 UnitId) const;
	// 守りの構え（号令「守れ」の輪の中にいる）か（DEC-365・366）。単位が無ければ false。
	bool IsUnitGuarding(int32 UnitId) const;
	// ラゴンの影の性質（DEC-365）。倒せない（体力 0 で霧になって戻る）、状態異常と即死が効かない、溜めの長さ、1 撃の割合。
	// 受ける被害の倍率（SetUnitDamageTakenScale）とは別の欄。
	bool SetUnitSealTraits(int32 UnitId, bool bUnkillable, bool bStatusImmune, float ChargeSec, float HitMaxHpRatio);
	// かかっている状態異常の残り時間。かかっていなければ false。
	bool GetUnitStatus(int32 UnitId, EEvsStatusKind Kind, float& OutRemainingSec) const;
	// 状態異常で決まる、歩く速さの倍率。
	float GetUnitSpeedScale(int32 UnitId) const;
	// 足場の悪い所（ぬかるみ・岩場）で決まる、歩く速さの倍率（状態の処理が EvsFooting::CheckIntervalSec ごとに確かめ直す）。単位が無ければ 1。
	float GetUnitFootingScale(int32 UnitId) const;
	// いまの歩く速さ（cm/秒）：もとの速さ × 状態異常の倍率 × 足場の倍率。単位が無ければ 0。人物の処理（Steering）が使う速さと同じ。
	float GetUnitWalkSpeedCm(int32 UnitId) const;
	// 足場の悪い領域（いまの世界のものだけ。場面を組み立てるとき AEvsGameMode::BuildScene が決める）。空なら足場の判定をしない。
	// ゲームスレッドで、人物の処理が動いていないときに呼ぶ。
	void SetFootingAreas(const TArray<FEvsFootingArea>& InAreas) { FootingAreas = InAreas; }
	const TArray<FEvsFootingArea>& GetFootingAreas() const { return FootingAreas; }
	// 位置（cm）の足場の倍率（領域が無い・外なら 1。重なれば小さい方）。主人公の体の動きもこれを使う。
	float GetFootingScaleAt(const FVector& LocationCm) const { return FootingAreas.Num() > 0 ? EvsFooting::ScaleAt(FootingAreas, LocationCm.X / 100.0, LocationCm.Y / 100.0) : 1.f; }
	// 毒の重さ（0 なら毒なし。単位が無くても 0。DEC-209）。
	int32 GetUnitPoisonLevel(int32 UnitId) const;
	// 毒の名前（ドヌイ・レクト・ミニサコ…。どくけしでミニサコから軽くなったときだけレクトコ。毒が無ければ空。DEC-228）。
	FString GetUnitPoisonName(int32 UnitId) const;
	// かかっている状態の名前（「どく」「ストップ」「こうげきアップ」を「・」でつなぐ。なければ空。HUD 用。DEC-226）。
	FString GetUnitStatusText(int32 UnitId) const;
	// 頭上の状態の印の一覧（状態にかかっている生きた人物ぜんいん。主人公も含む。DEC-226）。
	void CollectStatusMarks(TArray<FEvsStatusMark>& OutMarks) const;
	// 毒の重さを Levels だけ下げる（どくけし は 1、宿は全部）。下げた段の数を返す。
	int32 CureUnitPoison(int32 UnitId, int32 Levels);
	// 強化などで決まる、攻撃の倍率（DEC-202）。単位が無ければ 1。
	float GetUnitAttackScale(int32 UnitId) const;
	// 速さ（すばやさ。DEC-213）を読む・変える。装備や成長で変わったときに使う。
	bool SetUnitAgility(int32 UnitId, float Agility);
	float GetUnitAgility(int32 UnitId) const;
	// 即死よけ（せいなるマント）を読む・変える。装備を付け替えたときに使う。
	bool SetUnitGazeProof(int32 UnitId, bool bGazeProof);
	bool GetUnitGazeProof(int32 UnitId) const;
	// 火・氷・水の受ける被害の倍率を読む・変える。装備を付け替えたときに使う（ウロコのよろい）。
	bool SetUnitResists(int32 UnitId, float Fire, float Ice, float Water);
	bool GetUnitResists(int32 UnitId, float& Fire, float& Ice, float& Water) const;
	// 水の魔物への被害の倍率を読む・変える（トライデント）。人がいなければ 1。
	bool SetUnitAquaticScale(int32 UnitId, float Scale);
	float GetUnitAquaticScale(int32 UnitId) const;
	// ボスでない敵が相手に気づく距離の倍率（0〜1。しおかぜのふえ）。人物をすべて消すと 1 に戻る。
	void SetEnemyNoticeScale(float Scale) { EnemyNoticeScale = FMath::Clamp(Scale, 0.f, 1.f); }
	float GetEnemyNoticeScale() const { return EnemyNoticeScale; }
	// 攻撃をよけている最中か（よけてから EvsCombat::DodgeShowSec の間。よける動きを見せるのに使う）。
	bool IsUnitDodging(int32 UnitId) const;
	// 状態異常を付ける（試験と、ゲームの決まりごとから。人物の処理の最中には使わない）。付けたら true。
	bool AddUnitStatus(int32 UnitId, EEvsStatusKind Kind, float Sec, float Magnitude);
	// 能力（最大体力・攻撃・防御）を読む・変える。装備を付け替えたときに使う。
	// 最大体力が増えたら、いまの体力も同じだけ増やす。減ったら、いまの体力を新しい最大に収める。
	bool GetUnitCombatStats(int32 UnitId, float& OutMaxHp, float& OutAttack, float& OutDefense) const;
	bool SetUnitCombatStats(int32 UnitId, float MaxHp, float Attack, float Defense);
	// 届く距離と近くの攻撃を変える（弓と剣を付け替えたとき。DEC-174）。
	bool SetUnitAttackModes(int32 UnitId, float RangeCm, float MeleeAttack, float MeleeRangeCm);
	bool GetUnitAttackModes(int32 UnitId, float& OutRangeCm, float& OutMeleeAttack, float& OutMeleeRangeCm) const;
	bool GetUnitLocation(int32 UnitId, FVector& OutLocation) const;
	// Location から水平に RadiusCm 以内で、いちばん近い Team の生きている人物を探す（主人公の体当たり。DEC-201）。
	// 大きい体の人物は、中心ではなく体の触れる点（EvsCombat::TouchPoint）で数え、その点を返す（DEC-423）。FindUnitsInRadius も同じ。
	bool FindNearestUnit(const FVector& Location, float RadiusCm, EEvsTeam Team, int32& OutUnitId, FVector& OutLocation) const;
	// 半径の中（水平）にいる、その陣営の立っている人物の位置をすべて。倒れている・隠れている人物は数えない（FindNearestUnit と同じ）。
	void FindUnitsInRadius(const FVector& Location, float RadiusCm, EEvsTeam Team, TArray<FVector>& OutLocations) const;
	bool SetUnitLocation(int32 UnitId, const FVector& Location);
	bool GetUnitAction(int32 UnitId, EEvsAction& OutAction, int32& OutBlockId) const;
	// 隠れていない（または現れた）か。サンドマン・サンドワームは、相手が近づくまで false（仕様書 05.07.04）。単位が無ければ false。
	bool IsUnitRevealed(int32 UnitId) const;

	// ---- 主人公と号令 ----
	// 主人公のアクターと、その足元までの高さ。位置は毎フレーム Entity へ写される。
	void SetLeaderActor(AActor* Actor, int32 LeaderUnitId, float FeetOffsetCm);
	AActor* GetLeaderActor() const { return LeaderActor.Get(); }
	int32 GetLeaderUnitId() const { return LeaderUnitId; }
	float GetLeaderFeetOffsetCm() const { return LeaderFeetOffsetCm; }
	void SetLeaderLocation(const FVector& Location);
	FVector GetLeaderLocation() const { return LeaderLocation; }
	void SetLeaderSpeedCm(float Speed) { LeaderSpeedCm = Speed; }
	float GetLeaderSpeedCm() const { return LeaderSpeedCm; }
	FVector2D GetFollowGoal(const FVector2D& From, const FVector2D& Slot, const UEvsGroundSubsystem& Ground) const;
	// 主人公の正面（水平・長さ 1）。仲間の並び（DEC-193）の向きに使う。
	void SetLeaderForward(const FVector2D& Forward) { if (!Forward.IsNearlyZero()) { LeaderForward = Forward.GetSafeNormal(); } }
	FVector2D GetLeaderForward() const { return LeaderForward; }
	void SetPartyOrder(EEvsPartyOrder Order) { PartyOrder = Order; PrunePersonCommands(); }
	EEvsPartyOrder GetPartyOrder() const { return PartyOrder; }
	// 人ごとの号令の上書き（人物ID → 号令。仕様書 06.08、DEC-171）。表に無い人は全体の号令に従う。
	// 号令が変わると、合わなくなった行き先・狙う敵を捨てる（下の SetPersonGoal・SetPersonFocus）。
	void SetPersonOrders(const TMap<int32, EEvsPartyOrder>& InOrders) { PersonOrders = InOrders; PrunePersonCommands(); }
	const TMap<int32, EEvsPartyOrder>& GetPersonOrders() const { return PersonOrders; }
	// 下がっている人（人物ID）。この人たちは攻撃にあたる行動をとらず、付いていく（EvsBehavior::StandDownAction。戦闘のコマンド「ようへい」）。
	void SetStandDownPersons(const TSet<int32>& InPersons) { StandDownPersons = InPersons; }
	const TSet<int32>& GetStandDownPersons() const { return StandDownPersons; }
	// 人ごとの行き先（号令の輪の「ここへ行く」。DEC-293）。号令が待機の間だけ効き、その点へ歩いて、着いたらそこで待つ。
	// 号令が待機でなくなると捨てる。保存はしない（その場かぎりの指図）。
	void SetPersonGoal(int32 PersonId, const FVector& Goal) { PersonGoals.Add(PersonId, Goal); }
	const TMap<int32, FVector>& GetPersonGoals() const { return PersonGoals; }
	// 人ごとの狙う敵（号令の輪の「この敵を攻める」。DEC-293）。号令が攻撃の間だけ効き、気づく距離に関わらずその敵を狙う。
	// その敵が倒れる・号令が攻撃でなくなると捨てる。敵の単位が無ければ false。
	bool SetPersonFocus(int32 PersonId, int32 EnemyUnitId);
	const TMap<int32, FMassEntityHandle>& GetPersonFocus() const { return PersonFocus; }
	int32 GetPersonFocusUnitId(int32 PersonId) const;
	void ClearPersonCommand(int32 PersonId) { PersonGoals.Remove(PersonId); PersonFocus.Remove(PersonId); }
	// 合わなくなった行き先・狙う敵を捨てる（号令が変わった・敵が倒れた）。号令の設定のたびと、毎フレーム（空間の表の後）に呼ぶ。
	void PrunePersonCommands();
	EEvsPartyOrder GetOrderFor(int32 PersonId) const { const EEvsPartyOrder* Found = PersonOrders.Find(PersonId); return Found ? *Found : PartyOrder; }
	// 動いている人物の行動プログラムを付け替える（役割を変えたとき）。人物かプログラムが無ければ false。
	bool SetUnitProgram(int32 UnitId, int32 ProgramIndex);
	// いま使っている行動プログラムの番号（RegisterBehaviorProgram が返した番号）。単位が無ければ INDEX_NONE。役割の表示と実際に動くものの一致を確かめるのに使う。
	int32 GetUnitProgram(int32 UnitId) const;
	// 追従の並び番号（DEC-193 と、空き番号を再び使う新しい決まり）。主人公・敵・単位が無ければ INDEX_NONE。
	int32 GetUnitFormationSlot(int32 UnitId) const;
	// MP（DEC-177）。MP を持たない人（MaxMp 0）や、いない単位は false。
	bool GetUnitMp(int32 UnitId, float& OutMp, float& OutMaxMp) const;
	bool SetUnitMp(int32 UnitId, float Mp);
	// 「まほう」のコマンド（原作の「魔法を使え／なにもつかわない」。DEC-177）：偽なら味方は魔法を唱えない。
	void SetAllySpellsAllowed(bool bAllowed) { bAllySpellsAllowed = bAllowed; }
	bool AreAllySpellsAllowed() const { return bAllySpellsAllowed; }
	// ダンジョンの並び（世界に置いた位置つき。利用者の決定「洞窟だけ道をたどる」）：この中と出入りでは、仲間と敵が歩けるマスをたどり、壁のマスへ入らない。
	// ゲームスレッドで、人物の処理が動いていないときに呼ぶ（場面を組み立てるとき）。
	// BaseZCm は、同じ順の 1 階の床の高さ［cm］。足りない分は 0（階が 1 つなら使わない）。
	void SetDungeons(const TArray<FEvsDungeonLayout>& InDungeons, const TArray<double>& InBaseZCm = TArray<double>());
	const TArray<double>& GetDungeonBaseZCm() const { return DungeonBaseZCm; }
	// 多階建ての中で、違う階にいる 2 点の間に足す距離［cm］（床ごしに攻撃や回復が届かないように、とても遠く扱う）。同じ階・外は 0。
	double FloorGapCm(const FVector& A, const FVector& B) const;
	static constexpr double OtherFloorCm = 1000000.0;
	const TArray<FEvsDungeonLayout>& GetDungeons() const { return Dungeons; }
	// 単位の人物ID（名簿の人。敵や、もういない単位は 0）。倒した人に経験値を配るときに使う（DEC-174）。
	int32 GetUnitPersonId(int32 UnitId) const;
	// 人物ID から、いま生きている単位の番号を引く（保存・読み込みや作り直しのあとに、名簿の人を実体へ結び直すため。仕様書 19.02.02）。
	// 人物ID 0（敵・名簿にいない人）や、いまワールドにいない人は 0。単位の番号と Entity の取っ手は作り直すたびに変わるので、保存や物語には人物ID を使う。
	int32 FindUnitByPersonId(int32 PersonId) const;
	// 単位の Entity の取っ手（試験と診断用。取っ手を保存・物語へ持ち越さない）。単位が無い・Entity が無効なら false。
	bool GetUnitEntityHandle(int32 UnitId, FMassEntityHandle& OutEntity) const;
	// 単位の種類の番号（マスターデータの並び順）。単位が無ければ INDEX_NONE。
	int32 GetUnitTypeIndex(int32 UnitId) const;

	// ---- 行動プログラム ----
	// 検査して登録し、番号を返す。不正なら INDEX_NONE を返し、理由を OutErrors へ入れる。
	int32 RegisterBehaviorProgram(const FEvsBehaviorProgram& Program, TArray<FString>& OutErrors);
	int32 FindBehaviorProgram(const FString& Name) const;
	const TArray<FEvsCompiledProgram>& GetPrograms() const { return Programs; }

	// ---- 攻撃の要求 ----
	// 範囲への攻撃（主人公の近接攻撃）。次の「被害の反映」で、範囲内の相手陣営へ当たる。
	void QueueAreaAttack(const FVector& Center, float RadiusCm, EEvsTeam AttackerTeam, float Attack, int32 AttackerUnitId);
	// たまを投げる（DEC-223）：From から TargetUnitId の敵へ飛ぶ弾を足す。Damage は決まった被害そのもので、必ず当たる（速さで外れない）。
	// 着いたときに相手が残っていなければ、弾は消える。単位が無い・倒れているときは false。
	// bPierceInvulnerable が true のたま（けむりだま）は、被害の倍率 0 の無敵の敵にも被害を与える。
	bool QueueThrownBall(const FVector& From, int32 TargetUnitId, float Damage, float SpeedCm, int32 AttackerUnitId, bool bPierceInvulnerable = false);
	// 地形の被害（溶岩の川。DEC-327）：次の「被害の反映」で、決まった量（守り・ゆらぎ無し・必ず当たる）を与える。
	// 単位が無い・倒れているときは false。
	bool QueueTerrainDamage(int32 TargetUnitId, float Damage);

	// 倒れたことの知らせ。フレームの終わりにゲームスレッドで配る。
	FEvsOnUnitDied OnUnitDied;
	// 戦闘の出来事の知らせ。Tick の終わりにゲームスレッドで、そのコマに起きた種類ごとに 1 回ずつ配る。
	FEvsOnCombatEvent OnCombatEvent;
	// 人物の処理（Processor）が、起きたことを記す。配るのは Tick。
	void NoteCombatEvent(EEvsCombatEvent Event) { PendingCombatEventMask |= static_cast<uint8>(1u << static_cast<uint8>(Event)); }
	// 起きた場所つきで記す（位置付きの音。DEC-345(15)）。同じコマの同じ種類は、主人公にいちばん近い場所を残す。
	void NoteCombatEventAt(EEvsCombatEvent Event, const FVector& Location);
	// 最後に配った（配っている）その種類の出来事の場所。場所つきで来ていなければ false。
	bool GetCombatEventLocation(EEvsCombatEvent Event, FVector& OutLocation) const;

	// ---- 人物の処理（Processor）だけが使う ----
	FEvsSpatialHash SpatialHash;
	uint64 SpatialHashFrame = 0;
	TArray<FEvsDungeonLayout> Dungeons;
	TArray<double> DungeonBaseZCm;
	bool bHasFloors = false;	// 階が 2 つ以上のダンジョンがある
	TArray<FEvsFootingArea> FootingAreas;
	TArray<FEvsDamageRequest> DamageRequests;
	TArray<FEvsHealRequest> HealRequests;
	TArray<FEvsSupportRequest> SupportRequests;
	// 治療した回数と、強化をかけた人数の合計（試験と、画面の知らせのため。DEC-202）。
	int32 CureCount = 0;
	int32 BuffCount = 0;
	// 回復した量と回数の合計（試験と、画面の知らせのため）。
	float TotalHealed = 0.f;
	int32 HealCount = 0;
	// 魔法を使った回数と、状態異常を付けた回数（試験と、画面の知らせのため）。
	int32 SpellCastCount = 0;
	int32 StatusAppliedCount = 0;
	// 被害のゆらぎの乱数。被害の処理はゲームの流れの上で動くので、種を決めれば結果は毎回同じになる。
	FRandomStream DamageRandom = FRandomStream(20261128);
	// 速さで外れるかを決める乱数（被害のゆらぎとは分け、ほかの結果の並びを変えない。DEC-213）。
	FRandomStream EvadeRandom = FRandomStream(20261203);
	// よけた回数の合計と、よけている人（人物の番号 → よける動きを見せ終える時刻）。
	// デスアイの即死：防ぐかを決める乱数（試験では GazeRollOverride に 0〜1 を入れると、その値で決まる。負なら乱数）と、数。
	FRandomStream GazeRandom = FRandomStream(20261204);
	float GazeRollOverride = -1.f;
	int32 GazeStartCount = 0;	// 前ぶれ（目が光った）の回数
	int32 ChargeFireCount = 0;	// 溜める人（ラゴンの影）が重い 1 撃を撃った回数（薙ぎ・闇の玉。捨てた溜めは数えない。祈りの掛け合いの合図）
	int32 BeamStartCount = 0;	// 荷電粒子砲の溜めを始めた回数
	int32 BeamHitCount = 0;		// 荷電粒子砲の光線が人に当たった回数（1 人に 1 回の照射で最大 Pulses 回）
	int32 GazeKillCount = 0;	// 即死した人の数
	int32 GazeResistCount = 0;	// 速さで防いだ数
	int32 GazeProofCount = 0;	// 即死よけ（せいなるマント）で必ず防いだ数
	// いま前ぶれ（目が光っている）の最中か（頭上の印・試験用）。
	bool IsUnitGazeCharging(int32 UnitId) const;
	// 荷電粒子砲の溜め・照射・戻りの途中か（DEC-421）。
	bool IsUnitBeaming(int32 UnitId) const;
	int32 DodgeCount = 0;
	TMap<int32, double> DodgeUntilByUnit;
	void NoteDodge(int32 UnitId, double Now);
	TArray<FEvsAreaAttack> AreaAttacks;
	// 飛んでいる弾（DEC-197）。攻撃の処理が足し、被害の処理が進めて着いたら当てる。
	TArray<FEvsProjectile> Projectiles;
	// 弾の速さ（仮の値。DEC-197）と、撃つ高さ・狙う高さ（足元から）。
	static constexpr float ArrowSpeedCm = 3000.f;
	static constexpr float SpellSpeedCm = 2000.f;
	static constexpr float ProjectileHeightCm = 120.f;
	// 上から落ちる火の玉（ザン・メタザン。DEC-344）の、落ち始めの高さ【仮】。ダンジョンの中は、天井（床から 5.7m）より下から落とす。
	static constexpr float FireFallCm = 1200.f;
	static constexpr float FireFallInDungeonCm = 500.f;
	float FireFallHeightCm(const FVector& Aim) const;
	TArray<FEvsUnitDeath> PendingDeaths;
	uint8 PendingCombatEventMask = 0;
	TOptional<FVector> PendingCombatEventLocation[static_cast<int32>(EEvsCombatEvent::Count)];
	TOptional<FVector> CombatEventLocation[static_cast<int32>(EEvsCombatEvent::Count)];
	FEvsFrameStats Stats;
	void UpdateVisuals(const TArray<FEvsUnitVisualSample>& AllySamples, const TArray<FEvsUnitVisualSample>& EnemySamples);
	// 見た目が決めてある種類の人物（種類の番号 → 様子）も一緒に描く（DEC-178）。
	void UpdateVisuals(const TArray<FEvsUnitVisualSample>& AllySamples, const TArray<FEvsUnitVisualSample>& EnemySamples, const TMap<int32, TArray<FEvsTypedVisualSample>>& TypedSamples);
	// 種類の見た目を決める。決めた種類の人物は、陣営の円柱やマネキンでなく、この形・色・大きさで描く。
	void SetTypeVisual(int32 TypeIndex, const FEvsTypeVisual& Visual);
	// 種類の番号 → 種類の ID（GameData の並び順）。行動ブロックの「いちばん近い敵の種類が」に使う（DEC-196）。
	void SetTypeIds(const TArray<FName>& Ids) { TypeIds = Ids; }
	const TArray<FName>& GetTypeIds() const { return TypeIds; }
	bool HasTypeVisual(int32 TypeIndex) const { return TypeVisuals.Contains(TypeIndex); }
	const TMap<int32, FEvsTypeVisual>& GetTypeVisuals() const { return TypeVisuals; }
	// 人物の仮の表示を出すかどうか（処理時間の切り分け用。コンソール変数 evs.Units.ShowVisuals）。
	static bool ShouldShowVisuals();
	void NotifyUnitRemoved(int32 UnitId);

private:
	struct FUnitRecord
	{
		FMassEntityHandle Entity;
		EEvsTeam Team = EEvsTeam::Enemy;
		int32 FormationSlot = -1;
		bool bFormationSlotted = false;	// 追従の並び番号を持つ（主人公ではない味方）
	};

	FMassEntityManager* GetEntityManager() const;
	void EnsureArchetypes(FMassEntityManager& EntityManager);

	TMap<int32, FUnitRecord> Units;
	int32 NextUnitId = 1;
	TSet<int32> UsedAllySlots;	// 使われている追従の並び番号（単位が消えると空く）
	int32 AliveCount[2] = { 0, 0 };

	FMassArchetypeHandle UnitArchetype;
	FMassArchetypeHandle ActorDrivenArchetype;

	TArray<FEvsCompiledProgram> Programs;

	TWeakObjectPtr<AActor> LeaderActor;
	int32 LeaderUnitId = 0;
	float EnemyNoticeScale = 1.f;
	float LeaderFeetOffsetCm = 0.f;
	FVector LeaderLocation = FVector::ZeroVector;
	float LeaderSpeedCm = 0.f;
	TArray<FVector2D> LeaderTrailCm;
	FVector2D LeaderForward = FVector2D(1.0, 0.0);
	TArray<FName> TypeIds;
	EEvsPartyOrder PartyOrder = EEvsPartyOrder::Follow;
	TMap<int32, EEvsPartyOrder> PersonOrders;
	TMap<int32, FVector> PersonGoals;
	TMap<int32, FMassEntityHandle> PersonFocus;
	TSet<int32> StandDownPersons;
	TMap<int32, FEvsTypeVisual> TypeVisuals;
	bool bAllySpellsAllowed = true;

	UPROPERTY() TObjectPtr<AEvsUnitVisualizer> Visualizer;
	// マネキンの素材を世界ができたときに読んでおく（人物の処理の中で初めて読むと、そのフレームが数秒止まる。DEC-133）。
	UPROPERTY() TArray<TObjectPtr<UObject>> PreloadedVisuals;
};

// 人物の処理は、このサブシステムを別スレッドからも使う。書く処理と読む処理の順序は Mass が決める。
template <>
struct TMassExternalSubsystemTraits<UEvsUnitSubsystem> final
{
	enum
	{
		GameThreadOnly = false,
		ThreadSafeWrite = false,
	};
};
