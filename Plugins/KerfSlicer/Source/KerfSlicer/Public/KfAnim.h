// Kerf Slicer - animated characters made from skeletal mesh assets.
//
// A character = a skeletal mesh + a list of animation clips. The reference skeleton becomes the rig
// skeleton (bind slot = bone); clips are sampled on the CPU into local bone transforms, blended in C++
// and written into a poseable mesh component (GPU skinned). Optionally the render data of one LOD is
// read into a slicer mesh (positions, tangents, UVs, skin weights, sections), so the character can be
// cut. In a packaged game that LOD needs "Allow CPU Access" (the editor always has the data).
#pragma once

#include "CoreMinimal.h"
#include "SlicerCore.h"

class USkeletalMesh;
class UAnimSequence;
class UPoseableMeshComponent;
struct FBoneContainer;
struct FKfSkinnedBody;

namespace KfAnim
{
	struct FDef
	{
		const TCHAR* Name = TEXT("");
		const TCHAR* Mesh = nullptr;
		TArray<const TCHAR*> Clips;
		TArray<int32> Locomotion;        // clips whose ground speed is measured
		int32 SliceLOD = -1;             // >= 0: this LOD can be read into a slicer mesh
	};

	struct FData
	{
		bool bValid = false;
		FString Error;
		FString Name;
		USkeletalMesh* Mesh = nullptr;                // rooted for the life of the process
		Kf::FSkeleton Skel;
		TArray<int32> Binds;                          // identity: slot i = bone i
		TArray<Kf::FAff> InverseBinds;
		TArray<FTransform> RefLocal;
		int32 SliceLOD = -1;
		TArray<int32> SlotOfSection;                  // slicing LOD section -> material slot
		TArray<UAnimSequence*> Clips;                 // rooted
		TArray<float> Length;
		TArray<float> GroundSpeed;                    // cm/s of the planted foot (locomotion clips)
		TSharedPtr<FBoneContainer> Bones;
		double FacingYaw = 90.0;                      // degrees: direction the mesh faces in its own space
		double Height = 180.0;                        // rest pose, feet to top of the head
		int32 Vertices = 0, Triangles = 0;            // slicing LOD, after welding
		FString Watertight;
		int32 Boundary = 0;                           // open edges of the welded body
	};

	// Loads everything (game thread). Check bValid.
	KERFSLICER_API void Load(const FDef& Def, FData& D);

	// The slicing LOD as a prepared slicer mesh, triangle materials given per material slot.
	KERFSLICER_API TSharedPtr<Kf::FSlMesh, ESPMode::ThreadSafe> BuildSliceable(const FData& D, const TArray<uint16>& MaterialOfSlot);

	// Local (parent-relative) transforms of every bone for a clip at time T (wraps). The root bone stays
	// at its reference pose, so clips with root motion play in place.
	KERFSLICER_API void Sample(const FData& D, int32 Clip, double Time, TArray<FTransform>& Out);
	// A = A * (1 - W) + B * W, rotations by shortest-path nlerp.
	KERFSLICER_API void Blend(TArray<FTransform>& A, const TArray<FTransform>& B, float W);

	// Make a poseable component draw the character; ForcedLOD < 0 = automatic.
	KERFSLICER_API void SetupPuppet(const FData& D, UPoseableMeshComponent* C, int32 ForcedLOD);
	// Copy a rig that still has the full skeleton into a poseable component and refresh it.
	KERFSLICER_API void PushPose(const FKfSkinnedBody& Rig, UPoseableMeshComponent* C);
	// Show or hide every section of a material slot, on every LOD.
	KERFSLICER_API void ShowSlot(UPoseableMeshComponent* C, int32 Slot, bool bShow);
	// Material slot whose name contains Part (case ignored), or -1.
	KERFSLICER_API int32 FindSlot(const FData& D, const TCHAR* Part);
	// The rotation that turns the mesh to face +X.
	inline FRotator FaceForward(const FData& D) { return FRotator(0, -D.FacingYaw, 0); }
	// Component-space transforms from local ones (parents come before their children).
	KERFSLICER_API void ComponentSpacePose(const FData& D, const TArray<FTransform>& Local, TArray<FTransform>& Out);

	// Borrowing clips from another skeleton that uses the same bone names (the mannequin family: Manny,
	// UE4-mannequin characters, Paragon heroes and minions). The bones' own axes may differ between the
	// two, so a rotation is never copied as it is: each bone carries over its change from a matched pair
	// of reference poses (two standing idles, say), measured in component space and turned to the
	// target's facing. The pelvis moves with the source's, scaled by the two pelvis heights. Target bones
	// the source lacks keep the target's reference pose relative to their parents.
	struct FRetarget
	{
		const FData* Src = nullptr;
		const FData* Dst = nullptr;
		TArray<int32> SrcOf;                  // target bone -> source bone, or -1
		TArray<FQuat> SrcRefCS, DstRefCS;     // component-space rotations of the two reference poses
		TArray<FTransform> DstRefLocal;       // the target's reference pose, local
		int32 SrcPelvis = -1, DstPelvis = -1;
		FVector SrcPelvisRef = FVector::ZeroVector, DstPelvisRef = FVector::ZeroVector;
		double PelvisScale = 1.0;
		FQuat Facing = FQuat::Identity;       // source component space -> target component space
		int32 Mapped = 0;                     // bones found in both
		bool IsValid() const { return Src && Dst && SrcOf.Num() == Dst->Skel.Num() && Mapped > 0; }
	};
	// RefClip < 0 uses the skeleton's reference (bind) pose; otherwise that clip at time 0. Both data sets
	// must outlive the retarget.
	KERFSLICER_API void MakeRetarget(const FData& Src, int32 SrcRefClip, const FData& Dst, int32 DstRefClip, FRetarget& R);
	// A source clip at time T (wraps, like Sample) as local transforms of the target's bones.
	KERFSLICER_API void SampleRetargeted(const FRetarget& R, int32 SrcClip, double Time, TArray<FTransform>& Out);
}
