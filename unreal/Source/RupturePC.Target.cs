using UnrealBuildTool;
public class RupturePCTarget : TargetRules {
 public RupturePCTarget(TargetInfo Target):base(Target) {
  Type=TargetType.Game; DefaultBuildSettings=BuildSettingsVersion.Latest; IncludeOrderVersion=EngineIncludeOrderVersion.Latest; ExtraModuleNames.Add("RupturePC");
 }
}