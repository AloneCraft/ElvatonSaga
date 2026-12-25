// 入力（仕様書 15.01〜15.04）の受入の試験。利用者の決定（2026-12-06）：スティックの遊びは 2 割で固定。反対向きのキーは打ち消し合い、
// 斜めでもまっすぐと同じ速さ。遊んでいる間にコントローラーが外れたら、押していた入力を離した扱いにして、ゲームを止めて知らせる。
// 確かめるのは外から見える結果だけ：歩く向きと長さ・スティックの値の通り方・画面の状態とお知らせ。
// 本物のキーの同時押し（W と S）と、外れたときにメニューが開いて Esc で戻ることは、遊びの試験（Tools/playtest.bat）で確かめる。
// 確かめない案：長押しの判定（長押しを使う操作が無い）、ダブルクリック・ドラッグ（使う操作が無い）、機器の自動の切り替え（キーボードとコントローラーはいつでも両方使える。DEC-222）。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "InputMappingContext.h"
#include "InputAction.h"
#include "InputModifiers.h"
#include "InputCoreTypes.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsGameFramework.h"
#include "EvsScreenFlowSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsInputAcceptance
{
	const EAutomationTestFlags InputFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	bool Near(const FVector2D& A, const FVector2D& B) { return A.Equals(B, 1e-4); }
}

// 15.01.03・15.04.01：歩く向き（カメラの向きの地面の向き）と、斜め・反対向きの決まり。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsInputAcceptanceMoveTest, "Evs.Game.Input.Acceptance.Move", EvsInputAcceptance::InputFlags)
bool FEvsInputAcceptanceMoveTest::RunTest(const FString& Parameters)
{
	using namespace EvsInputAcceptance;
	// カメラが東（0 度）を向くとき：前は東、右は南（+Y）。
	TestTrue(TEXT("前（W）はカメラの向き"), Near(EvsInput::MoveDirection(FVector2D(0.0, 1.0), 0.f), FVector2D(1.0, 0.0)));
	TestTrue(TEXT("右（D）はカメラの右"), Near(EvsInput::MoveDirection(FVector2D(1.0, 0.0), 0.f), FVector2D(0.0, 1.0)));
	// カメラを北（90 度）へ向けると、同じ W でも北へ歩く（座標の基準はカメラ）。
	TestTrue(TEXT("カメラを 90 度回すと、W は 90 度の向き"), Near(EvsInput::MoveDirection(FVector2D(0.0, 1.0), 90.f), FVector2D(0.0, 1.0)));
	TestTrue(TEXT("カメラを 90 度回すと、D は 180 度の向き"), Near(EvsInput::MoveDirection(FVector2D(1.0, 0.0), 90.f), FVector2D(-1.0, 0.0)));
	// 斜め（W と D）：向きは 45 度、長さは 1（まっすぐと同じ速さ）。
	const FVector2D Diagonal = EvsInput::MoveDirection(FVector2D(1.0, 1.0), 0.f);
	TestTrue(FString::Printf(TEXT("斜めの長さは 1（%.3f）"), Diagonal.Size()), FMath::IsNearlyEqual(Diagonal.Size(), 1.0, 1e-4));
	TestTrue(TEXT("斜めの向きは前と右の真ん中"), Near(Diagonal, FVector2D(1.0, 1.0).GetSafeNormal()));
	// 反対向き（W と S は前後の値が足されて 0）：動かない。
	TestTrue(TEXT("前後が打ち消し合えば動かない"), EvsInput::MoveDirection(FVector2D(0.0, 0.0), 37.f).IsNearlyZero());
	TestTrue(TEXT("W と S と D なら、右だけへ歩く"), Near(EvsInput::MoveDirection(FVector2D(1.0, 0.0), 0.f), FVector2D(0.0, 1.0)));
	// スティックを半分倒せば、半分の速さ（1 より短い入力は縮めない）。
	TestTrue(TEXT("スティック半分は半分の長さ"), FMath::IsNearlyEqual(EvsInput::MoveDirection(FVector2D(0.0, 0.5), 0.f).Size(), 0.5, 1e-4));
	return true;
}

// 15.03.02：スティックの遊び。歩く（左スティック）とカメラ（右スティック）の割り当てに 2 割の丸い遊びがあり、離したときの小さな値は 0 になる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsInputAcceptanceDeadZoneTest, "Evs.Game.Input.Acceptance.DeadZone", EvsInputAcceptance::InputFlags)
bool FEvsInputAcceptanceDeadZoneTest::RunTest(const FString& Parameters)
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
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AEvsPlayerController* Controller = World->SpawnActor<AEvsPlayerController>(AEvsPlayerController::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, Params);
	const UInputMappingContext* Context = Controller ? Controller->GetInputMappingContext() : nullptr;
	if (!TestNotNull(TEXT("操作役の割り当てがある"), Context))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	// 歩く動作は、W・A・S・D の値を足し合わせる（反対向きは 0、W と D は斜め）。エンジンの既定（いちばん大きい値だけ）ではない。
	const FEnhancedActionKeyMapping* WalkKey = Context->GetMappings().FindByPredicate([](const FEnhancedActionKeyMapping& M) { return M.Key == EKeys::W; });
	TestTrue(TEXT("W の割り当てがあり、歩く動作は値を足し合わせる"), WalkKey && WalkKey->Action && WalkKey->Action->AccumulationBehavior == EInputActionAccumulationBehavior::Cumulative);
	for (const FKey& Stick : { EKeys::Gamepad_Left2D, EKeys::Gamepad_Right2D })
	{
		const FEnhancedActionKeyMapping* Mapping = Context->GetMappings().FindByPredicate([&Stick](const FEnhancedActionKeyMapping& M) { return M.Key == Stick; });
		if (!TestNotNull(*FString::Printf(TEXT("%s の割り当てがある"), *Stick.ToString()), Mapping))
		{
			continue;
		}
		const TObjectPtr<UInputModifier>* Found = Mapping->Modifiers.FindByPredicate([](const TObjectPtr<UInputModifier>& M) { return Cast<UInputModifierDeadZone>(M) != nullptr; });
		UInputModifierDeadZone* DeadZone = Found ? Cast<UInputModifierDeadZone>(*Found) : nullptr;
		if (!TestNotNull(*FString::Printf(TEXT("%s に遊びがある"), *Stick.ToString()), DeadZone))
		{
			continue;
		}
		TestEqual(*FString::Printf(TEXT("%s の遊びは 2 割"), *Stick.ToString()), DeadZone->LowerThreshold, EvsInput::StickDeadZone);
		TestTrue(*FString::Printf(TEXT("%s の遊びは丸い（斜めでも同じ）"), *Stick.ToString()), DeadZone->Type == EDeadZoneType::Radial);
		// 離したときの漂い（1.5 割）は 0、はっきり倒せば動く。
		const FInputActionValue Drift = DeadZone->ModifyRaw(nullptr, FInputActionValue(FVector2D(0.1, 0.1)), 1.f / 60.f);
		const FInputActionValue Push = DeadZone->ModifyRaw(nullptr, FInputActionValue(FVector2D(0.0, 0.8)), 1.f / 60.f);
		TestTrue(*FString::Printf(TEXT("%s を離したときの小さな値（0.14）は 0"), *Stick.ToString()), Drift.Get<FVector2D>().IsNearlyZero());
		TestTrue(*FString::Printf(TEXT("%s を 8 割倒せば動く"), *Stick.ToString()), Push.Get<FVector2D>().Y > 0.5);
	}
	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

// 15.03.03：コントローラーが外れたとき。遊んでいる間はメニューを開いてゲームを止め、知らせる。題名や戦闘のコマンドの窓では画面を変えない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsInputAcceptancePadLostTest, "Evs.Game.Input.Acceptance.PadLost", EvsInputAcceptance::InputFlags)
bool FEvsInputAcceptancePadLostTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("遊んでいる画面では止める"), EvsInput::ShouldPauseOnPadLost(true, false));
	TestFalse(TEXT("戦闘のコマンドの窓が開いていれば、画面は変えない（窓がゲームを止めている）"), EvsInput::ShouldPauseOnPadLost(true, true));
	TestFalse(TEXT("題名やメニューでは、画面は変えない"), EvsInput::ShouldPauseOnPadLost(false, false));

	FTestWorldWrapper Wrapper;
	if (!TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)) ||
		!TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithEveryone(Wrapper)))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	UWorld* World = Wrapper.GetTestWorld();
	UEvsScreenFlowSubsystem* Flow = World->GetSubsystem<UEvsScreenFlowSubsystem>();
	UEvsNoticeSubsystem* Notice = World->GetGameInstance()->GetSubsystem<UEvsNoticeSubsystem>();
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AEvsPlayerController* Controller = World->SpawnActor<AEvsPlayerController>(AEvsPlayerController::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, Params);
	if (!TestNotNull(TEXT("画面の流れ"), Flow) || !TestNotNull(TEXT("お知らせ"), Notice) || !TestNotNull(TEXT("操作役"), Controller))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	auto Latest = [Notice]()
	{
		TArray<FString> Recent;
		Notice->GetRecent(1, Recent);
		return Recent.Num() > 0 ? Recent[0] : FString();
	};
	TestTrue(TEXT("試験のゲームは遊ぶ画面から始まる"), Flow->GetState().Screen == EEvsScreen::Playing);
	Controller->HandleGamepadLost();
	TestTrue(TEXT("遊んでいる間に外れると、メニューが開く"), Flow->GetState().Screen == EEvsScreen::Menu);
	TestTrue(TEXT("メニューの間はゲームを止める要求がある"), Flow->IsHoldingGame());
	TestEqual(TEXT("外れたことを知らせる"), Latest(), EvsInput::PadLostNotice());
	// もう一度外れても（メニューの間）、画面は変えず、知らせだけ出す。
	Controller->HandleGamepadLost();
	TestTrue(TEXT("メニューの間に外れても、メニューのまま"), Flow->GetState().Screen == EEvsScreen::Menu);
	TestTrue(TEXT("メニューを閉じれば遊ぶ画面へ戻る"), Flow->CloseMenu() && Flow->GetState().Screen == EEvsScreen::Playing && !Flow->IsHoldingGame());

	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

#endif
