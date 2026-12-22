// Kerf Slicer - a rigid, sliceable piece: props made sliceable and every fragment a cut produces.
// Physics uses the piece's convex hull; the mesh is centred on its centre of mass. Spawn pieces through
// UKfSliceSubsystem (SpawnMesh / SpawnPiece) or UKfSliceLibrary, not directly.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "KfSliceable.h"
#include "KfBody.h"
#include "KfDebris.generated.h"

class UProceduralMeshComponent;

UCLASS(NotPlaceable)
class KERFSLICER_API AKfDebris : public AActor, public IKfSliceable
{
	GENERATED_BODY()
public:
	AKfDebris();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Kerf Slicer") TObjectPtr<UProceduralMeshComponent> Mesh;

	// Geo must be prepared and centred on its centre of mass. bFresh: a just-cut sibling (short
	// collision grace against other fresh pieces so overlapping hulls cannot explode apart).
	// bSimulate false: the piece stays where it is until it is cut (its pieces then fall).
	void InitPiece(TSharedPtr<Kf::FSlMesh, ESPMode::ThreadSafe> InGeo, const Kf::FHull& Hull, double Volume, bool bFresh, bool bSimulate = true);
	const Kf::FSlMesh* GetGeometry() const { return Geo.Get(); }
	TSharedPtr<Kf::FSlMesh, ESPMode::ThreadSafe> GetSharedGeometry() const { return Geo; }
	const Kf::FHull& GetHull() const { return Hull; }
	/** A cut of it is queued or running (it must not be moved or removed until it lands). */
	bool IsBusy() const { return bBusy; }
	/** Flying back to where it was cut from (UKfSliceSubsystem::RewindStep): not cut, not hit, no physics. */
	bool bRewinding = false;
	/** Draw it in one material (the rewind glow), or back in its own materials with null. */
	void SetOverrideMaterial(class UMaterialInterface* Material);

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void Tick(float DeltaSeconds) override;

	// IKfSliceable
	virtual bool KfRayHit(const FVector& Origin, const FVector& Dir, double MaxDist, double& OutDist) override;
	virtual FBox KfBounds() const override;
	virtual bool KfPrepareSlice(const FVector& WorldN, double WorldD, FKfSliceJob& Job) override;
	virtual void KfApplySlice(FKfSliceJob& Job) override;

	/** Volume in cm^3. */
	UFUNCTION(BlueprintPure, Category = "Kerf Slicer") double GetVolume() const { return Volume; }
	/** Seconds since it was made (the piece limit removes old pieces first). */
	UPROPERTY(BlueprintReadWrite, Category = "Kerf Slicer") float Age = 0;
	/** Never removed by the piece limit or the crumb timer (e.g. while held). */
	UPROPERTY(BlueprintReadWrite, Category = "Kerf Slicer") bool bKeepAlive = false;
	/** Whether its pieces simulate physics once it is cut. */
	UPROPERTY(BlueprintReadWrite, Category = "Kerf Slicer") bool bPiecesSimulate = true;

private:
	TSharedPtr<Kf::FSlMesh, ESPMode::ThreadSafe> Geo;
	Kf::FHull Hull;
	FKfSections Sections;
	double Volume = 0;
	bool bBusy = false;
	float FreshTimer = 0;
};
