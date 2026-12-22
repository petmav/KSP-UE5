#pragma once

class UMaterialParameterCollection;
class UTexture2D;

namespace KspOceanMaterial
{
	/** M_KspOcean (WP-UE-11c) into /Game/Ksp/Materials. True when it was saved. */
	bool Create(UMaterialParameterCollection* Collection, UTexture2D* White, UTexture2D* FlatNormal);
}
