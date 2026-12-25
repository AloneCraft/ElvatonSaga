#include "EvsAudioTypes.h"
#include "Algo/Count.h"

namespace EvsAudio
{
	bool IsSpatialEvent(FName Event)
	{
		static const TSet<FName> Spatial = { TEXT("PlayerAttack"), TEXT("BallThrow"), TEXT("Spell"), TEXT("EnemyHit"), TEXT("AllyHurt"), TEXT("EnemyDown"), TEXT("AllyDown") };
		return Spatial.Contains(Event);
	}

	FSoundAttenuationSettings MakeSfxAttenuation()
	{
		FSoundAttenuationSettings Settings;
		Settings.bAttenuate = true;
		Settings.bSpatialize = true;
		Settings.DistanceAlgorithm = EAttenuationDistanceModel::Linear;
		Settings.AttenuationShape = EAttenuationShape::Sphere;
		Settings.AttenuationShapeExtents = FVector(SpatialFullCm, 0.0, 0.0);
		Settings.FalloffDistance = SpatialSilentCm - SpatialFullCm;
		// 響きへ送る量（ダンジョンの響き。DEC-446）。遠い音ほど、もとの音に対する響きの割合を増やす。値はエンジンの既定【仮】。
		// 送った音は、響きが付いている間（ダンジョンの中）だけ聞こえる。
		Settings.bEnableReverbSend = true;
		Settings.ReverbSendMethod = EReverbSendMethod::Linear;
		Settings.ReverbWetLevelMin = 0.3f;
		Settings.ReverbWetLevelMax = 0.95f;
		Settings.ReverbDistanceMin = SpatialFullCm;
		Settings.ReverbDistanceMax = SpatialSilentCm;
		return Settings;
	}

	const TArray<FName>& RequiredEvents()
	{
		static const TArray<FName> Events = {
			TEXT("PlayerAttack"),	// 剣で叩く（当たる距離に敵がいるとき）
			TEXT("BallThrow"),		// たまを投げる
			TEXT("Spell"),			// 魔法を唱える（敵味方の魔法、たからの大技）
			TEXT("ChestOpen"),		// 宝箱を開ける
			TEXT("Buy"),			// 店で買う
			TEXT("Sell"),			// 店で売る
			TEXT("Inn"),			// 宿に泊まる
			TEXT("LevelUp"),		// 主人公のレベルが上がる
			TEXT("EnemyDown"),		// 敵が倒れる
			TEXT("EnemyHit"),		// 敵に当たった（味方の攻撃が通った。同じコマはまとめる）
			TEXT("AllyHurt"),		// 味方が被害を受けた（同じコマはまとめる）
			TEXT("AllyDown"),		// 仲間か主人公が倒れる
			TEXT("BattleStart"),	// 戦闘に入る（曲は戦闘の曲へ）
			TEXT("BattleEnd"),		// 戦闘が終わる（曲は元の場面の曲へ）
			TEXT("MenuConfirm"),	// メニューなどの決定（開く・選ぶ）
			TEXT("MenuCancel"),		// メニューなどの取り消し（閉じる・戻る）
		};
		return Events;
	}

	const TArray<FName>& RequiredScenes()
	{
		static const TArray<FName> Scenes = { TEXT("Field"), TEXT("Town"), TEXT("Battle"), TEXT("Title"), TEXT("GameOver") };
		return Scenes;
	}

	const TArray<FName>& OptionalScenes()
	{
		static const TArray<FName> Scenes = { TEXT("Boss"), TEXT("FinalBoss") };
		return Scenes;
	}

	EFoe FoeOf(const FEvsUnitTypeDef& Type)
	{
		static const FName FinalId(TEXT("ch08_zone"));	// 第 8 章の最後の敵、ゾーン
		return Type.Id == FinalId ? EFoe::Final : Type.Boss ? EFoe::Boss : EFoe::Normal;
	}

	FString CaptionFor(const FEvsSettings& Settings, FName Event)
	{
		if (!Settings.bSubtitles)
		{
			return FString();
		}
		// 画面で分かるもの（剣・当たる音・被害・メニュー・買う・売る・たまを投げる）は付けない。数が多く、お知らせの行が流れてしまう。
		static const TMap<FName, const TCHAR*> Captions = {
			{ TEXT("Spell"), TEXT("【音】魔法を唱える音") },
			{ TEXT("ChestOpen"), TEXT("【音】宝箱が開く音") },
			{ TEXT("Inn"), TEXT("【音】宿に泊まる音") },
			{ TEXT("LevelUp"), TEXT("【音】レベルが上がる音") },
			{ TEXT("EnemyDown"), TEXT("【音】敵が倒れる音") },
			{ TEXT("AllyDown"), TEXT("【音】味方が倒れる音") },
			{ TEXT("BattleStart"), TEXT("【音】戦闘が始まる合図") },
			{ TEXT("BattleEnd"), TEXT("【音】戦闘が終わる合図") },
		};
		const TCHAR* const* Found = Captions.Find(Event);
		return Found ? FString(*Found) : FString();
	}

	bool IsValidAssetPath(const FString& Path)
	{
		return !AssetPackageOf(Path).IsEmpty();
	}

	FString AssetPackageOf(const FString& Path)
	{
		int32 DotAt = INDEX_NONE;
		if (!Path.StartsWith(TEXT("/Game/")) || !Path.FindChar(TEXT('.'), DotAt) || DotAt <= 6 || DotAt == Path.Len() - 1)
		{
			return FString();
		}
		const FString Package = Path.Left(DotAt);
		const FString Object = Path.Mid(DotAt + 1);
		int32 SlashAt = INDEX_NONE;
		Package.FindLastChar(TEXT('/'), SlashAt);
		return (Package.Mid(SlashAt + 1) == Object && !Object.Contains(TEXT("."))) ? Package : FString();
	}

	FName SceneOf(bool bInBattle, bool bInTown, bool bOnTitle, bool bGameOver, EFoe Foe)
	{
		if (bOnTitle)
		{
			return bGameOver ? FName(TEXT("GameOver")) : FName(TEXT("Title"));
		}
		if (bInBattle)
		{
			return Foe == EFoe::Final ? FName(TEXT("FinalBoss")) : Foe == EFoe::Boss ? FName(TEXT("Boss")) : FName(TEXT("Battle"));
		}
		return bInTown ? FName(TEXT("Town")) : FName(TEXT("Field"));
	}

	FName CueForEvent(const FEvsAudioFile& File, FName Event)
	{
		const FEvsAudioEventDef* Def = File.Events.FindByPredicate([Event](const FEvsAudioEventDef& E) { return E.Event == Event; });
		return Def ? Def->Cue : NAME_None;
	}

	FName MusicForScene(const FEvsAudioFile& File, FName Scene)
	{
		const FEvsAudioSceneDef* Def = File.Scenes.FindByPredicate([Scene](const FEvsAudioSceneDef& S) { return S.Scene == Scene; });
		if (Def)
		{
			return Def->Music;
		}
		// 曲を当てていないボスの場面は、1 つ下の場面の曲で代える。
		return Scene == TEXT("FinalBoss") ? MusicForScene(File, TEXT("Boss")) : Scene == TEXT("Boss") ? MusicForScene(File, TEXT("Battle")) : NAME_None;
	}

	const FEvsAudioCueDef* FindCue(const FEvsAudioFile& File, FName Cue)
	{
		return Cue.IsNone() ? nullptr : File.Cues.FindByPredicate([Cue](const FEvsAudioCueDef& C) { return C.Id == Cue; });
	}

	bool BuildScore(const FEvsAudioCueDef& Cue, EvsChiptune::FScore& OutScore, FString& OutError)
	{
		OutScore.Tracks.Reset();
		if (Cue.Tracks.Num() == 0)
		{
			OutError = FString::Printf(TEXT("%s: パートがありません"), *Cue.Id.ToString());
			return false;
		}
		for (int32 Index = 0; Index < Cue.Tracks.Num(); ++Index)
		{
			const FEvsAudioTrackDef& Def = Cue.Tracks[Index];
			EvsChiptune::FTrack Track;
			FString Error;
			if (!EvsChiptune::ParseWave(Def.Wave, Track.Wave))
			{
				OutError = FString::Printf(TEXT("%s: パート %d の波形「%s」が正しくありません（pulse12・pulse25・pulse50・triangle・noise）"), *Cue.Id.ToString(), Index + 1, *Def.Wave);
				return false;
			}
			if (Def.Volume < 0.f || Def.Volume > 1.f || Def.AttackSec < 0.f || Def.ReleaseSec < 0.f)
			{
				OutError = FString::Printf(TEXT("%s: パート %d の音量（0〜1）か包絡（0 以上）が正しくありません"), *Cue.Id.ToString(), Index + 1);
				return false;
			}
			Track.Volume = Def.Volume;
			Track.AttackSec = Def.AttackSec;
			Track.ReleaseSec = Def.ReleaseSec;
			if (!EvsChiptune::ParseScore(Def.Score, Cue.StepSec, Track.Notes, Error) || Track.Notes.Num() == 0)
			{
				OutError = FString::Printf(TEXT("%s: パート %d の譜が読めません（%s）"), *Cue.Id.ToString(), Index + 1, Error.IsEmpty() ? TEXT("音がありません") : *Error);
				return false;
			}
			OutScore.Tracks.Add(MoveTemp(Track));
		}
		return true;
	}

	void Validate(const FEvsAudioFile& File, TArray<FString>& OutErrors)
	{
		TSet<FName> CueIds;
		TMap<FName, bool> IsMusic;
		for (const FEvsAudioCueDef& Cue : File.Cues)
		{
			bool bAlready = false;
			CueIds.Add(Cue.Id, &bAlready);
			if (Cue.Id.IsNone() || bAlready)
			{
				OutErrors.Add(FString::Printf(TEXT("audio.json: 音の名前が空か重複しています: %s"), *Cue.Id.ToString()));
				continue;
			}
			if (!Cue.Asset.IsEmpty() && !IsValidAssetPath(Cue.Asset))
			{
				OutErrors.Add(FString::Printf(TEXT("audio.json: %s の素材「%s」の書き方が正しくありません（/Game/…/名前.名前）"), *Cue.Id.ToString(), *Cue.Asset));
			}
			const bool bMusic = Cue.Kind == TEXT("music");
			if (!bMusic && Cue.Kind != TEXT("sfx"))
			{
				OutErrors.Add(FString::Printf(TEXT("audio.json: %s の種類「%s」は sfx か music にしてください"), *Cue.Id.ToString(), *Cue.Kind));
			}
			IsMusic.Add(Cue.Id, bMusic);
			if (Cue.Priority < MinSfxPriority || Cue.Priority > MaxSfxPriority)
			{
				OutErrors.Add(FString::Printf(TEXT("audio.json: %s の重要度（priority）は %d〜%d にしてください（いまは %d）"), *Cue.Id.ToString(), MinSfxPriority, MaxSfxPriority, Cue.Priority));
			}
			EvsChiptune::FScore Score;
			FString Error;
			if (!BuildScore(Cue, Score, Error))
			{
				OutErrors.Add(TEXT("audio.json: ") + Error);
				continue;
			}
			if (bMusic)
			{
				const double Length = EvsChiptune::TrackLengthSec(Score.Tracks[0]);
				for (const EvsChiptune::FTrack& Track : Score.Tracks)
				{
					if (FMath::Abs(EvsChiptune::TrackLengthSec(Track) - Length) > 1e-6)
					{
						OutErrors.Add(FString::Printf(TEXT("audio.json: 曲 %s のパートの長さがそろっていません（繰り返したときにずれます）"), *Cue.Id.ToString()));
						break;
					}
				}
			}
		}
		for (const FName Required : RequiredEvents())
		{
			const int32 Count = Algo::CountIf(File.Events, [Required](const FEvsAudioEventDef& E) { return E.Event == Required; });
			if (Count != 1)
			{
				OutErrors.Add(FString::Printf(TEXT("audio.json: 出来事「%s」は、ちょうど 1 つの音へ当ててください（いまは %d 個）"), *Required.ToString(), Count));
			}
		}
		for (const FEvsAudioEventDef& Event : File.Events)
		{
			const bool* bMusic = IsMusic.Find(Event.Cue);
			if (!bMusic || *bMusic)
			{
				OutErrors.Add(FString::Printf(TEXT("audio.json: 出来事「%s」の音「%s」が、効果音の中にありません"), *Event.Event.ToString(), *Event.Cue.ToString()));
			}
		}
		for (const FName Required : RequiredScenes())
		{
			const int32 Count = Algo::CountIf(File.Scenes, [Required](const FEvsAudioSceneDef& S) { return S.Scene == Required; });
			if (Count != 1)
			{
				OutErrors.Add(FString::Printf(TEXT("audio.json: 場面「%s」は、ちょうど 1 つの曲へ当ててください（いまは %d 個）"), *Required.ToString(), Count));
			}
		}
		for (const FName Optional : OptionalScenes())
		{
			const int32 Count = Algo::CountIf(File.Scenes, [Optional](const FEvsAudioSceneDef& S) { return S.Scene == Optional; });
			if (Count > 1)
			{
				OutErrors.Add(FString::Printf(TEXT("audio.json: 場面「%s」に当てる曲は 1 つまでにしてください（いまは %d 個）"), *Optional.ToString(), Count));
			}
		}
		for (const FEvsAudioSceneDef& Scene : File.Scenes)
		{
			const bool* bMusic = IsMusic.Find(Scene.Music);
			if (!bMusic || !*bMusic)
			{
				OutErrors.Add(FString::Printf(TEXT("audio.json: 場面「%s」の曲「%s」が、曲の中にありません"), *Scene.Scene.ToString(), *Scene.Music.ToString()));
			}
		}
	}

	float Gain(const FEvsSettings& Settings, bool bMusic)
	{
		const int32 Channel = bMusic ? Settings.MusicVolume : Settings.SfxVolume;
		return FMath::Clamp(Settings.MasterVolume, 0, 100) / 100.f * (FMath::Clamp(Channel, 0, 100) / 100.f);
	}

	int32 ClampSfxPriority(int32 Priority)
	{
		return FMath::Clamp(Priority, MinSfxPriority, MaxSfxPriority);
	}

	FSfxArbitration ArbitrateSfx(const TArray<FSfxSlot>& Active, FName NewCue, int32 NewPriority, int32 MaxActive)
	{
		FSfxArbitration Result;
		if (Active.Num() < FMath::Max(MaxActive, 1))
		{
			return Result;	// 空きがある
		}
		// 最も重要度が低く、同じなら最も古い音（さらに同じなら前の方）。
		int32 Victim = 0;
		for (int32 Index = 1; Index < Active.Num(); ++Index)
		{
			const FSfxSlot& Candidate = Active[Index];
			const FSfxSlot& Best = Active[Victim];
			if (Candidate.Priority < Best.Priority || (Candidate.Priority == Best.Priority && Candidate.StartTime < Best.StartTime))
			{
				Victim = Index;
			}
		}
		if (Active[Victim].Priority <= NewPriority)
		{
			Result.DropIndex = Victim;
			Result.DroppedCue = Active[Victim].Cue;
		}
		else
		{
			Result.bPlay = false;
			Result.DroppedCue = NewCue;
		}
		return Result;
	}
}
