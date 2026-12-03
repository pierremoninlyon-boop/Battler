using UnrealBuildTool;

public class AutoBattlerEditorTarget : TargetRules
{
	public AutoBattlerEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("AutoBattler");
	}
}
