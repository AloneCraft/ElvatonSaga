#pragma once

#include "CoreMinimal.h"
#include "EvsGameRules.h"

// テスト用のミニマップの状態（UE5 の「Elvaton 窓での確認」の設定が入っているときだけ使う）。
// 行き先は町の一覧の番号で選ぶ。端へ来ると反対側へ回る。
struct FEvsDevMapState
{
	bool bOpen = false;
	int32 Index = 0;

	void Toggle() { bOpen = !bOpen; }

	// 行き先を Delta だけ動かす（Count 個のうち、端で回る）。
	void Move(int32 Delta, int32 Count)
	{
		if (Count <= 0)
		{
			Index = 0;
			return;
		}
		Index = ((Index + Delta) % Count + Count) % Count;
	}
};

// 選んでいる町へ飛ぶ道のりの下見（頂点の高さを、飛ぶ前に見るため）。
struct FEvsDevMapPreview
{
	int32 Index = -1;						// どの町の下見か（-1 は無い）
	EvsTravel::FFlightPlan Plan;
	TArray<double> GroundZ;					// 道のりに沿った地面の高さ（cm）。始めから終わりまで等間隔
};

// テスト用のミニマップの位置（描く側と、クリックを受ける側で同じ計算を使う）。
namespace EvsDevMapLayout
{
	constexpr float PanelW = 456.f;
	constexpr float MapW = 428.f;
	constexpr float MapH = 300.f;
	constexpr float LineH = 22.f;
	constexpr float ProfileH = 90.f;	// 飛ぶ道のりを横から見た図の高さ

	// パネルの左上（画面の右上に寄せる）。
	inline FVector2D PanelOrigin(float ViewW) { return FVector2D(ViewW - PanelW - 24.f, 24.f); }

	// 地図の左上。
	inline FVector2D MapOrigin(float ViewW) { return PanelOrigin(ViewW) + FVector2D(14.f, 2.f * LineH + 12.f); }

	struct FBounds
	{
		double MinX = 0.0;
		double MaxX = 0.0;
		double MinY = 0.0;
		double MaxY = 0.0;
	};

	// 町の位置（m）の範囲。
	inline FBounds BoundsOf(const TArray<EvsTravel::FTownSite>& Towns)
	{
		FBounds B;
		if (Towns.Num() == 0)
		{
			return B;
		}
		B.MinX = B.MaxX = Towns[0].Center.X;
		B.MinY = B.MaxY = Towns[0].Center.Y;
		for (const EvsTravel::FTownSite& T : Towns)
		{
			B.MinX = FMath::Min(B.MinX, T.Center.X);
			B.MaxX = FMath::Max(B.MaxX, T.Center.X);
			B.MinY = FMath::Min(B.MinY, T.Center.Y);
			B.MaxY = FMath::Max(B.MaxY, T.Center.Y);
		}
		return B;
	}

	// 町の位置（m）を、地図の上の位置にする。北（X）が上、東（Y）が右。
	inline FVector2D ToMap(const FVector2D& M, const FBounds& B, const FVector2D& MapOrigin)
	{
		const double SpanX = FMath::Max(B.MaxX - B.MinX, 1.0);
		const double SpanY = FMath::Max(B.MaxY - B.MinY, 1.0);
		return MapOrigin + FVector2D((M.Y - B.MinY) / SpanY * MapW, (B.MaxX - M.X) / SpanX * MapH);
	}
}

// テスト用メニューのボタン（クリックでも、ゲームパッドでも、同じ命令を使う）。
enum class EEvsDevUiCommand : uint8
{
	None,
	OpenReview,	// 窓での確認を開く
	OpenMap,	// ミニマップを開く
	Prev,
	Next,
	Ok,			// 確認では「○」、ミニマップでは「飛ぶ」
	Ng,
	Unsure,
	Close,
};

struct FEvsDevUiButton
{
	FVector2D Origin = FVector2D::ZeroVector;
	FVector2D Size = FVector2D::ZeroVector;
	EEvsDevUiCommand Command = EEvsDevUiCommand::None;
	FString Label;

	bool Contains(const FVector2D& Point) const
	{
		return Point.X >= Origin.X && Point.X <= Origin.X + Size.X && Point.Y >= Origin.Y && Point.Y <= Origin.Y + Size.Y;
	}
};

namespace EvsDevUiLayout
{
	constexpr float ButtonW = 152.f;
	constexpr float ButtonH = 32.f;
	constexpr float ButtonGap = 8.f;

	// ボタンの並び。どちらも開いていないときは上の中央に「確認」「ミニマップ」。開いているときは、下の左に操作のボタン。
	// View は画面の大きさ（スレートの単位）。
	inline TArray<FEvsDevUiButton> Buttons(bool bReviewOpen, bool bMapOpen, const FVector2D& View)
	{
		TArray<TPair<EEvsDevUiCommand, FString>> Items;
		float StartX = 24.f;
		float Y = View.Y - 180.f;
		if (bReviewOpen)
		{
			Items = { { EEvsDevUiCommand::Prev, TEXT("前へ") }, { EEvsDevUiCommand::Next, TEXT("次へ") }, { EEvsDevUiCommand::Ok, TEXT("○ これでよい") },
				{ EEvsDevUiCommand::Ng, TEXT("× 直す") }, { EEvsDevUiCommand::Unsure, TEXT("？ わからない") }, { EEvsDevUiCommand::Close, TEXT("閉じる") } };
		}
		else if (bMapOpen)
		{
			Items = { { EEvsDevUiCommand::Prev, TEXT("前の町") }, { EEvsDevUiCommand::Next, TEXT("次の町") }, { EEvsDevUiCommand::Ok, TEXT("風の笛で飛ぶ") }, { EEvsDevUiCommand::Close, TEXT("閉じる") } };
		}
		else
		{
			Items = { { EEvsDevUiCommand::OpenReview, TEXT("窓での確認") }, { EEvsDevUiCommand::OpenMap, TEXT("ミニマップ") } };
			StartX = View.X * 0.5f - (Items.Num() * (ButtonW + ButtonGap) - ButtonGap) * 0.5f;
			Y = 8.f;
		}
		TArray<FEvsDevUiButton> Out;
		for (int32 Index = 0; Index < Items.Num(); ++Index)
		{
			FEvsDevUiButton Button;
			Button.Origin = FVector2D(StartX + Index * (ButtonW + ButtonGap), Y);
			Button.Size = FVector2D(ButtonW, ButtonH);
			Button.Command = Items[Index].Key;
			Button.Label = Items[Index].Value;
			Out.Add(Button);
		}
		return Out;
	}

	// 画面の左上から見た位置 Point にあるボタンの命令。無ければ None。
	inline EEvsDevUiCommand HitTest(bool bReviewOpen, bool bMapOpen, const FVector2D& View, const FVector2D& Point)
	{
		for (const FEvsDevUiButton& Button : Buttons(bReviewOpen, bMapOpen, View))
		{
			if (Button.Contains(Point))
			{
				return Button.Command;
			}
		}
		return EEvsDevUiCommand::None;
	}
}
