using UnrealBuildTool;

// ゲームの決まりごと：主人公・入力・パーティー・成長・持ち物・クエスト・保存・戦闘の進行・画面表示。
public class ElvatonSaga : ModuleRules
{
	public ElvatonSaga(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] {
			"Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput", "Slate", "SlateCore", "ApplicationCore",
			"Json", "JsonUtilities", "MassCore", "MassEntity",
			"EvsWorldCore", "EvsWorldRuntime", "EvsMass", "DeveloperSettings", "RHI", "LevelSequence", "MovieScene"
		});
	}
}
