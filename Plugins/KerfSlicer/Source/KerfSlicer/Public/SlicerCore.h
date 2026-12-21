// Kerf Slicer - SlicerCore: the geometry half of the slicing pipeline.
//
// A direct C++ port of js/slicer-core.js (the browser version of this project, which has its own
// test suite). Pure computation over flat arrays: no UObjects, safe to run on worker threads.
//
//  1. Triangle slicing ........ SliceCore(): classify, split, interpolate, record segments
//  2. Fragment separation ..... union-find over welded vertex keys (+ cavity / accessory rules)
//  3. Endcap generation ....... BuildLoops(), nesting, Triangulate2D() (ear clipping with holes)
//  4. Animated mesh support ... SkinAttributes(), inverse skinning, TrimSkeleton()
//  5. Physics data ............ ConvexHull(), MassProperties(), velocity transfer
//  6. Performance ............. cached welds + spatial triangle clusters, worker-thread safe
//
// Coordinates are whatever the caller uses (Kerfline feeds Unreal centimetres); every tolerance
// is relative to the mesh's bounding-box diagonal. A triangle's front side is the direction of
// Cross(B - A, C - A); closed meshes have it pointing outwards.
#pragma once

#include "CoreMinimal.h"

namespace Kf
{
	enum { NEG = 0, POS = 1 };

	// Vertex attribute channels. Joints hold skin BIND SLOT indices (not skeleton bone indices).
	enum EAttr : int32 { A_Pos = 0, A_Nrm, A_Tan, A_UV, A_Col, A_Orco, A_Jnt, A_Wgt, A_Count };
	constexpr int32 AttrSize[A_Count] = { 3, 3, 4, 2, 4, 3, 4, 4 };

	// Affine transform: column-major 3x3 (m[0..8]) + translation (m[9..11]).
	struct KERFSLICER_API FAff
	{
		double M[12];
		FAff() { SetIdentity(); }
		void SetIdentity() { for (double& V : M) V = 0; M[0] = M[4] = M[8] = 1; }
		FVector3d Point(const FVector3d& P) const
		{
			return FVector3d(M[0] * P.X + M[3] * P.Y + M[6] * P.Z + M[9],
				M[1] * P.X + M[4] * P.Y + M[7] * P.Z + M[10],
				M[2] * P.X + M[5] * P.Y + M[8] * P.Z + M[11]);
		}
		FVector3d Vector(const FVector3d& P) const
		{
			return FVector3d(M[0] * P.X + M[3] * P.Y + M[6] * P.Z,
				M[1] * P.X + M[4] * P.Y + M[7] * P.Z,
				M[2] * P.X + M[5] * P.Y + M[8] * P.Z);
		}
		static FAff Mul(const FAff& A, const FAff& B); // A * B (B applied first)
		static FAff FromRT(const FQuat4d& R, const FVector3d& T);
		static FAff Translation(const FVector3d& T) { FAff X; X.M[9] = T.X; X.M[10] = T.Y; X.M[11] = T.Z; return X; }
		bool Invert(FAff& Out) const;
	};

	struct FBounds
	{
		FVector3d Min = FVector3d::ZeroVector, Max = FVector3d::ZeroVector;
		double Diag = 0;
	};

	struct FMeshCache
	{
		TArray<int32> WeldId, Rep;
		int32 WeldCount = 0;
		double WeldTol = 0;
		FBounds Bounds;
		TArray<uint32> ClusterOrder, ClusterStart, ClusterCount;
		TArray<double> ClusterBounds; // 6 per cluster
		TArray<int32> TriIsland;
		int32 IslandCount = 0;
		TArray<int32> BA, BB, BIsland; // boundary edges (vertex indices) and their island
		TArray<TArray<uint16>> ClusterSlots; // skinned meshes: the bind slots that move each cluster
	};

	struct FSlMesh
	{
		int32 VertexCount = 0;
		TArray<float> A[A_Count];
		TArray<uint32> Indices;
		TArray<uint16> TriMaterial;
		TSharedPtr<FMeshCache, ESPMode::ThreadSafe> Cache;

		int32 TriCount() const { return Indices.Num() / 3; }
		bool IsSkinned() const { return A[A_Wgt].Num() > 0; }
		bool Has(int32 Attr) const { return A[Attr].Num() > 0; }
		FVector3d Pos(int32 V) const { return FVector3d(A[A_Pos][3 * V], A[A_Pos][3 * V + 1], A[A_Pos][3 * V + 2]); }
	};

	struct FSkeleton
	{
		TArray<FName> Names;
		TArray<int32> Parents;      // parent index or -1, parents always before children
		TArray<FVector3d> RestT;    // local rest translation
		TArray<FQuat4d> RestR;      // local rest rotation
		int32 Num() const { return Parents.Num(); }
		int32 Find(FName N) const { return Names.IndexOfByKey(N); }
	};

	struct FHull
	{
		TArray<FVector3f> Verts;
		TArray<uint16> Faces;
		bool bFlat = false;
	};

	struct FSkinOptions
	{
		TArray<FAff> Palette;       // per bind slot: Global(bone) * InverseBind(slot)
		TArray<FAff> PrevPalette;   // previous frame (velocity transfer); may be empty
		double Dt = 0;
		int32 AnchorBone = -1;
		TArray<int32> RequireBones; // controller rule: anchor must own all of these (e.g. both feet)
		FSkeleton Skeleton;
		TArray<int32> Binds;        // bind slot -> skeleton bone
		TArray<FAff> InverseBinds;  // per bind slot
	};

	struct FSliceOptions
	{
		double GapRatio = 0.02;
		double EpsRatio = 1e-5;
		double CapUVScale = 1;
		TArray<int32> InteriorOf;          // material -> cap material (or -1)
		TArray<int32> AccessoryMaterials;  // separate geometry that follows its body part
		bool bMergeCavities = true;
		// Meshes built from separate shells (a character modelled as head / body / limb meshes, a prop
		// whose bolts and rings are their own geometry) would fall apart at the first cut, every shell a
		// piece of its own. bMergeSeams joins shells whose open edges meet (within the gap tolerance);
		// bMergeOverlapping joins parts whose bounds overlap - on a skinned mesh only when they also
		// share a bone. Pieces the plane itself separated are on opposite sides and are never joined.
		bool bMergeSeams = true;
		bool bMergeOverlapping = true;
		bool bHasSkin = false;
		FSkinOptions Skin;
	};

	struct FFragment
	{
		int32 Side = NEG;
		bool bSkinned = false;
		FSlMesh Mesh;
		FVector3d Com = FVector3d::ZeroVector; // rigid pieces are re-centred on this point
		FHull Hull;
		double Volume = 0;
		bool bHasVelocity = false;
		FVector3d Velocity = FVector3d::ZeroVector, AngularVelocity = FVector3d::ZeroVector;
		FSkeleton Skeleton;           // skinned anchor only: trimmed skeleton
		TArray<int32> Binds;
		TArray<FAff> InverseBinds;
		int32 InverseSkinFallbacks = 0;
	};

	struct FSliceStats
	{
		int32 TrisIn = 0, TrisOut = 0, SplitTris = 0, ClustersSkipped = 0, Clusters = 0;
		int32 Segments = 0, Loops = 0, Holes = 0, OpenChains = 0, Repaired = 0, CapTris = 0, Fragments = 0;
		double MsSkin = 0, MsSplit = 0, MsLoops = 0, MsCaps = 0, MsSeparate = 0, MsBuild = 0, MsHull = 0, MsTotal = 0;
	};

	struct FSliceResult
	{
		TArray<FFragment> Fragments;
		int32 AnchorIndex = -1;
		FSliceStats Stats;
		TArray<TArray<FVector3f>> DebugLoops;
		TArray<bool> DebugLoopIsHole;
		FVector3d PlaneN = FVector3d::ZeroVector;
		double PlaneD = 0;
	};

	struct FWatertight
	{
		int32 Boundary = 0, NonManifold = 0, Flipped = 0, Degenerate = 0;
		bool IsWatertight() const { return Boundary == 0 && NonManifold == 0 && Flipped == 0; }
		FString ToString() const { return FString::Printf(TEXT("boundary %d nonManifold %d flipped %d degenerate %d"), Boundary, NonManifold, Flipped, Degenerate); }
	};

	class FUnionFind
	{
	public:
		explicit FUnionFind(int32 N) { Parent.SetNumUninitialized(FMath::Max(N, 1)); for (int32 I = 0; I < Parent.Num(); ++I) Parent[I] = I; }
		int32 Find(int32 X) { while (Parent[X] != X) { Parent[X] = Parent[Parent[X]]; X = Parent[X]; } return X; }
		int32 Union(int32 A, int32 B) { A = Find(A); B = Find(B); if (A == B) return A; if (A < B) { Parent[B] = A; return A; } Parent[A] = B; return B; }
	private:
		TArray<int32> Parent;
	};

	// ---- mesh preparation
	KERFSLICER_API FBounds ComputeBounds(const TArray<float>& Pos);
	KERFSLICER_API void ComputeVertexNormals(FSlMesh& Mesh);
	KERFSLICER_API void ComputeTangents(FSlMesh& Mesh);
	KERFSLICER_API void FillDefaults(FSlMesh& Mesh);                       // normals/uv/tangent/color/orco when missing
	KERFSLICER_API void PrepareMesh(FSlMesh& Mesh);                        // weld + clusters + topology
	KERFSLICER_API void FinalizeCacheFromKeys(FSlMesh& Mesh, const TArray<int64>& Keys, double WeldTol);
	KERFSLICER_API TArray<uint8> IslandOpenFlags(const FMeshCache& C, const TArray<float>& P, double GapTol);
	KERFSLICER_API void ComputeClusterBoundsInto(const TArray<float>& Pos, const TArray<uint32>& Idx, const FMeshCache& C, TArray<double>& Out);
	// Hull + mass centre for a whole mesh (e.g. a corpse baked in its posed space); re-centres it.
	KERFSLICER_API FFragment MakeRigidFragment(FSlMesh&& Mesh);

	// ---- analysis
	KERFSLICER_API double SignedVolume(const TArray<float>& Pos, const TArray<uint32>& Idx);
	KERFSLICER_API FWatertight WatertightReport(const FSlMesh& Mesh);

	// ---- caps
	// Ear clipping with hole bridging. Data: flat x,y pairs; HoleStarts: vertex index of each hole.
	KERFSLICER_API TArray<int32> Triangulate2D(const TArray<double>& Data, const TArray<int32>& HoleStarts);

	// ---- skinning
	KERFSLICER_API void BlendMatrix(const TArray<FAff>& Pal, const float* J, const float* W, FAff& Out);
	KERFSLICER_API void SkinPositions(const FSlMesh& Mesh, const TArray<FAff>& Palette, TArray<float>& OutPos);
	KERFSLICER_API void SkinAttributes(const FSlMesh& Mesh, const TArray<FAff>& Palette, TArray<float>& OutPos, TArray<float>& OutNrm, TArray<float>& OutTan);
	KERFSLICER_API void MergeWeights(const float* J, const float* W, int32 A, int32 B, double T, TArray<float>& OutJ, TArray<float>& OutW);
	struct FTrimmed { FSkeleton Skeleton; TArray<int32> Binds; TArray<FAff> InverseBinds; TArray<float> Joints; };
	KERFSLICER_API FTrimmed TrimSkeleton(const FSkeleton& Skel, const TArray<int32>& Binds, const TArray<FAff>& InverseBinds, const TArray<float>& Joints, const TArray<float>& Weights);

	// ---- physics data
	KERFSLICER_API FHull ConvexHull(const TArray<float>& Pos);
	KERFSLICER_API void MassProperties(const FHull& Hull, double& OutVolume, FVector3d& OutCom);

	// ---- the entry point
	// Plane: Dot(N, X) = D, in the mesh's cut space (object space; posed space when skinned).
	// Returns false when the plane misses the mesh (nothing to do). Mesh must be prepared.
	KERFSLICER_API bool Slice(const FSlMesh& Mesh, const FVector3d& N, double D, const FSliceOptions& Opts, FSliceResult& Out);
}
