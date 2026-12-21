// Kerf Slicer - Blueprint and C++ entry points: make static meshes sliceable, cut things.
//
// Any static mesh can be cut once it is turned into a Kerf piece (AKfDebris): MakeSliceable reads the
// mesh's first LOD (component scale baked in), registers its materials and swaps the component for a
// piece at the same place. In a packaged game the static mesh needs "Allow CPU Access" (Static Mesh
// editor > Details > General Settings), otherwise its triangles are not readable and it is skipped.
// Closed meshes cut best (each cut is capped); open edges are handled, but the cap may be partial.
#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "SlicerCore.h"
#include "KfSliceLibrary.generated.h"

class AKfDebris;
class UStaticMesh;
class UStaticMeshComponent;
class UMaterialInterface;
class UKfSliceSubsystem;

UCLASS()
class KERFSLICER_API UKfSliceLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	/**
	 * Replace a static mesh component with a sliceable piece in the same place.
	 * @param Interior        material shown where it is cut open (null: its own material)
	 * @param bSimulatePhysics false: it stays put until it is cut (its pieces then fall)
	 * @param bKeepOnLimit    never removed by the piece limit while uncut (level props)
	 * @return the piece, or null if the mesh could not be read (see the log)
	 */
	UFUNCTION(BlueprintCallable, Category = "Kerf Slicer", meta = (AdvancedDisplay = "bKeepOnLimit"))
	static AKfDebris* MakeSliceable(UStaticMeshComponent* Component, UMaterialInterface* Interior = nullptr, bool bSimulatePhysics = true, bool bKeepOnLimit = true);

	/** Spawn a static mesh as a sliceable piece. Materials: the mesh's own (Override replaces them all). */
	UFUNCTION(BlueprintCallable, Category = "Kerf Slicer", meta = (WorldContext = "WorldContext", AdvancedDisplay = "Override"))
	static AKfDebris* SpawnSliceableMesh(const UObject* WorldContext, UStaticMesh* Mesh, FTransform Transform, UMaterialInterface* Interior = nullptr, bool bSimulatePhysics = true, UMaterialInterface* Override = nullptr);

	/** Cut an actor (a piece or your own IKfSliceable) along the plane through Point with normal Normal. */
	UFUNCTION(BlueprintCallable, Category = "Kerf Slicer", meta = (WorldContext = "WorldContext"))
	static bool SliceActor(const UObject* WorldContext, AActor* Target, FVector PlanePoint, FVector PlaneNormal);

	/** Cut everything sliceable that the plane passes through within Radius of PlanePoint. Returns how many. */
	UFUNCTION(BlueprintCallable, Category = "Kerf Slicer", meta = (WorldContext = "WorldContext"))
	static int32 SliceAllInRadius(const UObject* WorldContext, FVector PlanePoint, FVector PlaneNormal, float Radius = 200.f);

	/** Whether the actor can be cut right now. */
	UFUNCTION(BlueprintPure, Category = "Kerf Slicer", meta = (WorldContext = "WorldContext"))
	static bool IsSliceable(const UObject* WorldContext, AActor* Actor);

	// ---- C++
	/**
	 * Read a static mesh (LOD) into a slicer mesh, scaled. MaterialOfSection maps each section's material
	 * slot to a material id. False (with the reason) when the mesh has no CPU-readable data.
	 */
	static bool ReadStaticMesh(const UStaticMesh* Mesh, const FVector& Scale, TFunctionRef<int32(int32 MaterialSlot)> MaterialOfSlot, Kf::FSlMesh& Out, FString& OutError, int32 LOD = 0);
};
