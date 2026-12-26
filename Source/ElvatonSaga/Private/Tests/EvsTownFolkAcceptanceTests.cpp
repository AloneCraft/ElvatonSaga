// 町に立つ人（創作人物 8 名・ローランの町長・予言者ルイーダ・ゾラの 4 人・イシュの避難民の母・オケアノスの住民・バルシーザとクコ・グラ・笛作りの神官・雇い場の傭兵。DEC-283・355・358・359・363・410・411・432・444・447）と、サイナスの王のお触れの受入の試験。画面なし・ワールドなし。
// 注意：まとめ読み込みで名前がぶつからないよう、補助の名前には Tfk の頭を付ける。
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "EvsChapters.h"
#include "EvsEvents.h"
#include "EvsGameRules.h"
#include "Misc/Paths.h"
#include "EvsGameSubsystems.h"
#include "EvsDungeon.h"
#include "EvsDungeonPlacement.h"
#include "EvsRumor.h"
#include "EvsTownData.h"
#include "EvsWorldDoc.h"

namespace
{
	const EAutomationTestFlags TfkFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	struct FTfkPerson
	{
		const TCHAR* Id;
		const TCHAR* Name;
		int32 Tag;	// 町の札
		const TCHAR* Line;
	};
	const FTfkPerson TfkPeople[] = {
		{ TEXT("folk_kald"), TEXT("カルド"), 39, TEXT("鍵は七つ、扉は六つ。残る一つは、壁の向こうだと聞いとる。") },
		{ TEXT("folk_rovan"), TEXT("ロヴァン"), 30, TEXT("退くのは最後でいい。先に行く者の数を、数えておけ。") },
		{ TEXT("folk_teo"), TEXT("テオ"), 13, TEXT("荷は置いてきた。知らせのほうが、重かったんだ。") },
		{ TEXT("folk_neris"), TEXT("ネリス"), 30, TEXT("噛まれたのは、いつ。どこ。先にそれだけ教えて。") },
		{ TEXT("folk_nevra"), TEXT("ネヴラ"), 8, TEXT("地図は貸せないよ。耳を貸しな。道は、言葉で覚えるものさ。") },
		{ TEXT("folk_vesca"), TEXT("ヴェスカ"), 48, TEXT("霧の前で舵を返した。だから、全員で帰ってこられたのさ。") },
		{ TEXT("folk_rikke"), TEXT("リッケ"), 27, TEXT("鐘は二回。一回目で歩いて、二回目でみんな座ったの。") },
		{ TEXT("folk_reort"), TEXT("レオルト"), 9, TEXT("名は彫らん。直した日だけ彫る。次に直す者が助かる。") },
	};

	// あとから足した人。Line は、はじめに話したときの台詞。
	const FTfkPerson TfkNewPeople[] = {
		{ TEXT("folk_ish_mother"), TEXT("避難民の母"), 15, TEXT("【仮】東から、子どもたちを連れて逃げてきました。はぐれた人を、ここで待っています。") },
		{ TEXT("folk_louida"), TEXT("ルイーダ"), 35, TEXT("ゆうしゃのしるしを持ってこなければ、話すことはない。") },
		{ TEXT("folk_zora_1"), TEXT("ゾラの老人"), 45, TEXT("【仮】ここは、星の神クエサリスの町じゃ。夜は灯を減らして、みなで空を見る。") },
		{ TEXT("folk_zora_2"), TEXT("ゾラの女"), 45, TEXT("【仮】旅の人は、まず水をお飲み。遠くから来た顔をしているよ。") },
		{ TEXT("folk_zora_3"), TEXT("ゾラの若者"), 45, TEXT("【仮】武器屋の剣を見たかい。おれには、まだ重くて持てないんだ。") },
		{ TEXT("folk_zora_4"), TEXT("旅人"), 45, TEXT("【仮】長い道だった。ここの宿は、朝が静かでいい。") },
		{ TEXT("folk_okeanos_1"), TEXT("オケアノスの老人"), 56, TEXT("うみのむこうには もうひとつの たいりくが あるというが いまは だれも わたれない……") },
		{ TEXT("folk_okeanos_2"), TEXT("オケアノスの漁師"), 56, TEXT("ゾーンの てしたの うみの まものが あらわれ うみは あれくるい わしらの ふねは すべて しずめられたのじゃ") },
		{ TEXT("folk_okeanos_3"), TEXT("オケアノスの女"), 56, TEXT("みなみの しんでんに ねむる 『うみのたま』さえ あれば このきりも はれるだろうに……") },
	};

	const FName TfkKing(TEXT("ch04_king_castle"));
	const FName TfkDecree(TEXT("story.folk_sinas_decree"));	// サイナスの王がお触れを出した印
	const FName TfkCrown(TEXT("key_oukan"));

	bool TfkLoad(FAutomationTestBase& Test, FEvsMasterData& Data)
	{
		TArray<FString> Errors;
		const bool bLoaded = Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors);
		for (const FString& Error : Errors)
		{
			Test.AddError(Error);
		}
		for (const FEvsEventError& Error : Data.EventErrors)
		{
			Test.AddError(Error.ToString());
		}
		return Test.TestTrue(TEXT("実際のデータを読める"), bLoaded);
	}

	// 町のデータの町が全部ある世界の施設。
	TArray<FEvsServiceDef> TfkServices(const FEvsMasterData& Data)
	{
		TArray<EvsTownData::FTownRef> World;
		for (const FEvsTownFacilityDef& Town : Data.Towns.Towns)
		{
			EvsTownData::FTownRef& Ref = World.AddDefaulted_GetRef();
			Ref.Id = FName(*FString::Printf(TEXT("TFK-%d"), Town.Tag));
			Ref.Name = Town.Name;
			Ref.PlazaM = FVector2D(Town.Tag * 1000.0, 0.0);
		}
		return EvsTownData::Build(Data.Towns, World, NAME_None, {}).Services;
	}

	const FEvsTalkerDef* TfkFind(const FEvsMasterData& Data, FName Id)
	{
		return Data.Scenario.Talkers.FindByPredicate([Id](const FEvsTalkerDef& T) { return T.Id == Id; });
	}

	// そばに立つ施設の町の札（施設が無ければ 0）。
	int32 TfkTownTag(const FEvsMasterData& Data, const TArray<FEvsServiceDef>& Services, const FEvsTalkerDef& Talker)
	{
		const FEvsServiceDef* Near = Services.FindByPredicate([&Talker](const FEvsServiceDef& S) { return S.Id == Talker.NearService; });
		if (Near)
		{
			for (const FEvsTownFacilityDef& Town : Data.Towns.Towns)
			{
				if (Near->Town == FName(*FString::Printf(TEXT("TFK-%d"), Town.Tag)))
				{
					return Town.Tag;
				}
			}
		}
		return 0;
	}

	// 印・章の進み・持ち物だけを持つ、ゲームの代わり。イベントは本物の GameData/events を使う。
	struct FTfkGame
	{
		const FEvsMasterData* Data = nullptr;
		TSet<FName> Flags;
		TSet<FName> Items;
		FName Chapter = TEXT("ch01");
		int32 Step = 0;	// 0 が手順 1
		int32 Today = 0;	// うわさが町へ伝わる日を数える（DEC-433）
		int32 Given = 0;	// もらった品の延べの数

		// MaxLines は、その数の台詞が出たところで窓を閉じる（途中でやめる）。
		TArray<FString> Talk(FName Who, FName By = TEXT("talk"), int32 MaxLines = MAX_int32)
		{
			TArray<FString> Lines;
			const FEvsEventDef* Event = Data->FindEvent(Who, By);
			if (!Event)
			{
				return Lines;
			}
			EvsEvent::FContext C;
			C.HasFlag = [this](FName F) { return EvsRumor::IsTownFlag(F) ? EvsRumor::HasReached(Data->Rumors, F, Flags.Array(), Today) : Flags.Contains(F); };
			C.SetFlag = [this](FName F)
			{
				if (Flags.Contains(F))
				{
					return;
				}
				Flags.Add(F);
				if (const FName DayMark = EvsRumor::DayMark(Data->Rumors, F, Today); !DayMark.IsNone())
				{
					Flags.Add(DayMark);
				}
			};
			C.ClearFlag = [this](FName F) { Flags.Remove(F); };
			C.HasItem = [this](FName Item) { return Items.Contains(Item); };
			C.AddItem = [this](FName Item, int32 Count) { Items.Add(Item); Given += Count; };
			C.RemoveItem = [this](FName Item, int32) { Items.Remove(Item); };
			C.AtChapter = [this](FName Ch, int32 Number) { return EvsChapter::AtLeast(Data->Chapters, Chapter, Step, Ch, Number); };
			EvsEvent::FRunner Runner;
			FName Speaker;
			FString Text;
			EvsEvent::FRunner::EStop Stop = Runner.Start(*Event, C, Speaker, Text);
			while (Stop == EvsEvent::FRunner::EStop::Line)
			{
				Lines.Add(Text);
				if (Lines.Num() >= MaxLines)
				{
					break;
				}
				Stop = Runner.Continue(C, Speaker, Text);
			}
			return Lines;
		}

		bool Present(FName Who) const
		{
			const FEvsTalkerDef* T = TfkFind(*Data, Who);
			return T && EvsChapter::IsPresent(Data->Chapters, Chapter, Step, T->From, T->Until, [this](FName F) { return Flags.Contains(F); });
		}

		void SetChapter(const TCHAR* InChapter, int32 StepNumber)
		{
			Chapter = InChapter;
			Step = StepNumber - 1;
		}
	};

	// 立ち位置：いまの世界のその町で、建物・街路・施設・町の人・雇い場の傭兵と重ならない。
	void TfkCheckPlace(FAutomationTestBase& Test, const FEvsMasterData& Data, const TCHAR* TownName, const TArray<FName>& People, double PeopleGapM)
	{
		FEvsWorldDoc Doc;
		TArray<FString> Errors;
		if (!Test.TestTrue(TEXT("世界 W1 を読める"), EvsWorldDocIO::Load(FPaths::ProjectDir() / TEXT("WorldData/W1"), Doc, Errors)))
		{
			return;
		}
		const FEvsTownDef* Town = Doc.Towns.FindByPredicate([TownName](const FEvsTownDef& T) { return T.Name == TownName; });
		if (!Test.TestNotNull(FString::Printf(TEXT("%s がある"), TownName), Town))
		{
			return;
		}
		EvsTownData::FTownRef Ref;
		Ref.Id = FName(*Town->Id);
		Ref.Name = Town->Name;
		for (const FEvsBuildingDef& Building : Town->Buildings)
		{
			if (Building.Type == EEvsBuildingType::Inn)
			{
				// 宿の扉の外（正面へ、奥行の半分と 1.5m）。世界のレベルに置くときと同じ。
				const double Yaw = FMath::DegreesToRadians(Building.LocalYawDeg);
				Ref.InnDoorsM.Add(Building.LocalPos + FVector2D(FMath::Cos(Yaw), FMath::Sin(Yaw)) * (EvsWorldDocOps::BuildingSizeM(Building.Type).Y * 0.5 + 1.5));
			}
		}
		const TArray<FEvsServiceDef> Services = EvsTownData::Build(Data.Towns, { Ref }, NAME_None, {}).Services;
		TArray<FEvsTalkerDef> Everyone = Data.Scenario.Talkers;
		Everyone.Append(EvsServices::HireTalkers(Services, Data.People));
		auto PlaceOf = [&](const FEvsTalkerDef& Talker, FVector2D& OutM)
		{
			if (Talker.Town == Town->Id)
			{
				OutM = FVector2D(Talker.Location);
				return true;
			}
			const FEvsServiceDef* Near = Services.FindByPredicate([&Talker](const FEvsServiceDef& S) { return S.Id == Talker.NearService; });
			OutM = Near ? FVector2D(Near->Location) + FVector2D(Talker.Location) : FVector2D::ZeroVector;
			return Near != nullptr;
		};
		for (const FName Who : People)
		{
			const FEvsTalkerDef* Talker = Everyone.FindByPredicate([Who](const FEvsTalkerDef& T) { return T.Id == Who; });
			FVector2D At;
			if (!Talker || !Test.TestTrue(TEXT("立ち位置が決まる"), PlaceOf(*Talker, At)))
			{
				continue;
			}
			for (const FEvsBuildingDef& Building : Town->Buildings)
			{
				const FVector2D Local = (At - Building.LocalPos).GetRotated(-Building.LocalYawDeg);
				const FVector Size = EvsWorldDocOps::BuildingSizeM(Building.Type);	// （幅, 奥行, 高さ）。正面は奥行の向き
				const double Gap = FVector2D(FMath::Max(0.0, FMath::Abs(Local.X) - Size.Y * 0.5), FMath::Max(0.0, FMath::Abs(Local.Y) - Size.X * 0.5)).Size();
				Test.TestTrue(FString::Printf(TEXT("%s は建物 %s から 1.5m 以上（%.1fm）"), *Talker->Name, *Building.Id, Gap), Gap >= 1.5);
			}
			for (const FEvsStreetDef& Street : Town->Streets)
			{
				for (int32 Index = 1; Index < Street.Points.Num(); ++Index)
				{
					const FVector2D A = Street.Points[Index - 1];
					const FVector2D Along = Street.Points[Index] - A;
					const double Share = Along.SizeSquared() > 0.0 ? FMath::Clamp(FVector2D::DotProduct(At - A, Along) / Along.SizeSquared(), 0.0, 1.0) : 0.0;
					Test.TestTrue(FString::Printf(TEXT("%s は街路 %s の外"), *Talker->Name, *Street.Id), FVector2D::Distance(At, A + Along * Share) > Street.WidthM * 0.5);
				}
			}
			for (const FEvsServiceDef& Service : Services)
			{
				// 話せる範囲は 3m。施設の前（2.5m まで）に立ったとき、この人が先に選ばれないだけ離す。
				Test.TestTrue(FString::Printf(TEXT("%s は %s から 5.5m 以上"), *Talker->Name, *Service.Name), FVector2D::Distance(At, FVector2D(Service.Location)) >= 5.5);
			}
			for (const FEvsTalkerDef& Other : Everyone)
			{
				FVector2D OtherAt;
				if (Other.Id != Who && PlaceOf(Other, OtherAt))
				{
					Test.TestTrue(FString::Printf(TEXT("%s と %s は %.1fm 以上離れている"), *Talker->Name, *Other.Name, PeopleGapM), FVector2D::Distance(At, OtherAt) >= PeopleGapM);
				}
			}
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTfkQuietFlagTest, "Evs.Game.TownFolk.QuietFlag", TfkFlags)
bool FEvsTfkQuietFlagTest::RunTest(const FString& Parameters)
{
	for (const TCHAR* Quiet : { TEXT("story.temple_scroll_fly"), TEXT("story.folk_mayor_met"), TEXT("story.folk_sinas_decree"), TEXT("story.ch04_boat_accept"), TEXT("story.fate_steel") })
	{
		TestTrue(FString::Printf(TEXT("%s は知らせない"), Quiet), EvsEvent::IsQuietFlag(FName(Quiet)));
	}
	for (const TCHAR* Loud : { TEXT("story.ch04_ena"), TEXT("story.met_villager"), TEXT("story.ch04_boat") })
	{
		TestFalse(FString::Printf(TEXT("%s は知らせる"), Loud), EvsEvent::IsQuietFlag(FName(Loud)));
	}
	TestFalse(TEXT("空の名前は、知らせない印ではない"), EvsEvent::IsQuietFlag(NAME_None));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTfkPlacementTest, "Evs.Game.TownFolk.Placement", TfkFlags)
bool FEvsTfkPlacementTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!TfkLoad(*this, Data))
	{
		return false;
	}
	const TArray<FEvsServiceDef> Services = TfkServices(Data);
	TArray<FTfkPerson> Everyone(TfkPeople, UE_ARRAY_COUNT(TfkPeople));
	Everyone.Append(TfkNewPeople, UE_ARRAY_COUNT(TfkNewPeople));
	for (const FTfkPerson& Person : Everyone)
	{
		const FName Id(Person.Id);
		TestEqual(FString::Printf(TEXT("%s は 1 人"), Person.Name), Data.Scenario.Talkers.FilterByPredicate([Id](const FEvsTalkerDef& T) { return T.Id == Id; }).Num(), 1);
		const FEvsTalkerDef* Talker = TfkFind(Data, Id);
		if (!Talker)
		{
			continue;
		}
		TestEqual(FString::Printf(TEXT("%s の名前"), Person.Id), Talker->Name, FString(Person.Name));
		TestEqual(FString::Printf(TEXT("%s のそばの施設がある町の札"), Person.Name), TfkTownTag(Data, Services, *Talker), Person.Tag);
		TestTrue(FString::Printf(TEXT("%s は施設の箱と重ならない（1.8m 以上）"), Person.Name), Talker->Location.Size() >= 1.8);
		for (const FEvsTalkerDef& Other : Data.Scenario.Talkers)
		{
			if (Other.Id != Id && Other.NearService == Talker->NearService)
			{
				TestTrue(FString::Printf(TEXT("%s と %s は 2m 以上離れている"), Person.Name, *Other.Name), FVector2D::Distance(Talker->Location, Other.Location) >= 2.0);
			}
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTfkLinesTest, "Evs.Game.TownFolk.Lines", TfkFlags)
bool FEvsTfkLinesTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!TfkLoad(*this, Data))
	{
		return false;
	}
	FTfkGame Game;
	Game.Data = &Data;
	for (const FTfkPerson& Person : TfkPeople)
	{
		TArray<FString> Expected = { FString(Person.Line) };
		if (FName(Person.Id) == FName(TEXT("folk_reort")))
		{
			Expected.Add(TEXT("【仮】鋼を打つには、火が弱い。ローランの灯なら、と昔から言うがな。"));	// 火を探す手がかり（DEC-397(4)）
		}
		TestTrue(FString::Printf(TEXT("%s に話すと、決めた台詞だけ"), Person.Name), Game.Talk(Person.Id) == Expected);
		TestTrue(FString::Printf(TEXT("%s にぶつかっても同じ"), Person.Name), Game.Talk(Person.Id, TEXT("bump")) == Expected);
	}
	TestEqual(TEXT("8 人と話しても印は立たない"), Game.Flags.Num(), 0);

	const FName Rikke(TEXT("folk_rikke"));
	const FName Teo(TEXT("folk_teo"));
	for (const FTfkPerson& Person : TfkPeople)
	{
		const bool bLater = Rikke == Person.Id || Teo == Person.Id;
		TestTrue(FString::Printf(TEXT("%s は、出る時期まではいない・ほかははじめからいる"), Person.Name), Game.Present(Person.Id) != bLater);
	}
	Game.SetChapter(TEXT("ch04"), 3);
	TestFalse(TEXT("第 4 章の手順 3 では、リッケはいない"), Game.Present(Rikke));
	Game.SetChapter(TEXT("ch04"), 4);
	TestTrue(TEXT("第 4 章の手順 4 から、リッケがいる"), Game.Present(Rikke));
	const FEvsChapterDef* Four = EvsChapter::Find(Data.Chapters, TEXT("ch04"));
	if (TestNotNull(TEXT("第 4 章がある"), Four))
	{
		Game.SetChapter(TEXT("ch04"), Four->Steps.Num());
		TestFalse(TEXT("第 4 章の最後では、テオはいない"), Game.Present(Teo));
	}
	Game.SetChapter(TEXT("ch05"), 1);
	TestTrue(TEXT("第 5 章の手順 1 から、テオがいる"), Game.Present(Teo) && Game.Present(Rikke));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTfkMayorTest, "Evs.Game.TownFolk.Mayor", TfkFlags)
bool FEvsTfkMayorTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!TfkLoad(*this, Data))
	{
		return false;
	}
	const FName Mayor(TEXT("folk_mayor"));
	const FEvsTalkerDef* Def = TfkFind(Data, Mayor);
	if (!TestNotNull(TEXT("町長がいる"), Def))
	{
		return false;
	}
	TestEqual(TEXT("役の名で呼ぶ"), Def->Name, FString(TEXT("ローランの町長")));
	TestTrue(TEXT("ローランの広場に立つ（桟橋を海ぎわへ移しても、町に残る。DEC-487）"), Def->Town == TEXT("TWN-000024") && Def->NearService.IsNone());

	const TArray<FString> First = { TEXT("ローランへようこそ。王も城も無い、塩と魚の港だよ。"), TEXT("町長といっても、浜の寄り合いの世話役さ。") };
	const TArray<FString> Usual = { TEXT("朝は魚、昼は塩。空を見てから、その日の仕事を決めるんだ。") };
	const TArray<FString> Ship = { TEXT("いい船だね。桟橋は、いつでも空けておくよ。") };
	const TArray<FString> East = { TEXT("東から逃げてきた人には、塩の小屋を空けた。足りなければ、帆で屋根を張るさ。") };
	const FName ShipItem(TEXT("key_seinaru_fune"));

	FTfkGame Game;
	Game.Data = &Data;
	TestTrue(TEXT("初めは 2 つの台詞"), Game.Talk(Mayor) == First);
	TestTrue(TEXT("2 回目は、ふだんの台詞"), Game.Talk(Mayor) == Usual);
	Game.SetChapter(TEXT("ch05"), 1);
	TestTrue(TEXT("第 5 章では、先に種火の話"), Game.Talk(Mayor).Num() == 5 && Game.Flags.Contains(TEXT("story.ch05_seed")));
	Game.Flags.Add(TEXT("story.ch05_lamp"));
	TestTrue(TEXT("火をともしたあとは、東の人の話（船の話の前）"), Game.Talk(Mayor) == East);
	Game.Items.Add(ShipItem);
	TestTrue(TEXT("船を持って話すと、船の話"), Game.Talk(Mayor) == Ship);
	TestTrue(TEXT("船の話のあとも、東の人の話は同じ文"), Game.Talk(Mayor) == East);

	FTfkGame WithShip;
	WithShip.Data = &Data;
	WithShip.Items.Add(ShipItem);
	TestTrue(TEXT("船を持っていても、初めは初めての台詞"), WithShip.Talk(Mayor) == First);
	TestTrue(TEXT("次に船の話"), WithShip.Talk(Mayor) == Ship);
	TestTrue(TEXT("船の話は一度だけ"), WithShip.Talk(Mayor) == Usual);

	FTfkGame Old;	// 印の無い古い記録
	Old.Data = &Data;
	Old.SetChapter(TEXT("ch06"), 1);
	TestTrue(TEXT("章の先の古い記録では、町長だけの短い話で種火をくれる"), Old.Present(Mayor) && Old.Talk(Mayor).Num() == 2 && Old.Flags.Contains(TEXT("story.ch05_seed")));
	TestTrue(TEXT("初めてのあいさつは、あとから出ない"), Old.Flags.Contains(TEXT("story.folk_mayor_met")) && Old.Talk(Mayor) != First);
	return true;
}

// あとから足した人（ルイーダ・ゾラの 4 人・避難民の母・オケアノスの住民）の、はじめの台詞と出る時期。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTfkNewLinesTest, "Evs.Game.TownFolk.NewLines", TfkFlags)
bool FEvsTfkNewLinesTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!TfkLoad(*this, Data))
	{
		return false;
	}
	FTfkGame Game;
	Game.Data = &Data;
	const FName Mother(TEXT("folk_ish_mother"));
	for (const FTfkPerson& Person : TfkNewPeople)
	{
		const TArray<FString> Expected = { FString(Person.Line) };
		TestTrue(FString::Printf(TEXT("%s に話すと、はじめの台詞だけ"), Person.Name), Game.Talk(Person.Id) == Expected);
		TestTrue(FString::Printf(TEXT("%s にぶつかっても同じ"), Person.Name), Game.Talk(Person.Id, TEXT("bump")) == Expected);
		TestTrue(FString::Printf(TEXT("%s は、避難民の母のほかは、はじめからいる"), Person.Name), Game.Present(Person.Id) != (Mother == Person.Id));
	}
	TestEqual(TEXT("品を持たずに話しても印は立たない"), Game.Flags.Num(), 0);
	if (const FEvsChapterDef* Four = EvsChapter::Find(Data.Chapters, TEXT("ch04")))
	{
		Game.SetChapter(TEXT("ch04"), Four->Steps.Num());
		TestFalse(TEXT("都が落ちる前（第 4 章の最後）は、避難民の母はいない"), Game.Present(Mother));
	}
	Game.SetChapter(TEXT("ch05"), 1);
	TestTrue(TEXT("第 5 章の手順 1 から、避難民の母がいる"), Game.Present(Mother));
	return true;
}

// おうかんをサイナスの王に渡すとお触れが出て、日をおいて町へ伝わり、町ごとに 1 人の台詞が変わる（DEC-359・363・379・433）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTfkDecreeTest, "Evs.Game.TownFolk.Decree", TfkFlags)
bool FEvsTfkDecreeTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!TfkLoad(*this, Data))
	{
		return false;
	}
	FTfkGame Game;
	Game.Data = &Data;
	Game.SetChapter(TEXT("ch05"), 1);	// おうかんを持つザルマは、第 5 章から出る
	Game.Today = 40;
	TestTrue(TEXT("第 5 章でも、王は城にいる"), Game.Present(TfkKing));
	const TArray<FString> KingUsual = { TEXT("橋はまた架ける。それまで、渡し場を両岸に置こう。") };
	TestTrue(TEXT("おうかんが無ければ、王はいつもの台詞"), Game.Talk(TfkKing) == KingUsual && !Game.Flags.Contains(TfkDecree));

	const FName Heralds[] = { TEXT("folk_kald"), TEXT("folk_neris"), TEXT("folk_teo"), TEXT("folk_nevra"), TEXT("folk_vesca"), TEXT("folk_rikke"), TEXT("folk_reort"), TEXT("folk_zora_2"), TEXT("folk_ish_mother") };
	TMap<FName, TArray<FString>> Before;
	const TArray<FEvsServiceDef> Services = TfkServices(Data);
	TSet<int32> Towns;
	for (const FName Who : Heralds)
	{
		Before.Add(Who, Game.Talk(Who));
		TestFalse(FString::Printf(TEXT("%s は、お触れの前にその話をしない"), *Who.ToString()), Before[Who].ContainsByPredicate([](const FString& L) { return L.Contains(TEXT("お触れ")); }));
		const FEvsTalkerDef* Talker = TfkFind(Data, Who);
		Towns.Add(Talker ? TfkTownTag(Data, Services, *Talker) : 0);
	}
	TestTrue(TEXT("台詞が変わるのは、1 つの町に 1 人"), Towns.Num() == static_cast<int32>(UE_ARRAY_COUNT(Heralds)) && !Towns.Contains(0));
	const TArray<FString> RovanBefore = Game.Talk(TEXT("folk_rovan"));

	Game.Items.Add(TfkCrown);
	Game.Talk(TfkKing, TEXT("talk"), 1);
	TestTrue(TEXT("途中でやめると、おうかんは残り、お触れも出ない"), Game.Items.Contains(TfkCrown) && !Game.Flags.Contains(TfkDecree));
	const TArray<FString> Give = Game.Talk(TfkKing);
	TestTrue(TEXT("王のお触れの文は、決めのとおり"), Give.Contains(FString(TEXT("サイナスの王冠は戻った。王の名において、すべての町に告げる。魔物に追われた民を、門を閉ざさず迎えよ。王冠を取り戻した若者に、力を貸せ。"))));
	TestTrue(TEXT("おうかんを渡し、お触れの印と、その日だけが残る。何ももらわない"), Game.Items.Num() == 0 && Game.Flags.Num() == 2 && Game.Flags.Contains(TfkDecree) && Game.Flags.Contains(TEXT("rumor.day.decree.40")));
	const TArray<FString> KingAfter = Game.Talk(TfkKing);
	TestTrue(TEXT("二度目は、短い一言だけ"), KingAfter.Num() == 1 && KingAfter != KingUsual && KingAfter != Give);

	// 出した日はだれも知らない。次の日に近い町（サイナス城下・ドルフ・モルト）だけ、3 日後に全部の町が知る。
	const TSet<FName> NearHeralds = { TEXT("folk_neris"), TEXT("folk_vesca"), TEXT("folk_rikke") };
	for (const int32 Day : { 0, 1, 2 })
	{
		Game.Today = 40 + Day;
		for (const FName Who : Heralds)
		{
			const bool bKnows = Day >= 1 && NearHeralds.Contains(Who);
			TestEqual(FString::Printf(TEXT("%s が %d 日後にお触れを知っているか"), *Who.ToString(), Day), Game.Talk(Who) != Before[Who], bKnows);
		}
	}
	Game.Today = 43;
	for (const FName Who : Heralds)
	{
		const TArray<FString> After = Game.Talk(Who);
		TArray<FString> Rest = After;
		if (TestEqual(FString::Printf(TEXT("%s の台詞が 1 つ増える"), *Who.ToString()), After.Num(), Before[Who].Num() + 1))
		{
			TestTrue(FString::Printf(TEXT("%s は、先にお触れの話をする"), *Who.ToString()), After[0].Contains(TEXT("お触れ")));
			Rest.RemoveAt(0);
			TestTrue(FString::Printf(TEXT("%s の、もとの台詞は消えない"), *Who.ToString()), Rest == Before[Who]);
		}
	}
	TestTrue(TEXT("同じ町のもう 1 人（ロヴァン）は変わらない"), Game.Talk(TEXT("folk_rovan")) == RovanBefore);
	TestEqual(TEXT("町の人と話しても、印は増えない"), Game.Flags.Num(), 2);

	// レオルト：火を渡す話が先。渡したあとも、お触れの話をする。
	Game.Items.Add(TEXT("key_rora_no_hi"));
	const TArray<FString> Fire = Game.Talk(TEXT("folk_reort"));
	TestTrue(TEXT("ローラのひを持っていれば、火の話が先"), Fire.Num() > 0 && !Fire[0].Contains(TEXT("お触れ")));
	Game.Items.Empty();
	Game.Flags.Add(TEXT("story.fate_steel"));
	const TArray<FString> Steel = Game.Talk(TEXT("folk_reort"));
	TestTrue(TEXT("鋼のあとも、お触れの話と、いつもの一言"), Steel.Num() == 2 && Steel[0].Contains(TEXT("お触れ")));

	// ローランの町長：種火の話が先。火をともしたあと、初めの 1 回だけお触れの話をする（DEC-411）。
	const FName Mayor(TEXT("folk_mayor"));
	const TArray<FString> MayorDecree = { TEXT("お触れは読んだよ。門を閉ざすな、とね。"), TEXT("うちは、戸を閉めたことが無い。開けておくのは、得意なのさ。") };
	const TArray<FString> Ship = { TEXT("いい船だね。桟橋は、いつでも空けておくよ。") };
	const TArray<FString> East = { TEXT("東から逃げてきた人には、塩の小屋を空けた。足りなければ、帆で屋根を張るさ。") };
	Game.Items.Add(TEXT("key_seinaru_fune"));
	TestTrue(TEXT("お触れのあとでも、先に種火をもらえる"), Game.Talk(Mayor).Num() == 5 && Game.Flags.Contains(TEXT("story.ch05_seed")));
	TestTrue(TEXT("火をともすまでは、お触れの話をしない"), Game.Talk(Mayor) != MayorDecree && !Game.Flags.Contains(TEXT("story.folk_mayor_decree")));
	Game.Flags.Add(TEXT("story.ch05_lamp"));
	TestTrue(TEXT("火をともしたあと、まずお触れの話"), Game.Talk(Mayor) == MayorDecree);
	TestTrue(TEXT("次に、船の話"), Game.Talk(Mayor) == Ship);
	TestTrue(TEXT("どちらも一度だけ"), Game.Talk(Mayor) == East && Game.Talk(Mayor) == East);
	return true;
}

// 予言者ルイーダと、ゾラの 4 人（DEC-359(3)・363(2)・398(4)。祈るのは主人公：DEC-361）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTfkProphecyTest, "Evs.Game.TownFolk.Prophecy", TfkFlags)
bool FEvsTfkProphecyTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!TfkLoad(*this, Data))
	{
		return false;
	}
	const FName Louida(TEXT("folk_louida"));
	const FName Sign(TEXT("key_yuusha_no_shirushi"));
	const FName Prophecy(TEXT("story.folk_louida_prophecy"));
	const FName Zora[] = { TEXT("folk_zora_1"), TEXT("folk_zora_2"), TEXT("folk_zora_3"), TEXT("folk_zora_4") };
	const TCHAR* Clues[] = { TEXT("悪霊の森の洞窟の奥で、イドが守っておる"), TEXT("祈るのは、ひかりのしるしを持つ人"), TEXT("すいしょうだまを見せねば"), TEXT("守りを固めて耐えるしかない") };

	FTfkGame Game;
	Game.Data = &Data;
	const TArray<FString> Refuse = Game.Talk(Louida);
	TestTrue(TEXT("しるしが無ければ、何度でも断る"), Refuse.Num() == 1 && Refuse[0].Contains(TEXT("話すことはない")) && Game.Talk(Louida) == Refuse && !Game.Flags.Contains(Prophecy));
	TArray<TArray<FString>> Plain;
	for (const FName Who : Zora)
	{
		Plain.Add(Game.Talk(Who));
	}

	Game.Items.Add(Sign);
	for (int32 Index = 0; Index < static_cast<int32>(UE_ARRAY_COUNT(Zora)); ++Index)
	{
		TestTrue(FString::Printf(TEXT("しるしを持つだけでは、%s はふつうの話のまま"), *Zora[Index].ToString()), Game.Talk(Zora[Index]) == Plain[Index]);
	}
	const TArray<FString> Told = Game.Talk(Louida);
	TestTrue(TEXT("しるしを持って話すと、予言する"), Told.Num() == 1 && Told[0].Contains(TEXT("ゾラの町へ行き、話を聞け")) && Told[0].Contains(TEXT("ルーナとゼナ")) && Game.Flags.Contains(Prophecy));
	TestTrue(TEXT("しるしは減らない"), Game.Items.Contains(Sign));
	const TArray<FString> Again = Game.Talk(Louida);
	TestTrue(TEXT("二度目は、予言を短く繰り返す"), Again.Num() == 1 && Again != Told && Again != Refuse && Again[0].Contains(TEXT("ゾラの町")));
	for (int32 Index = 0; Index < static_cast<int32>(UE_ARRAY_COUNT(Zora)); ++Index)
	{
		const TArray<FString> Clue = Game.Talk(Zora[Index]);
		TestTrue(FString::Printf(TEXT("予言のあと、%s は手掛かりを話す"), *Zora[Index].ToString()), Clue.Num() == 1 && Clue[0].Contains(Clues[Index]));
	}
	return true;
}

// ペンダントをイシュの避難民の母に渡すと、話が聞ける。褒美は無い（DEC-355(5)）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTfkPendantTest, "Evs.Game.TownFolk.Pendant", TfkFlags)
bool FEvsTfkPendantTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!TfkLoad(*this, Data))
	{
		return false;
	}
	const FName Mother(TEXT("folk_ish_mother"));
	const FName Pendant(TEXT("key_pendant"));
	FTfkGame Game;
	Game.Data = &Data;
	Game.SetChapter(TEXT("ch05"), 1);
	const TArray<FString> Usual = Game.Talk(Mother);
	TestEqual(TEXT("ペンダントが無ければ、ふだんの一言"), Usual.Num(), 1);
	Game.Items.Add(Pendant);
	Game.Talk(Mother, TEXT("talk"), 1);
	TestTrue(TEXT("途中でやめると、ペンダントは残る"), Game.Items.Contains(Pendant) && Game.Flags.Num() == 0);
	const TArray<FString> Story = Game.Talk(Mother);
	TestTrue(TEXT("渡すと、話が聞ける"), Story.Num() >= 2 && Story[0].Contains(TEXT("ペンダント")));
	TestTrue(TEXT("ペンダントは無くなり、ほかの品は増えない"), Game.Items.Num() == 0);
	const TArray<FString> After = Game.Talk(Mother);
	TestTrue(TEXT("渡したあとは、別の一言"), After.Num() == 1 && After != Usual);
	TestTrue(TEXT("何度話しても、渡す場面は起きない"), Game.Talk(Mother) == After);
	Game.Flags.Add(TfkDecree);	// 日の無い古い記録と同じ形。もう伝わったとして扱う
	const TArray<FString> Both = Game.Talk(Mother);
	TestTrue(TEXT("渡したあとにお触れが出ても、お触れの話と一言"), Both.Num() == 2 && Both[0].Contains(TEXT("お触れ")) && Both[1] == After[0]);
	return true;
}

// 大賢者バルシーザと娘クコ（DEC-432）：サイナス城下の道具屋のそばに、はじめからいる。語るだけで、頼み事も品も無い。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTfkSagesTest, "Evs.Game.TownFolk.Sages", TfkFlags)
bool FEvsTfkSagesTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!TfkLoad(*this, Data))
	{
		return false;
	}
	const FName Father(TEXT("folk_barsheeza"));
	const FName Daughter(TEXT("folk_kuko"));
	FTfkGame Game;
	Game.Data = &Data;
	for (const FName Who : { Father, Daughter })
	{
		TestEqual(FString::Printf(TEXT("%s は 1 人"), *Who.ToString()), Data.Scenario.Talkers.FilterByPredicate([Who](const FEvsTalkerDef& T) { return T.Id == Who; }).Num(), 1);
		const FEvsTalkerDef* Talker = TfkFind(Data, Who);
		TestTrue(FString::Printf(TEXT("%s は、サイナス城下の道具屋のそばに、はじめからいる"), *Who.ToString()), Talker && Talker->NearService == TEXT("town30_item") && Game.Present(Who));
		const TArray<FString> Lines = Game.Talk(Who);
		TestTrue(FString::Printf(TEXT("%s に話すと語る。何度でも、ぶつかっても同じ"), *Who.ToString()), Lines.Num() >= 2 && Game.Talk(Who) == Lines && Game.Talk(Who, TEXT("bump")) == Lines);
		TestFalse(FString::Printf(TEXT("%s は、依頼人でも、話す目標でもない"), *Who.ToString()), Data.Quests.ContainsByPredicate([Who](const FEvsQuestDef& Q) { return Q.Giver == Who || Q.TargetTalker == Who; }));
	}
	TestTrue(TEXT("話しても、印も品も増えない"), Game.Flags.Num() == 0 && Game.Items.Num() == 0);
	const FString Making = FString::Join(Game.Talk(Father), TEXT(""));
	TestTrue(TEXT("バルシーザは、がんやくの作り方を話す"), Making.Contains(TEXT("がんやく")) && Making.Contains(TEXT("カバズーカ")) && Making.Contains(TEXT("アダン")) && Making.Contains(TEXT("ギネ")));
	const FString Training = FString::Join(Game.Talk(Daughter), TEXT(""));
	TestTrue(TEXT("クコは、79 回の朝日と、クコの水が高いわけを話す"), Training.Contains(TEXT("七十九回")) && Training.Contains(TEXT("クコの水")) && Training.Contains(TEXT("高い")));
	TfkCheckPlace(*this, Data, TEXT("サイナス城下"), { Father, Daughter }, 2.0);
	return true;
}

// 瞑想センター（ヘスカ）のグラ（DEC-358(5)・444）：話すと、ゆうしゃのしるしを 1 回だけくれる。それで、ルイーダの予言とゾラの手掛かりが聞ける。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTfkGuraTest, "Evs.Game.TownFolk.Gura", TfkFlags)
bool FEvsTfkGuraTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!TfkLoad(*this, Data))
	{
		return false;
	}
	const FName Gura(TEXT("folk_gura"));
	const FName Louida(TEXT("folk_louida"));
	const FName Sign(TEXT("key_yuusha_no_shirushi"));
	const FName Zora[] = { TEXT("folk_zora_1"), TEXT("folk_zora_2"), TEXT("folk_zora_3"), TEXT("folk_zora_4") };
	TestEqual(TEXT("グラは 1 人"), Data.Scenario.Talkers.FilterByPredicate([Gura](const FEvsTalkerDef& T) { return T.Id == Gura; }).Num(), 1);
	const FEvsTalkerDef* Def = TfkFind(Data, Gura);
	if (!TestNotNull(TEXT("グラがいる"), Def))
	{
		return false;
	}
	TestEqual(TEXT("名前"), Def->Name, FString(TEXT("グラ")));
	TestEqual(TEXT("ヘスカ（札 54）に立つ"), TfkTownTag(Data, TfkServices(Data), *Def), 54);

	FTfkGame Game;
	Game.Data = &Data;
	TestTrue(TEXT("はじめからいる"), Game.Present(Gura));
	const TArray<FString> Refuse = Game.Talk(Louida);
	TArray<TArray<FString>> Plain;
	for (const FName Who : Zora)
	{
		Plain.Add(Game.Talk(Who));
	}

	Game.Talk(Gura, TEXT("talk"), 1);
	TestTrue(TEXT("途中でやめると、もらえない"), Game.Items.Num() == 0);
	const TArray<FString> First = Game.Talk(Gura);
	TestTrue(TEXT("最後まで聞くと、しるしだけを 1 つもらう"), First.Num() >= 2 && Game.Items.Num() == 1 && Game.Items.Contains(Sign) && Game.Given == 1);
	TestTrue(TEXT("もらった文と、見せる相手が出る"), First.Last().Contains(TEXT("ゆうしゃのしるし")) && FString::Join(First, TEXT("")).Contains(TEXT("ルイーダ")));
	const TArray<FString> After = Game.Talk(Gura);
	TestTrue(TEXT("二度目からは、見せる相手を短く言うだけ"), After.Num() == 1 && After != First && After[0].Contains(TEXT("ルイーダ")));
	TestTrue(TEXT("何度話しても、ぶつかっても同じで、もう増えない"), Game.Talk(Gura) == After && Game.Talk(Gura, TEXT("bump")) == After && Game.Given == 1);

	const TArray<FString> Told = Game.Talk(Louida);
	TestTrue(TEXT("そのしるしで、ルイーダが予言する"), Told != Refuse && Told.Num() == 1 && Told[0].Contains(TEXT("ゾラの町へ行き、話を聞け")));
	for (int32 Index = 0; Index < static_cast<int32>(UE_ARRAY_COUNT(Zora)); ++Index)
	{
		const TArray<FString> Clue = Game.Talk(Zora[Index]);
		TestTrue(FString::Printf(TEXT("%s は、ふつうの話でなく手掛かりを話す"), *Zora[Index].ToString()), Clue.Num() == 1 && Clue != Plain[Index]);
	}
	TestTrue(TEXT("予言のあとも、しるしは残り、グラは同じ一言"), Game.Items.Contains(Sign) && Game.Talk(Gura) == After);

	TfkCheckPlace(*this, Data, TEXT("ヘスカ"), { Gura }, 5.5);
	return true;
}

// ラムルーンの神殿の脇の、笛作りの神官（DEC-447(6)）：語るだけで、品も印も値引きも無い。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTfkFlutePriestTest, "Evs.Game.TownFolk.FlutePriest", TfkFlags)
bool FEvsTfkFlutePriestTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!TfkLoad(*this, Data))
	{
		return false;
	}
	const FName Priest(TEXT("folk_flute_priest"));
	TestEqual(TEXT("笛作りの神官は 1 人"), Data.Scenario.Talkers.FilterByPredicate([Priest](const FEvsTalkerDef& T) { return T.Id == Priest; }).Num(), 1);
	const FEvsTalkerDef* Def = TfkFind(Data, Priest);
	if (!TestNotNull(TEXT("笛作りの神官がいる"), Def))
	{
		return false;
	}
	const TArray<FEvsServiceDef> Services = TfkServices(Data);
	const FEvsServiceDef* Near = Services.FindByPredicate([Def](const FEvsServiceDef& S) { return S.Id == Def->NearService; });
	TestTrue(TEXT("神殿の神官の施設のそばに立つ"), Near && Near->Kind == EEvsServiceKind::CharmPriest);
	const int32 Tag = TfkTownTag(Data, Services, *Def);
	const FEvsTownFacilityDef* Town = Data.Towns.Towns.FindByPredicate([Tag](const FEvsTownFacilityDef& T) { return T.Tag == Tag; });
	TestTrue(TEXT("その町の道具屋は、かぜの笛を売っている"), Town && Town->ItemShop.Contains(TEXT("tool_kaze_no_fue")));

	FTfkGame Game;
	Game.Data = &Data;
	TestTrue(TEXT("はじめからいる"), Game.Present(Priest));
	const TArray<FString> Lines = Game.Talk(Priest);
	const FString Whole = FString::Join(Lines, TEXT(""));
	TestTrue(TEXT("化石から笛を作る話をする"), Lines.Num() >= 2 && Whole.Contains(TEXT("化石")) && Whole.Contains(TEXT("かぜの笛")));
	TestTrue(TEXT("何度話しても、ぶつかっても同じ"), Game.Talk(Priest) == Lines && Game.Talk(Priest, TEXT("bump")) == Lines);
	TestTrue(TEXT("印も品も増えない"), Game.Flags.Num() == 0 && Game.Items.Num() == 0);
	TestFalse(TEXT("依頼人でも、話す目標でもない"), Data.Quests.ContainsByPredicate([Priest](const FEvsQuestDef& Q) { return Q.Giver == Priest || Q.TargetTalker == Priest; }));
	TfkCheckPlace(*this, Data, TEXT("ラムルーン"), { Priest }, 5.5);
	return true;
}

// メモルの宿の主人（DEC-452）：初めての客に、世界地図を 1 回だけ渡す。メモルが無い今の世界（W1）には立たない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTfkMemolInnkeeperTest, "Evs.Game.TownFolk.MemolInnkeeper", TfkFlags)
bool FEvsTfkMemolInnkeeperTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!TfkLoad(*this, Data))
	{
		return false;
	}
	const FName Keeper(TEXT("folk_memol_innkeeper"));
	const FName WorldMap(TEXT("key_world_map"));
	const FEvsTalkerDef* Def = TfkFind(Data, Keeper);
	if (!TestNotNull(TEXT("宿の主人がいる"), Def))
	{
		return false;
	}
	auto TownName = [this, Def](const TCHAR* WorldId)
	{
		FEvsWorldDoc Doc;
		TArray<FString> Errors;
		TestTrue(FString::Printf(TEXT("世界 %s を読める"), WorldId), EvsWorldDocIO::Load(FPaths::ProjectDir() / TEXT("WorldData") / WorldId, Doc, Errors));
		const FEvsTownDef* Town = Doc.Towns.FindByPredicate([Def](const FEvsTownDef& T) { return T.Id == Def->Town; });
		return Town ? Town->Name : FString();
	};
	TestEqual(TEXT("広い世界（W2）では、メモルに立つ"), TownName(TEXT("W2")), FString(TEXT("メモル")));
	TestTrue(TEXT("いまの世界（W1）には、その町が無い"), TownName(TEXT("W1")).IsEmpty());

	FTfkGame Game;
	Game.Data = &Data;
	Game.Talk(Keeper, TEXT("talk"), 2);
	TestTrue(TEXT("途中でやめると、もらえない"), Game.Items.Num() == 0);
	const TArray<FString> First = Game.Talk(Keeper);
	TestTrue(TEXT("最後まで聞くと、世界地図だけを 1 つもらう"), First.Num() >= 2 && Game.Items.Num() == 1 && Game.Items.Contains(WorldMap) && Game.Given == 1);
	TestTrue(TEXT("もらった文が出る"), First.Num() > 0 && First.Last().Contains(TEXT("世界地図")));
	const TArray<FString> After = Game.Talk(Keeper);
	TestTrue(TEXT("二度目からは一言だけ。ぶつかっても、もう増えない"), After.Num() == 1 && After != First && Game.Talk(Keeper, TEXT("bump")) == After && Game.Given == 1);

	int32 Givers = 0;
	for (const FEvsTalkerDef& Talker : Data.Scenario.Talkers)
	{
		FTfkGame Other;
		Other.Data = &Data;
		Other.Talk(Talker.Id);
		Givers += Other.Items.Contains(WorldMap) ? 1 : 0;
	}
	TestEqual(TEXT("世界地図をくれるのは、この人だけ"), Givers, 1);
	return true;
}

// 氷の宮殿のレーナ（DEC-454）：エルダを倒して手に入る「まじょのしるし」を見せると、ふういんのしょを 1 回だけくれる。印は手元に残る。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTfkLenaTest, "Evs.Game.TownFolk.Lena", TfkFlags)
bool FEvsTfkLenaTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!TfkLoad(*this, Data))
	{
		return false;
	}
	const FName Lena(TEXT("folk_lena"));
	const FName Seal(TEXT("key_majo_no_shirushi"));
	const FName Book(TEXT("key_fuuin_no_sho"));
	const FEvsTalkerDef* Def = TfkFind(Data, Lena);
	if (!TestNotNull(TEXT("レーナがいる"), Def))
	{
		return false;
	}

	FTfkGame Game;
	Game.Data = &Data;
	const TArray<FString> Waiting = Game.Talk(Lena);
	TestTrue(TEXT("印が無いと、待っている話だけで、何ももらえない"), Waiting.Num() >= 1 && Game.Items.Num() == 0 && Game.Talk(Lena) == Waiting);
	Game.Items.Add(Seal);
	Game.Talk(Lena, TEXT("talk"), 1);
	TestFalse(TEXT("途中でやめると、もらえない"), Game.Items.Contains(Book));
	const TArray<FString> First = Game.Talk(Lena);
	TestTrue(TEXT("印を見せると、本を 1 つもらう"), First.Num() >= 2 && Game.Items.Contains(Book) && Game.Given == 1 && First.Last().Contains(TEXT("ふういんのしょ")));
	TestTrue(TEXT("印は、塔の関門に使うので手元に残る"), Game.Items.Contains(Seal));
	const TArray<FString> After = Game.Talk(Lena);
	TestTrue(TEXT("二度目からは一言だけ。もう増えない"), After.Num() == 1 && Game.Talk(Lena, TEXT("bump")) == After && Game.Given == 1);

	// 立ち位置：いまの世界の洞窟で、泉のある部屋の床の上。泉・詩人・宝箱から離れている。
	FEvsWorldDoc Doc;
	TArray<FString> Errors;
	TestTrue(TEXT("世界 W1 を読める"), EvsWorldDocIO::Load(FPaths::ProjectDir() / TEXT("WorldData/W1"), Doc, Errors));
	const FEvsWorldDungeon* Cave = Doc.Dungeons.Dungeons.FindByPredicate([](const FEvsWorldDungeon& D) { return D.Key == TEXT("icepalace_cave"); });
	FVector2D SpringM;
	if (!TestTrue(TEXT("氷の宮殿の洞窟に、泉の場所がある"), Cave && EvsDungeonPlacement::SpringSpot(*Cave, SpringM)))
	{
		return false;
	}
	TestEqual(TEXT("その泉のそばに立つ"), Def->NearService, FName(TEXT("dungeon_icepalace_cave_spring")));
	const FVector2D At = SpringM + FVector2D(Def->Location);
	const FIntPoint Cell = EvsDungeon::CellAtM(Cave->Layout, At);
	TestTrue(TEXT("部屋の床の上"), EvsDungeon::CellAt(Cave->Layout, Cell.X, Cell.Y) == EvsDungeon::Room);
	TestTrue(TEXT("泉から 5.5m 以上"), FVector2D::Distance(At, SpringM) >= 5.5);
	for (const FEvsTalkerDef& Other : Data.Scenario.Talkers)
	{
		if (Other.Id != Lena && Other.NearService == Def->NearService)
		{
			TestTrue(TEXT("同じ泉の人から 5.5m 以上"), FVector2D::Distance(FVector2D(Other.Location), FVector2D(Def->Location)) >= 5.5);
		}
	}
	for (const FEvsWorldChest& Chest : Cave->Chests)
	{
		TestTrue(TEXT("宝箱から 5.5m 以上"), FVector2D::Distance(At, Chest.Center) >= 5.5);
	}
	return true;
}

// ガレリアの町の西側の宝箱（DEC-453）。建物・街路・施設・町の人と重ならない（町に立つ人と同じ確かめ方）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTfkGaleriaChestTest, "Evs.Game.TownFolk.GaleriaChest", TfkFlags)
bool FEvsTfkGaleriaChestTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!TfkLoad(*this, Data))
	{
		return false;
	}
	const FEvsChestDef* Chest = Data.Scenario.Chests.FindByPredicate([](const FEvsChestDef& C) { return C.Id == TEXT("chest_galeria_megamizou"); });
	if (!TestNotNull(TEXT("宝箱がある"), Chest))
	{
		return false;
	}
	TestTrue(TEXT("中身は、めがみぞう 1 つ。初めから開く"), Chest->Item == TEXT("key_megamizou") && Chest->Count == 1 && Chest->Items.Num() == 0 && Chest->OpenFlag.IsNone());
	TestTrue(TEXT("町の中心より西（+Y が東）"), Chest->Location.Y < -20.0);
	FEvsTalkerDef Stand;
	Stand.Id = Chest->Id;
	Stand.Name = TEXT("宝箱");
	Stand.Town = Chest->Town;
	Stand.Location = Chest->Location;
	Data.Scenario.Talkers.Add(Stand);
	TfkCheckPlace(*this, Data, TEXT("ガレリア"), { Stand.Id }, 5.5);
	return true;
}

// 雇い場のそばに立つ傭兵の立ち位置（DEC-447）。雇い場や店の前に立ったとき、傭兵が先に選ばれないだけ離れている。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTfkMercenaryPlaceTest, "Evs.Game.TownFolk.MercenaryPlace", TfkFlags)
bool FEvsTfkMercenaryPlaceTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!TfkLoad(*this, Data))
	{
		return false;
	}
	const TArray<FEvsTalkerDef> Standing = EvsServices::HireTalkers(TfkServices(Data), Data.People);
	for (const TPair<const TCHAR*, const TCHAR*>& Hall : { TPair<const TCHAR*, const TCHAR*>(TEXT("サイナス城下"), TEXT("town30_recruit")), TPair<const TCHAR*, const TCHAR*>(TEXT("シバイ"), TEXT("town20_recruit")), TPair<const TCHAR*, const TCHAR*>(TEXT("ラムルーン"), TEXT("town3_recruit")) })
	{
		TArray<FName> Here;
		for (const FEvsTalkerDef& Talker : Standing)
		{
			if (Talker.NearService == FName(Hall.Value))
			{
				Here.Add(Talker.Id);
			}
		}
		TestTrue(FString::Printf(TEXT("%s の雇い場に傭兵が立つ"), Hall.Key), Here.Num() > 0);
		TfkCheckPlace(*this, Data, Hall.Key, Here, 2.0);
	}
	return true;
}

#endif
