#pragma once

#include "CoreMinimal.h"
#include "KspEditor.h"
#include "UObject/GCObject.h"

class AActor;
class UKspSimSubsystem;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UMaterialParameterCollection;
class UProceduralMeshComponent;
class UStaticMesh;
class UStaticMeshComponent;

/** The view switches of the editor's marker buttons (EditorVesselOverlays). */
struct FKspEditorOverlays
{
	bool bCom = false, bCot = false, bCol = false;
};

/**
 * What the editor scene shows besides the parts (WP-UE-41): where the game's interiors are not extracted (FKspEditorHall, WP-UE-47)
 * a plain neutral hall and its light; always the attach node spheres, the offset / rotate handles where core picks them, the CoM /
 * CoT / CoL markers, and the look of the parts (highlight rim, translucent held and loose parts).
 */
class KSPSHELL_API FKspEditorScene : public FGCObject
{
public:
	~FKspEditorScene() { Destroy(); }

	/** `bGreyHall`: the plain hall with its lights; false where FKspEditorHall draws the game's. */
	void Build(UWorld* World, int32 Facility, bool bGreyHall);
	void Update(const FKspEditorView& View, const FKspEditorOverlays& Overlays);
	/** The parts' highlight and opacity; after the sim placed them. */
	void UpdateParts(const FKspEditorView& View, UKspSimSubsystem& Sim);
	void Destroy();

	// for tests
	int32 ShownNodeMarkers() const { return NodesShown; }
	int32 ShownHandles() const { return HandlesShown; }
	int32 HighlightedComponents() const { return Highlighted; }
	int32 GhostComponents() const { return Ghosted; }
	/** Components of highlighted parts that carry the overlay (translucent parts only). */
	int32 OverlaidComponents() const { return Overlaid; }
	const AActor* GetHall() const { return Hall.Get(); }

	virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
	virtual FString GetReferencerName() const override { return TEXT("FKspEditorScene"); }

private:
	UStaticMeshComponent* NewMesh(AActor* Owner, UStaticMesh* Mesh, UMaterialInterface* Material);
	UMaterialInstanceDynamic* Colour(UMaterialInterface* Parent, const FLinearColor& Value);
	UMaterialInstanceDynamic* Ghost(UMaterialInterface* Source, float Opacity);
	static void Line(UStaticMeshComponent* Cylinder, const FVector& From, const FVector& To, double RadiusCm);
	UProceduralMeshComponent* NewRing();

	TWeakObjectPtr<AActor> Hall, Markers;
	TArray<TWeakObjectPtr<UStaticMeshComponent>> Nodes;
	/** Per handle: shaft and head. */
	TArray<TWeakObjectPtr<UStaticMeshComponent>> Shafts, Heads;
	TArray<TWeakObjectPtr<UProceduralMeshComponent>> Rings;
	/** CoM, CoT, CoL: a sphere each, an arrow for the last two. */
	TWeakObjectPtr<UStaticMeshComponent> Centres[3], Arrows[2], Tips[2];
	TObjectPtr<UStaticMesh> Sphere, Cube, Cylinder, Cone;
	TObjectPtr<UMaterialInterface> MarkerMaster, GizmoMaster, HighlightMaster, GhostMaster, OpaqueMaster;
	TObjectPtr<UMaterialParameterCollection> Shared;
	TMap<FString, TObjectPtr<UMaterialInstanceDynamic>> Instances;
	int32 NodesShown = 0, HandlesShown = 0, Highlighted = 0, Ghosted = 0, Overlaid = 0;
};
