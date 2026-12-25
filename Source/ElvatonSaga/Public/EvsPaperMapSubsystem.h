#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Styling/SlateBrush.h"
#include "EvsPaperMarks.h"
#include "EvsPaperMapSubsystem.generated.h"

class UMaterialInstanceDynamic;
class UTexture2D;

// 紙の地図 1 枚分の設定（決定記録 DEC-451）。
struct ELVATONSAGA_API FEvsPaperMapEntry
{
	FString Id;			// 地図の名前（south・world）
	FString WorldId;	// 絵にした世界
	FString Title;		// 選ぶ一覧に出す名前
	FString Asset;		// 汚れの無い絵のパッケージ名。しみ・でこぼこの素材は、後ろに _Stain・_Relief を付けた名前
	FString NeedItem;	// 持っていないと開けない品。空なら、はじめから開ける
	double Aspect = 1.4142;										// 紙の横 ÷ 縦
	FVector4 MapRect = FVector4(0.0, 0.0, 1.0, 1.0);			// 紙の中で、世界の絵がある四角（左・上・右・下。0〜1）
	double WorldSizeM = 0.0;									// 絵にした世界の一辺
	FVector2D WorldOffsetM = FVector2D::ZeroVector;				// いま遊ぶ世界の点に足すと、その地図の世界の点になる
	TArray<double> FoldsV;		// 縦の折り目（左からの割合）
	TArray<double> FoldsH;		// 横の折り目（上からの割合）
	double Age = 1.0;			// 紙の古び
};

// 紙の地図をゲームの中で開く側（仕様書 14.08.04・決定記録 DEC-195・200・451）。
// 焼いた素材（遊ぶたびに描き直さない）を開く。どの地図があり、どの版を開くかは GameData/paper_map.json が持つ：
//   { "maps": [ { "id": "south", "worldId": "W1", "title": "南オフェーリア全図", "asset": "/Game/Evs/Maps/PaperMap/T_PaperMap_W1_v001", … } ] }
// 焼く側（エディター）が、焼いた版をここへ書く。ファイルが無ければ「まだ焼かれていない」と答える（絵を作ったふりをしない）。
namespace EvsPaperMapView
{
	// 設定ファイル（GameData/paper_map.json）。
	ELVATONSAGA_API FString ConfigPath();

	// 設定の文を読む。形が違えば false で、理由を OutError へ入れる（Out は空になる）。
	ELVATONSAGA_API bool ParseConfig(const FString& Json, TArray<FEvsPaperMapEntry>& Out, FString& OutError);

	// 設定の文を作る。
	ELVATONSAGA_API FString MakeConfigText(const TArray<FEvsPaperMapEntry>& Entries);

	// 1 枚分を設定ファイルへ書く。同じ id があれば置きかえ、無ければ足す。ほかの id は残す（一時ファイルへ書いてから置き換える）。
	// いまのファイルが読めないときは、書かずに false（ほかの地図の設定を消さないため）。
	ELVATONSAGA_API bool WriteEntry(const FString& FilePath, const FEvsPaperMapEntry& Entry, FString& OutError);

	// パッケージの名前（"/Game/Evs/Maps/PaperMap/T_PaperMap_W1_v001"）から、読み込みに使う長い名前（"…/T_PaperMap_W1_v001.T_PaperMap_W1_v001"）を作る。
	ELVATONSAGA_API FString ObjectPathFor(const FString& PackageName);

	// 紙の材質のパッケージ名。素材の引数は Clean・Stain・Relief、数の引数は ReliefStrength・Age。
	inline constexpr const TCHAR* MaterialPath = TEXT("/Game/Evs/Maps/PaperMap/M_PaperMap");
}

enum class EEvsPaperMapState : uint8
{
	NotConfigured,	// 設定ファイルが無い（まだ焼かれていない）
	ConfigBroken,	// 設定ファイルを読めない
	NotOpened,		// 設定は読めた。まだどの地図も開いていない
	AssetMissing,	// 設定が指す絵が無い（まだ焼かれていない）
	NeedsRebake,	// 絵はあるが、しみ・でこぼこの素材か、紙の材質が無い（焼き直しが要る）
	Ready,			// 開けた
};

UCLASS()
class ELVATONSAGA_API UEvsPaperMapSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	// 設定ファイルを読み直す。絵は、地図を選ぶまで開かない（遊びの試験などで重い素材を読まないため）。
	void Reload() { ReloadFrom(EvsPaperMapView::ConfigPath()); }
	void ReloadFrom(const FString& ConfigFilePath);

	// まだ設定を読んでいなければ読む。
	void EnsureLoaded();

	EEvsPaperMapState GetState() const { return State; }
	bool IsReady() const { return State == EEvsPaperMapState::Ready; }
	// メニューに出す説明の文（状態ごと）。
	const FString& GetMessage() const { return Message; }
	// Ready のときだけ、紙の材質が入っている。
	const FSlateBrush& GetBrush() const { return Brush; }
	bool IsLoadAttempted() const { return bLoadAttempted; }

	// ---- どの地図を開くか（DEC-451）----
	const TArray<FEvsPaperMapEntry>& GetEntries() const { return Entries; }
	// いま開ける地図（品が要る地図は、持っているときだけ）。GetEntries の番号。
	TArray<int32> GetOwnedEntries() const;
	// 開いている（開こうとした）地図の番号。無ければ INDEX_NONE。
	int32 GetOpenedEntry() const { return Opened; }
	// 画面の側が毎フレーム知らせる：メニューの「地図」にいるか・紙がすっかり片付いているか。紙を出してよければ true。
	// 開ける地図が 1 枚なら、そのまま開く。2 枚以上なら、選ばれるまで待つ。
	bool ShowInMenu(bool bOnTab, bool bSheetGone);
	// 選ぶ一覧を出すときか。
	bool IsChoosing() const { return State == EEvsPaperMapState::NotOpened && GetOwnedEntries().Num() > 1; }
	int32 GetListCursor() const { return ListCursor; }
	void SetListCursor(int32 Row);
	void MoveListCursor(int32 Delta);
	// 一覧で選んでいる地図を開く。
	void OpenAtCursor();

	// 検証用（-EvsShotMaps）：紙が開くのを、この進み（0〜1）で止める。ふだんは 1。
	void SetOpenLimit(float Limit) { OpenLimit = FMath::Clamp(Limit, 0.f, 1.f); }
	float GetOpenLimit() const { return OpenLimit; }

	// ---- 丸を書く（DEC-374(5)・376(7)）。画面の点は、紙の部品の左上からの長さ。紙が広がりきっている間だけ効く ----
	// 画面の側が毎フレーム知らせる：紙が広がりきっているか。閉じたら、拡大・ずらし・書きかけを元に戻す。
	void SetSheetOpen(bool bInOpen);
	bool IsSheetOpen() const { return bSheetOpen; }
	// 紙の部品が毎フレーム知らせる：いまの姿勢と大きさ。
	void SetSheetPose(const FEvsPaperPose& Pose, const FEvsPaperUnfoldSettings& Settings, const FVector2D& Size);
	const FEvsPaperProjector& GetProjector() const { return Projector; }
	const TArray<FEvsPaperMark>& GetMarks() const;

	// 押して離した：何も無い所なら丸を書いて、ひとことの入力を始める。丸の上なら、その丸のひとことを書き直す。
	bool Click(const FVector2D& At);
	// 丸の上なら消して true。丸が無ければ false。
	bool RemoveAt(const FVector2D& At);
	void Drag(const FVector2D& From, const FVector2D& To);
	void ZoomAt(const FVector2D& At, double Notches);
	// その点の丸のひとこと。丸が無い・ひとことが空なら空。
	FString GetNoteAt(const FVector2D& At) const;

	// ひとことの入力。書いている丸の番号（無ければ INDEX_NONE）。
	int32 GetEditingMark() const { return EditingMark; }
	void SetPendingNote(const FString& Note) { PendingNote = EvsPaperMarks::CleanNote(Note); }
	// 入力を終える。bKeep が偽なら、書きかけを捨てて前のひとことのままにする。
	void EndNote(bool bKeep);

	// コントローラーの矢印。動かすまでは出ない。画面の端まで来たら、紙の方を動かす。
	void MovePadCursor(const FVector2D& Delta);
	void PadClick();
	void PadRemove();
	void PadZoom(double Notches);
	bool IsPadCursorShown() const { return bPadCursor; }
	FVector2D GetPadCursor() const { return PadCursor; }

	// 短い知らせ（丸が 100 個ある、など）。時間が過ぎたら空。
	FString GetNotice(double NowSec) const { return NowSec < NoticeUntilSec ? Notice : FString(); }

private:
	TArray<FEvsPaperMark>* FindMarks() const;

	void Open(int32 EntryIndex);
	// 地図の素材と材質をそろえる。そろわなければ State と Message に理由を入れて false。
	bool LoadAssets(const FEvsPaperMapEntry& Entry);

	TArray<FEvsPaperMapEntry> Entries;
	int32 Opened = INDEX_NONE;
	int32 ListCursor = 0;
	float OpenLimit = 1.f;
	FString LoadedAsset;	// 読み込んである地図の絵の名前（同じ地図を開き直すとき、読み直さない）
	FEvsPaperProjector Projector;
	bool bSheetOpen = false;
	int32 EditingMark = INDEX_NONE;
	FString PendingNote;
	bool bPadCursor = false;
	FVector2D PadCursor = FVector2D::ZeroVector;
	FString Notice;
	double NoticeUntilSec = 0.0;
	// 絵の部品（FSlateBrush）は材質を捨てられないように守らないので、ここで持つ。素材 3 枚は、材質が持つ。
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> Material;
	FSlateBrush Brush;
	EEvsPaperMapState State = EEvsPaperMapState::NotConfigured;
	FString Message;
	bool bLoadAttempted = false;
};
