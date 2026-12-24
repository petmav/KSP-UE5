// The insides of the VAB and the SPH (WP-UE-47). What the game does: EditorDriver adds the scenery scene (EditorDriver.cs:96-105),
// whose UpgradeableInteriorScene adds the interior of the building's level (Upgradeables/UpgradeableInteriorScene.cs: the level picks
// the scene), and EditorBounds.CenterSceneryOrigin moves the scenery's root to the interior's scenery centre (EditorBounds.cs:88-102).
// The ambient light and the fog are the ones of the editor scene, which stays the active one.

#include "KspEditorHall.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "KspExtractedMesh.h"
#include "KspSceneryView.h"
#include "KspShell.h"
#include "KspSkyAssets.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialParameterCollection.h"
#include "ProceduralMeshComponent.h"
#include "Misc/Paths.h"

namespace
{
	/** Columns of the light texture of M_KspHall. */
	constexpr int32 MaxLights = 32;

	FString HallRoot(const FString& AssetRoot)
	{
		return FPaths::Combine(AssetRoot, TEXT("editor_halls"));
	}

	const TCHAR* FacilityName(int32 Facility)
	{
		return Facility == 2 ? TEXT("SPH") : TEXT("VAB");
	}

	TArray<double> Numbers(const FJsonObject& Object, const TCHAR* Field)
	{
		TArray<double> Out;
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (Object.TryGetArrayField(Field, Values))
		{
			for (const TSharedPtr<FJsonValue>& Value : *Values)
			{
				Out.Add(Value->AsNumber());
			}
		}
		return Out;
	}

	FLinearColor Colour(const TArray<double>& A, const FLinearColor& Default = FLinearColor::White)
	{
		return A.Num() == 4 ? FLinearColor(float(A[0]), float(A[1]), float(A[2]), float(A[3])) : Default;
	}

	double Field(const FJsonObject& Object, const TCHAR* Name, double Default)
	{
		double Value = Default;
		Object.TryGetNumberField(Name, Value);
		return Value;
	}

	FVector Unity3(const FJsonObject& Object, const TCHAR* Name)
	{
		const TArray<double> A = Numbers(Object, Name);
		return A.Num() == 3 ? FVector(A[0], A[1], A[2]) : FVector::ZeroVector;
	}

	/** Gamma value to linear (the sRGB curve). */
	float Linear(float C)
	{
		return C <= 0.04045f ? C / 12.92f : FMath::Pow((C + 0.055f) / 1.055f, 2.4f);
	}

	/** The object tree of a scene document: Unreal transforms of every object in scene space, RootAt (cm) replacing object 0's place. */
	TArray<FTransform> Transforms(const TArray<TSharedPtr<FJsonValue>>& Objects, const FVector* RootAt)
	{
		TArray<FTransform> Out;
		Out.Reserve(Objects.Num());
		for (int32 I = 0; I < Objects.Num(); ++I)
		{
			const FJsonObject& O = *Objects[I]->AsObject();
			const TArray<double> P = Numbers(O, TEXT("position")), R = Numbers(O, TEXT("rotation")), S = Numbers(O, TEXT("scale"));
			FTransform Local(FKspAxis::RotationToUe(FQuat(R[0], R[1], R[2], R[3])), FKspAxis::PositionToUe(FVector(P[0], P[1], P[2])), FVector(S[2], S[0], S[1]));
			if (I == 0 && RootAt)
			{
				Local.SetLocation(*RootAt);
			}
			const int32 Parent = int32(O.GetNumberField(TEXT("parent")));
			Out.Add(Parent >= 0 && Parent < I ? Local * Out[Parent] : Local);
		}
		return Out;
	}

	struct FDocuments
	{
		TSharedPtr<FJsonObject> Halls, Scenery, Level;
		FString SceneName;
		int32 LevelIndex = 0;
	};

	bool ReadDocuments(const FString& Root, int32 Facility, int32 Level, FDocuments& Out)
	{
		Out.Halls = KspExtracted::ReadJson(FPaths::Combine(Root, TEXT("halls.json")));
		const TSharedPtr<FJsonObject>* Halls = nullptr;
		const TSharedPtr<FJsonObject>* Hall = nullptr;
		if (!Out.Halls || !Out.Halls->TryGetObjectField(TEXT("halls"), Halls) || !(*Halls)->TryGetObjectField(FacilityName(Facility), Hall))
		{
			return false;
		}
		const TArray<TSharedPtr<FJsonValue>>& Levels = (*Hall)->GetArrayField(TEXT("levels"));
		if (Levels.IsEmpty())
		{
			return false;
		}
		// UpgradeableInteriorScene.UpdateLevel: the facility's level indexes the scenes, clamped
		Out.LevelIndex = Level < 0 ? Levels.Num() - 1 : FMath::Clamp(Level, 0, Levels.Num() - 1);
		const FJsonObject& Chosen = *Levels[Out.LevelIndex]->AsObject();
		Out.SceneName = Chosen.GetStringField(TEXT("scene"));
		Out.Level = KspExtracted::ReadJson(FPaths::Combine(Root, Chosen.GetStringField(TEXT("file"))));
		Out.Scenery = KspExtracted::ReadJson(FPaths::Combine(Root, (*Hall)->GetObjectField(TEXT("scenery"))->GetStringField(TEXT("file"))));
		return Out.Level.IsValid() && Out.Scenery.IsValid();
	}
}

FKspEditorHall::FKspEditorHall() = default;

FKspEditorHall::~FKspEditorHall()
{
	Destroy();
}

void FKspEditorHall::AddReferencedObjects(FReferenceCollector& Collector)
{
	Collector.AddReferencedObjects(Meshes);
	Collector.AddReferencedObjects(Instances);
	Collector.AddReferencedObjects(LightTextures);
	Collector.AddReferencedObject(Textures);
	Collector.AddReferencedObjects(Extra);
	Collector.AddReferencedObject(ShadowTexture);
}

bool FKspEditorHall::Available(const FString& AssetRoot)
{
	return FPaths::FileExists(FPaths::Combine(HallRoot(AssetRoot), TEXT("halls.json")));
}

bool FKspEditorHall::ReadLimits(const FString& AssetRoot, int32 Facility, int32 Level, FKspEditorCameraLimits& Out)
{
	FDocuments Docs;
	const TSharedPtr<FJsonObject>* Cameras = nullptr;
	const TSharedPtr<FJsonObject>* Camera = nullptr;
	const TSharedPtr<FJsonObject>* Bounds = nullptr;
	if (!ReadDocuments(HallRoot(AssetRoot), Facility, Level, Docs) || !Docs.Halls->TryGetObjectField(TEXT("cameras"), Cameras)
		|| !(*Cameras)->TryGetObjectField(FacilityName(Facility), Camera) || !Docs.Level->TryGetObjectField(TEXT("editorBounds"), Bounds))
	{
		return false;
	}
	const FJsonObject& C = **Camera;
	Out = FKspEditorCameraLimits();
	Out.MinHeight = Field(C, TEXT("minHeight"), Out.MinHeight);
	Out.MaxHeight = Field(C, TEXT("maxHeight"), Out.MaxHeight);
	Out.MinDistance = Field(C, TEXT("minDistance"), Out.MinDistance);
	Out.MaxDistance = Field(C, TEXT("maxDistance"), Out.MaxDistance);
	Out.StartDistance = Field(C, TEXT("startDistance"), Out.StartDistance);
	Out.MinPitch = Field(C, TEXT("minPitch"), Out.MinPitch);
	Out.MaxPitch = Field(C, TEXT("maxPitch"), Out.MaxPitch);
	Out.Sharpness = Field(C, TEXT("sharpness"), Out.Sharpness);
	Out.InitialHeight = Field(C, TEXT("initialHeight"), Out.InitialHeight);
	Out.InitialPitch = Field(C, TEXT("initialPitch"), Out.InitialPitch);
	Out.InitialHeading = Field(C, TEXT("initialHeading"), Out.InitialHeading);
	Out.OffsetAtMinDistance = Field(C, TEXT("offsetSensitivityAtMinDist"), Out.OffsetAtMinDistance);
	Out.OffsetAtMaxDistance = Field(C, TEXT("offsetSensitivityAtMaxDist"), Out.OffsetAtMaxDistance);
	Out.MaxDisplaceX = Field(C, TEXT("maxDisplaceX"), Out.MaxDisplaceX);
	Out.MaxDisplaceZ = Field(C, TEXT("maxDisplaceZ"), Out.MaxDisplaceZ);
	const FJsonObject& B = **Bounds;
	Out.bBounds = true;
	Out.BoundsMinDistance = Field(B, TEXT("cameraMinDistance"), 0.0);
	Out.BoundsMaxDistance = Field(B, TEXT("cameraMaxDistance"), 1000.0);
	const FJsonObject& Box = *B.GetObjectField(TEXT("cameraOffsetBounds"));
	Out.BoundsCenter = Unity3(Box, TEXT("center"));
	Out.BoundsExtent = Unity3(Box, TEXT("extent"));
	return true;
}

void FKspEditorHall::Collect(const TSharedPtr<FJsonObject>& Scene, const FVector* RootAt, TArray<FPiece>& Pieces)
{
	const TArray<TSharedPtr<FJsonValue>>& Objects = Scene->GetArrayField(TEXT("objects"));
	const TArray<FTransform> World = Transforms(Objects, RootAt);
	TArray<FString> Lightmaps;
	for (const TSharedPtr<FJsonValue>& Value : Scene->GetArrayField(TEXT("lightmaps")))
	{
		FString File;
		Value->TryGetString(File);
		Lightmaps.Add(File);
	}
	// the buildings outside: one object per facility level, the highest one stands (as KspSceneryView draws the space center)
	TMap<FString, int32> Highest;
	for (const TSharedPtr<FJsonValue>& Value : Objects)
	{
		FString Group;
		if (Value->AsObject()->TryGetStringField(TEXT("levelGroup"), Group))
		{
			int32& Level = Highest.FindOrAdd(Group, 0);
			Level = FMath::Max(Level, int32(Value->AsObject()->GetNumberField(TEXT("level"))));
		}
	}
	TArray<bool> Shown;
	for (int32 I = 0; I < Objects.Num(); ++I)
	{
		const FJsonObject& O = *Objects[I]->AsObject();
		const int32 Parent = int32(O.GetNumberField(TEXT("parent")));
		bool bShown = O.GetBoolField(TEXT("active")) && (Parent < 0 || Shown[Parent]);
		FString Group;
		if (O.TryGetStringField(TEXT("levelGroup"), Group))
		{
			bShown &= int32(O.GetNumberField(TEXT("level"))) == Highest[Group];
		}
		Shown.Add(bShown);
		if (!bShown)
		{
			continue;
		}
		++Stats.Objects;
		const int32 Layer = int32(O.GetNumberField(TEXT("layer")));
		for (const TSharedPtr<FJsonValue>& Value : O.GetArrayField(TEXT("renderers")))
		{
			const FJsonObject& R = *Value->AsObject();
			FPiece Piece;
			if (!R.TryGetStringField(TEXT("mesh"), Piece.Mesh))
			{
				++Stats.MissingMeshes;
				continue;
			}
			for (const TSharedPtr<FJsonValue>& M : R.GetArrayField(TEXT("materials")))
			{
				FString File;
				M->TryGetString(File);
				Piece.Materials.Add(File);
			}
			// a static batch's vertices are in the scene's own coordinates
			Piece.World = R.GetBoolField(TEXT("world")) ? FTransform::Identity : World[I];
			Piece.Layer = Layer;
			const int32 Lightmap = int32(R.GetNumberField(TEXT("lightmap")));
			Piece.LightmapSt = Colour(Numbers(R, TEXT("lightmapST")), FLinearColor(1, 1, 0, 0));
			if (Lightmaps.IsValidIndex(Lightmap))
			{
				Piece.LightmapFile = Lightmaps[Lightmap];
			}
			++Stats.Renderers;
			Pieces.Add(MoveTemp(Piece));
		}
		for (const TSharedPtr<FJsonValue>& Value : O.GetArrayField(TEXT("lights")))
		{
			const FJsonObject& L = *Value->AsObject();
			FLight Light;
			Light.Type = int32(L.GetNumberField(TEXT("type")));
			if (Light.Type > 2)
			{
				continue;   // area lights exist only in the bake
			}
			Light.Position = World[I].GetLocation();
			Light.Forward = World[I].GetRotation().GetForwardVector();   // Unity's +z is Unreal's +x
			const FLinearColor C = Colour(Numbers(L, TEXT("color")));
			const float Intensity = float(L.GetNumberField(TEXT("intensity")));
			Light.Value = FLinearColor(C.R * Intensity, C.G * Intensity, C.B * Intensity, 1.0f);
			Light.RangeCm = L.GetNumberField(TEXT("range")) * FKspAxis::CmPerMetre;
			if (Light.Type == 0)
			{
				Light.CosOuter = FMath::Cos(FMath::DegreesToRadians(L.GetNumberField(TEXT("spotAngle")) * 0.5));
				Light.CosInner = FMath::Cos(FMath::DegreesToRadians(L.GetNumberField(TEXT("innerSpotAngle")) * 0.5));
			}
			Light.Mask = uint32(L.GetNumberField(TEXT("cullingMask")));
			Lights.Add(Light);
		}
	}
}

UStaticMesh* FKspEditorHall::Mesh(const FString& Root, const FString& File)
{
	if (const TObjectPtr<UStaticMesh>* Found = Meshes.Find(File))
	{
		return *Found;
	}
	FKspSceneryMesh Copy;
	const TCHAR* Why = nullptr;
	UStaticMesh* Out = KspExtracted::LoadMesh(GetTransientPackage(), FPaths::Combine(Root, File), Copy, Why);
	if (!Out)
	{
		UE_LOG(LogKspShell, Warning, TEXT("editor hall: mesh %s %s"), *File, Why);
		++Stats.MissingMeshes;
	}
	Meshes.Add(File, Out);
	return Out;
}

UTexture2D* FKspEditorHall::LightTexture(const FBox& Bounds, int32 Layer, int32& OutCount)
{
	// the lights whose culling mask has the renderer's layer and that reach it; the suns first, then the strongest at the nearest point
	TArray<TPair<double, int32>> Reaching;
	for (int32 I = 0; I < Lights.Num(); ++I)
	{
		const FLight& L = Lights[I];
		if (!(L.Mask & (1u << (Layer & 31))))
		{
			continue;
		}
		const double Strength = FMath::Max3(L.Value.R, L.Value.G, L.Value.B);
		if (L.Type == 1)
		{
			Reaching.Emplace(1e9 + Strength, I);
			continue;
		}
		const double Q = Bounds.ComputeSquaredDistanceToPoint(L.Position) / FMath::Square(FMath::Max(L.RangeCm, 1.0));
		if (Q < 1.0)
		{
			Reaching.Emplace(Strength / (1.0 + 25.0 * Q), I);
		}
	}
	Reaching.Sort([](const TPair<double, int32>& A, const TPair<double, int32>& B) { return A.Key > B.Key || (A.Key == B.Key && A.Value < B.Value); });
	if (Reaching.Num() > MaxLights)
	{
		Reaching.SetNum(MaxLights);
	}
	OutCount = Reaching.Num();
	if (OutCount == 0)
	{
		return nullptr;
	}
	FString Key;
	for (const TPair<double, int32>& Pair : Reaching)
	{
		Key += FString::Printf(TEXT("%d,"), Pair.Value);
	}
	if (const TObjectPtr<UTexture2D>* Found = LightTextures.Find(Key))
	{
		return *Found;
	}
	UTexture2D* Texture = UTexture2D::CreateTransient(MaxLights, 3, PF_A32B32G32R32F);
	if (!Texture)
	{
		return nullptr;
	}
	Texture->SRGB = false;
	Texture->Filter = TF_Nearest;
	Texture->AddressX = TA_Clamp;
	Texture->AddressY = TA_Clamp;
	Texture->NeverStream = true;
	FTexture2DMipMap& Mip = Texture->GetPlatformData()->Mips[0];
	FLinearColor* Texels = static_cast<FLinearColor*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
	FMemory::Memzero(Texels, MaxLights * 3 * sizeof(FLinearColor));
	for (int32 I = 0; I < OutCount; ++I)
	{
		const FLight& L = Lights[Reaching[I].Value];
		const bool bSun = L.Type == 1;
		const FVector P = bSun ? -L.Forward : L.Position;
		Texels[I] = FLinearColor(float(P.X), float(P.Y), float(P.Z), bSun ? 0.0f : float(L.RangeCm));
		Texels[MaxLights + I] = FLinearColor(L.Value.R, L.Value.G, L.Value.B, float(L.CosOuter));
		Texels[2 * MaxLights + I] = FLinearColor(float(L.Forward.X), float(L.Forward.Y), float(L.Forward.Z), float(L.CosInner));
	}
	Mip.BulkData.Unlock();
	Texture->UpdateResource();
	LightTextures.Add(Key, Texture);
	return Texture;
}

UMaterialInstanceDynamic* FKspEditorHall::Material(const FString& Root, const FString& File, const FPiece& Piece, UTexture2D* LightData, int32 NumLights)
{
	const FString Key = FString::Printf(TEXT("%s|%s|%.6f,%.6f,%.6f,%.6f|%p"), *File, *Piece.LightmapFile, Piece.LightmapSt.R, Piece.LightmapSt.G,
		Piece.LightmapSt.B, Piece.LightmapSt.A, static_cast<const void*>(LightData));
	if (const TObjectPtr<UMaterialInstanceDynamic>* Found = Instances.Find(Key))
	{
		return *Found;
	}
	const TSharedPtr<FJsonObject> Info = File.IsEmpty() ? nullptr : KspExtracted::ReadJson(FPaths::Combine(Root, File));
	if (!Info)
	{
		UE_LOG(LogKspShell, Warning, TEXT("editor hall: material '%s' is missing"), *File);
		++Stats.MissingMaterials;
		return nullptr;
	}
	const FString Shader = Info->GetStringField(TEXT("shader"));
	const TCHAR* Master = TEXT("M_KspHall");
	bool bAdditive = false, bGround = false;
	if (Shader == TEXT("KSP/Scenery/Diffuse Ground KSC"))
	{
		Master = TEXT("M_KspSceneryGround");
		bGround = true;
	}
	else if (Shader == TEXT("Legacy Shaders/Particles/Additive") || Shader == TEXT("KSP/Alpha/Translucent Additive"))
	{
		Master = TEXT("M_KspAdditive");
		bAdditive = true;
	}
	else if (Shader == TEXT("KSP/Scenery/Decal/Multiply"))
	{
		Master = TEXT("M_KspHallMultiply");
	}
	else if (Shader == TEXT("KSP/Scenery/Decal/Blended") || Shader == TEXT("Legacy Shaders/Transparent/Diffuse") || Shader == TEXT("KSP/Alpha/Translucent")
		|| Shader == TEXT("KSP/Scenery/Alpha/Translucent") || Shader == TEXT("KSP/Scenery/Reflective Water"))
	{
		Master = TEXT("M_KspHallTranslucent");
	}
	else if (Shader == TEXT("KSP/Alpha/Cutoff") || Shader == TEXT("KSP/Alpha/Cutoff Bumped") || Shader == TEXT("KSP/Scenery/Alpha/Cutoff")
		|| Shader == TEXT("Legacy Shaders/Transparent/Cutout/Bumped Diffuse"))
	{
		Master = TEXT("M_KspHallMasked");
	}
	else if (!(Shader.StartsWith(TEXT("KSP/Scenery/Diffuse")) || Shader.StartsWith(TEXT("KSP/Scenery/Specular")) || Shader.StartsWith(TEXT("KSP/Scenery/Bumped"))
		|| Shader.StartsWith(TEXT("KSP/Scenery/Emissive")) || Shader == TEXT("KSP/Scenery/Flag") || Shader == TEXT("KSP/Scenery/Invisible Shadow Receiver")
		|| Shader == TEXT("KSP/Specular") || Shader == TEXT("Legacy Shaders/Diffuse") || Shader == TEXT("Legacy Shaders/Bumped Diffuse")
		|| Shader == TEXT("Legacy Shaders/Bumped Specular")))
	{
		UE_LOG(LogKspShell, Warning, TEXT("editor hall: material %s has the unknown shader '%s'"), *File, *Shader);
		++Stats.UnknownShaders.FindOrAdd(Shader);
	}
	UMaterialInterface* Parent = LoadObject<UMaterialInterface>(nullptr, *FString::Printf(TEXT("/Game/Ksp/Materials/%s.%s"), Master, Master));
	if (!Parent)
	{
		UE_LOG(LogKspShell, Error, TEXT("master material %s is missing: run Scripts\\create_materials.ps1"), Master);
		++Stats.MissingMaterials;
		return nullptr;
	}
	UMaterialInstanceDynamic* Out = UMaterialInstanceDynamic::Create(Parent, GetTransientPackage());
	Instances.Add(Key, Out);

	const TSharedPtr<FJsonObject> Floats = Info->GetObjectField(TEXT("floats"));
	const TSharedPtr<FJsonObject> Colors = Info->GetObjectField(TEXT("colors"));
	const TSharedPtr<FJsonObject> Slots = Info->GetObjectField(TEXT("textures"));
	auto Color = [&](const TCHAR* Name, const FLinearColor& Default) { return Colour(Numbers(*Colors, Name), Default); };
	// binds a texture slot of the material to a parameter; returns its scale and offset
	auto Texture = [&](const TCHAR* Property, const TCHAR* Parameter, bool bSrgb) -> FLinearColor
	{
		FLinearColor St(1.0f, 1.0f, 0.0f, 0.0f);
		const TSharedPtr<FJsonObject>* Entry = nullptr;
		if (!Slots->TryGetObjectField(Property, Entry))
		{
			return St;
		}
		const TArray<double> Scale = Numbers(**Entry, TEXT("scale")), Offset = Numbers(**Entry, TEXT("offset"));
		if (Scale.Num() == 2 && Offset.Num() == 2)
		{
			St = FLinearColor(float(Scale[0]), float(Scale[1]), float(Offset[0]), float(Offset[1]));
		}
		FString TextureFile;
		if ((*Entry)->TryGetStringField(TEXT("texture"), TextureFile))   // null: no texture in the game either
		{
			if (UTexture2D* T = Textures->Texture(TextureFile, bSrgb, true))
			{
				Out->SetTextureParameterValue(Parameter, T);
			}
			else
			{
				++Stats.MissingTextures;
			}
		}
		return St;
	};

	if (bGround)
	{
		// the space center's ground (KspSceneryView): lit by the suns below, without the scene's lightmap
		Texture(TEXT("_NearGrassTexture"), TEXT("NearGrass"), true);
		Texture(TEXT("_FarGrassTexture"), TEXT("FarGrass"), true);
		Texture(TEXT("_BlendMaskTexture"), TEXT("BlendMask"), false);
		Out->SetVectorParameterValue(TEXT("TarmacST"), Texture(TEXT("_TarmacTexture"), TEXT("Tarmac"), true));
		const FLinearColor Grass = Color(TEXT("_GrassColor"), FLinearColor::White), Tarmac = Color(TEXT("_TarmacColor"), FLinearColor::White);
		Out->SetVectorParameterValue(TEXT("GrassColor"), FLinearColor(Linear(Grass.R), Linear(Grass.G), Linear(Grass.B), Grass.A));
		Out->SetVectorParameterValue(TEXT("TarmacColor"), FLinearColor(Linear(Tarmac.R), Linear(Tarmac.G), Linear(Tarmac.B), Tarmac.A));
		Out->SetScalarParameterValue(TEXT("NearTiling"), float(Field(*Floats, TEXT("_NearGrassTiling"), 0.3)));
		Out->SetScalarParameterValue(TEXT("FarTiling"), float(Field(*Floats, TEXT("_FarGrassTiling"), 0.01)));
		Out->SetScalarParameterValue(TEXT("FarDistance"), float(Field(*Floats, TEXT("_FarGrassBlendDistance"), 100.0) * FKspAxis::CmPerMetre));
		return Out;
	}

	Out->SetVectorParameterValue(TEXT("MainTexST"), Texture(TEXT("_MainTex"), TEXT("MainTex"), true));
	if (bAdditive)
	{
		// Unity's legacy additive particle shader: 2 x tint x texture (KspSceneryView)
		const FLinearColor T = Color(TEXT("_TintColor"), FLinearColor(0.5f, 0.5f, 0.5f, 0.5f));
		Out->SetVectorParameterValue(TEXT("Color"), FLinearColor(2.0f * T.R, 2.0f * T.G, 2.0f * T.B, 2.0f * T.A));
		return Out;
	}
	Texture(Slots->HasField(TEXT("_Illum")) ? TEXT("_Illum") : TEXT("_Emissive"), TEXT("Emissive"), true);
	Out->SetVectorParameterValue(TEXT("Color"), Color(TEXT("_Color"), FLinearColor::White));
	Out->SetVectorParameterValue(TEXT("EmissiveColor"), Color(TEXT("_EmissiveColor"), FLinearColor(0.0f, 0.0f, 0.0f, 0.0f)));
	Out->SetScalarParameterValue(TEXT("Cutoff"), float(Field(*Floats, TEXT("_Cutoff"), 0.5)));
	Out->SetScalarParameterValue(TEXT("Opacity"), float(Field(*Floats, TEXT("_Opacity"), 1.0)));
	Out->SetVectorParameterValue(TEXT("AmbSky"), Ambient[0]);
	Out->SetVectorParameterValue(TEXT("AmbEquator"), Ambient[1]);
	Out->SetVectorParameterValue(TEXT("AmbGround"), Ambient[2]);
	Out->SetVectorParameterValue(TEXT("Fog"), FLinearColor(float(Fog.X), float(Fog.Y), float(Fog.Z), float(Fog.W)));
	Out->SetVectorParameterValue(TEXT("FogColor"), FogColor);
	Out->SetScalarParameterValue(TEXT("NumLights"), LightData ? float(NumLights) : 0.0f);
	if (LightData)
	{
		Out->SetTextureParameterValue(TEXT("Lights"), LightData);
	}
	if (!Piece.LightmapFile.IsEmpty())
	{
		if (UTexture2D* Map = Textures->Texture(Piece.LightmapFile, false, false))
		{
			Out->SetTextureParameterValue(TEXT("Lightmap"), Map);
			Out->SetVectorParameterValue(TEXT("LightmapST"), Piece.LightmapSt);
			Out->SetScalarParameterValue(TEXT("Lightmapped"), 1.0f);
		}
		else
		{
			++Stats.MissingTextures;
		}
	}
	CameraRelative.Add(Out);
	return Out;
}

bool FKspEditorHall::Build(UWorld* World, const FString& AssetRoot, int32 Facility, int32 Level)
{
	Destroy();
	const FString Root = HallRoot(AssetRoot);
	FDocuments Docs;
	if (!World || !ReadDocuments(Root, Facility, Level, Docs))
	{
		return false;
	}
	// without its master material the hall would be drawn in the engine's checkerboard: the grey hall instead
	if (!LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Ksp/Materials/M_KspHall.M_KspHall")))
	{
		UE_LOG(LogKspShell, Error, TEXT("master material M_KspHall is missing: run Scripts\\create_materials.ps1"));
		return false;
	}
	const double T0 = FPlatformTime::Seconds();
	Stats = FStats();
	Stats.Level = Docs.LevelIndex;
	Stats.Scene = Docs.SceneName;

	Ambient[0] = Ambient[1] = Ambient[2] = FLinearColor(0.5f, 0.5f, 0.5f, 1.0f);
	Fog = FVector4(0, 0, 0, 0);
	const TSharedPtr<FJsonObject>* Settings = nullptr;
	if (Docs.Halls->TryGetObjectField(TEXT("renderSettings"), Settings))
	{
		const FJsonObject& A = *(*Settings)->GetObjectField(TEXT("ambient"));
		const float Scale = float(Field(A, TEXT("intensity"), 1.0));
		const TCHAR* Names[3] = { TEXT("sky"), TEXT("equator"), TEXT("ground") };
		for (int32 I = 0; I < 3; ++I)
		{
			Ambient[I] = Colour(Numbers(A, Names[I]), Ambient[I]) * Scale;
		}
		const FJsonObject& F = *(*Settings)->GetObjectField(TEXT("fog"));
		if (F.GetBoolField(TEXT("on")))
		{
			Fog = FVector4(F.GetNumberField(TEXT("mode")), F.GetNumberField(TEXT("start")), F.GetNumberField(TEXT("end")), F.GetNumberField(TEXT("density")));
			FogColor = Colour(Numbers(F, TEXT("color")));
		}
	}

	// EditorBounds.CenterSceneryOrigin: the scenery's root stands at the interior's scenery centre
	FVector Centre = FVector::ZeroVector, Spawn = FVector(0, 0, 1500);
	bool bCentre = false;
	const TSharedPtr<FJsonObject>* Bounds = nullptr;
	if (Docs.Level->TryGetObjectField(TEXT("editorBounds"), Bounds))
	{
		Spawn = FKspAxis::PositionToUe(Unity3(**Bounds, TEXT("rootPartSpawnPoint")));
		const int32 Index = int32((*Bounds)->GetNumberField(TEXT("sceneryCenter")));
		const TArray<FTransform> Placed = Transforms(Docs.Level->GetArrayField(TEXT("objects")), nullptr);
		if (Placed.IsValidIndex(Index))
		{
			Centre = Placed[Index].GetLocation();
			bCentre = true;
		}
	}

	TArray<FPiece> Pieces;
	Collect(Docs.Level, nullptr, Pieces);
	Collect(Docs.Scenery, bCentre ? &Centre : nullptr, Pieces);
	Stats.SceneLights = Lights.Num();

	Textures = NewObject<UKspSkyAssets>(GetTransientPackage());
	Textures->SetRoot(Root);

	FActorSpawnParameters Params;
	Params.ObjectFlags = RF_Transient;
	AActor* Owner = World->SpawnActor<AActor>(Params);
	USceneComponent* OwnerRoot = NewObject<USceneComponent>(Owner, TEXT("EditorHall"));
	OwnerRoot->SetMobility(EComponentMobility::Movable);
	Owner->SetRootComponent(OwnerRoot);
	OwnerRoot->RegisterComponent();
	Owner->SetActorEnableCollision(false);
	Actor = Owner;

	// renderers without a lightmap that share a mesh and its materials are drawn as instances
	TMap<FString, TArray<int32>> Groups;
	for (int32 I = 0; I < Pieces.Num(); ++I)
	{
		const FPiece& P = Pieces[I];
		FString Key = P.Mesh + TEXT("|") + FString::Join(P.Materials, TEXT(",")) + FString::Printf(TEXT("|%d"), P.Layer);
		if (!P.LightmapFile.IsEmpty())
		{
			Key += FString::Printf(TEXT("|%d"), I);
		}
		Groups.FindOrAdd(Key).Add(I);
	}
	for (const TPair<FString, TArray<int32>>& Group : Groups)
	{
		const FPiece& First = Pieces[Group.Value[0]];
		// the game's invisible shadow receiver shows only the ship's shadow, which these unlit surfaces do not take
		TArray<bool> Invisible;
		for (const FString& File : First.Materials)
		{
			const TSharedPtr<FJsonObject> Info = File.IsEmpty() ? nullptr : KspExtracted::ReadJson(FPaths::Combine(Root, File));
			Invisible.Add(Info && Info->GetStringField(TEXT("shader")) == TEXT("KSP/Scenery/Invisible Shadow Receiver"));
		}
		if (!Invisible.IsEmpty() && !Invisible.Contains(false))
		{
			// where the game draws the ship's shadow ("ShadowPlane", just above the floor)
			Stats.ShadowHeight = First.World.GetLocation().Z;
			continue;
		}
		UStaticMesh* Static = Mesh(Root, First.Mesh);
		if (!Static)
		{
			continue;
		}
		FBox Box(ForceInit);
		for (const int32 I : Group.Value)
		{
			Box += Static->GetBoundingBox().TransformBy(Pieces[I].World);
		}
		UStaticMeshComponent* Component;
		if (Group.Value.Num() > 1)
		{
			Component = NewObject<UInstancedStaticMeshComponent>(Owner);
			++Stats.InstancedComponents;
		}
		else
		{
			Component = NewObject<UStaticMeshComponent>(Owner);
		}
		Component->SetMobility(EComponentMobility::Movable);
		Component->SetStaticMesh(Static);
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Component->SetGenerateOverlapEvents(false);
		Component->SetCastShadow(false);   // the baked light has its own shadows
		Component->SetupAttachment(OwnerRoot);
		int32 NumLights = 0;
		UTexture2D* LightData = LightTexture(Box, First.Layer, NumLights);
		const int32 Sections = Static->GetStaticMaterials().Num();
		for (int32 S = 0; S < Sections; ++S)
		{
			const FString File = First.Materials.IsValidIndex(S) ? First.Materials[S] : (First.Materials.IsEmpty() ? FString() : First.Materials.Last());
			if (UMaterialInterface* Instance = Material(Root, File, First, LightData, NumLights))
			{
				Component->SetMaterial(S, Instance);
				++Stats.Sections;
			}
		}
		if (UInstancedStaticMeshComponent* Many = Cast<UInstancedStaticMeshComponent>(Component))
		{
			Many->RegisterComponent();
			for (const int32 I : Group.Value)
			{
				Many->AddInstance(Pieces[I].World, true);
			}
		}
		else
		{
			Component->SetWorldTransform(First.World);
			Component->RegisterComponent();
		}
		++Stats.Components;
		Stats.LightmappedRenderers += First.LightmapFile.IsEmpty() ? 0 : 1;
	}

	const TSharedPtr<FJsonObject>* SkySettings = nullptr;
	FString SkyFile;
	if (Docs.Halls->TryGetObjectField(TEXT("renderSettings"), SkySettings) && (*SkySettings)->TryGetStringField(TEXT("skybox"), SkyFile))
	{
		BuildSky(Root, SkyFile);
	}
	else
	{
		UE_LOG(LogKspShell, Warning, TEXT("editor hall: no skybox in halls.json: run ue5/Tools/extract_editor_halls.py again"));
	}
	BuildShadow();
	ShipLights(Spawn);
	Screen(World);
	// the ship's part masters: no sun of the flight, the scene's ambient as their own (M_KspOpaque takes it as a linear factor)
	if (UMaterialParameterCollection* Shared = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Ksp/Materials/MPC_Ksp.MPC_Ksp")))
	{
		UKismetMaterialLibrary::SetVectorParameterValue(World, Shared, TEXT("Ambient"),
			FLinearColor(Linear(Ambient[1].R), Linear(Ambient[1].G), Linear(Ambient[1].B), 1.0f));
		UKismetMaterialLibrary::SetVectorParameterValue(World, Shared, TEXT("Sun"), FLinearColor(0.0f, 0.0f, 1.0f, 0.0f));
		UKismetMaterialLibrary::SetVectorParameterValue(World, Shared, TEXT("AmbientGamma"), FLinearColor(0.35f, 0.35f, 0.35f, 0.0f));
	}
	Stats.LoadSeconds = FPlatformTime::Seconds() - T0;
	UE_LOG(LogKspShell, Display, TEXT("editor hall: %s"), *DescribeStats());
	return true;
}

void FKspEditorHall::ShipLights(const FVector& Spawn)
{
	// the ship is lit by Unreal: the two strongest of the scene's lights at the spawn point, each as a sun from that direction
	struct FSun
	{
		double Strength;
		FVector Travel;
		FLinearColor Value;
	};
	TArray<FSun> Suns;
	for (const FLight& L : Lights)
	{
		if (!(L.Mask & 1u))   // parts are on layer 0
		{
			continue;
		}
		FVector Travel = L.Forward;
		double Attenuation = 1.0;
		if (L.Type != 1)
		{
			const FVector To = Spawn - L.Position;
			const double Q = To.SizeSquared() / FMath::Square(FMath::Max(L.RangeCm, 1.0));
			if (Q >= 1.0)
			{
				continue;
			}
			Attenuation = FMath::Clamp((1.0 - Q) * 5.0, 0.0, 1.0) / (1.0 + 25.0 * Q);
			Travel = To.GetSafeNormal();
			if (L.Type == 0)
			{
				Attenuation *= FMath::Clamp((FVector::DotProduct(Travel, L.Forward) - L.CosOuter) / FMath::Max(L.CosInner - L.CosOuter, 1e-4), 0.0, 1.0);
			}
		}
		const FLinearColor Value = L.Value * float(Attenuation);
		const double Strength = FMath::Max3(Value.R, Value.G, Value.B);
		if (Strength > 0.01)
		{
			Suns.Add({ Strength, Travel, Value });
		}
	}
	Suns.Sort([](const FSun& A, const FSun& B) { return A.Strength > B.Strength; });
	AActor* Owner = Actor.Get();
	for (int32 I = 0; I < FMath::Min(2, Suns.Num()); ++I)
	{
		const FSun& Sun = Suns[I];
		UDirectionalLightComponent* Component = NewObject<UDirectionalLightComponent>(Owner);
		Component->SetMobility(EComponentMobility::Movable);
		Component->SetupAttachment(Owner->GetRootComponent());
		// gamma strength g: the screen gets albedo * g ^ 2.2, a sun of pi lux gives albedo
		const float Peak = float(Sun.Strength);
		Component->SetIntensity(float(UE_PI) * Linear(FMath::Min(Peak, 1.0f)) * FMath::Max(Peak, 1.0f));
		Component->SetLightColor(FLinearColor(Linear(Sun.Value.R / Peak), Linear(Sun.Value.G / Peak), Linear(Sun.Value.B / Peak)));
		Component->CastShadows = I == 0;
		Component->RegisterComponent();
		Component->SetWorldRotation(Sun.Travel.Rotation());
		++Stats.ShipLights;
	}
}

void FKspEditorHall::Screen(UWorld* World)
{
	// the game has no tone curve and no exposure: a surface's value is what the screen shows (KspSceneLight does the same)
	FActorSpawnParameters Params;
	Params.ObjectFlags = RF_Transient;
	APostProcessVolume* Post = World->SpawnActor<APostProcessVolume>(Params);
	Post->bUnbound = true;
	FPostProcessSettings& S = Post->Settings;
	S.bOverride_AutoExposureMethod = true;
	S.AutoExposureMethod = AEM_Manual;
	S.bOverride_AutoExposureBias = true;
	S.AutoExposureBias = 0.0f;
	S.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
	S.AutoExposureApplyPhysicalCameraExposure = 0;
	S.bOverride_ToneCurveAmount = true;
	S.ToneCurveAmount = 0.0f;
	S.bOverride_ExpandGamut = true;
	S.ExpandGamut = 0.0f;
	S.bOverride_BlueCorrection = true;
	S.BlueCorrection = 0.0f;
	S.bOverride_VignetteIntensity = true;
	S.VignetteIntensity = 0.0f;
	S.bOverride_AmbientOcclusionIntensity = true;
	S.AmbientOcclusionIntensity = 0.0f;
	Volume = Post;
}

void FKspEditorHall::BuildSky(const FString& Root, const FString& File)
{
	const TSharedPtr<FJsonObject> Info = KspExtracted::ReadJson(FPaths::Combine(Root, File));
	UMaterialInterface* Parent = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Ksp/Materials/M_KspHall.M_KspHall"));
	if (!Info || !Parent)
	{
		++Stats.MissingMaterials;
		return;
	}
	const TSharedPtr<FJsonObject> Slots = Info->GetObjectField(TEXT("textures")), Colors = Info->GetObjectField(TEXT("colors"));
	// Unity's "Skybox/6 Sided": the texture x 2 x _Tint x _Exposure; _Rotation is 0 in the game's material
	const FLinearColor Tint = Colour(Numbers(*Colors, TEXT("_Tint")), FLinearColor(0.5f, 0.5f, 0.5f, 0.5f));
	const float Exposure = float(Field(*Info->GetObjectField(TEXT("floats")), TEXT("_Exposure"), 1.0));
	// per face (Unity axes): the slot, the direction to it, and where its u and v grow as seen from inside
	static const struct
	{
		const TCHAR* Slot;
		FVector Out, Right, Up;
	} Faces[6] = {
		{ TEXT("_FrontTex"), FVector(0, 0, 1), FVector(1, 0, 0), FVector(0, 1, 0) },
		{ TEXT("_BackTex"), FVector(0, 0, -1), FVector(-1, 0, 0), FVector(0, 1, 0) },
		{ TEXT("_LeftTex"), FVector(1, 0, 0), FVector(0, 0, -1), FVector(0, 1, 0) },
		{ TEXT("_RightTex"), FVector(-1, 0, 0), FVector(0, 0, 1), FVector(0, 1, 0) },
		{ TEXT("_UpTex"), FVector(0, 1, 0), FVector(1, 0, 0), FVector(0, 0, -1) },
		{ TEXT("_DownTex"), FVector(0, -1, 0), FVector(1, 0, 0), FVector(0, 0, 1) },
	};
	constexpr double Half = 20000.0;   // metres: behind everything of the scenery
	AActor* Owner = Actor.Get();
	UProceduralMeshComponent* Dome = NewObject<UProceduralMeshComponent>(Owner);
	Dome->SetMobility(EComponentMobility::Movable);
	Dome->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Dome->SetCastShadow(false);
	Dome->SetupAttachment(Owner->GetRootComponent());
	Dome->RegisterComponent();
	Sky = Dome;
	for (int32 F = 0; F < 6; ++F)
	{
		const TSharedPtr<FJsonObject>* Entry = nullptr;
		FString TextureFile;
		UTexture2D* T = nullptr;
		if (Slots->TryGetObjectField(Faces[F].Slot, Entry) && (*Entry)->TryGetStringField(TEXT("texture"), TextureFile))
		{
			T = Textures->Texture(TextureFile, true, false);
		}
		if (!T)
		{
			++Stats.MissingTextures;
			continue;
		}
		// half a texel in from the edges: no line of the other edge where the texture repeats
		const double Inset = 0.5 / FMath::Max(T->GetSizeX(), 1);
		TArray<FVector> Positions;
		TArray<FVector2D> Uvs;
		for (int32 V = 0; V < 4; ++V)
		{
			const double U = V & 1, W = V >> 1;
			Positions.Add(FKspAxis::PositionToUe((Faces[F].Out + Faces[F].Right * (2.0 * U - 1.0) + Faces[F].Up * (2.0 * W - 1.0)) * Half));
			Uvs.Emplace(U > 0.5 ? 1.0 - Inset : Inset, W > 0.5 ? 1.0 - Inset : Inset);
		}
		// both windings: one of them faces the camera
		const TArray<int32> Indices = { 0, 1, 2, 2, 1, 3, 0, 2, 1, 2, 3, 1 };
		Dome->CreateMeshSection(F, Positions, Indices, TArray<FVector>(), Uvs, TArray<FColor>(), TArray<FProcMeshTangent>(), false);
		UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(Parent, GetTransientPackage());
		Extra.Add(M);
		M->SetTextureParameterValue(TEXT("Emissive"), T);
		M->SetVectorParameterValue(TEXT("EmissiveColor"), FLinearColor(2.0f * Tint.R * Exposure, 2.0f * Tint.G * Exposure, 2.0f * Tint.B * Exposure, 1.0f));
		// nothing but the emissive: a black surface, no light, no fog
		M->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.0f, 0.0f, 0.0f, 1.0f));
		Dome->SetMaterial(F, M);
		++Stats.SkyFaces;
	}
}

void FKspEditorHall::BuildShadow()
{
	// The game casts the ship's real shadow on its receiver; the hall's surfaces here are unlit, so a soft dark spot stands in for it
	UMaterialInterface* Parent = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Ksp/Materials/M_KspHallTranslucent.M_KspHallTranslucent"));
	UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
	constexpr int32 Size = 64;
	ShadowTexture = UTexture2D::CreateTransient(Size, Size, PF_B8G8R8A8);
	if (!Parent || !Plane || !ShadowTexture)
	{
		return;
	}
	ShadowTexture->AddressX = TA_Clamp;
	ShadowTexture->AddressY = TA_Clamp;
	FTexture2DMipMap& Mip = ShadowTexture->GetPlatformData()->Mips[0];
	FColor* Texels = static_cast<FColor*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
	for (int32 Y = 0; Y < Size; ++Y)
	{
		for (int32 X = 0; X < Size; ++X)
		{
			const float R = FVector2f((X + 0.5f) / Size * 2.0f - 1.0f, (Y + 0.5f) / Size * 2.0f - 1.0f).Size();
			Texels[Y * Size + X] = FColor(0, 0, 0, uint8(255.0f * FMath::SmoothStep(0.0f, 1.0f, FMath::Clamp((1.0f - R) * 1.6f, 0.0f, 1.0f)) + 0.5f));
		}
	}
	Mip.BulkData.Unlock();
	ShadowTexture->UpdateResource();

	AActor* Owner = Actor.Get();
	UStaticMeshComponent* Component = NewObject<UStaticMeshComponent>(Owner);
	Component->SetMobility(EComponentMobility::Movable);
	Component->SetStaticMesh(Plane);
	Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Component->SetCastShadow(false);
	Component->SetupAttachment(Owner->GetRootComponent());
	Component->RegisterComponent();
	Component->SetVisibility(false);
	UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(Parent, GetTransientPackage());
	Extra.Add(M);
	M->SetTextureParameterValue(TEXT("MainTex"), ShadowTexture);
	M->SetScalarParameterValue(TEXT("Opacity"), 0.45f);
	Component->SetMaterial(0, M);
	Shadow = Component;
}

void FKspEditorHall::SetShadow(const FBox& Ship)
{
	UStaticMeshComponent* Component = Shadow.Get();
	if (!Component)
	{
		return;
	}
	Component->SetVisibility(Ship.IsValid != 0);
	if (!Ship.IsValid)
	{
		return;
	}
	const FVector Centre = Ship.GetCenter(), Extent = Ship.GetExtent();
	Component->SetWorldLocation(FVector(Centre.X, Centre.Y, Stats.ShadowHeight + 1.0));
	// the engine's plane is 100 cm wide; the spot reaches a little beyond the ship
	Component->SetWorldScale3D(FVector(FMath::Max(Extent.X * 2.6, 150.0) / 100.0, FMath::Max(Extent.Y * 2.6, 150.0) / 100.0, 1.0));
}

void FKspEditorHall::Update(const FVector& CameraAt)
{
	if (UProceduralMeshComponent* Dome = Sky.Get())
	{
		Dome->SetWorldLocation(CameraAt);
	}
	const FLinearColor Value(float(CameraAt.X), float(CameraAt.Y), float(CameraAt.Z), 0.0f);
	for (const TWeakObjectPtr<UMaterialInstanceDynamic>& Instance : CameraRelative)
	{
		if (UMaterialInstanceDynamic* M = Instance.Get())
		{
			M->SetVectorParameterValue(TEXT("CameraAt"), Value);
		}
	}
}

void FKspEditorHall::Destroy()
{
	if (AActor* Owner = Actor.Get())
	{
		if (UWorld* World = Owner->GetWorld())
		{
			// the collection's own default again for the scene that follows
			if (UMaterialParameterCollection* Shared = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Ksp/Materials/MPC_Ksp.MPC_Ksp")))
			{
				UKismetMaterialLibrary::SetVectorParameterValue(World, Shared, TEXT("Ambient"), FLinearColor(0.1f, 0.1f, 0.1f, 1.0f));
			}
		}
		Owner->Destroy();
	}
	if (AActor* Post = Volume.Get())
	{
		Post->Destroy();
	}
	Actor.Reset();
	Volume.Reset();
	Lights.Reset();
	CameraRelative.Reset();
	Meshes.Reset();
	Instances.Reset();
	LightTextures.Reset();
	Textures = nullptr;
	Sky.Reset();
	Shadow.Reset();
	Extra.Reset();
	ShadowTexture = nullptr;
}

FString FKspEditorHall::DescribeStats() const
{
	int32 Unknown = 0;
	for (const TPair<FString, int32>& Pair : Stats.UnknownShaders)
	{
		Unknown += Pair.Value;
	}
	return FString::Printf(TEXT("%s (level %d): %d objects shown, %d renderers in %d components (%d instanced, %d lightmapped), %d sections, ")
		TEXT("%d scene lights, %d on the ship, %d missing meshes, %d missing materials, %d missing textures, %d unknown shaders; loaded in %.2f s"),
		*Stats.Scene, Stats.Level, Stats.Objects, Stats.Renderers, Stats.Components, Stats.InstancedComponents, Stats.LightmappedRenderers,
		Stats.Sections, Stats.SceneLights, Stats.ShipLights, Stats.MissingMeshes, Stats.MissingMaterials, Stats.MissingTextures, Unknown,
		Stats.LoadSeconds);
}
