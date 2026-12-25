// マスターデータ（仕様書 18.05 マスターデータ）の受入の試験。
// 18.05.01.01 表示名が同じ二つのID・18.05.02.01 参照される品の改題・18.05.03.01 欠けた参照の検出 の受入条件案のうち、
// いまの読み込み（FEvsMasterData::LoadFrom）で外から確かめられるものを確かめる。
//   ・いまの GameData は、そのまま読める（理由が 0 件）。
//   ・表示名や並びを変えても、ID の参照は同じ定義へ解決される。品の定義だけを外すと、参照元（どのファイルのどの持ち主か）が理由に出る。
//   ・ID の重なり・空の ID・参照切れ・数値の範囲・壊れた JSON・知らない種類・読めないファイルは、ファイルと項目を示して断る。
//   ・断ったときは、半端なデータを残さない（読み込みは失敗として返り、中身は空）。
// 確かめない（文書で未確定のもの）：エラーと警告の分類、警告を承認済みの例外として記録すること、データの版の番号、
// 知らない項目が増えているファイルの扱い（互換の決まり。18.07 が扱う）。世界側（町・建物・入口）の参照は EvsWorldCheck の試験が扱う。
// GameData は書き換えない。壊したデータは Work/TestTemp/DataAcceptance/ の下の写しに作り、終わりに消す。
// 注意：まとめ読み込みで名前がぶつからないよう、補助の名前には Dta の頭を付ける。
#include "Misc/AutomationTest.h"
#include "HAL/PlatformFileManager.h"
#include "Algo/Reverse.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "EvsGameSubsystems.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags DtaFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	// LoadFrom が読む JSON（GameData 直下）。
	const TCHAR* const DtaLoadedFiles[] = {
		TEXT("hero_level.json"), TEXT("mercenary_ranks.json"), TEXT("items.json"), TEXT("audio.json"), TEXT("spells.json"), TEXT("battle_talk.json"),
		TEXT("unit_types.json"), TEXT("people.json"), TEXT("quests.json"), TEXT("behaviors.json"), TEXT("scenario_minimal.json"), TEXT("chapters.json") };

	FString DtaRoot()
	{
		return FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Work") / TEXT("TestTemp") / TEXT("DataAcceptance"));
	}

	FString DtaDir(const TCHAR* Case)
	{
		return DtaRoot() / Case;
	}

	void DtaCopyAll(const FString& Dest)
	{
		IFileManager& Files = IFileManager::Get();
		Files.DeleteDirectory(*Dest, false, true);
		Files.MakeDirectory(*Dest, true);
		const FString Source = UEvsMasterDataSubsystem::GetGameDataDirectory();
		for (const TCHAR* Name : DtaLoadedFiles)
		{
			Files.Copy(*(Dest / Name), *(Source / Name));
		}
		// ダンジョンの並び（GameData/dungeons/。仮の場面の dungeons が指す）も写す。
		FPlatformFileManager::Get().GetPlatformFile().CopyDirectoryTree(*(Dest / TEXT("dungeons")), *(Source / TEXT("dungeons")), true);
	}

	void DtaCleanUp()
	{
		IFileManager::Get().DeleteDirectory(*DtaRoot(), false, true);
	}

	bool DtaRead(const FString& Path, TSharedPtr<FJsonObject>& Out)
	{
		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *Path))
		{
			return false;
		}
		TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
		return FJsonSerializer::Deserialize(Reader, Out) && Out.IsValid();
	}

	bool DtaWrite(const FString& Path, const TSharedPtr<FJsonObject>& Object)
	{
		FString Text;
		TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Text);
		if (!FJsonSerializer::Serialize(Object.ToSharedRef(), Writer))
		{
			return false;
		}
		return FFileHelper::SaveStringToFile(Text, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	}

	// 配列の ArrayKey の Index 番目の要素（ArrayKey が空なら、ファイルの一番外側の物）。SubKey があれば、その中の SubIndex 番目。
	TSharedPtr<FJsonObject> DtaElement(const TSharedPtr<FJsonObject>& Root, const FString& ArrayKey, int32 Index, const FString& SubKey, int32 SubIndex)
	{
		if (ArrayKey.IsEmpty())
		{
			return Root;
		}
		const TArray<TSharedPtr<FJsonValue>>* Array = nullptr;
		if (!Root->TryGetArrayField(ArrayKey, Array) || !Array->IsValidIndex(Index))
		{
			return nullptr;
		}
		TSharedPtr<FJsonObject> Element = (*Array)[Index]->AsObject();
		if (Element.IsValid() && !SubKey.IsEmpty())
		{
			const TArray<TSharedPtr<FJsonValue>>* Sub = nullptr;
			if (!Element->TryGetArrayField(SubKey, Sub) || !Sub->IsValidIndex(SubIndex))
			{
				return nullptr;
			}
			Element = (*Sub)[SubIndex]->AsObject();
		}
		return Element;
	}

	FString DtaFieldText(const TSharedPtr<FJsonObject>& Object, const FString& Field)
	{
		FString Text;
		if (Object->TryGetStringField(Field, Text))
		{
			return Text;
		}
		double Number = 0.0;
		if (Object->TryGetNumberField(Field, Number))
		{
			return FString::FromInt(static_cast<int32>(Number));
		}
		return FString();
	}

	TSharedPtr<FJsonValue> DtaStr(const FString& Text)
	{
		return MakeShared<FJsonValueString>(Text);
	}

	TSharedPtr<FJsonValue> DtaNum(double Number)
	{
		return MakeShared<FJsonValueNumber>(Number);
	}

	TSharedPtr<FJsonValue> DtaStrList(const TArray<FString>& Texts)
	{
		TArray<TSharedPtr<FJsonValue>> Values;
		for (const FString& Text : Texts)
		{
			Values.Add(DtaStr(Text));
		}
		return MakeShared<FJsonValueArray>(Values);
	}

	TSharedPtr<FJsonValue> DtaNumList(const TArray<double>& Numbers)
	{
		TArray<TSharedPtr<FJsonValue>> Values;
		for (const double Number : Numbers)
		{
			Values.Add(DtaNum(Number));
		}
		return MakeShared<FJsonValueArray>(Values);
	}

	enum class EDtaOp : uint8
	{
		Set,		// 要素の項目を書き換える
		Duplicate,	// 配列の先頭の要素をもう 1 つ足す（ID の重なり）
	};

	// 壊し方 1 つ。Expect は、1 つの理由の文の中にすべて入っているべき断片（ファイル名・ID・項目名など）。
	struct FDtaCase
	{
		FString Label;
		FString File;
		FString ArrayKey;
		int32 Index = 0;
		FString SubKey;
		int32 SubIndex = 0;
		EDtaOp Op = EDtaOp::Set;
		FString Field;
		TSharedPtr<FJsonValue> Value;
		FString OwnerField;	// Duplicate：重なった要素の ID を読む項目。その値も理由に出るはず
		TArray<FString> Expect;
	};

	FDtaCase DtaSet(const TCHAR* File, const TCHAR* ArrayKey, int32 Index, const TCHAR* Field, const TSharedPtr<FJsonValue>& Value, const TArray<FString>& Expect, const TCHAR* SubKey = TEXT(""), int32 SubIndex = 0)
	{
		FDtaCase Case;
		Case.File = File;
		Case.ArrayKey = ArrayKey;
		Case.Index = Index;
		Case.SubKey = SubKey;
		Case.SubIndex = SubIndex;
		Case.Op = EDtaOp::Set;
		Case.Field = Field;
		Case.Value = Value;
		Case.Expect = Expect;
		Case.Label = FString::Printf(TEXT("%s の %s[%d].%s"), File, ArrayKey, Index, Field);
		return Case;
	}

	FDtaCase DtaDup(const TCHAR* File, const TCHAR* ArrayKey, const TCHAR* OwnerField)
	{
		FDtaCase Case;
		Case.File = File;
		Case.ArrayKey = ArrayKey;
		Case.Op = EDtaOp::Duplicate;
		Case.OwnerField = OwnerField;
		Case.Expect = { FString(File) };
		Case.Label = FString::Printf(TEXT("%s の %s を重ねる"), File, ArrayKey);
		return Case;
	}

	// 写しに壊し方を 1 つ加える。重なりの場合は、重ねた要素の ID を OutOwner へ返す。
	bool DtaApply(const FDtaCase& Case, const FString& Dir, FString& OutOwner)
	{
		TSharedPtr<FJsonObject> Root;
		if (!DtaRead(Dir / Case.File, Root))
		{
			return false;
		}
		if (Case.Op == EDtaOp::Duplicate)
		{
			const TArray<TSharedPtr<FJsonValue>>* Array = nullptr;
			if (!Root->TryGetArrayField(Case.ArrayKey, Array) || Array->Num() == 0)
			{
				return false;
			}
			TArray<TSharedPtr<FJsonValue>> Copy = *Array;
			OutOwner = DtaFieldText(Copy[0]->AsObject(), Case.OwnerField);
			// 配列自身の要素をそのまま Add すると、広げるときに元の場所が消える（エンジンの確かめで止まる）。先に写す。
			const TSharedPtr<FJsonValue> First = Copy[0];
			Copy.Add(First);
			Root->SetArrayField(Case.ArrayKey, Copy);
		}
		else
		{
			TSharedPtr<FJsonObject> Target = DtaElement(Root, Case.ArrayKey, Case.Index, Case.SubKey, Case.SubIndex);
			if (!Target.IsValid())
			{
				return false;
			}
			Target->SetField(Case.Field, Case.Value);
		}
		return DtaWrite(Dir / Case.File, Root);
	}

	bool DtaAnyErrorHasAll(const TArray<FString>& Errors, const TArray<FString>& Fragments)
	{
		return Errors.ContainsByPredicate([&Fragments](const FString& Error)
			{
				for (const FString& Fragment : Fragments)
				{
					if (!Error.Contains(Fragment))
					{
						return false;
					}
				}
				return true;
			});
	}

	bool DtaNothingKept(const FEvsMasterData& Data)
	{
		return Data.Items.Num() == 0 && Data.UnitTypes.Num() == 0 && Data.People.Num() == 0 && Data.Quests.Num() == 0
			&& Data.Behaviors.Num() == 0 && Data.Spells.Num() == 0 && Data.Scenario.Chests.Num() == 0 && Data.Scenario.Services.Num() == 0;
	}

	// 断った結果を確かめる：失敗として返る・理由が返る・理由の 1 文に Expect がすべて入る・半端なデータを残さない。
	void DtaCheckRejected(FAutomationTestBase& Test, const FString& Label, const FEvsMasterData& Data, bool bLoaded, const TArray<FString>& Errors, const TArray<FString>& Expect)
	{
		Test.TestFalse(FString::Printf(TEXT("(%s) 断る（読み込みは失敗として返る）"), *Label), bLoaded);
		Test.TestTrue(FString::Printf(TEXT("(%s) 理由が返る"), *Label), Errors.Num() > 0);
		const bool bFound = DtaAnyErrorHasAll(Errors, Expect);
		Test.TestTrue(FString::Printf(TEXT("(%s) 理由の 1 文に次がすべて出る：%s"), *Label, *FString::Join(Expect, TEXT(" / "))), bFound);
		if (!bFound)
		{
			for (const FString& Error : Errors)
			{
				Test.AddInfo(FString::Printf(TEXT("  (%s) 実際の理由：%s"), *Label, *Error));
			}
		}
		Test.TestTrue(FString::Printf(TEXT("(%s) 半端なデータを残さない"), *Label), DtaNothingKept(Data));
	}

	// 壊し方を 1 つずつ、新しい写しに加えて読ませる。
	void DtaRunCases(FAutomationTestBase& Test, const TCHAR* DirName, TArray<FDtaCase>& Cases)
	{
		const FString Dir = DtaDir(DirName);
		DtaCopyAll(Dir);
		{
			FEvsMasterData Baseline;
			TArray<FString> BaselineErrors;
			Test.TestTrue(TEXT("壊す前の写しはそのまま読める（以下の「断る」が、元から壊れていたせいではない）"), Baseline.LoadFrom(Dir, BaselineErrors) && BaselineErrors.Num() == 0);
		}
		for (FDtaCase& Case : Cases)
		{
			DtaCopyAll(Dir);
			FString Owner;
			if (!Test.TestTrue(FString::Printf(TEXT("(%s) 壊す編集を写しへ加えられる"), *Case.Label), DtaApply(Case, Dir, Owner)))
			{
				continue;
			}
			TArray<FString> Expect = Case.Expect;
			if (!Owner.IsEmpty())
			{
				Expect.Add(Owner);
			}
			FEvsMasterData Data;
			TArray<FString> Errors;
			const bool bLoaded = Data.LoadFrom(Dir, Errors);
			DtaCheckRejected(Test, Case.Label, Data, bLoaded, Errors, Expect);
		}
		DtaCleanUp();
	}

	// 読み込みの中の JSON 変換が、壊れた中身・知らない種類で出す警告は、想定どおりなので失敗に数えない（回数は決めない）。
	void DtaExpectConverterWarnings(FAutomationTestBase& Test)
	{
		Test.AddExpectedMessage(TEXT("Unable to"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0, false);
		Test.AddExpectedMessage(TEXT("Unable to"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 0, false);
	}

	void DtaReverseArray(const TSharedPtr<FJsonObject>& Root, const TCHAR* Key)
	{
		const TArray<TSharedPtr<FJsonValue>>* Array = nullptr;
		if (Root->TryGetArrayField(Key, Array))
		{
			TArray<TSharedPtr<FJsonValue>> Copy = *Array;
			Algo::Reverse(Copy);
			Root->SetArrayField(Key, Copy);
		}
	}

	// 配列から、項目 Field の値が Value の要素をすべて外す。外した数を返す。
	int32 DtaRemoveWhere(const TSharedPtr<FJsonObject>& Root, const TCHAR* Key, const TCHAR* Field, const FString& Value)
	{
		const TArray<TSharedPtr<FJsonValue>>* Array = nullptr;
		if (!Root->TryGetArrayField(Key, Array))
		{
			return 0;
		}
		TArray<TSharedPtr<FJsonValue>> Kept;
		for (const TSharedPtr<FJsonValue>& Element : *Array)
		{
			if (DtaFieldText(Element->AsObject(), Field) != Value)
			{
				Kept.Add(Element);
			}
		}
		const int32 Removed = Array->Num() - Kept.Num();
		Root->SetArrayField(Key, Kept);
		return Removed;
	}
}

// 今の GameData：そのまま読め、理由が 0 件。ファイルをまたぐ参照が、検査に頼らず別の見方でもすべて解決する。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDataAcceptanceValidTest, "Evs.Game.Data.Acceptance.Valid", DtaFlags)
bool FEvsDataAcceptanceValidTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	TArray<FString> Errors;
	const bool bLoaded = Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors);
	for (const FString& Error : Errors)
	{
		AddError(Error);
	}
	TestTrue(TEXT("今の GameData を読める"), bLoaded);
	TestEqual(TEXT("理由が 0 件"), Errors.Num(), 0);
	TestFalse(TEXT("品物がある"), Data.Items.IsEmpty());
	TestFalse(TEXT("魔法がある"), Data.Spells.IsEmpty());
	TestFalse(TEXT("単位の種類がある"), Data.UnitTypes.IsEmpty());
	TestFalse(TEXT("人物がいる"), Data.People.IsEmpty());
	TestFalse(TEXT("クエストがある"), Data.Quests.IsEmpty());
	TestFalse(TEXT("行動プログラムがある"), Data.Behaviors.IsEmpty());

	// 検査の中身を信用せず、参照をここでもたどる。ID は種類ごとに重ならない。
	TSet<FName> ItemIds, SpellIds, TypeIds, QuestIds, TalkerIds;
	for (const FEvsItemDef& Item : Data.Items) { TestTrue(*FString::Printf(TEXT("品物 ID %s が重ならない・空でない"), *Item.Id.ToString()), !Item.Id.IsNone() && !ItemIds.Contains(Item.Id)); ItemIds.Add(Item.Id); }
	for (const FEvsSpellDef& Spell : Data.Spells) { TestTrue(*FString::Printf(TEXT("魔法 ID %s が重ならない・空でない"), *Spell.Id.ToString()), !Spell.Id.IsNone() && !SpellIds.Contains(Spell.Id)); SpellIds.Add(Spell.Id); }
	for (const FEvsUnitTypeDef& Type : Data.UnitTypes) { TestTrue(*FString::Printf(TEXT("単位の種類 ID %s が重ならない・空でない"), *Type.Id.ToString()), !Type.Id.IsNone() && !TypeIds.Contains(Type.Id)); TypeIds.Add(Type.Id); }
	for (const FEvsQuestDef& Quest : Data.Quests) { TestTrue(*FString::Printf(TEXT("クエスト ID %s が重ならない・空でない"), *Quest.Id.ToString()), !Quest.Id.IsNone() && !QuestIds.Contains(Quest.Id)); QuestIds.Add(Quest.Id); }
	for (const FEvsTalkerDef& Talker : Data.Scenario.Talkers) { TestTrue(*FString::Printf(TEXT("話せる人 ID %s が重ならない・空でない"), *Talker.Id.ToString()), !Talker.Id.IsNone() && !TalkerIds.Contains(Talker.Id)); TalkerIds.Add(Talker.Id); }
	for (const FEvsItemDef& Item : Data.Items)
	{
		if (!Item.LearnSpell.IsNone()) { TestTrue(*FString::Printf(TEXT("品物 %s の覚える魔法 %s がある"), *Item.Id.ToString(), *Item.LearnSpell.ToString()), SpellIds.Contains(Item.LearnSpell)); }
	}
	for (const FEvsUnitTypeDef& Type : Data.UnitTypes)
	{
		for (const FName Spell : Type.Spells) { TestTrue(*FString::Printf(TEXT("%s の魔法 %s がある"), *Type.Id.ToString(), *Spell.ToString()), SpellIds.Contains(Spell)); }
		if (!Type.Behavior.IsEmpty())
		{
			TestTrue(*FString::Printf(TEXT("%s の行動プログラム「%s」がある"), *Type.Id.ToString(), *Type.Behavior), Data.Behaviors.ContainsByPredicate([&Type](const FEvsBehaviorProgram& P) { return P.Name == Type.Behavior; }));
		}
	}
	for (const FEvsPersonDef& Person : Data.People)
	{
		TestTrue(*FString::Printf(TEXT("人物 %s の単位の種類がある"), *Person.Name), TypeIds.Contains(Person.UnitType));
		for (const FName Equip : { Person.Weapon, Person.Bow, Person.Shield, Person.Armor, Person.Helmet })
		{
			if (!Equip.IsNone()) { TestTrue(*FString::Printf(TEXT("人物 %s の初期装備 %s がある"), *Person.Name, *Equip.ToString()), ItemIds.Contains(Equip)); }
		}
	}
	for (const FEvsQuestDef& Quest : Data.Quests)
	{
		if (!Quest.TargetUnitType.IsNone()) { TestTrue(*FString::Printf(TEXT("クエスト %s の対象の敵がある"), *Quest.Id.ToString()), TypeIds.Contains(Quest.TargetUnitType)); }
		if (!Quest.RewardItem.IsNone()) { TestTrue(*FString::Printf(TEXT("クエスト %s の報酬の品がある"), *Quest.Id.ToString()), ItemIds.Contains(Quest.RewardItem)); }
		if (!Quest.Giver.IsNone()) { TestTrue(*FString::Printf(TEXT("クエスト %s の依頼人がいる"), *Quest.Id.ToString()), TalkerIds.Contains(Quest.Giver)); }
		if (!Quest.RequiresQuest.IsNone()) { TestTrue(*FString::Printf(TEXT("クエスト %s の前提がある"), *Quest.Id.ToString()), QuestIds.Contains(Quest.RequiresQuest)); }
	}
	for (const FEvsEnemyGroupDef& Group : Data.Scenario.EnemyGroups)
	{
		TestTrue(*FString::Printf(TEXT("敵の群れの種類 %s がある"), *Group.UnitType.ToString()), TypeIds.Contains(Group.UnitType));
	}
	for (const FEvsChestDef& Chest : Data.Scenario.Chests)
	{
		TestFalse(*FString::Printf(TEXT("宝箱 %s の ID が空でない"), *Chest.Id.ToString()), Chest.Id.IsNone());
		for (const FEvsChestEntry& Entry : EvsChest::Contents(Chest)) { TestTrue(*FString::Printf(TEXT("宝箱 %s の中身 %s がある"), *Chest.Id.ToString(), *Entry.Item.ToString()), ItemIds.Contains(Entry.Item)); }
	}
	for (const FEvsServiceDef& Service : Data.Scenario.Services)
	{
		for (const FName Item : Service.Items) { TestTrue(*FString::Printf(TEXT("施設 %s の品 %s がある"), *Service.Id.ToString(), *Item.ToString()), ItemIds.Contains(Item)); }
	}

	// 写しも同じに読める（読み込みは、置き場所や前に読んだ結果に左右されない）。
	const FString Dir = DtaDir(TEXT("Valid"));
	DtaCopyAll(Dir);
	FEvsMasterData Copy;
	TArray<FString> CopyErrors;
	TestTrue(TEXT("GameData の写しも、理由なしで読める"), Copy.LoadFrom(Dir, CopyErrors) && CopyErrors.Num() == 0);
	TestEqual(TEXT("写しの品物の数が同じ"), Copy.Items.Num(), Data.Items.Num());
	TestEqual(TEXT("写しの人物の数が同じ"), Copy.People.Num(), Data.People.Num());
	TestEqual(TEXT("写しのクエストの数が同じ"), Copy.Quests.Num(), Data.Quests.Num());
	TestEqual(TEXT("写しの宝箱の数が同じ"), Copy.Scenario.Chests.Num(), Data.Scenario.Chests.Num());
	DtaCleanUp();
	return true;
}

// 18.05.01.01 の 1 つ目・18.05.02.01：表示名や並びを変えても、保存済みの参照（ID）は同じ定義へ解決される。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDataAcceptanceRenameTest, "Evs.Game.Data.Acceptance.RenameReorder", DtaFlags)
bool FEvsDataAcceptanceRenameTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Before;
	TArray<FString> BeforeErrors;
	if (!TestTrue(TEXT("今の GameData を読める"), Before.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), BeforeErrors)))
	{
		return false;
	}
	const FEvsServiceDef* Shop = Before.Scenario.Services.FindByPredicate([](const FEvsServiceDef& S) { return S.Kind == EEvsServiceKind::Shop; });
	if (!TestNotNull(TEXT("店がある"), Shop) || !TestTrue(TEXT("店に売る品がある"), Shop->Items.Num() > 0))
	{
		return false;
	}
	const FName RenamedItemId = Shop->Items[0];
	const FString RenamedItemName = TEXT("名前を変えた品（試験）");
	const FName ProtagonistType = Before.People.IsEmpty() ? NAME_None : Before.People[0].UnitType;
	const FString RenamedTypeName = TEXT("名前を変えた種類（試験）");

	const FString Dir = DtaDir(TEXT("Rename"));
	DtaCopyAll(Dir);
	{
		TSharedPtr<FJsonObject> Items;
		if (!TestTrue(TEXT("items.json を編集できる"), DtaRead(Dir / TEXT("items.json"), Items)))
		{
			return false;
		}
		for (const TSharedPtr<FJsonValue>& Value : Items->GetArrayField(TEXT("items")))
		{
			if (DtaFieldText(Value->AsObject(), TEXT("id")) == RenamedItemId.ToString())
			{
				Value->AsObject()->SetStringField(TEXT("name"), RenamedItemName);
			}
		}
		DtaReverseArray(Items, TEXT("items"));
		DtaWrite(Dir / TEXT("items.json"), Items);
	}
	{
		TSharedPtr<FJsonObject> Types;
		if (!TestTrue(TEXT("unit_types.json を編集できる"), DtaRead(Dir / TEXT("unit_types.json"), Types)))
		{
			return false;
		}
		for (const TSharedPtr<FJsonValue>& Value : Types->GetArrayField(TEXT("types")))
		{
			if (DtaFieldText(Value->AsObject(), TEXT("id")) == ProtagonistType.ToString())
			{
				Value->AsObject()->SetStringField(TEXT("name"), RenamedTypeName);
			}
		}
		DtaReverseArray(Types, TEXT("types"));
		DtaWrite(Dir / TEXT("unit_types.json"), Types);
	}
	for (const TCHAR* Name : { TEXT("spells.json"), TEXT("quests.json") })
	{
		TSharedPtr<FJsonObject> Root;
		if (TestTrue(*FString::Printf(TEXT("%s を編集できる"), Name), DtaRead(Dir / Name, Root)))
		{
			DtaReverseArray(Root, FString(Name).StartsWith(TEXT("spells")) ? TEXT("spells") : TEXT("quests"));
			DtaWrite(Dir / Name, Root);
		}
	}

	FEvsMasterData After;
	TArray<FString> AfterErrors;
	const bool bLoaded = After.LoadFrom(Dir, AfterErrors);
	for (const FString& Error : AfterErrors)
	{
		AddError(Error);
	}
	TestTrue(TEXT("表示名と並びを変えても読める（参照は ID で解決される）"), bLoaded);
	if (bLoaded)
	{
		const FEvsItemDef* Renamed = After.FindItem(RenamedItemId);
		TestTrue(TEXT("名前を変えた品が、同じ ID で見つかり、新しい名前を持つ"), Renamed && Renamed->Name == RenamedItemName);
		const FEvsUnitTypeDef* RenamedType = After.FindUnitType(ProtagonistType);
		TestTrue(TEXT("名前を変えた種類が、同じ ID で見つかり、新しい名前を持つ"), RenamedType && RenamedType->Name == RenamedTypeName);
		const FEvsPersonDef* Protagonist = After.People.FindByPredicate([](const FEvsPersonDef& P) { return P.Protagonist; });
		TestTrue(TEXT("人物の単位の種類の参照は、名前を変えた種類へ解決される"), Protagonist && After.FindUnitType(Protagonist->UnitType) == After.FindUnitType(ProtagonistType));
		const FEvsServiceDef* AfterShop = After.Scenario.Services.FindByPredicate([](const FEvsServiceDef& S) { return S.Kind == EEvsServiceKind::Shop; });
		TestTrue(TEXT("店の品の参照は、名前を変えた品を指したまま"), AfterShop && AfterShop->Items.Contains(RenamedItemId) && After.FindItem(AfterShop->Items[0]) == Renamed);
		TestEqual(TEXT("品物の数が変わらない"), After.Items.Num(), Before.Items.Num());
		TestEqual(TEXT("魔法の数が変わらない"), After.Spells.Num(), Before.Spells.Num());
		TestEqual(TEXT("クエストの数が変わらない"), After.Quests.Num(), Before.Quests.Num());
		TestEqual(TEXT("単位の種類の数が変わらない"), After.UnitTypes.Num(), Before.UnitTypes.Num());
		// 並びを入れ替えても、ID ごとに同じ中身が見つかる。
		for (const FEvsItemDef& Item : Before.Items)
		{
			const FEvsItemDef* Found = After.FindItem(Item.Id);
			TestTrue(*FString::Printf(TEXT("品 %s が並びを変えても同じ定義（値段・種類・攻撃）で見つかる"), *Item.Id.ToString()),
				Found && Found->Price == Item.Price && Found->Kind == Item.Kind && Found->AttackBonus == Item.AttackBonus);
		}
		for (const FEvsSpellDef& Spell : Before.Spells)
		{
			const FEvsSpellDef* Found = After.FindSpell(Spell.Id);
			TestTrue(*FString::Printf(TEXT("魔法 %s が並びを変えても同じ定義で見つかる"), *Spell.Id.ToString()), Found && Found->Power == Spell.Power && Found->MpCost == Spell.MpCost);
		}
		for (const FEvsQuestDef& Quest : Before.Quests)
		{
			const FEvsQuestDef* Found = After.FindQuest(Quest.Id);
			TestTrue(*FString::Printf(TEXT("クエスト %s が並びを変えても同じ定義で見つかる"), *Quest.Id.ToString()), Found && Found->RewardGold == Quest.RewardGold && Found->RewardItem == Quest.RewardItem);
		}
		for (const FEvsUnitTypeDef& Type : Before.UnitTypes)
		{
			const FEvsUnitTypeDef* Found = After.FindUnitType(Type.Id);
			TestTrue(*FString::Printf(TEXT("単位の種類 %s が並びを変えても同じ定義で見つかる"), *Type.Id.ToString()), Found && Found->MaxHp == Type.MaxHp && Found->Attack == Type.Attack);
		}
	}
	DtaCleanUp();
	return true;
}

// 18.05.02.01：品の定義だけを外すと、その品を参照している元が、ファイルと持ち主を示して挙がる（黙って残らない）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDataAcceptanceRemovedDefinitionTest, "Evs.Game.Data.Acceptance.RemovedDefinition", DtaFlags)
bool FEvsDataAcceptanceRemovedDefinitionTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Before;
	TArray<FString> BeforeErrors;
	if (!TestTrue(TEXT("今の GameData を読める"), Before.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), BeforeErrors)))
	{
		return false;
	}
	const FEvsServiceDef* Shop = Before.Scenario.Services.FindByPredicate([](const FEvsServiceDef& S) { return S.Kind == EEvsServiceKind::Shop; });
	if (!TestNotNull(TEXT("店がある"), Shop) || !TestTrue(TEXT("店に売る品がある"), Shop->Items.Num() > 0))
	{
		return false;
	}
	const FName Target = Shop->Items[0];
	const FString Dir = DtaDir(TEXT("RemovedDefinition"));
	DtaCopyAll(Dir);
	TSharedPtr<FJsonObject> Items;
	if (!TestTrue(TEXT("items.json を編集できる"), DtaRead(Dir / TEXT("items.json"), Items)))
	{
		return false;
	}
	TestEqual(TEXT("品の定義を 1 つだけ外す"), DtaRemoveWhere(Items, TEXT("items"), TEXT("id"), Target.ToString()), 1);
	DtaWrite(Dir / TEXT("items.json"), Items);

	FEvsMasterData After;
	TArray<FString> Errors;
	const bool bLoaded = After.LoadFrom(Dir, Errors);
	TestFalse(TEXT("定義を外した品が参照されているので断る"), bLoaded);
	TestTrue(TEXT("半端なデータを残さない"), DtaNothingKept(After));
	const FString TargetText = Target.ToString();
	TestTrue(TEXT("店の参照が、ファイル・店の ID・品の ID つきで挙がる"), DtaAnyErrorHasAll(Errors, { TEXT("scenario_minimal.json"), Shop->Id.ToString(), TargetText }));
	for (const FEvsChestDef& Chest : Before.Scenario.Chests)
	{
		for (const FEvsChestEntry& Entry : EvsChest::Contents(Chest))
		{
			if (Entry.Item == Target)
			{
				TestTrue(*FString::Printf(TEXT("宝箱 %s の参照が、ファイル・宝箱の ID・品の ID つきで挙がる"), *Chest.Id.ToString()), DtaAnyErrorHasAll(Errors, { TEXT("scenario_minimal.json"), Chest.Id.ToString(), TargetText }));
			}
		}
	}
	for (const FEvsQuestDef& Quest : Before.Quests)
	{
		if (Quest.RewardItem == Target || Quest.TargetItem == Target)
		{
			TestTrue(*FString::Printf(TEXT("クエスト %s の参照が、ファイル・クエストの ID・品の ID つきで挙がる"), *Quest.Id.ToString()), DtaAnyErrorHasAll(Errors, { TEXT("quests.json"), Quest.Id.ToString(), TargetText }));
		}
	}
	for (const FEvsPersonDef& Person : Before.People)
	{
		for (const FName Equip : { Person.Weapon, Person.Bow, Person.Shield, Person.Armor, Person.Helmet })
		{
			if (Equip == Target)
			{
				TestTrue(*FString::Printf(TEXT("人物 %s の初期装備の参照が、ファイル・人物の名前・品の ID つきで挙がる"), *Person.Name), DtaAnyErrorHasAll(Errors, { TEXT("people.json"), Person.Name, TargetText }));
			}
		}
	}
	DtaCleanUp();
	return true;
}

// 18.05.01.01 の 2 つ目・18.05.03.01 の 1 つ目（重複）：ID の重なりと空の ID を、ファイルと ID を示して断る。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDataAcceptanceDuplicateTest, "Evs.Game.Data.Acceptance.DuplicateIds", DtaFlags)
bool FEvsDataAcceptanceDuplicateTest::RunTest(const FString& Parameters)
{
	TArray<FDtaCase> Cases;
	Cases.Add(DtaDup(TEXT("items.json"), TEXT("items"), TEXT("id")));
	Cases.Add(DtaDup(TEXT("spells.json"), TEXT("spells"), TEXT("id")));
	Cases.Add(DtaDup(TEXT("unit_types.json"), TEXT("types"), TEXT("id")));
	Cases.Add(DtaDup(TEXT("people.json"), TEXT("people"), TEXT("personId")));
	Cases.Add(DtaDup(TEXT("quests.json"), TEXT("quests"), TEXT("id")));
	Cases.Add(DtaDup(TEXT("behaviors.json"), TEXT("programs"), TEXT("name")));
	Cases.Add(DtaDup(TEXT("scenario_minimal.json"), TEXT("chests"), TEXT("id")));
	Cases.Add(DtaDup(TEXT("scenario_minimal.json"), TEXT("services"), TEXT("id")));
	Cases.Add(DtaDup(TEXT("scenario_minimal.json"), TEXT("talkers"), TEXT("id")));
	Cases.Add(DtaDup(TEXT("audio.json"), TEXT("cues"), TEXT("id")));
	// 空の ID（必須項目の欠落）
	Cases.Add(DtaSet(TEXT("items.json"), TEXT("items"), 0, TEXT("id"), DtaStr(TEXT("")), { TEXT("items.json"), TEXT("ID") }));
	Cases.Add(DtaSet(TEXT("spells.json"), TEXT("spells"), 0, TEXT("id"), DtaStr(TEXT("")), { TEXT("spells.json"), TEXT("ID") }));
	Cases.Add(DtaSet(TEXT("unit_types.json"), TEXT("types"), 0, TEXT("id"), DtaStr(TEXT("")), { TEXT("unit_types.json"), TEXT("ID") }));
	Cases.Add(DtaSet(TEXT("people.json"), TEXT("people"), 0, TEXT("personId"), DtaNum(0), { TEXT("people.json"), TEXT("人物ID") }));
	Cases.Add(DtaSet(TEXT("quests.json"), TEXT("quests"), 0, TEXT("id"), DtaStr(TEXT("")), { TEXT("quests.json"), TEXT("ID") }));
	Cases.Add(DtaSet(TEXT("scenario_minimal.json"), TEXT("chests"), 0, TEXT("id"), DtaStr(TEXT("")), { TEXT("scenario_minimal.json"), TEXT("宝箱") }));
	Cases.Add(DtaSet(TEXT("scenario_minimal.json"), TEXT("services"), 0, TEXT("id"), DtaStr(TEXT("")), { TEXT("scenario_minimal.json"), TEXT("施設") }));
	Cases.Add(DtaSet(TEXT("scenario_minimal.json"), TEXT("talkers"), 0, TEXT("id"), DtaStr(TEXT("")), { TEXT("scenario_minimal.json"), TEXT("話せる人") }));
	DtaRunCases(*this, TEXT("DuplicateIds"), Cases);
	return true;
}

// 18.05.03.01 の 1 つ目（欠落）：ファイルをまたぐ参照切れを、ファイル・持ち主・存在しない ID を示して断る。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDataAcceptanceDanglingTest, "Evs.Game.Data.Acceptance.DanglingReferences", DtaFlags)
bool FEvsDataAcceptanceDanglingTest::RunTest(const FString& Parameters)
{
	const FString NoSpell = TEXT("no_such_spell");
	const FString NoItem = TEXT("no_such_item");
	const FString NoType = TEXT("no_such_type");
	TArray<FDtaCase> Cases;
	// 品物 → 魔法・移動の魔法
	Cases.Add(DtaSet(TEXT("items.json"), TEXT("items"), 0, TEXT("learnSpell"), DtaStr(NoSpell), { TEXT("items.json"), TEXT("potion"), NoSpell }));
	Cases.Add(DtaSet(TEXT("items.json"), TEXT("items"), 0, TEXT("grantsTravel"), DtaStr(TEXT("NoSuchTravel")), { TEXT("items.json"), TEXT("potion"), TEXT("NoSuchTravel") }));
	// 単位の種類 → 行動プログラム・魔法
	Cases.Add(DtaSet(TEXT("unit_types.json"), TEXT("types"), 0, TEXT("behavior"), DtaStr(TEXT("no_such_behavior")), { TEXT("unit_types.json"), TEXT("hero"), TEXT("no_such_behavior") }));
	Cases.Add(DtaSet(TEXT("unit_types.json"), TEXT("types"), 0, TEXT("spells"), DtaStrList({ NoSpell }), { TEXT("unit_types.json"), TEXT("hero"), NoSpell }));
	// 行動プログラムのブロック → 魔法
	Cases.Add(DtaSet(TEXT("behaviors.json"), TEXT("programs"), 0, TEXT("spell"), DtaStr(NoSpell), { TEXT("behaviors.json"), TEXT("enemy_default"), NoSpell }, TEXT("blocks"), 0));
	// 人物 → 単位の種類・初期装備
	Cases.Add(DtaSet(TEXT("people.json"), TEXT("people"), 0, TEXT("unitType"), DtaStr(NoType), { TEXT("people.json"), NoType }));
	Cases.Add(DtaSet(TEXT("people.json"), TEXT("people"), 0, TEXT("weapon"), DtaStr(NoItem), { TEXT("people.json"), NoItem }));
	// クエスト → 敵・品・依頼人・前提のクエスト、前提の輪
	Cases.Add(DtaSet(TEXT("quests.json"), TEXT("quests"), 0, TEXT("targetUnitType"), DtaStr(NoType), { TEXT("quests.json"), TEXT("q_first_hunt"), NoType }));
	Cases.Add(DtaSet(TEXT("quests.json"), TEXT("quests"), 0, TEXT("rewardItem"), DtaStr(NoItem), { TEXT("quests.json"), TEXT("q_first_hunt"), NoItem }));
	Cases.Add(DtaSet(TEXT("quests.json"), TEXT("quests"), 0, TEXT("giver"), DtaStr(TEXT("no_such_talker")), { TEXT("quests.json"), TEXT("q_first_hunt"), TEXT("no_such_talker") }));
	Cases.Add(DtaSet(TEXT("scenario_minimal.json"), TEXT("talkers"), 0, TEXT("until"), DtaStr(TEXT("chapter:ch03.1")), { TEXT("quests.json"), TEXT("q_first_hunt"), TEXT("talker_a"), TEXT("until") }));
	Cases.Add(DtaSet(TEXT("quests.json"), TEXT("quests"), 1, TEXT("requiresQuest"), DtaStr(TEXT("no_such_quest")), { TEXT("quests.json"), TEXT("q_message"), TEXT("no_such_quest") }));
	Cases.Add(DtaSet(TEXT("quests.json"), TEXT("quests"), 0, TEXT("requiresQuest"), DtaStr(TEXT("q_first_hunt")), { TEXT("quests.json"), TEXT("q_first_hunt"), TEXT("輪") }));
	// 場面 → 敵の種類・宝箱の中身・施設の品と人物
	Cases.Add(DtaSet(TEXT("scenario_minimal.json"), TEXT("enemyGroups"), 0, TEXT("unitType"), DtaStr(NoType), { TEXT("scenario_minimal.json"), NoType }));
	Cases.Add(DtaSet(TEXT("scenario_minimal.json"), TEXT("chests"), 0, TEXT("item"), DtaStr(NoItem), { TEXT("scenario_minimal.json"), TEXT("chest_a"), NoItem }));
	Cases.Add(DtaSet(TEXT("scenario_minimal.json"), TEXT("services"), 0, TEXT("items"), DtaStrList({ NoItem }), { TEXT("scenario_minimal.json"), TEXT("shop_a"), NoItem }));
	Cases.Add(DtaSet(TEXT("scenario_minimal.json"), TEXT("services"), 2, TEXT("people"), DtaNumList({ 99999 }), { TEXT("scenario_minimal.json"), TEXT("recruit_a"), TEXT("99999") }));
	// 音の表 → 音
	Cases.Add(DtaSet(TEXT("audio.json"), TEXT("events"), 0, TEXT("cue"), DtaStr(TEXT("no_such_cue")), { TEXT("audio.json"), TEXT("PlayerAttack"), TEXT("no_such_cue") }));
	Cases.Add(DtaSet(TEXT("audio.json"), TEXT("scenes"), 0, TEXT("music"), DtaStr(TEXT("no_such_music")), { TEXT("audio.json"), TEXT("Field"), TEXT("no_such_music") }));
	DtaRunCases(*this, TEXT("DanglingReferences"), Cases);
	return true;
}

// 18.05.03.01 の 1 つ目（範囲外）：負の値段・0 以下の体力や個数など、範囲外の数値を、ファイルと項目を示して断る。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDataAcceptanceRangeTest, "Evs.Game.Data.Acceptance.OutOfRange", DtaFlags)
bool FEvsDataAcceptanceRangeTest::RunTest(const FString& Parameters)
{
	TArray<FDtaCase> Cases;
	Cases.Add(DtaSet(TEXT("items.json"), TEXT("items"), 0, TEXT("price"), DtaNum(-1), { TEXT("items.json"), TEXT("potion"), TEXT("price") }));
	Cases.Add(DtaSet(TEXT("items.json"), TEXT("items"), 0, TEXT("healAmount"), DtaNum(-5), { TEXT("items.json"), TEXT("potion"), TEXT("healAmount") }));
	Cases.Add(DtaSet(TEXT("items.json"), TEXT("items"), 0, TEXT("name"), DtaStr(TEXT("")), { TEXT("items.json"), TEXT("potion"), TEXT("name") }));
	Cases.Add(DtaSet(TEXT("spells.json"), TEXT("spells"), 0, TEXT("mpCost"), DtaNum(-1), { TEXT("spells.json"), TEXT("flare"), TEXT("mpCost") }));
	Cases.Add(DtaSet(TEXT("spells.json"), TEXT("spells"), 0, TEXT("travel"), DtaStr(TEXT("Teleport")), { TEXT("spells.json"), TEXT("flare"), TEXT("Teleport") }));
	Cases.Add(DtaSet(TEXT("unit_types.json"), TEXT("types"), 0, TEXT("maxHp"), DtaNum(0), { TEXT("unit_types.json"), TEXT("hero") }));
	Cases.Add(DtaSet(TEXT("unit_types.json"), TEXT("types"), 0, TEXT("intervalSec"), DtaNum(0), { TEXT("unit_types.json"), TEXT("hero") }));
	Cases.Add(DtaSet(TEXT("unit_types.json"), TEXT("types"), 0, TEXT("expReward"), DtaNum(-1), { TEXT("unit_types.json"), TEXT("hero"), TEXT("expReward") }));
	Cases.Add(DtaSet(TEXT("unit_types.json"), TEXT("types"), 0, TEXT("visualShape"), DtaStr(TEXT("Pyramid")), { TEXT("unit_types.json"), TEXT("hero"), TEXT("Pyramid") }));
	Cases.Add(DtaSet(TEXT("unit_types.json"), TEXT("types"), 0, TEXT("defeatFlag"), DtaStr(TEXT("story.boss_test")), { TEXT("unit_types.json"), TEXT("hero"), TEXT("defeatFlag") }));	// 敵でない種類に、倒すと立つ印（DEC-457）
	Cases.Add(DtaSet(TEXT("items.json"), TEXT("items"), 0, TEXT("charmDaily"), MakeShared<FJsonValueBoolean>(true), { TEXT("items.json"), TEXT("charmDaily") }));	// 大技を持たない品に、1 日に 1 回（DEC-457）
	Cases.Add(DtaSet(TEXT("people.json"), TEXT("people"), 0, TEXT("level"), DtaNum(-1), { TEXT("people.json"), TEXT("level") }));
	Cases.Add(DtaSet(TEXT("quests.json"), TEXT("quests"), 0, TEXT("targetCount"), DtaNum(0), { TEXT("quests.json"), TEXT("q_first_hunt") }));
	Cases.Add(DtaSet(TEXT("quests.json"), TEXT("quests"), 0, TEXT("rewardGold"), DtaNum(-1), { TEXT("quests.json"), TEXT("q_first_hunt") }));
	Cases.Add(DtaSet(TEXT("scenario_minimal.json"), TEXT("enemyGroups"), 0, TEXT("count"), DtaNum(0), { TEXT("scenario_minimal.json"), TEXT("count") }));
	Cases.Add(DtaSet(TEXT("scenario_minimal.json"), TEXT("chests"), 0, TEXT("count"), DtaNum(0), { TEXT("scenario_minimal.json"), TEXT("chest_a"), TEXT("個数") }));
	Cases.Add(DtaSet(TEXT("scenario_minimal.json"), TEXT("services"), 1, TEXT("price"), DtaNum(-1), { TEXT("scenario_minimal.json"), TEXT("inn_a") }));
	Cases.Add(DtaSet(TEXT("scenario_minimal.json"), TEXT(""), 0, TEXT("terrainSizeM"), DtaNum(0), { TEXT("scenario_minimal.json"), TEXT("terrainSizeM") }));
	Cases.Add(DtaSet(TEXT("hero_level.json"), TEXT(""), 0, TEXT("levelFirstExp"), DtaNumList({}), { TEXT("hero_level.json"), TEXT("levelFirstExp") }));
	Cases.Add(DtaSet(TEXT("mercenary_ranks.json"), TEXT("ranks"), 0, TEXT("hp"), DtaNum(0), { TEXT("mercenary_ranks.json") }));
	Cases.Add(DtaSet(TEXT("battle_talk.json"), TEXT(""), 0, TEXT("common"), DtaStrList({}), { TEXT("battle_talk.json"), TEXT("common") }));
	Cases.Add(DtaSet(TEXT("audio.json"), TEXT("cues"), 0, TEXT("kind"), DtaStr(TEXT("bogus")), { TEXT("audio.json"), TEXT("sfx_sword"), TEXT("bogus") }));
	DtaRunCases(*this, TEXT("OutOfRange"), Cases);
	return true;
}

// 18.05.03.01：壊れた JSON・空のファイル・読めない（無い）ファイル・知らない種類を、ファイルを示して断る。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDataAcceptanceMalformedTest, "Evs.Game.Data.Acceptance.MalformedFiles", DtaFlags)
bool FEvsDataAcceptanceMalformedTest::RunTest(const FString& Parameters)
{
	DtaExpectConverterWarnings(*this);
	const FString Dir = DtaDir(TEXT("MalformedFiles"));
	for (const TCHAR* Name : DtaLoadedFiles)
	{
		const FString File(Name);
		{
			DtaCopyAll(Dir);
			FFileHelper::SaveStringToFile(TEXT("{ これは JSON ではない"), *(Dir / File), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
			FEvsMasterData Data;
			TArray<FString> Errors;
			const bool bLoaded = Data.LoadFrom(Dir, Errors);
			DtaCheckRejected(*this, File + TEXT(" が壊れた JSON"), Data, bLoaded, Errors, { File, TEXT("JSON として解釈できません") });
		}
		{
			DtaCopyAll(Dir);
			FFileHelper::SaveStringToFile(FString(), *(Dir / File), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
			FEvsMasterData Data;
			TArray<FString> Errors;
			const bool bLoaded = Data.LoadFrom(Dir, Errors);
			DtaCheckRejected(*this, File + TEXT(" が空のファイル"), Data, bLoaded, Errors, { File });
		}
		{
			DtaCopyAll(Dir);
			IFileManager::Get().Delete(*(Dir / File));
			FEvsMasterData Data;
			TArray<FString> Errors;
			const bool bLoaded = Data.LoadFrom(Dir, Errors);
			DtaCheckRejected(*this, File + TEXT(" が無い"), Data, bLoaded, Errors, { File, TEXT("読めません") });
		}
	}
	// 知らない種類（列挙の名前）。
	TArray<FDtaCase> Cases;
	Cases.Add(DtaSet(TEXT("items.json"), TEXT("items"), 0, TEXT("kind"), DtaStr(TEXT("NoSuchKind")), { TEXT("items.json"), TEXT("JSON として解釈できません") }));
	Cases.Add(DtaSet(TEXT("unit_types.json"), TEXT("types"), 0, TEXT("team"), DtaStr(TEXT("NoSuchTeam")), { TEXT("unit_types.json"), TEXT("JSON として解釈できません") }));
	Cases.Add(DtaSet(TEXT("quests.json"), TEXT("quests"), 0, TEXT("kind"), DtaStr(TEXT("NoSuchKind")), { TEXT("quests.json"), TEXT("JSON として解釈できません") }));
	Cases.Add(DtaSet(TEXT("scenario_minimal.json"), TEXT("services"), 0, TEXT("kind"), DtaStr(TEXT("NoSuchKind")), { TEXT("scenario_minimal.json"), TEXT("JSON として解釈できません") }));
	Cases.Add(DtaSet(TEXT("spells.json"), TEXT("spells"), 0, TEXT("element"), DtaStr(TEXT("NoSuchElement")), { TEXT("spells.json"), TEXT("JSON として解釈できません") }));
	Cases.Add(DtaSet(TEXT("items.json"), TEXT("items"), 0, TEXT("ballElement"), DtaStr(TEXT("NoSuchElement")), { TEXT("items.json"), TEXT("JSON として解釈できません") }));
	Cases.Add(DtaSet(TEXT("unit_types.json"), TEXT("types"), 0, TEXT("spellElement"), DtaStr(TEXT("NoSuchElement")), { TEXT("unit_types.json"), TEXT("JSON として解釈できません") }));
	DtaRunCases(*this, TEXT("MalformedFiles"), Cases);
	DtaCleanUp();
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
