// 塞ぐ山を、品を使って崩す仕組みの試験（ドルフの山崩し。DEC-406〜408・441・442。手引き 38）。
// 確かめるのは外から見える結果：表の断り方、崩れるまで入れないこと、石碑の前で条件がそろったときだけ札が 1 枚減って山が開き台詞が出ること、
// 断るときは札も印も変わらないこと、印を消すと閉じ、戻すと開くこと（はじめから・読み込み）、見た目の部品が入れ替わること。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "UObject/Package.h"
#include "EvsGroundSubsystem.h"
#include "EvsMountainBreak.h"
#include "EvsStoryWorld.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsGameFramework.h"
#include "EvsUnitSubsystem.h"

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

// 実際の表。場所はあとで足すので、あるかどうかは決めつけない。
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

// ゲームの中で：仮の世界の話せる人（talker_a）を石碑の代わりにする。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMountainBreakUseTest, "Evs.Game.MountainBreak.Use", EvsMountainBreakTest::Flags)
bool FEvsMountainBreakUseTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper Wrapper;
	if (!TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)) ||
		!TestTrue(TEXT("ゲームを開始できる"), Wrapper.BeginPlayInTestWorld()))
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
		}
	}
	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

#endif
