#pragma once

#include "CoreMinimal.h"
#include "EvsMassTypes.h"
#include "EvsBehavior.h"
#include "EvsGameTypes.generated.h"

ELVATONSAGA_API DECLARE_LOG_CATEGORY_EXTERN(LogEvsGame, Log, All);

// ゲームの決まりごとで使うデータの型。GameData/*.json と保存データの形でもある。
// 決まりごとは、ここと EvsGameRules の素の構造体・関数に書き、サブシステムは薄く包むだけにする
// （ワールドなしの自動試験で確かめられるようにするため）。

// ---------------- マスターデータ ----------------

UENUM()
enum class EEvsItemKind : uint8
{
	Consumable,	// 消耗品
	Weapon,		// 剣（武器の欄。主人公と一般の仲間。DEC-174）
	Armor,		// 鎧
	Accessory,	// 装飾品（DEC-174 で欄をなくした。古いデータの読み込みのためだけに残す）
	KeyItem,	// 貴重品
	Staff,		// 杖（武器の欄。神官と魔導師）
	Bow,		// 弓（弓の欄。一般の仲間。剣と同時に持てる）
	Shield,		// 盾（誰でも）
	Helmet,		// 兜
	Ball,		// たま（戦闘のコマンドの「たま」で敵へ投げる消耗品。DEC-223）
};

// 職業（DEC-174）。持てる装備を分ける。原作の主人公・一般の人・神官・魔導師。
UENUM()
enum class EEvsJob : uint8
{
	Commoner,	// 一般の仲間（剣と弓）
	Hero,		// 主人公（剣）
	Priest,		// 神官（杖）
	Mage,		// 魔導師（杖）
};

USTRUCT()
struct ELVATONSAGA_API FEvsItemDef
{
	GENERATED_BODY()

	UPROPERTY() FName Id;
	UPROPERTY() FString Name;
	UPROPERTY() EEvsItemKind Kind = EEvsItemKind::Consumable;
	UPROPERTY() float HealAmount = 0.f;	// 消耗品：使うと回復する体力
	UPROPERTY() float MpRestore = 0.f;	// 消耗品：使うと回復する MP（クコの水。DEC-177）
	UPROPERTY() int32 CurePoison = 0;	// 消耗品：使うと全員の毒の重さをこの段だけ下げる（どくけし。DEC-209）
	UPROPERTY() float BallDamage = 0.f;	// たま：投げて当たったときの被害の元（【仮】。DEC-223）
	UPROPERTY() bool BallIgnoresDefense = false;	// たま：敵の守りを引かない（けむりだま。【仮】）
	UPROPERTY() EEvsElement BallElement = EEvsElement::None;	// たま：属性（スレトのつめ＝火。敵のその属性の耐性の倍率が被害に掛かる。DEC-305）
	UPROPERTY() float EvilMultiplier = 1.f;	// たま：邪悪の印のある敵への被害の倍率（ボアのたね 3。1 ならふつう。DEC-229）
	UPROPERTY() float CharmDamage = 0.f;	// まもりふだ：戦闘のコマンド「たから」で使う大技の被害（【仮】。守りを引かない固定の被害。0 なら大技を持たない。DEC-229 の (14)）
	UPROPERTY() float CharmRadiusM = 0.f;	// まもりふだ：大技が届く、主人公の周りの半径（m。【仮】）
	UPROPERTY() bool CharmDaily = false;	// 星のまもりふだ：使っても無くならず、ゲームの中の 1 日に 1 回だけ使える（DEC-412(4)）
	UPROPERTY() bool KeepWhenOpening = false;	// 貴重品：鍵穴の扉を開けても減らない（あんこくのしょ。DEC-371(4)）。ほかの鍵は 1 つ減る
	// 防具：付けている人が受ける火・氷・水の被害の倍率（ウロコのよろい 0.75。1 ならふつう。DEC-417(3)・418）。
	UPROPERTY() float FireTakenScale = 1.f;
	UPROPERTY() float IceTakenScale = 1.f;
	UPROPERTY() float WaterTakenScale = 1.f;
	UPROPERTY() float AquaticMultiplier = 1.f;	// 武器：水の魔物への近接と体当たりの被害の倍率（トライデント 1.5。DEC-417(2)）
	// しおかぜのふえ：効く秒数（0 なら笛ではない）、海からの距離の上限（m）、敵の気づく距離の倍率（DEC-417(1)。値は【仮】）。
	UPROPERTY() float SeaQuietSec = 0.f;
	UPROPERTY() float SeaQuietRangeM = 0.f;
	UPROPERTY() float SeaQuietNoticeScale = 1.f;
	UPROPERTY() float AgilityBonus = 0.f;	// 装備品：付けると足される速さ（すばやさ。DEC-213）
	UPROPERTY() bool GazeProof = false;	// 防具：付けている人にデスゲイズの即死の目が効かない（せいなるマント。確率ではなく必ず防ぐ。分裂した目の弾は防がない）
	UPROPERTY() int32 Price = 0;
	// 装備品：付けると足される能力（仕様書 10.08）。原作の品は原作の値（DEC-220）。仮の品（古びた剣など）は仮。
	UPROPERTY() float AttackBonus = 0.f;
	UPROPERTY() float DefenseBonus = 0.f;
	UPROPERTY() float MaxHpBonus = 0.f;
	// 弓：届く距離（m）。弓を付けると、遠くの攻撃はこの距離と弓の強さになる（DEC-174）。
	UPROPERTY() float RangeM = 0.f;
	// 鎧・兜・盾：持てる職業。空なら誰でも（DEC-174。原作では鎧と兜は人ごとに違う）。
	UPROPERTY() TArray<EEvsJob> Jobs;
	// まきもの（消耗品）：使うと覚える魔法（spells.json の id。DEC-224）。空なら、まきものではない。
	// 覚えられる職業は Jobs で決める（空なら誰でも）。
	UPROPERTY() FName LearnSpell;
	// 移動の魔法の品（フライ。原作の ROM どおり、拾うとパーティー全体の印が立ち、誰でも唱えられる。DEC-229 の (4)）：その魔法の移動の種類（"Fly"）。空なら、移動の魔法の品ではない。
	// 持ち物には残り、持ち物の画面で選ぶと唱える（選ぶ画面を出す）。売れない（値段 0）。
	UPROPERTY() FName GrantsTravel;
};

// 戦闘の「はなす」の台詞（DEC-176。GameData/battle_talk.json）。
USTRUCT()
struct ELVATONSAGA_API FEvsTalkSpecial
{
	GENERATED_BODY()
	UPROPERTY() FString Speaker;	// 決まった敵の表示名（話す相手の名前と同じなら、この台詞を出す。DEC-230）。原作の「親の仇」の台詞は、ザルマに結び付ける（DEC-347）
	UPROPERTY() FString Line;
};

USTRUCT()
struct ELVATONSAGA_API FEvsBattleTalkFile
{
	GENERATED_BODY()
	UPROPERTY() TArray<FString> Common;				// 誰に話しても出る意味のない言葉
	UPROPERTY() TArray<FEvsTalkSpecial> Special;	// 決まった敵の意味のある台詞（名前が合う敵に話すと出る。DEC-230）
};

USTRUCT()
struct ELVATONSAGA_API FEvsItemFile
{
	GENERATED_BODY()
	UPROPERTY() TArray<FEvsItemDef> Items;
};

// 単位の種類（仲間の役割ごと、敵の種類ごとの能力）。長さは m。
// 魔法の定義（GameData/spells.json。DEC-213）。【仮】値は原作の魔法の表（DEC-199）が届くまでの仮。
USTRUCT()
struct ELVATONSAGA_API FEvsSpellDef
{
	GENERATED_BODY()

	UPROPERTY() FName Id;
	UPROPERTY() FString Name;		// 原作の名前（例：フレア）
	UPROPERTY() float Power = 0.f;	// 威力の倍率（攻撃にかける。0 なら被害の無い魔法）
	UPROPERTY() float RadiusM = 1.f;
	UPROPERTY() float RangeM = 14.f;
	UPROPERTY() float CooldownSec = 3.f;
	UPROPERTY() EEvsElement Element = EEvsElement::None;
	UPROPERTY() EEvsStatusKind Status = EEvsStatusKind::None;
	UPROPERTY() float StatusSec = 0.f;
	UPROPERTY() float StatusMagnitude = 0.f;
	UPROPERTY() float MpCost = 0.f;
	// 移動の魔法（フライ）なら "Fly"。戦闘では使わないので、魔法の枠にも行動の選び肢にも入れない（DEC-229 の (4)）。空なら戦闘の魔法。
	UPROPERTY() FName Travel;
};

USTRUCT()
struct ELVATONSAGA_API FEvsSpellFile
{
	GENERATED_BODY()
	UPROPERTY() TArray<FEvsSpellDef> Spells;
};

USTRUCT()
struct ELVATONSAGA_API FEvsUnitTypeDef
{
	GENERATED_BODY()

	UPROPERTY() FName Id;
	UPROPERTY() FString Name;
	UPROPERTY() EEvsTeam Team = EEvsTeam::Enemy;
	UPROPERTY() float MaxHp = 100.f;
	UPROPERTY() float Attack = 10.f;
	UPROPERTY() float Defense = 0.f;
	UPROPERTY() float Agility = 0.f;	// 速さ（すばやさ。DEC-213）：高いと、近接・矢・体当たりが外れることがある
	// 決まった人物の種類（原作の仲間・傭兵。DEC-213）。役割の候補には出さず、同じ行動プログラムの役割の型を、その人の役割とみなす。
	UPROPERTY() bool Character = false;
	// 持っている魔法（spells.json の id。8 つまで。DEC-213・218）。空なら、上の spell* の欄の 1 つの魔法（前の書き方）。
	UPROPERTY() TArray<FName> Spells;
	UPROPERTY() float RangeM = 1.5f;
	UPROPERTY() float IntervalSec = 1.f;
	UPROPERTY() float SpeedM = 4.5f;
	UPROPERTY() float RadiusM = 0.4f;
	UPROPERTY() float AggroM = 40.f;
	UPROPERTY() int32 ExpReward = 0;
	UPROPERTY() int32 GoldReward = 0;
	UPROPERTY() float HealPower = 0.f;		// 1 回の回復の量（0 なら回復しない。仮の値）
	UPROPERTY() float HealCooldownSec = 3.f;	// 回復の待ち時間（DEC-105）
	UPROPERTY() float ResistFire = 1.f;		// 火の被害の倍率（耐性。仮の値）
	UPROPERTY() float ResistIce = 1.f;		// 氷の被害の倍率（耐性。仮の値）
	UPROPERTY() float ResistMagic = 1.f;	// 魔法の被害の倍率（属性の倍率と両方かかる。いまは全員 1。DEC-379(6)(7)）
	// 魔法（仕様書 07.04、DEC-104・105）。SpellPower が 0 なら魔法を使わない。値は仮。
	UPROPERTY() float SpellPower = 0.f;
	UPROPERTY() float SpellRadiusM = 3.f;
	UPROPERTY() float SpellRangeM = 15.f;
	UPROPERTY() float SpellCooldownSec = 6.f;
	UPROPERTY() EEvsElement SpellElement = EEvsElement::None;
	UPROPERTY() EEvsStatusKind SpellStatus = EEvsStatusKind::None;
	UPROPERTY() float SpellStatusSec = 0.f;
	UPROPERTY() float SpellStatusMagnitude = 0.f;
	UPROPERTY() float MaxMp = 0.f;			// MP（魔導師と神官。DEC-177）。【暫定】値は仮
	UPROPERTY() float SpellMpCost = 0.f;
	UPROPERTY() FString SpellName;			// 魔法の名前（原作の名前。例：フレア）
	UPROPERTY() FString Behavior;	// 行動プログラムの名前
	UPROPERTY() EEvsJob Job = EEvsJob::Commoner;	// 職業（DEC-174）。持てる装備を分ける
	// 原作の図鑑から取り込んだ値（DEC-178。Tools/import_monsters.py）。戦闘で使う HP は maxHp（原作の値を仮に縮めた値）。
	UPROPERTY() int32 OriginalHp = 0;
	UPROPERTY() int32 OriginalExp = 0;
	UPROPERTY() FString DropItem;		// お宝の品（図鑑の名前。品物の名前と字が違う物がある）
	UPROPERTY() FName DropItemId;		// お宝の品の ID（items.json の id。空なら落とさない。倒すと確率 EvsDrop::Chance で落とす）
	UPROPERTY() int32 PoisonLevel = 0;	// 攻撃が当たると付ける毒の重さ（0 なら毒なし。DEC-209）
	UPROPERTY() float DamageTakenScale = 1.f;	// 受ける被害の倍率（0 なら無敵。ラゴンの影。DEC-230）。けむりだまだけは通る
	UPROPERTY() bool Unkillable = false;		// 倒せない（体力が 0 になると霧になって戻る。ラゴンの影。DEC-365）
	UPROPERTY() bool StatusImmune = false;		// 状態異常（毒・ストップ）と即死が効かない（ラゴンの影。DEC-365）
	UPROPERTY() float ChargeSec = 0.f;			// 溜めの長さ（0 なら溜めない。手引き 01 の手順 3）
	UPROPERTY() float HitMaxHpRatio = 0.f;		// 1 撃の被害を、受けた者の最大体力の割合で出す（0 ならふつうの式。手順 3）
	UPROPERTY() bool DeathGaze = false;	// 即死の目（デスアイ。目が光って 2 秒後に、正面 10m の相手が即死する。説明書の伝承 0 章の (2)）
	UPROPERTY() bool ParticleBeam = false;	// 荷電粒子砲（エレメンタルだけ。溜めのあと、正面へ貫く光線を撃つ。DEC-421）
	UPROPERTY() bool Aquatic = false;	// 水の魔物の印（トライデントが強く効く。DEC-417(2)。取り込みの台本 Tools/import_monsters.py にも同じ一覧がある）
	UPROPERTY() bool Boss = false;		// ボスの印（しおかぜのふえが効かない。DEC-417(1)）
	UPROPERTY() bool Evil = false;		// 邪悪の印（魔のものとゾーンの手下のボス。ボアのたねが強く効く。DEC-229・230）
	// 説明書にある敵の性質（仕様書 05.07.04、説明書の伝承 0 章の (13)。値は【仮】。既定の値はふつうの人物）。
	UPROPERTY() float WalkSpeedScale = 1.f;		// 歩く速さの倍率（ラドック 1.4・モルタロ 0.7）
	UPROPERTY() float IntervalScale = 1.f;		// 攻撃の間隔の倍率（モルタロ 0.8・サイクロプス 2）
	UPROPERTY() float DealtDamageScale = 1.f;	// 与える被害の倍率（サイクロプス 1.8）。攻撃の強さに掛ける
	UPROPERTY() float AggroKeepScale = 1.f;		// 一度気づいた相手を見失う距離の倍率（アイスナイト 1.5。気づく距離は aggroM）
	UPROPERTY() float LeashM = 0.f;				// 持ち場から追う距離の上限（0 なら制限なし。ガールデン 20m）
	UPROPERTY() float HiddenRevealM = 0.f;		// 相手がこの距離まで近づくまで隠れて待つ（サンドマン 5m・サンドワーム 2m）
	UPROPERTY() bool Stationary = false;		// 動かず、届く距離に来た者だけを攻撃する（トリフィド）
	UPROPERTY() float StillAggroScale = 1.f;	// 止まっている相手に気づく距離の倍率（ビッグマウス 0.5）
	UPROPERTY() float DefenseEffectScale = 1.f;	// 相手の守りを効かせる割合（アイアンフィスト 0.5）
	UPROPERTY() float BackDamageScale = 1.f;	// 後ろから攻撃されたときに受ける被害の倍率（ロックマン 1.5）
	UPROPERTY() float SoundRangeM = 0.f;		// 離れた所へ届く音の攻撃の距離（0 なら無し。ボーンヘッド 8m）
	UPROPERTY() float EyeShotRangeM = 0.f;		// 分裂した目の弾が届く距離（0 なら無し。デスアイ 9m【仮】。遠距離＝矢と同じ仕組みで飛ぶ）
	UPROPERTY() float EyeShotDamageScale = 1.f;	// 目の弾の攻撃力の倍率（体当たりの攻撃力に掛ける。デスアイ 0.5【仮】）
	UPROPERTY() int32 PackMin = 0;				// 群れで出す数の下限（イルガルーン 8）
	UPROPERTY() int32 PackMax = 0;				// 群れで出す数の上限（0 なら群れでない。イルガルーン 12）
	UPROPERTY() float SpellStartM = 0.f;		// 魔法を唱え始める距離（0 なら制限なし。フレイヤ 6m）
	UPROPERTY() float SpellAttack = 0.f;		// 魔法だけに使う強さ（0 なら attack を使う。アグーラ。DEC-442）
	UPROPERTY() float SpellIntervalSec = 0.f;	// 魔法を撃つ間隔（0 なら spells.json の待ち時間を使う。アグーラ。DEC-442）
	UPROPERTY() int32 BookNo = 0;		// 図鑑の番号
	UPROPERTY() FName DefeatFlag;		// 倒すと立つ進行の印。立ったら二度と出ない（星の巨人。DEC-485）。空ならふつうの敵
	// 仮の見た目（DEC-178）。VisualShape が空なら、陣営の円柱やマネキンで描く。Cube・Sphere・Cylinder・Cone。
	UPROPERTY() FString VisualShape;
	UPROPERTY() FLinearColor VisualColor = FLinearColor::White;
	UPROPERTY() float VisualScale = 1.f;
	// 専用のモデル（DEC-391）：骨付きモデルか Niagara の場所と、大きさ 1 での高さ（m）。空なら VisualShape の仮の形で描く。
	UPROPERTY() FString VisualModel;
	UPROPERTY() float VisualModelHeightM = 1.f;
};

USTRUCT()
struct ELVATONSAGA_API FEvsUnitTypeFile
{
	GENERATED_BODY()
	UPROPERTY() TArray<FEvsUnitTypeDef> Types;
};

USTRUCT()
struct ELVATONSAGA_API FEvsPersonDef
{
	GENERATED_BODY()

	UPROPERTY() int32 PersonId = 0;
	UPROPERTY() FString Name;
	UPROPERTY() FName UnitType;
	UPROPERTY() FString Role;
	UPROPERTY() bool Protagonist = false;
	// レベル（DEC-172・213）。主人公は 0 から始まる。物語の仲間は育たず、能力は種類の値（原作の表）で固定なので、レベルは強さに効かない。無ければ 0。
	UPROPERTY() int32 Level = 0;
	// 始めから仲間か。false の人は、雇い場で雇うと仲間になる（仕様書 12.05）。
	UPROPERTY() bool InitiallyJoined = true;
	// 酒場の窓に出す、雇う前の台詞（DEC-415）。空なら出さない。
	UPROPERTY() FString HireLine;
	// 傭兵の値段は人ごとには持たない。雇うときに値段の段（FEvsMercRankDef の HirePrice）を選ぶ（原作どおり）。
	// 初期装備（DEC-220）。名簿に加えたとき、この品を付けた状態にする。空なら何も付けない。
	UPROPERTY() FName Weapon;
	UPROPERTY() FName Bow;
	UPROPERTY() FName Shield;
	UPROPERTY() FName Armor;
	UPROPERTY() FName Helmet;
};

USTRUCT()
struct ELVATONSAGA_API FEvsPeopleFile
{
	GENERATED_BODY()
	UPROPERTY() TArray<FEvsPersonDef> People;
};

// 傭兵の階級の表（GameData/mercenary_ranks.json。原作の ROM の値。ExternalData/original/rom_mercenaries.json の写し）。
// 階級は経験値で決まり、MinExp 以上で上がる。雇えるのは HirePrice が 1 以上の階級（1〜5）で、雇うとその階級・HireStartExp から始まる。
// 体力・強さ・守り・速さは階級ごとに決まった値で、倍率ではない。
USTRUCT()
struct ELVATONSAGA_API FEvsMercRankDef
{
	GENERATED_BODY()

	UPROPERTY() int32 Rank = 1;
	UPROPERTY() FString Name;
	UPROPERTY() int32 HirePrice = 0;		// 0 なら雇えない階級
	UPROPERTY() int32 HireStartExp = 0;	// 雇ったときの始めの経験値
	UPROPERTY() int32 MinExp = 0;		// この階級になる最小の経験値
	UPROPERTY() float Hp = 0.f;
	UPROPERTY() float Strength = 0.f;
	UPROPERTY() float Defense = 0.f;
	UPROPERTY() float Agility = 0.f;
};

USTRUCT()
struct ELVATONSAGA_API FEvsMercRankFile
{
	GENERATED_BODY()
	UPROPERTY() int32 ExpCap = 0;	// 傭兵の経験値の上限
	UPROPERTY() TArray<FEvsMercRankDef> Ranks;
};

// 主人公の必要経験値の表（GameData/hero_level.json。原作の ROM の値）。LevelFirstExp[i] は、レベル i + 1 になる最小の累計経験値（レベル 0 は 0〜）。
USTRUCT()
struct ELVATONSAGA_API FEvsHeroLevelFile
{
	GENERATED_BODY()
	UPROPERTY() TArray<int32> LevelFirstExp;
};

// 成長の表（マスターデータから読む。成長の決まり EvsGrowth は、この表を渡されて計算する。コードに数は書かない）。
struct FEvsGrowthTable
{
	TArray<int32> HeroLevelFirstExp;	// 200 個（レベル 1〜200 になる最小の累計経験値）
	int32 MercExpCap = 0;
	TArray<FEvsMercRankDef> MercRanks;	// 階級 1〜10
};

UENUM()
enum class EEvsQuestKind : uint8
{
	KillCount,	// 指定の種類の敵を指定の数だけ倒す
	Collect,	// 品物を指定の数だけ持つ（報告のときに渡す）
	Reach,		// 決めた場所の円の中へ入る
	Talk,		// 決めた人に話しかける
	Escort,		// 決めた人を連れて、決めた場所の円の中へ入る（失敗はない。DEC-183）
};

USTRUCT()
struct ELVATONSAGA_API FEvsQuestDef
{
	GENERATED_BODY()

	UPROPERTY() FName Id;
	UPROPERTY() FString Title;
	UPROPERTY() FString Description;
	UPROPERTY() EEvsQuestKind Kind = EEvsQuestKind::KillCount;
	UPROPERTY() FName TargetUnitType;	// 空ならどの敵でも数える
	UPROPERTY() int32 TargetCount = 1;
	UPROPERTY() int32 RewardGold = 0;
	UPROPERTY() FName RewardItem;
	UPROPERTY() int32 RewardItemCount = 0;
	UPROPERTY() int32 RewardExp = 0;
	// 依頼人を置かないクエストだけが使う（いまは使っていない）。依頼人がいるクエストは、依頼人に話して受ける（DEC-183）。
	UPROPERTY() bool AutoAccept = false;
	// 依頼人（話せる人の ID）。話すと受けるかを聞き、目標を果たした後に話すと報酬を渡す。
	UPROPERTY() FName Giver;
	// 前提のクエスト。これの報酬を受け取るまで、依頼は出ない（13.07）。
	UPROPERTY() FName RequiresQuest;
	UPROPERTY() FName TargetItem;					// 集める：品物
	UPROPERTY() FName TargetTalker;					// 話す：相手。護衛：連れて行く人
	UPROPERTY() FVector2D TargetLocation = FVector2D::ZeroVector;	// たどり着く・護衛：場所（m。場面の中心から）
	UPROPERTY() float TargetRadiusM = 5.f;
};

USTRUCT()
struct ELVATONSAGA_API FEvsQuestFile
{
	GENERATED_BODY()
	UPROPERTY() TArray<FEvsQuestDef> Quests;
};

USTRUCT()
struct ELVATONSAGA_API FEvsEnemyGroupDef
{
	GENERATED_BODY()

	UPROPERTY() FName UnitType;
	UPROPERTY() int32 Count = 1;
	UPROPERTY() FVector2D Center = FVector2D::ZeroVector;	// m
	UPROPERTY() float SpreadM = 10.f;
};

// 宝箱の中身の 1 行（品と個数）。
USTRUCT()
struct ELVATONSAGA_API FEvsChestEntry
{
	GENERATED_BODY()

	UPROPERTY() FName Item;
	UPROPERTY() int32 Count = 1;
};

// 宝箱（仕様書 11.06、DEC-246）。中身は決まった品だけで、くじは使わない。鍵は無く、調べれば開く。ただし、ボスを倒すまで開かない箱がある（DEC-398）。
// 中身は items（何行でもよい）か、1 行だけなら item と count で書く。items があれば item と count は使わない。
// Id はワールドの中で変えない名前で、開けた記録（進行の印）はこの名前で持つ。
USTRUCT()
struct ELVATONSAGA_API FEvsChestDef
{
	GENERATED_BODY()

	UPROPERTY() FName Id;
	UPROPERTY() FString Town;	// 世界の町の ID（例 TWN-000008）。書いてあれば、Location はその町の中心からのずれ。町が無い世界では出さない（DEC-453）
	UPROPERTY() FVector2D Location = FVector2D::ZeroVector;	// m
	UPROPERTY() FName Item;
	UPROPERTY() int32 Count = 1;
	UPROPERTY() TArray<FEvsChestEntry> Items;
	UPROPERTY() FName OpenFlag;	// この印が立つまで開かない（DEC-398）。空なら初めから開く
};

// 町の施設（仕様書 12.02 店・12.04 宿・12.05 雇用）。【暫定】形だけ：近づいて調べると、決まった1つの操作をする。
UENUM()
enum class EEvsServiceKind : uint8
{
	Shop,		// 店：並びの先頭から、お金の足りる物を1つ買う
	Inn,		// 宿：お金を払うと、全員が全回復する（戦闘不能の仲間は戻らない。DEC-174）
	Recruiter,	// 雇い場：まだ仲間でない人を1人、傭兵として雇う
	Guild,		// マジックギルド：1 人あたりの値段を払い、戦闘不能の仲間を生き返らせる（原作どおり。DEC-174）。記録もできる（DEC-186）
	SoulVault,	// たましいのほかんじょ：記録する（原作どおり。手で記録できるのはこことギルドだけ。DEC-186）
	Spring,		// いずみ：触れると同行中の全員の体力が全快する。毒と MP は戻らない（DEC-229 の (11)）
	CharmPriest,	// 札の神官：まもりふだを持っていなければ 1 枚くれる。何度でも（原作のラムルーン神殿のカロン。DEC-298）
	Fortune,	// 酒場の占い師：お金を払うと、次の手順の目的と行き先の町を教える（DEC-347(14)・371(2)）
	Pier,		// 桟橋：せいなるふねを持っていれば、桟橋のある別の町へ一行で移る（DEC-372(3)・376(5)(6)）
	TavernHire,	// 酒場で傭兵を雇う（DEC-415）
};

// 桟橋の置き場所（手引き 22。DEC-487）。町の桟橋は towns.json の町の pier、町でない桟橋（ユリア島・輪の島々）は farPiers に書く。
USTRUCT()
struct ELVATONSAGA_API FEvsPierDef
{
	GENERATED_BODY()

	UPROPERTY() FVector2D Location = FVector2D::ZeroVector;	// 調べる所（m）。町の桟橋は広場の中心からのずれ、farPiers は世界の座標。歩いて着ける岸の上
	UPROPERTY() double YawDeg = 0.0;	// 水の方を指す向き（世界の X が 0 度、Y が 90 度）
	UPROPERTY() double WaterM = 0.0;	// 水面の高さ（m。海は 0、湖は 18）
	UPROPERTY() bool Drawn = true;		// 仮の石段・板・舟を出すか。偽は、レベルに桟橋の美術がある所（サイナスの舟着き場）
	// ここから下は farPiers だけが使う。
	UPROPERTY() FName Id;
	UPROPERTY() FString Name;	// 行き先の一覧に出す名前
	UPROPERTY() FString World;	// この桟橋のある世界（W1・W2）。ほかの世界では出さない
	UPROPERTY() FName Flag;		// この印が立つまで、行き先の一覧に出さない
};

USTRUCT()
struct ELVATONSAGA_API FEvsServiceDef
{
	GENERATED_BODY()

	UPROPERTY() FName Id;
	UPROPERTY() FString Name;
	UPROPERTY() EEvsServiceKind Kind = EEvsServiceKind::Shop;
	UPROPERTY() FVector2D Location = FVector2D::ZeroVector;	// m
	UPROPERTY() TArray<FName> Items;	// 店：売る物の並び
	// 店：この印が立つと、並びの後ろに足す品（DEC-397(4)）。印が空なら無し。
	UPROPERTY() FName AfterFlag;
	UPROPERTY() TArray<FName> AfterItems;
	UPROPERTY() int32 Price = 0;		// 宿：泊まる値段。ギルド：1 人を生き返らせる値段
	UPROPERTY() TArray<int32> People;	// 雇い場・酒場：雇える人の並び（人物ID）
	UPROPERTY() TArray<FVector2D> HireSpots;	// 雇い場：傭兵が立つ所（この施設からのずれ。m）。People の先頭から順に 1 人ずつ立つ。空なら立たない（DEC-447）
	// 魂の保管所：この保管所がある町の ID（世界の町の ID）。空なら、保管所の位置を含む町。どちらも町でなければ、町は登録できない（DEC-214）。
	UPROPERTY() FName Town;
	// 真なら、Location を「始めの町の広場の中心からのずれ（m）」として置く（世界のレベルに始めの町があるとき。無ければ、ふだんどおり場面の基準から）。
	// 仮の置き場所：町ができるまで、魂の保管所を始めの町の円の中へ置くのに使う（利用者の決定 2026-12-06。DEC-231 と同じ扱い）。
	UPROPERTY() bool AtStartTown = false;
	// 真なら、Location を「Town の町の広場の中心からのずれ（m）」として置く（町のデータ GameData/towns.json から作った施設。EvsTownData::Build）。
	UPROPERTY() bool AtTown = false;
	// 真なら、Location を世界の座標（m）として置く（町でない桟橋。DEC-487）。
	UPROPERTY() bool AtWorld = false;
	UPROPERTY() FEvsPierDef Pier;	// 桟橋だけ：向き・水面・行き先に出す条件（場所は Location を使う）
};

// 話せる人（仕様書 03 物語・14.10 会話）。置き場所と名前だけ。話すと何が起きるか（台詞・印・依頼）は
// イベントの JSON（GameData/events/*.event.json、start.who がこの人。DEC-291）に書く。
USTRUCT()
struct ELVATONSAGA_API FEvsTalkerDef
{
	GENERATED_BODY()

	UPROPERTY() FName Id;
	UPROPERTY() FString Name;
	UPROPERTY() FVector2D Location = FVector2D::ZeroVector;	// m
	// 空でなければ、この施設（いずみなど）のそばに立つ。Location はその施設からのずれ（m）。施設が無い世界では出さない（いずみの詩人。DEC-298）。
	UPROPERTY() FName NearService;
	// 空でなければ、世界のこの町（町の ID）の中心からのずれ（m）に立つ（物語の章の人。DEC-318）。その町が無い世界では出さない。
	UPROPERTY() FString Town;
	// 章の間だけいる人（DEC-320）：from の条件（chapter:<章>.<番号>。DEC-324 から物語の印 story.<印> も）が真になると現れ、until の条件が真になると消える。空なら制限なし。
	UPROPERTY() FString From;
	UPROPERTY() FString Until;
	// 見た目（DEC-321・323）：空なら人。"pin" は木組みの留め具（茶色の杭）、"well" は共同井戸（石の縁と、星の点のある水面）。"brazier"・"brazierlit" は石の火皿（火なし・火あり）。"spot" は何も出さず、レベルの美術にある物を調べる場所にする。話しかけると「調べる」。
	// "ferryboat" は地面に置いた渡し舟、"ferryboatfloat" は町を通る川に浮いた渡し舟（DEC-409）。
	UPROPERTY() FName Look;
	UPROPERTY() float YawDeg = 0.f;	// 置く向き（度）
	// 世界のダンジョン（キー）の中に立つ（DEC-324）。spot は "entrance"（入口のマス）・"mid"（入口と奥の中ほどの部屋）・"far"（いちばん奥の部屋）。
	// location はその点からのずれ（m）。そのダンジョンが無い世界では出さない。town とは一緒に書かない。
	UPROPERTY() FString Dungeon;
	UPROPERTY() FString Spot;
	// 雇い場に立つ傭兵の人物ID（DEC-447）。EvsServices::HireTalkers が入れる。JSON には書かない。0 なら傭兵ではない。
	int32 HirePerson = 0;
	// 決まった場所に立つ（DEC-488）。いまは "yuria_temple"（ユリア神殿の中心。GameData/yuria_island.json）だけ。無い世界では出さない。
	UPROPERTY() FName Place;
	// 0 でなければ、この人は仲間になる人（people.json の人物 ID。DEC-489）。名簿にいる間は、ここには立たない。
	UPROPERTY() int32 Person = 0;
};

// 最小のゲームの場面（GameData/scenario_minimal.json）。
// 仮の場面のダンジョン（利用者の決定 2026-12-08：出発点の近くに仮の洞窟）。並びは GameData/dungeons/<file> にあり、
// レベルエディターで WFC を使って作る（-run=EvsWorld -op=dungeon）。Entrance は入口のマスの中心を置く位置（m。基準の位置からのずれ）。
USTRUCT()
struct ELVATONSAGA_API FEvsScenarioDungeonDef
{
	GENERATED_BODY()

	UPROPERTY() FName Id;
	UPROPERTY() FString File;
	UPROPERTY() FVector2D Entrance = FVector2D::ZeroVector;
};

USTRUCT()
struct ELVATONSAGA_API FEvsScenarioDef
{
	GENERATED_BODY()

	UPROPERTY() FString Name;
	UPROPERTY() int64 TerrainSeed = 1;
	UPROPERTY() float TerrainSizeM = 800.f;
	UPROPERTY() float TerrainCellM = 4.f;
	UPROPERTY() FVector2D PlayerStart = FVector2D::ZeroVector;	// m（基準の位置からのずれ）
	// 遊ぶ世界（DEC-143）。レベルにこの世界の世界情報があれば、地形はレベルのものを使い、場面の位置は基準の町の広場からのずれとして置く。
	// 空なら、今までどおりコードで小さな地形を作り、原点を基準にする。
	UPROPERTY() FString WorldId;
	// 基準の町の ID。空なら、世界情報の「始めの町」。
	UPROPERTY() FString AnchorTown;
	UPROPERTY() TArray<FEvsEnemyGroupDef> EnemyGroups;
	UPROPERTY() TArray<FEvsChestDef> Chests;
	UPROPERTY() TArray<FEvsServiceDef> Services;
	UPROPERTY() TArray<FEvsTalkerDef> Talkers;
	UPROPERTY() TArray<FEvsScenarioDungeonDef> Dungeons;
};

// ---------------- 進行中の状態（保存の対象）----------------

USTRUCT()
struct ELVATONSAGA_API FEvsInventoryState
{
	GENERATED_BODY()

	UPROPERTY() TMap<FName, int32> Items;	// 品物の ID → 個数
	UPROPERTY() int32 Gold = 0;
};

UENUM()
enum class EEvsMemberState : uint8
{
	Active,	// 同行中
	Down,	// 戦闘不能
	Away,	// 一時離脱
};

USTRUCT()
struct ELVATONSAGA_API FEvsPartyMember
{
	GENERATED_BODY()

	UPROPERTY() int32 PersonId = 0;
	UPROPERTY() FString Name;
	UPROPERTY() FName UnitType;
	UPROPERTY() FString Role;
	UPROPERTY() int32 Level = 0;	// 主人公のレベル（0〜200。DEC-213）
	UPROPERTY() int32 Exp = 0;	// いまのレベルになってからの経験値
	UPROPERTY() EEvsMemberState State = EEvsMemberState::Active;
	UPROPERTY() bool Protagonist = false;
	// 装備の欄（仕様書 10.08）。空は NAME_None。【暫定】欄は武器・防具・装飾品の3つ。
	UPROPERTY() FName Weapon;
	UPROPERTY() FName Armor;
	UPROPERTY() FName Accessory;	// 古い保存の装飾品の欄（DEC-174 で欄をなくした。読み込むと持ち物へ戻す）
	UPROPERTY() FName Bow;
	UPROPERTY() FName Shield;
	UPROPERTY() FName Helmet;
	// この人だけの行動プログラムの名前。空なら役割（人物の種類）のプログラムを使う（決定記録 DEC-106・111）。
	UPROPERTY() FString BehaviorOverride;
	// 部隊（仕様書 06.07、DEC-171）：1〜4 の組。古い保存に無ければ 1 組。
	UPROPERTY() int32 Squad = 1;
	// この人だけの号令（仕様書 06.08、DEC-171）。bHasOrder が偽なら全体の号令に従う。古い保存に無ければ全体に従う。
	UPROPERTY() bool bHasOrder = false;
	UPROPERTY() EEvsPartyOrder Order = EEvsPartyOrder::Follow;
	// 傭兵（雇い場で雇った人。DEC-174）。倒れると名簿から外れ、雇い直す。古い保存に無ければ傭兵でない。
	UPROPERTY() bool bMercenary = false;
	// 傭兵の階級（1〜10）と、いまの階級になってからの経験値（原作どおり、戦うと上がる。DEC-174）。
	UPROPERTY() int32 Rank = 1;
	UPROPERTY() int32 RankExp = 0;
	// まきもので覚えた魔法（spells.json の id。覚えた順。DEC-224）。種類の魔法（unit_types の spells）に足して魔法の枠を作る。
	// 古い保存に無ければ空。
	UPROPERTY() TArray<FName> LearnedSpells;
	// 毒の重さ（0 なら毒なし。DEC-209）。戦闘の後も残るので、記録するときに書き、読み込んで人物を出したときに戻す。
	// 古い保存に無ければ 0（毒なし）。敵の毒は保存しない。
	UPROPERTY() int32 PoisonLevel = 0;
};

// 管理画面の一覧（仕様書 14.04、DEC-161・171）。選択は人物ID で持つ。
enum class EEvsPartySort : uint8
{
	Roster,	// 名簿の順
	Name,
	Level,	// 高い順
	Squad,
	Role,
	Count
};

USTRUCT()
struct ELVATONSAGA_API FEvsPartyRoster
{
	GENERATED_BODY()

	UPROPERTY() TArray<FEvsPartyMember> Members;
};

UENUM()
enum class EEvsQuestState : uint8
{
	Inactive,	// 未発生
	Active,		// 進行中
	Completed,	// 目標を果たした（依頼人への報告待ち。DEC-183）
	Rewarded,	// 報酬を受け取った
};

USTRUCT()
struct ELVATONSAGA_API FEvsQuestProgress
{
	GENERATED_BODY()

	UPROPERTY() FName Id;
	UPROPERTY() EEvsQuestState State = EEvsQuestState::Inactive;
	UPROPERTY() int32 Count = 0;
};

USTRUCT()
struct ELVATONSAGA_API FEvsQuestLog
{
	GENERATED_BODY()

	UPROPERTY() TArray<FEvsQuestProgress> Quests;
};

// 設定（仕様書 18.04・14.12。DEC-188）。記録の枠とは別に Saved/EvsSettings.json へ置く。
USTRUCT()
struct ELVATONSAGA_API FEvsSettings
{
	GENERATED_BODY()

	UPROPERTY() int32 Version = 1;
	UPROPERTY() int32 MasterVolume = 100;	// 0〜100（10 刻み）。UEvsAudioSubsystem が EvsAudio::Gain で全体 × 曲／効果音として使う
	UPROPERTY() int32 MusicVolume = 80;
	UPROPERTY() int32 SfxVolume = 80;
	UPROPERTY() int32 TextSize = 0;			// 0 ふつう・1 大きい・2 とても大きい
	UPROPERTY() int32 CameraSpeed = 100;	// 50〜200（%、10 刻み）
	UPROPERTY() bool bInvertY = false;		// マウスの上下を反対にする
	// 以下は古い設定のファイルに無い項目（読んだときは既定のまま。ファイルの版は変えない）。
	UPROPERTY() bool bSubtitles = false;	// 【仮】音の出来事を、お知らせの行に文字でも出す（既定は切る）
	UPROPERTY() int32 FlashReduce = 0;		// 【仮】画面の点滅・光の明滅の強さ：0 ふつう・1 弱める・2 止める
	UPROPERTY() int32 TalkSpeed = 1;		// 会話の文字の速さ：0 ゆっくり・1 ふつう・2 すぐ（DEC-291）
	// 変えたキー（操作の ID → キーの名前）。無い操作は既定のキー。
	UPROPERTY() TMap<FName, FName> Keys;
};

// 保存データ（Saved/SaveGames/<枠>.json）。
// 紙の地図に書いた丸 1 つ（DEC-205・374(5)）。世界の位置に付くので、地図の絵を焼き直しても同じ場所に残る。
USTRUCT()
struct ELVATONSAGA_API FEvsPaperMark
{
	GENERATED_BODY()

	UPROPERTY() FVector2D At = FVector2D::ZeroVector;	// 世界の位置（m）
	UPROPERTY() FString Note;							// ひとこと（空でもよい）
};

USTRUCT()
struct ELVATONSAGA_API FEvsSaveData
{
	GENERATED_BODY()

	UPROPERTY() int32 FormatVersion = 1;
	UPROPERTY() FString SavedAt;
	UPROPERTY() FVector PlayerLocation = FVector::ZeroVector;	// cm
	UPROPERTY() double PlayTimeSec = 0.0;
	UPROPERTY() FEvsPartyRoster Roster;
	UPROPERTY() FEvsInventoryState Inventory;
	UPROPERTY() FEvsQuestLog QuestLog;
	UPROPERTY() TArray<FName> Flags;	// 進行の印（開けた宝箱など）
	// 編集した行動プログラム（仕様書 14.07）。空なら GameData/behaviors.json のまま。
	UPROPERTY() TArray<FEvsBehaviorProgram> Behaviors;
	// ゲームの中の時刻（0〜24 時）と、何日目か（仕様書 04.11・04.12）。
	UPROPERTY() double TimeOfDayHours = 8.0;
	UPROPERTY() int32 DayIndex = 0;
	// 仲間全体への号令（仕様書 06.01.03「編成内容の保持」・06.08。DEC-160）。古い保存に無ければ追従。
	UPROPERTY() EEvsPartyOrder PartyOrder = EEvsPartyOrder::Follow;
	// 物語の章といまの手順（0 から。DEC-318）。古い保存に無ければ、第 1 章の最初の手順（保存の形の版は上げない）。
	UPROPERTY() FName ChapterId = FName(TEXT("ch01"));
	UPROPERTY() int32 ChapterStep = 0;
	// 章の手順の並びの版。古い保存に無ければ 0 で、読むときに番号を読みかえる（EvsSave::MigrateStory）。
	UPROPERTY() int32 StoryRevision = 0;
	// 紙の地図の丸（DEC-205）。古い保存に無ければ 0 個。
	UPROPERTY() TArray<FEvsPaperMark> PaperMarks;
};
