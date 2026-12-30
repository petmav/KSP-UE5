#pragma once

#include "CoreMinimal.h"

class FKspSim;

/**
 * The map view's extras through the facade (WP-UE-71): kspcore_map.h as plain data. Positions are metres relative to the dominant body,
 * as FKspMapData's. Every call is for a running flight; without one it returns false and empty data.
 */

/** KSPCORE_CMD_* of kspcore_map.h. */
namespace KspMapCmd
{
	inline constexpr int32 WarpTo = 460;
	inline constexpr int32 WaypointNavigate = 461;
	inline constexpr int32 WaypointDelete = 462;
	inline constexpr int32 TrackingStation = 463;
	inline constexpr int32 OverlaySelect = 465;
	inline constexpr int32 OverlayStyle = 466;
	inline constexpr int32 OverlayColor = 467;
	inline constexpr int32 OverlayCutoff = 468;
}

/** KSPCORE_MAP_SITE_* and KSPCORE_MAP_MENU_*. */
namespace KspMapSite
{
	inline constexpr int32 Ksc = 0, Launch = 1, Waypoint = 2;
}
namespace KspMapMenu
{
	inline constexpr int32 Patch = 0, Vessel = 1, Body = 2, Node = 3;
}

struct FKspMapSite
{
	int32 Kind = 0;
	/** Core's handle of the node (menus, waypoint commands). */
	int32 Id = 0;
	int32 BodyId = 0;
	FVector Position = FVector::ZeroVector;
	FLinearColor Color = FLinearColor::White;
	FLinearColor TextColor = FLinearColor::White;
	bool bNavigatable = false, bCustom = false, bNavigating = false, bOccluded = false;
	/** "ksc", "launchsite", "runway" or a waypoint's icon id. */
	FString Icon;
	FString Caption;
};

struct FKspContractOrbit
{
	int32 ReferenceBodyId = 0;
	bool bActive = false;
	FLinearColor Color = FLinearColor::White;
	TArray<FVector> Points;
	FVector Ap = FVector::ZeroVector, Pe = FVector::ZeroVector, An = FVector::ZeroVector, Dn = FVector::ZeroVector;
	bool bAnVisible = false;
	FString ApCaption, PeCaption, AnCaption, DnCaption;
};

struct FKspMapExtrasData
{
	TArray<FKspMapSite> Sites;
	TArray<FKspContractOrbit> Orbits;
};

struct FKspNavWaypoint
{
	bool bActive = false, bVisible = false;
	/** NavBall units, as the navball's markers. */
	FVector3f Position = FVector3f::ZeroVector;
	float Opacity = 0.0f;
	FLinearColor Color = FLinearColor::White;
	FString Icon;
	FString Name;
	double Distance = 0.0;
};

struct FKspMapAction
{
	FString Label;
	int32 Command = 0;
	int32 I0 = 0;
	double D0 = 0.0;
	bool bEnabled = true;
};

struct FKspMapActions
{
	FString Header;
	TArray<FKspMapAction> Entries;
};

struct FKspMapOverlay
{
	bool bActive = false;
	int32 BodyId = 0;
	bool bScanned = false;
	FString Resource;
	int32 Style = 0, ColorMode = 0, Cutoff = 0;
	int32 Width = 0, Height = 0;
	/** RGBA8, the first row Unity's bottom row (the order of the scaled bodies' own textures). */
	TArray<uint8> Pixels;
	uint32 Revision = 0;
};

struct KSPCOREBRIDGE_API FKspMapExtras
{
	static bool View(const FKspSim& Sim, FKspMapExtrasData& Out);
	static bool Nav(const FKspSim& Sim, FKspNavWaypoint& Out);
	static bool Menu(const FKspSim& Sim, int32 Kind, int32 Id, double Ut, FKspMapActions& Out);
	/** A command with a text (the overlay's resource). */
	static void Submit(FKspSim& Sim, int32 Kind, int32 I0, const FString& Text);
	/** Pixels are copied only when the revision differs from Out's. */
	static bool Overlay(const FKspSim& Sim, FKspMapOverlay& Out);
};
