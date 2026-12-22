#pragma once

#include "CoreMinimal.h"

/**
 * Presentation formulas of the sky (WP-UE-12), written from the behaviour of the cited classes of the decompilation. They only decide
 * what is drawn; nothing here feeds core. Angles in degrees, distances in metres unless named otherwise.
 */
namespace KspSky
{
	/** ScaledSpace.scaleFactor (ScaledSpace.cs:16): world metres per scaled unit. */
	inline constexpr double ScaledSpaceFactor = 6000.0;
	/** Bodies farther than this from the camera are drawn on the impostor shell (ue5/DESIGN.md D10). */
	inline constexpr double ShellStartM = 6.0e7;
	/** The farthest point of the shell; it stays inside the sky cube. */
	inline constexpr double ShellEndM = 8.0e7;
	/** Half the side of the sky cube around the camera. */
	inline constexpr double SkyHalfSizeM = 8.2e7;

	/**
	 * The distance a body at true distance D is drawn at. Identity up to ShellStartM, then continuous, strictly increasing and below
	 * ShellEndM, so nearer bodies stay in front. The caller scales the body by (result / D), which keeps its angular size.
	 */
	inline double ImpostorDistance(double D)
	{
		return D <= ShellStartM ? D : ShellStartM + (ShellEndM - ShellStartM) * (1.0 - ShellStartM / D);
	}

	/** Diameter in pixels of a sphere of radius R at distance D from the centre, for a camera with the given vertical field of view. */
	inline double DiscDiameterPx(double R, double D, double VerticalFovDeg, int32 ViewHeightPx)
	{
		// the silhouette of a sphere subtends asin(R / D) either side of its centre
		const double Half = FMath::Tan(FMath::Asin(R / D));
		return Half / FMath::Tan(FMath::DegreesToRadians(VerticalFovDeg) * 0.5) * double(ViewHeightPx);
	}

	/** ScaledSpaceFader.Update (ScaledSpaceFader.cs:47-101): opacity of the scaled planet against the PQS altitude. */
	inline float ScaledFaderOpacity(double Altitude, float FadeStart, float FadeEnd)
	{
		if (Altitude <= double(FadeStart))
		{
			return 0.0f;
		}
		if (Altitude >= double(FadeEnd))
		{
			return 1.0f;
		}
		return float((Altitude - double(FadeStart)) / double(FadeEnd - FadeStart));
	}

	/** GalaxyCubeControl's serialized fields (level9 GalaxyCube, skybox/galaxy_cube.json); the values here are its C# defaults. */
	struct FGalaxyParams
	{
		float AtmosFadeLimit = 0.6f;
		float GlareFadeLimit = 0.6f;
		float DaytimeFadeLimit = 0.9f;
		float AirPressureFade = 1.1f;
		float GlareFadeLerpRate = 0.05f;
		FLinearColor MinColor = FLinearColor(0.0f, 0.0f, 0.0f, 1.0f);
		FLinearColor MaxColor = FLinearColor::White;
	};

	/**
	 * GalaxyCubeControl.Update, the glare term (GalaxyCubeControl.cs:88-106): one frame's step of the eased value. SunCamAngle is the
	 * angle between the view direction and the direction to the sun.
	 */
	inline float GalaxyGlareStep(const FGalaxyParams& P, float Glare, bool bSunVisible, double SunCamAngle, double VerticalFovDeg)
	{
		float Target = 0.0f;
		if (bSunVisible)
		{
			const double HalfFov = VerticalFovDeg * 0.5;
			const float T = SunCamAngle < HalfFov ? 0.0f : FMath::Clamp(float((SunCamAngle + 10.0 - HalfFov) * 0.05), 0.0f, 1.0f);
			Target = FMath::Lerp(P.GlareFadeLimit, 0.0f, T);
		}
		return FMath::Lerp(Glare, Target, FMath::Clamp(P.GlareFadeLerpRate, 0.0f, 1.0f));
	}

	/**
	 * GalaxyCubeControl.Update, the atmosphere and daylight terms (GalaxyCubeControl.cs:108-139). PressureAtm is the static pressure at
	 * the camera in atmospheres; SunUpAngle the angle between the local up and the direction to the sun. 0 outside an atmosphere.
	 */
	inline float GalaxyAirFade(const FGalaxyParams& P, double PressureAtm, double SunUpAngle)
	{
		if (PressureAtm <= 0.0)
		{
			return 0.0f;
		}
		const double Night = FMath::Clamp((SunUpAngle - 75.0) * 0.025, 0.0, 1.0);
		const float Day = float(PressureAtm) * FMath::Lerp(P.DaytimeFadeLimit, 0.0f, float(Night));
		const float Air = FMath::Lerp(0.0f, P.AtmosFadeLimit, FMath::Clamp(float(PressureAtm) * P.AirPressureFade, 0.0f, 1.0f));
		return Air + Day;
	}

	/** The colour the sky cube is multiplied by (GalaxyCubeControl.cs:140-141), a gamma-space value as Unity's Color. */
	inline FLinearColor GalaxyColor(const FGalaxyParams& P, float TotalFade)
	{
		return P.MaxColor + (P.MinColor - P.MaxColor) * FMath::Clamp(TotalFade, 0.0f, 1.0f);
	}

	/**
	 * Sun.LateUpdate with useLocalSpaceSunLight (Sun.cs:161-176): the factor on the local sunlight as the sun goes below the horizon.
	 * UpDotSun is dot(local up, direction to the sun). fadeStart / fadeEnd are the C# defaults (Sun.cs:36-38): the values the Sun's
	 * prefab serialises are not extracted.
	 */
	inline float SunHorizonFactor(double BodyRadius, double Altitude, double UpDotSun, float FadeStart = 0.0f, float FadeEnd = 0.1f)
	{
		const double Horizon = FMath::Acos(BodyRadius / (BodyRadius + FMath::Max(Altitude, 0.0)));
		const float Scalar = -FMath::Sin(float(Horizon));
		const float DayNight = 1.0f - FMath::Abs(Scalar);
		const float Start = Scalar + FadeStart * DayNight;
		const float End = Scalar - FadeEnd * DayNight;
		// Sun.localTime = dot(-up, sun forward); the sun's forward points away from the sun
		return FMath::Clamp((float(UpDotSun) - End) / (Start - End), 0.0f, 1.0f);
	}
}
