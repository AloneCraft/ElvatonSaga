#pragma once

#include "CoreMinimal.h"
#include "EvsBookData.generated.h"

struct FEvsItemDef;

// 読む品の本文（GameData/books.json）。持ち物の画面で使うと、会話の窓で 1 つずつ読む。減らない。

USTRUCT()
struct ELVATONSAGA_API FEvsBookDef
{
	GENERATED_BODY()

	UPROPERTY() FName Item;				// 本の品（items.json の貴重品）
	UPROPERTY() TArray<FString> Pages;	// 本文。1 つずつ順に出す
};

USTRUCT()
struct ELVATONSAGA_API FEvsBookFile
{
	GENERATED_BODY()

	UPROPERTY() TArray<FEvsBookDef> Books;
};

namespace EvsBook
{
	// その品の本文。読む品でなければ nullptr。
	ELVATONSAGA_API const FEvsBookDef* Find(const FEvsBookFile& File, FName ItemId);
	// 品が無い・貴重品でない・同じ品が 2 つ・本文が無い・空の文を断る。
	ELVATONSAGA_API bool Validate(const FEvsBookFile& File, const TArray<FEvsItemDef>& Items, TArray<FString>& OutErrors);
}
