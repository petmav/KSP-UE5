#pragma once

#include "CoreMinimal.h"
#include "KspEvaPose.h"
#include "KspModel.h"
#include "UObject/Object.h"

#include "KspEvaAssets.generated.h"

class FKspParticleLibrary;
class UKspPartAssets;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UStaticMesh;
class UTexture2D;
struct FKspParticleDef;

/** The objects of a kerbal that are shown or hidden as a whole: a drawn piece needs all of its bits. The low eight are KspEvaPack's. */
namespace KspEvaShow
{
	inline constexpr uint32 Packs = 0xff;
	inline constexpr uint32 Helmet = 0x100;
	inline constexpr uint32 NeckRing = 0x200;
	inline constexpr uint32 Lamp = 0x400;
	/** The flag's picture is known. */
	inline constexpr uint32 Flag = 0x800;
	/** << number of the parachute. */
	inline constexpr uint32 Canopy = 0x1000;
	/** The head of a kerbal inside (WP-UE-66): not drawn for the one looked through (Kerbal.cs:331 IVAEnable). */
	inline constexpr uint32 Head = 0x40000000;
}

/** A drawn surface: the game's material, and what replaces its textures on one kerbal. */
struct FKspEvaSurface
{
	enum class EKind : uint8 { Plain, Suit, Visor, Flag };
	/** Below the extraction's folder. */
	FString Material;
	/** The shader KSP gives the object at run time; empty: the material's own. */
	FString Shader;
	EKind Kind = EKind::Plain;

	bool operator==(const FKspEvaSurface&) const = default;
};

/** The meshes that hang on one moving object, joined: they never move against each other. */
struct FKspEvaPiece
{
	/** Object of the rig. */
	int32 Node = 0;
	/** KspEvaShow bits. */
	uint32 Needs = 0;
	bool bCastShadows = true;
	UStaticMesh* Mesh = nullptr;
	/** FKspEvaModel::Surfaces, one per section of the mesh. */
	TArray<int32> Surfaces;
};

/** A mesh on several bones: suit, face, neck ring. All vertices are in Unreal's frame, in the mesh's own space. */
struct FKspEvaSkin
{
	int32 Node = 0;
	uint32 Needs = 0;
	bool bCastShadows = true;
	int32 Surface = 0;
	KspEva::FSkin Skin;
	TArray<FVector3f> Positions, Normals, Tangents;
	/** Unity's tangent.w is negative. */
	TBitArray<> TangentFlips;
	TArray<FVector2D> Uv;
	TArray<int32> Indices;
};

/** One of the lamps' glowing planes. */
struct FKspEvaFlare
{
	int32 Node = 0;
	FString Texture, Shader;
	int32 Queue = 3000;
};

struct FKspEvaLamp
{
	/** INDEX_NONE: the model has none. */
	int32 Node = INDEX_NONE;
	FLinearColor Color = FLinearColor::White;
	/** Intensity in Unity's units, range in metres, whole angles in degrees. */
	float Intensity = 0.0f, Range = 0.0f, Angle = 0.0f, InnerAngle = 0.0f;
	bool bShadows = false;
};

struct FKspEvaChuteModel
{
	/** The parachute's own object (its Animation component) and its canopy. */
	int32 Node = 0, Canopy = INDEX_NONE;
	/** The KspEvaShow bit of the pack it belongs to. */
	uint32 Needs = 0;
	KspEva::FState Semi, Full;
	float SemiLength = 0.0f, FullLength = 0.0f;
};

struct FKspEvaNozzle
{
	int32 Node = 0;
	const FKspParticleDef* Def = nullptr;
	/** The groups (FXGroup) that use it. */
	TArray<FString> Groups;
};

/** What a kerbal's part (kerbalEVA, kerbalEVAfemale ...) is drawn with. */
struct FKspEvaModel
{
	FString Part;
	KspEva::FRig Rig;
	/** Clip name -> Rig.States. */
	TMap<FString, int32> StateOfClip;
	TArray<FKspEvaSurface> Surfaces;
	TArray<FKspEvaPiece> Pieces;
	TArray<FKspEvaSkin> Skins;
	TArray<FKspEvaFlare> Flares;
	FKspEvaLamp Lamp;
	TArray<FKspEvaChuteModel> Chutes;
	TArray<FKspEvaNozzle> Nozzles;
	/** KerbalEVA.linFXMinPower ... of the jets' groups that push, and of those that turn. */
	float LinMinPower = 0.0f, LinMaxPower = 1.0f, RotMinPower = 0.0f, RotMaxPower = 1.0f;
	/** kspcore's object names -> objects of the rig (KerbalEVA's fields). */
	TMap<FString, int32> Roles;
	/** Curves of the clips that lead to no object (Unity leaves them out). */
	int32 LostCurves = 0;
	/** Renderers left out because the prefab switches their object off for good. */
	int32 HiddenRenderers = 0;
};

/** What chooses the textures of one kerbal. */
struct FKspEvaDress
{
	/** ProtoCrewMember.ComboId; SuitTexturePath and NormalTexturePath; Part.flagURL. */
	FString Combo, SuitTexture, NormalTexture, FlagUrl;

	bool operator==(const FKspEvaDress&) const = default;
};

/**
 * The kerbals' models, animations, materials and particles as ue5/Tools/extract_eva_models.py took them from the game
 * (ue5/GameAssets/eva, WP-UE-32). Everything is read once and shared by all kerbals. Without the files there is one warning in the log and
 * no model: nothing stands in for a kerbal.
 */
UCLASS()
class KSPSHELL_API UKspEvaAssets : public UObject
{
	GENERATED_BODY()

public:
	UKspEvaAssets();
	virtual ~UKspEvaAssets() override;

	/** The extraction's folder; empty: ue5/GameAssets/eva. Set before the first use. */
	FString Directory;

	/** False (said once) when the extraction is not there. */
	bool IsAvailable();
	/** Null when the extraction has no model of that part. */
	const FKspEvaModel* GetModel(const FString& Part, UKspPartAssets& Assets);
	const KspEva::FClips& GetClips() const { return Clips; }
	/** The parts of the extraction. */
	TArray<FString> PartNames();
	/** The material of a surface on a kerbal dressed like that; null for a flag without a picture (it is not drawn). Shared: see UKspEvaView for the visor. */
	UMaterialInterface* GetMaterial(const FKspEvaSurface& Surface, const FKspEvaDress& Dress, UKspPartAssets& Assets);
	/** What could not be read, each once. */
	const TSet<FString>& GetMissing() const { return Missing; }
	const FString& GetFolder();
	/** For another scene's meshes in the same format (the main menu's terrain): the vertices of a mesh file in Unreal's frame (false, said once,
	 * when it cannot be read), its material file and a texture of it. */
	bool LoadMesh(const FString& File, FKspMeshData& Out);
	const FKspMaterialData* LoadMaterial(const FString& File);
	UTexture2D* LoadTexture(const FString& File, bool bNormalMap);

private:
	bool Load();
	TUniquePtr<FKspEvaModel> LoadModel(const FString& Part, const FString& File, UKspPartAssets& Assets);
	void Miss(const FString& What, const TCHAR* Why);

	struct FCombo
	{
		FString Suit, Normal;
	};

	bool bTried = false, bLoaded = false;
	FString Folder;
	KspEva::FClips Clips;
	TMap<FString, FString> PartFiles;
	TMap<FString, FCombo> Combos;
	TMap<FString, TUniquePtr<FKspEvaModel>> Models;
	TMap<FString, TUniquePtr<FKspMaterialData>> MaterialData;
	/** The particle systems of the jets (particles.json). */
	TUniquePtr<FKspParticleLibrary> Particles;
	TSet<FString> Missing;

	UPROPERTY(Transient)
	TMap<FString, TObjectPtr<UTexture2D>> Textures;

	/** UKspPartAssets keeps the materials and the meshes themselves. */
	UPROPERTY(Transient)
	TMap<FString, TObjectPtr<UMaterialInterface>> Materials;
};
