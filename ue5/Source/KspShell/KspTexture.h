#pragma once

#include "CoreMinimal.h"
#include "Engine/TextureDefines.h"
#include "PixelFormat.h"

class UTexture2D;

namespace KspTexture
{
	/**
	 * A transient texture from the data of its levels, largest first, as the format stores them. Null when level 0 has not the size the
	 * format needs. Every texture of the shell with more than one level is made here.
	 *
	 * The render thread reads the mip list (FTexturePlatformData::Mips) without a lock when it creates the resource, so the list has to
	 * be final before the resource is requested. UTexture2D::CreateTransient requests it at once when it is given pixel data: adding
	 * levels to the texture it then returns moves the list while the render thread reads it (WP-UE-13's crash).
	 */
	KSPSHELL_API UTexture2D* Create(int32 Width, int32 Height, EPixelFormat Format, TConstArrayView<TConstArrayView64<uint8>> Levels, bool bSrgb,
		TextureAddress AddressX, TextureAddress AddressY);

	/**
	 * An extracted texture file: DDS (DXT1, DXT5 or BC7, the levels as stored) or PNG (level 0). Rows are the file's, bottom first as
	 * Unity uploads them, so Unity's texture coordinates apply unchanged. Null when the file is missing or of another format.
	 */
	KSPSHELL_API UTexture2D* LoadFile(const FString& Path, bool bSrgb, TextureAddress AddressX, TextureAddress AddressY);
}
