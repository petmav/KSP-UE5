#include "KspHudAssets.h"

#include "Dom/JsonObject.h"
#include "Engine/Texture2D.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "KspUiLog.h"
#include "KspView.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateStyleRegistry.h"
#include "TextureResource.h"

namespace
{
	const FName StyleName(TEXT("KspHudStyle"));

	/** NavBall's serialized Transform fields (NavBall.cs:11-25), in KSPCORE_MARKER_* order: the marker nodes are looked up by these names. */
	const TCHAR* const MarkerNames[KspMarker::Count] = { TEXT("progradeVector"), TEXT("retrogradeVector"), TEXT("normalVector"),
		TEXT("antiNormalVector"), TEXT("radialInVector"), TEXT("radialOutVector"), TEXT("progradeWaypoint"), TEXT("retrogradeWaypoint") };

	/** A DDS file as the extraction writes it (block formats with a legacy or DX10 header): mip 0 only, rows in the file's order. */
	UTexture2D* LoadDds(const FString& File)
	{
		TArray<uint8> Bytes;
		if (!FFileHelper::LoadFileToArray(Bytes, *File) || Bytes.Num() < 128 || FMemory::Memcmp(Bytes.GetData(), "DDS ", 4) != 0)
		{
			return nullptr;
		}
		auto U32 = [&Bytes](int32 At) { uint32 V; FMemory::Memcpy(&V, Bytes.GetData() + At, 4); return V; };
		const int32 Height = int32(U32(12)), Width = int32(U32(16));
		const uint32 FourCC = U32(84);
		int32 Data = 128;
		EPixelFormat Format = PF_Unknown;
		if (FourCC == 0x31545844) { Format = PF_DXT1; }          // "DXT1"
		else if (FourCC == 0x35545844) { Format = PF_DXT5; }     // "DXT5"
		else if (FourCC == 0x30315844 && Bytes.Num() >= 148)     // "DX10"
		{
			Data = 148;
			switch (U32(128))
			{
			case 98: case 99: Format = PF_BC7; break;
			case 80: Format = PF_BC4; break;
			case 83: Format = PF_BC5; break;
			default: break;
			}
		}
		if (Format == PF_Unknown || Width <= 0 || Height <= 0 || Width > 16384 || Height > 16384)
		{
			return nullptr;
		}
		const int64 Size = int64((Width + 3) / 4) * ((Height + 3) / 4) * GPixelFormats[Format].BlockBytes;
		if (Data + Size > Bytes.Num())
		{
			return nullptr;
		}
		UTexture2D* Texture = UTexture2D::CreateTransient(Width, Height, Format, NAME_None, TConstArrayView64<uint8>(Bytes.GetData() + Data, Size));
		if (Texture)
		{
			Texture->UpdateResource();
		}
		return Texture;
	}
}

FKspHudAssets::FKspHudAssets(const FString& InRoot)
	: Root(InRoot)
	, Style(MakeShared<FSlateStyleSet>(StyleName))
{
	Markers.SetNum(KspMarker::Count);
	if (Root.IsEmpty() || !FPaths::DirectoryExists(Root))
	{
		Miss(FString::Printf(TEXT("the extraction directory '%s' (run ue5/Tools/extract_game_assets.py): no KSP fonts, sprites or navball"), *Root));
	}
	else
	{
		LoadFonts();
		LoadFlightHud();
	}
	// one HUD at a time per process, but tests create several in a row
	FSlateStyleRegistry::UnRegisterSlateStyle(StyleName);
	Style->Set("Ksp.Font", Font(10.0f));
	FSlateStyleRegistry::RegisterSlateStyle(*Style);
}

FKspHudAssets::~FKspHudAssets()
{
	if (FSlateStyleRegistry::FindSlateStyle(StyleName) == &Style.Get())
	{
		FSlateStyleRegistry::UnRegisterSlateStyle(StyleName);
	}
}

void FKspHudAssets::Miss(const FString& What)
{
	MissingList.Add(What);
	UE_LOG(LogKspUi, Display, TEXT("HUD art missing: %s"), *What);
}

TSharedPtr<FJsonObject> FKspHudAssets::LoadJson(const FString& Relative) const
{
	FString Text;
	TSharedPtr<FJsonObject> Object;
	if (FFileHelper::LoadFileToString(Text, *FPaths::Combine(Root, Relative)))
	{
		FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Object);
	}
	return Object;
}

FSlateFontInfo FKspHudAssets::Font(float Size, bool bBold) const
{
	const FString& File = bBold && !BoldFontFile.IsEmpty() ? BoldFontFile : FontFile;
	return File.IsEmpty() ? FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", int32(Size)) : FSlateFontInfo(File, Size);
}

void FKspHudAssets::LoadFonts()
{
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *FPaths::Combine(Root, TEXT("fonts"), TEXT("*.ttf")), true, false);
	Files.Sort();
	// fonts/<file>_<pathID>_<name>.ttf: KSP's UI font is the Calibri family
	for (const FString& File : Files)
	{
		if (!File.Contains(TEXT("calibri")))
		{
			continue;
		}
		const FString Full = FPaths::Combine(Root, TEXT("fonts"), File);
		const bool bBold = File.Contains(TEXT("bold")) || File.EndsWith(TEXT("calibrib.ttf"));
		const bool bItalic = File.Contains(TEXT("italic")) || File.EndsWith(TEXT("calibrii.ttf")) || File.EndsWith(TEXT("calibriz.ttf"));
		FString& Slot = bBold ? BoldFontFile : FontFile;
		if (!bItalic && Slot.IsEmpty())
		{
			Slot = Full;
		}
	}
	if (FontFile.IsEmpty())
	{
		Miss(TEXT("fonts/*Calibri*.ttf: the engine's font is used"));
	}
}

const FSlateBrush* FKspHudAssets::Texture(const FString& Relative)
{
	if (const TUniquePtr<FSlateBrush>* Found = Brushes.Find(Relative))
	{
		return Found->Get();
	}
	const FString File = FPaths::Combine(Root, Relative);
	UTexture2D* Loaded = Relative.EndsWith(TEXT(".dds")) ? LoadDds(File)
		: (FPaths::FileExists(File) ? FImageUtils::ImportFileAsTexture2D(File) : nullptr);
	TUniquePtr<FSlateBrush>& Slot = Brushes.Add(Relative);
	if (!Loaded)
	{
		Miss(FString::Printf(TEXT("texture %s"), *Relative));
		return nullptr;
	}
	Textures.Add(Loaded);
	Slot = MakeUnique<FSlateBrush>();
	Slot->SetResourceObject(Loaded);
	Slot->ImageSize = FVector2D(Loaded->GetSizeX(), Loaded->GetSizeY());
	Slot->DrawAs = ESlateBrushDrawType::Image;
	return Slot.Get();
}

TUniquePtr<FKspHudMesh> FKspHudAssets::LoadNode(const FJsonObject& Node, const FString& What)
{
	const TArray<TSharedPtr<FJsonValue>>* Renderers = nullptr;
	if (!Node.TryGetArrayField(TEXT("renderers"), Renderers) || Renderers->IsEmpty())
	{
		return nullptr;
	}
	const TSharedPtr<FJsonObject> Renderer = (*Renderers)[0]->AsObject();
	FString MeshFile;
	if (!Renderer->TryGetStringField(TEXT("mesh"), MeshFile))
	{
		return nullptr;
	}
	const TSharedPtr<FJsonObject> Description = LoadJson(MeshFile);
	TArray<uint8> Blob;
	if (!Description || !FFileHelper::LoadFileToArray(Blob, *FPaths::Combine(Root, FPaths::GetPath(MeshFile), Description->GetStringField(TEXT("binary")))))
	{
		Miss(FString::Printf(TEXT("%s: mesh %s"), *What, *MeshFile));
		return nullptr;
	}
	TUniquePtr<FKspHudMesh> Mesh = MakeUnique<FKspHudMesh>();
	const int32 Vertices = Description->GetIntegerField(TEXT("vertexCount"));
	const int32 IndexCount = Description->GetIntegerField(TEXT("indexCount"));
	const int64 IndexOffset = int64(Description->GetNumberField(TEXT("indexOffset")));
	const TSharedPtr<FJsonObject> Arrays = Description->GetObjectField(TEXT("arrays"));
	const TSharedPtr<FJsonObject>* Positions = nullptr;
	const TSharedPtr<FJsonObject>* Uv = nullptr;
	Arrays->TryGetObjectField(TEXT("position"), Positions);
	Arrays->TryGetObjectField(TEXT("uv0"), Uv);
	const int64 PositionOffset = Positions ? int64((*Positions)->GetNumberField(TEXT("offset"))) : -1;
	const int64 UvOffset = Uv ? int64((*Uv)->GetNumberField(TEXT("offset"))) : -1;
	if (Vertices <= 0 || PositionOffset < 0 || PositionOffset + 12ll * Vertices > Blob.Num() || IndexOffset + 4ll * IndexCount > Blob.Num())
	{
		Miss(FString::Printf(TEXT("%s: mesh %s is not readable"), *What, *MeshFile));
		return nullptr;
	}
	Mesh->Positions.SetNumUninitialized(Vertices);
	FMemory::Memcpy(Mesh->Positions.GetData(), Blob.GetData() + PositionOffset, 12ll * Vertices);
	Mesh->Uv.SetNumZeroed(Vertices);
	if (UvOffset >= 0 && UvOffset + 8ll * Vertices <= Blob.Num())
	{
		FMemory::Memcpy(Mesh->Uv.GetData(), Blob.GetData() + UvOffset, 8ll * Vertices);
	}
	Mesh->Indices.SetNumUninitialized(IndexCount);
	FMemory::Memcpy(Mesh->Indices.GetData(), Blob.GetData() + IndexOffset, 4ll * IndexCount);
	for (uint32 Index : Mesh->Indices)
	{
		if (Index >= uint32(Vertices))
		{
			Miss(FString::Printf(TEXT("%s: mesh %s has an index out of range"), *What, *MeshFile));
			return nullptr;
		}
	}
	const TArray<TSharedPtr<FJsonValue>>* Scale = nullptr;
	if (Node.TryGetArrayField(TEXT("scale"), Scale) && Scale->Num() == 3)
	{
		Mesh->Scale = FVector3f(float((*Scale)[0]->AsNumber()), float((*Scale)[1]->AsNumber()), float((*Scale)[2]->AsNumber()));
	}
	const TArray<TSharedPtr<FJsonValue>>* Materials = nullptr;
	FString MaterialFile;
	if (Renderer->TryGetArrayField(TEXT("materials"), Materials) && !Materials->IsEmpty() && (*Materials)[0]->TryGetString(MaterialFile))
	{
		const TSharedPtr<FJsonObject> Material = LoadJson(MaterialFile);
		const TSharedPtr<FJsonObject>* Slots = nullptr;
		if (Material && Material->TryGetObjectField(TEXT("textures"), Slots))
		{
			for (const TCHAR* Property : { TEXT("_MainTexture"), TEXT("_MainTex") })
			{
				const TSharedPtr<FJsonObject>* Slot = nullptr;
				FString TextureFile;
				if (!Mesh->Texture && (*Slots)->TryGetObjectField(Property, Slot) && (*Slot)->TryGetStringField(TEXT("texture"), TextureFile))
				{
					Mesh->Texture = Texture(TextureFile);
					const TArray<TSharedPtr<FJsonValue>>& Tiling = (*Slot)->GetArrayField(TEXT("scale"));
					const TArray<TSharedPtr<FJsonValue>>& Offset = (*Slot)->GetArrayField(TEXT("offset"));
					if (Tiling.Num() == 2 && Offset.Num() == 2)
					{
						Mesh->UvScale = FVector2f(float(Tiling[0]->AsNumber()), float(Tiling[1]->AsNumber()));
						Mesh->UvOffset = FVector2f(float(Offset[0]->AsNumber()), float(Offset[1]->AsNumber()));
					}
				}
			}
		}
	}
	return Mesh;
}

void FKspHudAssets::LoadFlightHud()
{
	const TSharedPtr<FJsonObject> Doc = LoadJson(TEXT("ui/flight_hud.json"));
	if (!Doc)
	{
		Miss(TEXT("ui/flight_hud.json: no sprites and no navball"));
		return;
	}
	const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
	if (Doc->TryGetArrayField(TEXT("sprites"), List))
	{
		for (const TSharedPtr<FJsonValue>& Value : *List)
		{
			const TSharedPtr<FJsonObject> Sprite = Value->AsObject();
			FString Name, File;
			const TArray<TSharedPtr<FJsonValue>>* Rect = nullptr;
			if (Sprite && Sprite->TryGetStringField(TEXT("name"), Name) && Sprite->TryGetStringField(TEXT("texture"), File) &&
				Sprite->TryGetArrayField(TEXT("textureRect"), Rect) && Rect->Num() == 4)
			{
				FKspHudSprite& Out = Sprites.Add(Name);
				Out.Atlas = nullptr;
				Out.Size = FVector2f(float((*Rect)[2]->AsNumber()), float((*Rect)[3]->AsNumber()));
				Out.Uv = FBox2f(FVector2f(float((*Rect)[0]->AsNumber()), float((*Rect)[1]->AsNumber())), Out.Size);   // pixels until a role uses it
				Out.Uv.Max += Out.Uv.Min;
			}
		}
	}
	// the sprites of the configured roles: only their atlases are loaded
	for (const TCHAR* Role : { TEXT("SpeedPanel"), TEXT("AltimeterPanel"), TEXT("VerticalSpeedPanel"), TEXT("ResourcePanel"), TEXT("StagingPanel"),
		TEXT("NavballFrame") })
	{
		FString Name;
		if (!GConfig->GetString(TEXT("KspHud.Sprites"), Role, Name, GGameIni) || Name.IsEmpty())
		{
			Miss(FString::Printf(TEXT("no sprite assigned to %s ([KspHud.Sprites] in DefaultGame.ini): untextured panel"), Role));
			continue;
		}
		const FKspHudSprite* Found = Sprites.Find(Name);
		FString File;
		for (const TSharedPtr<FJsonValue>& Value : Doc->GetArrayField(TEXT("sprites")))
		{
			if (Value->AsObject()->GetStringField(TEXT("name")) == Name)
			{
				Value->AsObject()->TryGetStringField(TEXT("texture"), File);
				break;
			}
		}
		const FSlateBrush* Atlas = Found && !File.IsEmpty() ? Texture(File) : nullptr;
		if (!Atlas)
		{
			Miss(FString::Printf(TEXT("sprite '%s' of %s"), *Name, Role));
			continue;
		}
		FKspHudSprite& Out = Roles.Add(Role, *Found);
		Out.Atlas = Atlas;
		Out.Uv.Min /= FVector2f(Atlas->ImageSize);
		Out.Uv.Max /= FVector2f(Atlas->ImageSize);
	}

	// The navball and its markers: the renderers of the NavBallController prefab tree. The sphere is the node whose material has the
	// largest main texture; the markers are the nodes named after NavBall's Transform fields.
	const TArray<TSharedPtr<FJsonValue>>* Tree = nullptr;
	if (!Doc->TryGetArrayField(TEXT("navBallControllerTree"), Tree))
	{
		Miss(TEXT("navBallControllerTree: no navball"));
		return;
	}
	double Largest = 0.0;
	for (const TSharedPtr<FJsonValue>& Value : *Tree)
	{
		const TSharedPtr<FJsonObject> Node = Value->AsObject();
		const FString Name = Node->GetStringField(TEXT("name"));
		int32 Marker = 0;
		while (Marker < KspMarker::Count && !Name.Equals(MarkerNames[Marker], ESearchCase::IgnoreCase))
		{
			++Marker;
		}
		TUniquePtr<FKspHudMesh> Mesh = LoadNode(*Node, Name);
		if (!Mesh)
		{
			continue;
		}
		if (Marker < KspMarker::Count)
		{
			Markers[Marker] = MoveTemp(Mesh);
		}
		else if (Mesh->Texture && Mesh->Texture->ImageSize.X * Mesh->Texture->ImageSize.Y > Largest)
		{
			Largest = Mesh->Texture->ImageSize.X * Mesh->Texture->ImageSize.Y;
			NavballMesh = MoveTemp(Mesh);
			UE_LOG(LogKspUi, Display, TEXT("navball sphere: node '%s' of the NavBallController tree"), *Name);
		}
	}
	if (!NavballMesh)
	{
		Miss(TEXT("navball sphere mesh with a texture in the NavBallController tree"));
	}
	for (int32 I = 0; I < KspMarker::Count; ++I)
	{
		if (!Markers[I])
		{
			Miss(FString::Printf(TEXT("marker node %s in the NavBallController tree"), MarkerNames[I]));
		}
	}
}

const FKspHudSprite* FKspHudAssets::Sprite(const FString& Role) const
{
	return Roles.Find(Role);
}
