#pragma once

#include "CoreMinimal.h"
#include "EvsGameTypes.h"
#include "EvsChiptune.h"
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

	// 場面：戦闘中なら Battle、そうでなくて町の中なら Town、それ以外は Field（地上）。
	ELVATONSAGA_API FName SceneOf(bool bInBattle, bool bInTown);

	// 表を引く。無ければ NAME_None。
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
}
