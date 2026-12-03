using UnrealBuildTool;

public class AutoBattlerTarget : TargetRules
{
	public AutoBattlerTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("AutoBattler");
	}
}
