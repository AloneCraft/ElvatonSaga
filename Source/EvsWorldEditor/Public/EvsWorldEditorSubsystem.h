#pragma once

#include "CoreMinimal.h"
#include "EditorSubsystem.h"
#include "Commandlets/Commandlet.h"
#include "EvsWorldDoc.h"
#include "EvsWorldApplier.h"
#include "EvsWorldEditorSubsystem.generated.h"

EVSWORLDEDITOR_API DECLARE_LOG_CATEGORY_EXTERN(LogEvsEditor, Log, All);

class AEvsGeneratedActor;

DECLARE_MULTICAST_DELEGATE(FEvsOnWorldDocChanged);

// レベルエディターの中心（仕様書 22、実装仕様 M1_レベルエディター）。
// 意味データ（WorldData/<世界ID>/）を開き、編集操作を受け付け、保存する。
//
// 【暫定】形だけ（実装計画「段階1 の残り」3 番）。
//   できること：開く・保存、建物を足す・動かす・消す、町を動かす、
//               生成して反映（Landscape の高さ・町のならし・まっすぐな街路と街道・建物。EvsWorldGen と EvsWorldApplier）。
//   未実装：川・橋・植生の生成、自動整合と検査（CHK-03〜12）、増分の反映、取っ手による操作、取り消し（Undo）、不合格のときの修正候補。
// 置き換える条件：実装計画の段階3 でレベルエディターを作り込むとき。
UCLASS()
class EVSWORLDEDITOR_API UEvsWorldEditorSubsystem : public UEditorSubsystem
{
	GENERATED_BODY()

public:
	static FString GetWorldDirectory(const FString& WorldId);
	// WorldData の下にある世界の ID（world.json があるフォルダー。Sources など世界でないものは含めない）。名前順。
	static TArray<FString> ListWorldIds();
	// 取り込みの既定の新しい世界ID。W2、W3、… のうち、まだ無い最初のもの。
	static FString SuggestNewWorldId();
	// 新しい世界ID として使えるか。使えなければ理由を OutError へ入れる（空・英数字以外・T1・すでにあるフォルダーは不可）。
	static bool IsValidNewWorldId(const FString& WorldId, FString& OutError);

	// 地図画像（PNG）から新しい世界 WorldData/<WorldId> を作り、その世界を開く。
	// 同じIDの世界やフォルダーがあれば何も書かずに断る（T1 と既存の世界は上書きしない）。失敗したら作りかけのフォルダーを消す。
	// 開いたあとの「反映」は呼ばない（専用タブの「開く」と同じく、呼び出し側が反映する）。
	bool ImportMapImageAsNewWorld(const FString& ImagePath, const FString& WorldId, FString& OutSummary, TArray<FString>& OutErrors);

	bool OpenWorld(const FString& WorldId, TArray<FString>& OutErrors);
	bool SaveWorld(TArray<FString>& OutErrors);
	void CloseWorld();

	bool IsOpen() const { return bOpen; }
	bool IsDirty() const { return bDirty; }
	const FEvsWorldDoc& GetDoc() const { return Doc; }

	// 編集操作。成立しなければ文書を変えず、理由を返す。
	bool AddBuilding(const FString& TownId, EEvsBuildingType Type, const FVector2D& LocalPos, double LocalYawDeg, FString& OutBuildingId, FString& OutError);
	// 町の中の空いている場所を探して足す。
	bool AddBuildingAtFreeSpot(const FString& TownId, EEvsBuildingType Type, FString& OutBuildingId, FString& OutError);
	// 街路・計画のほかの建物（自動で並べたものを含む）にかかるなら、動かさずに断る（DEC-094）。
	bool MoveBuilding(const FString& BuildingId, const FVector2D& NewLocalPos, double NewLocalYawDeg, FString& OutError);
	bool RemoveBuilding(const FString& BuildingId, FString& OutError);
	bool MoveTown(const FString& TownId, const FVector2D& NewCenter, FString& OutError);

	// 生成して、開いているレベルへ反映する（毎回すべて作り直す）。生成物はレベルと一緒に保存される。
	// bWriteLandscape が false なら、建物・街路・街道だけを置き直す（自動試験の短縮用）。
	FEvsApplyResult ApplyToLevel(bool bWriteLandscape = true);
	// 生成物（建物・街路・街道）を消す。Landscape は残す。
	int32 ClearGenerated();
	const FEvsApplyResult& GetLastApply() const { return LastApply; }

	FEvsOnWorldDocChanged OnDocChanged;

private:
	void MarkChanged();

	FEvsWorldDoc Doc;
	bool bOpen = false;
	bool bDirty = false;
	FEvsApplyResult LastApply;
};

// 画面なしの実行入口（実装仕様 M1_レベルエディター/05「コマンドレット」）。
//   UnrealEditor-Cmd.exe <uproject> -run=EvsWorld -world=T1 -op=check
// 【暫定】いまあるのは check（読み込みと制約の検査）だけ。hash・edit・expand・bench は未実装で、指定するとエラーで終わる。
// 終了コード：すべて合格 0、不合格あり 1、実行できない 2。
UCLASS()
class EVSWORLDEDITOR_API UEvsWorldCommandlet : public UCommandlet
{
	GENERATED_BODY()
public:
	virtual int32 Main(const FString& Params) override;
};
