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
			"ImageWrapper", "AssetRegistry", "DirectoryWatcher", "DesktopPlatform", "MaterialEditor", "EvsWorldCore", "EvsWorldRuntime", "EvsMass", "ElvatonSaga", "WaveFunctionCollapse", "PCG", "UMG",
			"LevelSequence", "MovieScene",
			"ClothingSystemRuntimeInterface", "ClothingSystemRuntimeCommon", "ClothingSystemEditorInterface", "SkeletalMeshEditor", "PhysicsCore"
		});
		// シーケンサーの今の時間を読む（EvsEventSequencer）。ISequencer.h は SequencerCore と ToolWidgets のヘッダーも読む。
		PrivateDependencyModuleNames.AddRange(new string[] { "Sequencer", "SequencerCore", "ToolWidgets", "TimeManagement" });
		PrivateIncludePathModuleNames.Add("LevelSequenceEditor");	// 使うのは ILevelSequenceEditorToolkit.h だけ
	}
}
