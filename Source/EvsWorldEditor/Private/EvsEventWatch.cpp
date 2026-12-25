#include "EvsEventWatch.h"
#include "EvsEventCheck.h"
#include "EvsEventPanel.h"
#include "EvsEventSchema.h"
#include "EvsGameSubsystems.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Containers/Ticker.h"
#include "DirectoryWatcherModule.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Framework/Notifications/NotificationManager.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "IDirectoryWatcher.h"
#include "Misc/App.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "Widgets/Notifications/SNotificationList.h"

DEFINE_LOG_CATEGORY_STATIC(LogEvsEventWatch, Log, All);

namespace EvsEventWatchImpl
{
	constexpr double QuietSec = 0.3;	// 最後の変化から、これだけ静かになったら読む（保存の途中を読まない）【仮】

	struct FState
	{
		FString EventsDir;
		FDelegateHandle Directory;
		FDelegateHandle Renamed;
		FTSTicker::FDelegateHandle Ticker;
		TWeakPtr<SEvsEventPanel> Panel;
		double DueAt = 0.0;		// 読む時刻。0 なら変化なし
		bool bWorking = false;	// 取り込みの途中（どちらを残すか聞いている間を含む）
	};
	TUniquePtr<FState> GState;

	FString EvsWatchLogPath()
	{
		return FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Work/Logs/event_watch.log"));
	}

	// 全部を確かめて、誤りを書き出し、書き方の決まりを作り直す。始めと終わりの行は .vscode/tasks.json が区切りに使う。
	void CheckAll()
	{
		const FString Dir = UEvsMasterDataSubsystem::GetGameDataDirectory();
		FEvsMasterData Data;
		TArray<FString> Lines = { TEXT("[check begin] ") + FDateTime::Now().ToString(TEXT("%Y-%m-%d %H:%M:%S")) };
		Lines.Append(EvsEventCheck::Run(Dir, Data));
		const bool bClean = Lines.Num() == 2;	// 始めの行とまとめの行だけ
		Lines.Last() = TEXT("[check end] ") + Lines.Last();
		// テキストエディタが読み続けている間も書き足せるよう、読むのを許して開く。
		FFileHelper::SaveStringToFile(FString::Join(Lines, TEXT("\n")) + TEXT("\n"), *EvsWatchLogPath(), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,
			&IFileManager::Get(), FILEWRITE_Append | FILEWRITE_AllowRead);
		for (const FString& Line : Lines)
		{
			UE_LOG(LogEvsEventWatch, Display, TEXT("%s"), *Line);
		}
		if (bClean && EvsEventSchema::Write(Data, Dir))
		{
			UE_LOG(LogEvsEventWatch, Display, TEXT("書き方の決まりを作り直しました：%s"), *EvsEventSchema::FilePath(Dir));
		}
	}

	// 動いている試しの場は、次に話しかけたときから新しい中身になる。
	void ReloadPlayWorlds()
	{
		if (!GEngine)
		{
			return;
		}
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			if (Context.WorldType == EWorldType::PIE && Context.OwningGameInstance)
			{
				if (UEvsMasterDataSubsystem* Master = Context.OwningGameInstance->GetSubsystem<UEvsMasterDataSubsystem>())
				{
					Master->ReloadEvents(UEvsMasterDataSubsystem::GetGameDataDirectory());
				}
			}
		}
	}

	bool Tick(float)
	{
		if (!GState.IsValid())
		{
			return false;
		}
		if (GState->DueAt <= 0.0 || GState->bWorking || FPlatformTime::Seconds() < GState->DueAt)
		{
			return true;
		}
		GState->DueAt = 0.0;
		GState->bWorking = true;
		CheckAll();
		ReloadPlayWorlds();
		if (const TSharedPtr<SEvsEventPanel> Panel = GState->Panel.Pin())
		{
			Panel->TakeDiskChanges();
		}
		if (GState.IsValid())
		{
			GState->bWorking = false;
		}
		return true;
	}

	void OnDirectoryChanged(const TArray<FFileChangeData>& Changes)
	{
		if (GState.IsValid() && Changes.ContainsByPredicate([](const FFileChangeData& C) { return C.Filename.EndsWith(TEXT(".event.json")); }))
		{
			GState->DueAt = FPlatformTime::Seconds() + QuietSec;
		}
	}

	void ShowToast(const FString& Message)
	{
		FNotificationInfo Info(FText::FromString(Message));
		Info.ExpireDuration = 6.f;
		FSlateNotificationManager::Get().AddNotification(Info);
	}

	void OnAssetRenamed(const FAssetData& Asset, const FString& OldObjectPath)
	{
		if (!GState.IsValid() || Asset.AssetClassPath != FTopLevelAssetPath(TEXT("/Script/LevelSequence"), TEXT("LevelSequence")))
		{
			return;
		}
		const FString NewObjectPath = Asset.GetObjectPathString();
		FString Message;
		// 章のデータにも映像の名前がある。台本を読めないときも合わせるよう、先に行う。
		if (EvsRenameChapterCinematics(UEvsMasterDataSubsystem::GetGameDataDirectory(), OldObjectPath, NewObjectPath, Message) > 0)
		{
			UE_LOG(LogEvsEventWatch, Display, TEXT("%s"), *Message);
			ShowToast(Message);
		}
		else if (!Message.IsEmpty())
		{
			UE_LOG(LogEvsEventWatch, Warning, TEXT("%s"), *Message);
		}
		int32 Count = 0;
		if (const TSharedPtr<SEvsEventPanel> Panel = GState->Panel.Pin())
		{
			Count = Panel->RenameCinematic(OldObjectPath, NewObjectPath, Message);
		}
		else
		{
			FEvsEventEditModel Model;
			if (!Model.Load(UEvsMasterDataSubsystem::GetGameDataDirectory(), Message))
			{
				UE_LOG(LogEvsEventWatch, Warning, TEXT("映像の名前の変更に合わせられません：%s"), *Message);
				return;
			}
			Count = Model.RenameCinematic(OldObjectPath, NewObjectPath, Message);
		}
		UE_LOG(LogEvsEventWatch, Display, TEXT("%s"), *Message);
		if (Count > 0)
		{
			ShowToast(Message);
		}
	}
}

void EvsEventWatch::Start()
{
	using namespace EvsEventWatchImpl;
	if (GState.IsValid() || !GIsEditor || IsRunningCommandlet() || FApp::IsUnattended())
	{
		return;
	}
	GState = MakeUnique<FState>();
	GState->EventsDir = UEvsMasterDataSubsystem::GetGameDataDirectory() / TEXT("events");
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(EvsWatchLogPath()), true);
	FFileHelper::SaveStringToFile(FString(), *EvsWatchLogPath(), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM, &IFileManager::Get(), FILEWRITE_AllowRead);	// エディターを開くたびに書き始める
	FDirectoryWatcherModule& Module = FModuleManager::LoadModuleChecked<FDirectoryWatcherModule>(TEXT("DirectoryWatcher"));
	if (IDirectoryWatcher* Watcher = Module.Get())
	{
		Watcher->RegisterDirectoryChangedCallback_Handle(GState->EventsDir, IDirectoryWatcher::FDirectoryChanged::CreateStatic(&OnDirectoryChanged), GState->Directory);
	}
	if (!GState->Directory.IsValid())
	{
		UE_LOG(LogEvsEventWatch, Warning, TEXT("%s を見張れません。編集画面の「読み直す」を使ってください"), *GState->EventsDir);
	}
	if (IAssetRegistry* Registry = IAssetRegistry::Get())
	{
		GState->Renamed = Registry->OnAssetRenamed().AddStatic(&OnAssetRenamed);
	}
	GState->Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateStatic(&EvsEventWatchImpl::Tick), 0.1f);
	GState->DueAt = FPlatformTime::Seconds() + QuietSec;	// 開いたときに 1 回確かめる（閉じている間の直しと、名前の一覧の作り直し）
}

void EvsEventWatch::Stop()
{
	using namespace EvsEventWatchImpl;
	if (!GState.IsValid())
	{
		return;
	}
	FTSTicker::RemoveTicker(GState->Ticker);
	FDirectoryWatcherModule* Module = FModuleManager::GetModulePtr<FDirectoryWatcherModule>(TEXT("DirectoryWatcher"));
	if (IDirectoryWatcher* Watcher = Module ? Module->Get() : nullptr; Watcher && GState->Directory.IsValid())
	{
		Watcher->UnregisterDirectoryChangedCallback_Handle(GState->EventsDir, GState->Directory);
	}
	if (IAssetRegistry* Registry = IAssetRegistry::Get())
	{
		Registry->OnAssetRenamed().Remove(GState->Renamed);
	}
	GState.Reset();
}

void EvsEventWatch::SetPanel(const TWeakPtr<SEvsEventPanel>& Panel)
{
	if (EvsEventWatchImpl::GState.IsValid())
	{
		EvsEventWatchImpl::GState->Panel = Panel;
	}
}
