#include "Misc/AutomationTest.h"
#include "../EvsColumns.h"
#include "EvsUiFont.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsHudColumnsTest, "Evs.Game.Hud.Columns", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FEvsHudColumnsTest::RunTest(const FString& Parameters)
{
	auto Width = [](const FString& Cell) { return static_cast<float>(Cell.Len()); };
	const EvsColumns::FLayout Layout = EvsColumns::Measure({ TEXT("主人公\t\tLv\t0\t主人公"), TEXT("ワンユイ\t40/40\tLv\t12\t魔導師"), TEXT("区切りの無いとても長い見出し") }, Width);
	TestEqual(TEXT("列の数"), Layout.Widths.Num(), 5);
	TestEqual(TEXT("いちばん長い名前に合わせる（区切りの無い行は数えない）"), Layout.Widths[0], 4.f);
	TestEqual(TEXT("片方の行が空でも列は残る"), Layout.Widths[1], 5.f);
	TestTrue(TEXT("数だけの列は右寄せ"), Layout.Right[1] && Layout.Right[3] && !Layout.Right[0] && !Layout.Right[2]);
	TestEqual(TEXT("行の最後の文字の列は幅を決めない"), Layout.Widths[4], 0.f);
	TestFalse(TEXT("空や文字は数でない"), EvsColumns::IsNumber(FString()) || EvsColumns::IsNumber(TEXT("-")) || EvsColumns::IsNumber(TEXT("3 組")));
	return true;
}

// 文が変わったコマでも、字の大きさが測られている（測られていないと、そのコマだけ全部の字が左上に重なる）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsHudColumnsRebuildTest, "Evs.Game.Hud.ColumnsRebuild", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FEvsHudColumnsRebuildTest::RunTest(const FString& Parameters)
{
	FString Shown = TEXT("主人公\t体力 800\n仲間 2 人\t近くの敵 0");
	const TSharedRef<SEvsColumnText> Block = SNew(SEvsColumnText).Font(EvsUi::Font(16))
		.Text_Lambda([&Shown]() { return FText::FromString(Shown); });
	Block->SlatePrepass(1.f);
	const FVector2D Before = FVector2D(Block->GetDesiredSize());
	TestTrue(TEXT("初めの文に大きさがある"), Before.X > 0.0 && Before.Y > 0.0);
	Shown = TEXT("主人公\t体力 750\n仲間 2 人\t近くの敵 3\n1 日目\t天候：晴れ");
	Block->Tick(FGeometry::MakeRoot(FVector2D(800.0, 400.0), FSlateLayoutTransform()), 1.0, 0.016f);
	FChildren* Lines = Block->GetChildren()->GetChildAt(0)->GetChildren();
	if (TestEqual(TEXT("行は 3 つ"), Lines->Num(), 3))
	{
		for (int32 Index = 0; Index < Lines->Num(); ++Index)
		{
			const FVector2D Size = FVector2D(Lines->GetChildAt(Index)->GetDesiredSize());
			TestTrue(FString::Printf(TEXT("作り直した直後の %d 行目に大きさがある"), Index + 1), Size.X > 0.0 && Size.Y > 0.0);
		}
	}
	return true;
}

#endif
