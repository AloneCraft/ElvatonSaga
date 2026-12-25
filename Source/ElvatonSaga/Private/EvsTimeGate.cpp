#include "EvsTimeGate.h"

const FEvsTimeGateDef* EvsTimeGate::Find(const FEvsTimeGateFile& File, FName Id)
{
	return File.Gates.FindByPredicate([Id](const FEvsTimeGateDef& Gate) { return Gate.Id == Id; });
}

bool EvsTimeGate::Validate(const FEvsTimeGateFile& File, const TSet<FString>& TownNames, TArray<FString>& OutErrors)
{
	const int32 Before = OutErrors.Num();
	TSet<FName> Ids;
	for (const FEvsTimeGateDef& Gate : File.Gates)
	{
		auto Error = [&](const TCHAR* Text) { OutErrors.Add(FString::Printf(TEXT("時の門「%s」：%s"), *Gate.Id.ToString(), Text)); };
		bool bAlready = false;
		Ids.Add(Gate.Id, &bAlready);
		if (Gate.Id.IsNone() || bAlready)
		{
			Error(TEXT("id が空か重複しています"));
		}
		if (!TownNames.Contains(Gate.Town))
		{
			Error(TEXT("town が towns.json にありません"));
		}
		const FEvsTimeGateDef* Link = Find(File, Gate.Link);
		if (!Link || Link->Link != Gate.Id || Link->Town == Gate.Town)
		{
			Error(TEXT("link が、別の町の、対になった門ではありません"));
		}
		if (Gate.Flag.IsNone())
		{
			Error(TEXT("flag（門を開く印）が空です"));
		}
		if (Gate.At.Num() != 0 && !Gate.HasPlace())
		{
			Error(TEXT("at は [x, y] の 2 つの数にしてください"));
		}
	}
	return OutErrors.Num() == Before;
}

bool EvsTimeGate::CanUse(const FEvsTimeGateDef& Gate, TFunctionRef<bool(FName)> HasFlag, FString& OutError)
{
	if (HasFlag(Gate.Flag))
	{
		return true;
	}
	OutError = TEXT("門は　閉ざされている");
	return false;
}
