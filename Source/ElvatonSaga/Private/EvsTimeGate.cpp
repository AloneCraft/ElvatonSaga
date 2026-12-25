#include "EvsTimeGate.h"

bool EvsTimeGate::Validate(const FEvsTimeGateFile& File, const TSet<FName>& TownIds, TArray<FString>& OutErrors)
{
	const int32 Before = OutErrors.Num();
	TSet<FName> Ids;
	for (const FEvsTimeGateDef& Gate : File.Gates)
	{
		const FString Owner = FString::Printf(TEXT("時の門 %s"), Gate.Id.IsNone() ? TEXT("（ID なし）") : *Gate.Id.ToString());
		bool bTwice = false;
		Ids.Add(Gate.Id, &bTwice);
		if (Gate.Id.IsNone() || bTwice)
		{
			OutErrors.Add(Owner + TEXT(" の id が空か重複しています"));
		}
		if (Gate.Town.IsNone() || (TownIds.Num() > 0 && !TownIds.Contains(Gate.Town)))
		{
			OutErrors.Add(FString::Printf(TEXT("%s の town「%s」がありません"), *Owner, *Gate.Town.ToString()));
		}
		if (!Gate.Flag.ToString().StartsWith(TEXT("story.")))
		{
			OutErrors.Add(Owner + TEXT(" の flag（開く印）は story. で始めてください"));
		}
		const FEvsTimeGateDef* Other = Find(File, Gate.Link);
		if (Gate.Link.IsNone() || !Other)
		{
			OutErrors.Add(FString::Printf(TEXT("%s の link「%s」の門がありません"), *Owner, *Gate.Link.ToString()));
		}
		else if (Other->Link != Gate.Id)
		{
			OutErrors.Add(FString::Printf(TEXT("%s と %s が対になっていません（link で互いを指してください）"), *Owner, *Gate.Link.ToString()));
		}
		else if (Other->Town == Gate.Town)
		{
			OutErrors.Add(Owner + TEXT(" は、同じ町の門（自分を含む）へつなげません"));
		}
	}
	return OutErrors.Num() == Before;
}

const FEvsTimeGateDef* EvsTimeGate::Find(const FEvsTimeGateFile& File, FName GateId)
{
	return File.Gates.FindByPredicate([GateId](const FEvsTimeGateDef& Gate) { return Gate.Id == GateId; });
}

bool EvsTimeGate::CanUse(const FEvsTimeGateDef& Gate, TFunctionRef<bool(FName)> HasFlag, FString& OutError)
{
	if (!HasFlag(Gate.Flag))
	{
		OutError = TEXT("門は　閉ざされている");	// 【仮】
		return false;
	}
	return true;
}

FVector2D EvsTimeGate::ArrivalOffsetM(const FEvsTimeGateDef& Gate)
{
	const double Length = Gate.At.Size();
	return Length > ArriveInM ? Gate.At * (1.0 - ArriveInM / Length) : FVector2D::ZeroVector;
}
