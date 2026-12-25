// スルー（魔法。利用者の決定 2026-12-22）の受入の試験。
// 決まり：スルーのまきものを拾うと全員が覚える。MP 30【仮】。唱えると 15 秒のあいだ、決まった壁（AEvsThroughWall）の当たりが無くなり、
// 通り抜けられる。扉は開かない。15 秒たつと元の壁に戻る。戦闘中は唱えられない。
// 確かめるのは外から見える結果：覚え方・唱えられる条件・MP の減り方・15 秒の区切り・壁の当たりが消えて戻ること。
// 注意：まとめ読み込みで名前がぶつからないよう、補助の名前には Thr の頭を付ける。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "Components/PrimitiveComponent.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsGameFramework.h"
#include "EvsScreenFlowSubsystem.h"
#include "EvsThroughWall.h"
#include "EvsUnitSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags ThrFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
}

// 習得・唱えられる条件・15 秒の区切り（ワールドなし）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsThrRulesTest, "Evs.Game.Travel.Acceptance.ThroughRules", ThrFlags)
bool FEvsThrRulesTest::RunTest(const FString& Parameters)
{
	using namespace EvsTravel;

	// 習得：全体の印（フライ・ステップの印とは別）。
	TArray<FName> Flags;
	TestFalse(TEXT("印が無ければ、スルーは覚えていない"), ThroughLearned(Flags));
	LearnThrough(Flags);
	LearnThrough(Flags);
	TestTrue(TEXT("印を立てると覚えたことになり、印は増えない"), ThroughLearned(Flags) && Flags.Num() == 1 && !FlyLearned(Flags) && !StepLearned(Flags));

	// 唱えられる条件：魔法の種類・同行中・覚えている・MP の順に断る。場所の制限は無い。
	FEvsPartyMember Caster;
	Caster.Name = TEXT("ゼナ");
	FEvsSpellDef Spell;
	Spell.Id = TEXT("through");
	Spell.Travel = TEXT("Through");
	Spell.MpCost = 30.f;
	FString Error;
	TestTrue(TEXT("覚えていて、MP があれば唱えられる（場所は問わない）"), CanCastThrough(Caster, true, Spell, 30.f, Error));
	TestFalse(TEXT("覚えていなければ唱えられない"), CanCastThrough(Caster, false, Spell, 100.f, Error));
	TestFalse(TEXT("覚えていない理由が出る"), Error.IsEmpty());
	Error.Reset();
	TestFalse(TEXT("MP が足りなければ唱えられない"), CanCastThrough(Caster, true, Spell, 29.f, Error));
	TestFalse(TEXT("MP の理由が出る"), Error.IsEmpty());
	Caster.State = EEvsMemberState::Down;
	TestFalse(TEXT("戦闘不能の人は唱えられない"), CanCastThrough(Caster, true, Spell, 100.f, Error));
	Caster.State = EEvsMemberState::Active;
	Spell.Travel = TEXT("Step");
	TestFalse(TEXT("スルーの定義でなければ、スルーとして唱えられない"), CanCastThrough(Caster, true, Spell, 100.f, Error));

	// 15 秒の区切り：終わりの時刻の前までが貫通できる。
	TestTrue(TEXT("貫通できる時間は 15 秒"), FMath::IsNearlyEqual(ThroughSec, 15.0));
	TestTrue(TEXT("唱えた直後は貫通できる"), ThroughActive(100.0, 100.0 + ThroughSec));
	TestTrue(TEXT("終わりの少し前も貫通できる"), ThroughActive(114.99, 100.0 + ThroughSec));
	TestFalse(TEXT("終わりの時刻ちょうどで、貫通できなくなる"), ThroughActive(115.0, 100.0 + ThroughSec));
	TestFalse(TEXT("唱えていなければ（終わりが 0）貫通できない"), ThroughActive(1.0, 0.0));
	return true;
}

// 唱える流れ：データ（魔法とまきもの）・MP・メニュー・15 秒・壁の当たりが消えて戻る（ワールドあり）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsThrFlowTest, "Evs.Game.Travel.Acceptance.ThroughFlow", ThrFlags)
bool FEvsThrFlowTest::RunTest(const FString& Parameters)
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
	const UEvsMasterDataSubsystem* Master = GameInstance ? GameInstance->GetSubsystem<UEvsMasterDataSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("進行役"), GameMode) || !TestNotNull(TEXT("人物の表"), Units) || !TestNotNull(TEXT("画面の流れ"), Flow)
		|| !TestNotNull(TEXT("持ち物"), Inventory) || !TestNotNull(TEXT("名簿"), Party) || !TestNotNull(TEXT("進行"), Progress) || !TestNotNull(TEXT("マスターデータ"), Master))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}

	// データ：スルーの魔法（移動・MP 30）と、拾うと覚えるまきもの。
	const FEvsSpellDef* Spell = Master->Get().FindSpell(TEXT("through"));
	const FEvsItemDef* Scroll = Master->Get().FindItem(TEXT("scroll_through"));
	if (!TestTrue(TEXT("スルーの魔法（移動 Through・MP 30）とまきものの定義がある"),
		Spell && Spell->Travel == FName(TEXT("Through")) && Spell->MpCost == 30.f && Scroll && Scroll->GrantsTravel == FName(TEXT("Through"))))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}

	// MP の最大が 30 以上の人（魔法を使う仲間）を 1 人選ぶ。
	int32 CasterUnit = 0;
	float CasterMax = 0.f;
	for (const FEvsPartyMember& Member : Party->GetRoster().Members)
	{
		const int32 Other = Member.Protagonist ? Units->GetLeaderUnitId() : GameMode->FindCompanionUnitId(Member.PersonId);
		float Mp = 0.f;
		float MaxMp = 0.f;
		if (CasterUnit == 0 && Other != 0 && Units->GetUnitMp(Other, Mp, MaxMp) && MaxMp >= 30.f)
		{
			CasterUnit = Other;
			CasterMax = MaxMp;
		}
	}
	if (!TestTrue(TEXT("MP を 30 以上持てる人が同行している"), CasterUnit != 0))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	auto OnlyCasterMp = [&](float Value)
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
	auto CasterMp = [&]() { float Mp = 0.f; float MaxMp = 0.f; Units->GetUnitMp(CasterUnit, Mp, MaxMp); return Mp; };
	FString Message;
	auto UseScrollFromMenu = [&]()
	{
		FEvsInventoryState Next;
		Next.Items.Add(TEXT("scroll_through"), 1);
		Inventory->SetState(Next);
		Flow->OpenMenu(EEvsMenuTab::Items);
		Party->SetItemCursor(0, 1);
		return GameMode->UseSelectedItem(Message);
	};

	// 決まった壁を 1 枚置く。ふだんは当たりがあり、通れない。
	AEvsThroughWall* Wall = World->SpawnActor<AEvsThroughWall>(FVector(0.0, 0.0, 0.0), FRotator::ZeroRotator);
	if (!TestNotNull(TEXT("壁を置ける"), Wall))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	UPrimitiveComponent* WallBody = Cast<UPrimitiveComponent>(Wall->GetRootComponent());
	if (!TestNotNull(TEXT("壁の当たりの部品"), WallBody))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	Wall->RefreshPassing();
	TestFalse(TEXT("ふだんの壁は通れない状態"), Wall->IsPassing());
	TestTrue(TEXT("ふだんの壁は当たりがある"), WallBody->GetCollisionEnabled() == ECollisionEnabled::QueryAndPhysics && Wall->GetRootComponent()->IsVisible());
	TestFalse(TEXT("まだ唱えていなければ、貫通中ではない"), GameMode->IsThroughActive());

	// まだ覚えていないと唱えられない。MP は減らず、壁は変わらない。
	Progress->SetFlags({});
	OnlyCasterMp(CasterMax);
	Message.Reset();
	TestFalse(TEXT("まだ覚えていなければ、スルーを唱えられない"), UseScrollFromMenu());
	TestFalse(TEXT("理由が出る"), Message.IsEmpty());
	Wall->RefreshPassing();
	TestTrue(TEXT("MP は減らず、壁も通れないまま"), FMath::IsNearlyEqual(CasterMp(), CasterMax) && !Wall->IsPassing() && !GameMode->IsThroughActive());
	Flow->CloseMenu();

	// 覚えても、MP が足りなければ唱えられない。
	TArray<FName> LearnedFlags;
	EvsTravel::LearnThrough(LearnedFlags);
	Progress->SetFlags(LearnedFlags);
	OnlyCasterMp(29.f);
	Message.Reset();
	TestFalse(TEXT("MP が足りなければ唱えられない"), UseScrollFromMenu());
	TestFalse(TEXT("理由が出る"), Message.IsEmpty());
	TestTrue(TEXT("MP は減らない"), CasterMp() == 29.f);
	Flow->CloseMenu();

	// 唱えられる：MP が 30 減り、15 秒のあいだ貫通できる。壁の当たりが無くなる。まきものは減らない。
	OnlyCasterMp(CasterMax);
	Message.Reset();
	TestTrue(FString::Printf(TEXT("覚えていて MP があれば、持ち物の画面から唱えられる（%s）"), *Message), UseScrollFromMenu());
	TestTrue(TEXT("MP が 30 減る"), FMath::IsNearlyEqual(CasterMp(), CasterMax - 30.f));
	TestTrue(TEXT("メニューは閉じて、遊びへ戻る"), Flow->GetState().Screen == EEvsScreen::Playing);
	TestEqual(TEXT("まきものは使っても減らない"), Inventory->GetCount(TEXT("scroll_through")), 1);
	TestTrue(TEXT("終わりの時刻は、いまから 15 秒後"), FMath::IsNearlyEqual(GameMode->GetThroughUntilSec() - World->GetTimeSeconds(), EvsTravel::ThroughSec, 0.01));
	TestTrue(TEXT("貫通中になる"), GameMode->IsThroughActive());
	Wall->RefreshPassing();
	TestTrue(TEXT("壁が通れる状態になり、当たりと見た目が無くなる"), Wall->IsPassing() && WallBody->GetCollisionEnabled() == ECollisionEnabled::NoCollision && !Wall->GetRootComponent()->IsVisible());

	// 15 秒たったら、元の壁に戻る（終わりの時刻を今に合わせて試す。扉が開いたままにはならない）。
	GameMode->SetThroughUntilSec(World->GetTimeSeconds());
	TestFalse(TEXT("終わりの時刻になると、貫通中でなくなる"), GameMode->IsThroughActive());
	Wall->RefreshPassing();
	TestTrue(TEXT("壁は元の当たりと見た目に戻る"), !Wall->IsPassing() && WallBody->GetCollisionEnabled() == ECollisionEnabled::QueryAndPhysics && Wall->GetRootComponent()->IsVisible());

	// 貫通が切れたあとは、もう一度唱えられ、また 15 秒の貫通になる。
	Flow->CloseMenu();
	OnlyCasterMp(CasterMax);
	Message.Reset();
	TestTrue(TEXT("貫通が切れたあと、もう一度唱えられる"), UseScrollFromMenu());
	const double FirstUntil = GameMode->GetThroughUntilSec();
	TestTrue(TEXT("もう一度唱えるとまた貫通中になる"), GameMode->IsThroughActive() && FirstUntil > World->GetTimeSeconds());

	// 効き目が切れたとき壁の中にいたら、いちばん近い側へ出る（DEC-378）。壁の外にいれば動かない。
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		const FVector High(300000.0, 300000.0, 20000.0);	// ほかの物が無い所
		AEvsPlayerCharacter* Hero = World->SpawnActor<AEvsPlayerCharacter>(AEvsPlayerCharacter::StaticClass(), High, FRotator::ZeroRotator, Params);
		AEvsPlayerController* Controller = Cast<AEvsPlayerController>(World->GetFirstPlayerController());
		Controller = Controller ? Controller : World->SpawnActor<AEvsPlayerController>(AEvsPlayerController::StaticClass(), High, FRotator::ZeroRotator, Params);
		if (TestTrue(TEXT("主人公と操作役を作れる（試験の前提）"), Hero && Controller))
		{
			Controller->Possess(Hero);
			Wall->SetActorLocation(High);
			Wall->SetHalfExtentCm(FVector(400.0, 50.0, 300.0));
			auto EndInside = [&](const FVector& Offset)
			{
				GameMode->SetThroughUntilSec(World->GetTimeSeconds() + 5.0);
				Wall->RefreshPassing();
				Hero->SetActorLocation(High + Offset, false, nullptr, ETeleportType::TeleportPhysics);
				GameMode->SetThroughUntilSec(World->GetTimeSeconds());
				Wall->RefreshPassing();
				return FVector(Hero->GetActorLocation() - High);
			};
			const FVector Out = EndInside(FVector(10.0, 20.0, 0.0));
			TestTrue(*FString::Printf(TEXT("壁の中で切れると、近い側（+Y）の壁の外へ出る（%s）"), *Out.ToString()), Out.Y > 50.0 + 30.0 && Out.Y < 200.0 && FMath::IsNearlyEqual(Out.X, 10.0, 1.0));
			const FVector Far = EndInside(FVector(0.0, 400.0, 0.0));
			TestTrue(TEXT("壁の外にいれば動かない"), Far.Equals(FVector(0.0, 400.0, 0.0), 1.0));
		}
	}

	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

#endif
