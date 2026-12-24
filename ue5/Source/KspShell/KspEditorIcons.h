#pragma once

#include "CoreMinimal.h"
#include "Styling/SlateBrush.h"
#include "UObject/GCObject.h"

class AActor;
class ASceneCapture2D;
class UKspPartAssets;
class UTextureRenderTarget2D;
class UWorld;

/**
 * The part list's icons (WP-UE-41). KSP renders each part's icon prefab live with its own camera; the game ships no icon pictures.
 * Here each part's model is rendered once into a small render target, the first time the list shows it (a few per frame).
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
	/** Renders up to `Budget` queued icons. */
	void Tick(UWorld* World, UKspPartAssets& Assets, int32 Budget);

	int32 RenderedCount() const { return Rendered; }
	UTextureRenderTarget2D* Target(uint32 ModelId) const;

	virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
	virtual FString GetReferencerName() const override { return TEXT("FKspEditorIcons"); }

private:
	void Render(UWorld* World, UKspPartAssets& Assets, uint32 ModelId);

	struct FIcon
	{
		TObjectPtr<UTextureRenderTarget2D> Target;
		TSharedPtr<FSlateBrush> Brush;
		bool bDone = false;
	};
	TMap<uint32, FIcon> Icons;
	TArray<uint32> Queue;
	TWeakObjectPtr<ASceneCapture2D> Capture;
	int32 Rendered = 0;
};
