#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Styling/SlateBrush.h"
#include "EvsPaperMapSubsystem.generated.h"

class UTexture2D;

// 紙の地図をゲームの中で開く側（仕様書 14.08.04・決定記録 DEC-195・200）。
// 焼いたアセット（遊ぶたびに描き直さない）を開く。どの版を開くかは GameData/paper_map.json が持つ：
//   { "asset": "/Game/Evs/Maps/PaperMap/T_PaperMap_W1_v001" }
// 焼く側（エディター）が、焼いた版をここへ書く。ファイルが無ければ「まだ焼かれていない」と答える（絵を作ったふりをしない）。
namespace EvsPaperMapView
{
	// 使う版の設定ファイル（GameData/paper_map.json）。
	ELVATONSAGA_API FString ConfigPath();

	// 設定の文を読む。形が違う・assetが空・パスの形が違うときは false で理由を OutError へ入れる。
	ELVATONSAGA_API bool ParseConfig(const FString& JsonText, FString& OutAssetPath, FString& OutError);

	// 設定の文を作る。
	ELVATONSAGA_API FString MakeConfigText(const FString& AssetPath);

	// 設定ファイルへ書く（一時ファイルへ書いてから置き換える）。
	ELVATONSAGA_API bool WriteConfig(const FString& FilePath, const FString& AssetPath, FString& OutError);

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

private:
	UPROPERTY() TObjectPtr<UTexture2D> Texture;
	FSlateBrush Brush;
	EEvsPaperMapState State = EEvsPaperMapState::NotConfigured;
	FString Message;
	FString AssetPath;
	bool bLoadAttempted = false;
};
