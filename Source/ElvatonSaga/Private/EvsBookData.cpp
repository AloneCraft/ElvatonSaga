#include "EvsBookData.h"
#include "EvsGameTypes.h"

const FEvsBookDef* EvsBook::Find(const FEvsBookFile& File, FName ItemId)
{
	return File.Books.FindByPredicate([ItemId](const FEvsBookDef& Book) { return Book.Item == ItemId; });
}

bool EvsBook::Validate(const FEvsBookFile& File, const TArray<FEvsItemDef>& Items, TArray<FString>& OutErrors)
{
	const int32 Before = OutErrors.Num();
	TSet<FName> Seen;
	for (const FEvsBookDef& Book : File.Books)
	{
		auto Error = [&](const TCHAR* Text) { OutErrors.Add(FString::Printf(TEXT("本「%s」%s"), *Book.Item.ToString(), Text)); };
		const FEvsItemDef* Item = Items.FindByPredicate([&Book](const FEvsItemDef& I) { return I.Id == Book.Item; });
		if (!Item || Item->Kind != EEvsItemKind::KeyItem)
		{
			Error(TEXT("の品が、items.json の貴重品（KeyItem）にありません"));
		}
		bool bTwice = false;
		Seen.Add(Book.Item, &bTwice);
		if (bTwice)
		{
			Error(TEXT("が 2 つあります"));
		}
		if (Book.Pages.Num() == 0 || Book.Pages.ContainsByPredicate([](const FString& Page) { return Page.TrimStartAndEnd().IsEmpty(); }))
		{
			Error(TEXT("の本文が無いか、空の文があります"));
		}
	}
	return OutErrors.Num() == Before;
}
