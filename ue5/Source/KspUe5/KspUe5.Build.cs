using UnrealBuildTool;

public class KspUe5 : ModuleRules
{
	public KspUe5(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		// UBT joins a game module's sources into one file from 32 sources on (generated ones count). The tests have helpers and constants of the same
		// names in their anonymous namespaces (Radius, Distance ...), so the files are compiled one by one, as below that number.
		bUseUnity = false;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore" });
		PrivateDependencyModuleNames.AddRange(new string[] { "ProceduralMeshComponent", "RenderCore", "RHI", "KspCoreBridge", "KspFxRender", "KspUi", "KspShell", "Slate", "SlateCore", "Json", "UMG", "ImageCore" });

		// Headers are included as "Spike/SpikeMath.h" etc., also from the KspUe5Editor module.
		PublicIncludePaths.Add(ModuleDirectory);
	}
}
