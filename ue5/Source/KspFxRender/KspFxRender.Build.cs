using UnrealBuildTool;

// The effects' own drawing pass (WP-UE-16e). A module of its own because its shaders have to be registered before the engine compiles the
// global ones (LoadingPhase PostConfigInit in KspUe5.uproject), long before KspShell may load.
public class KspFxRender : ModuleRules
{
	public KspFxRender(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "RHI", "RenderCore" });
		PrivateDependencyModuleNames.AddRange(new string[] { "Renderer" });
		PublicIncludePaths.Add(ModuleDirectory);
	}
}
