#include "EvsEventSequencer.h"
#include "EvsCinematic.h"
#include "Editor.h"
#include "ILevelSequenceEditorToolkit.h"
#include "ISequencer.h"
#include "LevelSequence.h"
#include "MovieScene.h"
#include "MovieSceneMarkedFrame.h"
#include "ScopedTransaction.h"
#include "Subsystems/AssetEditorSubsystem.h"

ULevelSequence* EvsEventSequencer::FindOrExplain(const FString& Name, FString& OutMessage)
{
	if (Name.IsEmpty() || Name == FName().ToString())
	{
		OutMessage = TEXT("映像の名前が空です。先に、映像の命令に名前を書いてください");
		return nullptr;
	}
	ULevelSequence* Sequence = EvsCinematic::Find(Name);
	if (!Sequence || !Sequence->GetMovieScene())
	{
		OutMessage = FString::Printf(TEXT("シーケンスがありません：%s"), *EvsEvent::CinematicObjectPath(Name));
		return nullptr;
	}
	return Sequence;
}

bool EvsEventSequencer::Open(const FString& Name, FString& OutMessage)
{
	ULevelSequence* Sequence = FindOrExplain(Name, OutMessage);
	if (!Sequence)
	{
		return false;
	}
	UAssetEditorSubsystem* Editors = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
	if (!Editors || !Editors->OpenEditorForAsset(Sequence))
	{
		OutMessage = FString::Printf(TEXT("シーケンサーで開けませんでした：%s"), *Sequence->GetPathName());
		return false;
	}
	OutMessage = FString::Printf(TEXT("シーケンサーで開きました：%s"), *Sequence->GetPathName());
	return true;
}

bool EvsEventSequencer::PlaceMark(ULevelSequence& Sequence, FName Line, FFrameNumber Tick, FString& OutMessage)
{
	UMovieScene* MovieScene = Sequence.GetMovieScene();
	if (!MovieScene)
	{
		OutMessage = TEXT("このシーケンスには中身がありません");
		return false;
	}
	if (Line.IsNone())
	{
		OutMessage = TEXT("台詞の ID が空です。先に ID を書いてください");
		return false;
	}
	if (MovieScene->IsReadOnly() || MovieScene->AreMarkedFramesLocked())
	{
		OutMessage = TEXT("このシーケンスの目印には鍵がかかっています。シーケンサーで外してください");
		return false;
	}
	if (!MovieScene->GetPlaybackRange().Contains(Tick))
	{
		OutMessage = TEXT("シーケンサーの今の時間が、再生の範囲の外です。範囲の中へ動かしてください");
		return false;
	}
	const FString Label = EvsCinematic::LineMarkPrefix + Line.ToString();
	const FScopedTransaction Transaction(FText::FromString(TEXT("台詞の目印を置く")));
	MovieScene->Modify();
	// 同じ台詞の目印は 1 つにする（2 つ以上あれば、先頭の 1 つだけを残して動かす）。
	auto FindFrom = [MovieScene, Line](int32 From)
	{
		const TArray<FMovieSceneMarkedFrame>& Marks = MovieScene->GetMarkedFrames();
		for (int32 I = From; I < Marks.Num(); ++I)
		{
			if (EvsCinematic::LineOfMark(Marks[I].Label) == Line)
			{
				return I;
			}
		}
		return static_cast<int32>(INDEX_NONE);
	};
	int32 Kept = FindFrom(0);
	for (int32 Extra = Kept == INDEX_NONE ? INDEX_NONE : FindFrom(Kept + 1); Extra != INDEX_NONE; Extra = FindFrom(Kept + 1))
	{
		MovieScene->DeleteMarkedFrame(Extra);
		Kept = FindFrom(0);	// 消すと並べ直され、同じ時刻の目印どうしは順番が変わることがある
	}
	if (Kept != INDEX_NONE)
	{
		MovieScene->SetMarkedFrame(Kept, Tick);
	}
	else
	{
		FMovieSceneMarkedFrame Mark(Tick);
		Mark.Label = Label;
		MovieScene->AddMarkedFrame(Mark);
	}
	MovieScene->SortMarkedFrames();
	const double Seconds = MovieScene->GetTickResolution().AsSeconds(FFrameTime(Tick));
	OutMessage = FString::Printf(TEXT("目印 %s を %.2f 秒の所%s。シーケンスは、シーケンサーで保存してください"), *Label, Seconds, Kept != INDEX_NONE ? TEXT("へ動かしました") : TEXT("に置きました"));
	return true;
}

bool EvsEventSequencer::PlaceMarkNow(const FString& Name, FName Line, FString& OutMessage)
{
	ULevelSequence* Sequence = FindOrExplain(Name, OutMessage);
	if (!Sequence)
	{
		return false;
	}
	UAssetEditorSubsystem* Editors = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
	IAssetEditorInstance* Opened = Editors ? Editors->FindEditorForAsset(Sequence, false) : nullptr;
	// シーケンスの資産を開く道具は、いつもこの名前（FLevelSequenceEditorToolkit::GetToolkitFName）。
	const TSharedPtr<ISequencer> Sequencer = Opened && Opened->GetEditorName() == FName(TEXT("LevelSequenceEditor"))
		? static_cast<ILevelSequenceEditorToolkit*>(Opened)->GetSequencer() : TSharedPtr<ISequencer>();
	if (!Sequencer.IsValid())
	{
		OutMessage = TEXT("このシーケンスは、シーケンサーで開いていません。先に「シーケンサーで開く」を押し、置きたい時間に合わせてください");
		return false;
	}
	const FFrameNumber Tick = Sequencer->GetGlobalTime().ConvertTo(Sequence->GetMovieScene()->GetTickResolution()).RoundToFrame();
	if (!PlaceMark(*Sequence, Line, Tick, OutMessage))
	{
		return false;
	}
	Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemsChanged);
	return true;
}
