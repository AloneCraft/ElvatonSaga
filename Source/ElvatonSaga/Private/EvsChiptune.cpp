#include "EvsChiptune.h"

namespace EvsChiptune
{
	double NoteFreq(const FString& Name)
	{
		if (Name.Len() < 2 || Name.Len() > 3)
		{
			return -1.0;
		}
		int32 Semitone = 0;
		switch (Name[0])
		{
		case TEXT('C'): Semitone = 0; break;
		case TEXT('D'): Semitone = 2; break;
		case TEXT('E'): Semitone = 4; break;
		case TEXT('F'): Semitone = 5; break;
		case TEXT('G'): Semitone = 7; break;
		case TEXT('A'): Semitone = 9; break;
		case TEXT('B'): Semitone = 11; break;
		default: return -1.0;
		}
		int32 OctaveIndex = 1;
		if (Name.Len() == 3)
		{
			if (Name[1] == TEXT('#'))
			{
				++Semitone;
			}
			else if (Name[1] == TEXT('b'))
			{
				--Semitone;
			}
			else
			{
				return -1.0;
			}
			OctaveIndex = 2;
		}
		const TCHAR OctaveChar = Name[OctaveIndex];
		if (OctaveChar < TEXT('0') || OctaveChar > TEXT('8'))
		{
			return -1.0;
		}
		const int32 Octave = OctaveChar - TEXT('0');
		const int32 Midi = 12 * (Octave + 1) + Semitone;
		return 440.0 * FMath::Pow(2.0, (Midi - 69) / 12.0);
	}

	bool ParseWave(const FString& Name, EWave& OutWave)
	{
		if (Name == TEXT("pulse12")) { OutWave = EWave::Pulse12; return true; }
		if (Name == TEXT("pulse25")) { OutWave = EWave::Pulse25; return true; }
		if (Name == TEXT("pulse50")) { OutWave = EWave::Pulse50; return true; }
		if (Name == TEXT("triangle")) { OutWave = EWave::Triangle; return true; }
		if (Name == TEXT("noise")) { OutWave = EWave::Noise; return true; }
		return false;
	}

	bool ParseScore(const FString& Text, double StepSec, TArray<FNote>& OutNotes, FString& OutError)
	{
		OutNotes.Reset();
		if (StepSec <= 0.0)
		{
			OutError = TEXT("1 刻みの秒数は 0 より大きくしてください");
			return false;
		}
		FString Flat = Text;
		Flat.ReplaceInline(TEXT("\t"), TEXT(" "));
		Flat.ReplaceInline(TEXT("\r"), TEXT(" "));
		Flat.ReplaceInline(TEXT("\n"), TEXT(" "));
		TArray<FString> Tokens;
		Flat.ParseIntoArray(Tokens, TEXT(" "), true);
		for (const FString& Token : Tokens)
		{
			FString Head = Token;
			int32 Steps = 1;
			int32 ColonAt = INDEX_NONE;
			if (Token.FindChar(TEXT(':'), ColonAt))
			{
				Head = Token.Left(ColonAt);
				const FString StepText = Token.Mid(ColonAt + 1);
				bool bAllDigits = !StepText.IsEmpty();
				for (const TCHAR Ch : StepText)
				{
					bAllDigits &= (Ch >= TEXT('0') && Ch <= TEXT('9'));
				}
				if (!bAllDigits)
				{
					OutError = FString::Printf(TEXT("「%s」の刻みの数が正しくありません"), *Token);
					return false;
				}
				Steps = FCString::Atoi(*StepText);
				if (Steps < 1 || Steps > MaxStepsPerNote)
				{
					OutError = FString::Printf(TEXT("「%s」の刻みの数は 1〜%d にしてください"), *Token, MaxStepsPerNote);
					return false;
				}
			}
			FNote Note;
			Note.DurationSec = Steps * StepSec;
			if (Head == TEXT("R") || Head == TEXT("r"))
			{
				OutNotes.Add(Note);
				continue;
			}
			int32 SlideAt = INDEX_NONE;
			if (Head.FindChar(TEXT('>'), SlideAt))
			{
				Note.FreqHz = NoteFreq(Head.Left(SlideAt));
				Note.SlideToHz = NoteFreq(Head.Mid(SlideAt + 1));
				if (Note.FreqHz <= 0.0 || Note.SlideToHz <= 0.0)
				{
					OutError = FString::Printf(TEXT("「%s」の音名が正しくありません"), *Token);
					return false;
				}
			}
			else
			{
				Note.FreqHz = NoteFreq(Head);
				if (Note.FreqHz <= 0.0)
				{
					OutError = FString::Printf(TEXT("「%s」の音名が正しくありません"), *Token);
					return false;
				}
			}
			OutNotes.Add(Note);
		}
		return true;
	}

	double TrackLengthSec(const FTrack& Track)
	{
		double Total = 0.0;
		for (const FNote& Note : Track.Notes)
		{
			Total += Note.DurationSec;
		}
		return Total;
	}

	double ScoreLengthSec(const FScore& Score)
	{
		double Longest = 0.0;
		for (const FTrack& Track : Score.Tracks)
		{
			Longest = FMath::Max(Longest, TrackLengthSec(Track));
		}
		return Longest;
	}

	float WaveValue(EWave Wave, double Phase)
	{
		const double P = Phase - FMath::FloorToDouble(Phase);
		switch (Wave)
		{
		case EWave::Pulse12: return P < 0.125 ? 1.f : -1.f;
		case EWave::Pulse25: return P < 0.25 ? 1.f : -1.f;
		case EWave::Pulse50: return P < 0.5 ? 1.f : -1.f;
		case EWave::Triangle:
		{
			// 0 で -1、0.5 で +1 の三角形を、16 段に粗くする。
			const double Raw = P < 0.5 ? (P * 4.0 - 1.0) : (3.0 - P * 4.0);
			const double Level = FMath::RoundToDouble((Raw * 0.5 + 0.5) * 15.0) / 15.0;
			return static_cast<float>(Level * 2.0 - 1.0);
		}
		default: return 0.f;
		}
	}

	float Envelope(double T, double Duration, float AttackSec, float ReleaseSec)
	{
		if (T < 0.0 || T >= Duration)
		{
			return 0.f;
		}
		double Level = 1.0;
		if (AttackSec > 0.f && T < AttackSec)
		{
			Level = T / AttackSec;
		}
		const double Release = FMath::Min(static_cast<double>(ReleaseSec), Duration);
		if (Release > 0.0 && T > Duration - Release)
		{
			Level = FMath::Min(Level, (Duration - T) / Release);
		}
		return static_cast<float>(FMath::Clamp(Level, 0.0, 1.0));
	}

	namespace
	{
		// パート 1 つぶんを Mix へ足す。Mix の長さは譜全体の標本数。
		void RenderTrack(const FTrack& Track, TArray<float>& Mix)
		{
			uint32 Lfsr = 1u;	// ノイズの状態（パートの頭で毎回同じ値から始める）
			double NoiseAcc = 0.0;
			float NoiseOut = 1.f;
			double Cursor = 0.0;
			for (const FNote& Note : Track.Notes)
			{
				const int32 Start = FMath::RoundToInt(Cursor * SampleRate);
				Cursor += Note.DurationSec;
				const int32 End = FMath::Min(FMath::RoundToInt(Cursor * SampleRate), Mix.Num());
				if (Note.FreqHz <= 0.0)
				{
					continue;
				}
				const double NoteLen = (End - Start) / static_cast<double>(SampleRate);
				double Phase = 0.0;
				for (int32 Index = Start; Index < End; ++Index)
				{
					const double T = (Index - Start) / static_cast<double>(SampleRate);
					double Freq = Note.FreqHz;
					if (Note.SlideToHz > 0.0 && NoteLen > 0.0)
					{
						Freq = Note.FreqHz * FMath::Pow(Note.SlideToHz / Note.FreqHz, T / NoteLen);	// 音程として一定の速さで滑る
					}
					float Sample = 0.f;
					if (Track.Wave == EWave::Noise)
					{
						NoiseAcc += Freq * 16.0 / SampleRate;
						while (NoiseAcc >= 1.0)
						{
							NoiseAcc -= 1.0;
							const uint32 Bit = (Lfsr ^ (Lfsr >> 1)) & 1u;
							Lfsr = (Lfsr >> 1) | (Bit << 14);
							NoiseOut = (Lfsr & 1u) ? 1.f : -1.f;
						}
						Sample = NoiseOut;
					}
					else
					{
						Sample = WaveValue(Track.Wave, Phase);
						Phase += Freq / SampleRate;
						Phase -= FMath::FloorToDouble(Phase);
					}
					Mix[Index] += Sample * Track.Volume * Envelope(T, NoteLen, Track.AttackSec, Track.ReleaseSec);
				}
			}
		}
	}

	void Render(const FScore& Score, float Gain, TArray<int16>& OutPcm)
	{
		OutPcm.Reset();
		const int32 NumSamples = FMath::RoundToInt(ScoreLengthSec(Score) * SampleRate);
		OutPcm.SetNumZeroed(NumSamples);
		if (NumSamples <= 0 || Gain <= 0.f || Score.Tracks.Num() == 0)
		{
			return;
		}
		TArray<float> Mix;
		Mix.SetNumZeroed(NumSamples);
		for (const FTrack& Track : Score.Tracks)
		{
			RenderTrack(Track, Mix);
		}
		const float Scale = FMath::Min(Gain, 1.f) / FMath::Sqrt(static_cast<float>(Score.Tracks.Num()));
		for (int32 Index = 0; Index < NumSamples; ++Index)
		{
			const float Value = FMath::Clamp(Mix[Index] * Scale, -1.f, 1.f);
			OutPcm[Index] = static_cast<int16>(FMath::RoundToInt(Value * 32767.f));
		}
	}
}
