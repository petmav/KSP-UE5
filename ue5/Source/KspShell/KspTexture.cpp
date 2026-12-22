#include "KspTexture.h"

#include "Engine/Texture2D.h"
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
