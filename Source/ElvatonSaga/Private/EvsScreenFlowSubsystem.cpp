#include "EvsScreenFlowSubsystem.h"
#include "EvsBattleSubsystem.h"
#include "EvsGameFramework.h"
#include "EvsGameSubsystems.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"

void UEvsScreenFlowSubsystem::EnterTitle()
{
	State.Screen = EEvsScreen::Title;
	State.Tab = EEvsMenuTab::Party;
	HoldGame();
}

void UEvsScreenFlowSubsystem::EnterGameOver()
{
	bGameOver = true;
	EnterTitle();
}

bool UEvsScreenFlowSubsystem::StartNewGame()
{
	if (!EvsScreenFlow::StartNew(State))
	{
		return false;
	}
	if (bGameOver)
	{
		// ゲームオーバーの後の「はじめから」は、状態をすべて最初に戻す（DEC-179）。
		// ゲームの最初の「はじめから」は、もともと最初の状態なので何もしない。
		bGameOver = false;
		if (AEvsGameMode* GameMode = GetWorld()->GetAuthGameMode<AEvsGameMode>())
		{
			GameMode->ResetForNewGame();
		}
	}
	ReleaseGame();
	return true;
}

bool UEvsScreenFlowSubsystem::CanContinue() const
{
	const UGameInstance* GameInstance = GetWorld() ? GetWorld()->GetGameInstance() : nullptr;
	const UEvsSaveSubsystem* Save = GameInstance ? GameInstance->GetSubsystem<UEvsSaveSubsystem>() : nullptr;
	return Save && EvsScreenFlow::CanContinue(State, Save->DoesSlotExist(AEvsGameMode::GetDefaultSaveSlot()));
}

bool UEvsScreenFlowSubsystem::ContinueGame(FString& OutMessage)
{
	if (!CanContinue())
	{
		OutMessage = TEXT("つづきから始められる保存がありません");
		return false;
	}
	AEvsGameMode* GameMode = GetWorld()->GetAuthGameMode<AEvsGameMode>();
	if (!GameMode || !GameMode->LoadFromDefaultSlot(OutMessage))
	{
		return false;
	}
	EvsScreenFlow::Continue(State, true);
	bGameOver = false;	// 読み込むと主人公と人物を出し直す
	ReleaseGame();
	return true;
}

bool UEvsScreenFlowSubsystem::OpenMenu(EEvsMenuTab Tab)
{
	if (!EvsScreenFlow::OpenMenu(State, Tab))
	{
		return false;
	}
	HoldGame();
	return true;
}

bool UEvsScreenFlowSubsystem::CloseMenu()
{
	if (!EvsScreenFlow::CloseMenu(State))
	{
		return false;
	}
	ReleaseGame();
	return true;
}

void UEvsScreenFlowSubsystem::ToggleMenu(EEvsMenuTab Tab)
{
	if (State.Screen == EEvsScreen::Menu)
	{
		if (State.Tab == Tab)
		{
			CloseMenu();
		}
		else
		{
			State.Tab = Tab;
		}
		return;
	}
	OpenMenu(Tab);
}

bool UEvsScreenFlowSubsystem::OpenShop(FName ShopId)
{
	if (!EvsScreenFlow::OpenShop(State, ShopId))
	{
		return false;
	}
	if (UEvsBattleSubsystem* Battle = GetWorld() ? GetWorld()->GetSubsystem<UEvsBattleSubsystem>() : nullptr)
	{
		Battle->CloseCommand();
	}
	HoldGame();
	return true;
}

bool UEvsScreenFlowSubsystem::CloseShop()
{
	if (!EvsScreenFlow::CloseShop(State))
	{
		return false;
	}
	ReleaseGame();
	return true;
}

bool UEvsScreenFlowSubsystem::OpenQuestOffer(FName QuestId)
{
	if (!EvsScreenFlow::OpenQuestOffer(State, QuestId))
	{
		return false;
	}
	if (UEvsBattleSubsystem* Battle = GetWorld() ? GetWorld()->GetSubsystem<UEvsBattleSubsystem>() : nullptr)
	{
		Battle->CloseCommand();
	}
	HoldGame();
	return true;
}

bool UEvsScreenFlowSubsystem::CloseQuestOffer()
{
	if (!EvsScreenFlow::CloseQuestOffer(State))
	{
		return false;
	}
	ReleaseGame();
	return true;
}

bool UEvsScreenFlowSubsystem::CycleTab(int32 Direction)
{
	return EvsScreenFlow::CycleTab(State, Direction);
}

void UEvsScreenFlowSubsystem::HoldGame()
{
	if (bHolding)
	{
		return;
	}
	UEvsBattleSubsystem* Battle = GetWorld() ? GetWorld()->GetSubsystem<UEvsBattleSubsystem>() : nullptr;
	bWasPausedBeforeHold = Battle && Battle->IsPaused();
	if (Battle)
	{
		Battle->SetPaused(true);
	}
	bHolding = true;
}

void UEvsScreenFlowSubsystem::ReleaseGame()
{
	if (!bHolding)
	{
		return;
	}
	if (UEvsBattleSubsystem* Battle = GetWorld() ? GetWorld()->GetSubsystem<UEvsBattleSubsystem>() : nullptr)
	{
		Battle->SetPaused(bWasPausedBeforeHold);
	}
	bHolding = false;
}
