#pragma once

// 試験で共通に使う時間の刻み。
// 試験のファイルごとに無名の名前空間で同じ名前を決めると、まとめて読むビルド（unity）で
// ファイルの組み合わせが変わったときに名前がぶつかる（2026-12-06 に 2 回起きた）。ここで 1 回だけ決め、各ファイルは using で使う。
namespace EvsTestTiming
{
	inline constexpr float FrameSec = 1.f / 60.f;	// 1 コマ（60 分の 1 秒）
}
