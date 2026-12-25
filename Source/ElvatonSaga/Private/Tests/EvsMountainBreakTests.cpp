// 塞ぐ山を、品を使って崩す仕組みの試験（ドルフの山崩し。DEC-406〜408・441・442。手引き 38）。
// 確かめるのは外から見える結果：表の断り方、崩れるまで入れないこと、石碑の前で条件がそろったときだけ札が 1 枚減って山が開き台詞が出ること、
// 断るときは札も印も変わらないこと、世界のデータで、崩すまでドルフへ歩いて行けないこと、印を消すと閉じ、戻すと開くこと（はじめから・読み込み）、見た目の部品が入れ替わること。
#include "Misc/AutomationTest.h"
#include "Async/ParallelFor.h"
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Engine/GameInstance.h"
#include "UObject/Package.h"
#include "EvsGroundSubsystem.h"
#include "EvsMountainBreak.h"
#include "EvsStoryWorld.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsGameFramework.h"
#include "EvsUnitSubsystem.h"
#include "EvsWorldDoc.h"
#include "EvsWorldGen.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsMountainBreakTest
{
	const EAutomationTestFlags Flags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	// 中心 (CX, CY) m、一辺 20m の四角い山。石碑は Talker。
	FEvsMountainBreakDef Mountain(double CX, double CY, FName Talker)
	{
		FEvsMountainBreakDef Def;
		Def.Id = TEXT("t");
		Def.World = TEXT("minimal");
		Def.Talker = Talker;
		Def.From = TEXT("chapter:ch08.4");
		Def.NeedFlags = { TEXT("story.t_down_1"), TEXT("story.t_down_2") };
		Def.NeedText = TEXT("まだ　やまに　ひとが　いる");
		Def.Item = TEXT("key_mamorifuda");
		Def.Flag = TEXT("story.t_mountain");
		const FVector2D Corners[] = { FVector2D(-10.0, -10.0), FVector2D(10.0, -10.0), FVector2D(10.0, 10.0), FVector2D(-10.0, 10.0) };
		for (const FVector2D& Corner : Corners)
		{
			FEvsFootingPoint Point;
			Point.X = CX + Corner.X;
			Point.Y = CY + Corner.Y;
			Def.Polygon.Add(Point);
		}
		FEvsChapterLineDef Line;
		Line.Who = TEXT("hero");
		Line.Text = TEXT("……こんなものを、持って歩いてたのか。");
		Def.Scene.Add(Line);
		return Def;
	}

	FEvsMountainRegion Region(const FString& Id, double CX, double CY)
	{
		FEvsMountainRegion Out;
		Out.Id = Id;
		Out.PolygonM = { FVector2D(CX - 10.0, CY - 10.0), FVector2D(CX + 10.0, CY - 10.0), FVector2D(CX + 10.0, CY + 10.0), FVector2D(CX - 10.0, CY + 10.0) };
		return Out;
	}

	FVector2D Cm(double XM, double YM) { return FVector2D(XM * 100.0, YM * 100.0); }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMountainBreakValidateTest, "Evs.Game.MountainBreak.Validate", EvsMountainBreakTest::Flags)
bool FEvsMountainBreakValidateTest::RunTest(const FString& Parameters)
{
	const TSet<FName> Items = { FName(TEXT("key_mamorifuda")) };
	const FEvsMountainBreakDef Good = EvsMountainBreakTest::Mountain(0.0, 0.0, TEXT("stone"));
	auto Accepts = [&Items](const TArray<FEvsMountainBreakDef>& Rows)
	{
		FEvsMountainBreakFile File;
		File.Breaks = Rows;
		TArray<FString> Errors;
		return EvsMountainBreak::Validate(File, Items, Errors);
	};
	auto Broken = [&Good, &Accepts](TFunctionRef<void(FEvsMountainBreakDef&)> Change)
	{
		FEvsMountainBreakDef Def = Good;
		Change(Def);
		return !Accepts({ Def });
	};
	TestTrue(TEXT("正しい行は通る"), Accepts({ Good }));
	FEvsMountainBreakDef NoPlace = Good;
	NoPlace.Talker = NAME_None;
	NoPlace.Polygon.Reset();
	TestTrue(TEXT("場所がまだ無い行も通る"), Accepts({ NoPlace }));
	TestTrue(TEXT("ID と印の重なりは断る"), !Accepts({ Good, Good }));
	TestTrue(TEXT("空の ID は断る"), Broken([](FEvsMountainBreakDef& D) { D.Id = NAME_None; }));
	TestTrue(TEXT("世界の無い行は断る"), Broken([](FEvsMountainBreakDef& D) { D.World.Reset(); }));
	TestTrue(TEXT("story. でない印は断る"), Broken([](FEvsMountainBreakDef& D) { D.Flag = TEXT("mountain"); }));
	TestTrue(TEXT("story. でない needFlags は断る"), Broken([](FEvsMountainBreakDef& D) { D.NeedFlags.Add(TEXT("down")); }));
	TestTrue(TEXT("崩した印を needFlags に書くと断る"), Broken([](FEvsMountainBreakDef& D) { D.NeedFlags.Add(D.Flag); }));
	TestTrue(TEXT("断りの文が無いと断る"), Broken([](FEvsMountainBreakDef& D) { D.NeedText = TEXT(" "); }));
	TestTrue(TEXT("距離 0 は断る"), Broken([](FEvsMountainBreakDef& D) { D.UseRadiusM = 0.0; }));
	TestTrue(TEXT("無い品は断る"), Broken([](FEvsMountainBreakDef& D) { D.Item = TEXT("none"); }));
	TestTrue(TEXT("時期の形の誤りは断る"), Broken([](FEvsMountainBreakDef& D) { D.From = TEXT("ch08"); }));
	TestTrue(TEXT("石碑だけの行は断る"), Broken([](FEvsMountainBreakDef& D) { D.Polygon.Reset(); }));
	TestTrue(TEXT("範囲だけの行は断る"), Broken([](FEvsMountainBreakDef& D) { D.Talker = NAME_None; }));
	TestTrue(TEXT("2 点の範囲は断る"), Broken([](FEvsMountainBreakDef& D) { D.Polygon.SetNum(2); }));
	TestTrue(TEXT("空の台詞は断る"), Broken([](FEvsMountainBreakDef& D) { D.Scene[0].Text.Reset(); }));
	TestTrue(TEXT("台詞のカメラは断る"), Broken([](FEvsMountainBreakDef& D) { D.Scene[0].Camera = TEXT("0,0"); }));

	// 使う条件（決まりだけ）。
	using EvsMountainBreak::EUse;
	TSet<FName> Set;
	auto HasFlag = [&Set](FName Flag) { return Set.Contains(Flag); };
	TestTrue(TEXT("人がいれば断る"), EvsMountainBreak::CheckUse(Good, 2.0, true, HasFlag) == EUse::NeedPeople);
	Set.Add(TEXT("story.t_down_1"));
	TestTrue(TEXT("1 人残っていても断る"), EvsMountainBreak::CheckUse(Good, 2.0, true, HasFlag) == EUse::NeedPeople);
	Set.Add(TEXT("story.t_down_2"));
	TestTrue(TEXT("全員下りれば使える"), EvsMountainBreak::CheckUse(Good, 3.0, true, HasFlag) == EUse::Ready);
	TestTrue(TEXT("遠ければ何も起きない"), EvsMountainBreak::CheckUse(Good, 3.1, true, HasFlag) == EUse::Nothing);
	TestTrue(TEXT("時期の前は何も起きない"), EvsMountainBreak::CheckUse(Good, 2.0, false, HasFlag) == EUse::Nothing);
	TestTrue(TEXT("場所が無ければ何も起きない"), EvsMountainBreak::CheckUse(NoPlace, 0.0, true, HasFlag) == EUse::Nothing);
	Set.Add(TEXT("story.t_mountain"));
	TestTrue(TEXT("崩れたあとは何も起きない"), EvsMountainBreak::CheckUse(Good, 2.0, true, HasFlag) == EUse::Nothing);

	FEvsMountainBreakFile File;
	File.Breaks = { Good, NoPlace };
	TestEqual(TEXT("世界に置くのは、場所のある行だけ"), EvsMountainBreak::Select(File, TEXT("minimal")).Num(), 1);
	TestEqual(TEXT("ほかの世界には置かない"), EvsMountainBreak::Select(File, TEXT("W1")).Num(), 0);
	TestTrue(TEXT("使う品が分かる"), EvsMountainBreak::UsesItem(File, TEXT("key_mamorifuda")) && !EvsMountainBreak::UsesItem(File, TEXT("potion")));
	return true;
}

// 実際の表と、山にいる人・石碑・台本。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMountainBreakDataTest, "Evs.Game.MountainBreak.Data", EvsMountainBreakTest::Flags)
bool FEvsMountainBreakDataTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	TArray<FString> Errors;
	if (!TestTrue(TEXT("実際のマスターデータが読める"), Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors)))
	{
		for (const FString& Error : Errors)
		{
			AddError(Error);
		}
		return false;
	}
	const FEvsMountainBreakDef* Dolf = Data.MountainBreaks.Breaks.FindByPredicate([](const FEvsMountainBreakDef& D) { return D.Id == FName(TEXT("dolf")); });
	if (!TestNotNull(TEXT("ドルフの山がある"), Dolf))
	{
		return false;
	}
	TestEqual(TEXT("下ろすのは 3 人"), Dolf->NeedFlags.Num(), 3);
	TestEqual(TEXT("使うのは まもりふだ"), Dolf->Item, FName(TEXT("key_mamorifuda")));
	TestTrue(TEXT("第 8 章の途中では使えない"), !EvsChapter::IsPresent(Data.Chapters, TEXT("ch08"), 2, Dolf->From, FString()));
	TestTrue(TEXT("第 8 章を終えると使える"), EvsChapter::IsPresent(Data.Chapters, TEXT("ch08"), 3, Dolf->From, FString()));
	TestTrue(TEXT("崩したあとの台詞がある"), Dolf->Scene.Num() > 0);
	TestFalse(TEXT("山の表に誤りが無い"), Data.EventErrors.ContainsByPredicate([](const FEvsEventError& E) { return E.File.Contains(TEXT("mountain_breaks.json")); }));
	TestTrue(TEXT("場所がある（DEC-443）"), Dolf->HasPlace() && Dolf->World == TEXT("W1"));
	// 山の上の人は、頼むと印が立っていなくなり、同じ印でふもとに現れる。
	for (int32 Number = 1; Number <= 3; ++Number)
	{
		const FString Flag = FString::Printf(TEXT("story.dolf_down_%d"), Number);
		const FName UpId(*FString::Printf(TEXT("dolf_worker_%d"), Number)), FootId(*FString::Printf(TEXT("dolf_foot_%d"), Number));
		const FEvsTalkerDef* Up = Data.Scenario.Talkers.FindByPredicate([UpId](const FEvsTalkerDef& T) { return T.Id == UpId; });
		const FEvsTalkerDef* Foot = Data.Scenario.Talkers.FindByPredicate([FootId](const FEvsTalkerDef& T) { return T.Id == FootId; });
		TestTrue(UpId.ToString() + TEXT(" は、第 8 章のあと、頼むまで山にいる"), Up && Up->From == Dolf->From && Up->Until == Flag);
		TestTrue(FootId.ToString() + TEXT(" は、頼んだあと、ふもとにいる"), Foot && Foot->From == Flag && Foot->Until.IsEmpty());
		TArray<FName> Set;
		if (const FEvsEventDef* Event = Data.FindEvent(UpId, TEXT("talk")))
		{
			EvsEvent::CollectFlags(*Event, Set);
		}
		TestTrue(UpId.ToString() + TEXT(" と話すと、下ろした印が立つ"), Set.Contains(FName(*Flag)));
	}
	return true;
}

// 世界のデータで：崩すまで、ネヴァからドルフへ歩いて行けない（60 度の坂を登れるとしても）。崩すと、30 度以下の坂だけで行ける。
// 山にいる人・石碑・老人には、崩す前に、30 度以下の坂だけで会いに行ける。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMountainBreakWorldRouteTest, "Evs.Game.MountainBreak.WorldRoute", EvsMountainBreakTest::Flags)
bool FEvsMountainBreakWorldRouteTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	TArray<FString> Errors;
	FEvsWorldDoc Doc;
	if (!TestTrue(TEXT("実際のマスターデータが読める"), Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors)))
	{
		return false;
	}
	const FEvsMountainBreakDef* Dolf = Data.MountainBreaks.Breaks.FindByPredicate([](const FEvsMountainBreakDef& D) { return D.Id == FName(TEXT("dolf")); });
	if (!TestTrue(TEXT("ドルフの山に場所がある"), Dolf && Dolf->HasPlace()) ||
		!TestTrue(TEXT("世界を読める"), EvsWorldDocIO::Load(FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData") / Dolf->World), Doc, Errors)))
	{
		return false;
	}
	const FEvsTownDef* NevaTown = Doc.FindTown(TEXT("TWN-000037"));
	const FEvsTownDef* DolfTown = Doc.FindTown(TEXT("TWN-000805"));
	if (!TestTrue(TEXT("ネヴァとドルフがある"), NevaTown && DolfTown))
	{
		return false;
	}
	const FVector2D Neva = NevaTown->Center, Harbor = DolfTown->Center;
	FEvsMountainRegion Region;
	Region.Id = TEXT("dolf");
	for (const FEvsFootingPoint& Point : Dolf->Polygon)
	{
		Region.PolygonM.Add(FVector2D(Point.X, Point.Y));
	}
	UEvsGroundSubsystem* Ground = NewObject<UEvsGroundSubsystem>(GetTransientPackage());
	Ground->SetMountainRegions({ Region });

	// 2 つの町のまわりを 2m の升に分け、出来上がりの地面の高さをとる。
	const double CellM = 2.0, MinX = -2700.0, MinY = -3100.0;
	const int32 CountX = 600, CountY = 675;
	const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
	const FEvsTerrainSampler Base = Doc.MakeTerrainSampler();
	const FEvsGenTerrain Terrain(Base, Plan);
	auto At = [CountY](int32 X, int32 Y) { return X * CountY + Y; };
	auto CenterOf = [=](int32 X, int32 Y) { return FVector2D(MinX + (X + 0.5) * CellM, MinY + (Y + 0.5) * CellM); };
	auto CellOf = [=](const FVector2D& P) { return FIntPoint(static_cast<int32>((P.X - MinX) / CellM), static_cast<int32>((P.Y - MinY) / CellM)); };
	TArray<float> Height;
	Height.SetNumUninitialized(CountX * CountY);
	ParallelFor(CountX, [&](int32 X)
	{
		for (int32 Y = 0; Y < CountY; ++Y)
		{
			const FVector2D P = CenterOf(X, Y);
			Height[At(X, Y)] = static_cast<float>(Terrain.HeightM(P.X, P.Y));
		}
	});
	// Start から、足元の傾きが MaxDeg 以下で、海でなく、閉じた山でもない升だけを通って着ける範囲。
	const double WadeM = Doc.Terrain.SeaLevelM - 0.3;
	auto Reach = [&](const FVector2D& Start, double MaxDeg)
	{
		const double MaxGrade = FMath::Tan(FMath::DegreesToRadians(MaxDeg));
		TArray<bool> Seen;
		Seen.Init(false, CountX * CountY);
		auto CanStand = [&](int32 X, int32 Y)
		{
			const double GradeX = (Height[At(X + 1, Y)] - Height[At(X - 1, Y)]) / (2.0 * CellM);
			const double GradeY = (Height[At(X, Y + 1)] - Height[At(X, Y - 1)]) / (2.0 * CellM);
			const FVector2D P = CenterOf(X, Y);
			return Height[At(X, Y)] > WadeM && GradeX * GradeX + GradeY * GradeY <= MaxGrade * MaxGrade && !Ground->IsMountainBlockedAt(P.X * 100.0, P.Y * 100.0);
		};
		TArray<FIntPoint> Queue;
		Queue.Add(CellOf(Start));
		Seen[At(Queue[0].X, Queue[0].Y)] = true;
		for (int32 Head = 0; Head < Queue.Num(); ++Head)
		{
			const FIntPoint Cell = Queue[Head];
			for (int32 DX = -1; DX <= 1; ++DX)
			{
				for (int32 DY = -1; DY <= 1; ++DY)
				{
					const FIntPoint Next(Cell.X + DX, Cell.Y + DY);
					if (Next.X >= 1 && Next.Y >= 1 && Next.X < CountX - 1 && Next.Y < CountY - 1 && !Seen[At(Next.X, Next.Y)] && CanStand(Next.X, Next.Y))
					{
						Seen[At(Next.X, Next.Y)] = true;
						Queue.Add(Next);
					}
				}
			}
		}
		return Seen;
	};
	auto Has = [&](const TArray<bool>& Seen, const FVector2D& P) { const FIntPoint Cell = CellOf(P); return static_cast<bool>(Seen[At(Cell.X, Cell.Y)]); };

	const TArray<bool> FromHarbor = Reach(Harbor, 60.0);
	TestFalse(TEXT("崩す前は、60 度の坂を登れるとしても、ドルフとネヴァの間を歩けない"), Has(FromHarbor, Neva));
	bool bReachesEdge = false;	// 見ている範囲の外を回る道も無いこと
	for (int32 X = 1; X < CountX - 1; ++X) { bReachesEdge |= FromHarbor[At(X, 1)] || FromHarbor[At(X, CountY - 2)]; }
	for (int32 Y = 1; Y < CountY - 1; ++Y) { bReachesEdge |= FromHarbor[At(1, Y)] || FromHarbor[At(CountX - 2, Y)]; }
	TestFalse(TEXT("崩す前は、ドルフから遠回りしても出られない"), bReachesEdge);

	const TArray<bool> FromNeva = Reach(Neva, 30.0);
	int32 Visited = 0;
	for (const TCHAR* Id : { TEXT("dolf_stone"), TEXT("dolf_elder"), TEXT("dolf_worker_1"), TEXT("dolf_worker_2"), TEXT("dolf_worker_3"), TEXT("dolf_foot_1"), TEXT("dolf_foot_2"), TEXT("dolf_foot_3") })
	{
		const FName TalkerId(Id);
		const FEvsTalkerDef* Talker = Data.Scenario.Talkers.FindByPredicate([TalkerId](const FEvsTalkerDef& T) { return T.Id == TalkerId; });
		if (!TestTrue(FString(Id) + TEXT(" がネヴァの人として いる"), Talker && Talker->Town == NevaTown->Id))
		{
			continue;
		}
		const FVector2D P = Neva + FVector2D(Talker->Location.X, Talker->Location.Y);
		TestTrue(FString(Id) + TEXT(" へ、崩す前に歩いて行ける"), Has(FromNeva, P));
		++Visited;
	}
	TestEqual(TEXT("8 人とも確かめた"), Visited, 8);

	Ground->SetMountainBroken(TEXT("dolf"), true);
	TestTrue(TEXT("崩すと、30 度以下の坂だけでドルフへ行ける"), Has(Reach(Neva, 30.0), Harbor));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMountainBreakGroundTest, "Evs.Game.MountainBreak.Ground", EvsMountainBreakTest::Flags)
bool FEvsMountainBreakGroundTest::RunTest(const FString& Parameters)
{
	using EvsMountainBreakTest::Cm;
	UEvsGroundSubsystem* Ground = NewObject<UEvsGroundSubsystem>(GetTransientPackage());
	TestFalse(TEXT("山の無い世界に決まりは無い"), Ground->HasWaterRule());
	TestFalse(TEXT("登録の無い山は崩せない"), Ground->SetMountainBroken(TEXT("a"), true));
	Ground->SetMountainRegions({ EvsMountainBreakTest::Region(TEXT("a"), 0.0, 0.0) });
	TestTrue(TEXT("閉じた山があれば決まりが効く"), Ground->HasWaterRule());
	TestTrue(TEXT("山の中へは入れない"), Ground->IsBlockedAt(0.0, 0.0));
	TestFalse(TEXT("山は水ではない"), Ground->IsDeepWaterAt(0.0, 0.0));
	TestFalse(TEXT("山の外は歩ける"), Ground->IsBlockedAt(-1100.0, 0.0));

	const FVector2D Foot = Cm(-10.5, 0.0);
	TestTrue(TEXT("山へまっすぐ入る動きは止まる"), Ground->ClampMoveOutOfWater(Foot, Cm(-9.5, 0.0)).Equals(Foot));
	TestTrue(TEXT("斜めの動きは、ふもとに沿って進む"), Ground->ClampMoveOutOfWater(Foot, Cm(-9.5, 0.5)).Equals(Cm(-10.5, 0.5)));
	const FVector2D Corner = Cm(-10.5, -8.5);
	TestTrue(TEXT("1 回の動きで角を飛び越えられない"), !Ground->ClampMoveOutOfWater(Corner, Cm(-8.0, -11.0)).Equals(Cm(-8.0, -11.0)));
	TestTrue(TEXT("仲間は山ごしの道を選ばない"), Ground->IsBarrierObstructing(Cm(-20.0, 0.0), Cm(20.0, 0.0)));
	TestFalse(TEXT("山の外の道は選べる"), Ground->IsBarrierObstructing(Cm(-20.0, 15.0), Cm(20.0, 15.0)));
	TestTrue(TEXT("中にいる人は外へ出られる"), Ground->ClampMoveOutOfWater(Cm(-9.5, 0.0), Foot).Equals(Foot));

	// 倒木・大岩の列のそば（すでに通れない所）からも、山へは入れない。
	Ground->SetBarrierSegments({ FVector2D(-11.0, -5.0), FVector2D(-11.0, 5.0) });
	TestTrue(TEXT("列のそばに立っている"), Ground->IsNearBarrier(Foot.X, Foot.Y));
	TestTrue(TEXT("列のそばからも山へ入れない"), Ground->ClampMoveOutOfWater(Foot, Cm(-9.5, 0.0)).Equals(Foot));
	Ground->SetBarrierSegments({});

	TestTrue(TEXT("崩せる"), Ground->SetMountainBroken(TEXT("a"), true));
	TestTrue(TEXT("崩すと通れる"), !Ground->IsBlockedAt(0.0, 0.0) && Ground->ClampMoveOutOfWater(Foot, Cm(-9.5, 0.0)).Equals(Cm(-9.5, 0.0)));
	TestFalse(TEXT("崩すと決まりも無くなる"), Ground->HasWaterRule());
	Ground->SetMountainRegions({ EvsMountainBreakTest::Region(TEXT("a"), 0.0, 0.0), EvsMountainBreakTest::Region(TEXT("b"), 50.0, 0.0) });
	TestTrue(TEXT("登録し直しても崩れたまま。新しい山は閉じている"), !Ground->IsMountainBlockedAt(0.0, 0.0) && Ground->IsMountainBlockedAt(5000.0, 0.0));
	TestTrue(TEXT("元へ戻せる"), Ground->SetMountainBroken(TEXT("a"), false) && Ground->IsMountainBlockedAt(0.0, 0.0));
	Ground->SetMountainBroken(TEXT("a"), true);
	Ground->SetMountainRegions({});
	TestTrue(TEXT("登録から消えた山の印は消える"), !Ground->IsMountainBroken(TEXT("a")) && !Ground->HasWaterRule());
	return true;
}

// 仮の岩山の形（DEC-444）：ふもとが塞ぐ範囲の線に合い、範囲からはみ出さず、地面が突き抜けず、すき間なく閉じ、外を向く。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMountainBreakStandInTest, "Evs.Game.MountainBreak.StandIn", EvsMountainBreakTest::Flags)
bool FEvsMountainBreakStandInTest::RunTest(const FString& Parameters)
{
	auto MakeRock = [](const TArray<FVector2D>& Corners, TFunctionRef<double(double, double)> GroundM)
	{
		TArray<FEvsFootingPoint> Polygon;
		for (const FVector2D& Corner : Corners)
		{
			FEvsFootingPoint& Point = Polygon.AddDefaulted_GetRef();
			Point.X = Corner.X;
			Point.Y = Corner.Y;
		}
		return EvsMountainBreak::StandInRock(Polygon, GroundM);
	};
	// 南北 100m・東西 120m の割れ目。真ん中が低く、南北の脇が高い。
	auto Valley = [](double X, double) { return 20.0 + FMath::Max(0.0, FMath::Abs(X) - 15.0) * 1.2; };
	const TArray<FVector2D> Range = { FVector2D(50.0, -60.0), FVector2D(50.0, 60.0), FVector2D(-50.0, 60.0), FVector2D(-50.0, -60.0) };
	TArray<FVector2D> Reversed = Range;
	Swap(Reversed[1], Reversed[3]);
	for (const TArray<FVector2D>& Corners : { Range, Reversed })
	{
		const TArray<FVector> Rock = MakeRock(Corners, Valley);
		if (!TestTrue(TEXT("三角形ができる"), Rock.Num() > 0 && Rock.Num() % 3 == 0))
		{
			continue;
		}
		double Highest = 0.0;
		bool bInside = true;
		bool bFootOnLine = true;
		bool bAboveGround = true;
		int32 FootPoints = 0;
		for (const FVector& P : Rock)
		{
			Highest = FMath::Max(Highest, P.Z);
			bInside &= FMath::Abs(P.X) <= 50.001 && FMath::Abs(P.Y) <= 60.001;
			const bool bOnLine = FMath::Abs(FMath::Abs(P.X) - 50.0) < 0.001 || FMath::Abs(FMath::Abs(P.Y) - 60.0) < 0.001;
			const double Above = P.Z - Valley(P.X, P.Y);
			if (FMath::Abs(Above) < 0.001)
			{
				++FootPoints;
				bFootOnLine &= bOnLine;
			}
			bAboveGround &= bOnLine ? FMath::Abs(Above) < 0.001 || FMath::Abs(Above + 10.0) < 0.001 : Above >= 0.999;
		}
		TestTrue(TEXT("塞ぐ範囲からはみ出さない"), bInside);
		TestTrue(TEXT("地面に付く点は、塞ぐ範囲の線の上にある"), FootPoints > 0 && bFootOnLine);
		TestTrue(TEXT("ふもとのほかは地面より上。すそは 10m 埋まる"), bAboveGround);
		TestTrue(TEXT("頂は、割れ目の底から 90m 以上"), Highest >= 110.0);

		// 向かい合う辺は、となりの面が逆向きに 1 度だけ使う（すき間と裏返しが無い）。1 度しか出ないのは、埋まったすその下の辺だけ。
		auto Key = [](const FVector& P) { return FString::Printf(TEXT("%.3f,%.3f,%.3f"), P.X, P.Y, P.Z); };
		TMap<FString, int32> Edges;
		for (int32 I = 0; I < Rock.Num(); I += 3)
		{
			for (int32 K = 0; K < 3; ++K)
			{
				++Edges.FindOrAdd(Key(Rock[I + K]) + TEXT(">") + Key(Rock[I + (K + 1) % 3]));
			}
		}
		bool bOnce = true;
		int32 Open = 0;
		int32 OpenAbove = 0;
		for (int32 I = 0; I < Rock.Num(); I += 3)
		{
			for (int32 K = 0; K < 3; ++K)
			{
				const FVector& A = Rock[I + K];
				const FVector& B = Rock[I + (K + 1) % 3];
				bOnce &= Edges.FindRef(Key(A) + TEXT(">") + Key(B)) == 1;
				if (!Edges.Contains(Key(B) + TEXT(">") + Key(A)))
				{
					++Open;
					OpenAbove += A.Z > Valley(A.X, A.Y) - 9.0 || B.Z > Valley(B.X, B.Y) - 9.0 ? 1 : 0;
				}
			}
		}
		TestTrue(TEXT("となりの面と向きがそろっている"), bOnce);
		TestTrue(TEXT("地面より上にすき間が無い"), Open > 0 && OpenAbove == 0);
		// 頂の面の表（左手系：(C - A) × (B - A)）が上を向く。面の向きはそろっているので、1 枚見れば全部が分かる。
		const int32 Last = Rock.Num() - 3;
		const FVector U = Rock[Last + 2] - Rock[Last];
		const FVector V = Rock[Last + 1] - Rock[Last];
		TestTrue(TEXT("表が外を向く"), U.X * V.Y - U.Y * V.X > 0.0);
		const TArray<FVector> Again = MakeRock(Corners, Valley);
		bool bSame = Again.Num() == Rock.Num();
		for (int32 I = 0; bSame && I < Rock.Num(); ++I)
		{
			bSame = Again[I] == Rock[I];
		}
		TestTrue(TEXT("いつも同じ形"), bSame);
	}
	TestEqual(TEXT("2 点では作らない"), MakeRock({ FVector2D(0.0, 0.0), FVector2D(10.0, 0.0) }, Valley).Num(), 0);
	return true;
}

// ゲームの中で：仮の世界の話せる人（talker_a）を石碑の代わりにする。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMountainBreakUseTest, "Evs.Game.MountainBreak.Use", EvsMountainBreakTest::Flags)
bool FEvsMountainBreakUseTest::RunTest(const FString& Parameters)
{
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
	const FName Stone(TEXT("talker_a"));
	FVector2D StoneM;
	if (!TestTrue(TEXT("仕組みがそろっている"), GameMode && Units && Ground && Progress && Party && Inventory && Master) ||
		!TestTrue(TEXT("石碑の代わりの人がいる"), GameMode->FindTalker(Stone) != nullptr))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	StoneM = FVector2D(GameMode->FindTalker(Stone)->GetActorLocation()) * 0.01;
	const FVector2D PeakM = StoneM + FVector2D(0.0, 30.0);
	FEvsMountainBreakFile File;
	File.Breaks = { EvsMountainBreakTest::Mountain(PeakM.X, PeakM.Y, Stone) };
	Master->SetMountainBreaks(File);
	GameMode->RegisterMountains();
	// 部品の無いレベルなので、仮の岩山が 1 つ出る。登録し直しても増えない（DEC-444）。
	auto Rocks = [World](bool bShownOnly)
	{
		int32 Num = 0;
		for (TActorIterator<AEvsGeneratedActor> It(World); It; ++It)
		{
			Num += It->SemanticId == TEXT("t/mountain_before") && It->Kind == EvsStoryWorld::MountainStandInKind && (!bShownOnly || (!It->IsHidden() && It->GetActorEnableCollision())) ? 1 : 0;
		}
		return Num;
	};
	TestEqual(TEXT("仮の岩山が見える"), Rocks(true), 1);
	GameMode->RegisterMountains();
	TestEqual(TEXT("登録し直しても 1 つ"), Rocks(false), 1);

	const FName Fuda(TEXT("key_mamorifuda"));
	const FName Down1(TEXT("story.t_down_1"));
	const FName Down2(TEXT("story.t_down_2"));
	const FName Fallen(TEXT("story.t_mountain"));
	auto PutLeader = [Units](const FVector2D& PosM) { Units->SetLeaderLocation(FVector(PosM.X * 100.0, PosM.Y * 100.0, Units->GetLeaderLocation().Z)); };
	auto SetFuda = [Inventory, Fuda](int32 Count)
	{
		FEvsInventoryState Next;
		if (Count > 0)
		{
			Next.Items.Add(Fuda, Count);
		}
		Inventory->SetState(Next);
	};
	FString Message;
	auto UseFuda = [&]()
	{
		const TArray<const FEvsItemDef*> Owned = EvsInventoryView::Owned(Inventory->GetState(), Master->Get().Items);
		const int32 Index = Owned.IndexOfByPredicate([Fuda](const FEvsItemDef* Item) { return Item->Id == Fuda; });
		Party->SetItemCursor(Index, Owned.Num());
		Message.Reset();
		return Index != INDEX_NONE && GameMode->UseSelectedItem(Message);
	};
	auto Closed = [Ground, PeakM]() { return Ground->IsBlockedAt(PeakM.X * 100.0, PeakM.Y * 100.0); };

	// 断る：札も印も変わらず、山は閉じたまま。
	const TCHAR* Nothing = TEXT("ここで　つかっても　なにも　おこらない");
	auto ExpectRefused = [&](const TCHAR* Why, const TCHAR* Text)
	{
		TestFalse(*FString::Printf(TEXT("%s：使えない"), Why), UseFuda());
		TestEqual(*FString::Printf(TEXT("%s：文が出る"), Why), Message, FString(Text));
		TestEqual(*FString::Printf(TEXT("%s：札は減らない"), Why), Inventory->GetCount(Fuda), 1);
		TestFalse(*FString::Printf(TEXT("%s：印は立たない"), Why), Progress->HasFlag(Fallen));
		TestTrue(*FString::Printf(TEXT("%s：山は閉じたまま"), Why), Closed());
	};
	GameMode->CloseDialogue();
	SetFuda(1);
	Progress->ChapterId = FName(TEXT("ch08"));
	Progress->ChapterStep = 3;
	Progress->SetFlags({ Down1, Down2 });
	PutLeader(StoneM + FVector2D(4.0, 0.0));
	ExpectRefused(TEXT("石碑から 4m"), Nothing);
	PutLeader(StoneM + FVector2D(2.0, 0.0));
	Progress->ChapterStep = 2;
	ExpectRefused(TEXT("第 8 章の途中"), Nothing);
	Progress->ChapterStep = 3;
	Progress->SetFlags({ Down1 });
	ExpectRefused(TEXT("1 人残っている"), TEXT("まだ　やまに　ひとが　いる"));
	Progress->SetFlags({ Down1, Down2 });
	FEvsMountainBreakFile NoPlace = File;
	NoPlace.Breaks[0].Talker = NAME_None;
	NoPlace.Breaks[0].Polygon.Reset();
	Master->SetMountainBreaks(NoPlace);
	ExpectRefused(TEXT("場所の無い山"), Nothing);
	Master->SetMountainBreaks(File);

	// 使う：札が 1 枚減り、印が立ち、山が開き、台詞が出る。
	const int32 HistoryBefore = GameMode->GetDialogueHistory().Num();
	SetFuda(2);
	TestTrue(*FString::Printf(TEXT("条件がそろえば使える（%s）"), *Message), UseFuda());
	TestEqual(TEXT("札が 1 枚減る"), Inventory->GetCount(Fuda), 1);
	TestTrue(TEXT("崩した印が立つ"), Progress->HasFlag(Fallen));
	// 世界の変化は、当てられなかったとき 1 秒おきに当て直す。2 秒のあいだ進める。
	for (int32 I = 0; I < 20 && GameMode->GetDialogueHistory().Num() == HistoryBefore; ++I)
	{
		Wrapper.TickTestWorld(0.1f);
		GameMode->UpdateTalkerPresence();
	}
	TestFalse(TEXT("山が開く"), Closed());
	TestEqual(TEXT("仮の岩山が消える"), Rocks(true), 0);
	GameMode->RegisterMountains();
	TestEqual(TEXT("崩したあとに登録し直しても、岩山は見えない"), Rocks(true), 0);
	const TArray<EvsTalkWindow::FLine>& History = GameMode->GetDialogueHistory();
	if (TestEqual(TEXT("台詞が 1 行出る"), History.Num() - HistoryBefore, 1))
	{
		TestEqual(TEXT("レオンの台詞"), History.Last().Text, File.Breaks[0].Scene[0].Text);
	}
	TestFalse(TEXT("台詞の間は使えない"), UseFuda());
	TestEqual(TEXT("台詞の間の文"), Message, FString(TEXT("いまは　つかえない")));
	GameMode->CloseDialogue();
	TestFalse(TEXT("2 度目は使えない"), UseFuda());
	TestEqual(TEXT("2 度目は札が減らない"), Inventory->GetCount(Fuda), 1);

	// 印の無い記録では閉じ、印のある記録では開く。場面は出し直さない。
	Progress->SetFlags({});
	GameMode->UpdateTalkerPresence();
	TestTrue(TEXT("印が無ければ閉じる"), Closed());
	TestEqual(TEXT("印が無ければ、仮の岩山も戻る"), Rocks(true), 1);
	Progress->SetFlags({ Fallen });
	GameMode->UpdateTalkerPresence();
	TestFalse(TEXT("印があれば開いている"), Closed());
	TestEqual(TEXT("台詞は出し直さない"), GameMode->GetDialogueHistory().Num(), HistoryBefore + 1);

	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMountainBreakSwapTest, "Evs.Game.MountainBreak.Swap", EvsMountainBreakTest::Flags)
bool FEvsMountainBreakSwapTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper Wrapper;
	if (!TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	UWorld* World = Wrapper.GetTestWorld();
	UEvsGroundSubsystem* Ground = World->GetSubsystem<UEvsGroundSubsystem>();
	if (TestNotNull(TEXT("地面の仕組み"), Ground))
	{
		TestFalse(TEXT("世界が無ければ false"), EvsStoryWorld::SetMountainBroken(nullptr, TEXT("a"), true));
		TestFalse(TEXT("登録の無い山は false"), EvsStoryWorld::SetMountainBroken(World, TEXT("a"), true));
		Ground->SetMountainRegions({ EvsMountainBreakTest::Region(TEXT("a"), 0.0, 0.0) });
		TestTrue(TEXT("部品が無くても切り替わる"), EvsStoryWorld::SetMountainBroken(World, TEXT("a"), true) && !Ground->IsBlockedAt(0.0, 0.0));
		// 仮の岩山（DEC-444）：部品が無い時だけ出て、同じように入れ替わる。
		const TArray<FVector> Face = { FVector(0.0, 0.0, 0.0), FVector(100.0, 0.0, 0.0), FVector(0.0, 100.0, 0.0) };
		TestFalse(TEXT("部品はまだ無い"), EvsStoryWorld::HasMountainPart(World, TEXT("a")));
		TestFalse(TEXT("形が空なら出さない"), EvsStoryWorld::AddMountainStandIn(World, TEXT("a"), {}));
		TestTrue(TEXT("部品が無ければ出す"), EvsStoryWorld::AddMountainStandIn(World, TEXT("a"), Face) && EvsStoryWorld::HasMountainPart(World, TEXT("a")));
		TestFalse(TEXT("部品があれば出さない"), EvsStoryWorld::AddMountainStandIn(World, TEXT("a"), Face));
		EvsStoryWorld::ClearMountainStandIns(World);
		TestFalse(TEXT("消せる"), EvsStoryWorld::HasMountainPart(World, TEXT("a")));
		TArray<AEvsGeneratedActor*> Parts;
		for (const TCHAR* Name : { TEXT("a/mountain_before"), TEXT("a/mountain_before"), TEXT("a/mountain_after"), TEXT("a/mountain_after") })
		{
			if (AEvsGeneratedActor* Part = World->SpawnActor<AEvsGeneratedActor>())
			{
				Part->SemanticId = Name;
				Parts.Add(Part);
			}
		}
		if (TestEqual(TEXT("部品を 4 つ置ける"), Parts.Num(), 4))
		{
			auto Shown = [&Parts](int32 Index) { return !Parts[Index]->IsHidden() && Parts[Index]->GetActorEnableCollision(); };
			auto Gone = [&Parts](int32 Index) { return Parts[Index]->IsHidden() && !Parts[Index]->GetActorEnableCollision(); };
			EvsStoryWorld::SetMountainBroken(World, TEXT("a"), false);
			TestTrue(TEXT("崩れる前：前の部品が 2 つとも見え、後の部品は消えている"), Shown(0) && Shown(1) && Gone(2) && Gone(3));
			EvsStoryWorld::SetMountainBroken(World, TEXT("a"), true);
			TestTrue(TEXT("崩れた後：入れ替わる"), Gone(0) && Gone(1) && Shown(2) && Shown(3));
			EvsStoryWorld::ClearMountainStandIns(World);
			TestTrue(TEXT("レベルの部品は消さない"), EvsStoryWorld::HasMountainPart(World, TEXT("a")));
		}
	}
	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

#endif
