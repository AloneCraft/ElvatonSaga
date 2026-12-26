// パーティーの管理（仕様書 06 の 06.01〜06.10 と 14.04 の 4 段目）の受入の試験。
// 各節の「受入条件案」のうち、いまの実装（DEC-160・161・171・174・193・198・203・213）で外から確かめられるものを確かめる。
// 確かめるのは外から見える結果だけ：名簿・組・号令・役割の値、一覧に出る人、動いている人物の位置と行動プログラム、人物の側の号令の表。
// 確かめない案：一時離脱（物語の仕組みが無く、状態の値だけがある）、複数人の組の一括変更と「満員」（人数の上限と一括の方式が未決）、
// 搬送・救助、分断された人物の「最後に試みた合流方法」の表示、隊列の空き枠の詰め直し（DEC-193 のまま詰めない）、壁を挟んだ遅れの再合流（DEC-198 で直さない仕様）。
// 隊列の形（06.04）と狭い通路（DEC-203：並び方は変えない）は、並びの式の性質だけを確かめる。
#include "../EvsGridSubsystem.h"
#include "../EvsMenuGrid.h"
#include "Misc/AutomationTest.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "EvsTestTiming.h"
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "EvsBehavior.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsGameFramework.h"
#include "EvsUnitSubsystem.h"
#include "EvsGroundSubsystem.h"
#include "EvsMouseInput.h"
#include "EvsScreenFlowSubsystem.h"
#include "Framework/Application/SlateApplication.h"
#include "EvsPlayerControllerTestAccess.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsPartyAcceptance
{
	const EAutomationTestFlags Flags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
	using EvsTestTiming::FrameSec;	// 共通の刻み（EvsTestTiming.h）

	FEvsPersonDef MakePerson(int32 Id, const FString& Name, bool bProtagonist, FName UnitType = TEXT("ally_fighter"))
	{
		FEvsPersonDef Person;
		Person.PersonId = Id;
		Person.Name = Name;
		Person.UnitType = bProtagonist ? FName(TEXT("hero")) : UnitType;
		Person.Protagonist = bProtagonist;
		return Person;
	}

	// 試験用の人物の種類：主人公、役割になる 3 種（前衛・盾役・支援役）、決まった人物（役割に出ない）。
	TArray<FEvsUnitTypeDef> MakeTypes()
	{
		TArray<FEvsUnitTypeDef> Types;
		auto Add = [&Types](const TCHAR* Id, const TCHAR* Name, const TCHAR* Behavior, bool bCharacter)
		{
			FEvsUnitTypeDef Type;
			Type.Id = Id;
			Type.Name = Name;
			Type.Team = EEvsTeam::Ally;
			Type.Behavior = Behavior;
			Type.Character = bCharacter;
			Types.Add(Type);
		};
		Add(TEXT("hero"), TEXT("主人公"), TEXT(""), false);
		Add(TEXT("ally_fighter"), TEXT("前衛"), TEXT("companion_fighter"), false);
		Add(TEXT("ally_guard"), TEXT("盾役"), TEXT("companion_guard"), false);
		Add(TEXT("ally_healer"), TEXT("支援役"), TEXT("companion_support"), false);
		return Types;
	}

	// 名簿の中身の写し（比較用）。除く人物 ID を渡すと、その人を飛ばす。
	FString Fingerprint(const FEvsPartyRoster& Roster, int32 SkipPersonId = 0)
	{
		FString Out;
		for (const FEvsPartyMember& Member : Roster.Members)
		{
			if (Member.PersonId == SkipPersonId)
			{
				continue;
			}
			Out += FString::Printf(TEXT("%d|%s|%d|%d|%d|%d|%s|%s|%d;"), Member.PersonId, *Member.Name, Member.Squad, Member.bHasOrder ? 1 : 0, static_cast<int32>(Member.Order),
				static_cast<int32>(Member.State), *Member.BehaviorOverride, *Member.Role, Member.bMercenary ? 1 : 0);
		}
		return Out;
	}

	FEvsPartyRoster MakeRoster(int32 CompanionCount, FName UnitType = TEXT("ally_fighter"))
	{
		FEvsPartyRoster Roster;
		FString Error;
		EvsParty::AddMember(Roster, MakePerson(1, TEXT("主人公"), true), Error);
		for (int32 Id = 2; Id < 2 + CompanionCount; ++Id)
		{
			EvsParty::AddMember(Roster, MakePerson(Id, FString::Printf(TEXT("仲間%d"), Id), false, UnitType), Error);
		}
		return Roster;
	}

	// 試験用のゲーム世界と、主人公の位置・時間を進める道具。試験の世界には主人公のアクターがいないので、
	// 主人公の位置は SetLeaderLocation で決める（場面の敵から 1km 離す。敵の気づく距離は最大でも 90m）。
	struct FPartyRig
	{
		FTestWorldWrapper Wrapper;
		UWorld* World = nullptr;
		AEvsGameMode* GameMode = nullptr;
		UEvsUnitSubsystem* Units = nullptr;
		UEvsPartySubsystem* Party = nullptr;
		UEvsInventorySubsystem* Inventory = nullptr;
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
			UGameInstance* GameInstance = World->GetGameInstance();
			GameMode = World->GetAuthGameMode<AEvsGameMode>();
			Units = World->GetSubsystem<UEvsUnitSubsystem>();
			Party = GameInstance ? GameInstance->GetSubsystem<UEvsPartySubsystem>() : nullptr;
			Inventory = GameInstance ? GameInstance->GetSubsystem<UEvsInventorySubsystem>() : nullptr;
			Master = GameInstance ? GameInstance->GetSubsystem<UEvsMasterDataSubsystem>() : nullptr;
			const bool bReady = Test.TestNotNull(TEXT("進行役"), GameMode) && Test.TestNotNull(TEXT("人物の表"), Units) && Test.TestNotNull(TEXT("名簿"), Party)
				&& Test.TestNotNull(TEXT("持ち物"), Inventory) && Test.TestNotNull(TEXT("マスターデータ"), Master);
			if (!bReady)
			{
				Wrapper.ForwardErrorMessages(&Test);
				Wrapper.DestroyTestWorld(true);
				return false;
			}
			GameMode->AddPeopleToRoster({ 2, 3, 4, 5, 6, 7, 8, 9 });	// 物語の仲間がそろった状態で確かめる（始めは主人公だけ。DEC-355(1)）
			Leader = Units->GetLeaderLocation() + FVector(0.0, -100000.0, 0.0);
			Units->SetLeaderLocation(Leader);
			return true;
		}

		void Close(FAutomationTestBase& Test)
		{
			Wrapper.ForwardErrorMessages(&Test);
			Wrapper.DestroyTestWorld(true);
		}

		// 主人公を Leader に置いたまま、Sec 秒進める。
		void Tick(float Sec)
		{
			const int32 Frames = FMath::CeilToInt(Sec / FrameSec);
			for (int32 Frame = 0; Frame < Frames; ++Frame)
			{
				Units->SetLeaderLocation(Leader);
				Wrapper.TickTestWorld(FrameSec);
			}
		}

		// ワールドにいる同行中の仲間を、主人公の後ろへ並べ直す（場面から 1km 離れた所で、近くに集めるため）。
		void GatherCompanions()
		{
			Units->SetLeaderLocation(Leader);
			int32 Index = 0;
			for (const FEvsPartyMember& Member : Party->GetRoster().Members)
			{
				const int32 UnitId = Member.Protagonist ? 0 : GameMode->FindCompanionUnitId(Member.PersonId);
				if (UnitId != 0)
				{
					Units->SetUnitLocation(UnitId, Leader + FVector(-300.0 - 90.0 * Index, (Index % 2 == 0 ? -1.0 : 1.0) * 200.0, 0.0));
					++Index;
				}
			}
		}

		// 人物の主人公からの水平の距離（cm）。ワールドにいなければ負。
		double DistanceToLeader(int32 PersonId) const
		{
			FVector At = FVector::ZeroVector;
			const int32 UnitId = GameMode->FindCompanionUnitId(PersonId);
			return (UnitId != 0 && Units->GetUnitLocation(UnitId, At)) ? FVector::Dist2D(At, Leader) : -1.0;
		}

		bool Locate(int32 PersonId, FVector& OutAt) const
		{
			const int32 UnitId = GameMode->FindCompanionUnitId(PersonId);
			return UnitId != 0 && Units->GetUnitLocation(UnitId, OutAt);
		}

		// 人物の側の号令の表にいる人が、みな名簿にいる（離れた人への号令が残っていない）。
		bool OrdersAreInRoster() const
		{
			for (const TPair<int32, EEvsPartyOrder>& Pair : Units->GetPersonOrders())
			{
				if (!EvsParty::Find(Party->GetRoster(), Pair.Key))
				{
					return false;
				}
			}
			return true;
		}
	};
}

// ---------------- 手引き 06：管理画面と戦闘の表示（DEC-344・345・369・370・374・375・378）----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPartyDisplayNamesTest, "Evs.Game.Party.DisplayNames", EvsPartyAcceptance::Flags)
bool FEvsPartyDisplayNamesTest::RunTest(const FString& Parameters)
{
	using namespace EvsPartyAcceptance;
	FEvsPartyRoster Roster;
	FString Error;
	EvsParty::AddMember(Roster, MakePerson(1, TEXT("主人公"), true), Error);
	EvsParty::AddMember(Roster, MakePerson(12, TEXT("兵士"), false), Error);
	EvsParty::AddMember(Roster, MakePerson(15, TEXT("兵士"), false), Error);
	EvsParty::AddMember(Roster, MakePerson(20, TEXT(""), false), Error);
	EvsParty::AddMember(Roster, MakePerson(21, TEXT(""), false), Error);
	auto Name = [&Roster](int32 Id) { return EvsPartyView::DisplayName(Roster, *EvsParty::Find(Roster, Id)); };
	TestEqual(TEXT("同じ名前の人には番号が付く"), Name(12), FString(TEXT("兵士 #12")));
	TestEqual(TEXT("もう 1 人にも付く"), Name(15), FString(TEXT("兵士 #15")));
	TestEqual(TEXT("1 人だけの名前には付かない"), Name(1), FString(TEXT("主人公")));
	TestEqual(TEXT("名前が空でも落ちない"), Name(20), FString(TEXT(" #20")));
	EvsParty::RemoveMember(Roster, 12, Error);
	TestEqual(TEXT("1 人になれば、番号は消える"), Name(15), FString(TEXT("兵士")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPartyFarFromLeaderTest, "Evs.Game.Party.FarFromLeader", EvsPartyAcceptance::Flags)
bool FEvsPartyFarFromLeaderTest::RunTest(const FString& Parameters)
{
	auto Far = [](double X, double Y, double Z) { return EvsParty::IsFarFromLeader(FVector::ZeroVector, FVector(X, Y, Z)); };
	TestFalse(TEXT("99m は離れていない"), Far(9900.0, 0.0, 0.0));
	TestFalse(TEXT("ちょうど 100m は離れていない"), Far(10000.0, 0.0, 0.0));
	TestTrue(TEXT("101m は離れている"), Far(10100.0, 0.0, 0.0));
	TestFalse(TEXT("高さの違いは数えない"), Far(0.0, 0.0, 20000.0));
	TestTrue(TEXT("斜めでも、水平の長さで測る"), Far(7100.0, 7100.0, 0.0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPartyMemberStatsTest, "Evs.Game.Party.MemberStats", EvsPartyAcceptance::Flags)
bool FEvsPartyMemberStatsTest::RunTest(const FString& Parameters)
{
	using namespace EvsPartyAcceptance;
	FPartyRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	const FEvsMasterData& Data = Rig.Master->Get();
	// 画面の合計が、動いている人物の能力と同じになるか。
	auto Check = [this, &Data](const FEvsPartyMember& Member, const TCHAR* What)
	{
		const FEvsUnitTypeDef* Type = Data.FindUnitType(Member.UnitType);
		if (!TestNotNull(What, Type))
		{
			return EvsPartyView::FMemberStats();
		}
		const EvsPartyView::FMemberStats Stats = EvsPartyView::MemberStats(Member, Type, Data.Growth, Data.Items);
		const FEvsUnitSpawnParams Params = EvsGameplay::MakeMemberSpawnParams(*Type, 0, Member, INDEX_NONE, Data.Items, Data.Spells, Data.Growth);
		TestTrue(FString::Printf(TEXT("%s：合計が、動いている人物の能力と同じ（体力 %.1f・%.1f、強さ %.1f・%.1f、守り %.1f・%.1f、速さ %.1f・%.1f）"), What,
			Stats.MaxHp.Total(), Params.MaxHp, Stats.Attack.Total(), Params.Attack, Stats.Defense.Total(), Params.Defense, Stats.Agility.Total(), Params.Agility),
			FMath::IsNearlyEqual(Stats.MaxHp.Total(), Params.MaxHp) && FMath::IsNearlyEqual(Stats.Attack.Total(), Params.Attack)
			&& FMath::IsNearlyEqual(Stats.Defense.Total(), Params.Defense) && FMath::IsNearlyEqual(Stats.Agility.Total(), Params.Agility));
		return Stats;
	};
	const FEvsItemDef* Sword = Data.Items.FindByPredicate([](const FEvsItemDef& Item) { return Item.Kind == EEvsItemKind::Weapon && Item.AttackBonus > 0.f; });
	const FEvsItemDef* Armor = Data.Items.FindByPredicate([](const FEvsItemDef& Item) { return Item.Kind == EEvsItemKind::Armor && Item.DefenseBonus > 0.f; });
	const FEvsPartyMember* Jino = EvsParty::Find(Rig.Party->GetRoster(), 3);
	const FEvsPartyMember* Hero = EvsParty::FindProtagonist(Rig.Party->GetRoster());
	if (TestTrue(TEXT("剣・鎧・ジノー・主人公がある"), Sword && Armor && Jino && Hero))
	{
		FEvsPartyMember Member = *Jino;
		Member.Weapon = Member.Bow = Member.Shield = Member.Armor = Member.Helmet = NAME_None;
		const EvsPartyView::FMemberStats Bare = Check(Member, TEXT("何も付けない仲間"));
		Member.Weapon = Sword->Id;
		Member.Armor = Armor->Id;
		const EvsPartyView::FMemberStats Dressed = Check(Member, TEXT("剣と鎧を付けた仲間"));
		TestTrue(TEXT("装備は基礎を変えず、装備の分に入る"), Dressed.Attack.Base == Bare.Attack.Base && Dressed.Attack.Equip == Sword->AttackBonus + Armor->AttackBonus && Bare.Attack.Equip == 0.f);

		FEvsPartyMember Merc = Member;
		Merc.bMercenary = true;
		Merc.Rank = 1;
		const EvsPartyView::FMemberStats Rank1 = Check(Merc, TEXT("階級 1 の傭兵"));
		Merc.Rank = 3;
		const EvsPartyView::FMemberStats Rank3 = Check(Merc, TEXT("階級 3 の傭兵"));
		TestTrue(TEXT("傭兵の基礎は階級で変わる"), Rank3.MaxHp.Base != Rank1.MaxHp.Base && Rank3.MaxHp.Base == EvsGrowth::RankDef(Data.Growth, 3)->Hp);
		TestTrue(TEXT("傭兵のレベルの文に、階級の名前が出る"), EvsPartyView::LevelText(Merc, Data.Growth).Contains(EvsGrowth::RankName(Data.Growth, 3)));

		FEvsPartyMember Lead = *Hero;
		Lead.Level = 0;
		Lead.Exp = 0;
		const EvsPartyView::FMemberStats Lv0 = Check(Lead, TEXT("レベル 0 の主人公"));
		const FString Next = FString::FromInt(EvsGrowth::LevelMinExp(Data.Growth, 1));
		TestEqual(TEXT("次のレベルまでの経験値"), EvsPartyView::LevelText(Lead, Data.Growth), FString::Printf(TEXT("Lv 0（次のレベルまで あと %s）"), *Next));
		Lead.Level = 10;
		const EvsPartyView::FMemberStats Lv10 = Check(Lead, TEXT("レベル 10 の主人公"));
		TestEqual(TEXT("主人公の基礎の体力は、レベル 10 で 160 増える"), Lv10.MaxHp.Base - Lv0.MaxHp.Base, 160.f);
		Lead.Level = EvsGrowth::MaxLevel;
		TestEqual(TEXT("レベルがいちばん上"), EvsPartyView::LevelText(Lead, Data.Growth), FString(TEXT("Lv 200（いちばん上）")));
		TestEqual(TEXT("仲間のレベル"), EvsPartyView::LevelText(*Jino, Data.Growth), FString::Printf(TEXT("Lv %d（レベルは上がらない）"), Jino->Level));
	}
	const EvsPartyView::FMemberStats Unknown = EvsPartyView::MemberStats(FEvsPartyMember(), nullptr, Data.Growth, Data.Items);
	TestEqual(TEXT("種類が見つからない人でも落ちない"), Unknown.MaxHp.Total(), 0.f);
	EvsPartyView::FStatLine Line;
	Line.Base = 47.f;
	Line.Equip = 10.f;
	TestEqual(TEXT("能力の文"), EvsPartyView::StatText(TEXT("強さ"), Line), FString(TEXT("強さ 47 + 10 = 57")));

	// 表と詳しい欄に出る：離れた仲間の印、選んだ人の名前と能力。
	UGameInstance* GameInstance = Rig.World->GetGameInstance();
	Rig.GatherCompanions();
	auto StateOf = [GameInstance](int32 PersonId)
	{
		EvsMenuGrid::FModel Model;
		EvsMenuGrid::Build(GameInstance, EvsMenuGrid::Party, Model);
		const EvsGrid::FRow* Row = Model.Find(PersonId);
		const int32 Column = Model.Columns.IndexOfByPredicate([](const EvsGrid::FColumn& C) { return C.Id == TEXT("state"); });
		return Row && Row->Cells.IsValidIndex(Column) ? Row->Cells[Column].Text : FString(TEXT("行がない"));
	};
	const int32 JinoUnit = Rig.GameMode->FindCompanionUnitId(3);
	if (TestTrue(TEXT("ジノーがワールドにいる"), JinoUnit != 0))
	{
		TestFalse(TEXT("近くにいれば、印は出ない"), StateOf(3).Contains(EvsParty::FarMark()));
		Rig.Units->SetUnitLocation(JinoUnit, Rig.Leader + FVector(15000.0, 0.0, 0.0));
		TestTrue(TEXT("150m 離れると「はなれている」と出る"), StateOf(3).Contains(TEXT("はなれている")));
		Rig.Party->SelectPerson(3);
		const FString Detail = EvsMenuGrid::PersonDetail(GameInstance);
		TestTrue(FString::Printf(TEXT("詳しい欄に、名前・体力・能力・状態・号令が出る（%s）"), *Detail),
			Detail.Contains(EvsParty::Find(Rig.Party->GetRoster(), 3)->Name) && Detail.Contains(TEXT("体力")) && Detail.Contains(TEXT("強さ")) && Detail.Contains(TEXT("状態：なし")) && Detail.Contains(TEXT("号令：")));
	}
	Rig.Party->SelectPerson(Rig.GameMode->GetProtagonistPersonId());
	const FString HeroDetail = EvsMenuGrid::PersonDetail(GameInstance);
	TestTrue(FString::Printf(TEXT("主人公には、組と号令を出さない（%s）"), *HeroDetail), HeroDetail.Contains(TEXT("主人公")) && !HeroDetail.Contains(TEXT("号令")) && !HeroDetail.Contains(TEXT(" 組")));
	Rig.Close(*this);
	return true;
}

// 号令「この敵を攻める」で指した敵に印を出す（DEC-370）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsHudTargetMarkTest, "Evs.Game.Hud.Acceptance.TargetMark", EvsPartyAcceptance::Flags)
bool FEvsHudTargetMarkTest::RunTest(const FString& Parameters)
{
	using namespace EvsPartyAcceptance;
	FPartyRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	Rig.GatherCompanions();
	TestEqual(TEXT("指していなければ、印は無い"), AEvsHUD::OrderedEnemies(*Rig.Units).Num(), 0);
	FEvsUnitSpawnParams Params;
	Params.Team = EEvsTeam::Enemy;
	Params.MaxHp = 1000.f;
	Params.Location = Rig.Leader + FVector(4000.0, 0.0, 0.0);
	const int32 Enemy = Rig.Units->SpawnUnit(Params);
	Rig.Tick(FrameSec);
	TArray<int32> Persons;
	for (const FEvsPartyMember& Member : Rig.Party->GetRoster().Members)
	{
		if (!Member.Protagonist && Persons.Num() < 2 && Rig.GameMode->FindCompanionUnitId(Member.PersonId) != 0)
		{
			Persons.Add(Member.PersonId);
		}
	}
	FString Message;
	TestTrue(TEXT("2 人に、敵を指して攻めさせる"), Persons.Num() == 2 && Rig.GameMode->SendPersonsAgainst(Persons, Enemy, Message) == 2);
	TestTrue(TEXT("2 人が同じ敵を指しても、印は 1 つ"), AEvsHUD::OrderedEnemies(*Rig.Units) == TArray<int32>{ Enemy });
	Rig.GameMode->OrderPersons(Persons, EEvsPartyOrder::Follow, Message);
	TestEqual(TEXT("号令が変わると、印は消える"), AEvsHUD::OrderedEnemies(*Rig.Units).Num(), 0);
	Rig.GameMode->SendPersonsAgainst(Persons, Enemy, Message);
	Rig.Units->DespawnUnit(Enemy);
	Rig.Tick(FrameSec);
	TestEqual(TEXT("敵がいなくなると、印は消える"), AEvsHUD::OrderedEnemies(*Rig.Units).Num(), 0);
	Rig.Close(*this);
	return true;
}

// 敵の頭の上の印（▼ と ◎）は、大きな敵でも体に埋まらない（DEC-369(12)・370・446）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsHudTargetMarkHeightTest, "Evs.Game.Hud.Acceptance.TargetMarkHeight", EvsPartyAcceptance::Flags)
bool FEvsHudTargetMarkHeightTest::RunTest(const FString& Parameters)
{
	using namespace EvsPartyAcceptance;
	TestEqual(TEXT("見た目が決まっていない敵は 230cm"), AEvsHUD::TargetMarkHeightCm(nullptr), 230.f);
	FEvsTypeVisual Look;
	Look.Scale = 1.09f;
	TestEqual(TEXT("専用のモデルが無い小さい敵も 230cm より下げない"), AEvsHUD::TargetMarkHeightCm(&Look), 230.f);
	Look.Scale = 5.1f;
	TestTrue(TEXT("専用のモデルが無い大きい敵は、仮の形（高さ 5.1m）の上"), AEvsHUD::TargetMarkHeightCm(&Look) > 510.f);

	FPartyRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	// 種類の見た目は、ゲームが GameData から登録した物を使う。
	auto MarkOverFeet = [this, &Rig](const TCHAR* TypeId, float& OutBodyCm)
	{
		int32 TypeIndex = INDEX_NONE;
		Rig.Master->Get().FindUnitType(FName(TypeId), &TypeIndex);
		const FEvsTypeVisual* Visual = Rig.Units->GetTypeVisuals().Find(TypeIndex);
		OutBodyCm = Visual ? Visual->HeightCm() : 0.f;
		FEvsUnitSpawnParams Params;
		Params.Team = EEvsTeam::Enemy;
		Params.TypeIndex = TypeIndex;
		Params.Location = Rig.Leader + FVector(4000.0, 0.0, 0.0);
		const int32 Enemy = Rig.Units->SpawnUnit(Params);
		FVector Feet, Mark;
		if (!TestTrue(FString::Printf(TEXT("%s の印の位置が決まる"), TypeId), Visual && Rig.Units->GetUnitLocation(Enemy, Feet) && AEvsHUD::GetTargetMarkLocation(*Rig.Units, Enemy, Mark)))
		{
			return 0.f;
		}
		TestTrue(FString::Printf(TEXT("%s の印は、足元の真上"), TypeId), FVector::Dist2D(Feet, Mark) < 0.1);
		Rig.Units->DespawnUnit(Enemy);
		TestFalse(FString::Printf(TEXT("%s がいなくなると、印の位置も無い"), TypeId), AEvsHUD::GetTargetMarkLocation(*Rig.Units, Enemy, Mark));
		return static_cast<float>(Mark.Z - Feet.Z);
	};
	float BodyCm = 0.f;
	TestEqual(TEXT("ふつうの敵（メタルフロッグ）は 230cm"), MarkOverFeet(TEXT("mon_004"), BodyCm), 230.f, 0.1f);
	const float Cyclops = MarkOverFeet(TEXT("mon_051"), BodyCm);
	TestTrue(TEXT("背の高いふつうの敵（サイクロプス 3.3m）は、頭の上"), BodyCm > 230.f && Cyclops >= BodyCm + 49.9f);
	const float Agura = MarkOverFeet(TEXT("mon_r100"), BodyCm);
	TestTrue(TEXT("大きなボス（アグーラ）は、頭の上"), BodyCm > 700.f && Agura >= BodyCm + 49.9f);
	// イドは浮いて上下する。いちばん上がるのは、大きさ 1 で 14cm（EvsCreatureVisuals.cpp の BobCm の 2 倍）× 描く大きさ 4.59。
	const float Ido = MarkOverFeet(TEXT("mon_r010"), BodyCm);
	TestTrue(TEXT("浮くボス（イド）は、いちばん上がったときの頭より上"), BodyCm > 700.f && Ido > BodyCm + 14.f * 4.59f);
	Rig.Close(*this);
	return true;
}

// いつも出す 3 つの窓は、合わせて画面の 4 分の 1 まで（DEC-378。横 1280 × 縦 720、文字の大きさは標準）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsHudWindowBudgetTest, "Evs.Game.Hud.Acceptance.WindowBudget", EvsPartyAcceptance::Flags)
bool FEvsHudWindowBudgetTest::RunTest(const FString& Parameters)
{
	using namespace EvsPartyAcceptance;
	if (!FSlateApplication::IsInitialized() || !FSlateApplication::Get().GetRenderer())
	{
		AddInfo(TEXT("測れなかった：画面の部品を作る仕組みがない"));
		return true;
	}
	FPartyRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	UGameInstance* GameInstance = Rig.World->GetGameInstance();
	Rig.World->GetSubsystem<UEvsScreenFlowSubsystem>()->StartNewGame();
	EvsTestParty::JoinPair(Rig.World);
	UEvsQuestSubsystem* Quest = GameInstance->GetSubsystem<UEvsQuestSubsystem>();
	FEvsQuestLog Log = Quest->GetLog();
	for (const FEvsQuestDef& Def : Rig.Master->Get().Quests)
	{
		if (Log.Quests.FilterByPredicate([](const FEvsQuestProgress& P) { return P.State != EEvsQuestState::Inactive; }).Num() < 3)
		{
			EvsQuest::Accept(Log, Def);
		}
	}
	Quest->SetLog(Log);
	UEvsNoticeSubsystem* Notice = GameInstance->GetSubsystem<UEvsNoticeSubsystem>();
	for (const TCHAR* Line : { TEXT("やくそうを 3 個 手に入れた"), TEXT("ジノーが 戦闘不能に なった"), TEXT("ローランの町に 着いた") })
	{
		Notice->Post(Line);
	}
	AEvsHUD* Hud = Rig.World->SpawnActor<AEvsHUD>();
	const FIntPoint Screen(1280, 720);
	const TArray<FVector2D> Sizes = Hud->MeasureAlwaysOnWindows(Screen);
	double Area = 0.0;
	for (const FVector2D& Size : Sizes)
	{
		AddInfo(FString::Printf(TEXT("窓 %.0f × %.0f ピクセル"), Size.X, Size.Y));
		Area += Size.X * Size.Y;
		TestTrue(TEXT("窓が画面の横からはみ出さない"), Size.X > 0.0 && Size.X <= Screen.X);
	}
	const double Limit = Screen.X * Screen.Y * EvsHud::AlwaysOnWindowShare;
	TestTrue(TEXT("状態とお知らせの窓が出ている"), Sizes.Num() >= 2);
	TestTrue(FString::Printf(TEXT("3 つの窓の合計 %.0f が、画面の 4 分の 1（%.0f）に収まる"), Area, Limit), Area <= Limit);
	Rig.Close(*this);
	return true;
}

// ---------------- 06.01・06.02・06.03：所属・人数・加入と離脱・保持（ワールドなし）----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPartyAcceptRosterTest, "Evs.Game.Party.Acceptance.Roster", EvsPartyAcceptance::Flags)
bool FEvsPartyAcceptRosterTest::RunTest(const FString& Parameters)
{
	using namespace EvsPartyAcceptance;
	const TArray<FEvsUnitTypeDef> Types = MakeTypes();
	FString Error;
	TArray<FString> Issues;

	// ---- 06.01.01.01：有効な人物だけを加えられ、二重・存在しない参照を見つけられる ----
	FEvsPartyRoster Roster = MakeRoster(5);
	TestTrue(TEXT("(06.01.01) 加えた人だけの名簿は成り立っている"), EvsParty::Validate(Roster, Types, Issues) && Issues.Num() == 0);
	{
		const FString Before = Fingerprint(Roster);
		TestFalse(TEXT("(06.01.01) 同じ人物を二重に加えられない"), EvsParty::AddMember(Roster, MakePerson(3, TEXT("仲間3"), false), Error));
		TestFalse(TEXT("(06.01.01) 人物ID が 0 の人は加えられない"), EvsParty::AddMember(Roster, MakePerson(0, TEXT("不正"), false), Error));
		TestFalse(TEXT("(06.01.01) 主人公を二人にできない"), EvsParty::AddMember(Roster, MakePerson(90, TEXT("別の主人公"), true), Error));
		TestEqual(TEXT("(06.01.02) 断られた加入の後も、名簿は元のまま"), Fingerprint(Roster), Before);
	}
	{
		FEvsPartyRoster Bad = Roster;
		Bad.Members.Add(*EvsParty::Find(Roster, 3));
		TestFalse(TEXT("(06.01.01) 同じ人物が二人いる名簿を見つける"), EvsParty::Validate(Bad, Types, Issues));
		TestTrue(TEXT("(06.01.01) 見つけた理由に、二人いることと人物が出る"), Issues.Num() == 1 && Issues[0].Contains(TEXT("二人")) && Issues[0].Contains(TEXT("3")));
		TestEqual(TEXT("(06.03.01) 見つけた食い違いを直すと、二人目が外れる"), EvsParty::Repair(Bad), 1);
		TestTrue(TEXT("(06.03.01) 直した名簿は成り立つ・人数は元のまま"), EvsParty::Validate(Bad, Types, Issues) && Bad.Members.Num() == Roster.Members.Num());
	}
	{
		FEvsPartyRoster Bad = Roster;
		Bad.Members[2].UnitType = TEXT("no_such_type");
		TestFalse(TEXT("(06.01.01) 人物の種類が存在しない参照を見つける"), EvsParty::Validate(Bad, Types, Issues));
		TestTrue(TEXT("(06.01.01) 理由に種類の名前が出る"), Issues.Num() == 1 && Issues[0].Contains(TEXT("no_such_type")));
		TestTrue(TEXT("(06.01.01) 種類の表を渡さなければ、種類は調べない"), EvsParty::Validate(Bad, TArray<FEvsUnitTypeDef>(), Issues));
	}
	{
		FEvsPartyRoster Bad = Roster;
		Bad.Members[1].Squad = 0;
		Bad.Members[2].Squad = EvsParty::SquadCount + 1;
		TestFalse(TEXT("(06.07.01) 組が 1〜4 の外の人を見つける"), EvsParty::Validate(Bad, Types, Issues));
		TestEqual(TEXT("(06.07.01) 組の食い違いは 2 件"), Issues.Num(), 2);
		FEvsPartyRoster NoHero = Roster;
		NoHero.Members.RemoveAt(0);
		TestFalse(TEXT("(06.01.01) 主人公のいない名簿を見つける"), EvsParty::Validate(NoHero, Types, Issues));
		FEvsPartyRoster TwoHeroes = Roster;
		TwoHeroes.Members[1].Protagonist = true;
		TestFalse(TEXT("(06.01.01) 主人公が二人いる名簿を見つける"), EvsParty::Validate(TwoHeroes, Types, Issues));
		FEvsPartyRoster HeroOrder = Roster;
		HeroOrder.Members[0].bHasOrder = true;
		TestFalse(TEXT("(06.08.02) 主人公に個別の号令が付いた名簿を見つける"), EvsParty::Validate(HeroOrder, Types, Issues));
		const FEvsPartyMember Twin = Bad.Members[3];	// 自分の配列の要素は、写してから足す
		Bad.Members.Add(Twin);
		Bad.Members[0].bHasOrder = true;
		TestEqual(TEXT("(06.03.01) 組の範囲外 2 件・二重 1 件・主人公の号令 1 件が、あわせて 4 件直る"), EvsParty::Repair(Bad), 4);
		TestTrue(TEXT("(06.03.01) 直した後は成り立つ"), EvsParty::Validate(Bad, Types, Issues));
	}

	// ---- 06.01.03.01・06.03.02.01：保存の前後で保持対象が一致し、一時離脱の人の役割や組が失われない ----
	FEvsPartyRoster Mixed = Roster;
	EvsParty::SetSquad(Mixed, 2, 2, Error);
	EvsParty::SetSquad(Mixed, 3, 2, Error);
	EvsParty::SetSquad(Mixed, 4, 3, Error);
	EvsParty::OrderPerson(Mixed, 3, EEvsPartyOrder::Attack, Error);
	EvsParty::OrderSquad(Mixed, 3, EEvsPartyOrder::Hold);
	EvsParty::SetRole(Mixed, 5, TEXT("ally_guard"), Types, Error);
	EvsParty::Find(Mixed, 2)->State = EEvsMemberState::Down;
	EvsParty::Find(Mixed, 6)->State = EEvsMemberState::Away;	// 一時離脱（状態の値だけがある）
	EvsParty::SetSquad(Mixed, 6, 4, Error);
	{
		FEvsSaveData Data;
		Data.Roster = Mixed;
		Data.PartyOrder = EEvsPartyOrder::Hold;
		FString Json;
		FEvsSaveData Loaded;
		TestTrue(TEXT("(06.01.03) 名簿を保存の形へ書ける"), EvsSave::ToJson(Data, Json));
		TestTrue(TEXT("(06.01.03) 書いたものを読める"), EvsSave::FromJson(Json, Loaded, Error));
		TestEqual(TEXT("(06.01.03) 保存の前後で、名簿（組・号令・役割・状態・傭兵の印）が一致する"), Fingerprint(Loaded.Roster), Fingerprint(Mixed));
		TestEqual(TEXT("(06.01.03) 全体の号令も一致する"), Loaded.PartyOrder, EEvsPartyOrder::Hold);
		const FEvsPartyMember* Away = EvsParty::Find(Loaded.Roster, 6);
		TestTrue(TEXT("(06.03.02) 一時離脱の人の組と役割は、保存を通っても残る"), Away && Away->State == EEvsMemberState::Away && Away->Squad == 4);
		TestTrue(TEXT("(06.03.02) 一時離脱の人も、名簿の一覧（全員）から消えない・戦闘不能の一覧には出ない"),
			EvsPartyView::Rows(Loaded.Roster, EEvsPartySort::Roster, 0).Contains(6) && !EvsPartyView::Rows(Loaded.Roster, EEvsPartySort::Roster, EvsParty::SquadCount + 1).Contains(6));
		TestEqual(TEXT("(06.03.02) 人数の内訳（同行・戦闘不能・一時離脱）の合計は名簿の人数"),
			EvsParty::CountByState(Loaded.Roster, EEvsMemberState::Active) + EvsParty::CountByState(Loaded.Roster, EEvsMemberState::Down) + EvsParty::CountByState(Loaded.Roster, EEvsMemberState::Away), Loaded.Roster.Members.Num());
		// 一時離脱にしても、ほかの人の組・号令・役割は変わらない。
		FEvsPartyRoster Pause = Mixed;
		EvsParty::Find(Pause, 3)->State = EEvsMemberState::Away;
		TestEqual(TEXT("(06.03.02) 一人を一時離脱にしても、ほかの人の中身は変わらない"), Fingerprint(Pause, 3), Fingerprint(Mixed, 3));
	}
	{
		// 古い保存・手で直した保存で、組が範囲の外・同じ人が二人でも、読んだ後は壊れず、組の一覧と組への号令に届く。
		FEvsSaveData Data;
		Data.Roster = Mixed;
		Data.Roster.Members[3].Squad = 9;	// 人物 4
		const FEvsPartyMember Twin = Data.Roster.Members[1];	// 人物 2 が二人（自分の配列の要素は、写してから足す）
		Data.Roster.Members.Add(Twin);
		FString Json;
		FEvsSaveData Loaded;
		EvsSave::ToJson(Data, Json);
		// 直したことは警告で 1 回知らせる（組の範囲外 1 件・二重 1 件。DEC-238 の (2)）。
		AddExpectedMessage(TEXT("保存データの名簿の食い違いを 2 件直して読みました"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
		TestTrue(TEXT("(06.03.02.01) 組が範囲外・二重の名簿を含む保存も読める"), EvsSave::FromJson(Json, Loaded, Error));
		TestEqual(TEXT("(06.03.02.01) 二人目は外れ、人数は元のまま"), Loaded.Roster.Members.Num(), Mixed.Members.Num());
		const FEvsPartyMember* Four = EvsParty::Find(Loaded.Roster, 4);
		TestTrue(TEXT("(06.03.02.01) 範囲外の組は 1 組になり、組の一覧にいる"), Four && Four->Squad == 1 && EvsPartyView::Rows(Loaded.Roster, EEvsPartySort::Roster, 1).Contains(4));
		TestTrue(TEXT("(06.03.02.01) 読んだ名簿は成り立つ"), EvsParty::Validate(Loaded.Roster, Types, Issues));
		FEvsPartyRoster Copy = Loaded.Roster;
		EvsParty::OrderSquad(Copy, 1, EEvsPartyOrder::Attack);
		TestTrue(TEXT("(06.03.02.01) 組への号令が、直した人にも届く"), EvsParty::EffectiveOrder(*EvsParty::Find(Copy, 4), EEvsPartyOrder::Follow) == EEvsPartyOrder::Attack);
	}

	// ---- 06.03.01・06.03.03：加入・離脱・再加入。離脱した人への参照が残らず、再加入で二人にならない ----
	{
		FEvsPartyRoster Party = MakeRoster(5);
		EvsParty::SetSquad(Party, 4, 3, Error);
		EvsParty::OrderPerson(Party, 4, EEvsPartyOrder::Hold, Error);
		TestTrue(TEXT("(06.03.03) 離れる前は、その人への号令が号令の表にある"), EvsParty::PersonOrders(Party).Contains(4));
		TestTrue(TEXT("(06.03.03) 仲間は離脱できる"), EvsParty::RemoveMember(Party, 4, Error));
		TestFalse(TEXT("(06.03.03) 離脱後は名簿にいない"), EvsParty::Find(Party, 4) != nullptr);
		TestFalse(TEXT("(06.03.03) 離脱後は、その人への号令が号令の表に残らない"), EvsParty::PersonOrders(Party).Contains(4));
		bool bInAnyList = false;
		for (int32 Filter = 0; Filter < EvsPartyView::FilterCount; ++Filter)
		{
			bInAnyList |= EvsPartyView::Rows(Party, EEvsPartySort::Roster, Filter).Contains(4);
		}
		TestFalse(TEXT("(06.03.03・06.07.01) 離脱後は、どの一覧（全員・各組・戦闘不能）にも出ない"), bInAnyList);
		TestEqual(TEXT("(06.07.02) 離脱した人の元の組へ号令しても、離脱済みの人へは届かない"), EvsParty::OrderSquad(Party, 3, EEvsPartyOrder::Attack), 0);
		const FString Before = Fingerprint(Party);
		TestFalse(TEXT("(06.03.01) 離脱の二度目は断られる"), EvsParty::RemoveMember(Party, 4, Error));
		TestEqual(TEXT("(06.03.01) 断られた離脱の後も、名簿は元のまま"), Fingerprint(Party), Before);
		TestFalse(TEXT("(06.03.01) 主人公は離脱できない"), EvsParty::RemoveMember(Party, 1, Error));
		// 再加入：同じ契機をもう一度実行しても二人にならず、前の組・号令を引き継がない（所属未定ではなく 1 組）。
		TestTrue(TEXT("(06.03.01) 同じ人物が再び仲間になれる"), EvsParty::AddMember(Party, MakePerson(4, TEXT("仲間4"), false), Error));
		TestFalse(TEXT("(06.03.01) 同じ契機の再実行で、二人にならない"), EvsParty::AddMember(Party, MakePerson(4, TEXT("仲間4"), false), Error));
		int32 Count = 0;
		for (const FEvsPartyMember& Member : Party.Members)
		{
			Count += Member.PersonId == 4 ? 1 : 0;
		}
		TestEqual(TEXT("(06.03.01) 人物 4 は名簿に一人だけ"), Count, 1);
		const FEvsPartyMember* Back = EvsParty::Find(Party, 4);
		TestTrue(TEXT("(06.03.01) 再加入した人は、同行中・1 組・個別の号令なし"), Back && Back->State == EEvsMemberState::Active && Back->Squad == 1 && !Back->bHasOrder);
		TestFalse(TEXT("(06.03.03) 再加入した人に、前の号令が戻らない"), EvsParty::PersonOrders(Party).Contains(4));
		TestTrue(TEXT("(06.03.03) 離脱と再加入のあとも名簿は成り立つ"), EvsParty::Validate(Party, Types, Issues));
	}

	// ---- 06.02.01・06.02.02・06.02.03：人数を段階的に増やしても、識別・保存・一覧・人数の内訳が崩れない。人数の上限は設けていない ----
	{
		FEvsPartyRoster Big = MakeRoster(0);
		int32 NextId = 2;
		for (const int32 Target : { 10, 50, 100, 300, 500 })
		{
			while (Big.Members.Num() < Target)
			{
				EvsParty::AddMember(Big, MakePerson(NextId, TEXT("傭兵"), false), Error);	// 同じ名前でも、人物 ID で別の人
				EvsParty::SetSquad(Big, NextId, NextId % EvsParty::SquadCount + 1, Error);
				if (NextId % 7 == 0)
				{
					EvsParty::Find(Big, NextId)->State = EEvsMemberState::Down;
				}
				else if (NextId % 11 == 0)
				{
					EvsParty::Find(Big, NextId)->State = EEvsMemberState::Away;
				}
				++NextId;
			}
			const FString Label = FString::Printf(TEXT("(06.02・%d 人)"), Target);
			TestEqual(Label + TEXT(" 人数を増やしても加えた分だけ増える（上限で断られない）"), Big.Members.Num(), Target);
			TestTrue(Label + TEXT(" 名簿は成り立つ（人物 ID の重複なし）"), EvsParty::Validate(Big, TArray<FEvsUnitTypeDef>(), Issues));
			const TArray<int32> All = EvsPartyView::Rows(Big, EEvsPartySort::Roster, 0);
			TSet<int32> Unique(All);
			TestTrue(Label + TEXT(" 一覧（全員）に全員が一度ずつ出る（表示の省略で人が消えない）"), All.Num() == Target && Unique.Num() == Target);
			int32 Active = 0, Down = 0, Away = 0;
			for (const FEvsPartyMember& Member : Big.Members)
			{
				Active += Member.State == EEvsMemberState::Active ? 1 : 0;
				Down += Member.State == EEvsMemberState::Down ? 1 : 0;
				Away += Member.State == EEvsMemberState::Away ? 1 : 0;
			}
			TestTrue(Label + TEXT(" 同行・戦闘不能・一時離脱の人数が、数え直した値と一致する"),
				EvsParty::CountByState(Big, EEvsMemberState::Active) == Active && EvsParty::CountByState(Big, EEvsMemberState::Down) == Down && EvsParty::CountByState(Big, EEvsMemberState::Away) == Away);
			TestEqual(Label + TEXT(" 内訳の合計は名簿の人数"), Active + Down + Away, Target);
			int32 InSquads = 0;
			for (int32 Filter = 1; Filter <= EvsParty::SquadCount; ++Filter)
			{
				InSquads += EvsPartyView::Rows(Big, EEvsPartySort::Roster, Filter).Num();
			}
			TestEqual(Label + TEXT(" 各組の人数の合計は、主人公を除く全員"), InSquads, Target - 1);
			TestEqual(Label + TEXT(" 戦闘不能の一覧の人数は、戦闘不能の人数"), EvsPartyView::Rows(Big, EEvsPartySort::Roster, EvsParty::SquadCount + 1).Num(), Down);
			FEvsSaveData Data;
			Data.Roster = Big;
			FString Json;
			FEvsSaveData Loaded;
			TestTrue(Label + TEXT(" 保存して読み直せる"), EvsSave::ToJson(Data, Json) && EvsSave::FromJson(Json, Loaded, Error));
			TestEqual(Label + TEXT(" 保存・復元で脱落も重複もなく、中身が一致する"), Fingerprint(Loaded.Roster), Fingerprint(Big));
		}
	}
	return true;
}

// 号令「守れ」（DEC-365・366）：名前が「守れ」。全員へ出すと全員の号令が守れ。保存して読み直しても守れのまま。古い値（0〜2）もそのまま読める。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPartyGuardOrderTest, "Evs.Game.Party.GuardOrder", EvsPartyAcceptance::Flags)
bool FEvsPartyGuardOrderTest::RunTest(const FString& Parameters)
{
	using namespace EvsPartyAcceptance;
	FString Error;
	TestEqual(TEXT("号令「守れ」の名前は守れ"), FString(EvsParty::OrderName(EEvsPartyOrder::Guard)), FString(TEXT("守れ")));

	FEvsPartyRoster Roster = MakeRoster(10);
	EEvsPartyOrder Global = EEvsPartyOrder::Follow;
	EvsParty::OrderAll(Roster, Global, EEvsPartyOrder::Guard);
	TestEqual(TEXT("全体へ守れを出すと、全体の号令が守れ"), Global, EEvsPartyOrder::Guard);
	bool bAllGuard = true;
	for (const FEvsPartyMember& Member : Roster.Members)
	{
		bAllGuard = bAllGuard && EvsParty::EffectiveOrder(Member, Global) == EEvsPartyOrder::Guard;
	}
	TestTrue(TEXT("全員の号令が守れ"), bAllGuard);

	// 0〜3（3 が守れ）を保存して読み直し、号令と名簿が変わらないことを確かめる。
	for (const int32 Value : { 0, 1, 2, 3 })
	{
		FEvsSaveData Data;
		Data.Roster = Roster;
		Data.PartyOrder = static_cast<EEvsPartyOrder>(Value);
		FString Json;
		FEvsSaveData Loaded;
		TestTrue(FString::Printf(TEXT("号令の値 %d を保存して読み直せる"), Value), EvsSave::ToJson(Data, Json) && EvsSave::FromJson(Json, Loaded, Error));
		TestEqual(FString::Printf(TEXT("号令の値 %d は保存の前後で一致する"), Value), Loaded.PartyOrder, Data.PartyOrder);
		TestEqual(FString::Printf(TEXT("号令の値 %d では名簿も一致する"), Value), Fingerprint(Loaded.Roster), Fingerprint(Roster));
	}
	return true;
}

// ---------------- 06.07・06.08・14.04：組・号令・役割・一覧の決まり（ワールドなし）----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPartyAcceptOrdersTest, "Evs.Game.Party.Acceptance.Orders", EvsPartyAcceptance::Flags)
bool FEvsPartyAcceptOrdersTest::RunTest(const FString& Parameters)
{
	using namespace EvsPartyAcceptance;
	const TArray<FEvsUnitTypeDef> Types = MakeTypes();
	FString Error;
	TArray<FString> Issues;

	// ---- 06.08.01：三つの号令の区別 ----
	TestTrue(TEXT("(06.08.01) 追従・攻撃・待機の名前が、それぞれ別"), FString(EvsParty::OrderName(EEvsPartyOrder::Follow)) != EvsParty::OrderName(EEvsPartyOrder::Attack)
		&& FString(EvsParty::OrderName(EEvsPartyOrder::Attack)) != EvsParty::OrderName(EEvsPartyOrder::Hold) && FString(EvsParty::OrderName(EEvsPartyOrder::Follow)) != EvsParty::OrderName(EEvsPartyOrder::Hold));

	// ---- 06.08.02・06.08.03 の場面：全体に追従、一つの組に待機、最後にその一人へ攻撃 ----
	FEvsPartyRoster Roster = MakeRoster(10);
	EEvsPartyOrder Global = EEvsPartyOrder::Hold;
	EvsParty::SetSquad(Roster, 5, 2, Error);
	EvsParty::OrderAll(Roster, Global, EEvsPartyOrder::Follow);
	TestEqual(TEXT("(06.08.02) 全体へ号令すると、全体の号令が変わる"), Global, EEvsPartyOrder::Follow);
	TestEqual(TEXT("(06.07.02) 2 組へ待機を出すと、2 組の 1 人だけが対象"), EvsParty::OrderSquad(Roster, 2, EEvsPartyOrder::Hold), 1);
	bool bOthersFollow = true;
	for (const FEvsPartyMember& Member : Roster.Members)
	{
		if (!Member.Protagonist && Member.PersonId != 5)
		{
			bOthersFollow &= EvsParty::EffectiveOrder(Member, Global) == EEvsPartyOrder::Follow;
		}
	}
	TestTrue(TEXT("(06.07.02) 組への号令は、ほかの組の人へ波及しない（追従のまま）"), bOthersFollow);
	TestEqual(TEXT("(06.08.02) 2 組の人は待機"), EvsParty::EffectiveOrder(*EvsParty::Find(Roster, 5), Global), EEvsPartyOrder::Hold);
	TestTrue(TEXT("(06.08.02) その一人へ攻撃を出せる"), EvsParty::OrderPerson(Roster, 5, EEvsPartyOrder::Attack, Error));
	TestEqual(TEXT("(06.08.03) 後から出した 1 人への号令が、組への号令に勝つ"), EvsParty::EffectiveOrder(*EvsParty::Find(Roster, 5), Global), EEvsPartyOrder::Attack);
	TestEqual(TEXT("(06.08.02) 個別の号令の表は、その 1 人だけ"), EvsParty::PersonOrders(Roster).Num(), 1);
	TestEqual(TEXT("(06.08.03) その後に組へ出し直すと、組への号令が勝つ（古い個別の号令が復活しない）"), (EvsParty::OrderSquad(Roster, 2, EEvsPartyOrder::Hold), EvsParty::EffectiveOrder(*EvsParty::Find(Roster, 5), Global)), EEvsPartyOrder::Hold);
	{
		const FString Before = Fingerprint(Roster);
		EvsParty::OrderSquad(Roster, 2, EEvsPartyOrder::Hold);
		TestEqual(TEXT("(06.08.03) 同じ号令を出し直しても、状態は変わらない（二重にならない）"), Fingerprint(Roster), Before);
		TestEqual(TEXT("(06.08.01) 人のいない組（3 組）への号令は、対象 0 人で何も変えない"), EvsParty::OrderSquad(Roster, 3, EEvsPartyOrder::Attack), 0);
		TestEqual(TEXT("(06.08.01) 範囲の外の組（0）への号令は、対象 0 人で何も変えない"), EvsParty::OrderSquad(Roster, 0, EEvsPartyOrder::Attack), 0);
		TestEqual(TEXT("(06.08.01) 範囲の外の組（5）への号令も、何も変えない"), EvsParty::OrderSquad(Roster, EvsParty::SquadCount + 1, EEvsPartyOrder::Attack), 0);
		TestFalse(TEXT("(06.08.01) 名簿にいない人への号令は断る"), EvsParty::OrderPerson(Roster, 999, EEvsPartyOrder::Hold, Error));
		const FString NotInRoster = Error;
		TestFalse(TEXT("(06.08.01) 主人公への号令は断る"), EvsParty::OrderPerson(Roster, 1, EEvsPartyOrder::Hold, Error));
		TestTrue(TEXT("(06.08.01) 断る理由は、名簿にいない場合と主人公の場合で別（取り違えを見分けられる）"), !NotInRoster.IsEmpty() && !Error.IsEmpty() && NotInRoster != Error);
		TestEqual(TEXT("(06.08.01) 断られた号令の後も、名簿は元のまま"), Fingerprint(Roster), Before);
	}

	// ---- 06.07.01・06.07.03：組を移った人・分割と合流 ----
	TestEqual(TEXT("(06.07.01) 組を移っても、その人の個別の号令は残る（上書きするまで続く）"), (EvsParty::OrderPerson(Roster, 5, EEvsPartyOrder::Hold, Error), EvsParty::SetSquad(Roster, 5, 3, Error), EvsParty::EffectiveOrder(*EvsParty::Find(Roster, 5), Global)), EEvsPartyOrder::Hold);
	TestEqual(TEXT("(06.07.01) 移る前の組（2 組）へ号令しても、移った人へは届かない"), EvsParty::OrderSquad(Roster, 2, EEvsPartyOrder::Attack), 0);
	TestEqual(TEXT("(06.07.01) 移った先の組（3 組）への号令は届く"), (EvsParty::OrderSquad(Roster, 3, EEvsPartyOrder::Attack), EvsParty::EffectiveOrder(*EvsParty::Find(Roster, 5), Global)), EEvsPartyOrder::Attack);
	for (int32 Id = 2; Id <= 6; ++Id)
	{
		EvsParty::SetSquad(Roster, Id, 2 + Id % 3, Error);	// 4 つの組へ散らす
	}
	{
		TSet<int32> Seen;
		bool bOverlap = false;
		bool bOutsider = false;
		for (int32 Filter = 1; Filter <= EvsParty::SquadCount; ++Filter)
		{
			for (const int32 Id : EvsPartyView::Rows(Roster, EEvsPartySort::Roster, Filter))
			{
				bool bAlready = false;
				Seen.Add(Id, &bAlready);
				bOverlap |= bAlready;
				bOutsider |= EvsParty::Find(Roster, Id) == nullptr;
			}
		}
		TestTrue(TEXT("(06.07.01) 組の一覧をたどると、名簿の外の人も二重の所属もなく、主人公を除く全員に届く"), !bOverlap && !bOutsider && Seen.Num() == Roster.Members.Num() - 1);
	}
	for (const FEvsPartyMember& Member : TArray<FEvsPartyMember>(Roster.Members))
	{
		if (!Member.Protagonist)
		{
			EvsParty::SetSquad(Roster, Member.PersonId, 1, Error);	// 全員を 1 組へ合流
		}
	}
	TestEqual(TEXT("(06.07.03) 合流すると 1 組が全員（主人公を除く）、ほかの組は空で、誰も脱落・重複しない"),
		EvsPartyView::Rows(Roster, EEvsPartySort::Roster, 1).Num() * 100 + EvsPartyView::Rows(Roster, EEvsPartySort::Roster, 2).Num() + EvsPartyView::Rows(Roster, EEvsPartySort::Roster, 3).Num() + EvsPartyView::Rows(Roster, EEvsPartySort::Roster, 4).Num(), 1000);
	TestEqual(TEXT("(06.07.03) 合流のあとも、個別の号令は残る（5 番は攻撃）"), EvsParty::EffectiveOrder(*EvsParty::Find(Roster, 5), Global), EEvsPartyOrder::Attack);
	EvsParty::OrderAll(Roster, Global, EEvsPartyOrder::Follow);
	TestTrue(TEXT("(06.07.03) 全体へ号令すると、合流前の個別の号令がすべて消え、全員が全体の号令に従う"), EvsParty::PersonOrders(Roster).Num() == 0 && EvsParty::EffectiveOrder(*EvsParty::Find(Roster, 5), Global) == EEvsPartyOrder::Follow);
	EvsParty::OrderSquad(Roster, 1, EEvsPartyOrder::Hold);
	EvsParty::RemoveMember(Roster, 7, Error);
	TestEqual(TEXT("(06.07.02) 組への号令の後に一人が離れると、その後の号令は残りの 9 人にだけ届き、離れた人は号令の表にいない"),
		(EvsParty::OrderSquad(Roster, 1, EEvsPartyOrder::Attack) * 100 + (EvsParty::PersonOrders(Roster).Contains(7) ? 1 : 0)), 900);

	// ---- 06.08.03：1 人だけの個別の号令を取り消し、全体の号令へ戻す ----
	{
		FEvsPartyRoster Team = MakeRoster(4);
		EEvsPartyOrder TeamGlobal = EEvsPartyOrder::Follow;
		EvsParty::OrderSquad(Team, 1, EEvsPartyOrder::Hold);	// 全員が個別の待機
		TestTrue(TEXT("(06.08.03) 個別の号令を取り消せる"), EvsParty::ClearOrder(Team, 3, Error));
		TestEqual(TEXT("(06.08.03) 取り消した人は全体の号令（追従）に従う"), EvsParty::EffectiveOrder(*EvsParty::Find(Team, 3), TeamGlobal), EEvsPartyOrder::Follow);
		TestEqual(TEXT("(06.08.03) ほかの人の個別の待機は残る"), EvsParty::EffectiveOrder(*EvsParty::Find(Team, 4), TeamGlobal), EEvsPartyOrder::Hold);
		TestFalse(TEXT("(06.08.03) 取り消した人は、個別の号令の表にいない"), EvsParty::PersonOrders(Team).Contains(3));
		const FString Before = Fingerprint(Team);
		TestFalse(TEXT("(06.08.03) 個別の号令が無い人への取り消しは断る"), EvsParty::ClearOrder(Team, 3, Error));
		const FString NoOrder = Error;
		TestFalse(TEXT("(06.08.03) 主人公への取り消しは断る"), EvsParty::ClearOrder(Team, 1, Error));
		const FString Hero = Error;
		TestFalse(TEXT("(06.08.03) 名簿にいない人への取り消しは断る"), EvsParty::ClearOrder(Team, 99, Error));
		TestTrue(TEXT("(06.08.03) 断る理由は、個別の号令なし・主人公・名簿にいないで、それぞれ別の文"), !NoOrder.IsEmpty() && !Hero.IsEmpty() && !Error.IsEmpty() && NoOrder != Hero && Hero != Error && NoOrder != Error);
		TestEqual(TEXT("(06.08.03) 断られた取り消しのあとも、名簿は元のまま"), Fingerprint(Team), Before);
		TestTrue(TEXT("(06.08.03) 取り消したあとに、同じ人へ改めて号令を出せる"), EvsParty::OrderPerson(Team, 3, EEvsPartyOrder::Attack, Error) && EvsParty::EffectiveOrder(*EvsParty::Find(Team, 3), TeamGlobal) == EEvsPartyOrder::Attack);
	}

	// ---- 06.06.02・14.04.03：役割の変更。断られた変更は理由が別々で、名簿は元のまま ----
	{
		FEvsPartyRoster Team = MakeRoster(4);
		const FString Before = Fingerprint(Team);
		TestFalse(TEXT("(06.06.02) 敵・役割でない種類は役割に選べない"), EvsParty::SetRole(Team, 3, TEXT("no_such_role"), Types, Error));
		const FString BadRole = Error;
		TestFalse(TEXT("(06.06.02) 主人公の役割は変えない"), EvsParty::SetRole(Team, 1, TEXT("ally_guard"), Types, Error));
		const FString HeroRole = Error;
		TestFalse(TEXT("(06.06.02) 名簿にいない人の役割は変えない"), EvsParty::SetRole(Team, 99, TEXT("ally_guard"), Types, Error));
		const FString NoPerson = Error;
		TestFalse(TEXT("(06.07.01) 名簿にいない人の組は変えない"), EvsParty::SetSquad(Team, 99, 2, Error));
		const FString NoPersonSquad = Error;
		TestFalse(TEXT("(06.07.01) 組の番号が範囲の外なら断る"), EvsParty::SetSquad(Team, 3, 9, Error));
		const FString BadSquad = Error;
		TSet<FString> Reasons;
		Reasons.Add(BadRole);
		Reasons.Add(HeroRole);
		Reasons.Add(BadSquad);
		TestTrue(TEXT("(14.04.03) 役割が選べない・主人公・組の範囲外の理由は、それぞれ別の文"), Reasons.Num() == 3 && !BadRole.IsEmpty() && !HeroRole.IsEmpty() && !BadSquad.IsEmpty());
		TestTrue(TEXT("(14.04.03) 名簿にいない人の理由は、役割でも組でも同じ「名簿にいない」で、ほかの理由と別"), NoPerson == NoPersonSquad && !Reasons.Contains(NoPerson));
		TestEqual(TEXT("(14.04.03) 断られた変更のあとも、名簿は元のまま（未承認の変更が混ざらない）"), Fingerprint(Team), Before);
		TestTrue(TEXT("(06.06.02) 役割を変えると、表示の役割と行動プログラムの名前が同じ型を指す"),
			EvsParty::SetRole(Team, 3, TEXT("ally_guard"), Types, Error) && EvsParty::Find(Team, 3)->Role == TEXT("盾役") && EvsParty::BehaviorNameFor(*EvsParty::Find(Team, 3), Types[1]) == TEXT("companion_guard")
			&& EvsParty::RoleOf(*EvsParty::Find(Team, 3), Types) == FName(TEXT("ally_guard")));
		TestEqual(TEXT("(14.04.03) 変えたのは 1 人だけ（ほかの人の中身は同じ）"), Fingerprint(Team, 3), Fingerprint(MakeRoster(4), 3));
	}

	// ---- 14.04.01：同じ名前の人が大勢いても、人物 ID で選び、並べ替え・絞り込みの後も選んだ人と人数が正しい ----
	{
		FEvsPartyRoster Same = MakeRoster(0);
		TArray<int32> Ids;
		for (int32 Id = 1000; Id < 1100; ++Id)
		{
			EvsParty::AddMember(Same, MakePerson(Id, TEXT("傭兵"), false), Error);
			Ids.Add(Id);
		}
		TestEqual(TEXT("(14.04.01) 同じ名前の 100 人を、名前で並べても、名簿の順（人物 ID の順）のまま全員が出る（安定）"), EvsPartyView::Rows(Same, EEvsPartySort::Name, 0).Num() == 101 ? EvsPartyView::Rows(Same, EEvsPartySort::Name, 0).FilterByPredicate([](int32 Id) { return Id >= 1000; }) : TArray<int32>(), Ids);
		const TArray<int32> ByName = EvsPartyView::Rows(Same, EEvsPartySort::Name, 0);
		TestEqual(TEXT("(14.04.01) 並べ替えのあとも、選んだ人（人物 1050）のまま"), EvsPartyView::KeepSelection(ByName, 1050), 1050);
		EvsParty::SetSquad(Same, 1050, 2, Error);
		const FString Others = Fingerprint(Same, 1050);
		TestEqual(TEXT("(14.04.01) 選んだ 1 人の組を変えると、2 組の一覧は 1 人（選んだ人）だけ"), EvsPartyView::Rows(Same, EEvsPartySort::Name, 2), TArray<int32>({ 1050 }));
		TestEqual(TEXT("(14.04.01) 1 組の一覧は、主人公を除く 99 人（選んだ人は抜ける）"), EvsPartyView::Rows(Same, EEvsPartySort::Name, 1).Num(), 99);
		TestEqual(TEXT("(14.04.01) 2 組へ移った人が一覧から外れたら、選びは一覧の先頭へ移る"), EvsPartyView::KeepSelection(EvsPartyView::Rows(Same, EEvsPartySort::Name, 1), 1050), 1000);
		TestEqual(TEXT("(14.04.01) 変えたのは選んだ 1 人だけ（ほかの 100 人の中身は同じ）"), Fingerprint(Same, 1050), Others);
	}
	return true;
}

// ---------------- 06.04：隊列の並びの式（狭い通路での並び方は変えない。DEC-203）----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPartyAcceptFormationTest, "Evs.Game.Party.Acceptance.Formation", EvsPartyAcceptance::Flags)
bool FEvsPartyAcceptFormationTest::RunTest(const FString& Parameters)
{
	// どの向きでも、並びの位置は人どうしが重ならず、主人公より前へ出ない。曲がり角で向きが変わっても同じ（旋回した直後の列）。
	constexpr int32 SlotCount = 300;
	constexpr double MinGapCm = 100.0;	// 人の半径 40cm の 2 人分（80cm）より広い
	bool bAllDistinct = true;
	bool bAllBehind = true;
	double Closest = TNumericLimits<double>::Max();
	const FVector2D Directions[] = { FVector2D(1.0, 0.0), FVector2D(1.0, 1.0), FVector2D(0.0, 1.0), FVector2D(-1.0, 1.0), FVector2D(-1.0, 0.0), FVector2D(-1.0, -1.0), FVector2D(0.0, -1.0), FVector2D(1.0, -1.0) };
	for (const FVector2D& Raw : Directions)
	{
		const FVector2D Forward = Raw.GetSafeNormal();
		TArray<FVector2D> Offsets;
		for (int32 Slot = 0; Slot < SlotCount; ++Slot)
		{
			const FVector2D Offset = EvsFormation::SlotOffset(Slot, Forward);
			Offsets.Add(Offset);
			bAllBehind &= FVector2D::DotProduct(Offset, Forward) < 0.0;
		}
		for (int32 A = 0; A < SlotCount; ++A)
		{
			for (int32 B = A + 1; B < SlotCount; ++B)
			{
				const double Gap = FVector2D::Distance(Offsets[A], Offsets[B]);
				Closest = FMath::Min(Closest, Gap);
				bAllDistinct &= Gap >= MinGapCm;
			}
		}
	}
	TestTrue(FString::Printf(TEXT("(06.04.01・06.04.02) 8 方向のどの向きでも、300 の並び位置は互いに 100cm 以上離れる（最も近い組 %.0fcm）"), Closest), bAllDistinct);
	TestTrue(TEXT("(06.04.01) どの向きでも、300 の並び位置はすべて主人公より後ろ"), bAllBehind);
	// 向きを変えても並びの形は同じ（回すだけ）：0 番と 1 番の間の距離は向きによらない。
	const double Gap0 = FVector2D::Distance(EvsFormation::SlotOffset(0, FVector2D(1.0, 0.0)), EvsFormation::SlotOffset(1, FVector2D(1.0, 0.0)));
	const double Gap1 = FVector2D::Distance(EvsFormation::SlotOffset(0, FVector2D(0.0, -1.0)), EvsFormation::SlotOffset(1, FVector2D(0.0, -1.0)));
	TestTrue(TEXT("(06.04.02) 向きが変わっても、左右の間隔は同じ"), FMath::IsNearlyEqual(Gap0, Gap1, 0.5));
	return true;
}

// ---------------- 06.06：役割（行動の型）の割り当てと、実際に動く行動プログラム（ワールドあり）----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPartyAcceptRolesLoopTest, "Evs.Game.Party.Acceptance.RolesLoop", EvsPartyAcceptance::Flags)
bool FEvsPartyAcceptRolesLoopTest::RunTest(const FString& Parameters)
{
	using namespace EvsPartyAcceptance;
	FPartyRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	const TArray<FEvsUnitTypeDef>& Types = Rig.Master->Get().UnitTypes;
	const TArray<const FEvsUnitTypeDef*> Roles = EvsParty::RoleTypes(Types);
	FString Message;

	// ---- 06.06.01.01：役割の一覧から各人の貢献を説明でき、役割が何もできない設定になっていない ----
	TestTrue(TEXT("(06.06.01) 選べる役割が 4 つ以上ある（前衛・盾役・斥候・支援役・魔導師）"), Roles.Num() >= 4);
	for (const FEvsUnitTypeDef* Role : Roles)
	{
		const FEvsBehaviorProgram* Program = Rig.Master->Get().Behaviors.FindByPredicate([Role](const FEvsBehaviorProgram& P) { return P.Name == Role->Behavior; });
		const FString Label = FString::Printf(TEXT("(06.06.01) 役割「%s」"), *Role->Name);
		if (TestNotNull(Label + TEXT(" の行動プログラムがある"), Program))
		{
			const bool bContributes = Program->Blocks.ContainsByPredicate([](const FEvsBehaviorBlock& Block)
			{
				return Block.Kind == EEvsBlockKind::Action && Block.Action != EEvsAction::None && Block.Action != EEvsAction::HoldPosition && Block.Action != EEvsAction::FollowLeader;
			});
			TestTrue(Label + TEXT(" は、待機・追従のほかに戦う・支える行動を持つ（何もできない設定ではない）"), bContributes);
		}
		TestTrue(Label + TEXT(" の行動プログラムは、動く世界へ登録されている"), Rig.Units->FindBehaviorProgram(Role->Behavior) != INDEX_NONE);
	}
	bool bAllHaveRole = true;
	for (const FEvsPartyMember& Member : Rig.Party->GetRoster().Members)
	{
		if (!Member.Protagonist)
		{
			bAllHaveRole &= EvsParty::RoleOf(Member, Types) != NAME_None;
		}
	}
	TestTrue(TEXT("(06.06.02) 最初の仲間は全員、役割の型に当てはまる（役割が決まらない人がいない）"), bAllHaveRole);

	// ---- 06.06.02.01・06.06.03.01：支援を担う二人（カロン 4・イザム 6）のうち一人を別の役割へ移し、残りの担当を調べる ----
	const int32 KaronId = 4;
	const int32 IzamuId = 6;
	auto Fighter = FName(TEXT("ally_fighter"));
	auto Healer = FName(TEXT("ally_healer"));
	auto RoleNow = [&Rig, &Types](int32 PersonId) { const FEvsPartyMember* M = EvsParty::Find(Rig.Party->GetRoster(), PersonId); return M ? EvsParty::RoleOf(*M, Types) : FName(NAME_None); };
	// 役割を次へ回して、目的の役割になるまで繰り返す（画面の R キーと同じ処理）。
	auto CycleUntil = [&](int32 PersonId, FName Target) -> bool
	{
		for (int32 Step = 0; Step <= Roles.Num(); ++Step)
		{
			if (RoleNow(PersonId) == Target)
			{
				return true;
			}
			Rig.Party->SelectPerson(PersonId);
			if (!Rig.GameMode->CycleSelectedRole(Message))
			{
				return false;
			}
		}
		return RoleNow(PersonId) == Target;
	};
	// 画面に出す役割（名簿の Role・役割の種類）と、動いている人物の行動プログラムが、同じ型を指しているか。
	auto ShowsSameAsRuns = [&](int32 PersonId, FString& OutWhy) -> bool
	{
		const FEvsPartyMember* Member = EvsParty::Find(Rig.Party->GetRoster(), PersonId);
		const FName RoleId = Member ? EvsParty::RoleOf(*Member, Types) : FName(NAME_None);
		const FEvsUnitTypeDef* RoleType = RoleId.IsNone() ? nullptr : Rig.Master->Get().FindUnitType(RoleId);
		const FEvsUnitTypeDef* Own = Member ? Rig.Master->Get().FindUnitType(Member->UnitType) : nullptr;
		const int32 UnitId = Rig.GameMode->FindCompanionUnitId(PersonId);
		if (!Member || !RoleType || !Own || UnitId == 0)
		{
			OutWhy = TEXT("人・役割・種類・動いている人物のどれかが無い");
			return false;
		}
		const int32 Running = Rig.Units->GetUnitProgram(UnitId);
		const int32 Expected = Rig.Units->FindBehaviorProgram(RoleType->Behavior);
		if (Running == INDEX_NONE || Running != Expected)
		{
			OutWhy = FString::Printf(TEXT("動いているプログラム %d が、役割「%s」のプログラム %d と違う"), Running, *RoleType->Name, Expected);
			return false;
		}
		if (EvsParty::BehaviorNameFor(*Member, *Own) != RoleType->Behavior)
		{
			OutWhy = TEXT("名簿のプログラムの名前が、役割のものと違う");
			return false;
		}
		return true;
	};
	TestTrue(TEXT("(06.06.02) 初めはカロンもイザムも支援役"), RoleNow(KaronId) == Healer && RoleNow(IzamuId) == Healer);
	FString Why;
	TestTrue(TEXT("(06.06.02) 初めの画面の役割と動いているプログラムが同じ型（カロン）"), ShowsSameAsRuns(KaronId, Why));
	const FString OthersBefore = Fingerprint(Rig.Party->GetRoster(), IzamuId);
	TestTrue(TEXT("(06.06.02) イザムを前衛へ移せる"), CycleUntil(IzamuId, Fighter));
	TestTrue(FString::Printf(TEXT("(06.06.02) 移した直後、イザムの画面の役割と動いているプログラムが同じ型（%s）"), *Why), ShowsSameAsRuns(IzamuId, Why));
	TestEqual(TEXT("(06.06.02) イザムの表示の役割は前衛"), EvsParty::Find(Rig.Party->GetRoster(), IzamuId)->Role, FString(TEXT("前衛")));
	TestTrue(TEXT("(06.06.03) 残りの担当カロンは支援役のまま、動いているプログラムも変わらない"), RoleNow(KaronId) == Healer && ShowsSameAsRuns(KaronId, Why));
	TestEqual(TEXT("(06.06.03) 役割を変えたのはイザム 1 人だけ（ほかの人の組・号令・役割は同じ）"), Fingerprint(Rig.Party->GetRoster(), IzamuId), OthersBefore);
	// 支援役が一人もいない編成：カロンも魔導師へ。強制の入れ替えや行動の停止が起きない。
	TestTrue(TEXT("(06.06.03) カロンも別の役割（魔導師）へ移せる"), CycleUntil(KaronId, FName(TEXT("ally_mage"))));
	int32 Healers = 0;
	for (const FEvsPartyMember& Member : Rig.Party->GetRoster().Members)
	{
		Healers += (!Member.Protagonist && EvsParty::RoleOf(Member, Types) == Healer) ? 1 : 0;
	}
	TestEqual(TEXT("(06.06.03) 支援役が一人もいない編成になった（名簿の中に支援役は 0 人）"), Healers, 0);
	Rig.GatherCompanions();
	Rig.Tick(2.f);
	bool bAllRunning = true;
	for (const FEvsPartyMember& Member : Rig.Party->GetRoster().Members)
	{
		if (Member.Protagonist || Member.State != EEvsMemberState::Active)
		{
			continue;
		}
		EEvsAction Action = EEvsAction::None;
		int32 BlockId = -1;
		const int32 UnitId = Rig.GameMode->FindCompanionUnitId(Member.PersonId);
		bAllRunning &= UnitId != 0 && Rig.Units->GetUnitProgram(UnitId) != INDEX_NONE && Rig.Units->GetUnitAction(UnitId, Action, BlockId);
	}
	TestTrue(TEXT("(06.06.03) 支援役がいなくても、全員が行動プログラムを持ち、行動を選び続ける（強制の入れ替え・行動停止なし）"), bAllRunning);
	TestEqual(TEXT("(06.06.03) 役割が足りなくても、他の人の役割は強制で入れ替わらない（イザムは前衛のまま）"), RoleNow(IzamuId), Fighter);
	// 画面の役割の回し方：全部の役割を一巡して、それぞれで画面と動きが一致し、元へ戻る。
	bool bEveryRoleMatches = true;
	for (int32 Step = 0; Step < Roles.Num(); ++Step)
	{
		Rig.Party->SelectPerson(IzamuId);
		bEveryRoleMatches &= Rig.GameMode->CycleSelectedRole(Message) && ShowsSameAsRuns(IzamuId, Why);
	}
	TestTrue(FString::Printf(TEXT("(06.06.02) 役割を一巡するあいだ、どの役割でも画面の表示と動いているプログラムが同じ型（%s）"), *Why), bEveryRoleMatches);
	TestEqual(TEXT("(06.06.02) 一巡すると、元の役割（前衛）へ戻る"), RoleNow(IzamuId), Fighter);
	TestTrue(TEXT("(06.06.02) 自分の種類の型へ戻ると、上書きは消える（名簿に残る上書きが無い）"), CycleUntil(IzamuId, Healer) && EvsParty::Find(Rig.Party->GetRoster(), IzamuId)->BehaviorOverride.IsEmpty());
	Rig.Close(*this);
	return true;
}

// ---------------- 06.05・06.07・06.08：号令が動きに現れる（ワールドあり）----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPartyAcceptOrdersLoopTest, "Evs.Game.Party.Acceptance.OrdersLoop", EvsPartyAcceptance::Flags)
bool FEvsPartyAcceptOrdersLoopTest::RunTest(const FString& Parameters)
{
	using namespace EvsPartyAcceptance;
	FPartyRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	FString Message;
	TArray<int32> Ids;
	for (const FEvsPartyMember& Member : Rig.Party->GetRoster().Members)
	{
		if (!Member.Protagonist && Rig.GameMode->FindCompanionUnitId(Member.PersonId) != 0)
		{
			Ids.Add(Member.PersonId);
		}
	}
	if (!TestTrue(TEXT("最初の仲間 10 人がワールドにいる"), Ids.Num() == 10))
	{
		Rig.Close(*this);
		return false;
	}
	auto MaxDistanceTo = [&Rig](const TArray<int32>& Subset)
	{
		double Max = 0.0;
		for (const int32 Id : Subset)
		{
			Max = FMath::Max(Max, Rig.DistanceToLeader(Id));
		}
		return Max;
	};
	auto Positions = [&Rig](const TArray<int32>& Subset)
	{
		TMap<int32, FVector> Out;
		for (const int32 Id : Subset)
		{
			FVector At = FVector::ZeroVector;
			Rig.Locate(Id, At);
			Out.Add(Id, At);
		}
		return Out;
	};
	auto MaxMoved = [&Rig](const TMap<int32, FVector>& Before, const TArray<int32>& Subset)
	{
		double Max = 0.0;
		for (const int32 Id : Subset)
		{
			FVector At = FVector::ZeroVector;
			Rig.Locate(Id, At);
			Max = FMath::Max(Max, FVector::Dist2D(At, Before[Id]));
		}
		return Max;
	};
	const TArray<int32> OthersThanJino = Ids.FilterByPredicate([](int32 Id) { return Id != 3; });

	// 全体の号令が追従（初めの状態）：主人公が動くと、全員が付いていく（06.05.01）。
	Rig.GatherCompanions();
	Rig.Tick(1.f);
	Rig.Leader += FVector(3000.0, 0.0, 0.0);
	Rig.Tick(12.f);
	TestTrue(FString::Printf(TEXT("(06.05.01) 追従のとき、主人公が 30m 進んでも、全員が主人公の 16m 以内へ付いてくる（最も遠い人 %.0fcm）"), MaxDistanceTo(Ids)), MaxDistanceTo(Ids) < 1600.0);

	// 全体へ待機：主人公がさらに離れても、全員がその場にとどまる（06.08.01）。
	TestTrue(TEXT("(06.08.01) 全体へ待機を出せる"), Rig.GameMode->IssueOrderAll(EEvsPartyOrder::Hold, Message));
	const TMap<int32, FVector> HeldAt = Positions(Ids);
	Rig.Leader += FVector(3000.0, 0.0, 0.0);
	Rig.Tick(8.f);
	TestTrue(FString::Printf(TEXT("(06.08.01) 待機のあいだ、全員がその場にとどまる（最も動いた人 %.0fcm）"), MaxMoved(HeldAt, Ids)), MaxMoved(HeldAt, Ids) < 400.0);

	// 1 人（ジノー 3）へ追従：その人だけが付いてくる（06.08.02）。
	Rig.Party->SelectPerson(3);
	if (Rig.Party->IsOrderToSquad())
	{
		Rig.Party->ToggleOrderTarget();
	}
	TestTrue(FString::Printf(TEXT("(06.08.02) 選んだ 1 人へ追従を出せる（%s）"), *Message), Rig.GameMode->IssueOrderFromPartyScreen(EEvsPartyOrder::Follow, Message));
	TestTrue(TEXT("(06.08.02) 人物の側の号令の表は、その 1 人だけが追従・ほかは待機"), Rig.Units->GetOrderFor(3) == EEvsPartyOrder::Follow && Rig.Units->GetOrderFor(4) == EEvsPartyOrder::Hold && Rig.Units->GetPersonOrders().Num() == 1);
	const TMap<int32, FVector> HeldBefore = Positions(OthersThanJino);
	Rig.Tick(14.f);
	TestTrue(FString::Printf(TEXT("(06.08.02) 追従を出された 1 人は、主人公の 16m 以内へ来る（%.0fcm）"), Rig.DistanceToLeader(3)), Rig.DistanceToLeader(3) >= 0.0 && Rig.DistanceToLeader(3) < 1600.0);
	TestTrue(FString::Printf(TEXT("(06.08.02) ほかの 9 人は、待機のまま動かない（最も動いた人 %.0fcm）"), MaxMoved(HeldBefore, OthersThanJino)), MaxMoved(HeldBefore, OthersThanJino) < 400.0);

	// 組への号令（06.07.02）：ルー 5 とイザム 6 を 2 組へ移し、2 組へ追従を出すと、その二人だけに届く。
	{
		FEvsPartyRoster Roster = Rig.Party->GetRoster();
		FString Error;
		EvsParty::SetSquad(Roster, 5, 2, Error);
		EvsParty::SetSquad(Roster, 6, 2, Error);
		Rig.Party->SetRoster(Roster);
	}
	Rig.Party->SelectPerson(5);
	Rig.Party->ToggleOrderTarget();
	TestTrue(TEXT("(06.07.02) 号令の相手が「選んだ人の組」になる"), Rig.Party->IsOrderToSquad());
	TestTrue(FString::Printf(TEXT("(06.07.02) 2 組へ追従を出せる（%s）"), *Message), Rig.GameMode->IssueOrderFromPartyScreen(EEvsPartyOrder::Follow, Message));
	TestTrue(TEXT("(06.07.02) 結果の文に、対象が 2 人と出る"), Message.Contains(TEXT("2 人")) && Message.Contains(TEXT("2 組")));
	TestTrue(TEXT("(06.07.02) 号令が届いたのは 2 組の二人（ルー・イザム）と 1 人で出したジノーだけ。1 組の待機の人には届かない"),
		Rig.Units->GetOrderFor(5) == EEvsPartyOrder::Follow && Rig.Units->GetOrderFor(6) == EEvsPartyOrder::Follow && Rig.Units->GetOrderFor(3) == EEvsPartyOrder::Follow
		&& Rig.Units->GetOrderFor(4) == EEvsPartyOrder::Hold && Rig.Units->GetOrderFor(7) == EEvsPartyOrder::Hold && Rig.Units->GetOrderFor(11) == EEvsPartyOrder::Hold);
	Rig.Party->ToggleOrderTarget();

	// 全体へ追従に戻す：個別の待機・追従がすべて消え、全員が付いてくる。解除した待機が復活しない（06.05.03・06.08.03）。
	TestTrue(TEXT("(06.08.03) 全体へ追従を出せる"), Rig.GameMode->IssueOrderAll(EEvsPartyOrder::Follow, Message));
	TestTrue(TEXT("(06.08.03) 個別の号令がすべて消え、全体の号令が追従"), Rig.Units->GetPersonOrders().Num() == 0 && Rig.Units->GetPartyOrder() == EEvsPartyOrder::Follow);
	bool bAllFollow = true;
	for (const int32 Id : Ids)
	{
		bAllFollow &= Rig.Units->GetOrderFor(Id) == EEvsPartyOrder::Follow && !EvsParty::Find(Rig.Party->GetRoster(), Id)->bHasOrder;
	}
	TestTrue(TEXT("(06.08.03) 人物の側も名簿の側も、全員が全体の号令（追従）に従う"), bAllFollow);
	Rig.Tick(16.f);
	TestTrue(FString::Printf(TEXT("(06.05.03) 待機を解いて 16 秒後、置いていかれた全員が主人公の 16m 以内まで追いつく（最も遠い人 %.0fcm）"), MaxDistanceTo(Ids)), MaxDistanceTo(Ids) < 1600.0);
	Rig.Close(*this);
	return true;
}

// ---------------- 06.03・06.10：戦闘不能・生き返り・雇って離れる（ワールドあり）----------------

// 仲間は、章の手順が済むたびに加わる（DEC-355(1)）。記録を読むと、済んだ手順の分が足りなければ足す。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPartyChapterJoinTest, "Evs.Game.Party.Acceptance.ChapterJoin", EvsPartyAcceptance::Flags)
bool FEvsPartyChapterJoinTest::RunTest(const FString& Parameters)
{
	using namespace EvsPartyAcceptance;
	FPartyRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	const int32 Jino = 3, Wanyui = 2, Luna = 10, Zena = 11;
	UEvsProgressSubsystem* Progress = Rig.World->GetGameInstance()->GetSubsystem<UEvsProgressSubsystem>();
	Rig.Party->ResetToInitial();
	Rig.GameMode->RebuildUnitsFromState();
	auto Has = [&Rig](int32 Id) { return EvsParty::Find(Rig.Party->GetRoster(), Id) != nullptr; };
	TestTrue(TEXT("始めは、物語の仲間がまだいない"), !Has(Jino) && !Has(Wanyui) && !Has(Luna) && !Has(Zena));
	Progress->ChapterId = EvsChapter::FirstChapter;
	Progress->ChapterStep = 0;
	Progress->SetFlags({ TEXT("story.ch01_fish") });
	TestTrue(TEXT("第 1 章の手順 1 が済む"), Rig.GameMode->UpdateChapter(Rig.Leader));
	TestTrue(TEXT("ジノーが名簿に入り、世界に出る。ほかの人はまだ"), Has(Jino) && Rig.GameMode->FindCompanionUnitId(Jino) != 0 && !Has(Wanyui));
	const int32 Count = Rig.Party->GetRoster().Members.Num();
	TestEqual(TEXT("同じ人をもう一度加えても増えない"), Rig.GameMode->AddPeopleToRoster({ Jino }), 0);

	const FString SlotPath = UEvsSaveSubsystem::GetSlotPath(UEvsSaveSubsystem::SlotName(0));
	FString Message;
	auto Reload = [&]() { return Rig.GameMode->SaveToSlotIndex(0, Message) && Rig.GameMode->LoadFromSlotIndex(0, Message); };
	TestTrue(TEXT("記録して読んでも、人数は同じ"), Reload() && Rig.Party->GetRoster().Members.Num() == Count && Rig.GameMode->FindCompanionUnitId(Jino) != 0);

	// 名簿が足りない記録（第 2 章の手順 1 まで進んでいる）。
	Rig.Party->ResetToInitial();
	Progress->ChapterId = TEXT("ch02");
	Progress->ChapterStep = 1;
	TestTrue(TEXT("足りない人が足される"), Reload() && Has(Jino) && Has(Wanyui) && !Has(4));

	// 先の人まで名簿にいる古い記録は、減らさない。
	Rig.GameMode->AddPeopleToRoster({ 2, 3, 4, 5, 6, 7, 8, 9 });
	Progress->ChapterId = EvsChapter::FirstChapter;
	Progress->ChapterStep = 0;
	const int32 Everyone = Rig.Party->GetRoster().Members.Num();
	TestTrue(TEXT("始めから全員いる古い記録は、そのまま続く"), Reload() && Rig.Party->GetRoster().Members.Num() == Everyone);
	IFileManager::Get().Delete(*SlotPath, false, true, true);
	Rig.Close(*this);
	return true;
}

// 物語の一時離脱（DEC-344(15)）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPartyAwayTest, "Evs.Game.Party.Acceptance.Away", EvsPartyAcceptance::Flags)
bool FEvsPartyAwayTest::RunTest(const FString& Parameters)
{
	using namespace EvsPartyAcceptance;
	FPartyRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	const int32 Karon = 4;
	Rig.GameMode->AddPeopleToRoster({ Karon });
	auto State = [&Rig]() { const FEvsPartyMember* M = EvsParty::Find(Rig.Party->GetRoster(), 4); return M ? M->State : EEvsMemberState::Down; };
	const FEvsPartyMember* Hero = EvsParty::FindProtagonist(Rig.Party->GetRoster());
	TestFalse(TEXT("主人公は離脱できない"), Hero && Rig.GameMode->SetMemberAway(Hero->PersonId));
	TestFalse(TEXT("名簿にいない人は離脱できない"), Rig.GameMode->SetMemberAway(999));
	TestFalse(TEXT("同行中の人は、戻せない"), Rig.GameMode->ReturnMember(Karon));
	TestTrue(TEXT("カロンが離脱する"), Rig.GameMode->SetMemberAway(Karon) && State() == EEvsMemberState::Away && Rig.GameMode->FindCompanionUnitId(Karon) == 0);
	TestFalse(TEXT("二重には離脱しない"), Rig.GameMode->SetMemberAway(Karon));
	TestEqual(TEXT("加わる手順が後から来ても、二重に足さない"), Rig.GameMode->AddPeopleToRoster({ Karon }), 0);

	Rig.Inventory->AddItem(TEXT("eq_tanken"), 1);
	const int32 Swords = Rig.Inventory->GetCount(TEXT("eq_tanken"));
	FString Message;
	Rig.Party->SelectPerson(Karon);
	TestTrue(TEXT("表からの付け替えは断られる"), !Rig.GameMode->EquipPersons({ Karon }, EEvsEquipSlot::Weapon, TEXT("eq_tanken"), Message) && Message.Contains(TEXT("離脱中")));
	TestTrue(TEXT("1 つずつの付け替えも断られる"), !Rig.GameMode->CycleEquipForSelected(Message) && Message.Contains(TEXT("離脱中")));
	TestTrue(TEXT("まとめて付けるのも断られる"), !Rig.GameMode->EquipBest(Karon, Message) && Message.Contains(TEXT("離脱中")));
	TestEqual(TEXT("持ち物は減らない"), Rig.Inventory->GetCount(TEXT("eq_tanken")), Swords);
	TestTrue(TEXT("管理画面の説明に「離脱中」と出る"), EvsMenuGrid::PersonDetail(Rig.World->GetGameInstance()).Contains(TEXT("離脱中")));

	const FString SlotPath = UEvsSaveSubsystem::GetSlotPath(UEvsSaveSubsystem::SlotName(0));
	TestTrue(TEXT("記録して読んでも離脱中のままで、世界に出ない"), Rig.GameMode->SaveToSlotIndex(0, Message) && Rig.GameMode->LoadFromSlotIndex(0, Message)
		&& State() == EEvsMemberState::Away && Rig.GameMode->FindCompanionUnitId(Karon) == 0);
	TestTrue(TEXT("戻すと同行中になり、世界に出る"), Rig.GameMode->ReturnMember(Karon) && State() == EEvsMemberState::Active && Rig.GameMode->FindCompanionUnitId(Karon) != 0);
	IFileManager::Get().Delete(*SlotPath, false, true, true);
	Rig.Close(*this);
	return true;
}

// 傭兵に暇を出す（DEC-347(16)・371(3)・376(2)）：装備は持ち物へ戻り、戻せないときは何も変わらない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMercenaryDismissTest, "Evs.Game.Mercenary.Dismiss", EvsPartyAcceptance::Flags)
bool FEvsMercenaryDismissTest::RunTest(const FString& Parameters)
{
	auto Merc = [](int32 Id)
	{
		FEvsPartyMember M;
		M.PersonId = Id;
		M.Name = TEXT("傭兵");
		M.bMercenary = true;
		M.Weapon = TEXT("w");
		M.Shield = TEXT("s");
		return M;
	};
	FEvsPartyRoster Roster;
	Roster.Members = { Merc(101), Merc(102), Merc(103) };
	Roster.Members[2].bMercenary = false;
	FEvsInventoryState Bag;
	Bag.Gold = 70;
	Bag.Items.Add(TEXT("s"), EvsInventory::MaxStack - 1);
	FString Error;
	TestTrue(TEXT("1 人目は別れられ、装備が戻る"), EvsServices::Dismiss(Roster, Bag, {}, 101, Error) && !EvsParty::Find(Roster, 101) && Bag.Items.FindRef(TEXT("w")) == 1 && Bag.Items.FindRef(TEXT("s")) == EvsInventory::MaxStack);
	TestEqual(TEXT("お金は返らない"), Bag.Gold, 70);
	TestTrue(TEXT("盾が持てないので、2 人目は断られる。剣も戻らない"), !EvsServices::Dismiss(Roster, Bag, {}, 102, Error) && EvsParty::Find(Roster, 102) && Bag.Items.FindRef(TEXT("w")) == 1 && Error.Contains(TEXT("いっぱい")));
	TestTrue(TEXT("傭兵でない人とは別れられない"), !EvsServices::Dismiss(Roster, Bag, {}, 103, Error) && Error.Contains(TEXT("傭兵ではない")));
	TestFalse(TEXT("いない人とは別れられない"), EvsServices::Dismiss(Roster, Bag, {}, 999, Error));
	return true;
}

// 仲間の表から別れる。占い師の払いと話も、同じ場で確かめる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMercenaryDismissWorldTest, "Evs.Game.Mercenary.DismissWorld", EvsPartyAcceptance::Flags)
bool FEvsMercenaryDismissWorldTest::RunTest(const FString& Parameters)
{
	using namespace EvsPartyAcceptance;
	FPartyRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	UGameInstance* GameInstance = Rig.World->GetGameInstance();
	const FEvsPersonDef* Found = Rig.Master->Get().People.FindByPredicate([&Rig](const FEvsPersonDef& P)
	{
		return !P.Protagonist && !P.InitiallyJoined && P.PersonId > 11 && !EvsParty::Find(Rig.Party->GetRoster(), P.PersonId);
	});
	if (!TestNotNull(TEXT("雇える傭兵がいる"), Found))
	{
		Rig.Close(*this);
		return false;
	}
	// people.json の傭兵は武器を持たない。武器が戻ることを見るため、写しに剣を持たせて雇う。
	FEvsPersonDef Armed = *Found;
	Armed.Weapon = TEXT("old_sword");
	const FEvsPersonDef* Person = &Armed;
	const int32 Id = Person->PersonId;
	FString Message;
	auto HireAgain = [&]()
	{
		FEvsPartyRoster Roster = Rig.Party->GetRoster();
		FEvsInventoryState Bag = Rig.Inventory->GetState();
		Bag.Gold = 5000;
		const bool bHired = EvsServices::Hire(Roster, Bag, *Person, Rig.Master->Get().Growth, 1, Message);
		Rig.Party->SetRoster(Roster);
		Rig.Inventory->SetState(Bag);
		Rig.GameMode->SpawnMissingCompanions();
		return bHired && Rig.GameMode->FindCompanionUnitId(Id) != 0;
	};
	TestTrue(TEXT("傭兵を雇う"), HireAgain());
	auto Choices = [&](int32 PersonId)
	{
		EvsMenuGrid::FModel Model;
		EvsMenuGrid::Build(GameInstance, EvsMenuGrid::Party, Model);
		return EvsMenuGrid::CellChoices(GameInstance, Model, PersonId, Model.Columns.IndexOfByPredicate([](const EvsGrid::FColumn& C) { return C.Id == TEXT("merc"); }));
	};
	TestEqual(TEXT("物語の仲間には「わかれる」が出ない"), Choices(10).Num(), 0);
	const int32 Before = Rig.Inventory->GetCount(Person->Weapon);
	TArray<EvsMenuGrid::FChoice> Menu = Choices(Id);
	if (TestTrue(TEXT("傭兵のマスに「わかれる・やめる」が出る"), Menu.Num() == 2 && Menu[0].Label.Contains(TEXT("わかれる"))))
	{
		Menu[1].Run();
		TestNotNull(TEXT("「やめる」では別れない"), EvsParty::Find(Rig.Party->GetRoster(), Id));
		Menu[0].Run();
		TestTrue(TEXT("別れると、名簿と世界からいなくなり、武器が戻る"), !EvsParty::Find(Rig.Party->GetRoster(), Id) && Rig.GameMode->FindCompanionUnitId(Id) == 0 && Rig.Inventory->GetCount(Person->Weapon) == Before + 1);
	}
	TestTrue(TEXT("もう一度雇える"), HireAgain());

	// 酒場の占い師：100 G 払うと話が出る。足りなければ何も起きない。
	FEvsServiceDef Fortune;
	Fortune.Id = TEXT("fortune_t");
	Fortune.Name = TEXT("占い師");
	Fortune.Kind = EEvsServiceKind::Fortune;
	Fortune.Price = 100;
	GameInstance->GetSubsystem<UEvsMasterDataSubsystem>()->SetActiveServices({ Fortune });
	UEvsProgressSubsystem* Progress = GameInstance->GetSubsystem<UEvsProgressSubsystem>();
	const int32 StepBefore = Progress->ChapterStep;
	FEvsInventoryState Bag = Rig.Inventory->GetState();
	Bag.Gold = 150;
	Rig.Inventory->SetState(Bag);
	TestTrue(TEXT("占ってもらえる"), Rig.GameMode->UseService(Fortune.Id, Message) && Rig.Inventory->GetState().Gold == 50 && Rig.GameMode->IsDialogueOpen());
	TestTrue(TEXT("お金が足りなければ断られ、減らない"), !Rig.GameMode->UseService(Fortune.Id, Message) && Rig.Inventory->GetState().Gold == 50 && Message.Contains(TEXT("お金が足りません")));
	TestEqual(TEXT("占っても章は進まない"), Progress->ChapterStep, StepBefore);
	Rig.Close(*this);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPartyAcceptLifecycleLoopTest, "Evs.Game.Party.Acceptance.LifecycleLoop", EvsPartyAcceptance::Flags)
bool FEvsPartyAcceptLifecycleLoopTest::RunTest(const FString& Parameters)
{
	using namespace EvsPartyAcceptance;
	FPartyRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	FString Message;
	int32 GruntIndex = INDEX_NONE;
	const FEvsUnitTypeDef* Grunt = Rig.Master->Get().FindUnitType(TEXT("enemy_grunt"), &GruntIndex);
	if (!TestNotNull(TEXT("敵の種類 enemy_grunt がある"), Grunt))
	{
		Rig.Close(*this);
		return false;
	}
	Rig.GatherCompanions();
	Rig.Tick(1.f);
	const int32 KaronId = 4;
	const int32 StartAllies = Rig.Units->GetAliveCount(EEvsTeam::Ally);
	TestTrue(TEXT("(06.01.01) 名簿の仲間 10 人が全員ワールドにいる（同行対象に反映されている）"), StartAllies >= 10 && Rig.GameMode->FindCompanionUnitId(KaronId) != 0);

	// カロンに 2 組・個別の待機を付けてから、敵に倒される。
	Rig.Party->SelectPerson(KaronId);
	TestTrue(TEXT("組を 2 組へ移せる"), Rig.GameMode->CycleSelectedSquad(Message));
	if (Rig.Party->IsOrderToSquad())
	{
		Rig.Party->ToggleOrderTarget();
	}
	TestTrue(TEXT("個別の待機を出せる"), Rig.GameMode->IssueOrderFromPartyScreen(EEvsPartyOrder::Hold, Message));
	TestTrue(TEXT("(06.08.02) 倒れる前の号令が、人物の側の表にある"), Rig.Units->GetOrderFor(KaronId) == EEvsPartyOrder::Hold);

	// ---- 06.10.01.01：倒れた人を、一覧と世界の両方で対応づけられ、ほかの人は消えない ----
	FEvsUnitSpawnParams EnemyParams;
	EnemyParams.Team = EEvsTeam::Enemy;
	EnemyParams.TypeIndex = GruntIndex;
	EnemyParams.Location = Rig.Leader + FVector(12000.0, 0.0, 0.0);	// 気づく距離の外
	EnemyParams.MaxHp = 1000000.f;
	EnemyParams.Attack = 0.f;
	EnemyParams.SpeedCm = 0.f;
	const int32 EnemyId = Rig.Units->SpawnUnit(EnemyParams);
	FVector KaronAt = FVector::ZeroVector;
	if (TestTrue(TEXT("カロンの位置が分かる"), Rig.Locate(KaronId, KaronAt)) && TestTrue(TEXT("倒す相手の敵を出せる"), EnemyId != 0))
	{
		Rig.Units->QueueAreaAttack(KaronAt, 30.f, EEvsTeam::Enemy, 1000000.f, EnemyId);
	}
	Rig.Tick(0.5f);
	const FEvsPartyMember* Fallen = EvsParty::Find(Rig.Party->GetRoster(), KaronId);
	TestTrue(TEXT("(06.10.01) 倒れたカロンは名簿に残り、戦闘不能になる"), Fallen && Fallen->State == EEvsMemberState::Down);
	TestEqual(TEXT("(06.10.01) 倒れた人は、ワールドの人物の対応から外れる"), Rig.GameMode->FindCompanionUnitId(KaronId), 0);
	TestEqual(TEXT("(06.10.01) ワールドの仲間は、倒れた 1 人の分だけ減る（ほかの人は消えない）"), Rig.Units->GetAliveCount(EEvsTeam::Ally), StartAllies - 1);
	TestEqual(TEXT("(06.10.01) 戦闘不能の一覧に、倒れた人が 1 人だけ出る"), EvsPartyView::Rows(Rig.Party->GetRoster(), EEvsPartySort::Roster, EvsParty::SquadCount + 1), TArray<int32>({ KaronId }));
	TestEqual(TEXT("(06.02.02) 名簿の人数は減らず、同行と戦闘不能の合計と一致する"),
		EvsParty::CountByState(Rig.Party->GetRoster(), EEvsMemberState::Active) + EvsParty::CountByState(Rig.Party->GetRoster(), EEvsMemberState::Down), Rig.Party->GetRoster().Members.Num());
	TestTrue(TEXT("(06.10.03) 倒れても、組と個別の号令は名簿に残る"), Fallen && Fallen->Squad == 2 && Fallen->bHasOrder && Fallen->Order == EEvsPartyOrder::Hold);
	Rig.Units->DespawnUnit(EnemyId);
	Rig.Tick(4.f);

	// ---- 06.10.03.01：ギルドで生き返ると一度だけ再参加し、組・号令は元のまま ----
	Rig.Inventory->AddGold(1000);
	TestTrue(FString::Printf(TEXT("(06.10.03) ギルドで生き返らせられる（%s）"), *Message), Rig.GameMode->ReviveAtGuild(TEXT("guild_a"), Message));
	const FEvsPartyMember* Revived = EvsParty::Find(Rig.Party->GetRoster(), KaronId);
	TestTrue(TEXT("(06.10.03) 生き返った人は同行中に戻り、ワールドへ出る"), Revived && Revived->State == EEvsMemberState::Active && Rig.GameMode->FindCompanionUnitId(KaronId) != 0);
	TestEqual(TEXT("(06.10.03) ワールドの仲間は元の人数に戻る（一度だけ再参加）"), Rig.Units->GetAliveCount(EEvsTeam::Ally), StartAllies);
	TestTrue(TEXT("(06.10.03) 組と個別の号令は戻る前のまま、人物の側の号令の表にも戻る"), Revived && Revived->Squad == 2 && Rig.Units->GetOrderFor(KaronId) == EEvsPartyOrder::Hold);
	TestFalse(TEXT("(06.10.03) 戦闘不能の人がいないとき、生き返らせようとしても断られる"), Rig.GameMode->ReviveAtGuild(TEXT("guild_a"), Message));
	TestEqual(TEXT("(06.10.03) 断られても、ワールドの仲間は増えない（二重の参加がない）"), Rig.Units->GetAliveCount(EEvsTeam::Ally), StartAllies);

	// ---- 06.03.03.01：雇った傭兵が維持費で去ると、名簿・ワールド・号令の表から消える。雇い直した人は前の号令を引き継がない ----
	Rig.Inventory->AddGold(1000);
	TestTrue(FString::Printf(TEXT("(06.03.01) 雇い場で傭兵を雇える（%s）"), *Message), Rig.GameMode->UseService(TEXT("recruit_a"), Message));
	const FEvsPartyMember* Hired = Rig.Party->GetRoster().Members.FindByPredicate([](const FEvsPartyMember& M) { return M.bMercenary; });
	if (TestNotNull(TEXT("(06.03.01) 雇った傭兵が名簿にいる"), Hired))
	{
		const int32 MercId = Hired->PersonId;
		TestTrue(TEXT("(06.03.01) 雇うとワールドにも出る"), Rig.GameMode->FindCompanionUnitId(MercId) != 0 && Rig.Units->GetAliveCount(EEvsTeam::Ally) == StartAllies + 1);
		Rig.Party->SelectPerson(MercId);
		TestTrue(TEXT("(06.08.02) 傭兵へ個別に攻撃を出せる"), Rig.GameMode->IssueOrderFromPartyScreen(EEvsPartyOrder::Attack, Message) && Rig.Units->GetOrderFor(MercId) == EEvsPartyOrder::Attack);
		FEvsInventoryState Broke = Rig.Inventory->GetState();
		Broke.Gold = 0;
		Rig.Inventory->SetState(Broke);
		TestTrue(TEXT("(06.03.03) お金が無ければ傭兵は去る"), Rig.GameMode->PayMercenaryUpkeep() >= 1);
		TestTrue(TEXT("(06.03.03) 去った傭兵は名簿からもワールドからも消える"), EvsParty::Find(Rig.Party->GetRoster(), MercId) == nullptr && Rig.GameMode->FindCompanionUnitId(MercId) == 0 && Rig.Units->GetAliveCount(EEvsTeam::Ally) == StartAllies);
		TestFalse(TEXT("(06.03.03) 去った傭兵への号令が、人物の側の号令の表に残らない"), Rig.Units->GetPersonOrders().Contains(MercId));
		TestTrue(TEXT("(06.03.03) 号令の表にいる人は、みな名簿にいる"), Rig.OrdersAreInRoster());
		Rig.Inventory->AddGold(1000);
		TestTrue(FString::Printf(TEXT("(06.03.01) 同じ傭兵を雇い直せる（%s）"), *Message), Rig.GameMode->UseService(TEXT("recruit_a"), Message));
		const FEvsPartyMember* Again = EvsParty::Find(Rig.Party->GetRoster(), MercId);
		TestTrue(TEXT("(06.03.01) 雇い直した人は 1 組・個別の号令なしで、全体の号令に従う"), Again && Again->Squad == 1 && !Again->bHasOrder && Rig.Units->GetOrderFor(MercId) == Rig.Units->GetPartyOrder());
		TestEqual(TEXT("(06.03.01) 雇い直しても二人にならない"), Rig.Party->GetRoster().Members.FilterByPredicate([MercId](const FEvsPartyMember& M) { return M.PersonId == MercId; }).Num(), 1);
	}
	TestTrue(TEXT("(06.01.01) 最後の名簿は成り立っている"), [&Rig]() { TArray<FString> Issues; return EvsParty::Validate(Rig.Party->GetRoster(), Rig.Master->Get().UnitTypes, Issues); }());
	Rig.Close(*this);
	return true;
}

// ---------------- 14.04：管理画面の選択と編集が、選んだ人（人物 ID）にだけ届く（ワールドあり）----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPartyAcceptScreenLoopTest, "Evs.Game.Party.Acceptance.ScreenLoop", EvsPartyAcceptance::Flags)
bool FEvsPartyAcceptScreenLoopTest::RunTest(const FString& Parameters)
{
	using namespace EvsPartyAcceptance;
	FPartyRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	FString Message;
	FString Error;
	// 同じ名前の傭兵 100 人を名簿へ足す（ワールドへは出さない。管理画面の一覧と選択だけを確かめる）。
	FEvsPartyRoster Roster = Rig.Party->GetRoster();
	for (int32 Id = 1000; Id < 1100; ++Id)
	{
		EvsParty::AddMember(Roster, MakePerson(Id, TEXT("傭兵"), false, TEXT("merc_soldier")), Error);
	}
	Rig.Party->SetRoster(Roster);
	const int32 Total = Rig.Party->GetRoster().Members.Num();
	while (Rig.Party->GetFilter() != 0)
	{
		Rig.Party->CycleFilter();	// 絞り込みを「全員」へ
	}

	// ---- 14.04.01.01：全員へ到達できる（↑↓ で一覧を端から端までたどる）----
	TestEqual(TEXT("(14.04.01) 絞り込みなしの一覧は、名簿の全員"), Rig.Party->GetRows().Num(), Total);
	Rig.Party->SelectPerson(Rig.Party->GetRows()[0]);
	TSet<int32> Visited;
	for (int32 Step = 0; Step < Total + 5; ++Step)
	{
		Visited.Add(Rig.Party->GetSelectedPersonId());
		Rig.Party->MoveSelection(1);
	}
	TestEqual(TEXT("(14.04.01) ↓ で送ると、名簿の全員（同じ名前の人も）に一度ずつ届く"), Visited.Num(), Total);

	// ---- 並べ替えても、選んだ人（人物 1050）は変わらない ----
	TestTrue(TEXT("(14.04.01) 同じ名前の 1 人（人物 1050）を選べる"), Rig.Party->SelectPerson(1050));
	for (int32 Step = 0; Step < static_cast<int32>(EEvsPartySort::Count); ++Step)
	{
		Rig.Party->CycleSort();
		TestEqual(FString::Printf(TEXT("(14.04.01) 並べ替え「%s」のあとも、選んだ人は人物 1050"), EvsPartyView::SortName(Rig.Party->GetSort())), Rig.Party->GetSelectedPersonId(), 1050);
		TestEqual(FString::Printf(TEXT("(14.04.01) 並べ替え「%s」のあとも、一覧の人数は名簿の人数"), EvsPartyView::SortName(Rig.Party->GetSort())), Rig.Party->GetRows().Num(), Total);
	}

	// ---- 14.04.02.01・14.04.03.01：選んだ人の組を変えると、その人だけが変わる。絞り込みで一覧から外れても、次の編集は一覧に見える人へ届く ----
	const FEvsPartyRoster Before = Rig.Party->GetRoster();
	TestTrue(FString::Printf(TEXT("(14.04.02) 選んだ人の組を次へ移せる（%s）"), *Message), Rig.GameMode->CycleSelectedSquad(Message));
	int32 Changed = 0;
	for (const FEvsPartyMember& Member : Rig.Party->GetRoster().Members)
	{
		const FEvsPartyMember* Old = EvsParty::Find(Before, Member.PersonId);
		Changed += (Old && Old->Squad != Member.Squad) ? 1 : 0;
	}
	TestEqual(TEXT("(14.04.03) 組が変わったのは 1 人だけ"), Changed, 1);
	TestEqual(TEXT("(14.04.03) 変わったのは選んだ人物 1050（2 組へ）"), EvsParty::Find(Rig.Party->GetRoster(), 1050)->Squad, 2);
	TestEqual(TEXT("(14.04.03) 変更のあと、2 組の一覧にはその人だけ"), EvsPartyView::Rows(Rig.Party->GetRoster(), EEvsPartySort::Roster, 2), TArray<int32>({ 1050 }));
	// 1 組で絞り込む：1050 は一覧に無い。画面の選びは一覧の先頭へ移り、次の編集は画面で選ばれて見える人に届く。
	while (Rig.Party->GetFilter() != 1)
	{
		Rig.Party->CycleFilter();
	}
	const int32 Shown = Rig.Party->GetSelectedPersonId();
	TestTrue(TEXT("(14.04.03) 1 組で絞り込むと、選びは一覧に見える人（1050 ではない人）になる"), Shown != 1050 && Rig.Party->GetRows().Contains(Shown));
	const int32 ShownSquadBefore = EvsParty::Find(Rig.Party->GetRoster(), Shown)->Squad;
	const FEvsPartyRoster BeforeShown = Rig.Party->GetRoster();
	TestTrue(TEXT("(14.04.03) 絞り込んだ一覧で、見えている人の組を移せる"), Rig.GameMode->CycleSelectedSquad(Message));
	int32 ChangedId = 0;
	int32 ChangedCount = 0;
	for (const FEvsPartyMember& Member : Rig.Party->GetRoster().Members)
	{
		const FEvsPartyMember* Old = EvsParty::Find(BeforeShown, Member.PersonId);
		if (Old && Old->Squad != Member.Squad)
		{
			ChangedId = Member.PersonId;
			++ChangedCount;
		}
	}
	TestTrue(FString::Printf(TEXT("(14.04.03) 編集は、画面で選ばれて見えていた人（%d）だけに届く（組 %d から変わる）"), Shown, ShownSquadBefore), ChangedCount == 1 && ChangedId == Shown);
	TestTrue(TEXT("(14.04.03) 実際の編成を数え直すと、画面の人数と一致する（1 組は名簿から 3 人を引いた人数・2 組 2 人）"),
		Rig.Party->GetRows().Num() == Total - 3 && EvsPartyView::Rows(Rig.Party->GetRoster(), EEvsPartySort::Roster, 2).Num() == 2);

	// ---- 14.04.03：選べない場合の理由（主人公・空の一覧）----
	while (Rig.Party->GetFilter() != 0)
	{
		Rig.Party->CycleFilter();
	}
	Rig.Party->SelectPerson(Rig.GameMode->GetProtagonistPersonId());
	const FEvsPartyRoster BeforeHero = Rig.Party->GetRoster();
	TestFalse(TEXT("(14.04.03) 主人公を選んで組を移そうとすると断られ、理由が出る"), Rig.GameMode->CycleSelectedSquad(Message) || Message.IsEmpty());
	TestFalse(TEXT("(14.04.03) 主人公を選んで号令を出そうとすると断られ、理由が出る"), Rig.GameMode->IssueOrderFromPartyScreen(EEvsPartyOrder::Hold, Message) || Message.IsEmpty());
	TestEqual(TEXT("(14.04.03) 断られた編集のあとも、名簿は元のまま"), Fingerprint(Rig.Party->GetRoster()), Fingerprint(BeforeHero));
	Rig.Close(*this);
	return true;
}

// ---------------- 06.04.01・06.08.03：並び番号の空きの再利用と、個別の号令の取り消し（ワールドあり）----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPartyAcceptSlotsLoopTest, "Evs.Game.Party.Acceptance.SlotsLoop", EvsPartyAcceptance::Flags)
bool FEvsPartyAcceptSlotsLoopTest::RunTest(const FString& Parameters)
{
	using namespace EvsPartyAcceptance;
	FPartyRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	FString Message;
	int32 GruntIndex = INDEX_NONE;
	const FEvsUnitTypeDef* Grunt = Rig.Master->Get().FindUnitType(TEXT("enemy_grunt"), &GruntIndex);
	if (!TestNotNull(TEXT("敵の種類 enemy_grunt がある"), Grunt))
	{
		Rig.Close(*this);
		return false;
	}
	Rig.GatherCompanions();
	Rig.Tick(1.f);
	// 同行している全員の並び番号（人物 ID → 番号）。
	auto Slots = [&Rig]()
	{
		TMap<int32, int32> Out;
		for (const FEvsPartyMember& Member : Rig.Party->GetRoster().Members)
		{
			const int32 UnitId = Member.Protagonist ? 0 : Rig.GameMode->FindCompanionUnitId(Member.PersonId);
			if (UnitId != 0)
			{
				Out.Add(Member.PersonId, Rig.Units->GetUnitFormationSlot(UnitId));
			}
		}
		return Out;
	};
	// 番号が重ならず、0 から隙間なく並ぶ（V の字に穴がない）。
	auto IsPacked = [](const TMap<int32, int32>& Map)
	{
		TSet<int32> Used;
		for (const TPair<int32, int32>& Pair : Map)
		{
			Used.Add(Pair.Value);
		}
		if (Used.Num() != Map.Num())
		{
			return false;
		}
		for (int32 Slot = 0; Slot < Map.Num(); ++Slot)
		{
			if (!Used.Contains(Slot))
			{
				return false;
			}
		}
		return true;
	};
	auto Fell = [&Rig, GruntIndex](int32 PersonId)
	{
		FEvsUnitSpawnParams EnemyParams;
		EnemyParams.Team = EEvsTeam::Enemy;
		EnemyParams.TypeIndex = GruntIndex;
		EnemyParams.Location = Rig.Leader + FVector(12000.0, 0.0, 0.0);
		EnemyParams.MaxHp = 1000000.f;
		EnemyParams.Attack = 0.f;
		EnemyParams.SpeedCm = 0.f;
		const int32 EnemyId = Rig.Units->SpawnUnit(EnemyParams);
		FVector At = FVector::ZeroVector;
		// 速さの高い人はよけることがある（DEC-213）ので、倒れるまで繰り返す。
		for (int32 Try = 0; Try < 30 && EnemyId != 0 && Rig.Locate(PersonId, At); ++Try)
		{
			Rig.Units->QueueAreaAttack(At, 30.f, EEvsTeam::Enemy, 1000000.f, EnemyId);
			Rig.Tick(0.5f);
		}
		Rig.Units->DespawnUnit(EnemyId);
		Rig.Tick(4.f);
	};
	const TMap<int32, int32> Start = Slots();
	TestTrue(TEXT("(06.04.01) 最初の仲間 10 人の並び番号は重ならず、0 から隙間なく並ぶ"), Start.Num() == 10 && IsPacked(Start));

	// 前列の人（番号が 0 のほう）が倒れて生き返ると、同じ前の枠へ入る。
	int32 FrontId = 0;
	for (const TPair<int32, int32>& Pair : Start)
	{
		if (Pair.Value == 0)
		{
			FrontId = Pair.Key;
		}
	}
	Fell(FrontId);
	TestEqual(TEXT("(06.04.01) 前列の人が倒れると、その人は並びから外れる"), Rig.GameMode->FindCompanionUnitId(FrontId), 0);
	TestEqual(TEXT("(06.04.01) 残りの 9 人の並び番号は変わらない（詰め直さない）"), Slots().Num(), 9);
	bool bOthersSame = true;
	for (const TPair<int32, int32>& Pair : Slots())
	{
		bOthersSame &= Start.FindRef(Pair.Key) == Pair.Value;
	}
	TestTrue(TEXT("(06.04.01) 倒れた人の枠を埋めるために、ほかの人が動かされない"), bOthersSame);
	Rig.Inventory->AddGold(1000);
	TestTrue(FString::Printf(TEXT("ギルドで生き返らせられる（%s）"), *Message), Rig.GameMode->ReviveAtGuild(TEXT("guild_a"), Message));
	{
		const TMap<int32, int32> After = Slots();
		TestEqual(TEXT("(06.04.01) 生き返った前列の人は、同じ前の枠（番号 0）へ戻る"), After.FindRef(FrontId), 0);
		TestTrue(TEXT("(06.04.01) 戻ったあとも、番号は重ならず隙間がない"), After.Num() == 10 && IsPacked(After));
	}

	// 空きがあるあいだに新しく加わった人は、後ろへ付かず空きの枠（いちばん若い空き番号）へ入る。
	int32 SecondId = 0;
	for (const TPair<int32, int32>& Pair : Start)
	{
		if (Pair.Value == 1)
		{
			SecondId = Pair.Key;
		}
	}
	Fell(SecondId);
	TestEqual(TEXT("(06.04.01) 二人目（番号 1）が倒れた"), Rig.GameMode->FindCompanionUnitId(SecondId), 0);
	Rig.Inventory->AddGold(1000);
	TestTrue(FString::Printf(TEXT("雇い場で傭兵を雇える（%s）"), *Message), Rig.GameMode->UseService(TEXT("recruit_a"), Message));
	const FEvsPartyMember* Hired = Rig.Party->GetRoster().Members.FindByPredicate([](const FEvsPartyMember& M) { return M.bMercenary; });
	if (TestNotNull(TEXT("雇った傭兵が名簿にいる"), Hired))
	{
		const TMap<int32, int32> Now = Slots();
		TestEqual(TEXT("(06.04.01) 新しく加わった傭兵は、空いていた番号 1 の枠へ入る"), Now.FindRef(Hired->PersonId), 1);
	}
	Rig.Inventory->AddGold(1000);
	TestTrue(FString::Printf(TEXT("倒れていた二人目も生き返らせられる（%s）"), *Message), Rig.GameMode->ReviveAtGuild(TEXT("guild_a"), Message));
	{
		const TMap<int32, int32> End = Slots();
		TestTrue(TEXT("(06.04.01) 全員がそろったあとは、空きの枠が埋まっていて、番号は重ならず隙間がない（11 人）"), End.Num() == 11 && IsPacked(End));
		TestEqual(TEXT("(06.04.01) 空きが無いときに生き返った人は、いちばん後ろの新しい番号（10）へ入る"), End.FindRef(SecondId), 10);
	}
	Rig.Close(*this);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPartyAcceptClearOrderLoopTest, "Evs.Game.Party.Acceptance.ClearOrderLoop", EvsPartyAcceptance::Flags)
bool FEvsPartyAcceptClearOrderLoopTest::RunTest(const FString& Parameters)
{
	using namespace EvsPartyAcceptance;
	FPartyRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	FString Message;
	TestTrue(TEXT("全体へ待機を出せる"), Rig.GameMode->IssueOrderAll(EEvsPartyOrder::Hold, Message));
	Rig.Party->SelectPerson(3);
	if (Rig.Party->IsOrderToSquad())
	{
		Rig.Party->ToggleOrderTarget();
	}
	TestTrue(TEXT("選んだ 1 人へ追従を出せる"), Rig.GameMode->IssueOrderFromPartyScreen(EEvsPartyOrder::Follow, Message) && Rig.Units->GetOrderFor(3) == EEvsPartyOrder::Follow);
	TestTrue(FString::Printf(TEXT("(06.08.03) 選んだ人の個別の号令を取り消せる（%s）"), *Message), Rig.GameMode->ClearOrderFromPartyScreen(Message));
	TestTrue(TEXT("(06.08.03) 取り消した人は、人物の側でも全体の号令（待機）に従う。個別の号令の表は空"),
		Rig.Units->GetOrderFor(3) == EEvsPartyOrder::Hold && Rig.Units->GetPersonOrders().Num() == 0 && !EvsParty::Find(Rig.Party->GetRoster(), 3)->bHasOrder);
	TestTrue(TEXT("(06.08.03) 結果の文に人の名前が出る"), Message.Contains(EvsParty::Find(Rig.Party->GetRoster(), 3)->Name));
	const FString Before = Fingerprint(Rig.Party->GetRoster());
	TestFalse(TEXT("(06.08.03) 個別の号令が無い人には理由を出して何もしない"), Rig.GameMode->ClearOrderFromPartyScreen(Message) || Message.IsEmpty());
	Rig.Party->SelectPerson(Rig.GameMode->GetProtagonistPersonId());
	TestFalse(TEXT("(06.08.03) 主人公には理由を出して何もしない"), Rig.GameMode->ClearOrderFromPartyScreen(Message) || Message.IsEmpty());
	TestEqual(TEXT("(06.08.03) 断られたあとも名簿は元のまま"), Fingerprint(Rig.Party->GetRoster()), Before);
	Rig.Close(*this);
	return true;
}

// ---------------- DEC-428：仲間の表の並べ替え・絞り込みと、まとめての変更 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPartyGridViewTest, "Evs.Game.Party.GridView", EvsPartyAcceptance::Flags)
bool FEvsPartyGridViewTest::RunTest(const FString& Parameters)
{
	using namespace EvsPartyAcceptance;
	FPartyRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	Rig.GatherCompanions();
	Rig.Tick(1.f);
	UGameInstance* GameInstance = Rig.Party->GetGameInstance();
	UEvsGridSubsystem* Grid = GameInstance->GetSubsystem<UEvsGridSubsystem>();
	TArray<int32> Companions;
	for (const FEvsPartyMember& Member : Rig.Party->GetRoster().Members)
	{
		if (!Member.Protagonist)
		{
			Companions.Add(Member.PersonId);
		}
	}
	if (!TestTrue(TEXT("仲間が 2 人以上いる"), Companions.Num() >= 2) || !TestNotNull(TEXT("表の仕組みがある"), Grid))
	{
		Rig.Close(*this);
		return false;
	}
	FString Message;
	const TArray<int32> Two = { Companions[0], Companions[1] };
	TestTrue(TEXT("2 人をまとめて 3 組へ"), Rig.GameMode->SetPersonsSquad(Two, 3, Message));
	EvsGrid::ClickHeader(Grid->View(EvsMenuGrid::Party), TEXT("squad"));
	EvsGrid::ClickHeader(Grid->View(EvsMenuGrid::Party), TEXT("squad"));
	const TArray<int32> Sorted = Rig.Party->GetRows();
	TestTrue(TEXT("組の見出しで大きい順にすると、3 組の 2 人が先頭"), Sorted.Num() >= 2 && Two.Contains(Sorted[0]) && Two.Contains(Sorted[1]));
	EvsGrid::SetShown(Grid->View(EvsMenuGrid::Party), TEXT("squad"), TEXT("3 組"), false);
	TestFalse(TEXT("3 組の印を外すと、2 人は一覧に出ない（キーの操作の一覧も同じ）"), Rig.Party->GetRows().Contains(Two[0]) || Rig.Party->GetRows().Contains(Two[1]));
	Grid->View(EvsMenuGrid::Party) = EvsGrid::FView();

	EvsMenuGrid::FModel Model;
	TestTrue(TEXT("表を作れる"), EvsMenuGrid::Build(GameInstance, EvsMenuGrid::Party, Model));
	TestEqual(TEXT("表の行は名簿の人数"), Model.Shown.Num(), Rig.Party->GetRoster().Members.Num());
	const int32 Order = Model.Columns.IndexOfByPredicate([](const EvsGrid::FColumn& C) { return C.Id == TEXT("order"); });
	Grid->SetSelection(EvsMenuGrid::Party, TSet<int32>(Two));
	TArray<EvsMenuGrid::FChoice> Choices = EvsMenuGrid::HeaderChoices(GameInstance, Model, Order);
	if (TestEqual(TEXT("見出しの行動は 追従・攻撃・待機"), Choices.Num(), 3))
	{
		Choices[2].Run();
		const FEvsPartyMember* First = EvsParty::Find(Rig.Party->GetRoster(), Two[0]);
		TestTrue(TEXT("選んだ人に待機が付く"), First && First->bHasOrder && First->Order == EEvsPartyOrder::Hold);
		int32 Others = 0;
		for (const int32 Id : Companions)
		{
			Others += !Two.Contains(Id) && EvsParty::Find(Rig.Party->GetRoster(), Id)->bHasOrder ? 1 : 0;
		}
		TestEqual(TEXT("選んでいない人には付かない"), Others, 0);
	}
	Choices = EvsMenuGrid::CellChoices(GameInstance, Model, Two[0], Order);
	if (TestEqual(TEXT("行動のマスは 追従・攻撃・待機・全体に合わせる"), Choices.Num(), 4))
	{
		Choices[3].Run();
		TestFalse(TEXT("選び全員の個別の号令が消える"), EvsParty::Find(Rig.Party->GetRoster(), Two[0])->bHasOrder || EvsParty::Find(Rig.Party->GetRoster(), Two[1])->bHasOrder);
	}
	TestEqual(TEXT("主人公のマスには選択肢が無い"), EvsMenuGrid::CellChoices(GameInstance, Model, Rig.GameMode->GetProtagonistPersonId(), Order).Num(), 0);
	Grid->ClearSelection();
	Rig.Close(*this);
	return true;
}

// DEC-369(7)：号令の輪の「守れ」。コントローラーとキーボードの輪の間だけゲームを止める。
// 手元の遊び手がいない試験の世界では、エンジンの一時停止が効かない。ここでは止める要求を確かめ、実際に止まることは遊びの試験で確かめる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsOrderAcceptRingGuardTest, "Evs.Game.Order.Acceptance.RingGuard", EvsPartyAcceptance::Flags)
bool FEvsOrderAcceptRingGuardTest::RunTest(const FString& Parameters)
{
	using namespace EvsPartyAcceptance;
	using FAccess = FEvsPlayerControllerTestAccess;
	FPartyRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	UEvsScreenFlowSubsystem* Flow = Rig.World->GetSubsystem<UEvsScreenFlowSubsystem>();
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AEvsPlayerController* Controller = Rig.World->SpawnActor<AEvsPlayerController>(AEvsPlayerController::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, Params);
	if (!TestNotNull(TEXT("画面の流れ"), Flow) || !TestNotNull(TEXT("操作役"), Controller))
	{
		Rig.Close(*this);
		return false;
	}
	FString Message;
	FVector2D Center;
	auto IsOpen = [&]() { return Controller->GetRingCenter(Center); };
	auto Count = [&Rig](EEvsPartyOrder Order)
	{
		int32 Found = 0;
		for (const FEvsPartyMember& Member : Rig.Party->GetRoster().Members)
		{
			Found += !Member.Protagonist && Rig.GameMode->FindCompanionUnitId(Member.PersonId) != 0 && Rig.Units->GetOrderFor(Member.PersonId) == Order ? 1 : 0;
		}
		return Found;
	};
	TestTrue(TEXT("全体へ追従を出しておく"), Rig.GameMode->IssueOrderAll(EEvsPartyOrder::Follow, Message));

	// キーボード：R で開き、← で最後の「守れ」、Enter で決める。
	FAccess::ToggleKeyRing(*Controller);
	TestTrue(TEXT("R で輪が開き、ゲームを止める"), IsOpen() && Controller->IsKeyRing() && Flow->IsHoldingForRing());
	FAccess::TabPrev(*Controller);
	TestEqual(TEXT("← で最後の「守れ」を指す"), Controller->GetKeyRingItem(), static_cast<int32>(EvsMouseInput::ERingItem::Guard));
	FAccess::Pause(*Controller);
	TestTrue(TEXT("輪の間は、一時停止のキーで動き出さない"), Flow->IsHoldingForRing());
	FAccess::Confirm(*Controller);
	FAccess::EndOfFrame(*Controller);
	TestEqual(TEXT("Enter で、仲間 10 人の号令が守れになる"), Count(EEvsPartyOrder::Guard), 10);
	TestTrue(TEXT("決めると輪が閉じ、止めるのをやめる"), !IsOpen() && !Flow->IsHoldingForRing());

	// コントローラー：RT で開き、右スティックで「守れ」の向き、RT を離して決める。
	TestTrue(TEXT("全体を追従へ戻す"), Rig.GameMode->IssueOrderAll(EEvsPartyOrder::Follow, Message));
	FAccess::PadRingBegin(*Controller);
	TestTrue(TEXT("RT で輪が開き、ゲームを止める"), IsOpen() && Controller->IsPadRing() && Flow->IsHoldingForRing());
	const FVector2D Dir = (EvsMouseInput::RingItemCenter(FVector2D::ZeroVector, static_cast<int32>(EvsMouseInput::ERingItem::Guard))).GetSafeNormal();
	FAccess::PadRingEnd(*Controller, FVector2D(Dir.X, -Dir.Y));
	TestEqual(TEXT("RT を離すと、仲間 10 人の号令が守れになる"), Count(EEvsPartyOrder::Guard), 10);
	TestTrue(TEXT("輪が閉じ、止めるのをやめる"), !IsOpen() && !Flow->IsHoldingForRing());
	FAccess::PadRingBegin(*Controller);
	FAccess::PadRingEnd(*Controller, FVector2D::ZeroVector);
	TestTrue(TEXT("何も指さずに離しても、止めたまま残らない"), !IsOpen() && !Flow->IsHoldingForRing());

	// Esc は輪を閉じるだけで、メニューは開かない。
	FAccess::ToggleKeyRing(*Controller);
	FAccess::Menu(*Controller);
	TestTrue(TEXT("Esc で輪だけが閉じ、止めるのをやめる"), !IsOpen() && !Flow->IsHoldingForRing() && Flow->GetState().Screen == EEvsScreen::Playing);

	// 輪の間にコントローラーが外れる：輪を閉じてメニューを開く。閉じれば、止める要求は残らない。
	FAccess::PadRingBegin(*Controller);
	Controller->HandleGamepadLost();
	TestTrue(TEXT("コントローラーが外れると、輪が閉じてメニューが開く"), !IsOpen() && !Flow->IsHoldingForRing() && Flow->IsHoldingGame());
	Flow->CloseMenu();
	TestTrue(TEXT("メニューを閉じれば、何も止めていない"), !Flow->IsHoldingGame() && !Flow->IsHoldingForRing());

	// マウスの輪は止めない。
	const FEvsPartyMember* First = Rig.Party->GetRoster().Members.FindByPredicate([&Rig](const FEvsPartyMember& M) { return !M.Protagonist && Rig.GameMode->FindCompanionUnitId(M.PersonId) != 0; });
	if (TestNotNull(TEXT("仲間が 1 人いる"), First))
	{
		FAccess::OpenMouseRing(*Controller, { First->PersonId });
		TestTrue(TEXT("マウスの輪は、開いてもゲームを止めない"), IsOpen() && !Flow->IsHoldingForRing());
	}
	Rig.Close(*this);
	return true;
}

// 19.11.02（DEC-348）：開発用の、選んだ 1 人の表示。初めは出ず、1 人だけ選んだときの今の値を出し、ゲームの状態を変えない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsHudDebugSelectedTest, "Evs.Game.Hud.Acceptance.DebugSelected", EvsPartyAcceptance::Flags)
bool FEvsHudDebugSelectedTest::RunTest(const FString& Parameters)
{
	using namespace EvsPartyAcceptance;
	IConsoleVariable* Show = IConsoleManager::Get().FindConsoleVariable(TEXT("Evs.Debug.ShowSelected"));
	if (!TestNotNull(TEXT("切り替えの変数がある"), Show))
	{
		return false;
	}
	FPartyRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	const int32 Before = Show->GetInt();
	Rig.GatherCompanions();
	Rig.Tick(0.5f);
	const int32 UnitId = Rig.GameMode->FindCompanionUnitId(3);
	auto Text = [&Rig](const TArray<int32>& Persons) { return AEvsHUD::DebugSelectedText(Rig.World, Persons); };
	Show->Set(0, ECVF_SetByCode);
	TestTrue(TEXT("切ってある間は出ない"), Text({ 3 }).IsEmpty());

	EEvsAction Action = EEvsAction::None, ActionAfter = EEvsAction::None;
	int32 BlockId = -1, BlockAfter = -1;
	TestTrue(TEXT("仲間の行動を読める"), Rig.Units->GetUnitAction(UnitId, Action, BlockId));
	const FString RosterBefore = Fingerprint(Rig.Party->GetRoster());
	const EEvsPartyOrder OrderBefore = Rig.Units->GetOrderFor(3);

	Show->Set(1, ECVF_SetByCode);
	TestTrue(TEXT("体力を決めておく"), Rig.Units->SetUnitHealth(UnitId, 5.f));
	const FString Shown = Text({ 3 });
	TestTrue(FString::Printf(TEXT("今の体力と行動が出る（%s）"), *Shown), Shown.Contains(TEXT("体力 5.0 /")) && Shown.Contains(EvsBehaviorEdit::ActionName(Action)));
	TestTrue(TEXT("選んだブロックの番号が出る"), Shown.Contains(BlockId >= 0 ? FString::Printf(TEXT("ブロック %d（"), BlockId) : FString(TEXT("ブロック なし"))));
	TestTrue(TEXT("誰も選んでいない・2 人選んだ・名簿にいない人では出ない"), Text({}).IsEmpty() && Text({ 3, 4 }).IsEmpty() && Text({ 999 }).IsEmpty());
	Rig.Units->GetUnitAction(UnitId, ActionAfter, BlockAfter);
	TestTrue(TEXT("表示しても、行動・号令・名簿は変わらない"), ActionAfter == Action && BlockAfter == BlockId && Rig.Units->GetOrderFor(3) == OrderBefore
		&& Fingerprint(Rig.Party->GetRoster()) == RosterBefore);
	Show->Set(Before, ECVF_SetByCode);
	Rig.Close(*this);
	return true;
}

// 15.06.02（DEC-345）：「ここへ行く」は、行ける人にだけ出し、行けない人数を知らせる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsOrderAcceptGoBlockedTest, "Evs.Game.Order.Acceptance.GoBlocked", EvsPartyAcceptance::Flags)
bool FEvsOrderAcceptGoBlockedTest::RunTest(const FString& Parameters)
{
	using namespace EvsPartyAcceptance;
	FPartyRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	UEvsGroundSubsystem* Ground = Rig.World->GetSubsystem<UEvsGroundSubsystem>();
	if (!TestNotNull(TEXT("地面"), Ground))
	{
		Rig.Close(*this);
		return false;
	}
	FString Message;
	auto Reset = [&]() { return Rig.GameMode->IssueOrderAll(EEvsPartyOrder::Follow, Message) && Rig.Units->GetPersonGoals().Num() == 0; };
	auto IsSent = [&Rig](int32 PersonId) { return Rig.Units->GetOrderFor(PersonId) == EEvsPartyOrder::Hold && Rig.Units->GetPersonGoals().Contains(PersonId); };
	auto IsLeft = [&Rig](int32 PersonId) { return Rig.Units->GetOrderFor(PersonId) == EEvsPartyOrder::Follow && !Rig.Units->GetPersonGoals().Contains(PersonId); };
	const FVector Point = Rig.Leader + FVector(1000.0, 0.0, 0.0);

	TestTrue(TEXT("全体を追従にしておく"), Reset());
	TestEqual(TEXT("何も無い所へは、選んだ 3 人とも行く"), Rig.GameMode->SendPersonsTo({ 2, 3, 4 }, Point, Message), 3);
	TestTrue(TEXT("3 人とも待機と行き先になる"), IsSent(2) && IsSent(3) && IsSent(4));
	TestFalse(FString::Printf(TEXT("全員行けるときは、行けない人数を出さない（%s）"), *Message), Message.Contains(TEXT("行けない")));

	// 2 人目の行き先だけが、倒木・大岩の列のそばになるように、列を置く（列から 1.2m 以内は歩けない）。
	const FVector2D Second = EvsMouseInput::GoalSpread(FVector2D(Point), 1);
	const double LineX = Second.X * 0.01 + 0.6;
	Ground->SetBarrierSegments({ FVector2D(LineX, Point.Y * 0.01 - 20.0), FVector2D(LineX, Point.Y * 0.01 + 20.0) });
	TestTrue(TEXT("追従へ戻す"), Reset());
	TestEqual(TEXT("1 人が行けないなら、2 人にだけ出す"), Rig.GameMode->SendPersonsTo({ 2, 3, 4 }, Point, Message), 2);
	TestTrue(TEXT("行ける 2 人は待機と行き先になる"), IsSent(2) && IsSent(4));
	TestTrue(TEXT("行けない人は、前の号令のまま"), IsLeft(3));
	FString Reason;
	TestTrue(TEXT("行けない所は、理由も分かる（ログに出す）"), !Rig.GameMode->CanStandAtGoal(FVector(Second, Point.Z), Point, &Reason) && !Reason.IsEmpty());
	TestTrue(FString::Printf(TEXT("行く人数と行けない人数が分かる（%s）"), *Message), Message.Contains(TEXT("2 人が")) && Message.Contains(TEXT("1 人は行けない")));

	// 全員が行けない所（列の上）。
	TestTrue(TEXT("追従へ戻す"), Reset());
	const FVector OnLine(LineX * 100.0, Point.Y, Point.Z);
	TestEqual(TEXT("1 人だけ選んで行けない所を指すと、出さない"), Rig.GameMode->SendPersonsTo({ 2 }, OnLine, Message), 0);
	TestTrue(FString::Printf(TEXT("行けないことを知らせ、号令は変わらない（%s）"), *Message), Message.Contains(TEXT("行けない")) && IsLeft(2));
	TestEqual(TEXT("主人公だけ・名簿にいない人だけなら、今までどおり断る"), Rig.GameMode->SendPersonsTo({ 1, 999 }, Point, Message), 0);
	TestTrue(FString::Printf(TEXT("理由は「仲間を選ぶ」（%s）"), *Message), Message.Contains(TEXT("仲間を選んで")));

	// 列が無くなれば、また行ける。
	Ground->SetBarrierSegments({});
	TestEqual(TEXT("列が無くなれば、行ける"), Rig.GameMode->SendPersonsTo({ 2 }, OnLine, Message), 1);
	TestEqual(TEXT("1 人のときの文"), Message, FString(TEXT("指した所へ行って待つ")));

	// 店や話す人のそば（1.2m）でも、重ならなければ行ける。
	FVector2D TalkerM;
	if (TestTrue(TEXT("話す人がいる"), Rig.GameMode->GetTalkerLocationM(TEXT("talker_a"), TalkerM)))
	{
		const FVector2D BesideCm(TalkerM.X * 100.0 + 120.0, TalkerM.Y * 100.0);
		TestEqual(TEXT("話す人のそばへ行ける"), Rig.GameMode->SendPersonsTo({ 2 }, FVector(BesideCm, Ground->GetGroundZ(BesideCm.X, BesideCm.Y)), Message), 1);
	}
	Rig.Close(*this);
	return true;
}

// 15.06.01（DEC-345）：選んでいる仲間が倒れる・去ると、選びから外れる。輪の相手がいなくなれば、輪も閉じる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsOrderAcceptSelectionDropTest, "Evs.Game.Order.Acceptance.SelectionDrop", EvsPartyAcceptance::Flags)
bool FEvsOrderAcceptSelectionDropTest::RunTest(const FString& Parameters)
{
	using namespace EvsPartyAcceptance;
	using FAccess = FEvsPlayerControllerTestAccess;
	FPartyRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AEvsPlayerController* Controller = Rig.World->SpawnActor<AEvsPlayerController>(AEvsPlayerController::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, Params);
	if (!TestNotNull(TEXT("操作役"), Controller))
	{
		Rig.Close(*this);
		return false;
	}
	FVector2D Center;
	bool bRemoved = false;
	FAccess::Select(*Controller, { 4, 2, 3 });
	FAccess::TickMouse(*Controller);
	TestTrue(TEXT("元気な仲間は、選んだ順のまま残る"), Controller->GetSelectedPersons() == TArray<int32>({ 4, 2, 3 }));
	TestTrue(TEXT("2 番の仲間が倒れる"), Rig.Party->MarkFallen(2, bRemoved));
	FAccess::TickMouse(*Controller);
	TestTrue(TEXT("倒れた人だけが、選びから外れる"), Controller->GetSelectedPersons() == TArray<int32>({ 4, 3 }));
	TestTrue(TEXT("生き返っても、勝手には選び直さない"), Rig.Party->SetMemberState(2, EEvsMemberState::Active));
	FAccess::TickMouse(*Controller);
	TestTrue(TEXT("選びはそのまま"), Controller->GetSelectedPersons() == TArray<int32>({ 4, 3 }));

	// 輪：1 人が去っても残りの人で開いたまま、全員いなくなれば閉じる。
	FAccess::OpenMouseRing(*Controller, { 4, 3 });
	TestTrue(TEXT("輪が開いている"), Controller->GetRingCenter(Center));
	FEvsPartyRoster Roster = Rig.Party->GetRoster();
	FString Error;
	TestTrue(TEXT("4 番の仲間が名簿から去る"), EvsParty::RemoveMember(Roster, 4, Error));
	Rig.Party->SetRoster(Roster);
	FAccess::TickMouse(*Controller);
	TestTrue(TEXT("残りの 1 人を選んだまま、輪は開いている"), Controller->GetSelectedPersons() == TArray<int32>({ 3 }) && Controller->GetRingCenter(Center));
	Rig.Party->MarkFallen(3, bRemoved);
	FAccess::TickMouse(*Controller);
	TestTrue(TEXT("最後の 1 人が倒れると、選びが空になり、輪も閉じる"), Controller->GetSelectedPersons().Num() == 0 && !Controller->GetRingCenter(Center));
	Rig.Close(*this);
	return true;
}

// ルーナとゼナ（DEC-489）：章と、名簿にいるかどうかで、立ち位置に出る・消える。話すと加わる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPartyTalkJoinTest, "Evs.Game.Party.Acceptance.TalkJoin", EvsPartyAcceptance::Flags)
bool FEvsPartyTalkJoinTest::RunTest(const FString& Parameters)
{
	using namespace EvsPartyAcceptance;
	FPartyRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	UEvsProgressSubsystem* Progress = Rig.World->GetGameInstance()->GetSubsystem<UEvsProgressSubsystem>();
	const int32 Luna = 10;
	const FEvsTalkerDef* Def = Rig.Master->Get().Scenario.Talkers.FindByPredicate([Luna](const FEvsTalkerDef& T) { return T.Person == Luna; });
	if (TestTrue(TEXT("ルーナは話せる人としている"), Def && Progress))
	{
		auto AtEight = [Progress]() { Progress->ChapterId = TEXT("ch08"); Progress->ChapterStep = 4; };
		AtEight();
		TestFalse(TEXT("もう仲間なら、神殿には立たない（古い記録でも二重に出ない）"), Rig.GameMode->IsTalkerPresent(*Def));
		Rig.GameMode->ResetForNewGame();
		TestFalse(TEXT("第 1 章では、神殿にまだいない"), Rig.GameMode->IsTalkerPresent(*Def));
		AtEight();
		TestTrue(TEXT("その章まで進むと、神殿に立つ"), Rig.GameMode->IsTalkerPresent(*Def));
		TestTrue(TEXT("加わると、神殿から消える"), Rig.GameMode->AddPeopleToRoster({ Luna }) == 1 && !Rig.GameMode->IsTalkerPresent(*Def));
	}
	Rig.Close(*this);
	return true;
}

#endif
