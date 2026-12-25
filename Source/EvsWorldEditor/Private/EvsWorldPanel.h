#pragma once

// レベルエディターの専用タブ「EVS ワールド」の部品。モジュールのタブと、操作の試験（Evs.Editor.Panel.*）の両方から使う。
#include "CoreMinimal.h"
#include "EvsWorldEditorSubsystem.h"
#include "EvsWorldEdit.h"
#include "EvsWorldEnemies.h"
#include "EvsPaperMapBake.h"
#include "Editor.h"
#include "LevelEditorViewport.h"
#include "Misc/App.h"
#include "Misc/MessageDialog.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "Styling/CoreStyle.h"
#include "DesktopPlatformModule.h"
#include "Framework/Application/SlateApplication.h"
#include "IDesktopPlatform.h"
#include "InputCoreTypes.h"
#include "Misc/Paths.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/Views/STreeView.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Widgets/Views/STableRow.h"

#define LOCTEXT_NAMESPACE "EvsWorldEditor"

namespace EvsWorldPanelDetail
{
	// 一覧の右クリックのメニューの項目（実装仕様 05「一覧の右クリック」。DEC-146）。
	enum class EEvsContextAction : uint8
	{
		AddBuilding,		// 町：民家を足す
		AddTown,			// 町：近くに町を足す
		Remove,				// 町・建物・街道を消す
		Duplicate,			// 建物：複製する
		Focus,				// ここへ視点を移す
		Relayout,			// 町：再レイアウト
		ResetGates,			// 町：門を付け直す
		AddWaypoint,		// 街道：中継点を足す（街道の中ほど）
		RemoveWaypoint,		// 街道：最後の中継点を消す
		ClearBridgeAt,		// 街道：橋の固定を外す
		ToggleWorldFixed,	// 建物：世界固定にする／解除する
	};

	// 一覧（木の形。05「専用タブの構成」。DEC-167）の 1 行。見出し（世界・町・街道と橋・川…）と、要素の行がある。
	struct FEvsPanelItem
	{
		FString Id;			// 要素の ID（見出しは空）
		FString TownId;		// 建物・門の町（町なら自分）
		FString HandleId;	// 取っ手を選ぶ・視点を移すときの ID（門は町の取っ手を使う）
		FString Key;		// 開いた・閉じたを覚えるための鍵（作り直しても同じ）
		FString Label;
		bool bTown = false;
		bool bRoad = false;
		bool bBuilding = false;
		bool bGroup = false;	// 見出し
		bool bOther = false;	// 門・川・山地・森・保護範囲（右クリックは「視点を移す」だけ。動かすのは取っ手か詳細パネル）
		bool bEnemy = false;	// 敵の群れ（動かす・消す・視点を移すができる。取っ手は無い）
		TWeakPtr<FEvsPanelItem> Parent;
		TArray<TSharedPtr<FEvsPanelItem>> Children;
	};

	// 検査結果の一覧の 1 行。誤り・注意・未確認のどれか。
	struct FEvsPanelCheckRow
	{
		FString Text;
		FString TargetId;
		TArray<FString> RelatedIds;
		bool bNotRun = false;
		bool bHasLocation = false;
		FVector2D LocationM = FVector2D::ZeroVector;
	};

	inline const TCHAR* BuildingTypeName(EEvsBuildingType Type)
	{
		switch (Type)
		{
		case EEvsBuildingType::Shop: return TEXT("店");
		case EEvsBuildingType::Inn: return TEXT("宿");
		case EEvsBuildingType::Temple: return TEXT("神殿");
		case EEvsBuildingType::Hall: return TEXT("館");
		case EEvsBuildingType::Castle: return TEXT("城");
		case EEvsBuildingType::GrandStair: return TEXT("大階段");
		case EEvsBuildingType::House:
		default: return TEXT("民家");
		}
	}
}

// レベルエディターの専用タブ（実装仕様 M1_レベルエディター/05）。上から：ボタンの列、一覧（木の形）、検査結果、修正候補と保留案、状態の 1 行。
using EvsWorldPanelDetail::FEvsPanelItem;
using EvsWorldPanelDetail::FEvsPanelCheckRow;
using EvsWorldPanelDetail::BuildingTypeName;
using EvsWorldPanelDetail::EEvsContextAction;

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
			// 取っ手で動かした結果を状態の文と検査の一覧に出す。ビューポートで取っ手を選んだら、一覧の行も選ぶ（22.01.02）。
			HandleEditHandle = Subsystem->OnHandleEdit.AddSP(this, &SEvsWorldPanel::OnHandleEdited);
			NavCheckHandle = Subsystem->OnNavCheckDone.AddSP(this, &SEvsWorldPanel::OnNavCheckDone);
			HandleSelectedHandle = Subsystem->OnHandleSelected.AddLambda([this](const FString& Id) { TGuardValue<bool> Guard(bSyncingSelection, true); SelectRow(Id); });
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
				+ SHorizontalBox::Slot().AutoWidth().Padding(4.f, 0.f)[ ButtonWhenOpen(LOCTEXT("Regenerate", "全再生成"), FOnClicked::CreateSP(this, &SEvsWorldPanel::OnRegenerate)) ]
				+ SHorizontalBox::Slot().AutoWidth().Padding(4.f, 0.f)[ ButtonWhenOpen(LOCTEXT("CheckOnly", "検査だけ実行"), FOnClicked::CreateSP(this, &SEvsWorldPanel::OnCheckOnly)) ]
				+ SHorizontalBox::Slot().AutoWidth().Padding(4.f, 0.f)[ ButtonWhenOpen(LOCTEXT("Passage", "通行検査"), FOnClicked::CreateSP(this, &SEvsWorldPanel::OnPassage)) ]
				+ SHorizontalBox::Slot().AutoWidth().Padding(4.f, 0.f)[ ButtonWhenOpen(LOCTEXT("PassagePie", "通行検査を PIE で見る"), FOnClicked::CreateSP(this, &SEvsWorldPanel::OnPassagePie)) ]
				+ SHorizontalBox::Slot().AutoWidth().Padding(4.f, 0.f)[ ButtonWhenOpen(LOCTEXT("BakePaperMap", "紙の地図を焼く"), FOnClicked::CreateSP(this, &SEvsWorldPanel::OnBakePaperMap)) ]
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
			// 新しい世界（05「新しい世界を作る」）：世界ID は上の「新しい世界ID」を使う。空の世界と、そのレベルを作る。
			+ SVerticalBox::Slot().AutoHeight().Padding(4.f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 6.f, 0.f)
				[
					SNew(STextBlock).Text(LOCTEXT("NewWorldNameLabel", "表示名（空なら世界ID）"))
				]
				+ SHorizontalBox::Slot().FillWidth(1.f)
				[
					SAssignNew(NewWorldNameBox, SEditableTextBox)
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8.f, 0.f, 6.f, 0.f)
				[
					SNew(STextBlock).Text(LOCTEXT("NewWorldSizeLabel", "広さ 4032m・種"))
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SAssignNew(NewWorldSeedBox, SSpinBox<int32>).MinValue(1).MaxValue(999999).Delta(1).MinDesiredWidth(80.f)
					.Value(1 + static_cast<int32>(FDateTime::Now().GetTicks() % 999999))
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(4.f, 0.f)[ Button(LOCTEXT("NewWorld", "新しい世界"), FOnClicked::CreateSP(this, &SEvsWorldPanel::OnNewWorld)) ]
			]
			// アレンジ（DEC-124）：取り込むときに、陸と島の並びと町の位置関係だけを残して作り直す。
			+ SVerticalBox::Slot().AutoHeight().Padding(4.f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 6.f, 0.f)
				[
					SNew(STextBlock).Text(LOCTEXT("ArrangeLabel", "アレンジの混ぜ具合（0＝画像のまま、1＝強め）"))
				]
				+ SHorizontalBox::Slot().FillWidth(1.f)
				[
					SAssignNew(ArrangeStrengthBox, SSpinBox<double>).MinValue(0.0).MaxValue(1.0).Delta(0.05).Value(1.0)
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8.f, 0.f, 6.f, 0.f)
				[
					SNew(STextBlock).Text(LOCTEXT("ArrangeSeedLabel", "乱数の種"))
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SAssignNew(ArrangeSeedBox, SSpinBox<int32>).MinValue(1).MaxValue(999999).Delta(1).Value(1).MinDesiredWidth(80.f)
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(4.f, 0.f)[ Button(LOCTEXT("NewSeed", "種を変える"), FOnClicked::CreateSP(this, &SEvsWorldPanel::OnNewSeed)) ]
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
				+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 4.f, 0.f)[ ButtonWhenOpen(LOCTEXT("Remove", "選んだ物を消す"), FOnClicked::CreateSP(this, &SEvsWorldPanel::OnRemoveSelected)) ]
			]
			// 町と街道の接続を足す（04「編集操作の一覧」）。町はビューポートのカメラの真下を中心に足す。
			+ SVerticalBox::Slot().AutoHeight().Padding(4.f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 4.f, 0.f)[ ButtonWhenOpen(LOCTEXT("AddTown", "町を足す（カメラの真下）"), FOnClicked::CreateSP(this, &SEvsWorldPanel::OnAddTownAtCamera)) ]
				+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 4.f, 0.f)[ ButtonWhenOpen(LOCTEXT("ConnectFrom", "選んだ町を街道の起点にする"), FOnClicked::CreateSP(this, &SEvsWorldPanel::OnMarkConnectFrom)) ]
				+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 4.f, 0.f)[ ButtonWhenOpen(LOCTEXT("ConnectTo", "起点の町と選んだ町を街道でつなぐ"), FOnClicked::CreateSP(this, &SEvsWorldPanel::OnConnectTo)) ]
				+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 4.f, 0.f)[ ButtonWhenOpen(LOCTEXT("AddProtect", "保護範囲を足す（カメラの真下に 40m 四方）"), FOnClicked::CreateSP(this, &SEvsWorldPanel::OnAddProtectAtCamera)) ]
			]
			// 敵の群れ（図鑑の敵を世界のどこに何匹置くか。enemies.json）：種類と数と散らばりを決めて、カメラの真下に足す。
			// 選んだ群れには、種類・数・散らばりを当てる。動かすのは上の矢印のボタン（5m ずつ）、消すのは「選んだ物を消す」か下のボタン。
			+ SVerticalBox::Slot().AutoHeight().Padding(4.f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 6.f, 0.f)[ SNew(STextBlock).Text(LOCTEXT("EnemyLabel", "敵の群れ：種類")) ]
				+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 4.f, 0.f)
				[
					SAssignNew(EnemyTypeCombo, SComboBox<TSharedPtr<FString>>)
					.OptionsSource(&EnemyTypeOptions)
					.OnComboBoxOpening_Lambda([this]() { RefreshEnemyTypeOptions(); })
					.OnGenerateWidget_Lambda([](TSharedPtr<FString> Option) { return SNew(STextBlock).Text(FText::FromString(Option.IsValid() ? *Option : FString())); })
					.OnSelectionChanged_Lambda([this](TSharedPtr<FString> Option, ESelectInfo::Type) { EnemyTypeChoice = Option.IsValid() ? EnemyTypeOptions.IndexOfByKey(Option) : INDEX_NONE; })
					[
						SNew(STextBlock).Text_Lambda([this]() { return FText::FromString(EnemyTypeOptions.IsValidIndex(EnemyTypeChoice) ? *EnemyTypeOptions[EnemyTypeChoice] : FString(TEXT("（図鑑の敵を選ぶ）"))); })
					]
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4.f, 0.f, 6.f, 0.f)[ SNew(STextBlock).Text(LOCTEXT("EnemyCountLabel", "数")) ]
				+ SHorizontalBox::Slot().AutoWidth()[ SAssignNew(EnemyCountBox, SSpinBox<int32>).MinValue(1).MaxValue(999).Delta(1).MinDesiredWidth(60.f).Value(5) ]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8.f, 0.f, 6.f, 0.f)[ SNew(STextBlock).Text(LOCTEXT("EnemySpreadLabel", "散らばりの半径 m")) ]
				+ SHorizontalBox::Slot().AutoWidth()[ SAssignNew(EnemySpreadBox, SSpinBox<double>).MinValue(0.0).MaxValue(500.0).Delta(1.0).MinDesiredWidth(60.f).Value(10.0) ]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(4.f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 4.f, 0.f)[ ButtonWhenOpen(LOCTEXT("AddEnemy", "敵の群れを足す（カメラの真下）"), FOnClicked::CreateSP(this, &SEvsWorldPanel::OnAddEnemyAtCamera)) ]
				+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 4.f, 0.f)[ ButtonWhenOpen(LOCTEXT("SetEnemy", "選んだ群れの種類・数・散らばりを変える"), FOnClicked::CreateSP(this, &SEvsWorldPanel::OnSetSelectedEnemy)) ]
				+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 4.f, 0.f)[ ButtonWhenOpen(LOCTEXT("RemoveEnemy", "選んだ群れを消す"), FOnClicked::CreateSP(this, &SEvsWorldPanel::OnRemoveSelectedEnemy)) ]
			]
			// 世界の種を変える・マップを広げる（04「編集操作の一覧」、05「マップを広げる」。DEC-152）。
			+ SVerticalBox::Slot().AutoHeight().Padding(4.f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 6.f, 0.f)[ SNew(STextBlock).Text(LOCTEXT("WorldSeedLabel", "世界の種")) ]
				+ SHorizontalBox::Slot().AutoWidth()[ SAssignNew(WorldSeedBox, SSpinBox<int32>).MinValue(1).MaxValue(999999).Delta(1).MinDesiredWidth(80.f).Value(1) ]
				+ SHorizontalBox::Slot().AutoWidth().Padding(4.f, 0.f)[ ButtonWhenOpen(LOCTEXT("SetWorldSeed", "世界の種を変える（全再生成）"), FOnClicked::CreateSP(this, &SEvsWorldPanel::OnSetWorldSeed)) ]
				+ SHorizontalBox::Slot().AutoWidth().Padding(12.f, 0.f, 4.f, 0.f)
				[
					SAssignNew(ExpandCombo, SComboBox<TSharedPtr<FString>>)
					.OptionsSource(&ExpandOptions)
					.OnGenerateWidget_Lambda([](TSharedPtr<FString> Option) { return SNew(STextBlock).Text(FText::FromString(*Option)); })
					.OnSelectionChanged_Lambda([this](TSharedPtr<FString> Option, ESelectInfo::Type) { ExpandChoice = FMath::Max(0, ExpandOptions.IndexOfByKey(Option)); })
					[
						SNew(STextBlock).Text_Lambda([this]() { return FText::FromString(ExpandOptions.IsValidIndex(ExpandChoice) ? *ExpandOptions[ExpandChoice] : FString()); })
					]
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(4.f, 0.f)[ ButtonWhenOpen(LOCTEXT("Expand", "マップを広げる"), FOnClicked::CreateSP(this, &SEvsWorldPanel::OnExpand)) ]
			]
			// 取り消し・やり直し（Ctrl+Z・Ctrl+Y も同じ。このタブに入力の焦点があるとき）。押せるのは、戻せる操作があるときだけ。
			+ SVerticalBox::Slot().AutoHeight().Padding(4.f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 4.f, 0.f)
				[
					SNew(SButton).Text(LOCTEXT("Undo", "取り消す")).OnClicked(FOnClicked::CreateSP(this, &SEvsWorldPanel::OnUndo))
					.IsEnabled_Lambda([]() { const UEvsWorldEditorSubsystem* Subsystem = GetSubsystem(); return Subsystem && Subsystem->CanUndo(); })
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 4.f, 0.f)
				[
					SNew(SButton).Text(LOCTEXT("Redo", "やり直す")).OnClicked(FOnClicked::CreateSP(this, &SEvsWorldPanel::OnRedo))
					.IsEnabled_Lambda([]() { const UEvsWorldEditorSubsystem* Subsystem = GetSubsystem(); return Subsystem && Subsystem->CanRedo(); })
				]
			]
			// 状態の 1 行（05「専用タブの構成」の最下段）：文書 revision・反映済みの計画ハッシュ・未保存か（DEC-166）。
			+ SVerticalBox::Slot().AutoHeight().Padding(4.f, 2.f)
			[
				SNew(STextBlock).Text_Lambda([this]() { return FText::FromString(GetStateLine()); })
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(4.f)
			[
				SAssignNew(StatusText, STextBlock)
				.ColorAndOpacity(FLinearColor(1.f, 0.9f, 0.5f))
				.AutoWrapText(true)
				.Text(LOCTEXT("Initial", "動かすボタンの向きは、ビューポートの左下の軸の矢印（赤が X、緑が Y）と同じです。町は 50m、建物は 5m ずつ動きます。世界ID を入れるか「世界を選ぶ」で選び、「開く」を押してください（地図画像から新しい世界を作るときは「地図画像を取り込む」）。開くと検査してから、地形・街路・街道・建物を生成して反映します（数秒〜十数秒）。検査で誤りが出たときは反映しません。「取り消す」で戻せます。検査で断られた編集は「保留案」として覚え、下の「修正候補」のボタンで直して当て直せます。"))
			]
			+ SVerticalBox::Slot().FillHeight(1.f).Padding(4.f)
			[
				SAssignNew(ListView, STreeView<TSharedPtr<FEvsPanelItem>>)
				.TreeItemsSource(&RootItems)
				.SelectionMode(ESelectionMode::Single)
				.OnGenerateRow(this, &SEvsWorldPanel::OnGenerateRow)
				.OnGetChildren_Lambda([](TSharedPtr<FEvsPanelItem> Item, TArray<TSharedPtr<FEvsPanelItem>>& Out) { Out = Item->Children; })
				.OnExpansionChanged_Lambda([this](TSharedPtr<FEvsPanelItem> Item, bool bExpanded)
				{
					// 閉じた見出しを覚え、一覧を作り直しても閉じたままにする。
					if (bExpanded) { CollapsedKeys.Remove(Item->Key); } else { CollapsedKeys.Add(Item->Key); }
				})
				.OnContextMenuOpening(this, &SEvsWorldPanel::OnContextMenu)
				.OnSelectionChanged_Lambda([this](TSharedPtr<FEvsPanelItem> Item, ESelectInfo::Type)
				{
					// 一覧で選んだ要素の取っ手を、ビューポートでも選ぶ（ビューポートから来た選択は送り返さない）。見出しは取っ手を持たない。
					UEvsWorldEditorSubsystem* Subsystem = GetSubsystem();
					if (!bSyncingSelection && Item.IsValid() && !Item->bGroup && Subsystem)
					{
						Subsystem->SelectHandle(Item->HandleId);
					}
				})
			]
			// 検査結果：誤り・注意・未確認の数と、1 件ずつの文。行を選ぶと、対象を上の一覧で選ぶ。
			+ SVerticalBox::Slot().AutoHeight().Padding(4.f)
			[
				SAssignNew(CheckSummaryText, STextBlock).AutoWrapText(true)
				.Text(LOCTEXT("CheckNone", "検査：まだ実行していません（反映の前に自動で実行します）"))
			]
			+ SVerticalBox::Slot().FillHeight(0.8f).Padding(4.f)
			[
				SAssignNew(CheckListView, SListView<TSharedPtr<FEvsPanelCheckRow>>)
				.ListItemsSource(&CheckRows)
				.SelectionMode(ESelectionMode::Single)
				.OnGenerateRow(this, &SEvsWorldPanel::OnGenerateCheckRow)
				.OnSelectionChanged_Lambda([this](TSharedPtr<FEvsPanelCheckRow> Row, ESelectInfo::Type) { SelectCheckTarget(Row); })
			]
			// 修正候補と保留案（実装仕様 04「不合格のときの動き」、05「専用タブの構成」）。断られた編集があるときだけ中身が出る。
			+ SVerticalBox::Slot().AutoHeight().Padding(4.f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 8.f, 0.f)
				[
					SAssignNew(FixSummaryText, STextBlock).Text(LOCTEXT("FixNone", "修正候補：なし"))
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(SButton).Text_Lambda([this]() { return bShowPending ? LOCTEXT("HidePending", "保留案を隠す") : LOCTEXT("ShowPending", "保留案を表示"); })
					.OnClicked(FOnClicked::CreateSP(this, &SEvsWorldPanel::OnTogglePending))
					.IsEnabled_Lambda([]() { const UEvsWorldEditorSubsystem* Subsystem = GetSubsystem(); return Subsystem && Subsystem->HasPending(); })
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(4.f)
			[
				SAssignNew(FixBox, SVerticalBox)
			]
		];
		RefreshList();
		RefreshCheckList();
	}

	virtual bool SupportsKeyboardFocus() const override { return true; }

	// Ctrl+Z で取り消し、Ctrl+Y（または Ctrl+Shift+Z）でやり直し。文字の入力欄に焦点があるときは、入力欄が先に処理する。
	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override
	{
		if (InKeyEvent.IsControlDown())
		{
			const FKey Key = InKeyEvent.GetKey();
			if (Key == EKeys::Z)
			{
				return InKeyEvent.IsShiftDown() ? OnRedo() : OnUndo();
			}
			if (Key == EKeys::Y)
			{
				return OnRedo();
			}
		}
		return SCompoundWidget::OnKeyDown(MyGeometry, InKeyEvent);
	}

	virtual ~SEvsWorldPanel() override
	{
		if (GEditor)
		{
			if (UEvsWorldEditorSubsystem* Subsystem = GEditor->GetEditorSubsystem<UEvsWorldEditorSubsystem>())
			{
				Subsystem->OnDocChanged.Remove(ChangedHandle);
				Subsystem->OnHandleEdit.Remove(HandleEditHandle);
				Subsystem->OnNavCheckDone.Remove(NavCheckHandle);
				Subsystem->OnHandleSelected.Remove(HandleSelectedHandle);
			}
		}
	}

	// ---- 試験から、人と同じ操作をするための入口（Evs.Editor.Panel.*）----
	void SetWorldIdText(const FString& WorldId) { WorldIdBox->SetText(FText::FromString(WorldId)); }
	FString GetStatusText() const { return StatusText.IsValid() ? StatusText->GetText().ToString() : FString(); }
	// 状態の 1 行（試験からも読む）。
	FString GetStateLine() const
	{
		const UEvsWorldEditorSubsystem* Subsystem = GetSubsystem();
		if (!Subsystem || !Subsystem->IsOpen())
		{
			return TEXT("状態：世界を開いていません");
		}
		UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
		const FString Applied = EvsWorldApplier::AppliedPlanHash(World);
		return FString::Printf(TEXT("状態：世界 %s%s　文書 revision %d　反映済みの計画 %s（revision %d）"), *Subsystem->GetDoc().World.WorldId, Subsystem->IsDirty() ? TEXT("（未保存 *）") : TEXT(""),
			Subsystem->GetRevision(), Applied.IsEmpty() ? TEXT("なし") : *Applied.Left(8), EvsWorldApplier::AppliedRevision(World));
	}
	FString GetSelectedId() const { const TSharedPtr<FEvsPanelItem> Selected = GetSelected(); return Selected.IsValid() ? Selected->Id : FString(); }
	// 町・手で置いた建物・街道の行の文（試験から数える）。
	TArray<FString> GetRowLabels() const { TArray<FString> Labels; for (const TSharedPtr<FEvsPanelItem>& Item : Items) { if (Item->bTown || Item->bBuilding || Item->bRoad) { Labels.Add(Item->Label); } } return Labels; }
	// 木のすべての行を、深さの数だけ「・」を前に付けて上から順に返す（試験から形を確かめる）。
	TArray<FString> GetTreeLines() const
	{
		TArray<FString> Lines;
		TFunction<void(const TSharedPtr<FEvsPanelItem>&, int32)> Walk = [&](const TSharedPtr<FEvsPanelItem>& Item, int32 Depth)
		{
			Lines.Add(FString::ChrN(Depth, TEXT('・')) + Item->Label);
			for (const TSharedPtr<FEvsPanelItem>& Child : Item->Children)
			{
				Walk(Child, Depth + 1);
			}
		};
		for (const TSharedPtr<FEvsPanelItem>& Root : RootItems)
		{
			Walk(Root, 0);
		}
		return Lines;
	}
	bool SelectRow(const FString& Id)
	{
		for (const TSharedPtr<FEvsPanelItem>& Item : Items)
		{
			if (Item->Id == Id)
			{
				// 閉じた見出しの中の行でも見えるよう、親を開いてから選ぶ。
				for (TSharedPtr<FEvsPanelItem> Up = Item->Parent.Pin(); Up.IsValid(); Up = Up->Parent.Pin())
				{
					ListView->SetItemExpansion(Up, true);
				}
				ListView->SetSelection(Item);
				ListView->RequestScrollIntoView(Item);
				return true;
			}
		}
		return false;
	}
	FReply ClickOpen() { return OnOpen(); }
	FReply ClickSave() { return OnSave(); }
	FReply ClickApply() { return OnSync(); }
	FReply ClickRegenerate() { return OnRegenerate(); }

	// 生成物をすべて消し、意味データだけから作り直す（06「全再生成」）。
	FReply OnRegenerate()
	{
		UEvsWorldEditorSubsystem* Subsystem = GetSubsystem();
		if (!Subsystem)
		{
			return FReply::Handled();
		}
		const FEvsApplyResult Result = Subsystem->RegenerateAll();
		SetStatus(Result.bOk
			? FString::Printf(TEXT("全再生成しました：街路 %d・街道 %d・建物 %d（%.1f 秒）%s"), Result.Streets, Result.Highways, Result.Buildings,
				Result.HeightSeconds + Result.MergeSeconds + Result.ActorSeconds, Result.PostIssues.Num() > 0 ? *FString::Printf(TEXT("。反映の不具合 %d 件"), Result.PostIssues.Num()) : TEXT(""))
			: TEXT("全再生成できません：") + Result.Error);
		return FReply::Handled();
	}
	FReply ClickAdd(EEvsBuildingType Type) { return OnAddBuilding(Type); }
	FReply ClickMove(double DX, double DY) { return OnMoveSelected(DX, DY); }
	FReply ClickRemove() { return OnRemoveSelected(); }
	// 右クリックのメニュー（試験の入口）。選んだ行に出す項目を返し、項目を選んだときと同じ処理をする。
	TArray<EEvsContextAction> GetContextActions() const { return ContextActionsFor(GetSelected()); }
	FReply ClickContext(EEvsContextAction Action) { return RunContextAction(Action); }
	void ClearRowSelection() { if (ListView.IsValid()) { ListView->ClearSelection(); } }
	FReply ClickPassage() { return OnPassage(); }
	FReply ClickPassagePie(bool bShort) { return StartPassagePie(bShort); }
	FReply ClickAddTownAt(const FVector2D& CenterM) { return AddTownNear(CenterM); }
	FReply ClickAddProtectAt(const FVector2D& CenterM) { return AddProtectNear(CenterM); }
	// 敵の群れ（試験の入口）。欄の種類・数・散らばりを入れ（TypeId は図鑑の敵の id）、押したことにする。
	void SetEnemyInputs(const FString& TypeId, int32 Count, double SpreadM)
	{
		RefreshEnemyTypeOptions();
		EnemyTypeChoice = TypeId.IsEmpty() ? INDEX_NONE : EnemyTypeIds.IndexOfByKey(TypeId);
		EnemyCountBox->SetValue(Count);
		EnemySpreadBox->SetValue(SpreadM);
	}
	int32 GetEnemyTypeOptionCount() { RefreshEnemyTypeOptions(); return EnemyTypeOptions.Num(); }
	FReply ClickAddEnemyAt(const FVector2D& CenterM) { return AddEnemyAt(CenterM); }
	FReply ClickSetSelectedEnemy() { return OnSetSelectedEnemy(); }
	FReply ClickRemoveSelectedEnemy() { return OnRemoveSelectedEnemy(); }
	bool SelectRowById(const FString& Id) { SelectRow(Id); return GetSelectedId() == Id; }
	FReply ClickCheckOnly() { return OnCheckOnly(); }
	FReply ClickBakePaperMap() { return OnBakePaperMap(); }
	FReply ClickSetWorldSeed(int32 Seed) { WorldSeedBox->SetValue(Seed); return OnSetWorldSeed(); }
	FReply ClickExpand(int32 Choice) { ExpandChoice = Choice; return OnExpand(); }
	FReply ClickMarkConnectFrom() { return OnMarkConnectFrom(); }
	FReply ClickConnectTo() { return OnConnectTo(); }
	FReply ClickUndo() { return OnUndo(); }
	// 「新しい世界」を押したことにする（試験用。いまのレベルの保存を聞く窓は出さない）。
	FReply ClickNewWorld(const FString& WorldId, const FString& DisplayName, int32 Seed)
	{
		NewWorldIdBox->SetText(FText::FromString(WorldId));
		NewWorldNameBox->SetText(FText::FromString(DisplayName));
		NewWorldSeedBox->SetValue(Seed);
		return CreateNewWorld(false);
	}
	// 修正候補のボタン（上から Index 番目）を押したことにする。
	FReply ClickFix(int32 Index) { return OnApplyFix(Index); }
	FReply ClickTogglePending() { return OnTogglePending(); }
	// 修正候補のボタンの文（上から順）。
	TArray<FString> GetFixButtonTexts() const { return FixButtonTexts; }
	bool IsShowingPending() const { return bShowPending; }
	int32 GetPendingOutlineCount() const { return PendingOutlineCount; }
	FReply ClickRedo() { return OnRedo(); }
	// 検査結果の一覧（誤り → 注意 → 未確認）の文と、数の行。
	TArray<FString> GetCheckRowTexts() const { TArray<FString> Texts; for (const TSharedPtr<FEvsPanelCheckRow>& Row : CheckRows) { Texts.Add(Row->Text); } return Texts; }
	FString GetCheckSummaryText() const { return CheckSummaryText.IsValid() ? CheckSummaryText->GetText().ToString() : FString(); }
	// 検査結果の行を選んだことにする（行を押したときと同じ処理）。対象を上の一覧で選べたら true。
	bool ClickCheckRow(int32 Index) { return CheckRows.IsValidIndex(Index) && SelectCheckTarget(CheckRows[Index]); }
	void SetNewWorldIdText(const FString& WorldId) { NewWorldIdBox->SetText(FText::FromString(WorldId)); }
	// アレンジの欄（試験からも使う）。
	void SetArrange(double Strength, int32 Seed) { ArrangeStrengthBox->SetValue(Strength); ArrangeSeedBox->SetValue(Seed); }

	// 種を、いまの値と違う値にする（同じ画像から別の作り直しを試す）。
	FReply OnNewSeed()
	{
		const int32 Current = ArrangeSeedBox->GetValue();
		const int32 Next = 1 + static_cast<int32>((static_cast<uint32>(Current) * 2654435761u + static_cast<uint32>(FDateTime::Now().GetTicks())) % 999999u);
		ArrangeSeedBox->SetValue(Next == Current ? (Current % 999999) + 1 : Next);
		return FReply::Handled();
	}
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
		RootItems.Reset();
		const UEvsWorldEditorSubsystem* Subsystem = GetSubsystem();
		if (Subsystem && Subsystem->IsOpen())
		{
			const FEvsWorldDoc& Doc = Subsystem->GetDoc();
			EnsureEnemyTypes();
			auto Group = [](const TSharedPtr<FEvsPanelItem>& Parent, const FString& Key, const FString& Label)
			{
				TSharedPtr<FEvsPanelItem> Item = MakeShared<FEvsPanelItem>();
				Item->bGroup = true;
				Item->Key = Key;
				Item->Label = Label;
				if (Parent.IsValid())
				{
					Item->Parent = Parent;
					Parent->Children.Add(Item);
				}
				return Item;
			};
			// 要素の行は、木に入れると同時に、ID で探す平たい一覧（Items）にも入れる。
			auto Leaf = [this](const TSharedPtr<FEvsPanelItem>& Parent, const FString& Id, const FString& Label)
			{
				TSharedPtr<FEvsPanelItem> Item = MakeShared<FEvsPanelItem>();
				Item->Id = Id;
				Item->HandleId = Id;
				Item->Key = Id;
				Item->Label = Label;
				Item->Parent = Parent;
				Parent->Children.Add(Item);
				Items.Add(Item);
				return Item;
			};
			TSharedPtr<FEvsPanelItem> WorldItem = Group(nullptr, TEXT("world"), FString::Printf(TEXT("世界 %s（%s）"), *Doc.World.WorldId, *Doc.World.Name));
			RootItems.Add(WorldItem);
			TSharedPtr<FEvsPanelItem> TownsGroup = Group(WorldItem, TEXT("towns"), FString::Printf(TEXT("町（%d）"), Doc.Towns.Num()));
			for (const FEvsTownDef& Town : Doc.Towns)
			{
				int32 Total = 0;
				for (const TPair<FString, int32>& Pair : Town.BuildingQuota)
				{
					Total += Pair.Value;
				}
				TArray<const FEvsBuildingDef*> Manual;
				for (const FEvsBuildingDef& B : Town.Buildings)
				{
					if (B.Placement != EEvsPlacement::Auto)
					{
						Manual.Add(&B);
					}
				}
				TSharedPtr<FEvsPanelItem> TownItem = Leaf(TownsGroup, Town.Id, FString::Printf(TEXT("町 %s（%s）半径 %.0fm・建物 %d 棟（うち手で置いた %d 棟。ほかは自動で並べる）"), *Town.Name, *Town.Id, Town.RadiusM, Total, Manual.Num()));
				TownItem->TownId = Town.Id;
				TownItem->bTown = true;
				TSharedPtr<FEvsPanelItem> GatesGroup = Group(TownItem, Town.Id + TEXT("/gates"), FString::Printf(TEXT("門（%d）"), Town.Gates.Num()));
				for (const FEvsGateDef& Gate : Town.Gates)
				{
					TSharedPtr<FEvsPanelItem> GateItem = Leaf(GatesGroup, Gate.Id, FString::Printf(TEXT("門 %s：街道 %s・方位 %.0f°%s"), *Gate.Id, *Gate.ConnectionId, Gate.AngleDeg, Gate.AngleFixed ? TEXT("（固定）") : TEXT("")));
					GateItem->TownId = Town.Id;
					GateItem->HandleId = Town.Id;	// 門は自分の取っ手を持たないので、町の取っ手を使う
					GateItem->bOther = true;
				}
				// 自動で並べた建物は出さない（補完で文書に入ることがある。DEC-141）。
				TSharedPtr<FEvsPanelItem> BuildingsGroup = Group(TownItem, Town.Id + TEXT("/buildings"), FString::Printf(TEXT("建物（手で置いた %d 棟）"), Manual.Num()));
				for (const FEvsBuildingDef* Building : Manual)
				{
					TSharedPtr<FEvsPanelItem> Item = Leaf(BuildingsGroup, Building->Id, FString::Printf(TEXT("%s %s  町座標 (%.1f, %.1f)%s"), BuildingTypeName(Building->Type), *Building->Id, Building->LocalPos.X, Building->LocalPos.Y,
						Building->Placement == EEvsPlacement::WorldFixed ? TEXT("・世界固定") : TEXT("")));
					Item->TownId = Town.Id;
					Item->bBuilding = true;
				}
			}
			TSharedPtr<FEvsPanelItem> RoadsGroup = Group(WorldItem, TEXT("roads"), FString::Printf(TEXT("街道と橋（%d）"), Doc.Roads.Connections.Num()));
			for (const FEvsConnectionDef& Connection : Doc.Roads.Connections)
			{
				const FEvsTownDef* From = Doc.FindTown(Connection.FromTown);
				const FEvsTownDef* To = Doc.FindTown(Connection.ToTown);
				const FString EndName = Connection.HasToPoint ? FString::Printf(TEXT("点 (%.0f, %.0f)"), Connection.ToPoint.X, Connection.ToPoint.Y)
					: (To ? To->Name : Connection.ToTown);
				FString Extra;
				if (Connection.Waypoints.Num() > 0)
				{
					Extra += FString::Printf(TEXT("・中継点 %d"), Connection.Waypoints.Num());
				}
				if (Connection.HasBridgeAt)
				{
					Extra += FString::Printf(TEXT("・橋の位置を固定 (%.0f, %.0f)"), Connection.BridgeAt.X, Connection.BridgeAt.Y);
				}
				TSharedPtr<FEvsPanelItem> Item = Leaf(RoadsGroup, Connection.Id, FString::Printf(TEXT("街道 %s：%s → %s  幅 %.0fm%s"), *Connection.Id,
					From ? *From->Name : *Connection.FromTown, *EndName, Connection.WidthM, *Extra));
				Item->bRoad = true;
			}
			TSharedPtr<FEvsPanelItem> RiversGroup = Group(WorldItem, TEXT("rivers"), FString::Printf(TEXT("川（%d）"), Doc.Sketch.Rivers.Num()));
			for (const FEvsRiverDef& River : Doc.Sketch.Rivers)
			{
				Leaf(RiversGroup, River.Id, FString::Printf(TEXT("川 %s（%s）幅 %.0fm・制御点 %d%s"), *River.Name, *River.Id, River.WidthM, River.Points.Num(),
					River.Fords.Num() > 0 ? *FString::Printf(TEXT("・浅瀬 %d"), River.Fords.Num()) : TEXT("")))->bOther = true;
			}
			if (Doc.Sketch.Passes.Num() > 0)	// 峠（DEC-440）。使う世界だけ
			{
				TSharedPtr<FEvsPanelItem> PassesGroup = Group(WorldItem, TEXT("passes"), FString::Printf(TEXT("峠（%d）"), Doc.Sketch.Passes.Num()));
				for (const FEvsPassDef& Pass : Doc.Sketch.Passes)
				{
					Leaf(PassesGroup, Pass.Id, FString::Printf(TEXT("峠 %s（%s）幅 %.0fm・制御点 %d"), *Pass.Name, *Pass.Id, Pass.WidthM, Pass.Points.Num()))->bOther = true;
				}
			}
			TSharedPtr<FEvsPanelItem> MountainsGroup = Group(WorldItem, TEXT("mountains"), FString::Printf(TEXT("山地（%d）"), Doc.Sketch.Mountains.Num()));
			for (const FEvsMountainDef& M : Doc.Sketch.Mountains)
			{
				Leaf(MountainsGroup, M.Id, FString::Printf(TEXT("山地 %s  中心 (%.0f, %.0f)・半径 %.0f×%.0fm"), *M.Id, M.Center.X, M.Center.Y, M.RadiusM.X, M.RadiusM.Y))->bOther = true;
			}
			TSharedPtr<FEvsPanelItem> ForestsGroup = Group(WorldItem, TEXT("forests"), FString::Printf(TEXT("森（%d）"), Doc.Sketch.Forests.Num()));
			for (const FEvsForestDef& F : Doc.Sketch.Forests)
			{
				Leaf(ForestsGroup, F.Id, FString::Printf(TEXT("森 %s  中心 (%.0f, %.0f)・半径 %.0f×%.0fm・密度 %.2f"), *F.Id, F.Center.X, F.Center.Y, F.RadiusM.X, F.RadiusM.Y, F.Density))->bOther = true;
			}
			TSharedPtr<FEvsPanelItem> ProtectGroup = Group(WorldItem, TEXT("protect"), FString::Printf(TEXT("保護範囲（%d）"), Doc.Protect.Areas.Num()));
			for (const FEvsProtectArea& Area : Doc.Protect.Areas)
			{
				Leaf(ProtectGroup, Area.Id, FString::Printf(TEXT("保護範囲 %s（%s）頂点 %d"), *Area.Name, *Area.Id, Area.Polygon.Num()))->bOther = true;
			}
			TSharedPtr<FEvsPanelItem> EnemiesGroup = Group(WorldItem, TEXT("enemies"), FString::Printf(TEXT("敵の群れ（%d）"), Doc.Enemies.Groups.Num()));
			for (const FEvsWorldEnemyGroup& Enemy : Doc.Enemies.Groups)
			{
				const FEvsEnemyTypeInfo* TypeInfo = EnemyTypes.FindByPredicate([&Enemy](const FEvsEnemyTypeInfo& T) { return T.Id == Enemy.UnitType; });
				Leaf(EnemiesGroup, Enemy.Id, FString::Printf(TEXT("敵の群れ %s：%s（%s）×%d  中心 (%.0f, %.0f)・散らばり %.0fm"), *Enemy.Id,
					TypeInfo && !TypeInfo->Name.IsEmpty() ? *TypeInfo->Name : TEXT("図鑑に無い種類"), *Enemy.UnitType, Enemy.Count, Enemy.Center.X, Enemy.Center.Y, Enemy.SpreadM))->bEnemy = true;
			}
		}
		if (ListView.IsValid())
		{
			ListView->RequestTreeRefresh();
			// 閉じた見出し以外は開いておく。
			TFunction<void(const TSharedPtr<FEvsPanelItem>&)> Expand = [&](const TSharedPtr<FEvsPanelItem>& Item)
			{
				if (Item->Children.Num() > 0)
				{
					ListView->SetItemExpansion(Item, !CollapsedKeys.Contains(Item->Key));
					for (const TSharedPtr<FEvsPanelItem>& Child : Item->Children)
					{
						Expand(Child);
					}
				}
			};
			for (const TSharedPtr<FEvsPanelItem>& Root : RootItems)
			{
				Expand(Root);
			}
			for (const TSharedPtr<FEvsPanelItem>& Item : Items)
			{
				if (!SelectedId.IsEmpty() && Item->Id == SelectedId)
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
				.ColorAndOpacity(Item->bGroup ? FSlateColor(FLinearColor(0.7f, 0.8f, 1.f)) : FSlateColor::UseForeground())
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
		// 反映の前に検査する。誤りが 1 つでもあれば反映しない（実装仕様 04「合格なら即反映」）。
		const FEvsCheckReport& Report = Subsystem->RunCheck();
		RefreshCheckList();
		const FString CheckSummary = MakeCheckSummary(Report);
		if (Report.HasError())
		{
			TArray<FString> Shown;
			for (const FEvsCheckIssue& Issue : Report.Issues)
			{
				if (Issue.Severity == EEvsCheckSeverity::Error && Shown.Num() < 3)
				{
					Shown.Add(Issue.ToString());
				}
			}
			const int32 Errors = Report.CountErrors();
			SetStatus(FString::Printf(TEXT("%s。検査で誤りが %d 件あるため、反映していません（ビューポートは前の反映のままです。「取り消す」で戻せます）：%s%s"), *Prefix, Errors,
				*FString::Join(Shown, TEXT(" / ")), Errors > Shown.Num() ? *FString::Printf(TEXT(" ほか %d 件"), Errors - Shown.Num()) : TEXT("")));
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
		if (Result.bIncremental)
		{
			Message += FString::Printf(TEXT("（増分：世界の %.1f%% を作り直し）"), Result.DirtyFraction * 100.0);
		}
		if (Result.Unplaced > 0)
		{
			Message += FString::Printf(TEXT("。町に置ききれなかった建物 %d 棟"), Result.Unplaced);
		}
		if (Result.PostIssues.Num() > 0)
		{
			// 反映の後の検査（CHK-U2・U3）の誤り：文書は合格しているので、反映の不具合。全再生成を促す（04「反映の後の検査」）。
			Message += FString::Printf(TEXT("。反映の不具合 %d 件：%s（「全再生成」で直してください）"), Result.PostIssues.Num(), *Result.PostIssues[0].ToString());
		}
		SetStatus(Message + TEXT("。") + CheckSummary);
	}

	// 「検査：誤り 0・注意 3・未確認 8」の 1 行。未確認があるときは、合格ではないと添える。
	static FString MakeCheckSummary(const FEvsCheckReport& Report)
	{
		if (!Report.bRan)
		{
			return TEXT("検査：まだ実行していません");
		}
		FString Text = FString::Printf(TEXT("検査：誤り %d・注意 %d・未確認 %d"), Report.CountErrors(), Report.CountWarnings(), Report.NotRun.Num());
		if (Report.NotRun.Num() > 0)
		{
			Text += TEXT("（未確認の項目は合格ではありません。下の一覧に理由があります）");
		}
		return Text;
	}

	// 検査結果の一覧を作り直す。誤り → 注意 → 未確認の順。
	void RefreshCheckList()
	{
		CheckRows.Reset();
		const UEvsWorldEditorSubsystem* Subsystem = GetSubsystem();
		const FEvsCheckReport Empty;
		const FEvsCheckReport& Report = Subsystem ? Subsystem->GetLastCheck() : Empty;
		for (const EEvsCheckSeverity Severity : { EEvsCheckSeverity::Error, EEvsCheckSeverity::Warning })
		{
			for (const FEvsCheckIssue& Issue : Report.Issues)
			{
				if (Issue.Severity != Severity)
				{
					continue;
				}
				TSharedPtr<FEvsPanelCheckRow> Row = MakeShared<FEvsPanelCheckRow>();
				Row->Text = FString::Printf(TEXT("%s %s"), Severity == EEvsCheckSeverity::Error ? TEXT("✖ 誤り") : TEXT("▲ 注意"), *Issue.ToString());
				Row->TargetId = Issue.TargetId;
				Row->RelatedIds = Issue.RelatedIds;
				Row->bHasLocation = Issue.bHasLocation;
				Row->LocationM = Issue.LocationM;
				CheckRows.Add(Row);
			}
		}
		if (Subsystem)
		{
			for (const FEvsCheckIssue& Issue : Subsystem->GetNavCheck().Issues)
			{
				TSharedPtr<FEvsPanelCheckRow> Row = MakeShared<FEvsPanelCheckRow>();
				Row->Text = TEXT("✖ 反映の不具合 ") + Issue.ToString();
				Row->TargetId = Issue.TargetId;
				Row->RelatedIds = Issue.RelatedIds;
				Row->bHasLocation = Issue.bHasLocation;
				Row->LocationM = Issue.LocationM;
				CheckRows.Add(Row);
			}
			for (const FEvsCheckIssue& Issue : Subsystem->GetLastPassage().Issues)
			{
				TSharedPtr<FEvsPanelCheckRow> Row = MakeShared<FEvsPanelCheckRow>();
				Row->Text = FString::Printf(TEXT("%s %s"), Issue.Severity == EEvsCheckSeverity::Error ? TEXT("✖ 誤り") : TEXT("▲ 注意"), *Issue.ToString());
				Row->TargetId = Issue.TargetId;
				Row->bHasLocation = Issue.bHasLocation;
				Row->LocationM = Issue.LocationM;
				CheckRows.Add(Row);
			}
		}
		for (const FEvsCheckNotRun& NotRun : Report.NotRun)
		{
			TSharedPtr<FEvsPanelCheckRow> Row = MakeShared<FEvsPanelCheckRow>();
			Row->Text = FString::Printf(TEXT("▲ 未確認：%s %s"), *NotRun.CheckId, *NotRun.Reason);
			Row->bNotRun = true;
			CheckRows.Add(Row);
		}
		if (CheckSummaryText.IsValid())
		{
			CheckSummaryText->SetText(FText::FromString(MakeCheckSummary(Report)));
		}
		if (CheckListView.IsValid())
		{
			CheckListView->RequestListRefresh();
		}
		RefreshFixes();
	}

	// 修正候補のボタンを作り直す。保留案が無くなったら、重ねた輪郭も消す。
	void RefreshFixes()
	{
		const UEvsWorldEditorSubsystem* Subsystem = GetSubsystem();
		const bool bPending = Subsystem && Subsystem->HasPending();
		FixButtonTexts.Reset();
		if (FixBox.IsValid())
		{
			FixBox->ClearChildren();
		}
		if (bPending)
		{
			const TArray<FEvsFixSuggestion>& List = Subsystem->GetFixes();
			for (int32 I = 0; I < List.Num(); ++I)
			{
				const FString Text = FString::Printf(TEXT("%s（%s %s）"), *List[I].Label, *List[I].CheckId, *List[I].TargetId);
				FixButtonTexts.Add(Text);
				if (FixBox.IsValid())
				{
					FixBox->AddSlot().AutoHeight().Padding(0.f, 2.f)
					[
						SNew(SButton).Text(FText::FromString(Text)).ToolTipText(FText::FromString(List[I].Description))
						.OnClicked(FOnClicked::CreateSP(this, &SEvsWorldPanel::OnApplyFix, I))
					];
				}
			}
		}
		if (FixSummaryText.IsValid())
		{
			FixSummaryText->SetText(FText::FromString(!bPending ? FString(TEXT("修正候補：なし"))
				: FixButtonTexts.Num() > 0 ? FString::Printf(TEXT("修正候補 %d 件（押すと、断られた編集に当てて検査し直します）"), FixButtonTexts.Num())
				: FString(TEXT("修正候補：見つかりませんでした（この誤りには候補を出さないか、近くに合格する位置がありません）"))));
		}
		if (bShowPending)
		{
			DrawPending(bPending);
		}
	}

	FReply OnNewWorld() { return CreateNewWorld(true); }

	// 通行検査（07）：100 人を町 A → B → C と歩かせる（画面なしで計算するので、十数秒〜1 分ほど待つ）。
	FReply OnPassage()
	{
		UEvsWorldEditorSubsystem* Subsystem = GetSubsystem();
		if (!Subsystem)
		{
			return FReply::Handled();
		}
		SetStatus(TEXT("通行検査をしています…"));
		const FEvsPassageReport& Report = Subsystem->RunPassageCheck(false);
		RefreshCheckList();
		SetStatus(Report.Summary() + (Report.JsonPath.IsEmpty() ? FString() : TEXT("。報告：") + Report.JsonPath));
		return FReply::Handled();
	}

	FReply OnPassagePie() { return StartPassagePie(false); }

	// 通行検査を PIE で見せる（DEC-148）。新しい窓で人が歩き、終わると PIE が止まって、要約が状態の文と検査の一覧に出る。
	FReply StartPassagePie(bool bShort)
	{
		UEvsWorldEditorSubsystem* Subsystem = GetSubsystem();
		if (!Subsystem)
		{
			return FReply::Handled();
		}
		TWeakPtr<SEvsWorldPanel> Weak = StaticCastSharedRef<SEvsWorldPanel>(AsShared());
		FString Error;
		if (Subsystem->StartPassagePie(bShort, [Weak](const FEvsPassageReport& Report)
		{
			if (const TSharedPtr<SEvsWorldPanel> Self = Weak.Pin())
			{
				Self->RefreshCheckList();
				Self->SetStatus(Report.Summary() + (Report.JsonPath.IsEmpty() ? FString() : TEXT("。報告：") + Report.JsonPath));
			}
		}, Error))
		{
			SetStatus(TEXT("通行検査を PIE で始めます。新しい窓で人が歩きます（終わると自動で止まります。視点は W・A・S・D とマウスで動かせます）"));
		}
		else
		{
			SetStatus(TEXT("通行検査を PIE で始められません：") + Error);
		}
		return FReply::Handled();
	}

	// 反映の後の CHK-U1 が終わったら、結果を状態の文の後ろに足し、検査の一覧に出す（DEC-151）。
	void OnNavCheckDone()
	{
		const UEvsWorldEditorSubsystem* Subsystem = GetSubsystem();
		if (!Subsystem)
		{
			return;
		}
		const FEvsNavCheckState& Nav = Subsystem->GetNavCheck();
		RefreshCheckList();
		const FString Line = Nav.bTimedOut ? TEXT("CHK-U1（ナビメッシュの経路）：ナビの組み立てが 300 秒で終わらないので未確認")
			: Nav.Issues.Num() == 0 ? FString::Printf(TEXT("CHK-U1（ナビメッシュの経路）：%d 組すべて合格"), Nav.Pairs)
			: FString::Printf(TEXT("CHK-U1（ナビメッシュの経路）：反映の不具合 %d 件：%s（「全再生成」で直してください）"), Nav.Issues.Num(), *Nav.Issues[0].ToString());
		SetStatus(GetStatusText() + TEXT("\n") + Line);
	}

	void OnHandleEdited(bool bOk, const FString& Message)
	{
		RefreshList();
		RefreshCheckList();
		SetStatus(bOk ? Message + TEXT("。") + MakeCheckSummary(GetSubsystem()->GetLastCheck()) : Message);
	}

	FReply CreateNewWorld(bool bPromptSaveCurrent)
	{
		UEvsWorldEditorSubsystem* Subsystem = GetSubsystem();
		if (!Subsystem)
		{
			return FReply::Handled();
		}
		const FString WorldId = NewWorldIdBox->GetText().ToString().TrimStartAndEnd();
		FString Summary;
		TArray<FString> Errors;
		SetStatus(TEXT("新しい世界を作っています…"));
		if (Subsystem->CreateNewWorld(WorldId, NewWorldNameBox->GetText().ToString().TrimStartAndEnd(), 4032, NewWorldSeedBox->GetValue(), bPromptSaveCurrent, Summary, Errors))
		{
			WorldIdBox->SetText(FText::FromString(WorldId));
			NewWorldIdBox->SetText(FText::FromString(UEvsWorldEditorSubsystem::SuggestNewWorldId()));
			RefreshWorldOptions();
			RefreshList();
			Subsystem->RunCheck();
			RefreshCheckList();
			SetStatus(Summary + TEXT("。町はまだありません。") + MakeCheckSummary(Subsystem->GetLastCheck()));
		}
		else
		{
			SetStatus(TEXT("新しい世界を作れません：") + FString::Join(Errors, TEXT(" / ")));
		}
		return FReply::Handled();
	}

	FReply OnApplyFix(int32 Index)
	{
		UEvsWorldEditorSubsystem* Subsystem = GetSubsystem();
		if (!Subsystem)
		{
			return FReply::Handled();
		}
		const FString Label = Subsystem->GetFixes().IsValidIndex(Index) ? Subsystem->GetFixes()[Index].Label : FString();
		// 「この保護を外す」は確認の窓を挟む（04「不合格のときの動き」の表。無人の実行では出さない）。
		if (Subsystem->GetFixes().IsValidIndex(Index) && Subsystem->GetFixes()[Index].Kind == TEXT("ClearProtect") && !FApp::IsUnattended()
			&& FMessageDialog::Open(EAppMsgType::YesNo, FText::FromString(Subsystem->GetFixes()[Index].Description + TEXT("\n\nよろしいですか？"))) != EAppReturnType::Yes)
		{
			SetStatus(TEXT("保護を外すのをやめました"));
			return FReply::Handled();
		}
		FString Error;
		if (Subsystem->ApplyFix(Index, Error))
		{
			RefreshList();
			ApplyAndReport(FString::Printf(TEXT("修正候補「%s」を当てました"), *Label));
		}
		else
		{
			SetStatus(TEXT("修正候補を当てられません：") + Error);
			RefreshCheckList();
		}
		return FReply::Handled();
	}

	FReply OnTogglePending()
	{
		bShowPending = !bShowPending;
		const UEvsWorldEditorSubsystem* Subsystem = GetSubsystem();
		DrawPending(bShowPending && Subsystem && Subsystem->HasPending());
		return FReply::Handled();
	}

	// 保留案（町の円・建物の箱）を、半透明の橙色の面と輪郭の線で、ビューポートに重ねる（05「修正候補と保留案」。DEC-150）。
	// 消えない補助の描画として描き、消すときはこのタブの補助の描画ごと消す。
	void DrawPending(bool bDraw)
	{
		UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
		PendingOutlineCount = 0;
		if (!World)
		{
			return;
		}
		FlushPersistentDebugLines(World);
		const UEvsWorldEditorSubsystem* Subsystem = GetSubsystem();
		if (!bDraw || !Subsystem)
		{
			return;
		}
		const FColor Color(255, 140, 0);
		const FColor Fill(255, 140, 0, 80);	// 半透明の面
		for (const FEvsPendingOutline& O : Subsystem->GetPendingOutlines())
		{
			const FVector Center = O.CenterM * 100.0 + FVector(0.0, 0.0, 50.0);
			if (O.bTown)
			{
				DrawDebugCircle(World, Center, O.RadiusM * 100.0, 96, Color, true, -1.f, 0, 60.f, FVector(1, 0, 0), FVector(0, 1, 0), false);
				// 円盤：中心から 64 枚の三角形
				TArray<FVector> Verts;
				TArray<int32> Indices;
				Verts.Add(Center);
				for (int32 K = 0; K <= 64; ++K)
				{
					const double T = 2.0 * UE_DOUBLE_PI * K / 64.0;
					Verts.Add(Center + FVector(FMath::Cos(T), FMath::Sin(T), 0.0) * (O.RadiusM * 100.0));
					if (K > 0)
					{
						Indices.Append({ 0, K, K + 1 });
					}
				}
				DrawDebugMesh(World, Verts, Indices, Fill, true, -1.f, 0);
			}
			else
			{
				const FVector BoxCenter = Center + FVector(0.0, 0.0, 250.0);
				const FVector Extent(O.SizeM.X * 50.0, O.SizeM.Y * 50.0, 300.0);
				const FQuat Rot = FRotator(0.0, O.YawDeg, 0.0).Quaternion();
				DrawDebugBox(World, BoxCenter, Extent, Rot, Color, true, -1.f, 0, 20.f);
				DrawDebugSolidBox(World, FBox(-Extent, Extent), Fill, FTransform(Rot, BoxCenter), true, -1.f, 0);
			}
			++PendingOutlineCount;
		}
	}

	TSharedRef<ITableRow> OnGenerateCheckRow(TSharedPtr<FEvsPanelCheckRow> Row, const TSharedRef<STableViewBase>& Owner)
	{
		return SNew(STableRow<TSharedPtr<FEvsPanelCheckRow>>, Owner)
			[
				SNew(STextBlock).Text(FText::FromString(Row->Text)).AutoWrapText(true)
			];
	}

	// 検査結果の行を選んだとき、対象（町・建物・街道）を上の一覧で選ぶ。対象が一覧に無ければ、関係する ID を順に試す。
	// 行に位置があれば、ビューポートの視点をその位置へ移す（通行検査の止まった場所なども。07「出力」、DEC-150）。
	bool SelectCheckTarget(const TSharedPtr<FEvsPanelCheckRow>& Row)
	{
		if (!Row.IsValid() || Row->bNotRun)
		{
			return false;
		}
		bool bSelected = SelectRow(Row->TargetId);
		for (int32 I = 0; !bSelected && I < Row->RelatedIds.Num(); ++I)
		{
			bSelected = SelectRow(Row->RelatedIds[I]);
		}
		UEvsWorldEditorSubsystem* Subsystem = GetSubsystem();
		if (Row->bHasLocation && Subsystem && Subsystem->IsOpen())
		{
			Subsystem->FocusViewportOnPoint(Row->LocationM);
			return true;
		}
		return bSelected;
	}

	// 取り消し・やり直しのあと、選んでいた行が無くなっていたら、その町を選ぶ。そのうえで検査して反映し直す。
	void AfterUndoRedo(const FString& Prefix, const FString& PreviousId, const FString& PreviousTownId)
	{
		if (!SelectRow(PreviousId))
		{
			SelectRow(PreviousTownId);
		}
		ApplyAndReport(Prefix);
	}

	FReply OnUndo()
	{
		UEvsWorldEditorSubsystem* Subsystem = GetSubsystem();
		const TSharedPtr<FEvsPanelItem> Selected = GetSelected();
		const FString PreviousId = Selected.IsValid() ? Selected->Id : FString();
		const FString PreviousTownId = Selected.IsValid() ? Selected->TownId : FString();
		FString Error;
		if (Subsystem && Subsystem->Undo(Error))
		{
			AfterUndoRedo(TEXT("取り消しました（未保存）"), PreviousId, PreviousTownId);
		}
		else
		{
			SetStatus(TEXT("取り消せません：") + (Subsystem ? Error : FString(TEXT("エディターの機能が見つかりません"))));
		}
		return FReply::Handled();
	}

	FReply OnRedo()
	{
		UEvsWorldEditorSubsystem* Subsystem = GetSubsystem();
		const TSharedPtr<FEvsPanelItem> Selected = GetSelected();
		const FString PreviousId = Selected.IsValid() ? Selected->Id : FString();
		const FString PreviousTownId = Selected.IsValid() ? Selected->TownId : FString();
		FString Error;
		if (Subsystem && Subsystem->Redo(Error))
		{
			AfterUndoRedo(TEXT("やり直しました（未保存）"), PreviousId, PreviousTownId);
		}
		else
		{
			SetStatus(TEXT("やり直せません：") + (Subsystem ? Error : FString(TEXT("エディターの機能が見つかりません"))));
		}
		return FReply::Handled();
	}

	// 選んだ行に出す右クリックの項目。町：建物を足す・町を足す・消す・視点・再レイアウト。建物：複製・世界固定・消す・視点。街道：消す・視点。
	TArray<EEvsContextAction> ContextActionsFor(const TSharedPtr<FEvsPanelItem>& Item) const
	{
		if (!Item.IsValid() || Item->bGroup)
		{
			return {};
		}
		if (Item->bOther)
		{
			return { EEvsContextAction::Focus };	// 門・川・山地・森・保護範囲：動かすのは取っ手か詳細パネル
		}
		if (Item->bEnemy)
		{
			return { EEvsContextAction::Remove, EEvsContextAction::Focus };	// 敵の群れ：消す・視点を移す（動かすのは矢印のボタン）
		}
		if (Item->bTown)
		{
			return { EEvsContextAction::AddBuilding, EEvsContextAction::AddTown, EEvsContextAction::Remove, EEvsContextAction::Focus, EEvsContextAction::Relayout, EEvsContextAction::ResetGates };
		}
		if (Item->bRoad)
		{
			TArray<EEvsContextAction> Road = { EEvsContextAction::Remove, EEvsContextAction::Focus, EEvsContextAction::AddWaypoint };
			const UEvsWorldEditorSubsystem* Subsystem = GetSubsystem();
			const FEvsConnectionDef* Connection = Subsystem ? Subsystem->GetDoc().Roads.Connections.FindByPredicate([&Item](const FEvsConnectionDef& C) { return C.Id == Item->Id; }) : nullptr;
			if (Connection && Connection->Waypoints.Num() > 0)
			{
				Road.Add(EEvsContextAction::RemoveWaypoint);
			}
			if (Connection && Connection->HasBridgeAt)
			{
				Road.Add(EEvsContextAction::ClearBridgeAt);
			}
			return Road;
		}
		return { EEvsContextAction::Duplicate, EEvsContextAction::ToggleWorldFixed, EEvsContextAction::Remove, EEvsContextAction::Focus };
	}

	FString ContextActionLabel(EEvsContextAction Action, const FEvsPanelItem& Item) const
	{
		switch (Action)
		{
		case EEvsContextAction::AddBuilding: return TEXT("この町に民家を足す");
		case EEvsContextAction::AddTown: return TEXT("この町の近くに町を足す");
		case EEvsContextAction::Remove: return Item.bTown ? TEXT("町を消す（建物・街道ごと）") : Item.bRoad ? TEXT("街道を消す") : Item.bEnemy ? TEXT("敵の群れを消す") : TEXT("建物を消す");
		case EEvsContextAction::Duplicate: return TEXT("建物を複製する");
		case EEvsContextAction::Focus: return TEXT("ここへ視点を移す");
		case EEvsContextAction::Relayout: return TEXT("町を再レイアウト（自動の街路と建物を作り直す）");
		case EEvsContextAction::ResetGates: return TEXT("門を付け直す（相手の町への方位へ）");
		case EEvsContextAction::AddWaypoint: return TEXT("中継点を足す（街道の中ほど。取っ手で動かせる）");
		case EEvsContextAction::RemoveWaypoint: return TEXT("最後の中継点を消す");
		case EEvsContextAction::ClearBridgeAt: return TEXT("橋の位置の固定を外す");
		case EEvsContextAction::ToggleWorldFixed:
		{
			const UEvsWorldEditorSubsystem* Subsystem = GetSubsystem();
			const FEvsBuildingDef* B = Subsystem ? Subsystem->GetDoc().FindBuilding(Item.Id) : nullptr;
			return (B && B->Placement == EEvsPlacement::WorldFixed) ? TEXT("世界固定を解除する（町と一緒に動く）") : TEXT("世界固定にする（町を動かしても動かない）");
		}
		default: return TEXT("");
		}
	}

	TSharedPtr<SWidget> OnContextMenu()
	{
		const TSharedPtr<FEvsPanelItem> Item = GetSelected();
		const TArray<EEvsContextAction> Actions = ContextActionsFor(Item);
		if (Actions.Num() == 0)
		{
			return nullptr;
		}
		FMenuBuilder Menu(true, nullptr);
		for (const EEvsContextAction Action : Actions)
		{
			Menu.AddMenuEntry(FText::FromString(ContextActionLabel(Action, *Item)), FText::GetEmpty(), FSlateIcon(),
				FUIAction(FExecuteAction::CreateLambda([this, Action]() { RunContextAction(Action); })));
		}
		return Menu.MakeWidget();
	}

	FReply RunContextAction(EEvsContextAction Action)
	{
		UEvsWorldEditorSubsystem* Subsystem = GetSubsystem();
		const TSharedPtr<FEvsPanelItem> Item = GetSelected();
		if (!Subsystem || !Subsystem->IsOpen() || !Item.IsValid() || !ContextActionsFor(Item).Contains(Action))
		{
			SetStatus(TEXT("一覧で、町・建物・街道を選んでから右クリックしてください"));
			return FReply::Handled();
		}
		FString Error;
		switch (Action)
		{
		case EEvsContextAction::AddBuilding:
			return OnAddBuilding(EEvsBuildingType::House);
		case EEvsContextAction::AddTown:
		{
			const FEvsTownDef* Town = Subsystem->GetDoc().FindTown(Item->Id);
			return Town ? AddTownNear(Town->Center + FVector2D(Town->RadiusM * 2.0 + 400.0, 0.0)) : FReply::Handled();
		}
		case EEvsContextAction::Remove:
			return OnRemoveSelected();
		case EEvsContextAction::Duplicate:
		{
			// 横・前後へ少しずつずらして、置ける所を探す（重なるなら次を試す）。
			const FVector2D Offsets[] = { FVector2D(0.0, 20.0), FVector2D(0.0, -20.0), FVector2D(20.0, 0.0), FVector2D(-20.0, 0.0), FVector2D(0.0, 35.0), FVector2D(0.0, -35.0), FVector2D(35.0, 0.0), FVector2D(-35.0, 0.0) };
			for (const FVector2D& Offset : Offsets)
			{
				FString NewId;
				if (Subsystem->DuplicateBuilding(Item->Id, Offset, NewId, Error))
				{
					RefreshList();
					SelectRow(NewId);
					ApplyAndReport(FString::Printf(TEXT("建物 %s を複製して %s を足しました（未保存）"), *Item->Id, *NewId));
					return FReply::Handled();
				}
			}
			SetStatus(TEXT("複製できません（近くに空きがありません）：") + Error);
			RefreshCheckList();
			return FReply::Handled();
		}
		case EEvsContextAction::Focus:
		{
			FVector Center;
			if (Item->bEnemy)
			{
				const FEvsWorldEnemyGroup* Enemy = Subsystem->GetDoc().Enemies.Groups.FindByPredicate([&Item](const FEvsWorldEnemyGroup& G) { return G.Id == Item->Id; });
				if (Enemy)
				{
					Center = Subsystem->FocusViewportOnPoint(Enemy->Center);
				}
				SetStatus(Enemy ? FString::Printf(TEXT("%s へ視点を移しました（%.0f, %.0f m）"), *Item->Id, Enemy->Center.X, Enemy->Center.Y) : FString::Printf(TEXT("%s がありません"), *Item->Id));
				return FReply::Handled();
			}
			SetStatus(Subsystem->FocusViewportOn(Item->HandleId, Center)
				? FString::Printf(TEXT("%s へ視点を移しました（%.0f, %.0f m）"), *Item->Id, Center.X / 100.0, Center.Y / 100.0)
				: FString::Printf(TEXT("%s の位置が分かりません（取っ手がありません）"), *Item->Id));
			return FReply::Handled();
		}
		case EEvsContextAction::Relayout:
			if (Subsystem->RelayoutTown(Item->Id, Error))
			{
				ApplyAndReport(FString::Printf(TEXT("町 %s を再レイアウトしました（手で置いた建物は残します。未保存）"), *Item->Id));
			}
			else
			{
				SetStatus(TEXT("再レイアウトできません：") + Error);
				RefreshCheckList();
			}
			return FReply::Handled();
		case EEvsContextAction::AddWaypoint:
		{
			// 街道の中ほど（計画の中心線の真ん中の点）に、最後の中継点として足す。
			const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Subsystem->GetDoc());
			const FEvsGenStrip* Road = Plan.Highways.FindByPredicate([&Item](const FEvsGenStrip& S) { return S.OwnerId == Item->Id; });
			const FEvsConnectionDef* Connection = Subsystem->GetDoc().Roads.Connections.FindByPredicate([&Item](const FEvsConnectionDef& C) { return C.Id == Item->Id; });
			if (!Road || Road->PointsM.Num() == 0 || !Connection)
			{
				SetStatus(TEXT("中継点を足せません：街道の線がありません"));
				return FReply::Handled();
			}
			if (Subsystem->AddWaypoint(Item->Id, Connection->Waypoints.Num(), Road->PointsM[Road->PointsM.Num() / 2], Error))
			{
				ApplyAndReport(FString::Printf(TEXT("街道 %s に中継点を足しました（未保存）"), *Item->Id));
			}
			else
			{
				SetStatus(TEXT("中継点を足せません：") + Error);
				RefreshCheckList();
			}
			return FReply::Handled();
		}
		case EEvsContextAction::RemoveWaypoint:
		{
			const FEvsConnectionDef* Connection = Subsystem->GetDoc().Roads.Connections.FindByPredicate([&Item](const FEvsConnectionDef& C) { return C.Id == Item->Id; });
			if (Connection && Subsystem->RemoveWaypoint(Item->Id, Connection->Waypoints.Num() - 1, Error))
			{
				ApplyAndReport(FString::Printf(TEXT("街道 %s の最後の中継点を消しました（未保存）"), *Item->Id));
			}
			else
			{
				SetStatus(TEXT("中継点を消せません：") + Error);
				RefreshCheckList();
			}
			return FReply::Handled();
		}
		case EEvsContextAction::ClearBridgeAt:
			if (Subsystem->ClearBridgeAt(Item->Id, Error))
			{
				ApplyAndReport(FString::Printf(TEXT("街道 %s の橋の位置の固定を外しました（未保存）"), *Item->Id));
			}
			else
			{
				SetStatus(TEXT("固定を外せません：") + Error);
				RefreshCheckList();
			}
			return FReply::Handled();
		case EEvsContextAction::ResetGates:
			if (Subsystem->ResetGates(Item->Id, Error))
			{
				ApplyAndReport(FString::Printf(TEXT("町 %s の門を付け直しました（未保存）"), *Item->Id));
			}
			else
			{
				SetStatus(TEXT("門を付け直せません：") + Error);
				RefreshCheckList();
			}
			return FReply::Handled();
		case EEvsContextAction::ToggleWorldFixed:
		{
			const FEvsBuildingDef* B = Subsystem->GetDoc().FindBuilding(Item->Id);
			const bool bFix = !(B && B->Placement == EEvsPlacement::WorldFixed);
			const FString Id = Item->Id;
			if (Subsystem->SetBuildingWorldFixed(Id, bFix, Error))
			{
				ApplyAndReport(FString::Printf(TEXT("建物 %s を%s（未保存）"), *Id, bFix ? TEXT("世界固定にしました") : TEXT("世界固定から外しました")));
			}
			else
			{
				SetStatus(TEXT("変えられません：") + Error);
				RefreshCheckList();
			}
			return FReply::Handled();
		}
		default:
			return FReply::Handled();
		}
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
		// レベルに生成物があれば、意味データと比べる（04「版と競合」）。最新なら作り直さない。古ければ知らせるだけで、自動では作り直さない。
		UEvsWorldEditorSubsystem* Subsystem = GetSubsystem();
		FString AppliedHash, DocHash;
		const UEvsWorldEditorSubsystem::ELevelState State = Subsystem ? Subsystem->GetLevelState(AppliedHash, DocHash) : UEvsWorldEditorSubsystem::ELevelState::NoGenerated;
		if (State == UEvsWorldEditorSubsystem::ELevelState::UpToDate && Subsystem->AdoptLevel())
		{
			Subsystem->RunCheck();
			RefreshCheckList();
			SetStatus(Prefix + TEXT("。レベルの生成物は意味データと一致しているので、作り直しませんでした。") + MakeCheckSummary(Subsystem->GetLastCheck()));
			return;
		}
		if (State == UEvsWorldEditorSubsystem::ELevelState::Stale)
		{
			Subsystem->RunCheck();
			RefreshCheckList();
			SetStatus(FString::Printf(TEXT("%s。生成物が古い：レベルの生成物（計画 %s）が、意味データ（計画 %s）と合いません。「全再生成」で作り直してください（自動では作り直しません）。%s"),
				*Prefix, *AppliedHash.Left(8), *DocHash.Left(8), *MakeCheckSummary(Subsystem->GetLastCheck())));
			return;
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
		if (Subsystem->ImportMapImageAsNewWorld(ImagePath, WorldId, Summary, Errors, ArrangeStrengthBox->GetValue(), ArrangeSeedBox->GetValue()))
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
		if (!Subsystem || !Selected.IsValid() || Selected->TownId.IsEmpty())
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
			RefreshCheckList();	// 検査で断られたときは、何が悪かったかを検査の一覧に出す
		}
		return FReply::Handled();
	}

	FReply OnMoveSelected(double DX, double DY)
	{
		UEvsWorldEditorSubsystem* Subsystem = GetSubsystem();
		const TSharedPtr<FEvsPanelItem> Selected = GetSelected();
		if (!Subsystem || !Selected.IsValid() || Selected->bGroup)
		{
			SetStatus(TEXT("一覧で、動かす町か建物を選んでください"));
			return FReply::Handled();
		}
		if (Selected->bOther)
		{
			SetStatus(FString::Printf(TEXT("%s はこのボタンでは動かせません（ビューポートの取っ手か、詳細パネルで変えてください）"), *Selected->Id));
			return FReply::Handled();
		}
		if (Selected->bEnemy)
		{
			// 敵の群れは 5m ずつ動かす（建物と同じ）。
			FString EnemyError = TEXT("敵の群れがありません");
			const FEvsWorldEnemyGroup* Enemy = Subsystem->GetDoc().Enemies.Groups.FindByPredicate([&Selected](const FEvsWorldEnemyGroup& G) { return G.Id == Selected->Id; });
			if (Enemy && Subsystem->MoveEnemyGroup(Selected->Id, Enemy->Center + FVector2D(DX, DY), EnemyError))
			{
				ApplyAndReport(FString::Printf(TEXT("%s を動かしました（未保存）"), *Selected->Id));
			}
			else
			{
				SetStatus(TEXT("動かせません：") + EnemyError);
				RefreshCheckList();
			}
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
			RefreshCheckList();	// 検査で断られたときは、何が悪かったかを検査の一覧に出す
		}
		return FReply::Handled();
	}

	// 選んだ物を消す。町なら、一緒に消える物の一覧を確かめてから消す（04「町を消すときは…確認の画面に出す」）。街道なら接続を消す。
	FReply OnRemoveSelected()
	{
		UEvsWorldEditorSubsystem* Subsystem = GetSubsystem();
		const TSharedPtr<FEvsPanelItem> Selected = GetSelected();
		if (!Subsystem || !Selected.IsValid() || Selected->bGroup)
		{
			SetStatus(TEXT("一覧で、消す町・建物・街道を選んでください（自動で並べた建物は一覧に出ません）"));
			return FReply::Handled();
		}
		if (Selected->bOther)
		{
			SetStatus(FString::Printf(TEXT("%s はこのボタンでは消せません（ビューポートで取っ手を選んで Delete キーで消してください）"), *Selected->Id));
			return FReply::Handled();
		}
		if (Selected->bEnemy)
		{
			return OnRemoveSelectedEnemy();
		}
		FString Error;
		if (Selected->bTown)
		{
			// 写しの上で消して、一緒に消える物を調べる。
			FEvsWorldDoc Probe = Subsystem->GetDoc();
			TArray<FString> WillRemove;
			if (!EvsWorldEdit::RemoveTown(Probe, Selected->Id, WillRemove, Error))
			{
				SetStatus(TEXT("消せません：") + Error);
				return FReply::Handled();
			}
			if (!FApp::IsUnattended() && FMessageDialog::Open(EAppMsgType::YesNo,
				FText::FromString(FString::Printf(TEXT("町 %s を消すと、次の %d 個も一緒に消えます。消しますか？\n\n%s"), *Selected->Id, WillRemove.Num() - 1, *FString::Join(WillRemove, TEXT("、"))))) != EAppReturnType::Yes)
			{
				SetStatus(TEXT("町を消すのをやめました"));
				return FReply::Handled();
			}
			TArray<FString> Removed;
			if (Subsystem->RemoveTown(Selected->Id, Removed, Error))
			{
				RefreshList();
				ApplyAndReport(FString::Printf(TEXT("町 %s を消しました（一緒に消えた物 %d 個：%s。未保存）"), *Selected->Id, Removed.Num() - 1, *FString::Join(Removed, TEXT("、"))));
			}
			else
			{
				SetStatus(TEXT("消せません：") + Error);
				RefreshCheckList();
			}
			return FReply::Handled();
		}
		if (Selected->bRoad)
		{
			if (Subsystem->RemoveConnection(Selected->Id, Error))
			{
				RefreshList();
				ApplyAndReport(FString::Printf(TEXT("街道の接続 %s を消しました（未保存）"), *Selected->Id));
			}
			else
			{
				SetStatus(TEXT("消せません：") + Error);
				RefreshCheckList();
			}
			return FReply::Handled();
		}
		const FString TownId = Selected->TownId;
		if (Subsystem->RemoveBuilding(Selected->Id, Error))
		{
			SelectRow(TownId);	// 消した建物の町を選び、続けて操作できるようにする
			ApplyAndReport(FString::Printf(TEXT("%s を消しました（未保存）"), *Selected->Id));
		}
		else
		{
			SetStatus(TEXT("消せません：") + Error);
			RefreshCheckList();	// 検査で断られたときは、何が悪かったかを検査の一覧に出す
		}
		return FReply::Handled();
	}

	FReply OnAddTownAtCamera()
	{
		FVector2D Center = FVector2D::ZeroVector;
		if (GCurrentLevelEditingViewportClient)
		{
			const FVector Camera = GCurrentLevelEditingViewportClient->GetViewLocation();
			Center = FVector2D(Camera.X * 0.01, Camera.Y * 0.01);
		}
		return AddTownNear(Center);
	}

	// 検査だけ実行（05 の上の並び）：反映せずに検査し、一覧を更新する。
	FReply OnCheckOnly()
	{
		UEvsWorldEditorSubsystem* Subsystem = GetSubsystem();
		if (!Subsystem || !Subsystem->IsOpen())
		{
			SetStatus(TEXT("先に世界を開いてください"));
			return FReply::Handled();
		}
		const FEvsCheckReport& Report = Subsystem->RunCheck();
		RefreshCheckList();
		SetStatus(TEXT("検査だけ実行しました（反映はしていません）。") + MakeCheckSummary(Report));
		return FReply::Handled();
	}

	// 紙の地図を焼く（14.08.04。DEC-246）。いま開いている文書から新しい版として焼き、結果をお知らせに出す。処理は EvsPaperMapBake::BakeOpenDoc。
	FReply OnBakePaperMap()
	{
		const UEvsWorldEditorSubsystem* Subsystem = GetSubsystem();
		FEvsPaperMapBakeResult Result;
		const FEvsWorldDoc Empty;
		SetStatus(EvsPaperMapBake::BakeOpenDoc(Subsystem ? Subsystem->GetDoc() : Empty, Subsystem && Subsystem->IsOpen(), FEvsPaperMapBakeOptions(), Result));
		return FReply::Handled();
	}

	FReply OnSetWorldSeed()
	{
		UEvsWorldEditorSubsystem* Subsystem = GetSubsystem();
		if (!Subsystem || !Subsystem->IsOpen())
		{
			SetStatus(TEXT("先に世界を開いてください"));
			return FReply::Handled();
		}
		FString Error;
		const int64 Seed = WorldSeedBox->GetValue();
		if (Subsystem->SetWorldSeed(Seed, Error))
		{
			ApplyAndReport(FString::Printf(TEXT("世界の種を %lld に変えました（全部を作り直します。未保存）"), Seed));
		}
		else
		{
			SetStatus(TEXT("世界の種を変えられません：") + Error);
			RefreshCheckList();
		}
		return FReply::Handled();
	}

	FReply OnExpand()
	{
		UEvsWorldEditorSubsystem* Subsystem = GetSubsystem();
		if (!Subsystem || !Subsystem->IsOpen())
		{
			SetStatus(TEXT("先に世界を開いてください"));
			return FReply::Handled();
		}
		static const TCHAR* Modes[] = { TEXT("border"), TEXT("border"), TEXT("spacing"), TEXT("spacing") };
		const int32 Size = Subsystem->GetDoc().World.SizeM;
		const int32 Sizes[] = { 8064, 16128, Size * 2, Size * 4 };
		const int32 Choice = FMath::Clamp(ExpandChoice, 0, 3);
		FString NewId, Summary, Error;
		SetStatus(Subsystem->ExpandToNewWorld(Modes[Choice], Sizes[Choice], NewId, Summary, Error) ? Summary : TEXT("マップを広げられません：") + Error);
		return FReply::Handled();
	}

	FReply OnAddProtectAtCamera()
	{
		FVector2D Center = FVector2D::ZeroVector;
		if (GCurrentLevelEditingViewportClient)
		{
			const FVector Camera = GCurrentLevelEditingViewportClient->GetViewLocation();
			Center = FVector2D(Camera.X * 0.01, Camera.Y * 0.01);
		}
		return AddProtectNear(Center);
	}

	// Near を中心に 40m 四方の保護範囲を足す（DEC-147）。町や街道と競合して断られたら、近い順に 100m おきの場所を試す（最大 5×5）。
	// 頂点は取っ手で動かし、決まり（地形を守る・道／植生／建物を置かない）は頂点の取っ手の詳細パネルで変える。
	FReply AddProtectNear(const FVector2D& Near)
	{
		UEvsWorldEditorSubsystem* Subsystem = GetSubsystem();
		if (!Subsystem || !Subsystem->IsOpen())
		{
			SetStatus(TEXT("先に世界を開いてください"));
			return FReply::Handled();
		}
		TArray<FVector2D> Candidates;
		for (int32 Y = -2; Y <= 2; ++Y)
		{
			for (int32 X = -2; X <= 2; ++X)
			{
				Candidates.Add(Near + FVector2D(X * 100.0, Y * 100.0));
			}
		}
		Candidates.Sort([&Near](const FVector2D& A, const FVector2D& B) { return FVector2D::DistSquared(A, Near) < FVector2D::DistSquared(B, Near); });
		FString Error;
		for (const FVector2D& C : Candidates)
		{
			const TArray<FVector2D> Square = { C + FVector2D(-20.0, -20.0), C + FVector2D(20.0, -20.0), C + FVector2D(20.0, 20.0), C + FVector2D(-20.0, 20.0) };
			FString AreaId;
			if (Subsystem->AddProtectArea(Square, AreaId, Error))
			{
				ApplyAndReport(FString::Printf(TEXT("保護範囲 %s を (%.0f, %.0f) に足しました（40m 四方。未保存）"), *AreaId, C.X, C.Y));
				return FReply::Handled();
			}
		}
		SetStatus(TEXT("保護範囲を足せません：") + Error);
		RefreshCheckList();
		return FReply::Handled();
	}

	// ---- 敵の群れ（enemies.json）----
	// 図鑑の敵（unit_types.json の team が Enemy）の一覧を、まだ読んでいなければ読む。読めなければ空のまま（種類を選べない）。
	void EnsureEnemyTypes()
	{
		if (!bEnemyTypesLoaded)
		{
			bEnemyTypesLoaded = true;
			FString Error;
			if (!EvsWorldEnemies::ReadEnemyTypes(EvsWorldEnemies::DefaultUnitTypesPath(), EnemyTypes, Error))
			{
				EnemyTypes.Reset();
				UE_LOG(LogEvsEditor, Warning, TEXT("図鑑の敵の一覧を読めません：%s"), *Error);
			}
		}
	}

	// 種類の選択肢を作り直す（「名前（id）」）。選んでいた種類は、同じ id があれば選び直す。
	void RefreshEnemyTypeOptions()
	{
		EnsureEnemyTypes();
		FString KeepId;
		if (EnemyTypeIds.IsValidIndex(EnemyTypeChoice))
		{
			KeepId = EnemyTypeIds[EnemyTypeChoice];
		}
		EnemyTypeOptions.Reset();
		EnemyTypeIds.Reset();
		for (const FEvsEnemyTypeInfo& Type : EnemyTypes)
		{
			EnemyTypeOptions.Add(MakeShared<FString>(FString::Printf(TEXT("%s（%s）"), *Type.Name, *Type.Id)));
			EnemyTypeIds.Add(Type.Id);
		}
		EnemyTypeChoice = KeepId.IsEmpty() ? INDEX_NONE : EnemyTypeIds.IndexOfByKey(KeepId);
		if (EnemyTypeCombo.IsValid())
		{
			EnemyTypeCombo->RefreshOptions();
		}
	}

	// 種類の欄で選んでいる図鑑の敵の id。選んでいなければ空。
	FString GetChosenEnemyTypeId()
	{
		if (EnemyTypeIds.Num() == 0)
		{
			RefreshEnemyTypeOptions();
		}
		return EnemyTypeIds.IsValidIndex(EnemyTypeChoice) ? EnemyTypeIds[EnemyTypeChoice] : FString();
	}

	FReply OnAddEnemyAtCamera()
	{
		FVector2D Center = FVector2D::ZeroVector;
		if (GCurrentLevelEditingViewportClient)
		{
			const FVector Camera = GCurrentLevelEditingViewportClient->GetViewLocation();
			Center = FVector2D(Camera.X * 0.01, Camera.Y * 0.01);
		}
		return AddEnemyAt(Center);
	}

	// Center に、欄の種類・数・散らばりで群れを足す。種類を選んでいなければ足さない。
	// 町の円の中でも断らない（検査が注意として知らせる）。図鑑に無い種類は、検査で誤りになり、断られる。
	FReply AddEnemyAt(const FVector2D& Center)
	{
		UEvsWorldEditorSubsystem* Subsystem = GetSubsystem();
		if (!Subsystem || !Subsystem->IsOpen())
		{
			SetStatus(TEXT("先に世界を開いてください"));
			return FReply::Handled();
		}
		const FString TypeId = GetChosenEnemyTypeId();
		if (TypeId.IsEmpty())
		{
			SetStatus(TEXT("敵の群れを足せません：先に「種類」で図鑑の敵を選んでください"));
			return FReply::Handled();
		}
		FString GroupId, Error;
		if (Subsystem->AddEnemyGroup(TypeId, EnemyCountBox->GetValue(), Center, EnemySpreadBox->GetValue(), GroupId, Error))
		{
			RefreshList();
			SelectRow(GroupId);
			ApplyAndReport(FString::Printf(TEXT("敵の群れ %s（%s ×%d）を (%.0f, %.0f) に足しました（未保存）"), *GroupId, *TypeId, EnemyCountBox->GetValue(), Center.X, Center.Y));
		}
		else
		{
			SetStatus(TEXT("敵の群れを足せません：") + Error);
			RefreshCheckList();
		}
		return FReply::Handled();
	}

	// 選んだ群れに、欄の種類（選んでいれば）・数・散らばりを当てる。
	FReply OnSetSelectedEnemy()
	{
		UEvsWorldEditorSubsystem* Subsystem = GetSubsystem();
		const TSharedPtr<FEvsPanelItem> Selected = GetSelected();
		if (!Subsystem || !Subsystem->IsOpen())
		{
			SetStatus(TEXT("先に世界を開いてください"));
			return FReply::Handled();
		}
		if (!Selected.IsValid() || !Selected->bEnemy)
		{
			SetStatus(TEXT("一覧で、変える敵の群れを選んでください"));
			return FReply::Handled();
		}
		EvsWorldEdit::FEnemyGroupSettings Settings;
		const FString TypeId = GetChosenEnemyTypeId();
		if (!TypeId.IsEmpty())
		{
			Settings.UnitType = TypeId;
		}
		Settings.Count = EnemyCountBox->GetValue();
		Settings.SpreadM = EnemySpreadBox->GetValue();
		FString Error;
		if (Subsystem->SetEnemyGroup(Selected->Id, Settings, Error))
		{
			RefreshList();
			SelectRow(Selected->Id);
			ApplyAndReport(FString::Printf(TEXT("敵の群れ %s を変えました（数 %d・散らばり %.0fm。未保存）"), *Selected->Id, EnemyCountBox->GetValue(), EnemySpreadBox->GetValue()));
		}
		else
		{
			SetStatus(TEXT("変えられません：") + Error);
			RefreshCheckList();
		}
		return FReply::Handled();
	}

	FReply OnRemoveSelectedEnemy()
	{
		UEvsWorldEditorSubsystem* Subsystem = GetSubsystem();
		const TSharedPtr<FEvsPanelItem> Selected = GetSelected();
		if (!Subsystem || !Subsystem->IsOpen())
		{
			SetStatus(TEXT("先に世界を開いてください"));
			return FReply::Handled();
		}
		if (!Selected.IsValid() || !Selected->bEnemy)
		{
			SetStatus(TEXT("一覧で、消す敵の群れを選んでください"));
			return FReply::Handled();
		}
		FString Error;
		if (Subsystem->RemoveEnemyGroup(Selected->Id, Error))
		{
			RefreshList();
			ApplyAndReport(FString::Printf(TEXT("敵の群れ %s を消しました（未保存）"), *Selected->Id));
		}
		else
		{
			SetStatus(TEXT("消せません：") + Error);
			RefreshCheckList();
		}
		return FReply::Handled();
	}

	// Near を中心に町を足す。置けなければ、近い順に 200m おきの場所を試す（最大 7×7）。
	FReply AddTownNear(const FVector2D& Near)
	{
		UEvsWorldEditorSubsystem* Subsystem = GetSubsystem();
		if (!Subsystem || !Subsystem->IsOpen())
		{
			SetStatus(TEXT("先に世界を開いてください"));
			return FReply::Handled();
		}
		TArray<FVector2D> Candidates;
		for (int32 Y = -3; Y <= 3; ++Y)
		{
			for (int32 X = -3; X <= 3; ++X)
			{
				Candidates.Add(Near + FVector2D(X * 200.0, Y * 200.0));
			}
		}
		Candidates.Sort([&Near](const FVector2D& A, const FVector2D& B) { return FVector2D::DistSquared(A, Near) < FVector2D::DistSquared(B, Near); });
		FString Error;
		for (const FVector2D& Center : Candidates)
		{
			FString TownId;
			if (Subsystem->AddTown(Center, 120.0, TownId, Error))
			{
				RefreshList();
				SelectRow(TownId);
				ApplyAndReport(FString::Printf(TEXT("町 %s を (%.0f, %.0f) に足しました（半径 120m。未保存）"), *TownId, Center.X, Center.Y));
				return FReply::Handled();
			}
		}
		SetStatus(TEXT("町を足せません（近くに置ける場所がありません）：") + Error);
		RefreshCheckList();
		return FReply::Handled();
	}

	FReply OnMarkConnectFrom()
	{
		const TSharedPtr<FEvsPanelItem> Selected = GetSelected();
		if (!Selected.IsValid() || !Selected->bTown)
		{
			SetStatus(TEXT("一覧で、街道の起点にする町を選んでください"));
			return FReply::Handled();
		}
		ConnectFromTown = Selected->Id;
		SetStatus(FString::Printf(TEXT("町 %s を街道の起点にしました。つなぐ相手の町を選んで「起点の町と選んだ町を街道でつなぐ」を押してください"), *ConnectFromTown));
		return FReply::Handled();
	}

	FReply OnConnectTo()
	{
		UEvsWorldEditorSubsystem* Subsystem = GetSubsystem();
		const TSharedPtr<FEvsPanelItem> Selected = GetSelected();
		if (!Subsystem || ConnectFromTown.IsEmpty() || !Selected.IsValid() || !Selected->bTown)
		{
			SetStatus(TEXT("先に「選んだ町を街道の起点にする」を押し、つなぐ相手の町を一覧で選んでください"));
			return FReply::Handled();
		}
		FString ConnectionId, Error;
		if (Subsystem->AddConnection(ConnectFromTown, Selected->Id, ConnectionId, Error))
		{
			const FString From = ConnectFromTown;
			ConnectFromTown.Reset();
			RefreshList();
			ApplyAndReport(FString::Printf(TEXT("町 %s と %s を街道 %s でつなぎました（未保存）"), *From, *Selected->Id, *ConnectionId));
		}
		else
		{
			SetStatus(TEXT("つなげません：") + Error);
			RefreshCheckList();
		}
		return FReply::Handled();
	}

	FString ConnectFromTown;
	TArray<TSharedPtr<FEvsPanelItem>> Items;		// 要素の行（見出しを除く）。ID で探すため
	TArray<TSharedPtr<FEvsPanelItem>> RootItems;	// 木の根（世界）
	TSet<FString> CollapsedKeys;					// 閉じた見出し・行の鍵
	TSharedPtr<STreeView<TSharedPtr<FEvsPanelItem>>> ListView;
	TSharedPtr<SEditableTextBox> WorldIdBox;
	TSharedPtr<SEditableTextBox> NewWorldIdBox;
	TSharedPtr<SEditableTextBox> NewWorldNameBox;
	TSharedPtr<SSpinBox<int32>> NewWorldSeedBox;
	TSharedPtr<SSpinBox<int32>> WorldSeedBox;
	TSharedPtr<SComboBox<TSharedPtr<FString>>> ExpandCombo;
	// 敵の群れの入力欄（種類の選択肢は unit_types.json の図鑑の敵。EnemyTypeIds は選択肢と同じ並びの id）。
	TSharedPtr<SComboBox<TSharedPtr<FString>>> EnemyTypeCombo;
	TSharedPtr<SSpinBox<int32>> EnemyCountBox;
	TSharedPtr<SSpinBox<double>> EnemySpreadBox;
	TArray<TSharedPtr<FString>> EnemyTypeOptions;
	TArray<FString> EnemyTypeIds;
	int32 EnemyTypeChoice = INDEX_NONE;
	TArray<FEvsEnemyTypeInfo> EnemyTypes;
	bool bEnemyTypesLoaded = false;
	TArray<TSharedPtr<FString>> ExpandOptions = { MakeShared<FString>(TEXT("外周を足して 8064m")), MakeShared<FString>(TEXT("外周を足して 16128m")),
		MakeShared<FString>(TEXT("間隔を 2 倍に広げる")), MakeShared<FString>(TEXT("間隔を 4 倍に広げる")) };
	int32 ExpandChoice = 0;
	TSharedPtr<SSpinBox<double>> ArrangeStrengthBox;
	TSharedPtr<SSpinBox<int32>> ArrangeSeedBox;
	TSharedPtr<SComboBox<TSharedPtr<FString>>> WorldCombo;
	TArray<TSharedPtr<FString>> WorldIdOptions;
	TSharedPtr<STextBlock> StatusText;
	TArray<TSharedPtr<FEvsPanelCheckRow>> CheckRows;
	TSharedPtr<SListView<TSharedPtr<FEvsPanelCheckRow>>> CheckListView;
	TSharedPtr<STextBlock> CheckSummaryText;
	TSharedPtr<STextBlock> FixSummaryText;
	TSharedPtr<SVerticalBox> FixBox;
	TArray<FString> FixButtonTexts;
	bool bShowPending = false;
	int32 PendingOutlineCount = 0;
	FDelegateHandle ChangedHandle;
	FDelegateHandle HandleEditHandle;
	FDelegateHandle NavCheckHandle;
	FDelegateHandle HandleSelectedHandle;
	bool bSyncingSelection = false;
};


#undef LOCTEXT_NAMESPACE
