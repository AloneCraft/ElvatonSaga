#include "EvsCinematic.h"
#include "LevelSequence.h"
#include "Misc/PackageName.h"
#include "MovieScene.h"
#include "MovieSceneMarkedFrame.h"

ULevelSequence* EvsCinematic::Find(const FString& Name)
{
	const FString Path = EvsEvent::CinematicObjectPath(Name);
	// 形のおかしい名前（「//」を含むなど）を読もうとすると、エンジンが止まる。
	if (Name.IsEmpty() || !FPackageName::IsValidObjectPath(Path))
	{
		return nullptr;
	}
	return LoadObject<ULevelSequence>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
}

TArray<FName> EvsCinematic::Roles(const ULevelSequence& Sequence)
{
	TArray<FName> Names;
	if (const UMovieScene* MovieScene = Sequence.GetMovieScene())
	{
		for (const TPair<FName, FMovieSceneObjectBindingIDs>& Tag : MovieScene->AllTaggedBindings())
		{
			if (Tag.Value.IDs.Num() > 0)	// 札だけが残り、付いた人物のいないものは数えない
			{
				Names.Add(Tag.Key);
			}
		}
	}
	Names.Sort(FNameLexicalLess());
	return Names;
}

FName EvsCinematic::LineOfMark(const FString& Label)
{
	const FString Trimmed = Label.TrimStartAndEnd();
	if (!Trimmed.StartsWith(LineMarkPrefix, ESearchCase::IgnoreCase))
	{
		return NAME_None;
	}
	const FString Id = Trimmed.RightChop(FCString::Strlen(LineMarkPrefix)).TrimStartAndEnd();
	return Id.IsEmpty() ? FName() : FName(*Id);
}

TArray<EvsCinematic::FLineMark> EvsCinematic::LineMarks(const ULevelSequence& Sequence)
{
	TArray<FLineMark> Marks;
	const UMovieScene* MovieScene = Sequence.GetMovieScene();
	if (!MovieScene)
	{
		return Marks;
	}
	const TRange<FFrameNumber> Range = MovieScene->GetPlaybackRange();
	for (const FMovieSceneMarkedFrame& Mark : MovieScene->GetMarkedFrames())
	{
		const FName Line = LineOfMark(Mark.Label);
		if (!Line.IsNone() && Range.Contains(Mark.FrameNumber))
		{
			Marks.Add({ Line, Mark.FrameNumber });
		}
	}
	Marks.StableSort([](const FLineMark& A, const FLineMark& B) { return A.Tick < B.Tick; });
	TArray<FLineMark> Firsts;
	for (const FLineMark& Mark : Marks)
	{
		if (!Firsts.ContainsByPredicate([&Mark](const FLineMark& Other) { return Other.Line == Mark.Line; }))
		{
			Firsts.Add(Mark);
		}
	}
	return Firsts;
}

bool EvsCinematic::ReadNames(FName Name, EvsEvent::FCinematicNames& Out)
{
	const ULevelSequence* Sequence = Name.IsNone() ? nullptr : Find(Name.ToString());
	if (!Sequence)
	{
		return false;
	}
	Out.Roles = Roles(*Sequence);
	for (const FLineMark& Mark : LineMarks(*Sequence))
	{
		Out.Lines.Add(Mark.Line);
	}
	return true;
}
