#include "EvsQuartzImport.h"
#include "Sound/SoundWave.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundConcurrency.h"
#include "Sound/SoundSubmix.h"
#include "Sound/SoundEffectSource.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"

DEFINE_LOG_CATEGORY_STATIC(LogEvsQuartz, Log, All);

namespace EvsQuartzImport
{
	bool ParsePick(const FString& Text, TArray<FEntry>& OutEntries, TArray<FString>& OutErrors)
	{
		OutEntries.Reset();
		const int32 ErrorsBefore = OutErrors.Num();
		TArray<FString> Lines;
		Text.ParseIntoArrayLines(Lines, false);
		TSet<FString> Names;
		for (int32 LineNo = 0; LineNo < Lines.Num(); ++LineNo)
		{
			const FString Line = Lines[LineNo].TrimStartAndEnd();
			if (Line.IsEmpty() || Line.StartsWith(TEXT("#")))
			{
				continue;
			}
			TArray<FString> Columns;
			Line.ParseIntoArray(Columns, TEXT("\t"), false);
			if (Columns.Num() < 3)
			{
				OutErrors.Add(FString::Printf(TEXT("%d 行目：タブ区切りで「新しい名前・元のパッケージ・loop か once」が要ります"), LineNo + 1));
				continue;
			}
			FEntry Entry;
			Entry.DestName = Columns[0].TrimStartAndEnd();
			Entry.SourcePackage = Columns[1].TrimStartAndEnd();
			const FString Loop = Columns[2].TrimStartAndEnd();
			Entry.Use = Columns.Num() > 3 ? Columns[3].TrimStartAndEnd() : FString();
			bool bNameOk = !Entry.DestName.IsEmpty();
			for (const TCHAR Ch : Entry.DestName)
			{
				bNameOk &= (FChar::IsAlnum(Ch) || Ch == TEXT('_') || Ch == TEXT('-'));
			}
			if (!bNameOk)
			{
				OutErrors.Add(FString::Printf(TEXT("%d 行目：新しい名前「%s」は英数字・_・- だけにしてください"), LineNo + 1, *Entry.DestName));
			}
			bool bAlready = false;
			Names.Add(Entry.DestName, &bAlready);
			if (bAlready)
			{
				OutErrors.Add(FString::Printf(TEXT("%d 行目：新しい名前「%s」が重複しています"), LineNo + 1, *Entry.DestName));
			}
			if (!Entry.SourcePackage.StartsWith(SourceRoot) || Entry.SourcePackage.Contains(TEXT(".")) || Entry.SourcePackage.EndsWith(TEXT("/")))
			{
				OutErrors.Add(FString::Printf(TEXT("%d 行目：元のパッケージ「%s」は %s…（Epic の教材の部分）の下の、拡張子なしのパスにしてください"), LineNo + 1, *Entry.SourcePackage, SourceRoot));
			}
			if (Loop != TEXT("loop") && Loop != TEXT("once"))
			{
				OutErrors.Add(FString::Printf(TEXT("%d 行目：3 列目は loop か once にしてください（「%s」）"), LineNo + 1, *Loop));
			}
			Entry.bLoop = Loop == TEXT("loop");
			OutEntries.Add(MoveTemp(Entry));
		}
		return OutErrors.Num() == ErrorsBefore;
	}
}

namespace
{
	// 外す参照を記録に出して空にする。
	void DropRef(const FString& Name, const TCHAR* Label, UObject* Ref, int32& InOutDropped)
	{
		if (Ref)
		{
			UE_LOG(LogEvsQuartz, Display, TEXT("外した参照：%s の %s（元は %s）"), *Name, Label, *Ref->GetPathName());
			++InOutDropped;
		}
	}

	void DropCount(const FString& Name, const TCHAR* Label, int32 Count, int32& InOutDropped)
	{
		if (Count > 0)
		{
			UE_LOG(LogEvsQuartz, Display, TEXT("外した参照：%s の %s（%d 件）"), *Name, Label, Count);
			InOutDropped += Count;
		}
	}
}

int32 UEvsImportQuartzCommandlet::Main(const FString& Params)
{
	FString PickPath;
	if (!FParse::Value(*Params, TEXT("pick="), PickPath))
	{
		UE_LOG(LogEvsQuartz, Error, TEXT("-pick=<選んだ一覧> を指定してください"));
		return 2;
	}
	FString DestRoot = TEXT("/Game/Evs/Audio/Quartz");
	FParse::Value(*Params, TEXT("dest="), DestRoot);
	if (!DestRoot.StartsWith(TEXT("/Game/Evs/")))
	{
		UE_LOG(LogEvsQuartz, Error, TEXT("-dest は /Game/Evs/ の下にしてください（いまは %s）"), *DestRoot);
		return 2;
	}
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *PickPath))
	{
		UE_LOG(LogEvsQuartz, Error, TEXT("一覧を読めません: %s"), *PickPath);
		return 2;
	}
	TArray<EvsQuartzImport::FEntry> Entries;
	TArray<FString> Errors;
	if (!EvsQuartzImport::ParsePick(Text, Entries, Errors))
	{
		for (const FString& Error : Errors)
		{
			UE_LOG(LogEvsQuartz, Error, TEXT("一覧：%s"), *Error);
		}
		return 2;
	}

	int32 Done = 0;
	int32 Failed = 0;
	int32 DroppedTotal = 0;
	for (const EvsQuartzImport::FEntry& Entry : Entries)
	{
		const FString ObjectPath = Entry.SourcePackage + TEXT(".") + FPackageName::GetShortName(Entry.SourcePackage);
		USoundWave* Source = LoadObject<USoundWave>(nullptr, *ObjectPath);
		if (!Source)
		{
			UE_LOG(LogEvsQuartz, Error, TEXT("読み込めません（一時の置き場に写してありますか）：%s"), *ObjectPath);
			++Failed;
			continue;
		}
		const FString NewPackageName = DestRoot / Entry.DestName;
		UPackage* NewPackage = CreatePackage(*NewPackageName);
		USoundWave* NewWave = DuplicateObject<USoundWave>(Source, NewPackage, *Entry.DestName);
		if (!NewPackage || !NewWave)
		{
			UE_LOG(LogEvsQuartz, Error, TEXT("複製できません：%s"), *ObjectPath);
			++Failed;
			continue;
		}
		NewWave->SetFlags(RF_Public | RF_Standalone);

		// 元のプロジェクトの別の物（SoundClass・減衰・コンカレンシー・サブミックス・エフェクト・バス）への参照は外す。
		int32 Dropped = 0;
		DropRef(Entry.DestName, TEXT("SoundClass"), NewWave->SoundClassObject, Dropped);
		NewWave->SoundClassObject = nullptr;
		DropRef(Entry.DestName, TEXT("減衰（Attenuation）"), NewWave->AttenuationSettings, Dropped);
		NewWave->AttenuationSettings = nullptr;
		DropRef(Entry.DestName, TEXT("サブミックス"), NewWave->SoundSubmixObject, Dropped);
		NewWave->SoundSubmixObject = nullptr;
		DropRef(Entry.DestName, TEXT("ソースエフェクトのチェーン"), NewWave->SourceEffectChain, Dropped);
		NewWave->SourceEffectChain = nullptr;
		for (const TObjectPtr<USoundConcurrency>& Concurrency : NewWave->ConcurrencySet)
		{
			DropRef(Entry.DestName, TEXT("コンカレンシー"), Concurrency, Dropped);
		}
		NewWave->ConcurrencySet.Reset();
		DropCount(Entry.DestName, TEXT("サブミックスの送り"), NewWave->SoundSubmixSends.Num(), Dropped);
		NewWave->SoundSubmixSends.Reset();
		DropCount(Entry.DestName, TEXT("バスの送り（エフェクトの後）"), NewWave->BusSends.Num(), Dropped);
		NewWave->BusSends.Reset();
		DropCount(Entry.DestName, TEXT("バスの送り（エフェクトの前）"), NewWave->PreEffectBusSends.Num(), Dropped);
		NewWave->PreEffectBusSends.Reset();
		DropCount(Entry.DestName, TEXT("バスの送り（減衰の後）"), NewWave->PostAttenuationBusSends.Num(), Dropped);
		NewWave->PostAttenuationBusSends.Reset();
		DroppedTotal += Dropped;
		NewWave->bLooping = Entry.bLoop;
		NewWave->MarkPackageDirty();

		const FString FileName = FPackageName::LongPackageNameToFilename(NewPackageName, FPackageName::GetAssetPackageExtension());
		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		SaveArgs.SaveFlags = SAVE_NoError;
		if (UPackage::SavePackage(NewPackage, NewWave, *FileName, SaveArgs))
		{
			UE_LOG(LogEvsQuartz, Display, TEXT("取り込みました：%s ← %s（%s。外した参照 %d 件。%s）"), *NewPackageName, *Entry.SourcePackage, Entry.bLoop ? TEXT("繰り返す") : TEXT("1 回"), Dropped, *FileName);
			++Done;
		}
		else
		{
			UE_LOG(LogEvsQuartz, Error, TEXT("保存できません：%s"), *FileName);
			++Failed;
		}
	}
	UE_LOG(LogEvsQuartz, Display, TEXT("取り込みの結果：成功 %d・失敗 %d・外した参照 合計 %d 件"), Done, Failed, DroppedTotal);
	return Failed == 0 ? 0 : 1;
}
