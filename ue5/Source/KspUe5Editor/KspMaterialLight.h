#pragma once

#include "CoreMinimal.h"

/**
 * The game's light in the materials (WP-UE-11f). KSP renders in gamma space: a surface shows albedo * (ambient + light * N.L * shadow), all of
 * them numbers on the screen (DynamicAmbientLight.cs, Sun.cs, Unity's built-in Lambert lighting). This engine adds linear light. So a lit
 * material works out both ends itself, what the surface shows in the sun and what it shows where a shadow falls on it (shadowStrength
 * leaves a part of the sun), gives the second off as emissive and hands the engine a base colour that its sun turns into exactly the
 * difference: base = (Lin(lit) - Lin(shadowed)) / (N.L * K). The engine only decides who is in the shadow. Both ends are the game's to
 * the bit depth of the base colour; the soft edge of a shadow mixes them in linear light (approximate).
 * K, what the engine's sun gives a white surface that faces it: UKspSceneLight::SetSun.
 *
 * MPC_Ksp.AmbientGamma.w is the switch: 0 (ksp.Light 0, no extracted light values, or a scene with lights of its own: the editor) keeps
 * the plain linear light: base colour, plus base * Ambient.
 */

/** Display value to linear light and back (sRGB), as the screen does it. */
#define KSP_LIGHT_MACROS \
	"#define KSP_LIN(C) ((C) <= 0.04045 ? (C) / 12.92 : pow(max((C), 1e-7) * (1 / 1.055) + 0.055 / 1.055, 2.4))\n" \
	"#define KSP_GAM(C) ((C) <= 0.0031308 ? (C) * 12.92 : 1.055 * pow(max((C), 1e-7), 1 / 2.4) - 0.055)\n"

/** What the engine's sun gives a white surface facing it: from the sunlight a cast shadow leaves to all of it. Needs AmbG, SunG. */
#define KSP_LIGHT_SPAN "max(KSP_LIN(AmbG.rgb + SunG.rgb) - KSP_LIN(AmbG.rgb + SunG.rgb * SunG.w), 0)"

/**
 * The end of a custom node of a lit surface without highlight or glow of its own. Before it: float3 C, the albedo as a display value.
 * Inputs: Nrm (the pixel's normal, world), Sun, AmbG, SunG (MPC_Ksp Sun, AmbientGamma, SunGamma). Output Glow (emissive); returns the base colour.
 */
#define KSP_LIGHT_SURFACE \
	"float3 KspAmbient = C * AmbG.rgb, KspSun = C * SunG.rgb * saturate(dot(normalize(Nrm), Sun.xyz));\n" \
	"float3 KspDark = KSP_LIN(min(KspAmbient + KspSun * SunG.w, 1)), KspLit = KSP_LIN(min(KspAmbient + KspSun, 1));\n" \
	"float3 KspSpan = saturate(dot(normalize(Nrm), Sun.xyz)) * " KSP_LIGHT_SPAN ";\n" \
	"Glow = KspDark;\n" \
	/* no sun here: other lights (lamps) see the surface's own colour */ \
	"if (max(KspSpan.r, max(KspSpan.g, KspSpan.b)) < 1e-4) return KSP_LIN(saturate(C));\n" \
	"float3 KspBase = max(KspLit - KspDark, 0) / max(KspSpan, 1e-5);\n" \
	"Glow += max(KspBase - 1, 0) * KspSpan;\n" \
	"return min(KspBase, 1);"
