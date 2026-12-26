// 保存と読み込み（仕様書 18.01 セーブ・18.02 ロード・18.03 オートセーブ・18.06 ゲーム進行データ）の受入の試験。
// 各節の「受入条件案」のうち、いまの実装（DEC-186 の枠と自動の記録、保存の形 FormatVersion 1）で外から確かめられるものを確かめる。
// 確かめるのは外から見える結果だけ：保存の往復で戻る値、断った理由、読み込みの前後の状態、枠ごとのファイルの中身、枠の要約。
// 採っていない案（保持世代・再試行・破損記録の保管と通知・復元順序の細部・復元中の二重付与の検査・整合性の自動補正の範囲など）は確かめない。
// 保存の形（JSON の項目名・版の番号）は互換の約束なので、「形の約束」の試験で変わったことに気づけるようにする。
// 利用者の記録には触れない：枠の名前に自動試験の前置き（autotest_）が付くことを確かめてから、その枠のファイルだけを作り、終わりに消す。
// 注意：まとめ読み込みで名前がぶつからないよう、補助の名前には Svs の頭を付ける。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsGameFramework.h"
#include "EvsUnitSubsystem.h"
#include "EvsGroundSubsystem.h"
#include "EvsMapImport.h"
#include "EvsTerrain.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags SvsFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	FEvsPersonDef SvsPerson(int32 Id, const FString& Name, bool bProtagonist)
	{
		FEvsPersonDef Person;
		Person.PersonId = Id;
		Person.Name = Name;
		Person.UnitType = bProtagonist ? FName(TEXT("hero")) : FName(TEXT("ally_fighter"));
		Person.Protagonist = bProtagonist;
		return Person;
	}

	bool SvsLexical(const FName& A, const FName& B)
	{
		return A.LexicalLess(B);
	}

	// 名簿の 1 人の全項目を 1 行の文にする（比較用）。
	FString SvsMemberText(const FEvsPartyMember& M)
	{
		FString Text = FString::Printf(TEXT("id%d|%s|%s|%s|Lv%d|Exp%d|St%d|Pr%d"), M.PersonId, *M.Name, *M.UnitType.ToString(), *M.Role, M.Level, M.Exp, static_cast<int32>(M.State), M.Protagonist ? 1 : 0);
		Text += FString::Printf(TEXT("|W%s|Ar%s|Ac%s|Bo%s|Sh%s|He%s"), *M.Weapon.ToString(), *M.Armor.ToString(), *M.Accessory.ToString(), *M.Bow.ToString(), *M.Shield.ToString(), *M.Helmet.ToString());
		Text += FString::Printf(TEXT("|Ov%s|Sq%d|HO%d|Or%d|Me%d|Rk%d|RE%d|Po%d|Sp"), *M.BehaviorOverride, M.Squad, M.bHasOrder ? 1 : 0, static_cast<int32>(M.Order), M.bMercenary ? 1 : 0, M.Rank, M.RankExp, M.PoisonLevel);
		for (const FName& Spell : M.LearnedSpells)
		{
			Text += Spell.ToString() + TEXT(",");
		}
		return Text;
	}

	// 保存データの全項目（日時を除く）を 1 つの文にする。同じなら、保存の往復・読み込みで何も落ちていない。
	FString SvsCanon(const FEvsSaveData& D)
	{
		FString Text = FString::Printf(TEXT("ver%d|loc%.3f,%.3f,%.3f|play%.3f|time%.3f|day%d|order%d\n"), D.FormatVersion, D.PlayerLocation.X, D.PlayerLocation.Y, D.PlayerLocation.Z,
			D.PlayTimeSec, D.TimeOfDayHours, D.DayIndex, static_cast<int32>(D.PartyOrder));
		for (const FEvsPartyMember& Member : D.Roster.Members)
		{
			Text += SvsMemberText(Member) + TEXT("\n");
		}
		TArray<FName> Keys;
		D.Inventory.Items.GetKeys(Keys);
		Keys.Sort(SvsLexical);
		Text += FString::Printf(TEXT("gold%d|"), D.Inventory.Gold);
		for (const FName& Key : Keys)
		{
			Text += FString::Printf(TEXT("%s=%d;"), *Key.ToString(), D.Inventory.Items[Key]);
		}
		Text += TEXT("\n");
		for (const FEvsQuestProgress& Quest : D.QuestLog.Quests)
		{
			Text += FString::Printf(TEXT("q:%s|%d|%d;"), *Quest.Id.ToString(), static_cast<int32>(Quest.State), Quest.Count);
		}
		Text += TEXT("\n");
		TArray<FName> Flags = D.Flags;
		Flags.Sort(SvsLexical);
		for (const FName& Flag : Flags)
		{
			Text += Flag.ToString() + TEXT(";");
		}
		Text += FString::Printf(TEXT("\nbehaviors%d\n"), D.Behaviors.Num());
		return Text;
	}

	// 全項目に、既定でない値を入れた保存データ（ワールドなし）。
	FEvsSaveData SvsFullData()
	{
		FEvsSaveData D;
		D.FormatVersion = EvsSave::CurrentFormatVersion;
		D.SavedAt = TEXT("2026-12-06T09:30:00");
		D.PlayerLocation = FVector(1234.5, -678.25, 90.125);
		D.PlayTimeSec = 98765.5;
		FString Error;
		EvsParty::AddMember(D.Roster, SvsPerson(1, TEXT("主人公"), true), Error);
		EvsParty::AddMember(D.Roster, SvsPerson(2, TEXT("カルド"), false), Error);
		EvsParty::AddMember(D.Roster, SvsPerson(3, TEXT("ミレイ"), false), Error);
		FEvsPartyMember& Hero = D.Roster.Members[0];
		Hero.Level = 42;
		Hero.Exp = 31337;
		Hero.Weapon = TEXT("sword_a");
		Hero.Armor = TEXT("armor_a");
		Hero.Shield = TEXT("shield_a");
		Hero.Helmet = TEXT("helmet_a");
		Hero.Bow = TEXT("bow_a");
		FEvsPartyMember& Mate = D.Roster.Members[1];
		Mate.Level = 7;
		Mate.Exp = 55;
		Mate.State = EEvsMemberState::Down;
		Mate.Squad = 3;
		Mate.bHasOrder = true;
		Mate.Order = EEvsPartyOrder::Attack;
		Mate.BehaviorOverride = TEXT("custom_program");
		Mate.bMercenary = true;
		Mate.Rank = 4;
		Mate.RankExp = 120;
		Mate.LearnedSpells = { TEXT("fire"), TEXT("heal") };
		Mate.PoisonLevel = 3;
		D.Roster.Members[2].Squad = 2;
		D.Inventory.Gold = 12345;
		D.Inventory.Items.Add(TEXT("potion"), 5);
		D.Inventory.Items.Add(TEXT("antidote"), EvsInventory::MaxStack);
		D.Inventory.Items.Add(TEXT("scroll"), 1);
		auto AddQuest = [&D](const TCHAR* Id, EEvsQuestState State, int32 Count)
		{
			FEvsQuestProgress Progress;
			Progress.Id = Id;
			Progress.State = State;
			Progress.Count = Count;
			D.QuestLog.Quests.Add(Progress);
		};
		AddQuest(TEXT("q_done"), EEvsQuestState::Rewarded, 10);
		AddQuest(TEXT("q_wait"), EEvsQuestState::Completed, 3);
		AddQuest(TEXT("q_going"), EEvsQuestState::Active, 2);
		D.Flags = { TEXT("chest.chest_a"), TEXT("story.met"), TEXT("quest.q_done") };
		D.TimeOfDayHours = 17.25;
		D.DayIndex = 12;
		D.PartyOrder = EEvsPartyOrder::Attack;
		return D;
	}

	FString SvsPath(int32 Index)
	{
		return UEvsSaveSubsystem::GetSlotPath(UEvsSaveSubsystem::SlotName(Index));
	}

	FString SvsRead(const FString& Path)
	{
		FString Text;
		FFileHelper::LoadFileToString(Text, *Path);
		return Text;
	}

	bool SvsWrite(const FString& Path, const FString& Text)
	{
		return FFileHelper::SaveStringToFile(Text, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	}

	// 試験の枠（「autotest_」の付いたもの）のファイルと書きかけを消す。名前に前置きが付かないなら、利用者の記録かもしれないので何もしない。
	void SvsDeleteSlotFiles()
	{
		if (!UEvsSaveSubsystem::SlotName(0).StartsWith(TEXT("autotest_")))
		{
			return;
		}
		for (int32 Index = 0; Index < EvsSave::SlotCount; ++Index)
		{
			const FString Path = SvsPath(Index);
			IFileManager::Get().DeleteDirectory(*(Path + TEXT(".tmp")), false, true);
			IFileManager::Get().Delete(*(Path + TEXT(".tmp")), false, true, true);
			IFileManager::Get().Delete(*Path, false, true, true);
		}
	}

	// 試験用のゲーム世界と、よく使う仕組み。試験の世界には主人公のアクターがいない。
	struct FSvsRig
	{
		FTestWorldWrapper Wrapper;
		UWorld* World = nullptr;
		UGameInstance* GameInstance = nullptr;
		AEvsGameMode* GameMode = nullptr;
		UEvsUnitSubsystem* Units = nullptr;
		UEvsPartySubsystem* Party = nullptr;
		UEvsInventorySubsystem* Inventory = nullptr;
		UEvsQuestSubsystem* Quest = nullptr;
		UEvsProgressSubsystem* Progress = nullptr;
		UEvsSaveSubsystem* Save = nullptr;

		bool Open(FAutomationTestBase& Test)
		{
			if (!Test.TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)) ||
				!Test.TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithPair(Wrapper)))
			{
				Wrapper.ForwardErrorMessages(&Test);
				Wrapper.DestroyTestWorld(true);
				return false;
			}
			World = Wrapper.GetTestWorld();
			GameInstance = World->GetGameInstance();
			GameMode = World->GetAuthGameMode<AEvsGameMode>();
			Units = World->GetSubsystem<UEvsUnitSubsystem>();
			Party = GameInstance ? GameInstance->GetSubsystem<UEvsPartySubsystem>() : nullptr;
			Inventory = GameInstance ? GameInstance->GetSubsystem<UEvsInventorySubsystem>() : nullptr;
			Quest = GameInstance ? GameInstance->GetSubsystem<UEvsQuestSubsystem>() : nullptr;
			Progress = GameInstance ? GameInstance->GetSubsystem<UEvsProgressSubsystem>() : nullptr;
			Save = GameInstance ? GameInstance->GetSubsystem<UEvsSaveSubsystem>() : nullptr;
			const bool bReady = Test.TestNotNull(TEXT("進行役"), GameMode) && Test.TestNotNull(TEXT("人物の表"), Units) && Test.TestNotNull(TEXT("名簿"), Party)
				&& Test.TestNotNull(TEXT("持ち物"), Inventory) && Test.TestNotNull(TEXT("クエスト"), Quest) && Test.TestNotNull(TEXT("進行"), Progress)
				&& Test.TestNotNull(TEXT("保存の仕組み"), Save);
			// 利用者の記録を上書きしないための確かめ。前置きが付かないなら、ここで試験をやめる。
			const bool bSafe = bReady && Test.TestTrue(TEXT("自動試験の枠の名前には「autotest_」が付く（利用者の記録に触れない）"), UEvsSaveSubsystem::SlotName(0).StartsWith(TEXT("autotest_")));
			if (!bSafe)
			{
				Wrapper.ForwardErrorMessages(&Test);
				Wrapper.DestroyTestWorld(true);
				return false;
			}
			SvsDeleteSlotFiles();
			return true;
		}

		void Close(FAutomationTestBase& Test)
		{
			SvsDeleteSlotFiles();
			Wrapper.ForwardErrorMessages(&Test);
			Wrapper.DestroyTestWorld(true);
		}

		// V（1 以上）ごとに違う状態にする。お金・薬・印・クエスト・主人公のレベルと経験値・仲間の組と号令・遊んだ時間・時刻・日・全体の号令。
		void Apply(int32 V)
		{
			FEvsInventoryState Items;
			Items.Gold = 100 * V + 7;
			Items.Items.Add(TEXT("potion"), V);
			Inventory->SetState(Items);
			FEvsQuestLog Log;
			FEvsQuestProgress First;
			First.Id = TEXT("q_first_hunt");
			First.State = EEvsQuestState::Active;
			First.Count = V;
			Log.Quests.Add(First);
			Quest->SetLog(Log);
			Progress->SetFlags({ FName(*FString::Printf(TEXT("test.flag%d"), V)), FName(TEXT("test.common")) });
			Progress->PlayTimeSec = 1000.0 * V + 0.5;
			Progress->TimeOfDayHours = 6.0 + V;
			Progress->DayIndex = V;
			Units->SetPartyOrder(static_cast<EEvsPartyOrder>(V % 3));
			FEvsPartyRoster Roster = Party->GetRoster();
			if (FEvsPartyMember* Hero = Roster.Members.FindByPredicate([](const FEvsPartyMember& M) { return M.Protagonist; }))
			{
				Hero->Level = 10 + V;
				Hero->Exp = 100 * V;
			}
			if (FEvsPartyMember* Mate = Roster.Members.FindByPredicate([](const FEvsPartyMember& M) { return !M.Protagonist; }))
			{
				Mate->Squad = 1 + V % 4;
				Mate->bHasOrder = V % 2 == 0;
				Mate->Order = V % 2 == 0 ? EEvsPartyOrder::Attack : EEvsPartyOrder::Follow;
			}
			Party->SetRoster(Roster);
		}

		// いまのゲームの状態を保存データの形で集める（位置は比べない）。
		FEvsSaveData Collect() const
		{
			FEvsSaveData D;
			D.FormatVersion = EvsSave::CurrentFormatVersion;
			D.Roster = Party->GetRoster();
			D.Inventory = Inventory->GetState();
			D.QuestLog = Quest->GetLog();
			Progress->GetFlags(D.Flags);
			D.PlayTimeSec = Progress->PlayTimeSec;
			D.TimeOfDayHours = Progress->TimeOfDayHours;
			D.DayIndex = Progress->DayIndex;
			D.PartyOrder = Units->GetPartyOrder();
			// 行動プログラム（編集画面で作ったものを含む）も記録に入る（EvsGameSubsystems の記録の作り）。
			if (const UEvsBehaviorEditSubsystem* Behaviors = Party->GetGameInstance()->GetSubsystem<UEvsBehaviorEditSubsystem>())
			{
				D.Behaviors = Behaviors->GetPrograms();
			}
			return D;
		}

		FString Canon() const { return SvsCanon(Collect()); }
	};
}

// ================= 形の約束（互換） =================

// 18.01.01・18.07：保存の形は互換の約束。枠の名前・版の番号・JSON の項目名が変わると、古い記録が読めなくなる（ワールドなし）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsSvsFormatTest, "Evs.Game.Save.Acceptance.Format", SvsFlags)
bool FEvsSvsFormatTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("保存の版の番号は 1（変えるときは古い記録を読めるようにする）"), EvsSave::CurrentFormatVersion, 1);
	TestEqual(TEXT("手で記録する枠は 3 つ"), EvsSave::ManualSlotCount, 3);
	TestEqual(TEXT("自動の枠は 4 つ目（番号 3）"), EvsSave::AutoSlotIndex, 3);
	TestEqual(TEXT("枠は合わせて 4 つ"), EvsSave::SlotCount, 4);
	TestEqual(TEXT("枠 1 のファイル名"), EvsSave::SlotBaseName(0), FString(TEXT("slot1")));
	TestEqual(TEXT("枠 2 のファイル名"), EvsSave::SlotBaseName(1), FString(TEXT("slot2")));
	TestEqual(TEXT("枠 3 のファイル名"), EvsSave::SlotBaseName(2), FString(TEXT("slot3")));
	TestEqual(TEXT("自動の枠のファイル名"), EvsSave::SlotBaseName(3), FString(TEXT("auto")));
	TestTrue(TEXT("範囲の外の枠には名前が無い"), EvsSave::SlotBaseName(-1).IsEmpty() && EvsSave::SlotBaseName(4).IsEmpty() && EvsSave::SlotBaseName(100).IsEmpty());
	TestTrue(TEXT("自動試験の枠の名前は、前置きと元の名前"), UEvsSaveSubsystem::SlotName(0) == TEXT("autotest_slot1") && UEvsSaveSubsystem::SlotName(3) == TEXT("autotest_auto") && UEvsSaveSubsystem::SlotName(4).IsEmpty());

	FString Json;
	TestTrue(TEXT("保存データを JSON にできる"), EvsSave::ToJson(SvsFullData(), Json));
	TSharedPtr<FJsonObject> Root;
	if (!TestTrue(TEXT("書いた文を JSON として読める"), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) && Root.IsValid()))
	{
		return false;
	}
	static const TCHAR* TopKeys[] = { TEXT("formatVersion"), TEXT("savedAt"), TEXT("playerLocation"), TEXT("playTimeSec"), TEXT("roster"), TEXT("inventory"),
		TEXT("questLog"), TEXT("flags"), TEXT("behaviors"), TEXT("timeOfDayHours"), TEXT("dayIndex"), TEXT("partyOrder") };
	for (const TCHAR* Key : TopKeys)
	{
		TestTrue(FString::Printf(TEXT("最上位に「%s」の項目がある"), Key), Root->HasField(Key));
	}
	int32 Version = 0;
	TestTrue(TEXT("版の番号の項目は数"), Root->TryGetNumberField(TEXT("formatVersion"), Version));
	TestEqual(TEXT("書いた版の番号"), Version, 1);

	const TSharedPtr<FJsonObject>* Inventory = nullptr;
	if (TestTrue(TEXT("持ち物の項目は対象"), Root->TryGetObjectField(TEXT("inventory"), Inventory) && Inventory))
	{
		TestTrue(TEXT("持ち物に「gold」と「items」がある"), (*Inventory)->HasField(TEXT("gold")) && (*Inventory)->HasField(TEXT("items")));
	}
	const TSharedPtr<FJsonObject>* Roster = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* Members = nullptr;
	if (TestTrue(TEXT("名簿の項目は対象で、「members」の並びを持つ"), Root->TryGetObjectField(TEXT("roster"), Roster) && Roster && (*Roster)->TryGetArrayField(TEXT("members"), Members) && Members))
	{
		TestEqual(TEXT("名簿の人数"), Members->Num(), 3);
		const TSharedPtr<FJsonObject> First = Members->Num() > 0 ? (*Members)[0]->AsObject() : nullptr;
		if (TestTrue(TEXT("名簿の最初の人は対象"), First.IsValid()))
		{
			static const TCHAR* MemberKeys[] = { TEXT("personId"), TEXT("name"), TEXT("unitType"), TEXT("level"), TEXT("exp"), TEXT("state"), TEXT("squad") };
			for (const TCHAR* Key : MemberKeys)
			{
				TestTrue(FString::Printf(TEXT("名簿の人に「%s」の項目がある"), Key), First->HasField(Key));
			}
		}
	}
	const TSharedPtr<FJsonObject>* QuestLog = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* Quests = nullptr;
	if (TestTrue(TEXT("クエストの項目は対象で、「quests」の並びを持つ"), Root->TryGetObjectField(TEXT("questLog"), QuestLog) && QuestLog && (*QuestLog)->TryGetArrayField(TEXT("quests"), Quests) && Quests))
	{
		TestEqual(TEXT("クエストの数"), Quests->Num(), 3);
	}
	return true;
}

// ================= 往復 =================

// 18.01.01・18.06.01：全項目を保存して読み直すと、何も落ちず、何も変わらない。さらに書いて読み直しても同じ（ワールドなし）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsSvsRoundTripTest, "Evs.Game.Save.Acceptance.RoundTrip", SvsFlags)
bool FEvsSvsRoundTripTest::RunTest(const FString& Parameters)
{
	const FEvsSaveData Data = SvsFullData();
	FString Json;
	FString Error;
	FEvsSaveData Loaded;
	TestTrue(TEXT("保存データを JSON にできる"), EvsSave::ToJson(Data, Json));
	if (!TestTrue(TEXT("読み戻せる"), EvsSave::FromJson(Json, Loaded, Error)))
	{
		return false;
	}
	TestEqual(TEXT("全項目が同じ（名簿・持ち物・お金・クエスト・印・時刻・日・遊んだ時間・位置・号令）"), SvsCanon(Loaded), SvsCanon(Data));
	TestEqual(TEXT("保存した日時が戻る"), Loaded.SavedAt, Data.SavedAt);
	TestEqual(TEXT("主人公のレベル"), Loaded.Roster.Members[0].Level, 42);
	TestEqual(TEXT("所持金"), Loaded.Inventory.Gold, 12345);
	TestEqual(TEXT("同じ品の上限（99 個）が戻る"), EvsInventory::GetCount(Loaded.Inventory, TEXT("antidote")), EvsInventory::MaxStack);
	TestEqual(TEXT("日"), Loaded.DayIndex, 12);
	TestTrue(TEXT("時刻"), FMath::IsNearlyEqual(Loaded.TimeOfDayHours, 17.25, 0.0001));
	TestTrue(TEXT("位置"), Loaded.PlayerLocation.Equals(Data.PlayerLocation, 0.001));
	const FEvsQuestProgress* Waiting = EvsQuest::Find(Loaded.QuestLog, FName(TEXT("q_wait")));
	TestTrue(TEXT("報告待ちのクエストが、数ごと戻る"), Waiting && Waiting->State == EEvsQuestState::Completed && Waiting->Count == 3);
	TestTrue(TEXT("進行の印が 3 つ戻る"), Loaded.Flags.Num() == 3 && Loaded.Flags.Contains(FName(TEXT("quest.q_done"))));

	// 読み直したものを書いて、また読み直しても同じ（書くたびに値が崩れていかない）。
	FString Json2;
	FEvsSaveData Loaded2;
	TestTrue(TEXT("読み直したものをもう一度 JSON にできる"), EvsSave::ToJson(Loaded, Json2));
	TestTrue(TEXT("もう一度読み戻せる"), EvsSave::FromJson(Json2, Loaded2, Error));
	TestEqual(TEXT("二度往復しても同じ"), SvsCanon(Loaded2), SvsCanon(Data));
	return true;
}

// 18.01.01・18.06.01：境界。最小の記録、最大の値、多い人数、特殊な文字（ワールドなし）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsSvsBoundaryTest, "Evs.Game.Save.Acceptance.Boundaries", SvsFlags)
bool FEvsSvsBoundaryTest::RunTest(const FString& Parameters)
{
	FString Error;
	auto RoundTrip = [&](const TCHAR* Label, const FEvsSaveData& Data, FEvsSaveData& OutLoaded)
	{
		FString Json;
		const bool bOk = EvsSave::ToJson(Data, Json) && EvsSave::FromJson(Json, OutLoaded, Error);
		TestTrue(FString::Printf(TEXT("%s：保存して読み戻せる"), Label), bOk);
		if (bOk)
		{
			TestEqual(FString::Printf(TEXT("%s：全項目が同じ"), Label), SvsCanon(OutLoaded), SvsCanon(Data));
		}
		return bOk;
	};

	// 最小：主人公だけ・お金 0・品物なし・クエストなし・印なし・遊んだ時間 0・0 時・0 日目。
	{
		FEvsSaveData Min;
		Min.FormatVersion = EvsSave::CurrentFormatVersion;
		Min.TimeOfDayHours = 0.0;
		Min.DayIndex = 0;
		Min.PlayTimeSec = 0.0;
		EvsParty::AddMember(Min.Roster, SvsPerson(1, TEXT("主"), true), Error);
		FEvsSaveData Loaded;
		if (RoundTrip(TEXT("最小の記録"), Min, Loaded))
		{
			TestTrue(TEXT("最小：主人公だけ・お金 0・品物なし・クエストなし・印なし"), Loaded.Roster.Members.Num() == 1 && Loaded.Inventory.Gold == 0 && Loaded.Inventory.Items.Num() == 0
				&& Loaded.QuestLog.Quests.Num() == 0 && Loaded.Flags.Num() == 0);
		}
	}

	// 最大：お金の最大・同じ品 99 個・主人公のレベルと経験値の上限・長い遊んだ時間・遠い日・端の位置・多い印・特殊な文字の名前。
	{
		FEvsSaveData Max = SvsFullData();
		Max.Inventory.Gold = TNumericLimits<int32>::Max();
		Max.Inventory.Items.Reset();
		Max.Inventory.Items.Add(TEXT("potion"), EvsInventory::MaxStack);
		Max.Inventory.Items.Add(TEXT("antidote"), EvsInventory::MaxStack);
		Max.Inventory.Items.Add(TEXT("scroll"), 1);
		Max.Roster.Members[0].Level = EvsGrowth::MaxLevel;
		Max.Roster.Members[0].Exp = EvsGrowth::MaxExp;
		Max.Roster.Members[0].Name = TEXT("ア\"イ\\ウ\nエ");
		Max.PlayTimeSec = 3.6e7;
		Max.DayIndex = 99999;
		Max.TimeOfDayHours = 23.999;
		Max.PlayerLocation = FVector(-123456.789, 0.5, 9876543.25);
		Max.Flags.Reset();
		for (int32 Index = 0; Index < 500; ++Index)
		{
			Max.Flags.Add(FName(*FString::Printf(TEXT("test.flag%d"), Index)));
		}
		FEvsSaveData Loaded;
		if (RoundTrip(TEXT("最大の値"), Max, Loaded))
		{
			TestEqual(TEXT("最大：お金の最大が戻る"), Loaded.Inventory.Gold, TNumericLimits<int32>::Max());
			TestEqual(TEXT("最大：同じ品 99 個が戻る"), EvsInventory::GetCount(Loaded.Inventory, TEXT("potion")), EvsInventory::MaxStack);
			TestEqual(TEXT("最大：特殊な文字の名前が戻る"), Loaded.Roster.Members[0].Name, FString(TEXT("ア\"イ\\ウ\nエ")));
			TestEqual(TEXT("最大：印の数"), Loaded.Flags.Num(), 500);
		}
	}

	// 多い人数：主人公と仲間の 200 人。並びも組も保たれる。
	{
		FEvsSaveData Many;
		Many.FormatVersion = EvsSave::CurrentFormatVersion;
		EvsParty::AddMember(Many.Roster, SvsPerson(1, TEXT("主人公"), true), Error);
		for (int32 Id = 2; Id <= 200; ++Id)
		{
			EvsParty::AddMember(Many.Roster, SvsPerson(Id, FString::Printf(TEXT("仲間%d"), Id), false), Error);
		}
		for (FEvsPartyMember& Member : Many.Roster.Members)
		{
			Member.Squad = 1 + Member.PersonId % 4;
			Member.Level = Member.PersonId % 50;
		}
		FEvsSaveData Loaded;
		if (RoundTrip(TEXT("200 人の名簿"), Many, Loaded))
		{
			TestEqual(TEXT("200 人：人数"), Loaded.Roster.Members.Num(), 200);
			TestTrue(TEXT("200 人：並びの先頭は主人公・最後は 200 番"), Loaded.Roster.Members[0].Protagonist && Loaded.Roster.Members.Last().PersonId == 200);
		}
	}
	return true;
}

// ================= 断る（壊れた・版が合わない記録） =================

// 18.01.03・18.02.03・18.07.03：版の番号が無い・古すぎ・新しすぎる・壊れた・途中で切れた・主人公のいない記録は断り、理由を返し、出力先を変えない。
// 知らない項目が増えていても読める（ワールドなし）。
// 手で書き換えた保存のありえない値は、断らずに範囲へ収めて読み、直したことを警告で 1 回知らせる（利用者の決定 2026-12-06）。正しい保存は 1 つも変えない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsSvsClampTest, "Evs.Game.Save.Acceptance.ClampValues", SvsFlags)
bool FEvsSvsClampTest::RunTest(const FString& Parameters)
{
	FEvsSaveData Good = SvsFullData();
	TestEqual(TEXT("正しい保存では、直す値は 0 件"), EvsSave::ClampValues(Good), 0);
	TestEqual(TEXT("正しい保存は 1 つも変わらない"), SvsCanon(Good), SvsCanon(SvsFullData()));

	FEvsSaveData Bad = SvsFullData();
	Bad.Inventory.Gold = -50;
	Bad.Inventory.Items.Add(TEXT("potion"), 150);	// 99 個を超える
	Bad.Inventory.Items.Add(TEXT("ghost"), 0);		// 0 個の品
	Bad.Inventory.Items.Add(TEXT("minus"), -3);		// 負の品
	Bad.QuestLog.Quests[0].Count = -4;
	Bad.Roster.Members[0].Level = 999;
	Bad.Roster.Members[0].Exp = -1;
	Bad.Roster.Members[1].Rank = 0;
	Bad.Roster.Members[1].PoisonLevel = -2;
	Bad.PlayTimeSec = -10.0;
	Bad.DayIndex = -5;
	FString Json;
	FString Error;
	FEvsSaveData Loaded;
	TestTrue(TEXT("ありえない値を含む保存を JSON にできる"), EvsSave::ToJson(Bad, Json));
	AddExpectedMessage(TEXT("保存データのありえない値を 11 件、範囲へ収めて読みました"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
	TestTrue(FString::Printf(TEXT("断らずに読める（%s）"), *Error), EvsSave::FromJson(Json, Loaded, Error));
	TestEqual(TEXT("負のお金は 0"), Loaded.Inventory.Gold, 0);
	TestEqual(TEXT("99 個を超える品は 99 個"), EvsInventory::GetCount(Loaded.Inventory, TEXT("potion")), EvsInventory::MaxStack);
	TestFalse(TEXT("0 個・負の品は持ち物から消える"), Loaded.Inventory.Items.Contains(TEXT("ghost")) || Loaded.Inventory.Items.Contains(TEXT("minus")));
	TestEqual(TEXT("ほかの品は元のまま"), EvsInventory::GetCount(Loaded.Inventory, TEXT("scroll")), 1);
	TestEqual(TEXT("負のクエストの数は 0"), Loaded.QuestLog.Quests[0].Count, 0);
	TestEqual(TEXT("レベルは 200 まで"), Loaded.Roster.Members[0].Level, EvsGrowth::MaxLevel);
	TestEqual(TEXT("負の経験値は 0"), Loaded.Roster.Members[0].Exp, 0);
	TestEqual(TEXT("階級は 1 から"), Loaded.Roster.Members[1].Rank, 1);
	TestEqual(TEXT("負の毒の重さは 0"), Loaded.Roster.Members[1].PoisonLevel, 0);
	TestEqual(TEXT("負の遊んだ時間は 0"), Loaded.PlayTimeSec, 0.0);
	TestEqual(TEXT("負の日は 0"), Loaded.DayIndex, 0);
	TestEqual(TEXT("直したあとは、もう直す値が無い"), EvsSave::ClampValues(Loaded), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsSvsRejectTest, "Evs.Game.Save.Acceptance.Rejects", SvsFlags)
bool FEvsSvsRejectTest::RunTest(const FString& Parameters)
{
	FString Good;
	EvsSave::ToJson(SvsFullData(), Good);
	auto WithVersion = [](int32 Version)
	{
		FEvsSaveData Data = SvsFullData();
		Data.FormatVersion = Version;
		FString Json;
		EvsSave::ToJson(Data, Json);
		return Json;
	};

	// 壊れた文を読ませると、エンジンの変換処理が警告を出す（3 回：壊れた・空・途中で切れた）。想定どおりなので、失敗や警告に数えない。
	AddExpectedMessage(TEXT("Unable to parse"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 3, false);
	auto Rejects = [&](const TCHAR* Label, const FString& Json, const TCHAR* ReasonPart)
	{
		FEvsSaveData Out;
		Out.PlayTimeSec = 42.0;	// 目印：断ったら、出力先は変わらない
		Out.DayIndex = 7;
		FString Error;
		TestFalse(FString::Printf(TEXT("%s：断る"), Label), EvsSave::FromJson(Json, Out, Error));
		TestFalse(FString::Printf(TEXT("%s：理由が返る"), Label), Error.IsEmpty());
		if (ReasonPart)
		{
			TestTrue(FString::Printf(TEXT("%s：理由に「%s」が出る（%s）"), Label, ReasonPart, *Error), Error.Contains(ReasonPart));
		}
		TestTrue(FString::Printf(TEXT("%s：出力先を変えない"), Label), Out.PlayTimeSec == 42.0 && Out.DayIndex == 7 && Out.Roster.Members.Num() == 0);
	};
	Rejects(TEXT("壊れた文"), TEXT("{ これは JSON ではない"), TEXT("解釈できません"));
	Rejects(TEXT("空の文"), FString(), TEXT("解釈できません"));
	Rejects(TEXT("途中で切れた文"), Good.Left(Good.Len() / 2), TEXT("解釈できません"));
	Rejects(TEXT("空の対象（版の番号が無い）"), TEXT("{}"), TEXT("版の番号"));
	Rejects(TEXT("版の番号 0"), WithVersion(0), TEXT("版の番号"));
	Rejects(TEXT("版の番号が負"), WithVersion(-1), TEXT("版の番号"));
	Rejects(TEXT("新しすぎる版（次の版）"), WithVersion(EvsSave::CurrentFormatVersion + 1), TEXT("新しい"));
	Rejects(TEXT("新しすぎる版（ずっと先）"), WithVersion(EvsSave::CurrentFormatVersion + 1000), TEXT("新しい"));
	Rejects(TEXT("版の番号だけで名簿が無い"), TEXT("{ \"formatVersion\": 1 }"), TEXT("主人公"));
	{
		FEvsSaveData NoHero = SvsFullData();
		NoHero.Roster.Members.RemoveAt(0);
		FString Json;
		EvsSave::ToJson(NoHero, Json);
		Rejects(TEXT("主人公のいない名簿"), Json, TEXT("主人公"));
	}

	// 対照：同じ作りの正しい記録は読める。知らない項目が増えていても読める（先の版が足した項目を無視する）。
	FEvsSaveData Out;
	FString Error;
	TestTrue(TEXT("対照：正しい記録は読める"), EvsSave::FromJson(Good, Out, Error));
	FString Extra = Good;
	const int32 Brace = Extra.Find(TEXT("{"));
	if (TestTrue(TEXT("書いた文は { で始まる"), Brace != INDEX_NONE))
	{
		Extra.InsertAt(Brace + 1, TEXT("\"unknownFutureField\": 5,"));
		FEvsSaveData Loaded;
		TestTrue(TEXT("知らない項目が増えていても読める"), EvsSave::FromJson(Extra, Loaded, Error));
		TestEqual(TEXT("知らない項目は無視され、ほかは同じ"), SvsCanon(Loaded), SvsCanon(SvsFullData()));
	}
	return true;
}

// ================= 枠ごとの独立・自動の枠・再記録 =================

// 18.01.01・18.03.02：枠 1〜3 と自動の枠は別々のファイル。1 つに記録しても、ほかの枠のファイルは 1 バイトも変わらない。
// 同じ枠への再記録は最後のものが残る。自動の記録を重ねても手の枠は変わらず、自動の枠は最後のものが残る。書きかけは残らない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsSvsSlotsTest, "Evs.Game.Save.Acceptance.Slots", SvsFlags)
bool FEvsSvsSlotsTest::RunTest(const FString& Parameters)
{
	FSvsRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	FString Message;
	FString Canon[EvsSave::SlotCount];
	FString Files[EvsSave::SlotCount];

	// 4 つの枠へ、別々の状態を記録する（1〜3 は手で、4 つ目は自動の記録）。
	for (int32 Index = 0; Index < EvsSave::SlotCount; ++Index)
	{
		Rig.Apply(Index + 1);
		const bool bSaved = Index == EvsSave::AutoSlotIndex ? Rig.GameMode->AutoSave(TEXT("試験")) : Rig.GameMode->SaveToSlotIndex(Index, Message);
		TestTrue(FString::Printf(TEXT("枠 %d に記録できる（%s）"), Index, *Message), bSaved);
		Canon[Index] = Rig.Canon();
		Files[Index] = SvsRead(SvsPath(Index));
		TestTrue(FString::Printf(TEXT("枠 %d のファイルができ、書きかけが残らない"), Index), FPaths::FileExists(SvsPath(Index)) && !FPaths::FileExists(SvsPath(Index) + TEXT(".tmp")));
		TestTrue(FString::Printf(TEXT("枠 %d の存在が分かる"), Index), Rig.Save->DoesSlotExist(UEvsSaveSubsystem::SlotName(Index)));
	}
	TestTrue(TEXT("どれかの枠に記録がある"), Rig.Save->AnySlotExists());
	for (int32 A = 0; A < EvsSave::SlotCount; ++A)
	{
		for (int32 B = A + 1; B < EvsSave::SlotCount; ++B)
		{
			TestTrue(FString::Printf(TEXT("枠 %d と枠 %d は別の中身"), A, B), Files[A] != Files[B]);
		}
	}

	// 枠の要約：主人公のレベルは、記録したときの状態（Apply の V に応じて 10 + V）。
	for (int32 Index = 0; Index < EvsSave::SlotCount; ++Index)
	{
		const FEvsSaveSummary Summary = Rig.Save->ReadSummary(UEvsSaveSubsystem::SlotName(Index));
		TestTrue(FString::Printf(TEXT("枠 %d の要約が読める"), Index), Summary.bExists && Summary.bReadable);
		TestEqual(FString::Printf(TEXT("枠 %d の要約の主人公のレベル"), Index), Summary.HeroLevel, 10 + Index + 1);
		TestTrue(FString::Printf(TEXT("枠 %d の要約の遊んだ時間"), Index), FMath::IsNearlyEqual(Summary.PlayTimeSec, 1000.0 * (Index + 1) + 0.5, 0.001));
		TestTrue(FString::Printf(TEXT("枠 %d の要約に日時と主人公の名前がある"), Index), !Summary.SavedAt.IsEmpty() && !Summary.HeroName.IsEmpty());
	}

	// 別の状態にしてから、各枠を読むと、それぞれ記録したときの状態に戻る。
	for (int32 Index = 0; Index < EvsSave::SlotCount; ++Index)
	{
		Rig.Apply(9);
		TestTrue(FString::Printf(TEXT("枠 %d を読み込める（%s）"), Index, *Message), Rig.GameMode->LoadFromSlotIndex(Index, Message));
		TestEqual(FString::Printf(TEXT("枠 %d の読み込みで、記録したときの状態に戻る"), Index), Rig.Canon(), Canon[Index]);
		TestTrue(FString::Printf(TEXT("枠 %d の知らせ（%s）"), Index, *Message), Index == EvsSave::AutoSlotIndex ? Message.Contains(TEXT("自動")) : Message.Contains(TEXT("の記録から始めます")));
		TestEqual(FString::Printf(TEXT("枠 %d は読み込んでも書き換わらない"), Index), SvsRead(SvsPath(Index)), Files[Index]);
	}

	// 枠 2（番号 1）だけに、もう一度記録する。ほかの 3 つのファイルは変わらない。最後の記録が残る。
	Rig.Apply(5);
	TestTrue(FString::Printf(TEXT("枠 2 へ記録し直せる（%s）"), *Message), Rig.GameMode->SaveToSlotIndex(1, Message));
	const FString Canon5 = Rig.Canon();
	TestTrue(TEXT("枠 1・枠 3・自動の枠のファイルは変わらない"), SvsRead(SvsPath(0)) == Files[0] && SvsRead(SvsPath(2)) == Files[2] && SvsRead(SvsPath(3)) == Files[3]);
	TestTrue(TEXT("枠 2 のファイルは新しい中身になる"), SvsRead(SvsPath(1)) != Files[1]);
	TestFalse(TEXT("記録し直しても、書きかけが残らない"), FPaths::FileExists(SvsPath(1) + TEXT(".tmp")));
	Rig.Apply(9);
	TestTrue(TEXT("枠 2 を読める"), Rig.GameMode->LoadFromSlotIndex(1, Message));
	TestEqual(TEXT("枠 2 は、最後に記録した状態（前の記録ではない）"), Rig.Canon(), Canon5);
	TestTrue(TEXT("枠 1 は、最初の記録のまま読める"), Rig.GameMode->LoadFromSlotIndex(0, Message));
	TestEqual(TEXT("枠 1 の状態"), Rig.Canon(), Canon[0]);

	// 自動の記録を 2 回重ねる：手の枠のファイルは変わらず、自動の枠は最後の記録が残る。
	const FString ManualBefore0 = SvsRead(SvsPath(0));
	const FString ManualBefore1 = SvsRead(SvsPath(1));
	const FString ManualBefore2 = SvsRead(SvsPath(2));
	Rig.Apply(6);
	TestTrue(TEXT("自動の記録ができる（1 回目）"), Rig.GameMode->AutoSave(TEXT("試験の 1 回目")));
	Rig.Apply(7);
	TestTrue(TEXT("自動の記録ができる（2 回目）"), Rig.GameMode->AutoSave(TEXT("試験の 2 回目")));
	const FString Canon7 = Rig.Canon();
	TestTrue(TEXT("自動の記録を重ねても、手の枠 3 つのファイルは変わらない"), SvsRead(SvsPath(0)) == ManualBefore0 && SvsRead(SvsPath(1)) == ManualBefore1 && SvsRead(SvsPath(2)) == ManualBefore2);
	TestFalse(TEXT("自動の枠の書きかけが残らない"), FPaths::FileExists(SvsPath(3) + TEXT(".tmp")));
	Rig.Apply(9);
	TestTrue(TEXT("自動の枠を読める"), Rig.GameMode->LoadFromSlotIndex(EvsSave::AutoSlotIndex, Message));
	TestEqual(TEXT("自動の枠は、最後の自動の記録の状態"), Rig.Canon(), Canon7);

	Rig.Close(*this);
	return true;
}

// ================= 読み込みの失敗 =================

// 18.02.03・18.01.03：空の枠・範囲の外の枠・壊れた記録・新しすぎる記録・版の番号が無い記録を読もうとしても、理由を出して何も変えない。
// 読めない記録は消さずに残し、要約で「ある・読めない」と分かる。ほかの枠は読める。壊れた枠へは、あらためて記録できる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsSvsLoadFailureTest, "Evs.Game.Save.Acceptance.LoadFailure", SvsFlags)
bool FEvsSvsLoadFailureTest::RunTest(const FString& Parameters)
{
	FSvsRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	// 壊れた記録を読むと、エンジンの変換処理が警告を出す（読み込みで 1 回、要約で 1 回）。想定どおりなので、失敗や警告に数えない。
	AddExpectedMessage(TEXT("Unable to parse"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2, false);

	Rig.Apply(1);
	const FString Before = Rig.Canon();
	const int32 AlliesBefore = Rig.Units->GetAliveCount(EEvsTeam::Ally);
	FString Message;

	// 空の枠：4 つとも、読めず、何も変わらず、ファイルも作られない。
	TestFalse(TEXT("記録が 1 つも無い"), Rig.Save->AnySlotExists());
	for (int32 Index = 0; Index < EvsSave::SlotCount; ++Index)
	{
		TestFalse(FString::Printf(TEXT("空の枠 %d は読み込めない"), Index), Rig.GameMode->LoadFromSlotIndex(Index, Message));
		TestTrue(FString::Printf(TEXT("空の枠 %d：理由が出る（%s）"), Index, *Message), Message.Contains(TEXT("読み込めませんでした")) && Message.Contains(TEXT("ありません")));
		TestEqual(FString::Printf(TEXT("空の枠 %d：状態は変わらない"), Index), Rig.Canon(), Before);
		TestFalse(FString::Printf(TEXT("空の枠 %d：読もうとしてもファイルは作られない"), Index), FPaths::FileExists(SvsPath(Index)));
		TestFalse(FString::Printf(TEXT("空の枠 %d：要約は「無い」"), Index), Rig.Save->ReadSummary(UEvsSaveSubsystem::SlotName(Index)).bExists);
	}
	TestEqual(TEXT("空の枠を読もうとしても、人物は出し直されない"), Rig.Units->GetAliveCount(EEvsTeam::Ally), AlliesBefore);

	// 範囲の外の枠：読めず、記録もできず、ファイルも作られない。
	const int32 BadIndexes[] = { -1, EvsSave::SlotCount, 100 };
	for (const int32 Index : BadIndexes)
	{
		TestFalse(FString::Printf(TEXT("枠 %d（範囲の外）は読み込めない"), Index), Rig.GameMode->LoadFromSlotIndex(Index, Message));
		TestTrue(FString::Printf(TEXT("枠 %d：理由が出る（%s）"), Index, *Message), Message.Contains(TEXT("枠がありません")));
		TestFalse(FString::Printf(TEXT("枠 %d（範囲の外）には記録できない"), Index), Rig.GameMode->SaveToSlotIndex(Index, Message));
		TestTrue(FString::Printf(TEXT("枠 %d：記録できない理由が出る（%s）"), Index, *Message), Message.Contains(TEXT("枠がありません")));
	}
	TestFalse(TEXT("範囲の外の枠を使おうとしても、記録は 1 つもできない"), Rig.Save->AnySlotExists());
	TestEqual(TEXT("範囲の外の枠を使おうとしても、状態は変わらない"), Rig.Canon(), Before);

	// 壊れた記録（枠 2）・新しすぎる記録（枠 3）・版の番号が無い記録（自動の枠）を置く。
	const FString Corrupt = TEXT("{ これは JSON ではない");
	FEvsSaveData FutureData = Rig.Collect();
	FutureData.FormatVersion = EvsSave::CurrentFormatVersion + 1;
	FString Future;
	EvsSave::ToJson(FutureData, Future);
	const FString NoVersion = TEXT("{}");
	TestTrue(TEXT("試験の記録を置ける"), SvsWrite(SvsPath(1), Corrupt) && SvsWrite(SvsPath(2), Future) && SvsWrite(SvsPath(3), NoVersion));

	struct FCase
	{
		int32 Index;
		const TCHAR* Label;
		const TCHAR* Reason;
		const FString* Content;
	};
	const FCase Cases[] = {
		{ 1, TEXT("壊れた記録"), TEXT("解釈できません"), &Corrupt },
		{ 2, TEXT("新しすぎる記録"), TEXT("新しい"), &Future },
		{ 3, TEXT("版の番号が無い記録"), TEXT("版の番号"), &NoVersion },
	};
	for (const FCase& Case : Cases)
	{
		TestFalse(FString::Printf(TEXT("%s：読み込めない"), Case.Label), Rig.GameMode->LoadFromSlotIndex(Case.Index, Message));
		TestTrue(FString::Printf(TEXT("%s：理由が出る（%s）"), Case.Label, *Message), Message.Contains(TEXT("読み込めませんでした")) && Message.Contains(Case.Reason));
		TestEqual(FString::Printf(TEXT("%s：状態は変わらない（部分的にも戻らない）"), Case.Label), Rig.Canon(), Before);
		TestEqual(FString::Printf(TEXT("%s：人物は出し直されない"), Case.Label), Rig.Units->GetAliveCount(EEvsTeam::Ally), AlliesBefore);
		TestEqual(FString::Printf(TEXT("%s：記録は消されず、書き換えもされない"), Case.Label), SvsRead(SvsPath(Case.Index)), *Case.Content);
	}
	// 要約は、壊れた記録だけ 1 回見る（警告 1 回）。ほかの 2 つは文として読めるので警告は出ない。
	const FEvsSaveSummary CorruptSummary = Rig.Save->ReadSummary(UEvsSaveSubsystem::SlotName(1));
	TestTrue(TEXT("壊れた記録の要約：ある・読めない"), CorruptSummary.bExists && !CorruptSummary.bReadable);
	const FEvsSaveSummary FutureSummary = Rig.Save->ReadSummary(UEvsSaveSubsystem::SlotName(2));
	TestTrue(TEXT("新しすぎる記録の要約：ある・読めない"), FutureSummary.bExists && !FutureSummary.bReadable);
	const FEvsSaveSummary NoVersionSummary = Rig.Save->ReadSummary(UEvsSaveSubsystem::SlotName(3));
	TestTrue(TEXT("版の番号が無い記録の要約：ある・読めない"), NoVersionSummary.bExists && !NoVersionSummary.bReadable);
	TestTrue(TEXT("読めない記録があっても、記録がある扱いになる"), Rig.Save->AnySlotExists());

	// 読めない記録があっても、正しい記録の枠は読める。
	Rig.Apply(2);
	TestTrue(FString::Printf(TEXT("枠 1 へ記録できる（%s）"), *Message), Rig.GameMode->SaveToSlotIndex(0, Message));
	const FString Canon2 = Rig.Canon();
	Rig.Apply(3);
	TestTrue(FString::Printf(TEXT("読めない枠が並んでいても、枠 1 は読み込める（%s）"), *Message), Rig.GameMode->LoadFromSlotIndex(0, Message));
	TestEqual(TEXT("枠 1 を読むと、記録したときの状態"), Rig.Canon(), Canon2);
	const FEvsSaveSummary GoodSummary = Rig.Save->ReadSummary(UEvsSaveSubsystem::SlotName(0));
	TestTrue(TEXT("正しい枠の要約は読める（主人公のレベル 12・遊んだ時間 2000.5）"), GoodSummary.bExists && GoodSummary.bReadable && GoodSummary.HeroLevel == 12 && FMath::IsNearlyEqual(GoodSummary.PlayTimeSec, 2000.5, 0.001));

	// 壊れた枠へ、あらためて記録すると、読める枠になる。
	Rig.Apply(4);
	TestTrue(FString::Printf(TEXT("壊れた枠 2 へ記録し直せる（%s）"), *Message), Rig.GameMode->SaveToSlotIndex(1, Message));
	const FString Canon4 = Rig.Canon();
	TestTrue(TEXT("記録し直した枠 2 の要約は読める"), Rig.Save->ReadSummary(UEvsSaveSubsystem::SlotName(1)).bReadable);
	Rig.Apply(9);
	TestTrue(TEXT("記録し直した枠 2 を読み込める"), Rig.GameMode->LoadFromSlotIndex(1, Message));
	TestEqual(TEXT("記録し直した枠 2 の状態"), Rig.Canon(), Canon4);
	TestEqual(TEXT("新しすぎる記録（枠 3）は、そのまま残っている"), SvsRead(SvsPath(2)), Future);

	Rig.Close(*this);
	return true;
}

// ================= ゲームの中での往復・範囲の外の値・書き込みの失敗 =================

// 18.02.02・18.06.01：ゲームの中で記録して読み込むと、名簿・持ち物・お金・印・クエスト・遊んだ時間・時刻・日・号令が戻る。
// 記録の文（ファイル）に位置と日時が入る。同じ記録を続けて読んでも同じ。範囲の外の時刻と日は、範囲へ収めて読む。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsSvsWorldRoundTripTest, "Evs.Game.Save.Acceptance.WorldRoundTrip", SvsFlags)
bool FEvsSvsWorldRoundTripTest::RunTest(const FString& Parameters)
{
	FSvsRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	FString Message;
	const bool bNoLeaderActor = Rig.Units->GetLeaderActor() == nullptr;
	const FVector Location(1500.0, -2500.0, 120.0);
	Rig.Apply(3);
	Rig.Units->SetLeaderLocation(Location);
	TestTrue(FString::Printf(TEXT("記録できる（%s）"), *Message), Rig.GameMode->SaveToSlotIndex(0, Message));
	const FEvsSaveData Expected = Rig.Collect();
	const FString ExpectedCanon = SvsCanon(Expected);

	// 記録の文（ファイル）の中身：外から読んでも、ゲームの状態と同じ。位置と日時が入る。
	FEvsSaveData File;
	FString Error;
	if (TestTrue(TEXT("記録のファイルを読める"), EvsSave::FromJson(SvsRead(SvsPath(0)), File, Error)))
	{
		const FVector FileLocation = File.PlayerLocation;
		if (bNoLeaderActor)
		{
			TestTrue(TEXT("ファイルの位置は、主人公の位置"), FileLocation.Equals(Location, 0.01));
		}
		File.PlayerLocation = FVector::ZeroVector;
		TestEqual(TEXT("ファイルの中身は、記録のときのゲームの状態と同じ"), SvsCanon(File), ExpectedCanon);
		FDateTime SavedAt;
		TestTrue(TEXT("ファイルの日時は ISO 8601 として読める"), FDateTime::ParseIso8601(*File.SavedAt, SavedAt));
		const FEvsSaveSummary Summary = EvsSave::Summarize(File);
		TestTrue(TEXT("要約：主人公の名前とレベル"), Summary.HeroLevel == 13 && Summary.HeroName == EvsParty::FindProtagonist(Rig.Party->GetRoster())->Name);
	}

	// 別の状態にしてから読む：戻る。続けてもう一度読んでも同じ。
	Rig.Apply(8);
	TestTrue(TEXT("状態を変えると、記録のときと違う"), Rig.Canon() != ExpectedCanon);
	TestTrue(FString::Printf(TEXT("読み込める（%s）"), *Message), Rig.GameMode->LoadFromSlotIndex(0, Message));
	TestEqual(TEXT("読み込むと、記録したときの状態に戻る"), Rig.Canon(), ExpectedCanon);
	TestEqual(TEXT("全体の号令が戻る"), Rig.Units->GetPartyOrder(), Expected.PartyOrder);
	TestTrue(TEXT("もう一度読み込める"), Rig.GameMode->LoadFromSlotIndex(0, Message));
	TestEqual(TEXT("同じ記録を続けて読んでも、同じ状態（名簿・持ち物が増えも減りもしない）"), Rig.Canon(), ExpectedCanon);
	TestEqual(TEXT("読み込んでも、記録のファイルは書き換わらない（要約が変わらない）"), Rig.Save->ReadSummary(UEvsSaveSubsystem::SlotName(0)).HeroLevel, 13);

	// 範囲の外の時刻と日（手で書き換えた記録）：時刻は 0〜24 時の中、日は 0 以上へ収めて読む。
	FEvsSaveData Odd = Rig.Collect();
	Odd.TimeOfDayHours = 30.0;
	Odd.DayIndex = -5;
	FString OddJson;
	EvsSave::ToJson(Odd, OddJson);
	TestTrue(TEXT("範囲の外の値の記録を置ける"), SvsWrite(SvsPath(1), OddJson));
	// 負の日は、読み込みで範囲へ収めて警告を 1 回出す（保存のありえない値は範囲へ収めて読む。利用者の決定 2026-12-06）。
	AddExpectedMessage(TEXT("保存データのありえない値を 1 件、範囲へ収めて読みました"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
	TestTrue(FString::Printf(TEXT("範囲の外の時刻と日の記録も読める（%s）"), *Message), Rig.GameMode->LoadFromSlotIndex(1, Message));
	TestTrue(TEXT("時刻は 0 以上 24 未満に収まる"), Rig.Progress->TimeOfDayHours >= 0.0 && Rig.Progress->TimeOfDayHours < 24.0);
	TestTrue(TEXT("日は 0 以上に収まる"), Rig.Progress->DayIndex >= 0);

	Rig.Close(*this);
	return true;
}

// 18.01.02・18.01.03：書き込みに失敗しても、前の正しい記録は壊れず、失敗が知らされる。直せば、また記録できる。
// 失敗のさせ方：書きかけのファイルの場所に、同じ名前のフォルダーを置く（書けなくなる）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsSvsWriteFailureTest, "Evs.Game.Save.Acceptance.WriteFailure", SvsFlags)
bool FEvsSvsWriteFailureTest::RunTest(const FString& Parameters)
{
	FSvsRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	FString Message;
	Rig.Apply(1);
	TestTrue(FString::Printf(TEXT("記録できる（%s）"), *Message), Rig.GameMode->SaveToSlotIndex(0, Message));
	const FString Canon1 = Rig.Canon();
	const FString File1 = SvsRead(SvsPath(0));

	const FString BlockPath = SvsPath(0) + TEXT(".tmp");
	IFileManager::Get().MakeDirectory(*BlockPath, true);
	Rig.Apply(2);
	TestFalse(TEXT("書けない状態では、記録に失敗する"), Rig.GameMode->SaveToSlotIndex(0, Message));
	TestTrue(FString::Printf(TEXT("失敗が知らされる（%s）"), *Message), Message.Contains(TEXT("記録できませんでした")));
	TestEqual(TEXT("失敗しても、前の記録のファイルは 1 バイトも変わらない"), SvsRead(SvsPath(0)), File1);
	Rig.Apply(9);
	TestTrue(TEXT("失敗した後も、前の記録を読める"), Rig.GameMode->LoadFromSlotIndex(0, Message));
	TestEqual(TEXT("前の記録の状態に戻る"), Rig.Canon(), Canon1);

	IFileManager::Get().DeleteDirectory(*BlockPath, false, true);
	Rig.Apply(2);
	TestTrue(FString::Printf(TEXT("書ける状態に戻せば、記録できる（%s）"), *Message), Rig.GameMode->SaveToSlotIndex(0, Message));
	const FString Canon2 = Rig.Canon();
	Rig.Apply(9);
	TestTrue(TEXT("記録し直したものを読める"), Rig.GameMode->LoadFromSlotIndex(0, Message));
	TestEqual(TEXT("記録し直した状態"), Rig.Canon(), Canon2);
	TestFalse(TEXT("書きかけが残らない"), FPaths::FileExists(BlockPath));

	Rig.Close(*this);
	return true;
}

// 記録の位置の直し（DEC-348(2)）：入れない所なら、近く、だめなら笛に記録した町へ。入れる所は動かさない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsSvsLoadPlacementTest, "Evs.Game.Save.Acceptance.LoadPlacement", SvsFlags)
bool FEvsSvsLoadPlacementTest::RunTest(const FString& Parameters)
{
	FSvsRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	AddExpectedMessagePlain(TEXT("移す先の町が分かりません"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
	UEvsGroundSubsystem* Ground = Rig.World->GetSubsystem<UEvsGroundSubsystem>();
	auto Reload = [&](const FVector& Cm)
	{
		FString Message;
		Rig.Units->SetLeaderLocation(Cm);
		TestTrue(TEXT("記録できる"), Rig.GameMode->SaveToSlotIndex(0, Message));
		Rig.Units->SetLeaderLocation(FVector(77700.0, 77700.0, 0.0));
		TestTrue(TEXT("読み込める"), Rig.GameMode->LoadFromSlotIndex(0, Message));
		return FVector(Rig.Units->GetLeaderLocation());
	};
	// 試しの世界の地面は平らでないので、記録する高さは地面に合わせる。
	const FVector Plain(30000.0, -30000.0, Ground->GetGroundZ(30000.0, -30000.0) + 50.0);
	TestTrue(TEXT("ふつうの位置は、高さも含めて変わらない"), Reload(Plain).Equals(Plain, 1.0));
	FVector2D TalkerM;
	if (TestTrue(TEXT("話す人がいる"), Rig.GameMode->GetTalkerLocationM(TEXT("talker_a"), TalkerM)))
	{
		const FVector2D BesideCm(TalkerM.X * 100.0 + 120.0, TalkerM.Y * 100.0);
		const FVector Beside(BesideCm, Ground->GetGroundZ(BesideCm.X, BesideCm.Y));
		TestFalse(TEXT("人のそばは、降りる所には選ばない"), Rig.GameMode->IsLandingFree(FVector2D(Beside) * 0.01));
		TestTrue(TEXT("人のそばで残した記録は動かさない"), Reload(Beside).Equals(Beside, 1.0));
	}

	// 倒木・大岩の列のそば。
	Ground->SetBarrierSegments({ FVector2D(300.0, -350.0), FVector2D(300.0, -250.0) });
	const FVector ByLog(30050.0, -30000.0, 0.0);
	const FVector OffLog = Reload(ByLog);
	TestTrue(FString::Printf(TEXT("列のそばの記録は、列から離れた近くへ直る（%s）"), *OffLog.ToCompactString()),
		!Ground->IsNearBarrier(OffLog.X, OffLog.Y) && FVector::Dist2D(ByLog, OffLog) <= EvsSave::RelocateRadiusM * 100.0 + 1.0);
	Ground->SetBarrierSegments({});

	// 中央の約 1km 四方が湖の世界。
	using C = EEvsTerrainClass;
	FEvsTerrainMask Mask;
	Mask.Init(64, 64, C::Plain);
	for (int32 Y = 24; Y < 40; ++Y)
	{
		for (int32 X = 24; X < 40; ++X)
		{
			Mask.Set(X, Y, C::Lake);
		}
	}
	FEvsMaskTerrainSettings Settings;
	Settings.Seed = 5;
	Settings.NoiseAmplitudeM = 0.0;
	Settings.WarpAmplitudeM = 0.0;
	FEvsTerrainSettings TerrainSettings;
	Ground->SetSampler(MakeShared<const FEvsTerrainSampler, ESPMode::ThreadSafe>(TerrainSettings, TArray<FEvsMountainDef>(), EvsMapImport::MakeMaskTerrain(Mask, 4032.0, Settings)));
	double ShoreY = 0.0;
	while (ShoreY < 100000.0 && Ground->IsDeepWaterAt(0.0, ShoreY))
	{
		ShoreY += 100.0;
	}
	const FVector Wet(0.0, ShoreY - 1000.0, 0.0);
	const FVector Dry = Reload(Wet);
	TestTrue(TEXT("岸の近くの水の中は、水でない所へ直る"), Ground->IsDeepWaterAt(Wet.X, Wet.Y) && !Ground->IsDeepWaterAt(Dry.X, Dry.Y));
	TestTrue(FString::Printf(TEXT("元の位置から 30m 以内（%.0fcm）"), FVector::Dist2D(Wet, Dry)), FVector::Dist2D(Wet, Dry) <= EvsSave::RelocateRadiusM * 100.0 + 1.0);
	TestTrue(TEXT("地面の高さに立つ"), FMath::IsNearlyEqual(Dry.Z, Ground->GetGroundZ(Dry.X, Dry.Y), 1.0));

	// 湖の真ん中：近くに立てる所が無い。
	const FVector Middle(0.0, 0.0, 0.0);
	Rig.Progress->SetFlags({});
	TestTrue(TEXT("笛の記録も始めの町も無い世界では、位置を変えない"), Reload(Middle).Equals(Middle, 1.0));
	EvsTravel::FTownSite Town;
	Town.Id = TEXT("svs_town");
	Town.Name = TEXT("試しの町");
	Town.Center = FVector2D(1200.0, 1200.0);
	Town.RadiusM = 50.0;
	Rig.GameMode->SetTravelTowns({ Town });
	TArray<FName> Flags;
	EvsTravel::RecordFlute(Flags, Town.Id);
	Rig.Progress->SetFlags(Flags);
	const FVector2D LandingCm = Rig.GameMode->GetLandingM(Town) * 100.0;
	TestTrue(TEXT("笛に記録した町の、降りる所に立つ"), FVector2D(Reload(Middle)).Equals(LandingCm, 1.0));
	Rig.Close(*this);
	return true;
}

// 章の ID が見つからない記録（DEC-369(8)）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsSvsLoadChapterTest, "Evs.Game.Save.Acceptance.LoadChapterFallback", SvsFlags)
bool FEvsSvsLoadChapterTest::RunTest(const FString& Parameters)
{
	FSvsRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	AddExpectedMessagePlain(TEXT("第 1 章に戻します"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	auto Check = [&](FName Saved, FName Expected)
	{
		FString Message;
		const TArray<FName> Flags = { TEXT("story.svs") };
		Rig.Progress->ChapterId = Saved;
		Rig.Progress->ChapterStep = 2;
		Rig.Progress->SetFlags(Flags);
		TestTrue(TEXT("記録できる"), Rig.GameMode->SaveToSlotIndex(0, Message));
		Rig.Progress->ChapterId = TEXT("ch02");
		Rig.Progress->ChapterStep = 0;
		Rig.Progress->SetFlags({});
		TestTrue(TEXT("読み込める"), Rig.GameMode->LoadFromSlotIndex(0, Message));
		TestEqual(*FString::Printf(TEXT("記録の章「%s」"), *Saved.ToString()), Rig.Progress->ChapterId, Expected);
		TestTrue(TEXT("手順と印は変わらない"), Rig.Progress->ChapterStep == 2 && Rig.Progress->HasFlag(TEXT("story.svs")));
	};
	Check(TEXT("ch99"), TEXT("ch01"));
	Check(TEXT("ch03"), TEXT("ch03"));
	Check(NAME_None, TEXT("ch01"));
	Rig.Close(*this);
	return true;
}

// ================= 記録にあって、いまのデータに無い物 =================

namespace
{
	FEvsPartyMember SvsMember(int32 Id, const TCHAR* Name, FName Type, bool bProtagonist = false)
	{
		FEvsPartyMember Member;
		Member.PersonId = Id;
		Member.Name = Name;
		Member.UnitType = Type;
		Member.Protagonist = bProtagonist;
		return Member;
	}

	TArray<int32> SvsIds(const FEvsPartyRoster& Roster)
	{
		TArray<int32> Ids;
		for (const FEvsPartyMember& Member : Roster.Members)
		{
			Ids.Add(Member.PersonId);
		}
		return Ids;
	}
}

// 06.01.03・18.02.03（DEC-344・348）：無い人物は外す → 残った人の種類が無ければ断る → 無い品を外す、の決まり（ワールドなし）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsSvsFitToDataTest, "Evs.Game.Save.Acceptance.FitToData", SvsFlags)
bool FEvsSvsFitToDataTest::RunTest(const FString& Parameters)
{
	const FName Fighter(TEXT("ally_fighter"));
	const TArray<FEvsPersonDef> People = { SvsPerson(1, TEXT("主人公"), true), SvsPerson(2, TEXT("カルド"), false), SvsPerson(3, TEXT("ミレイ"), false) };
	TArray<FEvsUnitTypeDef> Types;
	Types.AddDefaulted_GetRef().Id = TEXT("hero");
	Types.AddDefaulted_GetRef().Id = Fighter;
	TArray<FEvsItemDef> Items;
	Items.AddDefaulted_GetRef().Id = TEXT("potion");
	Items.AddDefaulted_GetRef().Id = TEXT("sword_a");
	Items.AddDefaulted_GetRef().Id = TEXT("shield_a");

	FEvsSaveData Good;
	Good.Roster.Members = { SvsMember(1, TEXT("主人公"), TEXT("hero"), true), SvsMember(2, TEXT("カルド"), Fighter), SvsMember(3, TEXT("ミレイ"), Fighter) };
	Good.Roster.Members[1].Squad = 3;
	Good.Roster.Members[1].Weapon = TEXT("sword_a");
	Good.Inventory.Gold = 50;
	Good.Inventory.Items.Add(TEXT("potion"), 5);

	EvsSave::FDataFix Fix;
	FString Error;
	{
		FEvsSaveData Data = Good;
		TestTrue(TEXT("全部がデータにある記録は読める"), EvsSave::FitToData(Data, People, Types, Items, Fix, Error));
		TestEqual(TEXT("全部がデータにある記録は、何も変わらない"), SvsCanon(Data), SvsCanon(Good));
		TestTrue(TEXT("直した物は無い"), Fix.RemovedPeople.Num() == 0 && Fix.UnknownItems.Num() == 0 && Fix.RemovedItemCount == 0 && Fix.LostGearCount == 0);
	}
	{
		// 無い人は種類も無いことが多い。種類を理由に、記録の全部を断らない。
		FEvsSaveData Data = Good;
		FEvsPartyMember Gone = SvsMember(900, TEXT("消えた人"), TEXT("no_such_type"));
		Gone.Weapon = TEXT("sword_a");
		Gone.Shield = TEXT("shield_a");
		Gone.Armor = TEXT("ghost_armor");
		Data.Roster.Members.Insert(Gone, 1);
		TestTrue(TEXT("データに無い人がいる記録も読める"), EvsSave::FitToData(Data, People, Types, Items, Fix, Error));
		TestTrue(TEXT("無い人だけが外れ、ほかの人の並びは変わらない"), SvsIds(Data.Roster) == TArray<int32>({ 1, 2, 3 }));
		TestEqual(TEXT("残った人の組は変わらない"), Data.Roster.Members[1].Squad, 3);
		TestTrue(TEXT("外した人の番号と名前が分かる"), Fix.RemovedPeople.Num() == 1 && Fix.RemovedPeople[0].Contains(TEXT("900")) && Fix.RemovedPeople[0].Contains(TEXT("消えた人")));
		TestTrue(TEXT("外した人の装備は持ち物へ戻る"), EvsInventory::GetCount(Data.Inventory, TEXT("sword_a")) == 1 && EvsInventory::GetCount(Data.Inventory, TEXT("shield_a")) == 1);
		TestTrue(TEXT("外した人の、データに無い装備は戻さず、数に入れる"), EvsInventory::GetCount(Data.Inventory, TEXT("ghost_armor")) == 0 && Fix.RemovedItemCount == 1);
		// 二度目は、もう直す物が無い。
		const FString Once = SvsCanon(Data);
		TestTrue(TEXT("直した記録は、もう一度確かめても読める"), EvsSave::FitToData(Data, People, Types, Items, Fix, Error));
		TestTrue(TEXT("二度目は何も変わらない"), SvsCanon(Data) == Once && Fix.RemovedPeople.Num() == 0 && Fix.RemovedItemCount == 0);
	}
	{
		FEvsSaveData Data = Good;
		FEvsPartyMember Gone = SvsMember(900, TEXT("消えた人"), Fighter);
		Gone.Weapon = TEXT("sword_a");
		Data.Roster.Members.Add(Gone);
		Data.Inventory.Items.Add(TEXT("sword_a"), EvsInventory::MaxStack);
		TestTrue(TEXT("持ち物がいっぱいでも読める"), EvsSave::FitToData(Data, People, Types, Items, Fix, Error));
		TestTrue(TEXT("99 個を超えて持たず、戻せなかった数が分かる"), EvsInventory::GetCount(Data.Inventory, TEXT("sword_a")) == EvsInventory::MaxStack && Fix.LostGearCount == 1);
	}
	{
		// 種類が無い人が残るなら断る。先に外せる人や品があっても、記録は 1 つも変えない。
		FEvsSaveData Data = Good;
		Data.Roster.Members[2].UnitType = TEXT("no_such_type");
		Data.Roster.Members.Add(SvsMember(900, TEXT("消えた人"), Fighter));
		Data.Inventory.Items.Add(TEXT("ghost"), 2);
		const FString Before = SvsCanon(Data);
		TestFalse(TEXT("人物の種類が無い記録は断る"), EvsSave::FitToData(Data, People, Types, Items, Fix, Error));
		TestTrue(FString::Printf(TEXT("理由に、人の名前と種類が出る（%s）"), *Error), Error.Contains(TEXT("ミレイ")) && Error.Contains(TEXT("no_such_type")));
		TestEqual(TEXT("断ったら、渡した記録は変わらない"), SvsCanon(Data), Before);
		TestTrue(TEXT("断ったら、直した数も返さない"), Fix.RemovedPeople.Num() == 0 && Fix.RemovedItemCount == 0);
		Data = Good;
		Data.Roster.Members[0].UnitType = NAME_None;
		TestFalse(TEXT("主人公の種類が無い記録も断る"), EvsSave::FitToData(Data, People, Types, Items, Fix, Error));
	}
	{
		FEvsSaveData Data = Good;
		Data.Roster.Members[0].PersonId = 777;
		TestTrue(TEXT("主人公の番号が表に無くても読める"), EvsSave::FitToData(Data, People, Types, Items, Fix, Error));
		TestTrue(TEXT("主人公は外さない"), Data.Roster.Members.Num() == 3 && Data.Roster.Members[0].Protagonist && Fix.RemovedPeople.Num() == 0);
	}
	{
		FEvsSaveData Data = Good;
		Data.Inventory.Items.Add(TEXT("ghost"), 4);
		Data.Roster.Members[1].Weapon = TEXT("ghost");
		Data.Roster.Members[2].Accessory = TEXT("charm");
		TestTrue(TEXT("データに無い品がある記録も読める"), EvsSave::FitToData(Data, People, Types, Items, Fix, Error));
		TestTrue(TEXT("無い品だけが、持ち物から外れる"), Data.Inventory.Items.Num() == 1 && EvsInventory::GetCount(Data.Inventory, TEXT("potion")) == 5 && Data.Inventory.Gold == 50);
		TestTrue(TEXT("身に付けていた無い品は、欄が空になる"), Data.Roster.Members[1].Weapon.IsNone() && Data.Roster.Members[2].Accessory.IsNone());
		TestEqual(TEXT("外した数（持ち物 4・身に付けた 2）"), Fix.RemovedItemCount, 6);
		TestEqual(TEXT("外した品の種類は重ならない"), Fix.UnknownItems.Num(), 2);
	}
	{
		// 表が空（読めていない）なら、確かめない。全部を失わせない。
		FEvsSaveData Data = Good;
		TestTrue(TEXT("表が空なら断らない"), EvsSave::FitToData(Data, {}, {}, {}, Fix, Error));
		TestEqual(TEXT("表が空なら、何も外さない"), SvsCanon(Data), SvsCanon(Good));
		FEvsSaveData Empty;
		TestTrue(TEXT("名簿も持ち物も空の記録で壊れない"), EvsSave::FitToData(Empty, People, Types, Items, Fix, Error));
	}
	return true;
}

// 同じことを、枠のファイルを読んで確かめる：外したら警告が 1 回ずつ出る。断ったら、ゲームの状態も記録のファイルも変わらない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsSvsUnknownDataLoadTest, "Evs.Game.Save.Acceptance.UnknownDataLoad", SvsFlags)
bool FEvsSvsUnknownDataLoadTest::RunTest(const FString& Parameters)
{
	FSvsRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	AddExpectedMessagePlain(TEXT("名簿から外しました（1 人）"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	AddExpectedMessagePlain(TEXT("記録の品がデータに無いので、外しました（3 個）"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

	Rig.Apply(1);
	const FString Clean = Rig.Canon();
	// ふつうに記録したファイルに、データに無い人と品を書き足す。
	FString Json, Message, Error;
	FEvsSaveData Saved;
	TestTrue(TEXT("元の記録ができる"), Rig.GameMode->SaveToSlotIndex(0, Message) && EvsSave::FromJson(SvsRead(SvsPath(0)), Saved, Error));
	Saved.Roster.Members.Add(SvsMember(900, TEXT("消えた人"), TEXT("no_such_type")));
	Saved.Inventory.Items.Add(TEXT("svs_no_such_item"), 3);
	EvsSave::ToJson(Saved, Json);
	TestTrue(TEXT("試験の記録を置ける"), SvsWrite(SvsPath(0), Json));

	Rig.Apply(4);
	TestTrue(FString::Printf(TEXT("データに無い人と品がある記録を読める（%s）"), *Message), Rig.GameMode->LoadFromSlotIndex(0, Message));
	TestEqual(TEXT("無い人と品だけが外れ、ほかは記録したとおり"), Rig.Canon(), Clean);
	TestEqual(TEXT("読んでも、記録のファイルは変わらない"), SvsRead(SvsPath(0)), Json);
	TestEqual(TEXT("外した人は、世界にも出ない"), Rig.GameMode->FindCompanionUnitId(900), 0);
	// 記録し直して読むと、もう警告は出ない（警告の回数は上で 1 回ずつと決めている）。
	TestTrue(TEXT("記録し直せる"), Rig.GameMode->SaveToSlotIndex(0, Message));
	TestTrue(TEXT("記録し直した物を読める"), Rig.GameMode->LoadFromSlotIndex(0, Message));
	TestEqual(TEXT("二度目も同じ状態"), Rig.Canon(), Clean);

	// 名簿に残る人の種類が無い記録は断る。
	FEvsPartyMember* Mate = Saved.Roster.Members.FindByPredicate([](const FEvsPartyMember& M) { return !M.Protagonist && M.PersonId != 900; });
	if (TestNotNull(TEXT("記録に仲間がいる"), Mate))
	{
		Mate->UnitType = TEXT("no_such_type");
		FString Bad;
		EvsSave::ToJson(Saved, Bad);
		TestTrue(TEXT("種類の無い記録を置ける"), SvsWrite(SvsPath(1), Bad));
		Rig.Apply(5);
		const FString Before = Rig.Canon();
		const int32 AlliesBefore = Rig.Units->GetAliveCount(EEvsTeam::Ally);
		TestFalse(TEXT("人物の種類が無い記録は読み込めない"), Rig.GameMode->LoadFromSlotIndex(1, Message));
		TestTrue(FString::Printf(TEXT("理由が出る（%s）"), *Message), Message.Contains(TEXT("読み込めませんでした")) && Message.Contains(TEXT("no_such_type")));
		TestEqual(TEXT("断ったら、状態は変わらない"), Rig.Canon(), Before);
		TestEqual(TEXT("断ったら、人物は出し直されない"), Rig.Units->GetAliveCount(EEvsTeam::Ally), AlliesBefore);
		TestEqual(TEXT("断っても、記録のファイルは変わらない"), SvsRead(SvsPath(1)), Bad);
	}
	Rig.Close(*this);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
