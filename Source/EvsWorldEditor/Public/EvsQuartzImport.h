#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "EvsQuartzImport.generated.h"

// Quartz 音楽システム（4.27。Epic の公式の音の教材）の SoundWave を、このプロジェクトへ取り込む（仕様書 17。画面なしの実行入口）。
//   UnrealEditor-Cmd.exe <uproject> -run=EvsImportQuartz -pick=<選んだ一覧> [-dest=/Game/Evs/Audio/Quartz]
// 前もって、選んだ元のファイルを「元と同じパッケージのパス」の位置（Content/Music/Audio/…）へ一時に写しておく
// （Work/Scratch/import_quartz.sh がやる。終わると消す）。ここでは、それを読み込み、SoundWave だけを新しいパッケージ
// （dest の下）へ複製して保存する。SoundClass・減衰・コンカレンシー・サブミックス・エフェクトなどの参照は外し、外したものを記録に出す。
// 終了コード：すべて取り込めたら 0、取り込めないものがあれば 1、実行できない（一覧が読めない）なら 2。
namespace EvsQuartzImport
{
	// 選んだ一覧の 1 行（タブ区切り）：新しい名前  元のパッケージ  loop か once  用途の説明
	struct FEntry
	{
		FString DestName;
		FString SourcePackage;	// /Game/Music/Audio/… で始まる（Epic の教材の部分だけ。第三者のパックは取り込まない）
		bool bLoop = false;		// 曲は繰り返す
		FString Use;
	};

	inline constexpr const TCHAR* SourceRoot = TEXT("/Game/Music/Audio/");

	// 一覧を読む。# で始まる行と空行は飛ばす。名前の文字・重複・元のパスの位置・loop/once を検査し、誤りは OutErrors へ（false を返す）。
	EVSWORLDEDITOR_API bool ParsePick(const FString& Text, TArray<FEntry>& OutEntries, TArray<FString>& OutErrors);
}

UCLASS()
class EVSWORLDEDITOR_API UEvsImportQuartzCommandlet : public UCommandlet
{
	GENERATED_BODY()
public:
	virtual int32 Main(const FString& Params) override;
};
