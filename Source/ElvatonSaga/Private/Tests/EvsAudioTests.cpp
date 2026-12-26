// 音（仕様書 17）の試験。ファミコン風の合成（EvsChiptune）の波形・決定性・音量 0 の無音、audio.json の表（出来事 → 音、場面 → 曲）の検査、
// 場面の切り替えで曲が変わること。確かめるのは外から見える結果だけ：できた波形・表を引いた結果・選んだ曲の名前。
// 音を出す装置が無い環境（-nosound・画面なしの試験）でも落ちないこと：鳴らせないときは false を返し、曲の名前は装置が無くても変わる。
// 確かめない：実際に耳で聞こえること・音の良し悪し（手での確認。装置のある環境で聞く）。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "JsonObjectConverter.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "EvsChiptune.h"
#include "EvsAudioTypes.h"
#include "EvsGameSubsystems.h"
#include "EvsUnitSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsAudioTest
{
	const EAutomationTestFlags AudioTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	// 1 パートだけの譜。
	EvsChiptune::FScore AudioMakeScore(EvsChiptune::EWave Wave, float Volume, const FString& Text, double StepSec, float Attack = 0.f, float Release = 0.f)
	{
		EvsChiptune::FScore Score;
		EvsChiptune::FTrack Track;
		Track.Wave = Wave;
		Track.Volume = Volume;
		Track.AttackSec = Attack;
		Track.ReleaseSec = Release;
		FString Error;
		EvsChiptune::ParseScore(Text, StepSec, Track.Notes, Error);
		Score.Tracks.Add(MoveTemp(Track));
		return Score;
	}

	int32 AudioPeakOf(const TArray<int16>& Pcm)
	{
		int32 Peak = 0;
		for (const int16 Sample : Pcm)
		{
			Peak = FMath::Max(Peak, FMath::Abs(static_cast<int32>(Sample)));
		}
		return Peak;
	}

	int32 AudioSignChanges(const TArray<int16>& Pcm, int32 From, int32 To)
	{
		int32 Count = 0;
		for (int32 Index = From + 1; Index < To; ++Index)
		{
			Count += ((Pcm[Index - 1] < 0) != (Pcm[Index] < 0)) ? 1 : 0;
		}
		return Count;
	}

	bool AudioLoadFile(FEvsAudioFile& OutFile)
	{
		FString Text;
		const FString Path = UEvsMasterDataSubsystem::GetGameDataDirectory() / TEXT("audio.json");
		return FFileHelper::LoadFileToString(Text, *Path) && FJsonObjectConverter::JsonObjectStringToUStruct(Text, &OutFile, 0, 0);
	}

	bool AudioHasError(const TArray<FString>& Errors, const FString& Part)
	{
		return Errors.ContainsByPredicate([&Part](const FString& Error) { return Error.Contains(Part); });
	}
}

using namespace EvsAudioTest;

// 同じ譜からはいつも同じ波形ができ、違う譜からは違う波形ができる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsAudioDeterminismTest, "Evs.Game.Audio.Chiptune.Deterministic", AudioTestFlags)
bool FEvsAudioDeterminismTest::RunTest(const FString& Parameters)
{
	const FString Text = TEXT("C4:2 E4:2 G4>C5:3 R:1 A3:4");
	for (const EvsChiptune::EWave Wave : { EvsChiptune::EWave::Pulse12, EvsChiptune::EWave::Pulse25, EvsChiptune::EWave::Pulse50, EvsChiptune::EWave::Triangle, EvsChiptune::EWave::Noise })
	{
		const EvsChiptune::FScore Score = AudioMakeScore(Wave, 0.8f, Text, 0.05, 0.005f, 0.02f);
		TArray<int16> First, Second;
		EvsChiptune::Render(Score, 1.f, First);
		EvsChiptune::Render(Score, 1.f, Second);
		TestTrue(FString::Printf(TEXT("波形 %d：長さが譜どおり（%.2f 秒）"), static_cast<int32>(Wave), 0.6), First.Num() == FMath::RoundToInt(0.6 * EvsChiptune::SampleRate));	// 刻み 2+2+3+1+4=12 × 0.05 秒
		TestTrue(FString::Printf(TEXT("波形 %d：2 回作っても同じ"), static_cast<int32>(Wave)), First == Second);
		TestTrue(FString::Printf(TEXT("波形 %d：無音ではない"), static_cast<int32>(Wave)), AudioPeakOf(First) > 0);
	}
	TArray<int16> A, B;
	EvsChiptune::Render(AudioMakeScore(EvsChiptune::EWave::Pulse50, 1.f, TEXT("C4:4"), 0.05), 1.f, A);
	EvsChiptune::Render(AudioMakeScore(EvsChiptune::EWave::Pulse50, 1.f, TEXT("D4:4"), 0.05), 1.f, B);
	TestTrue(TEXT("高さが違う譜は、違う波形になる"), A.Num() == B.Num() && A != B);
	// 空の譜・空のパートは無音の空の波形で、落ちない。
	TArray<int16> Empty;
	EvsChiptune::Render(EvsChiptune::FScore(), 1.f, Empty);
	TestEqual(TEXT("空の譜は空の波形"), Empty.Num(), 0);
	return true;
}

// 矩形波のデューティ比・三角波の形・ノイズの範囲・音名・包絡・滑り・譜の読み。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsAudioWaveformTest, "Evs.Game.Audio.Chiptune.Waveforms", AudioTestFlags)
bool FEvsAudioWaveformTest::RunTest(const FString& Parameters)
{
	using namespace EvsChiptune;
	// 音名
	TestTrue(TEXT("A4 は 440Hz"), FMath::IsNearlyEqual(NoteFreq(TEXT("A4")), 440.0, 1e-9));
	TestTrue(TEXT("C4 は約 261.63Hz"), FMath::IsNearlyEqual(NoteFreq(TEXT("C4")), 261.6256, 1e-3));
	TestTrue(TEXT("オクターブが 1 上がると 2 倍"), FMath::IsNearlyEqual(NoteFreq(TEXT("C5")), NoteFreq(TEXT("C4")) * 2.0, 1e-9));
	TestTrue(TEXT("A# と Bb は同じ高さ"), FMath::IsNearlyEqual(NoteFreq(TEXT("A#3")), NoteFreq(TEXT("Bb3")), 1e-9));
	for (const TCHAR* Bad : { TEXT(""), TEXT("H4"), TEXT("C"), TEXT("C9"), TEXT("Cx4"), TEXT("c4"), TEXT("C#"), TEXT("C#4x") })
	{
		TestTrue(FString::Printf(TEXT("正しくない音名「%s」は -1"), Bad), NoteFreq(Bad) < 0.0);
	}

	// 矩形波：+1 になる割合がデューティ比、値は +1 か -1 だけ。
	const TPair<EWave, double> Duties[] = { { EWave::Pulse12, 0.125 }, { EWave::Pulse25, 0.25 }, { EWave::Pulse50, 0.5 } };
	for (const TPair<EWave, double>& Duty : Duties)
	{
		int32 High = 0;
		bool bOnlyTwoValues = true;
		const int32 Count = 4000;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const float Value = WaveValue(Duty.Key, (Index + 0.5) / Count);
			High += Value > 0.f ? 1 : 0;
			bOnlyTwoValues &= (Value == 1.f || Value == -1.f);
		}
		TestTrue(FString::Printf(TEXT("矩形波 %.1f%%：高い部分の割合が合う（%d/%d）"), Duty.Value * 100.0, High, Count), FMath::Abs(High / static_cast<double>(Count) - Duty.Value) < 0.002);
		TestTrue(TEXT("矩形波の値は +1 と -1 だけ"), bOnlyTwoValues);
	}
	// 実際に作った波形でも割合が合う（100Hz ちょうど＝441 標本で 1 周期）。
	{
		TArray<int16> Pcm;
		Render(AudioMakeScore(EWave::Pulse25, 1.f, TEXT("G2:20"), 0.01), 1.f, Pcm);	// G2 ≒ 98Hz。長い音で数える
		int32 High = 0;
		for (const int16 Sample : Pcm)
		{
			High += Sample > 0 ? 1 : 0;
		}
		TestTrue(FString::Printf(TEXT("作った矩形波 25%% の高い割合（%.3f）"), High / static_cast<double>(Pcm.Num())), FMath::Abs(High / static_cast<double>(Pcm.Num()) - 0.25) < 0.01);
		TestEqual(TEXT("音量 1 の矩形波の山は 32767"), AudioPeakOf(Pcm), 32767);
	}

	// 三角波：頭で最小、半周期で最大、前半は増える一方、左右対称、16 段。
	{
		TestTrue(TEXT("三角波の頭は -1"), FMath::IsNearlyEqual(WaveValue(EWave::Triangle, 0.0), -1.f, 1e-5f));
		TestTrue(TEXT("三角波の半周期は +1"), FMath::IsNearlyEqual(WaveValue(EWave::Triangle, 0.5), 1.f, 1e-5f));
		bool bRising = true;
		bool bSymmetric = true;
		bool bInRange = true;
		TSet<int32> Levels;
		float Previous = -2.f;
		const int32 Count = 2000;
		for (int32 Index = 0; Index <= Count; ++Index)
		{
			const double Phase = 0.5 * Index / Count;
			const float Value = WaveValue(EWave::Triangle, Phase);
			bRising &= Value >= Previous;
			Previous = Value;
			bInRange &= (Value >= -1.f && Value <= 1.f);
			bSymmetric &= FMath::IsNearlyEqual(Value, WaveValue(EWave::Triangle, 1.0 - Phase - 1e-12), 0.14f);	// 段の境目で 1 段までずれてよい
			Levels.Add(FMath::RoundToInt(Value * 1000.f));
		}
		TestTrue(TEXT("三角波は前半で増える一方"), bRising);
		TestTrue(TEXT("三角波は左右対称"), bSymmetric);
		TestTrue(TEXT("三角波は -1〜+1 の中"), bInRange);
		TestEqual(TEXT("三角波は 16 段"), Levels.Num(), 16);
	}

	// ノイズ：値は範囲の中、両方の向きに振れ、音量の上限を超えず、同じ譜から同じ列。
	{
		TArray<int16> A, B;
		const FScore Score = AudioMakeScore(EWave::Noise, 0.5f, TEXT("C5:20"), 0.025);
		Render(Score, 1.f, A);
		Render(Score, 1.f, B);
		bool bPositive = false;
		bool bNegative = false;
		for (const int16 Sample : A)
		{
			bPositive |= Sample > 0;
			bNegative |= Sample < 0;
		}
		TestTrue(TEXT("ノイズは正にも負にも振れる"), bPositive && bNegative);
		TestTrue(FString::Printf(TEXT("ノイズは音量 0.5 の上限（16384）を超えない（山 %d）"), AudioPeakOf(A)), AudioPeakOf(A) <= 16384 && AudioPeakOf(A) > 8000);
		TestTrue(TEXT("ノイズは同じ譜から同じ列"), A == B);
		// 高さ（変わる速さ）で、符号の変わる回数が変わる。
		TArray<int16> Low, High;
		Render(AudioMakeScore(EWave::Noise, 1.f, TEXT("C3:20"), 0.025), 1.f, Low);
		Render(AudioMakeScore(EWave::Noise, 1.f, TEXT("C6:20"), 0.025), 1.f, High);
		TestTrue(TEXT("ノイズの高さが高いほど、符号が速く変わる"), AudioSignChanges(High, 0, High.Num()) > AudioSignChanges(Low, 0, Low.Num()) * 2);
	}

	// 包絡：頭の立ち上がりと終わりの消え際。
	{
		TestEqual(TEXT("立ち上がりの頭は 0"), Envelope(0.0, 1.0, 0.1f, 0.1f), 0.f);
		TestTrue(TEXT("立ち上がりの途中は半分"), FMath::IsNearlyEqual(Envelope(0.05, 1.0, 0.1f, 0.1f), 0.5f, 1e-5f));
		TestEqual(TEXT("途中は最大"), Envelope(0.5, 1.0, 0.1f, 0.1f), 1.f);
		TestTrue(TEXT("消え際の途中は半分"), FMath::IsNearlyEqual(Envelope(0.95, 1.0, 0.1f, 0.1f), 0.5f, 1e-5f));
		TestEqual(TEXT("音の長さを過ぎたら 0"), Envelope(1.0, 1.0, 0.1f, 0.1f), 0.f);
		TestTrue(TEXT("消え際が音より長くても 0〜1 の中"), Envelope(0.1, 0.2, 0.0f, 5.f) >= 0.f && Envelope(0.1, 0.2, 0.0f, 5.f) <= 1.f);
		TArray<int16> Pcm;
		Render(AudioMakeScore(EWave::Pulse50, 1.f, TEXT("A4:10"), 0.01, 0.0f, 0.05f), 1.f, Pcm);
		TestTrue(TEXT("音の最後の標本は消え際で小さい"), FMath::Abs(static_cast<int32>(Pcm.Last())) < 2000);
		TestEqual(TEXT("音の途中は最大"), AudioPeakOf(Pcm), 32767);
	}

	// 滑り：上へ滑る音は、あとのほうが符号が速く変わる。
	{
		TArray<int16> Pcm;
		Render(AudioMakeScore(EWave::Pulse50, 1.f, TEXT("C4>C6:20"), 0.05), 1.f, Pcm);
		const int32 Fifth = Pcm.Num() / 5;
		TestTrue(TEXT("上へ滑る音は、あとのほうが高い"), AudioSignChanges(Pcm, Pcm.Num() - Fifth, Pcm.Num()) > AudioSignChanges(Pcm, 0, Fifth) * 2);
	}

	// 譜の読み。
	{
		TArray<FNote> Notes;
		FString Error;
		TestTrue(TEXT("正しい譜を読める"), ParseScore(TEXT("C4 R:3\n E4:2\tG4>C5:4"), 0.1, Notes, Error));
		TestEqual(TEXT("音の数"), Notes.Num(), 4);
		TestTrue(TEXT("省略した刻みは 1"), Notes.Num() == 4 && FMath::IsNearlyEqual(Notes[0].DurationSec, 0.1));
		TestTrue(TEXT("休符は高さ 0"), Notes.Num() == 4 && Notes[1].FreqHz == 0.0 && FMath::IsNearlyEqual(Notes[1].DurationSec, 0.3));
		TestTrue(TEXT("滑りは行き先を持つ"), Notes.Num() == 4 && Notes[3].SlideToHz > Notes[3].FreqHz && FMath::IsNearlyEqual(Notes[3].DurationSec, 0.4));
		for (const TCHAR* Bad : { TEXT("H4:2"), TEXT("C4:0"), TEXT("C4:65"), TEXT("C4:x"), TEXT("C4:1.5"), TEXT("C4:-1"), TEXT("C4>H4"), TEXT("C4:") })
		{
			TArray<FNote> Out;
			FString Why;
			TestFalse(FString::Printf(TEXT("正しくない譜「%s」は断る"), Bad), ParseScore(Bad, 0.1, Out, Why));
			TestFalse(FString::Printf(TEXT("断った理由が出る「%s」"), Bad), Why.IsEmpty());
		}
		TArray<FNote> Out;
		FString Why;
		TestFalse(TEXT("1 刻みが 0 秒の譜は断る"), ParseScore(TEXT("C4"), 0.0, Out, Why));
		EWave Wave;
		TestTrue(TEXT("波形の名前を読める"), ParseWave(TEXT("pulse12"), Wave) && Wave == EWave::Pulse12 && ParseWave(TEXT("noise"), Wave) && Wave == EWave::Noise);
		TestFalse(TEXT("知らない波形は断る"), ParseWave(TEXT("saw"), Wave));
	}
	return true;
}

// 音量：全体 × 曲か効果音。0 のときは無音。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsAudioGainTest, "Evs.Game.Audio.Gain", AudioTestFlags)
bool FEvsAudioGainTest::RunTest(const FString& Parameters)
{
	FEvsSettings Settings;	// 既定：全体 100・曲 80・効果音 80
	TestTrue(TEXT("既定の曲の倍率は 0.8"), FMath::IsNearlyEqual(EvsAudio::Gain(Settings, true), 0.8f, 1e-5f));
	Settings.MasterVolume = 50;
	Settings.SfxVolume = 60;
	TestTrue(TEXT("効果音の倍率は 全体 × 効果音（0.5 × 0.6）"), FMath::IsNearlyEqual(EvsAudio::Gain(Settings, false), 0.3f, 1e-5f));
	Settings.MasterVolume = 0;
	TestEqual(TEXT("全体が 0 なら曲は 0"), EvsAudio::Gain(Settings, true), 0.f);
	TestEqual(TEXT("全体が 0 なら効果音も 0"), EvsAudio::Gain(Settings, false), 0.f);
	Settings.MasterVolume = 100;
	Settings.MusicVolume = 0;
	TestEqual(TEXT("曲が 0 なら曲は 0"), EvsAudio::Gain(Settings, true), 0.f);
	TestTrue(TEXT("曲が 0 でも効果音は鳴る"), EvsAudio::Gain(Settings, false) > 0.f);
	Settings.MasterVolume = 500;	// 範囲の外でも 1 を超えない
	Settings.SfxVolume = 500;
	TestEqual(TEXT("倍率は 1 を超えない"), EvsAudio::Gain(Settings, false), 1.f);

	// 倍率 0 で作った波形は、長さはそのままで全部 0（無音）。倍率 0.5 は山が半分。
	const EvsChiptune::FScore Score = AudioMakeScore(EvsChiptune::EWave::Pulse50, 1.f, TEXT("A4:8 C5:8"), 0.02);
	TArray<int16> Silent, Full, Half;
	EvsChiptune::Render(Score, 0.f, Silent);
	EvsChiptune::Render(Score, 1.f, Full);
	EvsChiptune::Render(Score, 0.5f, Half);
	TestEqual(TEXT("無音でも長さは同じ"), Silent.Num(), Full.Num());
	TestTrue(TEXT("倍率 0 は全部 0"), Silent.Num() > 0 && AudioPeakOf(Silent) == 0);
	TestTrue(FString::Printf(TEXT("倍率 0.5 の山は約半分（%d）"), AudioPeakOf(Half)), FMath::Abs(AudioPeakOf(Half) * 2 - AudioPeakOf(Full)) <= 2);
	return true;
}

// audio.json の表：すべての出来事・場面が引け、音が読めて鳴り、誤りは検査で見つかる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsAudioDataTest, "Evs.Game.Audio.Data", AudioTestFlags)
bool FEvsAudioDataTest::RunTest(const FString& Parameters)
{
	FEvsAudioFile File;
	if (!TestTrue(TEXT("audio.json を読める"), AudioLoadFile(File)))
	{
		return false;
	}
	TArray<FString> Errors;
	EvsAudio::Validate(File, Errors);
	TestEqual(FString::Printf(TEXT("audio.json に誤りが無い（%s）"), Errors.Num() > 0 ? *Errors[0] : TEXT("")), Errors.Num(), 0);

	for (const FName Event : EvsAudio::RequiredEvents())
	{
		const FName CueId = EvsAudio::CueForEvent(File, Event);
		const FEvsAudioCueDef* Cue = EvsAudio::FindCue(File, CueId);
		TestTrue(FString::Printf(TEXT("出来事 %s に効果音が当たっている（%s）"), *Event.ToString(), *CueId.ToString()), Cue && Cue->Kind == TEXT("sfx"));
	}
	for (const FName Scene : EvsAudio::RequiredScenes())
	{
		const FEvsAudioCueDef* Cue = EvsAudio::FindCue(File, EvsAudio::MusicForScene(File, Scene));
		TestTrue(FString::Printf(TEXT("場面 %s に曲が当たっている"), *Scene.ToString()), Cue && Cue->Kind == TEXT("music"));
	}
	{
		// どの場面も別の曲の名前（同じ素材を仮に使い回しても、曲の名前は場面ごとに別。題名は仮に地上と同じ素材）。
		TSet<FName> MusicNames;
		for (const FName Scene : EvsAudio::RequiredScenes())
		{
			MusicNames.Add(EvsAudio::MusicForScene(File, Scene));
		}
		TestEqual(TEXT("場面はすべて別の曲の名前"), MusicNames.Num(), EvsAudio::RequiredScenes().Num());
		TestEqual(TEXT("場面は地上・町・戦闘・題名・ゲームオーバーの 5 つ"), EvsAudio::RequiredScenes().Num(), 5);
	}
	TestTrue(TEXT("表に無い出来事・場面は引けない"), EvsAudio::CueForEvent(File, TEXT("NoSuchEvent")).IsNone() && EvsAudio::MusicForScene(File, TEXT("NoSuchScene")).IsNone() && EvsAudio::FindCue(File, NAME_None) == nullptr);

	// どの音も波形にでき、無音ではなく、曲は数秒以上ある。
	for (const FEvsAudioCueDef& Cue : File.Cues)
	{
		EvsChiptune::FScore Score;
		FString Error;
		if (!TestTrue(FString::Printf(TEXT("音 %s の譜を読める"), *Cue.Id.ToString()), EvsAudio::BuildScore(Cue, Score, Error)))
		{
			continue;
		}
		TArray<int16> Pcm;
		EvsChiptune::Render(Score, 1.f, Pcm);
		TestTrue(FString::Printf(TEXT("音 %s は無音でない"), *Cue.Id.ToString()), AudioPeakOf(Pcm) > 0);
		TestTrue(FString::Printf(TEXT("音 %s は長さが適当（効果音は 0.1〜4 秒、曲は 8 秒以上）"), *Cue.Id.ToString()),
			Cue.Kind == TEXT("music") ? Pcm.Num() >= 8 * EvsChiptune::SampleRate : (Pcm.Num() >= EvsChiptune::SampleRate / 10 && Pcm.Num() <= 4 * EvsChiptune::SampleRate));
		TestTrue(FString::Printf(TEXT("音 %s は仮の譜と明記されている"), *Cue.Id.ToString()), Cue.Status == TEXT("provisional"));
	}

	// 素材（曲は Music、効果音は Quartz）を当てた音：書き方が正しく、譜（合成）も持っている（素材が無いときの戻り先）。
	{
		int32 AssetCues = 0;
		for (const FEvsAudioCueDef& Cue : File.Cues)
		{
			if (!Cue.Asset.IsEmpty())
			{
				++AssetCues;
				TestTrue(FString::Printf(TEXT("音 %s の素材のパスの書き方が正しい（%s）"), *Cue.Id.ToString(), *Cue.Asset), EvsAudio::IsValidAssetPath(Cue.Asset) && Cue.Asset.StartsWith(Cue.Kind == TEXT("music") ? TEXT("/Game/Evs/Audio/Music/") : TEXT("/Game/Evs/Audio/Quartz/")));
				TestTrue(FString::Printf(TEXT("音 %s の素材が実際にある（%s）"), *Cue.Id.ToString(), *Cue.Asset), FPackageName::DoesPackageExist(EvsAudio::AssetPackageOf(Cue.Asset)));
				EvsChiptune::FScore Score;
				FString Error;
				TestTrue(FString::Printf(TEXT("音 %s は素材が無いときの戻り先の譜を持つ"), *Cue.Id.ToString()), EvsAudio::BuildScore(Cue, Score, Error));
			}
		}
		TestTrue(FString::Printf(TEXT("素材を当てた音がある（%d）"), AssetCues), AssetCues >= 3);
		for (const FName Scene : EvsAudio::RequiredScenes())
		{
			const FEvsAudioCueDef* Music = EvsAudio::FindCue(File, EvsAudio::MusicForScene(File, Scene));
			// ゲームオーバーの曲だけは、素材を当てず、合成の曲で鳴らす（利用者の決定 2026-12-06）。
			const bool bChipOnly = Scene == TEXT("GameOver");
			TestTrue(FString::Printf(TEXT("場面 %s の曲に素材が%s"), *Scene.ToString(), bChipOnly ? TEXT("当たっていない（合成の曲）") : TEXT("当たっている")), Music && Music->Asset.IsEmpty() == bChipOnly);
		}
		TestEqual(TEXT("素材のパスからパッケージ名を引ける"), EvsAudio::AssetPackageOf(TEXT("/Game/Evs/Audio/Quartz/A-1.A-1")), FString(TEXT("/Game/Evs/Audio/Quartz/A-1")));
		for (const TCHAR* Bad : { TEXT(""), TEXT("Evs/A.A"), TEXT("/Game/A"), TEXT("/Game/A.B"), TEXT("/Game/.A"), TEXT("/Game/A.") })
		{
			TestFalse(FString::Printf(TEXT("正しくない素材のパス「%s」は断る"), Bad), EvsAudio::IsValidAssetPath(Bad));
		}
		FEvsAudioFile Broken = File;
		Broken.Cues[0].Asset = TEXT("/Game/NoSuchForm");
		TArray<FString> Found;
		EvsAudio::Validate(Broken, Found);
		TestTrue(TEXT("書き方の正しくない素材のパスを見つける"), AudioHasError(Found, TEXT("素材")));
	}

	// 検査が誤りを見つける。
	{
		FEvsAudioFile Broken = File;
		Broken.Events.RemoveAll([](const FEvsAudioEventDef& E) { return E.Event == TEXT("Buy"); });
		TArray<FString> Found;
		EvsAudio::Validate(Broken, Found);
		TestTrue(TEXT("出来事の抜けを見つける"), AudioHasError(Found, TEXT("Buy")));
	}
	{
		FEvsAudioFile Broken = File;
		Broken.Events[0].Cue = TEXT("no_such_cue");
		TArray<FString> Found;
		EvsAudio::Validate(Broken, Found);
		TestTrue(TEXT("指す先の音が無い出来事を見つける"), AudioHasError(Found, TEXT("no_such_cue")));
	}
	{
		FEvsAudioFile Broken = File;
		Broken.Scenes[0].Music = Broken.Events[0].Cue;	// 効果音を曲として指す
		TArray<FString> Found;
		EvsAudio::Validate(Broken, Found);
		TestTrue(TEXT("曲でない音を指す場面を見つける"), AudioHasError(Found, TEXT("曲の中にありません")));
	}
	{
		FEvsAudioFile Broken = File;
		Broken.Cues[0].Tracks[0].Score = TEXT("C4:2 H9:1");
		TArray<FString> Found;
		EvsAudio::Validate(Broken, Found);
		TestTrue(TEXT("読めない譜を見つける"), AudioHasError(Found, Broken.Cues[0].Id.ToString()));
	}
	{
		FEvsAudioFile Broken = File;
		Broken.Cues[0].Tracks[0].Wave = TEXT("saw");
		TArray<FString> Found;
		EvsAudio::Validate(Broken, Found);
		TestTrue(TEXT("知らない波形を見つける"), AudioHasError(Found, TEXT("saw")));
	}
	{
		FEvsAudioFile Broken = File;
		const FEvsAudioCueDef Copy = Broken.Cues[0];
		Broken.Cues.Add(Copy);
		TArray<FString> Found;
		EvsAudio::Validate(Broken, Found);
		TestTrue(TEXT("音の名前の重複を見つける"), AudioHasError(Found, TEXT("重複")));
	}
	{
		FEvsAudioFile Broken = File;
		FEvsAudioCueDef* Music = Broken.Cues.FindByPredicate([](const FEvsAudioCueDef& C) { return C.Kind == TEXT("music"); });
		if (TestNotNull(TEXT("曲がある"), Music))
		{
			Music->Tracks[0].Score += TEXT(" C4:1");
			TArray<FString> Found;
			EvsAudio::Validate(Broken, Found);
			TestTrue(TEXT("曲のパートの長さのずれを見つける"), AudioHasError(Found, TEXT("そろっていません")));
		}
	}
	return true;
}

// 場面：ゲームオーバー → 題名 → 戦闘 → 町 → 地上の順に採る。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsAudioSceneRuleTest, "Evs.Game.Audio.Scene.Rule", AudioTestFlags)
bool FEvsAudioSceneRuleTest::RunTest(const FString& Parameters)
{
	// 題名とゲームオーバー：画面が題名のときだけ。戦闘・町より優先（題名の間は、ゲームが止まっている）。
	TestEqual(TEXT("題名の画面は題名"), EvsAudio::SceneOf(false, false, true, false), FName(TEXT("Title")));
	TestEqual(TEXT("題名の画面でゲームオーバーの後ならゲームオーバー"), EvsAudio::SceneOf(false, false, true, true), FName(TEXT("GameOver")));
	TestEqual(TEXT("題名の画面は、町の中でも題名"), EvsAudio::SceneOf(false, true, true, false), FName(TEXT("Title")));
	TestEqual(TEXT("題名の画面は、戦闘中の印が残っていても題名"), EvsAudio::SceneOf(true, true, true, false), FName(TEXT("Title")));
	TestEqual(TEXT("ゲームオーバーは、戦闘中の印が残っていてもゲームオーバー"), EvsAudio::SceneOf(true, false, true, true), FName(TEXT("GameOver")));
	TestEqual(TEXT("ゲームオーバーの後でも、題名の画面でなければ（遊び直し）地上"), EvsAudio::SceneOf(false, false, false, true), FName(TEXT("Field")));
	TestEqual(TEXT("ゲームオーバーの後に遊び直して町に入れば町"), EvsAudio::SceneOf(false, true, false, true), FName(TEXT("Town")));
	TestEqual(TEXT("ゲームオーバーの後に遊び直して戦闘なら戦闘"), EvsAudio::SceneOf(true, false, false, true), FName(TEXT("Battle")));
	TestEqual(TEXT("戦闘でも町でもなければ地上"), EvsAudio::SceneOf(false, false), FName(TEXT("Field")));
	TestEqual(TEXT("町の中は町"), EvsAudio::SceneOf(false, true), FName(TEXT("Town")));
	TestEqual(TEXT("戦闘中は戦闘"), EvsAudio::SceneOf(true, false), FName(TEXT("Battle")));
	TestEqual(TEXT("町の中でも戦闘中は戦闘"), EvsAudio::SceneOf(true, true), FName(TEXT("Battle")));

	// ボスと最後の敵（DEC-345）：戦闘の間だけ替わる。題名とゲームオーバーは、相手が誰でも優先。
	using EvsAudio::EFoe;
	TestEqual(TEXT("ボスとの戦闘はボス"), EvsAudio::SceneOf(true, false, false, false, EFoe::Boss), FName(TEXT("Boss")));
	TestEqual(TEXT("町の中でも、ボスとの戦闘はボス"), EvsAudio::SceneOf(true, true, false, false, EFoe::Boss), FName(TEXT("Boss")));
	TestEqual(TEXT("最後の敵との戦闘は最後の敵"), EvsAudio::SceneOf(true, false, false, false, EFoe::Final), FName(TEXT("FinalBoss")));
	TestEqual(TEXT("戦闘中でなければ、相手の格は見ない"), EvsAudio::SceneOf(false, true, false, false, EFoe::Final), FName(TEXT("Town")));
	TestEqual(TEXT("題名の画面は、ボスとの戦闘の印が残っていても題名"), EvsAudio::SceneOf(true, false, true, false, EFoe::Boss), FName(TEXT("Title")));
	TestEqual(TEXT("最後の敵に負けた後はゲームオーバー"), EvsAudio::SceneOf(true, false, true, true, EFoe::Final), FName(TEXT("GameOver")));

	FEvsUnitTypeDef Type;
	Type.Id = TEXT("mon_r010");
	TestTrue(TEXT("ボスの印が無ければ、ふつうの敵"), EvsAudio::FoeOf(Type) == EFoe::Normal);
	Type.Boss = true;
	TestTrue(TEXT("ボスの印があれば、ボス"), EvsAudio::FoeOf(Type) == EFoe::Boss);
	Type.Id = TEXT("ch08_zone");
	TestTrue(TEXT("ゾーンは最後の敵"), EvsAudio::FoeOf(Type) == EFoe::Final);

	// 曲の選び方：当てていない場面は、1 つ下の場面の曲で代える。
	FEvsAudioFile File;
	auto Assign = [&File](const TCHAR* Scene, const TCHAR* Music)
	{
		FEvsAudioSceneDef& Def = File.Scenes.AddDefaulted_GetRef();
		Def.Scene = Scene;
		Def.Music = Music;
	};
	TestTrue(TEXT("何も当てていなければ、曲は無い"), EvsAudio::MusicForScene(File, TEXT("FinalBoss")).IsNone());
	Assign(TEXT("Battle"), TEXT("m_battle"));
	TestEqual(TEXT("ボスの曲が無ければ、戦闘の曲"), EvsAudio::MusicForScene(File, TEXT("Boss")), FName(TEXT("m_battle")));
	TestEqual(TEXT("最後の敵の曲もボスの曲も無ければ、戦闘の曲"), EvsAudio::MusicForScene(File, TEXT("FinalBoss")), FName(TEXT("m_battle")));
	Assign(TEXT("Boss"), TEXT("m_boss"));
	TestEqual(TEXT("ボスの曲を当てると、ボスの曲"), EvsAudio::MusicForScene(File, TEXT("Boss")), FName(TEXT("m_boss")));
	TestEqual(TEXT("最後の敵の曲が無ければ、ボスの曲"), EvsAudio::MusicForScene(File, TEXT("FinalBoss")), FName(TEXT("m_boss")));
	Assign(TEXT("FinalBoss"), TEXT("m_final"));
	TestEqual(TEXT("最後の敵の曲を当てると、その曲"), EvsAudio::MusicForScene(File, TEXT("FinalBoss")), FName(TEXT("m_final")));
	TestEqual(TEXT("ふつうの戦闘の曲は変わらない"), EvsAudio::MusicForScene(File, TEXT("Battle")), FName(TEXT("m_battle")));
	TestTrue(TEXT("ほかの場面は、代わりの曲を使わない"), EvsAudio::MusicForScene(File, TEXT("Field")).IsNone());

	// データの検査：ボスの曲は無くてもよく、2 つ以上は誤り。
	auto CountErrors = [&File](const TCHAR* Scene)
	{
		TArray<FString> Errors;
		EvsAudio::Validate(File, Errors);
		const FString Needle = FString::Printf(TEXT("場面「%s」に当てる曲は 1 つまで"), Scene);
		int32 Count = 0;
		for (const FString& Error : Errors)
		{
			Count += Error.Contains(Needle) ? 1 : 0;
		}
		return Count;
	};
	TestEqual(TEXT("ボスの曲が 1 つなら誤りでない"), CountErrors(TEXT("Boss")), 0);
	Assign(TEXT("Boss"), TEXT("m_boss2"));
	TestEqual(TEXT("ボスの曲が 2 つなら誤り"), CountErrors(TEXT("Boss")), 1);
	return true;
}

// 場面が切り替わると、選ぶ曲が変わる（ゲームの世界の上で。音を出す装置が無くても落ちず、曲の名前は変わる）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsAudioSceneSwitchTest, "Evs.Game.Audio.Scene.Switch", AudioTestFlags)
bool FEvsAudioSceneSwitchTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper Wrapper;
	if (!TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)) ||
		!TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithPair(Wrapper)))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	UGameInstance* GameInstance = Wrapper.GetTestWorld()->GetGameInstance();
	UEvsAudioSubsystem* Audio = GameInstance ? GameInstance->GetSubsystem<UEvsAudioSubsystem>() : nullptr;
	UEvsMasterDataSubsystem* Master = GameInstance ? GameInstance->GetSubsystem<UEvsMasterDataSubsystem>() : nullptr;
	UEvsSettingsSubsystem* Settings = GameInstance ? GameInstance->GetSubsystem<UEvsSettingsSubsystem>() : nullptr;
	if (TestNotNull(TEXT("音の仕組み"), Audio) && TestTrue(TEXT("マスターデータを読めている"), Master && Master->IsLoaded()) && TestNotNull(TEXT("設定"), Settings))
	{
		const FEvsAudioFile& File = Master->Get().Audio;
		const FName FieldMusic = EvsAudio::MusicForScene(File, TEXT("Field"));
		const FName TownMusic = EvsAudio::MusicForScene(File, TEXT("Town"));
		const FName BattleMusic = EvsAudio::MusicForScene(File, TEXT("Battle"));
		const FName TitleMusic = EvsAudio::MusicForScene(File, TEXT("Title"));
		const FName GameOverMusic = EvsAudio::MusicForScene(File, TEXT("GameOver"));
		const FEvsSettings Original = Settings->Get();

		TestEqual(TEXT("始めは地上の場面"), Audio->GetScene(), FName(TEXT("Field")));
		TestEqual(TEXT("始めは地上の曲"), Audio->GetCurrentMusic(), FieldMusic);

		Audio->RequestCue(TEXT("BattleStart"));
		TestEqual(TEXT("戦闘に入ると戦闘の場面"), Audio->GetScene(), FName(TEXT("Battle")));
		TestEqual(TEXT("戦闘に入ると戦闘の曲に替わる"), Audio->GetCurrentMusic(), BattleMusic);
		Audio->RequestCue(TEXT("BattleEnd"));
		TestEqual(TEXT("戦闘が終わると地上の曲へ戻る"), Audio->GetCurrentMusic(), FieldMusic);

		Audio->SetPlace(true);
		TestEqual(TEXT("町に入ると町の曲に替わる"), Audio->GetCurrentMusic(), TownMusic);
		Audio->RequestCue(TEXT("BattleStart"));
		TestEqual(TEXT("町の中でも戦闘は戦闘の曲"), Audio->GetCurrentMusic(), BattleMusic);
		Audio->RequestCue(TEXT("BattleEnd"));
		TestEqual(TEXT("戦闘が終わると町の曲へ戻る"), Audio->GetCurrentMusic(), TownMusic);
		Audio->SetPlace(false);
		TestEqual(TEXT("町を出ると地上の曲へ戻る"), Audio->GetCurrentMusic(), FieldMusic);

		// 題名とゲームオーバー：画面が題名の間は、町や戦闘より優先。遊びに戻ると、元の場面の曲へ戻る。
		Audio->SetScreen(true, false);
		TestEqual(TEXT("題名の画面は題名の場面"), Audio->GetScene(), FName(TEXT("Title")));
		TestEqual(TEXT("題名の画面は題名の曲"), Audio->GetCurrentMusic(), TitleMusic);
		Audio->SetPlace(true);
		TestEqual(TEXT("題名の間に町の判定が変わっても題名の曲のまま"), Audio->GetCurrentMusic(), TitleMusic);
		Audio->SetScreen(false, false);
		TestEqual(TEXT("遊びに戻ると町の曲（町の中にいるので）"), Audio->GetCurrentMusic(), TownMusic);
		Audio->SetPlace(false);
		TestEqual(TEXT("町を出ると地上の曲"), Audio->GetCurrentMusic(), FieldMusic);
		Audio->SetScreen(true, true);
		TestEqual(TEXT("ゲームオーバーの題名の画面はゲームオーバーの曲"), Audio->GetCurrentMusic(), GameOverMusic);
		Audio->SetScreen(true, false);
		TestEqual(TEXT("ゲームオーバーでない題名の画面は題名の曲"), Audio->GetCurrentMusic(), TitleMusic);
		Audio->SetScreen(true, true);
		Audio->SetScreen(false, true);
		TestEqual(TEXT("ゲームオーバーの後に遊び直すと、地上の曲へ戻る"), Audio->GetCurrentMusic(), FieldMusic);
		Audio->SetScreen(false, false);
		TestEqual(TEXT("場面は地上へ戻っている"), Audio->GetScene(), FName(TEXT("Field")));

		// 同じ出来事を続けて求めても、場面は変わらない（戦闘中の BattleStart の繰り返し）。
		Audio->RequestCue(TEXT("BattleStart"));
		Audio->RequestCue(TEXT("BattleStart"));
		TestEqual(TEXT("戦闘に入る要求が続いても戦闘の曲のまま"), Audio->GetCurrentMusic(), BattleMusic);
		Audio->RequestCue(TEXT("BattleEnd"));

		// 音量 0：曲は鳴らず、効果音は鳴らない（false）。落ちない。
		FEvsSettings Quiet = Original;
		Quiet.MasterVolume = 0;
		Settings->Set(Quiet);
		TestFalse(TEXT("音量 0 のとき曲は鳴っていない"), Audio->IsMusicPlaying());
		TestFalse(TEXT("音量 0 のとき効果音は鳴らさない"), Audio->RequestCue(TEXT("PlayerAttack")));
		// 音を出す装置が無ければ、鳴らせず、曲も鳴っていない。
		Settings->Set(Original);
		if (!UEvsAudioSubsystem::HasOutputDevice())
		{
			TestFalse(TEXT("音を出す装置が無ければ効果音は鳴らせない（鳴ったことにしない）"), Audio->RequestCue(TEXT("PlayerAttack")));
			TestFalse(TEXT("音を出す装置が無ければ曲は鳴っていない"), Audio->IsMusicPlaying());
		}
		// 音の出どころ：素材が取り込み済み（パッケージがある）なら素材、無ければ譜へ戻る。知らない音は None。
		for (const FEvsAudioCueDef& Cue : File.Cues)
		{
			const bool bAssetThere = !Cue.Asset.IsEmpty() && FPackageName::DoesPackageExist(EvsAudio::AssetPackageOf(Cue.Asset));
			TestTrue(FString::Printf(TEXT("音 %s の出どころ：素材があれば素材、無ければ譜（素材 %s）"), *Cue.Id.ToString(), bAssetThere ? TEXT("あり") : TEXT("なし")),
				Audio->GetSourceFor(Cue.Id) == (bAssetThere ? EvsAudio::ESource::Asset : EvsAudio::ESource::Chip));
		}
		TestTrue(TEXT("知らない音の出どころは None"), Audio->GetSourceFor(TEXT("no_such_cue")) == EvsAudio::ESource::None);
		TestTrue(TEXT("何も鳴らしていなければ、鳴らした音の出どころは None（鳴ったことにしない）"), UEvsAudioSubsystem::HasOutputDevice() || Audio->GetLastSfxSource() == EvsAudio::ESource::None);

		// 知らない出来事は鳴らさない。表にある出来事はすべて落ちずに要求できる。
		AddExpectedMessage(TEXT("に当てた音がありません"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
		TestFalse(TEXT("知らない出来事は鳴らさない"), Audio->RequestCue(TEXT("NoSuchEvent")));
		const int32 Before = Audio->GetRequestCount();
		for (const FName Event : EvsAudio::RequiredEvents())
		{
			if (Event != TEXT("BattleStart") && Event != TEXT("BattleEnd"))
			{
				Audio->RequestCue(Event);
			}
		}
		TestEqual(TEXT("要求の数が数えられている"), Audio->GetRequestCount(), Before + EvsAudio::RequiredEvents().Num() - 2);
			TestTrue(TEXT("音を出す装置が無ければ、鳴らしていないので上限で省いた音も無い"), UEvsAudioSubsystem::HasOutputDevice() || (Audio->GetDroppedSfxCount() == 0 && Audio->GetLastDroppedSfx().IsNone()));
		Settings->Set(Original);
	}
	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

namespace
{
	EvsAudio::FSfxSlot AudSlot(const TCHAR* Cue, int32 Priority, double StartTime)
	{
		EvsAudio::FSfxSlot Slot;
		Slot.Cue = Cue;
		Slot.Priority = Priority;
		Slot.StartTime = StartTime;
		return Slot;
	}
}

// 同時に鳴る効果音の調停（純粋な関数。画面も音の装置も要らない）：空きがあれば止めない・上限なら重要度の低い音から省く・
// 同じ重要度なら古い方・新しい音が最も低ければ新しい音を省く・省いた音の名前が分かる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsAudioArbitrationRuleTest, "Evs.Game.Audio.Arbitration.Rule", AudioTestFlags)
bool FEvsAudioArbitrationRuleTest::RunTest(const FString& Parameters)
{
	{
		TArray<EvsAudio::FSfxSlot> Active = { AudSlot(TEXT("a"), 1, 0.0), AudSlot(TEXT("b"), 1, 1.0) };
		const EvsAudio::FSfxArbitration R = EvsAudio::ArbitrateSfx(Active, TEXT("n"), 1, 3);
		TestTrue(TEXT("空きがあればそのまま鳴らし、何も止めない"), R.bPlay && R.DropIndex == INDEX_NONE && R.DroppedCue.IsNone());
		const EvsAudio::FSfxArbitration Empty = EvsAudio::ArbitrateSfx(TArray<EvsAudio::FSfxSlot>(), TEXT("n"), 1, 3);
		TestTrue(TEXT("何も鳴っていなければそのまま鳴らす"), Empty.bPlay && Empty.DropIndex == INDEX_NONE);
	}
	{
		// 上限：重要度の最も低い音が止まる（古さより重要度が先）。
		TArray<EvsAudio::FSfxSlot> Active = { AudSlot(TEXT("old_high"), 5, 0.0), AudSlot(TEXT("mid"), 3, 1.0), AudSlot(TEXT("new_low"), 1, 2.0) };
		const EvsAudio::FSfxArbitration R = EvsAudio::ArbitrateSfx(Active, TEXT("n"), 3, 3);
		TestTrue(TEXT("上限なら、最も重要度の低い音を止めて新しい音を鳴らす（古い音でなく）"), R.bPlay && R.DropIndex == 2 && R.DroppedCue == TEXT("new_low"));
	}
	{
		// 同じ重要度なら古い方。配列の並びでなく開始時刻で決まる。
		TArray<EvsAudio::FSfxSlot> Active = { AudSlot(TEXT("newer"), 2, 5.0), AudSlot(TEXT("high"), 4, 0.0), AudSlot(TEXT("older"), 2, 3.0) };
		const EvsAudio::FSfxArbitration R = EvsAudio::ArbitrateSfx(Active, TEXT("n"), 2, 3);
		TestTrue(TEXT("重要度が同じなら古い方を止める"), R.bPlay && R.DropIndex == 2 && R.DroppedCue == TEXT("older"));
		// 時刻も同じなら配列の前の方。
		TArray<EvsAudio::FSfxSlot> Same = { AudSlot(TEXT("first"), 2, 1.0), AudSlot(TEXT("second"), 2, 1.0) };
		const EvsAudio::FSfxArbitration S = EvsAudio::ArbitrateSfx(Same, TEXT("n"), 2, 2);
		TestTrue(TEXT("重要度も時刻も同じなら、前の方を止める"), S.bPlay && S.DropIndex == 0);
	}
	{
		// 新しい音が最も低ければ、新しい音を省く（鳴っている音は止めない）。
		TArray<EvsAudio::FSfxSlot> Active = { AudSlot(TEXT("a"), 3, 0.0), AudSlot(TEXT("b"), 2, 1.0) };
		const EvsAudio::FSfxArbitration R = EvsAudio::ArbitrateSfx(Active, TEXT("low_new"), 1, 2);
		TestTrue(TEXT("新しい音の方が重要度が低ければ、新しい音を省く"), !R.bPlay && R.DropIndex == INDEX_NONE && R.DroppedCue == TEXT("low_new"));
		// 同じ重要度なら新しい音が勝つ（これまでの「古い方から止める」と同じ）。
		const EvsAudio::FSfxArbitration Tie = EvsAudio::ArbitrateSfx(Active, TEXT("tie_new"), 2, 2);
		TestTrue(TEXT("最も低い音と同じ重要度なら、その古い音を止めて新しい音を鳴らす"), Tie.bPlay && Tie.DropIndex == 1 && Tie.DroppedCue == TEXT("b"));
	}
	{
		// 数が上限を超えていても 1 回で止めるのは 1 つ。呼ぶ側が繰り返せば、上限の手前まで空く。
		TArray<EvsAudio::FSfxSlot> Active;
		for (int32 Index = 0; Index < 6; ++Index)
		{
			Active.Add(AudSlot(TEXT("x"), 1 + Index % 5, static_cast<double>(Index)));
		}
		int32 Guard = 0;
		while (Guard++ < 20)
		{
			const EvsAudio::FSfxArbitration R = EvsAudio::ArbitrateSfx(Active, TEXT("n"), 5, 4);
			if (!R.bPlay || R.DropIndex == INDEX_NONE)
			{
				break;
			}
			Active.RemoveAt(R.DropIndex);
		}
		TestEqual(TEXT("上限を超えていても、繰り返せば上限の手前まで空く"), Active.Num(), 3);
		TestTrue(TEXT("残るのは重要度の高い方（最高の 5 が残る）"), Active.ContainsByPredicate([](const EvsAudio::FSfxSlot& S) { return S.Priority == 5; }));
		TestEqual(TEXT("MaxActive が 0 以下でも 1 として扱い、落ちない"), EvsAudio::ArbitrateSfx(TArray<EvsAudio::FSfxSlot>(), TEXT("n"), 1, 0).bPlay, true);
	}
	TestEqual(TEXT("重要度は 1〜5 に収める（下）"), EvsAudio::ClampSfxPriority(-3), EvsAudio::MinSfxPriority);
	TestEqual(TEXT("重要度は 1〜5 に収める（上）"), EvsAudio::ClampSfxPriority(99), EvsAudio::MaxSfxPriority);
	TestEqual(TEXT("範囲内はそのまま"), EvsAudio::ClampSfxPriority(3), 3);
	return true;
}

// 位置付きの戦いの音（DEC-345(15)・374(3)）：どの出来事が位置を持つか、距離でどう小さくなるか、倒れた場所が渡るか。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsAudioSpatialRuleTest, "Evs.Game.Audio.Spatial.Rule", AudioTestFlags)
bool FEvsAudioSpatialRuleTest::RunTest(const FString& Parameters)
{
	int32 Spatial = 0;
	for (const FName Event : EvsAudio::RequiredEvents())
	{
		Spatial += EvsAudio::IsSpatialEvent(Event) ? 1 : 0;
	}
	TestEqual(TEXT("位置を持つ出来事は 7 つ"), Spatial, 7);
	for (const TCHAR* Plain : { TEXT("ChestOpen"), TEXT("MenuConfirm"), TEXT("LevelUp"), TEXT("BattleStart"), TEXT("Buy") })
	{
		TestFalse(FString::Printf(TEXT("%s は位置を持たない"), Plain), EvsAudio::IsSpatialEvent(Plain));
	}
	const FSoundAttenuationSettings Settings = EvsAudio::MakeSfxAttenuation();
	TestTrue(TEXT("向きが付く"), Settings.bSpatialize && Settings.bAttenuate);
	const auto At = [&Settings](double Meters) { return Settings.Evaluate(FTransform::Identity, FVector(Meters * 100.0, 0.0, 0.0)); };
	TestEqual(TEXT("4m は全音量"), At(4.0), 1.f, 0.001f);
	TestEqual(TEXT("5m は全音量"), At(5.0), 1.f, 0.001f);
	TestEqual(TEXT("20m は 1 - 15/35"), At(20.0), 1.f - 15.f / 35.f, 0.001f);
	TestEqual(TEXT("40m は無音"), At(40.0), 0.f, 0.001f);
	TestTrue(TEXT("39m は鳴らし、40m からは鳴らさない"), EvsAudio::IsAudible(FVector::ZeroVector, FVector(3900.0, 0.0, 0.0)) && !EvsAudio::IsAudible(FVector::ZeroVector, FVector(4000.0, 0.0, 0.0)));
	TestTrue(TEXT("位置付きの音は、響きへ送る（ダンジョンの響き。DEC-446）"), Settings.bEnableReverbSend && Settings.ReverbSendMethod == EReverbSendMethod::Linear && Settings.ReverbWetLevelMin > 0.f && Settings.ReverbWetLevelMax <= 1.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsAudioSpatialDownTest, "Evs.Game.Audio.Spatial.DownCue", AudioTestFlags)
bool FEvsAudioSpatialDownTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper Wrapper;
	if (!TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)) ||
		!TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithPair(Wrapper)))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	UWorld* World = Wrapper.GetTestWorld();
	UEvsAudioSubsystem* Audio = World->GetGameInstance()->GetSubsystem<UEvsAudioSubsystem>();
	UEvsUnitSubsystem* Units = World->GetSubsystem<UEvsUnitSubsystem>();
	const auto Die = [&](EEvsTeam Team, bool bActor, const TCHAR* Expected)
	{
		FEvsUnitDeath Death;
		Death.UnitId = 987654;
		Death.Team = Team;
		Death.bActorDriven = bActor;
		Death.Location = FVector(1000.0, 2000.0, 0.0);
		Units->OnUnitDied.Broadcast(Death);
		FVector At;
		TestTrue(FString::Printf(TEXT("%s は、倒れた場所つきで頼まれる"), Expected), Audio->GetLastRequestEvent() == Expected && Audio->GetLastRequestLocation(At) && At.Equals(Death.Location));
	};
	Die(EEvsTeam::Ally, false, TEXT("AllyDown"));
	Die(EEvsTeam::Enemy, false, TEXT("EnemyDown"));
	Die(EEvsTeam::Ally, true, TEXT("AllyDown"));
	FVector At;
	Audio->RequestCueAt(TEXT("ChestOpen"), FVector(100.0));
	TestFalse(TEXT("位置を持たない出来事は、場所を捨てる"), Audio->GetLastRequestLocation(At));

	// 曲の流し直し（記録の儀式）：数えるだけで、場面と曲は変わらない。
	const int32 Before = Audio->GetMusicRestartCount();
	const FName Music = Audio->GetCurrentMusic();
	Audio->RestartMusic();
	TestTrue(TEXT("流し直しを数え、曲は同じ"), Audio->GetMusicRestartCount() == Before + 1 && Audio->GetCurrentMusic() == Music);
	Wrapper.DestroyTestWorld(true);
	return true;
}

// audio.json の重要度：すべての効果音が範囲内で、重要な音（味方が倒れる・レベルが上がる・戦闘の始まり）が
// 低い音（当たる音）より高い。範囲外の値は検査が断る。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsAudioArbitrationDataTest, "Evs.Game.Audio.Arbitration.Data", AudioTestFlags)
bool FEvsAudioArbitrationDataTest::RunTest(const FString& Parameters)
{
	FEvsAudioFile File;
	if (!TestTrue(TEXT("audio.json を読める"), EvsAudioTest::AudioLoadFile(File)))
	{
		return false;
	}
	auto PriorityOfEvent = [&File](const TCHAR* Event)
	{
		const FEvsAudioCueDef* Cue = EvsAudio::FindCue(File, EvsAudio::CueForEvent(File, Event));
		return Cue ? Cue->Priority : -1;
	};
	for (const FName Event : EvsAudio::RequiredEvents())
	{
		const int32 Priority = PriorityOfEvent(*Event.ToString());
		TestTrue(FString::Printf(TEXT("出来事 %s の効果音の重要度が 1〜5（%d）"), *Event.ToString(), Priority), Priority >= EvsAudio::MinSfxPriority && Priority <= EvsAudio::MaxSfxPriority);
	}
	for (const TCHAR* High : { TEXT("AllyDown"), TEXT("LevelUp"), TEXT("BattleStart") })
	{
		for (const TCHAR* Low : { TEXT("EnemyHit"), TEXT("PlayerAttack") })
		{
			TestTrue(FString::Printf(TEXT("%s は %s より重要度が高い"), High, Low), PriorityOfEvent(High) > PriorityOfEvent(Low));
		}
	}

	TArray<FString> Errors;
	EvsAudio::Validate(File, Errors);
	TestEqual(TEXT("重要度を足しても audio.json に誤りが無い"), Errors.Num(), 0);
	for (const int32 Bad : { 0, -1, 6, 100 })
	{
		FEvsAudioFile Broken = File;
		Broken.Cues[0].Priority = Bad;
		TArray<FString> Found;
		EvsAudio::Validate(Broken, Found);
		TestTrue(FString::Printf(TEXT("範囲外の重要度 %d を見つける"), Bad), EvsAudioTest::AudioHasError(Found, TEXT("priority")));
	}
	for (const int32 Good : { 1, 3, 5 })
	{
		FEvsAudioFile Fine = File;
		Fine.Cues[0].Priority = Good;
		TArray<FString> Found;
		EvsAudio::Validate(Fine, Found);
		TestEqual(FString::Printf(TEXT("範囲内の重要度 %d は断らない"), Good), Found.Num(), 0);
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
