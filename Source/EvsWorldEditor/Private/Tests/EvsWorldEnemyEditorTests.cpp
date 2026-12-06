// レベルエディターのサブシステムでの、敵の群れの編集の試験：足す・動かす・種類と数を変える・消す、取り消し・やり直し、検査での断りと注意。
// 試験世界 T1 を開いて編集するが、保存しない（正本の WorldData/T1 は書き換えない）。反映（レベルへの書き込み）もしない（GPU が要らない）。
// 注意：まとめ読み込みで名前がぶつからないよう、補助の名前には Eed の頭を付ける。
#include "Misc/AutomationTest.h"
#include "Editor.h"
#include "EvsWorldEditorSubsystem.h"
#include "EvsWorldEdit.h"
#include "EvsWorldEnemies.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EedFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	bool EedHasIssue(const FEvsCheckReport& Report, const TCHAR* CheckId, EEvsCheckSeverity Severity, const FString& TargetId)
	{
		return Report.Issues.ContainsByPredicate([CheckId, Severity, &TargetId](const FEvsCheckIssue& I) { return I.CheckId == CheckId && I.Severity == Severity && I.TargetId == TargetId; });
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEedEnemyEditTest, "Evs.Editor.WorldEnemies.EditUndoCheck", EedFlags)
bool FEvsEedEnemyEditTest::RunTest(const FString& Parameters)
{
	UEvsWorldEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UEvsWorldEditorSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("レベルエディターのサブシステムがある"), Subsystem))
	{
		return false;
	}
	FString Id, Error;
	TestFalse(TEXT("開く前は群れを足せない"), Subsystem->AddEnemyGroup(TEXT("mon_001"), 3, FVector2D(0.0, 0.0), 5.0, Id, Error));

	TArray<FString> Errors;
	const bool bOpened = Subsystem->OpenWorld(TEXT("T1"), Errors);
	for (const FString& OpenError : Errors)
	{
		AddError(OpenError);
	}
	if (!TestTrue(TEXT("試験世界 T1 を開ける"), bOpened))
	{
		return false;
	}
	TestEqual(TEXT("T1 には敵の群れが無い"), Subsystem->GetDoc().Enemies.Groups.Num(), 0);
	TestEqual(TEXT("開いたときの検査に敵の群れの誤りは出ない"), Subsystem->RunCheck().CountErrors(), 0);

	// 図鑑の敵を、本物の unit_types.json から 1 つ選ぶ。
	TArray<FEvsEnemyTypeInfo> Known;
	if (!TestTrue(TEXT("図鑑の敵の一覧を読める"), EvsWorldEnemies::ReadEnemyTypes(EvsWorldEnemies::DefaultUnitTypesPath(), Known, Error)) || !TestTrue(TEXT("図鑑の敵がある"), Known.Num() >= 2))
	{
		Subsystem->CloseWorld();
		return false;
	}
	const FString TypeA = Known[0].Id;
	const FString TypeB = Known[1].Id;
	// 町の円（値で控える。編集で文書が入れ替わるので、文書の中を指さない）と、どの町の円からも 100m 以上離れた世界の内側の点。
	const FVector2D TownCenter = Subsystem->GetDoc().Towns[0].Center;
	FVector2D OutsideTown = FVector2D::ZeroVector;
	bool bFoundOpen = false;
	for (double X = -1800.0; X <= 1800.0 && !bFoundOpen; X += 200.0)
	{
		for (double Y = -1800.0; Y <= 1800.0 && !bFoundOpen; Y += 200.0)
		{
			bool bFree = true;
			for (const FEvsTownDef& Other : Subsystem->GetDoc().Towns)
			{
				bFree &= FVector2D::Distance(FVector2D(X, Y), Other.Center) > Other.RadiusM + 100.0;
			}
			if (bFree)
			{
				OutsideTown = FVector2D(X, Y);
				bFoundOpen = true;
			}
		}
	}
	if (!TestTrue(TEXT("町の外の空いた点を見つけられる"), bFoundOpen))
	{
		Subsystem->CloseWorld();
		return false;
	}

	// 足す：未保存になり、検査に誤りが出ない。
	TestTrue(FString::Printf(TEXT("町の外へ足せる（理由：%s）"), *Error), Subsystem->AddEnemyGroup(TypeA, 6, OutsideTown, 8.0, Id, Error) || (AddInfo(Error), false));
	TestEqual(TEXT("群れが 1 つ"), Subsystem->GetDoc().Enemies.Groups.Num(), 1);
	TestTrue(TEXT("足すと未保存の変更になる"), Subsystem->IsDirty());
	TestEqual(TEXT("足した後の検査に誤りが無い"), Subsystem->RunCheck().CountErrors(), 0);
	TestFalse(TEXT("町の外なら注意も出ない"), EedHasIssue(Subsystem->GetLastCheck(), TEXT("CHK-E4"), EEvsCheckSeverity::Warning, Id));

	// 取り消し・やり直し。
	{
		FString UndoError;
		TestTrue(TEXT("足したのを取り消せる"), Subsystem->Undo(UndoError));
		TestEqual(TEXT("取り消すと群れが無い"), Subsystem->GetDoc().Enemies.Groups.Num(), 0);
		TestFalse(TEXT("取り消して開いたときの状態に戻ると、未保存でなくなる"), Subsystem->IsDirty());
		TestTrue(TEXT("やり直せる"), Subsystem->Redo(UndoError));
		TestEqual(TEXT("やり直すと群れが戻る"), Subsystem->GetDoc().Enemies.Groups.Num(), 1);
		TestEqual(TEXT("戻った群れの ID が同じ"), Subsystem->GetDoc().Enemies.Groups[0].Id, Id);
	}

	// 動かす・種類と数を変える：それぞれ 1 回の取り消しで戻る。
	const int32 UndoBase = Subsystem->GetUndoCount();
	TestTrue(TEXT("動かせる"), Subsystem->MoveEnemyGroup(Id, OutsideTown + FVector2D(5.0, 0.0), Error) || (AddInfo(Error), false));
	TestTrue(TEXT("動いた"), Subsystem->GetDoc().Enemies.Groups[0].Center.Equals(OutsideTown + FVector2D(5.0, 0.0), 0.01));
	EvsWorldEdit::FEnemyGroupSettings Settings;
	Settings.UnitType = TypeB;
	Settings.Count = 9;
	TestTrue(TEXT("種類と数を変えられる"), Subsystem->SetEnemyGroup(Id, Settings, Error) || (AddInfo(Error), false));
	TestTrue(TEXT("種類と数が変わった"), Subsystem->GetDoc().Enemies.Groups[0].UnitType == TypeB && Subsystem->GetDoc().Enemies.Groups[0].Count == 9);
	TestEqual(TEXT("編集 2 回で、取り消せる回数が 2 増える"), Subsystem->GetUndoCount(), UndoBase + 2);
	{
		FString UndoError;
		TestTrue(TEXT("取り消せる"), Subsystem->Undo(UndoError));
		TestTrue(TEXT("種類と数の変更だけが戻る"), Subsystem->GetDoc().Enemies.Groups[0].UnitType == TypeA && Subsystem->GetDoc().Enemies.Groups[0].Count == 6);
		TestTrue(TEXT("動かした位置は残る"), Subsystem->GetDoc().Enemies.Groups[0].Center.Equals(OutsideTown + FVector2D(5.0, 0.0), 0.01));
		TestTrue(TEXT("やり直せる"), Subsystem->Redo(UndoError));
	}

	// 検査で断る：図鑑に無い種類は誤りになり、文書を変えず、保留案として覚える。
	const int32 GroupsBefore = Subsystem->GetDoc().Enemies.Groups.Num();
	FString BadId;
	TestFalse(TEXT("図鑑に無い種類の群れは断る"), Subsystem->AddEnemyGroup(TEXT("no_such_monster"), 3, OutsideTown + FVector2D(50.0, 0.0), 5.0, BadId, Error));
	TestTrue(TEXT("断った理由に検査の誤りが出る"), Error.Contains(TEXT("CHK-E1")));
	TestEqual(TEXT("断ったら文書は変わらない"), Subsystem->GetDoc().Enemies.Groups.Num(), GroupsBefore);
	TestTrue(TEXT("断られた編集は保留案として覚える"), Subsystem->HasPending());
	EvsWorldEdit::FEnemyGroupSettings BadSettings;
	BadSettings.UnitType = FString(TEXT("no_such_monster"));
	TestFalse(TEXT("種類を図鑑に無いものへ変えるのも断る"), Subsystem->SetEnemyGroup(Id, BadSettings, Error));
	TestTrue(TEXT("断ったら種類は変わらない"), Subsystem->GetDoc().Enemies.Groups[0].UnitType == TypeB);
	// 数 0 は編集の段階で断る。
	EvsWorldEdit::FEnemyGroupSettings ZeroSettings;
	ZeroSettings.Count = 0;
	TestFalse(TEXT("数 0 は断る"), Subsystem->SetEnemyGroup(Id, ZeroSettings, Error));
	TestFalse(TEXT("世界の外は断る"), Subsystem->AddEnemyGroup(TypeA, 3, FVector2D(99999.0, 0.0), 5.0, BadId, Error));

	// 町の円の中は断らず、注意だけ出す。
	FString InsideId;
	TestTrue(TEXT("町の円の中にも足せる（断らない）"), Subsystem->AddEnemyGroup(TypeA, 2, TownCenter, 5.0, InsideId, Error) || (AddInfo(Error), false));
	const FEvsCheckReport& Report = Subsystem->RunCheck();
	TestTrue(TEXT("町の円の中は注意（CHK-E4）として出る"), EedHasIssue(Report, TEXT("CHK-E4"), EEvsCheckSeverity::Warning, InsideId));
	TestEqual(TEXT("町の円の中でも、誤りは増えない"), Report.CountErrors(), 0);

	// 消す。
	TestTrue(TEXT("消せる"), Subsystem->RemoveEnemyGroup(InsideId, Error));
	TestTrue(TEXT("消せる（2 つ目）"), Subsystem->RemoveEnemyGroup(Id, Error));
	TestEqual(TEXT("群れが無い"), Subsystem->GetDoc().Enemies.Groups.Num(), 0);
	TestFalse(TEXT("無い ID は消せない"), Subsystem->RemoveEnemyGroup(Id, Error));
	TestEqual(TEXT("消した後も検査に誤りは無い"), Subsystem->RunCheck().CountErrors(), 0);

	// 正本を書き換えないよう、保存せずに閉じる。
	Subsystem->CloseWorld();
	TestFalse(TEXT("閉じた後は開いていない"), Subsystem->IsOpen());
	return true;
}

#endif
