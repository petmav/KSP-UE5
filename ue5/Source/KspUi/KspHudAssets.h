#pragma once

#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"
#include "Styling/SlateBrush.h"
#include "Styling/SlateStyle.h"
#include "UObject/GCObject.h"

class FJsonObject;
class UTexture2D;

/** The navball sphere of the extraction (meshes/<...>.json + .kmesh), Unity frame. */
struct FKspHudMesh
{
	TArray<FVector3f> Positions;
	TArray<FVector2f> Uv;
	TArray<uint32> Indices;
	const FSlateBrush* Texture = nullptr;
};

/**
 * A region of a texture: a sprite of ui/flight_hud.json or the tile of a material. Uv is in Unity's convention, v = 0 at the bottom,
 * which is also the texture's first row (ue5/Tools/README.md "Conventions").
 */
struct FKspHudSprite
{
	const FSlateBrush* Texture = nullptr;
	FBox2f Uv = FBox2f(FVector2f::ZeroVector, FVector2f::UnitVector);
	/** Sprite pixels: the part of the cell that is not empty (Unity trims the rest). */
	FVector2f Size = FVector2f::ZeroVector;
	/** The whole cell, and where the part above begins in it, from the top left. */
	FVector2f Cell = FVector2f::ZeroVector;
	FVector2f Trim = FVector2f::ZeroVector;
};

/**
 * The HUD's art: KSP's own fonts, sprites and navball, read at run time from the extraction ue5/GameAssets (format: ue5/Tools/README.md)
 * and published in the Slate style set "KspHudStyle". Nothing is substituted: what the extraction lacks is logged once and reported by
 * the null / empty result, and the HUD then shows plain text in the engine's font and untextured shapes.
 */
class KSPUI_API FKspHudAssets : public FGCObject
{
public:
	/** Root = the extraction directory; empty or absent: everything is missing. */
	explicit FKspHudAssets(const FString& Root);
	virtual ~FKspHudAssets() override;

	const FString& GetRoot() const { return Root; }
	/** KSP's font (fonts/ *Calibri*) at the size, the engine's default font when it is missing. */
	FSlateFontInfo Font(float Size, bool bBold = false) const;
	/** The sprite of ui/flight_hud.json with this name (the flight scene's when two share it); null when it cannot be loaded. */
	const FKspHudSprite* Sprite(const FString& Name);
	/** The navball sphere with its texture (mesh Sphere01, material NavBall of the NavBallController), null when missing. */
	const FKspHudMesh* Navball() const { return NavballMesh.Get(); }
	/** The marker tile of KSPCORE_MARKER_* (materials NavBallVector*), null when missing. */
	const FKspHudSprite* Marker(int32 Index) const { return Markers.IsValidIndex(Index) && Markers[Index].Texture ? &Markers[Index] : nullptr; }

	/** The maneuver vector and its off-ball arrow (materials NavBallVectorManeuver, NavBallVectorManeuverArrow), null when missing. */
	const FKspHudSprite* ManeuverMarker() const { return Maneuver.Texture ? &Maneuver : nullptr; }
	const FKspHudSprite* ManeuverArrow() const { return Arrow.Texture ? &Arrow : nullptr; }
	/** The cell of the staging icon atlas StageIconMapDefault for a Part.stagingIcon name (a DefaultIcons name), null when missing. */
	const FKspHudSprite* StageIcon(const FString& Name);

	/** What could not be loaded, one line each. Also logged. */
	const TArray<FString>& Missing() const { return MissingList; }
	bool HasFont() const { return !FontFile.IsEmpty(); }

	virtual void AddReferencedObjects(FReferenceCollector& Collector) override { Collector.AddReferencedObjects(Textures); }
	virtual FString GetReferencerName() const override { return TEXT("FKspHudAssets"); }

private:
	void Miss(const FString& What);
	TSharedPtr<FJsonObject> LoadJson(const FString& Relative) const;
	const FSlateBrush* Texture(const FString& Relative);
	TUniquePtr<FKspHudMesh> LoadMesh(const FString& Relative);
	/** The main texture and tile of a material, by the material's name in ui/flight_hud.json. */
	FKspHudSprite LoadMaterial(const FString& Name);
	void LoadFonts();
	void LoadFlightHud();

	FString Root;
	FString FontFile;
	FString BoldFontFile;
	TSharedRef<FSlateStyleSet> Style;
	TMap<FString, TUniquePtr<FSlateBrush>> Brushes;
	TArray<TObjectPtr<UTexture2D>> Textures;
	TSharedPtr<FJsonObject> Hud;
	TMap<FString, TUniquePtr<FKspHudSprite>> Sprites;
	TUniquePtr<FKspHudMesh> NavballMesh;
	TArray<FKspHudSprite> Markers;
	FKspHudSprite Maneuver, Arrow;
	TMap<FString, TUniquePtr<FKspHudSprite>> StageIcons;
	TArray<FString> MissingList;
};
