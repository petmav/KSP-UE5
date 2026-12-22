#pragma once

class UMaterialParameterCollection;
class UTexture2D;

/** The surfaces of the planet spheres (WP-UE-11c), written into /Game/Ksp/Materials. True when the material was saved. */
namespace KspSurfaceMaterials
{
	/** M_KspOcean: the game's "Terrain/PQS/Ocean Surface Quad". */
	bool CreateOcean(UMaterialParameterCollection* Collection, UTexture2D* FlatNormal);
	/** M_KspGround: the game's "Terrain/PQS/PQS Main Shader - Triplanar Zoom Rotation". */
	bool CreateGround(UMaterialParameterCollection* Collection, UTexture2D* FlatNormal);
}
