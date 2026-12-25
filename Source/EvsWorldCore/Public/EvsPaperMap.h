#pragma once

#include "CoreMinimal.h"

struct FEvsWorldDoc;

// 紙の地図（仕様書 14.08.04・決定記録 DEC-195・200）。純粋な計算だけ（エンジンの絵の部品・ファイルに依存しない）。
// 世界の高さ・水・森・川・街道・町の円から、紙に描いた風の画像（画素の並び）を作る。
// 画像をアセットへ焼くこと・PNG へ書き出すことは、エディター側（EvsWorldEditor の EvsPaperMapBake）が行う。
// 色・線・紙の質感の細部は【仮】（細かい決まりは未確定。14.08.04「未確定事項」）。町名の札は、文字を濃淡にする部品（FEvsPaperMapTextRasterizer）を渡されたときだけ描く（部品はエディター側が与える。純粋な計算にフォントを持ち込まないため）。羅針盤などの飾りは、この段では描かない。

// 川・街道の折れ線（世界座標［m］。+X が北、+Y が東）。
struct FEvsPaperMapLine
{
	TArray<FVector2D> Points;
	double WidthM = 6.0;
};

// 文字を濃淡にした画像（0 が無し、255 が文字の中）。行 0 が上。
struct FEvsPaperMapGlyphMask
{
	int32 Width = 0;
	int32 Height = 0;
	TArray<uint8> Alpha;	// Width x Height
};

// 文字を、おおよそ指定の高さ［画素］の濃淡の画像にする部品。できなければ false（その町の札は描かない）。
using FEvsPaperMapTextRasterizer = TFunction<bool(const FString& Text, int32 HeightPx, FEvsPaperMapGlyphMask& OutMask)>;

// 町の円（世界座標［m］）。
struct FEvsPaperMapTown
{
	FVector2D Center = FVector2D::ZeroVector;
	double RadiusM = 80.0;
	FString Name;	// 町名の札に書く名前。空なら札なし
};

// 絵にする元のデータ。世界の文書（FEvsWorldDoc）から MakeInput で作る。試験は直接組み立てられる。
struct EVSWORLDCORE_API FEvsPaperMapInput
{
	double WorldSizeM = 4032.0;
	double SeaLevelM = 0.0;			// これより低い所は水
	int32 GridN = 0;				// 高さの格子の一辺。0 なら高さのデータなし（白い紙に枠だけ）
	TArray<float> Heights;			// GridN x GridN。行 0 が北の端、列 0 が西の端。値は高さ［m］
	TArray<uint8> Forest;			// 同じ大きさ。0 以外が森。空なら森なし
	TArray<FEvsPaperMapLine> Rivers;
	TArray<FEvsPaperMapLine> Roads;
	TArray<FEvsPaperMapTown> Towns;
	FEvsPaperMapTextRasterizer TextRasterizer;	// 町名の札用。空なら札を描かない

	bool HasGrid() const { return GridN > 0 && Heights.Num() == GridN * GridN; }
};

// 絵の設定。色はすべて【仮】。
struct EVSWORLDCORE_API FEvsPaperMapSettings
{
	int32 ImageSize = 2048;				// 正方形の一辺［画素］。64〜16384 に収める
	double MarginFraction = 0.05;		// 縁の余白（一辺に対する割合）
	double ContourIntervalM = 50.0;		// 等高線の間隔［m］。0 以下で等高線なし

	FColor Paper = FColor(236, 222, 190);		// 紙の色（陸の地）
	FColor PaperMargin = FColor(224, 207, 170);	// 縁の余白
	FColor Water = FColor(168, 196, 206);		// 水（浅い所）
	FColor WaterDeep = FColor(120, 160, 180);	// 水（深い所）
	FColor Forest = FColor(118, 148, 92);		// 森
	FColor Mountain = FColor(176, 140, 98);		// 山（高い所の色づけ）
	FColor Ink = FColor(74, 56, 40);			// 輪郭・等高線・枠のインク
	FColor River = FColor(70, 110, 160);		// 川
	FColor Road = FColor(150, 70, 50);			// 街道
	FColor TownFill = FColor(196, 70, 58);		// 町の円の中
	double TownLabelFraction = 0.011;			// 町名の札の文字の高さ（絵の一辺に対する割合）【仮】。12〜40 画素に収める
	FColor TownLabelHalo = FColor(240, 228, 200);	// 町名の札の文字の縁取り（読みやすくする紙色）【仮】

	// 紙の古び（一人称で広げて見せるための質感。DEC-246）。すべて画素の位置だけから決まる（乱数・時刻を使わない）。0 で無効。値は【仮】。
	int32 FoldColumns = 2;				// 縦の折り目の本数（2 なら紙が横に 3 つに折れる）
	int32 FoldRows = 2;					// 横の折り目の本数
	double FoldStrength = 0.32;			// 折り目の濃さ（暗い線と、両側の明暗）
	double StainStrength = 0.22;		// しみの濃さ
	double EdgeWear = 0.55;				// 縁の傷み（縁ほど濃く）
	FColor StainColor = FColor(150, 108, 58);	// しみの色
	FColor EdgeWearColor = FColor(96, 66, 38);	// 縁の傷みの色
};

// 描いた画像。BGRA の画素。行 0 が上（北）。
struct EVSWORLDCORE_API FEvsPaperMapImage
{
	int32 Width = 0;
	int32 Height = 0;
	TArray<FColor> Pixels;
};

namespace EvsPaperMap
{
	// 設定を範囲に収めた一辺（画素）。
	EVSWORLDCORE_API int32 ClampedImageSize(const FEvsPaperMapSettings& Settings);

	// 世界座標［m］から、画像の画素の座標（小数。画素の中心が +0.5）。地図の外へも延長する。
	EVSWORLDCORE_API FVector2D WorldToPixel(const FEvsPaperMapSettings& Settings, double WorldSizeM, const FVector2D& WorldPoint);

	// WorldToPixel の逆。画素の座標から世界座標［m］。
	EVSWORLDCORE_API FVector2D PixelToWorld(const FEvsPaperMapSettings& Settings, double WorldSizeM, const FVector2D& Pixel);

	// 高さの格子の一辺。絵の地図の部分の画素数に合わせるが、2048 より細かくしない（印刷用の大きな絵でも同じ。DEC-345(8)）。
	EVSWORLDCORE_API int32 GridSizeFor(const FEvsPaperMapSettings& Settings);

	// 世界の文書から元のデータを作る。GridN は高さの格子の一辺（8〜4096 に収める）。
	// 地形は MakeTerrainSampler（分類があればその高さ、なければ山地の楕円）。森は分類の「森」か、意味データの森の楕円。
	// 川は rivers、街道は「町の中心 → 経由点 → 町の中心」、町は円。作りかけの文書（町・川が無い、地形の分類が無い）でも作れる。
	EVSWORLDCORE_API FEvsPaperMapInput MakeInput(const FEvsWorldDoc& Doc, int32 GridN);

	// 町名の札の左上の位置（画素）を決める。Centers・Radii は町の円（画素）、Sizes は札の文字の大きさ（画素）。
	// 第一候補は円の真下。ほかの札・町の円とぶつかるときは上・右・左の順に試し、どれも収まらなければ真下のまま。
	EVSWORLDCORE_API TArray<FIntPoint> PlaceTownLabels(const TArray<FVector2D>& Centers, const TArray<double>& Radii, const TArray<FIntPoint>& Sizes, int32 S, int32 Margin);

	// 描く。同じ入力・同じ設定なら、いつも同じ画素になる（乱数・時刻を使わない）。
	// 高さのデータが無いとき（HasGrid が偽）は、紙と枠だけ描く。
	EVSWORLDCORE_API FEvsPaperMapImage Render(const FEvsPaperMapInput& Input, const FEvsPaperMapSettings& Settings);

	// MakeInput と Render をつなぐ。格子の大きさは絵の地図の部分の画素数に合わせる（上限 2048）。
	EVSWORLDCORE_API FEvsPaperMapImage Bake(const FEvsWorldDoc& Doc, const FEvsPaperMapSettings& Settings, const FEvsPaperMapTextRasterizer& TextRasterizer = FEvsPaperMapTextRasterizer());
}
