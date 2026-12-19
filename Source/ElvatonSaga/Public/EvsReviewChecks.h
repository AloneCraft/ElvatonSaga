#pragma once

#include "CoreMinimal.h"

// 窓での確認（手での確認の「未」の項目）を、遊びの中で一つずつ見て答えるための仕組み（開発用）。
// 起動に -EvsReview が付いているときだけ働く。配る版では何も出ない。
// 答えは Work/Review/answers.json に書く（利用者の保存とは別）。

struct FEvsReviewItem
{
	const TCHAR* Id = TEXT("");			// 手での確認の番号（例：H-261）
	const TCHAR* Title = TEXT("");		// 項目の名前
	const TCHAR* Question = TEXT("");	// 見て答える内容（手での確認の「見た目・確認内容」）
	bool bHasPosition = false;			// 矢印を出せる場所があるか
	FVector2D PositionCm = FVector2D::ZeroVector;	// 場所（cm。+X が北、+Y が東）
};

enum class EEvsReviewAnswer : uint8
{
	None,
	Ok,		// ○：これでよい
	Ng,		// ×：直してほしい
	Unsure	// わからない：あとで見る
};

namespace EvsReviewChecks
{
	// 起動に -EvsReview が付いているか。
	bool IsEnabled();

	// 歩く速さの倍率。-EvsReview のときだけ 4 倍（確認の場所へ早く着くため。ふつうは 1 倍）。
	float MoveSpeedScale();

	// 確認の一覧（手での確認の「未」の項目。順番は文書どおり）。
	const TArray<FEvsReviewItem>& Items();

	// 保存用の言葉（ok / ng / unsure）。None は空文字。
	FString AnswerWord(EEvsReviewAnswer Answer);

	// 答えを JSON で書く（項目 ID → 言葉）。空の答えは書かない。書けたら true。
	bool SaveAnswers(const FString& Path, const TMap<FString, EEvsReviewAnswer>& Answers);

	// 読む。ファイルが無いか壊れていれば false（答えは空のまま）。
	bool LoadAnswers(const FString& Path, TMap<FString, EEvsReviewAnswer>& OutAnswers);

	// 答えを書くファイル（プロジェクトの Work/Review/answers.json）。
	FString DefaultAnswersPath();
}

// 遊びの中の確認画面の状態：開いているか・どの項目を見ているか・答え。
struct FEvsReviewState
{
	bool bOpen = false;
	int32 Index = 0;
	TMap<FString, EEvsReviewAnswer> Answers;

	void Toggle();
	void Move(int32 Delta);
	void SetAnswer(EEvsReviewAnswer Answer);
	const FEvsReviewItem& Current() const;
};
