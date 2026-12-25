#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"

class UMaterial;
class UTexture2D;

// 紙の地図の素材 3 枚の設定と、重ねる材質 M_PaperMap（DEC-450）。
// 3 枚の決まり：Clean＝汚れの無い絵（sRGB）。Stain＝しみ・はげの色と濃さ（sRGB の RGB と A）。
// Relief＝色を変換しない。R・G＝紙の面の向き（0.5 が平ら。画像の右と下が正）、B＝明るさ÷1.1（紙の目が 1 より明るい所を持つため）、A＝紙がある所。
// 台本 Tools/PaperMap/draw.js の compose が同じ式で印刷用の絵を作る。式を変えるときは両方を直す（Tools/tests/test_paper_map.py が数を見比べる）。
namespace EvsPaperMapMaterial
{
	enum class ELayer : uint8 { Clean, Stain, Relief };

	// 材質のパッケージの名前（/Game/Evs/Maps/PaperMap/M_PaperMap）。
	FString PackageName();

	// 画素（BGRA8）を入れ、紙の地図の素材としての設定をする。bCompress が偽なら圧縮しない（小さい無地用）。
	void SetUpTexture(UTexture2D& Texture, int32 Width, int32 Height, const uint8* Bgra, ELayer Layer, bool bCompress = true);

	// 材質を作る（保存はしない）。素材の引数は Clean・Stain・Relief、数は ReliefStrength・Age、向きは LightDir。
	// 頂点の色 RGB は、折れた面ごとの明暗として最後に掛ける（1 が無地）。頂点の A は全体の濃さ。
	UMaterial* Build(UObject* Outer, FName Name, EObjectFlags Flags, UTexture2D* Plain, UTexture2D* PlainRelief);

	// 材質のアセットが無ければ、引数の初めの値に使う小さい無地の素材 2 枚と一緒に作って保存する。あれば何もしない。
	bool EnsureSaved(FString& OutError);

	// アセットを 1 つ保存する。
	bool SaveAsset(UObject& Asset, FString& OutError);
}
