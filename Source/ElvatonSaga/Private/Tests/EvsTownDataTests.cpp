// 町ごとの施設と品ぞろえ（GameData/towns.json。仕様書 実装仕様/世界の中身_レオンの時代の町.md の 2・4・5 章）の受入の試験。画面なし。
// 確かめるのは外から見える結果だけ：読み込みと検査の断り方・町のデータを使うか仮の場面の施設のままかの判定・品ぞろえが一覧どおりであること。
#include "Misc/AutomationTest.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsTownData.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsTownDataAcceptance
{
	const EAutomationTestFlags TnsFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	// 世界の町の目印を、町のデータの町から作る。bTagNames が真なら名前は「札 N」（いまの世界の仮の名前）、偽なら町の名前そのまま。
	TArray<EvsTownData::FTownRef> TnsWorldTowns(const FEvsTownFile& File, bool bTagNames)
	{
		TArray<EvsTownData::FTownRef> Out;
		for (const FEvsTownFacilityDef& Town : File.Towns)
		{
			EvsTownData::FTownRef Ref;
			Ref.Id = FName(*FString::Printf(TEXT("TWN-%06d"), 900 + Town.Tag));
			Ref.Name = bTagNames ? FString::Printf(TEXT("札 %d"), Town.Tag) : Town.Name;
			Ref.PlazaM = FVector2D(Town.Tag * 1000.0, 0.0);
			Out.Add(Ref);
		}
		return Out;
	}

	const FEvsServiceDef* TnsFind(const TArray<FEvsServiceDef>& Services, int32 Tag, const TCHAR* Suffix)
	{
		const FName Id(*FString::Printf(TEXT("town%d_%s"), Tag, Suffix));
		return Services.FindByPredicate([Id](const FEvsServiceDef& S) { return S.Id == Id; });
	}

	bool TnsStockIs(const FEvsServiceDef* Service, std::initializer_list<const TCHAR*> Expected)
	{
		if (!Service || Service->Items.Num() != static_cast<int32>(Expected.size()))
		{
			return false;
		}
		int32 Index = 0;
		for (const TCHAR* Id : Expected)
		{
			if (Service->Items[Index++] != FName(Id))
			{
				return false;
			}
		}
		return true;
	}

	bool TnsSells(const TArray<FEvsServiceDef>& Services, int32 Tag, const TCHAR* Suffix, const TCHAR* ItemId)
	{
		const FEvsServiceDef* Service = TnsFind(Services, Tag, Suffix);
		return Service && Service->Items.Contains(FName(ItemId));
	}

	bool TnsLoad(FEvsMasterData& Data, TArray<FString>& Errors)
	{
		return Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors);
	}

	bool TnsHasError(const TArray<FString>& Errors, const TCHAR* Part)
	{
		return Errors.ContainsByPredicate([Part](const FString& E) { return E.Contains(Part); });
	}
}

// 実際の towns.json が読め、検査を通る。町は 26（アッシュの村を足した）、施設の数は一覧（4 章）どおり。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTownDataLoadTest, "Evs.Game.TownData.Load", EvsTownDataAcceptance::TnsFlags)
bool FEvsTownDataLoadTest::RunTest(const FString& Parameters)
{
	using namespace EvsTownDataAcceptance;
	FEvsMasterData Data;
	TArray<FString> Errors;
	TestTrue(TEXT("実際のマスターデータが読める（towns.json の検査も通る）"), TnsLoad(Data, Errors));
	TestEqual(TEXT("読み込みの誤りは無い"), Errors.Num(), 0);
	TestEqual(TEXT("歩ける町は 28"), Data.Towns.Towns.Num(), 28);
	TestEqual(TEXT("マジックギルドの生き返らせは 1 人 50"), Data.Towns.GuildRevivePrice, 50);

	auto Count = [&Data](const TCHAR* Facility)
	{
		int32 Number = 0;
		for (const FEvsTownFacilityDef& Town : Data.Towns.Towns)
		{
			Number += Town.Facilities.Contains(Facility) ? 1 : 0;
		}
		return Number;
	};
	TestEqual(TEXT("宿は全 28 町"), Count(TEXT("Inn")), 28);
	TestEqual(TEXT("神殿と魂の保管所は 9 町"), Count(TEXT("SoulVault")), 9);
	TestEqual(TEXT("マジックギルドは 5 町"), Count(TEXT("Guild")), 5);
	TestEqual(TEXT("雇い場は 3 町"), Count(TEXT("Recruiter")), 3);
	TestEqual(TEXT("酒場は 7 町"), Count(TEXT("Tavern")), 7);
	for (const FEvsTownFacilityDef& Town : Data.Towns.Towns)
	{
		TestEqual(*FString::Printf(TEXT("%s の宿代は 50"), *Town.Name), Town.InnPrice, 50);
	}
	// 傭兵 32 人（人物 12〜43）は、雇い場で分ける（重ならず、全員がどこかにいる）。
	TSet<int32> Hirable;
	for (const FEvsTownFacilityDef& Town : Data.Towns.Towns)
	{
		Hirable.Append(Town.Recruits);
	}
	TestEqual(TEXT("傭兵 32 人が、重ならずに雇い場へ分けられている"), Hirable.Num(), 32);
	int32 AtTavern = 0;
	for (const FEvsTownFacilityDef& Town : Data.Towns.Towns)
	{
		AtTavern += Town.TavernRecruits.Num();
		Hirable.Append(Town.TavernRecruits);
	}
	TestTrue(TEXT("酒場で雇えるのは 1 人（DEC-415）で、合わせて 33 人"), AtTavern == 1 && Hirable.Num() == 33);
	return true;
}

// 検査：品の ID が無い・値段が 0 以下・宿代が負・同じ町が二度・知らない施設・施設の無い品ぞろえ・人物が無い、などを断る。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTownDataValidateTest, "Evs.Game.TownData.Validate", EvsTownDataAcceptance::TnsFlags)
bool FEvsTownDataValidateTest::RunTest(const FString& Parameters)
{
	using namespace EvsTownDataAcceptance;
	FEvsMasterData Data;
	TArray<FString> LoadErrors;
	if (!TestTrue(TEXT("実際のマスターデータが読める"), TnsLoad(Data, LoadErrors)))
	{
		return false;
	}
	auto Broken = [&Data](TFunctionRef<void(FEvsTownFile&)> Break, TArray<FString>& OutErrors)
	{
		FEvsTownFile File = Data.Towns;
		Break(File);
		return EvsTownData::Validate(File, Data.Items, Data.People, OutErrors);
	};
	TArray<FString> Errors;
	TestTrue(TEXT("壊す前は検査を通る"), EvsTownData::Validate(Data.Towns, Data.Items, Data.People, Errors) && Errors.Num() == 0);

	Errors.Reset();
	TestFalse(TEXT("items.json に無い品は断る"), Broken([](FEvsTownFile& F) { F.Towns[2].ItemShop.Add(TEXT("no_such_item")); }, Errors));
	TestTrue(TEXT("断りの文が、町と品の ID を示す"), TnsHasError(Errors, TEXT("no_such_item")) && TnsHasError(Errors, *Data.Towns.Towns[2].Name));

	Errors.Reset();
	TestFalse(TEXT("値段が 0 の品（売らない巻物）は断る"), Broken([](FEvsTownFile& F) { F.Towns[2].ItemShop.Add(TEXT("scroll_typhoon")); }, Errors));
	TestTrue(TEXT("断りの文が、品の ID と 0 以下を示す"), TnsHasError(Errors, TEXT("scroll_typhoon")) && TnsHasError(Errors, TEXT("0 以下")));

	Errors.Reset();
	TestFalse(TEXT("宿代が負なら断る"), Broken([](FEvsTownFile& F) { F.Towns[0].InnPrice = -1; }, Errors));
	TestTrue(TEXT("断りの文が、宿代を示す"), TnsHasError(Errors, TEXT("宿代")));

	Errors.Reset();
	TestFalse(TEXT("ギルドの生き返らせの値段が負なら断る"), Broken([](FEvsTownFile& F) { F.GuildRevivePrice = -5; }, Errors));

	Errors.Reset();
	TestFalse(TEXT("札の番号が重なれば断る"), Broken([](FEvsTownFile& F) { F.Towns[1].Tag = F.Towns[0].Tag; }, Errors));

	Errors.Reset();
	TestFalse(TEXT("町の名前が重なれば断る"), Broken([](FEvsTownFile& F) { F.Towns[1].Name = F.Towns[0].Name; }, Errors));

	Errors.Reset();
	TestFalse(TEXT("知らない施設の名前は断る"), Broken([](FEvsTownFile& F) { F.Towns[0].Facilities.Add(TEXT("Casino")); }, Errors));

	Errors.Reset();
	TestFalse(TEXT("道具屋があるのに品が空なら断る"), Broken([](FEvsTownFile& F) { F.Towns[0].ItemShop.Reset(); }, Errors));

	Errors.Reset();
	TestFalse(TEXT("武器屋の無い町に武器屋の品があれば断る"), Broken([](FEvsTownFile& F) { F.Towns[0].WeaponShop.Add(TEXT("eq_tanken")); }, Errors));

	Errors.Reset();
	TestFalse(TEXT("同じ品が二度あれば断る"), Broken([](FEvsTownFile& F) { const FName First = F.Towns[0].ItemShop[0]; F.Towns[0].ItemShop.Add(First); }, Errors));

	Errors.Reset();
	TestFalse(TEXT("雇い場の人物が people.json に無ければ断る"), Broken([](FEvsTownFile& F) { F.Towns[0].Recruits.Add(99999); }, Errors));
	TestTrue(TEXT("断りの文が、人物の番号を示す"), TnsHasError(Errors, TEXT("99999")));

	Errors.Reset();
	TestFalse(TEXT("主人公（人物 1）は雇えない"), Broken([](FEvsTownFile& F) { F.Towns[0].Recruits.Add(1); }, Errors));

	Errors.Reset();
	TestFalse(TEXT("同じ人物が 2 つの雇い場にいれば断る"), Broken([](FEvsTownFile& F)
	{
		const FEvsTownFacilityDef* Other = F.Towns.FindByPredicate([](const FEvsTownFacilityDef& T) { return T.Recruits.Num() > 0 && T.Tag != 30; });
		F.Towns[0].Recruits.Add(Other->Recruits[0]);
	}, Errors));

	Errors.Reset();
	TestFalse(TEXT("雇い場の施設が無いのに雇える人がいれば断る"), Broken([](FEvsTownFile& F) { F.Towns[1].Recruits.Add(40); }, Errors));
	return true;
}

// 町のデータを使うか、仮の場面の施設のままか。世界の町の名前が「札 N」のままでも、原作の名前に直したあとでも照合できる。
// 広場の施設の置き方：酒場・桟橋を足しても、前からの施設の場所は変わらない（広場に立つ人と重ならないように）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTownDataRingTest, "Evs.Game.TownData.Ring", EvsTownDataAcceptance::TnsFlags)
bool FEvsTownDataRingTest::RunTest(const FString& Parameters)
{
	using namespace EvsTownDataAcceptance;
	FEvsMasterData Data;
	TArray<FString> LoadErrors;
	if (!TestTrue(TEXT("実際のマスターデータが読める"), TnsLoad(Data, LoadErrors)))
	{
		return false;
	}
	FEvsTownFile Before = Data.Towns;
	for (FEvsTownFacilityDef& Town : Before.Towns)
	{
		Town.Facilities.Remove(TEXT("Tavern"));
		Town.Facilities.Remove(TEXT("Pier"));
	}
	const TArray<EvsTownData::FTownRef> World = TnsWorldTowns(Data.Towns, false);
	const TArray<FEvsServiceDef> Now = EvsTownData::Build(Data.Towns, World, NAME_None, {}).Services;
	const TArray<FEvsServiceDef> Old = EvsTownData::Build(Before, World, NAME_None, {}).Services;
	TestTrue(TEXT("酒場と桟橋の分だけ、施設が多い"), Now.Num() > Old.Num() && Old.Num() > 0);
	for (const FEvsServiceDef& Was : Old)
	{
		const FEvsServiceDef* Is = Now.FindByPredicate([&Was](const FEvsServiceDef& S) { return S.Id == Was.Id; });
		TestTrue(FString::Printf(TEXT("%s の場所は変わらない"), *Was.Name), Is && Is->Location.Equals(Was.Location, 0.01));
	}
	for (int32 A = 0; A < Now.Num(); ++A)
	{
		for (int32 B = A + 1; B < Now.Num(); ++B)
		{
			if (Now[A].Town == Now[B].Town && Now[A].Kind != EEvsServiceKind::Inn && Now[B].Kind != EEvsServiceKind::Inn)
			{
				const double Gap = FVector2D::Distance(FVector2D(Now[A].Location), FVector2D(Now[B].Location));
				TestTrue(FString::Printf(TEXT("%s と %s は 3m より離れている（%.1f m）"), *Now[A].Name, *Now[B].Name, Gap), Gap > 3.0);
			}
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTownDataChoiceTest, "Evs.Game.TownData.Choice", EvsTownDataAcceptance::TnsFlags)
bool FEvsTownDataChoiceTest::RunTest(const FString& Parameters)
{
	using namespace EvsTownDataAcceptance;
	FEvsMasterData Data;
	TArray<FString> LoadErrors;
	if (!TestTrue(TEXT("実際のマスターデータが読める"), TnsLoad(Data, LoadErrors)))
	{
		return false;
	}
	const TArray<FEvsServiceDef>& Scenario = Data.Scenario.Services;
	TestTrue(TEXT("仮の場面には、仮の店・宿・雇い場・ギルド・保管所がある"), Scenario.Num() == 5);
	const FName StartTown(TEXT("TWN-000930"));	// 札 30 サイナス城下（試験用の ID）

	// (1) 世界の町が 1 つも町のデータに合わない（試験の小さな世界・いまの T1 など）：仮の場面の施設をそのまま使う。
	{
		TArray<EvsTownData::FTownRef> Other;
		EvsTownData::FTownRef Ref;
		Ref.Id = TEXT("TWN-000001");
		Ref.Name = TEXT("どこかの町");
		Other.Add(Ref);
		const EvsTownData::FBuildResult Result = EvsTownData::Build(Data.Towns, Other, TEXT("TWN-000001"), Scenario);
		TestFalse(TEXT("合う町が無ければ、町のデータを使わない"), Result.bUseTownData);
		TestEqual(TEXT("仮の場面の施設がそのまま残る"), Result.Services.Num(), Scenario.Num());
		TestTrue(TEXT("仮の場面の店は、仮の店（shop_a）のまま"), Result.Services.ContainsByPredicate([](const FEvsServiceDef& S) { return S.Id == TEXT("shop_a"); }));
		TestEqual(TEXT("別の世界なので、町ごとの警告は出さない"), Result.Warnings.Num(), 0);
		TestTrue(TEXT("合う町が無いことを知らせの文で伝える"), Result.Summary.Contains(TEXT("合ったものが無い")));
		TestEqual(TEXT("合った町は 0"), Result.MatchedTowns, 0);
		TestTrue(TEXT("どちらを使ったかの文が、仮の場面と言っている"), Result.Summary.Contains(TEXT("仮の場面")));
		const EvsTownData::FBuildResult None = EvsTownData::Build(Data.Towns, TArray<EvsTownData::FTownRef>(), TEXT("TWN-000001"), Scenario);
		TestFalse(TEXT("世界に町が 1 つも無くても、町のデータは使わない"), None.bUseTownData);
		FEvsTownFile Empty;
		TestFalse(TEXT("町のデータが空なら使わない"), EvsTownData::Build(Empty, TnsWorldTowns(Data.Towns, true), StartTown, Scenario).bUseTownData);
	}

	// (2) 名前を付ける前の世界（町の名前が「札 N」のまま）では、町のデータを使わず、仮の場面の施設のまま（2026-12-07）。
	{
		const EvsTownData::FBuildResult Result = EvsTownData::Build(Data.Towns, TnsWorldTowns(Data.Towns, true), StartTown, Scenario);
		TestFalse(TEXT("名前が「札 N」の世界では、町のデータを使わない"), Result.bUseTownData);
		TestEqual(TEXT("名前が「札 N」の世界では、仮の場面の施設がそのまま残る"), Result.Services.Num(), Scenario.Num());
	}

	// (2-2) 世界の町に名前が付いている：全 28 町が合い、仮の場面の施設は使わない。
	for (const bool bTagNames : { false })
	{
		const FString Label = bTagNames ? TEXT("名前が「札 N」") : TEXT("名前が原作の名前");
		const EvsTownData::FBuildResult Result = EvsTownData::Build(Data.Towns, TnsWorldTowns(Data.Towns, bTagNames), StartTown, Scenario);
		TestTrue(*(Label + TEXT("：町のデータを使う")), Result.bUseTownData);
		TestEqual(*(Label + TEXT("：28 町が合う")), Result.MatchedTowns, 28);
		TestEqual(*(Label + TEXT("：飛ばした町は 0")), Result.SkippedTowns, 0);
		TestEqual(*(Label + TEXT("：警告は無い")), Result.Warnings.Num(), 0);
		TestFalse(*(Label + TEXT("：仮の店（shop_a）は出さない")), Result.Services.ContainsByPredicate([](const FEvsServiceDef& S) { return S.Id == TEXT("shop_a") || S.Id == TEXT("inn_a") || S.Id == TEXT("recruit_a"); }));
		TestFalse(*(Label + TEXT("：始めの町に町のデータがあるので、仮の始めの町の施設も残さない")), Result.bKeptStartPlaceholders || Result.Services.ContainsByPredicate([](const FEvsServiceDef& S) { return S.Id == TEXT("vault_a") || S.Id == TEXT("guild_a"); }));
		TestTrue(*(Label + TEXT("：どちらを使ったかの文が、町のデータと言っている")), Result.Summary.Contains(TEXT("towns.json")));
		TestEqual(*(Label + TEXT("：療養所 1・小さな神殿 2 は、まだ出さない")), Result.NotBuiltFacilities, 3);

		// 作った施設は、既存の店・宿・雇い場の検査（ただで買えない・人物がいる・ID が重ならない）を通る。
		TArray<FString> StockErrors;
		TestTrue(*(Label + TEXT("：作った施設が施設の検査を通る")), EvsServices::ValidateStock(Result.Services, Data.Items, Data.People, StockErrors) && StockErrors.Num() == 0);
		// どの施設も、町の ID・広場からのずれを持つ（町のデータから作った印）。
		bool bAllAtTown = true;
		for (const FEvsServiceDef& Service : Result.Services)
		{
			bAllAtTown = bAllAtTown && Service.AtTown && !Service.Town.IsNone();
		}
		TestTrue(*(Label + TEXT("：どの施設も町の広場からのずれで置く")), bAllAtTown);
	}

	// (3) 一部の町だけ合わない（世界に足していない町など）：警告を出して飛ばし、合った町の分だけ出す。
	{
		TArray<EvsTownData::FTownRef> World = TnsWorldTowns(Data.Towns, false);
		World.RemoveAll([](const EvsTownData::FTownRef& T) { return T.Name == TEXT("ドルフ") || T.Name == TEXT("ヴォルタ"); });
		const EvsTownData::FBuildResult Result = EvsTownData::Build(Data.Towns, World, StartTown, Scenario);
		TestTrue(TEXT("一部が合わなくても、町のデータを使う"), Result.bUseTownData);
		TestEqual(TEXT("合った町は 26（28 町から 2 町を除く）"), Result.MatchedTowns, 26);
		TestEqual(TEXT("飛ばした町は 2"), Result.SkippedTowns, 2);
		TestEqual(TEXT("飛ばした町ごとに警告が 1 つ"), Result.Warnings.Num(), 2);
		TestTrue(TEXT("警告が町の名前を示す"), TnsHasError(Result.Warnings, TEXT("ドルフ")) && TnsHasError(Result.Warnings, TEXT("ヴォルタ")));
		TestTrue(TEXT("飛ばした町の施設は出さない"), TnsFind(Result.Services, 48, TEXT("inn")) == nullptr && TnsFind(Result.Services, 22, TEXT("item")) == nullptr);
		TestTrue(TEXT("合った町の施設は出る"), TnsFind(Result.Services, 27, TEXT("weapon")) != nullptr);
	}

	// (4) 始めの町（札 30）に町のデータが合わない：仮の場面の「始めの町に置く施設」（保管所・ギルド）だけ残し、始めの町に何も出ないのを避ける。
	{
		TArray<EvsTownData::FTownRef> World = TnsWorldTowns(Data.Towns, false);
		World.RemoveAll([](const EvsTownData::FTownRef& T) { return T.Name == TEXT("サイナス城下"); });
		const EvsTownData::FBuildResult Result = EvsTownData::Build(Data.Towns, World, StartTown, Scenario);
		TestTrue(TEXT("町のデータを使う"), Result.bUseTownData);
		TestTrue(TEXT("始めの町の仮の施設（保管所・ギルド）を残す"), Result.bKeptStartPlaceholders
			&& Result.Services.ContainsByPredicate([](const FEvsServiceDef& S) { return S.Id == TEXT("vault_a") && S.AtStartTown; })
			&& Result.Services.ContainsByPredicate([](const FEvsServiceDef& S) { return S.Id == TEXT("guild_a") && S.AtStartTown; }));
		TestFalse(TEXT("残すのは始めの町の施設だけ（仮の店・宿・雇い場は出さない）"), Result.Services.ContainsByPredicate([](const FEvsServiceDef& S) { return S.Id == TEXT("shop_a") || S.Id == TEXT("inn_a") || S.Id == TEXT("recruit_a"); }));
	}

	// (5) 照合の規則：名前が同じか「札 N」。空白は無視する。町の名前が先、札の番号は後。
	{
		const FEvsTownFacilityDef& Morto = Data.Towns.Towns[2];
		TestEqual(TEXT("三つ目の町はモルト（札 27。2026-12-16 にケルダと名前を入れ替えた）"), Morto.Name, FString(TEXT("モルト")));
		TestTrue(TEXT("名前が同じなら合う"), EvsTownData::NameMatches(Morto, TEXT("モルト")));
		TestTrue(TEXT("空白を除いて名前が同じなら合う"), EvsTownData::NameMatches(Morto, TEXT("モ ルト")));
		TestFalse(TEXT("「札 27」（名前を付ける前の世界のしるし）では合わない"), EvsTownData::NameMatches(Morto, TEXT("札 27")));
		TestFalse(TEXT("別の町の名前は合わない"), EvsTownData::NameMatches(Morto, TEXT("ケルダ")));
		TestFalse(TEXT("空の名前は合わない"), EvsTownData::NameMatches(Morto, TEXT("")));
		// 名前が原作の名前に直った世界でも、札の番号の町が別の町の名前を取っていなければ合う。名前の町が先に取られる。
		TArray<EvsTownData::FTownRef> World;
		EvsTownData::FTownRef ByName;
		ByName.Id = TEXT("TWN-A");
		ByName.Name = TEXT("モルト");
		EvsTownData::FTownRef ByTag;
		ByTag.Id = TEXT("TWN-B");
		ByTag.Name = TEXT("札 27");
		World.Add(ByTag);
		World.Add(ByName);
		FEvsTownFile One;
		One.Towns.Add(Morto);
		const EvsTownData::FBuildResult Result = EvsTownData::Build(One, World, TEXT("TWN-A"), Scenario);
		const FEvsServiceDef* MortoInn = TnsFind(Result.Services, 27, TEXT("inn"));
		TestTrue(TEXT("名前の町が先に取られる（宿は名前の町 TWN-A のもの）"), MortoInn && MortoInn->Town == FName(TEXT("TWN-A")));
	}

	// (6) 置き場所：宿は宿の扉の外へ、ほかは広場の中心のまわりの円に重ならずに置く。
	{
		TArray<EvsTownData::FTownRef> World = TnsWorldTowns(Data.Towns, false);
		const int32 GalleriaIndex = Data.Towns.Towns.IndexOfByPredicate([](const FEvsTownFacilityDef& T) { return T.Tag == 8; });
		World[GalleriaIndex].InnDoorsM.Add(World[GalleriaIndex].PlazaM + FVector2D(20.0, 5.0));
		const EvsTownData::FBuildResult Result = EvsTownData::Build(Data.Towns, World, StartTown, Scenario);
		const FEvsServiceDef* Inn = TnsFind(Result.Services, 8, TEXT("inn"));
		TestTrue(TEXT("宿の扉があれば、宿はその外（広場の中心から (20, 5)）"), Inn && Inn->Location.Equals(FVector2D(20.0, 5.0), 0.01));
		TArray<FVector2D> Places;
		for (const FEvsServiceDef& Service : Result.Services)
		{
			if (Service.Town == World[GalleriaIndex].Id && Service.Id != Inn->Id)
			{
				Places.Add(Service.Location);
			}
		}
		bool bApart = Places.Num() >= 5;
		for (int32 A = 0; A < Places.Num(); ++A)
		{
			bApart = bApart && FMath::IsNearlyEqual(Places[A].Size(), 10.0, 0.01);
			for (int32 B = A + 1; B < Places.Num(); ++B)
			{
				bApart = bApart && FVector2D::Distance(Places[A], Places[B]) > 4.0;
			}
		}
		TestTrue(TEXT("ほかの施設は、広場の中心から 10m の円に、互いに 4m より離して置く"), bApart);
	}

	// (7) atDoors の町（アルデラ。DEC-483）：武器屋・道具屋は店の扉の外へ（facilities に書いた順）、保管所は館の扉の外へ置く。扉が無い世界では、広場のまわりに置く。
	{
		TArray<EvsTownData::FTownRef> World = TnsWorldTowns(Data.Towns, false);
		const int32 Index = Data.Towns.Towns.IndexOfByPredicate([](const FEvsTownFacilityDef& T) { return T.Tag == 60; });
		if (TestTrue(TEXT("アルデラは atDoors"), Index != INDEX_NONE && Data.Towns.Towns[Index].AtDoors))
		{
			const FEvsServiceDef* Ring = nullptr;
			const EvsTownData::FBuildResult NoDoors = EvsTownData::Build(Data.Towns, World, StartTown, Scenario);
			Ring = TnsFind(NoDoors.Services, 60, TEXT("weapon"));
			TestTrue(TEXT("扉が無い世界では、武器屋は広場から 10m の円に置く"), Ring && FMath::IsNearlyEqual(Ring->Location.Size(), 10.0, 0.01));
			const FVector2D Plaza = World[Index].PlazaM;
			World[Index].ShopDoorsM = { Plaza + FVector2D(90.0, -80.0), Plaza + FVector2D(80.0, -40.0) };
			World[Index].HallDoorsM = { Plaza + FVector2D(-8.0, -24.0) };
			const EvsTownData::FBuildResult Result = EvsTownData::Build(Data.Towns, World, StartTown, Scenario);
			auto At = [&Result](const TCHAR* Suffix, const FVector2D& Want)
			{
				const FEvsServiceDef* Service = TnsFind(Result.Services, 60, Suffix);
				return Service && Service->Location.Equals(Want, 0.01);
			};
			TestTrue(TEXT("武器屋は 1 つ目の店の扉の外"), At(TEXT("weapon"), FVector2D(90.0, -80.0)));
			TestTrue(TEXT("道具屋は 2 つ目の店の扉の外"), At(TEXT("item"), FVector2D(80.0, -40.0)));
			TestTrue(TEXT("保管所は館の扉の外"), At(TEXT("vault"), FVector2D(-8.0, -24.0)));
		}
		const int32 Morto = Data.Towns.Towns.IndexOfByPredicate([](const FEvsTownFacilityDef& T) { return T.Tag == 27; });
		World[Morto].ShopDoorsM = { World[Morto].PlazaM + FVector2D(30.0, 0.0) };
		const EvsTownData::FBuildResult Plain = EvsTownData::Build(Data.Towns, World, StartTown, Scenario);
		const FEvsServiceDef* MortoShop = TnsFind(Plain.Services, 27, TEXT("item"));
		TestTrue(TEXT("atDoors でない町は、店の扉があっても広場のまわりのまま"), MortoShop && FMath::IsNearlyEqual(MortoShop->Location.Size(), 10.0, 0.01));
	}
	return true;
}

// 品ぞろえが一覧どおり（5 章）：武器屋の型・道具屋・ギルドの売店・巻物・オケアノスの品・宿代・雇い場。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTownDataStockTest, "Evs.Game.TownData.Stock", EvsTownDataAcceptance::TnsFlags)
bool FEvsTownDataStockTest::RunTest(const FString& Parameters)
{
	using namespace EvsTownDataAcceptance;
	FEvsMasterData Data;
	TArray<FString> LoadErrors;
	if (!TestTrue(TEXT("実際のマスターデータが読める"), TnsLoad(Data, LoadErrors)))
	{
		return false;
	}
	const TArray<FEvsServiceDef> S = EvsTownData::Build(Data.Towns, TnsWorldTowns(Data.Towns, false), TEXT("TWN-000930"), Data.Scenario.Services).Services;

	// 武器屋の型（5-1）。
	TestTrue(TEXT("モルトの武器屋は型 A（原作の 8 品）"), TnsStockIs(TnsFind(S, 27, TEXT("weapon")),
		{ TEXT("eq_tanken"), TEXT("eq_leather_knife"), TEXT("eq_ki_yumi"), TEXT("eq_nuno_fuku"), TEXT("eq_kawa_yoroi"), TEXT("eq_kawa_kabuto"), TEXT("eq_setomono_tate"), TEXT("eq_ki_tate") }));
	const std::initializer_list<const TCHAR*> TypeB = { TEXT("eq_leather_knife"), TEXT("eq_ki_yumi"), TEXT("eq_kawa_yoroi"), TEXT("eq_kawa_kabuto"), TEXT("eq_ki_tate"),
		TEXT("eq_glass_tsue"), TEXT("eq_madou_boushi"), TEXT("eq_tetsu_yumi"), TEXT("eq_tetsu_kabuto"), TEXT("eq_tetsu_tate") };
	for (const int32 Tag : { 29, 48, 14 })
	{
		TestTrue(*FString::Printf(TEXT("札 %d の武器屋は型 B"), Tag), TnsStockIs(TnsFind(S, Tag, TEXT("weapon")), TypeB));
	}
	const std::initializer_list<const TCHAR*> TypeC = { TEXT("eq_tetsu_tsurugi"), TEXT("eq_tetsu_yumi"), TEXT("eq_tetsu_yoroi"), TEXT("eq_tetsu_kabuto"), TEXT("eq_tetsu_tate"),
		TEXT("eq_glass_tsue"), TEXT("eq_madou_manto"), TEXT("eq_madou_boushi") };
	for (const int32 Tag : { 15, 20 })
	{
		TestTrue(*FString::Printf(TEXT("札 %d の武器屋は型 C"), Tag), TnsStockIs(TnsFind(S, Tag, TEXT("weapon")), TypeC));
	}
	// 鋼の 2 品は、レオルトに火を渡したあとに並ぶ（DEC-397(4)）。
	TestTrue(TEXT("オルファンの武器屋の初めの品は、型 C＋水晶のつえ・かたな"), TnsStockIs(TnsFind(S, 9, TEXT("weapon")),
		{ TEXT("eq_tetsu_tsurugi"), TEXT("eq_tetsu_yumi"), TEXT("eq_tetsu_yoroi"), TEXT("eq_tetsu_kabuto"), TEXT("eq_tetsu_tate"), TEXT("eq_glass_tsue"), TEXT("eq_madou_manto"), TEXT("eq_madou_boushi"),
		  TEXT("eq_suisho_tsue"), TEXT("eq_katana") }));
	const FEvsServiceDef* Orphan = TnsFind(S, 9, TEXT("weapon"));
	TestTrue(TEXT("オルファンの武器屋に、あとから鋼の 2 品が並ぶ"), Orphan && Orphan->AfterFlag == FName(TEXT("story.fate_steel"))
		&& Orphan->AfterItems == TArray<FName>({ FName(TEXT("eq_hagane_tsurugi")), FName(TEXT("eq_hagane_tate")) }));
	TestTrue(TEXT("ほかの施設に、あとから並ぶ品は無い"), !S.ContainsByPredicate([](const FEvsServiceDef& X) { return X.Id != FName(TEXT("town9_weapon")) && (!X.AfterFlag.IsNone() || X.AfterItems.Num() > 0); }));
	const std::initializer_list<const TCHAR*> TypeE = { TEXT("eq_hagane_tsurugi"), TEXT("eq_hagane_yumi"), TEXT("eq_hagane_yoroi"), TEXT("eq_hagane_kabuto"), TEXT("eq_hagane_tate"),
		TEXT("eq_suisho_tsue"), TEXT("eq_madou_manto"), TEXT("eq_seinaru_manto") };
	for (const int32 Tag : { 35, 3, 8 })
	{
		TestTrue(*FString::Printf(TEXT("札 %d の武器屋は型 E"), Tag), TnsStockIs(TnsFind(S, Tag, TEXT("weapon")), TypeE));
	}
	TestTrue(TEXT("ゾラの武器屋は型 F"), TnsStockIs(TnsFind(S, 45, TEXT("weapon")),
		{ TEXT("eq_hagane_tsurugi"), TEXT("eq_hagane_yoroi"), TEXT("eq_hagane_kabuto"), TEXT("eq_hagane_tate"), TEXT("eq_suisho_tsue"), TEXT("eq_seinaru_manto"), TEXT("eq_sword"), TEXT("eq_ruby_tsue") }));
	TestTrue(TEXT("サーラの武器屋は型サ（サーラの装備・まほうの装備・シルバーメイル）"), TnsStockIs(TnsFind(S, 6, TEXT("weapon")),
		{ TEXT("eq_saara_tsurugi"), TEXT("eq_saara_yoroi"), TEXT("eq_saara_kabuto"), TEXT("eq_saara_tate"), TEXT("eq_mahou_manto"), TEXT("eq_mahou_fuudo"), TEXT("eq_mahou_tate"), TEXT("eq_silver_mail") }));
	TestTrue(TEXT("オケアノスの武器屋はトライデントとウロコのよろい"), TnsStockIs(TnsFind(S, 56, TEXT("weapon")), { TEXT("eq_trident"), TEXT("eq_uroko_yoroi") }));
	TestTrue(TEXT("サイナス城下に武器屋は置かない（決定）"), TnsFind(S, 30, TEXT("weapon")) == nullptr);
	TestTrue(TEXT("かたなはオルファンとアルデラ（DEC-363(3)）だけ"), TnsSells(S, 9, TEXT("weapon"), TEXT("eq_katana")) && TnsSells(S, 60, TEXT("weapon"), TEXT("eq_katana"))
		&& !S.ContainsByPredicate([](const FEvsServiceDef& X) { return !(X.Id == TEXT("town9_weapon")) && !(X.Id == TEXT("town60_weapon")) && X.Items.Contains(FName(TEXT("eq_katana"))); }));
	// 値段 0 の品（レオン・ひかり・ゆうしゃ・グラの装備・いかずちのつえ）はどの店にも無い。
	bool bNoLegend = true;
	for (const FEvsServiceDef& Service : S)
	{
		for (const FName Id : Service.Items)
		{
			bNoLegend = bNoLegend && !Id.ToString().StartsWith(TEXT("eq_leon_")) && !Id.ToString().StartsWith(TEXT("eq_hikari_")) && !Id.ToString().StartsWith(TEXT("eq_yuusha_"))
				&& !Id.ToString().StartsWith(TEXT("eq_gura_")) && Id != FName(TEXT("eq_ikazuchi_tsue"));
		}
	}
	TestTrue(TEXT("伝説の装備・いかずちのつえは売らない"), bNoLegend);

	// 道具屋（5-2）。
	for (const FEvsTownFacilityDef& Town : Data.Towns.Towns)
	{
		if (!Town.Facilities.Contains(TEXT("ItemShop")))
		{
			continue;
		}
		const int32 Tag = Town.Tag;
		const FString Name = Town.Name;
		TestTrue(*FString::Printf(TEXT("%s の道具屋は がんやく・どくけし・アダンのみ を売る"), *Name),
			TnsSells(S, Tag, TEXT("item"), TEXT("potion")) && TnsSells(S, Tag, TEXT("item"), TEXT("antidote")) && TnsSells(S, Tag, TEXT("item"), TEXT("ball_adan")));
		TestEqual(*FString::Printf(TEXT("%s：カギは札 30 を除く道具屋で売る"), *Name), TnsSells(S, Tag, TEXT("item"), TEXT("tool_kagi")), Tag != 30);
		TestEqual(*FString::Printf(TEXT("%s：かぜのふえは神殿のある町だけ（アルデラの品には無い。DEC-363(3)）"), *Name), TnsSells(S, Tag, TEXT("item"), TEXT("tool_kaze_no_fue")), Town.Facilities.Contains(TEXT("SoulVault")) && Tag != 60);
		TestEqual(*FString::Printf(TEXT("%s：クコの水は札 21 だけ"), *Name), TnsSells(S, Tag, TEXT("item"), TEXT("kuko_water")), Tag == 21);
		TestEqual(*FString::Printf(TEXT("%s：しおかぜのふえはオケアノスだけ"), *Name), TnsSells(S, Tag, TEXT("item"), TEXT("tool_shiokaze_no_fue")), Tag == 56);
		TestEqual(*FString::Printf(TEXT("%s：けむりだまを売るのはアルデラだけ（DEC-363(3)）"), *Name), TnsSells(S, Tag, TEXT("item"), TEXT("ball_kemuri")), Tag == 60);
	}
	const TSet<int32> Seaside = { 25, 14, 18, 56, 44, 48 };
	const TSet<int32> South = { 45, 39, 54, 60 };
	for (const FEvsTownFacilityDef& Town : Data.Towns.Towns)
	{
		if (Town.Facilities.Contains(TEXT("ItemShop")))
		{
			TestEqual(*FString::Printf(TEXT("%s：いのりのわは海ぞいの町だけ"), *Town.Name), TnsSells(S, Town.Tag, TEXT("item"), TEXT("tool_inori_no_wa")), Seaside.Contains(Town.Tag));
			TestEqual(*FString::Printf(TEXT("%s：ボアのたねは南の町だけ"), *Town.Name), TnsSells(S, Town.Tag, TEXT("item"), TEXT("ball_boa")), South.Contains(Town.Tag));
		}
	}
	TestTrue(TEXT("道具屋は、道具屋のある町（25 町。アッシュの村とラバン城とアルデラを足した）の分だけ出る（カリュオンは町のデータに無く、アイスパレス・ヘスカ・ドロス島には道具屋が無い）"),
		S.FilterByPredicate([](const FEvsServiceDef& X) { return X.Id.ToString().EndsWith(TEXT("_item")); }).Num() == 25);

	// マジックギルド（5-2・5-3）。
	for (const int32 Tag : { 3, 8, 6, 54, 23 })
	{
		TestTrue(*FString::Printf(TEXT("札 %d：ギルドの売店はスレトのつめを売る"), Tag), TnsSells(S, Tag, TEXT("guildshop"), TEXT("ball_sureto")));
		const FEvsServiceDef* Guild = TnsFind(S, Tag, TEXT("guild"));
		TestTrue(*FString::Printf(TEXT("札 %d：ギルドの生き返らせは 1 人 50"), Tag), Guild && Guild->Kind == EEvsServiceKind::Guild && Guild->Price == 50);
	}
	// まきものはどこでも売らない。値段は 0（DEC-387）。
	int32 ScrollCount = 0;
	for (const FEvsItemDef& Item : Data.Items)
	{
		if (!EvsScroll::IsScroll(Item) && Item.GrantsTravel.IsNone())
		{
			continue;
		}
		++ScrollCount;
		TestTrue(*FString::Printf(TEXT("%s はどこでも売らず、値段は 0"), *Item.Id.ToString()),
			Item.Price == 0 && !S.ContainsByPredicate([&Item](const FEvsServiceDef& X) { return X.Items.Contains(Item.Id); }));
	}
	TestEqual(TEXT("まきものは 7 つ（覚えさせる 4・移動の魔法 3）"), ScrollCount, 7);
	TestTrue(TEXT("ギルドの売店以外では、スレトのつめを売らない"),
		!S.ContainsByPredicate([](const FEvsServiceDef& X) { return !X.Id.ToString().EndsWith(TEXT("_guildshop")) && X.Items.Contains(FName(TEXT("ball_sureto"))); }));

	// 宿・保管所・雇い場。
	for (const FEvsTownFacilityDef& Town : Data.Towns.Towns)
	{
		const FEvsServiceDef* Inn = TnsFind(S, Town.Tag, TEXT("inn"));
		TestTrue(*FString::Printf(TEXT("%s の宿は 1 泊 50"), *Town.Name), Inn && Inn->Kind == EEvsServiceKind::Inn && Inn->Price == 50);
	}
	int32 Vaults = 0;
	for (const FEvsServiceDef& Service : S)
	{
		Vaults += Service.Kind == EEvsServiceKind::SoulVault ? 1 : 0;
	}
	TestEqual(TEXT("魂の保管所は 9 つ"), Vaults, 9);
	TestTrue(TEXT("雇い場は、サイナス城下 8 人・ラムルーン 12 人・シバイ 12 人"),
		TnsFind(S, 30, TEXT("recruit")) && TnsFind(S, 30, TEXT("recruit"))->People.Num() == 8
		&& TnsFind(S, 3, TEXT("recruit")) && TnsFind(S, 3, TEXT("recruit"))->People.Num() == 12
		&& TnsFind(S, 20, TEXT("recruit")) && TnsFind(S, 20, TEXT("recruit"))->People.Num() == 12);

	// オケアノスの新しい品と敵（5-4）：【仮】の値。
	const FEvsItemDef* Trident = Data.FindItem(TEXT("eq_trident"));
	const FEvsItemDef* Scale = Data.FindItem(TEXT("eq_uroko_yoroi"));
	const FEvsItemDef* Flute = Data.FindItem(TEXT("tool_shiokaze_no_fue"));
	const FEvsItemDef* Light = Data.FindItem(TEXT("key_seinaru_tomoshibi"));
	const FEvsItemDef* Pearl = Data.FindItem(TEXT("key_umi_no_tama"));
	TestTrue(TEXT("トライデント：武器・攻撃 44・5500・主人公と一般"), Trident && Trident->Kind == EEvsItemKind::Weapon && Trident->AttackBonus == 44.f && Trident->Price == 5500
		&& Trident->Jobs.Num() == 2 && Trident->Jobs.Contains(EEvsJob::Hero) && Trident->Jobs.Contains(EEvsJob::Commoner));
	TestTrue(TEXT("ウロコのよろい：鎧・守り 14・6500・主人公と一般"), Scale && Scale->Kind == EEvsItemKind::Armor && Scale->DefenseBonus == 14.f && Scale->Price == 6500
		&& Scale->Jobs.Num() == 2 && Scale->Jobs.Contains(EEvsJob::Hero) && Scale->Jobs.Contains(EEvsJob::Commoner));
	TestTrue(TEXT("しおかぜのふえ：消耗品・300"), Flute && Flute->Kind == EEvsItemKind::Consumable && Flute->Price == 300);
	TestTrue(TEXT("せいなるともしび・うみのたま：貴重品（値段 0・売れない）"), Light && Pearl && Light->Kind == EEvsItemKind::KeyItem && Pearl->Kind == EEvsItemKind::KeyItem && Light->Price == 0 && Pearl->Price == 0);
	const FEvsUnitTypeDef* Serpent = Data.FindUnitType(TEXT("mon_boss_sea_serpent"));
	TestTrue(TEXT("シーサーペント：敵・名前・図鑑の番号なし（図鑑の 84 種に入れない）"), Serpent && Serpent->Team == EEvsTeam::Enemy && Serpent->Name == TEXT("シーサーペント") && Serpent->BookNo == 0 && Serpent->MaxHp > 0.f);
	TestTrue(TEXT("シーサーペントは図鑑の水系の大きな敵（ヘッドハンマー 1850・バブル 1900 など）より体力が高く、終盤の敵（2600 前後）より低い"),
		Serpent && Serpent->MaxHp > 1900.f && Serpent->MaxHp < 2600.f);
	return true;
}

// 原作の命の泉と札の神官（DEC-298）：いずみは町の中ではイシュ・アーカサス城下・ガレリアに出る（ほかの 3 つはダンジョンの中。ラバン城のいずみは 2 階。DEC-306）。札の神官はラムルーンの神殿にだけ出る。
// 神官は、まもりふだを持っていないときだけ 1 枚くれ、使えば何度でもくれる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTownDataSpringCharmTest, "Evs.Game.TownData.SpringCharm", EvsTownDataAcceptance::TnsFlags)
bool FEvsTownDataSpringCharmTest::RunTest(const FString& Parameters)
{
	using namespace EvsTownDataAcceptance;
	FEvsMasterData Data;
	TArray<FString> Errors;
	if (!TestTrue(TEXT("実際のマスターデータが読める"), TnsLoad(Data, Errors)))
	{
		return false;
	}
	const EvsTownData::FBuildResult Built = EvsTownData::Build(Data.Towns, TnsWorldTowns(Data.Towns, false), NAME_None, {});
	const FEvsServiceDef* IshSpring = TnsFind(Built.Services, 15, TEXT("spring"));
	const FEvsServiceDef* ArcasasSpring = TnsFind(Built.Services, 35, TEXT("spring"));
	const FEvsServiceDef* RabanSpring = TnsFind(Built.Services, 11, TEXT("spring"));
	const FEvsServiceDef* GarSpring = TnsFind(Built.Services, 8, TEXT("spring"));
	const FEvsServiceDef* Priest = TnsFind(Built.Services, 3, TEXT("charm"));
	TestTrue(TEXT("イシュの町の中にいずみがある"), IshSpring && IshSpring->Kind == EEvsServiceKind::Spring && IshSpring->AtTown);
	TestTrue(TEXT("アーカサス城下の町の中にいずみがある"), ArcasasSpring && ArcasasSpring->Kind == EEvsServiceKind::Spring && ArcasasSpring->AtTown);
	TestTrue(TEXT("ラバン城の町の中にいずみは無い（2 階にある。DEC-306）"), RabanSpring == nullptr);
	TestTrue(TEXT("ガレリアの町の中にいずみがある（原作のパラメキア）"), GarSpring && GarSpring->Kind == EEvsServiceKind::Spring && GarSpring->AtTown);
	TestTrue(TEXT("ラムルーンの神殿に札の神官がいる"), Priest && Priest->Kind == EEvsServiceKind::CharmPriest && Priest->Name.Contains(TEXT("神殿の神官")));
	int32 Springs = 0, Priests = 0;
	for (const FEvsServiceDef& Service : Built.Services)
	{
		Springs += Service.Kind == EEvsServiceKind::Spring ? 1 : 0;
		Priests += Service.Kind == EEvsServiceKind::CharmPriest ? 1 : 0;
	}
	TestEqual(TEXT("町の中のいずみは 3 つだけ（イシュ・アーカサス城下・ガレリア。ほかの 3 つはダンジョンの中）"), Springs, 3);
	TestEqual(TEXT("札の神官は 1 人だけ"), Priests, 1);

	// 酒場の占い師（DEC-347(14)）。
	int32 Fortunes = 0;
	for (const FEvsServiceDef& Service : Built.Services)
	{
		if (Service.Kind == EEvsServiceKind::Fortune)
		{
			++Fortunes;
			TestTrue(TEXT("占いは 100 G で、町の中にいる"), Service.Price == 100 && Service.AtTown && Service.Name.Contains(TEXT("酒場の占い師")));
		}
	}
	TestEqual(TEXT("占い師は、酒場のある 7 つの町に 1 人ずつ"), Fortunes, 7);
	TestTrue(TEXT("ガレリアにいる"), TnsFind(Built.Services, 8, TEXT("fortune")) != nullptr);

	// 桟橋（DEC-376(5)・413）：7 つの町だけ。
	TArray<FString> Piers;
	for (const FEvsServiceDef& Service : Built.Services)
	{
		if (Service.Kind == EEvsServiceKind::Pier)
		{
			TestTrue(TEXT("桟橋は町の施設"), Service.AtTown && !Service.Town.IsNone());
			Piers.Add(Service.Name);
		}
	}
	Piers.Sort();
	TArray<FString> WantPiers = { TEXT("サイナス城下の桟橋"), TEXT("ローランの桟橋"), TEXT("ネヴァの桟橋"), TEXT("オケアノスの桟橋"), TEXT("ドルフの桟橋"), TEXT("ネレイアの桟橋"), TEXT("サーラの桟橋") };
	WantPiers.Sort();
	TestEqual(TEXT("桟橋のある町"), FString::Join(Piers, TEXT("・")), FString::Join(WantPiers, TEXT("・")));

	// 札の神官の決まり。
	FEvsInventoryState Inventory;
	FName Given;
	FString Reason;
	TestTrue(TEXT("札が無ければ 1 枚くれる"), EvsCharm::Grant(Inventory, Data.Items, Given, Reason));
	TestEqual(TEXT("くれるのは まもりふだ"), Given, FName(TEXT("key_mamorifuda")));
	TestEqual(TEXT("持つのは 1 枚"), EvsInventory::GetCount(Inventory, Given), 1);
	TestFalse(TEXT("持っている間は、もうくれない"), EvsCharm::Grant(Inventory, Data.Items, Given, Reason));
	TestEqual(TEXT("断っても 1 枚のまま"), EvsInventory::GetCount(Inventory, TEXT("key_mamorifuda")), 1);
	TestTrue(TEXT("断りの文が出る"), !Reason.IsEmpty());
	EvsInventory::Remove(Inventory, TEXT("key_mamorifuda"), 1);
	TestTrue(TEXT("使って無くなれば、また 1 枚くれる"), EvsCharm::Grant(Inventory, Data.Items, Given, Reason) && EvsInventory::GetCount(Inventory, TEXT("key_mamorifuda")) == 1);
	TArray<FEvsItemDef> NoCharm = Data.Items.FilterByPredicate([](const FEvsItemDef& Item) { return !EvsCharm::IsCharm(Item); });
	FEvsInventoryState Empty;
	TestFalse(TEXT("札の品が無いデータでは、何もくれない"), EvsCharm::Grant(Empty, NoCharm, Given, Reason));
	TestEqual(TEXT("何も足さない"), Empty.Items.Num(), 0);
	return true;
}

// いずみの詩人（DEC-298）：作ったいずみ（町の 2 つ・ダンジョンの 2 つ）のそばに 1 人ずつ。話すと歌の一節を聞け、泉ごとに歌が違う。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTownDataPoetTest, "Evs.Game.TownData.Poet", EvsTownDataAcceptance::TnsFlags)
bool FEvsTownDataPoetTest::RunTest(const FString& Parameters)
{
	using namespace EvsTownDataAcceptance;
	FEvsMasterData Data;
	TArray<FString> Errors;
	if (!TestTrue(TEXT("実際のマスターデータが読める（イベントの相手の検査も通る）"), TnsLoad(Data, Errors)))
	{
		return false;
	}
	const EvsTownData::FBuildResult Built = EvsTownData::Build(Data.Towns, TnsWorldTowns(Data.Towns, false), NAME_None, {});
	TSet<FName> SpringIds;
	for (const FEvsServiceDef& Service : Built.Services)
	{
		if (Service.Kind == EEvsServiceKind::Spring)
		{
			SpringIds.Add(Service.Id);
		}
	}
	// ダンジョンのいずみの ID は、ゲームが「dungeon_<表の名前>_spring」で作る。
	SpringIds.Add(TEXT("dungeon_icepalace_cave_spring"));
	SpringIds.Add(TEXT("dungeon_gorgon_maze_spring"));
	SpringIds.Add(TEXT("dungeon_raban_2f_spring"));	// ラバン城の 2 階（DEC-306）

	TSet<FName> Served;
	TSet<FString> Songs;
	for (const FEvsTalkerDef& Talker : Data.Scenario.Talkers)
	{
		if (Talker.NearService.IsNone() || !Talker.Id.ToString().StartsWith(TEXT("poet_")))
		{
			continue;	// 詩人（poet_）以外は、ラバン城の王と人々（下で数える）
		}
		TestTrue(Talker.Id.ToString() + TEXT(" は、作ったいずみのそばに立つ"), SpringIds.Contains(Talker.NearService));
		TestEqual(Talker.Id.ToString() + TEXT(" の名前は詩人"), Talker.Name, FString(TEXT("詩人")));
		bool bTwice = false;
		Served.Add(Talker.NearService, &bTwice);
		TestFalse(TEXT("1 つのいずみに詩人は 1 人"), bTwice);
		const FEvsEventDef* Event = Data.FindEvent(Talker.Id, TEXT("talk"));
		TestTrue(Talker.Id.ToString() + TEXT(" に話すと歌のイベントがある"), Event != nullptr);
		if (Event)
		{
			FString Text;
			for (const FEvsEventCommand& Command : Event->Do)
			{
				Text += Command.Text;
			}
			TestTrue(Talker.Id.ToString() + TEXT(" の歌に台詞がある"), !Text.IsEmpty());
			bool bSame = false;
			Songs.Add(Text, &bSame);
			TestFalse(TEXT("泉ごとに歌が違う"), bSame);
		}
	}
	TestEqual(TEXT("詩人は作ったいずみの数（6）だけいる"), Served.Num(), 6);

	// ラバン城の王と人々（DEC-305）：王 1 人と城の人々 26 人は、ラバン城の施設のそばに立ち、話すと台詞がある。
	int32 CastlePeople = 0;
	bool bKing = false;
	for (const FEvsTalkerDef& Talker : Data.Scenario.Talkers)
	{
		const FString Id = Talker.Id.ToString();
		if (!Id.StartsWith(TEXT("raban_")))
		{
			continue;
		}
		TestTrue(Id + TEXT(" はラバン城（町の札 11）の施設のそばに立つ"), Talker.NearService.ToString().StartsWith(TEXT("town11_")));
		const FEvsEventDef* Event = Data.FindEvent(Talker.Id, TEXT("talk"));
		TestTrue(Id + TEXT(" に話すと台詞がある"), Event != nullptr && Event->Do.Num() > 0);
		if (Id == TEXT("raban_king"))
		{
			bKing = true;
			TestEqual(TEXT("王の名前"), Talker.Name, FString(TEXT("ラバン王")));
		}
		else
		{
			++CastlePeople;
		}
	}
	TestTrue(TEXT("ラバン城に王がいる"), bKing);
	TestEqual(TEXT("ラバン城の人々は 26 人（城の建物 22 より少し多い）"), CastlePeople, 26);
	const FEvsQuestDef* Tribute = Data.Quests.FindByPredicate([](const FEvsQuestDef& Q) { return Q.Id == FName(TEXT("q_raban_tribute")); });
	TestTrue(TEXT("王の頼み事は、がんやくの献上で、褒美はあかのたま"), Tribute && Tribute->RewardItem == FName(TEXT("key_aka_no_tama")) && Tribute->TargetItem == FName(TEXT("potion")));
	// アルデラの老王と町の人々（DEC-313・480）：40 人が町（TWN-001602）に立ち、話すと台詞がある（名前・店・時期ごとの台詞は Evs.Game.Aldera）。
	int32 LagonPeople = 0;
	bool bLagonKing = false;
	for (const FEvsTalkerDef& Talker : Data.Scenario.Talkers)
	{
		const FString Id = Talker.Id.ToString();
		if (!Id.StartsWith(TEXT("lagon_")))
		{
			continue;
		}
		TestEqual(Id + TEXT(" はアルデラの町に立つ"), Talker.Town, FString(TEXT("TWN-001602")));
		const FEvsEventDef* Event = Data.FindEvent(Talker.Id, TEXT("talk"));
		TestTrue(Id + TEXT(" に話すと台詞がある"), Event != nullptr && Event->Do.Num() > 0);
		if (Id == TEXT("lagon_king")) { bLagonKing = true; } else { ++LagonPeople; }
	}
	TestTrue(TEXT("アルデラに老王がいる"), bLagonKing);
	TestEqual(TEXT("アルデラの人々は、老王のほかに 39 人"), LagonPeople, 39);
	const FEvsQuestDef* Permit = Data.Quests.FindByPredicate([](const FEvsQuestDef& Q) { return Q.Id == FName(TEXT("q_lagon_permit")); });
	TestTrue(TEXT("王の頼み事は、どくけし 3 つで、褒美は神殿の関門を開ける おうごんのカギ"), Permit && Permit->TargetItem == FName(TEXT("antidote")) && Permit->TargetCount == 3 && Permit->RewardItem == FName(TEXT("key_ougon_no_kagi")));
	const FEvsServiceDef* Armory = TnsFind(Built.Services, 11, TEXT("weapon"));
	TestTrue(TEXT("ラバン城に武器屋がある"), Armory && Armory->Kind == EEvsServiceKind::Shop && Armory->Items.Num() == 10);
	return true;
}

// 桟橋の置き場所（DEC-487）：決めた水ぎわに置き、ほかの施設の並びは変えない。書き間違いは断る。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTownDataPierPlaceTest, "Evs.Game.TownData.PierPlace", EvsTownDataAcceptance::TnsFlags)
bool FEvsTownDataPierPlaceTest::RunTest(const FString& Parameters)
{
	using namespace EvsTownDataAcceptance;
	FEvsMasterData Data;
	TArray<FString> Errors;
	if (!TestTrue(TEXT("実際のマスターデータが読める"), TnsLoad(Data, Errors)))
	{
		return false;
	}
	const TArray<EvsTownData::FTownRef> World = TnsWorldTowns(Data.Towns, false);
	FEvsTownFile Bare = Data.Towns;
	for (FEvsTownFacilityDef& Town : Bare.Towns) { Town.Pier = FEvsPierDef(); }
	const TArray<FEvsServiceDef> Placed = EvsTownData::Build(Data.Towns, World, NAME_None, {}).Services;
	const TArray<FEvsServiceDef> Ring = EvsTownData::Build(Bare, World, NAME_None, {}).Services;
	int32 Piers = 0;
	for (const FEvsTownFacilityDef& Town : Data.Towns.Towns)
	{
		const FEvsServiceDef* Pier = TnsFind(Placed, Town.Tag, TEXT("pier"));
		if (!Pier) { continue; }
		++Piers;
		TestTrue(Town.Name + TEXT("：桟橋は決めた場所にあり、向きと水面も渡る"), !Town.Pier.Location.IsZero() && Pier->Location.Equals(Town.Pier.Location, 0.01) && Pier->Pier.YawDeg == Town.Pier.YawDeg && Pier->Pier.WaterM == Town.Pier.WaterM);
		for (const TCHAR* Other : { TEXT("inn"), TEXT("item"), TEXT("weapon"), TEXT("fortune") })
		{
			const FEvsServiceDef* A = TnsFind(Placed, Town.Tag, Other);
			const FEvsServiceDef* B = TnsFind(Ring, Town.Tag, Other);
			TestTrue(Town.Name + TEXT("：桟橋を水ぎわへ移しても、ほかの施設は動かない"), !A == !B && (!A || A->Location.Equals(B->Location, 0.01)));
		}
	}
	TestEqual(TEXT("桟橋は 7 つ"), Piers, 7);

	auto Refused = [&Data](TFunctionRef<void(FEvsTownFile&)> Break)
	{
		FEvsTownFile File = Data.Towns;
		Break(File);
		TArray<FString> Found;
		return !EvsTownData::Validate(File, Data.Items, Data.People, Found) && Found.Num() == 1;
	};
	TestTrue(TEXT("桟橋の施設が無い町に場所があれば断る"), Refused([](FEvsTownFile& F)
	{
		F.Towns.FindByPredicate([](const FEvsTownFacilityDef& T) { return !T.Facilities.Contains(TEXT("Pier")); })->Pier.Location = FVector2D(50.0, 0.0);
	}));
	TestTrue(TEXT("町でない桟橋が、同じ世界に同じ ID で二度あれば断る"), Refused([](FEvsTownFile& F) { const FEvsPierDef Same = F.FarPiers[0]; F.FarPiers.Add(Same); }));
	TestTrue(TEXT("町でない桟橋の印は story. で始める"), Refused([](FEvsTownFile& F) { F.FarPiers[0].Flag = TEXT("yuria_risen"); }));

	const TArray<FEvsServiceDef> South = EvsTownData::FarPierServices(Data.Towns, TEXT("W1"));
	const TArray<FEvsServiceDef> Both = EvsTownData::FarPierServices(Data.Towns, TEXT("W2"));
	TestTrue(TEXT("W1 はユリア島だけ"), South.Num() == 1 && South[0].Id == TEXT("pier_yuria") && South[0].AtWorld && South[0].Location.Equals(FVector2D(-1614.0, 36.0)));
	TestTrue(TEXT("W2 はユリア島と輪の島々"), Both.Num() == 2 && Both[0].Id == TEXT("pier_yuria") && Both[1].Id == TEXT("pier_ring_isles") && Both[1].Location.Equals(FVector2D(4094.0, -5236.0)));
	TestEqual(TEXT("ほかの世界には無い"), EvsTownData::FarPierServices(Data.Towns, TEXT("T1")).Num(), 0);
	return true;
}

#endif
