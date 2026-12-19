// 窓での確認の一覧（EvsReviewChecks）の試験。画面を使わないので Evs. で始める（Tools/test.bat で走る）。
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "EvsReviewChecks.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags ReviewTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
}

// 一覧は手での確認の「未」の 33 件。番号は重ならず、すべて H- で始まる。ラゴン城の位置（H-261）は矢印に使える。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsReviewChecksTableTest, "Evs.Game.Review.Checks.Table", ReviewTestFlags)
bool FEvsReviewChecksTableTest::RunTest(const FString& Parameters)
{
	const TArray<FEvsReviewItem>& Items = EvsReviewChecks::Items();
	TestEqual(TEXT("未確認の項目は 33 件"), Items.Num(), 33);
	TSet<FString> Seen;
	bool bAllH = true;
	for (const FEvsReviewItem& Item : Items)
	{
		const FString Id(Item.Id);
		Seen.Add(Id);
		bAllH &= Id.StartsWith(TEXT("H-"));
	}
	TestEqual(TEXT("番号は重ならない"), Seen.Num(), Items.Num());
	TestTrue(TEXT("番号はすべて H- で始まる"), bAllH);

	const FEvsReviewItem* Castle = nullptr;
	for (const FEvsReviewItem& Item : Items)
	{
		if (FString(Item.Id) == TEXT("H-261")) { Castle = &Item; }
	}
	TestNotNull(TEXT("H-261（ラゴン城）がある"), Castle);
	if (Castle)
	{
		TestTrue(TEXT("ラゴン城には矢印の場所がある"), Castle->bHasPosition);
		TestEqual(TEXT("ラゴン城の位置（cm・X）"), Castle->PositionCm.X, -204000.0);
		TestEqual(TEXT("ラゴン城の位置（cm・Y）"), Castle->PositionCm.Y, 231200.0);
	}

	// 札の神官（H-234）はラムルーンの神殿。町の中心（WorldData/W1/towns/TWN-000003.json）と合わせる。
	const FEvsReviewItem* Priest = nullptr;
	for (const FEvsReviewItem& Item : Items)
	{
		if (FString(Item.Id) == TEXT("H-234")) { Priest = &Item; }
	}
	TestNotNull(TEXT("H-234（札の神官）がある"), Priest);
	if (Priest)
	{
		TestTrue(TEXT("札の神官には矢印の場所がある"), Priest->bHasPosition);
		TestEqual(TEXT("ラムルーンの位置（cm・X）"), Priest->PositionCm.X, 318298.0);
		TestEqual(TEXT("ラムルーンの位置（cm・Y）"), Priest->PositionCm.Y, 210250.0);
	}
	return true;
}

// 答えは書いて読み直すと同じになる（○・×・わからない）。空の答えは書かれない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsReviewChecksAnswersTest, "Evs.Game.Review.Checks.Answers", ReviewTestFlags)
bool FEvsReviewChecksAnswersTest::RunTest(const FString& Parameters)
{
	const FString Path = FPaths::ProjectDir() / TEXT("Work/Scratch/review_answers_test.json");
	IFileManager::Get().Delete(*Path);

	TMap<FString, EEvsReviewAnswer> Written;
	Written.Add(TEXT("H-261"), EEvsReviewAnswer::Ok);
	Written.Add(TEXT("H-262"), EEvsReviewAnswer::Ng);
	Written.Add(TEXT("H-263"), EEvsReviewAnswer::Unsure);
	Written.Add(TEXT("H-264"), EEvsReviewAnswer::None);	// 書かれない
	TestTrue(TEXT("答えを書ける"), EvsReviewChecks::SaveAnswers(Path, Written));

	TMap<FString, EEvsReviewAnswer> Read;
	TestTrue(TEXT("答えを読める"), EvsReviewChecks::LoadAnswers(Path, Read));
	TestEqual(TEXT("読んだ件数（空の答えは含まない）"), Read.Num(), 3);
	TestTrue(TEXT("○ が戻る"), Read.FindRef(TEXT("H-261")) == EEvsReviewAnswer::Ok);
	TestTrue(TEXT("× が戻る"), Read.FindRef(TEXT("H-262")) == EEvsReviewAnswer::Ng);
	TestTrue(TEXT("わからないが戻る"), Read.FindRef(TEXT("H-263")) == EEvsReviewAnswer::Unsure);
	TestFalse(TEXT("空の答えは書かれていない"), Read.Contains(TEXT("H-264")));

	IFileManager::Get().Delete(*Path);
	return true;
}

// 状態：開閉・項目の送り（端で回る）・答えの記録。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsReviewStateTest, "Evs.Game.Review.Checks.State", ReviewTestFlags)
bool FEvsReviewStateTest::RunTest(const FString& Parameters)
{
	FEvsReviewState State;
	TestFalse(TEXT("最初は閉じている"), State.bOpen);
	State.Toggle();
	TestTrue(TEXT("開く"), State.bOpen);
	State.Move(-1);
	TestEqual(TEXT("前へ送ると最後の項目へ回る"), State.Index, EvsReviewChecks::Items().Num() - 1);
	State.Move(1);
	TestEqual(TEXT("次へ送ると最初へ戻る"), State.Index, 0);
	State.SetAnswer(EEvsReviewAnswer::Ng);
	TestTrue(TEXT("答えが記録される"), State.Answers.FindRef(TEXT("H-233")) == EEvsReviewAnswer::Ng);
	State.Toggle();
	TestFalse(TEXT("閉じる"), State.bOpen);
	return true;
}

// 高速移動の倍率は、-EvsReview の起動のときだけ 4 倍。試験の起動には付かないので 1 倍。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsReviewMoveSpeedTest, "Evs.Game.Review.Checks.MoveSpeed", ReviewTestFlags)
bool FEvsReviewMoveSpeedTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("-EvsReview なしの歩く速さは 1 倍"), EvsReviewChecks::MoveSpeedScale(), 1.f);
	return true;
}

#endif
