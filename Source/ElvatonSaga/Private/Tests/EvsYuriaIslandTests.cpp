// ユリア島の試験（手引き 41。DEC-446・460）：霧・虹の橋・神殿・台本。
// 確かめるのは遊べるかどうか：種を使う前は神殿へ渡れず、使うと、岬から神殿のラナの前まで 30 度以下の坂だけで歩けること（W1・W2）、
// 種は切れ目でだけ減り、橋は印のとおりに出て、読み直しても残ること、台本が品と印を決めたとおりに動かすこと。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Engine/GameInstance.h"
#include "Components/CapsuleComponent.h"
#include "UObject/Package.h"
#include "EvsYuriaIsland.h"
#include "EvsYuriaIslandActors.h"
#include "EvsGroundSubsystem.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsGameFramework.h"
#include "EvsSpecialTerrainActor.h"
#include "EvsUnitSubsystem.h"
#include "EvsDungeonPlacement.h"
#include "EvsWorldDoc.h"
#include "EvsWorldGen.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsYuriaIslandTest
{
	const EAutomationTestFlags Flags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
	const TCHAR* const Risen = TEXT("story.yuria_risen");
	const TCHAR* const Rainbow = TEXT("story.yuria_rainbow");
	const TCHAR* const Seed = TEXT("key_niji_no_tane");

	FEvsYuriaIslandDef Island(const TCHAR* World, const FVector2D& From)
	{
		FEvsYuriaIslandDef Def;
		Def.World = World;
		Def.RisenFlag = Risen;
		Def.BridgeFlag = Rainbow;
		Def.Item = Seed;
		Def.Fog.MinX = From.X + 100.0;
		Def.Fog.MinY = From.Y - 100.0;
		Def.Fog.MaxX = From.X + 300.0;
		Def.Fog.MaxY = From.Y + 100.0;
		Def.UseAt = From;
		Def.BridgeFrom = From;
		Def.BridgeTo = From + FVector2D(100.0, 0.0);
		Def.Temple = From + FVector2D(200.0, 0.0);
		FEvsChapterLineDef Line;
		Line.Text = TEXT("橋だ。");
		Def.BridgeScene = { Line };
		return Def;
	}

	FEvsRaisedDeck DeckOf(const FEvsYuriaIslandDef& Def, const UEvsGroundSubsystem& Ground)
	{
		FEvsRaisedDeck Deck;
		Deck.StartM = Def.BridgeFrom;
		Deck.EndM = Def.BridgeTo;
		Deck.HalfWidthM = Def.BridgeWidthM * 0.5;
		Deck.HeightsM = EvsYuriaIsland::DeckHeights(Def, [&Ground](double X, double Y) { return Ground.GetGroundZ(X * 100.0, Y * 100.0) * 0.01; });
		return Deck;
	}

	bool InWall(const FVector2D& OffsetM)
	{
		return EvsYuriaIsland::TempleWalls().ContainsByPredicate([&OffsetM](const FBox2D& Wall)
		{
			return OffsetM.X > Wall.Min.X - 0.5 && OffsetM.X < Wall.Max.X + 0.5 && OffsetM.Y > Wall.Min.Y - 0.5 && OffsetM.Y < Wall.Max.Y + 0.5;
		});
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsYuriaRulesTest, "Evs.Game.Yuria.Rules", EvsYuriaIslandTest::Flags)
bool FEvsYuriaRulesTest::RunTest(const FString& Parameters)
{
	using namespace EvsYuriaIslandTest;
	const TSet<FName> Items = { Seed };
	TArray<FString> Errors;
	FEvsYuriaIslandFile Good;
	Good.Islands = { Island(TEXT("A"), FVector2D::ZeroVector), Island(TEXT("B"), FVector2D(5.0, 5.0)) };
	TestTrue(TEXT("正しい表は通る"), EvsYuriaIsland::Validate(Good, Items, Errors) && Errors.Num() == 0);
	auto Refused = [&](const TCHAR* What, TFunctionRef<void(FEvsYuriaIslandDef&)> Change, const TCHAR* Text)
	{
		FEvsYuriaIslandFile File = Good;
		Change(File.Islands[0]);
		Errors.Reset();
		TestTrue(FString::Printf(TEXT("%s は断る"), What), !EvsYuriaIsland::Validate(File, Items, Errors) && Errors.ContainsByPredicate([Text](const FString& E) { return E.Contains(Text); }));
	};
	Refused(TEXT("同じ世界の 2 行"), [](FEvsYuriaIslandDef& D) { D.World = TEXT("B"); }, TEXT("world"));
	Refused(TEXT("2 つの印が同じ"), [](FEvsYuriaIslandDef& D) { D.BridgeFlag = D.RisenFlag; }, TEXT("別々の印"));
	Refused(TEXT("無い品"), [](FEvsYuriaIslandDef& D) { D.Item = TEXT("no_item"); }, TEXT("no_item"));
	Refused(TEXT("細すぎる霧"), [](FEvsYuriaIslandDef& D) { D.Fog.MaxX = D.Fog.MinX + 60.0; }, TEXT("fog"));
	Refused(TEXT("種を使う所から離れた橋"), [](FEvsYuriaIslandDef& D) { D.UseAt.Y += 30.0; }, TEXT("useAt"));
	Refused(TEXT("本文の無い台詞"), [](FEvsYuriaIslandDef& D) { D.BridgeScene[0].Text = TEXT(" "); }, TEXT("bridgeScene"));

	// 床：両端は地面に合い、真ん中が弓なりに高い。
	const FEvsYuriaIslandDef& Def = Good.Islands[0];
	const TArray<double> Heights = EvsYuriaIsland::DeckHeights(Def, [](double X, double) { return X < 50.0 ? 20.0 : 10.0; });
	TestTrue(TEXT("床の両端は、岸の高さに合う"), FMath::IsNearlyEqual(Heights[0], 20.0) && FMath::IsNearlyEqual(Heights.Last(), 10.0));
	TestTrue(TEXT("真ん中は、岸を結ぶ線より 12m 高い"), FMath::IsNearlyEqual(Heights[Heights.Num() / 2], 27.0, 0.01));
	// 床の上だけ、海の上を歩ける。床より高い地面は、地面のまま。
	UEvsGroundSubsystem* Ground = NewObject<UEvsGroundSubsystem>(GetTransientPackage());
	FEvsRaisedDeck Deck;
	Deck.StartM = Def.BridgeFrom;
	Deck.EndM = Def.BridgeTo;
	Deck.HalfWidthM = 3.0;
	Deck.HeightsM = Heights;
	TestTrue(TEXT("架かる前は、地面の高さ"), Ground->GetGroundZ(5000.0, 0.0) == 0.0 && !Ground->IsOnRaisedDeck(5000.0, 0.0));
	Ground->SetRaisedDecks({ Deck });
	TestTrue(TEXT("架かると、床の高さ"), FMath::IsNearlyEqual(Ground->GetGroundZ(5000.0, 0.0), 2700.0, 1.0) && Ground->IsOnRaisedDeck(5000.0, 290.0));
	TestTrue(TEXT("床の横と先は、地面のまま"), !Ground->IsOnRaisedDeck(5000.0, 310.0) && !Ground->IsOnRaisedDeck(-10.0, 0.0) && !Ground->IsOnRaisedDeck(10010.0, 0.0) && Ground->GetGroundZ(5000.0, 310.0) == 0.0);
	for (double& Height : Deck.HeightsM) { Height = -5.0; }
	Ground->SetRaisedDecks({ Deck });
	TestTrue(TEXT("地面のほうが高ければ、地面の高さ"), Ground->GetGroundZ(5000.0, 0.0) == 0.0);

	// 種を使える所。
	const auto None = [](FName) { return false; };
	TestTrue(TEXT("切れ目から 4m までは使える"), EvsYuriaIsland::CanPlant(Def, Def.UseAt + FVector2D(0.0, 3.9), None));
	TestFalse(TEXT("離れると使えない"), EvsYuriaIsland::CanPlant(Def, Def.UseAt + FVector2D(0.0, 4.1), None));
	TestFalse(TEXT("架かったあとは使えない"), EvsYuriaIsland::CanPlant(Def, Def.UseAt, [](FName Flag) { return Flag == FName(Rainbow); }));

	// 場所の書き方：話せる人の place と、宝箱の dungeon。
	FEvsTalkerDef Talker;
	Talker.Id = TEXT("t");
	Talker.Name = TEXT("人");
	Talker.Place = EvsYuriaIsland::TemplePlace();
	Errors.Reset();
	TestTrue(TEXT("神殿に立つ人は通る"), EvsDialogue::ValidateTalkers({ Talker }, Errors));
	Talker.Town = TEXT("TWN-000008");
	TestFalse(TEXT("町と神殿の両方は断る"), EvsDialogue::ValidateTalkers({ Talker }, Errors));
	Talker.Town.Reset();
	Talker.Place = TEXT("nowhere");
	TestFalse(TEXT("知らない場所は断る"), EvsDialogue::ValidateTalkers({ Talker }, Errors));
	FEvsChestDef Chest;
	Chest.Id = TEXT("c");
	Chest.Item = Seed;
	Chest.Dungeon = TEXT("yuria_cave");
	Chest.Spot = TEXT("far");
	TestTrue(TEXT("ダンジョンの中の箱は通る"), EvsChest::Validate({ Chest }, Items, Errors));
	Chest.Spot.Reset();
	TestFalse(TEXT("部屋の無い箱は断る"), EvsChest::Validate({ Chest }, Items, Errors));
	Chest.Spot = TEXT("far");
	Chest.Town = TEXT("TWN-000008");
	TestFalse(TEXT("町とダンジョンの両方は断る"), EvsChest::Validate({ Chest }, Items, Errors));
	return true;
}

// 本物の台本：島が現れる・門が開く・たま 3 つがしるしになる・しるしをもらう・予言・書を預ける。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsYuriaEventsTest, "Evs.Game.Yuria.Events", EvsYuriaIslandTest::Flags)
bool FEvsYuriaEventsTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	TArray<FString> LoadErrors;
	if (!TestTrue(TEXT("実際のマスターデータが読める"), Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), LoadErrors)))
	{
		for (const FString& Error : LoadErrors) { AddError(Error); }
		return false;
	}
	for (const FEvsEventError& Error : Data.EventErrors) { AddError(Error.ToString()); }
	TSet<FName> Bag, FlagsNow;
	auto Talk = [&](const TCHAR* Who)
	{
		TArray<FString> Shown;
		const FEvsEventDef* Event = Data.FindEvent(Who, TEXT("talk"));
		if (!TestNotNull(*(FString(Who) + TEXT(" の台本がある")), Event))
		{
			return FString();
		}
		EvsEvent::FContext Context;
		Context.HasFlag = [&](FName Flag) { return FlagsNow.Contains(Flag); };
		Context.HasItem = [&](FName Item) { return Bag.Contains(Item); };
		Context.HasRoom = [](FName) { return true; };
		Context.AddItem = [&](FName Item) { Bag.Add(Item); };
		Context.RemoveItem = [&](FName Item) { Bag.Remove(Item); };
		Context.SetFlag = [&](FName Flag) { FlagsNow.Add(Flag); };
		EvsEvent::FRunner Runner;
		FName Speaker;
		FString Line;
		EvsEvent::FRunner::EStop Stop = Runner.Start(*Event, Context, Speaker, Line);
		for (int32 Guard = 0; Guard < 30 && Stop != EvsEvent::FRunner::EStop::Finished; ++Guard)
		{
			Shown.Add(Line);
			Line.Reset();
			Stop = Runner.Continue(Context, Speaker, Line);
		}
		return FString::Join(Shown, TEXT(" | "));
	};
	const FName Statue(TEXT("key_megamizou")), Risen(EvsYuriaIslandTest::Risen), Lana(TEXT("story.lana_talked"));
	const FName Green(TEXT("key_midori_no_tama")), Red(TEXT("key_aka_no_tama")), Blue(TEXT("key_ao_no_tama")), Light(TEXT("key_hikari_no_shirushi"));
	const FName Brave(TEXT("key_yuusha_no_shirushi")), Prophecy(TEXT("story.louida_prophecy")), Book(TEXT("key_jumon_no_sho"));

	Talk(TEXT("doros_priest"));
	TestFalse(TEXT("めがみぞうが無ければ、島は現れない"), FlagsNow.Contains(Risen));
	Bag = { Statue };
	Talk(TEXT("doros_priest"));
	TestTrue(TEXT("めがみぞうを見せると島が現れ、像は残る"), FlagsNow.Contains(Risen) && Bag.Contains(Statue));

	Bag = { Green, Red, Blue };
	Talk(TEXT("lana"));
	TestTrue(TEXT("ラナとの 1 回目で門が開く。たまは、まだ減らない"), FlagsNow.Contains(Lana) && Bag.Num() == 3);
	for (const FName Missing : { Green, Red, Blue })
	{
		Bag = { Green, Red, Blue };
		Bag.Remove(Missing);
		Talk(TEXT("lana"));
		TestTrue(Missing.ToString() + TEXT(" が足りなければ、何も減らず、しるしも出ない"), Bag.Num() == 2 && !Bag.Contains(Light));
	}
	Bag = { Green, Red, Blue };
	Talk(TEXT("lana"));
	TestTrue(TEXT("3 つそろうと、ひかりのしるし 1 つになる"), Bag.Num() == 1 && Bag.Contains(Light));
	Bag.Append(TSet<FName>{ Green, Red, Blue });
	Talk(TEXT("lana"));
	TestEqual(TEXT("しるしを持っている間は、たまを取らない"), Bag.Num(), 4);

	Bag.Reset();
	TestTrue(TEXT("しるしが無ければ、ルイーダは話さない"), Talk(TEXT("louida")).Contains(TEXT("話すことはない")) && !FlagsNow.Contains(Prophecy));
	Talk(TEXT("gura"));
	TestTrue(TEXT("グラが、ゆうしゃのしるしをくれる"), Bag.Num() == 1 && Bag.Contains(Brave));
	const FString Words = Talk(TEXT("louida"));
	TestTrue(TEXT("しるしがあれば予言する"), Words.Contains(TEXT("ゾラの町")) && Words.Contains(TEXT("あんこくのしょ")) && Words.Contains(TEXT("ひかりのしるし")) && FlagsNow.Contains(Prophecy) && Bag.Contains(Brave));
	for (const TCHAR* Who : { TEXT("doros_priest"), TEXT("lana"), TEXT("gura"), TEXT("louida") })
	{
		const FEvsEventDef* Event = Data.FindEvent(Who, TEXT("talk"));
		TestTrue(FString(Who) + TEXT(" は、ラゴンの名を出さない"), Event && !EvsEvent::ToJson(*Event).Contains(TEXT("ラゴン")));
	}

	Bag = { Book };
	const FString First = Talk(TEXT("temple_gura_thunder"));
	TestTrue(TEXT("サーラの神官が、じゅもんのしょを預かる"), First.Contains(TEXT("神殿を呼びもどす書")) && Bag.Num() == 0 && FlagsNow.Contains(FName(TEXT("story.sara_book"))));
	Talk(TEXT("temple_gura_thunder"));
	TestTrue(TEXT("そのあとも、サンダーのまきものはもらえる"), Bag.Contains(FName(TEXT("scroll_thunder"))));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldRainbowTest, "Evs.Game.World.Rainbow", EvsYuriaIslandTest::Flags)
bool FEvsWorldRainbowTest::RunTest(const FString& Parameters)
{
	using namespace EvsYuriaIslandTest;
	for (const TCHAR* World : { TEXT("W1"), TEXT("W2") })
	{
		const FString W = FString(World) + TEXT("：");
		FEvsMasterData Data;
		TArray<FString> Errors;
		FEvsWorldDoc Doc;
		if (!TestTrue(W + TEXT("データと世界を読める"), Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors)
			&& EvsWorldDocIO::Load(FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData") / World), Doc, Errors)))
		{
			return false;
		}
		const FEvsYuriaIslandDef* Def = EvsYuriaIsland::Find(Data.YuriaIsland, World);
		const FEvsPierDef* Pier = Data.Towns.FarPiers.FindByPredicate([World](const FEvsPierDef& P) { return P.World == World && P.Name == TEXT("ユリア島"); });
		const FEvsWorldDungeon* Cave = Doc.Dungeons.Dungeons.FindByPredicate([](const FEvsWorldDungeon& D) { return D.Key == TEXT("yuria_cave"); });
		if (!TestTrue(W + TEXT("島・桟橋・洞窟がある"), Def && Pier && Cave))
		{
			return false;
		}
		UEvsGroundSubsystem* Ground = NewObject<UEvsGroundSubsystem>(GetTransientPackage());
		Ground->SetSampler(MakeShared<FEvsTerrainSampler, ESPMode::ThreadSafe>(Doc.MakeTerrainSampler()));

		// 桟橋から歩き始めて、入れない水を避け、30 度以下の段だけで着ける 2m の升。
		constexpr double CellM = 2.0;
		const FVector2D Min(Def->UseAt.X - 100.0, Def->Temple.Y - 160.0);
		const int32 CountX = static_cast<int32>((Def->Temple.X + 100.0 - Min.X) / CellM), CountY = static_cast<int32>((Pier->Location.Y + 160.0 - Min.Y) / CellM);
		auto CellOf = [&](const FVector2D& P) { return FIntPoint(FMath::FloorToInt32((P.X - Min.X) / CellM), FMath::FloorToInt32((P.Y - Min.Y) / CellM)); };
		auto Walk = [&]()
		{
			TArray<float> Z;
			TArray<uint8> Seen;
			Z.SetNumZeroed(CountX * CountY);
			Seen.SetNumZeroed(CountX * CountY);	// 1＝入れない、2＝着いた
			for (int32 X = 0; X < CountX; ++X)
			{
				for (int32 Y = 0; Y < CountY; ++Y)
				{
					const FVector2D P = Min + FVector2D(X + 0.5, Y + 0.5) * CellM;
					Z[X * CountY + Y] = static_cast<float>(Ground->GetGroundZ(P.X * 100.0, P.Y * 100.0) * 0.01);
					Seen[X * CountY + Y] = Ground->IsBlockedAt(P.X * 100.0, P.Y * 100.0) || InWall(P - Def->Temple) ? 1 : 0;
				}
			}
			TArray<FIntPoint> Queue = { CellOf(Pier->Location) };
			Seen[Queue[0].X * CountY + Queue[0].Y] = 2;
			for (int32 Head = 0; Head < Queue.Num(); ++Head)
			{
				const FIntPoint Cell = Queue[Head];
				for (const FIntPoint& Step : { FIntPoint(1, 0), FIntPoint(-1, 0), FIntPoint(0, 1), FIntPoint(0, -1) })
				{
					const FIntPoint Next(Cell.X + Step.X, Cell.Y + Step.Y);
					if (Next.X >= 0 && Next.Y >= 0 && Next.X < CountX && Next.Y < CountY && Seen[Next.X * CountY + Next.Y] == 0
						&& FMath::Abs(Z[Next.X * CountY + Next.Y] - Z[Cell.X * CountY + Cell.Y]) <= CellM * FMath::Tan(FMath::DegreesToRadians(30.0)))
					{
						Seen[Next.X * CountY + Next.Y] = 2;
						Queue.Add(Next);
					}
				}
			}
			return Seen;
		};
		auto Reached = [&](const TArray<uint8>& Seen, const FVector2D& P) { const FIntPoint C = CellOf(P); return Seen[C.X * CountY + C.Y] == 2; };

		TArray<uint8> Seen = Walk();
		TestTrue(W + TEXT("桟橋から洞窟の口へ歩ける"), Reached(Seen, EvsDungeon::CellCenterM(Cave->Layout, EvsDungeon::FindCells(Cave->Layout, EvsDungeon::Entrance)[0])));
		TestTrue(W + TEXT("桟橋から、種を使う所へ歩ける"), Reached(Seen, Def->UseAt));
		TestFalse(W + TEXT("種を使う前は、神殿へ渡れない"), Reached(Seen, Def->Temple));
		const FVector2D Middle = (Def->BridgeFrom + Def->BridgeTo) * 0.5;
		TestTrue(W + TEXT("橋の真ん中の下は、入れない海"), Ground->IsBlockedAt(Middle.X * 100.0, Middle.Y * 100.0));

		const double LandM = Ground->GetGroundZ(Def->UseAt.X * 100.0, Def->UseAt.Y * 100.0) * 0.01;
		const FEvsRaisedDeck Deck = DeckOf(*Def, *Ground);
		Ground->SetRaisedDecks({ Deck });
		Seen = Walk();
		TestTrue(W + TEXT("橋が架かると、ラナの前まで歩ける"), Reached(Seen, Def->Temple));
		TestTrue(W + TEXT("北西の小部屋へも歩ける"), Reached(Seen, Def->Temple + FVector2D(16.0, -10.0)));
		TestTrue(W + TEXT("北東の小部屋へも歩ける"), Reached(Seen, Def->Temple + FVector2D(16.0, 10.0)));
		double Start = 0.0;
		Deck.HeightAt(Def->UseAt, Start);
		TestTrue(W + TEXT("種を使う所は、床の始まり。段ができない"), FMath::Abs(Start - LandM) < 0.3);
		const FVector2D Side = (Def->BridgeTo - Def->BridgeFrom).GetSafeNormal() * 100.0;
		const FVector2D MiddleCm = Middle * 100.0, BesideCm = MiddleCm + FVector2D(-Side.Y, Side.X) * 4.0;
		TestTrue(W + TEXT("橋の横の海へは、踏み出せない"), Ground->IsBlockedAt(BesideCm.X, BesideCm.Y) && !Ground->ClampMoveOutOfWater(MiddleCm, BesideCm).Equals(BesideCm, 1.0));
		TestTrue(W + TEXT("橋の上は、進める"), Ground->ClampMoveOutOfWater(MiddleCm, MiddleCm + Side).Equals(MiddleCm + Side, 0.1));

		// 神殿は、平らな所に収まる。
		double Low = 1.0e9, High = -1.0e9;
		for (double X = -EvsYuriaIsland::TempleHalfNorthM; X <= EvsYuriaIsland::TempleHalfNorthM; X += 4.0)
		{
			for (double Y = -EvsYuriaIsland::TempleHalfEastM; Y <= EvsYuriaIsland::TempleHalfEastM; Y += 4.0)
			{
				const double Z = Ground->GetGroundZ((Def->Temple.X + X) * 100.0, (Def->Temple.Y + Y) * 100.0) * 0.01;
				Low = FMath::Min(Low, Z);
				High = FMath::Max(High, Z);
			}
		}
		TestTrue(FString::Printf(TEXT("%s神殿の下は平ら（差 %.2fm）"), *W, High - Low), High - Low < 0.5);

		// 霧：島を囲み、岬の側の陸には掛からない。
		int32 Standing = 0;
		bool bOffCape = true;
		for (const EvsSpecialTerrain::FFogWall& Wall : EvsYuriaIsland::FogRing(*Def))
		{
			const bool bDeep = Ground->IsDeepWaterAt(Wall.AtM.X * 100.0, Wall.AtM.Y * 100.0);
			Standing += bDeep ? 1 : 0;
			bOffCape = bOffCape && (!bDeep || FVector2D::Distance(Wall.AtM, Def->UseAt) > 100.0);
		}
		TestTrue(FString::Printf(TEXT("%s霧は海の上に立つ（%d / %d 区切り）"), *W, Standing, EvsYuriaIsland::FogRing(*Def).Num()), Standing * 10 >= EvsYuriaIsland::FogRing(*Def).Num() * 8 && bOffCape);

		// にじのたねの箱は、洞窟の歩ける升にあり、ほかの箱と 4m 以上離れる。
		const FEvsChestDef* Chest = Data.Scenario.Chests.FindByPredicate([](const FEvsChestDef& C) { return C.Item == FName(TEXT("key_niji_no_tane")); });
		FVector2D SpotM;
		if (TestTrue(W + TEXT("にじのたねの箱の部屋がある"), Chest && EvsDungeonPlacement::TalkerSpot(Cave->Layout, Chest->Spot, SpotM)))
		{
			const FVector2D At = SpotM + FVector2D(Chest->Location.X, Chest->Location.Y);
			const FIntPoint Cell = EvsDungeon::CellAtM(Cave->Layout, At);
			TestTrue(W + TEXT("箱は歩ける升の真ん中"), EvsDungeon::IsWalkable(EvsDungeon::CellAt(Cave->Layout, Cell.X, Cell.Y)) && FVector2D::Distance(At, EvsDungeon::CellCenterM(Cave->Layout, Cell)) < 0.1);
			bool bApart = true;
			for (const FEvsWorldChest& Other : Cave->Chests) { bApart = bApart && FVector2D::Distance(Other.Center, At) > 4.0; }
			for (const FEvsWorldGimmick& Gimmick : Cave->Gimmicks) { bApart = bApart && !(Gimmick.Col == Cell.X && Gimmick.Row == Cell.Y); }
			TestTrue(W + TEXT("箱は、ほかの箱と仕掛けに重ならない"), bApart);
		}

		// ゼナと、すいしょうだまの箱（DEC-461）：ダンジョンの奥の部屋の、歩ける升の真ん中。元の箱と仕掛けに重ならず、敵の群れの中でもない。
		auto CheckSpot = [&](const FString& What, const FString& DungeonId, const FString& Spot, const FVector2D& Offset)
		{
			const FEvsWorldDungeon* Dungeon = Doc.Dungeons.Dungeons.FindByPredicate([&DungeonId](const FEvsWorldDungeon& D) { return D.Key == DungeonId; });
			FVector2D CenterM;
			if (!TestTrue(W + What + TEXT("の部屋がある"), Dungeon && EvsDungeonPlacement::TalkerSpot(Dungeon->Layout, Spot, CenterM)))
			{
				return;
			}
			const FVector2D At = CenterM + Offset;
			const FIntPoint Cell = EvsDungeon::CellAtM(Dungeon->Layout, At);
			TestTrue(W + What + TEXT("は歩ける升の真ん中"), EvsDungeon::IsWalkable(EvsDungeon::CellAt(Dungeon->Layout, Cell.X, Cell.Y)) && FVector2D::Distance(At, EvsDungeon::CellCenterM(Dungeon->Layout, Cell)) < 0.1);
			bool bApart = true;
			for (const FEvsWorldChest& Other : Dungeon->Chests) { bApart = bApart && FVector2D::Distance(Other.Center, At) > 4.0; }
			for (const FEvsWorldGimmick& Gimmick : Dungeon->Gimmicks) { bApart = bApart && !(Gimmick.Col == Cell.X && Gimmick.Row == Cell.Y); }
			for (const FEvsWorldEnemyGroup& Group : Dungeon->EnemyGroups) { bApart = bApart && FVector2D::Distance(Group.Center, At) > Group.SpreadM; }
			TestTrue(W + What + TEXT("は、箱・仕掛け・敵の群れに重ならない"), bApart);
		};
		const FEvsTalkerDef* Zena = Data.Scenario.Talkers.FindByPredicate([](const FEvsTalkerDef& T) { return T.Id == FName(TEXT("zena")); });
		const FEvsChestDef* Ball = Data.Scenario.Chests.FindByPredicate([](const FEvsChestDef& C) { return C.Item == FName(TEXT("key_suishou_dama")); });
		if (TestTrue(TEXT("ゼナと、すいしょうだまの箱がある"), Zena && Ball))
		{
			CheckSpot(TEXT("ゼナ"), Zena->Dungeon, Zena->Spot, FVector2D(Zena->Location.X, Zena->Location.Y));
			CheckSpot(TEXT("すいしょうだまの箱"), Ball->Dungeon, Ball->Spot, FVector2D(Ball->Location.X, Ball->Location.Y));
		}
	}
	return true;
}

// ゲームの中で種を使う（ワールドあり）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsYuriaPlantTest, "Evs.Game.Yuria.Plant", EvsYuriaIslandTest::Flags)
bool FEvsYuriaPlantTest::RunTest(const FString& Parameters)
{
	using namespace EvsYuriaIslandTest;
	FTestWorldWrapper Wrapper;
	if (!TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)) ||
		!TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithEveryone(Wrapper)))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	UWorld* World = Wrapper.GetTestWorld();
	UGameInstance* GameInstance = World->GetGameInstance();
	AEvsGameMode* GameMode = World->GetAuthGameMode<AEvsGameMode>();
	UEvsUnitSubsystem* Units = World->GetSubsystem<UEvsUnitSubsystem>();
	UEvsGroundSubsystem* Ground = World->GetSubsystem<UEvsGroundSubsystem>();
	UEvsProgressSubsystem* Progress = GameInstance ? GameInstance->GetSubsystem<UEvsProgressSubsystem>() : nullptr;
	UEvsPartySubsystem* Party = GameInstance ? GameInstance->GetSubsystem<UEvsPartySubsystem>() : nullptr;
	UEvsInventorySubsystem* Inventory = GameInstance ? GameInstance->GetSubsystem<UEvsInventorySubsystem>() : nullptr;
	UEvsMasterDataSubsystem* Master = GameInstance ? GameInstance->GetSubsystem<UEvsMasterDataSubsystem>() : nullptr;
	if (!TestTrue(TEXT("仕組みがそろっている"), GameMode && Units && Ground && Progress && Party && Inventory && Master))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	GameMode->CloseDialogue();
	TestTrue(TEXT("ユリア島の無い世界では、橋を出さない"), GameMode->GetRainbowBridge() == nullptr);
	const FVector2D At(1500.0, 1500.0);
	FEvsYuriaIslandFile File;
	File.Islands = { Island(TEXT("minimal"), At) };
	Master->SetYuriaIsland(File);
	Progress->SetFlags({});
	GameMode->SpawnYuriaIsland();
	const AEvsRainbowBridge* Bridge = GameMode->GetRainbowBridge();
	if (!TestNotNull(TEXT("道の切れ目が出る"), Bridge))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	const FVector2D MiddleCm = (At + FVector2D(50.0, 0.0)) * 100.0;
	auto DeckUp = [&]() { return Ground->IsOnRaisedDeck(MiddleCm.X, MiddleCm.Y); };
	TestTrue(TEXT("はじめは、床も当たりも無い"), !Bridge->IsBuilt() && Bridge->GetShownPlanks() == 0 && !DeckUp());

	auto SetSeeds = [Inventory](int32 Count)
	{
		FEvsInventoryState Next;
		if (Count > 0) { Next.Items.Add(FName(Seed), Count); }
		Inventory->SetState(Next);
	};
	FString Message;
	auto Use = [&]()
	{
		const TArray<const FEvsItemDef*> Owned = EvsInventoryView::Owned(Inventory->GetState(), Master->Get().Items);
		const int32 Index = Owned.IndexOfByPredicate([](const FEvsItemDef* Item) { return Item->Id == FName(Seed); });
		Party->SetItemCursor(Index, Owned.Num());
		Message.Reset();
		return Index != INDEX_NONE && GameMode->UseSelectedItem(Message);
	};
	SetSeeds(2);
	Units->SetLeaderLocation(FVector((At.X - 10.0) * 100.0, At.Y * 100.0, 0.0));
	TestTrue(TEXT("離れた所では使えない。種も減らない"), !Use() && Message.Contains(TEXT("なにも　おこらない")) && Inventory->GetCount(Seed) == 2 && !Progress->HasFlag(Rainbow));

	Units->SetLeaderLocation(FVector((At.X + 2.0) * 100.0, At.Y * 100.0, 0.0));
	for (TActorIterator<AEvsPlayerCharacter> It(World); It; ++It)
	{
		It->SetActorLocation(FVector((At.X + 2.0) * 100.0, At.Y * 100.0, 100.0), false, nullptr, ETeleportType::TeleportPhysics);
	}
	const int32 HistoryBefore = GameMode->GetDialogueHistory().Num();
	TestTrue(FString::Printf(TEXT("切れ目では使える（%s）"), *Message), Use());
	TestTrue(TEXT("種が 1 つ減り、印が立つ"), Inventory->GetCount(Seed) == 1 && Progress->HasFlag(Rainbow));
	GameMode->UpdateTalkerPresence();
	TestTrue(TEXT("橋が架かり、床の当たりはすぐに出る"), Bridge->IsBuilt() && DeckUp());
	int32 Heroes = 0;
	for (TActorIterator<AEvsPlayerCharacter> It(World); It; ++It)
	{
		const FVector Here = It->GetActorLocation();
		const double FeetCm = Here.Z - It->GetCapsuleComponent()->GetScaledCapsuleHalfHeight(), FloorCm = Ground->GetGroundZ(Here.X, Here.Y);
		TestTrue(FString::Printf(TEXT("床が出る所に立っていた主人公は、床の上にいる（足 %.0f、床 %.0f）"), FeetCm, FloorCm), FloorCm > 50.0 && FeetCm >= FloorCm && FeetCm < FloorCm + 50.0);
		++Heroes;
	}
	TestTrue(TEXT("主人公を確かめた"), Heroes > 0);
	TestTrue(TEXT("見た目は、これから伸びる"), Bridge->GetPlankCount() == 20 && Bridge->GetShownPlanks() < Bridge->GetPlankCount());
	TestEqual(TEXT("台詞が 1 行出る"), GameMode->GetDialogueHistory().Num() - HistoryBefore, 1);
	TestTrue(TEXT("台詞の間は使えない"), !Use() && Message.Contains(TEXT("いまは　つかえない")));
	GameMode->CloseDialogue();
	TestTrue(TEXT("2 度目は使えず、種も減らない"), !Use() && Inventory->GetCount(Seed) == 1);

	// 印のとおりに、無くなり、また架かる（はじめから・読み込み）。そのときは伸びるところを見せず、台詞も出さない。
	Progress->SetFlags({});
	GameMode->UpdateTalkerPresence();
	TestTrue(TEXT("印の無い記録では、橋が無い"), !Bridge->IsBuilt() && !DeckUp() && Bridge->GetShownPlanks() == 0);
	Progress->SetFlags({ FName(Rainbow) });
	Units->SetLeaderLocation(FVector(MiddleCm.X, MiddleCm.Y, 0.0));
	GameMode->RebuildUnitsFromState();
	TestTrue(TEXT("橋の上の記録を読むと、橋がはじめから全部ある"), Bridge->IsBuilt() && DeckUp() && Bridge->GetShownPlanks() == Bridge->GetPlankCount());
	GameMode->UpdateTalkerPresence();
	TestEqual(TEXT("台詞は出し直さない"), GameMode->GetDialogueHistory().Num() - HistoryBefore, 1);

	// 出し直しても、床が二重の高さにならない。
	const double Before = Ground->GetGroundZ(MiddleCm.X, MiddleCm.Y);
	GameMode->SpawnYuriaIsland();
	TestTrue(TEXT("出し直しても、床の高さは同じ"), GameMode->GetRainbowBridge()->IsBuilt() && FMath::IsNearlyEqual(Ground->GetGroundZ(MiddleCm.X, MiddleCm.Y), Before, 0.1));

	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

#endif
