#include "Modules/ModuleManager.h"
#include "EvsWorldEditorSubsystem.h"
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

	struct FEvsPanelItem
	{
		FString Id;
		FString TownId;
		FString Label;
		bool bTown = false;
		bool bRoad = false;
	};

	const TCHAR* BuildingTypeName(EEvsBuildingType Type)
	{
		switch (Type)
		{
		case EEvsBuildingType::Shop: return TEXT("店");
		case EEvsBuildingType::Inn: return TEXT("宿");
		case EEvsBuildingType::Temple: return TEXT("神殿");
		case EEvsBuildingType::Hall: return TEXT("館");
		case EEvsBuildingType::House:
		default: return TEXT("民家");
		}
	}
}

// 【暫定】レベルエディターの専用タブ（実装仕様 M1_レベルエディター/05）。
// いまあるのは、開く・保存・建物を足す・5m ずつ動かす・消す・一覧、だけである。
// 正式には、ビューポートの取っ手で動かし、検査結果と修正候補を表示する。
class SEvsWorldPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SEvsWorldPanel) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs)
	{
		if (UEvsWorldEditorSubsystem* Subsystem = GetSubsystem())
		{
			ChangedHandle = Subsystem->OnDocChanged.AddSP(this, &SEvsWorldPanel::RefreshList);
		}

		auto Button = [this](const FText& Label, FOnClicked OnClicked)
		{
			return SNew(SButton).Text(Label).OnClicked(OnClicked);
		};
		auto AddButton = [this](EEvsBuildingType Type)
		{
			return SNew(SButton)
				.Text(FText::FromString(FString::Printf(TEXT("%sを足す"), BuildingTypeName(Type))))
				.OnClicked_Lambda([this, Type]() { return OnAddBuilding(Type); });
		};
		auto MoveButton = [this](const TCHAR* Label, double DX, double DY)
		{
			return SNew(SButton)
				.Text(FText::FromString(Label))
				.OnClicked_Lambda([this, DX, DY]() { return OnMoveSelected(DX, DY); });
		};

		ChildSlot
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(4.f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 6.f, 0.f)
				[
					SNew(STextBlock).Text(LOCTEXT("WorldIdLabel", "世界ID"))
				]
				+ SHorizontalBox::Slot().FillWidth(1.f)
				[
					SAssignNew(WorldIdBox, SEditableTextBox).Text(FText::FromString(TEXT("T1")))
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(4.f, 0.f)[ Button(LOCTEXT("Open", "開く"), FOnClicked::CreateSP(this, &SEvsWorldPanel::OnOpen)) ]
				+ SHorizontalBox::Slot().AutoWidth().Padding(4.f, 0.f)[ Button(LOCTEXT("Save", "保存"), FOnClicked::CreateSP(this, &SEvsWorldPanel::OnSave)) ]
				+ SHorizontalBox::Slot().AutoWidth().Padding(4.f, 0.f)[ Button(LOCTEXT("Apply", "生成して反映"), FOnClicked::CreateSP(this, &SEvsWorldPanel::OnSync)) ]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(4.f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 4.f, 0.f)[ AddButton(EEvsBuildingType::House) ]
				+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 4.f, 0.f)[ AddButton(EEvsBuildingType::Shop) ]
				+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 4.f, 0.f)[ AddButton(EEvsBuildingType::Inn) ]
				+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 4.f, 0.f)[ AddButton(EEvsBuildingType::Temple) ]
				+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 4.f, 0.f)[ AddButton(EEvsBuildingType::Hall) ]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(4.f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 4.f, 0.f)[ MoveButton(TEXT("北へ（町 50m・建物 5m）"), 5.0, 0.0) ]
				+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 4.f, 0.f)[ MoveButton(TEXT("南へ（町 50m・建物 5m）"), -5.0, 0.0) ]
				+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 4.f, 0.f)[ MoveButton(TEXT("東へ（町 50m・建物 5m）"), 0.0, 5.0) ]
				+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 4.f, 0.f)[ MoveButton(TEXT("西へ（町 50m・建物 5m）"), 0.0, -5.0) ]
				+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 4.f, 0.f)[ Button(LOCTEXT("Remove", "選んだ建物を消す"), FOnClicked::CreateSP(this, &SEvsWorldPanel::OnRemoveSelected)) ]
			]
			+ SVerticalBox::Slot().FillHeight(1.f).Padding(4.f)
			[
				SAssignNew(ListView, SListView<TSharedPtr<FEvsPanelItem>>)
				.ListItemsSource(&Items)
				.SelectionMode(ESelectionMode::Single)
				.OnGenerateRow(this, &SEvsWorldPanel::OnGenerateRow)
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(4.f)
			[
				SAssignNew(StatusText, STextBlock)
				.AutoWrapText(true)
				.Text(LOCTEXT("Initial", "世界ID を入れて「開く」を押してください。開くと地形・街路・街道・建物を生成して反映します（数秒〜十数秒）。【形だけ】検査・取り消し・川・橋・植生はまだありません。"))
			]
		];
		RefreshList();
	}

	virtual ~SEvsWorldPanel() override
	{
		if (GEditor)
		{
			if (UEvsWorldEditorSubsystem* Subsystem = GEditor->GetEditorSubsystem<UEvsWorldEditorSubsystem>())
			{
				Subsystem->OnDocChanged.Remove(ChangedHandle);
			}
		}
	}

private:
	static UEvsWorldEditorSubsystem* GetSubsystem()
	{
		return GEditor ? GEditor->GetEditorSubsystem<UEvsWorldEditorSubsystem>() : nullptr;
	}

	void SetStatus(const FString& Message)
	{
		if (StatusText.IsValid())
		{
			StatusText->SetText(FText::FromString(Message));
		}
	}

	void RefreshList()
	{
		// 作り直す前に、選んでいた行を覚えておく。
		FString SelectedId;
		if (ListView.IsValid() && ListView->GetNumItemsSelected() > 0)
		{
			SelectedId = ListView->GetSelectedItems()[0]->Id;
		}
		Items.Reset();
		const UEvsWorldEditorSubsystem* Subsystem = GetSubsystem();
		if (Subsystem && Subsystem->IsOpen())
		{
			for (const FEvsTownDef& Town : Subsystem->GetDoc().Towns)
			{
				TSharedPtr<FEvsPanelItem> TownItem = MakeShared<FEvsPanelItem>();
				TownItem->Id = Town.Id;
				TownItem->TownId = Town.Id;
				TownItem->bTown = true;
				TownItem->Label = FString::Printf(TEXT("町 %s（%s）半径 %.0fm・建物 %d 棟"), *Town.Name, *Town.Id, Town.RadiusM, Town.Buildings.Num());
				Items.Add(TownItem);
				for (const FEvsBuildingDef& Building : Town.Buildings)
				{
					TSharedPtr<FEvsPanelItem> Item = MakeShared<FEvsPanelItem>();
					Item->Id = Building.Id;
					Item->TownId = Town.Id;
					Item->Label = FString::Printf(TEXT("　　%s %s  町座標 (%.1f, %.1f)"), BuildingTypeName(Building.Type), *Building.Id, Building.LocalPos.X, Building.LocalPos.Y);
					Items.Add(Item);
				}
			}
			for (const FEvsConnectionDef& Connection : Subsystem->GetDoc().Roads.Connections)
			{
				const FEvsTownDef* From = Subsystem->GetDoc().FindTown(Connection.FromTown);
				const FEvsTownDef* To = Subsystem->GetDoc().FindTown(Connection.ToTown);
				TSharedPtr<FEvsPanelItem> Item = MakeShared<FEvsPanelItem>();
				Item->Id = Connection.Id;
				Item->bRoad = true;
				Item->Label = FString::Printf(TEXT("街道 %s：%s → %s  幅 %.0fm"), *Connection.Id,
					From ? *From->Name : *Connection.FromTown, To ? *To->Name : *Connection.ToTown, Connection.WidthM);
				Items.Add(Item);
			}
		}
		if (ListView.IsValid())
		{
			ListView->RequestListRefresh();
			for (const TSharedPtr<FEvsPanelItem>& Item : Items)
			{
				if (Item->Id == SelectedId)
				{
					ListView->SetSelection(Item);
					break;
				}
			}
		}
	}

	TSharedRef<ITableRow> OnGenerateRow(TSharedPtr<FEvsPanelItem> Item, const TSharedRef<STableViewBase>& Owner)
	{
		return SNew(STableRow<TSharedPtr<FEvsPanelItem>>, Owner)
			[
				SNew(STextBlock).Text(FText::FromString(Item->Label))
			];
	}

	// 生成して反映し、結果を表示する。Prefix は直前の操作の説明。
	void ApplyAndReport(const FString& Prefix)
	{
		UEvsWorldEditorSubsystem* Subsystem = GetSubsystem();
		if (!Subsystem)
		{
			return;
		}
		const FEvsApplyResult Result = Subsystem->ApplyToLevel();
		if (!Result.bOk)
		{
			SetStatus(Prefix + TEXT("。反映できません：") + Result.Error);
			return;
		}
		FString Message = FString::Printf(TEXT("%s。反映しました：街路 %d・街道 %d・建物 %d（%.1f 秒）"), *Prefix, Result.Streets, Result.Highways, Result.Buildings,
			Result.HeightSeconds + Result.MergeSeconds + Result.ActorSeconds);
		if (Result.Unplaced > 0)
		{
			Message += FString::Printf(TEXT("。町に置ききれなかった建物 %d 棟（検査は未実装）"), Result.Unplaced);
		}
		SetStatus(Message);
	}

	TSharedPtr<FEvsPanelItem> GetSelected() const
	{
		return (ListView.IsValid() && ListView->GetNumItemsSelected() > 0) ? ListView->GetSelectedItems()[0] : nullptr;
	}

	FReply OnOpen()
	{
		UEvsWorldEditorSubsystem* Subsystem = GetSubsystem();
		if (!Subsystem)
		{
			return FReply::Handled();
		}
		TArray<FString> Errors;
		const FString WorldId = WorldIdBox->GetText().ToString().TrimStartAndEnd();
		if (Subsystem->OpenWorld(WorldId, Errors))
		{
			ApplyAndReport(FString::Printf(TEXT("世界 %s を開きました"), *WorldId));
		}
		else
		{
			SetStatus(TEXT("開けません：") + FString::Join(Errors, TEXT(" / ")));
		}
		return FReply::Handled();
	}

	FReply OnSave()
	{
		UEvsWorldEditorSubsystem* Subsystem = GetSubsystem();
		TArray<FString> Errors;
		if (Subsystem && Subsystem->SaveWorld(Errors))
		{
			SetStatus(TEXT("保存しました"));
		}
		else
		{
			SetStatus(TEXT("保存できません：") + FString::Join(Errors, TEXT(" / ")));
		}
		return FReply::Handled();
	}

	FReply OnSync()
	{
		ApplyAndReport(TEXT("生成し直しました"));
		return FReply::Handled();
	}

	FReply OnAddBuilding(EEvsBuildingType Type)
	{
		UEvsWorldEditorSubsystem* Subsystem = GetSubsystem();
		const TSharedPtr<FEvsPanelItem> Selected = GetSelected();
		if (!Subsystem || !Selected.IsValid())
		{
			SetStatus(TEXT("一覧で、建物を足す町（またはその町の建物）を選んでください"));
			return FReply::Handled();
		}
		FString NewId;
		FString Error;
		if (Subsystem->AddBuildingAtFreeSpot(Selected->TownId, Type, NewId, Error))
		{
			ApplyAndReport(FString::Printf(TEXT("%s %s を足しました（未保存）"), BuildingTypeName(Type), *NewId));
		}
		else
		{
			SetStatus(TEXT("足せません：") + Error);
		}
		return FReply::Handled();
	}

	FReply OnMoveSelected(double DX, double DY)
	{
		UEvsWorldEditorSubsystem* Subsystem = GetSubsystem();
		const TSharedPtr<FEvsPanelItem> Selected = GetSelected();
		if (!Subsystem || !Selected.IsValid())
		{
			SetStatus(TEXT("一覧で、動かす町か建物を選んでください"));
			return FReply::Handled();
		}
		FString Error;
		bool bOk = false;
		if (Selected->bRoad)
		{
			Error = TEXT("街道は動かせません（町を動かすと付き直ります）");
		}
		else if (Selected->bTown)
		{
			// 町は 50m ずつ動かす（建物の 10 倍）。
			if (const FEvsTownDef* Town = Subsystem->GetDoc().FindTown(Selected->Id))
			{
				bOk = Subsystem->MoveTown(Selected->Id, Town->Center + FVector2D(DX, DY) * 10.0, Error);
			}
		}
		else
		{
			FEvsWorldDoc Copy = Subsystem->GetDoc();
			if (const FEvsBuildingDef* Building = Copy.FindBuilding(Selected->Id))
			{
				bOk = Subsystem->MoveBuilding(Selected->Id, Building->LocalPos + FVector2D(DX, DY), Building->LocalYawDeg, Error);
			}
		}
		if (bOk)
		{
			ApplyAndReport(FString::Printf(TEXT("%s を動かしました（未保存）"), *Selected->Id));
		}
		else
		{
			SetStatus(TEXT("動かせません：") + Error);
		}
		return FReply::Handled();
	}

	FReply OnRemoveSelected()
	{
		UEvsWorldEditorSubsystem* Subsystem = GetSubsystem();
		const TSharedPtr<FEvsPanelItem> Selected = GetSelected();
		if (!Subsystem || !Selected.IsValid() || Selected->bTown || Selected->bRoad)
		{
			SetStatus(TEXT("一覧で、消す建物を選んでください（町と街道はまだ消せません。自動で並べた建物は一覧に出ません）"));
			return FReply::Handled();
		}
		FString Error;
		if (Subsystem->RemoveBuilding(Selected->Id, Error))
		{
			ApplyAndReport(FString::Printf(TEXT("%s を消しました（未保存）"), *Selected->Id));
		}
		else
		{
			SetStatus(TEXT("消せません：") + Error);
		}
		return FReply::Handled();
	}

	TArray<TSharedPtr<FEvsPanelItem>> Items;
	TSharedPtr<SListView<TSharedPtr<FEvsPanelItem>>> ListView;
	TSharedPtr<SEditableTextBox> WorldIdBox;
	TSharedPtr<STextBlock> StatusText;
	FDelegateHandle ChangedHandle;
};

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
