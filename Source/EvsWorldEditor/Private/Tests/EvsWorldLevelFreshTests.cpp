// 保存してあるレベルが、世界の意味データと同じ版か。
// データだけを直してレベルへ入れ忘れると、町の場所や建物がゲームと食い違う（宿や店が見つからない、など）。
#include "Misc/AutomationTest.h"
#include "Editor.h"
#include "Engine/World.h"
#include "FileHelpers.h"
#include "EvsWorldApplier.h"
#include "EvsWorldEditorSubsystem.h"
#include "EvsWorldGen.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldLevelFreshTest, "Evs.Editor.WorldLevel.UpToDate", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FEvsWorldLevelFreshTest::RunTest(const FString& Parameters)
{
	const FString WorldId = TEXT("W1");
	UEvsWorldEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UEvsWorldEditorSubsystem>() : nullptr;
	TArray<FString> Errors;
	if (!TestNotNull(TEXT("レベルエディター"), Subsystem) || !TestTrue(TEXT("世界の意味データを開ける"), Subsystem->OpenWorld(WorldId, Errors)))
	{
		return false;
	}
	UWorld* World = UEditorLoadingAndSavingUtils::LoadMap(UEvsWorldEditorSubsystem::GetWorldLevelPath(WorldId));
	if (TestNotNull(TEXT("レベルを開ける"), World))
	{
		FString Applied;
		FString Current;
		const UEvsWorldEditorSubsystem::ELevelState State = Subsystem->GetLevelState(Applied, Current);
		AddInfo(FString::Printf(TEXT("レベルの計画 %s・データの計画 %s"), *Applied, *Current));
		TestTrue(TEXT("レベルが、いまの意味データから作られている（違えば Evs.UpdateWorldLevel で差分を入れる）"), State == UEvsWorldEditorSubsystem::ELevelState::UpToDate);
	}
	Subsystem->CloseWorld();
	UEditorLoadingAndSavingUtils::NewBlankMap(false);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
