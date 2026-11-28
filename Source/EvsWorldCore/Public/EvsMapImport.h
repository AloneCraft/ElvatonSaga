#pragma once

#include "CoreMinimal.h"
#include "EvsTerrain.h"

// 地図画像の取り込み（純粋な計算だけ）。
// 画像ファイルの読み込みや意味データへの書き出しは、ここでは行わない。
// 仕様：仕様書/実装仕様/M1_レベルエディター/09_地図画像の取り込み.md

// 地形の分類。数値は試作（classify.ps1）の番号と同じ。
enum class EEvsTerrainClass : uint8
{
	Unknown,      // 0 黒など、どれにも決められない
	Sea,          // 1 海
	Lake,         // 2 湖・沼
	Plain,        // 3 平地
	Forest,       // 4 森
	Mountain,     // 5 山
	HighMountain, // 6 高い山・崖
	Sand,         // 7 砂地
	Road,         // 8 道
	Label,        // 9 札（白い四角）
	Count
};

// 1 画素 1 分類の画像。行 0 が北の端。
struct EVSWORLDCORE_API FEvsTerrainMask
{
	int32 Width = 0;
	int32 Height = 0;
	TArray<uint8> Classes;

	// 大きさを決め、すべて Fill の分類にする。
	void Init(int32 InWidth, int32 InHeight, EEvsTerrainClass Fill = EEvsTerrainClass::Unknown);

	bool InRange(int32 X, int32 Y) const { return X >= 0 && Y >= 0 && X < Width && Y < Height; }

	// 範囲の外は Unknown を返す。
	EEvsTerrainClass Get(int32 X, int32 Y) const;

	// 範囲の外は何もしない。
	void Set(int32 X, int32 Y, EEvsTerrainClass Value);
};

// 札（白い四角）。Rect の Max は含まない（幅 = Max.X - Min.X）。Center は画素の座標（含む範囲の真ん中）。
struct FEvsMapLabel
{
	FIntRect Rect;
	FIntPoint Center;
};

namespace EvsMapImport
{
	using FPalette = TArray<TPair<EEvsTerrainClass, FColor>>;

	// 試作の代表の色の表（0xRRGGBB をそのまま移したもの）。
	EVSWORLDCORE_API FPalette DefaultPalette();

	// R・G・B がどれも 24 未満の黒は Unknown。それ以外は RGB の 2 乗距離がいちばん近い代表の色の分類。
	// 同じ距離なら表の前のほうを取る。
	EVSWORLDCORE_API FEvsTerrainMask Classify(const TArray<FColor>& Pixels, int32 Width, int32 Height, const FPalette& Palette);

	// 半径 Radius の窓の多数決でならす。Unknown・Road・Label は票に入れない。
	// 自分が Road・Label ならそのまま残す。票が無ければ Unknown。
	EVSWORLDCORE_API void MajorityFilter(FEvsTerrainMask& Mask, int32 Radius);

	// Label の画素の 4 近傍のつながりごとに外接矩形を出す。幅・高さが MinSize〜MaxSize のものだけ。
	// 並びは中心の Y、次に X の小さい順。
	EVSWORLDCORE_API TArray<FEvsMapLabel> FindLabels(const FEvsTerrainMask& Mask, int32 MinSize = 6, int32 MaxSize = 48);

	// Label と Unknown の画素を、周り（8 近傍）の Label・Unknown・Road 以外の分類の多数で埋める。
	// 道は残す。全部埋まるか変化が止まるまで、最大 64 回。
	// 周りに埋める分類が 1 つも無い画素（道だけに囲まれたものなど）は残ることがある。
	EVSWORLDCORE_API void FillLabels(FEvsTerrainMask& Mask);

	// 分類ごとの画素の数。長さは EEvsTerrainClass::Count、添字は分類の番号。
	EVSWORLDCORE_API TArray<int32> CountClasses(const FEvsTerrainMask& Mask);

	// 分類の画像のファイル（意味データの sketch.terrainMask が指す）。形は小さな独自の形式：
	//   先頭 8 バイト "EVSMASK1"、続いて幅・高さを int32（リトルエンディアン）、続いて 1 画素 1 バイトの分類（行 0 が北）。
	// 一時ファイルへ書いてから置き換える。失敗したら理由を OutError へ入れて false を返す。
	EVSWORLDCORE_API bool WriteMaskFile(const FString& Path, const FEvsTerrainMask& Mask, FString& OutError);
	// 先頭の印・大きさ・長さ・分類の番号（Count 未満）を確かめる。確かめに通らなければ false で、OutMask は変えない。
	EVSWORLDCORE_API bool ReadMaskFile(const FString& Path, FEvsTerrainMask& OutMask, FString& OutError);

	// 分類から高さの計算を作る（共有して使う）。
	EVSWORLDCORE_API FEvsMaskTerrainPtr MakeMaskTerrain(const FEvsTerrainMask& Mask, double WorldSizeM, const FEvsMaskTerrainSettings& Settings);
}

// 分類の画像から高さを作る。作った後は中身を変えないので、どのスレッドから呼んでもよい。
// 世界は原点中心の正方形（一辺 WorldSizeM）。座標は +X が北、+Y が東（仕様書 M1-01）。画像の行 0 が北の端（+X）、列 0 が西の端（-Y）。
class EVSWORLDCORE_API FEvsMaskTerrain
{
public:
	FEvsMaskTerrain(const FEvsTerrainMask& InMask, double InWorldSizeM, const FEvsMaskTerrainSettings& InSettings);

	// 地点 (X, Y)［m］の高さ［m］。世界の外は端の値。
	double HeightM(double X, double Y) const;

	const FEvsMaskTerrainSettings& GetSettings() const { return Settings; }

private:
	// 画素の中心の値を双線形補間する。
	double Bilinear(const TArray<float>& Field, double X, double Y) const;

	// 波長 WavelengthM から始めて、波長を半分ずつにしながら Octaves 段重ねた勾配ノイズ（−1〜1 ほどにそろえる）。
	double Fbm(double X, double Y, double WavelengthM, int32 Octaves, uint64 Layer) const;

	// 分類の表を読む位置を、勾配ノイズでずらす（WarpAmplitudeM が 0 ならそのまま）。
	void WarpPoint(double X, double Y, double& OutX, double& OutY) const;

	FEvsMaskTerrainSettings Settings;
	int32 Width = 0;
	int32 Height = 0;
	double WorldSizeM = 0.0;
	double CellM = 1.0;
	TArray<float> LandField;     // 画素ごとの陸の高さ（海岸の重みと山の分と凹凸を除く）
	TArray<float> MountainField; // 画素ごとの山の高さ（海岸の重み・尾根の筋・谷は問い合わせのときに掛ける）
	TArray<float> HighField;     // 画素ごとの高い山の上乗せ（同上）
	TArray<float> SeaDistField;  // 画素ごとの、海までの距離［m］（海の画素は 0。海が無ければ大きな値）
	FEvsTerrainSampler NoiseSampler;
};
