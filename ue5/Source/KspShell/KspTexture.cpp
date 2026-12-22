#include "KspTexture.h"

#include "Engine/Texture2D.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Misc/FileHelper.h"
#include "Modules/ModuleManager.h"
#include "TextureResource.h"

UTexture2D* KspTexture::Create(int32 Width, int32 Height, EPixelFormat Format, TConstArrayView<TConstArrayView64<uint8>> Levels, bool bSrgb,
	TextureAddress AddressX, TextureAddress AddressY)
{
	// no pixel data here: with it the engine would request the render resource before the other levels are there
	UTexture2D* Texture = Levels.IsEmpty() ? nullptr : UTexture2D::CreateTransient(Width, Height, Format);
	if (!Texture || Texture->GetPlatformData()->Mips[0].BulkData.GetBulkDataSize() != Levels[0].Num())
	{
		return nullptr;
	}
	TIndirectArray<FTexture2DMipMap>& Mips = Texture->GetPlatformData()->Mips;
	for (int32 Level = 0; Level < Levels.Num(); ++Level)
	{
		if (Level > 0)
		{
			Mips.Add(new FTexture2DMipMap(FMath::Max(1, Width >> Level), FMath::Max(1, Height >> Level), 1));
		}
		FByteBulkData& Bulk = Mips[Level].BulkData;
		Bulk.Lock(LOCK_READ_WRITE);
		FMemory::Memcpy(Bulk.Realloc(Levels[Level].Num()), Levels[Level].GetData(), Levels[Level].Num());
		Bulk.Unlock();
	}
	Texture->SRGB = bSrgb;
	Texture->AddressX = AddressX;
	Texture->AddressY = AddressY;
	Texture->NeverStream = true;   // the levels exist in memory only
	Texture->UpdateResource();     // the only request; nothing of the platform data changes after it
	return Texture;
}

UTexture2D* KspTexture::LoadFile(const FString& Path, bool bSrgb, TextureAddress AddressX, TextureAddress AddressY)
{
	TArray64<uint8> Data;
	if (!FFileHelper::LoadFileToArray(Data, *Path, FILEREAD_Silent))
	{
		return nullptr;
	}
	if (Path.EndsWith(TEXT(".png")))
	{
		IImageWrapperModule& Module = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
		const TSharedPtr<IImageWrapper> Png = Module.CreateImageWrapper(EImageFormat::PNG);
		TArray<uint8> Bgra;
		if (!Png || !Png->SetCompressed(Data.GetData(), Data.Num()) || !Png->GetRaw(ERGBFormat::BGRA, 8, Bgra))
		{
			return nullptr;
		}
		const TConstArrayView64<uint8> Level0(Bgra.GetData(), Bgra.Num());
		return Create(Png->GetWidth(), Png->GetHeight(), PF_B8G8R8A8, MakeArrayView(&Level0, 1), bSrgb, AddressX, AddressY);
	}
	auto Word = [&Data](int64 At) { uint32 V; FMemory::Memcpy(&V, Data.GetData() + At, 4); return V; };
	if (Data.Num() < 148 || Word(0) != 0x20534444u /* "DDS " */)
	{
		return nullptr;
	}
	const int32 Height = int32(Word(12)), Width = int32(Word(16)), MipCount = FMath::Max(1, int32(Word(28)));
	const uint32 FourCc = Word(84);
	EPixelFormat Format = PF_Unknown;
	int64 Offset = 128;
	int32 BlockBytes = 16;
	if (FourCc == 0x31545844u /* DXT1 */)
	{
		Format = PF_DXT1;
		BlockBytes = 8;
	}
	else if (FourCc == 0x35545844u /* DXT5 */)
	{
		Format = PF_DXT5;
	}
	else if (FourCc == 0x30315844u /* DX10 */ && (Word(128) == 98u || Word(128) == 99u))
	{
		Format = PF_BC7;
		Offset = 148;
	}
	if (Format == PF_Unknown || Width <= 0 || Height <= 0)
	{
		return nullptr;
	}
	TArray<TConstArrayView64<uint8>> Levels;
	for (int32 Level = 0; Level < MipCount; ++Level)
	{
		const int64 Size = int64(FMath::DivideAndRoundUp(FMath::Max(1, Width >> Level), 4)) * FMath::DivideAndRoundUp(FMath::Max(1, Height >> Level), 4) * BlockBytes;
		if (Offset + Size > Data.Num())
		{
			break;
		}
		Levels.Emplace(Data.GetData() + Offset, Size);
		Offset += Size;
	}
	return Create(Width, Height, Format, Levels, bSrgb, AddressX, AddressY);
}
