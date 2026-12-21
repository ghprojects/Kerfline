// Kerf Slicer - procedural mesh rendering, rig helpers, CPU-skinned body.
#include "KfBody.h"
#include "KfProfile.h"
#include "KfSliceSubsystem.h"
#include "ProceduralMeshComponent.h"

using namespace Kf;

// ===================================================================== utilities
namespace KfUtil
{
	bool RayBox(const FVector3d& O, const FVector3d& InvD, const double* B, double MaxT)
	{
		double T0 = 0, T1 = MaxT;
		for (int32 K = 0; K < 3; ++K)
		{
			double A = (B[K] - O[K]) * InvD[K], E = (B[K + 3] - O[K]) * InvD[K];
			if (A > E) Swap(A, E);
			T0 = FMath::Max(T0, A); T1 = FMath::Min(T1, E);
			if (T0 > T1) return false;
		}
		return true;
	}

	bool RayTri(const FVector3d& O, const FVector3d& D, const FVector3d& A, const FVector3d& B, const FVector3d& C, double& OutT)
	{
		const FVector3d E1 = B - A, E2 = C - A;
		const FVector3d Pv = FVector3d::CrossProduct(D, E2);
		const double Det = FVector3d::DotProduct(E1, Pv);
		if (FMath::Abs(Det) < 1e-12) return false;
		const double Inv = 1.0 / Det;
		const FVector3d Tv = O - A;
		const double U = FVector3d::DotProduct(Tv, Pv) * Inv;
		if (U < 0 || U > 1) return false;
		const FVector3d Qv = FVector3d::CrossProduct(Tv, E1);
		const double V = FVector3d::DotProduct(D, Qv) * Inv;
		if (V < 0 || U + V > 1) return false;
		const double T = FVector3d::DotProduct(E2, Qv) * Inv;
		if (T <= 0) return false;
		OutT = T;
		return true;
	}

	bool RayMesh(const FSlMesh& M, const TArray<float>& P, const TArray<double>& CB, const FVector3d& O, const FVector3d& D, double MaxT, double& OutT)
	{
		if (!M.Cache.IsValid()) return false;
		const FMeshCache& C = *M.Cache;
		const FVector3d InvD(D.X != 0 ? 1.0 / D.X : 1e30, D.Y != 0 ? 1.0 / D.Y : 1e30, D.Z != 0 ? 1.0 / D.Z : 1e30);
		double Best = MaxT; bool bHit = false;
		for (int32 k = 0; k < C.ClusterStart.Num(); ++k)
		{
			if (!RayBox(O, InvD, &CB[6 * k], Best)) continue;
			for (uint32 q = C.ClusterStart[k], qe = C.ClusterStart[k] + C.ClusterCount[k]; q < qe; ++q)
			{
				const int32 t = C.ClusterOrder[q];
				const int32 a = M.Indices[3 * t] * 3, b = M.Indices[3 * t + 1] * 3, c = M.Indices[3 * t + 2] * 3;
				double T;
				if (RayTri(O, D, FVector3d(P[a], P[a + 1], P[a + 2]), FVector3d(P[b], P[b + 1], P[b + 2]), FVector3d(P[c], P[c + 1], P[c + 2]), T) && T < Best)
				{
					Best = T; bHit = true;
				}
			}
		}
		if (bHit) OutT = Best;
		return bHit;
	}

	void PlaneToLocal(const FTransform& Xf, const FVector& N, double D, FVector3d& OutN, double& OutD)
	{
		// point on plane, transformed into local space; normal rotated (uniform scale assumed)
		const FVector P0 = N * D;
		const FVector Pl = Xf.InverseTransformPosition(P0);
		const FVector Nl = Xf.InverseTransformVectorNoScale(N).GetSafeNormal();
		OutN = FVector3d(Nl);
		OutD = FVector3d::DotProduct(OutN, FVector3d(Pl));
	}
}

// ===================================================================== sections
void FKfSections::Build(const FSlMesh& M)
{
	Secs.Reset();
	TMap<int32, int32> SecOfMat;
	// per section: mesh vertex -> section vertex (flat tables; a hash map per vertex was the slow part)
	TArray<TArray<int32>> VMaps;
	for (int32 t = 0; t < M.TriCount(); ++t)
	{
		const int32 Mat = M.TriMaterial[t];
		int32* Si = SecOfMat.Find(Mat);
		if (!Si) { Si = &SecOfMat.Add(Mat, Secs.Num()); Secs.AddDefaulted_GetRef().Mat = Mat; VMaps.AddDefaulted_GetRef().Init(-1, M.VertexCount); }
		FSec& S = Secs[*Si];
		// The slicer's front side is Cross(B - A, C - A); the engine draws the opposite order as the
		// front (see UKismetProceduralMeshLibrary::GenerateBoxMesh), so every triangle goes up as A, C, B.
		static constexpr int32 Order[3] = { 0, 2, 1 };
		for (int32 e : Order)
		{
			const int32 V = M.Indices[3 * t + e];
			int32& L = VMaps[*Si][V];
			if (L < 0) { L = S.Verts.Num(); S.Verts.Add(V); S.UV.Add(FVector2D(M.A[A_UV][2 * V], M.A[A_UV][2 * V + 1])); }
			S.Tris.Add(L);
		}
	}
}

void FKfSections::Upload(UProceduralMeshComponent* C, const FSlMesh& M, bool bCreate, const TArray<float>* P, const TArray<float>* N, const TArray<float>* T) const
{
	if (!C) return;
	const TArray<float>& PP = P ? *P : M.A[A_Pos];
	const TArray<float>& NN = N ? *N : M.A[A_Nrm];
	const TArray<float>& TT = T ? *T : M.A[A_Tan];
	const TArray<FLinearColor> NoColors;
	for (int32 i = 0; i < Secs.Num(); ++i)
	{
		const FSec& S = Secs[i];
		TArray<FVector> Verts; Verts.SetNumUninitialized(S.Verts.Num());
		TArray<FVector> Nrms; Nrms.SetNumUninitialized(S.Verts.Num());
		TArray<FProcMeshTangent> Tans; Tans.SetNumUninitialized(S.Verts.Num());
		for (int32 k = 0; k < S.Verts.Num(); ++k)
		{
			const int32 V = S.Verts[k];
			Verts[k] = FVector(PP[3 * V], PP[3 * V + 1], PP[3 * V + 2]);
			Nrms[k] = FVector(NN[3 * V], NN[3 * V + 1], NN[3 * V + 2]);
			Tans[k] = FProcMeshTangent(FVector(TT[4 * V], TT[4 * V + 1], TT[4 * V + 2]), TT[4 * V + 3] < 0);
		}
		if (bCreate)
		{
			C->CreateMeshSection_LinearColor(i, Verts, S.Tris, Nrms, S.UV, NoColors, Tans, false);
			C->SetMaterial(i, UKfSliceSubsystem::MaterialFor(C, S.Mat));
		}
		else C->UpdateMeshSection_LinearColor(i, Verts, Nrms, S.UV, NoColors, Tans);
	}
}

// ===================================================================== rig
namespace KfRig
{
	void Globals(const FSkeleton& S, const TArray<FQuat4d>& Local, const TArray<FVector3d>& Offset, TArray<FAff>& OutG)
	{
		OutG.SetNum(S.Num());
		for (int32 b = 0; b < S.Num(); ++b)
		{
			const FAff L = FAff::FromRT(S.RestR[b] * Local[b], S.RestT[b] + Offset[b]);
			OutG[b] = S.Parents[b] >= 0 ? FAff::Mul(OutG[S.Parents[b]], L) : L;
		}
	}

	void Palette(const TArray<int32>& Binds, const TArray<FAff>& InverseBinds, const TArray<FAff>& G, TArray<FAff>& Out)
	{
		Out.SetNum(Binds.Num());
		for (int32 s = 0; s < Binds.Num(); ++s) Out[s] = FAff::Mul(G[Binds[s]], InverseBinds[s]);
	}

	FQuat4d GlobalRotation(const FSkeleton& S, const TArray<FQuat4d>& Local, int32 Bone)
	{
		FQuat4d Q = FQuat4d::Identity;
		for (int32 b = Bone; b >= 0; b = S.Parents[b]) Q = (S.RestR[b] * Local[b]) * Q;
		return Q;
	}

	void RotateBone(const FSkeleton& S, TArray<FQuat4d>& Local, int32 Bone, const FQuat4d& Delta)
	{
		if (Bone < 0 || Bone >= S.Num()) return;
		const FQuat4d Qp = S.Parents[Bone] >= 0 ? GlobalRotation(S, Local, S.Parents[Bone]) : FQuat4d::Identity;
		const FQuat4d Base = Qp * S.RestR[Bone];                       // global rotation with Local = identity
		const FQuat4d G = Base * Local[Bone];
		Local[Bone] = (Base.Inverse() * (Delta * G)).GetNormalized();
	}

	void PointBone(const FSkeleton& S, TArray<FQuat4d>& Local, int32 Bone, int32 Child, const FVector3d& Dir)
	{
		if (Bone < 0 || Child < 0 || Bone >= S.Num() || Child >= S.Num() || Dir.IsNearlyZero()) return;
		const FVector3d Seg = S.RestT[Child];
		if (Seg.IsNearlyZero()) return;
		const FVector3d Cur = GlobalRotation(S, Local, Bone).RotateVector(Seg).GetSafeNormal();
		RotateBone(S, Local, Bone, FQuat4d::FindBetweenNormals(Cur, Dir.GetSafeNormal()));
	}
}

// ===================================================================== skinned body
void FKfSkinnedBody::Set(TSharedPtr<FSlMesh, ESPMode::ThreadSafe> InMesh, const FSkeleton& InSkel, const TArray<int32>& InBinds, const TArray<FAff>& InInv)
{
	Mesh = InMesh; Skel = InSkel; Binds = InBinds; InverseBinds = InInv;
	Sections.Secs.Reset();
	if (Mesh.IsValid()) Sections.Build(*Mesh); // a pose-only rig (no mesh) is fine
	ResetPose();
	Evaluate();
	PrevPal = Pal;
	bClusterBoundsDirty = true;
	ClusterSlots.Reset();
	VertStamp.Reset();
	RaySkinFrame = ~0ull;
}

void FKfSkinnedBody::ResetPose()
{
	Local.Init(FQuat4d::Identity, Skel.Num());
	Offset.Init(FVector3d::ZeroVector, Skel.Num());
}

void FKfSkinnedBody::Evaluate()
{
	PrevPal = Pal;
	KfRig::Globals(Skel, Local, Offset, Globals);
	KfRig::Palette(Binds, InverseBinds, Globals, Pal);
	if (PrevPal.Num() != Pal.Num()) PrevPal = Pal;
}

void FKfSkinnedBody::SkinAndUpload(UProceduralMeshComponent* C, bool bCreate)
{
	{ KF_PROF(Skin); SkinAttributes(*Mesh, Pal, SkP, SkN, SkT); }
	bClusterBoundsDirty = true;
	KF_PROF(Upload);
	Sections.Upload(C, *Mesh, bCreate, &SkP, &SkN, &SkT);
}

void FKfSkinnedBody::MapSource(const FSkeleton& From)
{
	Source.SetNum(Skel.Num());
	for (int32 b = 0; b < Skel.Num(); ++b) Source[b] = From.Find(Skel.Names[b]);
}

void FKfSkinnedBody::ApplyLocal(const TArray<FTransform>& SourceLocal)
{
	for (int32 b = 0; b < Skel.Num() && b < Source.Num(); ++b)
	{
		const int32 s = Source[b];
		if (!SourceLocal.IsValidIndex(s)) continue;
		Local[b] = (Skel.RestR[b].Inverse() * FQuat4d(SourceLocal[s].GetRotation())).GetNormalized();
		Offset[b] = FVector3d(SourceLocal[s].GetTranslation()) - Skel.RestT[b];
	}
}

bool FKfSkinnedBody::RayHitPosed(const FVector3d& O, const FVector3d& D, double MaxT, double& OutT)
{
	if (!Mesh.IsValid() || !Mesh->Cache.IsValid() || !Mesh->IsSkinned()) return false;
	KF_PROF(ClusterBounds);
	const FSlMesh& M = *Mesh;
	const FMeshCache& C = *M.Cache;
	const int32 K = C.ClusterStart.Num(), NV = M.VertexCount;
	const TArray<TArray<uint16>>* Slots = C.ClusterSlots.Num() == K ? &C.ClusterSlots : nullptr; // built with the mesh
	if (!Slots && ClusterSlots.Num() != K)
	{
		ClusterSlots.SetNum(K);
		for (int32 k = 0; k < K; ++k)
		{
			TArray<uint16>& S = ClusterSlots[k];
			S.Reset();
			for (uint32 q = C.ClusterStart[k], qe = q + C.ClusterCount[k]; q < qe; ++q)
				for (int32 e = 0; e < 3; ++e)
				{
					const int32 V = M.Indices[3 * C.ClusterOrder[q] + e];
					for (int32 j = 0; j < 4; ++j) if (M.A[A_Wgt][4 * V + j] > 0) S.AddUnique((uint16)M.A[A_Jnt][4 * V + j]);
				}
		}
	}
	if (!Slots) Slots = &ClusterSlots;
	if (SkP.Num() != NV * 3) { SkP.SetNumUninitialized(NV * 3); VertStamp.Init(0, NV); RayStamp = 0; }
	if (VertStamp.Num() != NV) VertStamp.Init(0, NV);
	if (RaySkinFrame != GFrameCounter) { RaySkinFrame = GFrameCounter; if (++RayStamp == 0) { VertStamp.Init(0, NV); RayStamp = 1; } }
	const FVector3d InvD(D.X != 0 ? 1.0 / D.X : 1e30, D.Y != 0 ? 1.0 / D.Y : 1e30, D.Z != 0 ? 1.0 / D.Z : 1e30);
	double Best = MaxT; bool bHit = false;
	FAff Bm;
	for (int32 k = 0; k < K; ++k)
	{
		// conservative posed box of the cluster
		const double* B = &C.ClusterBounds[6 * k];
		const FVector3d Cn((B[0] + B[3]) * 0.5, (B[1] + B[4]) * 0.5, (B[2] + B[5]) * 0.5), Ex((B[3] - B[0]) * 0.5, (B[4] - B[1]) * 0.5, (B[5] - B[2]) * 0.5);
		double Box[6] = { DBL_MAX, DBL_MAX, DBL_MAX, -DBL_MAX, -DBL_MAX, -DBL_MAX };
		for (const uint16 Sl : (*Slots)[k])
		{
			if (!Pal.IsValidIndex(Sl)) continue;
			const FAff& P = Pal[Sl];
			const FVector3d Pc = P.Point(Cn);
			for (int32 a = 0; a < 3; ++a)
			{
				const double R = FMath::Abs(P.M[a]) * Ex.X + FMath::Abs(P.M[3 + a]) * Ex.Y + FMath::Abs(P.M[6 + a]) * Ex.Z;
				Box[a] = FMath::Min(Box[a], Pc[a] - R); Box[3 + a] = FMath::Max(Box[3 + a], Pc[a] + R);
			}
		}
		if (Box[0] > Box[3] || !KfUtil::RayBox(O, InvD, Box, Best)) continue;
		for (uint32 q = C.ClusterStart[k], qe = q + C.ClusterCount[k]; q < qe; ++q)
		{
			const int32 t = C.ClusterOrder[q];
			FVector3d Pt[3];
			for (int32 e = 0; e < 3; ++e)
			{
				const int32 V = M.Indices[3 * t + e];
				if (VertStamp[V] != RayStamp)
				{
					VertStamp[V] = RayStamp;
					BlendMatrix(Pal, &M.A[A_Jnt][4 * V], &M.A[A_Wgt][4 * V], Bm);
					const FVector3d Sp = Bm.Point(M.Pos(V));
					SkP[3 * V] = Sp.X; SkP[3 * V + 1] = Sp.Y; SkP[3 * V + 2] = Sp.Z;
				}
				Pt[e] = FVector3d(SkP[3 * V], SkP[3 * V + 1], SkP[3 * V + 2]);
			}
			double T;
			if (KfUtil::RayTri(O, D, Pt[0], Pt[1], Pt[2], T) && T < Best) { Best = T; bHit = true; }
		}
	}
	if (bHit) OutT = Best;
	return bHit;
}

bool FKfSkinnedBody::RayHit(const FVector3d& O, const FVector3d& D, double MaxT, double& OutT)
{
	if (!Mesh.IsValid() || SkP.Num() != Mesh->A[A_Pos].Num()) return false;
	if (bClusterBoundsDirty) { KF_PROF(ClusterBounds); ComputeClusterBoundsInto(SkP, Mesh->Indices, *Mesh->Cache, SkClusterBounds); bClusterBoundsDirty = false; }
	return KfUtil::RayMesh(*Mesh, SkP, SkClusterBounds, O, D, MaxT, OutT);
}

FTransform FKfSkinnedBody::BoneTransform(int32 B) const
{
	if (!Globals.IsValidIndex(B)) return FTransform::Identity;
	const FAff& G = Globals[B];
	const FVector X(G.M[0], G.M[1], G.M[2]), Y(G.M[3], G.M[4], G.M[5]), Z(G.M[6], G.M[7], G.M[8]);
	const FMatrix Mx(FPlane(X, 0), FPlane(Y, 0), FPlane(Z, 0), FPlane(G.M[9], G.M[10], G.M[11], 1));
	return FTransform(Mx);
}

bool FKfSkinnedBody::OwnsBone(const TCHAR* Name) const
{
	const int32 B = Bone(Name);
	if (B < 0 || !Mesh.IsValid()) return false;
	const TArray<float>& J = Mesh->A[A_Jnt];
	const TArray<float>& W = Mesh->A[A_Wgt];
	for (int32 v = 0; v < Mesh->VertexCount; ++v)
	{
		int32 Bk = 0;
		for (int32 k = 1; k < 4; ++k) if (W[4 * v + k] > W[4 * v + Bk]) Bk = k;
		if (W[4 * v + Bk] > 0 && Binds[(int32)J[4 * v + Bk]] == B) return true;
	}
	return false;
}
