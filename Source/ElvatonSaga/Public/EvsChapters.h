#pragma once

#include "CoreMinimal.h"
#include "EvsChapters.generated.h"

struct FEvsPersonDef;
struct FEvsItemDef;

// 物語の章（実装計画 段階5・DEC-318）。正本は GameData/chapters.json。
// 章は手順の並び。手順は「物語の印が立った」か「ある場所に着いた」で済み、済むと次の手順へ進む。
// 画面の隅には、章の名前といまの手順の目的を 1 行で出す。
// ここはデータの型と、ゲームの世界に触れない決まり（確かめる・済んだか・条件）だけを持つ。

// 場面の台詞 1 行。who が "hero" なら主人公の名前、空なら地の文（話す人の名前を出さない）。
USTRUCT()
struct ELVATONSAGA_API FEvsChapterLineDef
{
	GENERATED_BODY()

	UPROPERTY() FString Who;
	UPROPERTY() FString Text;
	// この行を出すときのカメラ（DEC-321。利用者の答え「カメラを各地へ動かす」）。空なら前の行のまま。
	// "x,y" は章の町の中心からのずれ（m）の地点を見下ろす。"hero" は主人公の後ろへ戻す。場面を閉じると必ず主人公へ戻る。
	UPROPERTY() FString Camera;
	// 地面の光る線（DEC-324。利用者の答え「線も地面に描く」）："on" でこの行から章の markLine を町の地面に描き、"off" で消す。
	// 空なら前の行のまま。場面を閉じると必ず消える。
	UPROPERTY() FString Mark;
};

// 手順。flags のどれかが立つ（allFlags なら全部立つ）か、place の場所（radiusM 以内）に主人公が着くと済む（どちらか一方だけを使う）。
// 済んだとき scene があれば、会話の窓に順に出す（ゲームの画で簡単に。DEC-312）。
USTRUCT()
struct ELVATONSAGA_API FEvsChapterStepDef
{
	GENERATED_BODY()

	UPROPERTY() FString Goal;				// 画面の隅に出す、いまの目的
	UPROPERTY() TArray<FName> Flags;		// どれか 1 つが立てば済む（story. で始まる印）
	UPROPERTY() bool AllFlags = false;		// 真なら、flags が全部立つと済む（敵を全部倒す手順。DEC-401）
	UPROPERTY() FVector2D Place = FVector2D::ZeroVector;	// 着く場所（m。world が偽なら章の町の中心からのずれ）
	UPROPERTY() bool World = false;
	UPROPERTY() double RadiusM = 0.0;		// 0 なら場所を使わない
	UPROPERTY() TArray<FEvsChapterLineDef> Scene;
	// 済んだとき、scene の前に 1 回だけ流す映像（DEC-445。手引き 49）。名前の書き方は台本の playCinematic と同じ。空なら流さない。
	UPROPERTY() FString Cinematic;
	// 済んだとき、ゲームの中の時刻を送る（脚本の「その日の夜」「翌朝」。DEC-318 の (6)）。
	// setHours が 0 以上ならその時刻（0〜24 未満）にし、nextDay が真なら日を 1 つ進める。
	UPROPERTY() double SetHours = -1.0;
	UPROPERTY() bool NextDay = false;
	// 章の筋（strands）を全部終えたら済む手順（DEC-320）。印と場所は書かない。この手順にいる間だけ、筋が進む。
	UPROPERTY() bool AllStrands = false;
	// 済んだとき、主人公の名をこれにする（第 4 章の鎧の預かり札。DEC-216・321）。名は仲間の一覧に入り、保存に残る。
	UPROPERTY() FString HeroName;
	// 済んだあと、世界をこの形にする（DEC-321）。"bridgeSpan:<橋の ID>"（橋の真ん中が抜ける）・"riverRefill:<川の ID>"（干上がった川に水が戻る）。
	// 読み込みのときも、済んだ手順の分を当て直す。
	UPROPERTY() TArray<FString> WorldChanges;
	// 済んだとき、仲間に加わる人の人物 ID（people.json。DEC-355(1)）。
	UPROPERTY() TArray<int32> JoinPeople;
	// 済んだとき、主人公が受け取る貴重品（items.json の ID。1 つずつ。DEC-355）。giveFrom は、お知らせに出す渡す人の名（空なら出さない）。
	UPROPERTY() TArray<FName> GiveItems;
	UPROPERTY() FString GiveFrom;
	// この手順の行き先の町の ID。空なら章の町。占い師の案内だけが使う（場所で済む手順は、場所のほうを言う）。
	UPROPERTY() FString Town;
};

// 筋：好きな順に進められる、手順の並び（第 3 章の「三筋」。DEC-320）。筋の手順が済むと、印
// story.<章>_<筋>_<番号>（番号は済んだ手順の数）が立つ。会話の台本は、この印で台詞を分ける。
USTRUCT()
struct ELVATONSAGA_API FEvsChapterStrandDef
{
	GENERATED_BODY()

	UPROPERTY() FName Id;					// south など（印の名前に使う）
	UPROPERTY() FString Name;				// 画面の隅に出す筋の名前（「南岸」）
	UPROPERTY() TArray<FEvsChapterStepDef> Steps;
};

// 章の敵（DEC-325）：章の町（か、town・dungeon で書いた所）の決まった場所に、決まった間だけ出る敵。倒すと印が立ち（手順の flags に書ける）、二度と出ない。
// 倒さずに出る間が終わると消える。読み直しや、はじめからでも、条件どおりに出し直す。
USTRUCT()
struct ELVATONSAGA_API FEvsChapterFoeDef
{
	GENERATED_BODY()

	UPROPERTY() FName Id;					// ch07_guard1 など（すべての章で重ならない）
	UPROPERTY() FName Unit;					// unit_types.json の敵の種類
	// 位置の基準（話せる人と同じ書き方。DEC-401）。どちらも空なら章の町の中心。書いた所が世界に無ければ、出さない。
	UPROPERTY() FString Town;				// 町の ID
	UPROPERTY() FString Dungeon;			// ダンジョンの名前（key）。town と一緒に書けない
	UPROPERTY() FName Spot;					// entrance・mid・far。dungeon があるときだけ書く
	UPROPERTY() FVector2D Place = FVector2D::ZeroVector;	// 立つ場所（m。基準の点からのずれ）
	UPROPERTY() FString From;				// 出始める条件（話せる人の from と同じ形。空ならいつも）
	UPROPERTY() FString Until;				// 消える条件（空なら倒すまで）
	UPROPERTY() FName Flag;					// 倒すと立つ印（story. で始まる）
	UPROPERTY() bool Stopped = false;		// 出ている間ずっと、魔法「ストップ」で止まっている（第 7 章でノバンが止めた番人）
	// 逃げ場（第 8 章のゾーン。DEC-326）：体力が refugeBelow（最大の割合）を切ると逃げ場へ走り、着くと体力を取り戻す。
	// 逃げ場の refugeBlockM 以内に味方（主人公か仲間）がいると、塞がれて広場で戦い続ける。0 なら逃げ場を使わない。
	UPROPERTY() FVector2D Refuge = FVector2D::ZeroVector;	// 逃げ場（m。基準の点からのずれ）
	UPROPERTY() double RefugeBelow = 0.0;
	UPROPERTY() double RefugeBlockM = 3.0;
};

USTRUCT()
struct ELVATONSAGA_API FEvsChapterDef
{
	GENERATED_BODY()

	UPROPERTY() FName Id;					// ch01 など
	UPROPERTY() int32 Number = 1;			// 第何章か
	UPROPERTY() FString Title;				// 章の名前（「舟の出ない朝」）
	UPROPERTY() FName StartFlag;			// この印が立つまで、前の章を終えても始まらない（DEC-401）。空なら続けて始まる
	UPROPERTY() FString Town;				// 章の町（世界の町の ID）。場所と出発点の基準
	UPROPERTY() FVector2D Start = FVector2D::ZeroVector;	// はじめからの出発点（m。町の中心からのずれ）
	UPROPERTY() FString OpeningCinematic;	// 題名の「はじめから」で始めた直後に流す映像（最初の章だけに書ける。DEC-445）
	UPROPERTY() TArray<FEvsChapterStepDef> Steps;
	UPROPERTY() FString EndText;			// 章を終えたとき、画面の隅に出す文
	UPROPERTY() TArray<FEvsChapterStrandDef> Strands;	// 好きな順に進める筋（allStrands の手順で使う）
	UPROPERTY() bool FreezeTime = false;	// この章の間は、ゲームの中の時刻を進めない（脚本「準備中は夜にならない」。DEC-320）
	// 場面の行の mark で地面に描く、閉じた線の角（m。章の町の中心からのずれ）。第 6 章の封印の範囲（DEC-324）。
	UPROPERTY() TArray<FVector2D> MarkLine;
	UPROPERTY() TArray<FEvsChapterFoeDef> Foes;	// 章の敵（DEC-325）
};

USTRUCT()
struct ELVATONSAGA_API FEvsChapterFile
{
	GENERATED_BODY()

	UPROPERTY() TArray<FEvsChapterDef> Chapters;
};

namespace EvsChapter
{
	// はじめからの章。
	inline const FName FirstChapter(TEXT("ch01"));

	// 章のデータを確かめる：ID の重なり・空の名前・手順が無い・目的が空・印と場所の両方か、どちらも無い・
	// 印が story. で始まらない・半径が負。StoryFlags が空でなければ、手順の印がイベントで立つかも確かめる。誤りがあれば false。
	ELVATONSAGA_API bool Validate(const FEvsChapterFile& File, const TSet<FName>& StoryFlags, TArray<FString>& OutErrors);

	ELVATONSAGA_API const FEvsChapterDef* Find(const FEvsChapterFile& File, FName ChapterId);
	// 並びで次の章（最後の章なら nullptr）。章を終えたら、ゲームは次の章の最初の手順へ進む。
	ELVATONSAGA_API const FEvsChapterDef* Next(const FEvsChapterFile& File, FName ChapterId);

	// 次の章。無いか、始まる印（startFlag）がまだ立っていなければ nullptr。
	ELVATONSAGA_API const FEvsChapterDef* NextReady(const FEvsChapterFile& File, FName ChapterId, TFunctionRef<bool(FName)> HasFlag);

	// 「はじめから」の直後に流す映像。最初の章の最初の手順にいるときだけ返す（続きから始めたときに流さない）。無ければ空。
	ELVATONSAGA_API FString OpeningCinematic(const FEvsChapterFile& File, FName ChapterId, int32 Step);
	// 章のデータが指す映像の名前を、書いた順に全部集める（重なりはそのまま）。配布物へ入れる一覧に使う。
	ELVATONSAGA_API TArray<FString> CollectCinematics(const FEvsChapterFile& File);
	// この起動で、章の映像を流してよいか。検証用の起動（画面を見る人のいない起動と、場面を決めて始める起動）では流さない。
	ELVATONSAGA_API bool AllowsCinematics(const TCHAR* CommandLine);

	// 手順が済んだか。HeroM は主人公の位置（m）、TownCenterM は章の町の中心（町が無ければ bHasTown を偽に）。
	ELVATONSAGA_API bool IsStepDone(const FEvsChapterStepDef& Step, TFunctionRef<bool(FName)> HasFlag, const FVector2D& HeroM, const FVector2D& TownCenterM, bool bHasTown);

	// 手順の場所（世界の m）。町を基準にする場所で町が無ければ false。
	ELVATONSAGA_API bool PlaceWorldM(const FEvsChapterStepDef& Step, const FVector2D& TownCenterM, bool bHasTown, FVector2D& OutM);

	// イベントの条件「chapter:<章>.<手順の番号>」（1 から数える）：いまの章が <章> より後か、<章> で、いまの手順がその番号以上か。
	// 章を終えたあと（Step が手順の数）は、その章のどの番号でも真。Step は 0 から数える、いまの手順。
	ELVATONSAGA_API bool AtLeast(const FEvsChapterFile& File, FName CurrentChapter, int32 CurrentStep, FName Chapter, int32 StepNumber);
	// 条件の文を分ける。形が違えば false。
	ELVATONSAGA_API bool ParseCondition(const FString& Cond, FName& OutChapter, int32& OutStepNumber);
	inline const TCHAR* ConditionPrefix = TEXT("chapter:");

	// 画面の隅の 1 行（「第 1 章　舟の出ない朝｜魚屋と話す」）。章を終えていれば EndText。
	// 筋の手順（allStrands）では、終えていない筋の「名前：目的」を「／」で並べて添える（HasFlag が要る）。
	ELVATONSAGA_API FString HudLine(const FEvsChapterDef& Chapter, int32 Step);
	ELVATONSAGA_API FString HudLine(const FEvsChapterDef& Chapter, int32 Step, TFunctionRef<bool(FName)> HasFlag);

	// 占い師の話（DEC-371(2)）：章のデータの目的と、行き先の町の名前だけから作る。町の名前が空なら、その行は出さない。
	ELVATONSAGA_API TArray<FEvsChapterLineDef> FortuneLines(const FEvsChapterDef& Chapter, int32 Step, TFunctionRef<bool(FName)> HasFlag, const FString& PlaceTownName);

	// 筋の手順が済んだ印（Number は済んだ手順の数、1 から）。
	ELVATONSAGA_API FName StrandFlag(FName ChapterId, FName StrandId, int32 Number);
	// 筋の、いまの手順（0 から。済んだ手順の数）。
	ELVATONSAGA_API int32 StrandStep(const FEvsChapterDef& Chapter, const FEvsChapterStrandDef& Strand, TFunctionRef<bool(FName)> HasFlag);
	// 章の筋がすべて済んだか。
	ELVATONSAGA_API bool AllStrandsDone(const FEvsChapterDef& Chapter, TFunctionRef<bool(FName)> HasFlag);
	// 章の仕組みが立てる印（筋の手順の印）を全部集める（会話の台本の条件の確かめに使う）。
	ELVATONSAGA_API void CollectAutoFlags(const FEvsChapterFile& File, TSet<FName>& OutFlags);
	// 台本でなく、コードが立てる物語の印を集める（ラゴンを封じた印）。
	ELVATONSAGA_API void CollectCodeFlags(TSet<FName>& OutFlags);
	// 逃げ場を塞がれたときに立つ印（倒すと立つ印 + "_blocked"。DEC-326）。逃げ場の無い敵は None。
	ELVATONSAGA_API FName FoeBlockedFlag(const FEvsChapterFoeDef& Foe);
	// 章の敵を倒すと立つ印（と、逃げ場を塞がれた印）を集める（DEC-325・326）。
	ELVATONSAGA_API void CollectFoeFlags(const FEvsChapterFile& File, TSet<FName>& OutFlags);
	// 章の敵が、いま出ているべきか：出る間の中にいて、まだ倒していない。章の町は Chapter（敵を持つ章）。
	ELVATONSAGA_API bool IsFoePresent(const FEvsChapterFile& File, FName CurrentChapter, int32 CurrentStep, const FEvsChapterFoeDef& Foe, TFunctionRef<bool(FName)> HasFlag);

	// 1 つだけ進める（ゲームは 1 フレームに 1 つ）。済んだものを返す。何も済まなければ Step は nullptr。
	struct FAdvance
	{
		const FEvsChapterStepDef* Step = nullptr;		// 済んだ手順（筋の手順か、章の手順）
		const FEvsChapterStrandDef* Strand = nullptr;	// 筋の手順なら、その筋
		bool bStrandFinished = false;					// その筋の最後の手順だった
	};
	ELVATONSAGA_API FAdvance Advance(const FEvsChapterDef& Chapter, int32& InOutStep, TFunctionRef<bool(FName)> HasFlag, TFunctionRef<void(FName)> SetFlag, const FVector2D& HeroM, const FVector2D& TownCenterM, bool bHasTown);

	// 場面の LineIndex 行目を出すときのカメラ：その行か、前の行のうち最後に書かれたカメラ。無ければ false（主人公のまま）。
	// bOutHero が真なら主人公へ戻す。偽なら OutLocalM（章の町の中心からのずれ、m）を見下ろす。
	ELVATONSAGA_API bool SceneCameraAt(const TArray<FEvsChapterLineDef>& Lines, int32 LineIndex, bool& bOutHero, FVector2D& OutLocalM);
	// カメラの文を分ける（"hero" か "x,y"）。形が違えば false。
	ELVATONSAGA_API bool ParseCamera(const FString& Camera, bool& bOutHero, FVector2D& OutLocalM);

	// 世界の変化の文を分ける（"bridgeSpan:<ID>"・"riverRefill:<ID>"・"mountainBreak:<ID>"）。形が違えば false。
	// mountainBreak は塞ぐ山の表（mountain_breaks.json）の印が決めるので、章の手順には書けない。
	enum class EWorldChange : uint8 { BridgeSpan, RiverRefill, MountainBreak };
	ELVATONSAGA_API bool ParseWorldChange(const FString& Change, EWorldChange& OutKind, FString& OutId);
	// 章のデータに書かれた世界の変化の全部と、いまの進み（CurrentChapter のいまの手順 CurrentStep）までに済んだ手順の分（OutDone）。
	// 章の並びで CurrentChapter より前の章の手順と、CurrentChapter の CurrentStep より前の手順が済んだもの。
	ELVATONSAGA_API void CollectWorldChanges(const FEvsChapterFile& File, FName CurrentChapter, int32 CurrentStep, TArray<FString>& OutAll, TSet<FString>& OutDone);

	// 手順で加わる人（joinPeople）を確かめる：いない人・主人公・始めからいる人・同じ人が 2 か所。誤りがあれば false。
	ELVATONSAGA_API bool ValidateJoiners(const FEvsChapterFile& File, const TArray<FEvsPersonDef>& People, TArray<FString>& OutErrors);
	// いまの進みまでに済んだ手順（筋の手順も）で加わる人を、章の並びの順に集める。
	ELVATONSAGA_API void CollectJoiners(const FEvsChapterFile& File, FName CurrentChapter, int32 CurrentStep, TFunctionRef<bool(FName)> HasFlag, TArray<int32>& OutPersonIds);

	// 手順で渡す品（giveItems）を確かめる：無い品・貴重品でない品・同じ品が 2 か所・品が無いのに giveFrom だけ。誤りがあれば false。
	ELVATONSAGA_API bool ValidateGifts(const FEvsChapterFile& File, const TArray<FEvsItemDef>& Items, TArray<FString>& OutErrors);
	// いまの進みまでに済んだ手順（筋の手順も）で渡す品を、章の並びの順に集める。
	ELVATONSAGA_API void CollectGifts(const FEvsChapterFile& File, FName CurrentChapter, int32 CurrentStep, TFunctionRef<bool(FName)> HasFlag, TArray<FName>& OutItemIds);
	// その品を渡した印。あとで品が無くなっても、読み込みでもう一度渡さない。story. で始めない（台本の印と混ぜない）。
	ELVATONSAGA_API FName GiftFlag(FName ItemId);

	// 話せる人がいまいるか：from（空なら初めから）の条件が真で、until（空なら終わりまで）の条件が偽。条件は chapter:<章>.<番号>。
	ELVATONSAGA_API bool IsPresent(const FEvsChapterFile& File, FName CurrentChapter, int32 CurrentStep, const FString& From, const FString& Until);
	// from・until に物語の印（story. で始まる）も書ける形（DEC-324）。印の条件は、その印が立っていれば真。
	ELVATONSAGA_API bool IsPresent(const FEvsChapterFile& File, FName CurrentChapter, int32 CurrentStep, const FString& From, const FString& Until, TFunctionRef<bool(FName)> HasFlag);
	// 場面の LineIndex 行目までで、地面の光る線を出しているか（最後に書いた mark が "on"）。
	ELVATONSAGA_API bool SceneMarkAt(const TArray<FEvsChapterLineDef>& Lines, int32 LineIndex);
}
