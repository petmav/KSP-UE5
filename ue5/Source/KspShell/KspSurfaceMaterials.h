#pragma once

#include "CoreMinimal.h"

class UKspSkyAssets;
class UMaterialInstanceDynamic;

/**
 * The surface materials of a body's planet spheres with the game's own values and textures (WP-UE-11c), found through the material roles
 * of GameAssets/pqs/<Body>.json. Null when the body's were not extracted or its shader has no master here.
 */
namespace KspSurface
{
	/** Water: "surfaceMaterial" of <Body>Ocean. One warning when there is none; the ocean is then not drawn. */
	UMaterialInstanceDynamic* CreateOcean(UObject* Outer, UKspSkyAssets* Assets, const FString& AssetRoot, const FString& BodyName);
	/** Ground: "highQualitySurfaceMaterial" of the body (PQS.cs:672, terrain quality 2). Without it the vertex colours are drawn alone. */
	UMaterialInstanceDynamic* CreateGround(UObject* Outer, UKspSkyAssets* Assets, const FString& AssetRoot, const FString& BodyName);
}
