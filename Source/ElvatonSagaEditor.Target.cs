using UnrealBuildTool;
using System.Collections.Generic;

public class ElvatonSagaEditorTarget : TargetRules
{
	public ElvatonSagaEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.AddRange(new string[] { "ElvatonSaga", "EvsWorldCore", "EvsWorldRuntime", "EvsMass", "EvsWorldEditor" });
	}
}
