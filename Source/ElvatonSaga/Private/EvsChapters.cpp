#include "EvsChapters.h"
#include "EvsEvents.h"
#include "EvsGameRules.h"
#include "EvsGameTypes.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"

namespace
{
	// 映像の名前の形。まだ無い映像は誤りにしない（流さずに進む）。
	bool EvsChapterCinematicNameOk(const FString& Name)
	{
		return Name.IsEmpty() || FPackageName::IsValidObjectPath(EvsEvent::CinematicObjectPath(Name));
	}
}

bool EvsChapter::Validate(const FEvsChapterFile& File, const TSet<FName>& StoryFlags, TArray<FString>& OutErrors)
{
	const int32 Before = OutErrors.Num();
	TSet<FName> Ids;
	TSet<FName> FoeIds;	// 章の敵の ID は、すべての章で重ならない（ゲームが ID で覚える）
	for (const FEvsChapterDef& Chapter : File.Chapters)
	{
		const FString Name = Chapter.Id.ToString();
		bool bTwice = false;
		Ids.Add(Chapter.Id, &bTwice);
		if (Chapter.Id.IsNone() || bTwice)
		{
			OutErrors.Add(FString::Printf(TEXT("chapters.json: 章の ID「%s」が空か、重なっています"), *Name));
		}
		if (Chapter.Title.TrimStartAndEnd().IsEmpty() || Chapter.Number < 1)
		{
			OutErrors.Add(FString::Printf(TEXT("chapters.json: 章 %s の名前（title）が空か、番号（number）が 1 より小さい"), *Name));
		}
		if (Chapter.Steps.Num() == 0)
		{
			OutErrors.Add(FString::Printf(TEXT("chapters.json: 章 %s に手順（steps）がありません"), *Name));
		}
		if (!Chapter.StartFlag.IsNone())
		{
			if (&Chapter == &File.Chapters[0])
			{
				OutErrors.Add(FString::Printf(TEXT("chapters.json: 最初の章 %s に、始まる印（startFlag）は書けません（はじめからが始まらない）"), *Name));
			}
			if (!Chapter.StartFlag.ToString().StartsWith(TEXT("story.")))
			{
				OutErrors.Add(FString::Printf(TEXT("chapters.json: 章 %s の始まる印（startFlag）「%s」は story. で始めてください"), *Name, *Chapter.StartFlag.ToString()));
			}
			else if (StoryFlags.Num() > 0 && !StoryFlags.Contains(Chapter.StartFlag))
			{
				OutErrors.Add(FString::Printf(TEXT("chapters.json: 章 %s の始まる印（startFlag）「%s」を立てる物がありません（始まらない章）"), *Name, *Chapter.StartFlag.ToString()));
			}
		}
		if (!Chapter.OpeningCinematic.IsEmpty() && &Chapter != &File.Chapters[0])
		{
			OutErrors.Add(FString::Printf(TEXT("chapters.json: 章 %s に、始まりの映像（openingCinematic）は書けません（最初の章だけ。流れない映像）"), *Name));
		}
		if (!EvsChapterCinematicNameOk(Chapter.OpeningCinematic))
		{
			OutErrors.Add(FString::Printf(TEXT("chapters.json: 章 %s の始まりの映像（openingCinematic）「%s」は、映像の名前になりません"), *Name, *Chapter.OpeningCinematic));
		}
		const int32 AllStrandSteps = Chapter.Steps.FilterByPredicate([](const FEvsChapterStepDef& S) { return S.AllStrands; }).Num();
		if ((Chapter.Strands.Num() > 0) != (AllStrandSteps == 1) || AllStrandSteps > 1)
		{
			OutErrors.Add(FString::Printf(TEXT("chapters.json: 章 %s は、筋（strands）があるなら筋を全部終える手順（allStrands）をちょうど 1 つ、筋が無いなら 0 にしてください"), *Name));
		}
		TArray<TPair<FString, const FEvsChapterStepDef*>> AllSteps;
		for (int32 Index = 0; Index < Chapter.Steps.Num(); ++Index)
		{
			AllSteps.Emplace(FString::Printf(TEXT("chapters.json: 章 %s の手順 %d"), *Name, Index + 1), &Chapter.Steps[Index]);
		}
		TSet<FName> StrandIds;
		for (const FEvsChapterStrandDef& Strand : Chapter.Strands)
		{
			bool bStrandTwice = false;
			StrandIds.Add(Strand.Id, &bStrandTwice);
			if (Strand.Id.IsNone() || bStrandTwice || Strand.Name.TrimStartAndEnd().IsEmpty() || Strand.Steps.Num() == 0)
			{
				OutErrors.Add(FString::Printf(TEXT("chapters.json: 章 %s の筋「%s」の ID が空か重なっているか、名前（name）か手順（steps）がありません"), *Name, *Strand.Id.ToString()));
			}
			for (int32 Index = 0; Index < Strand.Steps.Num(); ++Index)
			{
				AllSteps.Emplace(FString::Printf(TEXT("chapters.json: 章 %s の筋 %s の手順 %d"), *Name, *Strand.Id.ToString(), Index + 1), &Strand.Steps[Index]);
				if (Strand.Steps[Index].AllStrands)
				{
					OutErrors.Add(FString::Printf(TEXT("chapters.json: 章 %s の筋 %s の手順 %d に allStrands は書けません"), *Name, *Strand.Id.ToString(), Index + 1));
				}
			}
		}
		for (const TPair<FString, const FEvsChapterStepDef*>& Pair : AllSteps)
		{
			const FEvsChapterStepDef& Step = *Pair.Value;
			const FString& Where = Pair.Key;
			if (Step.Goal.TrimStartAndEnd().IsEmpty())
			{
				OutErrors.Add(Where + TEXT(" の目的（goal）が空です"));
			}
			if (!Step.Town.IsEmpty() && !Step.Town.StartsWith(TEXT("TWN-")))
			{
				OutErrors.Add(Where + FString::Printf(TEXT(" の行き先の町（town）「%s」は、町の ID（TWN-）にしてください"), *Step.Town));
			}
			const bool bPlace = Step.RadiusM > 0.0;
			if (Step.AllStrands ? (bPlace || Step.Flags.Num() > 0) : (bPlace == (Step.Flags.Num() > 0)))
			{
				OutErrors.Add(Where + (Step.AllStrands ? TEXT(" は筋を全部終えると済む手順なので、印（flags）と場所を書かないでください") : TEXT(" は、印（flags）か場所（place と radiusM）のどちらか一方で済むようにしてください")));
			}
			if (Step.AllFlags && Step.Flags.Num() < 2)
			{
				OutErrors.Add(Where + TEXT(" の allFlags は、印（flags）が 2 つ以上あるときだけ書いてください"));
			}
			if (Step.SetHours >= 24.0 || (Step.SetHours < 0.0 && Step.SetHours != -1.0))
			{
				OutErrors.Add(Where + TEXT(" の時刻（setHours）は 0 以上 24 未満にしてください（送らないなら書かない）"));
			}
			if (Step.RadiusM < 0.0)
			{
				OutErrors.Add(Where + TEXT(" の半径（radiusM）が負です"));
			}
			if (bPlace && !Step.World && Chapter.Town.IsEmpty())
			{
				OutErrors.Add(Where + TEXT(" の場所は町の中心からのずれですが、章の町（town）がありません"));
			}
			for (const FName Flag : Step.Flags)
			{
				if (!Flag.ToString().StartsWith(TEXT("story.")))
				{
					OutErrors.Add(FString::Printf(TEXT("%s の印「%s」は story. で始めてください"), *Where, *Flag.ToString()));
				}
				else if (StoryFlags.Num() > 0 && !StoryFlags.Contains(Flag))
				{
					OutErrors.Add(FString::Printf(TEXT("%s の印「%s」を立てるイベントがありません（済まない手順）"), *Where, *Flag.ToString()));
				}
			}
			if (!EvsChapterCinematicNameOk(Step.Cinematic))
			{
				OutErrors.Add(FString::Printf(TEXT("%s の映像（cinematic）「%s」は、映像の名前になりません"), *Where, *Step.Cinematic));
			}
			for (const FEvsChapterLineDef& Line : Step.Scene)
			{
				if (Line.Text.TrimStartAndEnd().IsEmpty())
				{
					OutErrors.Add(Where + TEXT(" の場面に、本文（text）の空の台詞があります"));
				}
				bool bHero = false;
				FVector2D At;
				if (!Line.Camera.IsEmpty() && !ParseCamera(Line.Camera, bHero, At))
				{
					OutErrors.Add(FString::Printf(TEXT("%s の場面のカメラ「%s」は \"hero\" か \"x,y\"（町の中心からのずれ、m）にしてください"), *Where, *Line.Camera));
				}
				else if (!Line.Camera.IsEmpty() && !bHero && Chapter.Town.IsEmpty())
				{
					OutErrors.Add(Where + TEXT(" の場面のカメラは町の中心からのずれですが、章の町（town）がありません"));
				}
				if (!Line.Mark.IsEmpty() && Line.Mark != TEXT("on") && Line.Mark != TEXT("off"))
				{
					OutErrors.Add(FString::Printf(TEXT("%s の場面の地面の線（mark）「%s」は \"on\" か \"off\" にしてください"), *Where, *Line.Mark));
				}
				else if (Line.Mark == TEXT("on") && (Chapter.MarkLine.Num() < 3 || Chapter.Town.IsEmpty()))
				{
					OutErrors.Add(Where + TEXT(" の場面で地面の線を出しますが、章の町（town）か、3 つ以上の角の線（markLine）がありません"));
				}
			}
			for (const FString& Change : Step.WorldChanges)
			{
				EWorldChange Kind;
				FString Id;
				if (!ParseWorldChange(Change, Kind, Id))
				{
					OutErrors.Add(FString::Printf(TEXT("%s の世界の変化「%s」は bridgeSpan:<橋の ID> か riverRefill:<川の ID> にしてください"), *Where, *Change));
				}
				else if (Kind == EWorldChange::MountainBreak)
				{
					OutErrors.Add(FString::Printf(TEXT("%s に世界の変化「%s」は書けません（mountain_breaks.json の印が決める）"), *Where, *Change));
				}
			}
			if (!Step.HeroName.IsEmpty() && Step.HeroName.TrimStartAndEnd() != Step.HeroName)
			{
				OutErrors.Add(Where + TEXT(" の主人公の名（heroName）の前後に空白があります"));
			}
		}
		for (const FEvsChapterFoeDef& Foe : Chapter.Foes)
		{
			bool bFoeTwice = false;
			FoeIds.Add(Foe.Id, &bFoeTwice);
			const FString Where = FString::Printf(TEXT("chapters.json: 章 %s の敵「%s」"), *Name, *Foe.Id.ToString());
			if (Foe.Id.IsNone() || bFoeTwice || Foe.Unit.IsNone())
			{
				OutErrors.Add(Where + TEXT(" の ID が空か、ほかの敵と重なっているか、敵の種類（unit）がありません"));
			}
			if (!Foe.Flag.ToString().StartsWith(TEXT("story.")))
			{
				OutErrors.Add(Where + TEXT(" の倒すと立つ印（flag）は story. で始めてください"));
			}
			if (Chapter.Town.IsEmpty() && Foe.Town.IsEmpty() && Foe.Dungeon.IsEmpty())
			{
				OutErrors.Add(Where + TEXT(" の場所は町の中心からのずれですが、章の町（town）がありません"));
			}
			if (!Foe.Town.IsEmpty() && !Foe.Dungeon.IsEmpty())
			{
				OutErrors.Add(Where + TEXT(" に、町（town）とダンジョン（dungeon）は一緒に書けません"));
			}
			const bool bSpotKnown = Foe.Spot == FName(TEXT("entrance")) || Foe.Spot == FName(TEXT("mid")) || Foe.Spot == FName(TEXT("far"));
			if (Foe.Dungeon.IsEmpty() ? !Foe.Spot.IsNone() : !bSpotKnown)
			{
				OutErrors.Add(Where + TEXT(" の spot は、ダンジョン（dungeon）があるときだけ、entrance・mid・far のどれかを書いてください"));
			}
			if (Foe.RefugeBelow < 0.0 || Foe.RefugeBelow >= 1.0 || (Foe.RefugeBelow > 0.0 && Foe.RefugeBlockM <= 0.0))
			{
				OutErrors.Add(Where + TEXT(" の逃げ場は、refugeBelow を 0 より大きく 1 より小さく、refugeBlockM を 0 より大きくしてください（使わないなら refugeBelow を書かない）"));
			}
			for (const FString& Cond : { Foe.From, Foe.Until })
			{
				FName CondChapter;
				int32 Number = 0;
				if (!Cond.IsEmpty() && !Cond.StartsWith(TEXT("story.")) && !ParseCondition(Cond, CondChapter, Number))
				{
					OutErrors.Add(FString::Printf(TEXT("%s の from・until「%s」は chapter:<章>.<手順> か story.<印> にしてください"), *Where, *Cond));
				}
			}
		}
	}
	return OutErrors.Num() == Before;
}

FString EvsChapter::OpeningCinematic(const FEvsChapterFile& File, FName ChapterId, int32 Step)
{
	return Step == 0 && File.Chapters.Num() > 0 && File.Chapters[0].Id == ChapterId ? File.Chapters[0].OpeningCinematic : FString();
}

TArray<FString> EvsChapter::CollectCinematics(const FEvsChapterFile& File)
{
	TArray<FString> Names;
	auto AddName = [&Names](const FString& Name)
	{
		if (!Name.IsEmpty())
		{
			Names.Add(Name);
		}
	};
	for (const FEvsChapterDef& Chapter : File.Chapters)
	{
		AddName(Chapter.OpeningCinematic);
		for (const FEvsChapterStepDef& Step : Chapter.Steps)
		{
			AddName(Step.Cinematic);
		}
		for (const FEvsChapterStrandDef& Strand : Chapter.Strands)
		{
			for (const FEvsChapterStepDef& Step : Strand.Steps)
			{
				AddName(Step.Cinematic);
			}
		}
	}
	return Names;
}

bool EvsChapter::AllowsCinematics(const TCHAR* CommandLine)
{
#if UE_BUILD_SHIPPING
	return true;	// 出荷用の構成では、検証用の起動引数を読まない（DEC-268）
#else
	// 自動の起動の .bat と wait_times.py は、どれも -unattended を付ける。手で付け忘れても流れないよう、名前でも見る。
	for (const TCHAR* Name : { TEXT("unattended"), TEXT("EvsPlayTest"), TEXT("EvsBench"), TEXT("EvsBenchWait"), TEXT("EvsAutoShot"), TEXT("EvsShotScreens"), TEXT("EvsShotMaps"), TEXT("EvsVerifyCinema") })
	{
		if (FParse::Param(CommandLine, Name))
		{
			return false;
		}
	}
	for (const TCHAR* Name : { TEXT("EvsMeet="), TEXT("EvsShotUnits="), TEXT("EvsChapter01Preview=") })
	{
		FString Value;
		if (FParse::Value(CommandLine, Name, Value, false))
		{
			return false;
		}
	}
	return true;
#endif
}

bool EvsChapter::ParseCamera(const FString& Camera, bool& bOutHero, FVector2D& OutLocalM)
{
	bOutHero = false;
	if (Camera.Equals(TEXT("hero"), ESearchCase::CaseSensitive))
	{
		bOutHero = true;
		return true;
	}
	FString X, Y;
	if (!Camera.Split(TEXT(","), &X, &Y))
	{
		return false;
	}
	X.TrimStartAndEndInline();
	Y.TrimStartAndEndInline();
	if (!X.IsNumeric() || !Y.IsNumeric())
	{
		return false;
	}
	OutLocalM = FVector2D(FCString::Atod(*X), FCString::Atod(*Y));
	return true;
}

bool EvsChapter::SceneCameraAt(const TArray<FEvsChapterLineDef>& Lines, int32 LineIndex, bool& bOutHero, FVector2D& OutLocalM)
{
	for (int32 Index = FMath::Min(LineIndex, Lines.Num() - 1); Index >= 0; --Index)
	{
		if (!Lines[Index].Camera.IsEmpty())
		{
			return ParseCamera(Lines[Index].Camera, bOutHero, OutLocalM);
		}
	}
	return false;
}

bool EvsChapter::ParseWorldChange(const FString& Change, EWorldChange& OutKind, FString& OutId)
{
	FString Kind;
	if (!Change.Split(TEXT(":"), &Kind, &OutId) || OutId.TrimStartAndEnd().IsEmpty() || OutId.TrimStartAndEnd() != OutId)
	{
		return false;
	}
	if (Kind == TEXT("bridgeSpan")) { OutKind = EWorldChange::BridgeSpan; return true; }
	if (Kind == TEXT("riverRefill")) { OutKind = EWorldChange::RiverRefill; return true; }
	if (Kind == TEXT("mountainBreak")) { OutKind = EWorldChange::MountainBreak; return true; }
	return false;
}

void EvsChapter::CollectWorldChanges(const FEvsChapterFile& File, FName CurrentChapter, int32 CurrentStep, TArray<FString>& OutAll, TSet<FString>& OutDone)
{
	OutAll.Reset();
	OutDone.Reset();
	const bool bKnown = Find(File, CurrentChapter) != nullptr;
	bool bBeforeCurrent = bKnown;	// 並びでいまの章より前の章か
	for (const FEvsChapterDef& Chapter : File.Chapters)
	{
		const bool bCurrent = Chapter.Id == CurrentChapter;
		if (bCurrent)
		{
			bBeforeCurrent = false;
		}
		for (int32 Index = 0; Index < Chapter.Steps.Num(); ++Index)
		{
			for (const FString& Change : Chapter.Steps[Index].WorldChanges)
			{
				OutAll.AddUnique(Change);
				if (bBeforeCurrent || (bCurrent && Index < CurrentStep))
				{
					OutDone.Add(Change);
				}
			}
		}
	}
}

bool EvsChapter::ValidateJoiners(const FEvsChapterFile& File, const TArray<FEvsPersonDef>& People, TArray<FString>& OutErrors)
{
	const int32 Before = OutErrors.Num();
	TSet<int32> Seen;
	auto Check = [&](const FEvsChapterDef& Chapter, const TArray<FEvsChapterStepDef>& Steps, const FString& Where)
	{
		for (int32 Index = 0; Index < Steps.Num(); ++Index)
		{
			for (const int32 Id : Steps[Index].JoinPeople)
			{
				const FEvsPersonDef* Person = People.FindByPredicate([Id](const FEvsPersonDef& P) { return P.PersonId == Id; });
				bool bTwice = false;
				Seen.Add(Id, &bTwice);
				const TCHAR* Reason = !Person ? TEXT("people.json にいない人") : Person->Protagonist ? TEXT("主人公")
					: Person->InitiallyJoined ? TEXT("始めから仲間の人") : bTwice ? TEXT("ほかの手順でも加わる人") : nullptr;
				if (Reason)
				{
					OutErrors.Add(FString::Printf(TEXT("chapters.json: 章 %s の%s手順 %d の joinPeople に、%s（%d）が書いてあります"), *Chapter.Id.ToString(), *Where, Index + 1, Reason, Id));
				}
			}
		}
	};
	for (const FEvsChapterDef& Chapter : File.Chapters)
	{
		Check(Chapter, Chapter.Steps, FString());
		for (const FEvsChapterStrandDef& Strand : Chapter.Strands)
		{
			Check(Chapter, Strand.Steps, FString::Printf(TEXT("筋 %s の"), *Strand.Id.ToString()));
		}
	}
	return OutErrors.Num() == Before;
}

// いまの進みまでに済んだ手順（筋の手順も）を、章の並びの順に渡す。知らない章なら何もしない。
static void ForEachDoneStep(const FEvsChapterFile& File, FName CurrentChapter, int32 CurrentStep, TFunctionRef<bool(FName)> HasFlag, TFunctionRef<void(const FEvsChapterStepDef&)> Visit)
{
	if (!EvsChapter::Find(File, CurrentChapter))
	{
		return;
	}
	auto Take = [&Visit](const TArray<FEvsChapterStepDef>& Steps, int32 Done)
	{
		for (int32 Index = 0; Index < FMath::Min(Done, Steps.Num()); ++Index)
		{
			Visit(Steps[Index]);
		}
	};
	for (const FEvsChapterDef& Chapter : File.Chapters)
	{
		const bool bCurrent = Chapter.Id == CurrentChapter;
		Take(Chapter.Steps, bCurrent ? CurrentStep : Chapter.Steps.Num());
		for (const FEvsChapterStrandDef& Strand : Chapter.Strands)
		{
			Take(Strand.Steps, bCurrent ? EvsChapter::StrandStep(Chapter, Strand, HasFlag) : Strand.Steps.Num());
		}
		if (bCurrent)
		{
			return;
		}
	}
}

void EvsChapter::CollectJoiners(const FEvsChapterFile& File, FName CurrentChapter, int32 CurrentStep, TFunctionRef<bool(FName)> HasFlag, TArray<int32>& OutPersonIds)
{
	OutPersonIds.Reset();
	ForEachDoneStep(File, CurrentChapter, CurrentStep, HasFlag, [&OutPersonIds](const FEvsChapterStepDef& Step)
	{
		for (const int32 Id : Step.JoinPeople)
		{
			OutPersonIds.AddUnique(Id);
		}
	});
}

bool EvsChapter::ValidateGifts(const FEvsChapterFile& File, const TArray<FEvsItemDef>& Items, TArray<FString>& OutErrors)
{
	const int32 Before = OutErrors.Num();
	TSet<FName> Seen;
	auto Check = [&](const FEvsChapterDef& Chapter, const TArray<FEvsChapterStepDef>& Steps, const FString& Where)
	{
		for (int32 Index = 0; Index < Steps.Num(); ++Index)
		{
			const FString Owner = FString::Printf(TEXT("chapters.json: 章 %s の%s手順 %d"), *Chapter.Id.ToString(), *Where, Index + 1);
			for (const FName Id : Steps[Index].GiveItems)
			{
				const FEvsItemDef* Item = Items.FindByPredicate([Id](const FEvsItemDef& I) { return I.Id == Id; });
				bool bTwice = false;
				Seen.Add(Id, &bTwice);
				const TCHAR* Reason = !Item ? TEXT("items.json に無い品") : Item->Kind != EEvsItemKind::KeyItem ? TEXT("貴重品でない品")
					: bTwice ? TEXT("ほかの手順でも渡す品") : nullptr;
				if (Reason)
				{
					OutErrors.Add(FString::Printf(TEXT("%s の giveItems に、%s（%s）が書いてあります"), *Owner, Reason, *Id.ToString()));
				}
			}
			if (Steps[Index].GiveItems.Num() == 0 && !Steps[Index].GiveFrom.IsEmpty())
			{
				OutErrors.Add(FString::Printf(TEXT("%s に、giveItems が無いのに giveFrom が書いてあります"), *Owner));
			}
		}
	};
	for (const FEvsChapterDef& Chapter : File.Chapters)
	{
		Check(Chapter, Chapter.Steps, FString());
		for (const FEvsChapterStrandDef& Strand : Chapter.Strands)
		{
			Check(Chapter, Strand.Steps, FString::Printf(TEXT("筋 %s の"), *Strand.Id.ToString()));
		}
	}
	return OutErrors.Num() == Before;
}

void EvsChapter::CollectGifts(const FEvsChapterFile& File, FName CurrentChapter, int32 CurrentStep, TFunctionRef<bool(FName)> HasFlag, TArray<FName>& OutItemIds)
{
	OutItemIds.Reset();
	ForEachDoneStep(File, CurrentChapter, CurrentStep, HasFlag, [&OutItemIds](const FEvsChapterStepDef& Step)
	{
		for (const FName Id : Step.GiveItems)
		{
			OutItemIds.AddUnique(Id);
		}
	});
}

FName EvsChapter::GiftFlag(FName ItemId)
{
	return FName(*FString::Printf(TEXT("chapterGift.%s"), *ItemId.ToString()));
}

const FEvsChapterDef* EvsChapter::Find(const FEvsChapterFile& File, FName ChapterId)
{
	return File.Chapters.FindByPredicate([ChapterId](const FEvsChapterDef& Chapter) { return Chapter.Id == ChapterId; });
}

const FEvsChapterDef* EvsChapter::Next(const FEvsChapterFile& File, FName ChapterId)
{
	const int32 Index = File.Chapters.IndexOfByPredicate([ChapterId](const FEvsChapterDef& Chapter) { return Chapter.Id == ChapterId; });
	return Index != INDEX_NONE && File.Chapters.IsValidIndex(Index + 1) ? &File.Chapters[Index + 1] : nullptr;
}

const FEvsChapterDef* EvsChapter::NextReady(const FEvsChapterFile& File, FName ChapterId, TFunctionRef<bool(FName)> HasFlag)
{
	const FEvsChapterDef* Chapter = Next(File, ChapterId);
	return Chapter && (Chapter->StartFlag.IsNone() || HasFlag(Chapter->StartFlag)) ? Chapter : nullptr;
}

bool EvsChapter::PlaceWorldM(const FEvsChapterStepDef& Step, const FVector2D& TownCenterM, bool bHasTown, FVector2D& OutM)
{
	if (Step.World)
	{
		OutM = Step.Place;
		return true;
	}
	if (!bHasTown)
	{
		return false;
	}
	OutM = TownCenterM + Step.Place;	// 町の向きは見ない（東西南北のままのずれ）
	return true;
}

bool EvsChapter::IsStepDone(const FEvsChapterStepDef& Step, TFunctionRef<bool(FName)> HasFlag, const FVector2D& HeroM, const FVector2D& TownCenterM, bool bHasTown)
{
	int32 Raised = 0;
	for (const FName Flag : Step.Flags)
	{
		Raised += HasFlag(Flag) ? 1 : 0;
	}
	if (Raised > 0 && (!Step.AllFlags || Raised == Step.Flags.Num()))
	{
		return true;
	}
	FVector2D PlaceM;
	return Step.RadiusM > 0.0 && PlaceWorldM(Step, TownCenterM, bHasTown, PlaceM) && FVector2D::Distance(HeroM, PlaceM) <= Step.RadiusM;
}

bool EvsChapter::ParseCondition(const FString& Cond, FName& OutChapter, int32& OutStepNumber)
{
	if (!Cond.StartsWith(ConditionPrefix))
	{
		return false;
	}
	FString Chapter;
	FString Number;
	if (!Cond.RightChop(FCString::Strlen(ConditionPrefix)).Split(TEXT("."), &Chapter, &Number) || Chapter.IsEmpty() || Number.IsEmpty() || !Number.IsNumeric())
	{
		return false;
	}
	OutChapter = FName(*Chapter);
	OutStepNumber = FCString::Atoi(*Number);
	return OutStepNumber >= 1;
}

bool EvsChapter::AtLeast(const FEvsChapterFile& File, FName CurrentChapter, int32 CurrentStep, FName Chapter, int32 StepNumber)
{
	const int32 Current = File.Chapters.IndexOfByPredicate([CurrentChapter](const FEvsChapterDef& C) { return C.Id == CurrentChapter; });
	const int32 Wanted = File.Chapters.IndexOfByPredicate([Chapter](const FEvsChapterDef& C) { return C.Id == Chapter; });
	if (Current == INDEX_NONE || Wanted == INDEX_NONE)
	{
		return false;
	}
	if (Current != Wanted)
	{
		return Current > Wanted;
	}
	return CurrentStep >= File.Chapters[Wanted].Steps.Num() || CurrentStep + 1 >= StepNumber;
}

FName EvsChapter::StrandFlag(FName ChapterId, FName StrandId, int32 Number)
{
	return FName(*FString::Printf(TEXT("story.%s_%s_%d"), *ChapterId.ToString(), *StrandId.ToString(), Number));
}

int32 EvsChapter::StrandStep(const FEvsChapterDef& Chapter, const FEvsChapterStrandDef& Strand, TFunctionRef<bool(FName)> HasFlag)
{
	int32 Done = 0;
	while (Done < Strand.Steps.Num() && HasFlag(StrandFlag(Chapter.Id, Strand.Id, Done + 1)))
	{
		++Done;
	}
	return Done;
}

bool EvsChapter::AllStrandsDone(const FEvsChapterDef& Chapter, TFunctionRef<bool(FName)> HasFlag)
{
	for (const FEvsChapterStrandDef& Strand : Chapter.Strands)
	{
		if (StrandStep(Chapter, Strand, HasFlag) < Strand.Steps.Num())
		{
			return false;
		}
	}
	return true;
}

FName EvsChapter::FoeBlockedFlag(const FEvsChapterFoeDef& Foe)
{
	return Foe.RefugeBelow > 0.0 ? FName(*(Foe.Flag.ToString() + TEXT("_blocked"))) : NAME_None;
}

void EvsChapter::CollectFoeFlags(const FEvsChapterFile& File, TSet<FName>& OutFlags)
{
	for (const FEvsChapterDef& Chapter : File.Chapters)
	{
		for (const FEvsChapterFoeDef& Foe : Chapter.Foes)
		{
			OutFlags.Add(Foe.Flag);
			if (Foe.RefugeBelow > 0.0)
			{
				OutFlags.Add(FoeBlockedFlag(Foe));
			}
		}
	}
}

bool EvsChapter::IsFoePresent(const FEvsChapterFile& File, FName CurrentChapter, int32 CurrentStep, const FEvsChapterFoeDef& Foe, TFunctionRef<bool(FName)> HasFlag)
{
	return !HasFlag(Foe.Flag) && IsPresent(File, CurrentChapter, CurrentStep, Foe.From, Foe.Until, HasFlag);
}

void EvsChapter::CollectCodeFlags(TSet<FName>& OutFlags)
{
	OutFlags.Add(EvsSeal::SealedFlag);
}

void EvsChapter::CollectAutoFlags(const FEvsChapterFile& File, TSet<FName>& OutFlags)
{
	CollectFoeFlags(File, OutFlags);
	for (const FEvsChapterDef& Chapter : File.Chapters)
	{
		for (const FEvsChapterStrandDef& Strand : Chapter.Strands)
		{
			for (int32 Number = 1; Number <= Strand.Steps.Num(); ++Number)
			{
				OutFlags.Add(StrandFlag(Chapter.Id, Strand.Id, Number));
			}
		}
	}
}

EvsChapter::FAdvance EvsChapter::Advance(const FEvsChapterDef& Chapter, int32& InOutStep, TFunctionRef<bool(FName)> HasFlag, TFunctionRef<void(FName)> SetFlag, const FVector2D& HeroM, const FVector2D& TownCenterM, bool bHasTown)
{
	FAdvance Result;
	if (!Chapter.Steps.IsValidIndex(InOutStep))
	{
		return Result;
	}
	const FEvsChapterStepDef& Step = Chapter.Steps[InOutStep];
	if (Step.AllStrands)
	{
		// 筋は好きな順に進む。1 回に 1 つの筋の手順だけ済ませる（場面が重ならないように）。
		for (const FEvsChapterStrandDef& Strand : Chapter.Strands)
		{
			const int32 Done = StrandStep(Chapter, Strand, HasFlag);
			if (Strand.Steps.IsValidIndex(Done) && IsStepDone(Strand.Steps[Done], HasFlag, HeroM, TownCenterM, bHasTown))
			{
				SetFlag(StrandFlag(Chapter.Id, Strand.Id, Done + 1));
				Result.Step = &Strand.Steps[Done];
				Result.Strand = &Strand;
				Result.bStrandFinished = Done + 1 == Strand.Steps.Num();
				return Result;
			}
		}
		if (!AllStrandsDone(Chapter, HasFlag))
		{
			return Result;
		}
	}
	else if (!IsStepDone(Step, HasFlag, HeroM, TownCenterM, bHasTown))
	{
		return Result;
	}
	++InOutStep;
	Result.Step = &Step;
	return Result;
}

bool EvsChapter::IsPresent(const FEvsChapterFile& File, FName CurrentChapter, int32 CurrentStep, const FString& From, const FString& Until)
{
	return IsPresent(File, CurrentChapter, CurrentStep, From, Until, [](FName) { return false; });
}

bool EvsChapter::IsPresent(const FEvsChapterFile& File, FName CurrentChapter, int32 CurrentStep, const FString& From, const FString& Until, TFunctionRef<bool(FName)> HasFlag)
{
	auto Reached = [&](const FString& Cond)
	{
		if (Cond.StartsWith(TEXT("story.")))
		{
			return HasFlag(FName(*Cond));
		}
		FName Chapter;
		int32 Number = 0;
		return ParseCondition(Cond, Chapter, Number) && AtLeast(File, CurrentChapter, CurrentStep, Chapter, Number);
	};
	return (From.IsEmpty() || Reached(From)) && (Until.IsEmpty() || !Reached(Until));
}

bool EvsChapter::SceneMarkAt(const TArray<FEvsChapterLineDef>& Lines, int32 LineIndex)
{
	for (int32 Index = FMath::Min(LineIndex, Lines.Num() - 1); Index >= 0; --Index)
	{
		if (!Lines[Index].Mark.IsEmpty())
		{
			return Lines[Index].Mark == TEXT("on");
		}
	}
	return false;
}

FString EvsChapter::HudLine(const FEvsChapterDef& Chapter, int32 Step, TFunctionRef<bool(FName)> HasFlag)
{
	FString Line = HudLine(Chapter, Step);
	if (!Chapter.Steps.IsValidIndex(Step) || !Chapter.Steps[Step].AllStrands)
	{
		return Line;
	}
	TArray<FString> Open;
	for (const FEvsChapterStrandDef& Strand : Chapter.Strands)
	{
		const int32 Done = StrandStep(Chapter, Strand, HasFlag);
		if (Strand.Steps.IsValidIndex(Done))
		{
			Open.Add(Strand.Name + TEXT("：") + Strand.Steps[Done].Goal);
		}
	}
	return Open.Num() > 0 ? Line + TEXT("（") + FString::Join(Open, TEXT("／")) + TEXT("）") : Line;
}

// 【仮】占い師の台詞（DEC-371(2)）
TArray<FEvsChapterLineDef> EvsChapter::FortuneLines(const FEvsChapterDef& Chapter, int32 Step, TFunctionRef<bool(FName)> HasFlag, const FString& PlaceTownName)
{
	TArray<FEvsChapterLineDef> Lines;
	auto Say = [&Lines](const FString& Text)
	{
		FEvsChapterLineDef& Line = Lines.AddDefaulted_GetRef();
		Line.Who = TEXT("占い師");
		Line.Text = Text;
	};
	Say(TEXT("……水晶に、あなたの行く先がうつっている。"));
	if (!Chapter.Steps.IsValidIndex(Step))
	{
		Say(TEXT("いまは、見えるものがない。"));
		return Lines;
	}
	Say(FString::Printf(TEXT("次にすることは、「%s」。"), *Chapter.Steps[Step].Goal));
	if (Chapter.Steps[Step].AllStrands)
	{
		for (const FEvsChapterStrandDef& Strand : Chapter.Strands)
		{
			const int32 Done = StrandStep(Chapter, Strand, HasFlag);
			if (Strand.Steps.IsValidIndex(Done))
			{
				Say(FString::Printf(TEXT("%sでは、「%s」。"), *Strand.Name, *Strand.Steps[Done].Goal));
			}
		}
	}
	if (!PlaceTownName.IsEmpty())
	{
		Say(FString::Printf(TEXT("行き先は、%sのあたりだ。"), *PlaceTownName));
	}
	return Lines;
}

FString EvsChapter::HudLine(const FEvsChapterDef& Chapter, int32 Step)
{
	const FString Head = FString::Printf(TEXT("第 %d 章　%s"), Chapter.Number, *Chapter.Title);
	if (Chapter.Steps.IsValidIndex(Step))
	{
		return Head + TEXT("｜") + Chapter.Steps[Step].Goal;
	}
	return Head + TEXT("｜") + (Chapter.EndText.IsEmpty() ? FString(TEXT("おわり")) : Chapter.EndText);
}
