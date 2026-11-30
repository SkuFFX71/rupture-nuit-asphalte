using UnrealBuildTool;
public class RupturePCEditorTarget : TargetRules {
 public RupturePCEditorTarget(TargetInfo Target):base(Target) {
  Type=TargetType.Editor; DefaultBuildSettings=BuildSettingsVersion.Latest; IncludeOrderVersion=EngineIncludeOrderVersion.Latest; ExtraModuleNames.Add("RupturePC");
 }
}