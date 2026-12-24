#pragma once

#include "CoreMinimal.h"
#include "Styling/SlateBrush.h"
#include "UObject/GCObject.h"

class AActor;
class ASceneCapture2D;
class UKspPartAssets;
class UTexture2D;
class UWorld;

/** What an icon's picture holds, for tests. */
struct FKspEditorIconStats
{
	/** Share of the picture the part covers, and the covered pixels' mean display brightness (0-1). */
	float Coverage = 0.0f, MeanBrightness = 0.0f;
	/** The largest alpha of the picture's border pixels. */
	uint8 BorderAlpha = 0;
};

/**
 * The part list's icons (WP-UE-41). KSP renders each part's icon prefab live with its own camera; the game ships no icon pictures.
 * Here each part's model is rendered once into a small picture, the first time the list shows it (a few per frame).
 * As the game draws its icons over the button's own background, the picture is transparent around the part. The part is shaded here from
 * its colour and normals (captured unlit), so an icon does not depend on the hall's lights, exposure or dithering.
 * Without a renderer there is no brush and the list shows the part's title.
 */
class KSPSHELL_API FKspEditorIcons : public FGCObject
{
public:
	static constexpr int32 Size = 128;

	~FKspEditorIcons() { Destroy(); }
	void Destroy();
	/** The icon of a model id; null while it is not rendered yet (it is then queued) or when the part draws nothing. */
	const FSlateBrush* Icon(uint32 ModelId);
	/** Renders up to `Budget` queued icons; none while shaders compile (the queue stays). */
	void Tick(UWorld* World, UKspPartAssets& Assets, int32 Budget);

	int32 RenderedCount() const { return Rendered; }
	/** Icons asked for and not rendered yet. */
	int32 Pending() const { return Queue.Num(); }
	/** The statistics of every rendered icon. */
	TArray<FKspEditorIconStats> Stats() const;

	virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
	virtual FString GetReferencerName() const override { return TEXT("FKspEditorIcons"); }

private:
	/** False: not rendered, to be tried again (its materials' shaders are not there yet, or the read back failed). */
	bool Render(UWorld* World, UKspPartAssets& Assets, uint32 ModelId);

	struct FIcon
	{
		TObjectPtr<UTexture2D> Picture;
		TSharedPtr<FSlateBrush> Brush;
		FKspEditorIconStats Stats;
		bool bDone = false;
		int32 FailedReads = 0;
	};
	TMap<uint32, FIcon> Icons;
	TArray<uint32> Queue;
	TWeakObjectPtr<ASceneCapture2D> Capture;
	int32 Rendered = 0;
};
