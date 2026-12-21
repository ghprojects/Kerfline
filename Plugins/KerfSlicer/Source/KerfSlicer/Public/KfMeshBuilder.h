// Kerf Slicer - building sliceable meshes from code: a vertex/triangle builder, boxes, cylinders and
// shells, and surface nets over a signed distance function. Material ids are whatever the caller uses
// (see UKfSliceSubsystem::RegisterMaterial). Unreal space: centimetres, X forward, Y right, Z up.
#pragma once

#include "CoreMinimal.h"
#include "SlicerCore.h"

namespace KfMesh
{
	struct FSkinRef { int32 J[4] = { 0, 0, 0, 0 }; float W[4] = { 1, 0, 0, 0 }; };

	class KERFSLICER_API FBuilder
	{
	public:
		explicit FBuilder(bool bInSkinned = false) : bSkinned(bInSkinned) {}
		int32 Num() const { return P.Num(); }
		int32 V(const FVector3d& Pos, const FVector3d& Nrm, const FVector2d& UV, const FSkinRef* Skin = nullptr);
		void T(int32 A, int32 B, int32 C, int32 Mat) { I.Add(A); I.Add(B); I.Add(C); M.Add((uint16)Mat); }
		void TAuto(int32 A, int32 B, int32 C, int32 Mat); // front side agrees with the vertex normals
		void Quad(int32 A, int32 B, int32 C, int32 D, int32 Mat); // split along the shorter diagonal
		Kf::FSlMesh Build() const;                       // prepared (welded, clustered)
		TArray<FVector3d> P, N; TArray<FVector2d> UV; TArray<FSkinRef> S;
		TArray<int32> I; TArray<uint16> M;
		bool bSkinned;
	};

	KERFSLICER_API void AddBox(FBuilder& B, const FVector3d& Center, const FVector3d& Half, int32 Mat, int32 Subdiv = 1, const FSkinRef* Skin = nullptr, const FQuat4d& Rot = FQuat4d::Identity);
	KERFSLICER_API void AddCylinder(FBuilder& B, const FVector3d& Center, double R, double H, int32 Seg, int32 MatSide, int32 MatCap, int32 Rows = 3, const FSkinRef* Skin = nullptr);
	KERFSLICER_API void AddHemiShell(FBuilder& B, const FVector3d& C, double R, double Rin, int32 SegU, int32 SegV, int32 Mat, const FSkinRef& Skin);

	// Surface nets over an SDF. One vertex per cell; the grid is shifted until every directed edge is
	// used exactly once (thin features / ambiguous cells otherwise give non-manifold edges).
	struct FNet { TArray<FVector3d> Verts; TArray<FIntVector4> Quads; };
	KERFSLICER_API FNet SurfaceNets(TFunctionRef<double(const FVector3d&)> Sdf, const FVector3d& Min, const FVector3d& Max, double Cell);
}
