#include "EvsWorldChestCheck.h"
#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

FString EvsWorldChestCheck::DefaultItemsPath()
{
	return FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("GameData") / TEXT("items.json"));
}

bool EvsWorldChestCheck::ReadItemIds(const FString& ItemsPath, TSet<FString>& OutIds, FString& OutError)
{
	OutIds.Reset();
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *ItemsPath))
	{
		OutError = FString::Printf(TEXT("読めません: %s"), *ItemsPath);
		return false;
	}
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid())
	{
		OutError = FString::Printf(TEXT("JSON として解釈できません: %s"), *ItemsPath);
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
	if (!Root->TryGetArrayField(TEXT("items"), Items) || !Items)
	{
		OutError = FString::Printf(TEXT("items の一覧がありません: %s"), *ItemsPath);
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : *Items)
	{
		const TSharedPtr<FJsonObject> Object = Value.IsValid() ? Value->AsObject() : nullptr;
		FString Id;
		if (Object.IsValid() && Object->TryGetStringField(TEXT("id"), Id) && !Id.IsEmpty())
		{
			OutIds.Add(Id);
		}
	}
	return true;
}

TArray<FEvsCheckIssue> EvsWorldChestCheck::Check(const FEvsWorldDoc& Doc, const TSet<FString>* KnownItems)
{
	TArray<FEvsCheckIssue> Out;
	// 野の宝箱とダンジョンの中の宝箱（DEC-290）。
	TArray<const FEvsWorldChest*> All;
	for (const FEvsWorldChest& Chest : Doc.Chests.Chests) { All.Add(&Chest); }
	for (const FEvsWorldDungeon& Dungeon : Doc.Dungeons.Dungeons)
	{
		for (const FEvsWorldChest& Chest : Dungeon.Chests) { All.Add(&Chest); }
	}
	if (All.Num() == 0)
	{
		return Out;
	}
	if (!KnownItems)
	{
		FEvsCheckIssue Issue;
		Issue.CheckId = TEXT("CHK-C1");
		Issue.Severity = EEvsCheckSeverity::Warning;
		Issue.TargetId = Doc.World.WorldId;
		Issue.Message = TEXT("items.json を読めないため、宝箱の品が品物の表にあるかを確かめていません（未確認）");
		Out.Add(Issue);
		return Out;
	}
	for (const FEvsWorldChest* ChestPtr : All)
	{
		const FEvsWorldChest& Chest = *ChestPtr;
		for (const FEvsWorldChestItem& Line : Chest.Items)
		{
			if (!KnownItems->Contains(Line.Item))
			{
				FEvsCheckIssue Issue;
				Issue.CheckId = TEXT("CHK-C1");
				Issue.Severity = EEvsCheckSeverity::Error;
				Issue.TargetId = Chest.Id;
				Issue.Message = FString::Printf(TEXT("宝箱の品「%s」が、items.json にありません"), *Line.Item);
				Issue.LocationM = Chest.Center;
				Issue.bHasLocation = true;
				Out.Add(Issue);
			}
		}
	}
	return Out;
}

TArray<FEvsCheckIssue> EvsWorldChestCheck::CheckWithDefaultItems(const FEvsWorldDoc& Doc)
{
	TSet<FString> Ids;
	FString Error;
	if (ReadItemIds(DefaultItemsPath(), Ids, Error))
	{
		return Check(Doc, &Ids);
	}
	return Check(Doc, nullptr);
}
