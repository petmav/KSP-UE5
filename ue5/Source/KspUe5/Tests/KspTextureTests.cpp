// Automation tests of the textures the shell makes at run time (KspTexture.h). They read the extraction ue5/GameAssets/textures and need
// a renderer: Scripts\test.ps1 -Filter KspUe5.Textures -Render
//
// The render thread reads a texture's mip list (FTexturePlatformData::Mips) when it creates the resource. A loader that adds levels
// after the resource was requested changes that list under it: the render thread then takes the size of level 0 from freed memory.
#include "CoreMinimal.h"
#include "Engine/Texture2D.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "KspSkyAssets.h"
#include "KspTestPaths.h"
#include "KspTexture.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "RenderingThread.h"
#include "TextureResource.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

#include <atomic>

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	struct FKspDds
	{
		/** Relative to the extraction's root. */
		FString File;
		int32 Width = 0, Height = 0, Mips = 0;
	};

	FString ExtractionRoot()
	{
		return FPaths::Combine(KspTestPaths::RepoRoot(), TEXT("ue5"), TEXT("GameAssets"));
	}

	/** The extraction's block compressed textures with a mip chain, sorted by name. */
	TArray<FKspDds> MipmappedTextures(int32 MaxSize)
	{
		const FString Root = ExtractionRoot();
		TArray<FString> Files;
		IFileManager::Get().FindFilesRecursive(Files, *FPaths::Combine(Root, TEXT("textures")), TEXT("*.dds"), true, false);
		Files.Sort();
		TArray<FKspDds> Out;
		for (const FString& File : Files)
		{
			uint32 Header[32] = {};
			const TUniquePtr<FArchive> In(IFileManager::Get().CreateFileReader(*File));
			if (!In || In->TotalSize() < int64(sizeof(Header)))
			{
				continue;
			}
			In->Serialize(Header, sizeof(Header));
			FKspDds Dds;
			Dds.File = File;
			FPaths::MakePathRelativeTo(Dds.File, *(Root + TEXT("/")));
			Dds.Height = int32(Header[3]);
			Dds.Width = int32(Header[4]);
			Dds.Mips = int32(Header[7]);
			// the mip list outgrows its first allocation (four entries) at the fifth level
			if (Dds.Mips >= 5 && FMath::Max(Dds.Width, Dds.Height) <= MaxSize)
			{
				Out.Add(Dds);
			}
		}
		return Out;
	}

	bool HasRenderThread(FAutomationTestBase& Test)
	{
		if (FApp::CanEverRender() && GIsThreadedRendering)
		{
			return true;
		}
		Test.AddInfo(TEXT("skipped: no render thread (-nullrhi). Run Scripts\\test.ps1 -Filter KspUe5.Textures -Render"));
		return false;
	}

	/** After a flush: the RHI texture has the file's size and every level of it. */
	bool IsComplete(const UTexture2D* Texture, const FKspDds& Dds)
	{
		const FTextureResource* Resource = Texture ? Texture->GetResource() : nullptr;
		FRHITexture* Rhi = Resource ? Resource->TextureRHI.GetReference() : nullptr;
		return Rhi && Rhi->GetDesc().Extent == FIntPoint(Dds.Width, Dds.Height) && int32(Rhi->GetDesc().NumMips) == Dds.Mips;
	}
}

// The loader requests a texture's render resource once, when the mip list is final. While the render thread is held, a loader that has
// already requested it and wants to replace it has to wait for the render thread, so it cannot return before the hold ends by itself.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspTextureOwnershipTest, "KspUe5.Textures.Ownership",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspTextureOwnershipTest::RunTest(const FString& Parameters)
{
	if (!HasRenderThread(*this))
	{
		return true;
	}
	const TArray<FKspDds> Files = MipmappedTextures(1024);
	if (!TestTrue(TEXT("mipmapped textures in the extraction"), Files.Num() >= 4))
	{
		return false;
	}
	TStrongObjectPtr<UKspSkyAssets> Assets(NewObject<UKspSkyAssets>());
	Assets->SetRoot(ExtractionRoot());
	for (int32 I = 0; I < 4; ++I)
	{
		const FKspDds& Dds = Files[I * (Files.Num() - 1) / 3];
		FEvent* Release = FPlatformProcess::GetSynchEventFromPool(true);
		std::atomic<bool> bReleased{ false };
		FlushRenderingCommands();
		ENQUEUE_RENDER_COMMAND(KspHoldRenderThread)([Release, &bReleased](FRHICommandListImmediate&)
		{
			bReleased = Release->Wait(2000);
		});
		const UTexture2D* Texture = Assets->Texture(Dds.File, true, true);
		Release->Trigger();
		FlushRenderingCommands();
		FPlatformProcess::ReturnSynchEventToPool(Release);
		TestTrue(FString::Printf(TEXT("%s (%d x %d, %d levels): loaded without waiting for the render thread"), *Dds.File, Dds.Width, Dds.Height, Dds.Mips), bReleased.load());
		TestTrue(FString::Printf(TEXT("%s: complete on the render thread"), *Dds.File), IsComplete(Texture, Dds));
	}
	return true;
}

// KspTexture::Create, which the sky, scenery and part loaders share, from data made here: every level arrives, sizes are checked, and the
// texture is requested once (the render thread is held as above). Raw pixels as the parts' MBM / PNG path gives them, and a DXT1 chain.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspTextureCreateTest, "KspUe5.Textures.Create",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspTextureCreateTest::RunTest(const FString& Parameters)
{
	auto Make = [](EPixelFormat Format, int32 Width, int32 Height, int32 Levels, TArray<TArray64<uint8>>& Data, int32 Missing)
	{
		TArray<TConstArrayView64<uint8>> Views;
		Data.SetNum(Levels);
		for (int32 L = 0; L < Levels; ++L)
		{
			const FPixelFormatInfo& Info = GPixelFormats[Format];
			const int64 Blocks = int64(FMath::DivideAndRoundUp(FMath::Max(1, Width >> L), Info.BlockSizeX)) * FMath::DivideAndRoundUp(FMath::Max(1, Height >> L), Info.BlockSizeY);
			Data[L].Init(uint8(0x11 * (L + 1)), Blocks * Info.BlockBytes - (L == 0 ? Missing : 0));
			Views.Emplace(Data[L].GetData(), Data[L].Num());
		}
		return KspTexture::Create(Width, Height, Format, Views, false, TA_Clamp, TA_Wrap);
	};
	for (const FKspDds& Case : { FKspDds{ TEXT("BGRA8, one level"), 60, 20, 1 }, FKspDds{ TEXT("BGRA8, chain"), 64, 16, 7 }, FKspDds{ TEXT("DXT1, chain"), 256, 64, 9 } })
	{
		const EPixelFormat Format = Case.File.StartsWith(TEXT("DXT1")) ? PF_DXT1 : PF_B8G8R8A8;
		TArray<TArray64<uint8>> Data;
		std::atomic<bool> bReleased{ true };
		FEvent* Release = nullptr;
		if (FApp::CanEverRender() && GIsThreadedRendering)
		{
			Release = FPlatformProcess::GetSynchEventFromPool(true);
			FlushRenderingCommands();
			ENQUEUE_RENDER_COMMAND(KspHoldRenderThread)([Release, &bReleased](FRHICommandListImmediate&)
			{
				bReleased = Release->Wait(2000);
			});
		}
		UTexture2D* Texture = Make(Format, Case.Width, Case.Height, Case.Mips, Data, 0);
		if (Release)
		{
			Release->Trigger();
			FlushRenderingCommands();
			FPlatformProcess::ReturnSynchEventToPool(Release);
			TestTrue(FString::Printf(TEXT("%s: made without waiting for the render thread"), *Case.File), bReleased.load());
			TestTrue(FString::Printf(TEXT("%s: complete on the render thread"), *Case.File), IsComplete(Texture, Case));
		}
		if (!TestNotNull(*Case.File, Texture))
		{
			continue;
		}
		TestEqual(TEXT("levels"), Texture->GetPlatformData()->Mips.Num(), Case.Mips);
		TestTrue(TEXT("address modes and colour space"), Texture->AddressX == TA_Clamp && Texture->AddressY == TA_Wrap && !Texture->SRGB);
		for (int32 L = 0; L < Case.Mips; ++L)
		{
			FTexture2DMipMap& Mip = Texture->GetPlatformData()->Mips[L];
			const void* Bytes = Mip.BulkData.LockReadOnly();
			const bool bSame = Mip.BulkData.GetBulkDataSize() == Data[L].Num() && FMemory::Memcmp(Bytes, Data[L].GetData(), Data[L].Num()) == 0;
			Mip.BulkData.Unlock();
			TestTrue(FString::Printf(TEXT("%s: level %d is what was given"), *Case.File, L), bSame);
			TestTrue(FString::Printf(TEXT("%s: size of level %d"), *Case.File, L), Mip.SizeX == FMath::Max(1, Case.Width >> L) && Mip.SizeY == FMath::Max(1, Case.Height >> L));
		}
	}
	TArray<TArray64<uint8>> Short;
	TestNull(TEXT("level 0 with a byte missing"), Make(PF_B8G8R8A8, 16, 16, 1, Short, 1));
	TestNull(TEXT("no levels"), KspTexture::Create(16, 16, PF_B8G8R8A8, {}, true, TA_Wrap, TA_Wrap));
	return true;
}

// Loads the same textures over and over while the render thread creates their resources, drops each set and collects it. -KspTextureRounds=N.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspTextureStressTest, "KspUe5.Textures.LoadStress",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspTextureStressTest::RunTest(const FString& Parameters)
{
	if (!HasRenderThread(*this))
	{
		return true;
	}
	int32 Rounds = 60;
	FParse::Value(FCommandLine::Get(), TEXT("KspTextureRounds="), Rounds);
	TArray<FKspDds> Files = MipmappedTextures(1024);
	Files.SetNum(FMath::Min(Files.Num(), 40));
	if (!TestTrue(TEXT("mipmapped textures in the extraction"), Files.Num() == 40))
	{
		return false;
	}
	int32 Loads = 0, Bad = 0;
	double Seconds = 0.0;
	for (int32 Round = 0; Round < Rounds; ++Round)
	{
		TStrongObjectPtr<UKspSkyAssets> Assets(NewObject<UKspSkyAssets>());
		Assets->SetRoot(ExtractionRoot());
		TArray<const UTexture2D*> Textures;
		const double T0 = FPlatformTime::Seconds();
		for (const FKspDds& Dds : Files)
		{
			Textures.Add(Assets->Texture(Dds.File, true, true));
			++Loads;
		}
		Seconds += FPlatformTime::Seconds() - T0;
		if (Round % 2 == 0)   // the other rounds are dropped while the render thread may still be creating them
		{
			FlushRenderingCommands();
			for (int32 I = 0; I < Files.Num(); ++I)
			{
				Bad += IsComplete(Textures[I], Files[I]) ? 0 : 1;
			}
		}
		Assets.Reset();
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		if (Round % 10 == 9)
		{
			UE_LOG(LogTemp, Display, TEXT("texture stress: %d loads"), Loads);
		}
	}
	FlushRenderingCommands();
	AddInfo(FString::Printf(TEXT("%d texture loads in %d rounds, %.3f ms each"), Loads, Rounds, 1000.0 * Seconds / FMath::Max(1, Loads)));
	TestEqual(TEXT("incomplete textures"), Bad, 0);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
