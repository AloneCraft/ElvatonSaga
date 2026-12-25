// 物を調べる（仕様書 11.05）の受入の試験。利用者の決定（2026-12-06）：調べる半径の中で、主人公の向いている方を優先し、同じくらいなら近い方を選ぶ。
// 選ばれる物は、画面で名前を明るくして「E」と揺れる「▼」を付ける（見た目は手での確認）。
// 確かめるのは外から見える結果だけ：選ばれる相手・調べた結果（持ち物と宝箱の印）。
// 壁越しの物を選ばないこと（DEC-346(12)・374(2)）は Occlusion で確かめる。
// 確かめない案：施錠扉・仕掛けへの同時要求（扉の鍵と仕掛けがまだ無い。宝箱の鍵は無い：DEC-246）。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsGameFramework.h"
#include "EvsWorldActors.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsInteractAcceptance
{
	const EAutomationTestFlags Flags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	EvsInteract::FCandidate At(double X, double Y, const TCHAR* Name)
	{
		EvsInteract::FCandidate Candidate;
		Candidate.Location = FVector2D(X, Y);
		Candidate.Name = Name;
		return Candidate;
	}
}

// 11.05.01：選び方の決まり（ワールドに触れない関数）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsInteractAcceptancePickTest, "Evs.Game.Interact.Acceptance.Pick", EvsInteractAcceptance::Flags)
bool FEvsInteractAcceptancePickTest::RunTest(const FString& Parameters)
{
	using namespace EvsInteractAcceptance;
	const FVector2D Origin(0.0, 0.0);
	const FVector2D East(1.0, 0.0);
	const float Radius = 300.f;
	TestEqual(TEXT("候補が無ければ選ばない"), EvsInteract::PickTarget(Origin, East, {}, Radius), static_cast<int32>(INDEX_NONE));
	TestEqual(TEXT("半径の外だけなら選ばない"), EvsInteract::PickTarget(Origin, East, { At(301.0, 0.0, TEXT("a")) }, Radius), static_cast<int32>(INDEX_NONE));
	TestEqual(TEXT("半径ちょうどは選べる"), EvsInteract::PickTarget(Origin, East, { At(300.0, 0.0, TEXT("a")) }, Radius), 0);
	TestEqual(TEXT("1 つだけなら、後ろにあっても選ぶ"), EvsInteract::PickTarget(Origin, East, { At(-100.0, 0.0, TEXT("a")) }, Radius), 0);
	// 向いている方を優先：正面 2m と、後ろ 1m なら正面。
	TestEqual(TEXT("正面の物は、後ろの近い物より先"), EvsInteract::PickTarget(Origin, East, { At(-100.0, 0.0, TEXT("back")), At(200.0, 0.0, TEXT("front")) }, Radius), 1);
	// 向きを変えれば選び直せる。
	TestEqual(TEXT("後ろを向けば、後ろの物を選ぶ"), EvsInteract::PickTarget(Origin, -East, { At(-100.0, 0.0, TEXT("back")), At(200.0, 0.0, TEXT("front")) }, Radius), 0);
	// 同じくらいの向きなら近い方：正面から 5 度と 10 度なら、近い方（10 度・1m）を 5 度・2.5m より先に選ぶ。
	const FVector2D Near5 = FVector2D(FMath::Cos(FMath::DegreesToRadians(5.0)), FMath::Sin(FMath::DegreesToRadians(5.0))) * 250.0;
	const FVector2D Near10 = FVector2D(FMath::Cos(FMath::DegreesToRadians(10.0)), -FMath::Sin(FMath::DegreesToRadians(10.0))) * 100.0;
	TestEqual(TEXT("同じくらいの向きなら、近い方"), EvsInteract::PickTarget(Origin, East, { At(Near5.X, Near5.Y, TEXT("far")), At(Near10.X, Near10.Y, TEXT("near")) }, Radius), 1);
	// 隣り合う 2 つ（11.05.01.01）：左右 30 度ずつ・同じ距離なら名前の順で決まり、何度呼んでも同じ。
	const FVector2D Left = FVector2D(FMath::Cos(FMath::DegreesToRadians(30.0)), FMath::Sin(FMath::DegreesToRadians(30.0))) * 150.0;
	const TArray<EvsInteract::FCandidate> Twins = { At(Left.X, Left.Y, TEXT("b")), At(Left.X, -Left.Y, TEXT("a")) };
	for (int32 Again = 0; Again < 3; ++Again)
	{
		TestEqual(*FString::Printf(TEXT("同じ点の 2 つは名前の順（%d 回目）"), Again + 1), EvsInteract::PickTarget(Origin, East, Twins, Radius), 1);
	}
	// 少し向きを変えると、向いた方へ切り替わる。
	TestEqual(TEXT("左へ少し向くと左の物"), EvsInteract::PickTarget(Origin, FVector2D(1.0, 0.1), Twins, Radius), 0);
	// 向きが分からないとき（0 の向き）は距離だけで選ぶ。
	TestEqual(TEXT("向きが無ければ近い方"), EvsInteract::PickTarget(Origin, FVector2D::ZeroVector, { At(-250.0, 0.0, TEXT("a")), At(0.0, 120.0, TEXT("b")) }, Radius), 1);
	return true;
}

// 11.05.01〜03 をゲームの中で：主人公の向きで調べる宝箱が変わり、範囲の外や消えた物は選ばれず、調べた結果（持ち物と印）が箱と合う。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsInteractAcceptanceWorldTest, "Evs.Game.Interact.Acceptance.World", EvsInteractAcceptance::Flags)
bool FEvsInteractAcceptanceWorldTest::RunTest(const FString& Parameters)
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
	UEvsInventorySubsystem* Inventory = GameInstance->GetSubsystem<UEvsInventorySubsystem>();
	UEvsProgressSubsystem* Progress = GameInstance->GetSubsystem<UEvsProgressSubsystem>();
	// 場面のデータの宝箱・人・店から遠い所（2km 先）で確かめる。
	const FVector Here(200000.0, 200000.0, 0.0);
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AEvsPlayerCharacter* Hero = World->SpawnActor<AEvsPlayerCharacter>(AEvsPlayerCharacter::StaticClass(), Here, FRotator::ZeroRotator, Params);
	AEvsChest* East = World->SpawnActor<AEvsChest>(Here + FVector(200.0, 0.0, 0.0), FRotator::ZeroRotator, Params);
	AEvsChest* West = World->SpawnActor<AEvsChest>(Here + FVector(-120.0, 0.0, 0.0), FRotator::ZeroRotator, Params);
	if (!TestNotNull(TEXT("持ち物"), Inventory) || !TestNotNull(TEXT("進行"), Progress) || !TestNotNull(TEXT("主人公"), Hero)
		|| !TestNotNull(TEXT("東の宝箱"), East) || !TestNotNull(TEXT("西の宝箱"), West))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	FEvsChestDef EastDef;
	EastDef.Id = TEXT("interact_accept_east");
	EastDef.Item = TEXT("potion");
	EastDef.Count = 1;
	FEvsChestDef WestDef = EastDef;
	WestDef.Id = TEXT("interact_accept_west");
	WestDef.Item = TEXT("old_sword");
	East->Setup(EastDef);
	West->Setup(WestDef);
	Inventory->SetState(FEvsInventoryState());

	// 東を向けば、遠くても正面の東の宝箱を選び、調べると東の中身（がんやく）だけが入る。
	Hero->SetActorRotation(FRotator(0.0, 0.0, 0.0));
	TestTrue(TEXT("東を向くと、正面の東の宝箱（2m）を、後ろの近い西の宝箱（1.2m）より先に選ぶ"), Hero->FindInteractTarget() == East);
	FString Message;
	TestTrue(FString::Printf(TEXT("E で調べると東の宝箱が開く（%s）"), *Message), Hero->Interact(Message));
	TestTrue(TEXT("入ったのは東の中身だけ"), Inventory->GetCount(TEXT("potion")) == 1 && Inventory->GetCount(TEXT("old_sword")) == 0);
	TestTrue(TEXT("開いた印は東の宝箱にだけ立つ"), Progress->HasFlag(East->GetFlagName()) && !Progress->HasFlag(West->GetFlagName()));
	// 同じ相手をもう一度：空の箱は何も出さず、持ち物も増えない（同じ結果で報酬が増えない）。
	TestFalse(TEXT("空の東の宝箱をもう一度調べても何も出ない"), Hero->Interact(Message));
	TestEqual(TEXT("がんやくは増えない"), Inventory->GetCount(TEXT("potion")), 1);

	// 西を向けば西の宝箱を選ぶ。
	Hero->SetActorRotation(FRotator(0.0, 180.0, 0.0));
	TestTrue(TEXT("西を向くと、西の宝箱を選ぶ"), Hero->FindInteractTarget() == West);
	// 消えた物は選ばない：西の宝箱を消すと、後ろの東の宝箱（半径の中）を選ぶ。
	West->Destroy();
	TestTrue(TEXT("西の宝箱が消えると、残った東の宝箱を選ぶ（消えた物への操作が残らない）"), Hero->FindInteractTarget() == East);
	TestFalse(TEXT("消えた西の宝箱の中身は入らない"), Hero->Interact(Message) && Inventory->GetCount(TEXT("old_sword")) > 0);
	TestEqual(TEXT("剣は入っていない"), Inventory->GetCount(TEXT("old_sword")), 0);
	// 範囲の外：3m より離れると選ばない。
	Hero->SetActorLocation(Here + FVector(-150.0, 0.0, 0.0), false, nullptr, ETeleportType::TeleportPhysics);
	TestTrue(TEXT("東の宝箱から 3.5m 離れると選ばない"), Hero->FindInteractTarget() == nullptr);
	TestFalse(TEXT("範囲の外では何も調べられない"), Hero->Interact(Message));
	TestEqual(TEXT("範囲の外では「近くに調べられるものはない」"), Message, FString(TEXT("近くに調べられるものはない")));

	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

// 11.05.01：壁・建物に遮られた物は選ばず、扉の開口越しなら選べる。マウスで話しに行く道が使う判定も同じ。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsInteractAcceptanceOcclusionTest, "Evs.Game.Interact.Acceptance.Occlusion", EvsInteractAcceptance::Flags)
bool FEvsInteractAcceptanceOcclusionTest::RunTest(const FString& Parameters)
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
	const FVector Here(200000.0, 200000.0, 0.0);
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AEvsPlayerCharacter* Hero = World->SpawnActor<AEvsPlayerCharacter>(AEvsPlayerCharacter::StaticClass(), Here, FRotator::ZeroRotator, Params);
	auto SpawnChest = [&](const FVector& Offset, const TCHAR* Id)
	{
		AEvsChest* Chest = World->SpawnActor<AEvsChest>(Here + Offset, FRotator::ZeroRotator, Params);
		FEvsChestDef Def;
		Def.Id = Id;
		Def.Item = TEXT("potion");
		Def.Count = 1;
		Chest->Setup(Def);
		return Chest;
	};
	AEvsChest* Front = SpawnChest(FVector(200.0, 0.0, 0.0), TEXT("occlusion_front"));
	TestTrue(TEXT("壁が無ければ、正面の宝箱を選ぶ"), Hero->FindInteractTarget() == Front && !Hero->IsInteractSightBlockedTo(Front));
	AEvsGeneratedActor* Wall = World->SpawnActor<AEvsGeneratedActor>(Here + FVector(100.0, 0.0, -100.0), FRotator::ZeroRotator, Params);
	Wall->BuildSolidBox(FVector(0.3, 1.5, 3.0), FLinearColor::Gray);
	TestTrue(TEXT("壁の向こうの宝箱は選ばない"), Hero->FindInteractTarget() == nullptr);
	TestTrue(TEXT("マウスで話しに行く道の判定も遮られている"), Hero->IsInteractSightBlockedTo(Front));
	FString Message;
	TestFalse(TEXT("壁越しには調べられない"), Hero->Interact(Message));
	TestEqual(TEXT("壁越しでは「近くに調べられるものはない」"), Message, FString(TEXT("近くに調べられるものはない")));
	AEvsChest* Side = SpawnChest(FVector(150.0, 250.0, 0.0), TEXT("occlusion_side"));
	TestTrue(TEXT("近い物が壁の向こうなら、遮られない遠い物を選ぶ"), Hero->FindInteractTarget() == Side);
	Side->Destroy();
	Wall->Destroy();
	TestTrue(TEXT("壁が消えれば、また選べる"), Hero->FindInteractTarget() == Front);
	// 調べられる物どうしは遮らない。
	AEvsChest* Between = SpawnChest(FVector(100.0, 0.0, 0.0), TEXT("occlusion_between"));
	TestFalse(TEXT("間に別の宝箱があっても遮られない"), Hero->IsInteractSightBlockedTo(Front));
	Between->Destroy();
	Front->Destroy();
	// 建物：扉の開口越しは通り、横の壁越しは通らない。
	AEvsGeneratedActor* House = World->SpawnActor<AEvsGeneratedActor>(Here, FRotator::ZeroRotator, Params);
	House->BuildBuilding(FVector(6.0, 6.0, 3.5), FEvsBuildingShape(), FLinearColor::Gray);
	AEvsChest* Inside = SpawnChest(FVector(250.0, 0.0, 45.0), TEXT("occlusion_inside"));
	AEvsChest* ByWall = SpawnChest(FVector(0.0, 200.0, 45.0), TEXT("occlusion_by_wall"));
	Hero->SetActorLocationAndRotation(Here + FVector(450.0, 0.0, 105.0), FRotator(0.0, 180.0, 0.0), false, nullptr, ETeleportType::TeleportPhysics);
	TestTrue(TEXT("扉の開口越しなら、建物の中の宝箱を選べる"), Hero->FindInteractTarget() == Inside);
	Hero->SetActorLocationAndRotation(Here + FVector(0.0, 400.0, 105.0), FRotator(0.0, -90.0, 0.0), false, nullptr, ETeleportType::TeleportPhysics);
	TestTrue(TEXT("横の壁越しには選べない"), Hero->FindInteractTarget() == nullptr && Hero->IsInteractSightBlockedTo(ByWall));

	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

#endif
