#pragma once

class UTexture2D;

/** The reentry flames and the transonic vapour (WP-UE-65), written into /Game/Ksp/Materials. True when the material was saved. */
namespace KspAirMaterials
{
	/** M_KspReentryFlame: the game's replacement shader "KSP/FX/ReentryFlames" for the stretched copies of the ship. */
	bool Create(UTexture2D* White);
}
