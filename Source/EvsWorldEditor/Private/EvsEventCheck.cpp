#include "EvsEventCheck.h"
#include "EvsEventSchema.h"
#include "EvsGameSubsystems.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

DEFINE_LOG_CATEGORY_STATIC(LogEvsEventCheck, Log, All);

TArray<FString> EvsEventCheck::Run(const FString& GameDataDir, FEvsMasterData& Data)
{
	TArray<FString> LoadErrors;
	const bool bLoaded = Data.LoadFrom(GameDataDir, LoadErrors);
	TArray<FString> Lines;
	for (const FString& Error : LoadErrors)
	{
		// イベント以外の GameData の誤り（読めないとイベントも確かめられない）。行は分からないので 1 行目に出す。
		Lines.Add(FString::Printf(TEXT("GameData(1,1): error: %s"), *Error));
	}
	if (bLoaded)
	{
		for (const FEvsEventError& Error : Data.EventErrors)
		{
			Lines.Add(Error.ToString());
		}
	}
	const FString Summary = Lines.Num() == 0
		? FString::Printf(TEXT("イベントの確かめ：誤り 0（イベント %d）"), Data.Events.Num())
		: FString::Printf(TEXT("イベントの確かめ：誤り %d"), Lines.Num());
	Lines.Add(Summary);
	return Lines;
}

int32 UEvsEventCheckCommandlet::Main(const FString& Params)
{
	FEvsMasterData Data;
	const FString GameDataDir = UEvsMasterDataSubsystem::GetGameDataDirectory();
	const TArray<FString> Lines = EvsEventCheck::Run(GameDataDir, Data);
	if (Lines.Num() == 1 && EvsEventSchema::Write(Data, GameDataDir))
	{
		UE_LOG(LogEvsEventCheck, Display, TEXT("書き方の決まりを作り直しました：%s"), *EvsEventSchema::FilePath(GameDataDir));
	}
	const FString OutPath = FPaths::ProjectDir() / TEXT("Work") / TEXT("Logs") / TEXT("event_check.txt");
	FFileHelper::SaveStringArrayToFile(Lines, *OutPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	for (const FString& Line : Lines)
	{
		UE_LOG(LogEvsEventCheck, Display, TEXT("%s"), *Line);
	}
	return Lines.Num() > 1 ? 1 : 0;
}
