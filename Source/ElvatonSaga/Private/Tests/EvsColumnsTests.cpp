#include "Misc/AutomationTest.h"
#include "../EvsColumns.h"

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

#endif
