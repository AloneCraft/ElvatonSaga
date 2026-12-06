// レベルエディターの専用タブで、敵の群れを人と同じ順番で操作する試験：種類を選ぶ → 足す → 動かす → 種類と数を変える → 消す → 取り消す → 保存して読み直す。
// 本物のボタンの処理（SEvsWorldPanel::Click*）を呼び、押すたびに、状態の文・一覧の行・文書・レベルの世界情報を確かめる。
// 正本の WorldData/T1 を書き換えないよう、写しの世界 TENEMY を作って使い、最後に消す。
// Landscape へ書くので、名前を「EvsGpu.」で始め、Tools/test_gpu.bat で実行する。
// 注意：まとめ読み込みで名前がぶつからないよう、補助の名前には Epe の頭を付ける。
#include "Misc/AutomationTest.h"
#include "Editor.h"
#include "EngineUtils.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "RHIGlobals.h"
#include "EvsWorldActors.h"
#include "EvsWorldEditorSubsystem.h"
#include "EvsWorldEnemies.h"
#include "EvsWorldPanel.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EpeFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	bool EpeCopyWorldT1(const FString& WorldId)
	{
		const FString From = UEvsWorldEditorSubsystem::GetWorldDirectory(TEXT("T1"));
		const FString To = UEvsWorldEditorSubsystem::GetWorldDirectory(WorldId);
		IFileManager::Get().DeleteDirectory(*To, false, true);
		FEvsWorldDoc Doc;
		TArray<FString> Errors;
		if (!EvsWorldDocIO::Load(From, Doc, Errors))
		{
			return false;
		}
		Doc.World.WorldId = WorldId;
		return EvsWorldDocIO::Save(To, Doc, Errors);
	}

	// レベルの世界情報（反映のたびに、文書の敵の群れが書かれる）。
	const AEvsWorldInfo* EpeFindInfo(UWorld* World)
	{
		for (TActorIterator<AEvsWorldInfo> It(World); It; ++It)
		{
			return *It;
		}
		return nullptr;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEpeEnemyGroupsTest, "EvsGpu.Editor.Panel.EnemyGroups", EpeFlags)
bool FEvsEpeEnemyGroupsTest::RunTest(const FString& Parameters)
{
	if (GUsingNullRHI)
	{
		AddError(TEXT("この試験は GPU が要る。-nullrhi ではなく -RenderOffscreen で実行する（Tools/test_gpu.bat）"));
		return false;
	}
	const FString WorldId = TEXT("TENEMY");
	UEvsWorldEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UEvsWorldEditorSubsystem>() : nullptr;
	UWorld* World = UEditorLoadingAndSavingUtils::NewBlankMap(false);
	if (!TestNotNull(TEXT("サブシステムとマップ"), Subsystem) || !World || !TestTrue(TEXT("試験世界を写せる"), EpeCopyWorldT1(WorldId)))
	{
		return false;
	}
	TSharedRef<SEvsWorldPanel> Panel = SNew(SEvsWorldPanel);

	Panel->SetWorldIdText(WorldId);
	Panel->ClickOpen();
	TestTrue(TEXT("開いて反映できる"), Panel->GetStatusText().Contains(TEXT("反映しました")));
	TestEqual(TEXT("図鑑の敵が、種類の選択肢に出る"), Panel->GetEnemyTypeOptionCount() > 0, true);

	// 町の外の空いた点を探す。
	FVector2D Open = FVector2D::ZeroVector;
	bool bFound = false;
	for (double X = -1800.0; X <= 1800.0 && !bFound; X += 200.0)
	{
		for (double Y = -1800.0; Y <= 1800.0 && !bFound; Y += 200.0)
		{
			bool bFree = true;
			for (const FEvsTownDef& Town : Subsystem->GetDoc().Towns)
			{
				bFree &= FVector2D::Distance(FVector2D(X, Y), Town.Center) > Town.RadiusM + 100.0;
			}
			if (bFree)
			{
				Open = FVector2D(X, Y);
				bFound = true;
			}
		}
	}
	if (!TestTrue(TEXT("町の外の空いた点を見つけられる"), bFound))
	{
		Subsystem->CloseWorld();
		return false;
	}

	// 種類を選ばずに足すと、足さずに理由を出す。
	Panel->SetEnemyInputs(FString(), 5, 10.0);
	Panel->ClickAddEnemyAt(Open);
	TestEqual(TEXT("種類を選ばないと足さない"), Subsystem->GetDoc().Enemies.Groups.Num(), 0);
	TestTrue(TEXT("理由が出る（種類を選ぶ）"), Panel->GetStatusText().Contains(TEXT("種類")));

	// 図鑑の敵を選んで足す。
	TArray<FEvsEnemyTypeInfo> Known;
	FString Error;
	if (!TestTrue(TEXT("図鑑の敵の一覧を読める"), EvsWorldEnemies::ReadEnemyTypes(EvsWorldEnemies::DefaultUnitTypesPath(), Known, Error)) || Known.Num() < 2)
	{
		Subsystem->CloseWorld();
		return false;
	}
	Panel->SetEnemyInputs(Known[0].Id, 5, 10.0);
	Panel->ClickAddEnemyAt(Open);
	TestTrue(TEXT("足して反映した旨が出る"), Panel->GetStatusText().Contains(TEXT("足しました")));
	if (!TestEqual(TEXT("群れが 1 つ"), Subsystem->GetDoc().Enemies.Groups.Num(), 1))
	{
		Subsystem->CloseWorld();
		return false;
	}
	const FString GroupId = Subsystem->GetDoc().Enemies.Groups[0].Id;
	TestTrue(TEXT("種類・数・位置が欄のとおり"), Subsystem->GetDoc().Enemies.Groups[0].UnitType == Known[0].Id && Subsystem->GetDoc().Enemies.Groups[0].Count == 5 && Subsystem->GetDoc().Enemies.Groups[0].Center.Equals(Open, 0.01));
	TestEqual(TEXT("足した群れが一覧で選ばれる"), Panel->GetSelectedId(), GroupId);
	{
		const AEvsWorldInfo* Info = EpeFindInfo(World);
		if (TestNotNull(TEXT("反映したレベルに世界情報がある"), Info))
		{
			TestEqual(TEXT("反映でレベルの世界情報に群れが書かれる"), Info->EnemyGroups.Num(), 1);
		}
	}

	// 動かす（矢印のボタン。群れは 5m ずつ）。
	Panel->ClickMove(1.0, 0.0);
	TestTrue(TEXT("動かせる（X へ 1 歩）"), Subsystem->GetDoc().Enemies.Groups[0].Center.Equals(Open + FVector2D(1.0, 0.0), 0.01));

	// 種類と数と散らばりを変える。
	Panel->SetEnemyInputs(Known[1].Id, 9, 4.0);
	Panel->ClickSetSelectedEnemy();
	TestTrue(TEXT("変えた旨が出る"), Panel->GetStatusText().Contains(TEXT("変えました")));
	TestTrue(TEXT("種類・数・散らばりが変わった"), Subsystem->GetDoc().Enemies.Groups[0].UnitType == Known[1].Id && Subsystem->GetDoc().Enemies.Groups[0].Count == 9 && FMath::IsNearlyEqual(Subsystem->GetDoc().Enemies.Groups[0].SpreadM, 4.0));

	// 保存して読み直す：enemies.json ができ、同じ群れが読める。
	Panel->ClickSave();
	const FString JsonPath = UEvsWorldEditorSubsystem::GetWorldDirectory(WorldId) / TEXT("enemies.json");
	TestTrue(TEXT("保存すると enemies.json ができる"), FPaths::FileExists(JsonPath));
	TestFalse(TEXT("保存したので未保存の印が消える"), Subsystem->IsDirty());
	{
		FEvsWorldDoc Reloaded;
		TArray<FString> Errors;
		const bool bLoaded = EvsWorldDocIO::Load(UEvsWorldEditorSubsystem::GetWorldDirectory(WorldId), Reloaded, Errors);
		if (TestTrue(TEXT("保存した世界を読み直せる"), bLoaded) && TestEqual(TEXT("読み直しても群れが 1 つ"), Reloaded.Enemies.Groups.Num(), 1))
		{
			TestTrue(TEXT("読み直した群れが同じ"), Reloaded.Enemies.Groups[0].Id == GroupId && Reloaded.Enemies.Groups[0].UnitType == Known[1].Id && Reloaded.Enemies.Groups[0].Count == 9);
		}
	}

	// 消す。レベルの世界情報からも消える。取り消すと戻る。
	Panel->ClickRemoveSelectedEnemy();
	TestEqual(TEXT("消せる"), Subsystem->GetDoc().Enemies.Groups.Num(), 0);
	if (const AEvsWorldInfo* Info = EpeFindInfo(World))
	{
		TestEqual(TEXT("消した後の反映で、世界情報の群れも無くなる"), Info->EnemyGroups.Num(), 0);
	}
	Panel->ClickUndo();
	TestEqual(TEXT("取り消すと群れが戻る"), Subsystem->GetDoc().Enemies.Groups.Num(), 1);
	if (const AEvsWorldInfo* Info = EpeFindInfo(World))
	{
		TestEqual(TEXT("取り消しの反映で、世界情報にも群れが戻る"), Info->EnemyGroups.Num(), 1);
	}

	// 一覧の行から選んで「選んだ物を消す」でも消せる。
	Panel->SelectRow(GroupId);
	Panel->ClickRemove();
	TestEqual(TEXT("「選んだ物を消す」でも群れを消せる"), Subsystem->GetDoc().Enemies.Groups.Num(), 0);

	// 後片付け：写しの世界を消し、生成物を消して閉じる。正本の T1 は触っていない。
	Subsystem->ClearGenerated();
	Subsystem->CloseWorld();
	IFileManager::Get().DeleteDirectory(*UEvsWorldEditorSubsystem::GetWorldDirectory(WorldId), false, true);
	UEditorLoadingAndSavingUtils::NewBlankMap(false);
	return true;
}

#endif
