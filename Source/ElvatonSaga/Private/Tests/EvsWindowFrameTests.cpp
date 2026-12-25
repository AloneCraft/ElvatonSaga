#include "Misc/AutomationTest.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsTalkWindowWidget.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWindowFrameTest, "Evs.Game.Ui.WindowFrame", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FEvsWindowFrameTest::RunTest(const FString& Parameters)
{
	using namespace EvsWindowFrame;
	constexpr float Full = 500.f;
	const float Initial = RevealWidth(Full, 0.0);
	const float Middle = RevealWidth(Full, OpenSeconds * 0.5);
	TestTrue(TEXT("中央に出す窓は細い幅から始まる"), Initial > 0.f && Initial < Full * 0.1f);
	TestTrue(TEXT("時間に合わせて左右に開く"), Initial < Middle && Middle < Full);
	TestEqual(TEXT("指定の時間で窓幅に達する"), RevealWidth(Full, OpenSeconds), Full);
	TestEqual(TEXT("開いた後の窓幅は一定"), RevealWidth(Full, OpenSeconds * 2.0), Full);
	TestEqual(TEXT("開始前は初期幅にとどまる"), RevealWidth(Full, -1.0), Initial);
	TestEqual(TEXT("正面の白枠は補助線の4倍"), Thick, Thin * 4.f);
	TestTrue(TEXT("細い線と正面の枠の間に黒い間隔がある"), Thin > 0.f && Gap > 0.f);
	return true;
}

// 会話の窓に、折り返した台詞が切れずに入る。字体か字の大きさを変えたとき、窓の幅が置いていかれるのを見つける。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTalkTextFitsTest, "Evs.Game.Ui.TalkTextFits", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FEvsTalkTextFitsTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	TArray<FString> Errors;
	if (!TestTrue(TEXT("GameData を読める"), Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors)))
	{
		return false;
	}
	const FVector2D Size = EvsWindowFrame::TalkTextSize();
	TestTrue(TEXT("字の幅を測れる"), EvsWindowFrame::MeasureTalkText(TEXT("国")) > 1.f);
	int32 Lines = 0;
	float Widest = 0.f;
	auto CheckText = [&](const FString& Text)
	{
		for (const FString& Page : EvsTalkWindow::SplitPages(Text))
		{
			TArray<FString> Rows;
			Page.ParseIntoArray(Rows, TEXT("\n"), false);
			TestTrue(TEXT("1 枚は決めた行数まで"), Rows.Num() <= EvsTalkWindow::LinesPerPage);
			for (const FString& Row : Rows)
			{
				const float Width = EvsWindowFrame::MeasureTalkText(Row);
				Widest = FMath::Max(Widest, Width);
				++Lines;
				if (Width > Size.X)
				{
					AddError(FString::Printf(TEXT("窓からはみ出す（%.0f > %.0f）：%s"), Width, Size.X, *Row));
				}
			}
		}
	};
	TFunction<void(const TArray<FEvsEventCommand>&)> Walk = [&](const TArray<FEvsEventCommand>& Commands)
	{
		for (const FEvsEventCommand& C : Commands)
		{
			CheckText(C.Text);
			Walk(C.Then);
			Walk(C.Else);
			Walk(C.Cases);
		}
	};
	for (const FEvsEventDef& Event : Data.Events)
	{
		Walk(Event.Do);
	}
	for (const FEvsChapterDef& Chapter : Data.Chapters.Chapters)
	{
		for (const FEvsChapterStepDef& Step : Chapter.Steps)
		{
			for (const FEvsChapterLineDef& Line : Step.Scene)
			{
				CheckText(Line.Text);
			}
		}
	}
	for (const FEvsBookDef& Book : Data.Books.Books)
	{
		for (const FString& Page : Book.Pages)
		{
			CheckText(Page);
		}
	}
	TestTrue(TEXT("台詞を数多く確かめた"), Lines > 100);
	AddInfo(FString::Printf(TEXT("台詞の行 %d。いちばん広い行 %.0f、窓の幅 %.0f"), Lines, Widest, Size.X));
	return true;
}

#endif
