#pragma once

// レベルエディターの専用タブ「EVS ワールド」の部品。モジュールのタブと、操作の試験（Evs.Editor.Panel.*）の両方から使う。
#include "CoreMinimal.h"
#include "EvsWorldEditorSubsystem.h"
#include "EvsWorldEdit.h"
#include "Editor.h"
#include "Styling/CoreStyle.h"
#include "DesktopPlatformModule.h"
#include "Framework/Application/SlateApplication.h"
#include "IDesktopPlatform.h"
#include "Misc/Paths.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/Views/STableRow.h"

#define LOCTEXT_NAMESPACE "EvsWorldEditor"

namespace EvsWorldPanelDetail
{
	struct FEvsPanelItem
	{
		FString Id;
		FString TownId;
		FString Label;
		bool bTown = false;
		bool bRoad = false;
	};

	inline const TCHAR* BuildingTypeName(EEvsBuildingType Type)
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
using EvsWorldPanelDetail::FEvsPanelItem;
using EvsWorldPanelDetail::BuildingTypeName;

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
		// 世界を開くまでは、開く以外のボタンを押せないようにする（押しても何も起きず、分かりにくいため）。
		auto IsWorldOpen = []()
		{
			const UEvsWorldEditorSubsystem* Subsystem = GetSubsystem();
			return Subsystem && Subsystem->IsOpen();
		};
		auto ButtonWhenOpen = [this, IsWorldOpen](const FText& Label, FOnClicked OnClicked)
		{
			return SNew(SButton).Text(Label).OnClicked(OnClicked).IsEnabled_Lambda(IsWorldOpen);
		};
		auto AddButton = [this, IsWorldOpen](EEvsBuildingType Type)
		{
			return SNew(SButton).IsEnabled_Lambda(IsWorldOpen)
				.Text(FText::FromString(FString::Printf(TEXT("%sを足す"), BuildingTypeName(Type))))
				.OnClicked_Lambda([this, Type]() { return OnAddBuilding(Type); });
		};
		auto MoveButton = [this, IsWorldOpen](const TCHAR* Label, double DX, double DY)
		{
			return SNew(SButton).IsEnabled_Lambda(IsWorldOpen)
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
				// WorldData の下にある世界（T1 に限らない）を一覧から選ぶ。選ぶと世界ID の欄へ入る。
				+ SHorizontalBox::Slot().AutoWidth().Padding(4.f, 0.f)
				[
					SAssignNew(WorldCombo, SComboBox<TSharedPtr<FString>>)
					.OptionsSource(&WorldIdOptions)
					.OnComboBoxOpening_Lambda([this]() { RefreshWorldOptions(); })
					.OnGenerateWidget_Lambda([](TSharedPtr<FString> Option)
					{
						return SNew(STextBlock).Text(FText::FromString(Option.IsValid() ? *Option : FString()));
					})
					.OnSelectionChanged_Lambda([this](TSharedPtr<FString> Option, ESelectInfo::Type)
					{
						if (Option.IsValid() && WorldIdBox.IsValid())
						{
							WorldIdBox->SetText(FText::FromString(*Option));
						}
					})
					[
						SNew(STextBlock).Text(LOCTEXT("PickWorld", "世界を選ぶ"))
					]
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(4.f, 0.f)[ Button(LOCTEXT("Open", "開く"), FOnClicked::CreateSP(this, &SEvsWorldPanel::OnOpen)) ]
				+ SHorizontalBox::Slot().AutoWidth().Padding(4.f, 0.f)[ ButtonWhenOpen(LOCTEXT("Save", "保存"), FOnClicked::CreateSP(this, &SEvsWorldPanel::OnSave)) ]
				+ SHorizontalBox::Slot().AutoWidth().Padding(4.f, 0.f)[ ButtonWhenOpen(LOCTEXT("Apply", "生成して反映"), FOnClicked::CreateSP(this, &SEvsWorldPanel::OnSync)) ]
			]
			// 地図画像から新しい世界を作る（ファイルを選ぶ → WorldData/<新しい世界ID> へ取り込む → 開いて反映）。
			+ SVerticalBox::Slot().AutoHeight().Padding(4.f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 6.f, 0.f)
				[
					SNew(STextBlock).Text(LOCTEXT("NewWorldIdLabel", "新しい世界ID"))
				]
				+ SHorizontalBox::Slot().FillWidth(1.f)
				[
					SAssignNew(NewWorldIdBox, SEditableTextBox).Text(FText::FromString(UEvsWorldEditorSubsystem::SuggestNewWorldId()))
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(4.f, 0.f)[ Button(LOCTEXT("Import", "地図画像を取り込む"), FOnClicked::CreateSP(this, &SEvsWorldPanel::OnImport)) ]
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
				+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 4.f, 0.f)[ MoveButton(TEXT("赤の矢印の向き（X+）へ"), 5.0, 0.0) ]
				+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 4.f, 0.f)[ MoveButton(TEXT("赤の矢印の逆（X−）へ"), -5.0, 0.0) ]
				+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 4.f, 0.f)[ MoveButton(TEXT("緑の矢印の向き（Y+）へ"), 0.0, 5.0) ]
				+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 4.f, 0.f)[ MoveButton(TEXT("緑の矢印の逆（Y−）へ"), 0.0, -5.0) ]
				+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 4.f, 0.f)[ ButtonWhenOpen(LOCTEXT("Remove", "選んだ建物を消す"), FOnClicked::CreateSP(this, &SEvsWorldPanel::OnRemoveSelected)) ]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(4.f)
			[
				SAssignNew(StatusText, STextBlock)
				.ColorAndOpacity(FLinearColor(1.f, 0.9f, 0.5f))
				.AutoWrapText(true)
				.Text(LOCTEXT("Initial", "動かすボタンの向きは、ビューポートの左下の軸の矢印（赤が X、緑が Y）と同じです。町は 50m、建物は 5m ずつ動きます。世界ID を入れるか「世界を選ぶ」で選び、「開く」を押してください（地図画像から新しい世界を作るときは「地図画像を取り込む」）。開くと地形・街路・街道・建物を生成して反映します（数秒〜十数秒）。【形だけ】検査・取り消し・川・橋・植生はまだありません。"))
			]
			+ SVerticalBox::Slot().FillHeight(1.f).Padding(4.f)
			[
				SAssignNew(ListView, SListView<TSharedPtr<FEvsPanelItem>>)
				.ListItemsSource(&Items)
				.SelectionMode(ESelectionMode::Single)
				.OnGenerateRow(this, &SEvsWorldPanel::OnGenerateRow)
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

	// ---- 試験から、人と同じ操作をするための入口（Evs.Editor.Panel.*）----
	void SetWorldIdText(const FString& WorldId) { WorldIdBox->SetText(FText::FromString(WorldId)); }
	FString GetStatusText() const { return StatusText.IsValid() ? StatusText->GetText().ToString() : FString(); }
	FString GetSelectedId() const { const TSharedPtr<FEvsPanelItem> Selected = GetSelected(); return Selected.IsValid() ? Selected->Id : FString(); }
	TArray<FString> GetRowLabels() const { TArray<FString> Labels; for (const TSharedPtr<FEvsPanelItem>& Item : Items) { Labels.Add(Item->Label); } return Labels; }
	bool SelectRow(const FString& Id)
	{
		for (const TSharedPtr<FEvsPanelItem>& Item : Items)
		{
			if (Item->Id == Id)
			{
				ListView->SetSelection(Item);
				return true;
			}
		}
		return false;
	}
	FReply ClickOpen() { return OnOpen(); }
	FReply ClickSave() { return OnSave(); }
	FReply ClickApply() { return OnSync(); }
	FReply ClickAdd(EEvsBuildingType Type) { return OnAddBuilding(Type); }
	FReply ClickMove(double DX, double DY) { return OnMoveSelected(DX, DY); }
	FReply ClickRemove() { return OnRemoveSelected(); }
	void SetNewWorldIdText(const FString& WorldId) { NewWorldIdBox->SetText(FText::FromString(WorldId)); }
	// 「地図画像を取り込む」の、ファイル選択の窓を飛ばした版（試験用）。画像のパスを直接渡す。
	FReply ClickImportFile(const FString& ImagePath) { return ImportFromFile(ImagePath); }
	// 世界の一覧の候補（「世界を選ぶ」に出るもの）。
	TArray<FString> GetWorldOptions() { RefreshWorldOptions(); TArray<FString> Ids; for (const TSharedPtr<FString>& Id : WorldIdOptions) { Ids.Add(*Id); } return Ids; }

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
				int32 Total = 0;
				for (const TPair<FString, int32>& Pair : Town.BuildingQuota)
				{
					Total += Pair.Value;
				}
				TownItem->Label = FString::Printf(TEXT("町 %s（%s）半径 %.0fm・建物 %d 棟（うち手で置いた %d 棟。ほかは自動で並べる）"), *Town.Name, *Town.Id, Town.RadiusM, Total, Town.Buildings.Num());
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

	void RefreshWorldOptions()
	{
		WorldIdOptions.Reset();
		for (const FString& Id : UEvsWorldEditorSubsystem::ListWorldIds())
		{
			WorldIdOptions.Add(MakeShared<FString>(Id));
		}
		if (WorldCombo.IsValid())
		{
			WorldCombo->RefreshOptions();
		}
	}

	// 世界を開いたあとの共通の処理：最初の町を選び、生成して反映する。
	void AfterOpened(const FString& Prefix)
	{
		// 最初の町を選んでおく（選ばないと「足す」「動かす」が使えず、分かりにくいため）。
		if (ListView.IsValid() && Items.Num() > 0)
		{
			ListView->SetSelection(Items[0]);
		}
		ApplyAndReport(Prefix);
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
			AfterOpened(FString::Printf(TEXT("世界 %s を開きました（一覧の町を選んでから、足す・動かすを押す）"), *WorldId));
		}
		else
		{
			SetStatus(TEXT("開けません：") + FString::Join(Errors, TEXT(" / ")));
		}
		return FReply::Handled();
	}

	// 画像のファイルを選ぶ窓を出し、選んだ画像から新しい世界を作る。
	FReply OnImport()
	{
		IDesktopPlatform* Desktop = FDesktopPlatformModule::Get();
		if (!Desktop)
		{
			SetStatus(TEXT("取り込めません：ファイルを選ぶ窓を出せません"));
			return FReply::Handled();
		}
		TArray<FString> Files;
		const void* ParentWindow = FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr);
		const FString DefaultDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData") / TEXT("Sources"));
		if (!Desktop->OpenFileDialog(ParentWindow, TEXT("地図画像（PNG）を選ぶ"), DefaultDir, TEXT(""), TEXT("PNG 画像 (*.png)|*.png"), EFileDialogFlags::None, Files) || Files.Num() == 0)
		{
			SetStatus(TEXT("取り込みをやめました（画像を選びませんでした）"));
			return FReply::Handled();
		}
		return ImportFromFile(Files[0]);
	}

	// 画像のパスと「新しい世界ID」の欄から新しい世界を作り、開いて反映する。同じIDがあれば断る。
	FReply ImportFromFile(const FString& ImagePath)
	{
		UEvsWorldEditorSubsystem* Subsystem = GetSubsystem();
		if (!Subsystem)
		{
			return FReply::Handled();
		}
		FString WorldId = NewWorldIdBox->GetText().ToString().TrimStartAndEnd();
		if (WorldId.IsEmpty())
		{
			WorldId = UEvsWorldEditorSubsystem::SuggestNewWorldId();
			NewWorldIdBox->SetText(FText::FromString(WorldId));
		}
		FString Summary;
		TArray<FString> Errors;
		if (Subsystem->ImportMapImageAsNewWorld(ImagePath, WorldId, Summary, Errors))
		{
			WorldIdBox->SetText(FText::FromString(WorldId));
			NewWorldIdBox->SetText(FText::FromString(UEvsWorldEditorSubsystem::SuggestNewWorldId()));	// 続けて取り込むときの次の番号
			UE_LOG(LogEvsEditor, Display, TEXT("地図画像を取り込みました: %s\n%s"), *WorldId, *Summary);
			AfterOpened(FString::Printf(TEXT("地図画像から世界 %s を作って開きました（町 %d）"), *WorldId, Subsystem->GetDoc().Towns.Num()));
		}
		else
		{
			SetStatus(TEXT("取り込めません：") + FString::Join(Errors, TEXT(" / ")));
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
		if (Subsystem && !Subsystem->IsOpen())
		{
			SetStatus(TEXT("先に世界ID を入れて「開く」を押してください"));
			return FReply::Handled();
		}
		if (!Subsystem || !Selected.IsValid())
		{
			SetStatus(TEXT("一覧で、建物を足す町（またはその町の建物）を選んでください"));
			return FReply::Handled();
		}
		FString NewId;
		FString Error;
		if (Subsystem->AddBuildingAtFreeSpot(Selected->TownId, Type, NewId, Error))
		{
			SelectRow(NewId);	// 続けて「動かす」を押したとき、町ではなく足した建物が動くように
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
		const FString TownId = Selected->TownId;
		if (Subsystem->RemoveBuilding(Selected->Id, Error))
		{
			SelectRow(TownId);	// 消した建物の町を選び、続けて操作できるようにする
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
	TSharedPtr<SEditableTextBox> NewWorldIdBox;
	TSharedPtr<SComboBox<TSharedPtr<FString>>> WorldCombo;
	TArray<TSharedPtr<FString>> WorldIdOptions;
	TSharedPtr<STextBlock> StatusText;
	FDelegateHandle ChangedHandle;
};


#undef LOCTEXT_NAMESPACE
