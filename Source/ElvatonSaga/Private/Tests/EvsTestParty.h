#pragma once

#include "Engine/World.h"
#include "EvsGameFramework.h"

// 始めの名簿は主人公 1 人（DEC-355(1)・489）。仲間がいる前提の試験は、ゲームの始まりのあとに、ここで物語の仲間を加えてから確かめる。
namespace EvsTestParty
{
	inline bool Join(UWorld* World, const TArray<int32>& PersonIds)
	{
		if (AEvsGameMode* GameMode = World ? World->GetAuthGameMode<AEvsGameMode>() : nullptr)
		{
			GameMode->AddPeopleToRoster(PersonIds);	// もういる人はそのまま
		}
		return true;	// 式の中で続けて書けるように
	}

	// 章の外で加わる 2 人（ルーナとゼナ）。
	inline bool JoinPair(UWorld* World) { return Join(World, { 10, 11 }); }

	// 試験の世界でゲームを始め、ルーナとゼナを加える。
	template <typename WrapperType>
	bool BeginPlayWithPair(WrapperType& Wrapper)
	{
		return Wrapper.BeginPlayInTestWorld() && JoinPair(Wrapper.GetTestWorld());
	}

	// 試験の世界でゲームを始め、物語の仲間を全員（10 人）加える。
	template <typename WrapperType>
	bool BeginPlayWithEveryone(WrapperType& Wrapper)
	{
		return Wrapper.BeginPlayInTestWorld() && Join(Wrapper.GetTestWorld(), { 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 });
	}
}
