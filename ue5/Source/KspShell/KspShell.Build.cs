using UnrealBuildTool;

// The shell: presents core's state (ue5/DESIGN.md 1.2). It talks to core only through the KspCoreBridge facade and does no ported maths.
public class KspShell : ModuleRules
{
	public KspShell(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		// UBT joins a game module's sources into one file from 32 sources on. Helpers in anonymous namespaces have the same names in several files
		// here (ReadJson, GammaToLinear, SunLux ...), so the files are compiled one by one, as below that number.
		bUseUnity = false;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "Slate", "SlateCore", "KspCoreBridge", "KspUi",
			"KspFxRender" });   // the effects' drawing pass, part of KspEffectsView.h
		// part meshes and textures are built at run time from the game's own files (KspPartAssets)
		PrivateDependencyModuleNames.AddRange(new string[] { "MeshDescription", "StaticMeshDescription", "ImageCore", "ImageWrapper", "RenderCore", "RHI",
			"ProceduralMeshComponent",
			"VorbisAudioDecoder",   // the game's .ogg sounds (KspEffectsAudio)
			"Json" });   // the extraction's descriptions (KspSkyAssets)
		// ProceduralMeshComponent: terrain quads (KspTerrainView)
		// IAudioFormat.h declares FSoundQualityInfo, which FVorbisAudioInfo fills; header only, nothing of the module is linked
		PrivateIncludePathModuleNames.Add("TargetPlatform");
		// headers sit next to their sources and are included by name, also from the KspUe5 tests
		PublicIncludePaths.Add(ModuleDirectory);
	}
}
