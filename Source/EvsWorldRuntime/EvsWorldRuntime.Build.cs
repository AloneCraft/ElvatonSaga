using UnrealBuildTool;

// 世界情報のアクター、生成物のアクター、地面の高さを答えるサブシステム。
public class EvsWorldRuntime : ModuleRules
{
	public EvsWorldRuntime(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "EvsWorldCore", "GeometryCore", "GeometryFramework" });
	}
}
