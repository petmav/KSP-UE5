#pragma once

#include "CoreMinimal.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "RHICommandList.h"
#include "RenderingThread.h"

/**
 * A game world ticked by a test, without game instance or game mode (the project's default game mode is the scale spike's).
 * Each Tick advances GFrameCounter as the engine loop would: a tick function runs once per engine frame. It also ends a render frame, and
 * the end of the world ends enough of them to give its memory back (EndRenderFrames): otherwise a run of the whole suite holds every scene
 * its tests have closed, over 30 GB.
 */
struct FKspTestWorld
{
	UWorld* World = nullptr;
	const uint64 SavedFrameCounter = GFrameCounter;

	FKspTestWorld()
	{
		World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("KspTestWorld"));
		World->AddToRoot();
		World->SetShouldTick(false);
		GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
		World->InitializeActorsForPlay(FURL());
		World->BeginPlay();
	}

	~FKspTestWorld()
	{
		World->BeginTearingDown();
		World->RemoveFromRoot();
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
		GFrameCounter = SavedFrameCounter;
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		EndRenderFrames();
	}

	void Tick(float DeltaSeconds)
	{
		World->Tick(LEVELTICK_All, DeltaSeconds);
		++GFrameCounter;
		ENQUEUE_RENDER_COMMAND(KspTestEndFrame)([](FRHICommandListImmediate& RHICmdList) { RHICmdList.EndFrame(); });
	}

	/**
	 * Ends render frames as the engine's loop does (FEngineLoop::Tick). A test holds that loop, and D3D12 gives freed memory back only at the
	 * end of a frame, when it was not used for 20 of them (FD3D12DynamicRHI::RHIEndFrame).
	 */
	static void EndRenderFrames(int32 Count = 25)
	{
		for (int32 I = 0; I < Count; ++I)
		{
			ENQUEUE_RENDER_COMMAND(KspTestEndFrame)([](FRHICommandListImmediate& RHICmdList) { RHICmdList.EndFrame(); });
			FlushRenderingCommands();
		}
	}
};
