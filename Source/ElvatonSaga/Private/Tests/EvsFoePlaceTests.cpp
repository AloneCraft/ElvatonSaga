// 章の敵を、章の町とは別の町や、ダンジョンの中に出す試験（DEC-401）。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "EvsChapters.h"
#include "EvsDungeon.h"
#include "EvsDungeonPlacement.h"
#include "EvsGameFramework.h"
#include "EvsGameSubsystems.h"
#include "EvsUnitSubsystem.h"
#include "EvsWorldActors.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsFoePlace
{
	const EAutomationTestFlags Flags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
	const FName FoeId(TEXT("fp_foe"));
	const FName FoeFlag(TEXT("story.fp_foe"));
	const FVector2D TownAM(-600.0, -300.0);
	const FVector2D TownBM(-600.0, 600.0);

	FEvsChapterFoeDef Foe()
	{
		FEvsChapterFoeDef F;
		F.Id = FoeId;
		F.Unit = TEXT("ch08_zone");
		F.Flag = FoeFlag;
		F.Place = FVector2D(2.0, -2.0);
		return F;
	}

	FEvsChapterFoeDef DungeonFoe()
	{
		FEvsChapterFoeDef F = Foe();
		F.Dungeon = TEXT("fp_cave");
		F.Spot = TEXT("far");
		return F;
	}

	// 部屋 2 つの洞窟。奥（北）の部屋は東西 40m で、中に壁が無い。
	FEvsWorldDungeon Cave()
	{
		FEvsWorldDungeon D;
		D.Id = TEXT("DGN-000001");
		D.Key = TEXT("fp_cave");
		D.Name = TEXT("試験の洞窟");
		D.Kind = TEXT("cave");
		D.Tier = 1;
		D.Layout.Id = TEXT("fp_cave");
		D.Layout.Width = 7;
		D.Layout.Height = 5;
		D.Layout.CellM = 8.0;
		D.Layout.Rows = { TEXT("#######"), TEXT("#..X..#"), TEXT("###+###"), TEXT("#.....#"), TEXT("###E###") };
		EvsDungeon::PlaceEntranceAt(D.Layout, FVector2D(-300.0, 300.0));
		return D;
	}

	// 町 2 つと洞窟 1 つの世界。敵は第 1 章に足す（第 1 章の町は A）。
	struct FRig
	{
		FTestWorldWrapper Wrapper;
		UWorld* World = nullptr;
		AEvsGameMode* GameMode = nullptr;
		UEvsUnitSubsystem* Units = nullptr;
		UEvsProgressSubsystem* Progress = nullptr;
		UEvsPartySubsystem* Party = nullptr;
		FVector2D FarM = FVector2D::ZeroVector;

		bool Open(FAutomationTestBase& Test, const TArray<FEvsChapterFoeDef>& Foes)
		{
			if (Test.TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)))
			{
				World = Wrapper.GetTestWorld();
				UGameInstance* Instance = World->GetGameInstance();
				UEvsMasterDataSubsystem* Master = Instance ? Instance->GetSubsystem<UEvsMasterDataSubsystem>() : nullptr;
				AEvsWorldInfo* Info = World->SpawnActor<AEvsWorldInfo>();
				if (Test.TestTrue(TEXT("世界情報とマスターデータ"), Info && Master && Master->Get().Chapters.Chapters.Num() > 0))
				{
					FEvsChapterDef& Chapter = const_cast<FEvsMasterData&>(Master->Get()).Chapters.Chapters[0];
					Chapter.Town = TEXT("FP-TOWN-A");
					Chapter.Foes = Foes;
					Info->WorldId = Master->Get().Scenario.WorldId;
					for (const bool bSecond : { false, true })
					{
						FEvsTownAnchor Anchor;
						Anchor.TownId = bSecond ? TEXT("FP-TOWN-B") : TEXT("FP-TOWN-A");
						Anchor.Name = bSecond ? TEXT("試験の町乙") : TEXT("試験の町甲");
						Anchor.PlazaM = bSecond ? TownBM : TownAM;
						Anchor.RadiusM = 40.0;
						Info->Towns.Add(Anchor);
					}
					Info->StartTownId = TEXT("FP-TOWN-A");
					const FEvsWorldDungeon Dungeon = Cave();
					Info->Dungeons.Add(Dungeon);
					const bool bBegun = EvsTestParty::BeginPlayWithPair(Wrapper);
					GameMode = World->GetAuthGameMode<AEvsGameMode>();
					Units = World->GetSubsystem<UEvsUnitSubsystem>();
					Progress = Instance->GetSubsystem<UEvsProgressSubsystem>();
					Party = Instance->GetSubsystem<UEvsPartySubsystem>();
					if (Test.TestTrue(TEXT("ゲームが始まり、仕組みがそろう"), bBegun && GameMode && Units && Progress && Party)
						&& Test.TestTrue(TEXT("奥の部屋がある"), EvsDungeonPlacement::TalkerSpot(Dungeon.Layout, TEXT("far"), FarM)))
					{
						Progress->SetFlags({});
						Progress->ChapterId = Chapter.Id;
						Progress->ChapterStep = 0;
						GameMode->UpdateChapterFoes();
						return true;
					}
				}
			}
			Close(Test);
			return false;
		}
		void Close(FAutomationTestBase& Test)
		{
			Wrapper.ForwardErrorMessages(&Test);
			Wrapper.DestroyTestWorld(true);
		}
		int32 Unit(FName Id = FoeId) const { return GameMode->GetChapterFoeUnit(Id); }
		bool IsAt(FName Id, const FVector2D& AtM, double WithinCm = 1.0) const
		{
			FVector At;
			return Unit(Id) != 0 && Units->GetUnitLocation(Unit(Id), At) && FVector2D::Distance(FVector2D(At), AtM * 100.0) <= WithinCm;
		}
		void Tick()
		{
			Wrapper.TickTestWorld(0.1f);
			GameMode->UpdateChapterFoes();
		}
		// 逃げ場の動きが Mode になるまで進める（最大 Seconds 秒）。
		bool WaitMode(int32 Mode, double Seconds)
		{
			for (double T = 0.0; T < Seconds && GameMode->GetChapterFoeRefugeMode(FoeId) != Mode; T += 0.1)
			{
				Tick();
			}
			return GameMode->GetChapterFoeRefugeMode(FoeId) == Mode;
		}
		// 体力を最大の 4 割にする。
		bool Wound()
		{
			float Hp = 0.f, MaxHp = 0.f;
			return Units->GetUnitHealth(Unit(), Hp, MaxHp) && Units->SetUnitHealth(Unit(), MaxHp * 0.4f);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsFoePlaceValidateTest, "Evs.Game.FoePlace.Validate", EvsFoePlace::Flags)
bool FEvsFoePlaceValidateTest::RunTest(const FString& Parameters)
{
	auto Count = [](const FString& ChapterTown, const FEvsChapterFoeDef& F)
	{
		FEvsChapterDef Chapter;
		Chapter.Id = TEXT("c");
		Chapter.Title = TEXT("章");
		Chapter.Town = ChapterTown;
		FEvsChapterStepDef StepDef;
		StepDef.Goal = TEXT("進む");
		StepDef.Flags = { TEXT("story.a") };
		Chapter.Steps = { StepDef };
		Chapter.Foes = { F };
		FEvsChapterFile File;
		File.Chapters = { Chapter };
		TArray<FString> Errors;
		EvsChapter::Validate(File, {}, Errors);
		return Errors.Num();
	};
	const FString Town = TEXT("FP-TOWN-A");
	const FEvsChapterFoeDef Plain = EvsFoePlace::Foe();
	const FEvsChapterFoeDef Inside = EvsFoePlace::DungeonFoe();
	FEvsChapterFoeDef Other = Plain;
	Other.Town = TEXT("FP-TOWN-B");
	TestEqual(TEXT("新しい欄を書かない敵は通る"), Count(Town, Plain), 0);
	TestEqual(TEXT("章の町が無ければ断る"), Count(FString(), Plain), 1);
	TestTrue(TEXT("別の町・ダンジョンの敵は、章の町が無くても通る"), Count(FString(), Other) == 0 && Count(FString(), Inside) == 0);
	FEvsChapterFoeDef Both = Inside;
	Both.Town = TEXT("FP-TOWN-B");
	TestEqual(TEXT("町とダンジョンの両方は断る"), Count(Town, Both), 1);
	FEvsChapterFoeDef NoSpot = Inside;
	NoSpot.Spot = NAME_None;
	TestEqual(TEXT("ダンジョンの中の場所が無ければ断る"), Count(Town, NoSpot), 1);
	FEvsChapterFoeDef BadSpot = Inside;
	BadSpot.Spot = TEXT("roof");
	TestEqual(TEXT("知らない場所は断る"), Count(Town, BadSpot), 1);
	FEvsChapterFoeDef OnlySpot = Plain;
	OnlySpot.Spot = TEXT("far");
	TestEqual(TEXT("ダンジョンが無いのに場所があれば断る"), Count(Town, OnlySpot), 1);

	// ダンジョンの名前は、読み込みの検査が表と照らす。
	FEvsMasterData Data;
	TArray<FString> Errors;
	const FString Directory = UEvsMasterDataSubsystem::GetGameDataDirectory();
	if (TestTrue(TEXT("実データを読める"), Data.LoadFrom(Directory, Errors) && Data.DungeonPlanKeys.Num() > 0))
	{
		auto Unknown = [&](const FString& Key)
		{
			FEvsChapterFoeDef F = Inside;
			F.Dungeon = Key;
			Data.Chapters.Chapters.Last().Foes = { F };
			Data.LoadEvents(Directory);
			return Data.EventErrors.ContainsByPredicate([](const FEvsEventError& E) { return E.Message.Contains(TEXT("fp_foe")); });
		};
		const FString Real = *Data.DungeonPlanKeys.CreateConstIterator();
		TestTrue(TEXT("知らないダンジョンは断る"), Unknown(TEXT("fp_nowhere")));
		TestFalse(TEXT("表にあるダンジョンは通る"), Unknown(Real));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsFoePlaceTownTest, "Evs.Game.FoePlace.Town", EvsFoePlace::Flags)
bool FEvsFoePlaceTownTest::RunTest(const FString& Parameters)
{
	using namespace EvsFoePlace;
	auto Named = [](const TCHAR* Id, const TCHAR* Town, const TCHAR* Dungeon)
	{
		FEvsChapterFoeDef F = Foe();
		F.Id = Id;
		F.Flag = FName(*(FString(TEXT("story.")) + Id));
		F.Town = Town;
		F.Dungeon = Dungeon;
		F.Spot = *Dungeon ? FName(TEXT("far")) : NAME_None;
		return F;
	};
	FRig Rig;
	if (!Rig.Open(*this, { Named(TEXT("fp_a"), TEXT(""), TEXT("")), Named(TEXT("fp_b"), TEXT("FP-TOWN-B"), TEXT("")), Named(TEXT("fp_c"), TEXT("FP-TOWN-C"), TEXT("")), Named(TEXT("fp_d"), TEXT(""), TEXT("fp_none")) }))
	{
		return false;
	}
	TestTrue(TEXT("町を書かない敵は、章の町に出る"), Rig.IsAt(TEXT("fp_a"), TownAM + Foe().Place));
	TestTrue(TEXT("別の町の、決めた位置に出る"), Rig.IsAt(TEXT("fp_b"), TownBM + Foe().Place));
	Rig.Tick();
	TestEqual(TEXT("世界に無い町の敵は、章の町で代わりに出さない"), Rig.Unit(TEXT("fp_c")), 0);
	TestEqual(TEXT("世界に無いダンジョンの敵も出さない"), Rig.Unit(TEXT("fp_d")), 0);
	Rig.Close(*this);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsFoePlaceDungeonTest, "Evs.Game.FoePlace.Dungeon", EvsFoePlace::Flags)
bool FEvsFoePlaceDungeonTest::RunTest(const FString& Parameters)
{
	using namespace EvsFoePlace;
	FRig Rig;
	if (!Rig.Open(*this, { DungeonFoe() }))
	{
		return false;
	}
	TestTrue(TEXT("奥の部屋の中心から、決めたずれに出る"), Rig.IsAt(FoeId, Rig.FarM + Foe().Place));
	float Scale = 0.f;
	TestTrue(TEXT("受ける被害の倍率は、書いていなければ 1 のまま"), Rig.Units->GetUnitDamageTakenScale(Rig.Unit(), Scale) && Scale == 1.f);
	FEvsUnitDeath Death;
	Death.UnitId = Rig.Unit();
	Rig.Units->DespawnUnit(Death.UnitId);
	Rig.Units->OnUnitDied.Broadcast(Death);
	TestTrue(TEXT("倒すと印が立つ"), Rig.Progress->HasFlag(FoeFlag));
	for (int32 Index = 0; Index < 25; ++Index)
	{
		Rig.Tick();
	}
	TestEqual(TEXT("二度と出ない"), Rig.Unit(), 0);
	Rig.Close(*this);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsFoePlaceRefugeTest, "Evs.Game.FoePlace.Refuge", EvsFoePlace::Flags)
bool FEvsFoePlaceRefugeTest::RunTest(const FString& Parameters)
{
	using namespace EvsFoePlace;
	FEvsChapterFoeDef Beast = DungeonFoe();
	Beast.Refuge = FVector2D(0.0, -12.0);	// 奥の部屋の西の端
	Beast.RefugeBelow = 0.5;
	Beast.RefugeBlockM = 3.0;
	FRig Rig;
	if (!Rig.Open(*this, { Beast }))
	{
		return false;
	}
	const FVector2D RefugeM = Rig.FarM + Beast.Refuge;
	Rig.Tick();
	TestEqual(TEXT("元気な間は、逃げない"), Rig.GameMode->GetChapterFoeRefugeMode(FoeId), 0);
	TestTrue(TEXT("体力が半分を切ると、逃げ場へ走る"), Rig.Wound() && Rig.WaitMode(1, 1.0));
	TestTrue(TEXT("そのダンジョンの逃げ場に着く"), Rig.WaitMode(2, 10.0) && Rig.IsAt(FoeId, RefugeM, 150.0));
	TestTrue(TEXT("味方がいなければ、体力を取り戻す"), Rig.WaitMode(0, 15.0));
	float Hp = 0.f, MaxHp = 0.f;
	TestTrue(TEXT("体力は最大に戻る"), Rig.Units->GetUnitHealth(Rig.Unit(), Hp, MaxHp) && Hp >= MaxHp);
	TestFalse(TEXT("塞がれた印は、まだ無い"), Rig.Progress->HasFlag(EvsChapter::FoeBlockedFlag(Beast)));

	// 次に走れるまで待ってから、仲間を逃げ場に立たせる。
	for (int32 Index = 0; Index < 85; ++Index)
	{
		Rig.Tick();
	}
	int32 Ally = 0;
	for (const FEvsPartyMember& Member : Rig.Party->GetRoster().Members)
	{
		Ally = Ally != 0 || Member.Protagonist ? Ally : Rig.GameMode->FindCompanionUnitId(Member.PersonId);
	}
	if (TestTrue(TEXT("世界に仲間がいる"), Ally != 0) && TestTrue(TEXT("もう一度走り出す"), Rig.Wound() && Rig.WaitMode(1, 1.0)))
	{
		Rig.Units->SetUnitLocation(Ally, FVector(RefugeM * 100.0, 0.0));
		Rig.GameMode->UpdateChapterFoes();
		TestEqual(TEXT("3m 以内に味方がいると、戻れない"), Rig.GameMode->GetChapterFoeRefugeMode(FoeId), 0);
		TestTrue(TEXT("塞がれた印が立つ"), Rig.Progress->HasFlag(EvsChapter::FoeBlockedFlag(Beast)));
	}
	Rig.Close(*this);
	return true;
}

#endif
