#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "EvsGrid.h"
#include "EvsGridSubsystem.generated.h"

// 表の見え方（並べ替え・絞り込み）と、矩形で選んだ行を持つ（DEC-428）。保存はしない。
UCLASS()
class UEvsGridSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	EvsGrid::FView& View(FName Screen) { return Views.FindOrAdd(Screen); }

	// 選び（行の番号）。画面が変われば空になる。
	const TSet<int32>& GetSelection(FName Screen) const { static const TSet<int32> None; return Screen == SelectionScreen ? Selection : None; }
	void SetSelection(FName Screen, const TSet<int32>& Ids) { SelectionScreen = Screen; Selection = Ids; }
	void ClearSelection() { Selection.Reset(); }

private:
	TMap<FName, EvsGrid::FView> Views;
	TSet<int32> Selection;
	FName SelectionScreen;
};
