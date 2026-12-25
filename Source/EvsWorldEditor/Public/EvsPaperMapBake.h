#pragma once

#include "CoreMinimal.h"

struct FEvsWorldDoc;
struct FEvsPaperMapEntry;

// 紙の地図を焼く（エディター側。仕様書 14.08.04・決定記録 DEC-195・200・450）。
// 絵は台本 Tools/PaperMap/make.py が描く（エンジンに入っている Python と、画面なしの Edge を使う）。
// ここは、開いている文書を一時フォルダーへ書き出して台本へ渡し、出た絵を「素材 3 枚と材質」と PNG にして残す。
// 焼いた版は新しい版として足す（T_PaperMap_<世界ID>_v001・v002…）。前の版は上書きも削除もしない。
// WorldData の正本は読むだけ（書き換えない）。描けないときは理由を返し、何も足さない。
struct FEvsPaperMapBakeOptions
{
	FString WorldId;			// アセット名と PNG の名前に使う
	int32 ImageSize = 4096;		// 素材の横［画素］。縦は A4 横の比から決まる（4 の倍数）
	int32 PrintImageSize = 4096;	// 0 より大きければ、全部を重ねた印刷用の PNG もこの横の大きさで書く（DEC-374(6)。丸とひとことは入らない）。素材と違う大きさだと、もう 1 回描く
	FString PngDir;				// PNG の書き出し先。空なら <プロジェクト>/Saved/PaperMap
	bool bWritePng = true;		// 汚れの無い絵（素材の 1 枚目と同じ）を PNG でも残す。手で描き足すときの元
	bool bWriteAsset = true;	// 偽なら PNG だけ（素材を作らない。試験用）
	bool bActivate = false;		// 真なら、焼いた版をゲームで使う版にする。偽でも、その地図の使う版がまだ無ければ使う版にする
	double TimeoutSeconds = 900.0;	// 描き終わるのを待つ長さ
	FString PythonPath;			// 空なら、エンジンに入っている Python
	FString FontPath;			// 空なら ExternalFonts/YujiBoku-Regular.ttf
	FString BrowserPath;		// 空なら Edge を探す
	FString LayerDir;			// 空でなければ、台本が出した物（clean・stain・relief・print と info.json）をここに残す（試験用）
};

struct FEvsPaperMapBakeResult
{
	bool bOk = false;
	FString Error;
	int32 Version = 0;			// 焼いた版の番号（1 から）
	FString PackageName;		// 例 /Game/Evs/Maps/PaperMap/T_PaperMap_W1_v003（素材を作ったときだけ。しみは _Stain、でこぼこは _Relief が付く）
	FString PngPath;			// 書き出した PNG（書いたときだけ）
	FString PrintPngPath;		// 書き出した印刷用の PNG（書いたときだけ）
	bool bActivated = false;	// ゲームで使う版にしたか
	int32 ImageSize = 0;		// 素材の横［画素］
	int32 ImageHeight = 0;		// 素材の縦［画素］
};

namespace EvsPaperMapBake
{
	// アセットを置く場所と名前。
	EVSWORLDEDITOR_API FString PackageFolder();
	EVSWORLDEDITOR_API FString AssetNameFor(const FString& WorldId, int32 Version);

	// 見本の光の向き（材質の引数 LightDir の初めの値）。右・下・手前が正。左上から照らす。
	EVSWORLDEDITOR_API FLinearColor DefaultLightDir();

	// 世界 ID に使える文字（英数字・_・-）だけか。アセット名・ファイル名にそのまま使うので、それ以外は断る。
	EVSWORLDEDITOR_API bool IsValidWorldId(const FString& WorldId);

	// 次の版の番号。素材（3 枚のどれか）か PNG が既にある番号は飛ばす（前の版を消さない）。
	EVSWORLDEDITOR_API int32 NextVersion(const FString& WorldId, bool bCheckAsset, const FString& PngDir);

	// 町の名前を、画面に出す名前（GameData/towns.json の displayName。DEC-364）に替えた写し。
	EVSWORLDEDITOR_API FEvsWorldDoc WithShownTownNames(const FEvsWorldDoc& Doc);

	// ゲームの設定（paper_map.json）に入れる中身を、台本が出した info.json から作る。
	// 南（W1）と世界（W2）だけ。ほかの世界は、ゲームの地図ではないので偽を返す。
	EVSWORLDEDITOR_API bool IsGameMap(const FString& WorldId);
	EVSWORLDEDITOR_API bool MakeEntry(const FString& WorldId, const FString& PackageName, const FString& InfoJson, FEvsPaperMapEntry& OutEntry, FString& OutError);

	// 焼く：Doc から絵を作り、PNG と素材を残す。画面なしでも動く（コマンドレット op=papermap と同じ処理）。1 分ほどかかる。
	EVSWORLDEDITOR_API FEvsPaperMapBakeResult Bake(const FEvsWorldDoc& Doc, const FEvsPaperMapBakeOptions& Options);

	// 結果を、タブのお知らせに出す 1 文にする（版の番号・保存先・失敗の理由）。
	EVSWORLDEDITOR_API FString DescribeResult(const FEvsPaperMapBakeResult& Result);

	// 専用タブの「紙の地図を焼く」ボタンの中身（画面なしで試せる）。いま開いている世界の文書（保存前の編集も含む）から、
	// 世界 ID は文書のものを使って焼く。bWorldOpen が偽なら焼かずに「先に世界を開いてください」。お知らせの 1 文を返す。
	EVSWORLDEDITOR_API FString BakeOpenDoc(const FEvsWorldDoc& Doc, bool bWorldOpen, const FEvsPaperMapBakeOptions& BaseOptions, FEvsPaperMapBakeResult& OutResult);

	// 世界のフォルダー（WorldData/<世界ID>）から読んで焼く。読めなければ失敗を返す。
	EVSWORLDEDITOR_API FEvsPaperMapBakeResult BakeWorld(const FString& WorldsRoot, const FEvsPaperMapBakeOptions& Options);

	// 配布物へ入れる物（書き出しのとき EvsEventCook が足す）：設定が指す版の素材 3 枚と材質。
	// 焼いた古い版は入れない（1 版で 40MB を超えるため）。設定が無ければ空。無い素材と設定の誤りは OutMissing に入れる。
	EVSWORLDEDITOR_API TArray<FString> CookPackages(const FString& ConfigText, TFunctionRef<bool(const FString& PackageName)> Exists, TArray<FString>& OutMissing);
}
