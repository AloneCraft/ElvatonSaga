#pragma once

#include "CoreMinimal.h"

// ファミコン風の合成音（仕様書 17）。矩形波（デューティ比 12.5・25・50%）・三角波・ノイズの 3 種を、
// 音の高さ・長さ・音量の包絡（立ち上がりと消え際）・高さの滑りで並べた「音の譜」から、波形（16 ビットの PCM）を作る。
// エンジンの音の部品（USoundWave など）には依存しない素の関数だけで、同じ譜からはいつも同じ波形ができる（乱数を使わない）。
// 鳴らす側（UEvsAudioSubsystem）が、できた波形を手続き型の音へ流す。
namespace EvsChiptune
{
	inline constexpr int32 SampleRate = 44100;	// 1 秒あたりの標本の数。音は 1 チャンネル（モノラル）
	inline constexpr int32 MaxStepsPerNote = 64;	// 譜の 1 音の長さの上限（刻み）

	enum class EWave : uint8
	{
		Pulse12,	// 矩形波 デューティ比 12.5%
		Pulse25,	// 矩形波 25%
		Pulse50,	// 矩形波 50%
		Triangle,	// 三角波（16 段に粗くする。原作機の 4 ビット）
		Noise,		// ノイズ（15 ビットの帰還つきシフトレジスタ。高さは変わる速さ）
	};

	// 1 つの音。FreqHz が 0 以下なら休符。SlideToHz が 0 より大きければ、音の長さをかけて FreqHz からそこへ滑る。
	struct FNote
	{
		double FreqHz = 0.0;
		double SlideToHz = 0.0;
		double DurationSec = 0.0;
	};

	// 1 つのパート（同じ波形と包絡で鳴る音の並び）。
	struct FTrack
	{
		EWave Wave = EWave::Pulse50;
		float Volume = 1.f;			// 0〜1
		float AttackSec = 0.002f;	// 音の頭の立ち上がり（0 ならすぐ最大）
		float ReleaseSec = 0.03f;	// 音の終わりの消え際
		TArray<FNote> Notes;
	};

	// 音の譜 ＝ 同時に鳴るパートの集まり。
	struct FScore
	{
		TArray<FTrack> Tracks;
	};

	// 音名（C4・A#3・Bb3。大文字の A〜G、必要なら # か b、オクターブ 0〜8。A4 ＝ 440Hz）から周波数。正しくなければ -1。
	ELVATONSAGA_API double NoteFreq(const FString& Name);
	// 波形の名前（pulse12・pulse25・pulse50・triangle・noise）から。正しくなければ false。
	ELVATONSAGA_API bool ParseWave(const FString& Name, EWave& OutWave);
	// 譜の文字列を音の並びへ。空白で区切り、1 つは「音名[:刻み数]」・「音名>音名[:刻み数]」（滑り）・「R[:刻み数]」（休符）。
	// 刻み数の省略は 1。1 刻みの秒数は StepSec。正しくなければ false と理由。
	ELVATONSAGA_API bool ParseScore(const FString& Text, double StepSec, TArray<FNote>& OutNotes, FString& OutError);

	ELVATONSAGA_API double TrackLengthSec(const FTrack& Track);
	// いちばん長いパートの長さ（秒）。
	ELVATONSAGA_API double ScoreLengthSec(const FScore& Score);
	// 位相（0 以上 1 未満）での矩形波・三角波の値（-1〜1）。ノイズは位相を持たないので対象外（0 を返す）。
	ELVATONSAGA_API float WaveValue(EWave Wave, double Phase);
	// 音 1 つの音量の包絡（0〜1）。T は音の頭からの秒、Duration は音の長さ。
	ELVATONSAGA_API float Envelope(double T, double Duration, float AttackSec, float ReleaseSec);

	// 波形を作る。Gain（0〜1 の倍率。0 なら無音）をかけ、パートを足して 16 ビットの PCM にする。長さは譜の長さ。
	ELVATONSAGA_API void Render(const FScore& Score, float Gain, TArray<int16>& OutPcm);
}
