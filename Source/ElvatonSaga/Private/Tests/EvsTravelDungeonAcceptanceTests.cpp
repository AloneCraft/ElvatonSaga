// いのりのわとステップ（ダンジョンの中から、入った入口の外へ出る）の受入の試験。
// 説明書：いのりのわ・ステップは、塔や洞窟（ダンジョン）の中から地上へ出る。今作は「入った入口の外」へ出る（説明書の伝承 DEC-229 の (4)）。
// 試験の中で小さなダンジョンの円を作って確かめる（仮の場面の洞窟とは離れた所。洞窟そのものは Evs.Game.DungeonBuild.Acceptance.*）。
// 確かめるのは外から見える結果：使える場所・使えない場所、戻る先が入口になること、入口を覚えていないときの断り、品が減るか、仲間も着くか、保存の往復。
// ステップは、魔法の定義と覚え方がまだ無いので、唱えられる条件の判定（純粋な規則）だけを確かめる。
// 注意：まとめ読み込みで名前がぶつからないよう、補助の名前には Rng の頭を付ける。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "HAL/FileManager.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsGameFramework.h"
#include "EvsScreenFlowSubsystem.h"
#include "EvsUnitSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags RngFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	void RngDeleteTestSlots()
	{
		for (int32 Index = 0; Index < EvsSave::SlotCount; ++Index)
		{
			IFileManager::Get().Delete(*UEvsSaveSubsystem::GetSlotPath(UEvsSaveSubsystem::SlotName(Index)), false, true, true);
		}
	}
}

// 場所の判定・入口の記憶・入口の見張り・使える条件（ワールドなし）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsRngRulesTest, "Evs.Game.Travel.Acceptance.DungeonRules", RngFlags)
bool FEvsRngRulesTest::RunTest(const FString& Parameters)
{
	using namespace EvsTravel;

	// ダンジョンの円：円の中ならそのダンジョン。重なるときは中心が近い方。半径 0 は数えない。
	TArray<FDungeonSite> Sites;
	Sites.Add({ TEXT("d_a"), FVector2D(0.0, 0.0), 30.0 });
	Sites.Add({ TEXT("d_b"), FVector2D(40.0, 0.0), 30.0 });
	Sites.Add({ TEXT("d_c"), FVector2D(1000.0, 0.0), 0.0 });
	TestEqual(TEXT("円の中は、そのダンジョン"), FindDungeonAt(FVector2D(-20.0, 0.0), Sites), 0);
	TestEqual(TEXT("円が重なるときは、中心が近い方"), FindDungeonAt(FVector2D(30.0, 0.0), Sites), 1);
	TestEqual(TEXT("円の外は、ダンジョンではない"), FindDungeonAt(FVector2D(0.0, 500.0), Sites), INDEX_NONE);
	TestEqual(TEXT("半径 0 は数えない"), FindDungeonAt(FVector2D(1000.0, 0.0), Sites), INDEX_NONE);
	TestEqual(TEXT("ダンジョンが無ければ、ダンジョンではない"), FindDungeonAt(FVector2D(0.0, 0.0), TArray<FDungeonSite>()), INDEX_NONE);
	// 長方形の範囲（WFC で作るダンジョンの並び）：角の外は円と違って中に入らない。
	TArray<FDungeonSite> Rects;
	FDungeonSite Rect;
	Rect.Id = TEXT("d_rect");
	Rect.Center = FVector2D(0.0, 0.0);
	Rect.HalfSizeM = FVector2D(68.0, 68.0);
	Rects.Add(Rect);
	TestEqual(TEXT("長方形の中は、そのダンジョン"), FindDungeonAt(FVector2D(67.0, -67.0), Rects), 0);
	TestEqual(TEXT("長方形の外は、ダンジョンではない"), FindDungeonAt(FVector2D(69.0, 0.0), Rects), INDEX_NONE);
	Rect.HalfSizeM = FVector2D(68.0, 0.0);
	Rect.RadiusM = 10.0;
	Rects = { Rect };
	TestEqual(TEXT("長方形の大きさが 0 なら円で決める"), FindDungeonAt(FVector2D(5.0, 5.0), Rects), 0);
	TestEqual(TEXT("円の外は長方形の大きさがあっても外"), FindDungeonAt(FVector2D(60.0, 0.0), Rects), INDEX_NONE);
	FPlaceFacts Facts;
	Facts.bInsideTown = true;
	Facts.bInDungeon = true;
	TestTrue(TEXT("町の中のダンジョン（ほこらなど）は、ダンジョンとして扱う"), KindAt(Facts) == EEvsPlaceKind::Dungeon);

	// 輪とステップを使える場所：ダンジョンだけ。
	FString Error;
	for (const EEvsPlaceKind Kind : { EEvsPlaceKind::Overworld, EEvsPlaceKind::Town, EEvsPlaceKind::Sea })
	{
		Error.Reset();
		TestFalse(FString::Printf(TEXT("%s では輪を使えない"), KindName(Kind)), CanUse(EEvsTravelTool::PrayerRing, Kind, Error));
		TestFalse(TEXT("輪を断る理由が出る"), Error.IsEmpty());
		Error.Reset();
		TestFalse(FString::Printf(TEXT("%s ではステップを使えない"), KindName(Kind)), CanUse(EEvsTravelTool::Step, Kind, Error));
		TestFalse(TEXT("ステップを断る理由が出る"), Error.IsEmpty());
	}
	TestTrue(TEXT("ダンジョンでは輪を使える"), CanUse(EEvsTravelTool::PrayerRing, EEvsPlaceKind::Dungeon, Error));
	TestTrue(TEXT("ダンジョンではステップを使える"), CanUse(EEvsTravelTool::Step, EEvsPlaceKind::Dungeon, Error));

	// 輪を使う：入口を覚えていなければ断り、品は減らない。覚えていれば 1 つ減る。
	FEvsInventoryState Items;
	Items.Items.Add(TEXT("tool_inori_no_wa"), 2);
	FString Message;
	TestFalse(TEXT("入口を覚えていなければ、ダンジョンの中でも輪を使えない"), TryUseItem(Items, TEXT("tool_inori_no_wa"), EEvsPlaceKind::Dungeon, false, Message));
	TestFalse(TEXT("理由が出る"), Message.IsEmpty());
	TestEqual(TEXT("断られた輪は減らない"), EvsInventory::GetCount(Items, TEXT("tool_inori_no_wa")), 2);
	TestFalse(TEXT("入口を覚えていても、地上では使えない"), TryUseItem(Items, TEXT("tool_inori_no_wa"), EEvsPlaceKind::Overworld, true, Message));
	TestEqual(TEXT("地上で断られた輪も減らない"), EvsInventory::GetCount(Items, TEXT("tool_inori_no_wa")), 2);
	TestTrue(TEXT("入口を覚えていて、ダンジョンの中なら使える"), TryUseItem(Items, TEXT("tool_inori_no_wa"), EEvsPlaceKind::Dungeon, true, Message));
	TestEqual(TEXT("使うと輪が 1 つ減る"), EvsInventory::GetCount(Items, TEXT("tool_inori_no_wa")), 1);

	// 入口の記憶：1 つだけ。負の座標も扱える。ほかの印には触れない。
	TArray<FName> Marks;
	Marks.Add(TEXT("town.flute.town_a"));
	FVector2D Entrance;
	TestFalse(TEXT("何も覚えていなければ、入口は無い"), EntranceOf(Marks, Entrance));
	RememberEntrance(Marks, FVector2D(-12345.4, 678.6));
	TestTrue(TEXT("覚えた入口を読める（cm の整数に丸める）"), EntranceOf(Marks, Entrance) && Entrance.Equals(FVector2D(-12345.0, 679.0), 0.01));
	RememberEntrance(Marks, FVector2D(500.0, -250.0));
	TestTrue(TEXT("新しく覚えると置き換わる"), EntranceOf(Marks, Entrance) && Entrance.Equals(FVector2D(500.0, -250.0), 0.01));
	TestEqual(TEXT("入口の印は 1 つだけ（笛の印と合わせて 2 つ）"), Marks.Num(), 2);
	TestTrue(TEXT("笛の記録は、入口の記憶に影響されない"), FluteTown(Marks) == FName(TEXT("town_a")));
	Marks.Add(TEXT("dungeon.entrance.broken"));
	TestTrue(TEXT("壊れた印があっても、正しい入口を読める"), EntranceOf(Marks, Entrance) && Entrance.Equals(FVector2D(500.0, -250.0), 0.01));
	TestTrue(TEXT("忘れると true"), ForgetEntrance(Marks));
	TestFalse(TEXT("忘れたあとは入口が無い"), EntranceOf(Marks, Entrance));
	TestFalse(TEXT("もう忘れたものは、もう一度忘れても false"), ForgetEntrance(Marks));
	TestTrue(TEXT("笛の記録は残る"), FluteTown(Marks) == FName(TEXT("town_a")));
	{
		TArray<FName> Broken;
		Broken.Add(TEXT("dungeon.entrance.abc.def"));
		TestFalse(TEXT("数でない印は、入口として読まない（古い保存・壊れた保存）"), EntranceOf(Broken, Entrance));
	}

	// 入口の見張り：中へ入る直前に外で最後にいた位置を覚える。外にいる間は忘れる。
	TArray<FName> WatchFlags;
	FEntranceWatch Watch;
	TestFalse(TEXT("外にいる間は何も覚えない"), Watch.Observe(false, FVector2D(100.0, 0.0), WatchFlags) || EntranceOf(WatchFlags, Entrance));
	TestFalse(TEXT("もう一度外を観測しても何も起きない"), Watch.Observe(false, FVector2D(200.0, 0.0), WatchFlags));
	TestTrue(TEXT("中へ入った瞬間に、入口を覚える"), Watch.Observe(true, FVector2D(300.0, 0.0), WatchFlags));
	TestTrue(TEXT("入口は、中へ入る直前に外で最後にいた位置"), EntranceOf(WatchFlags, Entrance) && Entrance.Equals(FVector2D(200.0, 0.0), 0.01));
	TestFalse(TEXT("中にいる間は、入口を変えない"), Watch.Observe(true, FVector2D(5000.0, 0.0), WatchFlags));
	TestTrue(TEXT("中を歩き回っても、入口はそのまま"), EntranceOf(WatchFlags, Entrance) && Entrance.Equals(FVector2D(200.0, 0.0), 0.01));
	TestTrue(TEXT("外へ出ると、入口を忘れる"), Watch.Observe(false, FVector2D(250.0, 100.0), WatchFlags) && !EntranceOf(WatchFlags, Entrance));
	TestTrue(TEXT("別の入口から入り直すと、その入口を覚える"), Watch.Observe(true, FVector2D(0.0, 300.0), WatchFlags) && EntranceOf(WatchFlags, Entrance) && Entrance.Equals(FVector2D(250.0, 100.0), 0.01));
	{
		// 最初の観測が中（保存を読み込んだ直後など）：外の位置を知らないので、印は変えない。
		TArray<FName> Loaded;
		RememberEntrance(Loaded, FVector2D(7.0, 8.0));
		FEntranceWatch Fresh;
		TestFalse(TEXT("最初から中なら、保存から戻した入口をそのまま使う（変えない）"), Fresh.Observe(true, FVector2D(0.0, 0.0), Loaded));
		TestTrue(TEXT("戻した入口は残っている"), EntranceOf(Loaded, Entrance) && Entrance.Equals(FVector2D(7.0, 8.0), 0.01));
		TArray<FName> Empty;
		FEntranceWatch Fresh2;
		TestFalse(TEXT("最初から中で印も無ければ、入口は無いまま"), Fresh2.Observe(true, FVector2D(0.0, 0.0), Empty) || EntranceOf(Empty, Entrance));
	}

	// ステップの習得：全体の印（フライの印とは別）。
	{
		TArray<FName> LearnFlags;
		TestFalse(TEXT("印が無ければ、ステップは覚えていない"), StepLearned(LearnFlags));
		LearnStep(LearnFlags);
		LearnStep(LearnFlags);
		TestTrue(TEXT("印を立てると覚えたことになり、印は増えない"), StepLearned(LearnFlags) && LearnFlags.Num() == 1 && !FlyLearned(LearnFlags));
	}

	// ステップを唱えられる条件：同行中・覚えている・ダンジョンの中・入口・MP の順に断る。
	FEvsPartyMember Caster;
	Caster.Name = TEXT("ゼナ");
	FEvsSpellDef Spell;
	Spell.Id = TEXT("step");
	Spell.Travel = TEXT("Step");
	Spell.MpCost = 20.f;
	TestTrue(TEXT("覚えていて、ダンジョンの中で、入口があり、MP があれば唱えられる"), CanCastStep(Caster, true, Spell, 20.f, EEvsPlaceKind::Dungeon, true, Error));
	Error.Reset();
	TestFalse(TEXT("覚えていなければ唱えられない"), CanCastStep(Caster, false, Spell, 100.f, EEvsPlaceKind::Dungeon, true, Error));
	TestFalse(TEXT("理由が出る"), Error.IsEmpty());
	Error.Reset();
	TestFalse(TEXT("地上では唱えられない"), CanCastStep(Caster, true, Spell, 100.f, EEvsPlaceKind::Overworld, true, Error));
	TestFalse(TEXT("町では唱えられない"), CanCastStep(Caster, true, Spell, 100.f, EEvsPlaceKind::Town, true, Error));
	TestFalse(TEXT("海の上では唱えられない"), CanCastStep(Caster, true, Spell, 100.f, EEvsPlaceKind::Sea, true, Error));
	Error.Reset();
	TestFalse(TEXT("入口を覚えていなければ唱えられない"), CanCastStep(Caster, true, Spell, 100.f, EEvsPlaceKind::Dungeon, false, Error));
	TestFalse(TEXT("入口の理由が出る"), Error.IsEmpty());
	Error.Reset();
	TestFalse(TEXT("MP が足りなければ唱えられない"), CanCastStep(Caster, true, Spell, 19.f, EEvsPlaceKind::Dungeon, true, Error));
	TestFalse(TEXT("MP の理由が出る"), Error.IsEmpty());
	Caster.State = EEvsMemberState::Down;
	TestFalse(TEXT("戦闘不能の人は唱えられない"), CanCastStep(Caster, true, Spell, 100.f, EEvsPlaceKind::Dungeon, true, Error));
	Caster.State = EEvsMemberState::Active;
	Spell.Travel = TEXT("Fly");
	TestFalse(TEXT("ステップの定義でなければ、ステップとして唱えられない"), CanCastStep(Caster, true, Spell, 100.f, EEvsPlaceKind::Dungeon, true, Error));
	return true;
}

// 試験の場（小さなダンジョンの円）で、輪を使うと入口の外へ出る。仲間も一緒。保存の往復（ワールドあり）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsRngDungeonFlowTest, "Evs.Game.Travel.Acceptance.DungeonFlow", RngFlags)
bool FEvsRngDungeonFlowTest::RunTest(const FString& Parameters)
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
	UEvsScreenFlowSubsystem* Flow = World->GetSubsystem<UEvsScreenFlowSubsystem>();
	UEvsInventorySubsystem* Inventory = GameInstance ? GameInstance->GetSubsystem<UEvsInventorySubsystem>() : nullptr;
	UEvsPartySubsystem* Party = GameInstance ? GameInstance->GetSubsystem<UEvsPartySubsystem>() : nullptr;
	UEvsProgressSubsystem* Progress = GameInstance ? GameInstance->GetSubsystem<UEvsProgressSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("進行役"), GameMode) || !TestNotNull(TEXT("人物の表"), Units) || !TestNotNull(TEXT("画面の流れ"), Flow)
		|| !TestNotNull(TEXT("持ち物"), Inventory) || !TestNotNull(TEXT("名簿"), Party) || !TestNotNull(TEXT("進行"), Progress))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	RngDeleteTestSlots();

	// 小さなダンジョン：中心 (0, 3000) m、半径 30 m。町は無い。
	const FVector2D DungeonCenterM(0.0, 3000.0);
	TArray<EvsTravel::FDungeonSite> Dungeons;
	Dungeons.Add({ TEXT("d_test"), DungeonCenterM, 30.0 });

	auto GetFlags = [Progress]() { TArray<FName> Marks; Progress->GetFlags(Marks); return Marks; };
	auto PutLeader = [Units](const FVector2D& PosM) { Units->SetLeaderLocation(FVector(PosM.X * 100.0, PosM.Y * 100.0, Units->GetLeaderLocation().Z)); };
	auto SetRings = [Inventory](int32 Num)
	{
		FEvsInventoryState Next;
		if (Num > 0)
		{
			Next.Items.Add(TEXT("tool_inori_no_wa"), Num);
		}
		Inventory->SetState(Next);
	};
	auto Rings = [Inventory]() { return Inventory->GetCount(TEXT("tool_inori_no_wa")); };
	auto EntranceCm = [&GetFlags](FVector2D& Out) { return EvsTravel::EntranceOf(GetFlags(), Out); };
	FString Message;

	Progress->SetFlags({});
	GameMode->SetTravelTowns({});	// 町は無い（町の中でも輪は使えない、とは別に、場所を地上かダンジョンだけにする）
	const FVector2D FarM(0.0, 1000.0);	// ダンジョンから遠い外
	PutLeader(FarM);

	// 試験の円を渡す前（仮の場面の洞窟は遠くにある）：ここは地上で、入口は覚えない。輪は使えず、減らない。
	GameMode->UpdateDungeonEntrance();
	TestTrue(TEXT("試験の円が無ければ、ここは地上"), GameMode->GetCurrentPlaceKind() == EEvsPlaceKind::Overworld);
	PutLeader(DungeonCenterM);
	GameMode->UpdateDungeonEntrance();
	TestTrue(TEXT("試験の円を渡していなければ、同じ位置でも地上のまま。入口も覚えない"), GameMode->GetCurrentPlaceKind() == EEvsPlaceKind::Overworld && GetFlags().Num() == 0);
	SetRings(1);
	TestFalse(TEXT("地上では輪を使えない"), GameMode->UseTravelItem(TEXT("tool_inori_no_wa"), Message));
	TestFalse(TEXT("理由が出る"), Message.IsEmpty());
	TestEqual(TEXT("断られた輪は減らない"), Rings(), 1);

	// ダンジョンの円を渡す。外では地上で、入口は覚えない。
	GameMode->SetTravelDungeons(Dungeons);
	PutLeader(FarM);
	GameMode->UpdateDungeonEntrance();
	TestTrue(TEXT("円の外は地上"), GameMode->GetCurrentPlaceKind() == EEvsPlaceKind::Overworld);
	FVector2D Entrance;
	TestFalse(TEXT("外にいる間は入口を覚えていない"), EntranceCm(Entrance));
	Message.Reset();
	TestFalse(TEXT("外では輪を使えない"), GameMode->UseTravelItem(TEXT("tool_inori_no_wa"), Message));
	TestEqual(TEXT("断られた輪は減らない"), Rings(), 1);

	// 入口の外（円の縁の少し外）まで歩いてから、中へ入る。入口は、中へ入る直前に外で最後にいた位置になる。
	const FVector2D BesideM(0.0, 2965.0);	// 円（半径 30 m）の縁のすぐ外（南 35 m）
	PutLeader(BesideM);
	GameMode->UpdateQuestGoals();	// 0.25 秒ごとの確認の中から、入口の見張りが働く
	PutLeader(DungeonCenterM);
	GameMode->UpdateQuestGoals();
	TestTrue(TEXT("円の中は、ダンジョン"), GameMode->GetCurrentPlaceKind() == EEvsPlaceKind::Dungeon);
	TestTrue(TEXT("中へ入ると、入口を覚える"), EntranceCm(Entrance));
	TestTrue(TEXT("入口は、中へ入る直前に外で最後に立っていた位置（縁のすぐ外）"), Entrance.Equals(BesideM * 100.0, 1.0));
	PutLeader(DungeonCenterM + FVector2D(10.0, 5.0));
	GameMode->UpdateDungeonEntrance();
	TestTrue(TEXT("中を歩き回っても、入口は変わらない"), EntranceCm(Entrance) && Entrance.Equals(BesideM * 100.0, 1.0));

	// 仲間は主人公の近くにいるとは限らない（試験では離れた所）。輪を使うと、仲間も入口の近くへ着く。
	TArray<int32> CompanionUnits;
	for (const FEvsPartyMember& Member : Party->GetRoster().Members)
	{
		const int32 UnitId = Member.Protagonist ? 0 : GameMode->FindCompanionUnitId(Member.PersonId);
		if (UnitId != 0)
		{
			CompanionUnits.Add(UnitId);
		}
	}
	TestTrue(TEXT("同行中の仲間がいる"), CompanionUnits.Num() > 0);

	// 持ち物の画面から輪を使う：メニューを閉じ、入口の外へ出る。輪は 1 つ減る。入口の記憶は消える。
	Flow->OpenMenu(EEvsMenuTab::Items);
	Party->SetItemCursor(0, 1);
	Message.Reset();
	TestTrue(FString::Printf(TEXT("ダンジョンの中で、持ち物の画面から輪を使える（%s）"), *Message), GameMode->UseSelectedItem(Message));
	TestFalse(TEXT("結果の文が出る"), Message.IsEmpty());
	TestEqual(TEXT("輪が 1 つ減る"), Rings(), 0);
	TestTrue(TEXT("メニューは閉じて、遊びへ戻る（飛ぶ画面にはならない）"), Flow->GetState().Screen == EEvsScreen::Playing && !GameMode->IsFlying());
	const FVector Leader = Units->GetLeaderLocation();
	TestTrue(TEXT("主人公は、覚えていた入口へ着く"), FVector2D::Distance(FVector2D(Leader.X, Leader.Y), BesideM * 100.0) < 1.0);
	TestTrue(TEXT("いまは円の外（地上）"), GameMode->GetCurrentPlaceKind() == EEvsPlaceKind::Overworld);
	TestFalse(TEXT("外へ出たので、入口の記憶は消えている"), EntranceCm(Entrance));
	{
		bool bNear = true;
		for (const int32 UnitId : CompanionUnits)
		{
			FVector Where;
			bNear = bNear && Units->GetUnitLocation(UnitId, Where) && FVector2D::Distance(FVector2D(Where.X, Where.Y), BesideM * 100.0) < 1000.0;
		}
		TestTrue(TEXT("同行中の仲間も、入口の近くへ着く"), bNear);
	}

	// 入口を覚えていないとき（保存を読み込んで印が無い・最初からダンジョンの中など）：中にいても輪は使えず、品は減らず、動かない。
	SetRings(1);
	PutLeader(DungeonCenterM);
	Progress->SetFlags({});	// 入口の印を消す。見張りは「中」にいると覚えたまま
	GameMode->UpdateDungeonEntrance();	// 外から中へ入った扱い（外の位置を覚えているので、ここでは入口を覚える）
	Progress->SetFlags({});
	GameMode->UpdateDungeonEntrance();	// 中にいる間は覚え直さない
	TestTrue(TEXT("ダンジョンの中だが、入口の印は無い"), GameMode->GetCurrentPlaceKind() == EEvsPlaceKind::Dungeon && !EntranceCm(Entrance));
	const FVector BeforeRefused = Units->GetLeaderLocation();
	Message.Reset();
	TestFalse(TEXT("入口を覚えていなければ、ダンジョンの中でも輪を使えない"), GameMode->UseTravelItem(TEXT("tool_inori_no_wa"), Message));
	TestFalse(TEXT("理由が出る"), Message.IsEmpty());
	TestEqual(TEXT("断られた輪は減らない"), Rings(), 1);
	TestTrue(TEXT("動かない"), Units->GetLeaderLocation().Equals(BeforeRefused, 0.5));

	// 別の入口から入り直すと、その入口へ戻る。
	const FVector2D OtherSideM(0.0, 3040.0);	// 北の縁のすぐ外
	PutLeader(OtherSideM);
	GameMode->UpdateDungeonEntrance();
	PutLeader(DungeonCenterM);
	GameMode->UpdateDungeonEntrance();
	TestTrue(TEXT("別の入口から入ると、その入口を覚える"), EntranceCm(Entrance) && Entrance.Equals(OtherSideM * 100.0, 1.0));
	Message.Reset();
	TestTrue(FString::Printf(TEXT("輪を使える（%s）"), *Message), GameMode->UseTravelItem(TEXT("tool_inori_no_wa"), Message));
	TestEqual(TEXT("輪が 1 つ減る"), Rings(), 0);
	TestTrue(TEXT("別の入口（北側）の外へ着く"), FVector2D::Distance(FVector2D(Units->GetLeaderLocation().X, Units->GetLeaderLocation().Y), OtherSideM * 100.0) < 1.0);

	// 輪が無ければ使えない（ダンジョンの中・入口もあるとき）。
	PutLeader(DungeonCenterM);
	GameMode->UpdateDungeonEntrance();
	SetRings(0);
	TestTrue(TEXT("中へ入り直して、入口を覚える"), EntranceCm(Entrance));
	Message.Reset();
	TestFalse(TEXT("輪を持っていなければ使えない"), GameMode->UseTravelItem(TEXT("tool_inori_no_wa"), Message));
	TestFalse(TEXT("理由が出る"), Message.IsEmpty());

	// ステップ（巻物で覚える魔法。フライと同じく全員が唱えられる。MP 20【仮】）：ダンジョンの中で入口を覚えていれば、輪と同じく入口の外へ出る。
	{
		const UEvsMasterDataSubsystem* Master = GameInstance->GetSubsystem<UEvsMasterDataSubsystem>();
		const FEvsSpellDef* StepSpell = Master ? Master->Get().FindSpell(TEXT("step")) : nullptr;
		const FEvsItemDef* StepScroll = Master ? Master->Get().FindItem(TEXT("scroll_step")) : nullptr;
		if (TestTrue(TEXT("ステップの魔法（移動・MP 20）と巻物の定義がある"), StepSpell && StepSpell->Travel == FName(TEXT("Step")) && StepSpell->MpCost == 20.f
			&& StepScroll && StepScroll->GrantsTravel == FName(TEXT("Step"))))
		{
			// MP の最大が 20 以上の人（魔法を使う仲間）を 1 人選び、その人だけに MP を持たせる。
			int32 CasterUnit = 0;
			float CasterMax = 0.f;
			for (const FEvsPartyMember& Member : Party->GetRoster().Members)
			{
				const int32 Other = Member.Protagonist ? Units->GetLeaderUnitId() : GameMode->FindCompanionUnitId(Member.PersonId);
				float Mp = 0.f;
				float MaxMp = 0.f;
				if (CasterUnit == 0 && Other != 0 && Units->GetUnitMp(Other, Mp, MaxMp) && MaxMp >= 20.f)
				{
					CasterUnit = Other;
					CasterMax = MaxMp;
				}
			}
			if (!TestTrue(TEXT("MP を 20 以上持てる人が同行している"), CasterUnit != 0))
			{
				Wrapper.ForwardErrorMessages(this);
				Wrapper.DestroyTestWorld(true);
				return false;
			}
			auto OnlyLeaderMp = [Party, Units, GameMode, CasterUnit](float Value)
			{
				for (const FEvsPartyMember& Member : Party->GetRoster().Members)
				{
					const int32 Other = Member.Protagonist ? Units->GetLeaderUnitId() : GameMode->FindCompanionUnitId(Member.PersonId);
					if (Other != 0)
					{
						Units->SetUnitMp(Other, 0.f);
					}
				}
				Units->SetUnitMp(CasterUnit, Value);
			};
			auto LeaderMp = [Units, CasterUnit]() { float Mp = 0.f; float MaxMp = 0.f; Units->GetUnitMp(CasterUnit, Mp, MaxMp); return Mp; };
			auto UseStepFromMenu = [&]()
			{
				FEvsInventoryState Next;
				Next.Items.Add(TEXT("scroll_step"), 1);
				Inventory->SetState(Next);
				Flow->OpenMenu(EEvsMenuTab::Items);
				Party->SetItemCursor(0, 1);
				return GameMode->UseSelectedItem(Message);
			};
			// 中へ入り直して入口を覚える（北の縁のすぐ外から）。
			PutLeader(OtherSideM);
			GameMode->UpdateDungeonEntrance();
			PutLeader(DungeonCenterM);
			GameMode->UpdateDungeonEntrance();
			TestTrue(TEXT("ダンジョンの中で入口を覚えている"), GameMode->GetCurrentPlaceKind() == EEvsPlaceKind::Dungeon && EntranceCm(Entrance));
			OnlyLeaderMp(CasterMax);

			Message.Reset();
			const FVector InsideBefore = Units->GetLeaderLocation();
			TestFalse(TEXT("まだ覚えていなければ、ステップを唱えられない"), UseStepFromMenu());
			TestFalse(TEXT("理由が出る"), Message.IsEmpty());
			TestTrue(TEXT("MP は減らず、動かない"), FMath::IsNearlyEqual(LeaderMp(), CasterMax) && Units->GetLeaderLocation().Equals(InsideBefore, 0.5));
			Flow->CloseMenu();

			TArray<FName> LearnedFlags = GetFlags();
			EvsTravel::LearnStep(LearnedFlags);
			Progress->SetFlags(LearnedFlags);
			TestTrue(TEXT("巻物の印を立てると覚えたことになる（フライの印とは別）"), EvsTravel::StepLearned(GetFlags()) && !EvsTravel::FlyLearned(GetFlags()));
			OnlyLeaderMp(19.f);
			Message.Reset();
			TestFalse(TEXT("MP が足りなければ唱えられない"), UseStepFromMenu());
			TestFalse(TEXT("理由が出る"), Message.IsEmpty());
			TestTrue(TEXT("MP は減らない"), LeaderMp() == 19.f);
			Flow->CloseMenu();

			OnlyLeaderMp(CasterMax);
			Message.Reset();
			TestTrue(FString::Printf(TEXT("覚えていて MP があれば、持ち物の画面から唱えられる（%s）"), *Message), UseStepFromMenu());
			TestTrue(TEXT("MP が 20 減る"), FMath::IsNearlyEqual(LeaderMp(), CasterMax - 20.f));
			TestTrue(TEXT("メニューは閉じて、遊びへ戻る"), Flow->GetState().Screen == EEvsScreen::Playing && !GameMode->IsFlying());
			TestTrue(TEXT("入口（北の縁のすぐ外）へ着き、円の外になる"), FVector2D::Distance(FVector2D(Units->GetLeaderLocation().X, Units->GetLeaderLocation().Y), OtherSideM * 100.0) < 1.0
				&& GameMode->GetCurrentPlaceKind() == EEvsPlaceKind::Overworld);
			TestFalse(TEXT("入口の記憶は消える"), EntranceCm(Entrance));
			TestEqual(TEXT("巻物は使っても減らない"), Inventory->GetCount(TEXT("scroll_step")), 1);

			// ダンジョンの外では唱えられない。MP は減らない。
			Message.Reset();
			TestFalse(TEXT("外では唱えられない"), UseStepFromMenu());
			TestFalse(TEXT("理由が出る"), Message.IsEmpty());
			TestTrue(TEXT("MP は減らない"), FMath::IsNearlyEqual(LeaderMp(), CasterMax - 20.f));
			Flow->CloseMenu();

			// 中にいても、入口を覚えていなければ唱えられない。
			PutLeader(DungeonCenterM);
			GameMode->UpdateDungeonEntrance();	// 外から中へ入ったので、入口を覚える
			TArray<FName> NoEntrance = GetFlags();
			EvsTravel::ForgetEntrance(NoEntrance);
			Progress->SetFlags(NoEntrance);
			Message.Reset();
			TestFalse(TEXT("入口を覚えていなければ、ダンジョンの中でも唱えられない"), UseStepFromMenu());
			TestFalse(TEXT("理由が出る"), Message.IsEmpty());
			TestTrue(TEXT("MP は減らず、動かない"), FMath::IsNearlyEqual(LeaderMp(), CasterMax - 20.f) && GameMode->GetCurrentPlaceKind() == EEvsPlaceKind::Dungeon);
			Flow->CloseMenu();
			// 後始末：外へ出て入り直し、入口を覚え直す（このあとの保存の試験のため）。
			PutLeader(OtherSideM);
			GameMode->UpdateDungeonEntrance();
			PutLeader(DungeonCenterM);
			GameMode->UpdateDungeonEntrance();
			TestTrue(TEXT("入り直すと、入口をまた覚える"), EntranceCm(Entrance));
		}
	}

	// 保存：入口の記憶は、保存と読み込みの往復で残る（進行の印に載る。保存の形は変わらない）。
	const FVector2D Remembered = Entrance;
	FString SaveMessage;
	if (TestTrue(TEXT("記録の枠 1 へ保存できる"), GameMode->SaveToSlotIndex(0, SaveMessage)))
	{
		Progress->SetFlags({});
		TestFalse(TEXT("印を空にすると、入口は無い"), EntranceCm(Entrance));
		TestTrue(TEXT("読み込める"), GameMode->LoadFromSlotIndex(0, SaveMessage));
		TestTrue(TEXT("読み込むと、入口の記憶が戻る"), EntranceCm(Entrance) && Entrance.Equals(Remembered, 0.01));
	}
	Progress->SetFlags({});
	if (TestTrue(TEXT("記録の枠 2 へ、入口の印の無い状態を保存できる（古い保存の代わり）"), GameMode->SaveToSlotIndex(1, SaveMessage)))
	{
		TArray<FName> WithEntrance;
		EvsTravel::RememberEntrance(WithEntrance, FVector2D(1.0, 2.0));
		Progress->SetFlags(WithEntrance);
		TestTrue(TEXT("読み込める"), GameMode->LoadFromSlotIndex(1, SaveMessage));
		TestFalse(TEXT("入口の印が無い保存を読むと、入口は無い（空として読める）"), EntranceCm(Entrance));
	}

	RngDeleteTestSlots();
	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
