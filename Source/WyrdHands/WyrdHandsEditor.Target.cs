using UnrealBuildTool;
using System.Collections.Generic;

public class WyrdHandsEditorTarget : TargetRules
{
	public WyrdHandsEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("WyrdHands");
	}
}
