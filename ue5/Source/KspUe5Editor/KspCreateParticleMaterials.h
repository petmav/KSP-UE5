#pragma once

class UTexture2D;

namespace KspParticleMaterials
{
	/** M_KspParticleAdditive, M_KspParticleAlpha (WP-UE-16b) and M_KspParticleAdditiveSoft (WP-UE-16d) into /Game/Ksp/Materials. True when both were saved. */
	bool Create(UTexture2D* White);
}
