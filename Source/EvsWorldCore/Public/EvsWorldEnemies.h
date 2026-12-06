#pragma once

#include "CoreMinimal.h"
#include "EvsWorldDoc.h"
#include "EvsWorldCheck.h"

// 世界の文書の敵の群れ（enemies.json）を検査する道具。種類の一覧は GameData/unit_types.json から読む。
// 編集操作は EvsWorldEdit の AddEnemyGroup など。ここは「種類が図鑑にあるか」「町の円の中か」を示す。

// 図鑑の敵 1 種類（unit_types.json の team が Enemy のもの）。
struct EVSWORLDCORE_API FEvsEnemyTypeInfo
{
	FString Id;
	FString Name;
};

namespace EvsWorldEnemies
{
	// unit_types.json の置き場（プロジェクトの GameData の下）。
	EVSWORLDCORE_API FString DefaultUnitTypesPath();

	// unit_types.json から図鑑の敵（team が Enemy。team の欄が無いものも敵）を読む。並びはファイルのとおり。
	// 読めなければ false で、理由を OutError へ入れる。
	EVSWORLDCORE_API bool ReadEnemyTypes(const FString& UnitTypesPath, TArray<FEvsEnemyTypeInfo>& OutTypes, FString& OutError);

	// 群れの検査。誤り（Error）：種類が図鑑に無い（CHK-E1）、数が 0 以下（CHK-E2）、世界の外（CHK-E3）。
	// 注意（Warning）：群れの中心が町の円の中（CHK-E4。町の中で戦闘することは禁じられていないので、断らず知らせるだけ）。
	// 種類の一覧を読めなかったとき（KnownTypes が null）は、種類を確かめられなかったことを注意（CHK-E1）として 1 件出す（合格に数えない）。
	// 同じ入力からは、いつも同じ並びを返す。
	EVSWORLDCORE_API TArray<FEvsCheckIssue> Check(const FEvsWorldDoc& Doc, const TArray<FEvsEnemyTypeInfo>* KnownTypes);

	// 設定した場所の unit_types.json から種類の一覧を読んで検査する（読めなければ KnownTypes なしで検査する）。
	EVSWORLDCORE_API TArray<FEvsCheckIssue> CheckWithDefaultTypes(const FEvsWorldDoc& Doc);
}
