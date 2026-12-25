#include "EvsEvents.h"
#include "EvsSpecialTerrain.h"
#include "EvsChapters.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Algo/BinarySearch.h"

// 注意：まとめ読み込み（unity build）で名前がぶつからないよう、補助の名前には EvsEv の頭を付ける。
namespace
{
	// JSON の文の中の「項目の名前」を、出てくる順に位置と一緒に並べる（文字列の中身は飛ばす）。
	// UE の JSON 読み取りは位置を返さないので、項目を出てくる順にたどり、同じ名前の次の出現を当てて行と列を求める。
	struct FEvsEvKeys
	{
		TArray<TPair<FString, int32>> Keys;	// 名前と、文の先頭からの位置
		TArray<int32> LineStarts;
		int32 Next = 0;

		void Scan(const FString& Text)
		{
			LineStarts.Add(0);
			for (int32 I = 0; I < Text.Len(); ++I)
			{
				const TCHAR C = Text[I];
				if (C == TEXT('\n'))
				{
					LineStarts.Add(I + 1);
				}
				if (C != TEXT('"'))
				{
					continue;
				}
				const int32 Begin = I;
				FString Name;
				for (++I; I < Text.Len() && Text[I] != TEXT('"'); ++I)
				{
					if (Text[I] == TEXT('\\') && I + 1 < Text.Len())
					{
						++I;
					}
					else if (Text[I] == TEXT('\n'))
					{
						LineStarts.Add(I + 1);
					}
					Name.AppendChar(Text[I]);
				}
				int32 J = I + 1;
				while (J < Text.Len() && FChar::IsWhitespace(Text[J]) && Text[J] != TEXT('\n'))
				{
					++J;
				}
				if (J < Text.Len() && Text[J] == TEXT(':'))
				{
					Keys.Add({ Name, Begin });
				}
			}
		}

		// 次に出てくる、その名前の項目の位置。見つからなければ -1。
		int32 Take(const FString& Name)
		{
			for (int32 I = Next; I < Keys.Num(); ++I)
			{
				if (Keys[I].Key == Name)
				{
					Next = I + 1;
					return Keys[I].Value;
				}
			}
			return -1;
		}

		void ToLineColumn(int32 Offset, int32& OutLine, int32& OutColumn) const
		{
			OutLine = 1;
			OutColumn = 1;
			if (Offset < 0)
			{
				return;
			}
			int32 Line = Algo::UpperBound(LineStarts, Offset) - 1;
			Line = FMath::Max(0, Line);
			OutLine = Line + 1;
			OutColumn = Offset - LineStarts[Line] + 1;
		}
	};

	struct FEvsEvParser
	{
		FString File;
		FEvsEvKeys Keys;
		TArray<FEvsEventError>* Errors = nullptr;

		void Error(int32 Offset, const FString& Message)
		{
			FEvsEventError E;
			E.File = File;
			Keys.ToLineColumn(Offset, E.Line, E.Column);
			E.Message = Message;
			Errors->Add(E);
		}

		bool ReadString(const TSharedPtr<FJsonValue>& Value, int32 Offset, const TCHAR* Field, FString& Out)
		{
			if (!Value.IsValid() || Value->Type != EJson::String)
			{
				Error(Offset, FString::Printf(TEXT("「%s」は文字列にしてください"), Field));
				return false;
			}
			Out = Value->AsString();
			return true;
		}

		bool ReadBlock(const TSharedPtr<FJsonValue>& Value, int32 Offset, const TCHAR* Field, TArray<FEvsEventCommand>& Out)
		{
			if (!Value.IsValid() || Value->Type != EJson::Array)
			{
				Error(Offset, FString::Printf(TEXT("「%s」は命令の並び（[ ... ]）にしてください"), Field));
				return false;
			}
			bool bOk = true;
			for (const TSharedPtr<FJsonValue>& Item : Value->AsArray())
			{
				FEvsEventCommand Command;
				if (ReadCommand(Item, Offset, Command))
				{
					Out.Add(MoveTemp(Command));
				}
				else
				{
					bOk = false;
				}
			}
			return bOk;
		}

		// choose の場合の並び：{ "when": 条件, "do": [ ... ] } を上から、最後に { "else": [ ... ] } を 1 つまで。
		void ReadCases(const TSharedPtr<FJsonValue>& Value, int32 Offset, FEvsEventCommand& Out)
		{
			if (!Value.IsValid() || Value->Type != EJson::Array)
			{
				Error(Offset, TEXT("「choose」は場合の並び（[ { \"when\": 条件, \"do\": [ ... ] }, ..., { \"else\": [ ... ] } ]）にしてください"));
				return;
			}
			bool bElseSeen = false;
			for (const TSharedPtr<FJsonValue>& Item : Value->AsArray())
			{
				if (!Item.IsValid() || Item->Type != EJson::Object)
				{
					Error(Offset, TEXT("choose の場合は { ... } にしてください"));
					continue;
				}
				FEvsEventCommand Case;
				Case.Kind = EEvsEventCommand::If;
				Case.bCase = true;
				int32 First = -1;
				int32 WhenAt = -1;
				bool bWhen = false, bDo = false, bElse = false;
				for (const TPair<FString, TSharedPtr<FJsonValue>>& Field : Item->AsObject()->Values)
				{
					const int32 At = Keys.Take(Field.Key);
					First = First < 0 ? At : First;
					if (Field.Key == TEXT("when"))
					{
						bWhen = true;
						WhenAt = At;
						ReadString(Field.Value, At, TEXT("when"), Case.Cond);
					}
					else if (Field.Key == TEXT("do"))
					{
						bDo = true;
						ReadBlock(Field.Value, At, TEXT("do"), Case.Then);
					}
					else if (Field.Key == TEXT("else"))
					{
						bElse = true;
						ReadBlock(Field.Value, At, TEXT("else"), Out.Else);
					}
					else
					{
						Error(At, FString::Printf(TEXT("choose の場合に「%s」は書けません（書けるのは when と do、または else だけ）"), *Field.Key));
					}
				}
				const int32 At = First < 0 ? Offset : First;
				if (bElseSeen)
				{
					Error(At, TEXT("choose の else は、最後に 1 つだけ書けます"));
				}
				if (bElse)
				{
					if (bWhen || bDo)
					{
						Error(At, TEXT("else の場合に when・do は書けません"));
					}
					bElseSeen = true;
					continue;
				}
				if (!bWhen || !bDo)
				{
					Error(At, TEXT("choose の場合には when（条件）と do（行う塊）が要ります"));
					continue;
				}
				Keys.ToLineColumn(WhenAt, Case.Line, Case.Column);
				Out.Cases.Add(MoveTemp(Case));
			}
		}

		bool ReadCommand(const TSharedPtr<FJsonValue>& Value, int32 ParentOffset, FEvsEventCommand& Out)
		{
			if (!Value.IsValid() || Value->Type != EJson::Object)
			{
				Error(ParentOffset, TEXT("命令は { ... } にしてください"));
				return false;
			}
			static const TMap<FString, EEvsEventCommand> KindKeys = {
				{ TEXT("say"), EEvsEventCommand::Say }, { TEXT("if"), EEvsEventCommand::If }, { TEXT("flag"), EEvsEventCommand::Flag },
				{ TEXT("unflag"), EEvsEventCommand::Unflag }, { TEXT("offer"), EEvsEventCommand::Offer }, { TEXT("report"), EEvsEventCommand::Report },
				{ TEXT("choose"), EEvsEventCommand::Choose }, { TEXT("warp"), EEvsEventCommand::Warp },
				{ TEXT("camera"), EEvsEventCommand::Camera }, { TEXT("additem"), EEvsEventCommand::AddItem },
				{ TEXT("removeitem"), EEvsEventCommand::RemoveItem }, { TEXT("join"), EEvsEventCommand::Join },
				{ TEXT("away"), EEvsEventCommand::Away }, { TEXT("return"), EEvsEventCommand::Return },
			};
			// 種類ごとに書ける項目。
			static const TMap<EEvsEventCommand, TArray<FString>> Allowed = {
				{ EEvsEventCommand::Say, { TEXT("say"), TEXT("who"), TEXT("text") } },
				{ EEvsEventCommand::If, { TEXT("if"), TEXT("then"), TEXT("else") } },
				{ EEvsEventCommand::Flag, { TEXT("flag") } },
				{ EEvsEventCommand::Unflag, { TEXT("unflag") } },
				{ EEvsEventCommand::Offer, { TEXT("offer"), TEXT("text"), TEXT("accepted"), TEXT("declined") } },
				{ EEvsEventCommand::Report, { TEXT("report"), TEXT("text") } },
				{ EEvsEventCommand::Choose, { TEXT("choose") } },
				{ EEvsEventCommand::Warp, { TEXT("warp") } },
				{ EEvsEventCommand::Camera, { TEXT("camera") } },
				{ EEvsEventCommand::AddItem, { TEXT("additem") } },
				{ EEvsEventCommand::RemoveItem, { TEXT("removeitem") } },
				{ EEvsEventCommand::Join, { TEXT("join") } },
				{ EEvsEventCommand::Away, { TEXT("away") } },
				{ EEvsEventCommand::Return, { TEXT("return") } },
			};
			const TSharedPtr<FJsonObject> Object = Value->AsObject();
			// 項目の位置を、出てくる順に当てる（入れ子の命令の位置もずれないよう、全部の項目を順にたどる）。
			TMap<FString, int32> Offsets;
			int32 First = ParentOffset;
			int32 KindCount = 0;
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Field : Object->Values)
			{
				const int32 At = Keys.Take(Field.Key);
				Offsets.Add(Field.Key, At);
				if (First == ParentOffset && At >= 0)
				{
					First = At;
				}
				if (const EEvsEventCommand* Kind = KindKeys.Find(Field.Key))
				{
					Out.Kind = *Kind;
					++KindCount;
				}
				// 入れ子の塊は、ここで読む（中の項目の位置を順に当てるため）。
				if (Field.Key == TEXT("then") || Field.Key == TEXT("accepted"))
				{
					ReadBlock(Field.Value, At, *Field.Key, Out.Then);
				}
				else if (Field.Key == TEXT("else") || Field.Key == TEXT("declined"))
				{
					ReadBlock(Field.Value, At, *Field.Key, Out.Else);
				}
				else if (Field.Key == TEXT("choose"))
				{
					ReadCases(Field.Value, At, Out);
				}
			}
			if (KindCount != 1)
			{
				Error(First, KindCount == 0 ? TEXT("命令の種類（say・if・choose・flag・unflag・offer・report・warp・camera・additem・removeitem・join・away・return）がありません") : TEXT("1 つの命令に種類が 2 つ以上あります"));
				return false;
			}
			bool bOk = true;
			const TArray<FString>& Fields = Allowed.FindChecked(Out.Kind);
			for (const TPair<FString, int32>& Field : Offsets)
			{
				if (!Fields.Contains(Field.Key))
				{
					Error(Field.Value, FString::Printf(TEXT("この命令に「%s」は書けません（書けるのは %s）"), *Field.Key, *FString::Join(Fields, TEXT("・"))));
					bOk = false;
				}
			}
			FString KindKey;
			for (const TPair<FString, EEvsEventCommand>& Pair : KindKeys)
			{
				KindKey = Pair.Value == Out.Kind ? Pair.Key : KindKey;
			}
			const int32 KindAt = Offsets.FindRef(KindKey);
			Keys.ToLineColumn(KindAt, Out.Line, Out.Column);
			if (Out.Kind == EEvsEventCommand::Choose)
			{
				return bOk;	// 場合の並びは項目を読むときに読んだ
			}
			FString Main;
			bOk &= ReadString(Object->TryGetField(KindKey), KindAt, *KindKey, Main);
			switch (Out.Kind)
			{
			case EEvsEventCommand::Say: Out.Id = FName(*Main); break;
			case EEvsEventCommand::If: Out.Cond = Main; break;
			case EEvsEventCommand::Camera: Out.Text = Main; break;
			default: Out.Name = FName(*Main); break;
			}
			if (const TSharedPtr<FJsonValue> Who = Object->TryGetField(TEXT("who")))
			{
				FString Name;
				bOk &= ReadString(Who, Offsets.FindRef(TEXT("who")), TEXT("who"), Name);
				Out.Who = FName(*Name);
			}
			if (const TSharedPtr<FJsonValue> Text = Object->TryGetField(TEXT("text")))
			{
				bOk &= ReadString(Text, Offsets.FindRef(TEXT("text")), TEXT("text"), Out.Text);
			}
			return bOk;
		}
	};

	bool EvsEvHas(const TArray<FEvsEventCommand>& Block, TFunctionRef<bool(const FEvsEventCommand&)> Pred)
	{
		for (const FEvsEventCommand& Command : Block)
		{
			if (Pred(Command) || EvsEvHas(Command.Cases, Pred) || EvsEvHas(Command.Then, Pred) || EvsEvHas(Command.Else, Pred))
			{
				return true;
			}
		}
		return false;
	}

	void EvsEvForEach(const TArray<FEvsEventCommand>& Block, TFunctionRef<void(const FEvsEventCommand&)> Visit)
	{
		for (const FEvsEventCommand& Command : Block)
		{
			Visit(Command);
			EvsEvForEach(Command.Cases, Visit);
			EvsEvForEach(Command.Then, Visit);
			EvsEvForEach(Command.Else, Visit);
		}
	}

	const TCHAR* EvsEvCanReport = TEXT("can_report:");
	const TCHAR* EvsEvCanOffer = TEXT("can_offer:");
	const TCHAR* EvsEvRoom = TEXT("room:");
	const TCHAR* EvsEvItem = TEXT("item:");
}

FString FEvsEventError::ToString() const
{
	return FString::Printf(TEXT("%s(%d,%d): error: %s"), *File, Line, Column, *Message);
}

bool EvsEvent::Parse(const FString& Text, const FString& File, FEvsEventDef& Out, TArray<FEvsEventError>& OutErrors)
{
	const int32 Before = OutErrors.Num();
	FEvsEvParser Parser;
	Parser.File = File;
	Parser.Errors = &OutErrors;
	Out = FEvsEventDef();
	Out.File = File;
	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		FEvsEventError E;
		E.File = File;
		E.Line = FMath::Max<int32>(1, Reader->GetLineNumber());
		E.Column = FMath::Max<int32>(1, Reader->GetCharacterNumber());
		E.Message = FString::Printf(TEXT("JSON として読めません（%s）"), *Reader->GetErrorMessage());
		OutErrors.Add(E);
		return false;
	}
	Parser.Keys.Scan(Text);
	bool bHasDo = false;
	bool bHasStart = false;
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Field : Root->Values)
	{
		const int32 At = Parser.Keys.Take(Field.Key);
		if (Field.Key == TEXT("id"))
		{
			FString Id;
			if (Parser.ReadString(Field.Value, At, TEXT("id"), Id))
			{
				Out.Id = FName(*Id);
				const FString Expected = FPaths::GetCleanFilename(File).Replace(TEXT(".event.json"), TEXT(""));
				if (Id != Expected)
				{
					Parser.Error(At, FString::Printf(TEXT("id「%s」をファイルの名前「%s」と同じにしてください"), *Id, *Expected));
				}
			}
		}
		else if (Field.Key == TEXT("start"))
		{
			bHasStart = true;
			int32 Unused = 0;
			Parser.Keys.ToLineColumn(At, Out.StartLine, Unused);
			if (!Field.Value.IsValid() || Field.Value->Type != EJson::Object)
			{
				Parser.Error(At, TEXT("「start」は { \"by\": [...], \"who\": \"...\" } の形にしてください"));
				continue;
			}
			for (const TPair<FString, TSharedPtr<FJsonValue>>& StartField : Field.Value->AsObject()->Values)
			{
				const int32 StartAt = Parser.Keys.Take(StartField.Key);
				if (StartField.Key == TEXT("who"))
				{
					FString Who;
					if (Parser.ReadString(StartField.Value, StartAt, TEXT("who"), Who))
					{
						Out.Who = FName(*Who);
					}
				}
				else if (StartField.Key == TEXT("once"))
				{
					if (!StartField.Value.IsValid() || StartField.Value->Type != EJson::Boolean)
					{
						Parser.Error(StartAt, TEXT("「once」は true か false にしてください"));
					}
					else
					{
						Out.bOnce = StartField.Value->AsBool();
					}
				}
				else if (StartField.Key == TEXT("by"))
				{
					if (!StartField.Value.IsValid() || StartField.Value->Type != EJson::Array)
					{
						Parser.Error(StartAt, TEXT("「by」はきっかけの並び（例 [\"talk\", \"bump\"]）にしてください"));
						continue;
					}
					for (const TSharedPtr<FJsonValue>& By : StartField.Value->AsArray())
					{
						const FString Name = By.IsValid() && By->Type == EJson::String ? By->AsString() : FString();
						if (Name == TEXT("talk") || Name == TEXT("bump"))
						{
							Out.By.AddUnique(FName(*Name));
						}
						else
						{
							Parser.Error(StartAt, FString::Printf(TEXT("きっかけ「%s」は使えません（使えるのは talk・bump）"), *Name));
						}
					}
				}
				else
				{
					Parser.Error(StartAt, FString::Printf(TEXT("「start」に「%s」は書けません（書けるのは by・who・once）"), *StartField.Key));
				}
			}
		}
		else if (Field.Key == TEXT("do"))
		{
			bHasDo = true;
			Parser.ReadBlock(Field.Value, At, TEXT("do"), Out.Do);
		}
		else
		{
			Parser.Error(At, FString::Printf(TEXT("「%s」は書けません（書けるのは id・start・do）"), *Field.Key));
		}
	}
	if (Out.Id.IsNone())
	{
		Parser.Error(-1, TEXT("「id」がありません"));
	}
	if (!bHasStart)
	{
		Parser.Error(-1, TEXT("「start」（きっかけと相手）がありません"));
	}
	if (!bHasDo)
	{
		Parser.Error(-1, TEXT("「do」（命令の並び）がありません"));
	}
	return OutErrors.Num() == Before;
}

bool EvsEvent::Validate(const TArray<FEvsEventDef>& Events, const FKnown& Known, TArray<FEvsEventError>& OutErrors)
{
	const int32 Before = OutErrors.Num();
	auto Error = [&OutErrors](const FEvsEventDef& Event, int32 Line, int32 Column, const FString& Message)
	{
		FEvsEventError E;
		E.File = Event.File;
		E.Line = Line;
		E.Column = Column;
		E.Message = Message;
		OutErrors.Add(E);
	};
	// どこかのイベントで立てる物語の印（立たない印を条件に使っていないかを見る）。
	TSet<FName> StoryFlags = Known.StoryFlags;
	for (const FEvsEventDef& Event : Events)
	{
		EvsEvForEach(Event.Do, [&StoryFlags](const FEvsEventCommand& C) { if (C.Kind == EEvsEventCommand::Flag) { StoryFlags.Add(C.Name); } });
	}
	TSet<FName> Ids;
	TSet<FString> Triggers;	// 相手 + きっかけ
	for (const FEvsEventDef& Event : Events)
	{
		bool bTwice = false;
		Ids.Add(Event.Id, &bTwice);
		if (bTwice)
		{
			Error(Event, 1, 1, FString::Printf(TEXT("イベントの ID「%s」がほかのファイルと重なっています"), *Event.Id.ToString()));
		}
		if (Event.Who.IsNone() || !Known.Talkers.Contains(Event.Who))
		{
			Error(Event, Event.StartLine, 1, FString::Printf(TEXT("相手「%s」という話せる人はいません"), *Event.Who.ToString()));
		}
		if (Event.By.Num() == 0)
		{
			Error(Event, Event.StartLine, 1, TEXT("きっかけ（by）が 1 つもありません"));
		}
		for (const FName By : Event.By)
		{
			bool bSame = false;
			Triggers.Add(Event.Who.ToString() + TEXT("/") + By.ToString(), &bSame);
			if (bSame)
			{
				Error(Event, Event.StartLine, 1, FString::Printf(TEXT("「%s」に %s で始まるイベントが二つあります"), *Event.Who.ToString(), *By.ToString()));
			}
		}
		if (Event.Do.Num() == 0)
		{
			Error(Event, Event.StartLine, 1, TEXT("命令が 1 つもありません"));
		}
		if (!EvsEvHas(Event.Do, [](const FEvsEventCommand& C) { return C.Kind == EEvsEventCommand::Say || C.Kind == EEvsEventCommand::Offer || C.Kind == EEvsEventCommand::Report; }))
		{
			Error(Event, Event.StartLine, 1, TEXT("窓に出す台詞（say・offer・report）が 1 つもありません"));
		}
		TSet<FName> LineIds;
		auto CheckQuest = [&](const FEvsEventCommand& C, FName Quest, const TCHAR* What)
		{
			const FName* Giver = Known.QuestGivers.Find(Quest);
			if (!Giver)
			{
				Error(Event, C.Line, C.Column, FString::Printf(TEXT("%sのクエスト「%s」はありません"), What, *Quest.ToString()));
			}
			else if (*Giver != Event.Who)
			{
				Error(Event, C.Line, C.Column, FString::Printf(TEXT("%sのクエスト「%s」の依頼人は「%s」で、このイベントの相手「%s」と違います"), What, *Quest.ToString(), *Giver->ToString(), *Event.Who.ToString()));
			}
		};
		EvsEvForEach(Event.Do, [&](const FEvsEventCommand& C)
		{
			switch (C.Kind)
			{
			case EEvsEventCommand::Say:
			{
				bool bSameLine = false;
				LineIds.Add(C.Id, &bSameLine);
				if (C.Id.IsNone())
				{
					Error(Event, C.Line, C.Column, TEXT("台詞の ID が空です"));
				}
				else if (bSameLine)
				{
					Error(Event, C.Line, C.Column, FString::Printf(TEXT("台詞の ID「%s」がこのイベントの中で重なっています"), *C.Id.ToString()));
				}
				if (C.Text.TrimStartAndEnd().IsEmpty())
				{
					Error(Event, C.Line, C.Column, FString::Printf(TEXT("台詞「%s」の本文（text）が空です"), *C.Id.ToString()));
				}
				if (!C.Who.IsNone() && C.Who != EvsEvent::HeroSpeaker && !Known.Talkers.Contains(C.Who))
				{
					Error(Event, C.Line, C.Column, FString::Printf(TEXT("話す人「%s」はいません"), *C.Who.ToString()));
				}
				break;
			}
			case EEvsEventCommand::If:
			{
				if (!C.bCase && C.Then.Num() == 0 && C.Else.Num() == 0)
				{
					Error(Event, C.Line, C.Column, TEXT("if に塊（then・else）がありません"));
				}
				if (C.Cond.StartsWith(EvsEvCanReport) || C.Cond.StartsWith(EvsEvCanOffer))
				{
					const FString Quest = C.Cond.RightChop(C.Cond.Find(TEXT(":")) + 1);
					// 話すクエストの相手も、目標を果たしたか（can_report）を条件にできる。依頼できるか（can_offer）は依頼人だけ。
					const FName* TalkTarget = C.Cond.StartsWith(EvsEvCanReport) ? Known.QuestTargets.Find(FName(*Quest)) : nullptr;
					if (!TalkTarget || *TalkTarget != Event.Who)
					{
						CheckQuest(C, FName(*Quest), TEXT("条件"));
					}
				}
				else if (C.Cond.StartsWith(EvsEvRoom) || C.Cond.StartsWith(EvsEvItem))
				{
					if (!Known.Items.Contains(FName(*C.Cond.RightChop(C.Cond.Find(TEXT(":")) + 1))))
					{
						Error(Event, C.Line, C.Column, FString::Printf(TEXT("条件「%s」の品がありません"), *C.Cond));
					}
				}
				else if (C.Cond.StartsWith(TEXT("quest.")))
				{
					if (!Known.QuestGivers.Contains(FName(*C.Cond.RightChop(6))))
					{
						Error(Event, C.Line, C.Column, FString::Printf(TEXT("条件「%s」のクエストはありません（立たない印）"), *C.Cond));
					}
				}
				else if (C.Cond.StartsWith(TEXT("story.")))
				{
					if (!StoryFlags.Contains(FName(*C.Cond)))
					{
						Error(Event, C.Line, C.Column, FString::Printf(TEXT("条件の印「%s」を立てるイベントがありません（立たない印）"), *C.Cond));
					}
				}
				else if (C.Cond.StartsWith(EvsChapter::ConditionPrefix))
				{
					FName Chapter;
					int32 Number = 0;
					const int32* Steps = EvsChapter::ParseCondition(C.Cond, Chapter, Number) ? Known.Chapters.Find(Chapter) : nullptr;
					if (!Steps || Number > *Steps + 1)
					{
						Error(Event, C.Line, C.Column, FString::Printf(TEXT("条件「%s」の章か手順の番号がありません（chapter:<章>.<1〜手順の数+1>）"), *C.Cond));
					}
				}
				else if (C.Cond.StartsWith(TEXT("terrain.")))
				{
					// 地形がゲームの中で立てる印（説明書の地形。いまは流砂に運ばれた印だけ）。
					if (FName(*C.Cond) != EvsSpecialTerrain::QuicksandCarriedFlag())
					{
						Error(Event, C.Line, C.Column, FString::Printf(TEXT("条件の印「%s」を立てる地形がありません（使えるのは %s）"), *C.Cond, *EvsSpecialTerrain::QuicksandCarriedFlag().ToString()));
					}
				}
				else if (!C.Cond.StartsWith(TEXT("event.")))
				{
					Error(Event, C.Line, C.Column, FString::Printf(TEXT("条件「%s」が分かりません（使えるのは quest.<クエスト>・story.<印>・event.<イベント>・terrain.quicksand・can_report:<クエスト>・can_offer:<クエスト>・chapter:<章>.<手順の番号>・room:<品>・item:<品>）"), *C.Cond));
				}
				break;
			}
			case EEvsEventCommand::Flag:
			case EEvsEventCommand::Unflag:
				if (!C.Name.ToString().StartsWith(TEXT("story.")) || C.Name.ToString().Len() <= 6)
				{
					Error(Event, C.Line, C.Column, FString::Printf(TEXT("印「%s」は「story.」で始めてください（クエストの印はクエストが立てる）"), *C.Name.ToString()));
				}
				break;
			case EEvsEventCommand::Offer:
				CheckQuest(C, C.Name, TEXT("依頼"));
				break;
			case EEvsEventCommand::Report:
				CheckQuest(C, C.Name, TEXT("報告"));
				break;
			case EEvsEventCommand::Choose:
				if (C.Cases.Num() == 0)
				{
					Error(Event, C.Line, C.Column, TEXT("choose に when の場合がありません（else だけなら choose は要りません）"));
				}
				break;
			case EEvsEventCommand::Warp:
				if (!Known.Talkers.Contains(C.Name))
				{
					Error(Event, C.Line, C.Column, FString::Printf(TEXT("移す先の話せる人「%s」がいません"), *C.Name.ToString()));
				}
				break;
			case EEvsEventCommand::AddItem:
			case EEvsEventCommand::RemoveItem:
				if (!Known.Items.Contains(C.Name))
				{
					Error(Event, C.Line, C.Column, FString::Printf(TEXT("%s品「%s」がありません"), C.Kind == EEvsEventCommand::AddItem ? TEXT("渡す") : TEXT("取り上げる"), *C.Name.ToString()));
				}
				break;
			case EEvsEventCommand::Join:
			case EEvsEventCommand::Away:
			case EEvsEventCommand::Return:
				if (const int32 PersonId = FCString::Atoi(*C.Name.ToString()); FString::FromInt(PersonId) != C.Name.ToString() || !Known.People.Contains(PersonId))
				{
					Error(Event, C.Line, C.Column, FString::Printf(TEXT("仲間の人物 ID「%s」がありません（people.json の personId の数字。主人公は書けません）"), *C.Name.ToString()));
				}
				break;
			case EEvsEventCommand::Camera:
			{
				bool bHero = false;
				FVector2D LocalM;
				if (!EvsChapter::ParseCamera(C.Text, bHero, LocalM))
				{
					Error(Event, C.Line, C.Column, FString::Printf(TEXT("カメラ「%s」の形が違います（\"x,y\"：相手の町の中心からのずれ m か、\"hero\"）"), *C.Text));
				}
				else if (!bHero && !Known.TownTalkers.Contains(Event.Who))
				{
					Error(Event, C.Line, C.Column, FString::Printf(TEXT("カメラの地点は相手の町の中心からのずれですが、相手「%s」に町（town）がありません"), *Event.Who.ToString()));
				}
				break;
			}
			}
			if ((C.Kind == EEvsEventCommand::Offer || C.Kind == EEvsEventCommand::Report) && C.Text.Len() > 0 && C.Text.TrimStartAndEnd().IsEmpty())
			{
				Error(Event, C.Line, C.Column, TEXT("本文（text）が空白だけです（省くと決まった文になります）"));
			}
		});
	}
	return OutErrors.Num() == Before;
}

void EvsEvent::LoadDirectory(const FString& GameDataDir, const FKnown& Known, TArray<FEvsEventDef>& OutEvents, TArray<FEvsEventError>& OutErrors)
{
	OutEvents.Reset();
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *(GameDataDir / TEXT("events") / TEXT("*.event.json")), true, false);
	Files.Sort();
	TArray<FEvsEventDef> Parsed;
	TSet<FString> Broken;
	for (const FString& Name : Files)
	{
		const FString Label = TEXT("GameData/events/") + Name;
		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *(GameDataDir / TEXT("events") / Name)))
		{
			FEvsEventError E;
			E.File = Label;
			E.Message = TEXT("ファイルを読めません");
			OutErrors.Add(E);
			continue;
		}
		FEvsEventDef Event;
		if (!Parse(Text, Label, Event, OutErrors))
		{
			Broken.Add(Label);
		}
		Parsed.Add(MoveTemp(Event));
	}
	const int32 Before = OutErrors.Num();
	Validate(Parsed, Known, OutErrors);
	for (int32 I = Before; I < OutErrors.Num(); ++I)
	{
		Broken.Add(OutErrors[I].File);
	}
	for (FEvsEventDef& Event : Parsed)
	{
		if (!Broken.Contains(Event.File))
		{
			OutEvents.Add(MoveTemp(Event));
		}
	}
}

const FEvsEventDef* EvsEvent::FindFor(const TArray<FEvsEventDef>& Events, FName Who, FName By)
{
	return Events.FindByPredicate([Who, By](const FEvsEventDef& Event) { return Event.Who == Who && Event.By.Contains(By); });
}

void EvsEvent::CollectFlags(const FEvsEventDef& Event, TArray<FName>& OutFlags)
{
	EvsEvForEach(Event.Do, [&OutFlags](const FEvsEventCommand& C) { if (C.Kind == EEvsEventCommand::Flag) { OutFlags.AddUnique(C.Name); } });
}

namespace
{
	// JSON の文字列（前後の " を含む）。文字はそのまま書き、" と \ と制御文字だけを逃がす。
	FString EvsEvQuote(const FString& Value)
	{
		FString Out = TEXT("\"");
		for (const TCHAR C : Value)
		{
			switch (C)
			{
			case TEXT('"'): Out += TEXT("\\\""); break;
			case TEXT('\\'): Out += TEXT("\\\\"); break;
			case TEXT('\n'): Out += TEXT("\\n"); break;
			case TEXT('\r'): Out += TEXT("\\r"); break;
			case TEXT('\t'): Out += TEXT("\\t"); break;
			default:
				if (C < 0x20)
				{
					Out += FString::Printf(TEXT("\\u%04x"), static_cast<int32>(C));
				}
				else
				{
					Out.AppendChar(C);
				}
				break;
			}
		}
		Out += TEXT("\"");
		return Out;
	}

	FString EvsEvKindKey(EEvsEventCommand Kind)
	{
		switch (Kind)
		{
		case EEvsEventCommand::Say: return TEXT("say");
		case EEvsEventCommand::If: return TEXT("if");
		case EEvsEventCommand::Flag: return TEXT("flag");
		case EEvsEventCommand::Unflag: return TEXT("unflag");
		case EEvsEventCommand::Offer: return TEXT("offer");
		case EEvsEventCommand::Report: return TEXT("report");
		case EEvsEventCommand::Choose: return TEXT("choose");
		case EEvsEventCommand::Warp: return TEXT("warp");
		case EEvsEventCommand::Camera: return TEXT("camera");
		case EEvsEventCommand::AddItem: return TEXT("additem");
		case EEvsEventCommand::RemoveItem: return TEXT("removeitem");
		case EEvsEventCommand::Join: return TEXT("join");
		case EEvsEventCommand::Away: return TEXT("away");
		case EEvsEventCommand::Return: return TEXT("return");
		}
		return TEXT("say");
	}

	FString EvsEvCommandJson(const FEvsEventCommand& C, int32 Indent);

	FString EvsEvBlockJson(const TArray<FEvsEventCommand>& Block, int32 Indent)
	{
		if (Block.Num() == 0)
		{
			return TEXT("[]");
		}
		const FString Pad = FString::ChrN(Indent, TEXT(' '));
		TArray<FString> Items;
		for (const FEvsEventCommand& C : Block)
		{
			Items.Add(Pad + TEXT("  ") + EvsEvCommandJson(C, Indent + 2));
		}
		return TEXT("[\n") + FString::Join(Items, TEXT(",\n")) + TEXT("\n") + Pad + TEXT("]");
	}

	FString EvsEvCommandJson(const FEvsEventCommand& C, int32 Indent)
	{
		const FString Pad = FString::ChrN(Indent, TEXT(' '));
		if (C.Kind == EEvsEventCommand::Choose)
		{
			TArray<FString> Items;
			for (const FEvsEventCommand& Case : C.Cases)
			{
				Items.Add(FString::Printf(TEXT("%s    { \"when\": %s, \"do\": %s }"), *Pad, *EvsEvQuote(Case.Cond), *EvsEvBlockJson(Case.Then, Indent + 4)));
			}
			if (C.Else.Num() > 0)
			{
				Items.Add(FString::Printf(TEXT("%s    { \"else\": %s }"), *Pad, *EvsEvBlockJson(C.Else, Indent + 4)));
			}
			return FString::Printf(TEXT("{\n%s  \"choose\": [\n%s\n%s  ]\n%s}"), *Pad, *FString::Join(Items, TEXT(",\n")), *Pad, *Pad);
		}
		// 項目（並びは種類・話す人・本文）と塊。
		TArray<TPair<FString, FString>> Scalars;
		TArray<TPair<FString, const TArray<FEvsEventCommand>*>> Blocks;
		auto NameText = [](FName Name) { return Name.IsNone() ? FString() : Name.ToString(); };
		const FString Main = C.Kind == EEvsEventCommand::Say ? NameText(C.Id) : C.Kind == EEvsEventCommand::If ? C.Cond : C.Kind == EEvsEventCommand::Camera ? C.Text : NameText(C.Name);
		Scalars.Add({ EvsEvKindKey(C.Kind), EvsEvQuote(Main) });
		if (C.Kind == EEvsEventCommand::Say && !C.Who.IsNone())
		{
			Scalars.Add({ TEXT("who"), EvsEvQuote(C.Who.ToString()) });
		}
		if ((C.Kind == EEvsEventCommand::Say || C.Kind == EEvsEventCommand::Offer || C.Kind == EEvsEventCommand::Report) && (C.Kind == EEvsEventCommand::Say || !C.Text.IsEmpty()))
		{
			Scalars.Add({ TEXT("text"), EvsEvQuote(C.Text) });
		}
		if (C.Kind == EEvsEventCommand::If)
		{
			Blocks.Add({ TEXT("then"), &C.Then });
			if (C.Else.Num() > 0)
			{
				Blocks.Add({ TEXT("else"), &C.Else });
			}
		}
		else if (C.Kind == EEvsEventCommand::Offer)
		{
			if (C.Then.Num() > 0)
			{
				Blocks.Add({ TEXT("accepted"), &C.Then });
			}
			if (C.Else.Num() > 0)
			{
				Blocks.Add({ TEXT("declined"), &C.Else });
			}
		}
		if (Blocks.Num() == 0)
		{
			TArray<FString> Parts;
			for (const TPair<FString, FString>& S : Scalars)
			{
				Parts.Add(FString::Printf(TEXT("\"%s\": %s"), *S.Key, *S.Value));
			}
			return TEXT("{ ") + FString::Join(Parts, TEXT(", ")) + TEXT(" }");
		}
		TArray<FString> Lines;
		for (const TPair<FString, FString>& S : Scalars)
		{
			Lines.Add(FString::Printf(TEXT("%s  \"%s\": %s"), *Pad, *S.Key, *S.Value));
		}
		for (const TPair<FString, const TArray<FEvsEventCommand>*>& B : Blocks)
		{
			Lines.Add(FString::Printf(TEXT("%s  \"%s\": %s"), *Pad, *B.Key, *EvsEvBlockJson(*B.Value, Indent + 2)));
		}
		return TEXT("{\n") + FString::Join(Lines, TEXT(",\n")) + TEXT("\n") + Pad + TEXT("}");
	}
}

FString EvsEvent::ToJson(const FEvsEventDef& Event)
{
	TArray<FString> By;
	for (const FName Trigger : Event.By)
	{
		By.Add(EvsEvQuote(Trigger.ToString()));
	}
	TArray<FString> Start;
	Start.Add(FString::Printf(TEXT("    \"by\": [%s]"), *FString::Join(By, TEXT(", "))));
	Start.Add(FString::Printf(TEXT("    \"who\": %s"), *EvsEvQuote(Event.Who.IsNone() ? FString() : Event.Who.ToString())));
	if (Event.bOnce)
	{
		Start.Add(TEXT("    \"once\": true"));
	}
	return FString::Printf(TEXT("{\n  \"id\": %s,\n  \"start\": {\n%s\n  },\n  \"do\": %s\n}\n"),
		*EvsEvQuote(Event.Id.ToString()), *FString::Join(Start, TEXT(",\n")), *EvsEvBlockJson(Event.Do, 2));
}

const FEvsEventCommand* EvsEvent::FindIf(const FEvsEventDef& Event, const FString& Cond)
{
	const FEvsEventCommand* Found = nullptr;
	EvsEvForEach(Event.Do, [&Found, &Cond](const FEvsEventCommand& C) { if (!Found && C.Kind == EEvsEventCommand::If && C.Cond == Cond) { Found = &C; } });
	return Found;
}

const FEvsEventCommand* EvsEvent::FindChoose(const FEvsEventDef& Event, const FString& Cond)
{
	const FEvsEventCommand* Found = nullptr;
	EvsEvForEach(Event.Do, [&Found, &Cond](const FEvsEventCommand& C)
	{
		if (!Found && C.Kind == EEvsEventCommand::Choose && C.Cases.ContainsByPredicate([&Cond](const FEvsEventCommand& Case) { return Case.Cond == Cond; }))
		{
			Found = &C;
		}
	});
	return Found;
}

TArray<FString> EvsEvent::SayTexts(const TArray<FEvsEventCommand>& Block)
{
	TArray<FString> Texts;
	for (const FEvsEventCommand& C : Block)
	{
		if (C.Kind == EEvsEventCommand::Say)
		{
			Texts.Add(C.Text);
		}
	}
	return Texts;
}

FName EvsEvent::OnceFlag(FName EventId)
{
	return FName(*(TEXT("event.") + EventId.ToString()));
}

// ---------------- FRunner ----------------

bool EvsEvent::FRunner::Test(const FString& Cond, const FContext& Context) const
{
	if (Cond.StartsWith(EvsEvCanReport))
	{
		return Context.CanReport && Context.CanReport(FName(*Cond.RightChop(FCString::Strlen(EvsEvCanReport))));
	}
	if (Cond.StartsWith(EvsEvCanOffer))
	{
		return Context.CanOffer && Context.CanOffer(FName(*Cond.RightChop(FCString::Strlen(EvsEvCanOffer))));
	}
	if (Cond.StartsWith(EvsEvRoom))
	{
		return Context.HasRoom && Context.HasRoom(FName(*Cond.RightChop(FCString::Strlen(EvsEvRoom))));
	}
	if (Cond.StartsWith(EvsEvItem))
	{
		return Context.HasItem && Context.HasItem(FName(*Cond.RightChop(FCString::Strlen(EvsEvItem))));
	}
	FName Chapter;
	int32 Number = 0;
	if (EvsChapter::ParseCondition(Cond, Chapter, Number))
	{
		return Context.AtChapter && Context.AtChapter(Chapter, Number);
	}
	return Context.HasFlag && Context.HasFlag(FName(*Cond));
}

EvsEvent::FRunner::EStop EvsEvent::FRunner::Start(const FEvsEventDef& InEvent, const FContext& Context, FName& OutWho, FString& OutText)
{
	Stop();
	Current = InEvent;
	bRunning = true;
	Stack.Add({ &Current.Do, 0 });
	if (Current.bOnce && Context.SetFlag)
	{
		Context.SetFlag(OnceFlag(Current.Id));
	}
	return Run(Context, OutWho, OutText);
}

EvsEvent::FRunner::EStop EvsEvent::FRunner::Continue(const FContext& Context, FName& OutWho, FString& OutText)
{
	if (!bRunning)
	{
		return EStop::Finished;
	}
	if (PendingOffer)
	{
		return EStop::WaitOffer;	// 依頼の返事を待っている間は進めない
	}
	return Run(Context, OutWho, OutText);
}

EvsEvent::FRunner::EStop EvsEvent::FRunner::Decide(bool bAccepted, const FContext& Context, FName& OutWho, FString& OutText)
{
	if (!bRunning || !PendingOffer)
	{
		return bRunning ? EStop::Line : EStop::Finished;
	}
	const TArray<FEvsEventCommand>& Block = bAccepted ? PendingOffer->Then : PendingOffer->Else;
	PendingOffer = nullptr;
	WaitingOffer = NAME_None;
	if (Block.Num() > 0)
	{
		Stack.Add({ &Block, 0 });
	}
	return Run(Context, OutWho, OutText);
}

void EvsEvent::FRunner::Stop()
{
	Stack.Reset();
	PendingOffer = nullptr;
	WaitingOffer = NAME_None;
	bRunning = false;
	Current = FEvsEventDef();
}

EvsEvent::FRunner::EStop EvsEvent::FRunner::Run(const FContext& Context, FName& OutWho, FString& OutText)
{
	// 命令の数だけ回れば必ず終わる（塊へ入るたびに、同じ命令へは戻らない）。念のため上限を置く。
	for (int32 Guard = 0; Guard < 100000 && Stack.Num() > 0; ++Guard)
	{
		FFrame& Top = Stack.Last();
		if (Top.Index >= Top.Block->Num())
		{
			Stack.Pop();
			continue;
		}
		const FEvsEventCommand& C = (*Top.Block)[Top.Index++];
		switch (C.Kind)
		{
		case EEvsEventCommand::Say:
			OutWho = C.Who.IsNone() ? Current.Who : C.Who;
			OutText = C.Text;
			return EStop::Line;
		case EEvsEventCommand::If:
		{
			const TArray<FEvsEventCommand>& Block = Test(C.Cond, Context) ? C.Then : C.Else;
			if (Block.Num() > 0)
			{
				Stack.Add({ &Block, 0 });
			}
			break;
		}
		case EEvsEventCommand::Choose:
		{
			const TArray<FEvsEventCommand>* Block = &C.Else;
			for (const FEvsEventCommand& Case : C.Cases)
			{
				if (Test(Case.Cond, Context))
				{
					Block = &Case.Then;
					break;
				}
			}
			if (Block->Num() > 0)
			{
				Stack.Add({ Block, 0 });
			}
			break;
		}
		case EEvsEventCommand::Flag:
			if (Context.SetFlag) { Context.SetFlag(C.Name); }
			break;
		case EEvsEventCommand::Unflag:
			if (Context.ClearFlag) { Context.ClearFlag(C.Name); }
			break;
		case EEvsEventCommand::Warp:
			if (Context.Warp) { Context.Warp(C.Name); }
			break;
		case EEvsEventCommand::Camera:
			if (Context.Camera) { Context.Camera(C.Text); }
			break;
		case EEvsEventCommand::AddItem:
			if (Context.AddItem) { Context.AddItem(C.Name); }
			break;
		case EEvsEventCommand::RemoveItem:
			if (Context.RemoveItem) { Context.RemoveItem(C.Name); }
			break;
		case EEvsEventCommand::Join:
			if (Context.Join) { Context.Join(FCString::Atoi(*C.Name.ToString())); }
			break;
		case EEvsEventCommand::Away:
			if (Context.Away) { Context.Away(FCString::Atoi(*C.Name.ToString())); }
			break;
		case EEvsEventCommand::Return:
			if (Context.Return) { Context.Return(FCString::Atoi(*C.Name.ToString())); }
			break;
		case EEvsEventCommand::Report:
		{
			FString Reward;
			const bool bReported = Context.Report && Context.Report(C.Name, Reward);
			OutWho = Current.Who;
			OutText = bReported
				? FString::Printf(TEXT("%s（%s）"), C.Text.IsEmpty() ? TEXT("【仮】ありがとう。お礼です。") : *C.Text, *Reward)
				: FString::Printf(TEXT("【仮】%s"), *Reward);
			return EStop::Line;
		}
		case EEvsEventCommand::Offer:
		{
			FString OfferText;
			if (Context.Offer && Context.Offer(C.Name, OfferText))
			{
				OutWho = Current.Who;
				OutText = C.Text.IsEmpty() ? OfferText : C.Text;
				PendingOffer = &C;
				WaitingOffer = C.Name;
				return EStop::WaitOffer;
			}
			break;	// 依頼の画面を開けなければ（もう受けたなど）飛ばす
		}
		}
	}
	Stop();
	return EStop::Finished;
}
