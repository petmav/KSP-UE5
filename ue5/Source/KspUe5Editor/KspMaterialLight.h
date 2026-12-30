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
 * Unity's Standard lighting (BRDF1, gamma space) of one light, as the game's terrain shader has it compiled in (Tools/print_shader.py):
 * Disney's diffuse term, the square root of the GGX highlight, Schlick's Fresnel on the raw _specularColor. Needs KspN, float3 V (to the
 * eye), F0 (the property) and float Rough (1 - smoothness); leaves KspDiffuse and KspShine for KSP_LIGHT_SUM.
 * Left out: the reflection probe's term of the same shader.
 */
#define KSP_LIGHT_STANDARD \
	"float3 KspH = normalize(Sun.xyz + V);\n" \
	"float KspCosL = saturate(dot(KspN, Sun.xyz)), KspCosV = abs(dot(KspN, V)), KspCosH = saturate(dot(KspN, KspH)), KspLH = saturate(dot(Sun.xyz, KspH));\n" \
	"float KspEdge = 2 * KspLH * KspLH * Rough - 0.5;\n" \
	"float KspDiffuse = KspCosL * (1 + KspEdge * pow(1 - KspCosL, 5)) * (1 + KspEdge * pow(1 - KspCosV, 5));\n" \
	"float KspA = max(Rough * Rough, 0.002), KspA2 = KspA * KspA, KspD = (KspCosH * KspA2 - KspCosH) * KspCosH + 1;\n" \
	"float KspVis = 0.5 / (KspCosL * (KspCosV * (1 - KspA) + KspA) + KspCosV * (KspCosL * (1 - KspA) + KspA) + 1e-5);\n" \
	"float3 KspShine = any(F0) ? sqrt(max(KspVis * KspA2 / (KspD * KspD + 1e-7), 1e-4)) * KspCosL * (F0 + (1 - F0) * pow(1 - KspLH, 5)) : 0;\n"

/**
 * The game's sum for one surface. Before it: float3 C, the albedo as a display value; KspN, the normal (world); float KspDiffuse, what the
 * albedo gets of the sun (N.L in the simplest case); float3 KspShine, the highlight under a light of 1, a display value.
 * Inputs: Sun, AmbG, SunG (MPC_Ksp Sun, AmbientGamma, SunGamma). Output Glow (emissive). Leaves KspBase, the base colour, and KspNormal, the
 * normal for the engine: a surface that takes more of the sun than its N.L allows (a highlight, "Diffuse Wrapped") is turned towards the sun
 * until a base colour of 1 is enough, so that a shadow takes all of it away.
 */
#define KSP_LIGHT_SUM \
	"float3 KspAmbient = C * AmbG.rgb, KspSun = (C * KspDiffuse + KspShine) * SunG.rgb;\n" \
	"float3 KspSpan = " KSP_LIGHT_SPAN ", KspBase = KSP_LIN(saturate(C)), KspNormal = KspN;\n" \
	"Glow = KSP_LIN(min(KspAmbient + KspSun * SunG.w, 1));\n" \
	"float3 KspPart = min(max(KSP_LIN(min(KspAmbient + KspSun, 1)) - Glow, 0) / max(KspSpan, 1e-5), 1);\n" \
	"float KspCos = dot(KspN, Sun.xyz), KspTo = max(saturate(KspCos), max(KspPart.r, max(KspPart.g, KspPart.b)));\n" \
	/* no sun here: other lights (lamps) see the surface's own colour */ \
	"if (KspTo * max(KspSpan.r, max(KspSpan.g, KspSpan.b)) >= 1e-4)\n" \
	"{\n" \
	"	KspBase = min(KspPart / KspTo, 1);\n" \
	"	if (KspTo > KspCos + 1e-4)\n" \
	"	{\n" \
	"		float3 KspSide = KspN - Sun.xyz * KspCos;\n" \
	"		KspSide = dot(KspSide, KspSide) > 1e-8 ? normalize(KspSide) : normalize(cross(Sun.xyz, abs(Sun.x) < 0.9 ? float3(1, 0, 0) : float3(0, 1, 0)));\n" \
	"		KspNormal = Sun.xyz * KspTo + KspSide * sqrt(1 - KspTo * KspTo);\n" \
	"	}\n" \
	"}\n"

/** The end of a custom node of a matt surface: float3 C before it, the input Nrm (the pixel's normal). Returns the base colour. */
#define KSP_LIGHT_SURFACE \
	"float3 KspN = normalize(Nrm), KspShine = 0;\n" \
	"float KspDiffuse = saturate(dot(KspN, Sun.xyz));\n" \
	KSP_LIGHT_SUM \
	"return KspBase;"
