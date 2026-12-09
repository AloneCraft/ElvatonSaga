#pragma once

#include "CoreMinimal.h"
#include "EvsDungeonPlacement.h"
#include "Dom/JsonObject.h"

// 画面なしの実行入口の中身（仕様書 M1-05「コマンドレット」。DEC-129）。コマンドレット（UEvsWorldCommandlet）から呼ぶ。
// 生成コアだけを使い、レベルを開かない。試験からも直接呼べる。
//   check  : 読み込みと全生成、検査。誤りがあれば終了コード 1
//   hash   : 計画ハッシュと部分ハッシュ
//   edit   : script（JSON）の編集操作の列を順に当て、各段の検査結果とハッシュを出す。新しい誤りが出る操作は断る（専用タブと同じ）。
//            save を付けたときだけ保存する（正本の T1 へは保存しない）
//            反映された段には dirty（増分の生成：full・areaFraction・actors・tiles）も出す。専用タブの増分の反映が作り直す範囲と同じ計算。
//   fix    : 検査の誤りを、修正候補（EvsWorldFix）の最初の合格する候補で直す。誤りが減ったときだけ保存する（dry で保存しない）。
//            prefer=<町ID>:coast|high,… で、広い範囲から探すときの好み（海ぞい・標高の高い所）を町ごとに渡せる。当てた候補は報告の fixes に出る
//   expand : mode=border|spacing、size=8064|16128 で広げた世界を out（新しい世界 ID）へ作る
//   bench  : 各段の所要時間を測る
// 終了コード：すべて合格 0、不合格あり 1、実行できない 2。
struct FEvsCliResult
{
	int32 ExitCode = 2;
	TSharedPtr<FJsonObject> Report;
	TArray<FString> Messages;	// 記録へ出す文（日本語）
};

namespace EvsWorldCli
{
	// WorldsRoot は世界のフォルダーを並べた場所（ふつうは <プロジェクト>/WorldData）。Args はコマンドの値（world・op・script・save・mode・size・out）。
	EVSWORLDCORE_API FEvsCliResult Run(const FString& WorldsRoot, const TMap<FString, FString>& Args);

	// ダンジョンの並びを作る関数（WFC はエディターにあるので、エディターの道具が渡す。DEC-290）。作れなければ false と理由。
	using FDungeonLayoutMaker = TFunction<bool(const FEvsDungeonPlanEntry& Entry, FEvsDungeonLayout& OutLayout, FString& OutError)>;
	// MakeLayout を渡すと、操作 placeDungeons が使える（渡さないと placeDungeons は断る）。
	EVSWORLDCORE_API FEvsCliResult Run(const FString& WorldsRoot, const TMap<FString, FString>& Args, const FDungeonLayoutMaker& MakeLayout);
}
