#pragma once

#include "CoreMinimal.h"
#include "EvsGameTypes.h"
#include "EvsChiptune.h"
#include "Sound/SoundAttenuation.h"
#include "EvsAudioTypes.generated.h"

// 音のデータ（GameData/audio.json。仕様書 17）。ゲームの出来事の名前 → 音の名前、場面の名前 → 曲の名前、
// 音の名前 → ファミコン風の譜（EvsChiptune）の 3 つの表。どの出来事にどの音を当てるかは、ここ（データ）だけで決まる。

// 1 つのパート。Score の書き方は EvsChiptune::ParseScore。
USTRUCT()
struct ELVATONSAGA_API FEvsAudioTrackDef
{
	GENERATED_BODY()
	UPROPERTY() FString Wave = TEXT("pulse50");	// pulse12・pulse25・pulse50・triangle・noise
	UPROPERTY() float Volume = 1.f;
	UPROPERTY() float AttackSec = 0.002f;
	UPROPERTY() float ReleaseSec = 0.03f;
	UPROPERTY() FString Score;
};

// 1 つの音（効果音か曲）。曲は最後まで鳴ったら頭へ戻って繰り返し、パートの長さはそろえる。
USTRUCT()
struct ELVATONSAGA_API FEvsAudioCueDef
{
	GENERATED_BODY()
	UPROPERTY() FName Id;
	UPROPERTY() FString Kind = TEXT("sfx");	// sfx（効果音）か music（曲）
	UPROPERTY() float StepSec = 0.1f;		// 譜の 1 刻みの秒数
	UPROPERTY() FString Status;				// provisional なら【仮】の譜
	UPROPERTY() FString Asset;				// 空でなければ、Quartz などの音の素材（/Game/... のパス）。取り込み済みなら譜の代わりに鳴らし、無ければ譜（Tracks）で鳴らす
	UPROPERTY() FString Note;				// 作った意図や、置き換える条件
	UPROPERTY() int32 Priority = 3;			// 効果音の重要度（1〜5。大きいほど重要）。同時に鳴る数の上限を超えたとき、小さいものから省く。曲では使わない。【仮】の分け方
	UPROPERTY() TArray<FEvsAudioTrackDef> Tracks;
};

USTRUCT()
struct ELVATONSAGA_API FEvsAudioEventDef
{
	GENERATED_BODY()
	UPROPERTY() FName Event;
	UPROPERTY() FName Cue;
};

USTRUCT()
struct ELVATONSAGA_API FEvsAudioSceneDef
{
	GENERATED_BODY()
	UPROPERTY() FName Scene;
	UPROPERTY() FName Music;
};

USTRUCT()
struct ELVATONSAGA_API FEvsAudioFile
{
	GENERATED_BODY()
	UPROPERTY() TArray<FEvsAudioCueDef> Cues;
	UPROPERTY() TArray<FEvsAudioEventDef> Events;
	UPROPERTY() TArray<FEvsAudioSceneDef> Scenes;
};

namespace EvsAudio
{
	// ゲームが音を求める出来事の名前（UEvsAudioSubsystem::RequestCue に渡す）。audio.json はこの全部に音を当てる。
	ELVATONSAGA_API const TArray<FName>& RequiredEvents();
	// 曲を切り替える場面の名前。audio.json はこの全部に曲を当てる。
	ELVATONSAGA_API const TArray<FName>& RequiredScenes();
	// 曲を当てても当てなくてもよい場面：ボス（Boss）と最後の敵（FinalBoss）の戦闘（DEC-345）。当てていなければ、FinalBoss → Boss → Battle の順に、当ててある曲を使う。
	ELVATONSAGA_API const TArray<FName>& OptionalScenes();

	// 戦っている相手の格（後ろほど強い）。戦闘の曲を選ぶのに使う。
	enum class EFoe : uint8
	{
		Normal,	// ふつうの敵
		Boss,	// ボスの印のある敵
		Final,	// 最後の敵（ゾーン）
	};
	ELVATONSAGA_API EFoe FoeOf(const FEvsUnitTypeDef& Type);

	// 音の出どころ：素材（Asset）か、譜（合成）か。
	enum class ESource : uint8
	{
		None,	// 音が無い（知らない音）
		Chip,	// 譜から合成した音
		Asset,	// 素材（USoundWave）
	};

	// 素材のパス（/Game/Evs/Audio/Quartz/Name.Name）の形。空でなく、/Game/ で始まり、パッケージ名と物の名前が同じ。
	ELVATONSAGA_API bool IsValidAssetPath(const FString& Path);
	// 素材のパスから、パッケージ名（/Game/Evs/Audio/Quartz/Name）。形が正しくなければ空。
	ELVATONSAGA_API FString AssetPackageOf(const FString& Path);

	// 場面（曲を替える単位）。上から先に当たったものを採る：
	//   題名の画面でゲームオーバーの後なら GameOver、題名の画面なら Title、戦闘中なら Battle（相手の格 Foe によって Boss か FinalBoss）、町の中なら Town、それ以外は Field（地上）。
	// 題名とゲームオーバーの画面は、ゲームが止まっているので戦闘・町より優先する。bGameOver は題名の画面のときだけ見る
	// （ゲームオーバーの後に遊び直すと、画面が題名でなくなるので GameOver ではなくなる）。
	ELVATONSAGA_API FName SceneOf(bool bInBattle, bool bInTown, bool bOnTitle = false, bool bGameOver = false, EFoe Foe = EFoe::Normal);

	// 字幕（設定の「音の字幕」。耳で聞けなくても出来事が分かるように、お知らせの行へ出す文字）。
	// 設定が切れているか、字幕を付けない出来事（剣・当たる音・メニューの音など、数が多いか画面で分かるもの）なら空。
	ELVATONSAGA_API FString CaptionFor(const FEvsSettings& Settings, FName Event);

	// 表を引く。無ければ NAME_None（曲を当てていない Boss と FinalBoss だけは、上の順で代わりの曲を返す）。
	ELVATONSAGA_API FName CueForEvent(const FEvsAudioFile& File, FName Event);
	ELVATONSAGA_API FName MusicForScene(const FEvsAudioFile& File, FName Scene);
	ELVATONSAGA_API const FEvsAudioCueDef* FindCue(const FEvsAudioFile& File, FName Cue);

	// 1 つの音の定義から、波形を作る譜へ。正しくなければ false と理由。
	ELVATONSAGA_API bool BuildScore(const FEvsAudioCueDef& Cue, EvsChiptune::FScore& OutScore, FString& OutError);

	// データの検査：音の名前の重複なし、種類が正しい、譜が読める、曲のパートの長さがそろう、
	// 必要な出来事と場面がすべて表にあり、指す先の音（出来事は効果音、場面は曲）がある。誤りは OutErrors へ。
	ELVATONSAGA_API void Validate(const FEvsAudioFile& File, TArray<FString>& OutErrors);

	// 音量の倍率（0〜1）。全体 × 曲か効果音（それぞれ 0〜100 を 100 で割る）。どちらかが 0 なら 0（無音）。
	ELVATONSAGA_API float Gain(const FEvsSettings& Settings, bool bMusic);

	// ---- 位置付きの戦いの音（DEC-345(15)・374(3)）----
	constexpr float SpatialFullCm = 500.f;		// ここまでは全音量
	constexpr float SpatialSilentCm = 4000.f;	// ここから聞こえない（敵が気づく距離と同じ）
	// 起きた場所から鳴らす出来事か（体当たり・たま・魔法・当たる・被害・敵と味方が倒れる）。ほかは位置を持たない。
	ELVATONSAGA_API bool IsSpatialEvent(FName Event);
	ELVATONSAGA_API FSoundAttenuationSettings MakeSfxAttenuation();
	// 聞こえる距離か。聞こえない音は部品を作らない（同時に鳴る数の上限を使わないため）。
	inline bool IsAudible(const FVector& ListenerCm, const FVector& SourceCm) { return FVector::Dist(ListenerCm, SourceCm) < SpatialSilentCm; }

	// ---- 同時に鳴る効果音の調停（画面なしで試せる純粋な関数）----
	constexpr int32 MaxActiveSfx = 8;			// 同時に鳴らす効果音の数
	constexpr int32 MinSfxPriority = 1;			// 重要度の下限（当たる音など）
	constexpr int32 MaxSfxPriority = 5;			// 重要度の上限（味方が倒れる・レベルが上がる・戦闘の始まりなど）
	constexpr int32 DefaultSfxPriority = 3;		// audio.json に書かないときの重要度

	// いま鳴っている効果音 1 つ。
	struct FSfxSlot
	{
		FName Cue;
		int32 Priority = DefaultSfxPriority;
		double StartTime = 0.0;	// 鳴らし始めた時刻（秒）
	};

	// 新しい効果音を鳴らしたいときの判定。
	struct FSfxArbitration
	{
		bool bPlay = true;				// false なら新しい音を省く（鳴らさない）
		int32 DropIndex = INDEX_NONE;	// bPlay のとき、止める既存の音の位置。INDEX_NONE なら空きがあって止めない
		FName DroppedCue;				// 省いた音の名前（止める既存の音か、鳴らさなかった新しい音。省かなければ NAME_None）
	};

	// 重要度を 1〜5 に収める。
	ELVATONSAGA_API int32 ClampSfxPriority(int32 Priority);
	// 鳴っている音の数が上限（MaxActive）に満たなければ、そのまま鳴らす。
	// 上限に達していたら、鳴っている音のうち重要度が最も低いもの（同じなら古い方、それも同じなら配列の前の方）を選び、
	// その重要度が新しい音以下なら、それを止めて新しい音を鳴らす。新しい音の方が低ければ、新しい音を省く。
	// 1 回の呼び出しで止めるのは 1 つだけ。数が上限を超えているときは、呼ぶ側が空くまで繰り返す。
	ELVATONSAGA_API FSfxArbitration ArbitrateSfx(const TArray<FSfxSlot>& Active, FName NewCue, int32 NewPriority, int32 MaxActive);
}
