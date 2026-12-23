#pragma once

#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"

// 窓・画面の隅・タイトルなどの文字の書体（決定記録 DEC-354・382）。
// 第一に EvsGame（利用者の見本をなぞったひらがな。DEC-390）、ほかの字（漢字・カタカナ・数字・記号）は M PLUS Rounded 1c（OFL）を使う。
// 書体のファイルは `ExternalFonts/` から読む。どちらも見つからないときは、エンジンの標準の書体に戻る（遊びは止まらない）。
// ROM の字形から作った EvsGame は、権利の確認（DEC-065）が済むまで Git に入れない。
namespace EvsUi
{
	// 呼ぶ側が指定した大きさを SizeScale 倍にする（漢字の画がつぶれないように。利用者の指示 2026-12-22）。
	inline constexpr float SizeScale = 1.3f;
	ELVATONSAGA_API FSlateFontInfo Font(int32 Size);
	// 書体のファイルを探す場所（試験・確認用）。
	ELVATONSAGA_API FString FontDirectory();
	// いま使っている書体の名前（"EvsGame+MPlusRounded"・"MPlusRounded"・"Default"）。
	ELVATONSAGA_API FString FontKind();
}
