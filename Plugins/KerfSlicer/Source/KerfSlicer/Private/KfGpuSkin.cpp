// Kerf Slicer - runtime skeletal meshes for cut bodies.
#include "KfGpuSkin.h"
#include "Animation/Skeleton.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkinnedAssetCommon.h"
#include "Materials/MaterialInterface.h"
#include "ReferenceSkeleton.h"
#include "Rendering/SkeletalMeshLODRenderData.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "Rendering/SkinWeightVertexBuffer.h"

using namespace Kf;

USkeletalMesh* KfGpuSkin::Build(UObject* Outer, USkeleton* Asset, const FSlMesh& M, const FSkeleton& Skel, const TArray<int32>& Binds,
	TFunctionRef<UMaterialInterface*(int32)> MaterialFor, double BoundsPad)
{
	const int32 NB = Skel.Num(), NV = M.VertexCount, NT = M.TriCount();
	if (NB == 0 || NB > 65535 || NV == 0 || NT == 0 || !M.IsSkinned() || !M.Has(A_Nrm) || !M.Has(A_Tan) || !M.Has(A_UV)) return nullptr;

	USkeletalMesh* Mesh = NewObject<USkeletalMesh>(Outer, NAME_None, RF_Transient);

	// skeleton: the rest pose is the reference pose
	FReferenceSkeleton Ref;
	{
		FReferenceSkeletonModifier Mod(Ref, nullptr);
		for (int32 b = 0; b < NB; ++b)
			Mod.Add(FMeshBoneInfo(Skel.Names[b], Skel.Names[b].ToString(), Skel.Parents[b]), FTransform(FQuat(Skel.RestR[b]), FVector(Skel.RestT[b])));
	}
	Mesh->SetRefSkeleton(Ref);
	Mesh->CalculateInvRefMatrices();
	// the engine wants a skeleton asset (bone containers map mesh bones through it)
	if (!Asset || !Asset->IsCompatibleMesh(Mesh))
	{
		Asset = NewObject<USkeleton>(Outer, NAME_None, RF_Transient);
		if (!Asset->MergeAllBonesToBoneTree(Mesh, false)) return nullptr;
	}
	Mesh->SetSkeleton(Asset);

	// one render section per material in use, triangles grouped by material
	TArray<int32> MatIds;
	TArray<int32> SecOfTri; SecOfTri.SetNumUninitialized(NT);
	for (int32 t = 0; t < NT; ++t)
	{
		int32 S = MatIds.IndexOfByKey((int32)M.TriMaterial[t]);
		if (S < 0) S = MatIds.Add((int32)M.TriMaterial[t]);
		SecOfTri[t] = S;
	}
	TArray<FSkeletalMaterial> Materials;
	for (int32 Id : MatIds) Materials.Add(FSkeletalMaterial(MaterialFor(Id), FName(*FString::Printf(TEXT("Mat%d"), Id))));
	Mesh->SetMaterials(Materials);

	Mesh->AllocateResourceForRendering();
	FSkeletalMeshRenderData* RD = Mesh->GetResourceForRendering();
	FSkeletalMeshLODRenderData* L = new FSkeletalMeshLODRenderData();
	RD->LODRenderData.Add(L);
	RD->NumInlinedLODs = 1;
	RD->NumNonOptionalLODs = 1;
	RD->CurrentFirstLODIdx = 0;
	RD->PendingFirstLODIdx = 0;

	// every bone is active and required (the trimmed skeleton holds only used bones and their parents)
	TArray<FBoneIndexType> All; All.SetNumUninitialized(NB);
	for (int32 b = 0; b < NB; ++b) All[b] = (FBoneIndexType)b;
	L->ActiveBoneIndices = All;
	L->RequiredBones = All;

	// indices, per section; the slicer's front is Cross(B - A, C - A), the engine's the other order
	TArray<uint32> Idx; Idx.Reserve(NT * 3);
	for (int32 s = 0; s < MatIds.Num(); ++s)
	{
		FSkelMeshRenderSection& Sec = L->RenderSections.AddDefaulted_GetRef();
		Sec.MaterialIndex = (uint16)s;
		Sec.BaseIndex = Idx.Num();
		Sec.BaseVertexIndex = 0;
		Sec.NumVertices = NV;
		Sec.MaxBoneInfluences = 4;
		Sec.BoneMap = All;                 // vertex bone indices are skeleton bone indices
		Sec.bCastShadow = true;
		Sec.bVisibleInRayTracing = false;
		for (int32 t = 0; t < NT; ++t)
		{
			if (SecOfTri[t] != s) continue;
			Idx.Add(M.Indices[3 * t]); Idx.Add(M.Indices[3 * t + 2]); Idx.Add(M.Indices[3 * t + 1]);
		}
		Sec.NumTriangles = (Idx.Num() - Sec.BaseIndex) / 3;
	}
	L->MultiSizeIndexContainer.RebuildIndexBuffer(NV > 65535 ? sizeof(uint32) : sizeof(uint16), Idx);

	// vertices
	const TArray<float>& P = M.A[A_Pos]; const TArray<float>& N = M.A[A_Nrm]; const TArray<float>& T = M.A[A_Tan];
	const TArray<float>& UV = M.A[A_UV]; const TArray<float>& J = M.A[A_Jnt]; const TArray<float>& W = M.A[A_Wgt];
	FStaticMeshVertexBuffers& VB = L->StaticVertexBuffers;
	VB.PositionVertexBuffer.Init(NV);
	VB.StaticMeshVertexBuffer.SetUseFullPrecisionUVs(true);   // cap UVs are world-scaled
	VB.StaticMeshVertexBuffer.Init(NV, 1);
	FBox3f Box(ForceInit);
	TArray<FSkinWeightInfo> Weights; Weights.SetNumZeroed(NV);
	for (int32 v = 0; v < NV; ++v)
	{
		const FVector3f Pos(P[3 * v], P[3 * v + 1], P[3 * v + 2]);
		VB.PositionVertexBuffer.VertexPosition(v) = Pos;
		Box += Pos;
		const FVector3f Nz = FVector3f(N[3 * v], N[3 * v + 1], N[3 * v + 2]).GetSafeNormal();
		const FVector3f Tx = FVector3f(T[4 * v], T[4 * v + 1], T[4 * v + 2]).GetSafeNormal();
		const FVector3f Ty = (Nz ^ Tx) * (T[4 * v + 3] < 0 ? -1.f : 1.f);  // as UProceduralMeshComponent builds it
		VB.StaticMeshVertexBuffer.SetVertexTangents(v, Tx, Ty, Nz);
		VB.StaticMeshVertexBuffer.SetVertexUV(v, 0, FVector2f(UV[2 * v], UV[2 * v + 1]));
		// four influences, weights in 1/65535 summing exactly to 65535
		FSkinWeightInfo& Wi = Weights[v];
		float Sum = 0;
		for (int32 k = 0; k < 4; ++k) Sum += FMath::Max(W[4 * v + k], 0.f);
		if (Sum <= 0) { Wi.InfluenceWeights[0] = 65535; Wi.InfluenceBones[0] = (FBoneIndexType)FMath::Clamp(Binds.IsValidIndex((int32)J[4 * v]) ? Binds[(int32)J[4 * v]] : 0, 0, NB - 1); continue; }
		int32 Left = 65535, Heaviest = 0;
		for (int32 k = 0; k < 4; ++k)
		{
			const int32 Slot = (int32)J[4 * v + k];
			Wi.InfluenceBones[k] = (FBoneIndexType)FMath::Clamp(Binds.IsValidIndex(Slot) ? Binds[Slot] : 0, 0, NB - 1);
			const int32 Q = FMath::RoundToInt(FMath::Max(W[4 * v + k], 0.f) / Sum * 65535.f);
			Wi.InfluenceWeights[k] = (uint16)FMath::Clamp(Q, 0, 65535);
			Left -= Wi.InfluenceWeights[k];
			if (W[4 * v + k] > W[4 * v + Heaviest]) Heaviest = k;
		}
		Wi.InfluenceWeights[Heaviest] = (uint16)FMath::Clamp((int32)Wi.InfluenceWeights[Heaviest] + Left, 0, 65535);
	}
	L->SkinWeightVertexBuffer.SetMaxBoneInfluences(4);
	L->SkinWeightVertexBuffer.SetUse16BitBoneIndex(NB > 255);
	L->SkinWeightVertexBuffer.SetUse16BitBoneWeight(true);
	L->SkinWeightVertexBuffer = Weights;

	FSkeletalMeshLODInfo& Info = Mesh->AddLODInfo();
	Info.ScreenSize = 0.f;
	Info.bAllowCPUAccess = false;
	Mesh->SetHasVertexColors(false);
	Mesh->SetEnablePerPolyCollision(false);
	// the pose moves limbs away from the reference pose: pad the bounds rather than track them
	const FBox Bounds(FVector(Box.Min) - FVector(BoundsPad), FVector(Box.Max) + FVector(BoundsPad));
	Mesh->SetImportedBounds(FBoxSphereBounds(Bounds));
	Mesh->InitResources();
	return Mesh;
}
