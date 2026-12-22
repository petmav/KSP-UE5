using UnrealBuildTool;

// The game UI in Slate (ue5/DESIGN.md 1.2 and 4, decision D11): the flight HUD drawn from core's view-models. No ported maths.
public class KspUi : ModuleRules
{
	public KspUi(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "Slate", "SlateCore", "KspCoreBridge" });
		PrivateDependencyModuleNames.AddRange(new string[] { "Json" });
		PublicIncludePaths.Add(ModuleDirectory);
	}
}
