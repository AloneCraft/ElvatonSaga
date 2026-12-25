#pragma once

#include "Engine/World.h"
#include "EvsGameFramework.h"

// 物語の仲間は、章の途中で 1 人ずつ加わる（DEC-461）。始めは主人公 1 人。
// 仲間がいる前提の試験は、ゲームの始まりのあとに、ここで全員（10 人）を加えてから確かめる。
namespace EvsTestParty
{
	// 物語の仲間を全員加える（もういる人はそのまま）。式の中で続けて書けるように、いつも true を返す。
	inline bool JoinEveryone(UWorld* World)
	{
		if (AEvsGameMode* GameMode = World ? World->GetAuthGameMode<AEvsGameMode>() : nullptr)
		{
			GameMode->AddEveryoneForCheck();
		}
		return true;
	}

	// 試験の世界でゲームを始め、物語の仲間を全員加える。
	template <typename WrapperType>
	bool BeginPlayWithEveryone(WrapperType& Wrapper)
	{
		return Wrapper.BeginPlayInTestWorld() && JoinEveryone(Wrapper.GetTestWorld());
	}
}
