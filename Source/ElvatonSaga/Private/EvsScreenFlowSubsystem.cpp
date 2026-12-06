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
	if (bGameOver || bReturnedToTitle)
	{
		// ゲームオーバーの後と、メニューから題名へ戻った後の「はじめから」は、状態をすべて最初に戻す（DEC-179・DEC-186）。
		// ゲームの最初の「はじめから」は、もともと最初の状態なので何もしない。
		bGameOver = false;
		bReturnedToTitle = false;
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
	return Save && EvsScreenFlow::CanContinue(State, Save->AnySlotExists());
}

bool UEvsScreenFlowSubsystem::ContinueGame(FString& OutMessage)
{
	// 題名の「つづきから」（C）：枠の一覧を開き、Enter で選んだ枠から始める（DEC-186）。
	if (!CanContinue())
	{
		OutMessage = TEXT("つづきから始められる記録がありません");
		return false;
	}
	if (!OpenSaveSlots(true))
	{
		return false;
	}
	OutMessage = TEXT("どこから はじめますか？");
	return true;
}

bool UEvsScreenFlowSubsystem::OpenSaveSlots(bool bLoad)
{
	if (!EvsScreenFlow::OpenSaveSlots(State, bLoad))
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

bool UEvsScreenFlowSubsystem::CloseSaveSlots()
{
	if (!EvsScreenFlow::CloseSaveSlots(State))
	{
		return false;
	}
	if (State.Screen == EEvsScreen::Playing)
	{
		ReleaseGame();
	}
	return true;
}

bool UEvsScreenFlowSubsystem::ContinueFromSlot(int32 Index, FString& OutMessage)
{
	if (State.Screen != EEvsScreen::SaveSlots || !State.bSlotsLoad)
	{
		return false;
	}
	AEvsGameMode* GameMode = GetWorld()->GetAuthGameMode<AEvsGameMode>();
	if (!GameMode || !GameMode->LoadFromSlotIndex(Index, OutMessage))
	{
		return false;	// 読めない枠では、枠の画面のまま（ほかの枠を選べる）
	}
	State.Screen = EEvsScreen::Playing;
	State.SlotCursor = 0;
	bGameOver = false;	// 読み込むと主人公と人物を出し直す
	bReturnedToTitle = false;
	ReleaseGame();
	return true;
}

bool UEvsScreenFlowSubsystem::ReturnToTitle()
{
	if (!EvsScreenFlow::ReturnToTitle(State))
	{
		return false;
	}
	bReturnedToTitle = true;
	HoldGame();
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

bool UEvsScreenFlowSubsystem::OpenFlyTownChoice(int32 Count)
{
	if (!EvsScreenFlow::OpenFlyTownChoice(State, Count))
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

bool UEvsScreenFlowSubsystem::OpenFlight()
{
	if (!EvsScreenFlow::OpenFlight(State))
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

bool UEvsScreenFlowSubsystem::CloseFlight()
{
	if (!EvsScreenFlow::CloseFlight(State))
	{
		return false;
	}
	ReleaseGame();
	return true;
}

bool UEvsScreenFlowSubsystem::OpenGuildMenu(FName GuildId, bool bVault)
{
	if (!EvsScreenFlow::OpenGuildMenu(State, GuildId, bVault))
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

bool UEvsScreenFlowSubsystem::CloseGuildMenu()
{
	if (!EvsScreenFlow::CloseGuildMenu(State))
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
