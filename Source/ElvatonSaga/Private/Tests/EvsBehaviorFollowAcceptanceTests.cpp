// 行動AI の「何も選ばれなかった仲間は付いていく」（DEC-208）を、ゲームの流れで確かめる受入の試験。
// 手での確認の一覧の 172 番目（メニューの「行動」で仲間 1 人のプログラムを「敵が 5m 以内なら攻撃」だけにして、敵のいない所を歩く）を、
// 利用者の決定（2026-12-06「自動の試験で代える」）で、この試験に代えた。
// 流れ：名簿の仲間を選ぶ → その人だけのプログラムを作る（メニューの「行動」と同じ関数）→ 中身を 1 つの「もし」だけにして動いている人物へ反映する
// → 通り道の敵を消す → 主人公を歩かせる → その仲間が止まらずに付いてくる。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "GameFramework/Actor.h"
#include "EvsBehavior.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsGameFramework.h"
#include "EvsUnitSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsBehaviorFollowAcceptance
{
	const EAutomationTestFlags Flags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
	constexpr float BfFrameSec = 1.f / 60.f;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsBehaviorFollowAcceptanceTest, "Evs.Game.BehaviorFollow.Acceptance", EvsBehaviorFollowAcceptance::Flags)
bool FEvsBehaviorFollowAcceptanceTest::RunTest(const FString& Parameters)
{
	using namespace EvsBehaviorFollowAcceptance;
	FTestWorldWrapper Wrapper;
	if (!TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)) ||
		!TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithPair(Wrapper)))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	UWorld* World = Wrapper.GetTestWorld();
	UGameInstance* GameInstance = World->GetGameInstance();
	AEvsGameMode* GameMode = World->GetAuthGameMode<AEvsGameMode>();
	UEvsUnitSubsystem* Units = World->GetSubsystem<UEvsUnitSubsystem>();
	UEvsBehaviorEditSubsystem* Edit = GameInstance->GetSubsystem<UEvsBehaviorEditSubsystem>();
	UEvsPartySubsystem* Party = GameInstance->GetSubsystem<UEvsPartySubsystem>();
	if (!TestNotNull(TEXT("進行役"), GameMode) || !TestNotNull(TEXT("人物の仕組み"), Units) || !TestNotNull(TEXT("行動の編集の仕組み"), Edit) || !TestNotNull(TEXT("名簿"), Party))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	const int32 JinoId = 3;	// ジノー：前衛の仲間（comp_jino）
	GameMode->AddPeopleToRoster({ JinoId });	// 始めの名簿にはいない（DEC-355(1)）
	const int32 JinoUnit = GameMode->FindCompanionUnitId(JinoId);
	if (!TestTrue(TEXT("ジノーが名簿にいて、ワールドに出ている"), EvsParty::Find(Party->GetRoster(), JinoId) && JinoUnit != 0))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}

	// メニューの「仲間」でジノーを選び、「行動」で、ジノーだけのプログラムを作る。
	FString Message;
	FString Error;
	Party->SelectPerson(JinoId);
	Edit->FollowPerson(JinoId);
	TestTrue(FString::Printf(TEXT("ジノーだけのプログラムを作れる（%s）"), *Message), GameMode->MakePersonalBehaviorForSelected(Message));
	const FString Name = Edit->ProgramNameOfPerson(JinoId);
	TestEqual(TEXT("ジノーが使うプログラムは、ジノーだけのもの"), Name, FString(TEXT("person_3")));

	// 中身を「もし 敵が 5m 以内なら → 近い敵を攻撃」の 1 つだけにする（ほかの行は消す）。敵がいなければ、どの行動も選ばれない。
	FEvsBehaviorProgram Only;
	Only.Name = Name;
	{
		FEvsBehaviorBlock If;
		If.Id = 1;
		If.Kind = EEvsBlockKind::If;
		If.Condition = EEvsCondition::EnemyWithin;
		If.Param = 5.f;
		If.Then = { 2 };
		FEvsBehaviorBlock Attack;
		Attack.Id = 2;
		Attack.Kind = EEvsBlockKind::Action;
		Attack.Action = EEvsAction::AttackNearest;
		Only.Root = { 1 };
		Only.Blocks = { If, Attack };
	}
	TArray<FEvsBehaviorProgram> Programs = Edit->GetPrograms();
	FEvsBehaviorProgram* Target = Programs.FindByPredicate([&Name](const FEvsBehaviorProgram& P) { return P.Name == Name; });
	if (!TestNotNull(TEXT("編集の一覧にジノーだけのプログラムがある"), Target))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	*Target = Only;
	Edit->RestorePrograms(Programs);
	TestTrue(FString::Printf(TEXT("「敵が 5m 以内なら攻撃」だけのプログラムを、動いている人物へ反映できる（%s）"), *Error), GameMode->ApplyBehaviorProgram(Only, Error));

	// 敵のいない所：主人公の通り道（出発点から前へ 80m）の周り 100m の敵を消す。
	const FVector Start = Units->GetLeaderLocation();
	const FVector Dir(1.0, 0.0, 0.0);
	const double WalkCm = 450.0 * 15.0;	// 主人公の歩く速さ 4.5m/s で 15 秒
	int32 Removed = 0;
	for (int32 Guard = 0; Guard < 200; ++Guard)
	{
		int32 EnemyId = 0;
		FVector EnemyAt;
		bool bFound = false;
		for (double Along = 0.0; Along <= WalkCm && !bFound; Along += 2000.0)
		{
			bFound = Units->FindNearestUnit(Start + Dir * Along, 10000.f, EEvsTeam::Enemy, EnemyId, EnemyAt);
		}
		if (!bFound || !Units->DespawnUnit(EnemyId))
		{
			break;
		}
		++Removed;
	}
	AddInfo(FString::Printf(TEXT("通り道の周りから消した敵：%d 人"), Removed));

	// 主人公を歩かせる。主人公のアクターがいればそれを動かし（位置は毎コマ人物の側へ写される）、いなければ主人公の位置を毎コマ渡す。
	auto MoveLeader = [Units](const FVector& To)
	{
		if (AActor* Leader = Units->GetLeaderActor())
		{
			Leader->SetActorLocation(To + FVector(0.0, 0.0, Units->GetLeaderFeetOffsetCm()), false, nullptr, ETeleportType::TeleportPhysics);
		}
		else
		{
			Units->SetLeaderLocation(To);
		}
	};
	AddInfo(Units->GetLeaderActor() ? TEXT("主人公のアクターを動かす") : TEXT("主人公の位置を渡す（アクターのいない自動試験）"));
	Units->SetLeaderForward(FVector2D(Dir.X, Dir.Y));
	FVector JinoStart = FVector::ZeroVector;
	Units->GetUnitLocation(JinoUnit, JinoStart);
	double FarthestCm = 0.0;
	int32 NotFollowFrames = 0;
	int32 AttackFrames = 0;
	const int32 Frames = static_cast<int32>(15.f / BfFrameSec);
	for (int32 Frame = 1; Frame <= Frames; ++Frame)
	{
		const FVector Leader = Start + Dir * (WalkCm * Frame / Frames);
		MoveLeader(Leader);
		Wrapper.TickTestWorld(BfFrameSec);
		FVector At;
		EEvsAction Action = EEvsAction::None;
		int32 BlockId = 0;
		if (Units->GetUnitLocation(JinoUnit, At) && Frame > 60)
		{
			FarthestCm = FMath::Max(FarthestCm, FVector::Dist2D(At, Leader));
		}
		if (Units->GetUnitAction(JinoUnit, Action, BlockId))
		{
			NotFollowFrames += (Action != EEvsAction::FollowLeader) ? 1 : 0;
			AttackFrames += (Action == EEvsAction::AttackNearest) ? 1 : 0;
		}
	}
	// 歩き終えてから 3 秒待ち、追いつくのを見る。
	const FVector End = Start + Dir * WalkCm;
	for (int32 Frame = 0; Frame < 180; ++Frame)
	{
		MoveLeader(End);
		Wrapper.TickTestWorld(BfFrameSec);
	}
	FVector JinoEnd = FVector::ZeroVector;
	Units->GetUnitLocation(JinoUnit, JinoEnd);
	EEvsAction LastAction = EEvsAction::None;
	int32 LastBlock = 0;
	Units->GetUnitAction(JinoUnit, LastAction, LastBlock);
	AddInfo(FString::Printf(TEXT("ジノー：歩いた距離 %.1fm・主人公からいちばん離れた距離 %.1fm・最後の距離 %.1fm・「付いていく」以外のコマ %d"),
		FVector::Dist2D(JinoStart, JinoEnd) * 0.01, FarthestCm * 0.01, FVector::Dist2D(JinoEnd, End) * 0.01, NotFollowFrames));
	TestEqual(TEXT("敵がいないので、攻撃は一度も選ばれない"), AttackFrames, 0);
	TestEqual(TEXT("歩いている間ずっと、行動は「付いていく」（何も選ばれなかったときの既定。DEC-208）"), NotFollowFrames, 0);
	TestEqual(TEXT("最後も、プログラムのブロックは選ばれていない（既定の行動）"), LastBlock, -1);
	TestTrue(TEXT("ジノーは主人公と一緒に進む（60m 以上動く）"), FVector::Dist2D(JinoStart, JinoEnd) >= 6000.0);
	TestTrue(TEXT("歩いている間、主人公から 10m より離れない（止まらない）"), FarthestCm <= 1000.0);
	TestTrue(TEXT("歩き終えると、主人公の 5m 以内まで追いつく"), FVector::Dist2D(JinoEnd, End) <= 500.0);

	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

#endif
