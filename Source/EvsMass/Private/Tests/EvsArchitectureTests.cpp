// 人物の実体（仕様書 19.02.01）の不変条件：人物の部品（Fragment）を書き換える処理（Processor）が複数あるときは、
// その処理どうしの前後が、処理の順番の宣言（ExecuteAfter・ExecuteBefore）で必ず決まっている（同じコマで書く順が揺れない）。
// 書く処理の表は、各処理の ConfigureQueries の ReadWrite の宣言から写したもの（実装仕様の 19.02 の表と同じ）。
// 処理を足したり、書く部品を変えたりしたら、この表と実装仕様の表を直す。
#include "Misc/AutomationTest.h"
#include "EvsUnitProcessors.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsArchitectureTest
{
	const EAutomationTestFlags ArchFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	// 人物の処理（自動で毎コマ動くもの）。名前は処理の順番の宣言で使う名前（クラス名から U を除いたもの）。
	const UMassProcessor* ArchProcessor(const FName Name)
	{
		static const TMap<FName, const UMassProcessor*> Defaults = {
			{ TEXT("EvsActorSyncProcessor"), GetDefault<UEvsActorSyncProcessor>() },
			{ TEXT("EvsSpatialHashProcessor"), GetDefault<UEvsSpatialHashProcessor>() },
			{ TEXT("EvsTargetingProcessor"), GetDefault<UEvsTargetingProcessor>() },
			{ TEXT("EvsBehaviorProcessor"), GetDefault<UEvsBehaviorProcessor>() },
			{ TEXT("EvsStatusProcessor"), GetDefault<UEvsStatusProcessor>() },
			{ TEXT("EvsSteeringProcessor"), GetDefault<UEvsSteeringProcessor>() },
			{ TEXT("EvsAttackProcessor"), GetDefault<UEvsAttackProcessor>() },
			{ TEXT("EvsDamageProcessor"), GetDefault<UEvsDamageProcessor>() },
			{ TEXT("EvsVisualSyncProcessor"), GetDefault<UEvsVisualSyncProcessor>() },
		};
		const UMassProcessor* const* Found = Defaults.Find(Name);
		return Found ? *Found : nullptr;
	}

	// 「A は B より前に動く」が、宣言（A の ExecuteBefore に B、または B の ExecuteAfter に A）をたどって言えるか。
	bool ArchRunsBefore(const FName A, const FName B, const TArray<FName>& All)
	{
		TSet<FName> Seen;
		TArray<FName> Open = { A };
		while (Open.Num() > 0)
		{
			const FName Now = Open.Pop();
			if (Seen.Contains(Now))
			{
				continue;
			}
			Seen.Add(Now);
			TArray<FName> Next;
			if (const UMassProcessor* P = ArchProcessor(Now))
			{
				Next.Append(P->GetExecutionOrder().ExecuteBefore);
			}
			for (const FName Other : All)
			{
				const UMassProcessor* P = ArchProcessor(Other);
				if (P && P->GetExecutionOrder().ExecuteAfter.Contains(Now))
				{
					Next.Add(Other);
				}
			}
			for (const FName N : Next)
			{
				if (N == B)
				{
					return true;
				}
				Open.Add(N);
			}
		}
		return false;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMassArchitectureWriteOrderTest, "Evs.Mass.Architecture.WriteOrder", EvsArchitectureTest::ArchFlags)
bool FEvsMassArchitectureWriteOrderTest::RunTest(const FString& Parameters)
{
	using namespace EvsArchitectureTest;
	const TArray<FName> All = { TEXT("EvsActorSyncProcessor"), TEXT("EvsSpatialHashProcessor"), TEXT("EvsTargetingProcessor"), TEXT("EvsBehaviorProcessor"),
		TEXT("EvsStatusProcessor"), TEXT("EvsSteeringProcessor"), TEXT("EvsAttackProcessor"), TEXT("EvsDamageProcessor"), TEXT("EvsVisualSyncProcessor") };
	for (const FName Name : All)
	{
		const UMassProcessor* P = ArchProcessor(Name);
		if (TestNotNull(*FString::Printf(TEXT("処理 %s がある"), *Name.ToString()), P))
		{
			// 順番の宣言で使う名前が、実際の処理の名前と同じ（名前を間違えると、宣言が黙って効かない）。
			TestEqual(*FString::Printf(TEXT("%s の名前"), *Name.ToString()), P->GetClass()->GetName(), Name.ToString());
		}
	}
	// 書く処理が複数ある部品と、その処理（ReadWrite の宣言から写した）。
	const TMap<FString, TArray<FName>> Writers = {
		{ TEXT("位置（FTransformFragment）"), { TEXT("EvsActorSyncProcessor"), TEXT("EvsSteeringProcessor") } },
		{ TEXT("性質（FEvsTraitFragment）"), { TEXT("EvsSpatialHashProcessor"), TEXT("EvsTargetingProcessor") } },
		{ TEXT("魔法（FEvsSpellFragment）"), { TEXT("EvsBehaviorProcessor"), TEXT("EvsAttackProcessor") } },
		{ TEXT("状態（FEvsStatusFragment）"), { TEXT("EvsStatusProcessor"), TEXT("EvsDamageProcessor") } },
	};
	for (const TPair<FString, TArray<FName>>& Pair : Writers)
	{
		for (int32 I = 0; I < Pair.Value.Num(); ++I)
		{
			for (int32 J = I + 1; J < Pair.Value.Num(); ++J)
			{
				const FName A = Pair.Value[I];
				const FName B = Pair.Value[J];
				const bool bAB = ArchRunsBefore(A, B, All);
				const bool bBA = ArchRunsBefore(B, A, All);
				TestTrue(*FString::Printf(TEXT("%s を書く %s と %s の前後が宣言で決まっている"), *Pair.Key, *A.ToString(), *B.ToString()), bAB != bBA);
			}
		}
	}
	// 毎コマの流れ：同期 → 場所の索引 → 狙い → 行動 → 状態 → 移動 → 攻撃 → 被害 → 見た目。
	for (int32 I = 0; I + 1 < All.Num(); ++I)
	{
		TestTrue(*FString::Printf(TEXT("%s は %s より前"), *All[I].ToString(), *All[I + 1].ToString()), ArchRunsBefore(All[I], All[I + 1], All));
	}
	return true;
}

#endif
