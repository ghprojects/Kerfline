// Kerf Slicer - rendering of slicer meshes into procedural mesh components, the procedural rig
// (bone globals, skin palettes, aim-a-bone helpers) and the CPU-skinned body used by characters.
#pragma once

#include "CoreMinimal.h"
#include "SlicerCore.h"

class UProceduralMeshComponent;
class UMaterialInterface;

namespace KfUtil
{
	KERFSLICER_API bool RayBox(const FVector3d& O, const FVector3d& InvD, const double* Box, double MaxT);
	KERFSLICER_API bool RayTri(const FVector3d& O, const FVector3d& D, const FVector3d& A, const FVector3d& B, const FVector3d& C, double& OutT);
	// Closest hit of a ray against a mesh using its cluster order; Pos may be skinned positions,
	// ClusterBounds must match Pos. Returns false when nothing is hit within MaxT.
	KERFSLICER_API bool RayMesh(const Kf::FSlMesh& M, const TArray<float>& Pos, const TArray<double>& ClusterBounds, const FVector3d& O, const FVector3d& D, double MaxT, double& OutT);
	// Plane Dot(N,X)=D given in world space, expressed in the local space of Xf.
	KERFSLICER_API void PlaneToLocal(const FTransform& Xf, const FVector& N, double D, FVector3d& OutN, double& OutD);
}

// One procedural-mesh section per material id.
struct KERFSLICER_API FKfSections
{
	struct FSec { int32 Mat = 0; TArray<int32> Verts; TArray<int32> Tris; TArray<FVector2D> UV; };
	TArray<FSec> Secs;

	void Build(const Kf::FSlMesh& M);
	// Positions/normals/tangents default to the mesh's own arrays.
	void Upload(UProceduralMeshComponent* C, const Kf::FSlMesh& M, bool bCreate, const TArray<float>* P = nullptr, const TArray<float>* N = nullptr, const TArray<float>* T = nullptr) const;
};

namespace KfRig
{
	// Bone globals for a skeleton whose rest rotations are identity: G = G(parent) * [Local | RestT + Offset].
	KERFSLICER_API void Globals(const Kf::FSkeleton& S, const TArray<FQuat4d>& Local, const TArray<FVector3d>& Offset, TArray<Kf::FAff>& OutG);
	KERFSLICER_API void Palette(const TArray<int32>& Binds, const TArray<Kf::FAff>& InverseBinds, const TArray<Kf::FAff>& G, TArray<Kf::FAff>& Out);
	KERFSLICER_API FQuat4d GlobalRotation(const Kf::FSkeleton& S, const TArray<FQuat4d>& Local, int32 Bone);
	// Turn Bone (by the smallest rotation from its current pose) so its segment towards Child points along
	// the component-space direction Dir. Works for any rest orientation.
	KERFSLICER_API void PointBone(const Kf::FSkeleton& S, TArray<FQuat4d>& Local, int32 Bone, int32 Child, const FVector3d& Dir);
	// Apply an extra component-space rotation to Bone (its children follow).
	KERFSLICER_API void RotateBone(const Kf::FSkeleton& S, TArray<FQuat4d>& Local, int32 Bone, const FQuat4d& Delta);
}

// A CPU-skinned, sliceable character body drawn through a procedural mesh component.
struct KERFSLICER_API FKfSkinnedBody
{
	TSharedPtr<Kf::FSlMesh, ESPMode::ThreadSafe> Mesh; // bind space, never modified once shared
	Kf::FSkeleton Skel;
	TArray<int32> Binds;
	TArray<Kf::FAff> InverseBinds;

	TArray<FQuat4d> Local;
	TArray<FVector3d> Offset;
	TArray<Kf::FAff> Globals, Pal, PrevPal;
	TArray<float> SkP, SkN, SkT;          // last skinned arrays (component space)
	TArray<double> SkClusterBounds;       // lazily rebuilt for ray tests
	bool bClusterBoundsDirty = true;
	FKfSections Sections;
	TArray<int32> Source;                 // skeleton bone -> bone of the animation source (-1 = none)
	uint64 RaySkinFrame = ~0ull;
	uint32 RayStamp = 0;
	TArray<uint32> VertStamp;             // RayStamp when the vertex was last skinned into SkP
	TArray<TArray<uint16>> ClusterSlots;  // bind slots influencing each cluster

	void Set(TSharedPtr<Kf::FSlMesh, ESPMode::ThreadSafe> InMesh, const Kf::FSkeleton& InSkel, const TArray<int32>& InBinds, const TArray<Kf::FAff>& InInv);
	int32 Bone(const TCHAR* Name) const { return Skel.Find(FName(Name)); }
	void ResetPose();
	void Evaluate();                      // globals + palette (previous palette kept for velocity transfer)
	void SkinAndUpload(UProceduralMeshComponent* C, bool bCreate);
	bool RayHit(const FVector3d& O, const FVector3d& D, double MaxT, double& OutT);
	FTransform BoneTransform(int32 B) const; // component space
	bool OwnsBone(const TCHAR* Name) const;  // dominant influence of at least one vertex
	FVector BonePos(int32 B) const { return B >= 0 && B < Globals.Num() ? FVector(Globals[B].M[9], Globals[B].M[10], Globals[B].M[11]) : FVector::ZeroVector; }

	// animation from a source skeleton (by bone name), e.g. Manny clips into a trimmed skeleton
	void MapSource(const Kf::FSkeleton& From);
	void ApplyLocal(const TArray<FTransform>& SourceLocal); // parent-relative transforms of the source
	// Ray test straight from the pose, for a body drawn elsewhere (GPU puppet): each triangle cluster's
	// bind-space box is moved by every bone that influences it (their union holds every skinned vertex,
	// since a skinned position is a blend of those bones' transforms); only the vertices of clusters
	// the ray enters are skinned, once per frame.
	bool RayHitPosed(const FVector3d& O, const FVector3d& D, double MaxT, double& OutT);
};
