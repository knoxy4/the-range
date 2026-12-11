using UnrealBuildTool;
using System.Collections.Generic;

public class TheRangeEditorTarget : TargetRules
{
	public TheRangeEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.V7;
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_8;
		ExtraModuleNames.Add("TheRange");
		ExtraModuleNames.Add("TheRangeEditor");
	}
}
