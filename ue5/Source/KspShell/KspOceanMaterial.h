#pragma once

#include "CoreMinimal.h"

class UKspSkyAssets;
class UMaterialInstanceDynamic;

namespace KspOcean
{
	/**
	 * The water material of a body's ocean with the game's own values and textures (WP-UE-11c): the PQS role "surfaceMaterial" of
	 * GameAssets/pqs/<Body>.json's ocean GameObject. Null (one warning) when that was not extracted; the ocean is then not drawn.
	 */
	UMaterialInstanceDynamic* CreateMaterial(UObject* Outer, UKspSkyAssets* Assets, const FString& AssetRoot, const FString& BodyName);
}
