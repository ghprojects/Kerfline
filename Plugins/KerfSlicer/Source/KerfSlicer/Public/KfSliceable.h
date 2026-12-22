// Kerf Slicer - the contract between weapons, the slice queue and anything that can be cut.
//
// Implement IKfSliceable on your own actor to make it cuttable by the cutter, the library and anything
// else that goes through UKfSliceSubsystem, then call UKfSliceSubsystem::RegisterSliceable in BeginPlay
// (and UnregisterSliceable in EndPlay). AKfDebris is the reference implementation for rigid things.
#pragma once

#include "CoreMinimal.h"
#include "SlicerCore.h"
#include "Tasks/Task.h"

// One cut request. Everything the worker thread touches is plain data (no UObjects).
struct FKfSliceJob
{
	TWeakObjectPtr<AActor> Target;
	TSharedPtr<Kf::FSlMesh, ESPMode::ThreadSafe> Mesh;   // immutable input
	Kf::FSliceOptions Opts;
	FVector3d N = FVector3d::ZeroVector;                  // plane in cut space
	double D = 0;
	FTransform CutToWorld;                                // cut space -> world at request time
	FVector WorldN = FVector::ZeroVector;                 // plane normal in world space
	FVector LinearVelocity = FVector::ZeroVector;         // rigid targets: body velocity at request
	FVector AngularVelocity = FVector::ZeroVector;        // rad/s
	FVector CenterOfMass = FVector::ZeroVector;           // world
	double RequestTime = 0;
	bool bOk = false;
	Kf::FSliceResult Result;
	UE::Tasks::TTask<void> Task;
};
using FKfSliceJobPtr = TSharedPtr<FKfSliceJob, ESPMode::ThreadSafe>;

class IKfSliceable
{
public:
	virtual ~IKfSliceable() = default;
	virtual bool KfRayHit(const FVector& Origin, const FVector& Dir, double MaxDist, double& OutDist) = 0;
	virtual FBox KfBounds() const = 0;
	// Fill the job (mesh snapshot, options, plane in cut space). False when busy or not cuttable.
	virtual bool KfPrepareSlice(const FVector& WorldN, double WorldD, FKfSliceJob& Job) = 0;
	// Game thread, once the worker has finished (Job.bOk says whether the plane hit anything).
	virtual void KfApplySlice(FKfSliceJob& Job) = 0;
	// Optional: a physics body the kinetic grab may hold at this world point (a ragdoll's limb: give the
	// skeletal mesh and the bone). Null (the default): not grabbable. Loose pieces (AKfDebris) need not
	// implement it.
	virtual class UPrimitiveComponent* KfGrabBody(const FVector& Point, FName& OutBone) { return nullptr; }

	// ---- the rewind (UKfSliceSubsystem::RewindStep, UKfRewindComponent)
	// Loose pieces (AKfDebris) rewind by themselves: their pieces fly back and fuse into what was cut.
	// Something that stays when it is cut (a character keeps the part it stands on and drops the rest)
	// takes part only if it says it can be made whole again: once every piece it lost has flown back,
	// KfRestoreWhole makes it whole and returns the actor that now stands there (itself, or a fresh one
	// put in its place), or null if it could not. Its cuts are remembered only while KfCanRestoreWhole
	// says yes when they happen.
	virtual bool KfCanRestoreWhole() const { return false; }
	virtual AActor* KfRestoreWhole() { return nullptr; }
	// Where the pieces it lost fly back to (world): they keep their places relative to this point, so
	// they find it after it has walked, crawled or fallen somewhere else.
	virtual FVector KfRewindAnchor() const { return KfBounds().GetCenter(); }
};
