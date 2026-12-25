#pragma once

#include "CoreMinimal.h"

// イベントと会話（DEC-291。設計は 仕様書/実装仕様/イベントと会話の作り.md の 3・6 節）。
// 正本は GameData/events/<イベントID>.event.json。1 つのイベントは「始まり（start）」と「命令の並び（do）」でできる。
// ここは JSON を読む・確かめる（コンパイル）・命令を順に進めるだけで、ゲームの世界には触れない（進めるときに要ることは FContext で受け取る）。

// 命令の種類。
enum class EEvsEventCommand : uint8
{
	Say,	// 台詞を会話の窓に出す
	If,		// 条件で then / else のどちらかの塊を行う
	Flag,	// 物語の印を立てる
	Unflag,	// 物語の印を消す
	Offer,	// クエストの依頼（受けた accepted / 断った declined で塊を分ける）
	Report,	// クエストの報告（報酬を渡し、お礼の台詞を出す）
	Choose,	// 場合の並び（when と do の組）を上から見て、最初に当てはまる塊だけを行う。どれも当てはまらなければ else（DEC-294）
	Warp,	// イベントが終わったら、主人公を話せる人（Name）のそばへ移す（渡し舟。DEC-321）
	Camera,	// 次の台詞から、カメラを地点へ移す（Text が "x,y"：相手の町の中心からのずれ m。"hero" で主人公へ戻す。DEC-323）
	AddItem,	// 品（Name）を Count 個持ち物へ入れる（神殿でまきものを受け取る。DEC-379・387）
	RemoveItem,	// 品（Name）を Count 個減らす（足りなければ何もしない）
	AddGold,	// お金を増やす（Name に額の数字。DEC-431・437）
	Join,		// 人（Name に人物 ID の数字）を仲間に加える
	Away,		// 仲間（同上）を一時離脱させる（DEC-344(15)）
	Return,		// 離脱中の仲間（同上）を戻す
	PlayCinematic,	// 映像（Name にシーケンスの資産の名前）を流し、終わるまで待つ（DEC-374(8)）。資産が無ければ何もせず次へ進む
};

// 映像の役の当てはめ（playCinematic の cast。DEC-291(7)）。
struct FEvsEventRole
{
	FName Role;	// シーケンスの人物に付けた役の名前（例 門衛）
	FName Who;	// 当てはめる人（話せる人の ID か、主人公 "hero"）
};

struct ELVATONSAGA_API FEvsEventCommand
{
	EEvsEventCommand Kind = EEvsEventCommand::Say;
	FName Id;			// say：台詞の ID
	FName Who;			// say：話す人（省くとイベントの相手。"hero" は主人公）
	FString Text;		// say：本文。report・offer：省けば決まった文。camera：地点（"x,y" か "hero"）
	FString Cond;		// if：条件
	FName Name;			// flag・unflag：印。offer・report：クエスト。warp：移す先の話せる人。additem・removeitem：品。addgold：額。join・away・return：人物 ID。playCinematic：映像の名前
	int32 Count = 1;	// additem・removeitem：個数
	TArray<FEvsEventCommand> Then;	// if の then、offer の accepted、playCinematic の lines（映像の途中で出す台詞。書けるのは say だけ）
	TArray<FEvsEventCommand> Else;	// if の else、offer の declined、choose の else
	TArray<FEvsEventCommand> Cases;	// choose の場合（1 つずつ Kind は If・bCase は真。Cond が when、Then が do）
	bool bCase = false;	// choose の場合（if としては行わない）
	TArray<FEvsEventRole> Roles;	// playCinematic：役の当てはめ（cast）
	int32 Line = 1;		// JSON の中の位置（誤りを出す行と列）
	int32 Column = 1;
};

struct ELVATONSAGA_API FEvsEventDef
{
	FName Id;
	FString File;		// GameData からの相対の名前（例 events/ev_talker_a.event.json）。誤りの頭に付ける
	TArray<FName> By;	// きっかけ：talk（E・クリックで話しかける）・bump（ぶつかる）・use（相手の前で決まった品を使う。DEC-408）
	FName Who;			// 相手（話せる人の ID）
	bool bOnce = false;	// 一度だけ起きる（起きたら印「event.<ID>」を立てる）
	TArray<FEvsEventCommand> Do;
	int32 StartLine = 1;
};

// イベントの編集画面の「流す」「ここから流す」で、試しの場（PIE）へ渡すもの（DEC-291(5)）。記録には残さない。
struct ELVATONSAGA_API FEvsEventTrial
{
	FEvsEventDef Event;
	int32 FromLine = 0;		// 始める命令の行と列（FEvsEventCommand の Line・Column）。行が 0 なら始めから
	int32 FromColumn = 0;
	TMap<FString, bool> Conditions;	// 試しの印：条件の文 → 当てはまるか。ここに無い条件は、いまの状態で決まる
};

// 誤り（どのファイルの何行目か）。ToString で「ファイル(行,列): error: 中身」の形にする（VS Code などが行に印を付けられる形）。
struct ELVATONSAGA_API FEvsEventError
{
	FString File;
	int32 Line = 1;
	int32 Column = 1;
	FString Message;
	FString ToString() const;
};

namespace EvsEvent
{
	// 1 つのファイルの文を読む。読めない・知らない項目・型の違い・足りない項目を誤りに足す。誤りがあれば false（Out は読めた分）。
	ELVATONSAGA_API bool Parse(const FString& Text, const FString& File, FEvsEventDef& Out, TArray<FEvsEventError>& OutErrors);

	// シーケンスの中にある名前（映像の命令の検査に使う）。
	struct FCinematicNames
	{
		TArray<FName> Roles;	// 役の名前
		TArray<FName> Lines;	// 台詞の目印が指す台詞の ID
	};

	// 確かめるときに要る、ほかのデータの名前。
	struct FKnown
	{
		TSet<FName> Talkers;
		TMap<FName, FName> QuestGivers;	// クエスト → 依頼人
		TMap<FName, FName> QuestTargets;	// 話すクエスト → 相手（相手のイベントは、can_report で「届いた」を見分けられる）
		TMap<FName, int32> Chapters;		// 章 → 手順の数（条件 chapter:<章>.<番号> を確かめる）
		TSet<FName> StoryFlags;				// イベントのほかに立つ物語の印（章の筋の手順の印・ダンジョンのボスの印など。DEC-320・431）
		TSet<FName> Items;					// 品（命令 additem・removeitem と、条件 room:<品>・item:<品> を確かめる）
		TSet<int32> People;					// 人物 ID（命令 join・away・return を確かめる）
		TSet<FName> TownTalkers;			// 町を持つ話せる人（カメラの命令は、相手の町の中心を基準にする。DEC-323）
		TFunction<bool(FName, FCinematicNames&)> Cinematic;	// 映像の名前 → シーケンスの中の名前。シーケンスが無ければ false。空なら、シーケンスの中は確かめない
	};
	// 全部のイベントを一緒に確かめる（中身と指す先）：ID の重なり・同じ人に話しかけのイベントが二つ・台詞の ID の重なり・空の本文・
	// 塊の無い if・知らない条件・立たない印・無い人・無いクエスト・依頼人の違う依頼と報告・シーケンスと合わない役と目印。誤りがあれば false。
	ELVATONSAGA_API bool Validate(const TArray<FEvsEventDef>& Events, const FKnown& Known, TArray<FEvsEventError>& OutErrors);

	// GameData/events の *.event.json を全部読んで確かめる（ゲームの読み込み・Tools/event_check.bat・試験が同じものを呼ぶ）。
	// 誤りのあるイベントは OutEvents に入れない（ゲームはそのイベントを動かさない）。
	ELVATONSAGA_API void LoadDirectory(const FString& GameDataDir, const FKnown& Known, TArray<FEvsEventDef>& OutEvents, TArray<FEvsEventError>& OutErrors);

	// 話せる人に、そのきっかけで始まるイベント。無ければ nullptr。
	ELVATONSAGA_API const FEvsEventDef* FindFor(const TArray<FEvsEventDef>& Events, FName Who, FName By);

	// カメラか映像の命令を使う台本か（入れ子の中も見る）。使う台本だけ飛ばせる（DEC-349・370）。
	ELVATONSAGA_API bool UsesCamera(const FEvsEventDef& Event);

	// イベントの中で立てる印（flag）の一覧（試験と遊びの試験で、話すと立つ印を確かめるのに使う）。
	ELVATONSAGA_API void CollectFlags(const FEvsEventDef& Event, TArray<FName>& OutFlags);

	// イベントを JSON の文にする（編集画面の保存）。決まった並べ方と字下げで書くので、差分が読みやすい。
	// 中身の無い塊（else・accepted・declined）と、既定の値（once が偽・空の who・空の text）は書かない。
	// 項目だけの命令は 1 行に、塊を持つ命令は字下げして書く。Parse して ToJson し直しても同じ文になる。
	ELVATONSAGA_API FString ToJson(const FEvsEventDef& Event);

	// 条件 Cond の if 命令か choose の場合（最初に見つかったもの）。無ければ nullptr。
	ELVATONSAGA_API const FEvsEventCommand* FindIf(const FEvsEventDef& Event, const FString& Cond);
	// 条件 Cond の場合を持つ choose 命令（最初に見つかったもの）。無ければ nullptr。
	ELVATONSAGA_API const FEvsEventCommand* FindChoose(const FEvsEventDef& Event, const FString& Cond);
	// 塊のすぐ下にある台詞の本文を順に（入れ子の中は見ない）。
	ELVATONSAGA_API TArray<FString> SayTexts(const TArray<FEvsEventCommand>& Block);

	// 命令の種類の名前（say など）→ その命令に書ける項目（種類の名前を含む）。読み込みの検査と同じ表（書き方の決まり event.schema.json を作るのに使う）。
	ELVATONSAGA_API TMap<FString, TArray<FString>> CommandFields();

	// 映像の命令に書いた名前から、資産の場所（/Game/….名前）を求める。「/」で始まらなければ、映像の置き場からの名前。
	ELVATONSAGA_API FString CinematicObjectPath(const FString& Name);
	// 映像の置き場（最後は「/」）。
	ELVATONSAGA_API const TCHAR* CinematicRoot();

	// 台詞の話す人（who）に書ける、主人公（窓には主人公の名を出す。DEC-321）。
	inline const FName HeroSpeaker(TEXT("hero"));

	// 一度だけのイベントが済んだ印。
	ELVATONSAGA_API FName OnceFlag(FName EventId);

	// 会話の中だけで使う印か。立てても「物語が進んだ」のお知らせを出さない。
	ELVATONSAGA_API bool IsQuietFlag(FName Flag);

	// 命令を進めるときに、ゲームから受け取ること。
	struct FContext
	{
		TFunction<bool(FName)> HasFlag;
		TFunction<void(FName)> SetFlag;
		TFunction<void(FName)> ClearFlag;
		TFunction<bool(FName)> CanReport;	// 報告できる（目標を果たした）
		TFunction<bool(FName)> CanOffer;	// 依頼できる（まだ受けておらず、前提を満たす）
		TFunction<bool(FName, FString&)> Report;	// 報告する。お礼の文の中身（報酬）を返す
		TFunction<bool(FName, FString&)> Offer;		// 依頼の画面を開く。窓に出す文（題と説明）を返す
		TFunction<bool(FName, int32)> AtChapter;	// 章の手順まで来ているか（条件 chapter:<章>.<番号>。DEC-318）
		TFunction<bool(FName)> HasRoom;				// その品をもう 1 つ持てるか（条件 room:<品>）
		TFunction<bool(FName)> HasItem;				// その品を 1 つ以上持っているか（条件 item:<品>）
		TFunction<void(FName, int32)> AddItem;		// その品を持ち物へ入れる
		TFunction<void(FName, int32)> RemoveItem;	// その品を持ち物から減らす
		TFunction<void(int32)> AddGold;				// お金を増やす
		TFunction<void(int32)> Join;				// 仲間に加える
		TFunction<void(int32)> Away;				// 一時離脱させる
		TFunction<void(int32)> Return;				// 離脱中の人を戻す
		TFunction<void(FName)> Warp;				// イベントが終わったら、主人公をこの話せる人のそばへ移す（DEC-321）
		TFunction<bool(const FEvsEventCommand&)> PlayCinematic;	// 映像の命令を始める（役の当てはめと、途中の台詞も受け取る）。始められなければ（資産が無い）false
		TFunction<void(const FString&)> Camera;		// 次の台詞から、カメラを地点へ移す（"x,y" か "hero"。DEC-323）
		TFunction<bool(const FString&, bool&)> TrialCondition;	// 試しの印（編集画面）：答えを決めてある条件なら、答えを入れて true
	};

	// 命令 addgold の 1 回の額の上限。
	inline constexpr int32 MaxAddGold = 999999;

	// 命令を上から進める。台詞・依頼に来たら止まる。
	class ELVATONSAGA_API FRunner
	{
	public:
		enum class EStop : uint8
		{
			Line,		// 台詞を出した（窓で送られたら Continue）
			WaitOffer,	// 依頼の文を出し、受けるか断るかを待つ（決まったら Decide）
			WaitCinematic,	// 映像が終わるのを待つ（終わったら FinishCinematic）
			Finished,	// 終わった
		};
		bool IsRunning() const { return bRunning; }
		const FEvsEventDef* GetEvent() const { return bRunning ? &Current : nullptr; }
		FName GetWaitingOffer() const { return WaitingOffer; }
		// 始めて、最初に止まる所まで進める（前のイベントは捨てる）。
		EStop Start(const FEvsEventDef& InEvent, const FContext& Context, FName& OutWho, FString& OutText);
		// 途中の命令（行と列で選ぶ）から始める（編集画面の「ここから流す」）。手前の命令は行わず、一度だけの印も立てない。
		// 場合（when）を選んだときは、その場合の中身から。映像の中の台詞を選んだときは、その映像の始めから。命令が見つからなければ何も始めずに false。
		bool StartFrom(const FEvsEventDef& InEvent, int32 Line, int32 Column, const FContext& Context, EStop& OutStop, FName& OutWho, FString& OutText);
		// 最後に止まった命令（台詞・報告・依頼・映像）。動いていなければ nullptr。
		const FEvsEventCommand* GetShown() const { return bRunning ? Shown : nullptr; }
		// 台詞を送ったあとに続ける。
		EStop Continue(const FContext& Context, FName& OutWho, FString& OutText);
		// 依頼を受けた・断ったあとに続ける（accepted / declined の塊へ入る）。
		EStop Decide(bool bAccepted, const FContext& Context, FName& OutWho, FString& OutText);
		// 映像が終わったあとに続ける。映像を待っていなければ何もしない（終わりの合図が二度来ても、二度は進まない）。
		EStop FinishCinematic(const FContext& Context, FName& OutWho, FString& OutText);
		bool IsWaitingCinematic() const { return bWaitingCinematic; }
		// 残りを飛ばす（DEC-349(12)）：台詞とカメラだけ省き、状態を変える命令は全部行う。依頼に来たら止まって返事を待ち、返事のあとも飛ばし続ける。
		EStop Skip(const FContext& Context, FName& OutWho, FString& OutText);
		bool IsSkipping() const { return bSkipping; }
		void Stop();

	private:
		struct FFrame
		{
			const TArray<FEvsEventCommand>* Block = nullptr;
			int32 Index = 0;
		};
		EStop Run(const FContext& Context, FName& OutWho, FString& OutText);
		static bool FindFrames(const TArray<FEvsEventCommand>& Block, int32 Line, int32 Column, TArray<FFrame>& OutFrames);
		bool Test(const FString& Cond, const FContext& Context) const;
		// 動かしているイベントの写し（データを読み直しても、指す先が消えないように自分で持つ）。
		FEvsEventDef Current;
		bool bRunning = false;
		bool bSkipping = false;
		bool bWaitingCinematic = false;
		TArray<FFrame> Stack;
		const FEvsEventCommand* PendingOffer = nullptr;
		const FEvsEventCommand* Shown = nullptr;
		FName WaitingOffer;
	};
}
