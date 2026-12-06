using UnrealBuildTool;
public class RupturePC : ModuleRules {
 public RupturePC(ReadOnlyTargetRules Target):base(Target) {
  PCHUsage=PCHUsageMode.UseExplicitOrSharedPCHs;
  PublicDependencyModuleNames.AddRange(new string[]{"Core","CoreUObject","Engine","InputCore","PhysicsCore","ProceduralMeshComponent","Json","ChaosVehicles","AudioExtensions","AudioMixer","RHI"});
 }
}