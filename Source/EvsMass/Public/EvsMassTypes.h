#pragma once

#include "CoreMinimal.h"
#include "MassEntityTypes.h"
#include "Mass/EntityHandle.h"
#include "EvsMassTypes.generated.h"

EVSMASS_API DECLARE_LOG_CATEGORY_EXTERN(LogEvsMass, Log, All);

struct FEvsUnitVisualSample
{
	FTransform Feet;
	float SpeedCmPerSec = 0.f;
	int32 UnitId = INDEX_NONE;
	double LastMeleeTime = -1.0;	// 最後に近くの攻撃を出した時刻と、出した回数（攻撃の動きに使う。DEC-345）
	int32 MeleeCount = 0;
	bool bFocused = false;			// 号令「この敵を攻める」で指されている敵（枠に関係なく人の形で描く。DEC-348・370(2)）
};

// 種類ごとの見た目で描く人物の、1 フレーム分の様子（専用のモデルは、移動・攻撃で動きを替える。DEC-391）。
struct FEvsTypedVisualSample
{
	FTransform Feet;
	float SpeedCmPerSec = 0.f;
	int32 UnitId = INDEX_NONE;
	double LastAttackTime = -1.0;
	double LastHurtTime = -1.0;
	double BeamStartTime = -1.0;	// 荷電粒子砲の溜めを始めた時刻。撃ち終えて動けるようになるまでの間だけ入る（DEC-421）
};

// 陣営。
UENUM()
enum class EEvsTeam : uint8
{
	Ally,	// 主人公と仲間
	Enemy,	// 敵
};

// 仲間全体への号令（仕様書 06.08）。
UENUM()
enum class EEvsPartyOrder : uint8
{
	Follow,	// 追従
	Attack,	// 攻撃
	Hold,	// 待機
	// DEC-365 で足した（保存の値を変えないよう、後ろへ足す）。
	Guard,	// 守れ（主人公のまわりの輪で守る。重い 1 撃を半分にする構えは手順 3 で作る）
};

// 行動ブロックが選ぶ行動（仕様書 08.02）。
UENUM()
enum class EEvsAction : uint8
{
	None,				// 何も選ばれなかった（その場で待機として扱う。仲間は主人公に付いていく。DEC-208）
	AttackNearest,		// 近い敵を攻撃
	FollowLeader,		// 主人公に追従
	HoldPosition,		// その場で待機
	HealWeakestAlly,	// 弱った味方を回復
	CastSpell,			// 魔法を使う（待ち時間の間は、近い敵を攻撃する）
	// DEC-196 で足した（保存の値を変えないよう、後ろへ足す）。
	AttackWeakest,		// いちばん弱った敵を攻撃（気づく距離の中で、体力の割合がいちばん低い敵）
	Retreat,			// 下がる（いちばん近い敵から離れる）
	// DEC-202 で足した（保存の値を変えないよう、後ろへ足す）。
	CureAlly,			// 毒にかかった味方を治す（毒の重さを下げる。DEC-209）
	BuffAllies,			// 近くの味方を強める（攻撃が一時的に上がる。強める相手がいない・待ち時間の間は、近い敵を攻撃する）
	// DEC-366 で足した（保存の値を変えないよう、後ろへ足す）。
	GuardLeader,		// 主人公のまわりの輪で守る（号令「守れ」。攻撃しない。ブロックの部品にはしない）
};

// 属性（仕様書 07.04。名前は仮。決定記録 DEC-104）。
UENUM()
enum class EEvsElement : uint8
{
	None,	// 属性なし
	Fire,	// 火（仮）
	Ice,	// 氷（仮）
	// DEC-229 の (8) で足した（保存の値を変えないよう、後ろへ足す）。
	Water,	// 水（海）：フレア・メタフレア。受ける倍率を変えるのは防具だけ（ウロコのよろい。DEC-417）。敵の種類には欄が無い
	Lightning,	// 雷（DEC-344(4)）：サンダー・メタサンダー。耐性の欄は作らず、被害の倍率は 1
};

// 状態異常の種類（仕様書 07.13。名前は仮。決定記録 DEC-104）。
UENUM()
enum class EEvsStatusKind : uint8
{
	None,
	Poison,	// 毒（原作どおり。DEC-209）：時間では消えない。強さは毒の重さ（レベル）。歩いた距離に応じて被害を受ける
	AttackUp,	// 強化（良い効果。DEC-202）：攻撃が (1 + 強さ) 倍になる
	Stop,		// ストップ（かなしばり。原作の魔法。DEC-209）：時間が過ぎるまで動けず、攻撃・魔法・回復もできない。攻撃を受けても解けない
	// 表示専用（かかる状態ではない）：デスアイの目が光っている前ぶれの印（頭上の白い印）。
	DeathGaze,
	// 表示専用（かかる状態ではない）：影が重い 1 撃を溜めている印（頭上の紫の印。手引き 01 の手順 3）。
	Charging,
};

// 魔法を唱えられる人か。威力のある魔法か、状態異常を付ける魔法（ストップなど、被害の無いもの）を持つ人。
namespace EvsSpell
{
	inline bool HasSpell(float Power, EEvsStatusKind Status) { return Power > 0.f || Status != EEvsStatusKind::None; }
}

// 支援の治療と強化（仕様書 07.08、決定記録 DEC-202）。値は仮。原作の魔法の表（DEC-199）が届いたら合わせる。
namespace EvsSupport
{
	inline constexpr float BuffMagnitude = 0.3f;	// 攻撃を 1.3 倍にする
	inline constexpr float BuffSec = 15.f;			// 強化の続く時間
	inline constexpr float BuffRadiusCm = 800.f;	// 強める範囲（支援役の中心から、相手の中心まで）
	// 治療で消す、悪い状態異常か。
	inline bool IsHarmful(EEvsStatusKind Kind) { return Kind == EEvsStatusKind::Poison; }
}

// 毒（仕様書 07.13、決定記録 DEC-209）。原作どおり、時間では消えず、戦闘の後も残り、歩くたびに体力が減る。
// 治療（支援役）・どくけし で重さが 1 段ずつ下がり、宿ですべて治る。【仮】数値は原作の値が分かるまでの仮。
namespace EvsPoison
{
	inline constexpr float PersistentSec = 1.0e9f;	// 時間で消えないことを表す残り時間
	inline constexpr float StepCm = 300.f;			// 【仮】この距離を歩くごとに 1 回被害を受ける
	inline constexpr float DamagePerLevel = 1.f;	// 【仮】1 回の被害は「重さ × これ」（ゆらぎがあり、最低 1）
	inline constexpr float TeleportCm = 500.f;		// 1 フレームでこれより大きく動いたら、移し替え（読み込みなど）とみなして数えない
	inline bool IsPersistent(EEvsStatusKind Kind) { return Kind == EEvsStatusKind::Poison; }
	// 付けるときの残り時間。毒は時間で消えない。
	inline float StartSec(EEvsStatusKind Kind, float Sec) { return IsPersistent(Kind) ? PersistentSec : Sec; }
}

// ---- 人物の Fragment（仕様書/実装仕様/全体骨格.md「人物の Fragment」）----

USTRUCT()
struct EVSMASS_API FEvsUnitFragment : public FMassFragment
{
	GENERATED_BODY()

	int32 UnitId = 0;			// ワールドにいる間だけ有効な番号
	int32 PersonId = 0;			// 名簿の人物ID。敵は 0
	int32 TypeIndex = 0;		// 単位の種類の番号（マスターデータの並び順）
	int32 FormationSlot = 0;	// 追従するときの並び位置
	EEvsTeam Team = EEvsTeam::Ally;
};

USTRUCT()
struct EVSMASS_API FEvsHealthFragment : public FMassFragment
{
	GENERATED_BODY()

	float Hp = 1.f;
	float MaxHp = 1.f;
};

USTRUCT()
struct EVSMASS_API FEvsCombatStatsFragment : public FMassFragment
{
	GENERATED_BODY()

	float Attack = 10.f;
	float Defense = 0.f;
	float RangeCm = 150.f;		// 届く距離（体の端から端）
	// 近くの攻撃（剣。DEC-174）：弓を持つ人が剣も持つと、相手が MeleeRangeCm 以内なら MeleeAttack で斬り、近づかれても下がらない。0 なら持たない。
	float MeleeAttack = 0.f;
	float MeleeRangeCm = 150.f;
	float IntervalSec = 1.f;	// 攻撃の間隔
	float SpeedCm = 450.f;		// 速さ
	float RadiusCm = 40.f;		// 体の半径
	float AggroCm = 4000.f;		// 敵に気づく距離
	float HealPower = 0.f;		// 1 回の回復の量。0 なら回復できない（仕様書 07.07）
	float HealCooldownSec = 3.f;	// 回復の待ち時間（資源は持たない。DEC-105）
	// 受ける被害の倍率。防御の構え・回避の無敵などで変わる（0 なら被害を受けない）。
	float DamageTakenScale = 1.f;
	// 属性ごとの受ける被害の倍率（耐性。1 なら普通、0.5 なら半分）。
	float ResistFire = 1.f;
	float ResistIce = 1.f;
	float ResistWater = 1.f;
	float AquaticScale = 1.f;	// 攻める側：水の魔物への近接と体当たりの被害の倍率（トライデント。DEC-417(2)）
	bool bAquatic = false;		// 受ける側：水の魔物か
	bool bBoss = false;			// ボスか（しおかぜのふえで気づく距離が縮まない。DEC-417(1)）
	float ResistMagic = 1.f;	// 魔法の被害の倍率（属性の倍率と両方かかる。0 なら魔法を受けない。DEC-379(6)）
	// 攻撃（近接・矢）が当たると付ける毒の重さ。0 なら付けない（原作の図鑑の敵。DEC-209）。
	int32 HitPoisonLevel = 0;
	// 速さ（すばやさ。DEC-213）：高いと、近接・矢・体当たりが外れることがある（EvsCombat::EvadeChance）。
	float Agility = 0.f;
	// デスゲイズの即死の目を持つ（目が光って 2 秒後に、正面 10m の相手が即死する。EvsCombat::Gaze）。
	bool bDeathGaze = false;
	// 荷電粒子砲を持つ（エレメンタル。EvsCombat::ParticleBeam。DEC-421）。
	bool bParticleBeam = false;
	// デスアイの即死を必ず防ぐ（せいなるマント）。無敵（DamageTakenScale 0）と同じ位置で効かなくする。分裂した目の弾（ふつうの被害）は防がない。
	bool bGazeProof = false;
	// 倒せない（体力が 0 になると霧になって戻る。ラゴンの影。DEC-365）。
	bool bUnkillable = false;
	// 状態異常（毒・ストップ）と即死が効かない（ラゴンの影。DEC-365）。受ける被害の倍率 0（無敵）とは別の欄。
	bool bStatusImmune = false;
	// 溜めの長さ（0 なら溜めない。手引き 01 の手順 3）。
	float ChargeSec = 0.f;
	// 1 撃の被害を、受けた者の最大体力の割合で出す（0 ならふつうの式。手順 3）。
	float HitMaxHpRatio = 0.f;
};

// 1 つの魔法（DEC-213）。人は 8 つまで持てる（戦いの魔法は 7 つ。DEC-218）。
struct FEvsSpellSlot
{
	FName Id;					// 魔法の ID（GameData の spells.json の id。前の書き方の 1 つだけの魔法は空）
	float Power = 0.f;			// 威力の倍率（攻撃にかける。0 なら被害の無い魔法）
	float RadiusCm = 300.f;
	float RangeCm = 1500.f;
	float CooldownSec = 6.f;
	EEvsElement Element = EEvsElement::None;
	EEvsStatusKind Status = EEvsStatusKind::None;
	float StatusSec = 0.f;
	float StatusMagnitude = 0.f;
	float MpCost = 0.f;
	double NextTime = 0.0;		// 次に唱えられる時刻（魔法ごと）
};

// 魔法（仕様書 07.04）。持っている魔法は Slots。下の Power などの欄は、いま選んでいる魔法（ActiveSlot）の写し。
USTRUCT()
struct EVSMASS_API FEvsSpellFragment : public FMassFragment
{
	GENERATED_BODY()

	static constexpr int32 MaxSlots = 8;
	FEvsSpellSlot Slots[MaxSlots];
	int32 SlotCount = 0;
	int32 ActiveSlot = INDEX_NONE;	// いま選んでいる魔法（INDEX_NONE なら唱えない）

	float Power = 0.f;			// 威力の倍率（攻撃にかける）
	float RadiusCm = 300.f;		// 当たる範囲の半径
	float RangeCm = 1500.f;		// 届く距離
	float CooldownSec = 6.f;	// 待ち時間
	EEvsElement Element = EEvsElement::None;
	EEvsStatusKind Status = EEvsStatusKind::None;	// 当てた相手に付ける状態異常
	float StatusSec = 0.f;
	float StatusMagnitude = 0.f;
	// MP（原作どおり。DEC-177）：MaxMp が 0 の人は MP を使わない（敵など、待ち時間だけ）。0 より大きい人は MpCost 以上ないと唱えられない。
	float MaxMp = 0.f;
	float Mp = 0.f;
	float MpCost = 0.f;
	float SpellAttack = 0.f;	// 魔法だけに使う強さ（0 なら、ふつうの攻撃の強さを使う。アグーラ。DEC-442）
};

namespace EvsSpell
{
	// Slot の魔法を選び、その値を上の欄へ写す。INDEX_NONE なら唱えない（威力 0・状態異常なし）。
	inline void Activate(FEvsSpellFragment& S, int32 Slot)
	{
		if (Slot < 0 || Slot >= S.SlotCount)
		{
			S.ActiveSlot = INDEX_NONE;
			S.Power = 0.f;
			S.Status = EEvsStatusKind::None;
			return;
		}
		const FEvsSpellSlot& In = S.Slots[Slot];
		S.ActiveSlot = Slot;
		S.Power = In.Power;
		S.RadiusCm = In.RadiusCm;
		S.RangeCm = In.RangeCm;
		S.CooldownSec = In.CooldownSec;
		S.Element = In.Element;
		S.Status = In.Status;
		S.StatusSec = In.StatusSec;
		S.StatusMagnitude = In.StatusMagnitude;
		S.MpCost = In.MpCost;
	}
	// 選んでいる魔法の待ち時間が明けているか。
	inline bool IsActiveReady(const FEvsSpellFragment& S, double Now)
	{
		return S.ActiveSlot >= 0 && S.ActiveSlot < S.SlotCount && Now >= S.Slots[S.ActiveSlot].NextTime;
	}
	// 唱える魔法を選ぶ（DEC-213）。Wanted（行動ブロックで選んだ魔法）があればそれ（持っていなければ INDEX_NONE）。
	// 空なら自動：被害を出す魔法のうち MP が足りるものから、待ち時間の明けたものを先に、得点の高いものを選ぶ。
	// 得点は威力。近くに敵が 3 人以上いれば、範囲の広さ（m）も掛ける。被害の無い魔法（ストップ）は自動では選ばない。
	// ただし被害を出す魔法を 1 つも持たない人は、最初の魔法を選ぶ（前の書き方で状態異常だけの魔法を持つ人のため）。
	inline int32 ChooseSlot(const FEvsSpellFragment& S, FName Wanted, int32 EnemiesNear, double Now)
	{
		if (!Wanted.IsNone())
		{
			for (int32 I = 0; I < S.SlotCount; ++I)
			{
				if (S.Slots[I].Id == Wanted)
				{
					return I;
				}
			}
			return INDEX_NONE;
		}
		int32 Best = INDEX_NONE;
		bool bBestReady = false;
		float BestScore = -1.f;
		bool bAnyDamage = false;
		for (int32 I = 0; I < S.SlotCount; ++I)
		{
			const FEvsSpellSlot& Slot = S.Slots[I];
			if (Slot.Power <= 0.f)
			{
				continue;
			}
			bAnyDamage = true;
			if (S.MaxMp > 0.f && S.Mp < Slot.MpCost)
			{
				continue;
			}
			const bool bReady = Now >= Slot.NextTime;
			const float Score = Slot.Power * (EnemiesNear >= 3 ? FMath::Max(1.f, Slot.RadiusCm / 100.f) : 1.f);
			if (Best == INDEX_NONE || (bReady && !bBestReady) || (bReady == bBestReady && Score > BestScore))
			{
				Best = I;
				bBestReady = bReady;
				BestScore = Score;
			}
		}
		return (!bAnyDamage && S.SlotCount > 0) ? 0 : Best;
	}
}

// かかっている状態異常（仕様書 07.13）。同時に 4 つまで。
struct FEvsStatusEffect
{
	EEvsStatusKind Kind = EEvsStatusKind::None;
	float RemainingSec = 0.f;
	float Magnitude = 0.f;
	float TickTimer = 0.f;
	int32 SourceUnitId = 0;
};

USTRUCT()
struct EVSMASS_API FEvsStatusFragment : public FMassFragment
{
	GENERATED_BODY()

	static constexpr int32 MaxEffects = 4;
	FEvsStatusEffect Effects[MaxEffects];
	float SpeedScale = 1.f;		// 状態異常で決まる、歩く速さの倍率（ストップの間は 0）
	bool bStopped = false;		// ストップで動けない（攻撃・魔法・回復もしない。DEC-209）
	// 足場の悪い所（ぬかるみ・岩場）で決まる、歩く速さの倍率。確かめ直すのは EvsFooting::CheckIntervalSec ごと（状態の処理が決める）。
	float FootingScale = 1.f;
	double FootingNextCheckTime = 0.0;	// 次に足場を確かめる時刻（ワールドの時間）
	// 毒の被害を歩いた距離で数えるための、前のフレームの位置（DEC-209）。
	FVector LastLocation = FVector::ZeroVector;
	bool bHasLastLocation = false;
	float AttackScale = 1.f;	// 強化などで決まる、攻撃の倍率（DEC-202）
	// どくけしでミニサコ（重さ 3）からレクトコ（重さ 2）に軽くなった印（DEC-228）。重さが 2 のときだけ意味を持つ。
	// どくけし以外の理由で毒の重さが変わったら外れる（毒を付けるとき・どくけしを使うとき）。
	bool bPoisonEasedFromThree = false;
};

// 頭上の状態の印（DEC-226）：状態にかかっている人物の頭上に、状態ごとの色の小さな印を出す。
// 複数の状態があるときは、優先の 1 つだけ出す（ストップ > 毒 > 攻撃が上がる。【仮】優先の並び）。
struct FEvsStatusMark
{
	FVector Location = FVector::ZeroVector;	// 印を置く位置（人物の頭上）
	EEvsStatusKind Kind = EEvsStatusKind::None;
};

namespace EvsStatusMark
{
	inline constexpr float AboveHeadCm = 40.f;			// 【仮】人物の高さの上、これだけ離して置く
	inline constexpr float DefaultHeightCm = 180.f;		// 見た目の形が決まっていない人物の高さ
	// いまかかっている状態（残り時間が尽きたものは数えない）。
	inline void Scan(const FEvsStatusFragment& Status, bool& bStop, bool& bPoison, bool& bAttackUp)
	{
		bStop = Status.bStopped;
		bPoison = false;
		bAttackUp = false;
		for (const FEvsStatusEffect& Effect : Status.Effects)
		{
			if (Effect.RemainingSec <= 0.f)
			{
				continue;
			}
			bPoison |= Effect.Kind == EEvsStatusKind::Poison;
			bAttackUp |= Effect.Kind == EEvsStatusKind::AttackUp;
			bStop |= Effect.Kind == EEvsStatusKind::Stop;
		}
	}
	// 印を出す状態（なければ None）。ストップ > 毒 > 攻撃が上がる。
	inline EEvsStatusKind Pick(const FEvsStatusFragment& Status)
	{
		bool bStop, bPoison, bAttackUp;
		Scan(Status, bStop, bPoison, bAttackUp);
		return bStop ? EEvsStatusKind::Stop : (bPoison ? EEvsStatusKind::Poison : (bAttackUp ? EEvsStatusKind::AttackUp : EEvsStatusKind::None));
	}
	// 印の色。毒＝紫、ストップ＝灰、攻撃が上がる＝赤（利用者の決定）。None は黒（出さない）。
	inline FLinearColor ColorOf(EEvsStatusKind Kind)
	{
		switch (Kind)
		{
		case EEvsStatusKind::Poison: return FLinearColor(0.55f, 0.10f, 0.85f);
		case EEvsStatusKind::Stop: return FLinearColor(0.55f, 0.55f, 0.58f);
		case EEvsStatusKind::AttackUp: return FLinearColor(0.95f, 0.10f, 0.08f);
		case EEvsStatusKind::DeathGaze: return FLinearColor::White;	// 目が光る前ぶれ
		case EEvsStatusKind::Charging: return FLinearColor(0.75f, 0.35f, 1.0f);	// 溜め（毒より明るい紫。手引き 01 の手順 3）
		default: return FLinearColor::Black;
		}
	}
	// 色だけに頼らない表示（利用者の決定 2026-12-06）：印の形。基本の形（Engine の BasicShapes）だけを使う。【仮】の割り当て。
	// 毒＝円錐、ストップ＝立方体、攻撃が上がる＝円柱、デスアイの前ぶれ＝球。形も色も、状態ごとに違う。
	enum class EMarkShape : uint8 { Sphere, Cube, Cylinder, Cone };
	inline EMarkShape ShapeOf(EEvsStatusKind Kind)
	{
		switch (Kind)
		{
		case EEvsStatusKind::Poison: return EMarkShape::Cone;
		case EEvsStatusKind::Stop: return EMarkShape::Cube;
		case EEvsStatusKind::AttackUp: return EMarkShape::Cylinder;
		default: return EMarkShape::Sphere;
		}
	}
	// 文字で示すときの記号（状態の名前の前に付ける）。毒＝▼、ストップ＝■、攻撃が上がる＝▲。【仮】
	inline const TCHAR* SymbolOf(EEvsStatusKind Kind)
	{
		switch (Kind)
		{
		case EEvsStatusKind::Poison: return TEXT("▼");
		case EEvsStatusKind::Stop: return TEXT("■");
		case EEvsStatusKind::AttackUp: return TEXT("▲");
		default: return TEXT("");
		}
	}
	// 画面の表示用の状態の名前（原作の呼び方）。
	inline const TCHAR* NameOf(EEvsStatusKind Kind)
	{
		switch (Kind)
		{
		case EEvsStatusKind::Poison: return TEXT("どく");
		case EEvsStatusKind::Stop: return TEXT("ストップ");
		case EEvsStatusKind::AttackUp: return TEXT("こうげきアップ");
		default: return TEXT("");
		}
	}
	// かかっている状態の名前を、優先の順に「・」でつなぐ（なければ空）。
	inline FString Names(const FEvsStatusFragment& Status)
	{
		bool bStop, bPoison, bAttackUp;
		Scan(Status, bStop, bPoison, bAttackUp);
		TArray<FString> Parts;
		if (bStop) { Parts.Add(NameOf(EEvsStatusKind::Stop)); }
		if (bPoison) { Parts.Add(NameOf(EEvsStatusKind::Poison)); }
		if (bAttackUp) { Parts.Add(NameOf(EEvsStatusKind::AttackUp)); }
		return FString::Join(Parts, TEXT("・"));
	}
	// 状態の名前の並び（「ストップ・どく（レクト）」）の、各名前の前に記号を付ける（色だけに頼らない表示）。知らない名前はそのまま。
	inline FString WithSymbols(const FString& Names)
	{
		static const EEvsStatusKind Kinds[] = { EEvsStatusKind::Stop, EEvsStatusKind::Poison, EEvsStatusKind::AttackUp };
		TArray<FString> Parts;
		Names.ParseIntoArray(Parts, TEXT("・"), true);
		for (FString& Part : Parts)
		{
			for (const EEvsStatusKind Kind : Kinds)
			{
				if (Part.StartsWith(NameOf(Kind)))
				{
					Part = FString(SymbolOf(Kind)) + Part;
					break;
				}
			}
		}
		return FString::Join(Parts, TEXT("・"));
	}
}

namespace EvsPoison
{
	// 毒の重さ（0 なら毒なし）。
	inline int32 Level(const FEvsStatusFragment& Status)
	{
		int32 Result = 0;
		for (const FEvsStatusEffect& Effect : Status.Effects)
		{
			if (Effect.Kind == EEvsStatusKind::Poison && Effect.RemainingSec > 0.f)
			{
				Result = FMath::Max(Result, FMath::Max(1, FMath::RoundToInt(Effect.Magnitude)));
			}
		}
		return Result;
	}
	// 毒の重さを Levels だけ下げ、0 になったら消す。下げた段の数を返す。
	inline int32 Cure(FEvsStatusFragment& Status, int32 Levels)
	{
		int32 Cured = 0;
		for (FEvsStatusEffect& Effect : Status.Effects)
		{
			if (Effect.Kind != EEvsStatusKind::Poison || Effect.RemainingSec <= 0.f)
			{
				continue;
			}
			const int32 Current = FMath::Max(1, FMath::RoundToInt(Effect.Magnitude));
			const int32 Down = FMath::Clamp(Levels, 0, Current);
			Cured += Down;
			if (Current - Down <= 0)
			{
				Effect = FEvsStatusEffect();
			}
			else
			{
				Effect.Magnitude = static_cast<float>(Current - Down);
			}
		}
		return Cured;
	}
	// 毒の名前（DEC-228）。重さ 1〜7 の順に、ドヌイ・レクト・ミニサコ・ファナン・ソルバ・ランバ・シーサン。範囲外は空。
	inline const TCHAR* NameOf(int32 Level)
	{
		static const TCHAR* const Names[] = { TEXT("ドヌイ"), TEXT("レクト"), TEXT("ミニサコ"), TEXT("ファナン"), TEXT("ソルバ"), TEXT("ランバ"), TEXT("シーサン") };
		return (Level >= 1 && Level <= 7) ? Names[Level - 1] : TEXT("");
	}
	// 画面に出す毒の名前。ミニサコから軽くなって重さ 2 のときだけ「レクトコ」（原作の表示の癖）。
	inline FString DisplayName(int32 Level, bool bEasedFromThree)
	{
		return (Level == 2 && bEasedFromThree) ? FString(TEXT("レクトコ")) : FString(NameOf(Level));
	}
	// どくけしで重さを Levels だけ下げる。3 から 2 になったときだけ「レクトコ」の印を付け、そうでなければ外す。下げた段の数を返す。
	inline int32 CureByAntidote(FEvsStatusFragment& Status, int32 Levels)
	{
		const int32 Before = Level(Status);
		const int32 Cured = Cure(Status, Levels);
		Status.bPoisonEasedFromThree = (Before == 3 && Level(Status) == 2);
		return Cured;
	}
}

// 状態の名前（DEC-228 以後）。毒は「どく（ドヌイ）」のように重さの名前を付ける。ほかは EvsStatusMark::Names と同じ。
namespace EvsStatusMark
{
	inline FString NamesWithPoisonName(const FEvsStatusFragment& Status)
	{
		bool bStop, bPoison, bAttackUp;
		Scan(Status, bStop, bPoison, bAttackUp);
		TArray<FString> Parts;
		if (bStop) { Parts.Add(NameOf(EEvsStatusKind::Stop)); }
		if (bPoison)
		{
			const FString PoisonName = EvsPoison::DisplayName(EvsPoison::Level(Status), Status.bPoisonEasedFromThree);
			Parts.Add(PoisonName.IsEmpty() ? FString(NameOf(EEvsStatusKind::Poison)) : FString::Printf(TEXT("%s（%s）"), NameOf(EEvsStatusKind::Poison), *PoisonName));
		}
		if (bAttackUp) { Parts.Add(NameOf(EEvsStatusKind::AttackUp)); }
		return FString::Join(Parts, TEXT("・"));
	}
}

USTRUCT()
struct EVSMASS_API FEvsAttackStateFragment : public FMassFragment
{
	GENERATED_BODY()

	double NextAttackTime = 0.0;
	double LastAttackTime = -1.0;	// 最後に攻撃を出した時刻（見た目の動きに使う。DEC-391）
	double LastMeleeTime = -1.0;	// 最後に近くの攻撃を出した時刻（人の形の攻撃の動きに使う。弓・魔法・離れた所へ届く音の攻撃は含めない。DEC-345）
	int32 MeleeCount = 0;			// 近くの攻撃を出した回数（攻撃の動きを替えるのに使う）
	double LastHurtTime = -1.0;		// 最後に攻撃を受けて体力が減った時刻（食らいの動きに使う。毒は含めない）
	double NextHealTime = 0.0;	// 魔法の待ち時間は魔法ごと（FEvsSpellSlot::NextTime。DEC-213）
	// デスアイの即死（bDeathGaze の敵だけ使う）。GazeFireTime が 0 より大きい間が「前ぶれ」で、その時刻に GazeDir の正面を撃つ。
	double GazeNextTime = 0.0;	// 次に前ぶれを始められる時刻
	double GazeFireTime = 0.0;	// 前ぶれの終わる（即死を試す）時刻。0 なら前ぶれ中でない
	// 荷電粒子砲（bParticleBeam の敵だけ使う。DEC-421）。BeamStartTime が 0 以上の間は、溜めか照射か戻りの途中で、動かない。
	double BeamStartTime = -1.0;
	double BeamNextTime = 0.0;	// 次に溜め始められる時刻
	int32 BeamPulsesDone = 0;	// 今回の照射で当てた回数
	FVector2D BeamDir = FVector2D(1.0, 0.0);	// 溜めの始まりに決めた向き（水平・長さ 1）
	FVector2D GazeDir = FVector2D(1.0, 0.0);	// 前ぶれを始めたときの、狙う相手への向き（水平・長さ 1）
	// 霧の終わる時刻（倒せない人物が体力 0 になったあと。DEC-365）。この時刻までは攻撃も被害も受けず、狙われず、見えない。0 なら霧でない。
	double MistUntil = 0.0;
	// 溜めの撃つ時刻（溜めの長さ ChargeSec を使う人物だけ。手引き 01 の手順 3）。0 なら溜めていない。
	double ChargeFireTime = 0.0;
};

// 敵ごとの性質（仕様書 05.07.04。計算は EvsMonsterTraits.h）。ふつうの人物は既定の値のままで、何も変わらない。
USTRUCT()
struct EVSMASS_API FEvsTraitFragment : public FMassFragment
{
	GENERATED_BODY()

	FVector Home = FVector::ZeroVector;		// 持ち場（生まれた場所）
	float LeashCm = 0.f;					// 持ち場から追う距離の上限（0 なら制限なし。ガールデン）
	// まだ気づいていない間の、気づく距離（DEC-397(6)）。0 ならふつうの敵。相手に気づくか傷を負うと 0 になり、あとは種類の気づく距離で動く。
	float UnawareAggroCm = 0.f;
	float AggroKeepScale = 1.f;				// 一度気づいた相手を見失う距離の倍率（アイスナイト）
	float StillAggroScale = 1.f;			// 止まっている相手に気づく距離の倍率（ビッグマウス）
	float HiddenRevealCm = 0.f;				// 0 より大きければ、相手がこの距離まで近づくまで隠れている（サンドマン・サンドワーム）
	bool bRevealed = true;					// 隠れていない（または現れた）。false の間は見えず、動かず、狙われず、攻撃もしない
	bool bStationary = false;				// 動かない（トリフィド）。届く距離に来た者だけを攻撃する
	float DefenseEffectScale = 1.f;			// この人の攻撃が、相手の守りをどれだけ効かせるか（アイアンフィスト 0.5）
	float BackDamageScale = 1.f;			// 後ろから攻撃されたときに受ける被害の倍率（ロックマン）
	bool bSonic = false;					// 離れた所へ届く音の攻撃（弾を飛ばさず、その場で届く。ボーンヘッド）
	float SpellStartCm = 0.f;				// 魔法を唱え始める距離（0 なら制限なし。フレイヤ）
	// 動いている者かを知るための、前のフレームの位置（SpatialHash の処理が書く）。
	FVector LastLocation = FVector::ZeroVector;
	bool bHasLastLocation = false;
	double MovingUntil = 0.0;
};

USTRUCT()
struct EVSMASS_API FEvsTargetFragment : public FMassFragment
{
	GENERATED_BODY()

	FMassEntityHandle Target;
	FVector TargetLocation = FVector::ZeroVector;
	float TargetDefense = 0.f;
	float DistanceCm = 0.f;		// 体の端から端までの距離
	double NextSearchTime = 0.0;
	bool bHasTarget = false;
};

// 行動の判断に使う値。感知の処理が埋め、行動ブロックの評価が読む。
USTRUCT()
struct EVSMASS_API FEvsPerceptionFragment : public FMassFragment
{
	GENERATED_BODY()

	float EnemyDistanceCm = 0.f;
	float SelfHpPct = 100.f;
	float WeakestAllyHpPct = 100.f;
	bool bHasEnemy = false;
	// いちばん弱った味方（体力が満たんでない人だけ）。回復の行動が向かう先。
	FMassEntityHandle WeakestAlly;
	FVector WeakestAllyLocation = FVector::ZeroVector;
	float WeakestAllyDistanceCm = 0.f;	// 体の端から端までの距離
	bool bHasWeakAlly = false;
	// いちばん近い敵（狙う相手とは別。「いちばん弱った敵を攻撃」の間も、敵が近いか・下がる向きはこちらで決める。DEC-196）。
	FMassEntityHandle NearestEnemy;
	FVector NearestEnemyLocation = FVector::ZeroVector;
	int32 NearestEnemyTypeIndex = INDEX_NONE;
	int32 EnemiesNear = 0;		// 10m 以内の敵の数（探すときに数える）
	float SelfMpPct = -1.f;		// 自分の MP の割合。MP を持たない人は -1
	// 毒にかかった、いちばん近い味方（治療の行動が向かう先。DEC-202）。
	FMassEntityHandle AfflictedAlly;
	FVector AfflictedAllyLocation = FVector::ZeroVector;
	float AfflictedAllyDistanceCm = 0.f;	// 体の端から端までの距離
	bool bHasAfflictedAlly = false;
	int32 UnbuffedAlliesNear = 0;	// 強める範囲にいる、強化のかかっていない味方の数（自分を含む）
};

USTRUCT()
struct EVSMASS_API FEvsBehaviorFragment : public FMassFragment
{
	GENERATED_BODY()

	int32 ProgramIndex = 0;
	int32 BlockId = -1;		// 選んだブロックの ID（編集画面に「いま動いているブロック」を出すため）
	EEvsAction Action = EEvsAction::None;
	FName Spell;			// 「魔法を使う」で選んだ魔法（空なら自動。DEC-213）
};

USTRUCT()
struct EVSMASS_API FEvsMoveFragment : public FMassFragment
{
	GENERATED_BODY()

	FVector Velocity = FVector::ZeroVector;
	// 守りの構え（DEC-365・366）：号令「守れ」の輪の位置から 100cm 以内にいる間だけ true。
	bool bGuarding = false;
};

// 位置をアクターが決める印（主人公）。移動・攻撃・表示の処理から除く。
USTRUCT()
struct EVSMASS_API FEvsActorDrivenTag : public FMassTag
{
	GENERATED_BODY()
};
