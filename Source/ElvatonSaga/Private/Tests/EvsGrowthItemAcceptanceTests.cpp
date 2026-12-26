// 成長（仕様書 09）と装備・アイテム（仕様書 10）の受入の試験。各節の「受入条件案」のうち、いまの実装（DEC-172・174・213・217・220・221・223・224・227・229）で
// 外から確かめられるものを確かめる。確かめるのは外から見える結果だけ：レベル・経験値・階級、人物の能力、持ち物の数、装備の欄、断った理由。
// 採っていない案（技の習得・熟練度・複数の欄をふさぐ防具・個体 ID のある品・装飾品・付加効果・廃棄と譲渡の操作・神官から札を戻す）は、ここでは確かめない。
// 注意：まとめ読み込みで名前がぶつからないよう、補助の名前には Gi の頭を付ける（ほかの試験ファイルの無名の名前と重ならないように）。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsGameFramework.h"
#include "EvsBattleSubsystem.h"
#include "EvsUnitSubsystem.h"
#include "EvsGroundSubsystem.h"
#include "EvsMapImport.h"
#include "EvsTerrain.h"
#include "HAL/FileManager.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsGiAcceptFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
	constexpr float GiFrameSec = 1.f / 60.f;
	constexpr float GiBigHp = 1000000.f;

	// GameData を読む。読めなければ試験を失敗にして false。
	bool GiLoadMaster(FAutomationTestBase& Test, FEvsMasterData& OutData)
	{
		TArray<FString> Errors;
		const bool bLoaded = OutData.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors);
		for (const FString& Error : Errors)
		{
			Test.AddError(Error);
		}
		return Test.TestTrue(TEXT("GameData を読める"), bLoaded);
	}

	struct FGiSnap
	{
		int32 Level = 0;
		int32 Exp = 0;
		int32 Rank = 0;
		int32 RankExp = 0;
	};

	FGiSnap GiSnap(const FEvsPartyMember& Member)
	{
		FGiSnap Snap;
		Snap.Level = Member.Level;
		Snap.Exp = Member.Exp;
		Snap.Rank = Member.Rank;
		Snap.RankExp = Member.RankExp;
		return Snap;
	}

	bool GiSame(const FGiSnap& A, const FGiSnap& B)
	{
		return A.Level == B.Level && A.Exp == B.Exp && A.Rank == B.Rank && A.RankExp == B.RankExp;
	}

	// 主人公(1)・物語の仲間(2)・神官(3。直接攻撃しない支援役)・傭兵 A(12)・傭兵 B(13) の名簿。
	FEvsPartyRoster GiMakeRoster()
	{
		FEvsPartyRoster Roster;
		FString Error;
		auto Add = [&Roster, &Error](int32 Id, const TCHAR* Name, const TCHAR* Type, bool bHero, bool bMerc)
		{
			FEvsPersonDef Person;
			Person.PersonId = Id;
			Person.Name = Name;
			Person.UnitType = Type;
			Person.Protagonist = bHero;
			EvsParty::AddMember(Roster, Person, Error);
			Roster.Members.Last().bMercenary = bMerc;
		};
		Add(1, TEXT("主人公"), TEXT("hero"), true, false);
		Add(2, TEXT("仲間"), TEXT("comp_zena"), false, false);
		Add(3, TEXT("神官"), TEXT("comp_karon"), false, false);
		Add(12, TEXT("傭兵A"), TEXT("merc_soldier"), false, true);
		Add(13, TEXT("傭兵B"), TEXT("merc_soldier"), false, true);
		return Roster;
	}

	bool GiSameInventory(const FEvsInventoryState& A, const FEvsInventoryState& B)
	{
		if (A.Gold != B.Gold || A.Items.Num() != B.Items.Num())
		{
			return false;
		}
		for (const TPair<FName, int32>& Pair : A.Items)
		{
			const int32* Other = B.Items.Find(Pair.Key);
			if (!Other || *Other != Pair.Value)
			{
				return false;
			}
		}
		return true;
	}

	bool GiSameEquipment(const FEvsPartyMember& A, const FEvsPartyMember& B)
	{
		return A.Weapon == B.Weapon && A.Bow == B.Bow && A.Shield == B.Shield && A.Armor == B.Armor && A.Helmet == B.Helmet;
	}

	// 品の総数：持ち物と、名簿の人が付けている分。付け外し・失敗・読み込みのあとも変わらないこと（二重所有も消滅も無い）。
	int32 GiTotalOwned(const FEvsInventoryState& Inventory, const FEvsPartyRoster& Roster, FName ItemId)
	{
		int32 Total = EvsInventory::GetCount(Inventory, ItemId);
		for (const FEvsPartyMember& Member : Roster.Members)
		{
			for (const FName Equipped : { Member.Weapon, Member.Bow, Member.Shield, Member.Armor, Member.Helmet })
			{
				Total += (Equipped == ItemId) ? 1 : 0;
			}
		}
		return Total;
	}

	bool GiSameStats(const FEvsUnitSpawnParams& A, const FEvsUnitSpawnParams& B)
	{
		return FMath::IsNearlyEqual(A.MaxHp, B.MaxHp) && FMath::IsNearlyEqual(A.Attack, B.Attack) && FMath::IsNearlyEqual(A.Defense, B.Defense)
			&& FMath::IsNearlyEqual(A.Agility, B.Agility) && FMath::IsNearlyEqual(A.MeleeAttack, B.MeleeAttack) && FMath::IsNearlyEqual(A.RangeCm, B.RangeCm);
	}

	// 装備できるかの期待（DEC-174・220・227）：剣は主人公と一般、杖は神官と魔導師、弓は一般、盾・鎧・兜は種類の制限なし。
	// そのうえで、品に持てる職業が書いてあればそれに従う（空なら制限なし）。装備品でない種類は装備できない。
	bool GiExpectedCanEquip(EEvsJob Job, const FEvsItemDef& Item)
	{
		bool bKind = false;
		switch (Item.Kind)
		{
		case EEvsItemKind::Weapon: bKind = Job == EEvsJob::Hero || Job == EEvsJob::Commoner; break;
		case EEvsItemKind::Staff: bKind = Job == EEvsJob::Priest || Job == EEvsJob::Mage; break;
		case EEvsItemKind::Bow: bKind = Job == EEvsJob::Commoner; break;
		case EEvsItemKind::Shield:
		case EEvsItemKind::Armor:
		case EEvsItemKind::Helmet: bKind = true; break;
		default: bKind = false; break;
		}
		return bKind && (Item.Jobs.Num() == 0 || Item.Jobs.Contains(Job));
	}

	// 戦闘の試験の世界（Evs.Game.Battle.Acceptance と同じ作り）。試験の世界には主人公のアクターがいないので、主人公の位置は SetLeaderLocation で決める。
	struct FGiRig
	{
		FTestWorldWrapper Wrapper;
		UWorld* World = nullptr;
		UEvsUnitSubsystem* Units = nullptr;
		UEvsBattleSubsystem* Battle = nullptr;
		UEvsInventorySubsystem* Inventory = nullptr;
		UEvsPartySubsystem* Party = nullptr;
		UEvsProgressSubsystem* Progress = nullptr;
		AEvsGameMode* GameMode = nullptr;
		const UEvsMasterDataSubsystem* Master = nullptr;
		FVector Leader = FVector::ZeroVector;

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
			Units = World->GetSubsystem<UEvsUnitSubsystem>();
			Battle = World->GetSubsystem<UEvsBattleSubsystem>();
			GameMode = World->GetAuthGameMode<AEvsGameMode>();
			UGameInstance* GameInstance = World->GetGameInstance();
			Inventory = GameInstance ? GameInstance->GetSubsystem<UEvsInventorySubsystem>() : nullptr;
			Party = GameInstance ? GameInstance->GetSubsystem<UEvsPartySubsystem>() : nullptr;
			Progress = GameInstance ? GameInstance->GetSubsystem<UEvsProgressSubsystem>() : nullptr;
			Master = GameInstance ? GameInstance->GetSubsystem<UEvsMasterDataSubsystem>() : nullptr;
			const bool bReady = Test.TestNotNull(TEXT("人物の表"), Units) && Test.TestNotNull(TEXT("戦闘"), Battle) && Test.TestNotNull(TEXT("進行役"), GameMode)
				&& Test.TestNotNull(TEXT("持ち物"), Inventory) && Test.TestNotNull(TEXT("名簿"), Party) && Test.TestNotNull(TEXT("進行の印"), Progress)
				&& Test.TestNotNull(TEXT("マスターデータ"), Master);
			if (!bReady)
			{
				Wrapper.ForwardErrorMessages(&Test);
				Wrapper.DestroyTestWorld(true);
				return false;
			}
			Leader = Units->GetLeaderLocation() + FVector(0.0, -100000.0, 0.0);
			Units->SetLeaderLocation(Leader);
			return true;
		}

		void Close(FAutomationTestBase& Test)
		{
			Wrapper.ForwardErrorMessages(&Test);
			Wrapper.DestroyTestWorld(true);
		}

		// 主人公の位置を保ったまま、Sec 秒進める。
		void Tick(float Sec)
		{
			const int32 Frames = FMath::CeilToInt(Sec / GiFrameSec);
			for (int32 Frame = 0; Frame < Frames; ++Frame)
			{
				Units->SetLeaderLocation(Leader);
				Wrapper.TickTestWorld(GiFrameSec);
			}
		}

		// 動かず、攻めもしない敵（Offset は主人公からの距離 cm）。
		int32 SpawnEnemy(int32 TypeIndex, const FVector& Offset, float Hp)
		{
			FEvsUnitSpawnParams Params;
			Params.Team = EEvsTeam::Enemy;
			Params.TypeIndex = TypeIndex;
			Params.Location = Leader + Offset;
			Params.MaxHp = Hp;
			Params.Attack = 0.f;
			Params.SpeedCm = 0.f;
			if (Master->Get().UnitTypes.IsValidIndex(TypeIndex))
			{
				const FEvsUnitTypeDef& T = Master->Get().UnitTypes[TypeIndex];
				Params.AggroCm = T.AggroM * 100.f;
				Params.AggroKeepScale = T.AggroKeepScale;
			}
			return Units->SpawnUnit(Params);
		}

		// 動かず、攻めもしない味方。PersonId を渡すと、倒した敵の経験値の配り先の判定に使われる（名簿の人物）。
		int32 SpawnAlly(int32 TypeIndex, const FVector& Offset, float Hp, int32 PersonId)
		{
			FEvsUnitSpawnParams Params;
			Params.Team = EEvsTeam::Ally;
			Params.TypeIndex = TypeIndex;
			Params.PersonId = PersonId;
			Params.Location = Leader + Offset;
			Params.MaxHp = Hp;
			Params.Attack = 0.f;
			Params.SpeedCm = 0.f;
			return Units->SpawnUnit(Params);
		}

		// 敵を 1 人、味方の一撃で倒す（KillerUnitId が倒した人）。同じ瞬間に Times 回の攻撃を重ねる。
		void KillEnemy(int32 EnemyId, int32 KillerUnitId, int32 Times)
		{
			FVector EnemyAt = FVector::ZeroVector;
			if (Units->GetUnitLocation(EnemyId, EnemyAt))
			{
				for (int32 Index = 0; Index < Times; ++Index)
				{
					Units->QueueAreaAttack(EnemyAt, 100.f, EEvsTeam::Ally, GiBigHp, KillerUnitId);
				}
			}
			Tick(0.3f);
		}
	};
}

// ================= 09 成長 =================

// 09.02 レベル：必要経験値は原作の表（GameData/hero_level.json。経験値は累計で持ち、レベルは累計から決まる）。
// 表の中身・閾値の直前／一致／直後・一度の加算で複数上がる・上限（累計 999,999 でレベル 200）・古い保存の読み方・保存して読み込んでも同じ。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGiExpLevelAcceptTest, "Evs.Game.Growth.Acceptance.ExpAndLevel", EvsGiAcceptFlags)
bool FEvsGiExpLevelAcceptTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!GiLoadMaster(*this, Data))
	{
		return false;
	}
	const FEvsGrowthTable& Table = Data.Growth;

	// 09.02.01.01：表は原作の値（先頭 8・16・24・33・42・51・61・71、レベル 200 は 999936）で、200 個、増える一方、上限 999999 以内。
	TestEqual(TEXT("表はレベル 1〜200 の 200 個"), Table.HeroLevelFirstExp.Num(), EvsGrowth::MaxLevel);
	{
		const int32 Head[] = { 8, 16, 24, 33, 42, 51, 61, 71 };
		bool bHead = Table.HeroLevelFirstExp.Num() >= 8;
		for (int32 Index = 0; Index < 8 && bHead; ++Index)
		{
			bHead = Table.HeroLevelFirstExp[Index] == Head[Index];
		}
		TestTrue(TEXT("先頭の 8 個は原作の値（8・16・24・33・42・51・61・71）"), bHead);
		TestEqual(TEXT("レベル 200 になる最小の累計経験値は 999936（原作の値）"), EvsGrowth::LevelMinExp(Table, EvsGrowth::MaxLevel), 999936);
		bool bAscending = true;
		int32 BadLevel = -1;
		for (int32 Level = 1; Level <= EvsGrowth::MaxLevel; ++Level)
		{
			const bool bOk = EvsGrowth::LevelMinExp(Table, Level) > EvsGrowth::LevelMinExp(Table, Level - 1) && EvsGrowth::LevelMinExp(Table, Level) <= EvsGrowth::MaxExp;
			if (!bOk && bAscending)
			{
				bAscending = false;
				BadLevel = Level;
			}
		}
		TestTrue(FString::Printf(TEXT("どのレベルの下限も、前のレベルより大きく 999999 以下（逆転・到達不能が無い。崩れたのはレベル %d）"), BadLevel), bAscending);
	}
	// 累計から決まるレベル：0〜7 はレベル 0、8 でレベル 1、999935 でレベル 199、999999 でレベル 200。
	TestTrue(TEXT("累計 0・7 はレベル 0、8 はレベル 1"), EvsGrowth::LevelForExp(Table, 0) == 0 && EvsGrowth::LevelForExp(Table, 7) == 0 && EvsGrowth::LevelForExp(Table, 8) == 1);
	TestTrue(TEXT("累計 999935 はレベル 199、999936 と 999999 はレベル 200（経験値 999,999 でレベル 200）"),
		EvsGrowth::LevelForExp(Table, 999935) == 199 && EvsGrowth::LevelForExp(Table, 999936) == 200 && EvsGrowth::LevelForExp(Table, EvsGrowth::MaxExp) == 200);
	{
		bool bRoundTrip = true;
		for (int32 Level = 0; Level <= EvsGrowth::MaxLevel; ++Level)
		{
			bRoundTrip = bRoundTrip && EvsGrowth::LevelForExp(Table, EvsGrowth::LevelMinExp(Table, Level)) == Level
				&& (Level == 0 || EvsGrowth::LevelForExp(Table, EvsGrowth::LevelMinExp(Table, Level) - 1) == Level - 1);
		}
		TestTrue(TEXT("全レベルで「下限ちょうどはそのレベル、1 手前は 1 つ下」（表の区間に隙間も重なりも無い）"), bRoundTrip);
	}

	// 閾値の直前・一致・直後（始まりのレベルは 0・1・50・198・199）。
	for (const int32 Start : { 0, 1, 50, 198, 199 })
	{
		const int32 Floor = EvsGrowth::LevelMinExp(Table, Start);
		const int32 Next = EvsGrowth::LevelMinExp(Table, Start + 1);
		FEvsPartyMember Before;
		Before.Level = Start;
		Before.Exp = Floor;
		TestEqual(*FString::Printf(TEXT("レベル %d：閾値の 1 手前までは上がらない"), Start), EvsGrowth::AddExp(Before, Next - Floor - 1, Table), 0);
		TestTrue(*FString::Printf(TEXT("レベル %d：1 手前はレベルそのまま・累計 %d"), Start, Before.Exp), Before.Level == Start && Before.Exp == Next - 1);
		FEvsPartyMember Exact;
		Exact.Level = Start;
		Exact.Exp = Floor;
		TestEqual(*FString::Printf(TEXT("レベル %d：閾値ちょうどで 1 つ上がる"), Start), EvsGrowth::AddExp(Exact, Next - Floor, Table), 1);
		TestTrue(*FString::Printf(TEXT("レベル %d：ちょうどなら累計は閾値"), Start), Exact.Level == Start + 1 && Exact.Exp == Next);
		FEvsPartyMember After;
		After.Level = Start;
		After.Exp = Floor;
		TestEqual(*FString::Printf(TEXT("レベル %d：閾値の 1 つ後で 1 つ上がる"), Start), EvsGrowth::AddExp(After, Next - Floor + 1, Table), 1);
		TestTrue(*FString::Printf(TEXT("レベル %d：1 つ後なら累計は閾値 + 1"), Start), After.Level == Start + 1 && After.Exp == Next + 1);
	}

	// 09.02.02.01：一度に複数上がる。返す数は上がった数。小分けに足しても同じ結果（足し方で変わらない）。
	{
		const int32 Cost = EvsGrowth::LevelMinExp(Table, 3) + 5;	// レベル 3 の下限とその余り 5
		FEvsPartyMember Once;
		TestEqual(TEXT("3 つ分とその余り 5 を一度に足すと、3 つ上がる"), EvsGrowth::AddExp(Once, Cost, Table), 3);
		TestTrue(TEXT("レベル 3・累計は足した分"), Once.Level == 3 && Once.Exp == Cost);
		FEvsPartyMember Pieces;
		int32 TotalUps = 0;
		for (int32 Index = 0; Index < Cost; ++Index)
		{
			TotalUps += EvsGrowth::AddExp(Pieces, 1, Table);
		}
		TestTrue(TEXT("1 ずつ足しても同じレベルと累計で、上がった数の合計も同じ"), Pieces.Level == Once.Level && Pieces.Exp == Once.Exp && TotalUps == 3);
		FEvsPartyMember Chunks;
		EvsGrowth::AddExp(Chunks, 10, Table);
		EvsGrowth::AddExp(Chunks, 11, Table);
		EvsGrowth::AddExp(Chunks, Cost - 21, Table);
		TestTrue(TEXT("3 回に分けても同じ"), Chunks.Level == Once.Level && Chunks.Exp == Once.Exp);
	}

	// 09.02.03.01：上限。累計は 999999 で止まり、レベルは 200 で止まる。超えた分はためず、あとの加算で上がることも通知も無い。
	{
		FEvsPartyMember Top;
		Top.Level = EvsGrowth::MaxLevel - 1;
		Top.Exp = EvsGrowth::LevelMinExp(Table, EvsGrowth::MaxLevel) - 1;
		TestEqual(TEXT("レベル 199 の閾値の 1 手前で 1 足すと、最後のレベルへ 1 つ上がる"), EvsGrowth::AddExp(Top, 1, Table), 1);
		TestTrue(TEXT("レベル 200・累計 999936"), Top.Level == EvsGrowth::MaxLevel && Top.Exp == 999936);
		TestEqual(TEXT("最大レベルでの加算は上がらない（通知は出ない）"), EvsGrowth::AddExp(Top, 1000000, Table), 0);
		TestTrue(TEXT("最大レベルのまま、累計は上限 999999 で止まる"), Top.Level == EvsGrowth::MaxLevel && Top.Exp == EvsGrowth::MaxExp);
		TestEqual(TEXT("上限のあとの加算も何も起こさない"), EvsGrowth::AddExp(Top, 1, Table), 0);
		TestTrue(TEXT("累計は 999999 のまま"), Top.Exp == EvsGrowth::MaxExp);
		FEvsPartyMember Over;
		Over.Level = EvsGrowth::MaxLevel - 1;
		Over.Exp = EvsGrowth::LevelMinExp(Table, EvsGrowth::MaxLevel - 1);
		TestEqual(TEXT("上限を大きく超える量でも、上がるのは 1 つだけ"), EvsGrowth::AddExp(Over, 2000000, Table), 1);
		TestTrue(TEXT("超えた分は捨てる（累計 999999・レベル 200）"), Over.Level == EvsGrowth::MaxLevel && Over.Exp == EvsGrowth::MaxExp);
		FEvsPartyMember Odd;
		Odd.Level = 500;
		TestEqual(TEXT("範囲外のレベルは 200 へ収める（上がらない）"), EvsGrowth::AddExp(Odd, 100, Table), 0);
		TestEqual(TEXT("収めたレベルは 200"), Odd.Level, EvsGrowth::MaxLevel);
		FEvsPartyMember Negative;
		Negative.Level = -3;
		TestEqual(TEXT("負のレベルは 0 へ収めて数える"), EvsGrowth::AddExp(Negative, 8, Table), 1);
		TestEqual(TEXT("収めた結果はレベル 1"), Negative.Level, 1);
	}

	// 古い保存（いまのレベルになってからの経験値を持っていた）：レベルの下限より小さい経験値は、その下限から数える（レベルは下がらない）。
	{
		FEvsPartyMember Old;
		Old.Level = 5;
		Old.Exp = 3;
		EvsGrowth::AddExp(Old, 1, Table);
		TestTrue(TEXT("レベル 5・累計 3 の古い保存に 1 足すと、レベル 5 の下限（42）から数えて 43"), Old.Level == 5 && Old.Exp == EvsGrowth::LevelMinExp(Table, 5) + 1);
	}

	// 09.02.02.01：保存して読み込んでも、レベル・経験値・階級・覚えた魔法・能力が同じ（成長結果は保存される。能力はレベルから決まる）。
	{
		int32 HeroIndex = INDEX_NONE;
		const FEvsUnitTypeDef* HeroType = Data.FindUnitType(TEXT("hero"), &HeroIndex);
		if (!TestNotNull(TEXT("主人公の種類がある"), HeroType))
		{
			return false;
		}
		const int32 SavedExp = EvsGrowth::LevelMinExp(Table, 150) + 77;
		FEvsSaveData Save;
		Save.FormatVersion = EvsSave::CurrentFormatVersion;
		Save.Roster = GiMakeRoster();
		Save.Roster.Members[0].Level = 150;
		Save.Roster.Members[0].Exp = SavedExp;
		Save.Roster.Members[3].Rank = 4;
		Save.Roster.Members[3].RankExp = 150;
		Save.Roster.Members[2].LearnedSpells = { TEXT("stop") };
		const FEvsUnitSpawnParams Before = EvsGameplay::MakeMemberSpawnParams(*HeroType, HeroIndex, Save.Roster.Members[0], INDEX_NONE, Data.Items, Data.Spells, Table);
		FString Json;
		FString Error;
		FEvsSaveData Loaded;
		if (TestTrue(TEXT("保存の文を作れる"), EvsSave::ToJson(Save, Json)) && TestTrue(TEXT("読み戻せる"), EvsSave::FromJson(Json, Loaded, Error)) && TestEqual(TEXT("人数"), Loaded.Roster.Members.Num(), 5))
		{
			TestTrue(TEXT("主人公のレベルと累計の経験値が同じ"), Loaded.Roster.Members[0].Level == 150 && Loaded.Roster.Members[0].Exp == SavedExp);
			TestTrue(TEXT("傭兵の階級と経験値が同じ"), Loaded.Roster.Members[3].Rank == 4 && Loaded.Roster.Members[3].RankExp == 150);
			TestTrue(TEXT("覚えた魔法が同じ"), Loaded.Roster.Members[2].LearnedSpells == TArray<FName>({ TEXT("stop") }));
			const FEvsUnitSpawnParams After = EvsGameplay::MakeMemberSpawnParams(*HeroType, HeroIndex, Loaded.Roster.Members[0], INDEX_NONE, Data.Items, Data.Spells, Table);
			TestTrue(TEXT("読み込んだ後の主人公の能力は、保存の前と同じ"), GiSameStats(Before, After));
			TestTrue(TEXT("読み込んだ後の累計の経験値から決まるレベルも同じ"), EvsGrowth::LevelForExp(Table, Loaded.Roster.Members[0].Exp) == 150);
		}
	}
	return true;
}

// 09.01 経験値：経験値をもらうのは「倒した人」だけ。主人公・物語の仲間・直接攻撃しない支援役・傭兵を並べて、人物別の増分を見る。
// 採った決まり（DEC-172・174）：同行中の傭兵が倒したらその傭兵の階級の経験値になり、主人公の分はその分減る。それ以外は同行中の主人公。物語の仲間は育たない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGiExpShareAcceptTest, "Evs.Game.Growth.Acceptance.ExpShare", EvsGiAcceptFlags)
bool FEvsGiExpShareAcceptTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!GiLoadMaster(*this, Data))
	{
		return false;
	}
	const FEvsGrowthTable& Table = Data.Growth;
	constexpr int32 Reward = 5;	// 一体分の経験値（主人公はレベル 0 のまま 5、傭兵は兵士のまま 5 になる小ささ）
	auto SnapAll = [](const FEvsPartyRoster& Roster)
	{
		TArray<FGiSnap> Snaps;
		for (const FEvsPartyMember& Member : Roster.Members)
		{
			Snaps.Add(GiSnap(Member));
		}
		return Snaps;
	};
	// 名簿の添字：0 主人公・1 物語の仲間・2 神官（支援役）・3 傭兵 A・4 傭兵 B。Except 以外は何も変わっていないか。
	auto OthersUnchanged = [&SnapAll](const FEvsPartyRoster& Roster, const TArray<FGiSnap>& Before, const TArray<int32>& Except)
	{
		const TArray<FGiSnap> After = SnapAll(Roster);
		for (int32 Index = 0; Index < Before.Num(); ++Index)
		{
			if (!Except.Contains(Index) && !GiSame(Before[Index], After[Index]))
			{
				return false;
			}
		}
		return true;
	};

	// 09.01.01.01：主人公が倒した（傭兵でない）→ 主人公だけがもらう。物語の仲間・支援役・傭兵は変わらない。
	{
		FEvsPartyRoster Roster = GiMakeRoster();
		const TArray<FGiSnap> Before = SnapAll(Roster);
		const EvsGrowth::FExpResult Result = EvsGrowth::AwardExp(Roster, Reward, 0, Table);
		TestTrue(TEXT("主人公が倒すと、主人公の経験値が増える（累計 5。レベル 1 は累計 8 から）"), Roster.Members[0].Level == 0 && Roster.Members[0].Exp == Reward && Result.MercenaryPersonId == 0);
		TestTrue(TEXT("物語の仲間・支援役・傭兵 2 人は何ももらわない"), OthersUnchanged(Roster, Before, { 0 }));
	}
	// 傭兵が倒した → その傭兵だけ。主人公への経験値はその分減る（もらわない）。
	{
		FEvsPartyRoster Roster = GiMakeRoster();
		const TArray<FGiSnap> Before = SnapAll(Roster);
		const EvsGrowth::FExpResult Result = EvsGrowth::AwardExp(Roster, Reward, 12, Table);
		TestTrue(TEXT("傭兵 A が倒すと、傭兵 A の階級の経験値が増える（累計 5。階級 2 は 15 から）"), Result.MercenaryPersonId == 12 && Roster.Members[3].Rank == 1 && Roster.Members[3].RankExp == Reward);
		TestTrue(TEXT("主人公・物語の仲間・支援役・傭兵 B は変わらない（主人公の分はその分減る）"), OthersUnchanged(Roster, Before, { 3 }));
	}
	// 物語の仲間・支援役・名簿にいない人が倒した → 傭兵ではないので、同行中の主人公がもらう（物語の仲間は育たない）。
	for (const int32 Killer : { 2, 3, 999 })
	{
		FEvsPartyRoster Roster = GiMakeRoster();
		const TArray<FGiSnap> Before = SnapAll(Roster);
		const EvsGrowth::FExpResult Result = EvsGrowth::AwardExp(Roster, Reward, Killer, Table);
		TestTrue(*FString::Printf(TEXT("人物 %d（傭兵でない）が倒すと、主人公がもらう"), Killer), Result.MercenaryPersonId == 0 && Roster.Members[0].Exp == Reward);
		TestTrue(*FString::Printf(TEXT("人物 %d が倒しても、物語の仲間・支援役・傭兵は育たない"), Killer), OthersUnchanged(Roster, Before, { 0 }));
	}
	// 倒れている傭兵が倒したことになっても、傭兵はもらわない（同行中の人だけ）。
	{
		FEvsPartyRoster Roster = GiMakeRoster();
		Roster.Members[4].State = EEvsMemberState::Down;
		const TArray<FGiSnap> Before = SnapAll(Roster);
		EvsGrowth::AwardExp(Roster, Reward, 13, Table);
		TestTrue(TEXT("倒れている傭兵 B の分は、主人公へ回る"), Roster.Members[0].Exp == Reward && OthersUnchanged(Roster, Before, { 0 }));
	}
	// 主人公が倒れている間は、主人公の経験値は増えない（もらい手がいなければ誰も変わらない）。
	{
		FEvsPartyRoster Roster = GiMakeRoster();
		Roster.Members[0].State = EEvsMemberState::Down;
		const TArray<FGiSnap> Before = SnapAll(Roster);
		const EvsGrowth::FExpResult Result = EvsGrowth::AwardExp(Roster, Reward, 2, Table);
		TestTrue(TEXT("主人公が倒れている間は、誰も経験値をもらわない"), Result.HeroLevelUps == 0 && Result.RankUps == 0 && OthersUnchanged(Roster, Before, {}));
	}
	// 0 や負の経験値は何も起こさない。
	{
		FEvsPartyRoster Roster = GiMakeRoster();
		const TArray<FGiSnap> Before = SnapAll(Roster);
		EvsGrowth::AwardExp(Roster, 0, 0, Table);
		EvsGrowth::AwardExp(Roster, -5, 12, Table);
		TestTrue(TEXT("経験値 0・負では、誰も変わらない"), OthersUnchanged(Roster, Before, {}));
	}
	// 09.01.03.01：傭兵の階級は経験値の下限で決まる（累計）。一度の加算で複数段上がる／最上の階級では上限（4000）で止まる。
	{
		FEvsPartyRoster Roster = GiMakeRoster();
		const EvsGrowth::FExpResult Result = EvsGrowth::AwardExp(Roster, 15, 12, Table);
		TestTrue(TEXT("傭兵 A に経験値 15（剣士の下限）→ 1 段上がって階級 2"), Result.RankUps == 1 && Roster.Members[3].Rank == 2 && Roster.Members[3].RankExp == 15);
		const EvsGrowth::FExpResult Jump = EvsGrowth::AwardExp(Roster, 585, 12, Table);
		TestTrue(TEXT("累計 600（重闘士の下限）まで一度に足すと、階級 2 から 4 つ上がって階級 6"), Jump.RankUps == 4 && Roster.Members[3].Rank == 6 && Roster.Members[3].RankExp == 600);
		EvsGrowth::AwardExp(Roster, 100000000, 12, Table);
		TestTrue(TEXT("とても大きな経験値でも、最上の階級（ゴッドハンド）・累計 4000（上限）で止まる"), Roster.Members[3].Rank == EvsGrowth::MaxRank && Roster.Members[3].RankExp == Table.MercExpCap && Table.MercExpCap == 4000);
		const EvsGrowth::FExpResult Extra = EvsGrowth::AwardExp(Roster, 100, 12, Table);
		TestTrue(TEXT("最上の階級への加算は何も起こさない"), Extra.RankUps == 0 && Roster.Members[3].Rank == EvsGrowth::MaxRank && Roster.Members[3].RankExp == 4000);
	}
	return true;
}

// 09.01.01.01（実際に倒したとき）：敵を倒したのが傭兵ならその傭兵、ほかは主人公。同じ瞬間に攻撃が重なっても、経験値・お金・倒した数は 1 回分だけ。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGiKillExpAcceptTest, "Evs.Game.Growth.Acceptance.KillExp", EvsGiAcceptFlags)
bool FEvsGiKillExpAcceptTest::RunTest(const FString& Parameters)
{
	FGiRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	int32 GruntIndex = INDEX_NONE;
	const FEvsUnitTypeDef* Grunt = Rig.Master->Get().FindUnitType(TEXT("enemy_grunt"), &GruntIndex);
	const FEvsPersonDef* MercDef = Rig.Master->Get().People.FindByPredicate([](const FEvsPersonDef& Person) { return Person.PersonId == 12; });
	if (TestNotNull(TEXT("敵の種類 enemy_grunt がある"), Grunt) && TestNotNull(TEXT("傭兵の人物 12 がある"), MercDef)
		&& TestTrue(TEXT("enemy_grunt は経験値とお金をくれる"), Grunt->ExpReward > 0 && Grunt->GoldReward > 0))
	{
		const int32 Reward = Grunt->ExpReward;
		// 人物 12 を、雇った傭兵として名簿へ入れる。
		FEvsPartyRoster Roster = Rig.Party->GetRoster();
		FString Error;
		if (TestTrue(TEXT("傭兵を名簿へ入れられる"), EvsParty::AddMember(Roster, *MercDef, Error)))
		{
			Roster.Members.Last().bMercenary = true;
			Rig.Party->SetRoster(Roster);
		}
		const FEvsPartyMember* HeroNow = EvsParty::FindProtagonist(Rig.Party->GetRoster());
		const FEvsPartyMember* MercNow = EvsParty::Find(Rig.Party->GetRoster(), 12);
		if (TestNotNull(TEXT("主人公が名簿にいる"), HeroNow) && TestNotNull(TEXT("傭兵 A が名簿にいる"), MercNow))
		{
			FEvsPartyMember HeroExpected = *HeroNow;
			const int32 HeroId = HeroNow->PersonId;
			Rig.Tick(1.f);

			// 傭兵でない味方（人物 0）が倒す → 主人公がもらう。
			const int32 KillsBefore = Rig.Battle->GetTotalKills();
			const int32 GoldBefore = Rig.Inventory->GetState().Gold;
			const int32 Plain = Rig.SpawnAlly(GruntIndex, FVector(2100.0, 0.0, 0.0), GiBigHp, 0);
			const int32 EnemyOne = Rig.SpawnEnemy(GruntIndex, FVector(2000.0, 0.0, 0.0), 100.f);
			Rig.Tick(0.5f);
			Rig.KillEnemy(EnemyOne, Plain, 1);
			EvsGrowth::AddExp(HeroExpected, Reward, Rig.Master->Get().Growth);
			const FEvsPartyMember* Hero = EvsParty::Find(Rig.Party->GetRoster(), HeroId);
			TestTrue(TEXT("主人公の経験値が敵 1 人分だけ増える"), Hero && Hero->Level == HeroExpected.Level && Hero->Exp == HeroExpected.Exp);
			TestTrue(TEXT("傭兵 A は何ももらわない"), EvsParty::Find(Rig.Party->GetRoster(), 12)->RankExp == 0 && EvsParty::Find(Rig.Party->GetRoster(), 12)->Rank == 1);
			TestEqual(TEXT("倒した数は 1 つ増える"), Rig.Battle->GetTotalKills(), KillsBefore + 1);
			TestEqual(TEXT("お金も 1 人分"), Rig.Inventory->GetState().Gold, GoldBefore + Grunt->GoldReward);

			// 傭兵 A（人物 12）が倒す → 傭兵 A の階級の経験値。主人公は増えない。
			const int32 MercUnit = Rig.SpawnAlly(GruntIndex, FVector(2100.0, 200.0, 0.0), GiBigHp, 12);
			const int32 EnemyTwo = Rig.SpawnEnemy(GruntIndex, FVector(2000.0, 200.0, 0.0), 100.f);
			Rig.Tick(0.5f);
			Rig.KillEnemy(EnemyTwo, MercUnit, 1);
			Hero = EvsParty::Find(Rig.Party->GetRoster(), HeroId);
			const FEvsPartyMember* Merc = EvsParty::Find(Rig.Party->GetRoster(), 12);
			TestTrue(TEXT("傭兵 A の階級の経験値が敵 1 人分だけ増える"), Merc && Merc->RankExp == Reward && Merc->Rank == 1);
			TestTrue(TEXT("主人公の経験値は、傭兵が倒した分だけ増えない"), Hero && Hero->Level == HeroExpected.Level && Hero->Exp == HeroExpected.Exp);
			TestEqual(TEXT("倒した数は更に 1 つ"), Rig.Battle->GetTotalKills(), KillsBefore + 2);

			// 同じ敵に、同じ瞬間に攻撃を 2 回重ねる（終わりの知らせの再送に当たる）→ 経験値・お金・倒した数は 1 回分だけ。
			const int32 GoldMid = Rig.Inventory->GetState().Gold;
			const int32 EnemyThree = Rig.SpawnEnemy(GruntIndex, FVector(2000.0, -200.0, 0.0), 100.f);
			Rig.Tick(0.5f);
			Rig.KillEnemy(EnemyThree, MercUnit, 2);
			Merc = EvsParty::Find(Rig.Party->GetRoster(), 12);
			TestEqual(TEXT("攻撃を 2 回重ねても、傭兵の経験値は 1 回分（12 + 12）"), Merc ? Merc->RankExp : -1, Reward * 2);
			TestEqual(TEXT("倒した数は 1 つだけ増える"), Rig.Battle->GetTotalKills(), KillsBefore + 3);
			TestEqual(TEXT("お金も 1 回分だけ"), Rig.Inventory->GetState().Gold, GoldMid + Grunt->GoldReward);
		}
	}
	Rig.Close(*this);
	return true;
}

// 09.03 能力値成長：主人公はレベルで体力・強さ・守り・速さが決まった形で増え、それ以外（装備の分・種類の値）は変わらない。
// 物語の仲間は育たず、傭兵は階級で決まる。同じ入力から同じ値が出る（乱数の変動成長は無い）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGiAbilityAcceptTest, "Evs.Game.Growth.Acceptance.Ability", EvsGiAcceptFlags)
bool FEvsGiAbilityAcceptTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!GiLoadMaster(*this, Data))
	{
		return false;
	}
	int32 HeroIndex = INDEX_NONE;
	int32 ZenaIndex = INDEX_NONE;
	int32 MercIndex = INDEX_NONE;
	const FEvsUnitTypeDef* HeroType = Data.FindUnitType(TEXT("hero"), &HeroIndex);
	const FEvsUnitTypeDef* ZenaType = Data.FindUnitType(TEXT("comp_zena"), &ZenaIndex);
	const FEvsUnitTypeDef* MercType = Data.FindUnitType(TEXT("merc_soldier"), &MercIndex);
	if (!TestNotNull(TEXT("主人公の種類がある"), HeroType) || !TestNotNull(TEXT("物語の仲間（ゼナ）の種類がある"), ZenaType) || !TestNotNull(TEXT("傭兵の種類がある"), MercType))
	{
		return false;
	}
	auto HeroAt = [](int32 Level)
	{
		FEvsPartyMember Member;
		Member.PersonId = 1;
		Member.UnitType = TEXT("hero");
		Member.Protagonist = true;
		Member.Level = Level;
		return Member;
	};
	auto ParamsOf = [&Data](const FEvsUnitTypeDef& Type, int32 TypeIndex, const FEvsPartyMember& Member)
	{
		return EvsGameplay::MakeMemberSpawnParams(Type, TypeIndex, Member, INDEX_NONE, Data.Items, Data.Spells, Data.Growth);
	};

	// 09.03.02.01：レベル 0〜200 の全部で、能力が原作の成長式どおり（体力 800 + 16L、強さ 47 + L/2 切り上げ、守り 47 + L/2 切り捨て、速さ 55 + L）。
	{
		int32 BadLevel = -1;
		for (int32 Level = 0; Level <= EvsGrowth::MaxLevel && BadLevel < 0; ++Level)
		{
			const FEvsUnitSpawnParams P = ParamsOf(*HeroType, HeroIndex, HeroAt(Level));
			const bool bOk = FMath::IsNearlyEqual(P.MaxHp, 800.f + 16.f * Level) && FMath::IsNearlyEqual(P.Attack, 47.f + (Level + 1) / 2)
				&& FMath::IsNearlyEqual(P.Defense, 47.f + Level / 2) && FMath::IsNearlyEqual(P.Agility, 55.f + Level);
			BadLevel = bOk ? -1 : Level;
		}
		TestTrue(FString::Printf(TEXT("主人公の能力は、レベル 0〜200 のどれも成長式どおり（崩れたのはレベル %d）"), BadLevel), BadLevel < 0);
		// 1 つ上がるごとの増分：体力 +16・速さ +1、強さと守りは合わせて +1（奇数のレベルで強さ、偶数で守り）。
		bool bStepOk = true;
		for (int32 Level = 1; Level <= EvsGrowth::MaxLevel; ++Level)
		{
			const EvsGrowth::FHeroGrowth Prev = EvsGrowth::HeroGrowth(Level - 1);
			const EvsGrowth::FHeroGrowth Now = EvsGrowth::HeroGrowth(Level);
			const bool bOddUp = (Level % 2) == 1;
			bStepOk = bStepOk && FMath::IsNearlyEqual(Now.MaxHp - Prev.MaxHp, 16.f) && FMath::IsNearlyEqual(Now.Agility - Prev.Agility, 1.f)
				&& FMath::IsNearlyEqual(Now.Attack - Prev.Attack, bOddUp ? 1.f : 0.f) && FMath::IsNearlyEqual(Now.Defense - Prev.Defense, bOddUp ? 0.f : 1.f);
		}
		TestTrue(TEXT("1 つ上がるごとの増分は決まっていて、毎回同じ（体力 16・速さ 1・奇数で強さ 1・偶数で守り 1）"), bStepOk);
		const EvsGrowth::FHeroGrowth A = EvsGrowth::HeroGrowth(77);
		const EvsGrowth::FHeroGrowth B = EvsGrowth::HeroGrowth(77);
		TestTrue(TEXT("同じレベルの成長値は何度求めても同じ（乱数の変動成長は無く、再抽選されない）"), A.MaxHp == B.MaxHp && A.Attack == B.Attack && A.Defense == B.Defense && A.Agility == B.Agility);
		const EvsGrowth::FHeroGrowth Low = EvsGrowth::HeroGrowth(-9);
		const EvsGrowth::FHeroGrowth High = EvsGrowth::HeroGrowth(9999);
		TestTrue(TEXT("範囲外のレベルは 0〜200 へ収めて求める"), Low.MaxHp == 0.f && Low.Attack == 0.f && FMath::IsNearlyEqual(High.MaxHp, 3200.f) && FMath::IsNearlyEqual(High.Agility, 200.f));
	}

	// 09.03.01.01・09.03.03.01：成長の対象外の欄は、レベルで変わらない。装備の分は成長の分と別に足され、二重に数えない。
	{
		const FEvsUnitSpawnParams Lv0 = ParamsOf(*HeroType, HeroIndex, HeroAt(0));
		const FEvsUnitSpawnParams Lv200 = ParamsOf(*HeroType, HeroIndex, HeroAt(200));
		TestTrue(TEXT("成長の対象外（届く距離・歩く速さ・気づく距離・間隔・MP・魔法の数）はレベルで変わらない"),
			Lv0.RangeCm == Lv200.RangeCm && Lv0.SpeedCm == Lv200.SpeedCm && Lv0.RadiusCm == Lv200.RadiusCm && Lv0.AggroCm == Lv200.AggroCm && Lv0.IntervalSec == Lv200.IntervalSec
			&& Lv0.MaxMp == Lv200.MaxMp && Lv0.SpellPower == Lv200.SpellPower && Lv0.HealPower == Lv200.HealPower && Lv0.Spells.Num() == Lv200.Spells.Num() && Lv0.Team == Lv200.Team);

		FEvsPartyMember Bare = HeroAt(100);
		FEvsPartyMember Armed = HeroAt(100);
		Armed.Weapon = TEXT("eq_tetsu_tsurugi");
		Armed.Armor = TEXT("eq_tetsu_yoroi");
		Armed.Shield = TEXT("eq_tetsu_tate");
		Armed.Helmet = TEXT("eq_tetsu_kabuto");
		const FEvsEquipBonus Bonus = EvsEquipment::Sum(Armed, Data.Items);
		const FEvsUnitSpawnParams BareP = ParamsOf(*HeroType, HeroIndex, Bare);
		const FEvsUnitSpawnParams ArmedP = ParamsOf(*HeroType, HeroIndex, Armed);
		TestTrue(TEXT("てつ装備一式の補正は、強さ +28・守り +24（剣 28・鎧と盾と兜が各 8。原作の値）"), FMath::IsNearlyEqual(Bonus.Attack, 28.f) && FMath::IsNearlyEqual(Bonus.Defense, 24.f) && Bonus.MaxHp == 0.f);
		TestTrue(TEXT("装備を付けると、成長のあとの能力に装備の分だけが足される（二重に足されない）"),
			FMath::IsNearlyEqual(ArmedP.Attack - BareP.Attack, 28.f) && FMath::IsNearlyEqual(ArmedP.Defense - BareP.Defense, 24.f) && FMath::IsNearlyEqual(ArmedP.MaxHp, BareP.MaxHp) && FMath::IsNearlyEqual(ArmedP.Agility, BareP.Agility));
		FEvsPartyMember ArmedLow = Armed;
		ArmedLow.Level = 0;
		const FEvsUnitSpawnParams ArmedLowP = ParamsOf(*HeroType, HeroIndex, ArmedLow);
		const EvsGrowth::FHeroGrowth Growth = EvsGrowth::HeroGrowth(100);
		TestTrue(TEXT("装備を付けたまま成長した分は、成長式の増分だけ（装備の分は増えない）"),
			FMath::IsNearlyEqual(ArmedP.MaxHp - ArmedLowP.MaxHp, Growth.MaxHp) && FMath::IsNearlyEqual(ArmedP.Attack - ArmedLowP.Attack, Growth.Attack)
			&& FMath::IsNearlyEqual(ArmedP.Defense - ArmedLowP.Defense, Growth.Defense) && FMath::IsNearlyEqual(ArmedP.Agility - ArmedLowP.Agility, Growth.Agility));
		// 装備を付けたまま成長させてから外す：成長分は残り、装備分だけが取り除かれる。
		FEvsInventoryState Bag;
		FEvsPartyMember Wearing = Armed;
		for (const EEvsEquipSlot Slot : { EEvsEquipSlot::Weapon, EEvsEquipSlot::Armor, EEvsEquipSlot::Shield, EEvsEquipSlot::Helmet })
		{
			EvsEquipment::Unequip(Wearing, Bag, Slot);
		}
		TestTrue(TEXT("全部外すと、能力は装備なしのときと同じ（成長分は残る）"), GiSameStats(ParamsOf(*HeroType, HeroIndex, Wearing), BareP));
		// 付け外しを繰り返しても、能力は元に戻る。
		for (int32 Round = 0; Round < 5; ++Round)
		{
			for (const FName Id : { FName(TEXT("eq_tetsu_tsurugi")), FName(TEXT("eq_tetsu_yoroi")), FName(TEXT("eq_tetsu_tate")), FName(TEXT("eq_tetsu_kabuto")) })
			{
				FString Error;
				EvsEquipment::Equip(Wearing, Bag, *Data.FindItem(Id), Error);
			}
			if (Round < 4)
			{
				for (const EEvsEquipSlot Slot : { EEvsEquipSlot::Weapon, EEvsEquipSlot::Armor, EEvsEquipSlot::Shield, EEvsEquipSlot::Helmet })
				{
					EvsEquipment::Unequip(Wearing, Bag, Slot);
				}
			}
		}
		TestTrue(TEXT("付け外しを繰り返しても、装備を付けた能力は同じ"), GiSameStats(ParamsOf(*HeroType, HeroIndex, Wearing), ArmedP));
	}

	// 09.03.01.01：物語の仲間は育たない。レベルを変えても能力は種類の値（原作の表）のまま。装備の分だけが足される。
	{
		FEvsPartyMember Low;
		Low.UnitType = ZenaType->Id;
		Low.Level = 0;
		FEvsPartyMember Mid = Low;
		Mid.Level = 50;
		FEvsPartyMember Top = Low;
		Top.Level = 200;
		const FEvsUnitSpawnParams P0 = ParamsOf(*ZenaType, ZenaIndex, Low);
		TestTrue(TEXT("ゼナは、レベル 0・50・200 のどれでも能力が同じ"), GiSameStats(P0, ParamsOf(*ZenaType, ZenaIndex, Mid)) && GiSameStats(P0, ParamsOf(*ZenaType, ZenaIndex, Top)));
		TestTrue(TEXT("その値は、種類の値（体力・強さ・守り・速さ）そのまま"),
			FMath::IsNearlyEqual(P0.MaxHp, ZenaType->MaxHp) && FMath::IsNearlyEqual(P0.Attack, ZenaType->Attack) && FMath::IsNearlyEqual(P0.Defense, ZenaType->Defense) && FMath::IsNearlyEqual(P0.Agility, ZenaType->Agility));
		FEvsPartyMember Robed = Top;
		Robed.Armor = TEXT("eq_mahou_manto");
		const FEvsUnitSpawnParams RobedP = ParamsOf(*ZenaType, ZenaIndex, Robed);
		TestTrue(TEXT("装備で変わるのは守りだけ（まほうのマント +30）"), FMath::IsNearlyEqual(RobedP.Defense, ZenaType->Defense + 30.f) && FMath::IsNearlyEqual(RobedP.Attack, ZenaType->Attack) && FMath::IsNearlyEqual(RobedP.MaxHp, ZenaType->MaxHp));
	}

	// 09.07.01.01：傭兵は階級で決まる。体力・強さ・守り・速さは階級の表の値（原作。倍率ではない）で、レベルは効かない。装備の分はそのまま足す。
	{
		const FEvsGrowthTable& Table = Data.Growth;
		bool bRankOk = true;
		for (int32 Rank = 1; Rank <= EvsGrowth::MaxRank; ++Rank)
		{
			FEvsPartyMember Merc;
			Merc.bMercenary = true;
			Merc.UnitType = MercType->Id;
			Merc.Rank = Rank;
			Merc.Level = 0;
			FEvsPartyMember MercHighLevel = Merc;
			MercHighLevel.Level = 200;
			const FEvsUnitSpawnParams P = ParamsOf(*MercType, MercIndex, Merc);
			const FEvsMercRankDef* Def = EvsGrowth::RankDef(Table, Rank);
			bRankOk = bRankOk && Def && FMath::IsNearlyEqual(P.MaxHp, Def->Hp) && FMath::IsNearlyEqual(P.Attack, Def->Strength) && FMath::IsNearlyEqual(P.Defense, Def->Defense)
				&& FMath::IsNearlyEqual(P.Agility, Def->Agility) && GiSameStats(P, ParamsOf(*MercType, MercIndex, MercHighLevel));
		}
		TestTrue(TEXT("傭兵の能力は、10 の階級のどれでも階級の表の値で、レベルでは変わらない"), bRankOk);
		const FEvsMercRankDef* Soldier = EvsGrowth::RankDef(Table, 1);
		const FEvsMercRankDef* Elite = EvsGrowth::RankDef(Table, 5);
		TestTrue(TEXT("原作の表：兵士は 700・50・50・50、闘士は 950・75・75・80"), Soldier && Elite
			&& Soldier->Hp == 700.f && Soldier->Strength == 50.f && Soldier->Defense == 50.f && Soldier->Agility == 50.f
			&& Elite->Hp == 950.f && Elite->Strength == 75.f && Elite->Defense == 75.f && Elite->Agility == 80.f);
		FEvsPartyMember Knight;
		Knight.bMercenary = true;
		Knight.UnitType = MercType->Id;
		Knight.Rank = 7;
		const FEvsUnitSpawnParams Plain = ParamsOf(*MercType, MercIndex, Knight);
		Knight.Weapon = TEXT("eq_tetsu_tsurugi");
		const FEvsUnitSpawnParams Armed = ParamsOf(*MercType, MercIndex, Knight);
		TestTrue(TEXT("傭兵の装備の分は、そのまま足される（強さ +28）"), FMath::IsNearlyEqual(Armed.Attack - Plain.Attack, 28.f, 0.01f));
	}
	return true;
}

// 09.07 傭兵の階級の表（GameData/mercenary_ranks.json。原作の値）：10 段そろい、体力・下限は増える一方。雇える段は 5 つ（兵士 100・剣士 200・戦士 400・重戦士 800・闘士 1600）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGiRankAcceptTest, "Evs.Game.Growth.Acceptance.Rank", EvsGiAcceptFlags)
bool FEvsGiRankAcceptTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!GiLoadMaster(*this, Data))
	{
		return false;
	}
	const FEvsGrowthTable& Table = Data.Growth;
	struct FRow { float Hp; float Str; float Def; float Agi; int32 MinExp; int32 Price; int32 Start; };
	const FRow Rows[EvsGrowth::MaxRank] = {
		{ 700.f, 50.f, 50.f, 50.f, 0, 100, 5 }, { 800.f, 53.f, 50.f, 55.f, 15, 200, 15 }, { 850.f, 60.f, 60.f, 60.f, 60, 400, 60 },
		{ 900.f, 65.f, 65.f, 70.f, 140, 800, 140 }, { 950.f, 75.f, 75.f, 80.f, 300, 1600, 300 }, { 1000.f, 85.f, 85.f, 90.f, 600, 0, 0 },
		{ 1100.f, 95.f, 95.f, 105.f, 1000, 0, 0 }, { 1200.f, 105.f, 105.f, 120.f, 1600, 0, 0 }, { 1500.f, 110.f, 110.f, 130.f, 2500, 0, 0 },
		{ 1800.f, 135.f, 130.f, 150.f, 4000, 0, 0 } };
	TestEqual(TEXT("階級は 10 段"), Table.MercRanks.Num(), EvsGrowth::MaxRank);
	TestEqual(TEXT("経験値の上限は 4000"), Table.MercExpCap, 4000);
	bool bAscendingHp = true;
	bool bAscendingExp = true;
	bool bAscendingUpkeep = true;
	TSet<FString> Names;
	for (int32 Rank = 1; Rank <= EvsGrowth::MaxRank; ++Rank)
	{
		const FEvsMercRankDef* Def = EvsGrowth::RankDef(Table, Rank);
		const FRow& Row = Rows[Rank - 1];
		if (!TestNotNull(*FString::Printf(TEXT("階級 %d の定義がある"), Rank), Def))
		{
			continue;
		}
		TestTrue(*FString::Printf(TEXT("階級 %d は原作の表の値（体力 %.0f・強さ %.0f・守り %.0f・速さ %.0f・下限 %d・値段 %d・始めの経験値 %d）"), Rank, Row.Hp, Row.Str, Row.Def, Row.Agi, Row.MinExp, Row.Price, Row.Start),
			Def->Hp == Row.Hp && Def->Strength == Row.Str && Def->Defense == Row.Def && Def->Agility == Row.Agi && Def->MinExp == Row.MinExp && Def->HirePrice == Row.Price && Def->HireStartExp == Row.Start);
		Names.Add(EvsGrowth::RankName(Table, Rank));
		if (Rank > 1)
		{
			const FEvsMercRankDef* Prev = EvsGrowth::RankDef(Table, Rank - 1);
			bAscendingHp = bAscendingHp && Def->Hp > Prev->Hp;
			bAscendingExp = bAscendingExp && Def->MinExp > Prev->MinExp;
			bAscendingUpkeep = bAscendingUpkeep && EvsServices::UpkeepFor(Rank) >= EvsServices::UpkeepFor(Rank - 1);
		}
		// 下限の直前・一致：階級の経験値（累計）。
		FEvsPartyMember Before;
		Before.bMercenary = true;
		Before.Rank = Rank;
		Before.RankExp = Def->MinExp;
		const bool bTop = Rank >= EvsGrowth::MaxRank;
		if (!bTop)
		{
			const int32 Next = EvsGrowth::RankDef(Table, Rank + 1)->MinExp;
			TestEqual(*FString::Printf(TEXT("階級 %d：次の下限の 1 手前までは上がらない"), Rank), EvsGrowth::AddRankExp(Before, Next - Def->MinExp - 1, Table), 0);
			TestEqual(*FString::Printf(TEXT("階級 %d：次の下限ちょうどで 1 段上がる"), Rank), EvsGrowth::AddRankExp(Before, 1, Table), 1);
			TestTrue(*FString::Printf(TEXT("階級 %d：上がった階級と累計"), Rank), Before.Rank == Rank + 1 && Before.RankExp == Next);
		}
		else
		{
			TestEqual(TEXT("最上の階級では上がらず、累計は上限で止まる"), EvsGrowth::AddRankExp(Before, 100000, Table), 0);
			TestTrue(TEXT("最上の階級・累計 4000"), Before.Rank == Rank && Before.RankExp == Table.MercExpCap);
		}
	}
	TestTrue(TEXT("階級の体力は増える一方"), bAscendingHp);
	TestTrue(TEXT("階級の経験値の下限は増える一方"), bAscendingExp);
	TestTrue(TEXT("傭兵の維持費は階級が上がっても減らない"), bAscendingUpkeep);
	TestEqual(TEXT("階級の名前は 10 個ともちがう"), Names.Num(), EvsGrowth::MaxRank);
	TestTrue(TEXT("名前は兵士・剣士・戦士・重戦士・闘士・重闘士・騎士・重騎士・聖騎士・ゴッドハンド"), EvsGrowth::RankName(Table, 1) == TEXT("兵士") && EvsGrowth::RankName(Table, 4) == TEXT("重戦士") && EvsGrowth::RankName(Table, 10) == TEXT("ゴッドハンド"));
	TestTrue(TEXT("範囲外の階級は、兵士・ゴッドハンドへ収めて求める"), EvsGrowth::RankDef(Table, 0)->Hp == 700.f && EvsGrowth::RankDef(Table, 99)->Hp == 1800.f);
	TestTrue(TEXT("雇える段は階級 1〜5 の 5 つ"), EvsGrowth::HireRanks(Table) == TArray<int32>({ 1, 2, 3, 4, 5 }));
	TestEqual(TEXT("累計 14 は階級 1、15 は階級 2、4000 は階級 10"), EvsGrowth::RankForExp(Table, 14) * 100 + EvsGrowth::RankForExp(Table, 15) * 10 + (EvsGrowth::RankForExp(Table, 4000) == 10 ? 1 : 0), 100 + 20 + 1);

	// 雇うときの段の選び（原作どおり）：段ごとに値段と始めの階級・経験値が決まる。足りないお金・雇えない段では何も変わらない。
	for (const int32 Tier : { 1, 2, 3, 4, 5 })
	{
		FEvsPartyRoster Roster = GiMakeRoster();
		FEvsInventoryState Bag;
		const FEvsMercRankDef* Def = EvsGrowth::RankDef(Table, Tier);
		Bag.Gold = Def->HirePrice - 1;
		FEvsPersonDef Person;
		Person.PersonId = 30 + Tier;
		Person.Name = TEXT("新しい傭兵");
		Person.UnitType = TEXT("merc_soldier");
		FString Error;
		const FEvsInventoryState PoorBefore = Bag;
		const int32 CountBefore = Roster.Members.Num();
		TestFalse(*FString::Printf(TEXT("段 %d：お金が 1 足りないと雇えない"), Tier), EvsServices::Hire(Roster, Bag, Person, Table, Tier, Error));
		TestTrue(*FString::Printf(TEXT("段 %d：雇えなかったとき、名簿もお金も変わらない"), Tier), Roster.Members.Num() == CountBefore && GiSameInventory(Bag, PoorBefore));
		Bag.Gold = Def->HirePrice;
		TestTrue(*FString::Printf(TEXT("段 %d：ちょうどのお金で雇える"), Tier), EvsServices::Hire(Roster, Bag, Person, Table, Tier, Error));
		const FEvsPartyMember* Hired = EvsParty::Find(Roster, Person.PersonId);
		TestTrue(*FString::Printf(TEXT("段 %d：その階級・始めの経験値で名簿に入り、お金は値段の分だけ減る"), Tier), Hired && Hired->bMercenary && Hired->Rank == Tier && Hired->RankExp == Def->HireStartExp && Bag.Gold == 0);
		TestEqual(*FString::Printf(TEXT("段 %d：雇った直後の階級は、始めの経験値から決まる階級と同じ"), Tier), Hired ? EvsGrowth::RankForExp(Table, Hired->RankExp) : 0, Tier);
	}
	{
		FEvsPartyRoster Roster = GiMakeRoster();
		FEvsInventoryState Bag;
		Bag.Gold = 100000;
		FEvsPersonDef Person;
		Person.PersonId = 50;
		Person.Name = TEXT("新しい傭兵");
		Person.UnitType = TEXT("merc_soldier");
		FString Error;
		const FEvsInventoryState Before = Bag;
		TestFalse(TEXT("雇えない階級（重闘士）の段は選べない"), EvsServices::Hire(Roster, Bag, Person, Table, 6, Error));
		TestFalse(TEXT("存在しない段は選べない"), EvsServices::Hire(Roster, Bag, Person, Table, 0, Error) || EvsServices::Hire(Roster, Bag, Person, Table, 11, Error));
		TestTrue(TEXT("選べなかったとき、名簿もお金も変わらない"), Roster.Members.Num() == 5 && GiSameInventory(Bag, Before));
	}
	return true;
}

// 雇い場の段の選び（【仮】遊んでいる間の ←→）：段は雇える 5 つの間を回り、雇うときに選んでいる段の値段を払う。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGiMercHireTierAcceptTest, "Evs.Game.Growth.Acceptance.MercHireTier", EvsGiAcceptFlags)
bool FEvsGiMercHireTierAcceptTest::RunTest(const FString& Parameters)
{
	FGiRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	const FEvsGrowthTable& Table = Rig.Master->Get().Growth;
	const TArray<int32> Ranks = EvsGrowth::HireRanks(Table);
	TestEqual(TEXT("始めに選んでいる段は階級 1（兵士）"), Rig.Party->GetRecruitTier(), 1);
	Rig.Party->CycleRecruitTier(1, Ranks);
	TestEqual(TEXT("→ で階級 2（剣士）"), Rig.Party->GetRecruitTier(), 2);
	Rig.Party->CycleRecruitTier(-1, Ranks);
	Rig.Party->CycleRecruitTier(-1, Ranks);
	TestEqual(TEXT("← で端から反対の端（階級 5。闘士）へ回る"), Rig.Party->GetRecruitTier(), 5);
	Rig.Party->CycleRecruitTier(1, Ranks);
	TestEqual(TEXT("→ で階級 1 へ戻る"), Rig.Party->GetRecruitTier(), 1);
	Rig.Party->CycleRecruitTier(1, TArray<int32>());
	TestEqual(TEXT("雇える段の表が空なら、選びは変わらない"), Rig.Party->GetRecruitTier(), 1);

	// 雇い場で、選んでいる段（戦士 400）で雇う。お金が 399 では雇えず、400 で雇え、階級 3・始めの経験値 60 から始まる。
	Rig.Party->CycleRecruitTier(1, Ranks);
	Rig.Party->CycleRecruitTier(1, Ranks);
	TestEqual(TEXT("階級 3（戦士）を選ぶ"), Rig.Party->GetRecruitTier(), 3);
	Rig.Inventory->SetState(FEvsInventoryState());
	Rig.Inventory->AddGold(399);
	FString Message;
	const int32 RosterBefore = Rig.Party->GetRoster().Members.Num();
	TestFalse(TEXT("戦士の段（400）はお金 399 では雇えない"), Rig.GameMode->UseService(TEXT("recruit_a"), Message));
	TestTrue(TEXT("雇えなかったとき、名簿もお金も変わらない"), Rig.Party->GetRoster().Members.Num() == RosterBefore && Rig.Inventory->GetState().Gold == 399);
	Rig.Inventory->AddGold(1);
	TestTrue(FString::Printf(TEXT("お金 400 で戦士の段で雇える（%s）"), *Message), Rig.GameMode->UseService(TEXT("recruit_a"), Message));
	const FEvsPartyMember* Hired = Rig.Party->GetRoster().Members.Num() > RosterBefore ? &Rig.Party->GetRoster().Members.Last() : nullptr;
	TestTrue(TEXT("階級 3・始めの経験値 60 の傭兵が名簿に入り、お金は 400 減る"), Hired && Hired->bMercenary && Hired->Rank == 3 && Hired->RankExp == 60 && Rig.Inventory->GetState().Gold == 0);
	Rig.Close(*this);
	return true;
}

// 09.05 魔法の習得（巻物。DEC-224）：魔法の定義・巻物・人物の資格が互いに照合でき、条件未達・達成・習得済みが区別でき、同じ操作を繰り返しても巻物は 1 つしか減らない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGiSpellLearnAcceptTest, "Evs.Game.Growth.Acceptance.SpellLearn", EvsGiAcceptFlags)
bool FEvsGiSpellLearnAcceptTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!GiLoadMaster(*this, Data))
	{
		return false;
	}
	// 09.05.01.01：どの魔法の定義も、効き目（被害か状態異常）と数値が正しい。種類が持つ魔法はどれも定義にあり、8 つまで。
	for (const FEvsSpellDef& Spell : Data.Spells)
	{
		// 移動の魔法（フライ）は戦闘で使わないので、被害も状態異常も持たなくてよい（移動の種類を持つ）。
		TestTrue(*FString::Printf(TEXT("魔法 %s：名前と数値が正しく、被害か状態異常か移動のどれかを持つ"), *Spell.Id.ToString()),
			!Spell.Name.IsEmpty() && Spell.Power >= 0.f && Spell.MpCost >= 0.f && Spell.RangeM > 0.f && Spell.RadiusM > 0.f && Spell.CooldownSec > 0.f
			&& (Spell.Power > 0.f || Spell.Status != EEvsStatusKind::None || !Spell.Travel.IsNone()));
	}
	for (const FEvsUnitTypeDef& Type : Data.UnitTypes)
	{
		bool bAllKnown = true;
		for (const FName SpellId : Type.Spells)
		{
			bAllKnown = bAllKnown && Data.FindSpell(SpellId) != nullptr;
		}
		TestTrue(*FString::Printf(TEXT("%s が持つ魔法は、どれも魔法の定義にあり、%d 個まで"), *Type.Id.ToString(), EvsScroll::MaxSpells), bAllKnown && Type.Spells.Num() <= EvsScroll::MaxSpells);
	}
	// 巻物：覚える魔法が定義にあり、持てる職業は術者（神官・魔導師）だけで、その職業の仲間が実際にいる。同じ魔法を覚えさせる巻物は 1 種類だけ（経路が違っても識別子が同じ）。
	TArray<const FEvsItemDef*> Scrolls;
	TSet<FName> Learnable;
	for (const FEvsItemDef& Item : Data.Items)
	{
		if (!EvsScroll::IsScroll(Item))
		{
			continue;
		}
		Scrolls.Add(&Item);
		bool bAlready = false;
		Learnable.Add(Item.LearnSpell, &bAlready);
		TestFalse(*FString::Printf(TEXT("巻物 %s の魔法は、ほかの巻物と重ならない"), *Item.Id.ToString()), bAlready);
		TestTrue(*FString::Printf(TEXT("巻物 %s の魔法が定義にある"), *Item.Id.ToString()), Data.FindSpell(Item.LearnSpell) != nullptr);
		// 巻物は売らない（DEC-387）。値段は 0 で、売ってお金にもできない。
		TestTrue(*FString::Printf(TEXT("巻物 %s の値段は 0"), *Item.Id.ToString()), Item.Price == 0);
		TestTrue(*FString::Printf(TEXT("巻物 %s は職業を決めている"), *Item.Id.ToString()), Item.Jobs.Num() > 0);
		for (const EEvsJob Job : Item.Jobs)
		{
			const bool bCaster = Job == EEvsJob::Priest || Job == EEvsJob::Mage;
			const bool bExists = Data.UnitTypes.ContainsByPredicate([Job](const FEvsUnitTypeDef& T) { return T.Team == EEvsTeam::Ally && T.Job == Job; });
			TestTrue(*FString::Printf(TEXT("巻物 %s の職業 %s は術者で、その職業の味方がいる"), *Item.Id.ToString(), EvsEquipment::JobName(Job)), bCaster && bExists);
		}
	}
	TestTrue(TEXT("巻物がある"), Scrolls.Num() >= 4);

	// 09.05.01.01・02.01：名簿の人（名簿に入れる人物すべて）× 巻物で、覚えられるかが「職業が合う・まだ覚えていない・8 つ未満」と一致する。
	{
		FEvsPartyRoster Roster;
		FString Error;
		for (const FEvsPersonDef& Person : Data.People)
		{
			EvsParty::AddMember(Roster, Person, Error);
		}
		int32 Mismatch = 0;
		int32 CasterCount = 0;
		for (const FEvsPartyMember& Member : Roster.Members)
		{
			const FEvsUnitTypeDef* Type = Data.FindUnitType(Member.UnitType);
			if (!Type)
			{
				++Mismatch;
				continue;
			}
			CasterCount += (Type->Job == EEvsJob::Priest || Type->Job == EEvsJob::Mage) ? 1 : 0;
			for (const FEvsItemDef* Scroll : Scrolls)
			{
				const TArray<FName> Have = EvsScroll::SpellsOf(Member, Type);
				const bool bExpected = Scroll->Jobs.Contains(Type->Job) && !Have.Contains(Scroll->LearnSpell) && Have.Num() < EvsScroll::MaxSpells;
				FString Reason;
				Mismatch += (EvsScroll::CanLearn(Member, Data.UnitTypes, *Scroll, Reason) == bExpected) ? 0 : 1;
			}
		}
		TestEqual(TEXT("人物 × 巻物のすべてで、覚えられるかが資格の決まりと一致する"), Mismatch, 0);
		TestTrue(TEXT("術者（神官・魔導師）の人物がいる"), CasterCount > 0);
	}

	// 09.05.02.01・03.01：条件未達・達成・習得済みの三状態。同じ学習操作を何度送っても、巻物は 1 つしか減らない。習得は MP とは別（MP が無くても覚えられる）。
	{
		const FEvsItemDef* StopScroll = Data.FindItem(TEXT("scroll_stop"));
		const FEvsUnitTypeDef* KaronType = Data.FindUnitType(TEXT("comp_karon"));
		const FEvsUnitTypeDef* HeroType = Data.FindUnitType(TEXT("hero"));
		if (TestNotNull(TEXT("ストップの巻物がある"), StopScroll) && TestNotNull(TEXT("神官カロンの種類がある"), KaronType) && TestNotNull(TEXT("主人公の種類がある"), HeroType))
		{
			TArray<FEvsUnitTypeDef> Types = Data.UnitTypes;
			for (FEvsUnitTypeDef& Type : Types)
			{
				if (Type.Id == KaronType->Id)
				{
					Type.MaxMp = 0.f;	// MP を持たない神官でも、覚えることはできる
				}
			}
			FEvsPartyMember Karon;
			Karon.PersonId = 4;
			Karon.Name = TEXT("カロン");
			Karon.UnitType = KaronType->Id;
			FEvsPartyMember Hero;
			Hero.PersonId = 1;
			Hero.Name = TEXT("主人公");
			Hero.UnitType = HeroType->Id;
			Hero.Protagonist = true;
			FEvsInventoryState Bag;
			EvsInventory::Add(Bag, StopScroll->Id, 3);
			FString Message;
			FString Reason;
			TestFalse(TEXT("条件未達（職業が違う）：主人公は覚えられない"), EvsScroll::CanLearn(Hero, Types, *StopScroll, Reason));
			TestFalse(TEXT("条件未達：覚えさせる操作も断る"), EvsScroll::Learn(Hero, Bag, Types, Data.Spells, *StopScroll, Message));
			TestTrue(TEXT("断ると、巻物も習得の記録も変わらない"), EvsInventory::GetCount(Bag, StopScroll->Id) == 3 && Hero.LearnedSpells.Num() == 0);
			TestTrue(TEXT("条件達成（神官・巻物あり・まだ覚えていない）：覚えられる"), EvsScroll::CanLearn(Karon, Types, *StopScroll, Reason));
			TestTrue(TEXT("MP が 0 の神官でも、ストップ（400 MP）を覚えられる（習得と MP は別）"), EvsScroll::Learn(Karon, Bag, Types, Data.Spells, *StopScroll, Message));
			TestTrue(TEXT("覚えると記録に残り、巻物が 1 つ減る"), Karon.LearnedSpells == TArray<FName>({ TEXT("stop") }) && EvsInventory::GetCount(Bag, StopScroll->Id) == 2);
			for (int32 Resend = 0; Resend < 4; ++Resend)
			{
				Message.Reset();
				TestFalse(*FString::Printf(TEXT("習得済み：同じ操作を送り直しても断る（%d 回目）"), Resend + 1), EvsScroll::Learn(Karon, Bag, Types, Data.Spells, *StopScroll, Message));
				TestFalse(TEXT("断るときは理由が出る"), Message.IsEmpty());
			}
			TestTrue(TEXT("何度送り直しても、巻物は 1 つしか減らず、記録も 1 つのまま"), EvsInventory::GetCount(Bag, StopScroll->Id) == 2 && Karon.LearnedSpells.Num() == 1);
			// 解禁後：魔法の枠に、MP の消費量つきで入る。使えるかは MP しだい（習得の記録は MP で変わらない）。
			FEvsUnitTypeDef KaronNoMp = *KaronType;
			KaronNoMp.MaxMp = 0.f;
			const FEvsUnitSpawnParams Params = EvsGameplay::MakeMemberSpawnParams(KaronNoMp, 0, Karon, INDEX_NONE, Data.Items, Data.Spells, Data.Growth);
			const FEvsSpellSlot* StopSlot = Params.Spells.FindByPredicate([](const FEvsSpellSlot& Slot) { return Slot.Id == FName(TEXT("stop")); });
			TestTrue(TEXT("覚えたストップが魔法の枠にあり、MP の消費量は魔法の定義のまま"), StopSlot && FMath::IsNearlyEqual(StopSlot->MpCost, Data.FindSpell(TEXT("stop"))->MpCost) && Params.MaxMp == 0.f);
			TestTrue(TEXT("人物を出しても、習得の記録は変わらない"), Karon.LearnedSpells == TArray<FName>({ TEXT("stop") }));
		}
	}
	return true;
}

// ================= 10 装備・アイテム =================

// 10.01・10.02・10.03・10.05・10.10 のデータの整合：全品が有効な種類・値を持ち、持てる職業が種類の決まりと矛盾せず、店・宝箱・初期装備・クエストが指す品が実在する。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGiItemDataAcceptTest, "Evs.Game.Item.Acceptance.Data", EvsGiAcceptFlags)
bool FEvsGiItemDataAcceptTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!GiLoadMaster(*this, Data))
	{
		return false;
	}
	const EEvsJob Jobs[] = { EEvsJob::Hero, EEvsJob::Commoner, EEvsJob::Priest, EEvsJob::Mage };

	// 10.01.02.01・10.02.02.01・10.03.02.01：品の ID は重ならず、必須の項目（名前・値段・種類ごとの値）がそろう。装飾品の種類の品は無い（欄をなくした。DEC-174）。
	TSet<FName> Ids;
	int32 Accessories = 0;
	for (const FEvsItemDef& Item : Data.Items)
	{
		bool bDuplicate = false;
		Ids.Add(Item.Id, &bDuplicate);
		TestFalse(*FString::Printf(TEXT("品の ID %s が重ならない"), *Item.Id.ToString()), bDuplicate);
		TestTrue(*FString::Printf(TEXT("品 %s は名前と 0 以上の値段を持つ"), *Item.Id.ToString()), !Item.Name.IsEmpty() && Item.Price >= 0);
		Accessories += Item.Kind == EEvsItemKind::Accessory ? 1 : 0;
		EEvsEquipSlot Slot;
		const bool bEquipKind = EvsEquipment::SlotForKind(Item.Kind, Slot);
		TestTrue(*FString::Printf(TEXT("品 %s：弓だけが届く距離を持つ"), *Item.Id.ToString()), (Item.Kind == EEvsItemKind::Bow) == (Item.RangeM > 0.f));
		TestTrue(*FString::Printf(TEXT("品 %s：装備品でないなら、装備の補正を持たない"), *Item.Id.ToString()),
			bEquipKind || (Item.AttackBonus == 0.f && Item.DefenseBonus == 0.f && Item.MaxHpBonus == 0.f && Item.AgilityBonus == 0.f));
		TestTrue(*FString::Printf(TEXT("品 %s：装備の補正は 0 以上"), *Item.Id.ToString()), Item.AttackBonus >= 0.f && Item.DefenseBonus >= 0.f && Item.MaxHpBonus >= 0.f && Item.AgilityBonus >= 0.f);
		if (bEquipKind)
		{
			// 持てる職業の書き方が、種類の決まりと矛盾しない（剣は主人公・一般、杖は神官・魔導師、弓は一般。書いた職業のうち 1 つは種類の決まりを通る）。
			bool bSomeoneCan = false;
			for (const EEvsJob Job : Jobs)
			{
				bSomeoneCan = bSomeoneCan || GiExpectedCanEquip(Job, Item);
			}
			TestTrue(*FString::Printf(TEXT("装備品 %s は、少なくとも 1 つの職業が持てる"), *Item.Id.ToString()), bSomeoneCan);
		}
		// 10.08.01.01・10.02.02.01：名前だけを変えても、持てる職業と装備の補正は変わらない。
		for (const EEvsJob Job : Jobs)
		{
			FEvsItemDef Renamed = Item;
			Renamed.Name = TEXT("別の名前");
			FString Reason;
			FString Reason2;
			TestEqual(*FString::Printf(TEXT("品 %s・%s：持てるかは種類と職業の決まりのとおり"), *Item.Id.ToString(), EvsEquipment::JobName(Job)), EvsEquipment::CanEquip(Job, Item, Reason), GiExpectedCanEquip(Job, Item));
			TestEqual(*FString::Printf(TEXT("品 %s・%s：名前を変えても持てるかは同じ"), *Item.Id.ToString(), EvsEquipment::JobName(Job)), EvsEquipment::CanEquip(Job, Renamed, Reason2), EvsEquipment::CanEquip(Job, Item, Reason));
		}
	}
	TestEqual(TEXT("装飾品の種類の品は無い（欄をなくした。古い保存のためだけに型は残る）"), Accessories, 0);

	// 10.10.01.01：店の品は、どれも実在し、値段が正しい（買える）。貴重品・巻物（値段 0）は店で売らない。同じ品を 2 度並べない。
	for (const FEvsServiceDef& Service : Data.Scenario.Services)
	{
		TSet<FName> Seen;
		for (const FName ItemId : Service.Items)
		{
			const FEvsItemDef* Item = Data.FindItem(ItemId);
			bool bAlready = false;
			Seen.Add(ItemId, &bAlready);
			TestTrue(*FString::Printf(TEXT("店 %s の品 %s は実在し、値段が 1 以上で、貴重品でない"), *Service.Id.ToString(), *ItemId.ToString()), Item && Item->Price > 0 && Item->Kind != EEvsItemKind::KeyItem);
			TestFalse(*FString::Printf(TEXT("店 %s は品 %s を 2 度並べない"), *Service.Id.ToString(), *ItemId.ToString()), bAlready);
		}
	}
	// 宝箱：品は実在し、数が 1〜99。
	for (const FEvsChestDef& Chest : Data.Scenario.Chests)
	{
		TestTrue(*FString::Printf(TEXT("宝箱 %s の品は実在し、数は 1〜99"), *Chest.Id.ToString()), Data.FindItem(Chest.Item) != nullptr && Chest.Count >= 1 && Chest.Count <= EvsInventory::MaxStack);
	}
	// 初期装備：品が実在し、欄に合い、その人の職業が持てる。
	for (const FEvsPersonDef& Person : Data.People)
	{
		const FEvsUnitTypeDef* Type = Data.FindUnitType(Person.UnitType);
		if (!TestNotNull(*FString::Printf(TEXT("人物 %s の種類がある"), *Person.Name), Type))
		{
			continue;
		}
		const TPair<FName, EEvsEquipSlot> Starts[] = {
			TPair<FName, EEvsEquipSlot>(Person.Weapon, EEvsEquipSlot::Weapon), TPair<FName, EEvsEquipSlot>(Person.Bow, EEvsEquipSlot::Bow),
			TPair<FName, EEvsEquipSlot>(Person.Shield, EEvsEquipSlot::Shield), TPair<FName, EEvsEquipSlot>(Person.Armor, EEvsEquipSlot::Armor),
			TPair<FName, EEvsEquipSlot>(Person.Helmet, EEvsEquipSlot::Helmet) };
		for (const TPair<FName, EEvsEquipSlot>& Start : Starts)
		{
			if (Start.Key.IsNone())
			{
				continue;
			}
			const FEvsItemDef* Item = Data.FindItem(Start.Key);
			EEvsEquipSlot Slot = EEvsEquipSlot::Count;
			FString Reason;
			TestTrue(*FString::Printf(TEXT("%s の初期装備 %s は、実在し、欄に合い、その職業が持てる"), *Person.Name, *Start.Key.ToString()),
				Item && EvsEquipment::SlotForKind(Item->Kind, Slot) && Slot == Start.Value && EvsEquipment::SlotUsable(Type->Job, Slot) && EvsEquipment::CanEquip(Type->Job, *Item, Reason));
		}
	}
	// クエスト：渡す品・報酬の品が実在し、数が正しい。
	for (const FEvsQuestDef& Quest : Data.Quests)
	{
		if (!Quest.TargetItem.IsNone())
		{
			TestTrue(*FString::Printf(TEXT("クエスト %s の集める品は実在する"), *Quest.Id.ToString()), Data.FindItem(Quest.TargetItem) != nullptr);
		}
		if (!Quest.RewardItem.IsNone())
		{
			TestTrue(*FString::Printf(TEXT("クエスト %s の報酬の品は実在し、数が 1〜99"), *Quest.Id.ToString()), Data.FindItem(Quest.RewardItem) != nullptr && Quest.RewardItemCount >= 1 && Quest.RewardItemCount <= EvsInventory::MaxStack);
		}
	}
	return true;
}

// 10.02.03.01・10.07.01.01・10.07.03.01・10.08.01.01・10.08.02.01・10.09.01.01・10.09.03.01：付け替えと装備の効果。
// 付け外し・失敗・つけ直しのどのあとも、品の総数（持ち物 + 付けている分）が変わらない。付け替えの候補と実際に付けられる物が一致する。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGiEquipAcceptTest, "Evs.Game.Item.Acceptance.Equip", EvsGiAcceptFlags)
bool FEvsGiEquipAcceptTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!GiLoadMaster(*this, Data))
	{
		return false;
	}
	auto Item = [&Data](const TCHAR* Id) { return Data.FindItem(Id); };
	const FEvsItemDef* Tanken = Item(TEXT("eq_tanken"));
	const FEvsItemDef* Tetsu = Item(TEXT("eq_tetsu_tsurugi"));
	const FEvsItemDef* Knife = Item(TEXT("eq_leather_knife"));
	const FEvsItemDef* Yumi = Item(TEXT("eq_ki_yumi"));
	const FEvsItemDef* Tate = Item(TEXT("eq_tetsu_tate"));
	const FEvsItemDef* Yoroi = Item(TEXT("eq_tetsu_yoroi"));
	const FEvsItemDef* Kabuto = Item(TEXT("eq_tetsu_kabuto"));
	const FEvsItemDef* KeyCharm = Item(TEXT("key_mamorifuda"));
	const FEvsItemDef* Potion = Item(TEXT("potion"));
	if (!TestTrue(TEXT("使う品がそろっている"), Tanken && Tetsu && Knife && Yumi && Tate && Yoroi && Kabuto && KeyCharm && Potion))
	{
		return false;
	}
	const FName AllIds[] = { Tanken->Id, Tetsu->Id, Knife->Id, Yumi->Id, Tate->Id, Yoroi->Id, Kabuto->Id, KeyCharm->Id, Potion->Id };
	auto Conserved = [&AllIds](const FEvsInventoryState& Inv, const FEvsPartyRoster& Roster, const TMap<FName, int32>& Expected)
	{
		for (const FName Id : AllIds)
		{
			if (GiTotalOwned(Inv, Roster, Id) != Expected.FindRef(Id))
			{
				return false;
			}
		}
		return true;
	};

	// 10.07.01.01・10.02.03.01：2 人（主人公と一般の仲間）と共有の袋。付け替え・付け直し・別の人への移し替えのあとも、各品の総数が変わらない。
	{
		FEvsPartyRoster Roster = GiMakeRoster();
		FEvsPartyMember& Hero = Roster.Members[0];
		FEvsPartyMember& Commoner = Roster.Members[3];	// 傭兵 A（一般の仲間の職業）
		FEvsInventoryState Bag;
		EvsInventory::Add(Bag, Tanken->Id, 1);
		EvsInventory::Add(Bag, Tetsu->Id, 1);
		EvsInventory::Add(Bag, Yumi->Id, 1);
		EvsInventory::Add(Bag, Potion->Id, 5);
		TMap<FName, int32> Expected;
		for (const FName Id : AllIds)
		{
			Expected.Add(Id, GiTotalOwned(Bag, Roster, Id));
		}
		FString Error;
		TestTrue(TEXT("主人公がたんけんを付ける"), EvsEquipment::Equip(Hero, Bag, *Tanken, Error));
		TestTrue(TEXT("付けても、品の総数は変わらない"), Conserved(Bag, Roster, Expected));
		TestFalse(TEXT("同じ 1 つを、もう 1 人（傭兵 A）に付けられない（袋に無い）"), EvsEquipment::Equip(Commoner, Bag, *Tanken, Error));
		TestTrue(TEXT("断られても、総数も付けている物も変わらない"), Conserved(Bag, Roster, Expected) && Commoner.Weapon.IsNone() && Hero.Weapon == Tanken->Id);
		TestTrue(TEXT("主人公がてつのつるぎに付け替えると、前のたんけんは袋へ 1 つだけ戻る"), EvsEquipment::Equip(Hero, Bag, *Tetsu, Error) && EvsInventory::GetCount(Bag, Tanken->Id) == 1 && Conserved(Bag, Roster, Expected));
		TestTrue(TEXT("主人公から外して、傭兵 A に付ける（移し替え）"), EvsEquipment::Unequip(Hero, Bag, EEvsEquipSlot::Weapon) && EvsEquipment::Equip(Commoner, Bag, *Tetsu, Error) && Conserved(Bag, Roster, Expected));
		TestTrue(TEXT("移し替えたあと、てつのつるぎを持っているのは傭兵 A だけ"), Commoner.Weapon == Tetsu->Id && Hero.Weapon.IsNone() && EvsInventory::GetCount(Bag, Tetsu->Id) == 0);
		// 剣と弓は同時に持てる（一般の仲間）。別々の欄をふさぐので、占有は競合しない。外された品は袋へ一度だけ戻る。
		TestTrue(TEXT("傭兵 A が弓を付ける（剣と同時）"), EvsEquipment::Equip(Commoner, Bag, *Yumi, Error) && Commoner.Weapon == Tetsu->Id && Commoner.Bow == Yumi->Id && Conserved(Bag, Roster, Expected));
		TestTrue(TEXT("傭兵 A の剣をたんけんへ替えると、てつのつるぎが 1 つだけ袋へ戻り、弓はそのまま"), EvsEquipment::Equip(Commoner, Bag, *Tanken, Error)
			&& EvsInventory::GetCount(Bag, Tetsu->Id) == 1 && Commoner.Bow == Yumi->Id && Conserved(Bag, Roster, Expected));
		// 人が名簿から外れるとき（傭兵が倒れる・維持費で去る）の、付けている物の行き先はまだ決まっていない（実装は物ごと消える）。ここでは、先に外して袋へ戻した場合だけを確かめる。
		TestTrue(TEXT("離れる前に全部外せば、品の総数は変わらない"), EvsEquipment::Unequip(Commoner, Bag, EEvsEquipSlot::Weapon) && EvsEquipment::Unequip(Commoner, Bag, EEvsEquipSlot::Bow) && Conserved(Bag, Roster, Expected));
	}

	// 10.07.03.01・10.08.02.01：袋がいっぱい（同じ品が 99）のとき、外れる物の戻り先が無い付け替え・取り外しは、何も変えずに断る。
	{
		FEvsPartyRoster Roster = GiMakeRoster();
		FEvsPartyMember& Hero = Roster.Members[0];
		Hero.Weapon = Tanken->Id;
		FEvsInventoryState Bag;
		EvsInventory::Add(Bag, Tanken->Id, EvsInventory::MaxStack);
		EvsInventory::Add(Bag, Knife->Id, 1);
		const FEvsInventoryState BagBefore = Bag;
		const FEvsPartyMember HeroBefore = Hero;
		FString Error;
		TestFalse(TEXT("外れるたんけんの戻り先（99 個で満杯）が無いと、付け替えを断る"), EvsEquipment::Equip(Hero, Bag, *Knife, Error));
		TestFalse(TEXT("断る理由が出る"), Error.IsEmpty());
		TestTrue(TEXT("断ったあとも、付けている物も袋も交換前のまま"), GiSameEquipment(Hero, HeroBefore) && GiSameInventory(Bag, BagBefore));
		TestFalse(TEXT("満杯の袋へは外せない"), EvsEquipment::Unequip(Hero, Bag, EEvsEquipSlot::Weapon));
		TestTrue(TEXT("外せなかったときも、装備参照と袋は元のまま"), GiSameEquipment(Hero, HeroBefore) && GiSameInventory(Bag, BagBefore));
	}

	// 10.04・10.05：装備品でない品（消耗品・貴重品）は付けられず、何も変わらない。
	{
		FEvsPartyMember Hero = GiMakeRoster().Members[0];
		FEvsInventoryState Bag;
		EvsInventory::Add(Bag, KeyCharm->Id, 1);
		EvsInventory::Add(Bag, Potion->Id, 2);
		const FEvsInventoryState BagBefore = Bag;
		FString Error;
		TestFalse(TEXT("貴重品は付けられない"), EvsEquipment::Equip(Hero, Bag, *KeyCharm, Error));
		TestFalse(TEXT("消耗品も付けられない"), EvsEquipment::Equip(Hero, Bag, *Potion, Error));
		TestTrue(TEXT("断っても、袋も装備も変わらない"), GiSameInventory(Bag, BagBefore) && GiSameEquipment(Hero, GiMakeRoster().Members[0]));
	}

	// 10.09.01.01：付け外しを繰り返しても能力が戻る。同じ装備の更新を何度送っても、補正は重ならない。
	{
		FEvsPartyMember Hero = GiMakeRoster().Members[0];
		FEvsInventoryState Bag;
		EvsInventory::Add(Bag, Tetsu->Id, 2);
		const FEvsEquipBonus None = EvsEquipment::Sum(Hero, Data.Items);
		FString Error;
		FEvsEquipBonus First;
		for (int32 Round = 0; Round < 6; ++Round)
		{
			EvsEquipment::Equip(Hero, Bag, *Tetsu, Error);
			const FEvsEquipBonus On = EvsEquipment::Sum(Hero, Data.Items);
			if (Round == 0)
			{
				First = On;
			}
			TestTrue(*FString::Printf(TEXT("%d 回目：付けた補正は毎回同じ（強さ 28）"), Round + 1), FMath::IsNearlyEqual(On.Attack, 28.f) && FMath::IsNearlyEqual(On.Attack, First.Attack));
			EvsEquipment::Equip(Hero, Bag, *Tetsu, Error);	// 同じ品の付け直し（更新の再送）。袋に予備があれば、付け替えても同じ
			TestTrue(*FString::Printf(TEXT("%d 回目：同じ装備を付け直しても、補正は重ならず、袋の数も変わらない"), Round + 1),
				FMath::IsNearlyEqual(EvsEquipment::Sum(Hero, Data.Items).Attack, 28.f) && EvsInventory::GetCount(Bag, Tetsu->Id) == 1);
			EvsEquipment::Unequip(Hero, Bag, EEvsEquipSlot::Weapon);
			const FEvsEquipBonus Off = EvsEquipment::Sum(Hero, Data.Items);
			TestTrue(*FString::Printf(TEXT("%d 回目：外すと補正は 0 に戻る"), Round + 1), Off.Attack == None.Attack && Off.Defense == None.Defense && Off.MaxHp == None.MaxHp && EvsInventory::GetCount(Bag, Tetsu->Id) == 2);
		}
	}

	// 10.09.03.01：同じ種類の効果（守り）を持つ複数の装備は合算され、1 つずつ外すと、残りの分だけになる。
	{
		FEvsPartyMember Hero = GiMakeRoster().Members[0];
		FEvsInventoryState Bag;
		for (const FEvsItemDef* Def : { Tate, Yoroi, Kabuto })
		{
			EvsInventory::Add(Bag, Def->Id, 1);
		}
		FString Error;
		for (const FEvsItemDef* Def : { Tate, Yoroi, Kabuto })
		{
			TestTrue(*FString::Printf(TEXT("%s を付ける"), *Def->Name), EvsEquipment::Equip(Hero, Bag, *Def, Error));
		}
		TestTrue(TEXT("盾・鎧・兜の守り（各 8）は合算されて 24"), FMath::IsNearlyEqual(EvsEquipment::Sum(Hero, Data.Items).Defense, 24.f));
		EvsEquipment::Unequip(Hero, Bag, EEvsEquipSlot::Armor);
		TestTrue(TEXT("鎧を外すと 16（残りの分だけ）"), FMath::IsNearlyEqual(EvsEquipment::Sum(Hero, Data.Items).Defense, 16.f));
		EvsEquipment::Unequip(Hero, Bag, EEvsEquipSlot::Helmet);
		EvsEquipment::Unequip(Hero, Bag, EEvsEquipSlot::Shield);
		TestTrue(TEXT("全部外すと 0"), FMath::IsNearlyEqual(EvsEquipment::Sum(Hero, Data.Items).Defense, 0.f));
	}

	// 10.08.01.01・10.01.03.01：画面の付け替えの候補（NextChoice）と、実際に付けられる物が同じ。全品を 1 つずつ持つ袋で、職業ごと・欄ごとに確かめる。
	{
		FEvsInventoryState AllBag;
		for (const FEvsItemDef& Def : Data.Items)
		{
			EEvsEquipSlot Slot;
			if (EvsEquipment::SlotForKind(Def.Kind, Slot))
			{
				EvsInventory::Add(AllBag, Def.Id, 1);
			}
		}
		const EEvsJob Jobs[] = { EEvsJob::Hero, EEvsJob::Commoner, EEvsJob::Priest, EEvsJob::Mage };
		for (const EEvsJob Job : Jobs)
		{
			for (int32 SlotIndex = 0; SlotIndex < static_cast<int32>(EEvsEquipSlot::Count); ++SlotIndex)
			{
				const EEvsEquipSlot Slot = static_cast<EEvsEquipSlot>(SlotIndex);
				if (!EvsEquipment::SlotUsable(Job, Slot))
				{
					continue;
				}
				// 期待：マスターデータの順で、この欄に入り、この職業が持てる品。
				TArray<FName> Expected;
				for (const FEvsItemDef& Def : Data.Items)
				{
					EEvsEquipSlot DefSlot;
					if (EvsEquipment::SlotForKind(Def.Kind, DefSlot) && DefSlot == Slot && GiExpectedCanEquip(Job, Def))
					{
						Expected.Add(Def.Id);
					}
				}
				// 実際：空の人から始めて、決める → 付ける を繰り返したときに選ばれる品の並び。
				FEvsPartyMember Wearer;
				FEvsInventoryState Bag = AllBag;
				TArray<FName> Offered;
				bool bAllEquipped = true;
				FString Error;
				FName Next = EvsEquipment::NextChoice(Wearer, Bag, Data.Items, Slot, Job);
				while (!Next.IsNone() && Offered.Num() < 200)
				{
					Offered.Add(Next);
					const FEvsItemDef* Def = Data.FindItem(Next);
					bAllEquipped = bAllEquipped && Def && EvsEquipment::Equip(Wearer, Bag, *Def, Error);
					Next = EvsEquipment::NextChoice(Wearer, Bag, Data.Items, Slot, Job);
				}
				TestTrue(*FString::Printf(TEXT("%s の %s：候補はこの職業が持てる品だけで、全部（%d 品）そろう"), EvsEquipment::JobName(Job), EvsEquipment::SlotName(Slot), Expected.Num()), Offered == Expected);
				TestTrue(*FString::Printf(TEXT("%s の %s：候補にした品は、実際に付けられる"), EvsEquipment::JobName(Job), EvsEquipment::SlotName(Slot)), bAllEquipped);
				const FEvsItemDef* Best = EvsEquipment::FindBest(AllBag, Data.Items, Slot, Job);
				TestTrue(*FString::Printf(TEXT("%s の %s：いちばん強い物も、持てる品の中から選ぶ"), EvsEquipment::JobName(Job), EvsEquipment::SlotName(Slot)), (Best == nullptr) == (Expected.Num() == 0) && (!Best || Expected.Contains(Best->Id)));
			}
		}
	}
	return true;
}

// 10.07.02.01・10.10：持ち物の数（同じ品は 99 個まで）と、店での取得。上限の直前・一致・超過で、数が決まりどおりで、失敗したときは何も変わらない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGiInventoryAcceptTest, "Evs.Game.Item.Acceptance.Inventory", EvsGiAcceptFlags)
bool FEvsGiInventoryAcceptTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!GiLoadMaster(*this, Data))
	{
		return false;
	}
	const FEvsItemDef* Potion = Data.FindItem(TEXT("potion"));
	const FEvsItemDef* Antidote = Data.FindItem(TEXT("antidote"));
	if (!TestTrue(TEXT("がんやくとどくけしがある"), Potion && Antidote))
	{
		return false;
	}
	// 上限の直前（98）・一致（99）・超過。
	{
		FEvsInventoryState Bag;
		EvsInventory::Add(Bag, Potion->Id, 98);
		FEvsInventoryState Before = Bag;
		TestFalse(TEXT("98 個に 2 個は足せない（99 を超える）"), EvsInventory::Add(Bag, Potion->Id, 2));
		TestTrue(TEXT("足せなかったとき、一部も足さない"), GiSameInventory(Bag, Before) && EvsInventory::GetCount(Bag, Potion->Id) == 98);
		TestTrue(TEXT("98 個に 1 個は足せて、ちょうど 99"), EvsInventory::Add(Bag, Potion->Id, 1) && EvsInventory::GetCount(Bag, Potion->Id) == 99);
		Before = Bag;
		TestFalse(TEXT("99 個に 1 個は足せない"), EvsInventory::Add(Bag, Potion->Id, 1));
		TestTrue(TEXT("足せなかったとき、数は 99 のまま"), GiSameInventory(Bag, Before));
		TestTrue(TEXT("99 個は、別の品の上限に関わらない（上限は品ごと）"), EvsInventory::Add(Bag, Antidote->Id, EvsInventory::MaxStack) && EvsInventory::GetCount(Bag, Potion->Id) == 99);
		TestTrue(TEXT("1 つ使えば、また 1 つ足せる"), EvsInventory::Remove(Bag, Potion->Id, 1) && EvsInventory::Add(Bag, Potion->Id, 1) && EvsInventory::GetCount(Bag, Potion->Id) == 99);
	}
	// 10.10.02.01・10.10.03.01：店で買う。満杯・お金不足は買えず、お金も数も変わらない。買った後の再試行は、成立した回数だけ数が増える。
	{
		FEvsInventoryState Bag;
		Bag.Gold = 1000;
		EvsInventory::Add(Bag, Potion->Id, 99);
		const FEvsInventoryState Before = Bag;
		FString Error;
		TestFalse(TEXT("99 個持っているとき、買えない"), EvsServices::Buy(Bag, *Potion, Error));
		TestFalse(TEXT("買えない理由が出る"), Error.IsEmpty());
		TestTrue(TEXT("買えなかったとき、お金も数も変わらない（品もお金も消えない）"), GiSameInventory(Bag, Before));
		EvsInventory::Remove(Bag, Potion->Id, 1);
		TestTrue(TEXT("98 個なら買える"), EvsServices::Buy(Bag, *Potion, Error));
		TestTrue(TEXT("買うと 99 個になり、お金は値段の分だけ減る"), EvsInventory::GetCount(Bag, Potion->Id) == 99 && Bag.Gold == 1000 - Potion->Price);
		const FEvsInventoryState Full = Bag;
		for (int32 Retry = 0; Retry < 3; ++Retry)
		{
			TestFalse(*FString::Printf(TEXT("満杯で買い直しても買えない（%d 回目）"), Retry + 1), EvsServices::Buy(Bag, *Potion, Error));
		}
		TestTrue(TEXT("何度送り直しても、数もお金も変わらない"), GiSameInventory(Bag, Full));
		FEvsInventoryState Poor;
		Poor.Gold = Potion->Price - 1;
		const FEvsInventoryState PoorBefore = Poor;
		TestFalse(TEXT("お金が 1 足りないと買えない"), EvsServices::Buy(Poor, *Potion, Error));
		TestTrue(TEXT("お金不足で断っても、何も変わらない"), GiSameInventory(Poor, PoorBefore));
	}
	// 売る：売値は買値の半分。売れない品（値段 0）は、売れず、数もお金も変わらない。
	{
		FEvsInventoryState Bag;
		EvsInventory::Add(Bag, Potion->Id, 2);
		FString Error;
		TestTrue(TEXT("がんやくを 1 つ売る"), EvsServices::Sell(Bag, *Potion, Error));
		TestTrue(TEXT("売値は買値の半分（切り捨て）で、数が 1 つ減る"), Bag.Gold == Potion->Price / 2 && EvsInventory::GetCount(Bag, Potion->Id) == 1);
		const FEvsInventoryState Before = Bag;
		TestFalse(TEXT("持っていない品は売れない"), EvsServices::Sell(Bag, *Antidote, Error));
		TestTrue(TEXT("売れなかったとき、何も変わらない"), GiSameInventory(Bag, Before));
	}
	// 10.10.01.01：複数の取得経路（買う・宝箱・報酬）は、どれも同じ上限を通る。買う・足す・クエストの報酬のどれでも、99 を超えて持てない。
	{
		FEvsInventoryState Bag;
		Bag.Gold = 500;
		TestTrue(TEXT("買って 1 つ持つ"), [&Bag, Potion]() { FString Error; return EvsServices::Buy(Bag, *Potion, Error); }());
		TestTrue(TEXT("宝箱や報酬（足す）でも 98 まで足せる"), EvsInventory::Add(Bag, Potion->Id, 98) && EvsInventory::GetCount(Bag, Potion->Id) == 99);
		TestFalse(TEXT("足す経路でも、99 を超えられない"), EvsInventory::HasRoom(Bag, Potion->Id, 1));
	}
	return true;
}

// 10.05.01〜03：貴重品と、値段 0 の品（巻物・伝説の武具）の特別扱い。通常品との違いを資料（データ）から説明でき、売る・付ける・使う入口で在庫と所持金が変わらない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGiKeyItemAcceptTest, "Evs.Game.Item.Acceptance.KeyItem", EvsGiAcceptFlags)
bool FEvsGiKeyItemAcceptTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!GiLoadMaster(*this, Data))
	{
		return false;
	}
	int32 KeyCount = 0;
	for (const FEvsItemDef& Item : Data.Items)
	{
		const bool bKey = Item.Kind == EEvsItemKind::KeyItem;
		KeyCount += bKey ? 1 : 0;
		if (bKey)
		{
			EEvsEquipSlot Slot;
			TestTrue(*FString::Printf(TEXT("貴重品 %s は値段 0・装備の欄が無い・巻物でもない"), *Item.Id.ToString()), Item.Price == 0 && !EvsEquipment::SlotForKind(Item.Kind, Slot) && !EvsScroll::IsScroll(Item));
			TestTrue(*FString::Printf(TEXT("貴重品 %s は回復の品ではない（使っても効かない）"), *Item.Id.ToString()), Item.HealAmount == 0.f && Item.MpRestore == 0.f && Item.CurePoison == 0);
		}
		if (Item.Price == 0)
		{
			// 売る入口：売れず、数もお金も変わらない。
			FEvsInventoryState Bag;
			Bag.Gold = 123;
			EvsInventory::Add(Bag, Item.Id, 1);
			const FEvsInventoryState Before = Bag;
			FString Error;
			TestEqual(*FString::Printf(TEXT("値段 0 の品 %s の売値は 0"), *Item.Id.ToString()), EvsServices::SellPrice(Item), 0);
			TestFalse(*FString::Printf(TEXT("値段 0 の品 %s は売れない"), *Item.Id.ToString()), EvsServices::Sell(Bag, Item, Error));
			TestTrue(*FString::Printf(TEXT("売れなかったとき、%s の数も所持金も変わらない"), *Item.Id.ToString()), GiSameInventory(Bag, Before));
		}
	}
	TestTrue(TEXT("貴重品がある"), KeyCount > 0);

	// 貴重品を付ける入口：付けられず、持ち物も装備も変わらない。
	{
		FEvsPartyMember Hero = GiMakeRoster().Members[0];
		FEvsInventoryState Bag;
		for (const FEvsItemDef& Item : Data.Items)
		{
			if (Item.Kind == EEvsItemKind::KeyItem)
			{
				EvsInventory::Add(Bag, Item.Id, 1);
			}
		}
		const FEvsInventoryState Before = Bag;
		bool bAnyEquipped = false;
		for (const FEvsItemDef& Item : Data.Items)
		{
			FString Error;
			bAnyEquipped = bAnyEquipped || (Item.Kind == EEvsItemKind::KeyItem && EvsEquipment::Equip(Hero, Bag, Item, Error));
		}
		TestFalse(TEXT("どの貴重品も装備できない"), bAnyEquipped);
		TestTrue(TEXT("断ったあと、持ち物も装備も変わらない"), GiSameInventory(Bag, Before) && GiSameEquipment(Hero, GiMakeRoster().Members[0]));
	}
	return true;
}

// 10.10.01.01・10.10.02.01・10.10.03.01：宝箱（取得元）。満杯に近いときは入る分だけ受け取り、残りは箱に残って消えない（DEC-246）。空きができれば残りを受け取れ、全部受け取った宝箱は、通知を重ねても何も出ない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGiChestAcceptTest, "Evs.Game.Item.Acceptance.Chest", EvsGiAcceptFlags)
bool FEvsGiChestAcceptTest::RunTest(const FString& Parameters)
{
	FGiRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	FEvsChestDef Def;
	Def.Id = TEXT("gi_accept_chest");
	Def.Item = TEXT("potion");
	Def.Count = 3;
	AEvsChest* Chest = Rig.World->SpawnActor<AEvsChest>(FVector(0.0, 0.0, 0.0), FRotator::ZeroRotator);
	AEvsChest* Twin = Rig.World->SpawnActor<AEvsChest>(FVector(0.0, 500.0, 0.0), FRotator::ZeroRotator);
	if (TestNotNull(TEXT("宝箱を置ける"), Chest) && TestNotNull(TEXT("同じ ID の宝箱をもう 1 つ置ける"), Twin))
	{
		Chest->Setup(Def);
		Twin->Setup(Def);
		const FName Flag = Chest->GetFlagName();
		FString Message;
		// 満杯に近い（97 個に 3 個）：入る 2 個だけ受け取り、残りの 1 個は箱に残る。空の印は立たない（DEC-246）。
		Rig.Inventory->SetState(FEvsInventoryState());
		Rig.Inventory->AddItem(TEXT("potion"), 97);
		TestTrue(TEXT("97 個持っているとき、3 個入りの宝箱からは入る分を受け取れる"), Chest->Interact(nullptr, Message));
		TestTrue(FString::Printf(TEXT("残りが箱にあることを知らせる（%s）"), *Message), Message.Contains(TEXT("残りは宝箱に入ったまま")));
		TestTrue(TEXT("受け取ったのは 2 個で 99 個になり、空の印は立たない（中身が消えない）"), !Rig.Progress->HasFlag(Flag) && Rig.Inventory->GetCount(TEXT("potion")) == 99);
		TestFalse(TEXT("99 個のままでは、もう受け取れない"), Chest->Interact(nullptr, Message));
		TestEqual(TEXT("受け取れなかったとき、持ち物は変わらない"), Rig.Inventory->GetCount(TEXT("potion")), 99);
		// 空きができれば残りを受け取れる（失敗後の再取得）。
		Rig.Inventory->RemoveItem(TEXT("potion"), 1);
		TestTrue(TEXT("空きができたら残りを受け取れる"), Chest->Interact(nullptr, Message));
		TestTrue(TEXT("残りの 1 個を受け取ると 99 個になり、空の印が立つ"), Rig.Inventory->GetCount(TEXT("potion")) == 99 && Rig.Progress->HasFlag(Flag));
		// 通知の再送：同じ宝箱を何度調べても、同じ ID の別の宝箱を調べても、受け取りは 1 回分だけ。
		Rig.Inventory->RemoveItem(TEXT("potion"), 10);
		for (int32 Resend = 0; Resend < 3; ++Resend)
		{
			TestFalse(*FString::Printf(TEXT("開けた宝箱をもう一度調べても受け取れない（%d 回目）"), Resend + 1), Chest->Interact(nullptr, Message));
		}
		TestFalse(TEXT("同じ ID の宝箱も、開いた印を共有しているので受け取れない"), Twin->Interact(nullptr, Message));
		TestEqual(TEXT("再送しても、持ち物は 1 回分（89 個）のまま"), Rig.Inventory->GetCount(TEXT("potion")), 89);
		// 実在しない品の宝箱は、開かず、印も立たない（品だけ消えて開くことが無い）。
		FEvsChestDef Broken = Def;
		Broken.Id = TEXT("gi_accept_chest_broken");
		Broken.Item = TEXT("no_such_item");
		AEvsChest* BrokenChest = Rig.World->SpawnActor<AEvsChest>(FVector(500.0, 0.0, 0.0), FRotator::ZeroRotator);
		if (TestNotNull(TEXT("壊れた宝箱を置ける"), BrokenChest))
		{
			BrokenChest->Setup(Broken);
			// 知らない品を受け取ろうとした誤りは、記録に 1 回出る（データの誤りを見つけるため。出てよい）。
			AddExpectedMessage(TEXT("マスターデータに無い品物は受け取れません: no_such_item"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1, false);
			TestFalse(TEXT("実在しない品の宝箱は開けられない"), BrokenChest->Interact(nullptr, Message));
			TestFalse(TEXT("開けられなかった宝箱の印は立たない"), Rig.Progress->HasFlag(BrokenChest->GetFlagName()));
		}
	}
	Rig.Close(*this);
	return true;
}

// 10.04.01〜03：消耗品（がんやく）。全員満タン・倒れている人・対象なしでは使わず、品も減らない。効いたときは 1 つだけ減る。品が無いときは何も起こらない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGiConsumableAcceptTest, "Evs.Game.Item.Acceptance.Consumable", EvsGiAcceptFlags)
bool FEvsGiConsumableAcceptTest::RunTest(const FString& Parameters)
{
	FGiRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	int32 GruntIndex = INDEX_NONE;
	const FEvsUnitTypeDef* Grunt = Rig.Master->Get().FindUnitType(TEXT("enemy_grunt"), &GruntIndex);
	const FEvsItemDef* Potion = Rig.Master->Get().FindItem(TEXT("potion"));
	if (TestNotNull(TEXT("敵の種類 enemy_grunt がある"), Grunt) && TestNotNull(TEXT("がんやくがある"), Potion) && TestTrue(TEXT("がんやくは体力を回復する"), Potion->HealAmount > 0.f))
	{
		const float Heal = Potion->HealAmount;
		const int32 Hurt = Rig.SpawnAlly(GruntIndex, FVector(500.0, 0.0, 0.0), 2000.f, 0);
		const int32 Full = Rig.SpawnAlly(GruntIndex, FVector(600.0, 0.0, 0.0), 2000.f, 0);
		const int32 Down = Rig.SpawnAlly(GruntIndex, FVector(700.0, 0.0, 0.0), 2000.f, 0);
		Rig.Tick(GiFrameSec);
		Rig.Units->SetUnitHealth(Hurt, 100.f);
		Rig.Units->SetUnitHealth(Down, 0.f);
		Rig.Inventory->SetState(FEvsInventoryState());
		Rig.Inventory->AddItem(Potion->Id, 1);
		FString Message;
		float Hp = 0.f;
		float MaxHp = 0.f;

		// 10.04.01.01・10.04.03.01：効く人がいなければ使わず、理由が出て、品は減らない。
		TestFalse(TEXT("全員満タンなら使わない"), Rig.Battle->UseHealItemOnUnits(Potion->Id, { Full }, Message));
		TestFalse(TEXT("理由が出る"), Message.IsEmpty());
		TestEqual(TEXT("使わなかったので、がんやくは減らない"), Rig.Inventory->GetCount(Potion->Id), 1);
		TestFalse(TEXT("倒れている人だけでも使わない"), Rig.Battle->UseHealItemOnUnits(Potion->Id, { Down }, Message));
		TestTrue(TEXT("倒れている人の体力は 0 のまま（無効な対象には効かない）"), !Rig.Units->GetUnitHealth(Down, Hp, MaxHp) || Hp <= 0.f);
		TestFalse(TEXT("対象が 1 人もいなければ使わない"), Rig.Battle->UseHealItemOnUnits(Potion->Id, TArray<int32>(), Message));
		TestFalse(TEXT("もういない人（存在しない単位）だけでも使わない"), Rig.Battle->UseHealItemOnUnits(Potion->Id, { 987654321 }, Message));
		TestEqual(TEXT("どの失敗でも、がんやくは減らない"), Rig.Inventory->GetCount(Potion->Id), 1);

		// 10.04.02.01：傷ついた人・満タンの人・倒れている人を並べて使うと、1 つ減り、傷ついた人だけに効く。
		TestTrue(TEXT("傷ついた人がいれば使える"), Rig.Battle->UseHealItemOnUnits(Potion->Id, { Hurt, Full, Down }, Message));
		TestEqual(TEXT("がんやくは 1 つだけ減る（人数分は減らない）"), Rig.Inventory->GetCount(Potion->Id), 0);
		TestTrue(TEXT("傷ついた人の体力が、回復の量だけ増える"), Rig.Units->GetUnitHealth(Hurt, Hp, MaxHp) && FMath::IsNearlyEqual(Hp, 100.f + Heal, 1.f));
		TestTrue(TEXT("満タンの人は満タンのまま"), Rig.Units->GetUnitHealth(Full, Hp, MaxHp) && FMath::IsNearlyEqual(Hp, MaxHp));
		TestTrue(TEXT("倒れている人は 0 のまま（生き返らない）"), !Rig.Units->GetUnitHealth(Down, Hp, MaxHp) || Hp <= 0.f);

		// 残りが 0：もう一度使っても、効果は増えず、品も負にならない。
		Rig.Units->GetUnitHealth(Hurt, Hp, MaxHp);
		const float AfterFirst = Hp;
		TestFalse(TEXT("品が無いとき、使えない"), Rig.Battle->UseHealItemOnUnits(Potion->Id, { Hurt }, Message));
		TestTrue(TEXT("使えなかったので、体力は増えず、品は 0 のまま"), Rig.Units->GetUnitHealth(Hurt, Hp, MaxHp) && FMath::IsNearlyEqual(Hp, AfterFirst) && Rig.Inventory->GetCount(Potion->Id) == 0);

		// 回復の品でないもの（貴重品・たま・巻物）は、使えず、減らない。
		for (const TCHAR* Other : { TEXT("key_mamorifuda"), TEXT("ball_adan"), TEXT("scroll_stop") })
		{
			Rig.Inventory->AddItem(Other, 1);
			TestFalse(*FString::Printf(TEXT("%s は回復に使えない"), Other), Rig.Battle->UseHealItemOnUnits(Other, { Hurt }, Message));
			TestEqual(*FString::Printf(TEXT("%s は減らない"), Other), Rig.Inventory->GetCount(Other), 1);
		}
		// どくけし：毒の人がいなければ使わず、減らない。
		Rig.Inventory->AddItem(TEXT("antidote"), 1);
		TestFalse(TEXT("毒の人がいなければ、どくけしは使わない"), Rig.Battle->UseHealItemOnUnits(TEXT("antidote"), { Hurt, Full }, Message));
		TestEqual(TEXT("どくけしは減らない"), Rig.Inventory->GetCount(TEXT("antidote")), 1);
	}
	Rig.Close(*this);
	return true;
}

// 10.06.02・10.06.03・10.10.02・09.02：クエストの報酬と、集める品（物語の品の代わり）。報酬の品が持ち物に入らないときは報告を受けず、品もお金も経験値も消えない。
// 集めた品は報告で 1 回だけ渡り、報告を重ねても二重に取れない。取得前・取得後・報告後に保存して読み戻しても、品の数と進み具合が同じ。クエストの経験値でレベルが上がると知らせが出る。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGiQuestRewardAcceptTest, "Evs.Game.Item.Acceptance.QuestReward", EvsGiAcceptFlags)
bool FEvsGiQuestRewardAcceptTest::RunTest(const FString& Parameters)
{
	FGiRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	UGameInstance* GameInstance = Rig.World->GetGameInstance();
	UEvsQuestSubsystem* Quests = GameInstance->GetSubsystem<UEvsQuestSubsystem>();
	UEvsNoticeSubsystem* Notice = GameInstance->GetSubsystem<UEvsNoticeSubsystem>();
	const FEvsQuestDef* Hunt = Rig.Master->Get().FindQuest(TEXT("q_first_hunt"));
	const FEvsQuestDef* Gather = Rig.Master->Get().FindQuest(TEXT("q_gather"));
	if (TestNotNull(TEXT("クエスト"), Quests) && TestNotNull(TEXT("お知らせ"), Notice) && TestNotNull(TEXT("魔物退治（報酬にがんやく 2 つと経験値）"), Hunt) && TestNotNull(TEXT("薬あつめ（がんやくを集める）"), Gather)
		&& TestTrue(TEXT("魔物退治の報酬はがんやく 2 つ・経験値 60"), Hunt->RewardItem == FName(TEXT("potion")) && Hunt->RewardItemCount == 2 && Hunt->RewardExp == 60))
	{
		auto Log = [Quests](FName Id) { return EvsQuest::Find(Quests->GetLog(), Id); };
		// 報酬の品が入らない（がんやく 99 個）：報告を受けず、品・お金・経験値は元のまま。
		Rig.Inventory->SetState(FEvsInventoryState());
		for (int32 Kill = 0; Kill < Hunt->TargetCount; ++Kill)
		{
			if (Kill == 0)
			{
				Quests->Accept(Hunt->Id);
			}
			Quests->NotifyKill(Hunt->TargetUnitType);
		}
		TestTrue(TEXT("目標を果たすと報告待ち"), Log(Hunt->Id) && Log(Hunt->Id)->State == EEvsQuestState::Completed);
		Rig.Inventory->AddItem(TEXT("potion"), 99);
		const FEvsPartyMember* HeroBefore = EvsParty::FindProtagonist(Rig.Party->GetRoster());
		FEvsPartyMember HeroExpected = HeroBefore ? *HeroBefore : FEvsPartyMember();
		const FEvsInventoryState BagBefore = Rig.Inventory->GetState();
		FString Message;
		TestFalse(TEXT("がんやくが 99 個のとき、報酬の品（2 個）が入らないので報告を受けない"), Quests->Report(Hunt->Id, Message));
		TestFalse(TEXT("断る理由が出る"), Message.IsEmpty());
		const FEvsPartyMember* HeroKept = EvsParty::FindProtagonist(Rig.Party->GetRoster());
		TestTrue(TEXT("断ったあとも、品・お金・経験値は元のまま（品だけ消えて達成になることが無い）"),
			GiSameInventory(Rig.Inventory->GetState(), BagBefore) && HeroKept && HeroKept->Level == HeroExpected.Level && HeroKept->Exp == HeroExpected.Exp);
		TestTrue(TEXT("クエストは報告待ちのまま（空きができたらまた報告できる）"), Log(Hunt->Id) && Log(Hunt->Id)->State == EEvsQuestState::Completed);
		// 空きができたら報告できる。報酬は 1 回だけ。クエストの経験値でレベルが上がると、知らせが出る。
		Rig.Inventory->RemoveItem(TEXT("potion"), 9);
		TestTrue(TEXT("空きができたら報告できる"), Quests->Report(Hunt->Id, Message));
		EvsGrowth::AddExp(HeroExpected, Hunt->RewardExp, Rig.Master->Get().Growth);
		const FEvsPartyMember* HeroPaid = EvsParty::FindProtagonist(Rig.Party->GetRoster());
		TestTrue(TEXT("報酬のがんやく 2 つとお金が入り、経験値の分だけ主人公が育つ"), Rig.Inventory->GetCount(TEXT("potion")) == 92 && Rig.Inventory->GetState().Gold == BagBefore.Gold + Hunt->RewardGold
			&& HeroPaid && HeroPaid->Level == HeroExpected.Level && HeroPaid->Exp == HeroExpected.Exp);
		TArray<FString> Recent;
		Notice->GetRecent(20, Recent);
		TestTrue(TEXT("レベルが上がったので、知らせが出る"), HeroExpected.Level > 0 && Recent.ContainsByPredicate([](const FString& Line) { return Line.Contains(TEXT("レベルが上がった")); }));
		const FEvsInventoryState Paid = Rig.Inventory->GetState();
		for (int32 Resend = 0; Resend < 3; ++Resend)
		{
			TestFalse(*FString::Printf(TEXT("報告を重ねても受け取れない（%d 回目）"), Resend + 1), Quests->Report(Hunt->Id, Message));
		}
		TestTrue(TEXT("重ねても、品もお金も 1 回分のまま"), GiSameInventory(Rig.Inventory->GetState(), Paid) && Log(Hunt->Id)->State == EEvsQuestState::Rewarded);

		// 集める品（取得前・取得後・報告後）：持つ数で進み、手放すと戻り、報告で渡し、保存して読み戻しても同じ。
		auto RoundTrip = [&Rig, Quests](FEvsQuestLog& OutLog, FEvsInventoryState& OutBag)
		{
			FEvsSaveData Save;
			Save.FormatVersion = EvsSave::CurrentFormatVersion;
			Save.Roster = Rig.Party->GetRoster();
			Save.Inventory = Rig.Inventory->GetState();
			Save.QuestLog = Quests->GetLog();
			FString Json;
			FString Error;
			FEvsSaveData Loaded;
			const bool bOk = EvsSave::ToJson(Save, Json) && EvsSave::FromJson(Json, Loaded, Error);
			OutLog = Loaded.QuestLog;
			OutBag = Loaded.Inventory;
			return bOk;
		};
		auto UpdateGoals = [Quests]() { Quests->UpdateGoals(FVector2D::ZeroVector, [](FName, FVector2D&) { return false; }); };
		Rig.Inventory->SetState(FEvsInventoryState());
		TestTrue(TEXT("薬あつめを受けられる"), Quests->Accept(Gather->Id));
		Rig.Inventory->AddItem(Gather->TargetItem, 1);
		UpdateGoals();
		TestTrue(TEXT("1 つでは、進行中（数 1）"), Log(Gather->Id) && Log(Gather->Id)->State == EEvsQuestState::Active && Log(Gather->Id)->Count == 1);
		FEvsQuestLog LoadedLog;
		FEvsInventoryState LoadedBag;
		TestTrue(TEXT("取得前（進行中）の保存を読み戻せる"), RoundTrip(LoadedLog, LoadedBag));
		const FEvsQuestProgress* Stored = EvsQuest::Find(LoadedLog, Gather->Id);
		TestTrue(TEXT("読み戻した進み具合と品の数が同じ"), Stored && Stored->State == EEvsQuestState::Active && Stored->Count == 1 && EvsInventory::GetCount(LoadedBag, Gather->TargetItem) == 1);
		Rig.Inventory->AddItem(Gather->TargetItem, 1);
		UpdateGoals();
		TestTrue(TEXT("必要数（2）に届くと報告待ち"), Log(Gather->Id)->State == EEvsQuestState::Completed);
		TestTrue(TEXT("取得後（報告待ち）の保存を読み戻せる"), RoundTrip(LoadedLog, LoadedBag));
		Stored = EvsQuest::Find(LoadedLog, Gather->Id);
		TestTrue(TEXT("読み戻した報告待ちと品の数が同じ"), Stored && Stored->State == EEvsQuestState::Completed && EvsInventory::GetCount(LoadedBag, Gather->TargetItem) == 2);
		// 報告の前に 1 つ失う：報告は断られ、進行中へ戻る。品は減らず、報酬も出ない。
		Rig.Inventory->RemoveItem(Gather->TargetItem, 1);
		const int32 GoldBeforeReport = Rig.Inventory->GetState().Gold;
		TestFalse(TEXT("必要数を失ったあとの報告は断る"), Quests->Report(Gather->Id, Message));
		TestTrue(TEXT("断ったあと、残りの品とお金はそのまま・進行中へ戻る"), Rig.Inventory->GetCount(Gather->TargetItem) == 1 && Rig.Inventory->GetState().Gold == GoldBeforeReport && Log(Gather->Id)->State == EEvsQuestState::Active);
		// 再取得して報告：渡した分（2 つ）だけ減り、報酬が 1 回だけ出る。
		Rig.Inventory->AddItem(Gather->TargetItem, 1);
		UpdateGoals();
		TestTrue(TEXT("再び必要数を持つと報告できる"), Quests->Report(Gather->Id, Message));
		TestTrue(TEXT("渡した 2 つが減り、報酬のお金が 1 回分入る"), Rig.Inventory->GetCount(Gather->TargetItem) == 0 && Rig.Inventory->GetState().Gold == GoldBeforeReport + Gather->RewardGold);
		TestTrue(TEXT("報告後の保存を読み戻せる"), RoundTrip(LoadedLog, LoadedBag));
		Stored = EvsQuest::Find(LoadedLog, Gather->Id);
		TestTrue(TEXT("読み戻した報告後の状態が同じ（受け取り済み・品は 0 個）"), Stored && Stored->State == EEvsQuestState::Rewarded && EvsInventory::GetCount(LoadedBag, Gather->TargetItem) == 0);
		TestFalse(TEXT("報告後にもう一度報告しても何も渡らない"), Quests->Report(Gather->Id, Message));
		TestEqual(TEXT("お金は 1 回分のまま"), Rig.Inventory->GetState().Gold, GoldBeforeReport + Gather->RewardGold);
	}
	Rig.Close(*this);
	return true;
}

// 10.08.03.01：戦闘中は装備を付け替えられない（原作どおり。DEC-174）。断るときは装備も持ち物も変わらず、戦闘が終われば付け替えられる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGiEquipInBattleAcceptTest, "Evs.Game.Item.Acceptance.EquipInBattle", EvsGiAcceptFlags)
bool FEvsGiEquipInBattleAcceptTest::RunTest(const FString& Parameters)
{
	FGiRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	int32 GruntIndex = INDEX_NONE;
	const FEvsUnitTypeDef* Grunt = Rig.Master->Get().FindUnitType(TEXT("enemy_grunt"), &GruntIndex);
	const FEvsPartyMember* Hero = EvsParty::FindProtagonist(Rig.Party->GetRoster());
	const FEvsItemDef* Tetsu = Rig.Master->Get().FindItem(TEXT("eq_tetsu_tsurugi"));
	if (TestNotNull(TEXT("敵の種類 enemy_grunt がある"), Grunt) && TestNotNull(TEXT("主人公がいる"), Hero) && TestNotNull(TEXT("てつのつるぎがある"), Tetsu))
	{
		const int32 HeroId = Hero->PersonId;
		Rig.Inventory->SetState(FEvsInventoryState());
		Rig.Inventory->AddItem(Tetsu->Id, 1);
		Rig.Party->SelectPerson(HeroId);
		while (Rig.Party->GetEquipSlot() != static_cast<int32>(EEvsEquipSlot::Weapon))
		{
			Rig.Party->CycleEquipSlot(1);
		}
		Rig.Tick(4.f);
		TestFalse(TEXT("始めは探索中"), Rig.Battle->IsInBattle());

		// 敵が近づいて戦闘が始まる。
		const int32 EnemyId = Rig.SpawnEnemy(GruntIndex, FVector(2000.0, 0.0, 0.0), GiBigHp);
		Rig.Tick(0.5f);
		if (TestTrue(TEXT("敵が近くにいて、戦闘中"), Rig.Battle->IsInBattle()))
		{
			const FEvsPartyRoster RosterBefore = Rig.Party->GetRoster();
			const FEvsInventoryState BagBefore = Rig.Inventory->GetState();
			FString Message;
			TestFalse(TEXT("戦闘中は付け替えられない"), Rig.GameMode->CycleEquipForSelected(Message));
			TestTrue(TEXT("断る理由に「戦闘中」と出る"), Message.Contains(TEXT("戦闘中")));
			const FEvsPartyMember* HeroDuring = EvsParty::Find(Rig.Party->GetRoster(), HeroId);
			TestTrue(TEXT("断ったあと、装備参照も持ち物も、戦闘に入る前のまま"), HeroDuring && GiSameEquipment(*HeroDuring, *EvsParty::Find(RosterBefore, HeroId)) && GiSameInventory(Rig.Inventory->GetState(), BagBefore));
			Rig.GameMode->EquipBest(HeroId, Message);
			TestTrue(TEXT("いちばん強い物をまとめて付ける操作も、戦闘中は同じ理由で断る"), Message.Contains(TEXT("戦闘中")) && GiSameInventory(Rig.Inventory->GetState(), BagBefore));
		}
		// 戦闘が終わったら（敵がいなくなって 3 秒）、付け替えられる。
		Rig.Units->DespawnUnit(EnemyId);
		Rig.Tick(4.f);
		TestFalse(TEXT("敵がいなくなって戦闘が終わる"), Rig.Battle->IsInBattle());
		FString After;
		const bool bEquipped = Rig.GameMode->CycleEquipForSelected(After);
		TestTrue(FString::Printf(TEXT("戦闘が終われば付け替えられる（%s）"), *After), bEquipped);
		const FEvsPartyMember* HeroAfter = EvsParty::Find(Rig.Party->GetRoster(), HeroId);
		TestTrue(TEXT("てつのつるぎが付き、前の武器は袋へ戻る（総数は変わらない）"), HeroAfter && HeroAfter->Weapon == Tetsu->Id && Rig.Inventory->GetCount(Tetsu->Id) == 0);
	}
	Rig.Close(*this);
	return true;
}

namespace
{
	// 品の効き目の検査が、この品を断るか。
	bool GiRejected(const FEvsItemDef& Item)
	{
		TArray<FString> Errors;
		EvsItemCheck::Effects(Item, Errors);
		return Errors.Num() > 0;
	}

	// 世界に出ている仲間のうち、その品を付けられる人（いなければ 0）。
	int32 GiFindWearer(const FGiRig& Rig, const FEvsItemDef& Item)
	{
		Rig.GameMode->AddPeopleToRoster({ 2, 3, 4, 5, 6, 7, 8, 9 });
		FString Reason;
		for (const FEvsPartyMember& Member : Rig.Party->GetRoster().Members)
		{
			const FEvsUnitTypeDef* Type = Rig.Master->Get().FindUnitType(Member.UnitType);
			if (!Member.Protagonist && Type && EvsEquipment::CanEquip(Type->Job, Item, Reason) && Rig.GameMode->FindCompanionUnitId(Member.PersonId) != 0)
			{
				return Member.PersonId;
			}
		}
		return 0;
	}

	// 名簿の装備の欄を書き換え、いま出ている人へ当て直す。
	bool GiWear(const FGiRig& Rig, int32 PersonId, FName FEvsPartyMember::* Slot, FName ItemId)
	{
		FEvsPartyRoster Roster = Rig.Party->GetRoster();
		FEvsPartyMember* Member = Roster.Members.FindByPredicate([PersonId](const FEvsPartyMember& M) { return M.PersonId == PersonId; });
		if (!Member)
		{
			return false;
		}
		Member->*Slot = ItemId;
		Rig.Party->SetRoster(Roster);
		return Rig.GameMode->RefreshMemberStats(PersonId);
	}
}

// ウロコのよろい（DEC-417(3)・418）：受ける火・氷・水の被害が 0.75 倍。被害そのものは Evs.Mass.Combat.Acceptance.WaterTaken で確かめる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGiScaleArmorAcceptTest, "Evs.Game.Item.Acceptance.ScaleArmor", EvsGiAcceptFlags)
bool FEvsGiScaleArmorAcceptTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!GiLoadMaster(*this, Data))
	{
		return false;
	}
	const FName ScaleId(TEXT("eq_uroko_yoroi"));
	for (const FEvsItemDef& Item : Data.Items)
	{
		const float Want = Item.Id == ScaleId ? 0.75f : 1.f;
		TestTrue(*FString::Printf(TEXT("品 %s：火・氷・水の倍率はどれも %.2f"), *Item.Id.ToString(), Want),
			Item.FireTakenScale == Want && Item.IceTakenScale == Want && Item.WaterTakenScale == Want);
	}
	const FEvsItemDef* Scale = Data.FindItem(ScaleId);
	int32 TypeIndex = INDEX_NONE;
	const FEvsUnitTypeDef* Type = Data.FindUnitType(TEXT("merc_soldier"), &TypeIndex);
	if (!TestNotNull(TEXT("ウロコのよろいがある"), Scale) || !TestNotNull(TEXT("傭兵の種類がある"), Type))
	{
		return false;
	}
	FEvsPartyMember Member;
	Member.PersonId = 12;
	Member.UnitType = Type->Id;
	Member.Level = 1;
	auto Make = [&]() { return EvsGameplay::MakeMemberSpawnParams(*Type, TypeIndex, Member, INDEX_NONE, Data.Items, Data.Spells, Data.Growth); };
	const FEvsUnitSpawnParams Bare = Make();
	TestTrue(TEXT("付けていなければ、火・氷・水とも 1"), Bare.ResistFire == 1.f && Bare.ResistIce == 1.f && Bare.ResistWater == 1.f);
	Member.Armor = ScaleId;
	const FEvsUnitSpawnParams Worn = Make();
	TestTrue(TEXT("付けると、火・氷・水とも 0.75"), Worn.ResistFire == 0.75f && Worn.ResistIce == 0.75f && Worn.ResistWater == 0.75f);
	TestEqual(TEXT("魔法の倍率は変わらない"), Worn.ResistMagic, Bare.ResistMagic);
	Member.Armor = NAME_None;
	const FEvsUnitSpawnParams Off = Make();
	TestTrue(TEXT("外すと 1 に戻る"), Off.ResistFire == 1.f && Off.ResistIce == 1.f && Off.ResistWater == 1.f);

	TestFalse(TEXT("検査：いまのよろいは通る"), GiRejected(*Scale));
	FEvsItemDef Bad = *Scale;
	Bad.WaterTakenScale = 1.1f;
	TestTrue(TEXT("検査：1.1 は断る"), GiRejected(Bad));
	Bad = *Scale;
	Bad.FireTakenScale = -0.1f;
	TestTrue(TEXT("検査：負の値は断る"), GiRejected(Bad));
	Bad = *Scale;
	Bad.Kind = EEvsItemKind::Weapon;
	TestTrue(TEXT("検査：武器に書いた倍率は断る"), GiRejected(Bad));

	FGiRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	const int32 Person = GiFindWearer(Rig, *Scale);
	if (TestTrue(TEXT("よろいを付けられる仲間が、世界に出ている"), Person != 0))
	{
		const int32 UnitId = Rig.GameMode->FindCompanionUnitId(Person);
		auto Resists = [&](float Want)
		{
			float Fire = 0.f;
			float Ice = 0.f;
			float Water = 0.f;
			return Rig.Units->GetUnitResists(UnitId, Fire, Ice, Water) && Fire == Want && Ice == Want && Water == Want;
		};
		TestTrue(TEXT("世界：付ける前は 1"), GiWear(Rig, Person, &FEvsPartyMember::Armor, NAME_None) && Resists(1.f));
		TestTrue(TEXT("世界：付け替えると、すぐ 0.75"), GiWear(Rig, Person, &FEvsPartyMember::Armor, ScaleId) && Resists(0.75f));
		TestTrue(TEXT("世界：外すと、すぐ 1"), GiWear(Rig, Person, &FEvsPartyMember::Armor, NAME_None) && Resists(1.f));
	}
	Rig.Close(*this);
	return true;
}

// トライデント（DEC-417(2)）：水の魔物 8 種へ 1.5 倍。被害そのものは Evs.Mass.Combat.Acceptance.AquaticScale で確かめる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGiTridentAcceptTest, "Evs.Game.Item.Acceptance.Trident", EvsGiAcceptFlags)
bool FEvsGiTridentAcceptTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!GiLoadMaster(*this, Data))
	{
		return false;
	}
	const TSet<FName> Aquatic = { TEXT("mon_011"), TEXT("mon_015"), TEXT("mon_016"), TEXT("mon_018"), TEXT("mon_050"), TEXT("mon_053"), TEXT("mon_055"), TEXT("mon_boss_sea_serpent") };
	int32 Marked = 0;
	for (const FEvsUnitTypeDef& UnitType : Data.UnitTypes)
	{
		Marked += UnitType.Aquatic ? 1 : 0;
		TestEqual(*FString::Printf(TEXT("種類 %s：水の魔物の印"), *UnitType.Id.ToString()), UnitType.Aquatic, Aquatic.Contains(UnitType.Id));
	}
	TestEqual(TEXT("水の魔物は 8 種"), Marked, 8);
	const FName TridentId(TEXT("eq_trident"));
	for (const FEvsItemDef& Item : Data.Items)
	{
		TestEqual(*FString::Printf(TEXT("品 %s：水の魔物への倍率"), *Item.Id.ToString()), Item.AquaticMultiplier, Item.Id == TridentId ? 1.5f : 1.f);
	}
	const FEvsItemDef* Trident = Data.FindItem(TridentId);
	int32 TypeIndex = INDEX_NONE;
	const FEvsUnitTypeDef* Type = Data.FindUnitType(TEXT("merc_soldier"), &TypeIndex);
	int32 MermanIndex = INDEX_NONE;
	const FEvsUnitTypeDef* Merman = Data.FindUnitType(TEXT("mon_011"), &MermanIndex);
	if (!TestNotNull(TEXT("トライデントがある"), Trident) || !TestNotNull(TEXT("傭兵の種類がある"), Type) || !TestNotNull(TEXT("マーマンがある"), Merman))
	{
		return false;
	}
	FEvsPartyMember Member;
	Member.PersonId = 12;
	Member.UnitType = Type->Id;
	Member.Level = 1;
	auto ScaleOf = [&]() { return EvsGameplay::MakeMemberSpawnParams(*Type, TypeIndex, Member, INDEX_NONE, Data.Items, Data.Spells, Data.Growth).AquaticScale; };
	TestEqual(TEXT("付けていなければ 1"), ScaleOf(), 1.f);
	Member.Weapon = TridentId;
	TestEqual(TEXT("付けると 1.5"), ScaleOf(), 1.5f);
	Member.Weapon = NAME_None;
	TestEqual(TEXT("外すと 1"), ScaleOf(), 1.f);
	TestTrue(TEXT("マーマンを出すと、水の魔物の印が渡る"), EvsGameplay::MakeSpawnParams(*Merman, MermanIndex, 1, INDEX_NONE, FEvsEquipBonus()).bAquatic);

	TestFalse(TEXT("検査：いまのトライデントは通る"), GiRejected(*Trident));
	FEvsItemDef Bad = *Trident;
	Bad.AquaticMultiplier = 0.9f;
	TestTrue(TEXT("検査：1 より小さい倍率は断る"), GiRejected(Bad));
	Bad = *Trident;
	Bad.Kind = EEvsItemKind::Bow;
	TestTrue(TEXT("検査：武器でない品の倍率は断る"), GiRejected(Bad));

	FGiRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	const int32 Person = GiFindWearer(Rig, *Trident);
	if (TestTrue(TEXT("トライデントを持てる仲間が、世界に出ている"), Person != 0))
	{
		const int32 UnitId = Rig.GameMode->FindCompanionUnitId(Person);
		TestTrue(TEXT("世界：持ち替えると、すぐ 1.5"), GiWear(Rig, Person, &FEvsPartyMember::Weapon, TridentId) && Rig.Units->GetUnitAquaticScale(UnitId) == 1.5f);
		TestTrue(TEXT("世界：外すと、すぐ 1"), GiWear(Rig, Person, &FEvsPartyMember::Weapon, NAME_None) && Rig.Units->GetUnitAquaticScale(UnitId) == 1.f);
	}
	Rig.Close(*this);
	return true;
}

// しおかぜのふえ（DEC-417(1)）：海のそばの野で吹くと、3 分のあいだ敵の気づく距離が半分。使えない所では断り、減らない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGiSeaFluteAcceptTest, "Evs.Game.Item.Acceptance.SeaFlute", EvsGiAcceptFlags)
bool FEvsGiSeaFluteAcceptTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!GiLoadMaster(*this, Data))
	{
		return false;
	}
	const FName FluteId(TEXT("tool_shiokaze_no_fue"));
	const FEvsItemDef* Flute = Data.FindItem(FluteId);
	if (!TestNotNull(TEXT("しおかぜのふえがある"), Flute))
	{
		return false;
	}
	// (1) 決まり。
	using P = EEvsPlaceKind;
	FString Error;
	TestTrue(TEXT("笛は 180 秒・200m・0.5 倍"), EvsSeaQuiet::IsFlute(*Flute) && Flute->SeaQuietSec == 180.f && Flute->SeaQuietRangeM == 200.f && Flute->SeaQuietNoticeScale == 0.5f);
	const FEvsItemDef* Wind = Data.FindItem(TEXT("tool_kaze_no_fue"));
	TestTrue(TEXT("かぜのふえは、この笛ではない"), Wind && !EvsSeaQuiet::IsFlute(*Wind));
	TestTrue(TEXT("野で、海から 200m ちょうどなら使える"), EvsSeaQuiet::CanUse(*Flute, 1, P::Overworld, 200.0, Error));
	TestTrue(TEXT("201m なら使えない"), !EvsSeaQuiet::CanUse(*Flute, 1, P::Overworld, 201.0, Error) && Error == TEXT("しおかぜのふえ：海が 遠すぎる"));
	TestTrue(TEXT("町では使えない"), !EvsSeaQuiet::CanUse(*Flute, 1, P::Town, 10.0, Error) && Error == TEXT("しおかぜのふえ：ここでは 潮風が とどかない"));
	TestTrue(TEXT("ダンジョンでは使えない"), !EvsSeaQuiet::CanUse(*Flute, 1, P::Dungeon, 10.0, Error) && Error == TEXT("しおかぜのふえ：ここでは 潮風が とどかない"));
	Error.Reset();
	TestTrue(TEXT("0 本では使えない"), !EvsSeaQuiet::CanUse(*Flute, 0, P::Overworld, 10.0, Error) && !Error.IsEmpty());
	TestEqual(TEXT("残り 180 秒は 0.5"), EvsSeaQuiet::NoticeScale(*Flute, 180.0, P::Overworld, 200.0), 0.5f);
	TestEqual(TEXT("残り 0.1 秒も 0.5"), EvsSeaQuiet::NoticeScale(*Flute, 0.1, P::Overworld, 0.0), 0.5f);
	TestEqual(TEXT("0 秒で 1"), EvsSeaQuiet::NoticeScale(*Flute, 0.0, P::Overworld, 0.0), 1.f);
	TestEqual(TEXT("ダンジョンの中は 1"), EvsSeaQuiet::NoticeScale(*Flute, 100.0, P::Dungeon, 0.0), 1.f);
	TestEqual(TEXT("海から 201m は 1"), EvsSeaQuiet::NoticeScale(*Flute, 100.0, P::Overworld, 201.0), 1.f);

	// (2) 世界の中。西の端だけが海の地図（1 画素 63m。海は 2 列）。
	FGiRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	UEvsGroundSubsystem* Ground = Rig.World->GetSubsystem<UEvsGroundSubsystem>();
	UEvsNoticeSubsystem* Notice = Rig.World->GetGameInstance()->GetSubsystem<UEvsNoticeSubsystem>();
	if (!TestNotNull(TEXT("地面の仕組みがある"), Ground) || !TestNotNull(TEXT("お知らせがある"), Notice))
	{
		Rig.Close(*this);
		return false;
	}
	Rig.GameMode->SetTravelTowns({});
	Rig.GameMode->SetTravelDungeons({});
	const FVector Shore(0.0, -179550.0, 0.0);	// 海の画素から 2 画素（126m）
	const FVector Inland(0.0, 0.0, 0.0);
	auto Count = [&]() { return Rig.Inventory->GetCount(FluteId); };
	auto Stopped = [&]()
	{
		TArray<FString> Messages;
		Notice->GetRecent(100, Messages);
		return Messages.FilterByPredicate([](const FString& M) { return M == TEXT("潮風が やんだ"); }).Num();
	};
	auto Goto = [&](const FVector& Where)
	{
		Rig.Units->SetLeaderLocation(Where);
		Rig.GameMode->UpdateSeaQuiet();
	};
	FEvsInventoryState Bag;
	Bag.Items.Add(FluteId, 3);
	Rig.Inventory->SetState(Bag);
	FString Message;
	Rig.Units->SetLeaderLocation(Shore);
	TestTrue(TEXT("塗り分けの無い世界は、海が遠い扱い。減らない"), !Rig.GameMode->UseSeaFlute(FluteId, Message) && Count() == 3);

	using C = EEvsTerrainClass;
	FEvsTerrainMask Mask;
	Mask.Init(64, 64, C::Plain);
	for (int32 Row = 0; Row < 64; ++Row)
	{
		Mask.Set(0, Row, C::Sea);
		Mask.Set(1, Row, C::Sea);
	}
	FEvsMaskTerrainSettings Settings;
	Settings.Seed = 5;
	Settings.NoiseAmplitudeM = 0.0;
	Settings.WarpAmplitudeM = 0.0;
	Ground->SetSampler(MakeShared<const FEvsTerrainSampler, ESPMode::ThreadSafe>(FEvsTerrainSettings(), TArray<FEvsMountainDef>(), EvsMapImport::MakeMaskTerrain(Mask, 4032.0, Settings)));

	Rig.Units->SetLeaderLocation(Inland);
	TestTrue(TEXT("海から遠い野では断り、減らない"), !Rig.GameMode->UseSeaFlute(FluteId, Message) && Count() == 3 && Message == TEXT("しおかぜのふえ：海が 遠すぎる"));
	Rig.Units->SetLeaderLocation(Shore);
	EvsTravel::FDungeonSite Cave;
	Cave.Id = TEXT("gi_cave");
	Cave.Center = FVector2D(Shore.X * 0.01, Shore.Y * 0.01);
	Cave.RadiusM = 20.0;
	Rig.GameMode->SetTravelDungeons({ Cave });
	TestTrue(TEXT("ダンジョンの中では断り、減らない"), !Rig.GameMode->UseSeaFlute(FluteId, Message) && Count() == 3 && Rig.Units->GetEnemyNoticeScale() == 1.f);
	Rig.GameMode->SetTravelDungeons({});

	// 持ち物の画面から吹く。
	const TArray<const FEvsItemDef*> Owned = EvsInventoryView::Owned(Rig.Inventory->GetState(), Rig.Master->Get().Items);
	const int32 Cursor = Owned.IndexOfByPredicate([FluteId](const FEvsItemDef* Item) { return Item->Id == FluteId; });
	Rig.Party->SetItemCursor(Cursor, Owned.Num());
	TestTrue(TEXT("海のそばの野なら吹ける"), Rig.GameMode->UseSelectedItem(Message));
	TestEqual(TEXT("吹いた文"), Message, FString(TEXT("しおかぜのふえを ふいた。潮風が 気配を かくす")));
	TestTrue(TEXT("1 本減り、敵の気づく距離が 0.5 倍"), Count() == 2 && Rig.Units->GetEnemyNoticeScale() == 0.5f);
	const double Now = Rig.World->GetTimeSeconds();
	TestTrue(TEXT("終わりは 180 秒後"), FMath::IsNearlyEqual(Rig.GameMode->GetSeaQuietUntilSec(), Now + 180.0, 0.01));
	Goto(Inland);
	TestEqual(TEXT("海から離れると 1"), Rig.Units->GetEnemyNoticeScale(), 1.f);
	Goto(Shore);
	TestEqual(TEXT("時間のうちに戻れば、また 0.5"), Rig.Units->GetEnemyNoticeScale(), 0.5f);
	Rig.GameMode->SetTravelDungeons({ Cave });
	Goto(Shore);
	TestEqual(TEXT("ダンジョンの中では 1"), Rig.Units->GetEnemyNoticeScale(), 1.f);
	Rig.GameMode->SetTravelDungeons({});

	Rig.GameMode->SetSeaQuietUntilSec(Now + 30.0);
	TestTrue(TEXT("重ねて吹ける"), Rig.GameMode->UseSeaFlute(FluteId, Message) && Count() == 1);
	TestTrue(TEXT("残りは足し合わせず、180 秒に戻る"), FMath::IsNearlyEqual(Rig.GameMode->GetSeaQuietUntilSec(), Now + 180.0, 0.01));

	// 切れる：ゲームの定期の確かめ（UpdateQuestGoals）から気づき、お知らせは 1 回だけ。
	const int32 StoppedBefore = Stopped();
	Rig.GameMode->SetSeaQuietUntilSec(Now);
	Rig.GameMode->UpdateQuestGoals();
	Rig.GameMode->UpdateQuestGoals();
	TestTrue(TEXT("時間が来ると 1 に戻り、お知らせが 1 回出る"), Rig.Units->GetEnemyNoticeScale() == 1.f && Stopped() == StoppedBefore + 1);

	// 人物の出し直し（はじめから・読み込み）で切れる。お知らせは出ない。
	Rig.Units->SetLeaderLocation(Shore);
	TestTrue(TEXT("最後の 1 本を吹く"), Rig.GameMode->UseSeaFlute(FluteId, Message) && Count() == 0 && Rig.Units->GetEnemyNoticeScale() == 0.5f);
	Rig.GameMode->RebuildUnitsFromState();
	Goto(Shore);
	TestTrue(TEXT("出し直すと効き目が切れ、お知らせは出ない"), Rig.Units->GetEnemyNoticeScale() == 1.f && Rig.GameMode->GetSeaQuietUntilSec() == 0.0 && Stopped() == StoppedBefore + 1);
	TestTrue(TEXT("0 本では吹けない"), !Rig.GameMode->UseSeaFlute(FluteId, Message) && Rig.Units->GetEnemyNoticeScale() == 1.f);
	Rig.Close(*this);
	return true;
}

// 星のまもりふだ（DEC-412(4)）：まもりふだと同じ大技。無くならず、ゲームの中の 1 日に 1 回だけ使える。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGiStarCharmAcceptTest, "Evs.Game.Item.Acceptance.StarCharm", EvsGiAcceptFlags)
bool FEvsGiStarCharmAcceptTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!GiLoadMaster(*this, Data))
	{
		return false;
	}
	const FName StarId(TEXT("key_hoshi_no_mamorifuda"));
	const FName PlainId(TEXT("key_mamorifuda"));
	const FEvsItemDef* Star = Data.FindItem(StarId);
	if (!TestNotNull(TEXT("星のまもりふだがある"), Star))
	{
		return false;
	}
	TestTrue(TEXT("貴重品で、売れない"), Star->Kind == EEvsItemKind::KeyItem && Star->Price == 0 && Star->CharmDaily);
	TestFalse(TEXT("検査：いまの札は通る"), GiRejected(*Star));
	FEvsItemDef Bad = *Star;
	Bad.CharmDamage = 0.f;
	TestTrue(TEXT("検査：大技の無い品の charmDaily は断る"), GiRejected(Bad));
	Bad = *Star;
	Bad.Kind = EEvsItemKind::Consumable;
	TestTrue(TEXT("検査：貴重品でない品の charmDaily は断る"), GiRejected(Bad));

	// 札の神官：星だけを持つ人にも、普通の札を 1 枚くれる。
	FEvsInventoryState StarOnly;
	StarOnly.Items.Add(StarId, 1);
	FName Given;
	FString Reason;
	TestTrue(TEXT("星だけを持つ人にも、神官が普通の札をくれる"), EvsCharm::Grant(StarOnly, Data.Items, Given, Reason) && Given == PlainId && EvsInventory::GetCount(StarOnly, PlainId) == 1);
	TestFalse(TEXT("普通の札を持っていれば、くれない"), EvsCharm::Grant(StarOnly, Data.Items, Given, Reason));

	FGiRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	// 試験の世界には主人公の体が無いので、動かない味方を主人公の人物として使う。
	FEvsUnitSpawnParams Body;
	Body.Team = EEvsTeam::Ally;
	Body.Location = Rig.Leader;
	Body.MaxHp = GiBigHp;
	Body.Attack = 0.f;
	Body.SpeedCm = 0.f;
	Body.bActorDriven = true;
	Rig.Units->SetLeaderActor(nullptr, Rig.Units->SpawnUnit(Body), 0.f);

	auto SetBag = [&](int32 Stars, int32 Plains)
	{
		FEvsInventoryState Bag;
		if (Stars > 0) { Bag.Items.Add(StarId, Stars); }
		if (Plains > 0) { Bag.Items.Add(PlainId, Plains); }
		Rig.Inventory->SetState(Bag);
	};
	auto DayMarks = [&]()
	{
		TArray<FName> Flags;
		Rig.Progress->GetFlags(Flags);
		return Flags.FilterByPredicate([](const FName& Flag) { return Flag.ToString().StartsWith(TEXT("charm.day.")); });
	};
	FString Message;
	Rig.Progress->DayIndex = 1;
	Rig.Progress->TimeOfDayHours = 12.0;
	SetBag(1, 0);
	Rig.Tick(0.1f);
	TestFalse(TEXT("敵がいなければ外れる"), Rig.GameMode->UseMamorifuda(Message));
	TestEqual(TEXT("外れたら、使ったことにならない"), DayMarks().Num(), 0);

	int32 GruntIndex = INDEX_NONE;
	Rig.Master->Get().FindUnitType(TEXT("enemy_grunt"), &GruntIndex);
	Rig.SpawnEnemy(GruntIndex, FVector(300.0, 0.0, 0.0), GiBigHp);
	Rig.Tick(0.1f);
	TestTrue(*FString::Printf(TEXT("1 日目に使える（%s）"), *Message), Rig.GameMode->UseMamorifuda(Message));
	TestTrue(TEXT("星は減らず、文に残りの枚数が出ない"), Rig.Inventory->GetCount(StarId) == 1 && !Message.Contains(TEXT("残り")));
	TestFalse(TEXT("その日の 2 回目は断る"), Rig.GameMode->UseMamorifuda(Message));
	TestEqual(TEXT("断る文"), Message, FString(TEXT("たから：星のまもりふだは きょうは もう使った")));

	// 0 時から 6 時の間に眠っても同じ日。6 時より後に眠ると次の日。
	Rig.Progress->TimeOfDayHours = 1.0;
	EvsWorldTime::SleepUntilMorning(Rig.Progress->TimeOfDayHours, Rig.Progress->DayIndex);
	TestFalse(TEXT("0 時から 6 時の間に眠っても、まだ使えない"), Rig.GameMode->UseMamorifuda(Message));
	Rig.Progress->TimeOfDayHours = 20.0;
	EvsWorldTime::SleepUntilMorning(Rig.Progress->TimeOfDayHours, Rig.Progress->DayIndex);
	TestTrue(TEXT("次の日は使える"), Rig.GameMode->UseMamorifuda(Message));
	TestTrue(TEXT("印は、使った日の 1 つだけ残る"), DayMarks().Num() == 1 && DayMarks()[0] == FName(TEXT("charm.day.key_hoshi_no_mamorifuda.2")));

	// 両方を持つ：星、普通の札の順。
	++Rig.Progress->DayIndex;
	SetBag(1, 1);
	TestTrue(TEXT("始めは星を使い、普通の札は減らない"), Rig.GameMode->UseMamorifuda(Message) && Rig.Inventory->GetCount(PlainId) == 1);
	TestTrue(TEXT("次は普通の札を使い、1 枚減る"), Rig.GameMode->UseMamorifuda(Message) && Rig.Inventory->GetCount(PlainId) == 0 && Rig.Inventory->GetCount(StarId) == 1);
	TestFalse(TEXT("どちらも使えなければ断る"), Rig.GameMode->UseMamorifuda(Message));

	// 記録して読んでも、使った日が残る。
	UEvsSaveSubsystem* Save = Rig.World->GetGameInstance()->GetSubsystem<UEvsSaveSubsystem>();
	const FString Slot = UEvsSaveSubsystem::GetSlotPrefix() + TEXT("starcharm");
	FString Error;
	FVector Where = FVector::ZeroVector;
	const int32 UsedDay = Rig.Progress->DayIndex;
	if (TestNotNull(TEXT("記録の仕組みがある"), Save) && TestTrue(TEXT("記録できる"), Save->SaveToSlot(Slot, Rig.Leader, Error)))
	{
		Rig.Progress->SetFlags({});
		Rig.Progress->DayIndex = 0;
		TestTrue(TEXT("読み込める"), Save->LoadFromSlot(Slot, Where, Error));
		TArray<FName> Flags;
		Rig.Progress->GetFlags(Flags);
		TestTrue(TEXT("読み込んでも、その日に使ったことが残る"), Rig.Progress->DayIndex == UsedDay && EvsCharm::UsedToday(*Star, Flags, UsedDay) && !EvsCharm::UsedToday(*Star, Flags, UsedDay + 1));
	}
	IFileManager::Get().Delete(*UEvsSaveSubsystem::GetSlotPath(Slot));
	Rig.Close(*this);
	return true;
}

// せいなるマントの即死よけ（利用者の決定 2026-12-06）：デスゲイズの即死の目を、確率ではなく必ず防ぐ。付けられるのは神官と魔導師だけ。
// 仮置きとして、仮の宝箱 chest_k に 1 つ入っている（決定記録 DEC-231 と同じ扱い）。まもりふだは攻撃の品のまま。
// 即死そのものを防ぐ動きは Evs.Mass.Sim.DeathEyeShot（Mass 側）で確かめる。ここはデータと、人物の値への渡りを確かめる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGiGazeProofAcceptTest, "Evs.Game.Item.Acceptance.GazeProof", EvsGiAcceptFlags)
bool FEvsGiGazeProofAcceptTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!GiLoadMaster(*this, Data))
	{
		return false;
	}
	// (1) データ：せいなるマントだけが即死よけを持ち、防具の欄だけに書かれている。
	const FName MantoId(TEXT("eq_seinaru_manto"));
	for (const FEvsItemDef& Item : Data.Items)
	{
		TestEqual(*FString::Printf(TEXT("品 %s：即死よけを持つのは、せいなるマントだけ"), *Item.Id.ToString()), Item.GazeProof, Item.Id == MantoId);
		TestTrue(*FString::Printf(TEXT("品 %s：即死よけは防具の欄だけに付く"), *Item.Id.ToString()), !Item.GazeProof || Item.Kind == EEvsItemKind::Armor);
	}
	const FEvsItemDef* Manto = Data.FindItem(MantoId);
	if (!TestNotNull(TEXT("せいなるマントがある"), Manto))
	{
		return false;
	}
	TestTrue(TEXT("せいなるマントは防具で、守りの補正はこれまでのまま（20）"), Manto->Kind == EEvsItemKind::Armor && FMath::IsNearlyEqual(Manto->DefenseBonus, 20.f));
	const FEvsItemDef* Charm = Data.FindItem(TEXT("key_mamorifuda"));
	TestTrue(TEXT("まもりふだは攻撃の品のままで、即死よけは持たない"), Charm && !Charm->GazeProof && Charm->CharmDamage > 0.f);

	// (2) 職業：神官と魔導師は付けられ、主人公と一般は付けられない。
	FString Reason;
	TestTrue(TEXT("神官は付けられる"), EvsEquipment::CanEquip(EEvsJob::Priest, *Manto, Reason));
	TestTrue(TEXT("魔導師は付けられる"), EvsEquipment::CanEquip(EEvsJob::Mage, *Manto, Reason));
	TestFalse(TEXT("主人公は付けられない"), EvsEquipment::CanEquip(EEvsJob::Hero, *Manto, Reason));
	TestFalse(TEXT("一般の仲間は付けられない"), EvsEquipment::CanEquip(EEvsJob::Commoner, *Manto, Reason));

	// (3) 付けると人物の値に即死よけが付き、外すと消える（生成の指定。付け替えのときの写し直しも、同じ指定を使う）。
	int32 KaronIndex = INDEX_NONE;
	const FEvsUnitTypeDef* KaronType = Data.FindUnitType(TEXT("comp_karon"), &KaronIndex);
	if (TestNotNull(TEXT("神官の種類 comp_karon がある"), KaronType))
	{
		TestTrue(TEXT("comp_karon は神官で、せいなるマントを付けられる"), KaronType->Job == EEvsJob::Priest && EvsEquipment::CanEquip(KaronType->Job, *Manto, Reason));
		FEvsPartyMember Karon;
		Karon.PersonId = 3;
		Karon.UnitType = TEXT("comp_karon");
		Karon.Level = 1;
		const FEvsUnitSpawnParams Bare = EvsGameplay::MakeMemberSpawnParams(*KaronType, KaronIndex, Karon, INDEX_NONE, Data.Items, Data.Spells, Data.Growth);
		TestFalse(TEXT("何も付けていない神官は、即死よけを持たない"), Bare.bGazeProof);
		TestFalse(TEXT("何も付けていないときの装備の合計にも、即死よけは無い"), EvsEquipment::Sum(Karon, Data.Items).bGazeProof);

		Karon.Armor = MantoId;
		const FEvsUnitSpawnParams Worn = EvsGameplay::MakeMemberSpawnParams(*KaronType, KaronIndex, Karon, INDEX_NONE, Data.Items, Data.Spells, Data.Growth);
		TestTrue(TEXT("せいなるマントを付けると、人物の値に即死よけが付く"), Worn.bGazeProof);
		TestTrue(TEXT("装備の合計にも即死よけが出る"), EvsEquipment::Sum(Karon, Data.Items).bGazeProof);
		TestTrue(TEXT("守りは、素の値にマントの 20 を足した値"), FMath::IsNearlyEqual(Worn.Defense, Bare.Defense + 20.f));
		TestEqual(TEXT("即死よけのほかの能力（体力）は変わらない"), Worn.MaxHp, Bare.MaxHp);

		// 別の守りの品（まほうのマント）に替えると消える。外しても消える。
		Karon.Armor = TEXT("eq_mahou_manto");
		TestFalse(TEXT("ほかのマントに替えると、即死よけは消える"), EvsGameplay::MakeMemberSpawnParams(*KaronType, KaronIndex, Karon, INDEX_NONE, Data.Items, Data.Spells, Data.Growth).bGazeProof);
		Karon.Armor = NAME_None;
		TestFalse(TEXT("外すと、即死よけは消える"), EvsGameplay::MakeMemberSpawnParams(*KaronType, KaronIndex, Karon, INDEX_NONE, Data.Items, Data.Spells, Data.Growth).bGazeProof);
		Karon.Armor = MantoId;
		TestTrue(TEXT("付け直すと、また付く"), EvsGameplay::MakeMemberSpawnParams(*KaronType, KaronIndex, Karon, INDEX_NONE, Data.Items, Data.Spells, Data.Growth).bGazeProof);
		// 知らない品の ID を付けていても、即死よけは付かない（マスターデータに無い物は数えない）。
		Karon.Armor = TEXT("no_such_armor");
		TestFalse(TEXT("マスターデータに無い品は、即死よけを付けない"), EvsEquipment::Sum(Karon, Data.Items).bGazeProof);
	}

	// (4) 仮置き：仮の宝箱 chest_k に、せいなるマントが 1 つ入っている。ほかの宝箱の中身（chest_a〜chest_j）は変えていない。
	const FEvsChestDef* Chest = Data.Scenario.Chests.FindByPredicate([](const FEvsChestDef& C) { return C.Id == FName(TEXT("chest_k")); });
	if (TestNotNull(TEXT("仮の宝箱 chest_k がある"), Chest))
	{
		TestTrue(TEXT("chest_k には、せいなるマントが 1 つ入っている"), Chest->Item == MantoId && Chest->Count == 1);
		for (const FEvsChestDef& Other : Data.Scenario.Chests)
		{
			TestTrue(*FString::Printf(TEXT("宝箱 %s は、chest_k と別の場所にある（1m 以上離れている）"), *Other.Id.ToString()), Other.Id == Chest->Id || FVector2D::Distance(Other.Location, Chest->Location) >= 1.f);
		}
	}
	return true;
}

#endif
