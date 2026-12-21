// Kerf Slicer - GPU skinning for cut bodies: turns a bind-space slicer mesh and its (trimmed) skeleton into
// a transient, single-LOD skeletal mesh, so a wounded character is posed on the GPU like an intact one
// instead of being skinned on the CPU and re-uploaded every frame.
#pragma once

#include "CoreMinimal.h"
#include "SlicerCore.h"

class USkeletalMesh;
class USkeleton;
class UMaterialInterface;

namespace KfGpuSkin
{
	// Vertex joints are bind slots; Binds maps a slot to its skeleton bone. The skeleton's rest pose
	// becomes the mesh's reference pose, so bind-space positions are reference-pose positions and a
	// pose pushed bone by bone (KfAnim::PushPose) deforms it exactly like the CPU palette.
	// Asset is the skeleton asset the original mesh used: a trimmed skeleton is a subset of it (same names,
	// same parents), so it serves the new mesh too. Without one (or if it does not fit) a transient skeleton
	// is made from the mesh's bones.
	// Runs on the game thread (it creates a UObject); the vertex data is filled directly, no build step.
	KERFSLICER_API USkeletalMesh* Build(UObject* Outer, USkeleton* Asset, const Kf::FSlMesh& M, const Kf::FSkeleton& Skel, const TArray<int32>& Binds,
		TFunctionRef<UMaterialInterface*(int32)> MaterialFor, double BoundsPad = 80.0);
}
