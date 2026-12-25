#include "Modules/ModuleManager.h"
#include "Misc/CoreDelegates.h"
#include "EvsWorldEditorSubsystem.h"
#include "EvsWorldPanel.h"
#include "EvsEventCook.h"
#include "EvsEventPanel.h"
#include "EvsEventWatch.h"
#include "EvsWorldEdit.h"
#include "Editor.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/Views/STableRow.h"
#include "WorkspaceMenuStructure.h"
#include "WorkspaceMenuStructureModule.h"

#define LOCTEXT_NAMESPACE "EvsWorldEditor"

namespace
{
	const FName EvsWorldTabName(TEXT("EvsWorldPanel"));
	const FName EvsEventTabName(TEXT("EvsEventPanel"));
}

class FEvsWorldEditorModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		EvsEventCook::Start();	// 書き出しは画面なしで動くので、タブの登録とは別に、ここでつなぐ
		// 読み込みは Default の時期（画面なしの入口 UEvsWorldCommandlet を、コマンドレットを探す前に見つけられるように。DEC-157）。
		// タブの登録は、エンジンの起動が終わってから行う（前は PostEngineInit の時期に読み込んで、すぐ登録していた）。
		if (GEngine && GEngine->IsInitialized())
		{
			RegisterTab();
		}
		else
		{
			PostEngineInitHandle = FCoreDelegates::GetOnPostEngineInit().AddRaw(this, &FEvsWorldEditorModule::RegisterTab);
		}
	}

	void RegisterTab()
	{
		// 画面なしの実行（コマンドレット・自動試験）では、タブを登録しない。
		if (bTabRegistered || IsRunningCommandlet() || !FSlateApplication::IsInitialized())
		{
			return;
		}
		FGlobalTabmanager::Get()->RegisterNomadTabSpawner(EvsWorldTabName, FOnSpawnTab::CreateLambda([](const FSpawnTabArgs&)
		{
			return SNew(SDockTab)
				.TabRole(ETabRole::NomadTab)
				// 未保存の変更があれば題名に * を付ける（05「保存と読み込み」。DEC-166）。
				.Label_Lambda([]()
				{
					const UEvsWorldEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UEvsWorldEditorSubsystem>() : nullptr;
					return FText::FromString(Subsystem && Subsystem->IsDirty() ? TEXT("EVS ワールド *") : TEXT("EVS ワールド"));
				})
				[
					SNew(SEvsWorldPanel)
				];
		}))
		.SetDisplayName(LOCTEXT("TabTitle", "EVS ワールド"))
		.SetTooltipText(LOCTEXT("TabTooltip", "ELVATON SAGA のレベルエディター（マップの意味データの編集）"))
		.SetGroup(WorkspaceMenu::GetMenuStructure().GetLevelEditorCategory());
		// イベントの編集画面（DEC-291 の 4 節）。保存していない直しがあれば題名に * を付ける。
		FGlobalTabmanager::Get()->RegisterNomadTabSpawner(EvsEventTabName, FOnSpawnTab::CreateLambda([](const FSpawnTabArgs&)
		{
			TSharedRef<SEvsEventPanel> Panel = SNew(SEvsEventPanel);
			TWeakPtr<SEvsEventPanel> Weak = Panel;
			EvsEventWatch::SetPanel(Weak);
			return SNew(SDockTab)
				.TabRole(ETabRole::NomadTab)
				.Label_Lambda([Weak]()
				{
					const TSharedPtr<SEvsEventPanel> Pinned = Weak.Pin();
					return FText::FromString(Pinned.IsValid() && Pinned->GetModel().HasDirty() ? TEXT("EVS イベント *") : TEXT("EVS イベント"));
				})
				[
					Panel
				];
		}))
		.SetDisplayName(LOCTEXT("EventTabTitle", "EVS イベント"))
		.SetTooltipText(LOCTEXT("EventTabTooltip", "ELVATON SAGA のイベントと会話の編集画面（GameData/events の JSON を直す）"))
		.SetGroup(WorkspaceMenu::GetMenuStructure().GetLevelEditorCategory());
		bTabRegistered = true;
		EvsEventWatch::Start();
	}

	virtual void ShutdownModule() override
	{
		FCoreDelegates::GetOnPostEngineInit().Remove(PostEngineInitHandle);
		EvsEventWatch::Stop();
		EvsEventCook::Stop();
		if (bTabRegistered && FSlateApplication::IsInitialized())
		{
			FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(EvsWorldTabName);
			FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(EvsEventTabName);
		}
	}

private:
	bool bTabRegistered = false;
	FDelegateHandle PostEngineInitHandle;
};

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FEvsWorldEditorModule, EvsWorldEditor);
