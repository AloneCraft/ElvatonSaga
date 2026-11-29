#pragma once

#include "CoreMinimal.h"
#include "EditorSubsystem.h"
#include "Commandlets/Commandlet.h"
#include "EvsWorldDoc.h"
#include "EvsWorldApplier.h"
#include "EvsWorldCheck.h"
#include "EvsWorldEditorSubsystem.generated.h"

EVSWORLDEDITOR_API DECLARE_LOG_CATEGORY_EXTERN(LogEvsEditor, Log, All);

class AEvsGeneratedActor;

DECLARE_MULTICAST_DELEGATE(FEvsOnWorldDocChanged);

// 検査の結果（誤り・注意の一覧と、未確認の一覧）。Issues が空でも、NotRun があれば「合格」とは読ませない（実装仕様 04）。
struct EVSWORLDEDITOR_API FEvsCheckReport
{
	TArray<FEvsCheckIssue> Issues;
	TArray<FEvsCheckNotRun> NotRun;
	bool bRan = false;	// 一度でも検査したか

	int32 CountErrors() const;
	int32 CountWarnings() const;
	bool HasError() const { return CountErrors() > 0; }
};

// レベルエディターの中心（仕様書 22、実装仕様 M1_レベルエディター）。
// 意味データ（WorldData/<世界ID>/）を開き、編集操作を受け付け、保存する。
//
// 【暫定】形だけ（実装計画「段階1 の残り」3 番）。
//   できること：開く・保存、建物を足す・動かす・消す、町を動かす、
//               生成して反映（Landscape の高さ・町のならし・まっすぐな街路と街道・建物。EvsWorldGen と EvsWorldApplier）。
//               検査（RunCheck。専用タブが反映の前に呼び、誤りがあれば反映しない）、取り消し・やり直し（文書の写しの積み）。
//   未実装：川・橋・植生の生成、増分の反映、取っ手による操作、不合格のときの修正候補、町を足す・消す。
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
	// ArrangeStrength・ArrangeSeed はアレンジ（DEC-124）の混ぜ具合（0〜1。0 は画像のまま）と種。
	bool ImportMapImageAsNewWorld(const FString& ImagePath, const FString& WorldId, FString& OutSummary, TArray<FString>& OutErrors, double ArrangeStrength = 0.0, int64 ArrangeSeed = 1);

	bool OpenWorld(const FString& WorldId, TArray<FString>& OutErrors);
	bool SaveWorld(TArray<FString>& OutErrors);
	void CloseWorld();

	bool IsOpen() const { return bOpen; }
	bool IsDirty() const { return bDirty; }
	const FEvsWorldDoc& GetDoc() const { return Doc; }

	// 編集操作。成立しなければ文書を変えず、理由を返す。編集で検査の誤りが新しく出るときも断る（実装仕様 04・05）。
	bool AddBuilding(const FString& TownId, EEvsBuildingType Type, const FVector2D& LocalPos, double LocalYawDeg, FString& OutBuildingId, FString& OutError);
	// 町の中の空いている場所を探して足す。
	bool AddBuildingAtFreeSpot(const FString& TownId, EEvsBuildingType Type, FString& OutBuildingId, FString& OutError);
	// 街路・計画のほかの建物（自動で並べたものを含む）にかかるなら、動かさずに断る（DEC-094）。
	bool MoveBuilding(const FString& BuildingId, const FVector2D& NewLocalPos, double NewLocalYawDeg, FString& OutError);
	bool RemoveBuilding(const FString& BuildingId, FString& OutError);
	bool MoveTown(const FString& TownId, const FVector2D& NewCenter, FString& OutError);

	// 取り消し・やり直し。編集の前の文書の写しを積む（成立した編集 1 回が 1 単位）。実装仕様 M1_レベルエディター/05「取り消し」。
	// 取り消し・やり直しのあとも、呼び出し側が反映し直す。nextSerial は戻さない（取り消した操作で発番した番号も欠番にする。実装仕様 04）。
	// 保存しても積みは消さない。世界を開き直す・閉じるときだけ消す。
	bool Undo(FString& OutError);
	bool Redo(FString& OutError);
	bool CanUndo() const { return bOpen && UndoStack.Num() > 0; }
	bool CanRedo() const { return bOpen && RedoStack.Num() > 0; }
	int32 GetUndoCount() const { return UndoStack.Num(); }
	int32 GetRedoCount() const { return RedoStack.Num(); }

	// 自動整合の検査（CHK-01〜12 のうち生成コアで判定できるもの）を、いまの文書で実行して覚える。
	// 文書の制約（CHK-01・02）と、生成の計画に対する EvsWorldCheck::Run の結果をまとめる。未確認の一覧も添える。
	const FEvsCheckReport& RunCheck();
	const FEvsCheckReport& GetLastCheck() const { return LastCheck; }

	// 生成して、開いているレベルへ反映する。生成物はレベルと一緒に保存される。
	// 前に反映した文書があれば、変わった所（汚れ範囲）だけを作り直す（増分。DEC-130）。開いた直後と bWriteLandscape が false のときは全部を作り直す。
	// 反映の後に CHK-U2・U3 を行い、結果を GetLastApply().PostIssues に入れる。
	// bWriteLandscape が false なら、建物・街路・街道だけを置き直す（自動試験の短縮用）。
	FEvsApplyResult ApplyToLevel(bool bWriteLandscape = true);
	// 生成物をすべて消し、意味データだけから全部を作り直す（全再生成）。
	FEvsApplyResult RegenerateAll();
	// 生成物（建物・街路・街道）を消す。Landscape は残す。
	int32 ClearGenerated();
	const FEvsApplyResult& GetLastApply() const { return LastApply; }

	FEvsOnWorldDocChanged OnDocChanged;

private:
	void MarkChanged();
	// 編集が成立したとき、編集前の文書を取り消しの積みへ入れる（やり直しの積みは捨てる）。
	void PushUndo(FEvsWorldDoc&& Before);
	// 編集を当てた後の文書（Doc）を検査する。編集で新しく誤りが出るなら、Doc を編集前（Before）へ戻して断る（理由は先頭 3 件）。
	// 発番した nextSerial は戻さない。通れば取り消しの積みへ入れて変更を知らせる。編集前から有る誤りは、新しい誤りとみなさない。
	bool CommitEdit(FEvsWorldDoc&& Before, FString& OutError);
	void ClearUndo();

	static constexpr int32 MaxUndoDepth = 100;

	FEvsWorldDoc Doc;
	bool bOpen = false;
	bool bDirty = false;
	FEvsApplyResult LastApply;
	FEvsCheckReport LastCheck;
	TOptional<FEvsWorldDoc> AppliedDoc;	// 最後に反映した文書（増分の汚れ範囲を求める元）
	TArray<FEvsWorldDoc> UndoStack;
	TArray<FEvsWorldDoc> RedoStack;
};

// 画面なしの実行入口（実装仕様 M1_レベルエディター/05「コマンドレット」）。
//   UnrealEditor-Cmd.exe <uproject> -run=EvsWorld -world=T1 -op=check
// 操作は check・hash・edit・expand・bench（中身は EvsWorldCli）。-report=<出力 JSON> で報告を書く。
// 終了コード：すべて合格 0、不合格あり 1、実行できない 2。
UCLASS()
class EVSWORLDEDITOR_API UEvsWorldCommandlet : public UCommandlet
{
	GENERATED_BODY()
public:
	virtual int32 Main(const FString& Params) override;
};
