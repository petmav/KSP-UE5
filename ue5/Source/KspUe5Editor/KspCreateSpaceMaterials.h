#pragma once

class UMaterialParameterCollection;
class UTexture2D;

/** The body of an asteroid or a comet (WP-UE-61), written into /Game/Ksp/Materials. True when the material was saved. */
namespace KspSpaceMaterials
{
	/** M_KspSpaceObject: what the game's "Comet" and "Asteroid Emissive" materials are drawn with. */
	bool Create(UMaterialParameterCollection* Collection, UTexture2D* White, UTexture2D* FlatNormal);
}
