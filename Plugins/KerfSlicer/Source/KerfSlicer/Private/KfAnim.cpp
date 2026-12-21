// Kerf Slicer - characters from skeletal mesh assets: slicer mesh, CPU clip sampling, poseable puppet.
#include "KfAnim.h"
#include "KfBody.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimationPoseData.h"
#include "Animation/AttributesRuntime.h"
#include "BoneContainer.h"
#include "BonePose.h"
#include "Components/PoseableMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkeletalMeshSocket.h"
#include "Engine/SkinnedAssetCommon.h"
#include "Rendering/SkeletalMeshLODRenderData.h"
#include "Rendering/SkeletalMeshRenderData.h"
#if WITH_EDITOR
#include "SkinnedAssetCompiler.h"
#endif

DEFINE_LOG_CATEGORY_STATIC(LogKfAnim, Log, All);

using namespace Kf;

namespace KfAnim
{
	static void ComponentSpace(const FData& D, const TArray<FTransform>& Local, TArray<FTransform>& Out)
	{
		Out.SetNum(Local.Num());
		for (int32 b = 0; b < Local.Num(); ++b)
			Out[b] = D.Skel.Parents[b] >= 0 ? Local[b] * Out[D.Skel.Parents[b]] : Local[b];
	}

	// Speed of the planted foot relative to the body: what the ground speed of an in-place clip is.
	static float MeasureGroundSpeed(const FData& D, int32 Clip)
	{
		const int32 FootL = D.Skel.Find(TEXT("foot_l")), FootR = D.Skel.Find(TEXT("foot_r"));
		if (FootL < 0 || FootR < 0 || !D.Length.IsValidIndex(Clip) || D.Length[Clip] <= 0) return 0;
		const int32 Steps = 64;
		const double Dt = D.Length[Clip] / Steps;
		TArray<FTransform> L, G;
		TArray<FVector> PL, PR;
		for (int32 i = 0; i <= Steps; ++i)
		{
			Sample(D, Clip, i * Dt, L);
			ComponentSpace(D, L, G);
			PL.Add(G[FootL].GetLocation()); PR.Add(G[FootR].GetLocation());
		}
		double Sum = 0; int32 N = 0;
		for (const TArray<FVector>* P : { &PL, &PR })
		{
			double MinZ = DBL_MAX;
			for (const FVector& V : *P) MinZ = FMath::Min(MinZ, V.Z);
			for (int32 i = 0; i < Steps; ++i)
			{
				if ((*P)[i].Z > MinZ + 3.0 || (*P)[i + 1].Z > MinZ + 3.0) continue;
				Sum += FVector::Dist2D((*P)[i], (*P)[i + 1]) / Dt; ++N;
			}
		}
		return N > 0 ? (float)(Sum / N) : 0.f;
	}

	void Load(const FDef& Def, FData& D)
	{
		D = FData();
		D.Name = Def.Name;
		USkeletalMesh* M = LoadObject<USkeletalMesh>(nullptr, Def.Mesh);
		if (!M) { D.Error = FString::Printf(TEXT("%s not found"), Def.Mesh); return; }
		M->AddToRoot();
#if WITH_EDITOR
		FSkinnedAssetCompilingManager::Get().FinishCompilation({ M });
#endif
		D.Mesh = M;

		// ---- skeleton (bind slot = bone)
		const FReferenceSkeleton& Ref = M->GetRefSkeleton();
		const int32 NB = Ref.GetNum();
		for (int32 b = 0; b < NB; ++b)
		{
			const FTransform& T = Ref.GetRefBonePose()[b];
			D.Skel.Names.Add(Ref.GetBoneName(b));
			D.Skel.Parents.Add(Ref.GetParentIndex(b));
			D.Skel.RestT.Add(FVector3d(T.GetTranslation()));
			D.Skel.RestR.Add(FQuat4d(T.GetRotation()).GetNormalized());
			D.RefLocal.Add(FTransform(T.GetRotation(), T.GetTranslation()));
			D.Binds.Add(b);
		}
		TArray<FQuat4d> Id; Id.Init(FQuat4d::Identity, NB);
		TArray<FVector3d> Zero; Zero.Init(FVector3d::ZeroVector, NB);
		TArray<FAff> G;
		KfRig::Globals(D.Skel, Id, Zero, G);
		for (int32 b = 0; b < NB; ++b) { FAff Inv; G[b].Invert(Inv); D.InverseBinds.Add(Inv); }

		// ---- which way the mesh faces (heel -> toe) and how tall it stands
		{
			FVector3d Fwd(0, 0, 0);
			for (const TCHAR* Side : { TEXT("l"), TEXT("r") })
			{
				const int32 Foot = D.Skel.Find(*FString::Printf(TEXT("foot_%s"), Side)), Ball = D.Skel.Find(*FString::Printf(TEXT("ball_%s"), Side));
				if (Foot >= 0 && Ball >= 0)
				{
					const FVector3d F(G[Foot].M[9], G[Foot].M[10], 0), B(G[Ball].M[9], G[Ball].M[10], 0);
					Fwd += (B - F).GetSafeNormal();
				}
			}
			if (Fwd.SizeSquared() > 0.25) D.FacingYaw = FMath::RadiansToDegrees(FMath::Atan2(Fwd.Y, Fwd.X));
			const int32 Head = D.Skel.Find(TEXT("head"));
			if (Head >= 0) D.Height = G[Head].M[11] + 15.0;
		}

		// ---- the slicing LOD must be present with CPU-readable buffers
		if (Def.SliceLOD >= 0)
		{
			FSkeletalMeshRenderData* RD = M->GetResourceForRendering();
			if (!RD || RD->LODRenderData.Num() <= Def.SliceLOD) { D.Error = FString::Printf(TEXT("%s has no render data for LOD%d"), Def.Name, Def.SliceLOD); return; }
			const FSkeletalMeshLODRenderData& L = RD->LODRenderData[Def.SliceLOD];
			if (L.StaticVertexBuffers.PositionVertexBuffer.GetNumVertices() == 0 || L.SkinWeightVertexBuffer.GetNumVertices() == 0)
			{
				D.Error = FString::Printf(TEXT("%s LOD%d vertex data is not CPU readable"), Def.Name, Def.SliceLOD);
				return;
			}
			const FSkeletalMeshLODInfo* Info = M->GetLODInfo(Def.SliceLOD);
			for (int32 s = 0; s < L.RenderSections.Num(); ++s)
			{
				int32 Slot = L.RenderSections[s].MaterialIndex;
				if (Info && Info->LODMaterialMap.IsValidIndex(s) && Info->LODMaterialMap[s] != INDEX_NONE) Slot = Info->LODMaterialMap[s];
				D.SlotOfSection.Add(Slot);
			}
			D.SliceLOD = Def.SliceLOD;
		}

		// ---- clips
		const int32 NC = Def.Clips.Num();
		D.Clips.Init(nullptr, NC);
		D.Length.Init(0.f, NC);
		D.GroundSpeed.Init(0.f, NC);
		for (int32 c = 0; c < NC; ++c)
		{
			UAnimSequence* S = LoadObject<UAnimSequence>(nullptr, Def.Clips[c]);
			if (!S) { UE_LOG(LogKfAnim, Warning, TEXT("%s: missing clip %s"), Def.Name, Def.Clips[c]); continue; }
			if (S->IsValidAdditive()) { UE_LOG(LogKfAnim, Warning, TEXT("%s: clip %s is additive, not used"), Def.Name, Def.Clips[c]); continue; }
			S->AddToRoot();
#if WITH_EDITOR
			S->CacheDerivedDataForCurrentPlatform();
#endif
			D.Clips[c] = S;
			D.Length[c] = S->GetPlayLength();
		}
		TArray<FBoneIndexType> Req;
		for (int32 b = 0; b < NB; ++b) Req.Add((FBoneIndexType)b);
		D.Bones = MakeShared<FBoneContainer>();
		D.Bones->InitializeTo(Req, UE::Anim::FCurveFilterSettings(), *M);
		D.bValid = true;
		for (const int32 c : Def.Locomotion) if (D.Length.IsValidIndex(c)) D.GroundSpeed[c] = MeasureGroundSpeed(D, c);

		// report the body once (counts, watertightness after welding)
		FString Body;
		if (D.SliceLOD >= 0)
		{
			TArray<uint16> Slots; Slots.Init(0, 8);
			TSharedPtr<FSlMesh, ESPMode::ThreadSafe> Probe = BuildSliceable(D, Slots);
			D.Vertices = Probe->VertexCount;
			D.Triangles = Probe->TriCount();
			const FWatertight Wt = WatertightReport(*Probe);
			D.Watertight = Wt.ToString();
			D.Boundary = Wt.Boundary;
			Body = FString::Printf(TEXT(" LOD%d: %d vertices, %d triangles, %d sections; welded: %s;"), D.SliceLOD, D.Vertices, D.Triangles, D.SlotOfSection.Num(), *D.Watertight);
		}
		FString Speeds;
		for (const int32 c : Def.Locomotion) if (D.GroundSpeed.IsValidIndex(c)) Speeds += FString::Printf(TEXT(" %.0f"), D.GroundSpeed[c]);
		UE_LOG(LogKfAnim, Display, TEXT("%s:%s %d bones, %d clips, faces %.0f deg, height %.0f cm; ground speeds (cm/s):%s"),
			Def.Name, *Body, NB, NC, D.FacingYaw, D.Height, *Speeds);
	}

	TSharedPtr<FSlMesh, ESPMode::ThreadSafe> BuildSliceable(const FData& D, const TArray<uint16>& MaterialOfSlot)
	{
		TSharedPtr<FSlMesh, ESPMode::ThreadSafe> Out = MakeShared<FSlMesh, ESPMode::ThreadSafe>();
		if (!D.Mesh || D.SliceLOD < 0) return Out;
		const FSkeletalMeshLODRenderData& L = D.Mesh->GetResourceForRendering()->LODRenderData[D.SliceLOD];
		const FPositionVertexBuffer& PB = L.StaticVertexBuffers.PositionVertexBuffer;
		const FStaticMeshVertexBuffer& VB = L.StaticVertexBuffers.StaticMeshVertexBuffer;
		const FSkinWeightVertexBuffer& WB = L.SkinWeightVertexBuffer;
		const int32 NV = (int32)PB.GetNumVertices();
		FSlMesh& M = *Out;
		M.VertexCount = NV;
		M.A[A_Pos].SetNumUninitialized(NV * 3);
		M.A[A_Nrm].SetNumUninitialized(NV * 3);
		M.A[A_Tan].SetNumUninitialized(NV * 4);
		M.A[A_UV].SetNumUninitialized(NV * 2);
		M.A[A_Jnt].SetNumZeroed(NV * 4);
		M.A[A_Wgt].SetNumZeroed(NV * 4);
		for (int32 v = 0; v < NV; ++v)
		{
			const FVector3f P = PB.VertexPosition(v);
			const FVector4f TX = VB.VertexTangentX(v), TZ = VB.VertexTangentZ(v);
			const FVector2f UV = VB.GetVertexUV(v, 0);
			M.A[A_Pos][3 * v] = P.X; M.A[A_Pos][3 * v + 1] = P.Y; M.A[A_Pos][3 * v + 2] = P.Z;
			M.A[A_Nrm][3 * v] = TZ.X; M.A[A_Nrm][3 * v + 1] = TZ.Y; M.A[A_Nrm][3 * v + 2] = TZ.Z;
			M.A[A_Tan][4 * v] = TX.X; M.A[A_Tan][4 * v + 1] = TX.Y; M.A[A_Tan][4 * v + 2] = TX.Z; M.A[A_Tan][4 * v + 3] = TZ.W < 0 ? -1.f : 1.f;
			M.A[A_UV][2 * v] = UV.X; M.A[A_UV][2 * v + 1] = UV.Y;
		}
		TArray<uint32> Idx;
		L.MultiSizeIndexContainer.GetIndexBuffer(Idx);
		for (int32 s = 0; s < L.RenderSections.Num(); ++s)
		{
			const FSkelMeshRenderSection& Sec = L.RenderSections[s];
			// skin weights: section-local bone indices through the section's bone map, 4 strongest kept
			for (uint32 v = Sec.BaseVertexIndex; v < Sec.BaseVertexIndex + Sec.NumVertices && (int32)v < NV; ++v)
			{
				const FSkinWeightInfo W = WB.GetVertexSkinWeights(v);
				int32 Bone[4] = { 0, 0, 0, 0 }; double Wt[4] = { 0, 0, 0, 0 };
				for (int32 k = 0; k < MAX_TOTAL_INFLUENCES; ++k)
				{
					if (W.InfluenceWeights[k] == 0 || !Sec.BoneMap.IsValidIndex(W.InfluenceBones[k])) continue;
					const double X = W.InfluenceWeights[k];
					int32 Slot = -1;
					for (int32 j = 0; j < 4; ++j) if (Slot < 0 || Wt[j] < Wt[Slot]) Slot = j;
					if (X > Wt[Slot]) { Wt[Slot] = X; Bone[Slot] = Sec.BoneMap[W.InfluenceBones[k]]; }
				}
				const double Sum = Wt[0] + Wt[1] + Wt[2] + Wt[3];
				for (int32 j = 0; j < 4; ++j)
				{
					M.A[A_Jnt][4 * v + j] = (float)Bone[j];
					M.A[A_Wgt][4 * v + j] = Sum > 0 ? (float)(Wt[j] / Sum) : (j == 0 ? 1.f : 0.f);
				}
			}
			const int32 Slot = D.SlotOfSection.IsValidIndex(s) ? D.SlotOfSection[s] : 0;
			const uint16 Mat = MaterialOfSlot.IsValidIndex(Slot) ? MaterialOfSlot[Slot] : (MaterialOfSlot.Num() ? MaterialOfSlot[0] : 0);
			for (uint32 t = 0; t < Sec.NumTriangles; ++t)
			{
				const uint32 B = Sec.BaseIndex + 3 * t;
				const uint32 A0 = Idx[B], A1 = Idx[B + 1], A2 = Idx[B + 2];
				if (A0 == A1 || A1 == A2 || A0 == A2) continue;
				// the slicer wants Cross(B - A, C - A) to point out of the body (positive volume), the opposite
				// of the order in the engine's index buffer
				M.Indices.Add(A0); M.Indices.Add(A2); M.Indices.Add(A1);
				M.TriMaterial.Add(Mat);
			}
		}
		PrepareMesh(M); // weld (UV seams), clusters, topology; fills colour / orco
		return Out;
	}

	void Sample(const FData& D, int32 Clip, double Time, TArray<FTransform>& Out)
	{
		const int32 NB = D.Skel.Num();
		UAnimSequence* S = D.Clips.IsValidIndex(Clip) ? D.Clips[Clip] : nullptr;
		if (!S || !D.Bones.IsValid() || !D.Bones->IsValid() || D.Length[Clip] <= 0) { Out = D.RefLocal; return; }
		const FBoneContainer& Bones = *D.Bones;
		FMemMark Mark(FMemStack::Get());
		FCompactPose Pose;
		Pose.SetBoneContainer(&Bones);
		FBlendedCurve Curve;
		Curve.InitFrom(Bones);
		UE::Anim::FStackAttributeContainer Attr;
		FAnimationPoseData PD(Pose, Curve, Attr);
		const double T = FMath::Fmod(FMath::Max(Time, 0.0), (double)D.Length[Clip]);
		S->GetAnimationPose(PD, FAnimExtractContext(T, false, {}, true));
		Out.SetNum(NB);
		for (int32 b = 0; b < NB; ++b)
		{
			const FCompactPoseBoneIndex CI = Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(b));
			Out[b] = CI.IsValid() ? Pose[CI] : D.RefLocal[b];
			Out[b].SetScale3D(FVector::OneVector);
		}
		if (NB > 0) Out[0] = D.RefLocal[0]; // in place: the capsule does the moving
	}

	void Blend(TArray<FTransform>& A, const TArray<FTransform>& B, float W)
	{
		if (W <= 0.f || A.Num() != B.Num()) return;
		if (W >= 1.f) { A = B; return; }
		for (int32 i = 0; i < A.Num(); ++i)
		{
			FQuat Qa = A[i].GetRotation(), Qb = B[i].GetRotation();
			if ((Qa | Qb) < 0) Qb = -Qb;
			const FQuat Q = (Qa * (1.f - W) + Qb * W).GetNormalized();
			A[i] = FTransform(Q, FMath::Lerp(A[i].GetTranslation(), B[i].GetTranslation(), (double)W));
		}
	}

	void ComponentSpacePose(const FData& D, const TArray<FTransform>& Local, TArray<FTransform>& Out) { ComponentSpace(D, Local, Out); }

	static void RefPose(const FData& D, int32 Clip, TArray<FTransform>& Out)
	{
		if (Clip >= 0 && D.Clips.IsValidIndex(Clip)) Sample(D, Clip, 0.0, Out);
		else Out = D.RefLocal;
	}

	void MakeRetarget(const FData& Src, int32 SrcRefClip, const FData& Dst, int32 DstRefClip, FRetarget& R)
	{
		R = FRetarget();
		if (!Src.bValid || !Dst.bValid) return;
		R.Src = &Src; R.Dst = &Dst;
		TArray<FTransform> SL, SG, DG;
		RefPose(Src, SrcRefClip, SL);
		RefPose(Dst, DstRefClip, R.DstRefLocal);
		ComponentSpace(Src, SL, SG);
		ComponentSpace(Dst, R.DstRefLocal, DG);
		R.SrcRefCS.SetNum(SG.Num());
		for (int32 b = 0; b < SG.Num(); ++b) R.SrcRefCS[b] = SG[b].GetRotation();
		R.DstRefCS.SetNum(DG.Num());
		for (int32 b = 0; b < DG.Num(); ++b) R.DstRefCS[b] = DG[b].GetRotation();
		R.SrcOf.Init(-1, Dst.Skel.Num());
		for (int32 b = 1; b < Dst.Skel.Num(); ++b)       // the root stays where the capsule puts it
		{
			R.SrcOf[b] = Src.Skel.Find(Dst.Skel.Names[b]);
			if (R.SrcOf[b] >= 0) ++R.Mapped;
		}
		R.SrcPelvis = Src.Skel.Find(TEXT("pelvis"));
		R.DstPelvis = Dst.Skel.Find(TEXT("pelvis"));
		if (R.SrcPelvis >= 0 && R.DstPelvis >= 0)
		{
			R.SrcPelvisRef = SG[R.SrcPelvis].GetLocation();
			R.DstPelvisRef = DG[R.DstPelvis].GetLocation();
			R.PelvisScale = R.SrcPelvisRef.Z > 10.0 ? FMath::Clamp(R.DstPelvisRef.Z / R.SrcPelvisRef.Z, 0.25, 4.0) : Dst.Height / FMath::Max(Src.Height, 1.0);
		}
		R.Facing = FQuat(FVector::UpVector, FMath::DegreesToRadians(Dst.FacingYaw - Src.FacingYaw));
		UE_LOG(LogKfAnim, Display, TEXT("Retarget %s -> %s: %d of %d bones, facing %+.0f deg, pelvis x%.2f"),
			*Src.Name, *Dst.Name, R.Mapped, Dst.Skel.Num() - 1, Dst.FacingYaw - Src.FacingYaw, R.PelvisScale);
	}

	void SampleRetargeted(const FRetarget& R, int32 SrcClip, double Time, TArray<FTransform>& Out)
	{
		if (!R.IsValid()) { Out = R.Dst ? R.Dst->RefLocal : TArray<FTransform>(); return; }
		const FData& S = *R.Src;
		const FData& D = *R.Dst;
		TArray<FTransform> SL, SG;
		Sample(S, SrcClip, Time, SL);
		ComponentSpace(S, SL, SG);
		const int32 NB = D.Skel.Num();
		TArray<FQuat> Q;                                 // target component-space rotations
		Q.SetNum(NB);
		Out.SetNum(NB);
		const FQuat FInv = R.Facing.Inverse();
		for (int32 b = 0; b < NB; ++b)
		{
			const int32 P = D.Skel.Parents[b];
			const int32 Sb = R.SrcOf[b];
			if (Sb >= 0)
			{
				// the source bone's turn away from its reference, applied to the target's reference
				const FQuat Delta = SG[Sb].GetRotation() * R.SrcRefCS[Sb].Inverse();
				Q[b] = (R.Facing * Delta * FInv) * R.DstRefCS[b];
			}
			else Q[b] = P >= 0 ? Q[P] * R.DstRefLocal[b].GetRotation() : R.DstRefLocal[b].GetRotation();
			Q[b].Normalize();
			const FQuat Local = P >= 0 ? Q[P].Inverse() * Q[b] : Q[b];
			Out[b] = FTransform(Local.GetNormalized(), R.DstRefLocal[b].GetTranslation());
		}
		if (R.DstPelvis >= 0 && R.SrcPelvis >= 0)
		{
			// the pelvis travels with the source's (a step, a crouch, a fall), scaled to the target's size
			const FVector Pos = R.DstPelvisRef + R.Facing.RotateVector(SG[R.SrcPelvis].GetLocation() - R.SrcPelvisRef) * R.PelvisScale;
			const int32 P = D.Skel.Parents[R.DstPelvis];
			if (P >= 0)
			{
				TArray<FTransform> Chain;                // the pelvis's parents are at their reference pose
				FTransform PG = FTransform::Identity;
				for (int32 c = P; c >= 0; c = D.Skel.Parents[c]) Chain.Add(R.DstRefLocal[c]);
				for (int32 i = Chain.Num() - 1; i >= 0; --i) PG = Chain[i] * PG;
				Out[R.DstPelvis].SetTranslation(PG.InverseTransformPosition(Pos));
			}
			else Out[R.DstPelvis].SetTranslation(Pos);
		}
	}

	void SetupPuppet(const FData& D, UPoseableMeshComponent* C, int32 ForcedLOD)
	{
		if (!C || !D.Mesh) return;
		C->SetSkinnedAssetAndUpdate(D.Mesh);
		C->SetForcedLOD(ForcedLOD >= 0 ? ForcedLOD + 1 : 0); // 0 = automatic, N = LOD N-1
	}

	void PushPose(const FKfSkinnedBody& R, UPoseableMeshComponent* C)
	{
		if (!C || !C->GetSkinnedAsset()) return;
		const int32 NB = R.Skel.Num();
		if (C->BoneSpaceTransforms.Num() != NB) C->AllocateTransformData();
		if (C->BoneSpaceTransforms.Num() != NB) return;
		for (int32 b = 0; b < NB; ++b)
			C->BoneSpaceTransforms[b] = FTransform(FQuat(R.Skel.RestR[b] * R.Local[b]), FVector(R.Skel.RestT[b] + R.Offset[b]));
		C->RefreshBoneTransforms();
	}

	void ShowSlot(UPoseableMeshComponent* C, int32 Slot, bool bShow)
	{
		USkeletalMesh* M = C ? Cast<USkeletalMesh>(C->GetSkinnedAsset()) : nullptr;
		FSkeletalMeshRenderData* RD = M ? M->GetResourceForRendering() : nullptr;
		if (!RD || Slot < 0) return;
		for (int32 Lod = 0; Lod < RD->LODRenderData.Num(); ++Lod)
		{
			const FSkeletalMeshLODInfo* Info = M->GetLODInfo(Lod);
			const TArray<FSkelMeshRenderSection>& Secs = RD->LODRenderData[Lod].RenderSections;
			for (int32 s = 0; s < Secs.Num(); ++s)
			{
				int32 S = Secs[s].MaterialIndex;
				if (Info && Info->LODMaterialMap.IsValidIndex(s) && Info->LODMaterialMap[s] != INDEX_NONE) S = Info->LODMaterialMap[s];
				if (S == Slot) C->ShowMaterialSection(Slot, s, bShow, Lod);
			}
		}
	}

	int32 FindSlot(const FData& D, const TCHAR* Part)
	{
		if (!D.Mesh) return -1;
		const TArray<FSkeletalMaterial>& Mats = D.Mesh->GetMaterials();
		for (int32 i = 0; i < Mats.Num(); ++i)
			if (Mats[i].MaterialSlotName.ToString().Contains(Part)) return i;
		return -1;
	}
}

