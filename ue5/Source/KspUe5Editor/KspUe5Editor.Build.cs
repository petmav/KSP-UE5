using UnrealBuildTool;

public class KspUe5Editor : ModuleRules
{
	public KspUe5Editor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		// every file by itself: helpers of two files may share a name, and a build of uncommitted files finds what the build of the commit finds
		bUseUnity = false;
		PrivateDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "UnrealEd", "AssetRegistry", "KspUe5" });
	}
}
