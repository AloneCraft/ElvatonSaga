#include "EvsUiFont.h"
#include "Fonts/CompositeFont.h"
#include "Misc/Paths.h"
#include "HAL/PlatformFileManager.h"
#include "Styling/CoreStyle.h"

namespace
{
	const TCHAR* EvsGameFile = TEXT("EvsGame-Regular.ttf");
	const TCHAR* MPlusFile = TEXT("MPLUSRounded1c-Regular.ttf");

	struct FEvsUiFontSet
	{
		TSharedPtr<const FCompositeFont> Composite;
		FString Kind = TEXT("Default");
	};

	const FEvsUiFontSet& GetFontSet()
	{
		static const FEvsUiFontSet Set = []()
		{
			FEvsUiFontSet Result;
			const FString Dir = EvsUi::FontDirectory();
			const FString EvsGamePath = FPaths::Combine(Dir, EvsGameFile);
			const FString MPlusPath = FPaths::Combine(Dir, MPlusFile);
			IPlatformFile& Files = FPlatformFileManager::Get().GetPlatformFile();
			const bool bEvsGame = Files.FileExists(*EvsGamePath);
			const bool bMPlus = Files.FileExists(*MPlusPath);
			if (!bEvsGame && !bMPlus)
			{
				return Result;
			}
			TSharedRef<FCompositeFont> Font = MakeShared<FCompositeFont>();
			// 先頭の書体は EvsGame（あれば）。字が無いときは、あとの M PLUS Rounded が受け持つ。
			Font->DefaultTypeface.AppendFont(TEXT("Regular"), bEvsGame ? EvsGamePath : MPlusPath, EFontHinting::None, EFontLoadingPolicy::LazyLoad);
			if (bEvsGame && bMPlus)
			{
				Font->FallbackTypeface.Typeface.AppendFont(TEXT("Regular"), MPlusPath, EFontHinting::None, EFontLoadingPolicy::LazyLoad);
				// EvsGame のひらがなと大きさをそろえる（実画面で合わせた値）。
				Font->FallbackTypeface.ScalingFactor = 1.05f;
			}
			Result.Composite = Font;
			Result.Kind = bEvsGame ? (bMPlus ? TEXT("EvsGame+MPlusRounded") : TEXT("EvsGame")) : TEXT("MPlusRounded");
			return Result;
		}();
		return Set;
	}
}

namespace EvsUi
{
	FString FontDirectory()
	{
		return FPaths::Combine(FPaths::ProjectDir(), TEXT("ExternalFonts"));
	}

	FString FontKind()
	{
		return GetFontSet().Kind;
	}

	FSlateFontInfo Font(int32 Size)
	{
		const float Scaled = Size * SizeScale;
		const FEvsUiFontSet& Set = GetFontSet();
		if (!Set.Composite.IsValid())
		{
			return FCoreStyle::GetDefaultFontStyle("Regular", Scaled);
		}
		return FSlateFontInfo(Set.Composite, Scaled, TEXT("Regular"));
	}
}
