#include "EvsWorldEnemies.h"
#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

FString EvsWorldEnemies::DefaultUnitTypesPath()
{
	return FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("GameData") / TEXT("unit_types.json"));
}

bool EvsWorldEnemies::ReadEnemyTypes(const FString& UnitTypesPath, TArray<FEvsEnemyTypeInfo>& OutTypes, FString& OutError)
{
	OutTypes.Reset();
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *UnitTypesPath))
	{
		OutError = FString::Printf(TEXT("読めません: %s"), *UnitTypesPath);
		return false;
	}
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid())
	{
		OutError = FString::Printf(TEXT("JSON として解釈できません: %s"), *UnitTypesPath);
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* Types = nullptr;
	if (!Root->TryGetArrayField(TEXT("types"), Types) || !Types)
	{
		OutError = FString::Printf(TEXT("types の一覧がありません: %s"), *UnitTypesPath);
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : *Types)
	{
		const TSharedPtr<FJsonObject> Object = Value.IsValid() ? Value->AsObject() : nullptr;
		FString Id, Team;
		if (!Object.IsValid() || !Object->TryGetStringField(TEXT("id"), Id) || Id.IsEmpty())
		{
			continue;
		}
		Object->TryGetStringField(TEXT("team"), Team);
		if (!Team.IsEmpty() && !Team.Equals(TEXT("Enemy"), ESearchCase::IgnoreCase))
		{
			continue;
		}
		FEvsEnemyTypeInfo Info;
		Info.Id = Id;
		Object->TryGetStringField(TEXT("name"), Info.Name);
		OutTypes.Add(MoveTemp(Info));
	}
	return true;
}

namespace
{
	void AddEnemyIssue(TArray<FEvsCheckIssue>& Out, const TCHAR* CheckId, EEvsCheckSeverity Severity, const FString& TargetId, const FString& Message, const FVector2D* Location, const TArray<FString>& Related = TArray<FString>())
	{
		FEvsCheckIssue Issue;
		Issue.CheckId = CheckId;
		Issue.Severity = Severity;
		Issue.TargetId = TargetId;
		Issue.RelatedIds = Related;
		Issue.Message = Message;
		if (Location)
		{
			Issue.LocationM = *Location;
			Issue.bHasLocation = true;
		}
		Out.Add(Issue);
	}
}

TArray<FEvsCheckIssue> EvsWorldEnemies::Check(const FEvsWorldDoc& Doc, const TArray<FEvsEnemyTypeInfo>* KnownTypes)
{
	TArray<FEvsCheckIssue> Out;
	int32 DungeonGroups = 0;
	for (const FEvsWorldDungeon& Dungeon : Doc.Dungeons.Dungeons) { DungeonGroups += Dungeon.EnemyGroups.Num(); }
	if (Doc.Enemies.Groups.Num() == 0 && DungeonGroups == 0)
	{
		return Out;
	}
	if (!KnownTypes)
	{
		AddEnemyIssue(Out, TEXT("CHK-E1"), EEvsCheckSeverity::Warning, Doc.World.WorldId,
			TEXT("unit_types.json を読めないため、敵の種類が図鑑にあるかを確かめていません（未確認）"), nullptr);
	}
	const double Half = Doc.World.SizeM * 0.5;
	for (const FEvsWorldEnemyGroup& Group : Doc.Enemies.Groups)
	{
		const FVector2D Where = Group.Center;
		if (KnownTypes && !KnownTypes->ContainsByPredicate([&Group](const FEvsEnemyTypeInfo& T) { return T.Id == Group.UnitType; }))
		{
			AddEnemyIssue(Out, TEXT("CHK-E1"), EEvsCheckSeverity::Error, Group.Id,
				FString::Printf(TEXT("敵の種類「%s」が、unit_types.json の図鑑の敵にありません"), *Group.UnitType), &Where);
		}
		if (Group.Count <= 0)
		{
			AddEnemyIssue(Out, TEXT("CHK-E2"), EEvsCheckSeverity::Error, Group.Id,
				FString::Printf(TEXT("敵の数は 1 以上にしてください（いま %d）"), Group.Count), &Where);
		}
		if (!FMath::IsFinite(Group.Center.X) || !FMath::IsFinite(Group.Center.Y) || FMath::Abs(Group.Center.X) > Half || FMath::Abs(Group.Center.Y) > Half)
		{
			AddEnemyIssue(Out, TEXT("CHK-E3"), EEvsCheckSeverity::Error, Group.Id,
				FString::Printf(TEXT("群れの位置 (%.1f, %.1f) が世界の範囲の外です"), Group.Center.X, Group.Center.Y), nullptr);
			continue;
		}
		for (const FEvsTownDef& Town : Doc.Towns)
		{
			if (FVector2D::Distance(Group.Center, Town.Center) <= Town.RadiusM)
			{
				AddEnemyIssue(Out, TEXT("CHK-E4"), EEvsCheckSeverity::Warning, Group.Id,
					FString::Printf(TEXT("群れの位置が町 %s の円の中です（町の中で敵が出ます。意図したものか確かめてください）"), *Town.Id), &Where, { Town.Id });
				break;
			}
		}
	}
	// ダンジョンの中の群れ（DEC-290）：種類が図鑑にあるかと数だけ見る（位置は並びの中で、置く道具が決める）。
	for (const FEvsWorldDungeon& Dungeon : Doc.Dungeons.Dungeons)
	{
		for (const FEvsWorldEnemyGroup& Group : Dungeon.EnemyGroups)
		{
			const FVector2D Where = Group.Center;
			if (KnownTypes && !KnownTypes->ContainsByPredicate([&Group](const FEvsEnemyTypeInfo& T) { return T.Id == Group.UnitType; }))
			{
				AddEnemyIssue(Out, TEXT("CHK-E1"), EEvsCheckSeverity::Error, Group.Id,
					FString::Printf(TEXT("ダンジョン %s の敵の種類「%s」が、unit_types.json の図鑑の敵にありません"), *Dungeon.Id, *Group.UnitType), &Where);
			}
			if (Group.Count <= 0)
			{
				AddEnemyIssue(Out, TEXT("CHK-E2"), EEvsCheckSeverity::Error, Group.Id,
					FString::Printf(TEXT("敵の数は 1 以上にしてください（いま %d）"), Group.Count), &Where);
			}
		}
	}
	return Out;
}

TArray<FEvsCheckIssue> EvsWorldEnemies::CheckWithDefaultTypes(const FEvsWorldDoc& Doc)
{
	TArray<FEvsEnemyTypeInfo> Types;
	FString Error;
	if (ReadEnemyTypes(DefaultUnitTypesPath(), Types, Error))
	{
		return Check(Doc, &Types);
	}
	return Check(Doc, nullptr);
}
