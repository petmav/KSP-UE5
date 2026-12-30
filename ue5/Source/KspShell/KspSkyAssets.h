#pragma once

#include "CoreMinimal.h"
#include "KspSkyMaths.h"
#include "UObject/Object.h"

#include "KspSkyAssets.generated.h"

class UStaticMesh;
class UTexture2D;

/** One node of a body's ScaledVersion tree or of the GalaxyCube, in Unity's local TRS, with the files of its renderer. */
struct FKspSkyNode
{
	FString Name;
	FVector Position = FVector::ZeroVector;
	FQuat Rotation = FQuat::Identity;
	double Scale = 1.0;
	FString Mesh;
	FString Material;
};

/** ue5/GameAssets/scaled_space/<Body>.json. Node 0 is the planet; further nodes are its atmosphere shell or the Sun's coronas. */
struct FKspScaledBodyAsset
{
	FString Name;
	int32 FlightGlobalsIndex = INDEX_NONE;
	/** Metres. */
	double Radius = 0.0;
	TArray<FKspSkyNode> Nodes;
	/** ScaledSpaceFader's fields (metres of altitude). */
	float FadeStart = 0.0f;
	float FadeEnd = 0.0f;
	/** AtmosphereFromGround.waveLength: what the body's air scatters, red, green and blue; Kerbin has the default (AtmosphereFromGround.cs:210). */
	FVector AirWaveLength = FVector(0.65, 0.57, 0.475);
};

/** A material description of the extraction: shader name, floats, colours and texture files. */
struct FKspSkyMaterial
{
	FString Shader;
	TMap<FString, float> Floats;
	TMap<FString, FLinearColor> Colors;
	TMap<FString, FString> Textures;
	/** Tiling (x, y) and offset (z, w) of those textures. */
	TMap<FString, FVector4f> Tilings;
	/** The shader keywords the material sets. */
	TArray<FString> Keywords;
};

/** A key of a Unity AnimationCurve (unweighted). */
struct FKspCurveKey
{
	double Time = 0.0, Value = 0.0, InSlope = 0.0, OutSlope = 0.0;
};

/** What the sky needs of a body beyond the snapshot: harness/golden/serialized/celestial_bodies.serialized.json (prefab values). */
struct KSPSHELL_API FKspBodyAtmosphere
{
	bool bAtmosphere = false;
	/** Metres. */
	double Depth = 0.0;
	/** kPa over metres (CelestialBody.atmospherePressureCurve). */
	TArray<FKspCurveKey> Pressure;

	/** CelestialBody.GetPressureAtm (CelestialBody.cs:387-407) for an unnormalised pressure curve. */
	double PressureAtm(double Altitude) const;
};

/**
 * The sky's share of the game's extracted assets (ue5/GameAssets, WP-UE-06; layout in ue5/Tools/README.md): meshes, textures and
 * material values, loaded at run time and cached. A missing directory or file is one warning and a null result; the scene stays usable.
 */
UCLASS()
class KSPSHELL_API UKspSkyAssets : public UObject
{
	GENERATED_BODY()

public:
	/** Reads the descriptions below AssetRoot and the body data below RepoRoot. False when the extraction is not there. */
	bool Load(const FString& AssetRoot, const FString& RepoRoot);

	const TArray<FKspScaledBodyAsset>& Bodies() const { return ScaledBodies; }
	const TArray<FKspSkyNode>& GalaxyNodes() const { return Galaxy; }
	/** The GalaxyCube object's scale. */
	double GalaxyScale() const { return GalaxyRootScale; }
	const KspSky::FGalaxyParams& GalaxyParams() const { return Params; }
	const FKspBodyAtmosphere* Atmosphere(int32 FlightGlobalsIndex) const { return Atmospheres.Find(FlightGlobalsIndex); }
	const FKspSkyMaterial* Material(const FString& File);

	/** UE axes (Z, X, Y of Unity) in mesh units, winding flipped; texture coordinates stay Unity's. */
	UStaticMesh* Mesh(const FString& File);
	/** The same from arrays in Unity's layout (normals, tangents and texture coordinates may be null). Null when the engine cannot build it. */
	UStaticMesh* BuildMesh(int32 Count, const float* P, const float* N, const float* T, const float* U, const uint32* Indices, int64 IndexCount);
	/** DXT1 / DXT5 / BC7 blocks of an extracted DDS with its mip chain, rows as stored (bottom first). */
	UTexture2D* Texture(const FString& File, bool bSrgb, bool bWrapV = false);
	/** For another user of the DDS loader (the scenery): the asset root, without reading the sky's descriptions. */
	void SetRoot(const FString& AssetRoot) { Root = AssetRoot; }

	int32 NumMeshes() const { return Meshes.Num(); }
	int32 NumTextures() const { return Textures.Num(); }
	/** Files that were asked for and could not be used. */
	int32 NumFailures() const { return Failures; }

private:
	FString Root;
	TArray<FKspScaledBodyAsset> ScaledBodies;
	TArray<FKspSkyNode> Galaxy;
	double GalaxyRootScale = 1.0;
	KspSky::FGalaxyParams Params;
	TMap<int32, FKspBodyAtmosphere> Atmospheres;
	TMap<FString, TUniquePtr<FKspSkyMaterial>> Materials;
	int32 Failures = 0;

	UPROPERTY(Transient)
	TMap<FString, TObjectPtr<UStaticMesh>> Meshes;

	UPROPERTY(Transient)
	TMap<FString, TObjectPtr<UTexture2D>> Textures;
};
