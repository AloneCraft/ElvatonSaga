// 窓の書体（EvsUi::Font。DEC-354・382）の試験。
// 確かめるのは外から見える結果：サイズが渡されること、書体のファイルがあれば複合書体になり、無くても標準の書体で動くこと。
#include "Misc/AutomationTest.h"
#include "EvsUiFont.h"
#include "Misc/Paths.h"
#include "HAL/PlatformFileManager.h"
#include "Framework/Application/SlateApplication.h"
#include "Fonts/FontMeasure.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsUiFontKindTest, "Evs.Game.UiFont.Acceptance.Kind", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FEvsUiFontKindTest::RunTest(const FString& Parameters)
{
	const FSlateFontInfo Small = EvsUi::Font(14);
	const FSlateFontInfo Large = EvsUi::Font(48);
	TestTrue(TEXT("渡したサイズが決まった倍率で入る（小）"), FMath::IsNearlyEqual(static_cast<float>(Small.Size), 14.f * EvsUi::SizeScale));
	TestTrue(TEXT("渡したサイズが決まった倍率で入る（大）"), FMath::IsNearlyEqual(static_cast<float>(Large.Size), 48.f * EvsUi::SizeScale));

	IPlatformFile& Files = FPlatformFileManager::Get().GetPlatformFile();
	const bool bMPlus = Files.FileExists(*FPaths::Combine(EvsUi::FontDirectory(), TEXT("MPLUSRounded1c-Regular.ttf")));
	const bool bEvsGame = Files.FileExists(*FPaths::Combine(EvsUi::FontDirectory(), TEXT("EvsGame-Regular.ttf")));
	const FString Expected = bEvsGame ? (bMPlus ? TEXT("EvsGame+MPlusRounded") : TEXT("EvsGame")) : (bMPlus ? TEXT("MPlusRounded") : TEXT("Default"));
	TestEqual(TEXT("ファイルの有無に合った書体の種類になる（無ければ標準）"), EvsUi::FontKind(), Expected);
	TestTrue(TEXT("書体を探す場所は ExternalFonts"), EvsUi::FontDirectory().EndsWith(TEXT("ExternalFonts")));

	// 文字の幅が測れる（書体のファイルが読めている）。Slate が動いていない環境（描画なしの試験など）では測らない。
	if (FSlateApplication::IsInitialized())
	{
		const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
		const FVector2D Kana = Measure->Measure(TEXT("あ"), Large);
		const FVector2D Kanji = Measure->Measure(TEXT("漢"), Large);
		TestTrue(TEXT("かなの幅が測れる"), Kana.X > 1.f);
		TestTrue(TEXT("漢字の幅が測れる（漢字は M PLUS Rounded が受け持つ）"), Kanji.X > 1.f);
	}
	return true;
}

#endif
