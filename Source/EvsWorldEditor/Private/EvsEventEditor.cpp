#include "EvsEventEditor.h"
#include "EvsCinematic.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
	TArray<FEvsEventCommand>* EvsEdSlotOf(FEvsEventCommand& C, EEvsEvSlot Slot)
	{
		switch (Slot)
		{
		case EEvsEvSlot::Then: return &C.Then;
		case EEvsEvSlot::Else: return &C.Else;
		case EEvsEvSlot::Cases: return &C.Cases;
		default: return nullptr;
		}
	}

	FString EvsEdShort(const FString& Text, int32 Max = 36)
	{
		FString One = Text.Replace(TEXT("\n"), TEXT(" "));
		return One.Len() > Max ? One.Left(Max) + TEXT("…") : One;
	}

	FEvsEvPath EvsEdParent(const FEvsEvPath& Path)
	{
		FEvsEvPath Parent = Path;
		if (Parent.Num() > 0)
		{
			Parent.Pop();
		}
		return Parent;
	}

	FEvsEvPath EvsEdChild(const FEvsEvPath& Owner, EEvsEvSlot Slot, int32 Index)
	{
		FEvsEvPath Path = Owner;
		Path.Add({ Slot, Index });
		return Path;
	}

	bool EvsEdFindPath(const TArray<FEvsEventCommand>& Block, const FEvsEvPath& Owner, EEvsEvSlot Slot, int32 Line, int32 Column, FEvsEvPath& OutPath)
	{
		for (int32 I = 0; I < Block.Num(); ++I)
		{
			const FEvsEventCommand& C = Block[I];
			const FEvsEvPath Path = EvsEdChild(Owner, Slot, I);
			if (C.Line == Line && C.Column == Column)
			{
				OutPath = Path;
				return true;
			}
			if (EvsEdFindPath(C.Cases, Path, EEvsEvSlot::Cases, Line, Column, OutPath) || EvsEdFindPath(C.Then, Path, EEvsEvSlot::Then, Line, Column, OutPath)
				|| EvsEdFindPath(C.Else, Path, EEvsEvSlot::Else, Line, Column, OutPath))
			{
				return true;
			}
		}
		return false;
	}

	void EvsEdVisit(const TArray<FEvsEventCommand>& Block, TFunctionRef<void(const FEvsEventCommand&)> Visit)
	{
		for (const FEvsEventCommand& C : Block)
		{
			Visit(C);
			EvsEdVisit(C.Cases, Visit);
			EvsEdVisit(C.Then, Visit);
			EvsEdVisit(C.Else, Visit);
		}
	}

	// 書き直したあとの名前。書き方（映像の置き場からの名前か、「/」で始まる場所か。後ろに「.名前」が付くか）は、もとのまま。
	FString EvsEdNewCinematicName(const FString& Name, const FString& NewObjectPath)
	{
		FString New = Name.Contains(TEXT(".")) ? NewObjectPath : FPaths::GetBaseFilename(NewObjectPath, false);
		if (!Name.StartsWith(TEXT("/")))
		{
			New.RemoveFromStart(EvsEvent::CinematicRoot());
		}
		return New;
	}

	// 文の中の playCinematic の値のうち、古い資産を指すものだけを書き直す（ほかの字には触らない）。書き直した数。
	int32 EvsEdRenameCinematic(FString& Text, const FEvsEventDef& Def, const FString& OldObjectPath, const FString& NewObjectPath)
	{
		TArray<int32> LineStarts = { 0 };
		for (int32 I = 0; I < Text.Len(); ++I)
		{
			if (Text[I] == TEXT('\n'))
			{
				LineStarts.Add(I + 1);
			}
		}
		struct FSpan
		{
			int32 Begin = 0;
			int32 End = 0;
			FString Value;
		};
		TArray<FSpan> Spans;
		EvsEdVisit(Def.Do, [&](const FEvsEventCommand& C)
		{
			const FString Name = C.Name.ToString();
			if (C.Kind != EEvsEventCommand::PlayCinematic || !EvsEvent::CinematicObjectPath(Name).Equals(OldObjectPath, ESearchCase::IgnoreCase) || !LineStarts.IsValidIndex(C.Line - 1))
			{
				return;
			}
			const FString Key = TEXT("\"playCinematic\"");
			const int32 At = Text.Find(Key, ESearchCase::CaseSensitive, ESearchDir::FromStart, LineStarts[C.Line - 1] + C.Column - 1);
			const int32 Colon = At == INDEX_NONE ? INDEX_NONE : Text.Find(TEXT(":"), ESearchCase::CaseSensitive, ESearchDir::FromStart, At + Key.Len());
			const int32 Quote = Colon == INDEX_NONE ? INDEX_NONE : Text.Find(TEXT("\""), ESearchCase::CaseSensitive, ESearchDir::FromStart, Colon);
			if (Quote == INDEX_NONE)
			{
				return;
			}
			int32 End = Quote + 1;
			while (End < Text.Len() && Text[End] != TEXT('"'))
			{
				End += Text[End] == TEXT('\\') ? 2 : 1;
			}
			if (End >= Text.Len())
			{
				return;
			}
			FSpan& Span = Spans.AddDefaulted_GetRef();
			Span.Begin = Quote + 1;
			Span.End = End;
			Span.Value = EvsEdNewCinematicName(Name, NewObjectPath);
		});
		Spans.Sort([](const FSpan& A, const FSpan& B) { return A.Begin > B.Begin; });	// 後ろから直すと、前の位置がずれない
		for (const FSpan& Span : Spans)
		{
			Text = Text.Left(Span.Begin) + Span.Value + Text.Mid(Span.End);
		}
		return Spans.Num();
	}
}

bool FEvsEventEditModel::Load(const FString& InGameDataDir, FString& OutMessage)
{
	GameDataDir = InGameDataDir;
	Master = FEvsMasterData();
	Docs.Reset();
	Selected = INDEX_NONE;
	TArray<FString> LoadErrors;
	if (!Master.LoadFrom(GameDataDir, LoadErrors))
	{
		OutMessage = TEXT("GameData を読めません：") + FString::Join(LoadErrors, TEXT(" / "));
		return false;
	}
	TArray<FString> Names;
	const FString Dir = GameDataDir / TEXT("events");
	IFileManager::Get().FindFiles(Names, *(Dir / TEXT("*.event.json")), true, false);
	Names.Sort();
	for (const FString& Name : Names)
	{
		FEvsEventDoc& Doc = Docs.AddDefaulted_GetRef();
		Doc.Path = Dir / Name;
		Doc.File = TEXT("GameData/events/") + Name;
		FString Text;
		FFileHelper::LoadFileToString(Text, *Doc.Path);
		ReadDoc(Doc, Text, Text);
	}
	RecheckAll();
	Selected = Docs.Num() > 0 ? 0 : INDEX_NONE;
	OutMessage = FString::Printf(TEXT("イベントを %d 読みました"), Docs.Num());
	return true;
}

void FEvsEventEditModel::ReadDoc(FEvsEventDoc& Doc, const FString& SavedText, const FString& Text)
{
	Doc.SavedText = SavedText;
	Doc.Text = Text;
	TArray<FEvsEventError> ParseErrors;
	Doc.bSyntaxOk = EvsEvent::Parse(Doc.Text, Doc.File, Doc.Def, ParseErrors) && ParseErrors.Num() == 0;
	Doc.Errors = ParseErrors;
	Doc.RewriteErrors.Reset();
}

int32 FEvsEventEditModel::FindDoc(FName EventId) const
{
	return Docs.IndexOfByPredicate([EventId](const FEvsEventDoc& Doc) { return Doc.Def.Id == EventId; });
}

bool FEvsEventEditModel::SelectDoc(int32 Index)
{
	if (!Docs.IsValidIndex(Index))
	{
		return false;
	}
	Selected = Index;
	return true;
}

bool FEvsEventEditModel::HasDirty() const
{
	return Docs.ContainsByPredicate([](const FEvsEventDoc& Doc) { return Doc.IsDirty(); });
}

TArray<FEvsEventError> FEvsEventEditModel::GetAllErrors() const
{
	TArray<FEvsEventError> All;
	for (const FEvsEventDoc& Doc : Docs)
	{
		All.Append(Doc.Errors);
	}
	All.Append(OtherErrors);
	return All;
}

void FEvsEventEditModel::RecheckAll()
{
	TArray<FEvsEventDef> Events;
	for (FEvsEventDoc& Doc : Docs)
	{
		if (Doc.bSyntaxOk)
		{
			Doc.Errors.Reset();
			Events.Add(Doc.Def);
		}
	}
	TArray<FEvsEventError> Errors;
	EvsEvent::Validate(Events, Master.MakeEventKnown(), Errors);
	for (const FEvsEventError& Error : Errors)
	{
		if (FEvsEventDoc* Doc = Docs.FindByPredicate([&Error](const FEvsEventDoc& D) { return D.File == Error.File; }))
		{
			Doc->Errors.Add(Error);
		}
	}
	// 話せる人は、話しかけて始まるイベントを持つ（ゲームの読み込みと同じ決まり。誤りのあるイベントは動かないので数えない）。
	OtherErrors.Reset();
	for (const FEvsTalkerDef& Talker : Master.Scenario.Talkers)
	{
		const bool bHas = Docs.ContainsByPredicate([&Talker](const FEvsEventDoc& D) { return D.bSyntaxOk && D.Errors.Num() == 0 && D.Def.Who == Talker.Id && D.Def.By.Contains(FName(TEXT("talk"))); });
		if (!bHas)
		{
			FEvsEventError E;
			E.File = TEXT("GameData/scenario_minimal.json");
			E.Message = FString::Printf(TEXT("話せる人 %s に、話しかけて始まるイベント（誤りの無いもの）がありません"), *Talker.Id.ToString());
			OtherErrors.Add(E);
		}
	}
	// 画面で直した文の、書き方の誤り。ここで足し直さないと、確かめ直すたびに消えて、誤りのあるイベントを流せてしまう。
	for (FEvsEventDoc& Doc : Docs)
	{
		Doc.Errors.Append(Doc.RewriteErrors);
	}
}

void FEvsEventEditModel::Rebuild()
{
	if (!Docs.IsValidIndex(Selected))
	{
		return;
	}
	FEvsEventDoc& Doc = Docs[Selected];
	Doc.Text = EvsEvent::ToJson(Doc.Def);
	FEvsEventDef Again;
	TArray<FEvsEventError> ParseErrors;
	EvsEvent::Parse(Doc.Text, Doc.File, Again, ParseErrors);
	Doc.Def = MoveTemp(Again);
	// 書いた文は必ず読める（読めなければ ToJson の誤り）。念のため誤りとして出す。
	Doc.bSyntaxOk = true;
	Doc.RewriteErrors = MoveTemp(ParseErrors);
	RecheckAll();
}

bool FEvsEventEditModel::CanEdit(FString& OutMessage) const
{
	const FEvsEventDoc* Doc = GetDoc();
	if (!Doc)
	{
		OutMessage = TEXT("イベントを選んでください");
		return false;
	}
	if (!Doc->bSyntaxOk)
	{
		OutMessage = TEXT("このファイルは JSON として読めないので、ここでは直せません。テキストエディタで直して「読み直す」を押してください");
		return false;
	}
	return true;
}

FEvsEventCommand* FEvsEventEditModel::Resolve(FEvsEventDef& Def, const FEvsEvPath& Path) const
{
	TArray<FEvsEventCommand>* Block = &Def.Do;
	FEvsEventCommand* Command = nullptr;
	for (int32 I = 0; I < Path.Num(); ++I)
	{
		if (I > 0)
		{
			Block = EvsEdSlotOf(*Command, Path[I].Slot);
		}
		else if (Path[I].Slot != EEvsEvSlot::Do)
		{
			return nullptr;
		}
		if (!Block || !Block->IsValidIndex(Path[I].Index))
		{
			return nullptr;
		}
		Command = &(*Block)[Path[I].Index];
	}
	return Command;
}

TArray<FEvsEventCommand>* FEvsEventEditModel::ResolveBlock(FEvsEventDef& Def, const FEvsEvPath& Owner, EEvsEvSlot Slot) const
{
	if (Owner.Num() == 0)
	{
		return Slot == EEvsEvSlot::Do ? &Def.Do : nullptr;
	}
	FEvsEventCommand* Command = Resolve(Def, Owner);
	return Command ? EvsEdSlotOf(*Command, Slot) : nullptr;
}

const FEvsEventCommand* FEvsEventEditModel::FindCommand(const FEvsEvPath& Path) const
{
	const FEvsEventDoc* Doc = GetDoc();
	return Doc && Path.Num() > 0 ? Resolve(const_cast<FEvsEventDef&>(Doc->Def), Path) : nullptr;
}

FString FEvsEventEditModel::TalkerName(FName Id) const
{
	const FEvsTalkerDef* Talker = Master.Scenario.Talkers.FindByPredicate([Id](const FEvsTalkerDef& T) { return T.Id == Id; });
	return Talker ? Talker->Name : Id.ToString();
}

TArray<FEvsEvRow> FEvsEventEditModel::BuildRows() const
{
	TArray<FEvsEvRow> Rows;
	const FEvsEventDoc* Doc = GetDoc();
	if (!Doc)
	{
		return Rows;
	}
	const FEvsEventDef& Def = Doc->Def;
	TArray<const FEvsEventError*> Unplaced;
	for (const FEvsEventError& E : Doc->Errors)
	{
		Unplaced.Add(&E);
	}
	auto TakeError = [&Unplaced](int32 Line, int32 Column)
	{
		TArray<FString> Messages;
		for (int32 I = Unplaced.Num() - 1; I >= 0; --I)
		{
			if (Unplaced[I]->Line == Line && Unplaced[I]->Column == Column)
			{
				Messages.Insert(Unplaced[I]->Message, 0);
				Unplaced.RemoveAt(I);
			}
		}
		return FString::Join(Messages, TEXT(" / "));
	};
	auto QuestTitle = [this](FName Quest)
	{
		const FEvsQuestDef* Q = Master.FindQuest(Quest);
		return Q ? FString::Printf(TEXT("%s（%s）"), *Quest.ToString(), *Q->Title) : Quest.ToString();
	};
	auto Label = [&](const FEvsEventCommand& C)
	{
		switch (C.Kind)
		{
		case EEvsEventCommand::Say:
			return FString::Printf(TEXT("台詞 %s【%s】%s"), *C.Id.ToString(), *TalkerName(C.Who.IsNone() ? Def.Who : C.Who), *EvsEdShort(C.Text));
		case EEvsEventCommand::If:
			return C.bCase ? FString::Printf(TEXT("場合：%s"), *C.Cond) : FString::Printf(TEXT("もし %s なら"), *C.Cond);
		case EEvsEventCommand::Choose: return FString(TEXT("場合を選ぶ（上から見て、最初に当てはまるものだけ）"));
		case EEvsEventCommand::Flag: return FString::Printf(TEXT("印を立てる：%s"), *C.Name.ToString());
		case EEvsEventCommand::Unflag: return FString::Printf(TEXT("印を消す：%s"), *C.Name.ToString());
		case EEvsEventCommand::Offer: return FString::Printf(TEXT("依頼：%s%s"), *QuestTitle(C.Name), C.Text.IsEmpty() ? TEXT("") : *(TEXT("「") + EvsEdShort(C.Text, 20) + TEXT("」")));
		case EEvsEventCommand::Report: return FString::Printf(TEXT("報告：%s"), *QuestTitle(C.Name));
		case EEvsEventCommand::Warp: return FString::Printf(TEXT("終わったら %s のそばへ移す"), *TalkerName(C.Name));
		case EEvsEventCommand::AddItem: return FString::Printf(TEXT("品を渡す：%s × %d"), *C.Name.ToString(), C.Count);
		case EEvsEventCommand::RemoveItem: return FString::Printf(TEXT("品を減らす：%s × %d"), *C.Name.ToString(), C.Count);
		case EEvsEventCommand::PlayCinematic:
		{
			TArray<FString> Casting;
			for (const FEvsEventRole& R : C.Roles)
			{
				Casting.Add(FString::Printf(TEXT("%s＝%s"), *R.Role.ToString(), *TalkerName(R.Who)));
			}
			return FString::Printf(TEXT("映像を流す：%s%s"), *C.Name.ToString(), Casting.Num() == 0 ? TEXT("") : *FString::Printf(TEXT("（%s）"), *FString::Join(Casting, TEXT("・"))));
		}
		case EEvsEventCommand::AddGold: return FString::Printf(TEXT("お金を渡す：%s G"), *C.Name.ToString());
		case EEvsEventCommand::Join:
		case EEvsEventCommand::Away:
		case EEvsEventCommand::Return:
		{
			const int32 Id = FCString::Atoi(*C.Name.ToString());
			const FEvsPersonDef* Person = Master.People.FindByPredicate([Id](const FEvsPersonDef& P) { return P.PersonId == Id; });
			return FString::Printf(TEXT("%s：%s"), C.Kind == EEvsEventCommand::Join ? TEXT("仲間に加える") : C.Kind == EEvsEventCommand::Away ? TEXT("一時離脱させる") : TEXT("離脱から戻す"),
				Person ? *Person->Name : *C.Name.ToString());
		}
		case EEvsEventCommand::Camera: return C.Text == TEXT("hero") ? FString(TEXT("カメラを主人公へ戻す")) : FString::Printf(TEXT("カメラを町の (%s) m へ移す"), *C.Text);
		}
		return FString();
	};
	// 始まりの行（誤りは最後に、置き場所の無いものをまとめて付ける）。
	{
		TArray<FString> By;
		for (const FName B : Def.By)
		{
			By.Add(B == TEXT("talk") ? TEXT("話しかける") : B == TEXT("bump") ? TEXT("ぶつかる") : B == TEXT("use") ? TEXT("品を使う") : B.ToString());
		}
		FEvsEvRow& Row = Rows.AddDefaulted_GetRef();
		Row.Kind = EEvsEvRow::Start;
		Row.Line = Def.StartLine;
		Row.Label = FString::Printf(TEXT("始まり：%s／相手 %s%s"), *FString::Join(By, TEXT("・")), *TalkerName(Def.Who), Def.bOnce ? TEXT("／一度だけ") : TEXT(""));
	}
	TFunction<void(const TArray<FEvsEventCommand>&, const FEvsEvPath&, EEvsEvSlot, int32)> AddBlock;
	auto AddEnd = [&Rows](const FEvsEvPath& Owner, EEvsEvSlot Slot, int32 Depth)
	{
		FEvsEvRow& Row = Rows.AddDefaulted_GetRef();
		Row.Kind = EEvsEvRow::End;
		Row.Depth = Depth;
		Row.Path = Owner;
		Row.Slot = Slot;
		Row.Label = TEXT("◇");
	};
	auto AddHeader = [&Rows](const FEvsEvPath& Owner, EEvsEvSlot Slot, int32 Depth, const TCHAR* Label)
	{
		FEvsEvRow& Row = Rows.AddDefaulted_GetRef();
		Row.Kind = EEvsEvRow::Header;
		Row.Depth = Depth;
		Row.Path = Owner;
		Row.Slot = Slot;
		Row.Label = Label;
	};
	AddBlock = [&](const TArray<FEvsEventCommand>& Block, const FEvsEvPath& Owner, EEvsEvSlot Slot, int32 Depth)
	{
		for (int32 I = 0; I < Block.Num(); ++I)
		{
			const FEvsEventCommand& C = Block[I];
			const FEvsEvPath Path = EvsEdChild(Owner, Slot, I);
			{
				FEvsEvRow& Row = Rows.AddDefaulted_GetRef();
				Row.Kind = EEvsEvRow::Command;
				Row.Depth = Depth;
				Row.Path = Path;
				Row.Slot = Slot;
				Row.Line = C.Line;
				Row.Label = Label(C);
				Row.Error = TakeError(C.Line, C.Column);
			}
			switch (C.Kind)
			{
			case EEvsEventCommand::If:
				AddBlock(C.Then, Path, EEvsEvSlot::Then, Depth + 1);
				AddEnd(Path, EEvsEvSlot::Then, Depth + 1);
				if (!C.bCase)
				{
					AddHeader(Path, EEvsEvSlot::Else, Depth, TEXT("そうでなければ"));
					AddBlock(C.Else, Path, EEvsEvSlot::Else, Depth + 1);
					AddEnd(Path, EEvsEvSlot::Else, Depth + 1);
				}
				break;
			case EEvsEventCommand::Offer:
				AddHeader(Path, EEvsEvSlot::Then, Depth, TEXT("受けたら"));
				AddBlock(C.Then, Path, EEvsEvSlot::Then, Depth + 1);
				AddEnd(Path, EEvsEvSlot::Then, Depth + 1);
				AddHeader(Path, EEvsEvSlot::Else, Depth, TEXT("断ったら"));
				AddBlock(C.Else, Path, EEvsEvSlot::Else, Depth + 1);
				AddEnd(Path, EEvsEvSlot::Else, Depth + 1);
				break;
			case EEvsEventCommand::Choose:
				AddBlock(C.Cases, Path, EEvsEvSlot::Cases, Depth + 1);
				AddHeader(Path, EEvsEvSlot::Else, Depth + 1, TEXT("どれでもなければ"));
				AddBlock(C.Else, Path, EEvsEvSlot::Else, Depth + 2);
				AddEnd(Path, EEvsEvSlot::Else, Depth + 2);
				break;
			case EEvsEventCommand::PlayCinematic:	// 映像の途中で出す台詞
				AddBlock(C.Then, Path, EEvsEvSlot::Then, Depth + 1);
				AddEnd(Path, EEvsEvSlot::Then, Depth + 1);
				break;
			default:
				break;
			}
		}
	};
	AddBlock(Def.Do, FEvsEvPath(), EEvsEvSlot::Do, 0);
	AddEnd(FEvsEvPath(), EEvsEvSlot::Do, 0);
	TArray<FString> Rest;
	for (const FEvsEventError* E : Unplaced)
	{
		Rest.Add(FString::Printf(TEXT("%d 行：%s"), E->Line, *E->Message));
	}
	Rows[0].Error = FString::Join(Rest, TEXT(" / "));
	return Rows;
}

bool FEvsEventEditModel::Insert(const FEvsEvRow& Row, EEvsEventCommand Kind, FEvsEvPath& OutSelect, FString& OutMessage)
{
	if (!CanEdit(OutMessage))
	{
		return false;
	}
	FEvsEventDef& Def = Docs[Selected].Def;
	FEvsEventCommand New;
	New.Kind = Kind;
	switch (Kind)
	{
	case EEvsEventCommand::Say:
	{
		// 使っていない一番小さい番号の台詞の ID。
		TSet<FName> Used;
		TFunction<void(const TArray<FEvsEventCommand>&)> Walk = [&](const TArray<FEvsEventCommand>& Block)
		{
			for (const FEvsEventCommand& C : Block)
			{
				Used.Add(C.Id);
				Walk(C.Then);
				Walk(C.Else);
				Walk(C.Cases);
			}
		};
		Walk(Def.Do);
		int32 N = 1;
		while (Used.Contains(FName(*FString::Printf(TEXT("l%d"), N))))
		{
			++N;
		}
		New.Id = FName(*FString::Printf(TEXT("l%d"), N));
		New.Text = TEXT("【仮】");
		break;
	}
	case EEvsEventCommand::Choose:
	{
		FEvsEventCommand Case;
		Case.Kind = EEvsEventCommand::If;
		Case.bCase = true;
		New.Cases.Add(Case);
		break;
	}
	case EEvsEventCommand::Flag:
	case EEvsEventCommand::Unflag:
		New.Name = TEXT("story.");
		break;
	case EEvsEventCommand::Camera:
		New.Text = TEXT("hero");
		break;
	case EEvsEventCommand::AddGold:
		New.Name = TEXT("10");
		break;
	case EEvsEventCommand::Warp:
	{
		const TArray<FName> Talkers = GetTalkers();
		New.Name = Talkers.Num() > 0 ? Talkers[0] : NAME_None;
		break;
	}
	case EEvsEventCommand::Offer:
	case EEvsEventCommand::Report:
	{
		const TArray<FName> Quests = GetQuestsOf(Def.Who);
		New.Name = Quests.Num() > 0 ? Quests[0] : NAME_None;
		break;
	}
	default:
		break;
	}
	FEvsEvPath Owner;
	EEvsEvSlot Slot = EEvsEvSlot::Do;
	int32 Index = 0;
	switch (Row.Kind)
	{
	case EEvsEvRow::Start:
		break;
	case EEvsEvRow::Header:
		Owner = Row.Path;
		Slot = Row.Slot;
		break;
	case EEvsEvRow::End:
	{
		Owner = Row.Path;
		Slot = Row.Slot;
		const TArray<FEvsEventCommand>* Block = ResolveBlock(Def, Owner, Slot);
		Index = Block ? Block->Num() : 0;
		break;
	}
	case EEvsEvRow::Command:
	{
		const FEvsEventCommand* At = Resolve(Def, Row.Path);
		if (At && At->bCase)
		{
			Owner = Row.Path;
			Slot = EEvsEvSlot::Then;
		}
		else
		{
			Owner = EvsEdParent(Row.Path);
			Slot = Row.Path.Last().Slot;
			Index = Row.Path.Last().Index + 1;
		}
		break;
	}
	}
	TArray<FEvsEventCommand>* Block = ResolveBlock(Def, Owner, Slot);
	if (!Block || Slot == EEvsEvSlot::Cases)
	{
		OutMessage = TEXT("ここには足せません（場合の並びには「場合を足す」で足します）");
		return false;
	}
	if (const FEvsEventCommand* Holder = Resolve(Def, Owner); Holder && Holder->Kind == EEvsEventCommand::PlayCinematic && Kind != EEvsEventCommand::Say)
	{
		OutMessage = TEXT("映像の中に足せるのは台詞だけです");
		return false;
	}
	Block->Insert(MoveTemp(New), FMath::Clamp(Index, 0, Block->Num()));
	OutSelect = EvsEdChild(Owner, Slot, FMath::Clamp(Index, 0, Block->Num() - 1));
	Rebuild();
	OutMessage = TEXT("命令を足しました");
	return true;
}

bool FEvsEventEditModel::AddCase(const FEvsEvRow& Row, FEvsEvPath& OutSelect, FString& OutMessage)
{
	if (!CanEdit(OutMessage))
	{
		return false;
	}
	FEvsEventDef& Def = Docs[Selected].Def;
	const FEvsEventCommand* At = Row.Kind == EEvsEvRow::Command ? Resolve(Def, Row.Path) : nullptr;
	FEvsEvPath Choose;
	int32 Index = 0;
	if (At && At->Kind == EEvsEventCommand::Choose)
	{
		Choose = Row.Path;
		Index = At->Cases.Num();
	}
	else if (At && At->bCase)
	{
		Choose = EvsEdParent(Row.Path);
		Index = Row.Path.Last().Index + 1;
	}
	else
	{
		OutMessage = TEXT("「場合を選ぶ」か、その場合を選んでください");
		return false;
	}
	FEvsEventCommand Case;
	Case.Kind = EEvsEventCommand::If;
	Case.bCase = true;
	TArray<FEvsEventCommand>* Cases = ResolveBlock(Def, Choose, EEvsEvSlot::Cases);
	Cases->Insert(MoveTemp(Case), Index);
	OutSelect = EvsEdChild(Choose, EEvsEvSlot::Cases, Index);
	Rebuild();
	OutMessage = TEXT("場合を足しました（条件を選んでください）");
	return true;
}

bool FEvsEventEditModel::Remove(const FEvsEvRow& Row, FEvsEvPath& OutSelect, FString& OutMessage)
{
	if (!CanEdit(OutMessage))
	{
		return false;
	}
	if (Row.Kind != EEvsEvRow::Command)
	{
		OutMessage = TEXT("消す命令を選んでください");
		return false;
	}
	FEvsEventDef& Def = Docs[Selected].Def;
	const FEvsEvPath Owner = EvsEdParent(Row.Path);
	const FEvsEvStep Step = Row.Path.Last();
	TArray<FEvsEventCommand>* Block = ResolveBlock(Def, Owner, Step.Slot);
	if (!Block || !Block->IsValidIndex(Step.Index))
	{
		return false;
	}
	Block->RemoveAt(Step.Index);
	OutSelect = Block->Num() == 0 ? Owner : EvsEdChild(Owner, Step.Slot, FMath::Min(Step.Index, Block->Num() - 1));
	Rebuild();
	OutMessage = TEXT("命令を消しました");
	return true;
}

bool FEvsEventEditModel::Move(const FEvsEvRow& Row, int32 Delta, FEvsEvPath& OutSelect, FString& OutMessage)
{
	if (!CanEdit(OutMessage))
	{
		return false;
	}
	if (Row.Kind != EEvsEvRow::Command)
	{
		OutMessage = TEXT("動かす命令を選んでください");
		return false;
	}
	FEvsEventDef& Def = Docs[Selected].Def;
	const FEvsEvPath Owner = EvsEdParent(Row.Path);
	const FEvsEvStep Step = Row.Path.Last();
	TArray<FEvsEventCommand>* Block = ResolveBlock(Def, Owner, Step.Slot);
	const int32 To = Step.Index + Delta;
	if (!Block || !Block->IsValidIndex(Step.Index) || !Block->IsValidIndex(To))
	{
		OutMessage = TEXT("これ以上は動かせません（同じ塊の中で動かします）");
		return false;
	}
	Block->Swap(Step.Index, To);
	OutSelect = EvsEdChild(Owner, Step.Slot, To);
	Rebuild();
	OutMessage = TEXT("命令を動かしました");
	return true;
}

bool FEvsEventEditModel::PushIn(const FEvsEvRow& Row, FEvsEvPath& OutSelect, FString& OutMessage)
{
	if (!CanEdit(OutMessage))
	{
		return false;
	}
	FEvsEventDef& Def = Docs[Selected].Def;
	const FEvsEventCommand* At = Row.Kind == EEvsEvRow::Command ? Resolve(Def, Row.Path) : nullptr;
	if (!At || At->bCase)
	{
		OutMessage = TEXT("塊に入れる命令を選んでください（場合そのものは入れられません）");
		return false;
	}
	const FEvsEvPath Owner = EvsEdParent(Row.Path);
	const FEvsEvStep Step = Row.Path.Last();
	TArray<FEvsEventCommand>* Block = ResolveBlock(Def, Owner, Step.Slot);
	const FEvsEventCommand* Above = Block && Block->IsValidIndex(Step.Index - 1) ? &(*Block)[Step.Index - 1] : nullptr;
	const bool bTwoBlocks = Above && (Above->Kind == EEvsEventCommand::If || Above->Kind == EEvsEventCommand::Offer);
	const bool bChoose = Above && Above->Kind == EEvsEventCommand::Choose && (Above->Cases.Num() > 0 || Above->Else.Num() > 0);
	const bool bCinematicLine = Above && Above->Kind == EEvsEventCommand::PlayCinematic && At->Kind == EEvsEventCommand::Say;
	if (!bTwoBlocks && !bChoose && !bCinematicLine)
	{
		OutMessage = TEXT("すぐ上に、塊を持つ命令（もし・場合を選ぶ・依頼。台詞なら映像も）がありません");
		return false;
	}
	FEvsEvPath Target = EvsEdChild(Owner, Step.Slot, Step.Index - 1);
	EEvsEvSlot Slot = Above->Else.Num() > 0 ? EEvsEvSlot::Else : EEvsEvSlot::Then;
	if (bChoose && Above->Else.Num() == 0)
	{
		Target = EvsEdChild(Target, EEvsEvSlot::Cases, Above->Cases.Num() - 1);
	}
	FEvsEventCommand Moved = (*Block)[Step.Index];
	Block->RemoveAt(Step.Index);	// 入れる先は前にあるので、消しても場所はずれない
	TArray<FEvsEventCommand>* Into = ResolveBlock(Def, Target, Slot);
	check(Into);
	OutSelect = EvsEdChild(Target, Slot, Into->Num());
	Into->Add(MoveTemp(Moved));
	Rebuild();
	OutMessage = TEXT("すぐ上の塊に入れました");
	return true;
}

bool FEvsEventEditModel::PullOut(const FEvsEvRow& Row, FEvsEvPath& OutSelect, FString& OutMessage)
{
	if (!CanEdit(OutMessage))
	{
		return false;
	}
	FEvsEventDef& Def = Docs[Selected].Def;
	const FEvsEventCommand* At = Row.Kind == EEvsEvRow::Command ? Resolve(Def, Row.Path) : nullptr;
	if (!At || At->bCase)
	{
		OutMessage = TEXT("塊から出す命令を選んでください（場合そのものは出せません）");
		return false;
	}
	FEvsEvPath Holder = EvsEdParent(Row.Path);	// 塊を持つ命令。場合の中なら、その「場合を選ぶ」
	const FEvsEventCommand* HolderCommand = Resolve(Def, Holder);
	if (HolderCommand && HolderCommand->bCase)
	{
		Holder = EvsEdParent(Holder);
	}
	if (Holder.Num() == 0)
	{
		OutMessage = TEXT("いちばん外の命令なので、これ以上は出せません");
		return false;
	}
	const FEvsEvStep Step = Row.Path.Last();
	FEvsEventCommand Moved = *At;
	ResolveBlock(Def, EvsEdParent(Row.Path), Step.Slot)->RemoveAt(Step.Index);
	const FEvsEvPath Outer = EvsEdParent(Holder);
	const FEvsEvStep HolderStep = Holder.Last();
	ResolveBlock(Def, Outer, HolderStep.Slot)->Insert(MoveTemp(Moved), HolderStep.Index + 1);
	OutSelect = EvsEdChild(Outer, HolderStep.Slot, HolderStep.Index + 1);
	Rebuild();
	OutMessage = TEXT("塊から出しました");
	return true;
}

bool FEvsEventEditModel::Copy(const FEvsEvRow& Row, FString& OutMessage)
{
	const FEvsEventCommand* At = Row.Kind == EEvsEvRow::Command ? FindCommand(Row.Path) : nullptr;
	if (!At)
	{
		OutMessage = TEXT("写す命令を選んでください");
		return false;
	}
	Clipboard = *At;
	OutMessage = TEXT("命令を写しました（中の塊ごと）");
	return true;
}

bool FEvsEventEditModel::Paste(const FEvsEvRow& Row, FEvsEvPath& OutSelect, FString& OutMessage)
{
	if (!Clipboard.IsSet())
	{
		OutMessage = TEXT("写した命令がありません");
		return false;
	}
	if (!CanEdit(OutMessage))
	{
		return false;
	}
	const FEvsEventCommand Pasted = Clipboard.GetValue();
	FEvsEvPath Select;
	if (Pasted.bCase)
	{
		if (!AddCase(Row, Select, OutMessage))
		{
			return false;
		}
	}
	else if (!Insert(Row, Pasted.Kind, Select, OutMessage))
	{
		return false;
	}
	// 足した仮の命令を、写した命令に置き換える。
	if (FEvsEventCommand* Target = Resolve(Docs[Selected].Def, Select))
	{
		*Target = Pasted;
	}
	OutSelect = Select;
	Rebuild();
	OutMessage = TEXT("命令を貼りました（台詞の ID が重なれば、誤りとして出ます）");
	return true;
}

bool FEvsEventEditModel::SetField(const FEvsEvPath& Path, EEvsEvField Field, const FString& Value, FString& OutMessage)
{
	if (!CanEdit(OutMessage))
	{
		return false;
	}
	FEvsEventCommand* C = Resolve(Docs[Selected].Def, Path);
	if (!C)
	{
		OutMessage = TEXT("命令を選んでください");
		return false;
	}
	const FString Trimmed = Field == EEvsEvField::Text ? Value : Value.TrimStartAndEnd();
	const bool bSay = C->Kind == EEvsEventCommand::Say;
	const bool bQuest = C->Kind == EEvsEventCommand::Offer || C->Kind == EEvsEventCommand::Report;
	const bool bFlag = C->Kind == EEvsEventCommand::Flag || C->Kind == EEvsEventCommand::Unflag;
	switch (Field)
	{
	case EEvsEvField::Id:
		if (!bSay) { OutMessage = TEXT("ID は台詞にだけあります"); return false; }
		C->Id = Trimmed.IsEmpty() ? NAME_None : FName(*Trimmed);
		break;
	case EEvsEvField::Who:
		if (!bSay) { OutMessage = TEXT("話す人は台詞にだけあります"); return false; }
		C->Who = Trimmed.IsEmpty() ? NAME_None : FName(*Trimmed);
		break;
	case EEvsEvField::Text:
		if (!bSay && !bQuest && C->Kind != EEvsEventCommand::Camera) { OutMessage = TEXT("本文は台詞・依頼・報告（とカメラの地点）にだけあります"); return false; }
		C->Text = Trimmed.Replace(TEXT("\r\n"), TEXT("\n"));
		break;
	case EEvsEvField::Cond:
		if (C->Kind != EEvsEventCommand::If) { OutMessage = TEXT("条件は「もし」と場合にだけあります"); return false; }
		C->Cond = Trimmed;
		break;
	case EEvsEvField::Name:
		if (bSay || C->Kind == EEvsEventCommand::If || C->Kind == EEvsEventCommand::Choose || C->Kind == EEvsEventCommand::Camera) { OutMessage = TEXT("印・クエスト・移す先・品・お金の額・人物 ID は、それを使う命令にだけあります"); return false; }
		C->Name = Trimmed.IsEmpty() ? NAME_None : FName(*Trimmed);
		break;
	}
	Rebuild();
	OutMessage = TEXT("直しました");
	return true;
}

const FEvsEventCommand* FEvsEventEditModel::FindCinematicOf(const FEvsEvPath& Path) const
{
	const FEvsEventCommand* C = FindCommand(Path);
	if (C && C->Kind != EEvsEventCommand::PlayCinematic)
	{
		C = FindCommand(EvsEdParent(Path));
	}
	return C && C->Kind == EEvsEventCommand::PlayCinematic ? C : nullptr;
}

bool FEvsEventEditModel::GetCinematicToOpen(const FEvsEvRow& Row, FString& OutName, FString& OutMessage) const
{
	const FEvsEventCommand* C = FindCinematicOf(Row.Path);
	if (!C)
	{
		OutMessage = TEXT("映像を流す命令を選んでください");
		return false;
	}
	OutName = C->Name.IsNone() ? FString() : C->Name.ToString();
	return true;
}

TArray<FEvsEvCastRow> FEvsEventEditModel::GetCast(const FEvsEvPath& Path) const
{
	TArray<FEvsEvCastRow> Out;
	const FEvsEventCommand* C = FindCommand(Path);
	if (!C || C->Kind != EEvsEventCommand::PlayCinematic)
	{
		return Out;
	}
	EvsEvent::FCinematicNames InSequence;
	EvsCinematic::ReadNames(C->Name, InSequence);
	for (const FName Role : InSequence.Roles)
	{
		const FEvsEventRole* Written = C->Roles.FindByPredicate([Role](const FEvsEventRole& R) { return R.Role == Role; });
		Out.Add({ Role, Written ? Written->Who : FName(), true });
	}
	for (const FEvsEventRole& R : C->Roles)
	{
		if (!InSequence.Roles.Contains(R.Role))
		{
			Out.Add({ R.Role, R.Who, false });
		}
	}
	return Out;
}

bool FEvsEventEditModel::SetCast(const FEvsEvPath& Path, FName Role, FName Who, FString& OutMessage)
{
	if (!CanEdit(OutMessage))
	{
		return false;
	}
	FEvsEventCommand* C = Resolve(Docs[Selected].Def, Path);
	if (!C || C->Kind != EEvsEventCommand::PlayCinematic)
	{
		OutMessage = TEXT("映像を流す命令を選んでください");
		return false;
	}
	const int32 At = C->Roles.IndexOfByPredicate([Role](const FEvsEventRole& R) { return R.Role == Role; });
	if (Who.IsNone())
	{
		C->Roles.RemoveAll([Role](const FEvsEventRole& R) { return R.Role == Role; });
	}
	else if (At != INDEX_NONE)
	{
		C->Roles[At].Who = Who;
	}
	else
	{
		C->Roles.Add({ Role, Who });
	}
	Rebuild();
	OutMessage = Who.IsNone() ? FString::Printf(TEXT("役「%s」の当てはめをやめました"), *Role.ToString())
		: FString::Printf(TEXT("役「%s」に「%s」を当てはめました"), *Role.ToString(), *TalkerName(Who));
	return true;
}

bool FEvsEventEditModel::SetStart(FName Who, bool bTalk, bool bBump, bool bOnce, FString& OutMessage, bool bUse)
{
	if (!CanEdit(OutMessage))
	{
		return false;
	}
	FEvsEventDef& Def = Docs[Selected].Def;
	Def.Who = Who;
	Def.By.Reset();
	if (bTalk)
	{
		Def.By.Add(TEXT("talk"));
	}
	if (bBump)
	{
		Def.By.Add(TEXT("bump"));
	}
	if (bUse)
	{
		Def.By.Add(TEXT("use"));
	}
	Def.bOnce = bOnce;
	Rebuild();
	OutMessage = TEXT("始まりを直しました");
	return true;
}

bool FEvsEventEditModel::NewEvent(const FString& Id, FName Who, FString& OutMessage)
{
	const FString Clean = Id.TrimStartAndEnd();
	bool bValid = !Clean.IsEmpty();
	for (const TCHAR C : Clean)
	{
		bValid &= FChar::IsDigit(C) || (C >= TEXT('a') && C <= TEXT('z')) || C == TEXT('_');
	}
	if (!bValid)
	{
		OutMessage = TEXT("イベントの ID は、半角の小文字・数字・_ で書いてください（ファイルの名前になります）");
		return false;
	}
	const FString Path = GameDataDir / TEXT("events") / (Clean + TEXT(".event.json"));
	if (FindDoc(FName(*Clean)) != INDEX_NONE || IFileManager::Get().FileExists(*Path))
	{
		OutMessage = FString::Printf(TEXT("イベント %s はもうあります"), *Clean);
		return false;
	}
	FEvsEventDoc& Doc = Docs.AddDefaulted_GetRef();
	Doc.Path = Path;
	Doc.File = FString::Printf(TEXT("GameData/events/%s.event.json"), *Clean);
	Doc.Def.Id = FName(*Clean);
	Doc.Def.File = Doc.File;
	Doc.Def.By.Add(TEXT("talk"));
	Doc.Def.Who = Who;
	FEvsEventCommand Say;
	Say.Id = TEXT("l1");
	Say.Text = TEXT("【仮】");
	Doc.Def.Do.Add(Say);
	Selected = Docs.Num() - 1;
	Rebuild();
	OutMessage = FString::Printf(TEXT("イベント %s を作りました（保存するとファイルができます）"), *Clean);
	return true;
}

int32 FEvsEventEditModel::SaveAll(FString& OutMessage)
{
	int32 Saved = 0;
	int32 Failed = 0;
	int32 Skipped = 0;
	for (FEvsEventDoc& Doc : Docs)
	{
		if (!Doc.IsDirty())
		{
			continue;
		}
		FString OnDisk;
		if (IFileManager::Get().FileExists(*Doc.Path) && FFileHelper::LoadFileToString(OnDisk, *Doc.Path)
			&& !OnDisk.Equals(Doc.SavedText, ESearchCase::CaseSensitive) && !OnDisk.Equals(Doc.Text, ESearchCase::CaseSensitive))
		{
			++Skipped;
			continue;
		}
		if (FFileHelper::SaveStringToFile(Doc.Text, *Doc.Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
		{
			Doc.SavedText = Doc.Text;
			++Saved;
		}
		else
		{
			++Failed;
		}
	}
	const int32 ErrorCount = GetAllErrors().Num();
	OutMessage = FString::Printf(TEXT("%d つ保存しました%s%s%s"), Saved,
		Skipped > 0 ? *FString::Printf(TEXT("（ほかで書き換えられたため、書かなかったもの %d）"), Skipped) : TEXT(""),
		Failed > 0 ? *FString::Printf(TEXT("（書けなかったもの %d）"), Failed) : TEXT(""),
		ErrorCount > 0 ? *FString::Printf(TEXT("。誤りが %d あります（誤りのあるイベントは、ゲームで動きません）"), ErrorCount) : TEXT(""));
	return Saved;
}

FEvsEventDiskChanges FEvsEventEditModel::FindDiskChanges() const
{
	FEvsEventDiskChanges Out;
	TArray<FString> Names;
	IFileManager::Get().FindFiles(Names, *(GameDataDir / TEXT("events") / TEXT("*.event.json")), true, false);
	Names.Sort();
	TSet<FString> Seen;
	for (const FString& Name : Names)
	{
		const FString File = TEXT("GameData/events/") + Name;
		Seen.Add(File);
		const FEvsEventDoc* Doc = Docs.FindByPredicate([&File](const FEvsEventDoc& D) { return D.File == File; });
		FString OnDisk;
		if (!FFileHelper::LoadFileToString(OnDisk, *(GameDataDir / TEXT("events") / Name)))
		{
			continue;	// 書いている途中などで読めない。書き終わると、もう一度知らせが来る
		}
		if (Doc && OnDisk.Equals(Doc->SavedText, ESearchCase::CaseSensitive))
		{
			continue;
		}
		Out.Changed.Add(File);
		if (Doc && Doc->IsDirty() && !OnDisk.Equals(Doc->Text, ESearchCase::CaseSensitive))
		{
			Out.Conflicts.Add(File);
		}
	}
	for (const FEvsEventDoc& Doc : Docs)
	{
		// まだ保存していない新しいイベント（SavedText が空）は、ファイルが無くて当たり前。
		if (!Seen.Contains(Doc.File) && !Doc.SavedText.IsEmpty())
		{
			Out.Changed.Add(Doc.File);
			if (Doc.IsDirty())
			{
				Out.Conflicts.Add(Doc.File);
			}
		}
	}
	return Out;
}

int32 FEvsEventEditModel::ApplyDiskChanges(bool bKeepMine, FString& OutMessage)
{
	const FEvsEventDiskChanges Changes = FindDiskChanges();
	if (Changes.IsEmpty())
	{
		return 0;
	}
	const FString Keep = GetDoc() ? GetDoc()->File : FString();
	for (const FString& File : Changes.Changed)
	{
		const FString Path = GameDataDir / TEXT("events") / FPaths::GetCleanFilename(File);
		const int32 Index = Docs.IndexOfByPredicate([&File](const FEvsEventDoc& D) { return D.File == File; });
		const bool bKeep = bKeepMine && Changes.Conflicts.Contains(File);
		FString OnDisk;
		const bool bExists = IFileManager::Get().FileExists(*Path);
		if (bExists && !FFileHelper::LoadFileToString(OnDisk, *Path))
		{
			continue;
		}
		if (bKeep)
		{
			Docs[Index].SavedText = OnDisk;	// ここの直しは「保存していない直し」のまま残る（消えたファイルなら、保存すると作り直す）
		}
		else if (!bExists)
		{
			if (Index != INDEX_NONE)	// 調べたあとに消えた新しいファイルなら、まだ持っていない
			{
				Docs.RemoveAt(Index);
			}
		}
		else
		{
			FEvsEventDoc& Doc = Index == INDEX_NONE ? Docs.AddDefaulted_GetRef() : Docs[Index];
			Doc.Path = Path;
			Doc.File = File;
			ReadDoc(Doc, OnDisk, OnDisk);
		}
	}
	Docs.Sort([](const FEvsEventDoc& A, const FEvsEventDoc& B) { return A.File < B.File; });
	RecheckAll();
	Selected = Docs.IndexOfByPredicate([&Keep](const FEvsEventDoc& D) { return D.File == Keep; });
	Selected = Selected == INDEX_NONE && Docs.Num() > 0 ? 0 : Selected;
	OutMessage = FString::Printf(TEXT("ほかで書き換えられたイベントを %d 読み直しました%s"), Changes.Changed.Num(),
		Changes.Conflicts.Num() == 0 ? TEXT("") : bKeepMine ? *FString::Printf(TEXT("（うち %d は、この画面の直しを残しました）"), Changes.Conflicts.Num())
			: *FString::Printf(TEXT("（うち %d は、この画面の直しを捨てました）"), Changes.Conflicts.Num()));
	return Changes.Changed.Num();
}

int32 FEvsEventEditModel::RenameCinematic(const FString& OldObjectPath, const FString& NewObjectPath, FString& OutMessage)
{
	int32 Renamed = 0;
	TArray<FString> Failed;
	const FString OldName = FPaths::GetCleanFilename(FPaths::GetBaseFilename(OldObjectPath, false));
	for (FEvsEventDoc& Doc : Docs)
	{
		FEvsEventDef SavedDef;
		TArray<FEvsEventError> Unused;
		FString Saved = Doc.SavedText;
		FString Text = Doc.Text;
		const bool bSavedOk = Saved.IsEmpty() || EvsEvent::Parse(Saved, Doc.File, SavedDef, Unused);
		if (!bSavedOk || !Doc.bSyntaxOk)
		{
			if (Doc.Text.Contains(TEXT("playCinematic")) && Doc.Text.Contains(OldName))
			{
				Failed.Add(Doc.File);
			}
			continue;
		}
		const int32 InSaved = EvsEdRenameCinematic(Saved, SavedDef, OldObjectPath, NewObjectPath);
		const int32 InText = EvsEdRenameCinematic(Text, Doc.Def, OldObjectPath, NewObjectPath);
		if (InSaved + InText == 0)
		{
			continue;
		}
		if (InSaved > 0)
		{
			// ほかで書き換えられた（まだ取り込んでいない）ファイルは、上書きしない。
			FString OnDisk;
			if (!FFileHelper::LoadFileToString(OnDisk, *Doc.Path) || !OnDisk.Equals(Doc.SavedText, ESearchCase::CaseSensitive)
				|| !FFileHelper::SaveStringToFile(Saved, *Doc.Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
			{
				Failed.Add(Doc.File);
				continue;
			}
		}
		ReadDoc(Doc, Saved, Text);
		++Renamed;
	}
	if (Renamed > 0)
	{
		RecheckAll();
	}
	OutMessage = FString::Printf(TEXT("映像の名前の変更（%s → %s）に合わせて、イベントを %d 書き直しました%s"), *OldObjectPath, *NewObjectPath, Renamed,
		Failed.Num() == 0 ? TEXT("") : *FString::Printf(TEXT("。書き直せなかったもの：%s"), *FString::Join(Failed, TEXT("、"))));
	return Renamed;
}

int32 EvsRenameChapterCinematics(const FString& GameDataDir, const FString& OldObjectPath, const FString& NewObjectPath, FString& OutMessage)
{
	OutMessage.Reset();
	const FString Path = GameDataDir / TEXT("chapters.json");
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *Path))
	{
		OutMessage = FString::Printf(TEXT("章のデータ（%s）を読めないので、映像の名前の変更に合わせられません"), *Path);
		return 0;
	}
	// 引用符の中の字を頭から順に見る。字下げを変えないよう、JSON を組み立て直さず、当たった値の字だけを置きかえる。
	FString Out;
	FString Key;	// 直前の引用符の中身。間に「:」と空白だけがあれば、次の引用符がその値
	int32 Copied = 0;
	int32 Count = 0;
	for (int32 At = 0; At < Text.Len(); ++At)
	{
		if (Text[At] != TEXT('"'))
		{
			if (Text[At] != TEXT(':') && !FChar::IsWhitespace(Text[At]))
			{
				Key.Reset();
			}
			continue;
		}
		int32 End = At + 1;
		while (End < Text.Len() && Text[End] != TEXT('"'))
		{
			End += Text[End] == TEXT('\\') ? 2 : 1;
		}
		if (End >= Text.Len())
		{
			break;
		}
		const FString Word = Text.Mid(At + 1, End - At - 1);
		if ((Key.Equals(TEXT("openingCinematic"), ESearchCase::CaseSensitive) || Key.Equals(TEXT("cinematic"), ESearchCase::CaseSensitive))
			&& EvsEvent::CinematicObjectPath(Word).Equals(OldObjectPath, ESearchCase::IgnoreCase))
		{
			Out += Text.Mid(Copied, At + 1 - Copied) + EvsEdNewCinematicName(Word, NewObjectPath);
			Copied = End;
			++Count;
		}
		Key = Word;
		At = End;
	}
	if (Count == 0)
	{
		return 0;
	}
	Out += Text.Mid(Copied);
	if (!FFileHelper::SaveStringToFile(Out, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		OutMessage = FString::Printf(TEXT("章のデータ（%s）に書けないので、映像の名前が古いままです：%s"), *Path, *OldObjectPath);
		return 0;
	}
	OutMessage = FString::Printf(TEXT("映像の名前の変更（%s → %s）に合わせて、章のデータ（chapters.json）を %d か所書き直しました"), *OldObjectPath, *NewObjectPath, Count);
	return Count;
}

TArray<FString> FEvsEventEditModel::GetTrialConditions() const
{
	TArray<FString> Out;
	if (const FEvsEventDoc* Doc = GetDoc())
	{
		EvsEdVisit(Doc->Def.Do, [&Out](const FEvsEventCommand& C)
		{
			if (C.Kind == EEvsEventCommand::If && !C.Cond.IsEmpty())
			{
				Out.AddUnique(C.Cond);
			}
		});
	}
	return Out;
}

void FEvsEventEditModel::SetTrial(const FString& Cond, bool bOn)
{
	if (bOn)
	{
		TrialOn.Add(Cond);
	}
	else
	{
		TrialOn.Remove(Cond);
	}
}

TMap<FString, bool> FEvsEventEditModel::TrialValues() const
{
	TMap<FString, bool> Values;
	for (const FString& Cond : GetTrialConditions())
	{
		Values.Add(Cond, IsTrialOn(Cond));
	}
	return Values;
}

bool FEvsEventEditModel::FindNextShown(const FEvsEvPath& Path, FEvsEvPath& OutNext) const
{
	const FEvsEventDoc* Doc = GetDoc();
	const FEvsEventCommand* From = Path.Num() > 0 ? FindCommand(Path) : nullptr;
	if (!Doc || !Doc->bSyntaxOk || (Path.Num() > 0 && !From))
	{
		return false;
	}
	using EStop = EvsEvent::FRunner::EStop;
	// ゲームと同じ進め方（FRunner）で、窓に出る命令を順に集める。台本が状態を変えたら、そのあとの分かれ道にも効く。
	auto Collect = [this, Doc](const FEvsEventCommand* Start)
	{
		TMap<FString, bool> Values = TrialValues();
		EvsEvent::FContext Context;
		Context.TrialCondition = [&Values](const FString& Cond, bool& bOut)
		{
			bOut = Values.FindRef(Cond);
			return true;
		};
		Context.SetFlag = [&Values](FName Flag) { Values.Add(Flag.ToString(), true); };
		Context.ClearFlag = [&Values](FName Flag) { Values.Add(Flag.ToString(), false); };
		Context.AddItem = [&Values](FName Item, int32) { Values.Add(TEXT("item:") + Item.ToString(), true); };
		Context.RemoveItem = [&Values](FName Item, int32) { Values.Add(TEXT("item:") + Item.ToString(), false); };
		Context.Offer = [](FName, FString&) { return true; };
		Context.Report = [&Values](FName Quest, FString&)
		{
			Values.Add(TEXT("can_report:") + Quest.ToString(), false);
			Values.Add(TEXT("quest.") + Quest.ToString(), true);
			return true;
		};
		Context.PlayCinematic = [](const FEvsEventCommand& C) { return C.Then.Num() > 0; };	// 途中の台詞があるものだけ止める
		TArray<TPair<int32, int32>> Shown;
		EvsEvent::FRunner Runner;
		FName Who;
		FString Text;
		EStop Stop = EStop::Finished;
		if (!Start)
		{
			Stop = Runner.Start(Doc->Def, Context, Who, Text);
		}
		else if (!Runner.StartFrom(Doc->Def, Start->Line, Start->Column, Context, Stop, Who, Text))
		{
			return Shown;
		}
		while (Stop != EStop::Finished && Shown.Num() < 10000)
		{
			if (const FEvsEventCommand* C = Runner.GetShown(); C && C->Kind != EEvsEventCommand::PlayCinematic)
			{
				Shown.Emplace(C->Line, C->Column);
			}
			else if (C)
			{
				for (const FEvsEventCommand& Inner : C->Then)	// 映像の途中の台詞は、書いた順に並べる【仮】
				{
					Shown.Emplace(Inner.Line, Inner.Column);
				}
			}
			Stop = Stop == EStop::WaitOffer ? Runner.Decide(true, Context, Who, Text)
				: Stop == EStop::WaitCinematic ? Runner.FinishCinematic(Context, Who, Text) : Runner.Continue(Context, Who, Text);
		}
		return Shown;
	};
	TArray<TPair<int32, int32>> Shown = Collect(nullptr);
	int32 Next = 0;
	if (From)
	{
		const TPair<int32, int32> Here(From->Line, From->Column);
		const int32 At = Shown.IndexOfByKey(Here);
		if (At != INDEX_NONE)
		{
			Next = At + 1;
		}
		else
		{
			Shown = Collect(From);
			Next = Shown.IndexOfByKey(Here) + 1;	// 選んだ命令が窓に出なければ、最初に出るもの
		}
	}
	return Shown.IsValidIndex(Next) && EvsEdFindPath(Doc->Def.Do, FEvsEvPath(), EEvsEvSlot::Do, Shown[Next].Key, Shown[Next].Value, OutNext);
}

bool FEvsEventEditModel::MakeTrial(const FEvsEvPath& From, FEvsEventTrial& Out, FString& OutMessage) const
{
	const FEvsEventDoc* Doc = GetDoc();
	if (!Doc)
	{
		OutMessage = TEXT("イベントを選んでください");
		return false;
	}
	if (!Doc->bSyntaxOk || Doc->Errors.Num() > 0)
	{
		OutMessage = FString::Printf(TEXT("誤りがあるので流せません：%s"), Doc->Errors.Num() > 0 ? *Doc->Errors[0].ToString() : *Doc->File);
		return false;
	}
	Out = FEvsEventTrial();
	Out.Event = Doc->Def;
	Out.Conditions = TrialValues();
	if (From.Num() > 0)
	{
		const FEvsEventCommand* C = FindCommand(From);
		if (!C)
		{
			OutMessage = TEXT("流し始める命令を選んでください");
			return false;
		}
		Out.FromLine = C->Line;
		Out.FromColumn = C->Column;
	}
	return true;
}

TArray<FName> FEvsEventEditModel::GetTalkers() const
{
	TArray<FName> Ids;
	for (const FEvsTalkerDef& Talker : Master.Scenario.Talkers)
	{
		Ids.Add(Talker.Id);
	}
	return Ids;
}

TArray<FName> FEvsEventEditModel::GetQuestsOf(FName Giver) const
{
	TArray<FName> Ids;
	for (const FEvsQuestDef& Quest : Master.Quests)
	{
		if (Quest.Giver == Giver)
		{
			Ids.Add(Quest.Id);
		}
	}
	return Ids;
}

TArray<FString> FEvsEventEditModel::GetConditions() const
{
	TArray<FString> Out;
	const FEvsEventDoc* Doc = GetDoc();
	for (const FName Quest : Doc ? GetQuestsOf(Doc->Def.Who) : TArray<FName>())
	{
		Out.Add(TEXT("can_report:") + Quest.ToString());
		Out.Add(TEXT("can_offer:") + Quest.ToString());
	}
	for (const FEvsQuestDef& Quest : Master.Quests)
	{
		Out.Add(TEXT("quest.") + Quest.Id.ToString());
	}
	TArray<FString> Story;
	for (const FEvsEventDoc& Other : Docs)
	{
		TArray<FName> Flags;
		EvsEvent::CollectFlags(Other.Def, Flags);
		for (const FName Flag : Flags)
		{
			Story.AddUnique(Flag.ToString());
		}
	}
	Story.Sort();
	Out.Append(Story);
	for (const FEvsEventDoc& Other : Docs)
	{
		if (Other.Def.bOnce)
		{
			Out.Add(EvsEvent::OnceFlag(Other.Def.Id).ToString());
		}
	}
	return Out;
}

bool FEvsEventEditModel::GetPreview(const FEvsEvPath& Path, FString& OutSpeaker, FString& OutText) const
{
	const FEvsEventDoc* Doc = GetDoc();
	const FEvsEventCommand* C = FindCommand(Path);
	if (!Doc || !C)
	{
		return false;
	}
	OutSpeaker = TalkerName(C->Kind == EEvsEventCommand::Say && !C->Who.IsNone() ? C->Who : Doc->Def.Who);
	switch (C->Kind)
	{
	case EEvsEventCommand::Say:
		OutText = C->Text;
		return true;
	case EEvsEventCommand::Offer:
	{
		const FEvsQuestDef* Quest = Master.FindQuest(C->Name);
		// ゲームと同じ決まった文（AEvsGameMode の依頼）。
		OutText = !C->Text.IsEmpty() ? C->Text : Quest ? FString::Printf(TEXT("【依頼】%s：%s"), *Quest->Title, *Quest->Description) : FString(TEXT("（無いクエスト）"));
		return true;
	}
	case EEvsEventCommand::Report:
	{
		const FEvsQuestDef* Quest = Master.FindQuest(C->Name);
		const FString Reward = Quest ? FString::Printf(TEXT("%d G"), Quest->RewardGold) : FString(TEXT("報酬"));
		OutText = FString::Printf(TEXT("%s（%s）"), C->Text.IsEmpty() ? TEXT("【仮】ありがとう。お礼です。") : *C->Text, *Reward);
		return true;
	}
	default:
		return false;
	}
}
