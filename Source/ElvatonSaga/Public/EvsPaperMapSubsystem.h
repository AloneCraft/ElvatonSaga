#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Styling/SlateBrush.h"
#include "EvsPaperMarks.h"
#include "EvsPaperMapSubsystem.generated.h"

class UTexture2D;

// 紙の地図をゲームの中で開く側（仕様書 14.08.04・決定記録 DEC-195・200）。
// 焼いたアセット（遊ぶたびに描き直さない）を開く。どの版を開くかは GameData/paper_map.json が持つ：
//   { "asset": "/Game/Evs/Maps/PaperMap/T_PaperMap_W1_v001", "worldSizeM": 4032 }
//   worldSizeM は絵にした世界の一辺（丸の位置を合わせるのに使う）。無ければ 4032。
// 焼く側（エディター）が、焼いた版をここへ書く。ファイルが無ければ「まだ焼かれていない」と答える（絵を作ったふりをしない）。
namespace EvsPaperMapView
{
	// 使う版の設定ファイル（GameData/paper_map.json）。
	ELVATONSAGA_API FString ConfigPath();

	// 設定の文を読む。形が違う・assetが空・パスの形が違うときは false で理由を OutError へ入れる。
	ELVATONSAGA_API bool ParseConfig(const FString& JsonText, FString& OutAssetPath, FString& OutError, double* OutWorldSizeM = nullptr);

	// 設定の文を作る。WorldSizeM が 0 以下なら書かない。
	ELVATONSAGA_API FString MakeConfigText(const FString& AssetPath, double WorldSizeM = 0.0);

	// 設定ファイルへ書く（一時ファイルへ書いてから置き換える）。
	ELVATONSAGA_API bool WriteConfig(const FString& FilePath, const FString& AssetPath, FString& OutError, double WorldSizeM = 0.0);

	// パッケージの名前（"/Game/Evs/Maps/PaperMap/T_PaperMap_W1_v001"）から、読み込みに使う長い名前（"…/T_PaperMap_W1_v001.T_PaperMap_W1_v001"）を作る。
	ELVATONSAGA_API FString ObjectPathFor(const FString& PackageName);
}

enum class EEvsPaperMapState : uint8
{
	NotConfigured,	// 設定ファイルが無い（まだ焼かれていない）
	ConfigBroken,	// 設定ファイルを読めない
	AssetMissing,	// 設定が指すアセットを読めない
	Ready,			// 読めた
};

UCLASS()
class ELVATONSAGA_API UEvsPaperMapSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	// 設定ファイルを読み直し、アセットを開く。呼ぶまでは開かない（遊びの試験などで重いアセットを読まないため）。
	void Reload() { ReloadFrom(EvsPaperMapView::ConfigPath()); }
	void ReloadFrom(const FString& ConfigFilePath);

	// まだ開いていなければ開く。
	void EnsureLoaded();

	EEvsPaperMapState GetState() const { return State; }
	bool IsReady() const { return State == EEvsPaperMapState::Ready; }
	// メニューに出す説明の文（状態ごと）。
	const FString& GetMessage() const { return Message; }
	// 開いている版のアセット名（Ready のときだけ）。
	const FString& GetAssetPath() const { return AssetPath; }
	// Ready のときだけ絵が入っている。
	const FSlateBrush& GetBrush() const { return Brush; }
	bool IsLoadAttempted() const { return bLoadAttempted; }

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

	FEvsPaperProjector Projector;
	bool bSheetOpen = false;
	int32 EditingMark = INDEX_NONE;
	FString PendingNote;
	bool bPadCursor = false;
	FVector2D PadCursor = FVector2D::ZeroVector;
	FString Notice;
	double NoticeUntilSec = 0.0;
	UPROPERTY() TObjectPtr<UTexture2D> Texture;
	FSlateBrush Brush;
	EEvsPaperMapState State = EEvsPaperMapState::NotConfigured;
	FString Message;
	FString AssetPath;
	bool bLoadAttempted = false;
};
