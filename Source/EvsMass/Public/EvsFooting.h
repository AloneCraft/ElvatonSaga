#pragma once

#include "CoreMinimal.h"

// 足場の悪い所（干上がった川底のぬかるみ・岩場。仕様書 11.03、利用者の決定 DEC-314 の (4)）。
// 世界の座標（m。X が北・Y が東。UE の cm の座標を 100 で割ったもの）の多角形の中では、歩く速さが倍率だけ落ちる。
// 値は GameData/footing_areas.json（読み込みと検査はゲーム本体 EvsFootingData）。ここは判定だけを持つ。

// 足場の悪い 1 つの領域（今の世界のものだけに絞ったあと）。
struct EVSMASS_API FEvsFootingArea
{
	FName Id;
	FName Kind;						// "mud"（ぬかるみ）か "rock"（岩場）
	float SpeedScale = 1.f;			// 歩く速さの倍率（0 より大きく 1 以下）
	TArray<FVector2D> PolygonM;		// 領域の形（m）
	FBox2D BoundsM = FBox2D(ForceInit);	// 外接矩形（先にふるうため。SetPolygon が決める）

	void SetPolygon(const TArray<FVector2D>& InPolygonM);
};

namespace EvsFooting
{
	// 多角形の内側か（偶奇の規則。辺の上は不定）。点が 3 つ未満なら false。
	EVSMASS_API bool PointInPolygon(const TArray<FVector2D>& PolygonM, const FVector2D& PointM);

	// 位置（m）の足場の倍率。どの領域の中にもなければ 1。重なっていれば小さい方。外接矩形で先にふるう。
	EVSMASS_API float ScaleAt(const TArray<FEvsFootingArea>& Areas, double XM, double YM);

	// 試験と診断用：位置（m）が入っている領域のうち、倍率が最も小さいもの。無ければ nullptr。
	EVSMASS_API const FEvsFootingArea* FindAt(const TArray<FEvsFootingArea>& Areas, double XM, double YM);

	// 領域の中の人物の倍率を確かめ直す間隔（秒）。毎フレームは判定しない。
	inline constexpr double CheckIntervalSec = 0.25;
}
