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
	/** M_KspGroundZoom: the game's "Terrain/PQS/PQS Triplanar Zoom Rotation", the ground of every other body (WP-UE-64). White has to be a linear texture. */
	bool CreateGroundZoom(UMaterialParameterCollection* Collection, UTexture2D* White, UTexture2D* FlatNormal);
	/** M_KspScatter / M_KspScatterCutout: trees, grass and rocks (WP-UE-11d). White has to be a linear texture. */
	bool CreateScatter(UMaterialParameterCollection* Collection, UTexture2D* White, UTexture2D* FlatNormal, bool bCutout);
}
