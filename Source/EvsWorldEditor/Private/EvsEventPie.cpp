#include "EvsEventPie.h"
#include "EvsGameFramework.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "PlayInEditorDataTypes.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "Engine/World.h"
#include "Containers/Ticker.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Notifications/NotificationManager.h"
#include "HAL/PlatformTime.h"
#include "Widgets/Notifications/SNotificationList.h"

DEFINE_LOG_CATEGORY_STATIC(LogEvsEventPie, Log, All);

namespace EvsEventPieImpl
{
	constexpr double StartTimeoutSec = 120.0;	// 試しの場が始まるのを待つ長さ（通行検査と同じ）
	constexpr double TalkerTimeoutSec = 10.0;	// 始まってから、相手が出てくるのを待つ長さ【仮】

	struct FSession
	{
		FEvsEventTrial Trial;
		EvsEventPie::FOnStatus OnStatus;
		FTSTicker::FDelegateHandle Ticker;
		FDelegateHandle EndPie;
		TWeakPtr<SNotificationItem> Ask;	// 終わったあとの「閉じる・残す」
		double WaitBegin = 0.0;
		double WorldBegin = 0.0;	// 試しの場の世界が動き始めた時刻。0 ならまだ
		bool bPlaying = false;		// 流し始めた
		bool bFinished = false;		// 流し終わった（試しの場は残っている）
		bool bDone = false;
	};
	TUniquePtr<FSession> GSession;

	void Tell(const FString& Text)
	{
		UE_LOG(LogEvsEventPie, Display, TEXT("%s"), *Text);
		if (GSession.IsValid() && GSession->OnStatus)
		{
			GSession->OnStatus(Text);
		}
	}

	void CloseAsk()
	{
		if (const TSharedPtr<SNotificationItem> Item = GSession.IsValid() ? GSession->Ask.Pin() : nullptr)
		{
			Item->ExpireAndFadeout();
			GSession->Ask.Reset();
		}
	}

	void Close(const FString& Text, bool bEndPie)
	{
		if (!GSession.IsValid() || GSession->bDone)
		{
			return;
		}
		Tell(Text);
		CloseAsk();
		GSession->bDone = true;
		FEditorDelegates::EndPIE.Remove(GSession->EndPie);
		FTSTicker::GetCoreTicker().RemoveTicker(GSession->Ticker);
		// 片付けは、ここを抜けてから（ここは GSession の Ticker の中から呼ばれることがある）。
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float) { GSession.Reset(); return false; }));
		if (bEndPie && GEditor)
		{
			if (GEditor->PlayWorld)
			{
				GEditor->RequestEndPlayMap();
			}
			else if (GEditor->IsPlaySessionRequestQueued())
			{
				GEditor->CancelRequestPlaySession();
			}
		}
	}

	// 流し終わった：試しの場を閉じるか残すかを、画面の隅の知らせで選ぶ（止めて待たせない。ゲームの窓から直に止めてもよい）。
	void AskClose()
	{
		if (!FSlateApplication::IsInitialized())
		{
			return;
		}
		FNotificationInfo Info(FText::FromString(FString::Printf(TEXT("イベント %s を流し終わりました"), *GSession->Trial.Event.Id.ToString())));
		Info.bFireAndForget = false;
		Info.bUseThrobber = false;
		Info.bUseSuccessFailIcons = false;
		Info.ButtonDetails.Add(FNotificationButtonInfo(FText::FromString(TEXT("試しの場を閉じる")), FText::GetEmpty(),
			FSimpleDelegate::CreateLambda([]() { EvsEventPie::Stop(); }), SNotificationItem::CS_None));
		Info.ButtonDetails.Add(FNotificationButtonInfo(FText::FromString(TEXT("残す")), FText::GetEmpty(),
			FSimpleDelegate::CreateLambda([]() { CloseAsk(); }), SNotificationItem::CS_None));
		if (const TSharedPtr<SNotificationItem> Item = FSlateNotificationManager::Get().AddNotification(Info))
		{
			Item->SetCompletionState(SNotificationItem::CS_None);
			GSession->Ask = Item;
		}
	}

	bool Tick(float)
	{
		if (!GSession.IsValid() || GSession->bDone)
		{
			return false;
		}
		FSession& S = *GSession;
		UWorld* World = GEditor ? GEditor->PlayWorld.Get() : nullptr;
		const double Now = FPlatformTime::Seconds();
		if (!World)
		{
			if (S.bPlaying)
			{
				Close(TEXT("試しの場が閉じました"), false);
				return false;
			}
			if (Now - S.WaitBegin > StartTimeoutSec)
			{
				Close(FString::Printf(TEXT("流せません：試しの場が %.0f 秒たっても始まりません"), StartTimeoutSec), true);
				return false;
			}
			return true;
		}
		AEvsGameMode* GameMode = World->GetAuthGameMode<AEvsGameMode>();
		if (!S.bPlaying)
		{
			if (!World->HasBegunPlay())
			{
				if (Now - S.WaitBegin > StartTimeoutSec)
				{
					Close(FString::Printf(TEXT("流せません：試しの場の世界が %.0f 秒たっても動き始めません"), StartTimeoutSec), true);
					return false;
				}
				return true;
			}
			S.WorldBegin = S.WorldBegin > 0.0 ? S.WorldBegin : Now;
			if (!GameMode)
			{
				Close(TEXT("流せません：いま開いているマップは、このゲームの遊ぶマップではありません"), true);
				return false;
			}
			FString Error;
			if (!GameMode->StartEventTrial(S.Trial, Error))
			{
				if (Now - S.WorldBegin > TalkerTimeoutSec)
				{
					Close(TEXT("流せません：") + Error, true);
					return false;
				}
				return true;	// 町の人が出てくるのを待つ
			}
			S.bPlaying = true;
			Tell(FString::Printf(TEXT("イベント %s を流しています"), *S.Trial.Event.Id.ToString()));
			return true;
		}
		if (!S.bFinished && (!GameMode || !GameMode->IsEventTrialRunning()))
		{
			S.bFinished = true;
			Tell(FString::Printf(TEXT("イベント %s を流し終わりました"), *S.Trial.Event.Id.ToString()));
			AskClose();
		}
		return true;	// 試しの場が閉じるまで見ている
	}
}

bool EvsEventPie::Start(const FEvsEventTrial& Trial, FOnStatus OnStatus, FString& OutMessage)
{
	using namespace EvsEventPieImpl;
	if (!GEditor)
	{
		OutMessage = TEXT("流せません：エディターがありません");
		return false;
	}
	if (GSession.IsValid() || GEditor->PlayWorld || GEditor->IsPlaySessionInProgress())
	{
		OutMessage = TEXT("流せません：試しの場がもう動いています。閉じてから押してください");
		return false;
	}
	GSession = MakeUnique<FSession>();
	GSession->Trial = Trial;
	GSession->OnStatus = MoveTemp(OnStatus);
	GSession->WaitBegin = FPlatformTime::Seconds();
	GSession->Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateStatic(&EvsEventPieImpl::Tick));
	GSession->EndPie = FEditorDelegates::EndPIE.AddLambda([](bool) { Close(TEXT("試しの場が閉じました"), false); });

	FRequestPlaySessionParams Params;
	Params.WorldType = EPlaySessionWorldType::PlayInEditor;
	ULevelEditorPlaySettings* PlaySettings = DuplicateObject(GetDefault<ULevelEditorPlaySettings>(), GetTransientPackage());
	PlaySettings->NewWindowWidth = 1600;	// 【仮】
	PlaySettings->NewWindowHeight = 900;
	Params.EditorPlaySettings = PlaySettings;
	// DestinationSlateViewport を指定しないので、新しい窓で始まる（編集画面を隠さない）。
	GEditor->RequestPlaySession(Params);
	OutMessage = FString::Printf(TEXT("試しの場を始めています（イベント %s）"), *Trial.Event.Id.ToString());
	return true;
}

void EvsEventPie::Stop()
{
	EvsEventPieImpl::Close(TEXT("試しの場を閉じました"), true);
}
