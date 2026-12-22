#pragma once

#include "CoreMinimal.h"

class UMaterialParameterCollection;
class UTexture2D;

namespace KspSkyMaterials
{
	/**
	 * Generates the sky's master materials into /Game/Ksp/Materials (WP-UE-12): M_KspScaled, M_KspScaledFade, M_KspSky, M_KspSunSurface,
	 * M_KspCorona, M_KspAtmoRim. Texture and colour parameters carry the names of the game's shader properties, so a material instance
	 * takes the extracted material's values as they are. True when all were saved.
	 */
	bool Create(UMaterialParameterCollection* Collection, UTexture2D* White, UTexture2D* Black, UTexture2D* FlatNormal);
}
