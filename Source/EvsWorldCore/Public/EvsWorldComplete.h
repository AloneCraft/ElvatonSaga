#pragma once

#include "CoreMinimal.h"
#include "EvsWorldDoc.h"
#include "EvsWorldGen.h"

// 補完（仕様書 M1-03「補完と生成」、M1-02「街路と区画の安定性」。DEC-128）。
// 文書へ足りないものを決めて書き足す：接続ごとの門、町の街路、自動の建物（足りない分と、成り立たなくなって置き直す分）、橋の ID。
// ID の発番と、門・街路・自動の建物の位置の決定は、ここだけで行う。計画の生成（EvsWorldGen::BuildPlan）は、補完した文書の写しから作る。
// 何度かけても同じ結果になる：Complete(Complete(d)) = Complete(d)。
namespace EvsWorldComplete
{
	// 文書を補完する。文書を変えたら true。
	EVSWORLDCORE_API bool Complete(FEvsWorldDoc& Doc);

	// 文書を補完し、補完した文書の計画も返す（計画を 2 度作らないため）。文書を変えたら true。
	EVSWORLDCORE_API bool CompleteAndPlan(FEvsWorldDoc& Doc, FEvsGenPlan& OutPlan);
}
