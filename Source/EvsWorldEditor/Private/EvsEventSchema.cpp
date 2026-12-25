#include "EvsEventSchema.h"
#include "EvsGameSubsystems.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
	FString EvsEsQuote(const FString& Value)
	{
		return TEXT("\"") + Value.Replace(TEXT("\\"), TEXT("\\\\")).Replace(TEXT("\""), TEXT("\\\"")) + TEXT("\"");
	}

	// 名前の一覧。1 行に 1 つ書く（足したときの差分が読みやすい）。空の enum は書けないので、文字列なら何でもよいことにする。
	FString EvsEsEnum(const TArray<FString>& Names, const FString& Indent)
	{
		if (Names.Num() == 0)
		{
			return TEXT("{ \"type\": \"string\" }");
		}
		TArray<FString> Quoted;
		for (const FString& Name : Names)
		{
			Quoted.Add(Indent + TEXT("  ") + EvsEsQuote(Name));
		}
		return TEXT("{ \"enum\": [\n") + FString::Join(Quoted, TEXT(",\n")) + TEXT("\n") + Indent + TEXT("] }");
	}

	// 命令の項目 1 つの決まり。知らない項目（命令の種類が増えたとき）は、名前だけを確かめる。
	FString EvsEsField(const FString& Field)
	{
		static const TMap<FString, FString> Rules = {
			{ TEXT("say"), TEXT("{ \"type\": \"string\", \"minLength\": 1 }") },
			{ TEXT("who"), TEXT("{ \"$ref\": \"#/definitions/speaker\" }") },
			{ TEXT("text"), TEXT("{ \"type\": \"string\" }") },
			{ TEXT("count"), TEXT("{ \"type\": \"integer\", \"minimum\": 1, \"maximum\": 9999 }") },
			{ TEXT("if"), TEXT("{ \"$ref\": \"#/definitions/condition\" }") },
			{ TEXT("then"), TEXT("{ \"$ref\": \"#/definitions/block\" }") },
			{ TEXT("else"), TEXT("{ \"$ref\": \"#/definitions/block\" }") },
			{ TEXT("accepted"), TEXT("{ \"$ref\": \"#/definitions/block\" }") },
			{ TEXT("declined"), TEXT("{ \"$ref\": \"#/definitions/block\" }") },
			{ TEXT("choose"), TEXT("{ \"type\": \"array\", \"items\": { \"$ref\": \"#/definitions/case\" } }") },
			{ TEXT("flag"), TEXT("{ \"$ref\": \"#/definitions/flag\" }") },
			{ TEXT("unflag"), TEXT("{ \"$ref\": \"#/definitions/flag\" }") },
			{ TEXT("offer"), TEXT("{ \"$ref\": \"#/definitions/quest\" }") },
			{ TEXT("report"), TEXT("{ \"$ref\": \"#/definitions/quest\" }") },
			{ TEXT("warp"), TEXT("{ \"$ref\": \"#/definitions/talker\" }") },
			{ TEXT("additem"), TEXT("{ \"$ref\": \"#/definitions/item\" }") },
			{ TEXT("removeitem"), TEXT("{ \"$ref\": \"#/definitions/item\" }") },
			{ TEXT("addgold"), TEXT("{ \"type\": \"string\", \"pattern\": \"^[1-9][0-9]{0,5}$\" }") },
			{ TEXT("join"), TEXT("{ \"$ref\": \"#/definitions/person\" }") },
			{ TEXT("away"), TEXT("{ \"$ref\": \"#/definitions/person\" }") },
			{ TEXT("return"), TEXT("{ \"$ref\": \"#/definitions/person\" }") },
			{ TEXT("camera"), TEXT("{ \"type\": \"string\" }") },
			{ TEXT("playCinematic"), TEXT("{ \"type\": \"string\", \"minLength\": 1 }") },
			{ TEXT("cast"), TEXT("{ \"type\": \"array\", \"items\": { \"type\": \"object\", \"required\": [\"role\", \"who\"], \"additionalProperties\": false, \"properties\": { \"role\": { \"type\": \"string\", \"minLength\": 1 }, \"who\": { \"$ref\": \"#/definitions/speaker\" } } } }") },
			{ TEXT("lines"), TEXT("{ \"type\": \"array\", \"items\": { \"allOf\": [{ \"$ref\": \"#/definitions/command\" }, { \"required\": [\"say\"] }] } }") },
		};
		const FString* Rule = Rules.Find(Field);
		return Rule ? *Rule : FString(TEXT("{}"));
	}
}

FString EvsEventSchema::Make(const FEvsMasterData& Data)
{
	TArray<FString> Talkers, Quests, Items, People, Flags;
	for (const FEvsTalkerDef& Talker : Data.Scenario.Talkers)
	{
		Talkers.Add(Talker.Id.ToString());
	}
	for (const FEvsQuestDef& Quest : Data.Quests)
	{
		Quests.Add(Quest.Id.ToString());
	}
	for (const FEvsItemDef& Item : Data.Items)
	{
		Items.Add(Item.Id.ToString());
	}
	for (const FEvsPersonDef& Person : Data.People)
	{
		People.Add(FString::FromInt(Person.PersonId));
	}
	for (const FEvsEventDef& Event : Data.Events)
	{
		TArray<FName> Names;
		EvsEvent::CollectFlags(Event, Names);
		for (const FName Name : Names)
		{
			Flags.AddUnique(Name.ToString());
		}
	}
	Flags.Sort();
	TArray<FString> Commands;
	for (const TPair<FString, TArray<FString>>& Kind : EvsEvent::CommandFields())
	{
		TArray<FString> Fields;
		for (const FString& Field : Kind.Value)
		{
			Fields.Add(EvsEsQuote(Field) + TEXT(": ") + EvsEsField(Field));
		}
		Commands.Add(FString::Printf(TEXT("        { \"required\": [%s], \"additionalProperties\": false, \"properties\": { %s } }"), *EvsEsQuote(Kind.Key), *FString::Join(Fields, TEXT(", "))));
	}
	const TCHAR* Lines[] = {
		TEXT("{"),
		TEXT("  \"$schema\": \"http://json-schema.org/draft-07/schema#\","),
		TEXT("  \"title\": \"イベントと会話（GameData/events の *.event.json）\","),
		TEXT("  \"$comment\": \"手で直さない。エディターと Tools/event_check.bat が作り直す（EvsEventSchema）\","),
		TEXT("  \"type\": \"object\","),
		TEXT("  \"required\": [\"id\", \"start\", \"do\"],"),
		TEXT("  \"additionalProperties\": false,"),
		TEXT("  \"properties\": {"),
		TEXT("    \"id\": { \"type\": \"string\", \"pattern\": \"^[a-z0-9_]+$\" },"),
		TEXT("    \"start\": {"),
		TEXT("      \"type\": \"object\","),
		TEXT("      \"required\": [\"by\", \"who\"],"),
		TEXT("      \"additionalProperties\": false,"),
		TEXT("      \"properties\": {"),
		TEXT("        \"by\": { \"type\": \"array\", \"minItems\": 1, \"items\": { \"enum\": [\"talk\", \"bump\", \"use\"] } },"),
		TEXT("        \"who\": { \"$ref\": \"#/definitions/talker\" },"),
		TEXT("        \"once\": { \"type\": \"boolean\" }"),
		TEXT("      }"),
		TEXT("    },"),
		TEXT("    \"do\": { \"$ref\": \"#/definitions/block\" }"),
		TEXT("  },"),
		TEXT("  \"definitions\": {"),
		TEXT("    \"block\": { \"type\": \"array\", \"items\": { \"$ref\": \"#/definitions/command\" } },"),
		TEXT("    \"case\": {"),
		TEXT("      \"type\": \"object\","),
		TEXT("      \"anyOf\": ["),
		TEXT("        { \"required\": [\"when\", \"do\"], \"additionalProperties\": false, \"properties\": { \"when\": { \"$ref\": \"#/definitions/condition\" }, \"do\": { \"$ref\": \"#/definitions/block\" } } },"),
		TEXT("        { \"required\": [\"else\"], \"additionalProperties\": false, \"properties\": { \"else\": { \"$ref\": \"#/definitions/block\" } } }"),
		TEXT("      ]"),
		TEXT("    },"),
		TEXT("    \"command\": {"),
		TEXT("      \"type\": \"object\","),
		TEXT("      \"anyOf\": ["),
	};
	FString Out;
	for (const TCHAR* Line : Lines)
	{
		Out += Line;
		Out += TEXT("\n");
	}
	Out += FString::Join(Commands, TEXT(",\n")) + TEXT("\n      ]\n    },\n");
	Out += TEXT("    \"speaker\": { \"anyOf\": [{ \"const\": ") + EvsEsQuote(EvsEvent::HeroSpeaker.ToString()) + TEXT(" }, { \"$ref\": \"#/definitions/talker\" }] },\n");
	// 条件は、頭の語の種類が増えることがあるので、形だけを見て、使える名前は候補として出す。無い名前は読み込みの検査が誤りにする。
	Out += TEXT("    \"condition\": { \"anyOf\": [{ \"$ref\": \"#/definitions/flag\" }, { \"type\": \"string\", \"pattern\": \"^[a-z_]+[.:].+\" }] },\n");
	Out += TEXT("    \"flag\": { \"anyOf\": [") + EvsEsEnum(Flags, TEXT("    ")) + TEXT(", { \"type\": \"string\", \"pattern\": \"^story\\\\..+\" }] },\n");
	Out += TEXT("    \"talker\": ") + EvsEsEnum(Talkers, TEXT("    ")) + TEXT(",\n");
	Out += TEXT("    \"quest\": ") + EvsEsEnum(Quests, TEXT("    ")) + TEXT(",\n");
	Out += TEXT("    \"item\": ") + EvsEsEnum(Items, TEXT("    ")) + TEXT(",\n");
	Out += TEXT("    \"person\": ") + EvsEsEnum(People, TEXT("    ")) + TEXT("\n  }\n}\n");
	return Out;
}

FString EvsEventSchema::FilePath(const FString& GameDataDir)
{
	return GameDataDir / TEXT("events") / TEXT("event.schema.json");
}

bool EvsEventSchema::Write(const FEvsMasterData& Data, const FString& GameDataDir)
{
	if (Data.EventErrors.Num() > 0 || Data.Events.Num() == 0)
	{
		return false;
	}
	const FString Path = FilePath(GameDataDir);
	const FString Text = Make(Data);
	FString Old;
	if (FPaths::FileExists(Path) && FFileHelper::LoadFileToString(Old, *Path) && Old.Replace(TEXT("\r\n"), TEXT("\n")).Equals(Text, ESearchCase::CaseSensitive))
	{
		return false;
	}
	return FFileHelper::SaveStringToFile(Text, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}
