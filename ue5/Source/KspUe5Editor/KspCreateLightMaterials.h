#pragma once

class UMaterialParameterCollection;

/** The scene's light (WP-UE-11e), written into /Game/Ksp/Materials. True when the material was saved. */
namespace KspLightMaterials
{
	/** M_KspGammaLight: the post-process material that lights surfaces in gamma space as the game does. */
	bool Create(UMaterialParameterCollection* Collection);
}
