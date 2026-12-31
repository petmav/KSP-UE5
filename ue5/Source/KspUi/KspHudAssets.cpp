#include "KspHudAssets.h"
#include "KspStyle.h"

#include "Fonts/CompositeFont.h"
#include "Dom/JsonObject.h"
#include "Engine/Texture2D.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "KspUiLog.h"
#include "KspView.h"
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

	/** The marker materials of the NavBallController, in KSPCORE_MARKER_* order (NavBall.cs:11-25 names the objects the same way). */
	const TCHAR* const MarkerMaterials[KspMarker::Count] = { TEXT("NavBallVectorPrograde"), TEXT("NavBallVectorRetrograde"),
		TEXT("NavBallVectorNormal"), TEXT("NavBallVectorAntiNormal"), TEXT("NavBallVectorRadialIn"), TEXT("NavBallVectorRadialOut"),
		TEXT("NavBallVectorProgradeWaypoint"), TEXT("NavBallVectorRetrogradeWaypoint") };

	/** The entry of a list of ui/flight_hud.json with this name; the one used by Root when there are several. */
	TSharedPtr<FJsonObject> Named(const FJsonObject& Doc, const TCHAR* List, const FString& Name, const TCHAR* Root, const FString& Atlas = FString())
	{
		TSharedPtr<FJsonObject> Found;
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (Doc.TryGetArrayField(List, Values))
		{
			for (const TSharedPtr<FJsonValue>& Value : *Values)
			{
				const TSharedPtr<FJsonObject> Entry = Value->AsObject();
				FString EntryName;
				if (!Entry || !Entry->TryGetStringField(TEXT("name"), EntryName) || EntryName != Name)
				{
					continue;
				}
				// two atlases may hold sprites of one name (the clock mode button's and the alarm button's)
				FString Texture;
				if (!Atlas.IsEmpty() && !(Entry->TryGetStringField(TEXT("texture"), Texture) && Texture.EndsWith(Atlas)))
				{
					continue;
				}
				Found = Entry;
				const TArray<TSharedPtr<FJsonValue>>* UsedBy = nullptr;
				if (Entry->TryGetArrayField(TEXT("usedBy"), UsedBy) &&
					UsedBy->ContainsByPredicate([Root](const TSharedPtr<FJsonValue>& U) { return U->AsString() == Root; }))
				{
					break;
				}
			}
		}
		return Found;
	}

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
	// every screen makes one of these from its extraction before it builds its widgets: the window style comes from the same place
	KspStyle::Load(Root);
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
	return File.IsEmpty() ? FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", int32(Size)) : FSlateFontInfo(
		MakeShared<FStandaloneCompositeFont>(NAME_None, File, EFontHinting::Default, EFontLoadingPolicy::LazyLoad), Size);
}

void FKspHudAssets::LoadFonts()
{
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *FPaths::Combine(Root, TEXT("fonts"), TEXT("*.ttf")), true, false);
	Files.Sort();
	// fonts/<file>_<pathID>_<name>.ttf: KSP's UI font is Calibri, regular and bold (calibril is the light face)
	for (const FString& File : Files)
	{
		if (File.EndsWith(TEXT("_calibri.ttf")))
		{
			FontFile = FPaths::Combine(Root, TEXT("fonts"), File);
		}
		else if (File.EndsWith(TEXT("_calibrib.ttf")))
		{
			BoldFontFile = FPaths::Combine(Root, TEXT("fonts"), File);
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

TUniquePtr<FKspHudMesh> FKspHudAssets::LoadMesh(const FString& Relative)
{
	const TSharedPtr<FJsonObject> Description = LoadJson(Relative);
	TArray<uint8> Blob;
	if (!Description || !FFileHelper::LoadFileToArray(Blob, *FPaths::Combine(Root, FPaths::GetPath(Relative), Description->GetStringField(TEXT("binary")))))
	{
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
			return nullptr;
		}
	}
	return Mesh;
}

FKspHudSprite FKspHudAssets::LoadMaterial(const FString& Name)
{
	FKspHudSprite Out;
	const TSharedPtr<FJsonObject> Entry = Hud ? Named(*Hud, TEXT("materials"), Name, TEXT("NavBallController")) : nullptr;
	const TSharedPtr<FJsonObject> Material = Entry ? LoadJson(Entry->GetStringField(TEXT("file"))) : nullptr;
	const TSharedPtr<FJsonObject>* Slots = nullptr;
	const TSharedPtr<FJsonObject>* Slot = nullptr;
	FString File;
	if (Material && Material->TryGetObjectField(TEXT("textures"), Slots) && (*Slots)->TryGetObjectField(TEXT("_MainTexture"), Slot) &&
		(*Slot)->TryGetStringField(TEXT("texture"), File))
	{
		Out.Texture = Texture(File);
		const TArray<TSharedPtr<FJsonValue>>& Tiling = (*Slot)->GetArrayField(TEXT("scale"));
		const TArray<TSharedPtr<FJsonValue>>& Offset = (*Slot)->GetArrayField(TEXT("offset"));
		if (Out.Texture && Tiling.Num() == 2 && Offset.Num() == 2)
		{
			Out.Uv.Min = FVector2f(float(Offset[0]->AsNumber()), float(Offset[1]->AsNumber()));
			Out.Uv.Max = Out.Uv.Min + FVector2f(float(Tiling[0]->AsNumber()), float(Tiling[1]->AsNumber()));
			Out.Size = (Out.Uv.Max - Out.Uv.Min) * FVector2f(Out.Texture->ImageSize);
		}
	}
	if (!Out.Texture)
	{
		Miss(FString::Printf(TEXT("material %s"), *Name));
	}
	return Out;
}

void FKspHudAssets::LoadFlightHud()
{
	Hud = LoadJson(TEXT("ui/flight_hud.json"));
	if (!Hud)
	{
		Miss(TEXT("ui/flight_hud.json: no sprites and no navball"));
		return;
	}
	const TSharedPtr<FJsonObject> Sphere = Named(*Hud, TEXT("meshes"), TEXT("Sphere01"), TEXT("NavBallController"));
	NavballMesh = Sphere ? LoadMesh(Sphere->GetStringField(TEXT("file"))) : nullptr;
	if (NavballMesh)
	{
		NavballMesh->Texture = LoadMaterial(TEXT("NavBall")).Texture;
	}
	else
	{
		Miss(TEXT("mesh Sphere01 of the NavBallController: no navball sphere"));
	}
	for (int32 I = 0; I < KspMarker::Count; ++I)
	{
		Markers[I] = LoadMaterial(MarkerMaterials[I]);
	}
	Maneuver = LoadMaterial(TEXT("NavBallVectorManeuver"));
	Arrow = LoadMaterial(TEXT("NavBallVectorManeuverArrow"));
}

const FKspHudSprite* FKspHudAssets::StageIcon(const FString& Name)
{
	if (const TUniquePtr<FKspHudSprite>* Found = StageIcons.Find(Name))
	{
		return Found->Get();
	}
	TUniquePtr<FKspHudSprite>& Slot = StageIcons.Add(Name);
	// DefaultIcons (DefaultIcons.cs): the atlas cell is the value - 1, CUSTOM = 0 has none (its texture comes from the part)
	static const TCHAR* const Icons[] = { TEXT("CUSTOM"), TEXT("MYSTERY_PART"), TEXT("LIQUID_ENGINE"), TEXT("SOLID_BOOSTER"), TEXT("COMMAND_POD"),
		TEXT("DECOUPLER_VERT"), TEXT("DECOUPLER_HOR"), TEXT("FUEL_TANK"), TEXT("PARACHUTES"), TEXT("WINGLETS"), TEXT("SAS"), TEXT("STRUT"),
		TEXT("STRUT_CONNECTOR"), TEXT("ADV_SAS"), TEXT("RCS_TANK"), TEXT("RCS_MODULE"), TEXT("FUEL_LINE"), TEXT("LANDING_LEG"), TEXT("REACTION_WHEEL"),
		TEXT("WHEEL"), TEXT("LANDING_GEAR"), TEXT("PROBE"), TEXT("SCIENCE_GENERIC") };
	int32 Value = INDEX_NONE;
	for (int32 I = 1; I < UE_ARRAY_COUNT(Icons); ++I)
	{
		if (Name == Icons[I])
		{
			Value = I;
		}
	}
	const TSharedPtr<FJsonObject> Entry = Hud ? Named(*Hud, TEXT("textures"), TEXT("StageIconMapDefault"), TEXT("Flight")) : nullptr;
	const FSlateBrush* Atlas = Value != INDEX_NONE && Entry ? Texture(Entry->GetStringField(TEXT("file"))) : nullptr;
	if (!Atlas)
	{
		return nullptr;
	}
	// StageIcon.SetIcon (KSP/UI/Screens/StageIcon.cs:645): cells of defaultIconSize = 64 pixels, v = 1 at the top row
	const int32 Cells = int32(Atlas->ImageSize.X) / 64;
	const int32 X = (Value - 1) % Cells, Y = (Value - 1) / Cells;
	Slot = MakeUnique<FKspHudSprite>();
	Slot->Texture = Atlas;
	Slot->Uv.Min = FVector2f(float(X) / float(Cells), 1.0f - float(Y + 1) / float(Cells));
	Slot->Uv.Max = Slot->Uv.Min + FVector2f(1.0f / float(Cells), 1.0f / float(Cells));
	Slot->Size = FVector2f(64.0f, 64.0f);
	return Slot.Get();
}

const FKspHudSprite* FKspHudAssets::Sprite(const FString& Name)
{
	if (const TUniquePtr<FKspHudSprite>* Found = Sprites.Find(Name))
	{
		return Found->Get();
	}
	TUniquePtr<FKspHudSprite>& Slot = Sprites.Add(Name);
	// a waypoint's icon (FinePrint/WaypointManager.cs:56-72: a texture of Squad/Contracts/Icons by name), extracted as a whole picture
	// (ue5/Tools/extract_waypoint_icons.py); the game's DDS files are stored bottom row first
	if (Name.StartsWith(TEXT("waypoints/")))
	{
		const bool bDds = FPaths::FileExists(FPaths::Combine(Root, TEXT("ui"), Name + TEXT(".dds")));
		const FSlateBrush* Whole = Texture(FPaths::Combine(TEXT("ui"), Name + (bDds ? TEXT(".dds") : TEXT(".png"))));
		if (Whole)
		{
			Slot = MakeUnique<FKspHudSprite>();
			Slot->Texture = Whole;
			Slot->Size = Slot->Cell = FVector2f(Whole->ImageSize);
			if (bDds)
			{
				Slot->Uv = FBox2f(FVector2f(0.0f, 1.0f), FVector2f(1.0f, 0.0f));
			}
		}
		return Slot.Get();
	}
	// "sprite@atlas": the sprite of that name whose texture file ends in _atlas.png
	FString Plain = Name, Atlas;
	if (Name.Split(TEXT("@"), &Plain, &Atlas))
	{
		Atlas = TEXT("_") + Atlas + TEXT(".png");
	}
	const TSharedPtr<FJsonObject> Entry = Hud ? Named(*Hud, TEXT("sprites"), Plain, TEXT("Flight"), Atlas) : nullptr;
	FString File;
	const TArray<TSharedPtr<FJsonValue>>* Rect = nullptr;
	const FSlateBrush* Brush = Entry && Entry->TryGetStringField(TEXT("texture"), File) && Entry->TryGetArrayField(TEXT("textureRect"), Rect) &&
		Rect->Num() == 4 ? Texture(File) : nullptr;
	if (!Brush)
	{
		if (Hud)
		{
			Miss(FString::Printf(TEXT("sprite %s"), *Name));
		}
		return nullptr;
	}
	Slot = MakeUnique<FKspHudSprite>();
	Slot->Texture = Brush;
	Slot->Size = FVector2f(float((*Rect)[2]->AsNumber()), float((*Rect)[3]->AsNumber()));
	Slot->Uv.Min = FVector2f(float((*Rect)[0]->AsNumber()), float((*Rect)[1]->AsNumber()));
	Slot->Uv.Max = Slot->Uv.Min + Slot->Size;
	Slot->Uv.Min /= FVector2f(Brush->ImageSize);
	Slot->Uv.Max /= FVector2f(Brush->ImageSize);
	Slot->Cell = Slot->Size;
	const TArray<TSharedPtr<FJsonValue>>* Whole = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* Offset = nullptr;
	if (Entry->TryGetArrayField(TEXT("rect"), Whole) && Whole->Num() == 4 && Entry->TryGetArrayField(TEXT("textureRectOffset"), Offset) && Offset->Num() == 2)
	{
		Slot->Cell = FVector2f(float((*Whole)[2]->AsNumber()), float((*Whole)[3]->AsNumber()));
		// Unity counts from the bottom
		Slot->Trim = FVector2f(float((*Offset)[0]->AsNumber()), Slot->Cell.Y - float((*Offset)[1]->AsNumber()) - Slot->Size.Y);
	}
	return Slot.Get();
}
