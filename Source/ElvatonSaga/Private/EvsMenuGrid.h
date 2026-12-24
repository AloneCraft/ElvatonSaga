#pragma once

#include "CoreMinimal.h"
#include "EvsGrid.h"

class UGameInstance;

// 仲間・装備・持ち物の表の中身と、表からの操作（DEC-428）。
namespace EvsMenuGrid
{
	extern const FName Party;
	extern const FName Equip;
	extern const FName Items;

	struct FModel
	{
		FName Screen;
		TArray<EvsGrid::FColumn> Columns;
		TArray<EvsGrid::FRow> Rows;		// 絞り込む前の全部
		TArray<int32> Shown;			// 絞り込んで並べ替えた後の行の番号
		int32 Cursor = -1;				// 矢印キーで選んでいる行の番号
		const EvsGrid::FRow* Find(int32 Id) const { return Rows.FindByPredicate([Id](const EvsGrid::FRow& R) { return R.Id == Id; }); }
	};

	// いま開いている画面の表。表を出さない画面では None。
	FName ScreenOf(const UGameInstance* GameInstance);
	bool Build(const UGameInstance* GameInstance, FName Screen, FModel& Out);
	// 仲間と装備の並び（キーの操作でも、見えている順で動くように）。
	TArray<int32> ApplyPersonView(const UGameInstance* GameInstance, const TArray<int32>& Base);
	// 持ち物の矢印キー：見えている順に 1 つ動かす。
	void MoveItemCursor(UGameInstance* GameInstance, int32 Direction);

	// マスを押したときの選択肢。空なら、押しても何も出ない。
	struct FChoice
	{
		FString Label;
		TFunction<void()> Run;
		FString Preview;	// 装備の候補：付けると能力がどう変わるか。ほかは空
	};
	// Targets は変える人（押した行が選びに入っていれば、選び全部）。
	TArray<FChoice> CellChoices(UGameInstance* GameInstance, const FModel& Model, int32 RowId, int32 Column);
	// 「仲間」の表の下に出す、選んでいる人の詳しい欄（DEC-345。4 行）。
	FString PersonDetail(const UGameInstance* GameInstance);
	// 「装備」の表の下に出す、いま選んでいる欄の次の候補と、付けたときの能力の変わり方（2 行）。替える物が無ければ空。
	FString EquipPreview(const UGameInstance* GameInstance);
	// 見出しの「行動」の号令（追従・攻撃・待機）。選んだ人がいればその人、いなければ表に出ている全員。
	TArray<FChoice> HeaderChoices(UGameInstance* GameInstance, const FModel& Model, int32 Column);
}
