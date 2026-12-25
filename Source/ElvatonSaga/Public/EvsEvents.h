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
	AddItem,	// 品（Name）を 1 つ持ち物へ入れる（神殿でまきものを受け取る。DEC-379・387）
	RemoveItem,	// 品（Name）を 1 つ持ち物から取り上げる（人に渡す品。DEC-355(5)・459）
	Join,	// 人（Name が人物 ID の数字）が仲間に加わる（DEC-461）
	Away,	// 仲間（Name が人物 ID の数字）が一時離脱する。名簿には残る（DEC-344(15)・461）
	Return,	// 離脱中の仲間（Name が人物 ID の数字）が戻る（DEC-461）
};

struct ELVATONSAGA_API FEvsEventCommand
{
	EEvsEventCommand Kind = EEvsEventCommand::Say;
	FName Id;			// say：台詞の ID
	FName Who;			// say：話す人（省くとイベントの相手。"hero" は主人公）
	FString Text;		// say：本文。report・offer：省けば決まった文。camera：地点（"x,y" か "hero"）
	FString Cond;		// if：条件
	FName Name;			// flag・unflag：印。offer・report：クエスト。warp：移す先の話せる人。additem・removeitem：品。join・away・return：人物 ID の数字
	TArray<FEvsEventCommand> Then;	// if の then、offer の accepted
	TArray<FEvsEventCommand> Else;	// if の else、offer の declined、choose の else
	TArray<FEvsEventCommand> Cases;	// choose の場合（1 つずつ Kind は If・bCase は真。Cond が when、Then が do）
	bool bCase = false;	// choose の場合（if としては行わない）
	int32 Line = 1;		// JSON の中の位置（誤りを出す行と列）
	int32 Column = 1;
};

struct ELVATONSAGA_API FEvsEventDef
{
	FName Id;
	FString File;		// GameData からの相対の名前（例 events/ev_talker_a.event.json）。誤りの頭に付ける
	TArray<FName> By;	// きっかけ：talk（E・クリックで話しかける）・bump（ぶつかる）
	FName Who;			// 相手（話せる人の ID）
	bool bOnce = false;	// 一度だけ起きる（起きたら印「event.<ID>」を立てる）
	TArray<FEvsEventCommand> Do;
	int32 StartLine = 1;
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

	// 確かめるときに要る、ほかのデータの名前。
	struct FKnown
	{
		TSet<FName> Talkers;
		TMap<FName, FName> QuestGivers;	// クエスト → 依頼人
		TMap<FName, FName> QuestTargets;	// 話すクエスト → 相手（相手のイベントは、can_report で「届いた」を見分けられる）
		TMap<FName, int32> Chapters;		// 章 → 手順の数（条件 chapter:<章>.<番号> を確かめる）
		TSet<FName> StoryFlags;				// イベントのほかに立つ物語の印（章の筋の手順の印。DEC-320）
		TSet<FName> Items;					// 品（命令 additem・removeitem と条件 room:<品>・item:<品> を確かめる）
		TSet<int32> People;					// 仲間になれる人（主人公を除く人物 ID。命令 join・away・return を確かめる）
		TSet<FName> TownTalkers;			// 町を持つ話せる人（カメラの命令は、相手の町の中心を基準にする。DEC-323）
	};
	// 全部のイベントを一緒に確かめる（中身と指す先）：ID の重なり・同じ人に話しかけのイベントが二つ・台詞の ID の重なり・空の本文・
	// 塊の無い if・知らない条件・立たない印・無い人・無いクエスト・依頼人の違う依頼と報告。誤りがあれば false。
	ELVATONSAGA_API bool Validate(const TArray<FEvsEventDef>& Events, const FKnown& Known, TArray<FEvsEventError>& OutErrors);

	// GameData/events の *.event.json を全部読んで確かめる（ゲームの読み込み・Tools/event_check.bat・試験が同じものを呼ぶ）。
	// 誤りのあるイベントは OutEvents に入れない（ゲームはそのイベントを動かさない）。
	ELVATONSAGA_API void LoadDirectory(const FString& GameDataDir, const FKnown& Known, TArray<FEvsEventDef>& OutEvents, TArray<FEvsEventError>& OutErrors);

	// 話せる人に、そのきっかけで始まるイベント。無ければ nullptr。
	ELVATONSAGA_API const FEvsEventDef* FindFor(const TArray<FEvsEventDef>& Events, FName Who, FName By);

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

	// 台詞の話す人（who）に書ける、主人公（窓には主人公の名を出す。DEC-321）。
	inline const FName HeroSpeaker(TEXT("hero"));

	// 一度だけのイベントが済んだ印。
	ELVATONSAGA_API FName OnceFlag(FName EventId);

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
		TFunction<bool(FName)> HasItem;				// その品を 1 つ以上持っているか（条件 item:<品>。DEC-443）
		TFunction<void(FName)> AddItem;				// その品を 1 つ持ち物へ入れる
		TFunction<void(FName)> RemoveItem;			// その品を 1 つ持ち物から取り上げる（無ければ何もしない）
		TFunction<void(int32)> Join;				// この人（人物 ID）を仲間に加える（もういれば何もしない）
		TFunction<void(int32)> Away;				// この仲間を一時離脱させる
		TFunction<void(int32)> Return;				// 離脱中の仲間を戻す
		TFunction<void(FName)> Warp;				// イベントが終わったら、主人公をこの話せる人のそばへ移す（DEC-321）
		TFunction<void(const FString&)> Camera;		// 次の台詞から、カメラを地点へ移す（"x,y" か "hero"。DEC-323）
	};

	// 命令を上から進める。台詞・依頼に来たら止まる。
	class ELVATONSAGA_API FRunner
	{
	public:
		enum class EStop : uint8
		{
			Line,		// 台詞を出した（窓で送られたら Continue）
			WaitOffer,	// 依頼の文を出し、受けるか断るかを待つ（決まったら Decide）
			Finished,	// 終わった
		};
		bool IsRunning() const { return bRunning; }
		const FEvsEventDef* GetEvent() const { return bRunning ? &Current : nullptr; }
		FName GetWaitingOffer() const { return WaitingOffer; }
		// 始めて、最初に止まる所まで進める（前のイベントは捨てる）。
		EStop Start(const FEvsEventDef& InEvent, const FContext& Context, FName& OutWho, FString& OutText);
		// 台詞を送ったあとに続ける。
		EStop Continue(const FContext& Context, FName& OutWho, FString& OutText);
		// 依頼を受けた・断ったあとに続ける（accepted / declined の塊へ入る）。
		EStop Decide(bool bAccepted, const FContext& Context, FName& OutWho, FString& OutText);
		void Stop();

	private:
		struct FFrame
		{
			const TArray<FEvsEventCommand>* Block = nullptr;
			int32 Index = 0;
		};
		EStop Run(const FContext& Context, FName& OutWho, FString& OutText);
		bool Test(const FString& Cond, const FContext& Context) const;
		// 動かしているイベントの写し（データを読み直しても、指す先が消えないように自分で持つ）。
		FEvsEventDef Current;
		bool bRunning = false;
		TArray<FFrame> Stack;
		const FEvsEventCommand* PendingOffer = nullptr;
		FName WaitingOffer;
	};
}
