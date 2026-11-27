using UnrealBuildTool;

// マップの意味データと地形の計算。UE のワールド（Engine モジュール）に依存しない。
public class EvsWorldCore : ModuleRules
{
	public EvsWorldCore(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Json", "JsonUtilities" });
	}
}
