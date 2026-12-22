#pragma once

#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"
#include "Styling/SlateBrush.h"
#include "Styling/SlateStyle.h"
#include "UObject/GCObject.h"

class FJsonObject;
class UTexture2D;

/** A mesh of the extraction (meshes/<...>.json + .kmesh), Unity frame: what the navball and its markers are drawn with. */
struct FKspHudMesh
{
	TArray<FVector3f> Positions;
	TArray<FVector2f> Uv;
	TArray<uint32> Indices;
	/** The node's local scale in the NavBallController prefab. */
	FVector3f Scale = FVector3f::OneVector;
	/** The material's main texture, null when missing. */
	const FSlateBrush* Texture = nullptr;
	/** The material's tiling and offset of that texture. */
	FVector2f UvScale = FVector2f(1.0f, 1.0f);
	FVector2f UvOffset = FVector2f::ZeroVector;
};

/** A sprite of ui/flight_hud.json: a region of an atlas texture, in pixels with Unity's origin (bottom left). */
struct FKspHudSprite
{
	const FSlateBrush* Atlas = nullptr;
	FBox2f Uv = FBox2f(FVector2f::ZeroVector, FVector2f::UnitVector);
	FVector2f Size = FVector2f::ZeroVector;
};

/**
 * The HUD's art: KSP's own fonts, sprites and navball, read at run time from the extraction ue5/GameAssets (format: ue5/Tools/README.md)
 * and published in the Slate style set "KspHudStyle". Nothing is substituted: what the extraction lacks is logged once and reported by
 * the null / empty result, and the HUD then shows plain text in the engine's font and untextured shapes.
 *
 * Which sprite draws which panel is not known without the extraction (it lists sprites by name only), so the roles are configuration:
 * [KspHud.Sprites] <Role>=<sprite name> in Config/DefaultGame.ini. Roles: SpeedPanel, AltimeterPanel, VerticalSpeedPanel, ResourcePanel,
 * StagingPanel, NavballFrame.
 */
class KSPUI_API FKspHudAssets : public FGCObject
{
public:
	/** Root = the extraction directory; empty or absent: everything is missing. */
	explicit FKspHudAssets(const FString& Root);
	virtual ~FKspHudAssets() override;

	/** KSP's font (fonts/ *Calibri*) at the size, the engine's default font when it is missing. */
	FSlateFontInfo Font(float Size, bool bBold = false) const;
	/** The sprite assigned to a role, null when none is assigned or it cannot be loaded. */
	const FKspHudSprite* Sprite(const FString& Role) const;
	/** The navball sphere with its texture, null when the extraction does not provide it. */
	const FKspHudMesh* Navball() const { return NavballMesh.Get(); }
	/** The marker mesh of KSPCORE_MARKER_* (KspMarker), null when missing. */
	const FKspHudMesh* Marker(int32 Index) const { return Markers.IsValidIndex(Index) ? Markers[Index].Get() : nullptr; }

	/** What could not be loaded, one line each. Also logged. */
	const TArray<FString>& Missing() const { return MissingList; }
	bool HasFont() const { return !FontFile.IsEmpty(); }
	int32 SpriteCount() const { return Sprites.Num(); }

	virtual void AddReferencedObjects(FReferenceCollector& Collector) override { Collector.AddReferencedObjects(Textures); }
	virtual FString GetReferencerName() const override { return TEXT("FKspHudAssets"); }

private:
	void Miss(const FString& What);
	TSharedPtr<FJsonObject> LoadJson(const FString& Relative) const;
	const FSlateBrush* Texture(const FString& Relative);
	TUniquePtr<FKspHudMesh> LoadNode(const FJsonObject& Node, const FString& What);
	void LoadFonts();
	void LoadFlightHud();

	FString Root;
	FString FontFile;
	FString BoldFontFile;
	TSharedRef<FSlateStyleSet> Style;
	TMap<FString, TUniquePtr<FSlateBrush>> Brushes;
	TArray<TObjectPtr<UTexture2D>> Textures;
	TMap<FString, FKspHudSprite> Sprites;
	TMap<FString, FKspHudSprite> Roles;
	TUniquePtr<FKspHudMesh> NavballMesh;
	TArray<TUniquePtr<FKspHudMesh>> Markers;
	TArray<FString> MissingList;
};
