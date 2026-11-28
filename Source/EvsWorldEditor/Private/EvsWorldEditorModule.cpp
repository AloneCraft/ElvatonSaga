#include "Modules/ModuleManager.h"
#include "EvsWorldEditorSubsystem.h"
#include "EvsWorldPanel.h"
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
}

class FEvsWorldEditorModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		// 画面なしの実行（コマンドレット・自動試験）では、タブを登録しない。
		if (IsRunningCommandlet() || !FSlateApplication::IsInitialized())
		{
			return;
		}
		FGlobalTabmanager::Get()->RegisterNomadTabSpawner(EvsWorldTabName, FOnSpawnTab::CreateLambda([](const FSpawnTabArgs&)
		{
			return SNew(SDockTab)
				.TabRole(ETabRole::NomadTab)
				[
					SNew(SEvsWorldPanel)
				];
		}))
		.SetDisplayName(LOCTEXT("TabTitle", "EVS ワールド"))
		.SetTooltipText(LOCTEXT("TabTooltip", "ELVATON SAGA のレベルエディター（マップの意味データの編集）"))
		.SetGroup(WorkspaceMenu::GetMenuStructure().GetLevelEditorCategory());
		bTabRegistered = true;
	}

	virtual void ShutdownModule() override
	{
		if (bTabRegistered && FSlateApplication::IsInitialized())
		{
			FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(EvsWorldTabName);
		}
	}

private:
	bool bTabRegistered = false;
};

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FEvsWorldEditorModule, EvsWorldEditor);
