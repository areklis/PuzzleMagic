using UnrealBuildTool;
using System.Collections.Generic;

public class WyrdHandsTarget : TargetRules
{
	public WyrdHandsTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("WyrdHands");
	}
}
