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

bool UEvsScreenFlowSubsystem::StartNewGame()
{
	if (!EvsScreenFlow::StartNew(State))
	{
		return false;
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
