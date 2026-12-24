#pragma once

#include "CoreMinimal.h"

// メニューの表（仲間・装備・持ち物。DEC-428）の、並べ替え・絞り込み・矩形選択の計算。画面や世界を知らない。
namespace EvsGrid
{
	struct FColumn
	{
		FName Id;
		FString Title;
	};

	struct FCell
	{
		FString Text;
		double Number = 0.0;
		bool bNumber = false;	// 真なら並べ替えは Number の大小
		FCell() = default;
		FCell(const FString& InText) : Text(InText) {}
		FCell(const FString& InText, double InNumber) : Text(InText), Number(InNumber), bNumber(true) {}
	};

	struct FRow
	{
		int32 Id = 0;
		TArray<FCell> Cells;
	};

	// 利用者が見出しで選んだ並べ替えと絞り込み。
	struct FView
	{
		FName SortColumn;	// None なら、もとの並びのまま
		bool bDescending = false;
		TMap<FName, TSet<FString>> Hidden;	// 列ごとの、出さない値
		bool IsDefault() const;
	};

	// 見出しを押す：小さい順 → 大きい順 → もとの並び。
	void ClickHeader(FView& View, FName Column);
	// 絞り込みの欄の印を付け外しする。
	void SetShown(FView& View, FName Column, const FString& Value, bool bShown);
	bool IsShown(const FView& View, FName Column, const FString& Value);
	// 絞り込んで並べ替えた後の、行の番号（Id）。空の欄は、向きによらず後ろ。
	TArray<int32> Apply(const TArray<FColumn>& Columns, const TArray<FRow>& Rows, const FView& View);
	// 絞り込みの欄に出す値（その列の全部の値。小さい順。重ねない）。
	TArray<FString> Values(const TArray<FRow>& Rows, int32 Column);

	// 縦の範囲 Y0〜Y1 に少しでも重なる行の番号（Spans は行ごとの上下）。
	TArray<int32> RowsInRange(const TArray<FVector2D>& Spans, double Y0, double Y1);
	// 矩形の周りを回る点線。Offset を時間で増やすと、線が流れて見える。
	TArray<TPair<FVector2D, FVector2D>> Dashes(const FVector2D& Min, const FVector2D& Max, double Dash, double Gap, double Offset);
}
