#include "EvsHudWidget.h"
#include "EvsGameFramework.h"
#include "EvsGameSubsystems.h"
#include "EvsGameRules.h"
#include "EvsBattleSubsystem.h"
#include "EvsUnitSubsystem.h"
#include "Algo/Reverse.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	FSlateFontInfo HudFont(int32 Size)
	{
		return FCoreStyle::GetDefaultFontStyle("Regular", Size);
	}

	const TCHAR* OrderName(EEvsPartyOrder Order)
	{
		switch (Order)
		{
		case EEvsPartyOrder::Attack: return TEXT("攻撃");
		case EEvsPartyOrder::Hold: return TEXT("待機");
		case EEvsPartyOrder::Follow:
		default: return TEXT("追従");
		}
	}
}

void SEvsHudWidget::Construct(const FArguments& InArgs)
{
	OwnerHud = InArgs._OwnerHud;
	const FLinearColor Panel(0.f, 0.f, 0.f, 0.55f);

	auto MakePanel = [&Panel](TSharedRef<SWidget> Content)
	{
		return SNew(SBorder)
			.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
			.BorderBackgroundColor(Panel)
			.Padding(10.f)
			[
				Content
			];
	};

	ChildSlot
	[
		SNew(SOverlay)
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(16.f)
		[
			MakePanel(
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(STextBlock).Font(HudFont(16)).ColorAndOpacity(FLinearColor::White)
					.Text(this, &SEvsHudWidget::GetStatusText)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 8.f, 0.f, 0.f)
				[
					SNew(STextBlock).Font(HudFont(14)).ColorAndOpacity(FLinearColor(1.f, 0.9f, 0.5f))
					.Text(this, &SEvsHudWidget::GetQuestText)
				])
		]
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Bottom).Padding(16.f)
		[
			MakePanel(
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(STextBlock).Font(HudFont(13)).ColorAndOpacity(FLinearColor(0.8f, 0.95f, 1.f))
					.Text(this, &SEvsHudWidget::GetNoticeText)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 8.f, 0.f, 0.f)
				[
					SNew(STextBlock).Font(HudFont(11)).ColorAndOpacity(FLinearColor(0.75f, 0.75f, 0.75f))
					.Text(FText::FromString(TEXT("WASD 移動 / マウス 視点 / ホイール 寄り引き / 左クリック・スペース 攻撃 / E 調べる / Q 回復薬\n1 追従 / 2 攻撃 / 3 待機 / P 一時停止 / I 持ち物 / F5 保存 / F9 読み込み")))
				])
		]
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(16.f)
		[
			SNew(SBorder)
			.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
			.BorderBackgroundColor(Panel)
			.Padding(10.f)
			.Visibility(this, &SEvsHudWidget::GetInventoryVisibility)
			[
				SNew(STextBlock).Font(HudFont(14)).ColorAndOpacity(FLinearColor::White)
				.Text(this, &SEvsHudWidget::GetInventoryText)
			]
		]
	];
}

FText SEvsHudWidget::GetStatusText() const
{
	const AEvsHUD* Hud = OwnerHud.Get();
	UWorld* World = Hud ? Hud->GetWorld() : nullptr;
	UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
	if (!GameInstance)
	{
		return FText::GetEmpty();
	}
	const UEvsUnitSubsystem* Units = World->GetSubsystem<UEvsUnitSubsystem>();
	const UEvsBattleSubsystem* Battle = World->GetSubsystem<UEvsBattleSubsystem>();
	const UEvsPartySubsystem* Party = GameInstance->GetSubsystem<UEvsPartySubsystem>();
	const UEvsInventorySubsystem* Inventory = GameInstance->GetSubsystem<UEvsInventorySubsystem>();
	if (!Units || !Battle || !Party || !Inventory)
	{
		return FText::GetEmpty();
	}

	float Hp = 0.f;
	float MaxHp = 0.f;
	Units->GetUnitHealth(Units->GetLeaderUnitId(), Hp, MaxHp);
	const FEvsPartyMember* Protagonist = EvsParty::FindProtagonist(Party->GetRoster());
	const FEvsPartyRoster& Roster = Party->GetRoster();
	const int32 Companions = FMath::Max(0, Roster.Members.Num() - 1);
	const int32 Down = EvsParty::CountByState(Roster, EEvsMemberState::Down);

	const TCHAR* State = Battle->IsPaused() ? TEXT("一時停止") : (Battle->IsInBattle() ? TEXT("戦闘中") : TEXT("探索中"));
	const FString Text = FString::Printf(
		TEXT("%s  Lv %d   体力 %d / %d\n仲間 %d 人（戦闘不能 %d）   近くの敵 %d\n状態：%s   号令：%s   所持金 %d"),
		Protagonist ? *Protagonist->Name : TEXT("主人公"),
		Protagonist ? Protagonist->Level : 1,
		FMath::CeilToInt32(Hp), FMath::CeilToInt32(MaxHp),
		Companions, Down, Battle->GetNearbyEnemyCount(),
		State, OrderName(Units->GetPartyOrder()), Inventory->GetState().Gold);
	return FText::FromString(Text);
}

FText SEvsHudWidget::GetQuestText() const
{
	const AEvsHUD* Hud = OwnerHud.Get();
	UWorld* World = Hud ? Hud->GetWorld() : nullptr;
	UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
	const UEvsQuestSubsystem* Quest = GameInstance ? GameInstance->GetSubsystem<UEvsQuestSubsystem>() : nullptr;
	const UEvsMasterDataSubsystem* Master = GameInstance ? GameInstance->GetSubsystem<UEvsMasterDataSubsystem>() : nullptr;
	if (!Quest || !Master)
	{
		return FText::GetEmpty();
	}
	FString Text;
	for (const FEvsQuestProgress& Progress : Quest->GetLog().Quests)
	{
		const FEvsQuestDef* Def = Master->Get().FindQuest(Progress.Id);
		if (!Def || Progress.State == EEvsQuestState::Inactive)
		{
			continue;
		}
		if (!Text.IsEmpty())
		{
			Text += TEXT("\n");
		}
		if (Progress.State == EEvsQuestState::Active)
		{
			Text += FString::Printf(TEXT("クエスト：%s  %d / %d"), *Def->Title, Progress.Count, Def->TargetCount);
		}
		else
		{
			Text += FString::Printf(TEXT("クエスト：%s  達成"), *Def->Title);
		}
	}
	return FText::FromString(Text);
}

FText SEvsHudWidget::GetNoticeText() const
{
	const AEvsHUD* Hud = OwnerHud.Get();
	UWorld* World = Hud ? Hud->GetWorld() : nullptr;
	UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
	const UEvsNoticeSubsystem* Notice = GameInstance ? GameInstance->GetSubsystem<UEvsNoticeSubsystem>() : nullptr;
	if (!Notice)
	{
		return FText::GetEmpty();
	}
	TArray<FString> Messages;
	Notice->GetRecent(5, Messages);
	Algo::Reverse(Messages);	// 新しいものを下に出す
	return FText::FromString(FString::Join(Messages, TEXT("\n")));
}

FText SEvsHudWidget::GetInventoryText() const
{
	const AEvsHUD* Hud = OwnerHud.Get();
	UWorld* World = Hud ? Hud->GetWorld() : nullptr;
	UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
	const UEvsInventorySubsystem* Inventory = GameInstance ? GameInstance->GetSubsystem<UEvsInventorySubsystem>() : nullptr;
	const UEvsMasterDataSubsystem* Master = GameInstance ? GameInstance->GetSubsystem<UEvsMasterDataSubsystem>() : nullptr;
	if (!Inventory || !Master)
	{
		return FText::GetEmpty();
	}
	FString Text = TEXT("持ち物");
	// 表示の順を、マスターデータの並び順に固定する。
	bool bAny = false;
	for (const FEvsItemDef& Item : Master->Get().Items)
	{
		const int32 Count = Inventory->GetCount(Item.Id);
		if (Count > 0)
		{
			Text += FString::Printf(TEXT("\n%s × %d"), *Item.Name, Count);
			bAny = true;
		}
	}
	if (!bAny)
	{
		Text += TEXT("\n（何も持っていない）");
	}
	return FText::FromString(Text);
}

EVisibility SEvsHudWidget::GetInventoryVisibility() const
{
	const AEvsHUD* Hud = OwnerHud.Get();
	return (Hud && Hud->IsInventoryVisible()) ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
}
