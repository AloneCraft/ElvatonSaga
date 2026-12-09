#pragma once

#include "CoreMinimal.h"
#include "EvsWorldDoc.h"
#include "EvsWorldCheck.h"

// 世界の文書の宝箱（chests.json）を検査する道具（DEC-289）。品の一覧は GameData/items.json から読む。
// 形（ID・個数・世界の範囲）は文書の確かめ（EvsWorldDocIO の Validate）が見る。ここは「品が items.json にあるか」を示す。
namespace EvsWorldChestCheck
{
	// items.json の置き場（プロジェクトの GameData の下）。
	EVSWORLDCORE_API FString DefaultItemsPath();

	// items.json から品の id を読む。読めなければ false で、理由を OutError へ入れる。
	EVSWORLDCORE_API bool ReadItemIds(const FString& ItemsPath, TSet<FString>& OutIds, FString& OutError);

	// 宝箱の検査（野の宝箱とダンジョンの中の宝箱）。誤り（Error）：品が items.json に無い（CHK-C1）。
	// 品の一覧を読めなかったとき（KnownItems が null）は、品を確かめられなかったことを注意（CHK-C1）として 1 件出す（合格に数えない）。
	// 宝箱が無ければ何も返さない。同じ入力からは、いつも同じ並びを返す。
	EVSWORLDCORE_API TArray<FEvsCheckIssue> Check(const FEvsWorldDoc& Doc, const TSet<FString>* KnownItems);

	// 設定した場所の items.json から品の一覧を読んで検査する（読めなければ KnownItems なしで検査する）。
	EVSWORLDCORE_API TArray<FEvsCheckIssue> CheckWithDefaultItems(const FEvsWorldDoc& Doc);
}
