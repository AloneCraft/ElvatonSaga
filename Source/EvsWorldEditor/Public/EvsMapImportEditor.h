#pragma once

#include "CoreMinimal.h"
#include "EvsWorldCli.h"

// 地図画像の取り込み（エディター側）。画像（PNG）を読み、分類・多数決・札の検出を行い、
// 新しい世界の意味データ（world.json・sketch.json・分類ファイル・towns/）を別のフォルダーへ書く。
// 計算そのものは EvsWorldCore の EvsMapImport にある。仕様：仕様書/実装仕様/M1_レベルエディター/09_地図画像の取り込み.md
// 正本の WorldData/T1 には書かない（出力先が WorldData/T1 なら拒否する）。

struct FEvsMapImportRequest
{
	FString ImagePath;	// 地図の画像（PNG）
	FString OutputDir;	// 世界のフォルダー（world.json などを置く）
	FString WorldId;
	FString Name;
	int32 SizeM = 8064;	// 決定記録 DEC-112
	int64 Seed = 1;
	// 札の対応表（JSON）。空なら ProjectDir/WorldData/Sources/world_map_labels.json があればそれを使う。無ければ仮の名前。
	// 【仮の形】{ "labels": [ { "number": 1, "kind": "Town", "name": "…" }, … ] }。number は札の通し番号
	// （画像の上から下、同じ高さなら左から右へ 1, 2, …）。kind が Town 以外の札は、町にせず一覧に残す。
	FString LabelTablePath;
	// アレンジ（DEC-124）。混ぜ具合 0 は画像のまま、1 は強め。種を変えると別の作り直しになる。
	double ArrangeStrength = 0.0;
	int64 ArrangeSeed = 1;
};

// 町にできなかった札。
struct FEvsMapImportSkippedLabel
{
	int32 Number = 0;			// 札の通し番号（1 から）
	FIntPoint CenterPixel;		// 札の中心（画素）
	FVector2D CenterWorldM;		// 札の中心（世界座標）
	FString Reason;
};

struct FEvsMapImportResult
{
	bool bOk = false;
	TArray<FString> Errors;
	int32 ImageWidth = 0;
	int32 ImageHeight = 0;
	TArray<int32> ClassCounts;			// 分類ごとの画素の数（多数決と札の穴埋めの後）。添字は EEvsTerrainClass の番号
	int32 LabelsFound = 0;
	int32 TownsCreated = 0;
	TArray<FEvsMapImportSkippedLabel> Skipped;
	bool bUsedLabelTable = false;
	double ArrangeStrength = 0.0;		// 使ったアレンジの混ぜ具合（0 ならアレンジしていない）
	int64 ArrangeSeed = 1;
	double LandOverlap = 1.0;			// 元の画像の陸との重なり（0〜1）
	double CoarseCorrelation = 1.0;		// 大まかな陸の並びの似かた（−1〜1）
	int32 RoadsCreated = 0;				// 自動でつないだ街道の接続の数（DEC-141）
	TArray<FString> RoadsDropped;		// 検査で誤りが出たので外した接続（ID：理由）
	FString RoadReport;					// つなぎ方の要約（つながらなかった町など）

	// 利用者に見せる要約。
	FString MakeSummary() const;
};

namespace EvsMapImportEditor
{
	// 町の仮の大きさ（半径）。町の意味データの小の雛形（02_意味データ.md）。
	inline constexpr double ProvisionalTownRadiusM = 80.0;
	// 町の中心どうしの最小の間隔。これより近い札は町にしない（仮の値。半径の 2 倍 + 40m）。
	inline constexpr double MinTownSpacingM = 200.0;
	inline constexpr const TCHAR* MaskFileName = TEXT("terrain_mask.evsmask");

	// 出力先が正本（WorldData/T1）またはその中なら true。
	EVSWORLDEDITOR_API bool IsProtectedOutputDir(const FString& OutputDir);

	// 取り込んで書く。失敗したら Result.bOk が false で、理由が Result.Errors に入る。
	EVSWORLDEDITOR_API FEvsMapImportResult ImportMapImage(const FEvsMapImportRequest& Request);

	// 新しい世界 ID として使えるか。半角の英数字だけ・T1 は不可・WorldsRoot の下にすでにあるものは不可（上書きしない）。
	EVSWORLDEDITOR_API bool ValidateNewWorldId(const FString& WorldsRoot, const FString& WorldId, FString& OutError);

	// 新しい世界として取り込む（専用タブのボタンと画面なしの入口が共通で通る）。
	// 出力先は WorldsRoot/<Template.WorldId>（Template.OutputDir は使わない）。ID が不可なら何も書かず失敗。
	// 取り込みに失敗したら、今回の作りかけのフォルダーを消す。OutWorldDir に出力先を返す。
	EVSWORLDEDITOR_API FEvsMapImportResult ImportMapImageAsNewWorld(const FString& WorldsRoot, const FEvsMapImportRequest& Template, FString& OutWorldDir);

	// 画面なしの入口（UEvsWorldCommandlet の op=importmap）の中身。試験からも呼べる。
	//   image=<PNG>・out=<新しい世界 ID>・labels=<札の対応表 JSON（省略可）>・arrange=<混ぜ具合 0〜1>・arrangeseed=<種>・name=<名前>
	// WorldsRoot の下の out へ書く（ふつうは <プロジェクト>/WorldData。試験は Work/ などの下を渡す）。
	// 終了コード：成功 0、失敗 2（引数の不足・ID が不可・すでにある・画像が読めない・検査で誤り）。
	// Report には ok・worldId・worldDir・towns・labelsFound・skipped・warnings・errors・summary を入れる。
	EVSWORLDEDITOR_API FEvsCliResult RunImportCli(const FString& WorldsRoot, const TMap<FString, FString>& Args);
}
