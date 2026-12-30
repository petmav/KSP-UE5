#pragma once

#include "CoreMinimal.h"

class UKspSkyAssets;
class UMaterialInstanceDynamic;
class UStaticMesh;
struct FKspScatterKind;

/**
 * The surface materials of a body's planet spheres with the game's own values and textures (WP-UE-11c), found through the material roles
 * of GameAssets/pqs/<Body>.json. Null when the body's were not extracted or its shader has no master here.
 */
namespace KspSurface
{
	/** Water: "surfaceMaterial" of <Body>Ocean. One warning when there is none; the ocean is then not drawn. */
	KSPSHELL_API UMaterialInstanceDynamic* CreateOcean(UObject* Outer, UKspSkyAssets* Assets, const FString& AssetRoot, const FString& BodyName);
	/**
	 * Ground: "highQualitySurfaceMaterial" of the body (PQS.cs:672, terrain quality 2): M_KspGround for Kerbin, M_KspGroundZoom for the others
	 * (WP-UE-64). Without it the vertex colours are drawn alone.
	 */
	KSPSHELL_API UMaterialInstanceDynamic* CreateGround(UObject* Outer, UKspSkyAssets* Assets, const FString& AssetRoot, const FString& BodyName);

	/** How a kind of scatter looks; null what was not extracted. The mesh is in metres (UE axes). */
	struct FScatterLook
	{
		UStaticMesh* Mesh = nullptr;
		UMaterialInstanceDynamic* Material = nullptr;
	};
	/** The looks of a body's kinds of trees, grass and rocks (GameAssets/pqs/scatter.json), with the haze of the body's ground (WP-UE-11d). */
	TArray<FScatterLook> CreateScatter(UObject* Outer, UKspSkyAssets* Assets, const FString& AssetRoot, const FString& BodyName, TConstArrayView<FKspScatterKind> Kinds);
}
