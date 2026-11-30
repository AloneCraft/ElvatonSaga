#pragma once

#include "CoreMinimal.h"
#include "EvsWorldDoc.h"
#include "EvsWorldGen.h"
#include "EvsTownLayout.h"

// 生成コアの中だけで使う関数（公開しない）。
namespace EvsWorldGenInternal
{
	// 補完した文書から計画を作る（DEC-128）。Layouts は町 ID → 補完で作った町の配置（広場・支道・置けなかった数を読む）。
	// 街路と建物の位置は文書の値（mm に丸めたもの）を使う。
	FEvsGenPlan BuildPlanCompleted(const FEvsWorldDoc& Doc, const TMap<FString, FEvsTownLayout>& Layouts);
	// 高さと植生を決める入力を、決まった順の文にする（計画ハッシュに入れる。DEC-151）。
	FString DescribeTerrainInputs(const FEvsWorldDoc& Doc);
}
