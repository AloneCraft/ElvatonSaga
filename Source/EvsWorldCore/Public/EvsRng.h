#pragma once

#include "CoreMinimal.h"

// 状態を持たない乱数。種と番号から毎回同じ値を作る。
// エンジンの乱数やノイズ関数を使わないのは、エンジンの版が変わっても結果を変えないためである
// （仕様書/実装仕様/M1_レベルエディター/03_生成規則.md「乱数」）。
namespace EvsRng
{
	// SplitMix64 の仕上げの混ぜ込み。
	FORCEINLINE uint64 Mix(uint64 Z)
	{
		Z += 0x9E3779B97F4A7C15ULL;
		Z = (Z ^ (Z >> 30)) * 0xBF58476D1CE4E5B9ULL;
		Z = (Z ^ (Z >> 27)) * 0x94D049BB133111EBULL;
		return Z ^ (Z >> 31);
	}

	FORCEINLINE uint64 Hash(uint64 Seed, uint64 A, uint64 B = 0, uint64 C = 0)
	{
		uint64 H = Mix(Seed);
		H = Mix(H ^ A);
		H = Mix(H ^ (B + 0x632BE59BD9B4E019ULL));
		H = Mix(H ^ (C + 0xD6E8FEB86659FD93ULL));
		return H;
	}

	// 文字列（ID など）を番号へ変える。大文字と小文字を区別する。
	EVSWORLDCORE_API uint64 HashString(const FString& Text);

	// 0 以上 1 未満。
	FORCEINLINE double Unit(uint64 H)
	{
		return static_cast<double>(H >> 11) * (1.0 / 9007199254740992.0);
	}
}
