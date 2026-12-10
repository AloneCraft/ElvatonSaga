// 窓の枠（原作のファミコン版の窓に合わせる。EvsWindowFrame）の試験。画面なし。
// 守ること：中は透けない黒、縁は白い線、角は丸い。
#include "Misc/AutomationTest.h"
#include "Styling/SlateBrush.h"
#include "EvsTalkWindowWidget.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWindowFrameTest, "Evs.Game.Ui.WindowFrame", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FEvsWindowFrameTest::RunTest(const FString& Parameters)
{
	const FSlateBrush* Frame = EvsWindowFrame::Brush();
	if (!TestNotNull(TEXT("枠の絵がある"), Frame))
	{
		return false;
	}
	TestEqual(TEXT("同じ絵をみんなで使う"), EvsWindowFrame::Brush(), Frame);
	TestEqual(TEXT("角の丸い箱として描く"), Frame->DrawAs, ESlateBrushDrawType::RoundedBox);
	const FLinearColor Fill = Frame->TintColor.GetSpecifiedColor();
	TestTrue(TEXT("中は透けない黒"), Fill.R == 0.f && Fill.G == 0.f && Fill.B == 0.f && Fill.A == 1.f);
	const FLinearColor Line = Frame->OutlineSettings.Color.GetSpecifiedColor();
	TestTrue(TEXT("縁は白"), Line.R == 1.f && Line.G == 1.f && Line.B == 1.f && Line.A == 1.f);
	TestTrue(TEXT("縁の線に太さがある"), Frame->OutlineSettings.Width >= 2.f);
	TestTrue(TEXT("角が丸い"), Frame->OutlineSettings.CornerRadii.X > 0.f && Frame->OutlineSettings.CornerRadii.W > 0.f);
	return true;
}

#endif
