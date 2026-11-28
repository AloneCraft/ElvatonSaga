#pragma once

#include "CoreMinimal.h"
#include "EvsMapImport.h"

class ALandscape;
class UMaterial;
class UTexture2D;

// 地面の仮の色付け（見た目を確かめるための仮。正式な地表の材質は後で決める）。
// 地形の分類ごとの色の画像と、世界の位置からその画像を貼る材質を、コードでその場で作る。
// アセットとして保存しない（一時のオブジェクト。Landscape の LandscapeMaterial が参照して生かす）。
// 草や岩の質感・地表の素材・混ぜ方の方針は、ここでは決めない。
namespace EvsTerrainPaint
{
	// 分類ごとの仮の色（sRGB）。海 濃い青・湖 紺・平地 明るい緑・森 濃い緑・山 灰色・高い山 茶色・砂地 黄土色・道 薄い茶・不明と札 黒。
	EVSWORLDEDITOR_API FColor ClassColor(EEvsTerrainClass Class);

	// 分類の画像（1 画素 1 分類）から、色の画像を作る。行 0 が北、列 0 が西のまま。補間しない。
	EVSWORLDEDITOR_API UTexture2D* CreateClassTexture(const FEvsTerrainMask& Mask);

	// 世界の位置から色の画像を読む材質を作る。+X が北・+Y が東、画像の行 0 が北の端・列 0 が西の端
	// （FEvsMaskTerrain の向きと同じ）。世界は原点中心の正方形（一辺 WorldSizeM）。
	EVSWORLDEDITOR_API UMaterial* CreateMaterial(UTexture2D* ClassTexture, double WorldSizeM);

	// Mask があれば、その分類の色を貼る材質を Landscape に付ける。
	// Mask が null（分類のない世界）なら何もしない。ただし、前にここで付けた材質が残っていれば外す（T1 などは今までの見た目に戻す）。
	EVSWORLDEDITOR_API void ApplyToLandscape(ALandscape* Landscape, const FEvsTerrainMask* Mask, double WorldSizeM);
}
