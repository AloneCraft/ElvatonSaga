// ラゴンの影を封印の間に出す試験（手引き 01 の手順 4）と、ひかりのしるしで祈る試験（手順 5）。DEC-365。
// 確かめるのは外から見える結果：神殿の中で第 8 章を終えると影が 2 体出ること、手順の途中・神殿の外では出ないこと、
// 外へ出ると消えて入り直すと出直すこと、封じたあとは出ないこと。影の位置と見た目は手での確認。
// 試験の中で小さな円（封印の間の代わり）を作る。ラゴン神殿そのものは W1 の世界で確かめる。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsGameFramework.h"
#include "EvsUnitSubsystem.h"
#include "EvsBattleSubsystem.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Character.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags SealShadowFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsSealShadowSpawnTest, "Evs.Game.Seal.ShadowSpawn", SealShadowFlags)
bool FEvsSealShadowSpawnTest::RunTest(const FString& Parameters)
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
	UEvsProgressSubsystem* Progress = GameInstance ? GameInstance->GetSubsystem<UEvsProgressSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("進行役"), GameMode) || !TestNotNull(TEXT("人物の表"), Units) || !TestNotNull(TEXT("進行"), Progress))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}

	// 試験の封印の間：中心 (0, 3000) m、半径 30 m の円。町は無い。
	const FVector2D CenterM(0.0, 3000.0);
	TArray<EvsTravel::FDungeonSite> Dungeons;
	Dungeons.Add({ TEXT("d_seal"), CenterM, 30.0 });
	GameMode->SetTravelDungeons(Dungeons);
	GameMode->SetSealRoom(TEXT("d_seal"), CenterM);

	auto PutLeader = [Units](const FVector2D& PosM) { Units->SetLeaderLocation(FVector(PosM.X * 100.0, PosM.Y * 100.0, Units->GetLeaderLocation().Z)); };
	auto ShadowCount = [GameMode]() { return GameMode->GetSealShadowCount(); };

	Progress->SetFlags({});
	Progress->ChapterId = FName(TEXT("ch08"));

	// 第 8 章の手順 2（ChapterStep 1）：神殿の中でも、まだ影は出ない。
	Progress->ChapterStep = 1;
	PutLeader(CenterM);
	GameMode->UpdateSealRoom();
	TestEqual(TEXT("第 8 章の手順 2 では、神殿の中でも影は出ない"), ShadowCount(), 0);

	// 第 8 章の手順 3 の途中（ChapterStep 2）：まだ出ない。
	Progress->ChapterStep = 2;
	GameMode->UpdateSealRoom();
	TestEqual(TEXT("第 8 章の手順 3 の途中では影は出ない"), ShadowCount(), 0);

	// 第 8 章を終えた（ChapterStep 3）：神殿の中で、影が 2 体出る。何度呼んでも増えない。
	Progress->ChapterStep = 3;
	GameMode->UpdateSealRoom();
	TestEqual(TEXT("第 8 章を終えて神殿の中にいると、影が 2 体出る"), ShadowCount(), 2);
	GameMode->UpdateSealRoom();
	TestEqual(TEXT("出ている影は増えない"), ShadowCount(), 2);

	// 神殿の外へ出ると、影は消える（死なせないで消すだけ）。
	PutLeader(FVector2D(0.0, 1000.0));
	GameMode->UpdateSealRoom();
	TestEqual(TEXT("神殿の外へ出ると、影は消える"), ShadowCount(), 0);

	// もう一度入ると、影は出直す。
	PutLeader(CenterM);
	GameMode->UpdateSealRoom();
	TestEqual(TEXT("入り直すと、影が 2 体出直す"), ShadowCount(), 2);

	// 封じると（story.ragon_sealed）、神殿の中でも影は消えて、出ない。
	Progress->SetFlag(TEXT("story.ragon_sealed"));
	GameMode->UpdateSealRoom();
	TestEqual(TEXT("封じたあとは、神殿の中でも影は出ない"), ShadowCount(), 0);

	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

// ひかりのしるしで祈る（手引き 01 の手順 5）：使える条件・始まったあとの号令・30 秒で終わること・攻撃を受けたときの遅れ・掛け合い。
// 主人公の「動けない」は、操作役つきの主人公を置けるときだけ確かめる（足場の試験と同じ作り）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsSealPrayerTest, "Evs.Game.Seal.Prayer", SealShadowFlags)
bool FEvsSealPrayerTest::RunTest(const FString& Parameters)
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
	UEvsProgressSubsystem* Progress = GameInstance ? GameInstance->GetSubsystem<UEvsProgressSubsystem>() : nullptr;
	UEvsPartySubsystem* Party = GameInstance ? GameInstance->GetSubsystem<UEvsPartySubsystem>() : nullptr;
	UEvsInventorySubsystem* Inventory = GameInstance ? GameInstance->GetSubsystem<UEvsInventorySubsystem>() : nullptr;
	UEvsNoticeSubsystem* Notice = GameInstance ? GameInstance->GetSubsystem<UEvsNoticeSubsystem>() : nullptr;
	const UEvsMasterDataSubsystem* Master = GameInstance ? GameInstance->GetSubsystem<UEvsMasterDataSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("進行役"), GameMode) || !TestNotNull(TEXT("人物の表"), Units) || !TestNotNull(TEXT("進行"), Progress) ||
		!TestNotNull(TEXT("仲間"), Party) || !TestNotNull(TEXT("持ち物"), Inventory) || !TestNotNull(TEXT("お知らせ"), Notice) || !TestNotNull(TEXT("マスターデータ"), Master))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}

	const FVector2D CenterM(0.0, 3000.0);
	TArray<EvsTravel::FDungeonSite> Dungeons;
	Dungeons.Add({ TEXT("d_seal"), CenterM, 30.0 });
	GameMode->SetTravelDungeons(Dungeons);
	GameMode->SetSealRoom(TEXT("d_seal"), CenterM);
	auto PutLeader = [Units](const FVector2D& PosM) { Units->SetLeaderLocation(FVector(PosM.X * 100.0, PosM.Y * 100.0, Units->GetLeaderLocation().Z)); };

	// ルーナ（10）とゼナ（11）を同行中で名簿に置く（名簿に無ければ足す）。
	auto SetMemberState = [Party](int32 PersonId, EEvsMemberState State)
	{
		FEvsPartyRoster Roster = Party->GetRoster();
		FEvsPartyMember* Member = EvsParty::Find(Roster, PersonId);
		if (!Member)
		{
			FEvsPartyMember Added;
			Added.PersonId = PersonId;
			Added.Name = PersonId == 10 ? TEXT("ルーナ") : TEXT("ゼナ");
			Roster.Members.Add(Added);
			Member = EvsParty::Find(Roster, PersonId);
		}
		Member->State = State;
		Party->SetRoster(Roster);
	};
	SetMemberState(10, EEvsMemberState::Active);
	SetMemberState(11, EEvsMemberState::Active);
	auto SetItems = [Inventory](bool bAnkoku)
	{
		FEvsInventoryState Next;
		Next.Items.Add(TEXT("key_hikari_no_shirushi"), 1);
		if (bAnkoku)
		{
			Next.Items.Add(TEXT("key_ankoku_no_sho"), 1);
		}
		Inventory->SetState(Next);
	};
	FString Message;
	auto UseShirushi = [&]()
	{
		const TArray<const FEvsItemDef*> Owned = EvsInventoryView::Owned(Inventory->GetState(), Master->Get().Items);
		int32 Index = INDEX_NONE;
		for (int32 I = 0; I < Owned.Num(); ++I)
		{
			if (Owned[I]->Id == FName(TEXT("key_hikari_no_shirushi")))
			{
				Index = I;
			}
		}
		Party->SetItemCursor(Index, Owned.Num());
		Message.Reset();
		return Index != INDEX_NONE && GameMode->UseSelectedItem(Message);
	};

	// 操作役つきの主人公を封印の中心に置く（足場の試験と同じ作り。主人公の人物がここでできる）。
	const FVector Here(CenterM.X * 100.0, CenterM.Y * 100.0, 5000.0);
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AEvsPlayerCharacter* Hero = World->SpawnActor<AEvsPlayerCharacter>(AEvsPlayerCharacter::StaticClass(), Here, FRotator::ZeroRotator, SpawnParams);
	AEvsPlayerController* Controller = World->SpawnActor<AEvsPlayerController>(AEvsPlayerController::StaticClass(), Here, FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("主人公"), Hero) || !TestNotNull(TEXT("操作役"), Controller))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	Controller->Possess(Hero);
	Hero->GetCharacterMovement()->SetMovementMode(MOVE_Flying);
	Hero->GetCharacterMovement()->GravityScale = 0.f;
	Progress->SetFlags({});
	Progress->ChapterId = FName(TEXT("ch08"));
	Progress->ChapterStep = 3;
	SetItems(true);
	PutLeader(CenterM);
	GameMode->UpdateSealRoom();
	if (!TestEqual(TEXT("祈りの前に、影が 2 体出ている"), GameMode->GetSealShadowCount(), 2) ||
		!TestTrue(TEXT("主人公の人物がいる"), Units->GetLeaderUnitId() != 0))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	float HeroHp = 0.f;
	float HeroMaxHp = 0.f;
	Units->GetUnitHealth(Units->GetLeaderUnitId(), HeroHp, HeroMaxHp);
	TestTrue(TEXT("主人公の体力が見える"), HeroMaxHp > 0.f);

	auto ExpectRefused = [&](const TCHAR* Why, const TCHAR* Text)
	{
		TestFalse(FString::Printf(TEXT("%s：祈りは始まらない"), Why), UseShirushi());
		TestEqual(FString::Printf(TEXT("%s：文が出る"), Why), Message, FString(Text));
		TestFalse(FString::Printf(TEXT("%s：祈っていない"), Why), GameMode->IsSealPraying());
		TestEqual(FString::Printf(TEXT("%s：ひかりのしるしは減らない"), Why), Inventory->GetCount(TEXT("key_hikari_no_shirushi")), 1);
	};

	// 条件を 1 つずつ欠かす。
	PutLeader(CenterM + FVector2D(20.0, 0.0));	// 封印の中心から 20m（神殿の中だが、祈れる 15m の外）
	ExpectRefused(TEXT("中心から 15m より遠い"), TEXT("ここで　つかっても　なにも　おこらない"));
	PutLeader(CenterM);
	GameMode->SetSealRoom(TEXT("d_seal"), CenterM);
	Progress->SetFlag(TEXT("story.ragon_sealed"));
	GameMode->UpdateSealRoom();
	ExpectRefused(TEXT("影が出ていない"), TEXT("ここで　つかっても　なにも　おこらない"));
	Progress->SetFlags({});
	GameMode->UpdateSealRoom();
	TestEqual(TEXT("影が出直す"), GameMode->GetSealShadowCount(), 2);
	SetMemberState(10, EEvsMemberState::Away);
	ExpectRefused(TEXT("ルーナがいない"), TEXT("ルーナが　いなければ　いのりは　とどかない"));
	SetMemberState(10, EEvsMemberState::Active);
	SetMemberState(11, EEvsMemberState::Down);
	ExpectRefused(TEXT("ゼナがいない"), TEXT("ゼナが　いなければ　いのりは　とどかない"));
	SetMemberState(11, EEvsMemberState::Active);
	SetItems(false);
	ExpectRefused(TEXT("あんこくのしょが無い"), TEXT("あんこくのしょが　なければ　ふういんは　ひらかない"));
	SetItems(true);

	// そろえば始まる。ひかりのしるしは減らない。もう一度使うと「いま　いのっている」。
	TestTrue(TEXT("そろえば祈りが始まる"), UseShirushi());
	TestEqual(TEXT("始まりの文"), Message, FString(TEXT("ひかりのしるしを　かかげた。ふういんの　いのりを　はじめる")));
	TestTrue(TEXT("祈っている"), GameMode->IsSealPraying());
	TestEqual(TEXT("ひかりのしるしは減らない"), Inventory->GetCount(TEXT("key_hikari_no_shirushi")), 1);
	TestFalse(TEXT("始めたばかりで、進みは止まっていない"), GameMode->IsSealPaused());
	TestFalse(TEXT("もう一度は使えない"), UseShirushi());
	TestEqual(TEXT("祈っている間の文"), Message, FString(TEXT("いま　いのっている")));

	// 祈りの間も、号令「守れ」を全員へ出せる。
	FString OrderMessage;
	TestTrue(TEXT("祈りの間も、号令を全員へ出せる"), GameMode->IssueOrderAll(EEvsPartyOrder::Guard, OrderMessage));
	bool bAllGuard = true;
	int32 Companions = 0;
	for (const FEvsPartyMember& Member : Party->GetRoster().Members)
	{
		if (!Member.Protagonist)
		{
			++Companions;
			bAllGuard = bAllGuard && EvsParty::EffectiveOrder(Member, Units->GetPartyOrder()) == EEvsPartyOrder::Guard;
		}
	}
	TestTrue(TEXT("仲間の号令が守れになる"), Companions > 0 && bAllGuard);

	// 攻撃を受けなければ、30 秒で終わる（0.1 秒ずつ。29 秒ではまだ、31 秒で終わっている）。
	auto Step = [&](int32 Count) { for (int32 I = 0; I < Count; ++I) { GameMode->UpdateSealPrayer(0.1f); } };
	Step(290);
	TestTrue(TEXT("29 秒たってもまだ祈っている"), GameMode->IsSealPraying());
	TestTrue(TEXT("進みは 0.9 より大きく 1 より小さい"), GameMode->GetSealProgress01() > 0.9f && GameMode->GetSealProgress01() < 1.f);
	TestEqual(TEXT("影はまだいる"), GameMode->GetSealShadowCount(), 2);
	Step(20);
	TestFalse(TEXT("31 秒で祈りは終わる"), GameMode->IsSealPraying());
	TestEqual(TEXT("影は消えている"), GameMode->GetSealShadowCount(), 0);
	TestTrue(TEXT("印 story.ragon_sealed が立つ"), Progress->HasFlag(TEXT("story.ragon_sealed")));

	// 10 秒の時点で主人公が攻撃を受けると、2 秒遅れて 32 秒で終わる。
	Progress->SetFlags({});
	Progress->ChapterId = FName(TEXT("ch08"));
	Progress->ChapterStep = 3;
	GameMode->UpdateSealRoom();
	TestEqual(TEXT("印を消すと影が出直す"), GameMode->GetSealShadowCount(), 2);
	TestTrue(TEXT("もう一度祈りが始まる"), UseShirushi());
	Step(100);
	Units->SetUnitHealth(Units->GetLeaderUnitId(), HeroMaxHp * 0.5f);
	Step(1);
	TestTrue(TEXT("攻撃を受けた直後は、進みが止まる"), GameMode->IsSealPaused());
	Step(214);	// 合わせて 31.5 秒
	TestTrue(TEXT("攻撃を受けると、31.5 秒ではまだ終わらない"), GameMode->IsSealPraying());
	Step(15);	// 合わせて 33.0 秒
	TestFalse(TEXT("32 秒を過ぎると終わる"), GameMode->IsSealPraying());
	TestTrue(TEXT("終われば印が立つ"), Progress->HasFlag(TEXT("story.ragon_sealed")));
	Units->SetUnitHealth(Units->GetLeaderUnitId(), HeroMaxHp);

	// 主人公が倒れたら、祈りをやめる（状態を消すだけ）。
	Progress->SetFlags({});
	Progress->ChapterId = FName(TEXT("ch08"));
	Progress->ChapterStep = 3;
	GameMode->UpdateSealRoom();
	TestTrue(TEXT("祈りをやり直せる"), UseShirushi());
	Step(10);
	Units->SetUnitHealth(Units->GetLeaderUnitId(), 0.f);
	Step(1);
	TestFalse(TEXT("主人公の体力が 0 になると祈りをやめる"), GameMode->IsSealPraying());
	TestFalse(TEXT("やめただけで、封じてはいない"), Progress->HasFlag(TEXT("story.ragon_sealed")));
	Units->SetUnitHealth(Units->GetLeaderUnitId(), HeroMaxHp);

	// 神殿を出て影が消えたら、祈りをやめる。
	TestTrue(TEXT("神殿の外へ出る前は、また祈れる"), UseShirushi());
	PutLeader(FVector2D(0.0, 1000.0));
	GameMode->UpdateSealRoom();
	Step(1);
	TestFalse(TEXT("影が消えると祈りをやめる"), GameMode->IsSealPraying());
	PutLeader(CenterM);
	GameMode->UpdateSealRoom();

	// 掛け合い：重い 1 撃の数が増えると 1 行目、2.5 秒後に 2 行目。もう一度増えても出ない。
	TestTrue(TEXT("掛け合いの確かめのため、祈り直す"), UseShirushi());
	auto Count = [Notice](const TCHAR* Needle)
	{
		TArray<FString> Lines;
		Notice->GetRecent(50, Lines);
		int32 N = 0;
		for (const FString& Line : Lines)
		{
			N += Line.Contains(Needle) ? 1 : 0;
		}
		return N;
	};
	const int32 FirstBefore = Count(TEXT("ゾーンは……これより強いのか"));
	const int32 SecondBefore = Count(TEXT("私は父上よりも強い"));
	Step(5);
	TestEqual(TEXT("撃たれる前は、1 行目が出ない"), Count(TEXT("ゾーンは……これより強いのか")), FirstBefore);
	++Units->ChargeFireCount;
	Step(1);
	TestEqual(TEXT("重い 1 撃のあと、1 行目が出る"), Count(TEXT("ゾーンは……これより強いのか")), FirstBefore + 1);
	TestEqual(TEXT("2 行目はまだ"), Count(TEXT("私は父上よりも強い")), SecondBefore);
	Step(23);	// 2.4 秒
	TestEqual(TEXT("2.4 秒たってもまだ 2 行目は出ない"), Count(TEXT("私は父上よりも強い")), SecondBefore);
	Step(2);
	TestEqual(TEXT("2.5 秒たつと 2 行目が出る"), Count(TEXT("私は父上よりも強い")), SecondBefore + 1);
	++Units->ChargeFireCount;
	Step(40);
	TestEqual(TEXT("もう一度撃たれても、1 行目は増えない"), Count(TEXT("ゾーンは……これより強いのか")), FirstBefore + 1);
	TestEqual(TEXT("2 行目も増えない"), Count(TEXT("私は父上よりも強い")), SecondBefore + 1);

	// 主人公は祈りの間、動けない：1 フレーム進めて、歩く最大の速さを見る（祈りはまだ続いている）。
	Wrapper.TickTestWorld(1.f / 60.f);
	TestTrue(TEXT("祈りが続いている"), GameMode->IsSealPraying());
	TestEqual(TEXT("祈りの間は、歩く最大の速さが 0"), Hero->GetCharacterMovement()->MaxWalkSpeed, 0.f);

	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

// 封じたあと（手引き 01 の手順 6）：影が消え印が立つこと、経験値・お金・倒した数が動かないこと、場面の 3 行、印のあとは影が出ないこと。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsSealDoneTest, "Evs.Game.Seal.Done", SealShadowFlags)
bool FEvsSealDoneTest::RunTest(const FString& Parameters)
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
	UEvsBattleSubsystem* Battle = World->GetSubsystem<UEvsBattleSubsystem>();
	UEvsProgressSubsystem* Progress = GameInstance ? GameInstance->GetSubsystem<UEvsProgressSubsystem>() : nullptr;
	UEvsPartySubsystem* Party = GameInstance ? GameInstance->GetSubsystem<UEvsPartySubsystem>() : nullptr;
	UEvsInventorySubsystem* Inventory = GameInstance ? GameInstance->GetSubsystem<UEvsInventorySubsystem>() : nullptr;
	const UEvsMasterDataSubsystem* Master = GameInstance ? GameInstance->GetSubsystem<UEvsMasterDataSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("進行役"), GameMode) || !TestNotNull(TEXT("人物の表"), Units) || !TestNotNull(TEXT("戦闘"), Battle) || !TestNotNull(TEXT("進行"), Progress) ||
		!TestNotNull(TEXT("仲間"), Party) || !TestNotNull(TEXT("持ち物"), Inventory) || !TestNotNull(TEXT("マスターデータ"), Master))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}

	// 手順 5 の試験と同じ土台：試験の封印の間、ルーナとゼナ、ひかりのしるしとあんこくのしょ、封印の中心にいる主人公。
	const FVector2D CenterM(0.0, 3000.0);
	TArray<EvsTravel::FDungeonSite> Dungeons;
	Dungeons.Add({ TEXT("d_seal"), CenterM, 30.0 });
	GameMode->SetTravelDungeons(Dungeons);
	GameMode->SetSealRoom(TEXT("d_seal"), CenterM);
	{
		FEvsPartyRoster Roster = Party->GetRoster();
		for (const int32 PersonId : { 10, 11 })
		{
			FEvsPartyMember* Member = EvsParty::Find(Roster, PersonId);
			if (!Member)
			{
				FEvsPartyMember Added;
				Added.PersonId = PersonId;
				Added.Name = PersonId == 10 ? TEXT("ルーナ") : TEXT("ゼナ");
				Roster.Members.Add(Added);
				Member = EvsParty::Find(Roster, PersonId);
			}
			Member->State = EEvsMemberState::Active;
		}
		Party->SetRoster(Roster);
	}
	{
		FEvsInventoryState Next;
		Next.Items.Add(TEXT("key_hikari_no_shirushi"), 1);
		Next.Items.Add(TEXT("key_ankoku_no_sho"), 1);
		Inventory->SetState(Next);
	}
	const FVector Here(CenterM.X * 100.0, CenterM.Y * 100.0, 5000.0);
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AEvsPlayerCharacter* Hero = World->SpawnActor<AEvsPlayerCharacter>(AEvsPlayerCharacter::StaticClass(), Here, FRotator::ZeroRotator, SpawnParams);
	AEvsPlayerController* Controller = World->SpawnActor<AEvsPlayerController>(AEvsPlayerController::StaticClass(), Here, FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("主人公"), Hero) || !TestNotNull(TEXT("操作役"), Controller))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	Controller->Possess(Hero);
	Hero->GetCharacterMovement()->SetMovementMode(MOVE_Flying);
	Hero->GetCharacterMovement()->GravityScale = 0.f;
	Progress->SetFlags({});
	Progress->ChapterId = FName(TEXT("ch08"));
	Progress->ChapterStep = 3;
	Units->SetLeaderLocation(FVector(CenterM.X * 100.0, CenterM.Y * 100.0, Units->GetLeaderLocation().Z));
	GameMode->UpdateSealRoom();
	if (!TestEqual(TEXT("祈りの前に、影が 2 体出ている"), GameMode->GetSealShadowCount(), 2))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}

	FString Message;
	{
		const TArray<const FEvsItemDef*> Owned = EvsInventoryView::Owned(Inventory->GetState(), Master->Get().Items);
		int32 Index = INDEX_NONE;
		for (int32 I = 0; I < Owned.Num(); ++I)
		{
			if (Owned[I]->Id == FName(TEXT("key_hikari_no_shirushi")))
			{
				Index = I;
			}
		}
		Party->SetItemCursor(Index, Owned.Num());
		TestTrue(TEXT("祈りが始まる"), Index != INDEX_NONE && GameMode->UseSelectedItem(Message));
	}

	// 祈りを終えるまで進める。経験値・お金・倒した数は動かない。
	const FEvsPartyMember* HeroMember = EvsParty::FindProtagonist(Party->GetRoster());
	const int32 LevelBefore = HeroMember ? HeroMember->Level : 0;
	const int32 ExpBefore = HeroMember ? HeroMember->Exp : 0;
	const int32 GoldBefore = Inventory->GetState().Gold;
	const int32 KillsBefore = Battle->GetTotalKills();
	const int32 HistoryBefore = GameMode->GetDialogueHistory().Num();
	for (int32 I = 0; I < 310; ++I)
	{
		GameMode->UpdateSealPrayer(0.1f);
		if (!GameMode->IsSealPraying())
		{
			break;
		}
	}
	TestFalse(TEXT("祈りは終わる"), GameMode->IsSealPraying());
	TestEqual(TEXT("影は消えている"), GameMode->GetSealShadowCount(), 0);
	TestTrue(TEXT("印 story.ragon_sealed が立つ"), Progress->HasFlag(TEXT("story.ragon_sealed")));
	HeroMember = EvsParty::FindProtagonist(Party->GetRoster());
	TestTrue(TEXT("経験値は増えない"), HeroMember && HeroMember->Level == LevelBefore && HeroMember->Exp == ExpBefore);
	TestEqual(TEXT("お金は増えない"), Inventory->GetState().Gold, GoldBefore);
	TestEqual(TEXT("倒した数は増えない"), Battle->GetTotalKills(), KillsBefore);

	// 戦闘でなければ、次の 1 回の更新で場面の 3 行が会話の窓に出る。3 行目の話し手はラゴン。
	TestFalse(TEXT("戦闘ではない"), Battle->IsInBattle());
	GameMode->UpdateSealPrayer(0.1f);
	FString Speaker;
	FString Visible;
	bool bPageDone = false;
	TestTrue(TEXT("会話の窓が開く"), GameMode->GetDialogueView(Speaker, Visible, bPageDone));
	const TArray<EvsTalkWindow::FLine>& History = GameMode->GetDialogueHistory();
	if (TestEqual(TEXT("場面の 3 行が出る"), History.Num() - HistoryBefore, 3))
	{
		TestEqual(TEXT("3 行目の話し手はラゴン"), History.Last().Speaker, FString(TEXT("ラゴン")));
		TestTrue(TEXT("1 行目は地の文（話し手が空）"), History[HistoryBefore].Speaker.IsEmpty());
	}

	// 印のあとは、何度呼んでも影は出ない。印は進行の印として保存され、読み直しても残る。
	for (int32 I = 0; I < 5; ++I)
	{
		GameMode->UpdateSealRoom();
	}
	TestEqual(TEXT("印のあとは、何度呼んでも影は出ない"), GameMode->GetSealShadowCount(), 0);
	FEvsSaveData Data;
	FEvsPartyMember& SavedHero = Data.Roster.Members.AddDefaulted_GetRef();	// 主人公のいない保存は読まない
	SavedHero.PersonId = 1;
	SavedHero.Protagonist = true;
	Progress->GetFlags(Data.Flags);
	FString Json;
	FEvsSaveData Back;
	FString Error;
	TestTrue(TEXT("保存の文にできて読み直せる"), EvsSave::ToJson(Data, Json) && EvsSave::FromJson(Json, Back, Error));
	TestTrue(TEXT("印が保存に残る"), Back.Flags.Contains(FName(TEXT("story.ragon_sealed"))));
	Progress->SetFlags(Back.Flags);
	GameMode->UpdateSealRoom();
	TestEqual(TEXT("読み直したあとも、影は出ない"), GameMode->GetSealShadowCount(), 0);

	// 影の「はなす」の台詞が battle_talk.json にある（DEC-360 (10)）。
	const FEvsBattleTalkFile& Talk = Master->Get().BattleTalk;
	TestEqual(TEXT("影（1）の台詞"), EvsBattleCommand::PickTalkLine(Talk, 0.f, TEXT("ラゴンの影（1）")), FString(TEXT("……かえれ")));
	TestEqual(TEXT("影（2）の台詞"), EvsBattleCommand::PickTalkLine(Talk, 0.f, TEXT("ラゴンの影（2）")), FString(TEXT("……ねむらせろ")));

	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

#endif
