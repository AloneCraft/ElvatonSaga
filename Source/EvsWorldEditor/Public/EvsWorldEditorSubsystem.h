#pragma once

#include "CoreMinimal.h"
#include "EditorSubsystem.h"
#include "Commandlets/Commandlet.h"
#include "Containers/Ticker.h"
#include "EvsHandleActor.h"
#include "EvsWorldDoc.h"
#include "EvsWorldApplier.h"
#include "EvsWorldCheck.h"
#include "EvsWorldFix.h"
#include "EvsWorldEdit.h"
#include "EvsPassageCheck.h"
#include "EvsWorldEditorSubsystem.generated.h"

EVSWORLDEDITOR_API DECLARE_LOG_CATEGORY_EXTERN(LogEvsEditor, Log, All);

class AEvsGeneratedActor;
class AEvsHandleActor;

DECLARE_MULTICAST_DELEGATE(FEvsOnWorldDocChanged);

// 反映の後の CHK-U1（ナビメッシュの経路）の状態（06「更新」。DEC-151）。
struct FEvsNavCheckState
{
	bool bPending = false;		// ナビの組み立てを待っている
	bool bDone = false;			// 最後の反映のあとに実行し終えた
	bool bTimedOut = false;		// 300 秒待っても組み立てが終わらず、未確認にした
	int32 Pairs = 0;			// 確かめた組の数
	double WaitedSeconds = 0.0;
	TArray<FEvsCheckIssue> Issues;
};
// 取っ手で編集したとき（成立したか、状態の文）。
DECLARE_MULTICAST_DELEGATE_TwoParams(FEvsOnHandleEdit, bool, const FString&);
// ビューポートで取っ手が選ばれたとき（要素の ID）。
DECLARE_MULTICAST_DELEGATE_OneParam(FEvsOnHandleSelected, const FString&);

// 保留案の輪郭（試した位置の町の円・建物の箱。世界座標 m、高さは地面）。実装仕様 04「不合格のときの動き」の 3。
struct EVSWORLDEDITOR_API FEvsPendingOutline
{
	bool bTown = false;
	FString Id;
	FVector CenterM = FVector::ZeroVector;
	double RadiusM = 0.0;		// 町
	FVector2D SizeM = FVector2D::ZeroVector;	// 建物（奥行, 幅）
	double YawDeg = 0.0;		// 建物
};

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
// 開く・保存・新しい世界、04 の編集操作（取り消し・やり直しつき）、検査（誤りが新しく出る編集は断る）、修正候補と保留案、
// 生成と反映（全部・増分）、取っ手（町・建物・川の点・山地・森・中継点・橋の固定点・保護範囲の頂点）、通行検査、マップを広げる。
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

	// 新しい世界を作る（実装仕様 05「新しい世界を作る」）：WorldData/<WorldId>/ に空の意味データ（町・川・山地なし）を書き、開く。
	// 新しいレベルに光源（太陽・空の光・大気・霧）を置き、全再生成（Landscape と世界情報も置く）して、GetWorldLevelPath(WorldId) へ保存する。
	// 世界ID が使えない・広さが 4032m 以外（M1 でレベルへ反映できる広さはこれだけ）・同じ名前のレベルがあるときは、何も書かずに断る。
	// bPromptSaveCurrent が true なら、いまのレベルに保存していない変更があるとき、先に保存するかを利用者に聞く（取りやめたら断る）。
	bool CreateNewWorld(const FString& WorldId, const FString& DisplayName, int32 SizeM, int64 Seed, bool bPromptSaveCurrent, FString& OutSummary, TArray<FString>& OutErrors);
	// 仮の場面を置く開けた所を選び、保護範囲「仮の場面」（植生なし・建物なし。460m 四方）として文書に足す（DEC-143）。
	// 始めの町（街道でつながった組のうち町の数が最も多い組の、半径が最も大きい町）から出る街道の方向で、町の端から 260m 先を候補にし、
	// ほかの町・川・海・建物・街路が無く、高さの差が 25m 以内の所を選ぶ。同じ名前の範囲があれば置き換える。検査の流れを通る。
	bool PlaceScenarioField(FString& OutSummary, FString& OutError);
	// 既にある世界のレベルを作る（光源を置き、全再生成して GetWorldLevelPath へ保存する。DEC-143）。T1 は作らない。
	// 同じ名前のレベルがあれば、bOverwrite が真のときだけ作り直す。
	bool BuildWorldLevel(const FString& WorldId, bool bOverwrite, FString& OutSummary, TArray<FString>& OutErrors);
	// 既にある世界のレベルへ、意味データの差分だけを入れて保存する（DEC-494）。手で足した美術（光源・小物・地面の塗りなど）を残すために使う。
	// BeforeDir は、いまのレベルを作ったときの意味データのフォルダー（WorldData/<worldId> と同じ中身。git から取り出す）。
	// 高さが変わった所の Landscape と、形の変わった生成物・植生のタイルだけを書き直す。全再生成が要る違いや、反映の後の検査で新しい誤りが出たときは、保存しない。
	// bSave が false なら、作り直す物を数えて記録するだけで、何も変えない。
	bool UpdateWorldLevel(const FString& WorldId, const FString& BeforeDir, bool bSave, FString& OutSummary, TArray<FString>& OutErrors);
	// 全再生成の時間の合否（DEC-457）。南の世界（W1）を、地形まで作って測ったときだけ、120 秒以内かを見る。ほかは判定しない。
	// 返すのは pass・fail・not_judged のどれか。
	static constexpr double BuildWorldLimitSeconds = 120.0;
	static FString JudgeBuildWorld(const FString& WorldId, bool bWriteLandscape, double TotalSeconds);
	// 全再生成にかかる時間を測り、1 回につき 1 つの JSON を OutDir（空なら Work/Reports/WorldBuildTiming）へ書く（DEC-374(7)・377(8)）。
	// BuildWorldLevel と同じ作り方を、保存しない新しいレベルの中で行う。レベルのファイルも世界のデータも書かない。合否は JudgeBuildWorld で付ける。
	// bWriteLandscape が false なら、高さを書かない（画面なしの自動試験用）。
	bool MeasureBuildWorld(const FString& WorldId, bool bWriteLandscape, const FString& OutDir, FString& OutFile, FString& OutSummary, TArray<FString>& OutErrors);
	// 世界のレベルの置き場（/Game/Evs/Maps/L_EvsWorld_<世界ID>）。
	static FString GetWorldLevelPath(const FString& WorldId);

	bool OpenWorld(const FString& WorldId, TArray<FString>& OutErrors);
	// 意味データを保存する。開いているレベルがこの世界のレベル（GetWorldLevelPath）なら、レベルも一緒に保存する（実装仕様 05「保存と読み込み」）。
	bool SaveWorld(TArray<FString>& OutErrors);
	void CloseWorld();

	bool IsOpen() const { return bOpen; }
	bool IsDirty() const { return bDirty; }
	// 文書の revision（04「版と競合」）：成り立った編集・取り消し・やり直しのたびに +1。開き直すと 0。保存しない（DEC-166）。
	int32 GetRevision() const { return Revision; }
	const FEvsWorldDoc& GetDoc() const { return Doc; }

	// 編集操作。成立しなければ文書を変えず、理由を返す。編集で検査の誤りが新しく出るときも断る（実装仕様 04・05）。
	bool AddBuilding(const FString& TownId, EEvsBuildingType Type, const FVector2D& LocalPos, double LocalYawDeg, FString& OutBuildingId, FString& OutError);
	// 町の中の空いている場所を探して足す。
	bool AddBuildingAtFreeSpot(const FString& TownId, EEvsBuildingType Type, FString& OutBuildingId, FString& OutError);
	// 街路・計画のほかの建物（自動で並べたものを含む）にかかるなら、動かさずに断る（DEC-094）。
	bool MoveBuilding(const FString& BuildingId, const FVector2D& NewLocalPos, double NewLocalYawDeg, FString& OutError);
	bool RemoveBuilding(const FString& BuildingId, FString& OutError);
	bool MoveTown(const FString& TownId, const FVector2D& NewCenter, FString& OutError);
	// 町を足す・消す、街道の接続を足す・消す（実装仕様 04「編集操作の一覧」）。町を消すと、所属する建物・つながる接続・橋・門も消え、その ID を OutRemovedIds へ入れる。
	bool AddTown(const FVector2D& Center, double RadiusM, FString& OutTownId, FString& OutError);
	bool RemoveTown(const FString& TownId, TArray<FString>& OutRemovedIds, FString& OutError);
	bool AddConnection(const FString& FromTown, const FString& ToTown, FString& OutConnectionId, FString& OutError);
	bool RemoveConnection(const FString& ConnectionId, FString& OutError);
	// 町の半径・建物の数・形式・種を変える、川の制御点を動かす（04「編集操作の一覧」）。検査の流れ（CommitEdit）を通る。
	bool SetTown(const FString& TownId, const EvsWorldEdit::FTownSettings& Settings, FString& OutError);
	bool MoveRiverPoint(const FString& RiverId, int32 Index, const FVector2D& NewPos, FString& OutError);
	// 一覧の右クリックのメニューの操作（DEC-146）：建物を世界固定にする・解除する、町を再レイアウトする、建物を複製する。検査の流れを通る。
	bool SetBuildingWorldFixed(const FString& BuildingId, bool bWorldFixed, FString& OutError);
	bool RelayoutTown(const FString& TownId, FString& OutError);
	bool DuplicateBuilding(const FString& BuildingId, const FVector2D& OffsetLocal, FString& OutNewId, FString& OutError);
	// 要素（町・建物・街道）の位置へ、ビューポートの視点を移す。移した先の中心（cm）を返す。要素が無ければ false。
	bool FocusViewportOn(const FString& SemanticId, FVector& OutCenterCm);
	// 町の門を付け直す・世界の種を変える（DEC-152）。検査の流れを通る。
	bool ResetGates(const FString& TownId, FString& OutError);
	bool SetWorldSeed(int64 NewSeed, FString& OutError);
	// 街道の中継点を足す・消す、橋の位置の固定を外す（DEC-165）。検査の流れを通る。
	bool AddWaypoint(const FString& ConnectionId, int32 Index, const FVector2D& Pos, FString& OutError);
	bool RemoveWaypoint(const FString& ConnectionId, int32 Index, FString& OutError);
	bool ClearBridgeAt(const FString& ConnectionId, FString& OutError);
	// マップを広げる（05「マップを広げる」。DEC-152）：保存した世界を、Mode（border か spacing）で SizeM へ広げ、別名の世界として保存して検査する。
	// レベルへは反映しない（M1 で反映できるのは 4032m だけ）。未保存の変更があるときは断る。OutWorldId は保存した世界 ID、OutSummary は結果の文。
	bool ExpandToNewWorld(const FString& Mode, int32 SizeM, FString& OutWorldId, FString& OutSummary, FString& OutError);
	// 世界座標の点（m）へ視点を移す（検査の行を選んだとき。DEC-150）。高さは地面に合わせる。移した先の中心（cm）を返す。
	FVector FocusViewportOnPoint(const FVector2D& PointM, double ExtentM = 30.0);
	// 最後に視点を移した先（cm）。試験で確かめるため。
	const TOptional<FVector>& GetLastFocusCm() const { return LastFocusCm; }
	// 保護範囲を足す（DEC-147）。検査の流れを通る。
	bool AddProtectArea(const TArray<FVector2D>& Polygon, FString& OutAreaId, FString& OutError);
	// 敵の群れを足す・動かす・種類と数を変える・消す（enemies.json。図鑑の敵を世界のどこに何匹置くか）。検査の流れ（CommitEdit）を通る。
	// 種類が図鑑に無い群れは、検査の誤りで断る。町の円の中は、注意として知らせるだけで断らない。
	bool AddEnemyGroup(const FString& UnitType, int32 Count, const FVector2D& Center, double SpreadM, FString& OutGroupId, FString& OutError);
	bool MoveEnemyGroup(const FString& GroupId, const FVector2D& NewCenter, FString& OutError);
	bool SetEnemyGroup(const FString& GroupId, const EvsWorldEdit::FEnemyGroupSettings& Settings, FString& OutError);
	bool RemoveEnemyGroup(const FString& GroupId, FString& OutError);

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
	// 開いているレベルの生成物の状態（実装仕様 04「版と競合」）。レベルの世界情報の「反映済みの計画ハッシュ」と、意味データから求めたハッシュを比べる。
	enum class ELevelState : uint8 { NoGenerated, UpToDate, Stale };
	ELevelState GetLevelState(FString& OutAppliedHash, FString& OutDocHash) const;
	// レベルの生成物が最新（UpToDate）なら、作り直さずに「反映済み」として使う（増分の元にし、取っ手を置く）。最新でなければ何もせず false。
	bool AdoptLevel();
	// 通行検査（実装仕様 07、DEC-139）：開いているレベルでナビメッシュを組み立て、人物を歩かせて結果を覚える。
	// 【暫定】PIE は使わず、画面なしで一気に計算する（窓での見た目と PAS-4 の測定は手での確認）。反映の前の状態では行わない。
	const FEvsPassageReport& RunPassageCheck(bool bShort);
	// 通行検査を PIE で見せる（07「実行のしかた」の手動。DEC-148）。反映済みでなければ断る。エディターの世界のナビメッシュを組み立ててから PIE を始める。
	// 終わったら（途中で止められたときも）報告を GetLastPassage へ入れ、OnDone を呼ぶ。
	bool StartPassagePie(bool bShort, TFunction<void(const FEvsPassageReport&)> OnDone, FString& OutError);
	const FEvsPassageReport& GetLastPassage() const { return LastPassage; }
	// 生成物をすべて消し、意味データだけから全部を作り直す（全再生成）。
	FEvsApplyResult RegenerateAll();
	// 生成物（建物・街路・街道）を消す。Landscape は残す。
	int32 ClearGenerated();
	const FEvsApplyResult& GetLastApply() const { return LastApply; }

	// 保留案と修正候補（実装仕様 04「不合格のときの動き」の 3・4、05「専用タブの構成」）。
	// 編集が新しい誤りで断られたとき、断った文書を保留案として 1 つだけ覚え、新しい誤りから修正候補を作る。
	// 次に編集が成立したとき・取り消し・やり直し・開き直し・閉じるときに捨てる。
	bool HasPending() const { return Pending.IsSet(); }
	const TArray<FEvsFixSuggestion>& GetFixes() const { return Fixes; }
	// 保留案のうち、いまの文書と違う町と建物の輪郭（計画で比べる。位置か大きさが 1cm 以上違うもの、または新しいもの）。
	TArray<FEvsPendingOutline> GetPendingOutlines() const;
	// 修正候補を、保留案（利用者が試した変更）へ当て、新しい編集として同じ流れ（検査）を通す。候補を使っても検査は省略しない。
	// 成立すれば保留案と候補は捨てる。断られたら、そのときの保留案と候補に置き換わる。
	bool ApplyFix(int32 FixIndex, FString& OutError);
	void ClearPending();

	// 取っ手（実装仕様 05「取っ手」、DEC-135）。地形を書く反映（ApplyToLevel(true)）のあと、文書から作り直して位置を合わせる。
	// 動かして離すと（GEditor の OnEndObjectMovement）、次のフレームにまとめて 1 つの編集操作にし、検査に通れば反映する。
	// 通らなければ文書を変えず、取っ手を元の位置へ戻す。結果は OnHandleEdit で知らせる。
	void SyncHandles();
	void ClearHandles();
	TArray<AEvsHandleActor*> GetHandles() const;
	AEvsHandleActor* FindHandle(const FString& SemanticId, int32 PointIndex = INDEX_NONE) const;
	// 動いた取っ手をまとめて処理する（ふつうは次のフレームに自動で呼ばれる。試験からも呼ぶ）。動いた取っ手が無ければ false。
	bool ProcessMovedHandles();
	// 消された取っ手（Delete キー）と複製された取っ手を処理する（ふつうは次のフレームに自動で呼ばれる。試験からも呼ぶ）。処理した物が無ければ false。
	bool ProcessDeletedAndDuplicated();
	// 取っ手の詳細パネルで変えた値（町の半径・形式・種、山地の大きさと高さ、森の大きさと密度）を、編集として当てる（DEC-145）。
	// 検査の流れを通り、成立すれば反映する。断られたら取っ手の値を文書へ戻す。結果は OnHandleEdit で知らせる。
	bool ApplyHandleProperties(AEvsHandleActor& Handle);
	// 一覧で選んだ要素の取っ手を、ビューポートでも選ぶ。
	void SelectHandle(const FString& SemanticId);
	FEvsOnHandleEdit OnHandleEdit;
	// 反映の後の CHK-U1 が終わった（または未確認になった）とき。
	FEvsOnWorldDocChanged OnNavCheckDone;
	const FEvsNavCheckState& GetNavCheck() const { return NavCheck; }
	FEvsOnHandleSelected OnHandleSelected;

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	FEvsOnWorldDocChanged OnDocChanged;

private:
	void OnObjectMoved(UObject& Object);
	void OnSelectionChanged(UObject* Object);
	// 1 つの取っ手の動きを文書へ当てる。動いていなければ OutChanged を false にして true を返す。
	bool ApplyHandleMove(AEvsHandleActor& Handle, bool& OutChanged, FString& OutError);
	void OnActorDeleted(AActor* Actor);
	void OnActorAdded(AActor* Actor);
	void OnPostSaveWorld(UWorld* World, FObjectPostSaveContext Context);
	void ScheduleHandleWork();
	struct FDeletedHandle
	{
		EEvsHandleKind Kind;
		FString Id;
		int32 Index = INDEX_NONE;
		bool operator==(const FDeletedHandle& O) const { return Kind == O.Kind && Id == O.Id && Index == O.Index; }
	};
	TArray<FDeletedHandle> DeletedHandles;
	TArray<TWeakObjectPtr<AEvsHandleActor>> DuplicatedHandles;
	FDelegateHandle ActorDeletedHandle;
	FDelegateHandle ActorAddedHandle;
	FDelegateHandle PostSaveHandle;
	bool bManagingHandles = false;	// 取っ手を作る・消すのが自分のときは、編集にしない
	bool bSavingWorld = false;
	TArray<TWeakObjectPtr<AEvsHandleActor>> Handles;
	TArray<TWeakObjectPtr<AEvsHandleActor>> MovedHandles;
	FTSTicker::FDelegateHandle MovedTicker;
	FDelegateHandle EndMoveHandle;
	FDelegateHandle SelectionHandle;
	bool bSelectingHandle = false;
	void MarkChanged();
	// 編集が成立したとき、編集前の文書を取り消しの積みへ入れる（やり直しの積みは捨てる）。
	void PushUndo(FEvsWorldDoc&& Before);
	// 編集を当てた後の文書（Doc）を検査する。編集で新しく誤りが出るなら、Doc を編集前（Before）へ戻して断る（理由は先頭 3 件）。
	// 発番した nextSerial は戻さない。通れば取り消しの積みへ入れて変更を知らせる。編集前から有る誤りは、新しい誤りとみなさない。
	bool CommitEdit(FEvsWorldDoc&& Before, FString& OutError);
	// 文書の写しに操作を当て、成り立てば CommitEdit へ渡す（成り立たなければ文書は変えない）。
	bool EditDoc(TFunctionRef<bool(FEvsWorldDoc&)> Op, FString& OutError);
	// 開いている世界のために、新しいレベルに光源を置き、全再生成して LevelPath へ保存する。
	bool BuildLevelForOpenWorld(const FString& LevelPath, TArray<FString>& OutErrors);
	// 同じことを、保存の手前まで行う。作れなければ nullptr。
	UWorld* FillLevelForOpenWorld(bool bWriteLandscape, TArray<FString>& OutErrors);
	void ClearUndo();

	static constexpr int32 MaxUndoDepth = 100;

	FEvsWorldDoc Doc;
	bool bOpen = false;
	bool bDirty = false;
	FEvsApplyResult LastApply;
	FEvsCheckReport LastCheck;
	FEvsPassageReport LastPassage;
	FEvsNavCheckState NavCheck;
	FTSTicker::FDelegateHandle NavCheckTicker;
	TWeakObjectPtr<UWorld> NavCheckWorld;
	double NavCheckBegin = 0.0;
	double NavDirtySince = -1.0;
	void StartNavCheck(UWorld* World);
	void CancelNavCheck();
	bool TickNavCheck(float DeltaSec);
	TOptional<FVector> LastFocusCm;
	TOptional<FEvsWorldDoc> AppliedDoc;	// 最後に反映した文書（増分の汚れ範囲を求める元）
	int32 Revision = 0;
	TOptional<FEvsWorldDoc> SavedDoc;	// 開いた・保存したときの文書。未保存の印は、これと違うときだけ立てる（DEC-155）
	bool DiffersFromSaved() const;
	TArray<FEvsWorldDoc> UndoStack;
	TArray<FEvsWorldDoc> RedoStack;
	TOptional<FEvsWorldDoc> Pending;		// 断った編集の文書（保留案）
	TArray<FEvsFixSuggestion> Fixes;	// 保留案の新しい誤りへの修正候補
};

// 画面なしの実行入口（実装仕様 M1_レベルエディター/05「コマンドレット」）。
//   UnrealEditor-Cmd.exe <uproject> -run=EvsWorld -world=T1 -op=check
// 操作は check・hash・edit・expand・bench（中身は EvsWorldCli）と、papermap（紙の地図を焼く。中身は EvsPaperMapBake。-size=横の画素数 -print=印刷用の横の画素数 -png=PNG の書き出し先 -activate）、
// dungeon（ダンジョンの並びを WFC で作って GameData/dungeons/<name>.json へ書く。中身は EvsDungeonWfc。-name=ID -seed=始めの種 -tries=上限 -out=書き出し先）。-report=<出力 JSON> で報告を書く。
// 終了コード：すべて合格 0、不合格あり 1、実行できない 2。
UCLASS()
class EVSWORLDEDITOR_API UEvsWorldCommandlet : public UCommandlet
{
	GENERATED_BODY()
public:
	virtual int32 Main(const FString& Params) override;
};
