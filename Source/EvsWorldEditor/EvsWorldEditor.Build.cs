using UnrealBuildTool;

// レベルエディター（専用タブ、配置と編集、画面なしの実行入口）。エディター専用。
public class EvsWorldEditor : ModuleRules
{
	public EvsWorldEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] {
			"Core", "CoreUObject", "Engine", "UnrealEd", "EditorSubsystem", "Slate", "SlateCore", "InputCore",
			"WorkspaceMenuStructure", "ToolMenus", "Json", "JsonUtilities", "Landscape", "Foliage", "NavigationSystem", "GeometryFramework", "GeometryCore", "RHI", "RenderCore",
			"ImageWrapper", "AssetRegistry", "DesktopPlatform", "MaterialEditor", "EvsWorldCore", "EvsWorldRuntime", "EvsMass", "ElvatonSaga", "WaveFunctionCollapse", "PCG", "UMG",
			"ClothingSystemRuntimeInterface", "ClothingSystemRuntimeCommon", "ClothingSystemEditorInterface", "SkeletalMeshEditor", "PhysicsCore"
		});
	}
}
