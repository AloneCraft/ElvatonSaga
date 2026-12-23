using UnrealBuildTool;

// 人物（仲間・敵・主人公）を MassEntity の Entity として持ち、Processor で動かす。
// ゲームの決まりごと（経験値・報酬・クエスト）は知らない。
public class EvsMass : ModuleRules
{
	public EvsMass(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "MassCore", "MassEntity", "NavigationSystem", "EvsWorldCore", "EvsWorldRuntime" });
		PrivateDependencyModuleNames.Add("Niagara");	// 煙でできた敵（イド。DEC-391）
		PrivateDependencyModuleNames.Add("Json");	// 性能の記録（EvsPerfRecord）の JSON
	}
}
