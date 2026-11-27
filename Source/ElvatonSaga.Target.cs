using UnrealBuildTool;
using System.Collections.Generic;

public class ElvatonSagaTarget : TargetRules
{
	public ElvatonSagaTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.AddRange(new string[] { "ElvatonSaga", "EvsWorldCore", "EvsWorldRuntime", "EvsMass" });
	}
}
