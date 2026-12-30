#include "KspPartAssets.h"

#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "IImageWrapperModule.h"
#include "ImageCore.h"
#include "KspShell.h"
#include "KspSim.h"
#include "KspTexture.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "MeshDescription.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "StaticMeshAttributes.h"

namespace
{
	/** What the shader does besides Lambert: the material's parameters of those names (UKspCreateMaterialsCommandlet). */
	enum EShade : uint32
	{
		Specular = 1,     // Blinn-Phong highlight from _SpecColor and the alpha of _MainTex
		Vertex = 2,       // the vertex colour multiplies
		Heat = 4,         // _TemperatureColor
		RimLight = 8,     // _RimColor
		Wrap = 16,        // Lightwrapped: diffuse wraps round, the highlight's strength follows the gloss
		Mapped = 32,      // Bumped Specular (Mapped): _SpecMap, roughness 1 - _Shininess
		SpecAlpha = 64,   // the transparent family: the highlight adds to the opacity
	};

	/** What a KSP shader becomes: a master material (null name: the material draws nothing) and its shading (EShade). */
	struct FKspShaderRule
	{
		const TCHAR* Shader;
		const TCHAR* Master;
		uint32 Shade;
		float Shininess = 0.4f;   // the shader's default when the model does not set one
	};

	constexpr uint32 KspLit = Vertex | Heat | RimLight;

	// Every shader name the 551 stock .mu files use (core/STATUS.md WP-UE-05 "shader names (28 distinct, by use)").
	const FKspShaderRule ShaderRules[] = {
		{ TEXT("KSP/Diffuse"), TEXT("Opaque"), KspLit },
		{ TEXT("KSP/Specular"), TEXT("Opaque"), KspLit | Specular, 0.078f },
		{ TEXT("KSP/Bumped"), TEXT("Opaque"), KspLit },
		{ TEXT("KSP/Bumped Specular"), TEXT("Opaque"), KspLit | Specular },
		{ TEXT("KSP/Bumped Specular (Mapped)"), TEXT("Opaque"), KspLit | Mapped },
		{ TEXT("KSP/Emissive/Diffuse"), TEXT("Opaque"), KspLit },
		{ TEXT("KSP/Emissive/Specular"), TEXT("Opaque"), KspLit | Specular },
		{ TEXT("KSP/Emissive/Bumped Specular"), TEXT("Opaque"), KspLit | Specular },
		{ TEXT("KSP/Emissive/Bumped Specular (Mapped)"), TEXT("Opaque"), KspLit | Mapped },
		{ TEXT("KSP/Lightwrapped/Specular"), TEXT("Opaque"), Wrap | Specular | RimLight },
		{ TEXT("KSP/InternalSpace"), TEXT("Opaque"), 0 },
		{ TEXT("Standard"), TEXT("Opaque"), Specular },
		{ TEXT("Legacy Shaders/Diffuse"), TEXT("Opaque"), 0 },
		{ TEXT("KSP/Alpha/Cutoff"), TEXT("Masked"), Heat | RimLight },
		{ TEXT("KSP/Alpha/Cutoff Bumped"), TEXT("Masked"), Heat | RimLight },
		{ TEXT("KSP/Alpha/CutoffBackground"), TEXT("Masked"), Heat | RimLight },
		// The fairing panels' shaders (ModuleProceduralFairing.cs:362-388); no .mu file names them. Their pixel programs (resources.assets, disassembled)
		// discard on _Opacity (the editor's fade, which core does not report) against _Cutoff, never on the texture's alpha, which is the gloss there
		// (0.3 on the outer wall): solid.
		{ TEXT("KSP/Bumped Specular (Cutoff)"), TEXT("Opaque"), Heat | RimLight | Specular },
		{ TEXT("KSP/Specular (Cutoff)"), TEXT("Opaque"), Heat | RimLight | Specular },
		{ TEXT("KSP/Alpha/Translucent"), TEXT("Translucent"), Heat | RimLight },
		{ TEXT("KSP/Alpha/Translucent Specular"), TEXT("Translucent"), Heat | RimLight | Specular | SpecAlpha },
		{ TEXT("KSP/Specular (Transparent)"), TEXT("Translucent"), Heat | RimLight | Specular | SpecAlpha },
		{ TEXT("KSP/Bumped Specular (Transparent)"), TEXT("Translucent"), Heat | RimLight | Specular | SpecAlpha },
		{ TEXT("KSP/Alpha/Translucent Additive"), TEXT("Additive"), 0 },
		{ TEXT("KSP/Particles/Additive"), TEXT("Additive"), 0 },
		{ TEXT("KSP/Unlit"), TEXT("Unlit"), 0 },
		{ TEXT("KSP/UnlitColor"), TEXT("Unlit"), 0 },
		{ TEXT("KSP/Alpha/Unlit Transparent"), TEXT("UnlitTranslucent"), 0 },
		{ TEXT("KSP/Particles/Alpha Blended"), TEXT("UnlitTranslucent"), 0 },
		{ TEXT("Unlit/Transparent"), TEXT("UnlitTranslucent"), 0 },
		// what the kerbals' Unity prefabs add (WP-UE-32); no .mu file names them
		{ TEXT("Mobile/Diffuse"), TEXT("Opaque"), 0 },
		{ TEXT("KSP/Scenery/Diffuse"), TEXT("Opaque"), 0 },
		{ TEXT("Legacy Shaders/Bumped Diffuse"), TEXT("Opaque"), 0 },
		{ TEXT("Legacy Shaders/Transparent/Diffuse"), TEXT("Translucent"), 0 },
		{ TEXT("KSP/Bumped Specular (Stencil)"), TEXT("Opaque"), KspLit | Specular },
		// the flag on a canopy: the game multiplies the canopy by it, here it is laid over
		{ TEXT("KSP/Scenery/Decal/Multiply"), TEXT("Translucent"), 0 },
		// the visor (rendering mode Transparent); what it mirrors of the sky is not there, the sun's highlight is
		{ TEXT("Standard (Specular setup)"), TEXT("Translucent"), Specular | SpecAlpha, 1.0f },
		{ TEXT("Legacy Shaders/Particles/Additive"), TEXT("Additive"), 0 },
		// the main menu's scenery and logo (WP-UE-68)
		{ TEXT("KSP/Scenery/Specular"), TEXT("Opaque"), Specular, 0.078f },
		{ TEXT("KSP/Scenery/Bumped"), TEXT("Opaque"), 0 },
		{ TEXT("KSP/Scenery/Emissive/Bumped Specular"), TEXT("Opaque"), Specular },
		{ TEXT("KSP/Scenery/Unlit/Transparent"), TEXT("UnlitTranslucent"), 0 },
		// writes depth only (hides what is behind it): nothing to draw
		{ TEXT("DepthMask"), nullptr, 0 },
	};

	const FKspShaderRule* FindShaderRule(const FString& Shader)
	{
		for (const FKspShaderRule& Rule : ShaderRules)
		{
			if (Shader == Rule.Shader)
			{
				return &Rule;
			}
		}
		return nullptr;
	}

	/** GameDatabase.BitmapToUnityNormalMap (GameDatabase.cs:616): (r, g, b, a) = (g, g, g, r). Pixels are BGRA8. */
	void ToUnityNormalMap(TArray64<uint8>& Bgra)
	{
		for (int64 I = 0; I + 3 < Bgra.Num(); I += 4)
		{
			const uint8 G = Bgra[I + 1], R = Bgra[I + 2];
			Bgra[I] = G;
			Bgra[I + 2] = G;
			Bgra[I + 3] = R;
		}
	}

	void FlipRows(TArray64<uint8>& Bgra, int32 Width, int32 Height)
	{
		const int64 Row = int64(Width) * 4;
		TArray<uint8> Temp;
		Temp.SetNumUninitialized(Row);
		for (int32 Y = 0; Y < Height / 2; ++Y)
		{
			uint8* A = Bgra.GetData() + Row * Y;
			uint8* B = Bgra.GetData() + Row * (Height - 1 - Y);
			FMemory::Memcpy(Temp.GetData(), A, Row);
			FMemory::Memcpy(A, B, Row);
			FMemory::Memcpy(B, Temp.GetData(), Row);
		}
	}
}

// ---- textures -------------------------------------------------------------------------------------------------------------

UTexture2D* UKspPartAssets::GetTexture(const FString& Url, bool bAsNormalMap)
{
	if (Url.IsEmpty())
	{
		return nullptr;
	}
	const FString Key = Url + (bAsNormalMap ? TEXT("|normal") : TEXT("|colour"));
	if (UTexture2D** Found = TextureOfKey.Find(Key))
	{
		return *Found;
	}
	UTexture2D*& Slot = TextureOfKey.Add(Key, nullptr);
	const FString File = FKspModels::TextureFile(Url);
	TArray64<uint8> Bytes;
	if (File.IsEmpty() || !FFileHelper::LoadFileToArray(Bytes, *File))
	{
		++Stats.MissingTextures;
		UE_LOG(LogKspShell, Warning, TEXT("texture %s: no file in the game database"), *Url);
		return nullptr;
	}
	const FKspTextureHeader Header = FKspModels::DecodeTextureHeader(File, TConstArrayView<uint8>(Bytes.GetData(), int32(FMath::Min<int64>(Bytes.Num(), 4096))), Bytes.Num());
	UTexture2D* Texture = nullptr;
	// a normal map is data (x in alpha, y in green), a colour texture holds sRGB values
	const bool bSrgb = !bAsNormalMap;
	if (Header.Container == FKspTextureHeader::EContainer::Dds && Header.bLoadable && (Header.bDxt1 || Header.bDxt5))
	{
		// the DXT blocks as stored, every level of the file (KSP's files are in Unity's row order: FKspModelData's conventions)
		const int64 BlockBytes = Header.bDxt1 ? 8 : 16;
		TArray<TConstArrayView64<uint8>> Mips;
		int64 Offset = Header.DataOffset;
		for (int32 Level = 0; Level < Header.MipCount; ++Level)
		{
			const int64 W = FMath::Max(1, Header.Width >> Level), H = FMath::Max(1, Header.Height >> Level);
			const int64 Size = ((W + 3) / 4) * ((H + 3) / 4) * BlockBytes;
			if (Offset + Size > Bytes.Num())
			{
				break;
			}
			Mips.Emplace(Bytes.GetData() + Offset, Size);
			Offset += Size;
		}
		if (Mips.Num() > 0)
		{
			Texture = KspTexture::Create(Header.Width, Header.Height, Header.bDxt1 ? PF_DXT1 : PF_DXT5, Mips, bSrgb, TA_Wrap, TA_Wrap);
		}
	}
	else if (Header.bLoadable && Header.Width > 0 && Header.Height > 0)
	{
		TArray64<uint8> Bgra;
		if (Header.Container == FKspTextureHeader::EContainer::Mbm)
		{
			// raw RGB / RGBA rows in Unity's order (Texture2D.LoadRawTextureData)
			const int64 Step = Header.MbmBitsPerPixel == 32 ? 4 : 3;
			const int64 Pixels = int64(Header.Width) * Header.Height;
			if (Header.DataOffset + Pixels * Step <= Bytes.Num())
			{
				Bgra.SetNumUninitialized(Pixels * 4);
				const uint8* In = Bytes.GetData() + Header.DataOffset;
				for (int64 P = 0; P < Pixels; ++P, In += Step)
				{
					Bgra[P * 4] = In[2];
					Bgra[P * 4 + 1] = In[1];
					Bgra[P * 4 + 2] = In[0];
					Bgra[P * 4 + 3] = Step == 4 ? In[3] : 255;
				}
			}
		}
		else
		{
			// PNG, TGA, JPEG and TRUECOLOR decode with the top row first; Unity's row 0 is the bottom one
			FImage Image;
			IImageWrapperModule& ImageWrapper = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
			if (ImageWrapper.DecompressImage(Bytes.GetData(), Bytes.Num(), Image) && Image.SizeX == Header.Width && Image.SizeY == Header.Height)
			{
				Image.ChangeFormat(ERawImageFormat::BGRA8, EGammaSpace::sRGB);
				Bgra = MoveTemp(Image.RawData);
				FlipRows(Bgra, Header.Width, Header.Height);
			}
		}
		if (Bgra.Num() == int64(Header.Width) * Header.Height * 4)
		{
			// GameDatabase.TextureInfo.normalMap (GameDatabase.cs:31): a readable texture that is not a normal map yet is converted on request
			if (bAsNormalMap && !Header.bNormalMap && Header.bReadable)
			{
				ToUnityNormalMap(Bgra);
			}
			const TConstArrayView64<uint8> Level0(Bgra.GetData(), Bgra.Num());
			Texture = KspTexture::Create(Header.Width, Header.Height, PF_B8G8R8A8, MakeArrayView(&Level0, 1), bSrgb, TA_Wrap, TA_Wrap);
		}
	}
	if (!Texture)
	{
		++Stats.UnusableTextures;
		UE_LOG(LogKspShell, Warning, TEXT("texture %s (%s): not usable: %s"), *Url, *File, Header.Error.IsEmpty() ? TEXT("format not handled") : *Header.Error);
		return nullptr;
	}
	++Stats.Textures;
	Keep.Add(Texture);
	Slot = Texture;
	return Texture;
}

// ---- meshes ---------------------------------------------------------------------------------------------------------------

UStaticMesh* UKspPartAssets::BuildStaticMesh(const FKspMeshData& In)
{
	FMeshDescription Description;
	FStaticMeshAttributes Attributes(Description);
	Attributes.Register();
	TVertexAttributesRef<FVector3f> Positions = Attributes.GetVertexPositions();
	TVertexInstanceAttributesRef<FVector3f> Normals = Attributes.GetVertexInstanceNormals();
	TVertexInstanceAttributesRef<FVector3f> Tangents = Attributes.GetVertexInstanceTangents();
	TVertexInstanceAttributesRef<float> BinormalSigns = Attributes.GetVertexInstanceBinormalSigns();
	TVertexInstanceAttributesRef<FVector4f> Colors = Attributes.GetVertexInstanceColors();
	TVertexInstanceAttributesRef<FVector2f> UVs = Attributes.GetVertexInstanceUVs();
	TPolygonGroupAttributesRef<FName> SlotNames = Attributes.GetPolygonGroupMaterialSlotNames();
	const bool bSecondUv = In.UV1.Num() == In.Positions.Num();
	UVs.SetNumChannels(bSecondUv ? 2 : 1);

	const int32 Count = In.Positions.Num();
	Description.ReserveNewVertices(Count);
	Description.ReserveNewVertexInstances(Count);
	TArray<FVertexInstanceID> Instances;
	Instances.Reserve(Count);
	for (int32 V = 0; V < Count; ++V)
	{
		const FVertexID Vertex = Description.CreateVertex();
		Positions[Vertex] = In.Positions[V];
		const FVertexInstanceID Instance = Description.CreateVertexInstance(Vertex);
		Instances.Add(Instance);
		// a mesh without normals (rare) is lit as if it faced up; one without tangents gets any tangent across its normal
		const FVector3f Normal = In.Normals.IsValidIndex(V) ? In.Normals[V].GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector) : FVector3f::UpVector;
		FVector3f Tangent;
		float Sign = 1.0f;
		if (In.Tangents.IsValidIndex(V))
		{
			Tangent = FVector3f(In.Tangents[V].X, In.Tangents[V].Y, In.Tangents[V].Z);
			Sign = In.Tangents[V].W < 0.0f ? -1.0f : 1.0f;
		}
		else
		{
			FVector3f Other;
			Normal.FindBestAxisVectors(Tangent, Other);
		}
		Normals[Instance] = Normal;
		Tangents[Instance] = Tangent;
		BinormalSigns[Instance] = Sign;
		Colors[Instance] = In.Colors.IsValidIndex(V) ? FVector4f(FLinearColor(In.Colors[V])) : FVector4f(1.0f, 1.0f, 1.0f, 1.0f);
		UVs.Set(Instance, 0, In.UV0.IsValidIndex(V) ? In.UV0[V] : FVector2f::ZeroVector);
		if (bSecondUv)
		{
			UVs.Set(Instance, 1, In.UV1[V]);
		}
	}

	UStaticMesh* Mesh = NewObject<UStaticMesh>(this, NAME_None, RF_Transient);
	int64 Triangles = 0;
	for (int32 S = 0; S < In.Sections.Num(); ++S)
	{
		const FName SlotName(*FString::Printf(TEXT("Section%d"), S));
		const FPolygonGroupID Group = Description.CreatePolygonGroup();
		SlotNames[Group] = SlotName;
		Mesh->GetStaticMaterials().Add(FStaticMaterial(nullptr, SlotName));
		const TArray<uint32>& Indices = In.Sections[S].Indices;
		for (int32 I = 0; I + 2 < Indices.Num(); I += 3)
		{
			const uint32 A = Indices[I], B = Indices[I + 1], C = Indices[I + 2];
			if (A == B || B == C || A == C)
			{
				continue;   // a triangle without area cannot be a polygon of the mesh description
			}
			Description.CreateTriangle(Group, { Instances[A], Instances[B], Instances[C] });
			++Triangles;
		}
	}
	if (Triangles == 0)
	{
		return nullptr;
	}
	UStaticMesh::FBuildMeshDescriptionsParams Params;
	Params.bFastBuild = true;            // the runtime path: attributes are used as given
	Params.bMarkPackageDirty = false;
	Params.bCommitMeshDescription = false;
	if (!Mesh->BuildFromMeshDescriptions({ &Description }, Params))
	{
		return nullptr;
	}
	++Stats.Meshes;
	Stats.Vertices += Count;
	Stats.Triangles += Triangles;
	Keep.Add(Mesh);
	return Mesh;
}

UKspPartAssets::FModelEntry& UKspPartAssets::GetModel(const FKspRigFile& File)
{
	if (TUniquePtr<FModelEntry>* Found = Models.Find(File.Path))
	{
		return **Found;
	}
	FModelEntry& Entry = *Models.Add(File.Path, MakeUnique<FModelEntry>());
	FString Error;
	if (!FKspModels::LoadModel(File.Path, File.ParentUrl, Entry.Data, Error))
	{
		++Stats.ModelFilesFailed;
		UE_LOG(LogKspShell, Warning, TEXT("model %s: %s"), *File.Path, *Error);
		return Entry;
	}
	Entry.bLoaded = true;
	++Stats.ModelFiles;
	Stats.SkinnedRenderers += Entry.Data.SkinnedRendererCount;
	Entry.Meshes.Reserve(Entry.Data.Meshes.Num());
	for (int32 M = 0; M < Entry.Data.Meshes.Num(); ++M)
	{
		FKspMeshData& Mesh = Entry.Data.Meshes[M];
		Entry.Meshes.Add(BuildStaticMesh(Mesh));
		// PartReader gives a node one MeshRenderer: the first one wins
		if (!Entry.MeshOfNode.Contains(Mesh.Node))
		{
			Entry.MeshOfNode.Add(Mesh.Node, M);
		}
		// the vertex data lives in the static mesh now; the sections' material ids stay
		Mesh.Positions.Empty();
		Mesh.Normals.Empty();
		Mesh.Tangents.Empty();
		Mesh.UV0.Empty();
		Mesh.UV1.Empty();
		Mesh.Colors.Empty();
		for (FKspMeshSection& Section : Mesh.Sections)
		{
			Section.Indices.Empty();
		}
	}
	return Entry;
}

// ---- materials ------------------------------------------------------------------------------------------------------------

UMaterialInterface* UKspPartAssets::GetMaster(const TCHAR* Name)
{
	const FName Key(Name);
	if (TObjectPtr<UMaterialInterface>* Found = Masters.Find(Key))
	{
		return *Found;
	}
	// generated by the KspCreateMaterials commandlet (Scripts\create_materials.ps1)
	const FString Path = FString::Printf(TEXT("/Game/Ksp/Materials/M_Ksp%s.M_Ksp%s"), Name, Name);
	UMaterialInterface* Master = LoadObject<UMaterialInterface>(nullptr, *Path);
	if (!Master)
	{
		UE_LOG(LogKspShell, Error, TEXT("master material %s is missing: run Scripts\\create_materials.ps1"), *Path);
	}
	Masters.Add(Key, Master);
	return Master;
}

UMaterialInterface* UKspPartAssets::GetMaterial(const FKspRigFile& File, const FModelEntry& Model, int32 MaterialId)
{
	FString Key = File.Path;
	for (const TPair<FString, FString>& Replacement : File.TextureReplacements)
	{
		Key += TEXT("|") + Replacement.Key + TEXT(">") + Replacement.Value;
	}
	Key += FString::Printf(TEXT("|%d"), MaterialId);
	if (UMaterialInterface** Found = MaterialOfKey.Find(Key))
	{
		return *Found;
	}
	static const FKspMaterialData NoMaterial;
	UMaterialInterface* Material = MakeFileMaterial(File, Model.Data.Materials.IsValidIndex(MaterialId) ? Model.Data.Materials[MaterialId] : NoMaterial);
	MaterialOfKey.Add(Key, Material);
	return Material;
}

UMaterialInterface* UKspPartAssets::MakeFileMaterial(const FKspRigFile& File, const FKspMaterialData& Data)
{
	// PartLoader.ReplaceTextures (PartLoader.cs:1932): a MODEL node's texture replacements apply to these four properties, by texture name
	auto Texture = [this, &Data, &File](const TCHAR* Property, bool bNormalMap) -> UTexture2D*
	{
		const FKspMaterialTexture* Found = Data.Textures.Find(FName(Property));
		if (!Found || Found->Url.IsEmpty())
		{
			return nullptr;
		}
		FString Url = Found->Url;
		for (const TPair<FString, FString>& Replacement : File.TextureReplacements)
		{
			if (Replacement.Key == Found->Name)
			{
				Url = Replacement.Value;
				break;
			}
		}
		return GetTexture(Url, bNormalMap || Found->bNormalMap);
	};
	return MakeMaterial(Data, Texture);
}

UMaterialInstanceDynamic* UKspPartAssets::MakeMaterial(const FKspMaterialData& Data, FTextureOf Texture)
{
	const FKspShaderRule* Rule = FindShaderRule(Data.Shader);
	if (!Rule)
	{
		// counted for the slice criterion; drawn with the plain lit master so the part is not invisible
		++Stats.UnknownShaders.FindOrAdd(Data.Shader);
		static const FKspShaderRule Fallback = { TEXT(""), TEXT("Opaque"), false };
		Rule = &Fallback;
	}
	if (!Rule->Master)
	{
		return nullptr;
	}
	UMaterialInterface* Master = GetMaster(Rule->Master);
	if (!Master)
	{
		return nullptr;
	}
	UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Master, this);
	++Stats.Materials;
	Keep.Add(Material);
	auto Colour = [&Data](const TCHAR* Property, const FLinearColor& Default)
	{
		const FLinearColor* Found = Data.Colors.Find(FName(Property));
		return Found ? *Found : Default;
	};
	auto Scalar = [&Data](const TCHAR* Property, float Default)
	{
		const float* Found = Data.Scalars.Find(FName(Property));
		return Found ? *Found : Default;
	};

	if (UTexture2D* Main = Texture(TEXT("_MainTex"), false))
	{
		Material->SetTextureParameterValue(TEXT("MainTex"), Main);
	}
	if (const FKspMaterialTexture* Main = Data.Textures.Find(FName(TEXT("_MainTex"))))
	{
		Material->SetVectorParameterValue(TEXT("MainTexST"), FLinearColor(Main->Scale.X, Main->Scale.Y, Main->Offset.X, Main->Offset.Y));
	}
	if (UTexture2D* Bump = Texture(TEXT("_BumpMap"), true))
	{
		Material->SetTextureParameterValue(TEXT("BumpMap"), Bump);
	}
	if (UTexture2D* Emissive = Texture(TEXT("_Emissive"), false))
	{
		Material->SetTextureParameterValue(TEXT("Emissive"), Emissive);
	}
	// the game's own numbers (gamma values): the master does the shader's arithmetic
	const uint32 Shade = Rule->Shade;
	// the additive shaders tint with _TintColor where the others have _Color
	Material->SetVectorParameterValue(TEXT("Color"), Data.Colors.Contains(FName(TEXT("_TintColor"))) && FCString::Strcmp(Rule->Master, TEXT("Additive")) == 0
		? Colour(TEXT("_TintColor"), FLinearColor::White) : Colour(TEXT("_Color"), FLinearColor::White));
	Material->SetVectorParameterValue(TEXT("BurnColor"), Colour(TEXT("_BurnColor"), FLinearColor::White));
	Material->SetVectorParameterValue(TEXT("EmissiveColor"), Colour(TEXT("_EmissiveColor"), FLinearColor(0.0f, 0.0f, 0.0f, 0.0f)));
	Material->SetVectorParameterValue(TEXT("SpecColor"), (Shade & Specular) ? Colour(TEXT("_SpecColor"), FLinearColor(0.5f, 0.5f, 0.5f, 1.0f)) : FLinearColor(0.0f, 0.0f, 0.0f, 0.0f));
	Material->SetScalarParameterValue(TEXT("Shininess"), Scalar(TEXT("_Shininess"), Rule->Shininess));
	Material->SetScalarParameterValue(TEXT("Fresnel"), Scalar(TEXT("_Fresnel"), 0.0f));
	Material->SetScalarParameterValue(TEXT("RimFalloff"), Scalar(TEXT("_RimFalloff"), 0.1f));
	Material->SetScalarParameterValue(TEXT("VertexTint"), (Shade & Vertex) ? 1.0f : 0.0f);
	Material->SetScalarParameterValue(TEXT("HeatGlow"), (Shade & Heat) ? 1.0f : 0.0f);
	Material->SetScalarParameterValue(TEXT("RimGlow"), (Shade & RimLight) ? 1.0f : 0.0f);
	Material->SetScalarParameterValue(TEXT("Wrap"), (Shade & Wrap) ? 1.0f : 0.0f);
	Material->SetScalarParameterValue(TEXT("SpecAlpha"), (Shade & SpecAlpha) ? 1.0f : 0.0f);
	Material->SetScalarParameterValue(TEXT("Mapped"), (Shade & Mapped) ? 1.0f : 0.0f);
	Material->SetScalarParameterValue(TEXT("SpecTint"), Scalar(TEXT("_SpecTint"), 0.05f));
	if (Shade & Mapped)
	{
		if (UTexture2D* Map = Texture(TEXT("_SpecMap"), false))
		{
			Material->SetTextureParameterValue(TEXT("SpecMap"), Map);
		}
	}
	Material->SetScalarParameterValue(TEXT("Cutoff"), Scalar(TEXT("_Cutoff"), 0.5f));
	Material->SetScalarParameterValue(TEXT("Opacity"), Scalar(TEXT("_Opacity"), 1.0f));
	return Material;
}

// ---- part templates -------------------------------------------------------------------------------------------------------

const FKspPartTemplate& UKspPartAssets::GetTemplate(uint32 ModelId)
{
	if (TUniquePtr<FKspPartTemplate>* Found = Templates.Find(ModelId))
	{
		return **Found;
	}
	const double T0 = FPlatformTime::Seconds();
	FKspPartTemplate& Template = *Templates.Add(ModelId, MakeUnique<FKspPartTemplate>());
	++Stats.Templates;
	FKspPartRig Rig;
	if (!FKspModels::GetPartRig(ModelId, Rig))
	{
		++Stats.PartsWithoutModel;
		UE_LOG(LogKspShell, Warning, TEXT("part %s has no readable model"), *FKspGame::ModelName(ModelId));
		return Template;
	}
	Template.Nodes.SetNum(Rig.Nodes.Num());
	for (int32 N = 0; N < Rig.Nodes.Num(); ++N)
	{
		const FKspRigNode& RigNode = Rig.Nodes[N];
		FKspPartNodeTemplate& Node = Template.Nodes[N];
		Node.Name = FName(*RigNode.Name);
		Node.Parent = RigNode.Parent;
		Node.Local = RigNode.Local;
		Node.bIconOnly = RigNode.bIconOnly;
		Node.bIconHidden = RigNode.bIconHidden;
		if (!Rig.Files.IsValidIndex(RigNode.File))
		{
			continue;
		}
		const FKspRigFile& File = Rig.Files[RigNode.File];
		FModelEntry& Model = GetModel(File);
		const int32* MeshIndex = Model.MeshOfNode.Find(RigNode.FileNode);
		if (!MeshIndex || !Model.Meshes[*MeshIndex])
		{
			continue;
		}
		const FKspMeshData& Mesh = Model.Data.Meshes[*MeshIndex];
		bool bDraws = false;
		Node.Materials.Reserve(Mesh.Sections.Num());
		for (const FKspMeshSection& Section : Mesh.Sections)
		{
			UMaterialInterface* Material = GetMaterial(File, Model, Section.Material);
			Node.Materials.Add(Material);
			bDraws |= Material != nullptr;
		}
		if (bDraws)
		{
			Node.Mesh = Model.Meshes[*MeshIndex];
			Node.bCastShadows = Mesh.bCastShadows;
		}
	}
	// keep a node when it or something below it draws (parents come before their children)
	for (int32 N = Template.Nodes.Num() - 1; N >= 0; --N)
	{
		FKspPartNodeTemplate& Node = Template.Nodes[N];
		Node.bKeep |= Node.Mesh != nullptr;
		if (Node.bKeep && Template.Nodes.IsValidIndex(Node.Parent))
		{
			Template.Nodes[Node.Parent].bKeep = true;
		}
	}
	Stats.BuildSeconds += FPlatformTime::Seconds() - T0;
	return Template;
}

// ---- variants ----------------------------------------------------------------------------------------------------------------

const FKspPartLook& UKspPartAssets::GetLook(uint32 ModelId, int32 Variant)
{
	const uint64 Key = (uint64(ModelId) << 32) | uint32(Variant);
	if (TUniquePtr<FKspPartLook>* Found = Looks.Find(Key))
	{
		return **Found;
	}
	FKspPartLook& Out = *Looks.Add(Key, MakeUnique<FKspPartLook>());
	FKspVariantLook Look;
	FKspPartRig Rig;
	const FKspPartTemplate& Template = GetTemplate(ModelId);
	if (Template.Nodes.IsEmpty() || !FKspModels::VariantLook(ModelId, Variant, Look) || !FKspModels::GetPartRig(ModelId, Rig))
	{
		return Out;
	}

	// PartVariant.UpdateModel (PartVariant.cs:471): the first transform of the name, inactive ones included
	TMap<int32, bool> Set;
	for (const TPair<FString, bool>& Object : Look.Objects)
	{
		const int32 Node = Rig.Nodes.IndexOfByPredicate([&Object](const FKspRigNode& N) { return N.Name == Object.Key; });
		if (Node == INDEX_NONE)
		{
			Out.MissingObjects.Add(Object.Key);
		}
		else
		{
			Set.Add(Node, Object.Value);
		}
	}
	for (int32 N = 0; N < Rig.Nodes.Num(); ++N)
	{
		const bool* Shown = Set.Find(N);
		if ((Shown && !*Shown) || Out.Hidden.Contains(Rig.Nodes[N].Parent))
		{
			Out.Hidden.Add(N);
		}
	}

	// The variant's materials are copies, one per material name, of the part's (ModulePartVariants.cs:348 OnAwake, TryCopyMaterial): every
	// material of a name takes the first one's values and then the commands (ModulePartVariants.cs:74-97), flags and the truss kept as they are
	struct FSource
	{
		int32 File = INDEX_NONE;
		const FKspMaterialData* Data = nullptr;
		int32 Id = INDEX_NONE;
	};
	// the materials of a node's slots: null data where the node has no mesh
	auto SlotsOf = [this, &Rig](int32 N, TArray<FSource>& Slots)
	{
		Slots.Reset();
		const FKspRigNode& RigNode = Rig.Nodes[N];
		if (!Rig.Files.IsValidIndex(RigNode.File))
		{
			return;
		}
		FModelEntry& Model = GetModel(Rig.Files[RigNode.File]);
		const int32* MeshIndex = Model.MeshOfNode.Find(RigNode.FileNode);
		if (!MeshIndex)
		{
			return;
		}
		for (const FKspMeshSection& Section : Model.Data.Meshes[*MeshIndex].Sections)
		{
			FSource& Slot = Slots.AddDefaulted_GetRef();
			Slot.File = RigNode.File;
			Slot.Id = Section.Material;
			Slot.Data = Model.Data.Materials.IsValidIndex(Section.Material) ? &Model.Data.Materials[Section.Material] : nullptr;
		}
	};
	TMap<FString, FSource> FirstOfName;
	TArray<FSource> Slots;
	for (int32 N = 0; N < Rig.Nodes.Num(); ++N)
	{
		SlotsOf(N, Slots);
		for (const FSource& Slot : Slots)
		{
			if (Slot.Data && !FirstOfName.Contains(Slot.Data->Name))
			{
				FirstOfName.Add(Slot.Data->Name, Slot);
			}
		}
	}
	TSet<int32> Used;
	TMap<FString, UMaterialInterface*> Made;
	Out.Materials.SetNum(Template.Nodes.Num());
	for (int32 N = 0; N < Template.Nodes.Num() && N < Rig.Nodes.Num(); ++N)
	{
		SlotsOf(N, Slots);
		TArray<UMaterialInterface*> Materials = Template.Nodes[N].Materials;
		bool bDiffers = false;
		for (int32 M = 0; M < Slots.Num() && M < Materials.Num(); ++M)
		{
			const FSource& Own = Slots[M];
			if (!Own.Data || Own.Data->Name.Contains(TEXT("flag")) || Own.Data->Name.Contains(TEXT("auto truss")))
			{
				continue;
			}
			const FSource& Base = FirstOfName.FindChecked(Own.Data->Name);
			// Unity's name of a renderer's material, which TEXTURE materialName and the variant's copy are matched against
			const FString Instance = Base.Data->Name + TEXT(" (Instance)");
			TArray<const FKspVariantCommand*> Commands;
			for (int32 C = 0; C < Look.Commands.Num(); ++C)
			{
				if (Look.Commands[C].Material.IsEmpty() || Instance.StartsWith(Look.Commands[C].Material, ESearchCase::CaseSensitive))
				{
					Commands.Add(&Look.Commands[C]);
					Used.Add(C);
				}
			}
			const bool bSameSource = Rig.Files[Base.File].Path == Rig.Files[Own.File].Path && Base.Id == Own.Id;
			if (Commands.IsEmpty() && bSameSource)
			{
				continue;
			}
			const FString MaterialKey = FString::Printf(TEXT("%d|%d"), Base.File, Base.Id);
			UMaterialInterface** Found = Made.Find(MaterialKey);
			if (!Found)
			{
				FKspMaterialData Data = *Base.Data;
				for (const FKspVariantCommand* Command : Commands)
				{
					// PartVariant.cs:400: a name Shader.Find does not know leaves the shader (the cones ask for "KSP/Emissive Specular")
					if (FindShaderRule(Command->Shader))
					{
						Data.Shader = Command->Shader;
					}
					switch (Command->Kind)
					{
					case FKspVariantCommand::EKind::Texture:
					{
						if (FKspModels::TextureFile(Command->Url).IsEmpty())
						{
							// SetTexture(property, null)
							Out.MissingTextures.AddUnique(Command->Url);
							Data.Textures.Remove(Command->Property);
							break;
						}
						FKspMaterialTexture& Texture = Data.Textures.FindOrAdd(Command->Property);
						Texture.Url = Command->Url;
						Texture.Name.Reset();   // the MODEL node's replacements were for the model's own textures
						Texture.bNormalMap = Command->Property == FName(TEXT("_BumpMap"));
						break;
					}
					case FKspVariantCommand::EKind::Color:
						Data.Colors.Add(Command->Property, Command->Value);
						break;
					case FKspVariantCommand::EKind::Float:
						Data.Scalars.Add(Command->Property, Command->Value.R);
						break;
					default:
						break;
					}
				}
				Found = &Made.Add(MaterialKey, MakeFileMaterial(Rig.Files[Base.File], Data));
			}
			if (*Found && Materials[M])
			{
				Materials[M] = *Found;
				bDiffers = true;
			}
		}
		if (bDiffers)
		{
			Out.Materials[N] = MoveTemp(Materials);
		}
	}
	for (int32 C = 0; C < Look.Commands.Num(); ++C)
	{
		if (!Used.Contains(C))
		{
			Out.UnusedCommands.Add(FString::Printf(TEXT("%s of '%s'"), *Look.Commands[C].Property.ToString(), *Look.Commands[C].Material));
		}
	}
	return Out;
}

FString UKspPartAssets::DescribeStats() const
{
	int32 Unknown = 0;
	FString Names;
	for (const TPair<FString, int32>& Shader : Stats.UnknownShaders)
	{
		Unknown += Shader.Value;
		Names += FString::Printf(TEXT(" '%s' x%d"), *Shader.Key, Shader.Value);
	}
	return FString::Printf(TEXT("%d part templates (%d without a model) from %d model files (%d failed): %d meshes, %lld vertices, %lld triangles, ")
		TEXT("%d skinned renderers not drawn, %d materials, %d textures, %d missing textures, %d unusable textures, %d materials with an unknown shader%s; built in %.2f s"),
		Stats.Templates, Stats.PartsWithoutModel, Stats.ModelFiles, Stats.ModelFilesFailed, Stats.Meshes, Stats.Vertices, Stats.Triangles, Stats.SkinnedRenderers,
		Stats.Materials, Stats.Textures, Stats.MissingTextures, Stats.UnusableTextures, Unknown, *Names, Stats.BuildSeconds);
}
