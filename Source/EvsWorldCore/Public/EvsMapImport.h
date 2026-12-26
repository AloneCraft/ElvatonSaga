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

// アレンジ（DEC-124）：地図画像の陸と島の並びと、札（町）の位置関係だけを残し、海岸・山・湖・砂地・森を作り直す。
// 「原作の地図と見比べれば、言われてみれば分かる」程度に離すための設定。
struct FEvsArrangeSettings
{
	double Strength = 0.0;				// 混ぜ具合。0 は画像のまま、1 は強め（W1 の画像で、元の陸との重なりが約 0.67）。0〜1 に収める
	int64 Seed = 1;						// 乱数の種。同じ画像・同じ種・同じ混ぜ具合なら同じ結果
	// 以下は Strength = 1 のときの値（Strength を掛けて使う）。
	double BlurM = 500.0;				// 画像の輪郭をぼかす幅。細かい海岸の形を捨てる
	double WarpAmplitudeM = 1600.0;		// 全体を大きく曲げる量
	double WarpWavelengthM = 3200.0;	// 曲げる波の長さ
	double CoastNoise = 0.55;			// 海岸を作り直すノイズの強さ（ぼかした陸の値 0〜1 に足す）
	double CoastWavelengthM = 1200.0;	// 海岸のノイズの波長（入り江・岬・小島の大きさ）
};

struct FEvsArrangeResult
{
	FEvsTerrainMask Mask;				// 作り直した分類
	TArray<FIntPoint> LabelCenters;		// 札の中心を、作り直した地図の上へ移したもの（入力と同じ並び）
	double LandOverlap = 1.0;			// 元の陸との重なり（LandOverlap 関数の値）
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

	// アレンジする（DEC-124）。Source は札の穴埋めの後の分類。LabelCenters は札の中心（画素）。
	// 陸の画素の数と、陸の中の分類ごとの画素の数は元と同じにする（道は平地に入れる。道は街道の生成が作る）。
	// 札は、曲げた先へ移し、近くの平らな陸へ寄せる。Strength が 0 以下なら Source をそのまま返す。
	EVSWORLDCORE_API FEvsArrangeResult Arrange(const FEvsTerrainMask& Source, double WorldSizeM, const TArray<FIntPoint>& LabelCenters, const FEvsArrangeSettings& Settings);

	// 陸（海でない画素）の重なり：両方とも陸の画素の数 ÷ どちらかが陸の画素の数（0〜1）。大きさが違えば 0。
	EVSWORLDCORE_API double LandOverlap(const FEvsTerrainMask& A, const FEvsTerrainMask& B);

	// 大まかな並びの似かた：Blocks × Blocks の区画ごとの陸の割合の相関係数（−1〜1）。
	EVSWORLDCORE_API double CoarseLandCorrelation(const FEvsTerrainMask& A, const FEvsTerrainMask& B, int32 Blocks = 8);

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

	// 地点 (X, Y)［m］が湖か。高さと同じく、ゆがめた位置で分類の表を読む（湖の画素の重みを双線形補間して 0.5 以上）。DEC-315。
	bool IsLakeAt(double X, double Y) const;

	// 地点 (X, Y)［m］から海までの、およその距離［m］（画素から求めた値。海の中は 0。海が無い・空の地図は 1.0e6）。DEC-417(1)。
	double SeaDistanceM(double X, double Y) const;
	// 地点 (X, Y)［m］が山か。高さと同じ読み方で、山の分の高さがあれば true。
	bool IsMountainAt(double X, double Y) const;

	// 湖の水面の高さ［m］：平地の高さより LakeWaterBelowPlainM 低い（湖の底は平地より LakeDepthM 低い）。DEC-315。
	double LakeWaterLevelM() const { return Settings.PlainHeightM - LakeWaterBelowPlainM; }
	// 地点 (X, Y)［m］の地面の高さが GroundM のとき、歩いて入れない水か（海面か、湖の中では湖の水面より WaterBlockDepthM 以上低い）。
	// ゲーム（主人公・仲間・敵の歩き）と、町の立地の検査（CHK-03）が同じ判定を使う（DEC-316・342）。
	bool IsBlockedWaterAt(double X, double Y, double GroundM) const;
	static constexpr double WaterBlockDepthM = 0.3;	// 【仮】岸の際の浅い所は歩ける
	static constexpr double LakeWaterBelowPlainM = 2.0;	// 【仮】湖の深さは LakeDepthM - 2m（いまは 4m）

private:
	// 画素の中心の値を双線形補間する。
	double Bilinear(const TArray<float>& Field, double X, double Y) const;

	// 波長 WavelengthM から始めて、波長を半分ずつにしながら Octaves 段重ねた勾配ノイズ（−1〜1 ほどにそろえる）。
	double Fbm(double X, double Y, double WavelengthM, int32 Octaves, uint64 Layer) const;

	// 分類の表を読む位置を、勾配ノイズでずらす（WarpAmplitudeM が 0 ならそのまま）。
	void WarpPoint(double X, double Y, double& OutX, double& OutY) const;

	// 起伏のノイズを読む位置（Settings.NoiseOriginM からの位置）。
	FVector2D NoisePoint(double X, double Y) const { return FVector2D(X - Settings.NoiseOriginM.X, Y - Settings.NoiseOriginM.Y); }

	FEvsMaskTerrainSettings Settings;
	int32 Width = 0;
	int32 Height = 0;
	double WorldSizeM = 0.0;
	double CellM = 1.0;
	TArray<float> LandField;     // 画素ごとの陸の高さ（海岸の重みと山の分と凹凸を除く）
	TArray<float> LakeField;     // 画素ごとの湖の重み（湖 1、ほか 0）。IsLakeAt が使う
	TArray<float> MountainField; // 画素ごとの山の高さ（海岸の重み・尾根の筋・谷は問い合わせのときに掛ける）
	TArray<float> HighField;     // 画素ごとの高い山の上乗せ（同上）
	TArray<float> SeaDistField;  // 画素ごとの、海までの距離［m］（海の画素は 0。海が無ければ大きな値）
	FEvsTerrainSampler NoiseSampler;
};
