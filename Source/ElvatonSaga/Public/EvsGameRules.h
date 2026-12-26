#pragma once

#include "CoreMinimal.h"
#include "Templates/Function.h"
#include "InputCoreTypes.h"
#include "EvsGameTypes.h"
#include "EvsUnitSubsystem.h"
#include "EvsWorldDoc.h"

// ゲームの決まりごと（純粋な関数）。ワールドやサブシステムに触れない。
// 数値はすべて仮の値で、正式な式は未確定（仕様書 09・10・12・13 の未確定事項）。

namespace EvsInventory
{
	ELVATONSAGA_API int32 GetCount(const FEvsInventoryState& State, FName ItemId);
	// 同じ品は 99 個まで（原作どおり。DEC-174）。
	inline constexpr int32 MaxStack = 99;
	// 個数は 1 以上。0 以下を渡す・99 個を超えるときは、何もせず false を返す（一部だけ足すことはしない）。
	ELVATONSAGA_API bool Add(FEvsInventoryState& State, FName ItemId, int32 Count);
	// Count 個を足しても 99 個を超えないか。
	ELVATONSAGA_API bool HasRoom(const FEvsInventoryState& State, FName ItemId, int32 Count);
	// 足りなければ何も変えずに false を返す（負の個数を作らない）。
	ELVATONSAGA_API bool Remove(FEvsInventoryState& State, FName ItemId, int32 Count);
	ELVATONSAGA_API bool AddGold(FEvsInventoryState& State, int32 Amount);
	ELVATONSAGA_API bool SpendGold(FEvsInventoryState& State, int32 Amount);
}

// 画面表示（HUD。仕様書 14.02、利用者の決定 2026-12-06）：お知らせは 5 秒で消え、一度に 3 行まで。続けて来た同じお知らせは「×N」にまとめる。
// 場面で表示を絞る：会話中は体力と台詞だけ、戦闘中は近くの敵と仲間の体力を目立たせて操作の案内を隠す、探索中は全部。
namespace EvsHud
{
	inline constexpr double NoticeSeconds = 5.0;
	inline constexpr double NoticeFadeSeconds = 1.0;	// 消える前の 1 秒で薄くなる
	inline constexpr int32 NoticeLines = 3;
	struct FNoticeIn
	{
		FString Text;
		double PostedAt = 0.0;	// 秒
	};
	struct FNoticeLine
	{
		FString Text;	// まとめたときは「…（×3）」
		float Alpha = 1.f;	// 1 は濃い、0 に近いほど薄い
	};
	// 新しい順のお知らせから、出す行（新しい順、3 行まで）。5 秒より古いものは出さない。続けて来た同じ文は 1 行にまとめる（いちばん新しい時刻で数える）。
	ELVATONSAGA_API TArray<FNoticeLine> VisibleNotices(const TArray<FNoticeIn>& NewestFirst, double Now);

	// 調べる相手の縁取りの明滅（0.75 を中心に、毎秒およそ 0.8 回）の濃さ。FlashScale は設定の「点滅・光の明滅」の倍率（1 ふつう・0 止める）。
	// 振れ幅は FlashScale 倍になり、0 なら 0.75 のまま動かない。
	inline constexpr float PulseBaseAlpha = 0.75f;
	inline constexpr float PulseSwing = 0.25f;
	ELVATONSAGA_API float PulseAlpha(double Now, float FlashScale);

	enum class EScene : uint8 { Explore, Battle, Talk };
	// 会話がいちばん先、次に戦闘。
	ELVATONSAGA_API EScene SceneFor(bool bInBattle, bool bTalking);
	struct FShow
	{
		bool bFullStatus = true;	// 所持金・たま・時刻などを含む状態の全部（false なら体力だけ）
		bool bQuests = true;
		bool bNotices = true;
		bool bPartyHealth = false;	// 仲間の体力の行（戦闘中に目立たせる）
	};
	ELVATONSAGA_API FShow ShowFor(EScene Scene);
	struct FMemberHealth
	{
		FString Name;
		float Hp = 0.f;
		float MaxHp = 0.f;
	};
	// 仲間の体力の行：「仲間の体力 230 / 400（いちばん低い ジノー 25%）」。戦闘不能（体力 0）の人も数える。仲間がいなければ空。
	ELVATONSAGA_API FString PartyHealthLine(const TArray<FMemberHealth>& Members);
	// 選んだ仲間が 1 人のときの札（DEC-292・369）：「選んだ仲間：名前  Lv N  役割  体力 a / b  MP c / d（状態）  号令：…」。
	// 体力・MP が取れない人と、状態の無い人は、その分を出さない。
	struct FSelectedMember
	{
		FString Name;
		int32 Level = 1;
		FString Role;
		bool bHasHp = false;
		float Hp = 0.f;
		float MaxHp = 0.f;
		bool bHasMp = false;
		float Mp = 0.f;
		float MaxMp = 0.f;
		FString StatusNames;
		FString OrderName;
	};
	ELVATONSAGA_API FString SelectedMemberLine(const FSelectedMember& Member);
	// 開発用（DEC-348）：選んだ 1 人の体力・行動・選んだブロックの文。世界にいなければ、そう書く（古い値は出さない）。
	struct FDebugPerson
	{
		int32 PersonId = 0;
		FString Name;
		bool bInWorld = false;
		float Hp = 0.f;
		float MaxHp = 0.f;
		FString ActionName;
		int32 BlockId = -1;		// 選んだブロックの番号。無ければ -1（号令などで、ブロックによらず決まった行動）
		FString ProgramName;	// 使っている行動プログラム。無ければ空
	};
	ELVATONSAGA_API FString DebugPersonText(const FDebugPerson& Person);
	// いつも出す窓（左上・右上・左下）が占めてよい広さの、画面に対する割合（DEC-378）。
	inline constexpr float AlwaysOnWindowShare = 0.25f;
}

// 暗転（DEC-345・375・378）：0.5 秒で暗くし、まっ暗な 1 コマを出してから中身を切り替え、0.5 秒で明ける。
namespace EvsFade
{
	inline constexpr double OutSec = 0.5;
	inline constexpr double InSec = 0.5;
	inline constexpr double MaxStepSec = 0.1;	// 切り替えの直後の長い 1 コマで、明ける動きが飛ばないように
	enum class EPhase : uint8 { Idle, Out, Hold, In };
	struct FState
	{
		EPhase Phase = EPhase::Idle;
		double PhaseSec = 0.0;
	};
	// 黒い板の濃さ（0〜1）。
	ELVATONSAGA_API float Alpha(const FState& State);
	// 始める。もう始まっていれば何もせず false。
	ELVATONSAGA_API bool Begin(FState& State);
	enum class EStep : uint8 { None, RunSwitch };
	// 時間を進める。RunSwitch を返したとき、呼ぶ側が中身を切り替える。
	ELVATONSAGA_API EStep Advance(FState& State, double DeltaSec);
}

// 入力（仕様書 15.01〜15.04、利用者の決定 2026-12-06）：スティックの遊びは 2 割で固定。反対向きのキーは打ち消し合い、斜めでもまっすぐと同じ速さ。
// 遊んでいる間にコントローラーが外れたら、押していた入力を離した扱いにして、ゲームを止めて知らせる。
namespace EvsInput
{
	inline constexpr float StickDeadZone = 0.2f;	// 倒した量がこれ以下なら動かない（丸い遊び）
	// 歩く入力（右・前の 2 軸）を、カメラの向き（度）の地面の向きへ直す。長さは 1 を超えない（斜めでも速くならない）。
	ELVATONSAGA_API FVector2D MoveDirection(const FVector2D& Input, float CameraYawDeg);
	// コントローラーが外れたとき、ゲームを止めてメニューを開くか（遊んでいる画面で、戦闘のコマンドの窓が閉じているときだけ）。
	ELVATONSAGA_API bool ShouldPauseOnPadLost(bool bPlayingScreen, bool bCommandWindowOpen);
	ELVATONSAGA_API FString PadLostNotice();
}

// カメラ（仕様書 15.05、利用者の決定 2026-12-06）：上下は下向き 80 度〜上向き 30 度。壁や山が間に入れば手前まですぐ寄り、
// 無くなれば希望の距離へなめらかに戻る。視点を戻す操作は、主人公の後ろ・標準の高さへ 0.3 秒で戻し、途中でカメラを動かせばやめる。
// 場面の行のカメラ（DEC-321。利用者の答え「カメラを各地へ動かす」）。値は【仮】。
namespace EvsSceneCamera
{
	inline constexpr float BlendSec = 1.2f;							// 次の地点・主人公へ移る時間
	inline const FVector OffsetCm(-1800.0, 1400.0, 1300.0);		// 見る地点からの目の位置（南東の斜め上。X が北・Y が東）
	inline constexpr double WarpBesideCm = 150.0;				// 渡し舟で移すとき、移す先の人からの距離
	// 地点が物で隠れるときに試す見下ろす角度（度）。向きと距離はそのままで、だんだん真上に寄せる（DEC-345）【仮】。
	inline constexpr float RaisedPitchDeg[] = { 45.f, 60.f, 75.f, 85.f };
	// 目の位置（見る地点からのずれ）の候補。先頭はふだんの位置（OffsetCm）。
	ELVATONSAGA_API TArray<FVector> EyeOffsetsCm();
	// 目の位置：候補のうち、隠れていない最初の所。どこからも見えなければ、いちばん真上に近い所。
	ELVATONSAGA_API FVector PickEyeCm(const FVector& Target, TFunctionRef<bool(const FVector& Eye)> IsHidden);
}

namespace EvsCamera
{
	inline constexpr float PitchMin = -80.f;	// 下向き（見下ろす）
	inline constexpr float PitchMax = 30.f;		// 上向き（見上げる）
	inline constexpr float DefaultPitch = -17.f;	// 標準の高さ
	inline constexpr float ResetSec = 0.3f;
	inline constexpr float FlightArmCm = 3000.f;	// 風の笛・フライで飛ぶ間の、カメラの距離（30m。飛ぶ様子と下の地形が見える）
	inline constexpr float FlightPitch = -20.f;		// 飛ぶ間のカメラの上下（少し見下ろす）
	inline constexpr float ArmMinCm = 90.f;
	inline constexpr float ArmMaxCm = 4000.f;
	inline constexpr float ArmDefaultCm = ArmMinCm;
	inline constexpr float ZoomStepCm = 150.f;	// ホイール 1 目盛り
	inline constexpr float ArmReturnPerSec = 6.f;	// 壁が無くなった後、残りの差を 1 秒に約 6 割ずつ詰める速さ
	inline constexpr float ArmProbeCm = 12.f;	// 壁を調べる球の半径
	// 上下の角度を範囲へ収める（-180〜180 に直してから）。
	ELVATONSAGA_API float ClampPitch(float PitchDeg);
	// 寄り引き：ホイールの目盛り（前が正）で希望の距離を変える。
	ELVATONSAGA_API float ZoomStep(float DesiredCm, float Notches);
	// 実際の腕の長さ：壁までの長さ（無ければ負）より長ければすぐ壁まで縮め、そうでなければ希望の距離へなめらかに戻す（行き過ぎない）。
	ELVATONSAGA_API float NextArmLength(float CurrentCm, float DesiredCm, float BlockedCm, float DeltaSec);
	// 視点を戻す途中の向き（Alpha 0〜1）。左右は近い回り方で、上下は範囲の中のまま。Alpha は 0〜1 へ収める。
	ELVATONSAGA_API FRotator ResetStep(const FRotator& Start, const FRotator& Target, float Alpha);
	// 戻る先：主人公の向き（左右）と、標準の高さ。
	ELVATONSAGA_API FRotator ResetTarget(float ActorYawDeg);
}

// 調べる相手の選び方（仕様書 11.05、利用者の決定 2026-12-06）：調べる半径の中で、主人公の向いている方を優先し、同じくらいなら近い方。
namespace EvsInteract
{
	struct FCandidate
	{
		FVector2D Location = FVector2D::ZeroVector;	// cm
		FString Name;	// 点が同じときの順（名前の順）
	};
	// 角度 30 度の違いを、半径ぶんの距離の違いと同じ重さにする。
	inline constexpr float AngleWeightDeg = 30.f;
	// 点：正面からの角度（度）/ 30 ＋ 距離 / 半径。いちばん低い候補の番号。半径の外だけなら INDEX_NONE。点が同じなら名前の順。
	ELVATONSAGA_API int32 PickTarget(const FVector2D& From, const FVector2D& Forward, const TArray<FCandidate>& Candidates, float RadiusCm);
}

// 倒した敵が落とす品（原作の図鑑の「お宝」）。確率は敵ごとに分けず一律【仮】。乱数は種と通し番号から決まる（同じ種・同じ番号なら同じ結果）。
namespace EvsDrop
{
	// 落とす確率【仮】。変えるときはここ 1 か所。
	inline constexpr float Chance = 0.125f;
	enum class EOutcome : uint8
	{
		NoItem,		// この敵は落とす品を持たない
		Missed,		// 持っているが、今回は落とさなかった
		Received,	// 落とした。持ち物に入る
		Owned,		// 大事な品（貴重品）で、すでに持っている。落とさない（お知らせも出さない。1 個までの決まり）
		Full,		// 落としたが、持ち物がいっぱい（同じ品が 99 個）で受け取れない。品は消える
	};
	// Seed と Index（何人目に倒した敵か）から 0 以上 1 未満の値を作る。
	ELVATONSAGA_API double Roll01(int64 Seed, int32 Index);
	// 落とすか。Roll01 が InChance 未満なら落とす（InChance が 0 以下なら決して落とさず、1 以上なら必ず落とす）。
	ELVATONSAGA_API bool Rolls(int64 Seed, int32 Index, float InChance);
	// 結果を決める（持ち物は変えない。Received のときだけ、呼んだ側が 1 個足す）。bKeyItem（品の種類が貴重品）なら 1 個まで：持っていれば乱数を引かず Owned。
	ELVATONSAGA_API EOutcome Decide(FName DropItemId, int64 Seed, int32 Index, float InChance, const FEvsInventoryState& Inventory, bool bKeyItem = false);
	// データの確かめ：dropItem の名前があれば dropItemId が要り、dropItemId は品物の表にある。誤りは「unit_types.json: 敵 ID …」の形で足し、false を返す。
	ELVATONSAGA_API bool Validate(const TArray<FEvsUnitTypeDef>& UnitTypes, const TSet<FName>& ItemIds, TArray<FString>& OutErrors);
}

// 宝箱（仕様書 11.06、DEC-246）。持ち物が満杯で全部は入らないときは、入る分だけ渡し、残りは箱に残す。
namespace EvsChest
{
	// 箱の中身の行（items が空なら item と count の 1 行）。
	ELVATONSAGA_API TArray<FEvsChestEntry> Contents(const FEvsChestDef& Def);
	// 行ごとの、いま受け取れる数。Taken は行ごとの受け取り済みの数。同じ品が何行にあっても、合わせて 99 個を超えない。
	ELVATONSAGA_API TArray<int32> Receivable(const TArray<FEvsChestEntry>& Contents, const TArray<int32>& Taken, const FEvsInventoryState& Inventory);
	// 全部受け取ったか。
	ELVATONSAGA_API bool IsEmpty(const TArray<FEvsChestEntry>& Contents, const TArray<int32>& Taken);
	// 箱の進行の印。全部受け取った印は「chest.<Id>」（前からの保存と同じ）。まだ残りがある間は、受け取った行ごとに「chest.<Id>.<行>.<受け取った数>」を 1 つだけ持つ（その行を全部受け取ったときも）。
	ELVATONSAGA_API FName EmptyFlag(FName ChestId);
	ELVATONSAGA_API FName TakenFlag(FName ChestId, int32 Row, int32 Count);
	// データの確かめ：名前は空でなく重ならない（開けた記録を名前で持つため）。中身は 1 行以上で、品があり、個数は 1〜99。誤りがあれば OutErrors に足して false。
	ELVATONSAGA_API bool Validate(const TArray<FEvsChestDef>& Chests, const TSet<FName>& ItemIds, TArray<FString>& OutErrors);
}

namespace EvsGrowth
{
	// 主人公のレベルは 0 から始まり、最大 200（原作どおり。DEC-213）。
	inline constexpr int32 MaxLevel = 200;

	// 経験値の上限（累計。原作どおり。経験値 999,999 でレベル 200）。
	inline constexpr int32 MaxExp = 999999;

	// 必要な経験値は原作の表（GameData/hero_level.json。FEvsGrowthTable::HeroLevelFirstExp）。コードに数は書かない。
	// そのレベルになる最小の累計経験値（レベル 0 は 0。範囲外のレベルは 0〜200 へ収める）。
	ELVATONSAGA_API int32 LevelMinExp(const FEvsGrowthTable& Table, int32 Level);
	// 累計経験値から決まるレベル（表の最小経験値を超えた数）。0〜200。
	ELVATONSAGA_API int32 LevelForExp(const FEvsGrowthTable& Table, int32 Exp);
	// 経験値を足し、上がったレベルの数を返す。Member.Exp は累計の経験値（上限 MaxExp）で、レベルは累計から決まる。
	// 古い保存（いまのレベルになってからの経験値を持つ）は、レベルの最小経験値より小さければ、その最小経験値から数える。
	ELVATONSAGA_API int32 AddExp(FEvsPartyMember& Member, int32 Exp, const FEvsGrowthTable& Table);
	// 主人公がレベルで増やす能力（原作の成長式。DEC-217。出どころは Neoseeker の FAQ のレベルアップの表）：
	// 体力 +16 × レベル、強さ + レベル ÷ 2（切り上げ）、守り + レベル ÷ 2（切り捨て）、速さ + レベル。
	// レベル 0 の値（800・47・47・55）は主人公の種類の値。レベル 200 で 4000・147・147・255。
	struct FHeroGrowth
	{
		float MaxHp = 0.f;
		float Attack = 0.f;
		float Defense = 0.f;
		float Agility = 0.f;
	};
	ELVATONSAGA_API FHeroGrowth HeroGrowth(int32 Level);
	// 経験値を配る（DEC-172・174）：敵を倒したのが同行中の傭兵（KillerPersonId）なら、その傭兵の階級の経験値になる。
	// それ以外は同行中の主人公がもらう。物語の仲間は育たない。
	struct FExpResult
	{
		int32 HeroLevelUps = 0;
		int32 RankUps = 0;
		int32 MercenaryPersonId = 0;	// 経験値をもらった傭兵（0 なら主人公）
	};
	ELVATONSAGA_API FExpResult AwardExp(FEvsPartyRoster& Roster, int32 Exp, int32 KillerPersonId, const FEvsGrowthTable& Table);
	// 傭兵の階級（DEC-174。表は原作の値。GameData/mercenary_ranks.json）。階級は経験値（RankExp は累計）で決まり、下限以上で上がる。
	inline constexpr int32 MaxRank = 10;
	// 階級の定義（範囲外の階級は 1〜10 へ収める）。表が空なら null。
	ELVATONSAGA_API const FEvsMercRankDef* RankDef(const FEvsGrowthTable& Table, int32 Rank);
	// 累計の経験値から決まる階級（下限を超えたいちばん上の階級）。
	ELVATONSAGA_API int32 RankForExp(const FEvsGrowthTable& Table, int32 Exp);
	// 階級の経験値を足す。上がった段の数を返す。経験値は上限（ExpCap。4000）で止まる。
	// 古い保存（階級の始めからの経験値を持つ）は、階級の下限より小さければ、その下限から数える。
	ELVATONSAGA_API int32 AddRankExp(FEvsPartyMember& Member, int32 Exp, const FEvsGrowthTable& Table);
	// 階級の名前（兵士・剣士・戦士・重戦士・闘士・重闘士・騎士・重騎士・聖騎士・ゴッドハンド）。
	ELVATONSAGA_API FString RankName(const FEvsGrowthTable& Table, int32 Rank);
	// 雇える階級（値段のある階級。原作では 1〜5）の並び。
	ELVATONSAGA_API TArray<int32> HireRanks(const FEvsGrowthTable& Table);
}

namespace EvsParty
{
	ELVATONSAGA_API FEvsPartyMember* Find(FEvsPartyRoster& Roster, int32 PersonId);
	ELVATONSAGA_API const FEvsPartyMember* Find(const FEvsPartyRoster& Roster, int32 PersonId);
	// 同じ人物を二重に加えない。人物ID が 0 以下、または既にいるなら false。
	ELVATONSAGA_API bool AddMember(FEvsPartyRoster& Roster, const FEvsPersonDef& Person, FString& OutError);
	// 主人公は外せない。
	ELVATONSAGA_API bool RemoveMember(FEvsPartyRoster& Roster, int32 PersonId, FString& OutError);
	ELVATONSAGA_API int32 CountByState(const FEvsPartyRoster& Roster, EEvsMemberState State);
	// 物語の一時離脱（DEC-344(15)）：名簿には残り、世界からいなくなる。主人公・名簿にいない人・もう離脱中の人は断る。
	ELVATONSAGA_API bool SetAway(FEvsPartyRoster& Roster, int32 PersonId, FString& OutError);
	// 離脱中の人を戻す。離脱の前に倒れていても、同行中に戻る【仮】。
	ELVATONSAGA_API bool ReturnFromAway(FEvsPartyRoster& Roster, int32 PersonId, FString& OutError);
	// 管理画面の状態の欄の文（戦闘不能・離脱中。同行中なら空）。
	ELVATONSAGA_API const TCHAR* StateName(EEvsMemberState State);
	// 戦闘の後、自分で体力が戻り毒が消える人か（傭兵で、同行中の人だけ。物語の仲間と主人公は戻らない。DEC-229）。
	ELVATONSAGA_API bool RecoversAfterBattle(const FEvsPartyMember& Member);
	ELVATONSAGA_API const FEvsPartyMember* FindProtagonist(const FEvsPartyRoster& Roster);
	// 名簿の主人公の名前を変える。主人公がいなければ false。本編では名を伏せ、第 4 章の終わりで明かすときに使う（DEC-216）。
	ELVATONSAGA_API bool SetProtagonistName(FEvsPartyRoster& Roster, const FString& Name);
	// この人が使う行動プログラムの名前。個別の上書きがあればそれ、なければ役割（人物の種類）のもの。
	ELVATONSAGA_API FString BehaviorNameFor(const FEvsPartyMember& Member, const FEvsUnitTypeDef& Type);
	// 個別のプログラムの名前（person_<人物ID>）。
	ELVATONSAGA_API FString PersonalProgramName(int32 PersonId);

	// 主人公から水平に 100m より離れた仲間は、管理画面の状態に「はなれている」と出す（DEC-344・378）。高さは見ない。
	inline constexpr double FarFromLeaderCm = 10000.0;
	ELVATONSAGA_API bool IsFarFromLeader(const FVector& LeaderCm, const FVector& MemberCm);
	ELVATONSAGA_API const TCHAR* FarMark();

	// ---- 部隊・号令・役割（仕様書 06.06〜06.08、DEC-161・171）。主人公は組・号令・役割の対象にしない ----
	inline constexpr int32 SquadCount = 4;
	ELVATONSAGA_API bool SetSquad(FEvsPartyRoster& Roster, int32 PersonId, int32 Squad, FString& OutError);
	// 全体へ号令：全体の号令を変え、全員の個別の号令を消す（新しく出した号令が勝つ）。
	ELVATONSAGA_API void OrderAll(FEvsPartyRoster& Roster, EEvsPartyOrder& InOutGlobal, EEvsPartyOrder Order);
	// 組へ号令：その組の全員（主人公を除く）の個別の号令にする。対象の人数を返す。
	ELVATONSAGA_API int32 OrderSquad(FEvsPartyRoster& Roster, int32 Squad, EEvsPartyOrder Order);
	ELVATONSAGA_API bool OrderPerson(FEvsPartyRoster& Roster, int32 PersonId, EEvsPartyOrder Order, FString& OutError);
	// 1 人だけの個別の号令を消し、全体の号令に戻す（06.08.03）。主人公・名簿にいない人・個別の号令が無い人は、理由を返して何も変えない。
	ELVATONSAGA_API bool ClearOrder(FEvsPartyRoster& Roster, int32 PersonId, FString& OutError);
	ELVATONSAGA_API EEvsPartyOrder EffectiveOrder(const FEvsPartyMember& Member, EEvsPartyOrder Global);
	// 個別の号令を持つ人の表（Mass へ渡す）。
	ELVATONSAGA_API TMap<int32, EEvsPartyOrder> PersonOrders(const FEvsPartyRoster& Roster);
	ELVATONSAGA_API const TCHAR* OrderName(EEvsPartyOrder Order);
	// 選べる役割：味方で、行動プログラムを持つ種類（主人公の種類は除く）。マスターデータの並び順。
	ELVATONSAGA_API TArray<const FEvsUnitTypeDef*> RoleTypes(const TArray<FEvsUnitTypeDef>& Types);
	// いまの役割の種類。個別のプログラム（行動の編集で作ったもの）を使っていれば NAME_None。
	ELVATONSAGA_API FName RoleOf(const FEvsPartyMember& Member, const TArray<FEvsUnitTypeDef>& Types);

	// 名簿が成り立っているかを調べる（仕様書 06.01.01・06.07.01。DEC-171）。直さず、理由だけを返す。
	// 見つけるもの：人物ID が 0 以下・同じ人物ID が二人いる・主人公が一人でない・組が 1〜SquadCount の外・主人公に個別の号令が付いている・
	// 人物の種類が Types に無い（Types が空なら種類は調べない）。問題が無ければ true。
	ELVATONSAGA_API bool Validate(const FEvsPartyRoster& Roster, const TArray<FEvsUnitTypeDef>& Types, TArray<FString>& OutIssues);
	// 読み込んだ名簿の、直せる食い違いを直す：同じ人物ID の二人目以降を外す・組が範囲の外なら 1 組へ・主人公の個別の号令を消す。
	// 直した数を返す（無ければ 0）。主人公が一人でない・種類が無い、などは直さない（Validate が報告する）。
	ELVATONSAGA_API int32 Repair(FEvsPartyRoster& Roster);
	// 役割（行動の型）を変える：その種類の行動プログラムを使うようにし、表示の役割の名前も変える。
	// 自分の種類へ戻すときは上書きを消す。個別のプログラムを使っていた人は、役割のプログラムへ戻る（個別のプログラムは消さない）。
	ELVATONSAGA_API bool SetRole(FEvsPartyRoster& Roster, int32 PersonId, FName RoleType, const TArray<FEvsUnitTypeDef>& Types, FString& OutError);
}

namespace EvsPartyView
{
	// 絞り込み：0 = 全員、1〜4 = その組、5 = 戦闘不能。
	inline constexpr int32 FilterCount = 6;
	ELVATONSAGA_API const TCHAR* SortName(EEvsPartySort Sort);
	ELVATONSAGA_API FString FilterName(int32 Filter);
	ELVATONSAGA_API bool Passes(const FEvsPartyMember& Member, int32 Filter);
	// 絞り込んで並べた人物ID の一覧。並びが同じ人は名簿の順（安定）。
	ELVATONSAGA_API TArray<int32> Rows(const FEvsPartyRoster& Roster, EEvsPartySort Sort, int32 Filter);
	// 選んでいる人が一覧に無ければ先頭、一覧が空なら 0 を返す。
	ELVATONSAGA_API int32 KeepSelection(const TArray<int32>& Rows, int32 SelectedPersonId);
	// 選んでいた人が一覧から消えたら（名簿から外れた・絞り込みで見えない・状態が変わった）、先頭の人へ移し、bOutLost を真にする（利用者の決定 2026-12-06：
	// 知らせてから先頭へ移す。仕様書 14.03.02.01「別の人へ黙って置き換えない」）。まだ誰も選んでいない（0）ときは知らせない。
	ELVATONSAGA_API int32 SettleSelection(const TArray<int32>& Rows, int32 SelectedPersonId, bool& bOutLost);
	// 選んでいた人が一覧から消えたときのお知らせの文。
	ELVATONSAGA_API FString LostSelectionNotice(const FString& Name);
	// 「仲間」の表に出す名前。名簿に同じ名前の人が 2 人以上いるときだけ「兵士 #12」のように人物の番号を付ける（DEC-375）。
	ELVATONSAGA_API FString DisplayName(const FEvsPartyRoster& Roster, const FEvsPartyMember& Member);

	// 人物の詳しい欄（DEC-345）：能力は「基礎 + 装備 = 合計」。合計は、動いている人物の能力（EvsGameplay::MakeMemberSpawnParams）と同じ。
	struct FStatLine
	{
		float Base = 0.f;
		float Equip = 0.f;
		float Total() const { return Base + Equip; }
	};
	struct FMemberStats
	{
		FStatLine MaxHp;
		FStatLine Attack;		// 弓の強さは含めない（DEC-374）
		FStatLine Defense;
		FStatLine Agility;
		float MaxMp = 0.f;		// 0 なら MP を持たない
	};
	// Type が null なら、能力は装備の分だけ。
	ELVATONSAGA_API FMemberStats MemberStats(const FEvsPartyMember& Member, const FEvsUnitTypeDef* Type, const FEvsGrowthTable& Growth, const TArray<FEvsItemDef>& Items);
	// 「強さ 47 + 10 = 57」。
	ELVATONSAGA_API FString StatText(const TCHAR* Name, const FStatLine& Line);
	// 主人公は「Lv 3（次のレベルまで あと 12）」、いちばん上なら「Lv 200（いちばん上）」。仲間は「Lv 1（レベルは上がらない）」、傭兵は階級の名前を添える。
	ELVATONSAGA_API FString LevelText(const FEvsPartyMember& Member, const FEvsGrowthTable& Growth);
}

namespace EvsQuest
{
	ELVATONSAGA_API FEvsQuestProgress* Find(FEvsQuestLog& Log, FName QuestId);
	ELVATONSAGA_API const FEvsQuestProgress* Find(const FEvsQuestLog& Log, FName QuestId);
	// 報酬を受け取ったときに立てる進行の印の名前（「quest.」＋クエストの ID。会話の状況に使う。DEC-185）。
	ELVATONSAGA_API FName DoneFlagName(FName QuestId);
	// 依頼として出せるか：まだ受けておらず、前提のクエストの報酬を受け取っている（DEC-183）。
	ELVATONSAGA_API bool IsOffered(const FEvsQuestLog& Log, const FEvsQuestDef& Def);
	// 未発生のクエストを進行中にする。既に受けていれば false。
	ELVATONSAGA_API bool Accept(FEvsQuestLog& Log, const FEvsQuestDef& Def);
	// 敵を倒したことを知らせる。進行中で対象の種類なら数を進め、目標に届いたら報告待ちにする。状態が変われば true。
	ELVATONSAGA_API bool NotifyKill(FEvsQuestLog& Log, const FEvsQuestDef& Def, FName KilledUnitType);
	// 人に話しかけたことを知らせる。「話す」の相手なら報告待ちにする。
	ELVATONSAGA_API bool NotifyTalk(FEvsQuestLog& Log, const FEvsQuestDef& Def, FName TalkerId);
	// たどり着く：主人公の位置（m。場面の中心から）。護衛：連れている人の位置。円の中なら報告待ちにする。
	ELVATONSAGA_API bool NotifyLocation(FEvsQuestLog& Log, const FEvsQuestDef& Def, const FVector2D& LocationM);
	// 集める：いま持っている数で進み具合を決める。目標の数を持てば報告待ち、減れば進行中へ戻す。状態か数が変われば true。
	ELVATONSAGA_API bool UpdateCollect(FEvsQuestLog& Log, const FEvsQuestDef& Def, int32 OwnedCount);
	// 報酬（お金・品・経験値）が 1 つでもあるか。無い依頼では、報酬の文を出さない。
	ELVATONSAGA_API bool HasReward(const FEvsQuestDef& Def);
	// 報告待ちのクエストを「報酬を受け取った」にする。受け取れるのは一度だけ。
	ELVATONSAGA_API bool ClaimReward(FEvsQuestLog& Log, const FEvsQuestDef& Def);
	// クエストの定義を確かめる：知らない前提、前提の輪（どれも受けられなくなる）、目標の抜け。問題があれば理由を足して false。
	ELVATONSAGA_API bool Validate(const TArray<FEvsQuestDef>& Defs, TArray<FString>& OutErrors);
	// 参照と報酬の検査（13.01・13.06・12.07。DEC-183）：依頼人（Giver）と話す・護衛の相手が話せる人にいる、集める品物が品物にある、
	// 依頼人も自動の受注も無いクエスト（出せない）、場所の半径が 0 以下、報酬の数が負、報酬の品物と数の片方だけ（渡らない）、
	// 報酬の品物の数が持てる上限（99）を超える（渡せない）。問題があれば理由を足して false。報酬の品物が品物にあるかは、読み込みの側が見る。
	// UntilTalkerIds は、消える条件（until）を持つ話せる人。依頼人と相手が章の途中で消えると果たせなくなるので、誤りにする（DEC-349）。
	ELVATONSAGA_API bool ValidateLinks(const TArray<FEvsQuestDef>& Defs, const TSet<FName>& TalkerIds, const TSet<FName>& ItemIds, TArray<FString>& OutErrors, const TSet<FName>& UntilTalkerIds = TSet<FName>());
	// 報告したあとで、報酬の品物を持ち物へ入れられるか（同じ品は 99 個まで。DEC-174）。集める品物を渡した後の数で数える。
	// 入れられないときは報告させず、クエストは報告待ちのまま残す（報酬を失わない）。報酬の品物が無ければ常に true。
	ELVATONSAGA_API bool RewardFits(const FEvsInventoryState& Inventory, const FEvsQuestDef& Def);
	// クエストの進み具合の 1 行（HUD とメニューの「クエスト」。14.11）。「状態  題名」の形で、頭に状態を書く（DEC-438）。
	// 後ろに、進行中の倒す・集めるは数、報告待ちは依頼人の名前を添える（GiverName が空なら添えない）。未発生は空の文字。
	// 空白 2 つが、画面で列をそろえる区切りになる。
	ELVATONSAGA_API FString ProgressLine(const FEvsQuestDef& Def, const FEvsQuestProgress& Progress, const FString& GiverName);
	// 一覧に出す順（DEC-345）：報告待ち → 進行中 → 達成。同じ状態の中は、受けた順のまま。未発生は入れない。記録の並びは変えない。
	// 返す物は Log の中を指すので、Log を変えたら使わない。
	ELVATONSAGA_API TArray<const FEvsQuestProgress*> DisplayOrder(const FEvsQuestLog& Log);
}

// 保存の枠の中身の要約（題名の「つづきから」と、記録の画面で並べる。DEC-186）。
struct FEvsSaveSummary
{
	bool bExists = false;		// ファイルがある
	bool bReadable = false;		// 読める（壊れていない・新しすぎない）
	FString SavedAt;			// 保存した日時（ISO 8601）
	double PlayTimeSec = 0.0;
	FString HeroName;
	int32 HeroLevel = 0;
};

// 設定（DEC-188）。行の並び：音量 3 つ・文字の大きさ・カメラの速さ・上下の向き・字幕・点滅の強さ・キーの行・既定に戻す・取り消して閉じる・題名へ戻る。
namespace EvsSettings
{
	inline constexpr int32 ValueRowCount = 9;
	inline constexpr int32 SubtitleRow = 6;
	inline constexpr int32 FlashRow = 7;
	inline constexpr int32 TalkSpeedRow = 8;	// 会話の文字の速さ（DEC-291）
	// 変えられるキーの数と、それぞれの ID・名前・既定のキー。移動・マウス・メニューの操作のキーは変えられない。
	ELVATONSAGA_API int32 KeyCount();
	ELVATONSAGA_API FName KeyId(int32 Index);
	ELVATONSAGA_API const TCHAR* KeyLabel(int32 Index);
	ELVATONSAGA_API FName KeyDefault(int32 Index);
	inline int32 FirstKeyRow() { return ValueRowCount; }
	inline int32 ResetRow() { return ValueRowCount + KeyCount(); }
	// 設定を開いたときの値へ戻して閉じる行（UEvsSettingsSubsystem の編集の区切りを使う）。
	inline int32 CancelRow() { return ResetRow() + 1; }
	inline int32 TitleRow() { return CancelRow() + 1; }
	inline int32 RowCount() { return TitleRow() + 1; }
	// 値を範囲に収める。キーは知らない操作と、使えないキーを捨てる。
	ELVATONSAGA_API void Clamp(FEvsSettings& Settings);
	// 値の行（0〜ValueRowCount-1）を ←→ で 1 段変える。変わったら true。
	ELVATONSAGA_API bool Step(FEvsSettings& Settings, int32 Row, int32 Direction);
	// 1 つの項目（値の行かキーの行）だけを既定へ戻す。変わったら true。ほかの行は false。
	ELVATONSAGA_API bool ResetItem(FEvsSettings& Settings, int32 Row);
	// 点滅・明滅の強さの倍率（0 止める〜1 ふつう。弱めるは 0.35）。振れ幅に掛ける。
	ELVATONSAGA_API float FlashScale(const FEvsSettings& Settings);
	// 天候の光の移り変わりに掛ける時間の倍率（ふつう 1・弱める 3・止める 6。急に変えず、ゆっくりにする）。
	ELVATONSAGA_API double WeatherTransitionScale(const FEvsSettings& Settings);
	// マウスのクリック用（DEC-191）：1 段上げ、いちばん上の次は最小へ戻る。値の行でなければ false。
	ELVATONSAGA_API bool Cycle(FEvsSettings& Settings, int32 Row);
	ELVATONSAGA_API float TextScale(const FEvsSettings& Settings);
	ELVATONSAGA_API FString ValueText(const FEvsSettings& Settings, int32 Row);
	// いまのキー（変えていなければ既定）。
	ELVATONSAGA_API FName KeyFor(const FEvsSettings& Settings, int32 Index);
	// キーの見せる名前（スペース・左Shift・1 など。知らないキーは UE の表示名）。
	ELVATONSAGA_API FString KeyDisplayName(FName Key);
	// 変えられないキー（移動・メニューの操作など）か。
	ELVATONSAGA_API bool IsReservedKey(FName Key);
	// キーを割り当てる。変えられないキーと、ほかの操作が使っているキーは断る。
	ELVATONSAGA_API bool Bind(FEvsSettings& Settings, int32 Index, FName Key, FString& OutError);
	// 全部の値とキーの割り当てが同じか（キーの並び順は問わない）。
	ELVATONSAGA_API bool Same(const FEvsSettings& A, const FEvsSettings& B);
	// 設定の行の見出し（値を含まない名前。「その行を既定へ戻しました」の知らせに使う）。
	ELVATONSAGA_API FString RowLabel(int32 Row);
	ELVATONSAGA_API bool ToJson(const FEvsSettings& Settings, FString& OutJson);
	// 読めなければ false（呼び出し側は既定のままにする）。
	ELVATONSAGA_API bool FromJson(const FString& Json, FEvsSettings& OutSettings);
}

namespace EvsSave
{
	inline constexpr int32 CurrentFormatVersion = 1;
	// 章の手順の並びの版。手順を章の途中に足したら上げ、MigrateStory に読みかえを足す。1：第 5 章の頭に 2 つ足した（DEC-397）。
	inline constexpr int32 CurrentStoryRevision = 1;
	// 枠（DEC-186）：手で記録する枠が 3 つ（0〜2）と、自動の枠が 1 つ（3）。
	inline constexpr int32 ManualSlotCount = 3;
	inline constexpr int32 AutoSlotIndex = 3;
	// 読み込んだ位置が入れない所だったとき（DEC-348(2)）：近くを探す半径と、地面の高さが合っているとみなす差。
	inline constexpr double RelocateRadiusM = 30.0;
	inline constexpr double GroundSnapCm = 100.0;
	inline constexpr int32 SlotCount = 4;
	// 枠の番号からファイルの名前の元（slot1〜slot3・auto）。範囲の外は空。
	ELVATONSAGA_API FString SlotBaseName(int32 Index);
	// 要約を作る（名簿の主人公の名前とレベル、日時、遊んだ時間）。
	ELVATONSAGA_API FEvsSaveSummary Summarize(const FEvsSaveData& Data);
	// 読める記録のうち、いちばん新しい枠の番号（DEC-345(1)）。同じ日時なら番号の小さい方。読める記録が無ければ INDEX_NONE。
	ELVATONSAGA_API int32 NewestSlot(const TArray<FEvsSaveSummary>& Summaries);

	ELVATONSAGA_API bool ToJson(const FEvsSaveData& Data, FString& OutJson);
	// 新しすぎる版・壊れた内容は読み込まず、理由を返す。
	ELVATONSAGA_API bool FromJson(const FString& Json, FEvsSaveData& OutData, FString& OutError);
	// 手で書き換えた保存などの、ありえない値を範囲へ収める（利用者の決定 2026-12-06）。直した数を返す。
	// お金・クエストの数・経験値・毒の重さ・遊んだ時間の負は 0、品の個数は 1〜99（0 以下は品を消す）、主人公のレベルは 0〜200、経験値は上限まで、日は 0 以上。
	ELVATONSAGA_API int32 ClampValues(FEvsSaveData& Data);
	// 古い保存の手順の番号を、いまの並びに合わせる。先へ進んだ人は戻さず、足した手順の印も立てない（あとから見に行ける）。
	ELVATONSAGA_API void MigrateStory(FEvsSaveData& Data);

	// 記録の人物と品を、いまのマスターデータに合わせた結果（警告に出す分）。
	struct FDataFix
	{
		TArray<FString> RemovedPeople;	// 名簿から外した人（番号と名前）
		TArray<FName> UnknownItems;		// マスターデータに無くて外した品（重ならない）
		int32 RemovedItemCount = 0;		// その品を外した数の合計（身に付けていた分も数える）
		int32 LostGearCount = 0;		// 外した人の装備のうち、99 個を超えて持ち物へ戻せなかった数
	};
	// 記録の人物と品が、いまのマスターデータにあるかを確かめる（DEC-344・348）。順は次のとおり。
	// ① 人物の表に無い人は名簿から外す（別の人へ置き換えない。主人公は外さない）。付けていた品は持ち物へ戻す【仮】。
	// ② 残った人の種類が、種類の表に無ければ断る（false。Data は変えず、理由を返す）。
	// ③ 品の表に無い品は、持ち物からも、身に付けた欄からも外す。
	// 中身が空の表は「読めていない」とみなし、その確かめを飛ばす。
	ELVATONSAGA_API bool FitToData(FEvsSaveData& Data, const TArray<FEvsPersonDef>& People, const TArray<FEvsUnitTypeDef>& UnitTypes, const TArray<FEvsItemDef>& Items, FDataFix& OutFix, FString& OutError);
}

// 装備（仕様書 10.08・10.09）。【暫定】形だけ：欄は3つ、効果は能力の足し算だけ。
// 欄（DEC-174）：武器（剣か杖）・弓・盾・鎧・兜。弓の欄は一般の仲間だけ。
enum class EEvsEquipSlot : uint8
{
	Weapon,
	Bow,
	Shield,
	Armor,
	Helmet,
	Count
};

struct FEvsEquipBonus
{
	float Attack = 0.f;			// 弓のほかの物の攻撃（剣・杖を含む）
	float Defense = 0.f;
	float MaxHp = 0.f;
	float Agility = 0.f;		// 速さ（DEC-213）
	bool bGazeProof = false;	// デスアイの即死を必ず防ぐ品を付けている（せいなるマント）
	// 付けている品の倍率を掛け合わせたもの（ウロコのよろい・トライデント。DEC-417）。
	float FireTaken = 1.f;
	float IceTaken = 1.f;
	float WaterTaken = 1.f;
	float AquaticScale = 1.f;
	float WeaponAttack = 0.f;	// そのうち武器の欄（剣・杖）の分
	bool bHasWeapon = false;	// 武器の欄に何か付いている
	float BowAttack = 0.f;		// 弓の攻撃（DEC-174）
	float BowRangeM = 0.f;		// 弓の届く距離（0 なら弓を持たない）
};

namespace EvsEquipment
{
	// 持ち物の種類から、付ける欄を決める。装備品でなければ false。
	ELVATONSAGA_API bool SlotForKind(EEvsItemKind Kind, EEvsEquipSlot& OutSlot);
	ELVATONSAGA_API FName GetEquipped(const FEvsPartyMember& Member, EEvsEquipSlot Slot);
	ELVATONSAGA_API const TCHAR* SlotName(EEvsEquipSlot Slot);
	// 持ち物から1つ取って付ける。付いていた物は持ち物へ戻す。付けられなければ何も変えずに理由を返す。
	ELVATONSAGA_API bool Equip(FEvsPartyMember& Member, FEvsInventoryState& Inventory, const FEvsItemDef& Item, FString& OutError);
	// 外して持ち物へ戻す。何も付いていなければ false。
	ELVATONSAGA_API bool Unequip(FEvsPartyMember& Member, FEvsInventoryState& Inventory, EEvsEquipSlot Slot);
	// 付いている物の能力を足し合わせる。マスターデータにない物は数えない。
	ELVATONSAGA_API FEvsEquipBonus Sum(const FEvsPartyMember& Member, const TArray<FEvsItemDef>& Items);
	// 持ち物の中で、その欄に付けられる物のうち、能力の合計がいちばん大きい物（同じなら ID の小さい物）。無ければ null。
	ELVATONSAGA_API const FEvsItemDef* FindBest(const FEvsInventoryState& Inventory, const TArray<FEvsItemDef>& Items, EEvsEquipSlot Slot, EEvsJob Job = EEvsJob::Commoner);
	// 職業で持てるか（DEC-174）：剣は主人公と一般、杖は神官と魔導師、弓は一般。そのうえで、どの品も Jobs に従う（空なら制限なし。
	// 伝説の剣は主人公だけ。DEC-227）。盾・鎧・兜は Jobs だけで決める。
	ELVATONSAGA_API bool CanEquip(EEvsJob Job, const FEvsItemDef& Item, FString& OutError);
	// その職業が使える欄か（弓の欄は一般の仲間だけ）。
	ELVATONSAGA_API bool SlotUsable(EEvsJob Job, EEvsEquipSlot Slot);
	ELVATONSAGA_API const TCHAR* JobName(EEvsJob Job);
	// 人の職業（人物の種類から）。種類が見つからなければ一般。
	ELVATONSAGA_API EEvsJob JobOf(const FEvsPartyMember& Member, const TArray<FEvsUnitTypeDef>& Types);
	// 古い保存の装飾品の欄を空にし、品を持ち物へ戻す（DEC-174）。戻せなかった（99 個ある）品は消さずに欄に残す。戻した数を返す。
	ELVATONSAGA_API int32 MigrateLegacyAccessory(FEvsPartyRoster& Roster, FEvsInventoryState& Inventory);
	// 画面で付け替えるときの次の候補（DEC-173）：その欄に付けられる物を、いま付いている物と持ち物からマスターデータの順に並べ、
	// いま付いている物の次を返す。最後の次は「外す」（NAME_None）。何も付いていなければ最初の物。候補が無ければ NAME_None。
	ELVATONSAGA_API FName NextChoice(const FEvsPartyMember& Member, const FEvsInventoryState& Inventory, const TArray<FEvsItemDef>& Items, EEvsEquipSlot Slot, EEvsJob Job = EEvsJob::Commoner);
	// その欄を NextItem に替えたとき（NAME_None は外す）の、替える前と後の装備の分。Member は変えない。
	struct FPreview
	{
		FEvsEquipBonus Now;
		FEvsEquipBonus After;
	};
	ELVATONSAGA_API FPreview PreviewChange(const FEvsPartyMember& Member, EEvsEquipSlot Slot, FName NextItem, const TArray<FEvsItemDef>& Items);
	// 「攻撃 57 → 72（+15）　守り …　最大体力 …　速さ …」（DEC-345）。値は基礎を足した合計。弓の欄では、攻撃に弓の攻撃を出す。
	ELVATONSAGA_API FString PreviewText(const EvsPartyView::FMemberStats& Stats, EEvsEquipSlot Slot, const FPreview& Preview);
}

// 戦闘のコマンド（DEC-175・176。原作の「くすり・たま・まほう・たから・はなす・ようへい」。にげるは移動で逃げるので無い）。
enum class EEvsBattleCommand : uint8
{
	Medicine,
	Ball,
	Magic,
	Treasure,
	Talk,
	Mercenary,
	Count
};

namespace EvsBattleCommand
{
	ELVATONSAGA_API const TCHAR* Name(EEvsBattleCommand Command);
	// ようへいモードで下がる人：主人公と傭兵でない、名簿の仲間（戦闘不能の人も含めてよい）。OutMercenaries は戦える傭兵の数（いなければモードに入らない）。
	ELVATONSAGA_API TSet<int32> MercenaryStandDown(const FEvsPartyRoster& Roster, int32& OutMercenaries);
	// 話しかけたときの台詞。話す相手の名前（SpeakerName）が Special の speaker と同じなら、その決まった台詞（DEC-230）。
	// 合う名前が無ければ、意味のない言葉の表から Roll（0〜1）で 1 つ選ぶ。表が空なら空。
	ELVATONSAGA_API FString PickTalkLine(const FEvsBattleTalkFile& Talk, float Roll, const FString& SpeakerName = FString());
}

// たま（原作の戦闘のコマンド。DEC-223）。【仮】前の範囲・届く距離・被害の式は仮の値。
namespace EvsBall
{
	// 主人公の前（向きから左右にこの角度以内）で、この距離（cm）までの敵をねらう。
	constexpr float HalfAngleDeg = 60.f;
	constexpr float RangeCm = 2000.f;
	// 飛んでいく速さ（cm/秒）。必ず当たる（速さによる回避はしない）。
	constexpr float SpeedCm = 2500.f;

	struct FCandidate
	{
		int32 UnitId = 0;
		FVector Location = FVector::ZeroVector;
	};
	// 起点（主人公の足元）と向き（水平）から、前にいるいちばん近い敵の単位ID を選ぶ。いなければ 0。
	// 後ろの敵・遠い敵・向きが無いときは選ばない。距離と角度の境目はふくむ。
	ELVATONSAGA_API int32 PickTarget(const FVector& Origin, const FVector2D& Forward, const TArray<FCandidate>& Candidates);
	// 当たったときの被害：たまの被害 − 敵の守り ÷ 2（最低 1）。守りを引かないたま（けむりだま）は、たまの被害そのまま。
	// 邪悪の印のある敵（bTargetEvil）には、その被害にたまの「邪悪への倍率」を掛ける（ボアのたね 3 倍。DEC-229）。アダンのみなど倍率 1 のたまは変わらない。
	ELVATONSAGA_API float Damage(const FEvsItemDef& Ball, float TargetDefense, bool bTargetEvil = false, float ElementMultiplier = 1.f);
	// たまの属性（スレトのつめ＝火）に対する、敵の耐性の倍率（耐性が無い・属性が無いときは 1）。DEC-305。
	ELVATONSAGA_API float ElementMultiplierFor(const FEvsItemDef& Ball, float ResistFire, float ResistIce);
	// 持っているたま（1 個以上）を、マスターデータの順に。
	ELVATONSAGA_API TArray<const FEvsItemDef*> Owned(const FEvsInventoryState& Inventory, const TArray<FEvsItemDef>& Items);
	// 投げるたまの種類：選んでいる種類を持っていればそれ、持っていなければ持っているうちの最初の種類。たまが無ければ空。
	ELVATONSAGA_API FName ResolveSelected(FName Selected, const TArray<const FEvsItemDef*>& OwnedBalls);
}

// まもりふだの大技（DEC-229 の (14)）。戦闘のコマンド「たから」で使う、1 回きりの大技。
// 主人公の周りの敵すべてに、守りを引かない固定の被害を与え、札を 1 枚減らす。ふだんの攻撃は体当たりのまま（DEC-201）。
// 星のまもりふだ（charmDaily）は同じ大技で、減らない代わりに 1 日 1 回だけ（DEC-412(4)）。
// 被害と半径は品物の欄（charmDamage・charmRadiusM）が持つ【仮】。札をくれる神官は作らない（人物と町は利用者が決める）。
namespace EvsCharm
{
	// 飛ばす速さ（cm/秒）。範囲の攻撃なので、ほぼ即座に着くようにする。
	constexpr float SpeedCm = 100000.f;
	// 大技を持つ品か。
	ELVATONSAGA_API bool IsCharm(const FEvsItemDef& Item);
	// 持っているまもりふだ（1 枚以上）を、マスターデータの順に。
	ELVATONSAGA_API TArray<const FEvsItemDef*> Owned(const FEvsInventoryState& Inventory, const TArray<FEvsItemDef>& Items);
	// 使えるか。使えないときは理由を OutError へ（札が無い・主人公が倒れている・大技を持たない品）。
	ELVATONSAGA_API bool CanUse(const FEvsItemDef& Item, int32 CountOwned, bool bHeroAlive, FString& OutError);
	// 被害（守りは引かない。最低 1）。
	ELVATONSAGA_API float Damage(const FEvsItemDef& Item);
	// 起点（主人公の足元）から、水平の距離が半径（m）以内の敵の単位ID を、近い順（同じなら ID 順）に集める。境目はふくむ。高さは見ない。
	ELVATONSAGA_API TArray<int32> PickTargets(const FVector& Origin, float RadiusM, const TArray<EvsBall::FCandidate>& Candidates);
	// 1 日 1 回の札（CharmDaily）を今日使ったか。進行の印 charm.day.<品の ID>.<日> で見る。
	ELVATONSAGA_API bool UsedToday(const FEvsItemDef& Item, const TArray<FName>& Flags, int32 DayIndex);
	// 今日使った印を付ける。古い日の印は消すので、品ごとに 1 つだけ残る。
	ELVATONSAGA_API void MarkUsed(const FEvsItemDef& Item, TArray<FName>& Flags, int32 DayIndex);
	// 使う札：今日まだ使える星の札を先に（減らないため）、無ければ普通の札。どちらも無ければ空【仮】。
	ELVATONSAGA_API const FEvsItemDef* PickToUse(const TArray<const FEvsItemDef*>& OwnedCharms, const TArray<FName>& Flags, int32 DayIndex);
	// 札の神官（DEC-298）：まもりふだを 1 枚も持っていなければ、マスターデータの最初の札を 1 枚足して true。
	// 星の札は別の品なので、持っているかにも、渡す品にも数えない（DEC-412(4)）。
	// 持っている（原作どおり持てるのは 1 枚ずつ）・札の品が無いときは何も変えずに false と理由。
	ELVATONSAGA_API bool Grant(FEvsInventoryState& Inventory, const TArray<FEvsItemDef>& Items, FName& OutItem, FString& OutReason);
}

namespace EvsInventoryView
{
	// 持っている品物（1 個以上）を、マスターデータの順に（DEC-173）。
	ELVATONSAGA_API TArray<const FEvsItemDef*> Owned(const FEvsInventoryState& Inventory, const TArray<FEvsItemDef>& Items);
}

// 町の施設の決まり（仕様書 12.02・12.04・12.05）。【暫定】値段は仮の値。成り立たなければ何も変えずに理由を返す。
namespace EvsServices
{
	// 1つ買う。お金が足りなければ false。
	ELVATONSAGA_API bool Buy(FEvsInventoryState& Inventory, const FEvsItemDef& Item, FString& OutError);
	// 売値（DEC-184）：買値の半分（端数は切り捨て）。
	ELVATONSAGA_API int32 SellPrice(const FEvsItemDef& Item);
	// 1つ売る。持っていない・売値が 0 なら false。付けている装備は持ち物に入っていないので、売れない。
	ELVATONSAGA_API bool Sell(FEvsInventoryState& Inventory, const FEvsItemDef& Item, FString& OutError);
	// 宿に泊まる（お金を払う）。回復そのものは呼び出し側が行う。
	ELVATONSAGA_API bool PayInn(FEvsInventoryState& Inventory, int32 Price, FString& OutError);
	// 宿泊料（DEC-386）：同行している人数 × 1 人分の額。戦闘不能と一時離脱の人は泊まって回復しないので数えない。
	ELVATONSAGA_API int32 InnFee(const FEvsPartyRoster& Roster, int32 PricePerPerson);
	// 雇う（原作どおり、値段の段を選ぶ）。TierRank は雇える階級（1〜5）で、その段の値段を払い、その階級・始めの経験値（5・15・60・140・300）から始まる。
	// 名簿にいる人・主人公・雇えない階級は雇えない。お金が足りなければ false（何も変えない）。
	ELVATONSAGA_API bool Hire(FEvsPartyRoster& Roster, FEvsInventoryState& Inventory, const FEvsPersonDef& Person, const FEvsGrowthTable& Table, int32 TierRank, FString& OutError);
	// マジックギルド（DEC-174）：戦闘不能の仲間を名簿の順に、払える人数だけ生き返らせる（1 人 PricePerPerson）。
	// 戦闘不能の人がいない・1 人分も払えないときは、何も変えずに理由を返す。
	// 傭兵の維持費（DEC-177）：1 人の 1 日分。【暫定】10＋5×(階級−1) の仮の値。
	ELVATONSAGA_API int32 UpkeepFor(int32 Rank);
	// 1 日分の維持費を払う。払えなければ、階級の高い傭兵から（同じなら名簿の後ろから）去らせ、残りの全員分を払う。
	// 去った人の人物ID と名前を返す。払った額を OutPaid へ。
	ELVATONSAGA_API TArray<TPair<int32, FString>> PayUpkeep(FEvsPartyRoster& Roster, FEvsInventoryState& Inventory, int32& OutPaid);
	// 傭兵に暇を出す（DEC-347(16)・371(3)）：持たせていた装備を持ち物へ戻し、名簿から外す。返金は無い。できなければ何も変えずに理由を返す。
	ELVATONSAGA_API bool Dismiss(FEvsPartyRoster& Roster, FEvsInventoryState& Inventory, const TArray<FEvsItemDef>& Items, int32 PersonId, FString& OutError);
	// 1 つの雇い場のそばに立たせる傭兵の数の上限【仮】（重さと場所のため。DEC-447）。
	constexpr int32 MaxHireStand = 6;
	// 雇い場のそばに立つ傭兵（DEC-447）：立つ所のある雇い場ごとに、雇える人の先頭から順に 1 人ずつ。雇い場の方を向く。酒場の人は入らない。
	ELVATONSAGA_API TArray<FEvsTalkerDef> HireTalkers(const TArray<FEvsServiceDef>& Services, const TArray<FEvsPersonDef>& People);
	ELVATONSAGA_API bool ReviveAtGuild(FEvsPartyRoster& Roster, FEvsInventoryState& Inventory, int32 PricePerPerson, int32& OutRevived, FString& OutError);
	// 施設の定義の検査（12.02・12.05）：施設の ID が空か重なる、店に品が無い・同じ品が二度ある・値段が 0 以下の品（ただで買える）がある、
	// 宿とギルドの値段が負、雇い場に人がいない・同じ人が二度いる・主人公か始めから仲間の人（雇えない）がいる。雇う値段は人ごとではなく段ごと（mercenary_ranks.json。DEC-239）なので、ここでは見ない。
	// 品物と人物が定義にあるかは、読み込みの側が見る（ここでは、見つからない品・人は数えない）。問題があれば理由を足して false。
	ELVATONSAGA_API bool ValidateStock(const TArray<FEvsServiceDef>& Services, const TArray<FEvsItemDef>& Items, const TArray<FEvsPersonDef>& People, TArray<FString>& OutErrors);
}

// いずみ（DEC-229 の (11)）：触れると同行中の全員の体力が全快する。毒と MP は戻らない（宿とは違う）。
// 戦闘不能の人は生き返らない（宿と同じ。マジックギルドで生き返らせる。DEC-174）。
namespace EvsSpring
{
	// 泉の効き目を決めるための、1 人分の体力・MP・毒の写し。
	struct FVitals
	{
		float Hp = 0.f;
		float MaxHp = 0.f;
		float Mp = 0.f;
		float MaxMp = 0.f;
		int32 PoisonLevel = 0;
	};
	// 全員へ泉の効き目を当てる。体力が 0 より大きい人の体力を最大まで戻し、MP と毒は変えない。体力が全快した人数を返す。
	ELVATONSAGA_API int32 Apply(TArray<FVitals>& Party);
}

// 会話の窓（仕様書 14.10、DEC-291）。ワールドに触れない決まり：台詞を窓の枚に分け、1 文字ずつ出し、送る。
// 一回の会話は台詞を最後まで順に送り、最後の枚で送ると閉じる。
namespace EvsTalkWindow
{
	inline constexpr int32 CharsPerLine = 20;		// 1 行の字数【仮】
	inline constexpr int32 LinesPerPage = 3;		// 1 枚の行数（原作の窓の雰囲気）
	inline constexpr double InputGuardSec = 0.2;	// 枚が出た直後は送りを受けない（前の操作が流れ込まないように）【仮】
	inline constexpr float CloseDistanceCm = 400.f;	// 相手からこれより離れると窓を閉じる【仮】
	inline constexpr float BumpTalkCm = 100.f;		// ぶつかって話す距離（主人公の中心から相手の中心まで、水平）【仮】
	inline constexpr float BumpRearmCm = 150.f;		// 話した相手とは、一度これより離れるまで、ぶつかっても話し始めない【仮】
	inline constexpr float BumpFacingCos = 0.5f;	// 歩く向きと相手の向きのずれが 60 度以内なら「向かっている」
	inline constexpr int32 HistoryMax = 100;		// 読み返しに残す台詞の数【仮】

	struct FLine
	{
		FString Speaker;
		FString Text;
	};
	struct FState
	{
		TArray<FLine> Lines;
		int32 Line = INDEX_NONE;	// いまの台詞の番号（INDEX_NONE なら閉じている）
		TArray<FString> Pages;		// いまの台詞を窓の枚に分けたもの（行は \n でつなぐ）
		int32 Page = 0;
		double PageShownAt = 0.0;	// いまの枚を出し始めた時刻（秒）
		bool bRevealAll = false;	// 送りで、いまの枚を全部出した
		double CharsPerSec = 0.0;	// 0 以下なら一度に全部出す
		bool IsOpen() const { return Lines.IsValidIndex(Line); }
	};
	enum class EStep : uint8 { Ignored, ShowAll, NextPage, NextLine, Closed };

	// 設定の「文字の速さ」（0 ゆっくり・1 ふつう・2 すぐ）の毎秒の字数。すぐは 0（一度に全部）。
	ELVATONSAGA_API double CharsPerSecond(int32 TalkSpeed);
	// 文を窓の枚に分ける。改行（\n）と 1 行の字数で行を折り、LinesPerPage 行で 1 枚。
	// 句読点・閉じかっこ・のばす棒は行の頭に置かず、前の行の終わりに付ける（その行だけ 1 字多くなる）。空の文は空の 1 枚。
	ELVATONSAGA_API TArray<FString> SplitPages(const FString& Text, int32 InCharsPerLine = CharsPerLine, int32 InLinesPerPage = LinesPerPage);
	// 会話を開く（前の会話は捨てる）。台詞が無ければ何も変えずに false。
	ELVATONSAGA_API bool Open(FState& State, const TArray<FLine>& Lines, double Now, double CharsPerSec);
	ELVATONSAGA_API void Close(FState& State);
	// いまの枚で見えている字数（改行は数えない）と、その文。閉じていれば 0 と空。
	ELVATONSAGA_API int32 VisibleChars(const FState& State, double Now);
	ELVATONSAGA_API FString VisibleText(const FState& State, double Now);
	// いまの枚を出し終えたか（▼ を出す）。
	ELVATONSAGA_API bool IsPageDone(const FState& State, double Now);
	// 送る：出している途中なら全部出す。出し終えていれば次の枚・次の台詞へ。最後の枚なら閉じる。
	// 閉じているときと、枚が出てから InputGuardSec の間は何もしない（Ignored）。
	ELVATONSAGA_API EStep Advance(FState& State, double Now);
	// 読み返しに足す。HistoryMax 件を超えたら古いものから捨てる。
	ELVATONSAGA_API void AddHistory(TArray<FLine>& History, const FLine& Line);
	// ぶつかって話すか：歩いていて（MoveDir が 0 でない）、相手の方へ向かい、BumpTalkCm 以内にいて、話し始めてよい（bArmed）とき。
	ELVATONSAGA_API bool ShouldBumpTalk(const FVector2D& HeroPos, const FVector2D& MoveDir, const FVector2D& TalkerPos, bool bArmed);
}

// 会話と物語の進み具合（仕様書 03・14.10）。話すと何が起きるかはイベント（EvsEvents.h）。
namespace EvsDialogue
{
	// 物語の進み具合 = 立っている「story.」の印の数。
	ELVATONSAGA_API int32 CountStoryFlags(const TArray<FName>& Flags);
	// 話せる人の定義の検査：ID が空か重なる、名前（話者）が空。台詞・印・依頼はイベントの側（EvsEvent::Validate）が見る。
	ELVATONSAGA_API bool ValidateTalkers(const TArray<FEvsTalkerDef>& Talkers, TArray<FString>& OutErrors);
	// 仲間になる人（person）の検査（DEC-489）：people.json に無い人・主人公・始めから仲間の人は誤り（始めから名簿にいると、一度も出ない）。
	ELVATONSAGA_API bool ValidateTalkerPeople(const TArray<FEvsTalkerDef>& Talkers, const TArray<FEvsPersonDef>& People, TArray<FString>& OutErrors);
}

// 行動ブロックの編集（仕様書 14.07）。【暫定】形だけ：入れ子の一覧で見て、選んだブロックを1段ずつ変える。
struct FEvsBlockLine
{
	int32 BlockId = -1;	// 「そうでなければ」の見出しの行は -1
	int32 Depth = 0;
	FString Text;
};

// 編集で使う種類の名前（DEC-196）：「いちばん近い敵の種類が」の条件の表示と、選べる敵の種類。マスターデータから作る。
struct FEvsBehaviorEditTypes
{
	TMap<FName, FString> Names;		// 種類の ID → 表示名
	TArray<FName> EnemyTypes;		// 敵の種類の ID（マスターデータの並び順）
	TArray<FName> Spells;			// 魔法の ID（spells.json の並び順。DEC-213）
	TMap<FName, FString> SpellNames;	// 魔法の ID → 名前（例：フレア）
};

namespace EvsBehaviorEdit
{
	ELVATONSAGA_API FEvsBehaviorEditTypes MakeTypes(const TArray<FEvsUnitTypeDef>& UnitTypes, const TArray<FEvsSpellDef>* SpellDefs = nullptr);
	ELVATONSAGA_API const TCHAR* ActionName(EEvsAction Action);
	// Types が無いと、敵の種類は ID のまま出す。
	ELVATONSAGA_API FString ConditionText(const FEvsBehaviorBlock& Block, const FEvsBehaviorEditTypes* Types = nullptr);
	// 上から評価する順に、入れ子の深さつきで並べる。
	ELVATONSAGA_API TArray<FEvsBlockLine> Flatten(const FEvsBehaviorProgram& Program, const FEvsBehaviorEditTypes* Types = nullptr);
	// 選んだブロックを1段変える。行動のブロックは、実装済みの行動の次の種類へ。
	// 条件のブロックは、体力・MP・距離は 10 ずつ（100 の次は 10）、敵の数は 1 ずつ（10 の次は 1）、号令は 追従 → 攻撃 → 待機、敵の種類は次の敵の種類（Types が要る）。
	// 変えられないブロック（「常に」の条件、Types の無い敵の種類）なら何も変えずに false。変えた後のプログラムが成り立たなければ元に戻して false。
	ELVATONSAGA_API bool ChangeBlock(FEvsBehaviorProgram& Program, int32 BlockId, FString& OutDescription, const FEvsBehaviorEditTypes* Types = nullptr);

	// ブロックを足す・消す・並べ替える・条件の種類を変える（仕様書 08.09・14.07）。
	// どれも、変えた後のプログラムが成り立たなければ（Compile で拒否されれば）元に戻して false を返す。
	// 選んだブロックの後ろ（同じ並びの中）へ足す。選んだブロックが無ければ最上位の最後へ足す。
	// 「もし〜なら」は、中身が空だと成り立たないので、中に「その場で待つ」を1つ入れて足す。
	ELVATONSAGA_API bool AddBlockAfter(FEvsBehaviorProgram& Program, int32 AfterBlockId, EEvsBlockKind Kind, int32& OutNewId, FString& OutDescription);
	// ブロックを消す。「もし〜なら」は中身ごと消す。
	ELVATONSAGA_API bool RemoveBlock(FEvsBehaviorProgram& Program, int32 BlockId, FString& OutDescription);
	// 同じ並びの中で、1つ上（Direction < 0）か下（> 0）へ動かす。
	ELVATONSAGA_API bool MoveBlock(FEvsBehaviorProgram& Program, int32 BlockId, int32 Direction, FString& OutDescription);
	// 「もし〜なら」の条件の種類を次へ変える（敵が近い → 自分の体力 → 味方の体力 → 号令 → 自分の MP → 敵の数 → 敵の種類 → 敵が近い）。
	// 数値は種類ごとの初期値にする。敵の種類は Types の最初の敵（Types が無ければ飛ばす）。
	// 「魔法を使う」のブロックなら、唱える魔法を次へ変える（自動 → Types の魔法の並び → 自動。DEC-213）。
	ELVATONSAGA_API bool CycleCondition(FEvsBehaviorProgram& Program, int32 BlockId, FString& OutDescription, const FEvsBehaviorEditTypes* Types = nullptr);

	// この人だけのプログラムを作る（DEC-106）：いま使っているプログラムを写して person_<人物ID> の名前で加え、上書きの欄に入れる。
	// 既に個別のものがあれば、作り直さずにそれを返す。OutName に、この人が使うプログラムの名前を入れる。
	ELVATONSAGA_API bool MakePersonalProgram(TArray<FEvsBehaviorProgram>& Programs, FEvsPartyMember& Member, const FEvsUnitTypeDef& Type, FString& OutName, FString& OutError);
	// この人の個別のプログラムをやめ、役割のプログラムへ戻す（個別のプログラムは一覧から消す）。
	ELVATONSAGA_API bool ClearPersonalProgram(TArray<FEvsBehaviorProgram>& Programs, FEvsPartyMember& Member, FString& OutError);

	// ---- 入れ子の移動（仕様書 14.07.02・DEC-110）。どちらも、変えた後のプログラムが成り立たなければ元に戻して false（理由にブロックの番号が出る）----
	// すぐ上のブロックが「もし〜なら」なら、その「なら」の中の最後へ入れる。すぐ上が無い・「もし」でないときは断る。
	ELVATONSAGA_API bool IndentBlock(FEvsBehaviorProgram& Program, int32 BlockId, FString& OutDescription);
	// 入っている「もし」の外へ出し、その「もし」のすぐ後ろへ置く。いちばん外側なら断る。中身が空になる「もし」ができるなら断る。
	ELVATONSAGA_API bool OutdentBlock(FEvsBehaviorProgram& Program, int32 BlockId, FString& OutDescription);
	// ブロックがどこにつながっているか（「最上位」「ブロック 2 の「なら」の中」など）。
	ELVATONSAGA_API FString PlaceText(const FEvsBehaviorProgram& Program, int32 BlockId);

	// ---- 人ごとの能力（仕様書 08.09.01）。その人が使えない行動のブロックを、番号・つながっている場所つきで挙げる ----
	// 回復・治療・強化は回復の力（HealPower）が要る。魔法は、種類の魔法か覚えた魔法が要り、唱える魔法を決めているときはそれを覚えている必要がある。
	struct FEvsBlockIssue
	{
		int32 BlockId = -1;
		EEvsAction Action = EEvsAction::None;
		FString Text;
	};
	ELVATONSAGA_API TArray<FEvsBlockIssue> FindUnusableBlocks(const FEvsBehaviorProgram& Program, const FEvsPartyMember& Member, const FEvsUnitTypeDef& Type);
	// 変えた後に、Before にはなかった「使えない行動」が増えていれば、Before へ戻して false（理由に番号が出る）。もとからあったものは咎めない（直せるように）。
	ELVATONSAGA_API bool KeepIfUsable(FEvsBehaviorProgram& Program, const FEvsBehaviorProgram& Before, const FEvsPartyMember& Member, const FEvsUnitTypeDef& Type, FString& OutDescription);
	// ChangeBlock の、人ごとの能力つき。行動を次へ回すとき、その人が使えない行動は飛ばし、飛ばしたブロックを理由に添える。どれにもできなければ元のまま false。
	ELVATONSAGA_API bool ChangeBlockFor(FEvsBehaviorProgram& Program, int32 BlockId, FString& OutDescription, const FEvsBehaviorEditTypes* Types, const FEvsPartyMember& Member, const FEvsUnitTypeDef& Type);
	// 「person_<人物ID>」の名前なら、その人物ID を返す。
	ELVATONSAGA_API bool PersonIdOfProgram(const FString& ProgramName, int32& OutPersonId);
	// 読み込んだ保存のプログラムを、マスターデータのプログラムへ重ねる。同じ名前は保存の中身で置き換え、保存にしかないもの（個別のもの）は後ろへ足す。
	// マスターデータにだけあるもの（新しく足した役割など）は残る（古い保存を読んでも人物が動かなくならないように）。
	ELVATONSAGA_API TArray<FEvsBehaviorProgram> MergePrograms(const TArray<FEvsBehaviorProgram>& Master, const TArray<FEvsBehaviorProgram>& Saved);
	// MergePrograms の、不正な保存を除く版（読み込み後の再評価。仕様書 08.09.03）。保存のプログラムのうち Compile を通らないものは使わず
	// （同じ名前のマスターのものがあれば、それが残る）、理由（ブロックの番号つき）を OutErrors へ足す。
	ELVATONSAGA_API TArray<FEvsBehaviorProgram> MergeValidPrograms(const TArray<FEvsBehaviorProgram>& Master, const TArray<FEvsBehaviorProgram>& Saved, TArray<FString>& OutErrors);
}

// 昼夜と天候（仕様書 04.11・04.12）。時刻・太陽の向き・天候の種類を決める。空と明るさと雨の見た目は EvsSkyLook.h（遊びの数値には効かせない）。
enum class EEvsWeather : uint8
{
	Clear,
	Cloudy,
	Rain,
};

namespace EvsWorldTime
{
	inline constexpr double SecondsPerGameHour = 60.0;	// 【暫定】仮の値：ゲームの1日 = 24 分
	inline constexpr double WeatherPeriodHours = 6.0;	// 天候が変わりうる間隔

	// 時刻を進める。24 時を超えたら日を進める。
	ELVATONSAGA_API void Advance(double& InOutHours, int32& InOutDay, double DeltaSeconds);
	inline constexpr double MorningHour = 6.0;	// 【仮】宿で目を覚ます時刻（日の出）
	// 宿に泊まる：次の朝（MorningHour）まで進める。朝より前なら同じ日の朝、朝かそれより後なら次の日の朝。進めた日数（0 か 1）を返す。
	ELVATONSAGA_API int32 SleepUntilMorning(double& InOutHours, int32& InOutDay);
	// 太陽の高さ［度］。6 時と 18 時に 0（地平線）、12 時に最も高く（60 度）、夜は負。
	ELVATONSAGA_API double SunElevationDeg(double Hours);
	// その日・その時刻の天候。種と、何番目の 6 時間かから決まる（同じ入力なら同じ天候）。
	ELVATONSAGA_API EEvsWeather WeatherAt(int64 Seed, int32 Day, double Hours);
	ELVATONSAGA_API const TCHAR* WeatherName(EEvsWeather Weather);
}

namespace EvsGameplay
{
	// 単位の種類（と装備）から、人物を生成するときの指定を作る。体力・強さ・守り・回復の量に Scale を掛け、装備の分はその後に足す。
	// Scale が負なら 1（倍率を掛けない。敵と物語の仲間）。Level はいまは使わない（呼び出しの互換のため残す）。
	ELVATONSAGA_API FEvsUnitSpawnParams MakeSpawnParams(const FEvsUnitTypeDef& Type, int32 TypeIndex, int32 Level, int32 BehaviorIndex, const FEvsEquipBonus& Bonus = FEvsEquipBonus(), float Scale = -1.f);
	// 名簿の人（主人公・物語の仲間・傭兵）を生成するときの指定。傭兵は階級の表の値、装備は持ち物の定義から足す。
	// 傭兵の体力・強さ・守り・速さは、階級の表の値（原作）に装備の分を足した値にする。主人公はレベルの分（HeroGrowth）を足す（DEC-217）。
	// 持っている魔法（Type.Spells）は SpellDefs から写す（DEC-213）。
	ELVATONSAGA_API FEvsUnitSpawnParams MakeMemberSpawnParams(const FEvsUnitTypeDef& Type, int32 TypeIndex, const FEvsPartyMember& Member, int32 BehaviorIndex, const TArray<FEvsItemDef>& Items, const TArray<FEvsSpellDef>& SpellDefs, const FEvsGrowthTable& Growth);
	// 種類の持つ魔法（Type.Spells）を、定義から人物の魔法の枠へ写す（DEC-213）。定義に無い魔法は飛ばす。種類が撃つ間隔（SpellIntervalSec）を持てば、待ち時間をそれに替える（DEC-442）。
	ELVATONSAGA_API void AddSpells(FEvsUnitSpawnParams& Params, const FEvsUnitTypeDef& Type, const TArray<FEvsSpellDef>& SpellDefs);
	// 魔法の ID の並びから写す版（名簿の人は、種類の魔法に巻物で覚えた魔法を足した並びで写す。DEC-224）。
	ELVATONSAGA_API void AddSpells(FEvsUnitSpawnParams& Params, const TArray<FName>& SpellIds, const TArray<FEvsSpellDef>& SpellDefs);
}

// 画面の移り方（仕様書 14.01 題名画面・14.03 メニュー）。【暫定】形だけ：題名 → 遊ぶ → メニュー。
// 「題名へ戻る」は、遊びの状態を初めに戻す仕組みがまだないので作っていない。
enum class EEvsScreen : uint8
{
	Title,		// 題名画面。ゲームは止まっている
	Playing,	// 遊んでいる
	Menu,		// メニュー。ゲームは止まっている
	Shop,		// 店の一覧（「なにを かいますか？」。DEC-181）。ゲームは止まっている
	QuestOffer,	// 依頼を受けるかを聞く（Enter うける・Esc ことわる。DEC-183）。ゲームは止まっている
	SaveSlots,	// 記録の枠を選ぶ（保管所・ギルドで記録する／題名の「つづきから」で選ぶ。DEC-186）。ゲームは止まっている
	GuildMenu,	// マジックギルドの「なにを しますか？」（いきかえらせる・きろくする。DEC-190）。魂の保管所の「なにを しますか？」と、フライの行き先を選ぶ画面にも使う。ゲームは止まっている
	Flying,		// 笛・フライで空を飛んでいる間（DEC-211）。操作と戦闘は止まっている
};

// 「ギルドの選択」の画面（EEvsScreen::GuildMenu）が、いま何を出しているか。
enum class EEvsGuildPane : uint8
{
	Root,			// ギルドの「いきかえらせる・きろくする」／保管所の「きろくする・ふえにきろくする・フライをとうろくする」
	FlyTownCast,	// フライを唱えたあと：行き先を、登録した町から選ぶ
	FlyTownReplace,	// フライの登録が 3 か所で埋まっているとき：どの町を消すかを選ぶ
	ShipPort,		// せいなるふねの行き先：桟橋のある町から選ぶ
	TavernHire,		// 酒場で傭兵を雇う：値段の段を選ぶ（DEC-415）
	MountainAsk,	// 星の石碑で、山を崩すかを聞く：はい・いいえ（DEC-439）
};

enum class EEvsMenuTab : uint8
{
	Party,
	Items,
	Equipment,
	Quests,
	TalkLog,	// 会話の読み返し（DEC-291）
	Behavior,
	Map,		// 紙の地図（DEC-195）。設定は常に最後に置く（試験と遊びの試験が「最後の項目」を設定として扱う）
	Settings,
	Count
};

struct FEvsScreenFlowState
{
	EEvsScreen Screen = EEvsScreen::Title;
	EEvsMenuTab Tab = EEvsMenuTab::Party;
	int32 TitleCursor = 0;	// 題名で選んでいる行（0 はじめから・1 つづきから。DEC-345(1)）
	FName ShopId;		// 開いている店（店の一覧のときだけ意味がある）
	int32 ShopCursor = 0;	// 店の一覧で選んでいる品の番号
	FName OfferQuestId;	// 受けるかを聞いているクエスト（依頼の画面のときだけ意味がある）
	int32 SettingsCursor = -1;
	FName GuildId;			// 開いているギルド（ギルドの選択のときだけ意味がある）
	int32 GuildCursor = 0;	// 0 いきかえらせる・1 きろくする	// メニューの「設定」で選んでいる行（-1 は項目の並びの行。←→ で項目を移る）
	bool bShopSelling = false;	// 店の一覧が「うる」のとき true（←→ で切り替える。DEC-184）
	bool bSlotsLoad = false;	// 枠の画面が「つづきから」（読み込む）のとき true。記録するときは false
	int32 SlotCursor = 0;		// 枠の画面で選んでいる枠（記録は 0〜2、読み込みは 0〜3）
	EEvsScreen SlotsReturnScreen = EEvsScreen::Playing;	// 枠の画面を閉じたときに戻る画面
	bool bGuildVault = false;	// ギルドの選択が、魂の保管所のとき true（行は きろくする・ふえにきろくする・フライをとうろくする の 3 つ）
	EEvsGuildPane GuildPane = EEvsGuildPane::Root;
	int32 GuildChoiceCount = 0;	// 行き先・消す町の選び（Root 以外）の行の数。GuildCursor は 0〜この数-1
};

// 押し続けたときの連続入力（DEC-345(12)・DEC-378）。題名・メニュー・店など、画面の中の ↑↓←→ にだけ使う。
namespace EvsInputRepeat
{
	inline constexpr double DelaySec = 0.4;		// 押してから、くり返しが始まるまで
	inline constexpr double IntervalSec = 0.08;	// くり返しの間隔
	inline constexpr double MaxStepSec = 0.1;	// 1 コマで数える時間の上限。重いコマの間、本当に押していたかは分からない
	struct FState
	{
		double HeldSec = 0.0;
		int32 Fired = 0;
	};
	// 時間を進め、この刻みで動かす回数を返す。押した瞬間の 1 回は数えない（入力の知らせが出す）。離すと最初に戻る。
	ELVATONSAGA_API int32 Step(FState& State, bool bDown, double DeltaSec);
}

namespace EvsScreenFlow
{
	// 遊び始める。題名のときだけ移れる（名前の画面は無い。主人公の名は伏せる。DEC-216）。
	ELVATONSAGA_API bool StartNew(FEvsScreenFlowState& State);
	// 題名から「つづきから」。保存があるときだけ移れる（読み込みそのものは呼び出し側が行う）。
	ELVATONSAGA_API bool CanContinue(const FEvsScreenFlowState& State, bool bSaveExists);
	ELVATONSAGA_API bool Continue(FEvsScreenFlowState& State, bool bSaveExists);
	// ゲームのデータ（GameData）が読めないとき、題名に出す文（DEC-348）。先頭は見出し、続きは理由。読めていれば空。
	// 理由は初めの DataErrorMaxReasons 個だけで、長い理由は切る【仮】。残りは「ほか N 件」と書く（全部はログに出ている）。
	inline constexpr int32 DataErrorMaxReasons = 3;
	inline constexpr int32 DataErrorMaxChars = 120;
	ELVATONSAGA_API TArray<FString> DataErrorLines(bool bLoaded, const TArray<FString>& Errors);
	// 遊んでいるときだけメニューを開ける。
	ELVATONSAGA_API bool OpenMenu(FEvsScreenFlowState& State, EEvsMenuTab Tab);
	ELVATONSAGA_API bool CloseMenu(FEvsScreenFlowState& State);
	// メニューの項目を左右へ動かす。端では反対の端へ回る。メニューのときだけ動く。
	ELVATONSAGA_API bool CycleTab(FEvsScreenFlowState& State, int32 Direction);
	// 店の一覧（DEC-181）：遊んでいるときだけ開ける。開くと先頭の品を選ぶ。
	ELVATONSAGA_API bool OpenShop(FEvsScreenFlowState& State, FName ShopId);
	ELVATONSAGA_API bool CloseShop(FEvsScreenFlowState& State);
	// 店の一覧の「かう」と「うる」を切り替える。選んでいる行は先頭へ戻す。
	ELVATONSAGA_API bool ToggleShopSelling(FEvsScreenFlowState& State);
	// 並びが短くなったとき（最後の 1 つを売ったなど）、選んでいる行を並びの中へ収める。
	ELVATONSAGA_API void ClampShopCursor(FEvsScreenFlowState& State, int32 ItemCount);
	// 枠の画面（DEC-186）：記録は遊んでいるときだけ、読み込みは題名のときだけ開ける。閉じると元の画面へ戻る。
	ELVATONSAGA_API bool OpenSaveSlots(FEvsScreenFlowState& State, bool bLoad);
	ELVATONSAGA_API bool CloseSaveSlots(FEvsScreenFlowState& State);
	// 枠の画面で ↑↓。端で反対の端へ回る（記録は 3 枠、読み込みは自動を入れて 4 枠）。
	ELVATONSAGA_API bool MoveSlotCursor(FEvsScreenFlowState& State, int32 Direction);
	// 題名で ↑↓（DEC-345(1)）。2 行を回る。題名のときだけ動く。
	ELVATONSAGA_API bool MoveTitleCursor(FEvsScreenFlowState& State, int32 Direction);
	// マジックギルドの選択（DEC-190）：遊んでいるときだけ開ける。↑↓ で 2 つを回る。閉じると遊びへ戻る。
	inline constexpr int32 GuildReviveRow = 0;
	inline constexpr int32 GuildSaveRow = 1;
	// マジックギルドの、笛の記録・フライの登録の行（魂の保管所と同じ働き）。
	inline constexpr int32 GuildFluteRow = 2;
	inline constexpr int32 GuildFlyRow = 3;
	// 魂の保管所の行（bGuildVault のとき。GuildCursor の値）。
	inline constexpr int32 VaultSaveRow = 0;
	inline constexpr int32 VaultFluteRow = 1;
	inline constexpr int32 VaultFlyRow = 2;
	// bVault が真なら、魂の保管所の選択（3 つの行）。偽ならマジックギルド（4 つの行：いきかえらせる・きろくする・ふえにきろくする・フライをとうろくする）。
	ELVATONSAGA_API bool OpenGuildMenu(FEvsScreenFlowState& State, FName GuildId, bool bVault = false);
	ELVATONSAGA_API bool CloseGuildMenu(FEvsScreenFlowState& State);
	// 行を回る。端で反対の端へ回る。行の数は GuildRowCount。
	ELVATONSAGA_API bool MoveGuildCursor(FEvsScreenFlowState& State, int32 Direction);
	ELVATONSAGA_API int32 GuildRowCount(const FEvsScreenFlowState& State);
	// フライの行き先（FlyTownCast）を選ぶ画面を、遊んでいるときに開く。Count は登録した町の数（1 以上）。
	ELVATONSAGA_API bool OpenFlyTownChoice(FEvsScreenFlowState& State, int32 Count);
	// せいなるふねの行き先（ShipPort）を選ぶ画面を、遊んでいるときに開く。Count は行き先の数（1 以上）。
	ELVATONSAGA_API bool OpenShipChoice(FEvsScreenFlowState& State, int32 Count);
	// 酒場で雇う段（TavernHire）を選ぶ画面を、遊んでいるときに開く。Count は段の数（1 以上）。
	ELVATONSAGA_API bool OpenTavernHire(FEvsScreenFlowState& State, int32 Count);
	// 山を崩すかを聞く「はい・いいえ」（MountainAsk）を、遊んでいるときに開く。
	inline constexpr int32 MountainYesRow = 0;
	ELVATONSAGA_API bool OpenMountainAsk(FEvsScreenFlowState& State);
	// 開いている保管所・ギルドの選択を、「どの町を消すか」の選び（FlyTownReplace）へ切り替える。
	ELVATONSAGA_API bool SwitchToFlyReplace(FEvsScreenFlowState& State, int32 Count);
	// 保管所の選択の最初の行へ戻す（選びをやめたとき）。
	ELVATONSAGA_API bool BackToGuildRoot(FEvsScreenFlowState& State);
	// 空を飛んでいる画面（DEC-211）：遊んでいるときだけ入れる。終わると遊びへ戻る。
	ELVATONSAGA_API bool OpenFlight(FEvsScreenFlowState& State);
	ELVATONSAGA_API bool CloseFlight(FEvsScreenFlowState& State);
	// メニューの「設定」の行を ↑↓ で選ぶ。-1（項目の並び）〜最後の行を回る（DEC-188）。
	ELVATONSAGA_API bool MoveSettingsCursor(FEvsScreenFlowState& State, int32 Direction);
	// メニューから題名へ戻る（設定の項目で Enter。DEC-186）。
	ELVATONSAGA_API bool ReturnToTitle(FEvsScreenFlowState& State);
	// 遊んでいるときだけ、依頼を受けるかを聞く画面を開ける。閉じると遊びへ戻る。
	ELVATONSAGA_API bool OpenQuestOffer(FEvsScreenFlowState& State, FName QuestId);
	ELVATONSAGA_API bool CloseQuestOffer(FEvsScreenFlowState& State);
	// 選んでいる品を上下へ動かす。端では反対の端へ回る。店の一覧のときだけ動く。
	ELVATONSAGA_API bool MoveShopCursor(FEvsScreenFlowState& State, int32 Direction, int32 ItemCount);
	// 移動・攻撃などの遊びの入力を受けてよいか。
	ELVATONSAGA_API bool AllowsGameplayInput(const FEvsScreenFlowState& State);
	ELVATONSAGA_API const TCHAR* TabName(EEvsMenuTab Tab);
	// 題名画面の右下に出す版の文（利用者の決定 2026-12-06。仕様書 14.01.02）。版は設定ファイルの ProjectVersion。空なら何も出さない。
	ELVATONSAGA_API FString VersionText(const FString& ProjectVersion);
	// 設定ファイル（Config/DefaultGame.ini の GeneralProjectSettings）の版。
	ELVATONSAGA_API FString ProjectVersion();
}

// ---------------- コントローラーとマウスの振り分け（DEC-222） ----------------
// 同じボタンでも、遊んでいる間と、メニューや選ぶ画面で働きが違う。どの働きにするかをここで決める（画面の状態だけで決まる）。
// bFree は「画面が遊びで、戦闘のコマンドの窓も開いていない」とき true。窓が開いている間は、メニューと同じく選ぶ・決める・戻るに使う。
namespace EvsPadInput
{
	enum class EPadDir : uint8 { Up, Down, Left, Right };
	enum class EPadAct : uint8
	{
		None,
		Confirm,	// 決める（Enter）
		ThrowBall,	// たまを投げる（A・左クリック。DEC-223）
		OpenMenu,	// メニューを開く（Tab）
		Back,		// 戻る・閉じる（右クリック・Esc）
		CursorUp, CursorDown, TabPrev, TabNext,	// 選ぶ（↑ ↓ ← →）
		OrderFollow, OrderAttack, OrderHold,	// 号令（1・2・3）
		OrderClear,	// 全員の号令を取り消す（DEC-379(7)）
	};
	inline EPadAct ResolveA(bool bFree) { return bFree ? EPadAct::ThrowBall : EPadAct::Confirm; }
	// B：遊んでいる間は、号令が出ていれば取り消し、出ていなければメニューを開く。
	inline EPadAct ResolveB(bool bFree, bool bOrderActive = false) { return !bFree ? EPadAct::Back : bOrderActive ? EPadAct::OrderClear : EPadAct::OpenMenu; }
	// 管理画面の「行動」で、コントローラーのボタンに当てる編集（DEC-379(7)。固定）。
	enum class EBehaviorPadAct : uint8 { None, Add, AddIf, Remove, Indent, Outdent, CycleCondition };
	inline EBehaviorPadAct ResolveBehaviorKey(const FKey& Key)
	{
		return Key == EKeys::Gamepad_FaceButton_Top ? EBehaviorPadAct::Add
			: Key == EKeys::Gamepad_LeftTrigger ? EBehaviorPadAct::AddIf
			: Key == EKeys::Gamepad_FaceButton_Left ? EBehaviorPadAct::Remove
			: Key == EKeys::Gamepad_RightShoulder ? EBehaviorPadAct::Indent
			: Key == EKeys::Gamepad_LeftShoulder ? EBehaviorPadAct::Outdent
			: Key == EKeys::Gamepad_RightThumbstick ? EBehaviorPadAct::CycleCondition : EBehaviorPadAct::None;
	}
	// 十字キー：遊んでいる間は左・上・右が号令（追従・攻撃・待機）。下は何もしない。
	// 左スティックの上下左右（bFromStick）：遊んでいる間は何もしない（スティックは歩くのに使う）。
	// 戦闘のコマンドの窓が開いている間は、上下だけで選ぶ（窓は左右に動かさない）。
	inline EPadAct ResolveDir(EPadDir Dir, bool bFromStick, bool bFree, bool bCommandOpen)
	{
		if (bFree)
		{
			if (bFromStick)
			{
				return EPadAct::None;
			}
			switch (Dir)
			{
			case EPadDir::Left: return EPadAct::OrderFollow;
			case EPadDir::Up: return EPadAct::OrderAttack;
			case EPadDir::Right: return EPadAct::OrderHold;
			default: return EPadAct::None;
			}
		}
		switch (Dir)
		{
		case EPadDir::Up: return EPadAct::CursorUp;
		case EPadDir::Down: return EPadAct::CursorDown;
		case EPadDir::Left: return bCommandOpen ? EPadAct::None : EPadAct::TabPrev;
		default: return bCommandOpen ? EPadAct::None : EPadAct::TabNext;
		}
	}
}

// ---------------- 主人公の体当たり（DEC-201） ----------------
// 原作どおり、主人公の攻撃は体当たりだけ。敵へ向かって歩いて触れると、自動で攻撃の動きが出る。ボタンの攻撃・防御・回避は無い。
namespace EvsBump
{
	// 触れたとみなす距離（主人公の中心から敵の中心まで、水平）。【仮】
	inline constexpr float ReachCm = 130.f;
	// 歩く向きと敵の向きのずれが、この角度の余弦以上なら「向かっている」（60 度以内）。
	inline constexpr float FacingCos = 0.5f;
	// 1 回の体当たりで被害を与える範囲（触れた敵の足元が中心）。【仮】
	inline constexpr float HitRadiusCm = 70.f;
	// 敵へ向かって歩いていて、触れる距離にいるか。MoveDir は歩く向き（長さは問わない。0 なら歩いていない）。
	ELVATONSAGA_API bool IsBumping(const FVector2D& HeroPos, const FVector2D& MoveDir, const FVector2D& EnemyPos);
	// 敵の体に当たって止まる距離（主人公の中心から敵の中心まで、水平。利用者の決定 2026-12-06「ぶつかって止まる」）。触れる距離より短いので、押し続ければ攻撃が出続ける。【仮】
	inline constexpr float BlockCm = 90.f;
	// 歩く向き（長さは 1 まで）から、止まる距離より近い敵の方へ進む分を差し引く（横へずれる分は残す）。敵の中へは入らない。
	ELVATONSAGA_API FVector2D BlockMove(const FVector2D& HeroPos, const FVector2D& MoveDir, const TArray<FVector2D>& Enemies);
	// 攻撃の動きの番号を選ぶ（0〜Count-1）。前と同じ番号は続けない。Roll は乱数。
	ELVATONSAGA_API int32 PickVariant(int32 Previous, uint32 Roll, int32 Count);
}

// 巻物で魔法を覚える（DEC-224）。覚えられる職業は、巻物の品物の Jobs で決める（空なら誰でも）。
// 成り立たなければ何も変えずに理由を返す（巻物も減らさない）。
namespace EvsScroll
{
	// 1 人が持てる魔法の数（魔法の枠の数と同じ。DEC-218）。
	inline constexpr int32 MaxSpells = 8;
	// 巻物か（覚える魔法が決まっている品物）。
	ELVATONSAGA_API bool IsScroll(const FEvsItemDef& Item);
	// その人がいま持っている魔法：種類の魔法（Type の Spells）のあとに、覚えた魔法を足す。重複は 1 つにする。Type が無ければ覚えた魔法だけ。
	ELVATONSAGA_API TArray<FName> SpellsOf(const FEvsPartyMember& Member, const FEvsUnitTypeDef* Type);
	// 覚えられるか。職業が違う・もう持っている・魔法が 8 つで満杯のときは false と理由。
	ELVATONSAGA_API bool CanLearn(const FEvsPartyMember& Member, const TArray<FEvsUnitTypeDef>& Types, const FEvsItemDef& Item, FString& OutError);
	// 覚えさせる。成功したら、覚えた魔法を足して巻物を 1 つ減らす。失敗したら何も変えない。
	ELVATONSAGA_API bool Learn(FEvsPartyMember& Member, FEvsInventoryState& Inventory, const TArray<FEvsUnitTypeDef>& Types, const TArray<FEvsSpellDef>& Spells, const FEvsItemDef& Item, FString& OutMessage);
}

// ---------------- 場所の種類と、帰還の品・魔法（DEC-229 の (4)。仕様書 11.02.04） ----------------
// 場所に種類を持たせ、かぜのふえ・フライは地上と町だけ、いのりのわ・ステップはダンジョンの中だけで使えるようにする。
// 使えない所では断り、品は減らさない（笛は「笛が湿っている」）。
// いまは、ダンジョン・海・町の範囲をゲームの側が知らない（場所の中身は利用者が決める）。
// このため、種類の元になる事実（FPlaceFacts）は呼び出し側が渡す形にした。実際の場面につなぐのは、場所の範囲ができてから。
enum class EEvsPlaceKind : uint8
{
	Overworld,	// 地上
	Dungeon,	// ダンジョン（塔・洞窟・ほこら・地下）
	Sea,		// 海の上
	Town,		// 町
};

enum class EEvsTravelTool : uint8
{
	None,		// 帰還の品・魔法ではない
	WindFlute,	// かぜのふえ（品。使い捨て）
	PrayerRing,	// いのりのわ（品。使い捨て）
	Fly,		// フライ（魔法）
	Step,		// ステップ（魔法）
};

// しおかぜのふえ（DEC-417(1)）：海のそばの野で吹くと、しばらくのあいだ、ボスでない敵の気づく距離が縮む。
namespace EvsSeaQuiet
{
	ELVATONSAGA_API bool IsFlute(const FEvsItemDef& Item);
	// 使えるか。使えないときは OutError へ理由。品は減らさない。
	ELVATONSAGA_API bool CanUse(const FEvsItemDef& Item, int32 CountOwned, EEvsPlaceKind Place, double SeaDistanceM, FString& OutError);
	// いまの気づく距離の倍率。切れている・ダンジョンの中・海から遠いときは 1。
	ELVATONSAGA_API float NoticeScale(const FEvsItemDef& Item, double LeftSec, EEvsPlaceKind Place, double SeaDistanceM);
}

// 品の効き目の欄の検査（読み込みで使う）。誤りがあれば OutErrors へ足す。
namespace EvsItemCheck
{
	ELVATONSAGA_API void Effects(const FEvsItemDef& Item, TArray<FString>& OutErrors);
}

// せいなるふね（DEC-346(6)・372(3)・376(5)(6)）：持っていれば、桟橋で行き先を選び、桟橋のある町どうしを何度でも移れる。
namespace EvsShip
{
	inline const FName ShipItem(TEXT("key_seinaru_fune"));
	inline const FName SeaFogFlag(TEXT("story.ch09_sea_fog"));	// 沖の霧が晴れた印（DEC-469）

	ELVATONSAGA_API bool CanBoard(const FEvsInventoryState& Inventory, FString& OutError);
	// FromPier から行ける桟橋（別の町のもの。1 つの町に 1 つ。並びは施設の並び）。
	ELVATONSAGA_API TArray<FEvsServiceDef> Destinations(const TArray<FEvsServiceDef>& Services, FName FromPier);
	// 同じ並びから、印のある桟橋（FEvsPierDef::Flag）のうち、まだ印の立っていない所を除く。町でない桟橋（Town が空）は 1 つずつ数える（DEC-487）。
	ELVATONSAGA_API TArray<FEvsServiceDef> Destinations(const TArray<FEvsServiceDef>& Services, FName FromPier, TFunctionRef<bool(FName Flag)> HasFlag);
	// 行き先の一覧の見出し。沖の霧が晴れるまでは、出られないことを添える。
	ELVATONSAGA_API FString ChoiceHeader(bool bSeaFogged);
}

namespace EvsTravel
{
	// 町の範囲（円）。中心と半径は世界のデータの町（FEvsTownDef の Center・RadiusM）と同じ単位（m）。
	struct FTownCircle
	{
		FVector2D Center = FVector2D::ZeroVector;
		double RadiusM = 0.0;
	};

	// いま主人公のいる場所について、観測できた事実。
	struct FPlaceFacts
	{
		bool bInsideTown = false;	// 町の範囲の中（建物の中をふくむ）
		bool bInDungeon = false;	// ダンジョンの中（塔・洞窟・ほこら・地下）
		bool bOnSea = false;		// 海の上（船の上）
	};

	// 点が町の円の中にあるか。境目はふくむ。半径 0 以下の円は町にならない。
	ELVATONSAGA_API bool IsInsideTown(const FVector2D& PosM, const TArray<FTownCircle>& Towns);
	// 事実から場所の種類を決める。重なったときは 海 → ダンジョン → 町 → 地上 の順に採る
	// （船の上は海、町の中のほこらや地下はダンジョンの中として扱う）。
	ELVATONSAGA_API EEvsPlaceKind KindAt(const FPlaceFacts& Facts);
	ELVATONSAGA_API const TCHAR* KindName(EEvsPlaceKind Kind);

	// 品の ID から道具の種類（tool_kaze_no_fue → 笛、tool_inori_no_wa → 輪。それ以外は None）。
	ELVATONSAGA_API EEvsTravelTool ToolOfItem(FName ItemId);
	// その場所の種類で使えるか。使えないときは理由を OutError へ（笛は「笛が湿っている」）。
	ELVATONSAGA_API bool CanUse(EEvsTravelTool Tool, EEvsPlaceKind Kind, FString& OutError);
	// 品を使う。使えない場所・持っていない・入口の記録が無い（輪）ときは、何も変えず（品を減らさず）理由を返す。
	// 成功したら品を 1 つ減らす（笛も輪も使い捨て）。移動そのものは呼び出し側が行う。
	// bHasDungeonEntrance：入ったダンジョンの入口を覚えているか（輪はその外へ出るので必要）。
	ELVATONSAGA_API bool TryUseItem(FEvsInventoryState& Inventory, FName ItemId, EEvsPlaceKind Kind, bool bHasDungeonEntrance, FString& OutMessage);

	// 町の円の情報（ID と名前つき）。
	struct FTownSite
	{
		FName Id;
		FString Name;
		FVector2D Center = FVector2D::ZeroVector;	// m
		double RadiusM = 0.0;
	};

	// 点を含む町の番号。無ければ INDEX_NONE。円が重なるときは中心がいちばん近い町。半径 0 以下の町は数えない。
	ELVATONSAGA_API int32 FindTownAt(const FVector2D& PosM, const TArray<FTownSite>& Towns);

	// ---- 笛とフライの行き先（利用者の決定 2026-12-06。決定記録 DEC-206・211・214。地上と町の分だけつなぐ）----
	// 魂の保管所（FEvsServiceDef の Kind が SoulVault。いまのゲームで記録をする所のうち、町にあるもの）でだけ、町を登録する。
	// 笛：記録は 1 か所。新しく記録すると上書き。フライ：3 か所まで登録でき、唱えるときに登録した町から行き先を選ぶ。
	// 登録は進行の印（UEvsProgressSubsystem の Flags）に載せる。保存の形は変わらない（古い保存には無いので、空として読める）。
	//   town.flute.<町の ID> … 笛の記録（1 つだけ）
	//   town.fly.<町の ID>   … フライの登録（3 つまで）
	inline constexpr int32 MaxFlyTowns = 3;
	// 保管所のある町：Explicit（保管所の定義で町の ID を指定していれば）がその町の円の一覧にあればそれ。なければ、保管所の位置（PosM）を含む町。
	// 町の中でなければ NAME_None（ダンジョンなど、町ではない所の保管所は登録できない）。
	ELVATONSAGA_API FName TownOfVault(FName Explicit, const FVector2D& PosM, const TArray<FTownSite>& Towns);
	// 笛の記録。無ければ NAME_None。
	ELVATONSAGA_API FName FluteTown(const TArray<FName>& Flags);
	// 笛に記録する。すでに記録があれば上書きする（記録は 1 か所）。
	ELVATONSAGA_API void RecordFlute(TArray<FName>& Flags, FName TownId);
	// フライの登録（町の ID の並び順）。
	ELVATONSAGA_API TArray<FName> FlyTowns(const TArray<FName>& Flags);
	enum class ERegisterFly : uint8
	{
		Added,				// 登録した
		AlreadyRegistered,	// もう登録してある（何も変えない）
		Full,				// 3 か所が埋まっていて、登録できない（何も変えない。どれかを消すと登録できる）
		NoTown,				// 町の ID が空（何も変えない）
	};
	ELVATONSAGA_API ERegisterFly RegisterFly(TArray<FName>& Flags, FName TownId);
	// 登録している町 OldTown を消して NewTown を登録する。OldTown が登録されていない・NewTown がもう登録されているときは何も変えず false。
	ELVATONSAGA_API bool ReplaceFly(TArray<FName>& Flags, FName OldTown, FName NewTown);

	// ---- 空を飛ぶ道のり（DEC-211）：行き先へ弾道（放物線）を描いて 6 秒で飛ぶ。頂点は道のりでいちばん高い地面の 10m 上（最低 100m）。純粋な計算 ----
	// 【仮】定数。原作の資料にも決定記録にも高さ・速さ・時間の決まりが無い。
	inline constexpr double FlightClearanceCm = 1000.0;			// 頂点は、道のりでいちばん高い地面より、これだけ上（10m）
	inline constexpr double FlightMinApexCm = 10000.0;			// ただし頂点は、始めと終わりの高い方より最低これだけ上（100m）。近い所・同じ所でも、空を飛ぶ感じにする
	inline constexpr double RitualSec = 3.0;					// 記録の儀式で、町の広場を見せる時間（秒。DEC-343(1)）
	// 記録したときの文。Replaced は、消える前の町の名前（無ければ空。【仮】の言い方）。
	ELVATONSAGA_API FString RitualNotice(bool bFly, const FString& TownName, const FString& Replaced = FString());
	// 広場の点を、飛ぶときと同じ距離・見下ろしで見る目の位置。
	ELVATONSAGA_API FVector RitualEyeCm(const FVector& TargetCm, double YawDeg);
	inline constexpr double FlightSec = 6.0;					// 飛ぶ時間（秒）。距離によらず一定。ゆっくり加速し、頂点で最高速になり、ゆっくり降りる
	inline constexpr double FlightSampleStepCm = 500.0;		// 地面の高さを調べる間隔（道のりに沿って）
	struct FFlightPlan
	{
		FVector StartCm = FVector::ZeroVector;	// 足元の位置
		FVector EndCm = FVector::ZeroVector;
		double CruiseZCm = 0.0;					// 弾道の頂点の高さ
		double CruiseSec = 0.0;					// 飛ぶ時間（始めから終わりまで）
		double TotalSec() const { return CruiseSec; }
	};
	// 道のりを作る。GroundZ(XCm, YCm) は地面の高さ（cm）。始めと終わりを含め、直線に沿って調べた最も高い地面の 10m 上を頂点にする。
	ELVATONSAGA_API FFlightPlan MakeFlightPlan(const FVector& StartCm, const FVector& EndCm, TFunctionRef<double(double, double)> GroundZ);
	// 始めから ElapsedSec 秒後の位置（足元）。水平には一定の速さで進み、高さは放物線（頂点は途中）。0 より前は始め、全体の時間より後は終わり。
	ELVATONSAGA_API FVector FlightPosition(const FFlightPlan& Plan, double ElapsedSec);

	// 降りる所（DEC-341）：行き先の町の広場の中心に降りる。中心が空いていなければ（IsFree が偽）、中心から外へ
	// LandingStepM ずつ広げた円の上を、およそ LandingStepM おきに調べ、最初に空いている所を返す。MaxRadiusM まで無ければ中心を返し、bOutFound を偽にする。
	inline constexpr double LandingStepM = 1.0;
	inline constexpr double LandingClearM = 1.5;	// 人・施設の目印から、これより近い所には降りない
	ELVATONSAGA_API FVector2D FindLandingSpotM(const FVector2D& CenterM, double MaxRadiusM, TFunctionRef<bool(const FVector2D&)> IsFree, bool& bOutFound);

	// 移動の魔法の品（GrantsTravel）を手に入れたときに立てる、パーティー全体の「覚えた」印。知らない名前なら NAME_None。
	ELVATONSAGA_API FName LearnFlagFor(FName GrantsTravel);

	// フライの習得（原作の ROM どおり。区画 14 の $D95B：拾うとパーティー全体の印が立つ。職の制限は無い）。
	// 進行の印 magic.fly。フライの品（GrantsTravel が Fly）を宝箱から拾うと立つ。人ごとの「覚えている魔法」には載せない。
	ELVATONSAGA_API bool FlyLearned(const TArray<FName>& Flags);
	ELVATONSAGA_API void LearnFly(TArray<FName>& Flags);
	// フライを唱えられるか。同行中でない・全体の印が立っていない（bLearned が偽）・使えない場所・MP が足りないときは、理由を OutError へ。
	// Spell は travel が Fly の魔法の定義（MP の値は原作の ROM の表どおり 20）。CurrentMp はその人の MP。
	ELVATONSAGA_API bool CanCastFly(const FEvsPartyMember& Caster, bool bLearned, const FEvsSpellDef& Spell, float CurrentMp, EEvsPlaceKind Kind, FString& OutError);

	// ---- ダンジョンの入口の記憶と、いのりのわ・ステップ（説明書：塔や洞窟の中から、入った入口の外へ出る。利用者の依頼 2026-12-06）----
	// ダンジョンの範囲（m）。円か、向きが世界の軸にそろった長方形。場面を組み立てるとき、仮の場面のダンジョン（scenario_minimal.json の dungeons）から集める。
	// 試験の場は SetTravelDungeons で渡す。
	struct FDungeonSite
	{
		FName Id;
		FVector2D Center = FVector2D::ZeroVector;	// m
		double RadiusM = 0.0;	// 円の半径
		bool bHasExitTo = false;	// 出口のマスに立つと別の点へ出る（坑道。DEC-333）
		FVector2D ExitCellM = FVector2D::ZeroVector;	// 出口のマスの中心（m）
		double ExitCellHalfM = 0.0;	// 出口のマスの半分の大きさ（m）
		FVector2D ExitToM = FVector2D::ZeroVector;	// 出る先（m）
		int32 FloorCount = 1;	// 階の数。2 以上なら、出口は主人公の高さも見る（DEC-377）
		double ExitFloorZCm = 0.0;	// 出口のある階の床の高さ（FloorCount が 2 以上のときだけ使う）
		FVector2D HalfSizeM = FVector2D::ZeroVector;	// 長方形の半分の大きさ（X は南北、Y は東西）。どちらも正なら、円の代わりにこちらを使う
		bool bEnterFromExit = false;	// 出口の先（ExitToM）の口からも入れる（DEC-413(2)）
		FVector2D BackEntranceM = FVector2D::ZeroVector;	// 口から入った人が立つ点（m。出口のマスの隣）
	};
	// 点を含むダンジョンの番号。無ければ INDEX_NONE。範囲が重なるときは中心がいちばん近いもの。大きさ 0 以下の範囲は数えない。
	ELVATONSAGA_API int32 FindDungeonAt(const FVector2D& PosM, const TArray<FDungeonSite>& Dungeons);
	inline constexpr double MouthRadiusM = 3.0;	// 出口の先の口の大きさ（半径 m）【仮】
	inline constexpr double MouthMaxStepM = 30.0;	// 1 回の確かめ（0.25 秒）で動く距離の上限（m）。これより遠くへ動いたら、歩いたのではなく移された【仮】
	// 歩いて口へ入ったダンジョンの番号：PrevM が口の円の外、NowM が中で、口から入れるもの。無ければ INDEX_NONE。
	// 口の中に立ち続けている間と、飛んだ・読み込んだなどで遠くから移されて口に着いたときは、入ったことにしない。
	ELVATONSAGA_API int32 FindMouthEntered(const FVector2D& PrevM, const FVector2D& NowM, const TArray<FDungeonSite>& Dungeons);

	// 入ったダンジョンの入口の記憶（外へ出る先。cm）。進行の印 dungeon.entrance.<X>.<Y>（整数 cm）に 1 つだけ載せる。保存の形は変わらない。
	// 古い保存（この印が無い）は、入口を覚えていない扱いで読める。
	ELVATONSAGA_API bool EntranceOf(const TArray<FName>& Flags, FVector2D& OutPosCm);
	// 覚える。すでにあれば置き換える（入口は 1 つ）。
	ELVATONSAGA_API void RememberEntrance(TArray<FName>& Flags, const FVector2D& PosCm);
	// 忘れる。覚えていたら true。
	ELVATONSAGA_API bool ForgetEntrance(TArray<FName>& Flags);

	// 外から中へ入った瞬間を見つけて、入口を覚える見張り。毎回の場所の観測を Observe へ渡す。
	// 入口は「中へ入る直前に外で最後に立っていた位置」。外にいる間は、覚えていた入口を忘れる。
	// 最初の観測がすでに中のとき（保存を読み込んだ直後など）は、外の位置を知らないので、印はそのまま残す。
	struct FEntranceWatch
	{
		bool bHasOutside = false;
		FVector2D LastOutsideCm = FVector2D::ZeroVector;
		bool bWasInside = false;
		// 印を書き換えたら true。
		ELVATONSAGA_API bool Observe(bool bInDungeon, const FVector2D& PosCm, TArray<FName>& Flags);
	};

	// ステップの習得（フライと同じ：巻物を拾うとパーティー全体の印 magic.step が立ち、誰でも唱えられる。利用者の決定 2026-12-07）。
	ELVATONSAGA_API bool StepLearned(const TArray<FName>& Flags);
	ELVATONSAGA_API void LearnStep(TArray<FName>& Flags);

	// ステップ（魔法）を唱えられるか。同行中でない・まだ覚えていない（bLearned が偽）・ダンジョンの外・入口を覚えていない・MP が足りないときは、理由を OutError へ。
	// Spell は travel が Step の魔法の定義。MP の値は説明書にも原作にも無い【仮】で、定義のデータに従う。
	ELVATONSAGA_API bool CanCastStep(const FEvsPartyMember& Caster, bool bLearned, const FEvsSpellDef& Spell, float CurrentMp, EEvsPlaceKind Kind, bool bHasDungeonEntrance, FString& OutError);

	// ---- スルー（魔法。利用者の決定 2026-12-22：唱えると 15 秒のあいだ、決まった壁を貫通できる。扉は開かない。MP は 30【仮】）----
	// 壁を貫通できる時間（秒）。
	inline constexpr double ThroughSec = 15.0;
	// スルーの習得（フライ・ステップと同じ：巻物を拾うとパーティー全体の印 magic.through が立ち、誰でも唱えられる）。
	ELVATONSAGA_API bool ThroughLearned(const TArray<FName>& Flags);
	ELVATONSAGA_API void LearnThrough(TArray<FName>& Flags);
	// スルーを唱えられるか。同行中でない・まだ覚えていない（bLearned が偽）・MP が足りないときは、理由を OutError へ。
	// 場所の制限は無い（戦闘中は唱えられないが、それは呼ぶ側が断る）。Spell は travel が Through の魔法の定義。
	ELVATONSAGA_API bool CanCastThrough(const FEvsPartyMember& Caster, bool bLearned, const FEvsSpellDef& Spell, float CurrentMp, FString& OutError);
	// いま貫通できるか。唱えた時刻から数えた終わりの時刻（UntilSec）より前なら貫通できる。
	inline bool ThroughActive(double NowSec, double UntilSec) { return NowSec < UntilSec; }
}

// ---- 世界のレベルで出す敵の群れの出どころ（利用者の決定 2026-12-06：図鑑の敵はレベルエディターで置く）----
// 世界の文書（enemies.json。レベルの世界情報へ反映のときに書く）に群れが 1 つでもあれば、それを出す。
// 1 つも無ければ、今までの仮の場面（scenario_minimal.json の enemyGroups）を出す。
namespace EvsEnemySource
{
	enum class ESource : uint8
	{
		Scenario,	// 仮の場面の群れだけ（中心は場面の中心からの差）
		World,		// 世界の文書の群れだけ（中心は世界座標）
		Both,		// 世界の文書の群れと仮の場面の群れの両方（DEC-287）
	};

	// 出す群れ 1 つ。中心は世界座標（m）。
	struct FPlacedGroup
	{
		FName UnitType;
		int32 Count = 1;
		FVector2D CenterM = FVector2D::ZeroVector;
		float SpreadM = 10.f;
		FVector2D PackSeedBase = FVector2D::ZeroVector;	// 群れの数を決める種の元（場面の群れは書いてある中心のまま。数の決まりを今までと変えないため）
		bool bFromWorld = false;	// 世界の文書の群れか
	};

	// 出す群れの一覧（OutGroups）を作る。世界の文書の群れを先に、仮の場面の群れを後に、どちらも出す（DEC-287。DEC-277 の「どちらか一方」を置き換えた）。
	// 戻り値は、どちらの群れがあったか。ScenarioOrigin は場面の中心（m。場面の群れだけに足す）。
	ELVATONSAGA_API ESource Resolve(const TArray<FEvsWorldEnemyGroup>& WorldGroups, const TArray<FEvsEnemyGroupDef>& ScenarioGroups, const FVector2D& ScenarioOrigin, TArray<FPlacedGroup>& OutGroups);
	ELVATONSAGA_API const TCHAR* SourceName(ESource Source);
}

// 出す宝箱の出どころ（DEC-289）。世界のレベルの宝箱（世界の文書の chests.json）と、仮の場面の宝箱を両方出す。
namespace EvsChestSource
{
	// 出す宝箱の一覧（OutChests）を作る。世界の宝箱を先に、仮の場面の宝箱を後に並べる。
	// 世界の宝箱の位置（世界座標）は、場面の中心 ScenarioOrigin からの差に直す（仮の場面の宝箱と同じ書き方にそろえる）。
	// 名前（Id）が前の宝箱と重なる宝箱、品が ItemIds に無い・中身の無い・個数が 1〜99 でない世界の宝箱は出さず、理由を OutSkipped に足す
	// （開けた記録は名前で持つので、同じ名前の箱を 2 つ出さない）。
	ELVATONSAGA_API void Resolve(const TArray<FEvsWorldChest>& WorldChests, const TArray<FEvsChestDef>& ScenarioChests, const FVector2D& ScenarioOrigin, const TSet<FName>& ItemIds, TArray<FEvsChestDef>& OutChests, TArray<FString>& OutSkipped);
	// 開く印を確かめる（DEC-485）：その印を立てる敵（defeatFlag）がいない宝箱は、永遠に開かなくなるので、初めから開く箱に直して理由を OutWarnings に足す。
	ELVATONSAGA_API void DropDeadOpenFlags(TArray<FEvsChestDef>& Chests, const TArray<FEvsUnitTypeDef>& UnitTypes, TArray<FString>& OutWarnings);
}

// ラゴンの影を封印の間に出すかどうか（手引き 01 の手順 4。DEC-365）。
namespace EvsSeal
{
	// 封じた印。祈りを終えると、コードが立てる（FinishSealPrayer）。
	inline const FName SealedFlag(TEXT("story.ragon_sealed"));
	// 神殿の中にいて、第 8 章を終えていて、まだ封じていないとき真。第 8 章の手順は 3 つ（GameData/chapters.json）。
	// ChapterStep は 0 から数えるので、3 で章を終えた。「最後の手順に来た」だけでは真にしない（EvsChapter::AtLeast は使わない）。
	ELVATONSAGA_API bool ShouldShowShadows(FName ChapterId, int32 ChapterStep, bool bSealed, bool bHeroInTemple);
}
