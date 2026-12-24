#include "KspSceneryView.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "KspShell.h"
#include "KspSkyAssets.h"
#include "MaterialDomain.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "MeshDescription.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "StaticMeshAttributes.h"

namespace
{
	TSharedPtr<FJsonObject> ReadJson(const FString& File)
	{
		FString Text;
		TSharedPtr<FJsonObject> Out;
		if (!FFileHelper::LoadFileToString(Text, *File) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Out))
		{
			return nullptr;
		}
		return Out;
	}

	TArray<double> Numbers(const FJsonObject& Object, const TCHAR* Field)
	{
		TArray<double> Out;
		for (const TSharedPtr<FJsonValue>& Value : Object.GetArrayField(Field))
		{
			Out.Add(Value->AsNumber());
		}
		return Out;
	}

	FVector Vector3(const FJsonObject& Object)
	{
		return FVector(Object.GetNumberField(TEXT("x")), Object.GetNumberField(TEXT("y")), Object.GetNumberField(TEXT("z")));
	}

	/** KSP renders in gamma space: a material colour multiplies the stored texture values. */
	FLinearColor GammaToLinear(const FLinearColor& C)
	{
		return FLinearColor(FMath::Pow(FMath::Max(C.R, 0.0f), 2.2f), FMath::Pow(FMath::Max(C.G, 0.0f), 2.2f), FMath::Pow(FMath::Max(C.B, 0.0f), 2.2f), C.A);
	}

	struct FShaderRule
	{
		const TCHAR* Shader;
		const TCHAR* Master;
		bool bSpecular;
	};

	// the shader names of the materials of Kerbin/KSC
	const FShaderRule Rules[] = {
		{ TEXT("KSP/Scenery/Diffuse"), TEXT("M_KspOpaque"), false },
		{ TEXT("KSP/Scenery/Diffuse Detail"), TEXT("M_KspOpaque"), false },
		{ TEXT("KSP/Scenery/Specular"), TEXT("M_KspOpaque"), true },
		{ TEXT("KSP/Scenery/Bumped"), TEXT("M_KspOpaque"), false },
		{ TEXT("KSP/Scenery/Bumped Specular"), TEXT("M_KspOpaque"), true },
		{ TEXT("KSP/Scenery/Emissive/Specular"), TEXT("M_KspOpaque"), true },
		{ TEXT("KSP/Scenery/Emissive/Bumped Specular"), TEXT("M_KspOpaque"), true },
		{ TEXT("KSP/Specular"), TEXT("M_KspOpaque"), true },
		{ TEXT("Legacy Shaders/Diffuse"), TEXT("M_KspOpaque"), false },
		{ TEXT("Legacy Shaders/Bumped Specular"), TEXT("M_KspOpaque"), true },
		{ TEXT("Legacy Shaders/Transparent/Cutout/Bumped Diffuse"), TEXT("M_KspMasked"), false },
		{ TEXT("KSP/Scenery/Decal/Blended"), TEXT("M_KspTranslucent"), false },
		{ TEXT("KSP/Scenery/Reflective Water"), TEXT("M_KspTranslucent"), true },
		{ TEXT("KSP/Alpha/Translucent Additive"), TEXT("M_KspAdditive"), false },
		{ TEXT("Legacy Shaders/Particles/Additive"), TEXT("M_KspAdditive"), false },
		{ TEXT("KSP/Scenery/Diffuse Ground KSC"), TEXT("M_KspSceneryGround"), false },
	};
}

void UKspSceneryView::CityPose(const FVector& RepositionRadial, double InRadiusOffset, double InFinalAngle, const FVector& InInitialUp, double BodyRadius, FVector& OutPosition, FQuat& OutRotation)
{
	// PQSCity.cs:306 (repositionToSphere, reorientToSphere); FromToRotation is the shortest arc, AngleAxis turns about Unity's up
	// repositionRadial is a float vector and is normalised in float (Vector3.normalized) before the double multiply: at the planet's
	// radius that rounding is centimetres. localPosition narrows the product to float again.
	const FVector3f R(RepositionRadial);
	const float Length = float(FMath::Sqrt(double(R.X) * R.X + double(R.Y) * R.Y + double(R.Z) * R.Z));
	const FVector3f N(float(double(R.X) / Length), float(double(R.Y) / Length), float(double(R.Z) / Length));
	OutPosition = FVector(N) * (BodyRadius + InRadiusOffset);
	OutPosition = FVector(float(OutPosition.X), float(OutPosition.Y), float(OutPosition.Z));
	OutRotation = FQuat::FindBetweenNormals(InInitialUp.GetSafeNormal(), OutPosition.GetSafeNormal()) *
		FQuat(FVector(0.0, 1.0, 0.0), FMath::DegreesToRadians(InFinalAngle));
}

bool UKspSceneryView::Init(UWorld* InWorld, const FString& AssetRoot, const FString& RepoRoot)
{
	World = InWorld;
	Root = AssetRoot;
	bReady = false;
	if (AssetRoot.IsEmpty())
	{
		UE_LOG(LogKspShell, Warning, TEXT("scenery: no extracted assets (ue5/GameAssets): the space center is not drawn"));
		return false;
	}
	const TSharedPtr<FJsonObject> Render = ReadJson(FPaths::Combine(AssetRoot, TEXT("ksc"), TEXT("Kerbin_KSC.json")));
	const TSharedPtr<FJsonObject> Colliders = ReadJson(FPaths::Combine(RepoRoot, TEXT("core"), TEXT("data"), TEXT("scenery"), TEXT("scenery_colliders.json")));
	const TSharedPtr<FJsonObject> Prefab = ReadJson(FPaths::Combine(RepoRoot, TEXT("core"), TEXT("data"), TEXT("terrain"), TEXT("pqs_prefab.json")));
	if (!Render || !Colliders || !Prefab)
	{
		UE_LOG(LogKspShell, Warning, TEXT("scenery: %s is missing or unreadable: the space center is not drawn"),
			!Render ? TEXT("ksc/Kerbin_KSC.json") : !Colliders ? TEXT("core/data/scenery/scenery_colliders.json") : TEXT("core/data/terrain/pqs_prefab.json"));
		return false;
	}

	// the PQSCity fields: the first "Kerbin/KSC" modifier of class PQSCity anywhere in the document
	TSharedPtr<FJsonObject> Fields;
	TFunction<void(const TSharedPtr<FJsonValue>&)> Find = [&](const TSharedPtr<FJsonValue>& Value)
	{
		const TSharedPtr<FJsonObject>* Object = nullptr;
		const TArray<TSharedPtr<FJsonValue>>* Array = nullptr;
		if (Fields)
		{
			return;
		}
		if (Value->TryGetObject(Object))
		{
			FString Class, Name;
			if ((*Object)->TryGetStringField(TEXT("class"), Class) && Class == TEXT("PQSCity") && (*Object)->TryGetStringField(TEXT("gameObject"), Name) &&
				Name == TEXT("Kerbin/KSC"))
			{
				Fields = (*Object)->GetObjectField(TEXT("fields"));
				return;
			}
			for (const auto& Pair : (*Object)->Values)
			{
				Find(Pair.Value);
			}
		}
		else if (Value->TryGetArray(Array))
		{
			for (const TSharedPtr<FJsonValue>& Item : *Array)
			{
				Find(Item);
			}
		}
	};
	Find(MakeShared<FJsonValueObject>(Prefab));

	TSharedPtr<FJsonObject> CityDoc;
	for (const TSharedPtr<FJsonValue>& Value : Colliders->GetArrayField(TEXT("cities")))
	{
		if (Value->AsObject()->GetStringField(TEXT("name")) == TEXT("Kerbin/KSC"))
		{
			CityDoc = Value->AsObject();
		}
	}
	// the space center screen has no body in core's snapshot: Kerbin's radius from the same prefab values (WP-UE-46)
	HomeRadius = 0.0;
	for (const TSharedPtr<FJsonValue>& Value : Prefab->GetArrayField(TEXT("bodies")))
	{
		if (Value->AsObject()->GetStringField(TEXT("bodyName")) == TEXT("Kerbin"))
		{
			HomeRadius = Value->AsObject()->GetObjectField(TEXT("celestialBody"))->GetNumberField(TEXT("Radius"));
		}
	}
	const TArray<TSharedPtr<FJsonValue>>& RenderObjects = Render->GetArrayField(TEXT("objects"));
	if (!Fields || !CityDoc || CityDoc->GetArrayField(TEXT("objects")).Num() != RenderObjects.Num())
	{
		UE_LOG(LogKspShell, Warning, TEXT("scenery: the KSC render tree does not match core's data: the space center is not drawn"));
		return false;
	}
	Radial = Vector3(*Fields->GetObjectField(TEXT("repositionRadial")));
	InitialUp = Vector3(*Fields->GetObjectField(TEXT("reorientInitialUp")));
	RadiusOffset = Fields->GetNumberField(TEXT("repositionRadiusOffset"));
	FinalAngle = Fields->GetNumberField(TEXT("reorientFinalAngle"));
	Range = Fields->GetArrayField(TEXT("lod"))[0]->AsObject()->GetNumberField(TEXT("visibleRange"));

	const TArray<TSharedPtr<FJsonValue>>& Tree = CityDoc->GetArrayField(TEXT("objects"));
	TSet<int32> Switched, Replacements;
	for (double Child : Numbers(*CityDoc, TEXT("children")))
	{
		Switched.Add(int32(Child));
	}
	for (const TSharedPtr<FJsonValue>& Destructible : CityDoc->GetArrayField(TEXT("destructibles")))
	{
		for (const TSharedPtr<FJsonValue>& Collapsible : Destructible->AsObject()->GetArrayField(TEXT("collapsibles")))
		{
			Replacements.Add(int32(Collapsible->AsObject()->GetNumberField(TEXT("replacement"))));
		}
	}
	// the facility level core places (game_host.cpp: SceneryLevels fallback -1, the highest of every group: a sandbox game)
	TMap<FString, int32> Highest;
	for (const TSharedPtr<FJsonValue>& Value : Tree)
	{
		FString Group;
		if (Value->AsObject()->TryGetStringField(TEXT("levelGroup"), Group))
		{
			int32& Level = Highest.FindOrAdd(Group);
			Level = FMath::Max(Level, int32(Value->AsObject()->GetNumberField(TEXT("level"))));
		}
	}

	Objects.SetNum(Tree.Num());
	for (int32 I = 0; I < Tree.Num(); ++I)
	{
		const FJsonObject& Source = *Tree[I]->AsObject();
		const FJsonObject& Drawn_ = *RenderObjects[I]->AsObject();
		FObject& Object = Objects[I];
		Object.Parent = int32(Source.GetNumberField(TEXT("parent")));
		bool bActive = I == 0 || Switched.Contains(I) || Source.GetBoolField(TEXT("active"));
		FString Group;
		if (Source.TryGetStringField(TEXT("levelGroup"), Group))
		{
			bActive &= int32(Source.GetNumberField(TEXT("level"))) == Highest[Group];
		}
		// parents precede children
		Object.bActive = bActive && !Replacements.Contains(I) && (Object.Parent < 0 || Objects[Object.Parent].bActive);
		if (I > 0)   // object 0 is the city frame itself
		{
			const TArray<double> P = Numbers(Drawn_, TEXT("position")), R = Numbers(Drawn_, TEXT("rotation")), S = Numbers(Drawn_, TEXT("scale"));
			Object.Local = FTransform(FKspAxis::RotationToUe(FQuat(R[0], R[1], R[2], R[3])), FKspAxis::PositionToUe(FVector(P[0], P[1], P[2])),
				FVector(S[2], S[0], S[1]));
		}
		for (const TSharedPtr<FJsonValue>& Value : Drawn_.GetArrayField(TEXT("renderers")))
		{
			const FJsonObject& R = *Value->AsObject();
			FRenderer Renderer;
			// a null mesh or material is null in the game too
			if (!R.GetBoolField(TEXT("enabled")) || !R.TryGetStringField(TEXT("mesh"), Renderer.Mesh))
			{
				continue;
			}
			for (const TSharedPtr<FJsonValue>& M : R.GetArrayField(TEXT("materials")))
			{
				FString File;
				M->TryGetString(File);
				Renderer.Materials.Add(File);
			}
			Renderer.bCastShadows = R.GetNumberField(TEXT("castShadows")) != 0.0;
			Object.Renderers.Add(MoveTemp(Renderer));
		}
	}
	Stats.Objects = Objects.Num();
	Textures = NewObject<UKspSkyAssets>(this);
	Textures->SetRoot(AssetRoot);
	bReady = true;
	return true;
}

UStaticMesh* UKspSceneryView::Mesh(const FString& File)
{
	if (const TObjectPtr<UStaticMesh>* Found = StaticMeshes.Find(File))
	{
		return *Found;
	}
	TObjectPtr<UStaticMesh>& Slot = StaticMeshes.Add(File, nullptr);
	auto Fail = [&](const TCHAR* Why) -> UStaticMesh*
	{
		UE_LOG(LogKspShell, Warning, TEXT("scenery: mesh %s %s"), *File, Why);
		++Stats.MissingMeshes;
		return nullptr;
	};
	const FString Path = FPaths::Combine(Root, File);
	const TSharedPtr<FJsonObject> Info = ReadJson(Path);
	TArray<uint8> Data;
	if (!Info || !FFileHelper::LoadFileToArray(Data, *FPaths::Combine(FPaths::GetPath(Path), Info->GetStringField(TEXT("binary")))))
	{
		return Fail(TEXT("is missing"));
	}
	const int32 Count = int32(Info->GetNumberField(TEXT("vertexCount")));
	const TSharedPtr<FJsonObject> Arrays = Info->GetObjectField(TEXT("arrays"));
	auto Array = [&](const TCHAR* Name, int32 Components) -> const float*
	{
		const TSharedPtr<FJsonObject>* A = nullptr;
		if (!Arrays->TryGetObjectField(Name, A) || int32((*A)->GetNumberField(TEXT("components"))) != Components)
		{
			return nullptr;
		}
		const int64 Offset = int64((*A)->GetNumberField(TEXT("offset")));
		return Offset + int64(Count) * Components * 4 <= Data.Num() ? reinterpret_cast<const float*>(Data.GetData() + Offset) : nullptr;
	};
	const float *P = Array(TEXT("position"), 3), *N = Array(TEXT("normal"), 3), *T = Array(TEXT("tangent"), 4), *U = Array(TEXT("uv0"), 2), *U1 = Array(TEXT("uv1"), 2);
	const int64 IndexOffset = int64(Info->GetNumberField(TEXT("indexOffset")));
	const int64 IndexCount = int64(Info->GetNumberField(TEXT("indexCount")));
	if (Count <= 0 || !P || IndexCount <= 0 || IndexOffset + IndexCount * 4 > Data.Num())
	{
		return Fail(TEXT("does not match its description"));
	}
	const uint32* Indices = reinterpret_cast<const uint32*>(Data.GetData() + IndexOffset);
	// Unity (x, y, z) -> UE (z, x, y), as FKspAxis::DirectionToUe
	auto Axis = [](const float* V) { return FVector3f(V[2], V[0], V[1]); };

	TUniquePtr<FKspSceneryMesh> Copy = MakeUnique<FKspSceneryMesh>();
	FMeshDescription Description;
	FStaticMeshAttributes Attributes(Description);
	Attributes.Register();
	TVertexAttributesRef<FVector3f> Positions = Attributes.GetVertexPositions();
	TVertexInstanceAttributesRef<FVector3f> Normals = Attributes.GetVertexInstanceNormals();
	TVertexInstanceAttributesRef<FVector3f> Tangents = Attributes.GetVertexInstanceTangents();
	TVertexInstanceAttributesRef<float> Signs = Attributes.GetVertexInstanceBinormalSigns();
	TVertexInstanceAttributesRef<FVector2f> UVs = Attributes.GetVertexInstanceUVs();
	UVs.SetNumChannels(2);
	TArray<FVertexInstanceID> Instances;
	Instances.Reserve(Count);
	Description.ReserveNewVertices(Count);
	Description.ReserveNewVertexInstances(Count);
	for (int32 V = 0; V < Count; ++V)
	{
		const FVertexID Vertex = Description.CreateVertex();
		Positions[Vertex] = Axis(P + 3 * V) * float(FKspAxis::CmPerMetre);
		Copy->Positions.Add(Positions[Vertex]);
		const FVertexInstanceID Instance = Description.CreateVertexInstance(Vertex);
		Instances.Add(Instance);
		const FVector3f Normal = N ? Axis(N + 3 * V).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector) : FVector3f::UpVector;
		FVector3f Tangent, Other;
		if (T)
		{
			Tangent = Axis(T + 4 * V);
		}
		else
		{
			Normal.FindBestAxisVectors(Tangent, Other);
		}
		Normals[Instance] = Normal;
		Tangents[Instance] = Tangent;
		Signs[Instance] = T && T[4 * V + 3] < 0.0f ? -1.0f : 1.0f;
		const FVector2f Uv = U ? FVector2f(U[2 * V], U[2 * V + 1]) : FVector2f::ZeroVector;
		UVs.Set(Instance, 0, Uv);
		UVs.Set(Instance, 1, U1 ? FVector2f(U1[2 * V], U1[2 * V + 1]) : Uv);
		Copy->Uv0.Add(Uv);
		Copy->Uv1.Add(UVs.Get(Instance, 1));
	}

	UStaticMesh* Out = NewObject<UStaticMesh>(this, NAME_None, RF_Transient);
	int32 Section = 0;
	for (const TSharedPtr<FJsonValue>& Value : Info->GetArrayField(TEXT("submeshes")))
	{
		const FJsonObject& Sub = *Value->AsObject();
		const int64 First = int64(Sub.GetNumberField(TEXT("firstIndex")));
		const int64 Num = int64(Sub.GetNumberField(TEXT("indexCount")));
		const uint32 Base = uint32(Sub.GetNumberField(TEXT("baseVertex")));
		const FName Slot_(*FString::Printf(TEXT("Section%d"), Section++));
		const FPolygonGroupID Group = Description.CreatePolygonGroup();
		Attributes.GetPolygonGroupMaterialSlotNames()[Group] = Slot_;
		Out->GetStaticMaterials().Add(FStaticMaterial(UMaterial::GetDefaultMaterial(MD_Surface), Slot_));
		for (int64 I = First; I + 2 < First + Num && I + 2 < IndexCount; I += 3)
		{
			const uint32 A = Indices[I] + Base, B = Indices[I + 1] + Base, C = Indices[I + 2] + Base;
			if (A != B && B != C && A != C && A < uint32(Count) && B < uint32(Count) && C < uint32(Count))
			{
				Description.CreateTriangle(Group, { Instances[A], Instances[C], Instances[B] });   // Unity's front faces are clockwise
				Copy->Indices.Append({ A, C, B });
			}
		}
	}
	UStaticMesh::FBuildMeshDescriptionsParams Params;
	Params.bFastBuild = true;
	Params.bMarkPackageDirty = false;
	Params.bCommitMeshDescription = false;
	if (!Out->BuildFromMeshDescriptions({ &Description }, Params))
	{
		return Fail(TEXT("could not be built"));
	}
	++Stats.MeshesBuilt;
	Meshes.Add(File, MoveTemp(Copy));
	Slot = Out;
	return Out;
}

UMaterialInterface* UKspSceneryView::Material(const FString& File)
{
	if (const TObjectPtr<UMaterialInterface>* Found = Materials.Find(File))
	{
		return *Found;
	}
	TObjectPtr<UMaterialInterface>& Slot = Materials.Add(File, nullptr);
	const TSharedPtr<FJsonObject> Info = File.IsEmpty() ? nullptr : ReadJson(FPaths::Combine(Root, File));
	if (!Info)
	{
		UE_LOG(LogKspShell, Warning, TEXT("scenery: material '%s' is missing"), *File);
		++Stats.MissingMaterials;
		return nullptr;
	}
	const FString Shader = Info->GetStringField(TEXT("shader"));
	const FShaderRule* Rule = nullptr;
	for (const FShaderRule& R : Rules)
	{
		if (Shader == R.Shader)
		{
			Rule = &R;
		}
	}
	if (!Rule)
	{
		UE_LOG(LogKspShell, Warning, TEXT("scenery: material %s has the unknown shader '%s'"), *File, *Shader);
		++Stats.UnknownShaders.FindOrAdd(Shader);
		static const FShaderRule Fallback = { TEXT(""), TEXT("M_KspOpaque"), false };
		Rule = &Fallback;
	}
	// generated by the KspCreateMaterials commandlet (Scripts\create_materials.ps1)
	const FString Path = FString::Printf(TEXT("/Game/Ksp/Materials/%s.%s"), Rule->Master, Rule->Master);
	UMaterialInterface* Master = LoadObject<UMaterialInterface>(nullptr, *Path);
	if (!Master)
	{
		UE_LOG(LogKspShell, Error, TEXT("master material %s is missing: run Scripts\\create_materials.ps1"), *Path);
		return nullptr;
	}
	UMaterialInstanceDynamic* Out = UMaterialInstanceDynamic::Create(Master, this);
	Slot = Out;

	const TSharedPtr<FJsonObject> Floats = Info->GetObjectField(TEXT("floats"));
	const TSharedPtr<FJsonObject> Colors = Info->GetObjectField(TEXT("colors"));
	const TSharedPtr<FJsonObject> Slots = Info->GetObjectField(TEXT("textures"));
	auto Scalar = [&](const TCHAR* Name, double Default)
	{
		double Value = Default;
		Floats->TryGetNumberField(Name, Value);
		return float(Value);
	};
	auto Colour = [&](const TCHAR* Name, const FLinearColor& Default)
	{
		const TArray<TSharedPtr<FJsonValue>>* A = nullptr;
		return Colors->TryGetArrayField(Name, A) && A->Num() == 4
			? FLinearColor(float((*A)[0]->AsNumber()), float((*A)[1]->AsNumber()), float((*A)[2]->AsNumber()), float((*A)[3]->AsNumber()))
			: Default;
	};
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
		St = FLinearColor(float(Scale[0]), float(Scale[1]), float(Offset[0]), float(Offset[1]));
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

	if (FString(Rule->Master) == TEXT("M_KspSceneryGround"))
	{
		Texture(TEXT("_NearGrassTexture"), TEXT("NearGrass"), true);
		Texture(TEXT("_FarGrassTexture"), TEXT("FarGrass"), true);
		Texture(TEXT("_BlendMaskTexture"), TEXT("BlendMask"), false);
		Out->SetVectorParameterValue(TEXT("TarmacST"), Texture(TEXT("_TarmacTexture"), TEXT("Tarmac"), true));
		Out->SetVectorParameterValue(TEXT("GrassColor"), GammaToLinear(Colour(TEXT("_GrassColor"), FLinearColor::White)));
		Out->SetVectorParameterValue(TEXT("TarmacColor"), GammaToLinear(Colour(TEXT("_TarmacColor"), FLinearColor::White)));
		Out->SetScalarParameterValue(TEXT("NearTiling"), Scalar(TEXT("_NearGrassTiling"), 0.3));
		Out->SetScalarParameterValue(TEXT("FarTiling"), Scalar(TEXT("_FarGrassTiling"), 0.01));
		Out->SetScalarParameterValue(TEXT("FarDistance"), Scalar(TEXT("_FarGrassBlendDistance"), 100.0) * float(FKspAxis::CmPerMetre));
		return Out;
	}
	Out->SetVectorParameterValue(TEXT("MainTexST"), Texture(TEXT("_MainTex"), TEXT("MainTex"), true));
	Texture(TEXT("_BumpMap"), TEXT("BumpMap"), false);
	Texture(TEXT("_Emissive"), TEXT("Emissive"), true);
	FLinearColor Color = Colour(TEXT("_Color"), FLinearColor::White);
	if (Shader == TEXT("Legacy Shaders/Particles/Additive"))
	{
		// Unity's legacy additive particle shader: 2 x tint x texture, scaled by the alpha
		const FLinearColor Tint = Colour(TEXT("_TintColor"), FLinearColor(0.5f, 0.5f, 0.5f, 0.5f));
		Color = FLinearColor(2.0f * Tint.R, 2.0f * Tint.G, 2.0f * Tint.B, 2.0f * Tint.A);
	}
	// the masters take the game's own numbers (gamma values)
	Out->SetVectorParameterValue(TEXT("Color"), Color);
	Out->SetVectorParameterValue(TEXT("EmissiveColor"), Colour(TEXT("_EmissiveColor"), FLinearColor(0.0f, 0.0f, 0.0f, 0.0f)));
	Out->SetVectorParameterValue(TEXT("SpecColor"), Rule->bSpecular ? Colour(TEXT("_SpecColor"), FLinearColor(0.5f, 0.5f, 0.5f, 1.0f)) : FLinearColor(0.0f, 0.0f, 0.0f, 0.0f));
	Out->SetScalarParameterValue(TEXT("Shininess"), Scalar(TEXT("_Shininess"), 0.4));
	Out->SetScalarParameterValue(TEXT("Cutoff"), Scalar(TEXT("_Cutoff"), 0.5));
	Out->SetScalarParameterValue(TEXT("Opacity"), Scalar(TEXT("_Opacity"), 1.0));
	return Out;
}

void UKspSceneryView::Load()
{
	const double T0 = FPlatformTime::Seconds();
	FActorSpawnParameters SpawnParams;
	SpawnParams.ObjectFlags = RF_Transient;
	City = World->SpawnActor<AActor>(SpawnParams);
	USceneComponent* CityRoot = NewObject<USceneComponent>(City, TEXT("City"));
	CityRoot->SetMobility(EComponentMobility::Movable);
	City->SetRootComponent(CityRoot);
	CityRoot->RegisterComponent();
	City->SetActorEnableCollision(false);

	// city-frame transforms, composed component-wise as core composes the colliders'
	TArray<FTransform> InCity;
	InCity.SetNum(Objects.Num());
	struct FGroup
	{
		const FRenderer* Renderer;
		TArray<TPair<int32, FTransform>> Members;
	};
	TArray<FGroup> Groups;
	TMap<FString, int32> GroupOfKey;
	Stats.ActiveObjects = 0;
	Stats.Renderers = 0;
	for (int32 I = 0; I < Objects.Num(); ++I)
	{
		const FObject& Object = Objects[I];
		InCity[I] = Object.Parent < 0 ? Object.Local : Object.Local * InCity[Object.Parent];
		if (!Object.bActive)
		{
			continue;
		}
		++Stats.ActiveObjects;
		for (const FRenderer& Renderer : Object.Renderers)
		{
			++Stats.Renderers;
			FString Key = Renderer.Mesh + TEXT("|") + FString::Join(Renderer.Materials, TEXT("|")) + (Renderer.bCastShadows ? TEXT("|s") : TEXT("|n"));
			if (InCity[I].GetDeterminant() < 0.0)
			{
				Key += FString::Printf(TEXT("|mirrored%d"), I);   // a mirrored instance would be wound the wrong way
			}
			int32& Index = GroupOfKey.FindOrAdd(Key, INDEX_NONE);
			if (Index == INDEX_NONE)
			{
				Index = Groups.Add({ &Renderer, {} });
			}
			Groups[Index].Members.Emplace(I, InCity[I]);
		}
	}

	Stats.Components = Stats.InstancedComponents = Stats.Sections = 0;
	Stats.Triangles = 0;
	for (const FGroup& Group : Groups)
	{
		UStaticMesh* Built = Mesh(Group.Renderer->Mesh);
		if (!Built)
		{
			continue;
		}
		const bool bInstanced = Group.Members.Num() > 1;
		UStaticMeshComponent* Component = bInstanced ? NewObject<UInstancedStaticMeshComponent>(City) : NewObject<UStaticMeshComponent>(City);
		Component->SetMobility(EComponentMobility::Movable);
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Component->SetGenerateOverlapEvents(false);
		Component->SetCastShadow(Group.Renderer->bCastShadows);
		Component->SetupAttachment(CityRoot);
		if (!bInstanced)
		{
			Component->SetRelativeTransform(Group.Members[0].Value);
		}
		Component->SetStaticMesh(Built);
		for (int32 Slot = 0; Slot < Built->GetStaticMaterials().Num(); ++Slot)
		{
			// Unity draws submeshes beyond the material list with nothing
			Component->SetMaterial(Slot, Group.Renderer->Materials.IsValidIndex(Slot) ? Material(Group.Renderer->Materials[Slot]) : nullptr);
		}
		Component->RegisterComponent();
		for (const TPair<int32, FTransform>& Member : Group.Members)
		{
			const int32 Instance = bInstanced ? CastChecked<UInstancedStaticMeshComponent>(Component)->AddInstance(Member.Value) : INDEX_NONE;
			Drawn.Add({ Member.Key, Group.Renderer->Mesh, Component, Instance });
			Stats.Triangles += Meshes[Group.Renderer->Mesh]->Indices.Num() / 3;
		}
		++Stats.Components;
		Stats.InstancedComponents += bInstanced;
		Stats.Sections += Built->GetStaticMaterials().Num();
	}
	++Stats.Loads;
	Stats.LoadSeconds = FPlatformTime::Seconds() - T0;
	UE_LOG(LogKspShell, Log, TEXT("scenery: %s"), *DescribeStats());
}

void UKspSceneryView::Unload()
{
	if (City)
	{
		City->Destroy();
		City = nullptr;
		Drawn.Reset();
	}
}

void UKspSceneryView::Update(const FKspRenderAnchor& Anchor, TConstArrayView<FKspBodyState> Bodies, const FVector& Focus, bool bHidden)
{
	if (!bReady || !World.IsValid())
	{
		return;
	}
	const FKspBodyState* Body = Bodies.FindByPredicate([](const FKspBodyState& B) { return B.Id == BodyIndex; });
	if (!Body)
	{
		Unload();
		return;
	}
	FVector UnityPosition;
	FQuat UnityRotation;
	CityPose(Radial, RadiusOffset, FinalAngle, InitialUp, Body->Radius, UnityPosition, UnityRotation);
	const FVector Location = Anchor.ToWorld(Body->Position) + Body->Rotation.RotateVector(FKspAxis::PositionToUe(UnityPosition));
	const FQuat Rotation = Body->Rotation * FKspAxis::RotationToUe(UnityRotation);
	// PQSCity.OnUpdateFinished (PQSCity.cs:234): the LOD is active within visibleRange of the target; the sphere must be active
	const bool bInRange = (Body->Flags & KspBodyFlag::PqsActive) != 0 && FVector::Dist(Focus, Location) < Range * FKspAxis::CmPerMetre;
	if (!bInRange)
	{
		Unload();
		return;
	}
	if (!City)
	{
		Load();
	}
	City->SetActorLocationAndRotation(Location, Rotation, false, nullptr, ETeleportType::TeleportPhysics);
	City->SetActorHiddenInGame(bHidden);
}

bool UKspSceneryView::HomeCity(double& OutBodyRadius, FVector& OutPosition, FQuat& OutRotation) const
{
	if (!bReady || HomeRadius <= 0.0)
	{
		return false;
	}
	OutBodyRadius = HomeRadius;
	CityPose(Radial, RadiusOffset, FinalAngle, InitialUp, HomeRadius, OutPosition, OutRotation);
	return true;
}

FTransform UKspSceneryView::CityTransform() const
{
	return City ? City->GetActorTransform() : FTransform::Identity;
}

FTransform UKspSceneryView::PieceTransform(const FKspSceneryPiece& Piece)
{
	if (Piece.Instance != INDEX_NONE)
	{
		FTransform Out;
		CastChecked<UInstancedStaticMeshComponent>(Piece.Component)->GetInstanceTransform(Piece.Instance, Out, true);
		return Out;
	}
	return Piece.Component->GetComponentTransform();
}

FString UKspSceneryView::DescribeStats() const
{
	int32 Unknown = 0;
	for (const TPair<FString, int32>& Pair : Stats.UnknownShaders)
	{
		Unknown += Pair.Value;
	}
	return FString::Printf(TEXT("%d of %d objects active, %d renderers, %d meshes (%lld triangles drawn) in %d components (%d instanced), %d sections, ")
		TEXT("%d missing meshes, %d missing materials, %d missing textures, %d materials with an unknown shader; loaded in %.2f s"),
		Stats.ActiveObjects, Stats.Objects, Stats.Renderers, Stats.MeshesBuilt, Stats.Triangles, Stats.Components, Stats.InstancedComponents, Stats.Sections,
		Stats.MissingMeshes, Stats.MissingMaterials, Stats.MissingTextures, Unknown, Stats.LoadSeconds);
}
